/*
 * shape.c
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Shapes whose outlines lie between pixels: rings, wedges, ellipses,
 *  rectangles with round corners, polygons and lines through points, painted
 *  with a color or a gradient, opaque or translucent, with hard or soft
 *  edges.
 *
 *  Every shape becomes an outline of straight edges in 1/256 of a pixel,
 *  counted from a whole pixel of its own, curves cut into chords within 1/64
 *  of a pixel of them. A row takes from each edge that crosses it the share
 *  of each pixel the edge leaves on its side, in whole numbers, as the
 *  rasterizers of fonts do: a cell of a pixel gets the height the edge goes
 *  down it and the area it leaves to its left, and the sum of the heights of
 *  the cells from the left gives the share of every pixel past them. A point
 *  is inside where the outline goes round it more times one way than the
 *  other, and a row where it may go round twice is cut into bands first, see
 *  dgx_sh_rows(). The share of a pixel is exact, and so the same whatever
 *  part of the shape a clip or a strip of rows leaves, and the shape moved by
 *  whole pixels is the same numbers.
 */
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_draw.h"
#include "dgx_shape_priv.h"
#include "dgx_vscreen.h"
#include "../dgx_clip_priv.h"
#include "../dgx_dither_priv.h"
#include "../dgx_hot_priv.h"
#include "../vscreen/dgx_alpha_priv.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

/* Writing straight into the memory of a virtual screen needs vscreen.c, which is optional in the component build. */
#if !defined(ESP_PLATFORM) || defined(CONFIG_DGX_ENABLE_VSCREEN)
#define DGX_SHAPE_MEMORY 1
#endif

static const char TAG[] = "DGX SHAPE";

/* a pixel in the units of an outline */
#define DGX_SH_ONE 256
/* how far a chord of a curve may lie from the curve, pixels: half of it either way */
#define DGX_SH_TOLERANCE (1.0f / 32)
/* the most chords a curve is cut into */
#define DGX_SH_MAX_CHORDS 4096
/* how far from its own pixel a shape may reach, pixels */
#define DGX_SH_REACH 32767.0f

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/*
 * A square root within a few millionths: the one of the library is slow on a
 * chip without its instruction. The bits of the number go through a union,
 * which the compiler turns into a move between registers; memcpy() there is
 * a call on an ESP32-S3.
 */
static inline float dgx_sh_sqrt(float x)
{
    if (!(x > 0)) return 0;
    union {
        float    f;
        uint32_t i;
    } u = {.f = x};
    u.i     = 0x5f3759dfu - (u.i >> 1);
    float y = u.f;
    y       = y * (1.5f - 0.5f * x * y * y);
    y       = y * (1.5f - 0.5f * x * y * y);
    return x * y;
}

/* ---------------------------------------------------------------- outline */

/* an edge that goes down from (x0, y0) to (x1, y1), or up when dir is -1 */
typedef struct {
    int32_t x0, y0, x1, y1;
    int32_t dir;
    /*
     * Where the edge is at the top of the row being drawn, and the remainder
     * of the division that gave it; the step to the next row, 256 * (x1 - x0)
     * as a quotient and a remainder of y1 - y0: the place is found again by
     * adding, exactly as a division of its own would give it.
     */
    int32_t x, rem, step, step_rem;
} dgx_sh_edge_t;

typedef struct {
    dgx_sh_edge_t *edges;
    int            n, cap;
    int            ox, oy;         /* the whole pixel the outline is counted from */
    int32_t        top, bottom;    /* the rows the clip leaves, in the units of the outline: an edge past them is not kept */
    int32_t        sx, sy, px, py; /* the start of the contour and its last point */
    bool           open;           /* a contour is begun */
    bool           failed;         /* no memory */
    bool           too_far;        /* a point past DGX_SH_REACH */
    int32_t        xmin, xmax, ymin, ymax;
    float          chord_r, chord_step; /* the radius asked last of dgx_sh_chords(), and the largest angle of a chord of it */
    bool           simple;              /* the outline goes round no point twice, by the way it is made */
    bool           corners;             /* its rows are cut at its corners too: a polygon, of a few long sides */
} dgx_sh_path_t;

static void dgx_sh_path_init(dgx_sh_path_t *p, const dgx_screen_t *scr, int ox, int oy)
{
    memset(p, 0, sizeof(*p));
    p->ox = ox, p->oy = oy;
    p->top = (int32_t)(dgx_clip_top(scr) - oy) * DGX_SH_ONE, p->bottom = (int32_t)(dgx_clip_bottom(scr) - oy) * DGX_SH_ONE;
    p->xmin = p->ymin = INT32_MAX;
    p->xmax = p->ymax = INT32_MIN;
}

static void dgx_sh_path_free(dgx_sh_path_t *p)
{
    free(p->edges);
    p->edges = NULL;
}

static void dgx_sh_edge(dgx_sh_path_t *p, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    if (y0 == y1 || p->failed) return; /* along a row an edge covers nothing */
    /* a row is painted from the edges that reach it and no others */
    if ((y0 <= p->top && y1 <= p->top) || (y0 >= p->bottom && y1 >= p->bottom)) return;
    if (p->n == p->cap) {
        const int      cap   = p->cap ? p->cap * 2 : 64;
        dgx_sh_edge_t *edges = realloc(p->edges, (size_t)cap * sizeof(*edges));
        if (!edges) {
            p->failed = true;
            return;
        }
        p->edges = edges, p->cap = cap;
    }
    dgx_sh_edge_t *e = &p->edges[p->n++];
    if (y0 < y1) *e = (dgx_sh_edge_t){.x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1, .dir = 1};
    else *e = (dgx_sh_edge_t){.x0 = x1, .y0 = y1, .x1 = x0, .y1 = y0, .dir = -1};
}

/* the next point of the contour, in 1/256 of a pixel from the pixel of the outline */
static void dgx_sh_point_i(dgx_sh_path_t *p, int32_t x, int32_t y)
{
    if (x < p->xmin) p->xmin = x;
    if (x > p->xmax) p->xmax = x;
    if (y < p->ymin) p->ymin = y;
    if (y > p->ymax) p->ymax = y;
    if (!p->open) {
        p->open = true;
        p->sx = p->px = x, p->sy = p->py = y;
        return;
    }
    dgx_sh_edge(p, p->px, p->py, x, y);
    p->px = x, p->py = y;
}

/* the next point, in pixels from the pixel of the outline */
static void dgx_sh_point(dgx_sh_path_t *p, float x, float y)
{
    if (!(x > -DGX_SH_REACH && x < DGX_SH_REACH && y > -DGX_SH_REACH && y < DGX_SH_REACH)) {
        p->too_far = true; /* and what is not a number */
        return;
    }
    /* rounded half away from 0, as lroundf() does, without its call */
    const float X = x * DGX_SH_ONE, Y = y * DGX_SH_ONE;
    dgx_sh_point_i(p, (int32_t)(X + (X >= 0 ? 0.5f : -0.5f)), (int32_t)(Y + (Y >= 0 ? 0.5f : -0.5f)));
}

/* the contour closed back to its start */
static void dgx_sh_close(dgx_sh_path_t *p)
{
    if (!p->open) return;
    dgx_sh_edge(p, p->px, p->py, p->sx, p->sy);
    p->open = false;
}

/*
 * How many chords an arc of `r` pixels over `angle` radians is cut into, and
 * the radius their inner ends are put on: half the depth of a chord off the
 * arc, so that the chords lie as much outside it as inside. The largest angle
 * of a chord is kept for the radius, which the arcs of a shape mostly share.
 */
static int dgx_sh_chords(dgx_sh_path_t *p, float r, float angle, float *rr)
{
    angle = fabsf(angle);
    *rr   = r;
    if (r <= DGX_SH_TOLERANCE || angle <= 0) return 1;
    if (r != p->chord_r) p->chord_r = r, p->chord_step = 2.0f * acosf(1.0f - DGX_SH_TOLERANCE / r);
    const float step = p->chord_step;
    int         k    = step > 0 ? (int)ceilf(angle / step) : DGX_SH_MAX_CHORDS;
    if (k < 1) k = 1;
    if (k > DGX_SH_MAX_CHORDS) k = DGX_SH_MAX_CHORDS;
    /* 1 - cos h by its series: h is under a quarter of a turn */
    const float h = angle / (float)k * 0.5f, h2 = h * h;
    *rr           = r + r * h2 * (0.5f - h2 * (1.0f / 24 - h2 * (1.0f / 720))) * 0.5f;
    return k;
}

/*
 * An arc around (cx, cy) of the radius r from the direction (ux, uy) to
 * (wx, wy), both of length 1, turning by `sweep` radians as the angles of the
 * screen go, y down: by +pi/2 from right to down. Its ends lie on the radius
 * where they are given; the points between are turned one from the other,
 * set again from the angle every 16 so that they do not drift. `first` puts
 * its first point too.
 */
static void dgx_sh_arc_v(dgx_sh_path_t *p, float cx, float cy, float r, float ux, float uy, float wx, float wy, float sweep, bool first)
{
    float     rr;
    const int k = dgx_sh_chords(p, r, sweep, &rr);
    if (first) dgx_sh_point(p, cx + r * ux, cy + r * uy);
    if (k > 1) {
        const float d = sweep / (float)k, c = cosf(d), sn = sinf(d), a0 = k > 16 ? atan2f(uy, ux) : 0;
        float       vx = ux, vy = uy;
        for (int i = 1; i < k; ++i) {
            if (!(i & 15)) {
                vx = cosf(a0 + d * (float)i), vy = sinf(a0 + d * (float)i);
            } else {
                const float t = vx * c - vy * sn;
                vy = vx * sn + vy * c, vx = t;
            }
            dgx_sh_point(p, cx + rr * vx, cy + rr * vy);
        }
    }
    dgx_sh_point(p, cx + r * wx, cy + r * wy);
}

/* a whole circle, a contour of its own, going the way `way` says, 1 or -1 */
static void dgx_sh_circle(dgx_sh_path_t *p, float cx, float cy, float r, float way)
{
    dgx_sh_arc_v(p, cx, cy, r, 1, 0, 1, 0, way * (float)(2 * M_PI), true);
    dgx_sh_close(p);
}

static inline int dgx_sh_floor_div(int v, int d)
{
    return v >= 0 ? v / d : -((-v + d - 1) / d);
}

static inline int32_t dgx_sh_floor256(int32_t v)
{
    return v >= 0 ? v >> 8 : -((-v + 255) >> 8);
}

/* ------------------------------------------------------------------ paint */

enum { DGX_SH_MEM16, DGX_SH_MEM8, DGX_SH_ROW16, DGX_SH_RUNS };

/* a row of a gradient with every row the same: the longest piece of it painted whole, and that of the like row above it, none when `above_n` is 0 */
typedef struct {
    int y, x, n;
    int above_x, above_n;
} dgx_sh_whole_t;

/* what a dither keeps, in the memory of its gradient: with it in dgx_sh_out_t, on the stack, the shapes that are not dithered are slower */
typedef struct {
    uint32_t       threshold[4]; /* what is added to the colors in the row, for the pixel x that of x & 3 */
    dgx_sh_whole_t whole[4];     /* as that of dgx_sh_out_t, for the last of each four rows */
} dgx_sh_grain_t;

typedef struct {
    dgx_screen_t   *scr;
    uint8_t         bits;
    int             mode;
    uint8_t        *memory;   /* the memory of a linear virtual screen */
    int             pitch;
    uint16_t       *row;      /* the run of a 16-bit screen not in memory, written by set_area and write_area */
    int             run_x, run_n;
    uint32_t        g_color;  /* a run of one color, for dgx_fill_rectangle() */
    int             g_x, g_n;
    int             y;
    bool            soft, read, paper_on, opacity_on;
    uint32_t        paper, opacity, color;
    const uint32_t *lut; /* the 257 colors of a gradient whose color changes along a row, or NULL */
    bool            radial;
    bool            across;                 /* a linear gradient with every row the same */
    dgx_sh_whole_t  whole;                  /* of such a one in memory: the row painted last */
    dgx_sh_grain_t *grain; /* of a gradient dithered on 16 bits, else NULL: its colors are those of dgx_dither_color(), `color` too */
    float           kx, ky, kr, t_row; /* the gradient: t of a pixel from its distance, and of the row */
    int             gx, gy;
    float           y2;
    uint16_t       *own_row;           /* what the drawing takes from the heap: the row, the colors of the gradient */
    uint32_t       *own_lut;
} dgx_sh_out_t;

static inline uint16_t dgx_sh_swap(uint32_t c)
{
    return (uint16_t)((c >> 8 & 0xffu) | (c & 0xffu) << 8);
}

static inline uint32_t dgx_sh_channel(uint32_t a, uint32_t b, uint32_t t, unsigned shift, uint32_t mask)
{
    const uint32_t u = (a >> shift) & mask, v = (b >> shift) & mask;
    return ((u * (256u - t) + v * t + 128u) >> 8) << shift;
}

/* a value of a pixel of `bits` between a and b, t of 256 of the way: the channels of dgx_alpha_mix() */
static uint32_t dgx_sh_mix256(uint8_t bits, uint32_t a, uint32_t b, uint32_t t)
{
    switch (bits) {
    case 1:
        return t >= 128u ? b : a;
    case 4:
        return dgx_sh_channel(a, b, t, 4, 15);
    case 8:
        return dgx_sh_channel(a, b, t, 0, 255);
    case 12:
        return dgx_sh_channel(a, b, t, 12, 15) | dgx_sh_channel(a, b, t, 8, 15) | dgx_sh_channel(a, b, t, 4, 15);
    case 16:
        return dgx_sh_channel(a, b, t, 11, 31) | dgx_sh_channel(a, b, t, 5, 63) | dgx_sh_channel(a, b, t, 0, 31);
    case 18:
        return dgx_sh_channel(a, b, t, 18, 63) | dgx_sh_channel(a, b, t, 10, 63) | dgx_sh_channel(a, b, t, 2, 63);
    case 24:
        return dgx_sh_channel(a, b, t, 16, 255) | dgx_sh_channel(a, b, t, 8, 255) | dgx_sh_channel(a, b, t, 0, 255);
    default:
        return dgx_sh_channel(a, b, t, 24, 255) | dgx_sh_channel(a, b, t, 16, 255) | dgx_sh_channel(a, b, t, 8, 255) |
               dgx_sh_channel(a, b, t, 0, 255);
    }
}

/* an RGB565 color between a and b, t of 256 of the way, as fine as dgx_dither_color() has it */
static uint32_t dgx_sh_mix_fine(uint32_t a, uint32_t b, uint32_t t)
{
    const uint32_t u = 256u - t;
    return (((a >> 11 & 31u) * u + (b >> 11 & 31u) * t + 16u) >> 5) << 16 | (((a >> 5 & 63u) * u + (b >> 5 & 63u) * t + 32u) >> 6) << 8 |
           ((a & 31u) * u + (b & 31u) * t + 16u) >> 5;
}

/* n pixels of one value, 16 bits each: two at a time where they are aligned */
static inline void dgx_sh_fill16(uint16_t *at, int n, uint16_t v)
{
    if (n > 0 && ((uintptr_t)at & 2u)) *at++ = v, --n;
    uint32_t      *w  = (uint32_t *)at;
    const uint32_t vv = (uint32_t)v | (uint32_t)v << 16;
    for (int i = 0; i < n / 2; ++i) w[i] = vv;
    if (n & 1) at[n - 1] = v;
}

/* the run of a 16-bit screen sent */
static void dgx_sh_flush_row(dgx_sh_out_t *o)
{
    if (!o->run_n) return;
    dgx_screen_t *scr = o->scr;
    scr->set_area(scr, (uint16_t)o->run_x, (uint16_t)(o->run_x + o->run_n - 1), (uint16_t)o->y, (uint16_t)o->y);
    scr->write_area(scr, (uint8_t *)o->row, (uint32_t)o->run_n * 16u);
    o->run_n = 0;
}

/* the run of one color drawn */
static void dgx_sh_flush_runs(dgx_sh_out_t *o)
{
    if (!o->g_n) return;
    dgx_fill_rectangle(o->scr, o->g_x, o->y, o->g_n, 1, o->g_color);
    o->g_n = 0;
}

static void dgx_sh_flush(dgx_sh_out_t *o)
{
    if (o->mode == DGX_SH_ROW16) dgx_sh_flush_row(o);
    else if (o->mode == DGX_SH_RUNS) dgx_sh_flush_runs(o);
}

/* where the next pixel of the run of a 16-bit screen goes: x goes on from the run, or a new one begins */
static inline uint16_t *dgx_sh_row_at(dgx_sh_out_t *o, int x)
{
    if (o->run_n && o->run_x + o->run_n != x) dgx_sh_flush_row(o);
    /* the run before may still be on its way to the panel from this buffer */
    if (!o->run_n) {
        if (o->scr->wait) o->scr->wait(o->scr);
        o->run_x = x;
    }
    return o->row + o->run_n;
}

static inline void dgx_sh_write(dgx_sh_out_t *o, int x, uint32_t color)
{
    switch (o->mode) {
    case DGX_SH_MEM16:
        ((uint16_t *)(o->memory + o->y * o->pitch))[x] = dgx_sh_swap(color);
        break;
    case DGX_SH_MEM8:
        (o->memory + o->y * o->pitch)[x] = (uint8_t)color;
        break;
    case DGX_SH_ROW16:
        *dgx_sh_row_at(o, x) = dgx_sh_swap(color);
        ++o->run_n;
        break;
    default:
        if (o->g_n && (o->g_x + o->g_n != x || o->g_color != color)) dgx_sh_flush_runs(o);
        if (!o->g_n) o->g_x = x, o->g_color = color;
        ++o->g_n;
        break;
    }
}

/* the color of a gradient at t of 256 */
static inline uint32_t dgx_sh_shade(const uint32_t *lut, float t)
{
    return lut[t > 0 ? t < 256.0f ? (int)(t + 0.5f) : 256 : 0];
}

/* the color of the paint at the pixel x of the row, before the dither */
static inline uint32_t dgx_sh_color_of(const dgx_sh_out_t *o, int x)
{
    if (!o->lut) return o->color;
    const float X = (float)(x * 16 + 8 - o->gx);
    const float t = o->radial ? dgx_sh_sqrt(X * X + o->y2) * o->kr : X * o->kx + o->t_row;
    return dgx_sh_shade(o->lut, t);
}

/* the same dithered, out of the way of the paint that is not */
DGX_ASIDE static uint32_t dgx_sh_color_dithered(const dgx_sh_out_t *o, int x)
{
    return dgx_dither_565(dgx_sh_color_of(o, x) + o->grain->threshold[x & 3]);
}

/* the color of the paint at the pixel x of the row */
static inline uint32_t dgx_sh_color(const dgx_sh_out_t *o, int x)
{
    if (__builtin_expect(o->grain != NULL, 0)) return dgx_sh_color_dithered(o, x);
    return dgx_sh_color_of(o, x);
}

/* `color` at x by the weight w of 32: mixed with what lies under it, the paper or nothing */
static void dgx_sh_put(dgx_sh_out_t *o, int x, uint32_t color, uint32_t w)
{
    if (w < 32u) {
        uint32_t under;
        if (o->paper_on) {
            under = o->paper;
        } else if (o->mode == DGX_SH_MEM16) {
            under = dgx_sh_swap(((uint16_t *)(o->memory + o->y * o->pitch))[x]);
        } else if (o->mode == DGX_SH_MEM8) {
            under = (o->memory + o->y * o->pitch)[x];
        } else if (o->read) {
            under = o->scr->get_pixel(o->scr, x, o->y);
        } else {
            /* nothing to mix with: whole from half on */
            if (w < 16u) {
                dgx_sh_flush(o);
                return;
            }
            under = color, w = 32u;
        }
        if (w < 32u) color = dgx_alpha_mix(o->bits, under, color, w);
    }
    dgx_sh_write(o, x, color);
}

DGX_ASIDE static void dgx_sh_row_threshold(dgx_sh_out_t *o)
{
    dgx_dither_row(o->grain->threshold, 0, o->y);
}

/* the row y is drawn next; a gradient straight down the screen is one color there, and the row is painted as one */
static inline void dgx_sh_row_begin(dgx_sh_out_t *o, int y)
{
    o->y = y;
    if (o->own_lut) {
        const float Y = (float)(y * 16 + 8 - o->gy);
        o->t_row = Y * o->ky, o->y2 = Y * Y;
        if (!o->lut) o->color = dgx_sh_shade(o->own_lut, o->t_row);
        if (__builtin_expect(o->grain != NULL, 0)) dgx_sh_row_threshold(o);
    }
}

/* the weight of 32 a pixel covered `c` of 256 takes */
static inline uint32_t dgx_sh_weight(const dgx_sh_out_t *o, int32_t c)
{
    uint32_t a = o->soft ? (uint32_t)c : c >= 128 ? 256u : 0u;
    if (o->opacity_on) a = (a * o->opacity + 127u) / 255u;
    return (a * 32u + 128u) >> 8;
}

/*
 * n pixels of a gradient from `at` on, of the weight w, 16 bits each as the
 * wire takes them, or bytes: a loop of its own for each. The colors are
 * found as dgx_sh_color() finds them, pixel for pixel the same.
 */
static inline __attribute__((always_inline)) void dgx_sh_ramp_of(const dgx_sh_out_t *o, void *at, int x, int n, uint32_t w, bool bytes, bool whole)
{
    const uint32_t *lut = o->lut;
    const float     kx = o->kx, kr = o->kr, t_row = o->t_row, y2 = o->y2;
    const bool      radial = o->radial, paper_on = o->paper_on;
    const uint32_t  paper = o->paper;
    uint16_t       *at16  = at;
    uint8_t        *at8   = at;
    int             X     = x * 16 + 8 - o->gx;
    for (int i = 0; i < n; ++i, X += 16) {
        const float fx = (float)X;
        uint32_t    c  = dgx_sh_shade(lut, radial ? dgx_sh_sqrt(fx * fx + y2) * kr : fx * kx + t_row);
        if (bytes) {
            if (!whole) c = dgx_alpha_channel(paper_on ? paper : at8[i], c, w, 0, 255);
            at8[i] = (uint8_t)c;
        } else {
            if (!whole) c = dgx_alpha_mix16((uint16_t)(paper_on ? paper : dgx_sh_swap(at16[i])), (uint16_t)c, w);
            at16[i] = dgx_sh_swap(c);
        }
    }
}

/* the same dithered, 16 bits a pixel */
DGX_ASIDE static void dgx_sh_ramp_dithered(const dgx_sh_out_t *o, uint16_t *at, int x, int n, uint32_t w)
{
    const uint32_t *lut = o->lut, *threshold = o->grain->threshold;
    const float     kx = o->kx, kr = o->kr, t_row = o->t_row, y2 = o->y2;
    const bool      radial = o->radial, paper_on = o->paper_on;
    const uint16_t  paper = (uint16_t)o->paper;
    int             X     = x * 16 + 8 - o->gx;
    for (int i = 0; i < n; ++i, X += 16) {
        const float fx = (float)X;
        uint16_t    c  = dgx_dither_565(dgx_sh_shade(lut, radial ? dgx_sh_sqrt(fx * fx + y2) * kr : fx * kx + t_row) + threshold[(x + i) & 3]);
        if (w < 32u) c = dgx_alpha_mix16(paper_on ? paper : dgx_sh_swap(at[i]), c, w);
        at[i] = dgx_sh_swap(c);
    }
}

/* n pixels of a row of one color of a gradient dithered: four pixels over and over */
DGX_ASIDE static void dgx_sh_row_dithered(const dgx_sh_out_t *o, uint16_t *at, int x, int n, uint32_t w)
{
    uint16_t four[4];
    for (int k = 0; k < 4; ++k) {
        four[k] = dgx_dither_565(o->color + o->grain->threshold[(x + k) & 3]);
        if (w < 32u && o->paper_on) four[k] = dgx_alpha_mix16((uint16_t)o->paper, four[k], w);
    }
    if (w < 32u && !o->paper_on) {
        for (int i = 0; i < n; ++i) at[i] = dgx_sh_swap(dgx_alpha_mix16(dgx_sh_swap(at[i]), four[i & 3], w));
        return;
    }
    for (int k = 0; k < 4; ++k) four[k] = dgx_sh_swap(four[k]);
    int i = 0;
    if (n > 0 && ((uintptr_t)at & 2u)) at[i++] = four[0];
    /* two pixels at a time, the memory of a word being the lower one first */
    const uint32_t one = (uint32_t)four[i] | (uint32_t)four[i + 1] << 16, two = (uint32_t)four[i + 2] | (uint32_t)four[(i + 3) & 3] << 16;
    uint32_t      *to  = (uint32_t *)(at + i);
    for (; i + 4 <= n; i += 4, to += 2) to[0] = one, to[1] = two;
    for (; i < n; ++i) at[i] = four[i & 3];
}

static __attribute__((noinline)) void dgx_sh_ramp(const dgx_sh_out_t *o, void *at, int x, int n, uint32_t w, bool bytes)
{
    if (o->grain) {
        dgx_sh_ramp_dithered(o, at, x, n, w);
        return;
    }
    if (bytes) {
        if (w == 32u) dgx_sh_ramp_of(o, at, x, n, w, true, true);
        else dgx_sh_ramp_of(o, at, x, n, w, true, false);
    } else {
        if (w == 32u) dgx_sh_ramp_of(o, at, x, n, w, false, true);
        else dgx_sh_ramp_of(o, at, x, n, w, false, false);
    }
}

/*
 * n pixels of 16 bits from `at` on, as the wire takes them, of the weight w:
 * in memory, or in a run of a display with nothing under it to read.
 */
static void dgx_sh_run16(const dgx_sh_out_t *o, uint16_t *at, int x, int n, uint32_t w)
{
    if (!o->lut && o->grain) {
        dgx_sh_row_dithered(o, at, x, n, w);
        return;
    }
    if (!o->lut) {
        if (w == 32u) {
            dgx_sh_fill16(at, n, dgx_sh_swap(o->color));
            return;
        }
        /* one color by one weight: over the paper one color, over memory each pixel mixed by one multiplication a channel */
        const uint32_t pre = ((o->color | o->color << 16) & 0x07E0F81Fu) * w;
        if (o->paper_on) {
            dgx_sh_fill16(at, n, dgx_sh_swap(dgx_bus_overlay_mix((uint16_t)o->paper, pre, 32u - w)));
            return;
        }
        for (int i = 0; i < n; ++i) at[i] = dgx_sh_swap(dgx_bus_overlay_mix(dgx_sh_swap(at[i]), pre, 32u - w));
        return;
    }
    dgx_sh_ramp(o, at, x, n, w, false);
}

/*
 * n pixels from x on of a gradient with every row the same, whole, in the
 * memory of the screen: those painted whole in the row above are copied from
 * it. Dithered, the rows are the same four apart.
 */
static void dgx_sh_across(dgx_sh_out_t *o, int x, int n)
{
    const int       bytes = o->mode == DGX_SH_MEM8 ? 1 : 2, end = x + n, apart = o->grain ? 4 : 1;
    dgx_sh_whole_t *whole = o->grain ? &o->grain->whole[o->y & 3] : &o->whole;
    uint8_t        *row   = o->memory + o->y * o->pitch;
    int             from = end, to = end; /* the pixels that are copied */
    if (whole->y != o->y) {
        whole->above_x = whole->x, whole->above_n = whole->y == o->y - apart ? whole->n : 0;
        whole->y = o->y, whole->n = 0;
    }
    if (whole->above_x < end && whole->above_x + whole->above_n > x) {
        from = whole->above_x > x ? whole->above_x : x;
        to   = whole->above_x + whole->above_n < end ? whole->above_x + whole->above_n : end;
        memcpy(row + from * bytes, row - apart * o->pitch + from * bytes, (size_t)((to - from) * bytes));
    }
    if (from > x) dgx_sh_ramp(o, row + x * bytes, x, from - x, 32u, bytes == 1);
    if (end > to) dgx_sh_ramp(o, row + to * bytes, to, end - to, 32u, bytes == 1);
    if (n > whole->n) whole->x = x, whole->n = n;
}

/* n pixels from x on, each of the weight w of 32 */
static void dgx_sh_span_of(dgx_sh_out_t *o, int x, int n, uint32_t w)
{
    if (!w) {
        dgx_sh_flush(o);
        return;
    }
    if (o->across && w == 32u) {
        dgx_sh_across(o, x, n);
        return;
    }
    if (o->mode == DGX_SH_MEM8 && o->lut) {
        dgx_sh_ramp(o, o->memory + o->y * o->pitch + x, x, n, w, true);
        return;
    }
    if (o->mode == DGX_SH_MEM16) {
        dgx_sh_run16(o, (uint16_t *)(o->memory + o->y * o->pitch) + x, x, n, w);
        return;
    }
    if (o->mode == DGX_SH_ROW16 && (w == 32u || o->paper_on)) {
        dgx_sh_run16(o, dgx_sh_row_at(o, x), x, n, w);
        o->run_n += n;
        return;
    }
    if (w == 32u && !o->lut && !o->grain && o->mode != DGX_SH_ROW16) {
        if (o->mode == DGX_SH_MEM8) {
            memset(o->memory + o->y * o->pitch + x, (int)(o->color & 0xffu), (size_t)n);
        } else {
            /* the run of one color goes on by n */
            dgx_sh_write(o, x, o->color);
            o->g_n += n - 1;
        }
        return;
    }
    for (int i = 0; i < n; ++i) dgx_sh_put(o, x + i, dgx_sh_color(o, x + i), w);
}

/* n pixels from x on, each covered `c` of 256 */
static inline void dgx_sh_span(dgx_sh_out_t *o, int x, int n, int32_t c)
{
    dgx_sh_span_of(o, x, n, dgx_sh_weight(o, c));
}

/* -------------------------------------------------------------- the cells */

/* the most bands a row is cut into, where its edges cross and where its corners lie */
#define DGX_SH_MAX_BANDS 48
/* the most edges a row of an outline that may go round a point twice has, for it to be cut into bands */
#define DGX_SH_CUT_EDGES 12

/* the cell of a pixel of a band of a row: the height edges go down it, and twice the area they leave to their left */
typedef struct {
    int32_t x;
    int32_t cover, area;
    int32_t band;
} dgx_sh_cell_t;

typedef struct {
    dgx_sh_cell_t *cells;
    int            n, cap;
    bool           failed;
    int32_t        band;        /* the band the edges go into now */
    int32_t        left, right; /* the pixels drawn, counted from the pixel of the outline */
    dgx_sh_cell_t *other;       /* for sorting many cells by counting: a second list, and a count for each pixel */
    int            other_cap;
    int           *counts;
} dgx_sh_row_t;

static void dgx_sh_cell(dgx_sh_row_t *r, int32_t ex, int32_t cover, int32_t area)
{
    if (ex > r->right || (!cover && !area)) return; /* right of the pixels drawn nothing reaches them */
    if (ex < r->left) ex = r->left - 1, area = 0;    /* left of them only the height does */
    if (r->n && r->cells[r->n - 1].x == ex && r->cells[r->n - 1].band == r->band) {
        r->cells[r->n - 1].cover += cover, r->cells[r->n - 1].area += area;
        return;
    }
    if (r->n == r->cap) {
        const int      cap   = r->cap ? r->cap * 2 : 256;
        dgx_sh_cell_t *cells = realloc(r->cells, (size_t)cap * sizeof(*cells));
        if (!cells) {
            r->failed = true;
            return;
        }
        r->cells = cells, r->cap = cap;
    }
    r->cells[r->n++] = (dgx_sh_cell_t){ex, cover, area, r->band};
}

/*
 * An edge within a band of a row, from (x1, y1) to (x2, y2), y of 0 to 256
 * in the row: the cells of the pixels it goes through get the height it goes
 * down each and twice the area it leaves to its left there, by steps of whole
 * numbers that carry their remainders, so the parts of a pixel add up exactly.
 */
static void dgx_sh_hline(dgx_sh_row_t *r, int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    if (y1 == y2) return;
    const int32_t ex1 = dgx_sh_floor256(x1), ex2 = dgx_sh_floor256(x2);
    const int32_t fx1 = x1 - ex1 * DGX_SH_ONE, fx2 = x2 - ex2 * DGX_SH_ONE;
    if (ex1 == ex2) {
        const int32_t d = y2 - y1;
        dgx_sh_cell(r, ex1, d, (fx1 + fx2) * d);
        return;
    }
    int32_t p, first, incr, dx = x2 - x1;
    if (dx > 0) {
        p = (DGX_SH_ONE - fx1) * (y2 - y1), first = DGX_SH_ONE, incr = 1;
    } else {
        p = fx1 * (y2 - y1), first = 0, incr = -1, dx = -dx;
    }
    int32_t delta = p / dx, mod = p % dx;
    if (mod < 0) --delta, mod += dx;
    dgx_sh_cell(r, ex1, delta, (fx1 + first) * delta);
    int32_t ex = ex1 + incr, y = y1 + delta;
    if (ex != ex2) {
        p            = DGX_SH_ONE * (y2 - y + delta);
        int32_t lift = p / dx, rem = p % dx;
        if (rem < 0) --lift, rem += dx;
        mod -= dx;
        while (ex != ex2) {
            /* past the right end of the pixels drawn nothing reaches them; past the left end only the heights do */
            if (incr > 0 && ex > r->right) return;
            if (incr < 0 && ex < r->left) {
                dgx_sh_cell(r, ex, y2 - y, 0);
                return;
            }
            delta = lift, mod += rem;
            if (mod >= 0) mod -= dx, ++delta;
            dgx_sh_cell(r, ex, delta, DGX_SH_ONE * delta);
            y += delta, ex += incr;
        }
    }
    delta = y2 - y;
    dgx_sh_cell(r, ex2, delta, (fx2 + DGX_SH_ONE - first) * delta);
}

/* num / den rounded down, and what is left, 0 .. den - 1; den > 0 */
static inline int64_t dgx_sh_div(int64_t num, int64_t den, int64_t *left)
{
    /* the numbers of nearly every edge: a division of 64 bits is a slow call on a 32-bit chip */
    if (num == (int32_t)num && den == (int32_t)den) {
        const int32_t n = (int32_t)num, d = (int32_t)den, r = n % d;
        *left = r < 0 ? r + d : r;
        return r < 0 ? n / d - 1 : n / d;
    }
    int64_t q = num / den, r = num % den;
    if (r < 0) --q, r += den;
    *left = r;
    return q;
}

/* where the edge is at y, between its ends: rounded down, the same for the band above and the band below */
static inline int32_t dgx_sh_x_at(const dgx_sh_edge_t *e, int32_t y)
{
    if (y <= e->y0) return e->x0;
    if (y >= e->y1) return e->x1;
    int64_t r;
    return e->x0 + (int32_t)dgx_sh_div((int64_t)(y - e->y0) * (e->x1 - e->x0), e->y1 - e->y0, &r);
}

/* the edge at the top of a row, y, below its start: by a division the first time, then a row at a time by adding */
static inline void dgx_sh_edge_at(dgx_sh_edge_t *e, int32_t y, bool first)
{
    const int64_t dy = e->y1 - e->y0;
    if (first) {
        int64_t r;
        e->x        = e->x0 + (int32_t)dgx_sh_div((int64_t)(y - e->y0) * (e->x1 - e->x0), dy, &r);
        e->rem      = (int32_t)r;
        e->step     = (int32_t)dgx_sh_div((int64_t)DGX_SH_ONE * (e->x1 - e->x0), dy, &r);
        e->step_rem = (int32_t)r;
        return;
    }
    e->x += e->step, e->rem += e->step_rem;
    if (e->rem >= dy) e->rem -= (int32_t)dy, ++e->x;
}

/* the share of 256 of a pixel from the heights to its left and its own area, within the height h of its band */
static inline int32_t dgx_sh_cover(int32_t v, int32_t h)
{
    if (v < 0) v = -v;
    v >>= 9;
    return v > h ? h : v;
}



/*
 * The cells of a row by x: a few by insertion, nearly in order as they mostly
 * are; many by counting them for each pixel, from left - 1 to right, where
 * dgx_sh_cell() keeps them. False when the second list gets no memory.
 */
static bool dgx_sh_sort_cells(dgx_sh_row_t *r)
{
    dgx_sh_cell_t *c = r->cells;
    const int      n = r->n;
    if (n <= 32) {
        for (int i = 1; i < n; ++i) {
            const dgx_sh_cell_t v = c[i];
            int                 j = i - 1;
            while (j >= 0 && c[j].x > v.x) c[j + 1] = c[j], --j;
            c[j + 1] = v;
        }
        return true;
    }
    if (!r->counts) {
        r->counts = malloc((size_t)(r->right - r->left + 3) * sizeof(int));
        if (!r->counts) return false;
    }
    if (r->other_cap < r->cap) {
        dgx_sh_cell_t *other = realloc(r->other, (size_t)r->cap * sizeof(*other));
        if (!other) return false;
        r->other = other, r->other_cap = r->cap;
    }
    int    *counts = r->counts;
    int32_t base = c[0].x, last = c[0].x;
    for (int i = 1; i < n; ++i) {
        if (c[i].x < base) base = c[i].x;
        if (c[i].x > last) last = c[i].x;
    }
    const int width = last - base + 1;
    memset(counts, 0, (size_t)(width + 1) * sizeof(int));
    for (int i = 0; i < n; ++i) ++counts[c[i].x - base + 1];
    for (int i = 1; i <= width; ++i) counts[i] += counts[i - 1];
    for (int i = 0; i < n; ++i) r->other[counts[c[i].x - base]++] = c[i];
    dgx_sh_cell_t *t = r->cells;
    const int      k = r->cap;
    r->cells = r->other, r->cap = r->other_cap;
    r->other = t, r->other_cap = k;
    return true;
}

/* an edge of a row: where it is at the top and the bottom of its part in the row, y of 0 to 256 */
typedef struct {
    const dgx_sh_edge_t *e;
    int32_t              ya, yb, xa, xb, lo, hi;
} dgx_sh_part_t;

/* an edge within a band, and where it lies across it: the sum of the x of its ends */
typedef struct {
    int32_t xa, ya, xb, yb, dir;
    int32_t mid;
} dgx_sh_piece_t;

static int dgx_sh_by_y(const void *a, const void *b)
{
    const int32_t ya = *(const int32_t *)a, yb = *(const int32_t *)b;
    return (ya > yb) - (ya < yb);
}

/*
 * The rows of the outline painted. A ring, an ellipse, a rectangle and a
 * wedge go round no point twice, and a row of theirs is counted whole. A row
 * of a polygon is cut into bands where two of its edges cross and where a
 * corner lies, and a row of a line with no corner in it where its edges
 * cross: within such a band every edge goes across it whole in the order it
 * keeps, the windings between edges are whole numbers, and a pixel the
 * outline goes round twice is not counted twice where it meets one it does
 * not go round at all. Other rows of a line, with its many short edges, are
 * counted by the ways of their edges, and a pixel on the edge where the line
 * lies over itself may come out darker. The bands are found from the edges
 * alone, so they are the same wherever the row is drawn.
 */
static esp_err_t dgx_sh_rows(dgx_sh_path_t *path, dgx_sh_out_t *o, int x0, int x1, int y0, int y1)
{
    dgx_sh_row_t row = {.left = x0 - path->ox, .right = x1 - path->ox};
    /* the edges in the order of the rows they begin in, counted into place */
    const int32_t first_row = dgx_sh_floor256(path->ymin), rows = dgx_sh_floor256(path->ymax - 1) - first_row + 1;
    /* the edges of a row, their pieces in a band, the edges begun and all of them in order: one block of memory */
    dgx_sh_part_t *parts  = malloc((size_t)path->n * (sizeof(dgx_sh_part_t) + sizeof(dgx_sh_piece_t) + 2 * sizeof(int)));
    int           *starts = calloc((size_t)rows + 1, sizeof(int));
    if (!parts || !starts) {
        free(starts), free(parts);
        return ESP_ERR_NO_MEM;
    }
    dgx_sh_piece_t *pieces = (dgx_sh_piece_t *)(parts + path->n);
    int            *active = (int *)(pieces + path->n), *order = active + path->n;
    for (int i = 0; i < path->n; ++i) ++starts[dgx_sh_floor256(path->edges[i].y0) - first_row + 1];
    for (int r = 1; r <= rows; ++r) starts[r] += starts[r - 1];
    for (int i = 0; i < path->n; ++i) order[starts[dgx_sh_floor256(path->edges[i].y0) - first_row]++] = i;
    free(starts);
    /* the first and the last pixel drawn, in the units of the edges */
    const int32_t left = row.left * DGX_SH_ONE, past = (row.right + 1) * DGX_SH_ONE;
    int next = 0, na = 0;
    for (int y = y0; y <= y1; ++y) {
        const int32_t top = (int32_t)(y - path->oy) * DGX_SH_ONE, bottom = top + DGX_SH_ONE;
        while (next < path->n && path->edges[order[next]].y0 < bottom) active[na++] = order[next++];
        /* the edges of the row, in the order they came in, whatever row the drawing began at */
        int  np = 0, kept = 0;
        bool corner = false; /* a corner of the outline lies within the row */
        for (int i = 0; i < na; ++i) {
            dgx_sh_edge_t *e = &path->edges[active[i]];
            if (e->y1 <= top) continue;
            active[kept++] = active[i];
            dgx_sh_part_t *p = &parts[np++];
            p->e = e, p->ya = (e->y0 > top ? e->y0 : top) - top, p->yb = (e->y1 < bottom ? e->y1 : bottom) - top;
            /* at the top, where it starts or where the row before left it; at the bottom, where it ends or a row on */
            if (e->y0 < top) {
                if (y == y0) dgx_sh_edge_at(e, top, true);
                p->xa = e->x;
            } else {
                p->xa = e->x0;
            }
            if (e->y1 > bottom) {
                dgx_sh_edge_at(e, bottom, e->y0 >= top);
                p->xb = e->x;
            } else {
                p->xb = e->x1;
            }
            p->lo = p->xa < p->xb ? p->xa : p->xb, p->hi = p->xa < p->xb ? p->xb : p->xa;
            corner = corner || p->ya > 0 || p->yb < DGX_SH_ONE;
        }
        na = kept;
        /* where two edges cross within the row: the bands begin there */
        int32_t splits[DGX_SH_MAX_BANDS + 1];
        int     ns = 0;
        splits[ns++] = 0;
        /*
         * An outline that may go round a point twice, with a few edges in the
         * row: the bands begin where two edges cross, and in a polygon where a
         * corner lies, so that every edge goes across a band whole. A row of a
         * line with a corner in it, or of more edges, is counted by the ways of
         * its edges.
         */
        const bool cut = !path->simple && np <= DGX_SH_CUT_EDGES && (path->corners || !corner);
        if (cut && corner)
            for (int i = 0; i < np; ++i) {
                if (parts[i].ya > 0) splits[ns++] = parts[i].ya;
                if (parts[i].yb < DGX_SH_ONE) splits[ns++] = parts[i].yb;
            }
        for (int i = 0; i < np && ns < DGX_SH_MAX_BANDS && cut; ++i)
            for (int j = i + 1; j < np && ns < DGX_SH_MAX_BANDS; ++j) {
                const dgx_sh_part_t *a = &parts[i], *b = &parts[j];
                if (a->hi < b->lo || b->hi < a->lo) continue;
                const int32_t lo = a->ya > b->ya ? a->ya : b->ya, hi = a->yb < b->yb ? a->yb : b->yb;
                if (hi - lo < 2) continue;
                const int32_t dl = (lo == a->ya ? a->xa : dgx_sh_x_at(a->e, top + lo)) - (lo == b->ya ? b->xa : dgx_sh_x_at(b->e, top + lo));
                const int32_t dh = (hi == a->yb ? a->xb : dgx_sh_x_at(a->e, top + hi)) - (hi == b->yb ? b->xb : dgx_sh_x_at(b->e, top + hi));
                if (!((dl < 0 && dh > 0) || (dl > 0 && dh < 0))) continue;
                /* hi - lo is at most 256; most edges of a row lie near one another */
                const int32_t yc = lo + (dl > -(1 << 22) && dl < 1 << 22 ? (hi - lo) * dl / (dl - dh) : (int32_t)((int64_t)(hi - lo) * dl / (dl - dh)));
                if (yc > lo && yc < hi) splits[ns++] = yc;
            }
        if (ns > 2) qsort(splits + 1, (size_t)(ns - 1), sizeof(int32_t), dgx_sh_by_y);
        splits[ns] = DGX_SH_ONE;
        /* the cells of every band */
        int32_t height[DGX_SH_MAX_BANDS];
        int     nb = 0;
        row.n      = 0;
        for (int s = 0; s < ns; ++s) {
            const int32_t from = splits[s], to = splits[s + 1];
            if (to <= from) continue;
            row.band = nb, height[nb++] = to - from;
            /* an outline that may go round a point twice, where every edge goes across the whole band */
            bool span = !path->simple;
            for (int i = 0; i < np && span; ++i) {
                const dgx_sh_part_t *p = &parts[i];
                if (p->ya < to && p->yb > from && (p->ya > from || p->yb < to)) span = false;
            }
            if (!span) {
                int32_t before = 0; /* the height of the edges left of the pixels drawn */
                for (int i = 0; i < np; ++i) {
                    const dgx_sh_part_t *p  = &parts[i];
                    const int32_t        ya = p->ya > from ? p->ya : from, yb = p->yb < to ? p->yb : to;
                    if (yb <= ya || p->lo >= past) continue;
                    if (p->hi < left) {
                        before += p->e->dir > 0 ? yb - ya : ya - yb;
                        continue;
                    }
                    const int32_t xa = ya == p->ya ? p->xa : dgx_sh_x_at(p->e, top + ya), xb = yb == p->yb ? p->xb : dgx_sh_x_at(p->e, top + yb);
                    if (p->e->dir > 0) dgx_sh_hline(&row, xa, ya, xb, yb);
                    else dgx_sh_hline(&row, xb, yb, xa, ya);
                }
                dgx_sh_cell(&row, row.left - 1, before, 0);
                continue;
            }
            /* the edges of the band in their order across it, which they keep within it */
            int nq = 0;
            for (int i = 0; i < np; ++i) {
                const dgx_sh_part_t *p  = &parts[i];
                const int32_t        ya = p->ya > from ? p->ya : from, yb = p->yb < to ? p->yb : to;
                if (yb <= ya) continue;
                dgx_sh_piece_t q = {.xa = ya == p->ya ? p->xa : dgx_sh_x_at(p->e, top + ya), .ya = ya, .yb = yb, .dir = p->e->dir};
                q.xb             = yb == p->yb ? p->xb : dgx_sh_x_at(p->e, top + yb);
                q.mid            = q.xa + q.xb;
                int j            = nq++;
                while (j > 0 && pieces[j - 1].mid > q.mid) pieces[j] = pieces[j - 1], --j;
                pieces[j] = q;
            }
            /*
             * Where every edge goes across the whole band, the winding between
             * two of them is a whole number. An edge with the outline round both
             * its sides is inside the shape and leaves nothing; the others go
             * into it or out of it, whichever way and however many times the
             * outline goes round, so a pixel the shape covers is counted once.
             * A band where a corner of the outline lies is counted by the ways
             * of the edges themselves.
             */
            int w = 0;
            for (int i = 0; i < nq; ++i) {
                const dgx_sh_piece_t *q  = &pieces[i];
                const int             wl = w;
                w += q->dir;
                if (wl && w) continue;
                const int first = row.n;
                if (!wl) dgx_sh_hline(&row, q->xa, q->ya, q->xb, q->yb);
                else dgx_sh_hline(&row, q->xb, q->yb, q->xa, q->ya);
                /* the cells of an edge that goes left turned round: the edges go left to right, and so do nearly all the cells */
                for (int a = first, b = row.n - 1; a < b; ++a, --b) {
                    const dgx_sh_cell_t c = row.cells[a];
                    row.cells[a] = row.cells[b], row.cells[b] = c;
                }
            }
        }
        if (row.failed || !dgx_sh_sort_cells(&row)) {
            row.failed = true;
            break;
        }
        /* the pixels from left to right: each band's share by the heights so far, a cell's own area at its pixel */
        int32_t acc[DGX_SH_MAX_BANDS] = {0};
        int32_t run                   = 0; /* the share of the pixels between cells */
        int32_t at                    = row.left;
        dgx_sh_row_begin(o, y);
        for (int i = 0; i < row.n;) {
            const int32_t x = row.cells[i].x;
            int           j = i;
            while (j < row.n && row.cells[j].x == x) ++j;
            if (x >= row.left && x > at) dgx_sh_span(o, path->ox + at, x - at, run);
            int32_t own = 0;
            if (nb == 1) {
                int32_t cover = 0, area = 0;
                for (int k = i; k < j; ++k) cover += row.cells[k].cover, area += row.cells[k].area;
                acc[0] += cover;
                own = dgx_sh_cover(acc[0] * 512 - area, DGX_SH_ONE);
                run = dgx_sh_cover(acc[0] * 512, DGX_SH_ONE);
            } else {
                int32_t area[DGX_SH_MAX_BANDS] = {0};
                for (int k = i; k < j; ++k) acc[row.cells[k].band] += row.cells[k].cover, area[row.cells[k].band] += row.cells[k].area;
                run = 0;
                for (int b = 0; b < nb; ++b) own += dgx_sh_cover(acc[b] * 512 - area[b], height[b]), run += dgx_sh_cover(acc[b] * 512, height[b]);
            }
            if (x >= row.left) dgx_sh_span(o, path->ox + x, 1, own), at = x + 1;
            i = j;
        }
        if (at <= row.right) dgx_sh_span(o, path->ox + at, row.right - at + 1, run);
        dgx_sh_flush(o);
    }
    free(parts);
    const bool failed = row.failed;
    free(row.cells), free(row.other), free(row.counts);
    return failed ? ESP_ERR_NO_MEM : ESP_OK;
}

static esp_err_t dgx_sh_paint_check(const dgx_paint_t *paint)
{
    if ((paint->flags & DGX_PAINT_LINEAR) && (paint->flags & DGX_PAINT_RADIAL)) {
        ESP_LOGE(TAG, "a gradient is linear or radial, not both");
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

/* how the paint gets on the screen; dgx_sh_end() follows, unless this fails */
static esp_err_t dgx_sh_begin(dgx_sh_out_t *o, dgx_screen_t *scr, const dgx_paint_t *paint)
{
    *o = (dgx_sh_out_t){
        .scr        = scr,
        .bits       = scr->color_bits,
        .mode       = DGX_SH_RUNS,
        .soft       = (paint->flags & DGX_PAINT_SOFT) != 0,
        .read       = dgx_screen_is_readable(scr),
        .paper_on   = (paint->flags & DGX_PAINT_PAPER) != 0,
        .opacity_on = (paint->flags & DGX_PAINT_OPACITY) != 0,
        .paper      = paint->paper,
        .opacity    = paint->opacity,
        .color      = paint->color,
    };
#ifdef DGX_SHAPE_MEMORY
    if ((o->bits == 16 || o->bits == 8) && dgx_vscreen_is_linear(scr)) {
        o->mode   = o->bits == 16 ? DGX_SH_MEM16 : DGX_SH_MEM8;
        o->memory = ((dgx_vscreen_t *)scr)->v_array;
        o->pitch  = scr->width * (o->bits / 8);
    }
#endif
    if (o->mode == DGX_SH_RUNS && o->bits == 16 && scr->set_area && scr->write_area) {
        const uint32_t row_bytes = (uint32_t)scr->width * 2u;
        o->mode                  = DGX_SH_ROW16;
        o->row = scr->draw_buffer && scr->draw_buffer_len >= row_bytes && !((uintptr_t)scr->draw_buffer & 1u) ? (uint16_t *)scr->draw_buffer : NULL;
        if (!o->row) {
            o->row = o->own_row = heap_caps_malloc(row_bytes, MALLOC_CAP_DMA);
            if (!o->own_row) {
                ESP_LOGE(TAG, "failed to allocate a %u-byte row", (unsigned)row_bytes);
                return ESP_ERR_NO_MEM;
            }
        }
    }
    if (paint->flags & (DGX_PAINT_LINEAR | DGX_PAINT_RADIAL)) {
        const bool dither = (paint->flags & DGX_PAINT_DITHER) && o->bits == 16;
        uint32_t  *lut = o->own_lut = malloc(257 * sizeof(uint32_t) + (dither ? sizeof(dgx_sh_grain_t) : 0));
        if (!lut) {
            free(o->own_row);
            ESP_LOGE(TAG, "failed to allocate a gradient");
            return ESP_ERR_NO_MEM;
        }
        if (dither) {
            o->grain = (dgx_sh_grain_t *)(lut + 257);
            for (uint32_t t = 0; t <= 256; ++t) lut[t] = dgx_sh_mix_fine(paint->color, paint->color2, t);
        } else {
            for (uint32_t t = 0; t <= 256; ++t) lut[t] = dgx_sh_mix256(o->bits, paint->color, paint->color2, t);
        }
        const float vx = (float)(paint->gx[1] - paint->gx[0]), vy = (float)(paint->gy[1] - paint->gy[0]);
        const float len2 = vx * vx + vy * vy;
        o->gx = paint->gx[0], o->gy = paint->gy[0];
        o->radial = (paint->flags & DGX_PAINT_RADIAL) != 0;
        /* a gradient of no length is its end color everywhere */
        if (len2 > 0) o->kx = vx * 256.0f / len2, o->ky = vy * 256.0f / len2, o->kr = 256.0f / sqrtf(len2);
        else o->kx = o->ky = 0, o->kr = 1e30f;
        /* straight down each row is one color, dgx_sh_row_begin(); straight across, in memory, each row is the one above */
        if (o->radial || o->kx != 0) o->lut = lut;
        o->across = o->lut && !o->radial && o->ky == 0 && (o->mode == DGX_SH_MEM16 || o->mode == DGX_SH_MEM8);
        o->whole.y = INT_MIN;
        for (int i = 0; dither && i < 4; ++i) o->grain->whole[i].y = INT_MIN;
    }
    dgx_screen_batch_begin(scr);
    return ESP_OK;
}

/* the pixels x0..x1 of the rows y0..y1 are drawn */
static void dgx_sh_end(dgx_sh_out_t *o, int x0, int x1, int y0, int y1)
{
    dgx_screen_t *scr = o->scr;
    free(o->own_lut);
    if (o->own_row) {
        if (scr->wait) scr->wait(scr);
        free(o->own_row);
    }
    if (o->mode == DGX_SH_MEM16 || o->mode == DGX_SH_MEM8 || o->mode == DGX_SH_ROW16) dgx_screen_touch(scr, x0, x1, y0, y1);
    dgx_screen_batch_end(scr);
}

/* the outline painted on the screen */
static esp_err_t dgx_sh_fill(dgx_screen_t *scr, dgx_sh_path_t *path, const dgx_paint_t *paint)
{
    dgx_sh_close(path);
    if (path->failed) {
        ESP_LOGE(TAG, "failed to allocate the outline");
        return ESP_ERR_NO_MEM;
    }
    if (path->too_far) {
        ESP_LOGE(TAG, "shape reaches past %d pixels", (int)DGX_SH_REACH);
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = dgx_sh_paint_check(paint);
    if (err != ESP_OK || !path->n) return err;
    /* the pixels the outline may touch */
    const int px0 = path->ox + dgx_sh_floor256(path->xmin), px1 = path->ox + dgx_sh_floor256(path->xmax);
    const int py0 = path->oy + dgx_sh_floor256(path->ymin), py1 = path->oy + dgx_sh_floor256(path->ymax - 1);
    if (dgx_clip_misses(scr, px0, px1, py0, py1)) return ESP_OK;
    const int cl = dgx_clip_left(scr), cr = dgx_clip_right(scr), ct = dgx_clip_top(scr), cb = dgx_clip_bottom(scr);
    const int x0 = px0 > cl ? px0 : cl, x1 = px1 < cr - 1 ? px1 : cr - 1;
    const int y0 = py0 > ct ? py0 : ct, y1 = py1 < cb - 1 ? py1 : cb - 1;
    if (x0 > x1 || y0 > y1) return ESP_OK;
    dgx_sh_out_t o;
    err = dgx_sh_begin(&o, scr, paint);
    if (err != ESP_OK) return err;
    err = dgx_sh_rows(path, &o, x0, x1, y0, y1);
    if (err != ESP_OK) ESP_LOGE(TAG, "failed to allocate the cells of a row");
    dgx_sh_end(&o, x0, x1, y0, y1);
    return err;
}

/* how much of the pixel p a side from a to b covers, of 16; b > a, in sixteenths */
static inline int dgx_sh_part_of(int p, int a, int b)
{
    const int from = p * DGX_SUBPIXEL, to = from + DGX_SUBPIXEL;
    return (b < to ? b : to) - (a > from ? a : from);
}

/*
 * A rectangle with no round corners, x, y, w and h in sixteenths: a pixel of
 * it is covered by its share across times its share down, the numbers its
 * outline would give, and there is no outline to build.
 */
static esp_err_t dgx_sh_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, const dgx_paint_t *paint)
{
    const int r = x + w, b = y + h;
    const int px0 = dgx_sh_floor_div(x, DGX_SUBPIXEL), px1 = dgx_sh_floor_div(r - 1, DGX_SUBPIXEL);
    const int py0 = dgx_sh_floor_div(y, DGX_SUBPIXEL), py1 = dgx_sh_floor_div(b - 1, DGX_SUBPIXEL);
    if (dgx_clip_misses(scr, px0, px1, py0, py1)) return ESP_OK;
    const int cl = dgx_clip_left(scr), cr = dgx_clip_right(scr), ct = dgx_clip_top(scr), cb = dgx_clip_bottom(scr);
    const int x0 = px0 > cl ? px0 : cl, x1 = px1 < cr - 1 ? px1 : cr - 1;
    const int y0 = py0 > ct ? py0 : ct, y1 = py1 < cb - 1 ? py1 : cb - 1;
    const int left = dgx_sh_part_of(px0, x, r), right = dgx_sh_part_of(px1, x, r);
    if (!(paint->flags & (DGX_PAINT_SOFT | DGX_PAINT_OPACITY | DGX_PAINT_LINEAR | DGX_PAINT_RADIAL))) {
        /* hard and of one color: the pixels covered by a half or more, the first row, the whole ones and the last one */
        for (int row = y0; row <= y1;) {
            const int down = dgx_sh_part_of(row, y, b);
            const int last = down < DGX_SUBPIXEL ? row : (b >= (y1 + 1) * DGX_SUBPIXEL ? y1 : y1 - 1);
            int       from = px0 + (left * down < 128), to = px1 - (right * down < 128);
            if (from < x0) from = x0;
            if (to > x1) to = x1;
            if (from <= to && DGX_SUBPIXEL * down >= 128) dgx_fill_rectangle(scr, from, row, to - from + 1, last - row + 1, paint->color);
            row = last + 1;
        }
        return ESP_OK;
    }
    dgx_sh_out_t    o;
    const esp_err_t err = dgx_sh_begin(&o, scr, paint);
    if (err != ESP_OK) return err;
    for (int row = y0; row <= y1; ++row) {
        const int down = dgx_sh_part_of(row, y, b);
        int       from = x0, to = x1;
        dgx_sh_row_begin(&o, row);
        if (from == px0) dgx_sh_span(&o, from++, 1, left * down);
        const bool end = to == px1 && px1 > px0;
        if (end) --to;
        if (from <= to) dgx_sh_span(&o, from, to - from + 1, DGX_SUBPIXEL * down);
        if (end) dgx_sh_span(&o, px1, 1, right * down);
        dgx_sh_flush(&o);
    }
    dgx_sh_end(&o, x0, x1, y0, y1);
    return ESP_OK;
}

/* ----------------------------------------------------------------- shapes */

/* a place in sixteenths: its whole pixel, and what is left of it in pixels */
static inline int dgx_sh_pixel_of(int v)
{
    return dgx_sh_floor_div(v, DGX_SUBPIXEL);
}

static inline float dgx_sh_from(int v, int o)
{
    return (float)(v - o * DGX_SUBPIXEL) / DGX_SUBPIXEL;
}

esp_err_t dgx_fill_ring_with(dgx_screen_t *scr, const dgx_ring_t *ring)
{
    if (!scr || !ring) return ESP_ERR_INVALID_ARG;
    if (ring->r_outer <= 0 || ring->r_inner < 0 || ring->r_inner >= ring->r_outer) return ESP_OK;
    float a = ring->from, b = ring->to;
    if (!(a == a) || !(b == b) || a == b) return ESP_OK;
    if (a > b) {
        const float t = a;
        a = b, b = t;
    }
    const int ox = dgx_sh_pixel_of(ring->x), oy = dgx_sh_pixel_of(ring->y);
    const float cx = dgx_sh_from(ring->x, ox), cy = dgx_sh_from(ring->y, oy);
    const float ro = (float)ring->r_outer / DGX_SUBPIXEL, ri = (float)ring->r_inner / DGX_SUBPIXEL;
    dgx_sh_path_t p;
    dgx_sh_path_init(&p, scr, ox, oy);
    /* round ends that come near each other across the gap of a ring may overlap */
    p.simple = !ring->round || (360.0f - (b - a)) * (float)(M_PI / 180.0) * (ro + ri) * 0.5f > ro - ri + 1.0f;
    if (b - a >= 360.0f) {
        dgx_sh_circle(&p, cx, cy, ro, 1.0f);
        if (ri > 0) dgx_sh_circle(&p, cx, cy, ri, -1.0f);
    } else {
        /* the angles of the screen go clockwise, y down: those of a ring the other way */
        const float A = -a * (float)(M_PI / 180.0), B = -b * (float)(M_PI / 180.0), PI = (float)M_PI;
        const float ax = cosf(A), ay = sinf(A), bx = cosf(B), by = sinf(B);
        dgx_sh_arc_v(&p, cx, cy, ro, ax, ay, bx, by, B - A, true);
        if (ring->round) {
            const float hw = (ro - ri) * 0.5f, rm = (ro + ri) * 0.5f;
            dgx_sh_arc_v(&p, cx + rm * bx, cy + rm * by, hw, bx, by, -bx, -by, -PI, false);
            if (ri > 0) dgx_sh_arc_v(&p, cx, cy, ri, bx, by, ax, ay, A - B, false);
            else dgx_sh_point(&p, cx, cy);
            dgx_sh_arc_v(&p, cx + rm * ax, cy + rm * ay, hw, -ax, -ay, ax, ay, -PI, false);
        } else if (ri > 0) {
            dgx_sh_arc_v(&p, cx, cy, ri, bx, by, ax, ay, A - B, true);
        } else {
            dgx_sh_point(&p, cx, cy);
        }
        dgx_sh_close(&p);
    }
    const esp_err_t err = dgx_sh_fill(scr, &p, &ring->paint);
    dgx_sh_path_free(&p);
    return err;
}

esp_err_t dgx_draw_wedge_with(dgx_screen_t *scr, const dgx_wedge_t *wedge)
{
    if (!scr || !wedge) return ESP_ERR_INVALID_ARG;
    if (wedge->width[0] < 0 || wedge->width[1] < 0 || (wedge->width[0] == 0 && wedge->width[1] == 0)) return ESP_OK;
    const int ox = dgx_sh_pixel_of(wedge->x[0]), oy = dgx_sh_pixel_of(wedge->y[0]);
    const float x1 = dgx_sh_from(wedge->x[0], ox), y1 = dgx_sh_from(wedge->y[0], oy);
    const float x2 = dgx_sh_from(wedge->x[1], ox), y2 = dgx_sh_from(wedge->y[1], oy);
    const float r1 = (float)wedge->width[0] / (2 * DGX_SUBPIXEL), r2 = (float)wedge->width[1] / (2 * DGX_SUBPIXEL);
    const float dx = x2 - x1, dy = y2 - y1, len = sqrtf(dx * dx + dy * dy);
    dgx_sh_path_t p;
    dgx_sh_path_init(&p, scr, ox, oy);
    p.simple = true;
    if (wedge->round) {
        if (len <= fabsf(r1 - r2) || len < 1e-6f) {
            /* one end within the other: the larger disc */
            if (r1 >= r2) dgx_sh_circle(&p, x1, y1, r1, 1.0f);
            else dgx_sh_circle(&p, x2, y2, r2, 1.0f);
        } else {
            /* the lines that touch both discs, at the angle al either side of the way */
            const float ux = dx / len, uy = dy / len, c = (r1 - r2) / len, sn = sqrtf(1 - c * c), al = acosf(c), PI = (float)M_PI;
            const float px = ux * c - uy * sn, py = ux * sn + uy * c, mx = ux * c + uy * sn, my = -ux * sn + uy * c;
            dgx_sh_arc_v(&p, x2, y2, r2, px, py, mx, my, -2 * al, true);
            dgx_sh_arc_v(&p, x1, y1, r1, mx, my, px, py, 2 * al - 2 * PI, true);
            dgx_sh_close(&p);
        }
    } else if (len >= 1e-6f) {
        const float nx = -dy / len, ny = dx / len;
        dgx_sh_point(&p, x1 + nx * r1, y1 + ny * r1);
        dgx_sh_point(&p, x2 + nx * r2, y2 + ny * r2);
        dgx_sh_point(&p, x2 - nx * r2, y2 - ny * r2);
        dgx_sh_point(&p, x1 - nx * r1, y1 - ny * r1);
        dgx_sh_close(&p);
    }
    const esp_err_t err = dgx_sh_fill(scr, &p, &wedge->paint);
    dgx_sh_path_free(&p);
    return err;
}

esp_err_t dgx_fill_ellipse_with(dgx_screen_t *scr, const dgx_ellipse_t *e)
{
    if (!scr || !e) return ESP_ERR_INVALID_ARG;
    if (e->rx <= 0 || e->ry <= 0) return ESP_OK;
    const int ox = dgx_sh_pixel_of(e->x), oy = dgx_sh_pixel_of(e->y);
    const float cx = dgx_sh_from(e->x, ox), cy = dgx_sh_from(e->y, oy);
    const float rx = (float)e->rx / DGX_SUBPIXEL, ry = (float)e->ry / DGX_SUBPIXEL;
    dgx_sh_path_t p;
    dgx_sh_path_init(&p, scr, ox, oy);
    p.simple = true;
    /* the points of a circle of the larger radius, its axes scaled */
    float       rr;
    const float r = rx > ry ? rx : ry;
    const int   k = dgx_sh_chords(&p, r, (float)(2 * M_PI), &rr);
    const float sx = rx * rr / r, sy = ry * rr / r, d = (float)(2 * M_PI) / (float)k, c = cosf(d), sn = sinf(d);
    float       vx = 1, vy = 0;
    for (int i = 0; i < k; ++i) {
        if (i && !(i & 15)) {
            vx = cosf(d * (float)i), vy = sinf(d * (float)i);
        } else if (i) {
            const float t = vx * c - vy * sn;
            vy = vx * sn + vy * c, vx = t;
        }
        dgx_sh_point(&p, cx + sx * vx, cy + sy * vy);
    }
    const esp_err_t err = dgx_sh_fill(scr, &p, &e->paint);
    dgx_sh_path_free(&p);
    return err;
}

esp_err_t dgx_fill_round_rectangle_with(dgx_screen_t *scr, const dgx_round_rectangle_t *rect)
{
    if (!scr || !rect) return ESP_ERR_INVALID_ARG;
    if (rect->w <= 0 || rect->h <= 0) return ESP_OK;
    int r = rect->r < 0 ? 0 : rect->r;
    if (r > rect->w / 2) r = rect->w / 2;
    if (r > rect->h / 2) r = rect->h / 2;
    if (!r) {
        if (rect->w > (int)DGX_SH_REACH * DGX_SUBPIXEL || rect->h > (int)DGX_SH_REACH * DGX_SUBPIXEL) {
            ESP_LOGE(TAG, "shape reaches past %d pixels", (int)DGX_SH_REACH);
            return ESP_ERR_INVALID_ARG;
        }
        const esp_err_t err = dgx_sh_paint_check(&rect->paint);
        return err != ESP_OK ? err : dgx_sh_rectangle(scr, rect->x, rect->y, rect->w, rect->h, &rect->paint);
    }
    const int ox = dgx_sh_pixel_of(rect->x), oy = dgx_sh_pixel_of(rect->y);
    dgx_sh_path_t p;
    dgx_sh_path_init(&p, scr, ox, oy);
    p.simple      = true;
    const float x = dgx_sh_from(rect->x, ox), y = dgx_sh_from(rect->y, oy);
    const float w = (float)rect->w / DGX_SUBPIXEL, h = (float)rect->h / DGX_SUBPIXEL, R = (float)r / DGX_SUBPIXEL;
    const float Q = (float)(M_PI / 2);
    dgx_sh_arc_v(&p, x + w - R, y + R, R, 0, -1, 1, 0, Q, true);
    dgx_sh_arc_v(&p, x + w - R, y + h - R, R, 1, 0, 0, 1, Q, true);
    dgx_sh_arc_v(&p, x + R, y + h - R, R, 0, 1, -1, 0, Q, true);
    dgx_sh_arc_v(&p, x + R, y + R, R, -1, 0, 0, -1, Q, true);
    const esp_err_t err = dgx_sh_fill(scr, &p, &rect->paint);
    dgx_sh_path_free(&p);
    return err;
}

esp_err_t dgx_fill_polygon_with(dgx_screen_t *scr, const dgx_polygon_t *polygon)
{
    if (!scr || !polygon) return ESP_ERR_INVALID_ARG;
    if (!polygon->points || polygon->count < 1) {
        ESP_LOGE(TAG, "polygon has no points");
        return ESP_ERR_INVALID_ARG;
    }
    const dgx_point_2d_t *pt = polygon->points;
    const int             ox = dgx_sh_pixel_of(pt[0].x), oy = dgx_sh_pixel_of(pt[0].y);
    dgx_sh_path_t         p;
    dgx_sh_path_init(&p, scr, ox, oy);
    p.corners = true;
    for (int i = 0; i < polygon->count; ++i)
        dgx_sh_point_i(&p, (pt[i].x - ox * DGX_SUBPIXEL) * (DGX_SH_ONE / DGX_SUBPIXEL), (pt[i].y - oy * DGX_SUBPIXEL) * (DGX_SH_ONE / DGX_SUBPIXEL));
    const esp_err_t err = dgx_sh_fill(scr, &p, &polygon->paint);
    dgx_sh_path_free(&p);
    return err;
}

/* ------------------------------------------------------------ the polyline */

typedef struct {
    float x, y;
} dgx_sh_pt_t;

typedef struct {
    dgx_sh_pt_t *p;
    int          n, cap;
    bool         failed;
} dgx_sh_pts_t;

/* the next point of the way, unless it is where the one before is */
static void dgx_sh_pts_add(dgx_sh_pts_t *s, float x, float y)
{
    if (s->failed) return;
    if (s->n && fabsf(s->p[s->n - 1].x - x) < 1.0f / 512 && fabsf(s->p[s->n - 1].y - y) < 1.0f / 512) return;
    if (s->n == s->cap) {
        const int    cap = s->cap ? s->cap * 2 : 64;
        dgx_sh_pt_t *p   = realloc(s->p, (size_t)cap * sizeof(*p));
        if (!p) {
            s->failed = true;
            return;
        }
        s->p = p, s->cap = cap;
    }
    s->p[s->n++] = (dgx_sh_pt_t){x, y};
}

/* the rows a line has to reach to be drawn, in pixels of the outline, its half width and a pixel to spare counted in */
typedef struct {
    float top, bottom;
} dgx_sh_reach_t;

static inline bool dgx_sh_reaches(const dgx_sh_reach_t *reach, float ya, float yb)
{
    return (ya >= reach->top || yb >= reach->top) && (ya <= reach->bottom || yb <= reach->bottom);
}

/* the first of the points i..n of a curve of n chords, whose y goes from b0 to b3 and never back, that is past y */
static int dgx_sh_first_past(float b0, float b1, float b2, float b3, int i, int n, float y)
{
    int past = n + 1;
    while (i < past) {
        const int   k = (i + past) / 2;
        const float t = (float)k / (float)n, u = 1 - t, at = u * u * (u * b0 + 3 * t * b1) + t * t * (3 * u * b2 + t * b3);
        if (b3 >= b0 ? at >= y : at <= y) past = k;
        else i = k + 1;
    }
    return past;
}

/*
 * A cubic Bezier curve from b0, already on the way, cut into chords within the
 * tolerance. With `reach`, given for a curve whose y never turns back, the
 * points past the rows drawn are left out but for those next to the points
 * kept and to the ends: they give the joints there their directions.
 */
static void dgx_sh_cubic(dgx_sh_pts_t *s, dgx_sh_pt_t b0, dgx_sh_pt_t b1, dgx_sh_pt_t b2, dgx_sh_pt_t b3, const dgx_sh_reach_t *reach)
{
    const float ax = b0.x - 2 * b1.x + b2.x, ay = b0.y - 2 * b1.y + b2.y;
    const float bx = b1.x - 2 * b2.x + b3.x, by = b1.y - 2 * b2.y + b3.y;
    const float la = sqrtf(ax * ax + ay * ay), lb = sqrtf(bx * bx + by * by), l = la > lb ? la : lb;
    /* a chord of the n ones is off the curve by at most 3 l / (4 n^2) */
    int n = (int)ceilf(sqrtf(0.75f * l / DGX_SH_TOLERANCE));
    if (n < 1) n = 1;
    if (n > 1024) n = 1024;
    int first = 0, last = n;
    if (reach && n > 8) {
        const bool down = b3.y >= b0.y;
        const int  in   = dgx_sh_first_past(b0.y, b1.y, b2.y, b3.y, 0, n, down ? reach->top : reach->bottom);
        first           = in - 2;
        last            = dgx_sh_first_past(b0.y, b1.y, b2.y, b3.y, in, n, down ? reach->bottom : reach->top) + 1;
    }
    for (int i = 1; i <= n; ++i) {
        if (i > 1 && i < n - 1 && (i < first || i > last)) i = i < first && first < n - 1 ? first : n - 1;
        const float t = (float)i / (float)n, u = 1 - t;
        const float k0 = u * u * u, k1 = 3 * u * u * t, k2 = 3 * u * t * t, k3 = t * t * t;
        dgx_sh_pts_add(s, k0 * b0.x + k1 * b1.x + k2 * b2.x + k3 * b3.x, k0 * b0.y + k1 * b1.y + k2 * b2.y + k3 * b3.y);
    }
}

/* the control point of a centripetal Catmull-Rom piece from p1 toward p2, with p0 before p1 */
static dgx_sh_pt_t dgx_sh_catmull(dgx_sh_pt_t p0, dgx_sh_pt_t p1, dgx_sh_pt_t p2)
{
    const float d1 = sqrtf(sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y)));
    const float d2 = sqrtf(sqrtf((p2.x - p1.x) * (p2.x - p1.x) + (p2.y - p1.y) * (p2.y - p1.y)));
    if (d1 < 1e-6f || d2 < 1e-6f) return (dgx_sh_pt_t){p1.x + (p2.x - p1.x) / 3, p1.y + (p2.y - p1.y) / 3};
    const float a = d1 * d1, b = d2 * d2, c = 2 * a + 3 * d1 * d2 + b, den = 3 * d1 * (d1 + d2);
    return (dgx_sh_pt_t){(a * p2.x - b * p0.x + c * p1.x) / den, (a * p2.y - b * p0.y + c * p1.y) / den};
}

static float dgx_sh_sign(float v)
{
    return (float)((v > 0) - (v < 0));
}

/*
 * The slope of the curve at the point i by Steffen: between two points the
 * curve keeps within them.
 */
static float dgx_sh_slope(const dgx_sh_pt_t *q, int i)
{
    const float h0 = q[i].x - q[i - 1].x, h1 = q[i + 1].x - q[i].x;
    const float s0 = (q[i].y - q[i - 1].y) / h0, s1 = (q[i + 1].y - q[i].y) / h1;
    const float pp = (s0 * h1 + s1 * h0) / (h0 + h1);
    float       lo = fabsf(s0) < fabsf(s1) ? fabsf(s0) : fabsf(s1);
    if (0.5f * fabsf(pp) < lo) lo = 0.5f * fabsf(pp);
    return (dgx_sh_sign(s0) + dgx_sh_sign(s1)) * lo;
}

/* the slope at the point e, an end, next to the point j of the slope `next`: of a parabola through it, kept on the side of the slope of its piece */
static float dgx_sh_end_slope(const dgx_sh_pt_t *q, int e, int j, float next)
{
    const int   a = e < j ? e : j, b = e < j ? j : e;
    const float sl = (q[b].y - q[a].y) / (q[b].x - q[a].x), t = (3 * sl - next) * 0.5f;
    if (dgx_sh_sign(t) != dgx_sh_sign(sl)) return 0;
    return fabsf(t) > 3 * fabsf(sl) ? 3 * sl : t;
}

/* the piece of the curve from the point i on may be left a straight one: its chords are not so short that a point of the way is lost among them */
static inline bool dgx_sh_plain(const dgx_sh_pt_t *q, int i)
{
    const float k = 500.0f * (q[i + 1].x - q[i].x) - 1;
    return k > 0 && 72.0f * fabsf(q[i + 1].y - q[i].y) < k * k;
}

/*
 * The way of a polyline as points: its own, or a curve through them cut into
 * chords. A piece of a monotone curve keeps between the rows of its ends, so
 * one that does not reach the rows drawn, nor do the pieces beside it, is left
 * a straight one: nothing of it is seen, and the pieces that are seen, with
 * the joints at their ends, stay the same numbers.
 */
static esp_err_t dgx_sh_way(const dgx_polyline_t *l, int ox, int oy, const dgx_sh_reach_t *reach, dgx_sh_pts_t *s)
{
    const dgx_point_2d_t *pt = l->points;
    const int             m  = l->count;
    if (l->way == DGX_POLYLINE_MONOTONE) {
        if (l->closed) {
            ESP_LOGE(TAG, "monotone curve cannot be closed");
            return ESP_ERR_INVALID_ARG;
        }
        for (int i = 1; i < m; ++i)
            if (pt[i].x <= pt[i - 1].x) {
                ESP_LOGE(TAG, "monotone curve takes points whose x grows");
                return ESP_ERR_INVALID_ARG;
            }
    }
    if (l->way == DGX_POLYLINE_STRAIGHT || m < 3) {
        for (int i = 0; i < m; ++i) dgx_sh_pts_add(s, dgx_sh_from(pt[i].x, ox), dgx_sh_from(pt[i].y, oy));
        return ESP_OK;
    }
    dgx_sh_pt_t *q = malloc((size_t)m * sizeof(*q));
    if (!q) return ESP_ERR_NO_MEM;
    for (int i = 0; i < m; ++i) q[i] = (dgx_sh_pt_t){dgx_sh_from(pt[i].x, ox), dgx_sh_from(pt[i].y, oy)};
    dgx_sh_pts_add(s, q[0].x, q[0].y);
    if (l->way == DGX_POLYLINE_MONOTONE) {
        float slope = 0;
        bool  known = false; /* the slope at the point i is */
        for (int i = 0; i < m - 1; ++i) {
            const int first = i > 0 ? i - 1 : 0, last = i + 2 < m ? i + 2 : m - 1;
            const bool plain = dgx_sh_plain(q, i);
            bool      near = !plain;
            for (int k = first; k < last && !near; ++k) near = dgx_sh_reaches(reach, q[k].y, q[k + 1].y);
            if (!near) {
                dgx_sh_pts_add(s, q[i + 1].x, q[i + 1].y);
                known = false;
                continue;
            }
            const float next = i + 2 < m ? dgx_sh_slope(q, i + 1) : 0;
            if (!known) slope = i ? dgx_sh_slope(q, i) : dgx_sh_end_slope(q, 0, 1, next);
            const float end = i + 2 < m ? next : dgx_sh_end_slope(q, m - 1, m - 2, slope);
            const float h   = (q[i + 1].x - q[i].x) / 3;
            dgx_sh_cubic(s, q[i], (dgx_sh_pt_t){q[i].x + h, q[i].y + slope * h}, (dgx_sh_pt_t){q[i + 1].x - h, q[i + 1].y - end * h}, q[i + 1],
                         plain ? reach : NULL);
            slope = end, known = true;
        }
    } else {
        const int pieces = l->closed ? m : m - 1;
        for (int i = 0; i < pieces; ++i) {
            const dgx_sh_pt_t p1 = q[i], p2 = q[(i + 1) % m];
            /* past the ends of an open line, the point across the end from its neighbour */
            const dgx_sh_pt_t p0 = l->closed || i > 0 ? q[(i + m - 1) % m] : (dgx_sh_pt_t){2 * p1.x - p2.x, 2 * p1.y - p2.y};
            const dgx_sh_pt_t p3 = l->closed || i + 2 < m ? q[(i + 2) % m] : (dgx_sh_pt_t){2 * p2.x - p1.x, 2 * p2.y - p1.y};
            dgx_sh_cubic(s, p1, dgx_sh_catmull(p0, p1, p2), dgx_sh_catmull(p3, p2, p1), p2, NULL);
        }
    }
    free(q);
    return ESP_OK;
}

/* a piece of the way: its direction, of length 1, and its length; `near`: it reaches the rows drawn */
typedef struct {
    float dx, dy, len;
    bool  near;
} dgx_sh_dir_t;

/*
 * One side of a line of the half width hw along the points of the way, the
 * way round when `back`: the line moved left of the way, with round joints
 * where the side is outside a turn and cut at the meeting of the two sides
 * where it is inside, or through the point of the way where the pieces are
 * too short for that. Closed, the joint at the first point too, and the
 * contour closed; open, the round end after the last point. The pieces of
 * the way are given once for both sides; a joint that turns by no more than
 * a chord takes no angle. What a side has along a piece keeps within the rows
 * of the piece and the half width past them, so the joints between pieces
 * that do not reach the rows drawn are left out; the points before and after
 * them lie on one side of those rows, and so does the edge that joins them.
 * So does a joint past them, and it is not rounded.
 */
static void dgx_sh_side(dgx_sh_path_t *p, const dgx_sh_pt_t *pts, const dgx_sh_dir_t *dirs, int m, const dgx_sh_reach_t *reach, bool back, bool closed,
                        float hw, float cos_step)
{
    const int segments = closed ? m : m - 1;
#define Q(i) pts[back ? m - 1 - (i) : (i)]
    /* the piece k of the way as this side goes: the piece m - 2 - k turned round, going back, and after them the one that closes the way */
#define PIECE(k) (back && (k) <= m - 2 ? m - 2 - (k) : (k))
    for (int k = closed ? 0 : 1; k <= (closed ? m - 1 : m - 2); ++k) {
        const int         k1 = k ? k - 1 : segments - 1;
        const dgx_sh_dir_t *before = &dirs[PIECE(k1)], *after = &dirs[PIECE(k)];
        if (!before->near && !after->near) continue;
        const float       way = back ? -1.0f : 1.0f;
        const float       d1x = way * before->dx, d1y = way * before->dy, d2x = way * after->dx, d2y = way * after->dy;
        const float       n1x = -d1y, n1y = d1x, n2x = -d2y, n2y = d2x;
        const dgx_sh_pt_t v = Q(k);
        if (!closed && k == 1 && before->near) dgx_sh_point(p, Q(0).x + n1x * hw, Q(0).y + n1y * hw);
        const float cross = d1x * d2y - d1y * d2x, dot = d1x * d2x + d1y * d2y;
        if (cross <= 0) {
            /* outside the turn: round, from one side to the other, the way the line turns; a turn of a chord or less, straight */
            if (dot >= cos_step || (reach && !dgx_sh_reaches(reach, v.y, v.y))) {
                dgx_sh_point(p, v.x + n1x * hw, v.y + n1y * hw);
                dgx_sh_point(p, v.x + n2x * hw, v.y + n2y * hw);
            } else {
                const float turn = cross == 0 ? -(float)M_PI : atan2f(cross, dot);
                dgx_sh_arc_v(p, v.x, v.y, hw, n1x, n1y, n2x, n2y, turn, true);
            }
        } else {
            /* inside: the sides meet hw tan(turn / 2) before the point, if both pieces are twice as long */
            const float trim = 1 + dot > 1e-3f ? hw * cross / (1 + dot) : 1e30f;
            if (trim <= 0.5f * before->len && trim <= 0.5f * after->len) {
                const float k2 = hw / (1 + dot);
                dgx_sh_point(p, v.x + (n1x + n2x) * k2, v.y + (n1y + n2y) * k2);
            } else {
                dgx_sh_point(p, v.x + n1x * hw, v.y + n1y * hw);
                dgx_sh_point(p, v.x, v.y);
                dgx_sh_point(p, v.x + n2x * hw, v.y + n2y * hw);
            }
        }
    }
    if (closed) {
        dgx_sh_close(p);
    } else if (dirs[PIECE(segments - 1)].near) {
        const dgx_sh_pt_t a = Q(segments - 1), b = Q(segments);
        const float       way = back ? -1.0f : 1.0f, dx = way * dirs[PIECE(segments - 1)].dx, dy = way * dirs[PIECE(segments - 1)].dy;
        if (segments == 1) dgx_sh_point(p, a.x - dy * hw, a.y + dx * hw);
        dgx_sh_point(p, b.x - dy * hw, b.y + dx * hw);
        /* the round end: from this side to the other round the end of the way */
        dgx_sh_arc_v(p, b.x, b.y, hw, -dy, dx, dy, -dx, -(float)M_PI, false);
    }
#undef Q
#undef PIECE
}

/* a line along the points of its way, which the caller frees */
static esp_err_t dgx_sh_line(dgx_screen_t *scr, const dgx_polyline_t *l, dgx_sh_pts_t *s, const dgx_sh_reach_t *reach, int ox, int oy)
{
    bool closed = l->closed;
    /* a closed way that ends where it began: the last point is the first */
    if (closed && s->n > 1 && fabsf(s->p[s->n - 1].x - s->p[0].x) < 1.0f / 512 && fabsf(s->p[s->n - 1].y - s->p[0].y) < 1.0f / 512) --s->n;
    if (s->n < 3) closed = false;
    const float   hw = (float)l->width / (2 * DGX_SUBPIXEL);
    dgx_sh_path_t p;
    dgx_sh_path_init(&p, scr, ox, oy);
    if (s->n == 1) {
        dgx_sh_circle(&p, s->p[0].x, s->p[0].y, hw, 1.0f);
    } else {
        /* the pieces of the way, and the cosine of the largest turn a joint of one chord takes */
        const int     segments = closed ? s->n : s->n - 1;
        dgx_sh_dir_t *dirs     = malloc((size_t)segments * sizeof(*dirs));
        if (!dirs) {
            ESP_LOGE(TAG, "failed to allocate the way of a polyline");
            return ESP_ERR_NO_MEM;
        }
        /* a line that reaches too far is refused wherever it is drawn: all of it is looked at */
        const float limit = DGX_SH_REACH - 2 - 2 * hw;
        bool        all = hw > DGX_SH_REACH / 4, any = false;
        /* the points of a line are no further than 2 * 2048 pixels apart, and only a curve that is not monotone goes past them */
        for (int i = 0; i < s->n && !all && l->way == DGX_POLYLINE_SMOOTH; ++i) all = !(fabsf(s->p[i].x) < limit && fabsf(s->p[i].y) < limit);
        for (int i = 0; i < segments; ++i) {
            dirs[i].near = all || dgx_sh_reaches(reach, s->p[i].y, s->p[i + 1 < s->n ? i + 1 : 0].y);
            any          = any || dirs[i].near;
        }
        if (!any) {
            free(dirs);
            return dgx_sh_paint_check(&l->paint);
        }
        for (int i = 0; i < segments; ++i) {
            /* a joint takes the pieces at both its sides */
            if (!dirs[i].near && !dirs[i ? i - 1 : segments - 1].near && !dirs[i + 1 < segments ? i + 1 : 0].near) continue;
            const dgx_sh_pt_t a = s->p[i], b = s->p[i + 1 < s->n ? i + 1 : 0];
            const float       dx = b.x - a.x, dy = b.y - a.y, len = dgx_sh_sqrt(dx * dx + dy * dy), k = 1.0f / len;
            dirs[i].dx = dx * k, dirs[i].dy = dy * k, dirs[i].len = len;
        }
        float rr;
        dgx_sh_chords(&p, hw, 1, &rr);
        const float cos_step = hw <= DGX_SH_TOLERANCE ? -1.0f : cosf(p.chord_step);
        /* open, one contour: along the left side, round the end, back along the other side, round the start */
        dgx_sh_side(&p, s->p, dirs, s->n, all ? NULL : reach, false, closed, hw, cos_step);
        dgx_sh_side(&p, s->p, dirs, s->n, all ? NULL : reach, true, closed, hw, cos_step);
        dgx_sh_close(&p);
        free(dirs);
    }
    const esp_err_t err = dgx_sh_fill(scr, &p, &l->paint);
    dgx_sh_path_free(&p);
    return err;
}

esp_err_t dgx_draw_polyline_with(dgx_screen_t *scr, const dgx_polyline_t *l)
{
    if (!scr || !l) return ESP_ERR_INVALID_ARG;
    if (!l->points || l->count < 1 || l->width < 1) {
        ESP_LOGE(TAG, "polyline takes points and a width");
        return ESP_ERR_INVALID_ARG;
    }
    const int            ox = dgx_sh_pixel_of(l->points[0].x), oy = dgx_sh_pixel_of(l->points[0].y);
    const float          past  = (float)l->width / (2 * DGX_SUBPIXEL) + 1;
    const dgx_sh_reach_t reach = {(float)(dgx_clip_top(scr) - oy) - past, (float)(dgx_clip_bottom(scr) - oy) + past};
    dgx_sh_pts_t         s     = {0};
    esp_err_t            err   = dgx_sh_way(l, ox, oy, &reach, &s);
    if (err == ESP_OK && s.failed) err = ESP_ERR_NO_MEM;
    if (err == ESP_ERR_NO_MEM) ESP_LOGE(TAG, "failed to allocate the way of a polyline");
    if (err == ESP_OK) err = dgx_sh_line(scr, l, &s, &reach, ox, oy);
    free(s.p);
    return err;
}

/*
 * Built with -O2 whatever the program takes: with -Og a chart takes a sixth
 * longer.
 */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("O2")
#endif

/* ------------------------------------------------- a line over its columns */

/*
 * A line through points whose x grows, a line of a chart, needs no outline: it
 * meets a column of pixels in one stretch, its width and its round joints
 * counted in. Where the stretch begins and ends is found at four places of
 * every pixel, and a pixel takes the area between the two sides over it. The
 * sides are found for all of a strip of columns whatever the clip leaves of
 * it, so a pixel does not depend on the clip, and one the line lies over twice
 * is counted once.
 */
#define DGX_CO_ROWS 16                          /* rows painted at a time */
#define DGX_CO_FINE 4                           /* places of a pixel */
#define DGX_CO_STEP (DGX_SH_ONE / DGX_CO_FINE)  /* from one to the next, 1/256 of a pixel */
#define DGX_CO_PART 128                         /* the area of a pixel between two places */
#define DGX_CO_ROUND 64                         /* the widest half of a line whose joints are looked up, 1/16 of a pixel */
#define DGX_CO_OFF 8.0f                         /* a side goes on past a joint this far off at most, 1/256 of a pixel */
#define DGX_CO_TOLERANCE 16.0f                  /* how far a chord of a curve may lie from it, 1/256 of a pixel */
#define DGX_CO_CHORD 128.0f                     /* the shortest chord along x: between shorter ones there are no places */

/* the sides of a line over the columns drawn; INT32_MAX and INT32_MIN where it is not */
typedef struct {
    int     n;          /* the places, both ends of the columns among them */
    bool    cut;        /* its ends are cut upright, at the places `from` and `to`, 1/256 of a pixel */
    int32_t from, to;
    int32_t top[DGX_SHAPE_COLUMNS * DGX_CO_FINE + 1], bottom[DGX_SHAPE_COLUMNS * DGX_CO_FINE + 1];
} dgx_co_t;

static inline int32_t dgx_co_ceil(float v)
{
    const int32_t i = (int32_t)v;
    return i + (v > (float)i);
}

static inline int32_t dgx_co_floor(float v)
{
    const int32_t i = (int32_t)v;
    return i - (v < (float)i);
}

/* the upper or the lower side of a piece, a straight line of the slope m through (x, y), from xa to xb */
static void dgx_co_side(dgx_co_t *g, float x, float y, float m, float xa, float xb, bool upper)
{
    int32_t a = dgx_co_ceil(xa * (1.0f / DGX_CO_STEP)), b = dgx_co_floor(xb * (1.0f / DGX_CO_STEP));
    if (a < 0) a = 0;
    if (b > g->n - 1) b = g->n - 1;
    if (a > b) return;
    const float at = y + ((float)(a * DGX_CO_STEP) - x) * m, by = m * (DGX_CO_STEP * 256.0f);
    int32_t     v  = (int32_t)(at * 256.0f);
    const int32_t step = by > 1e9f ? 1000000000 : by < -1e9f ? -1000000000 : (int32_t)by;
    int32_t      *side = (upper ? g->top : g->bottom) + a;
    if (upper)
        for (int32_t i = b - a;; ++side, v += step) {
            if (v >> 8 < *side) *side = v >> 8;
            if (--i < 0) break;
        }
    else
        for (int32_t i = b - a;; ++side, v += step) {
            if (v >> 8 > *side) *side = v >> 8;
            if (--i < 0) break;
        }
}

/* half the height of a round joint at each 1/16 of a pixel from its middle */
typedef struct {
    int     hw; /* -1: too wide for the table */
    int32_t h[DGX_CO_ROUND + 1];
} dgx_co_round_t;

static void dgx_co_round(dgx_co_round_t *t, int width)
{
    t->hw = width / 2;
    if (t->hw > DGX_CO_ROUND) {
        t->hw = -1;
        return;
    }
    for (int i = 0; i <= t->hw; ++i) t->h[i] = (int32_t)(dgx_sh_sqrt((float)(width * width - 4 * i * i)) * (DGX_SH_ONE / (2.0f * DGX_SUBPIXEL)));
}

/* a round joint or end; the points of a line stand on 1/16 of a pixel, as the places do, and those between them of a curve nearly */
static void dgx_co_disc(dgx_co_t *g, const dgx_co_round_t *t, float x, float y, float hw)
{
    const int32_t yy = (int32_t)y;
    if (t->hw >= 0) {
        const int32_t at = dgx_co_floor(x + 8) >> 4, step = DGX_CO_STEP / 16;
        int32_t       a = at - t->hw + step - 1 >= 0 ? (at - t->hw + step - 1) / step : 0, b = at + t->hw >= 0 ? (at + t->hw) / step : -1;
        if (b > g->n - 1) b = g->n - 1;
        for (int32_t d = a * step - at; a <= b; ++a, d += step) {
            const int32_t h = t->h[d < 0 ? -d : d];
            if (yy - h < g->top[a]) g->top[a] = yy - h;
            if (yy + h > g->bottom[a]) g->bottom[a] = yy + h;
        }
        return;
    }
    int32_t a = dgx_co_ceil((x - hw) * (1.0f / DGX_CO_STEP)), b = dgx_co_floor((x + hw) * (1.0f / DGX_CO_STEP));
    if (a < 0) a = 0;
    if (b > g->n - 1) b = g->n - 1;
    for (; a <= b; ++a) {
        const float   d = (float)(a * DGX_CO_STEP) - x;
        const int32_t h = (int32_t)dgx_sh_sqrt(hw * hw - d * d);
        if (yy - h < g->top[a]) g->top[a] = yy - h;
        if (yy + h > g->bottom[a]) g->bottom[a] = yy + h;
    }
}

/* what lies under the line from ya to yb, `whole` wide between them, added to the rows painted: a part of a row, and all of the rows from one on */
static void dgx_co_under(int32_t *part, int32_t *from, int rows, int32_t ya, int32_t yb, int32_t whole)
{
    if (ya > yb) {
        const int32_t t = ya;
        ya = yb, yb = t;
    }
    const int32_t ra = ya >> 8, rb = yb >> 8;
    if (rb < 0) {
        from[0] += whole;
        return;
    }
    if (ra >= rows) return;
    if (ra == rb) {
        part[ra] += whole - whole * (ya + yb - 512 * ra) / 512;
        from[ra + 1] += whole;
        return;
    }
    /* only a side between two places climbs, so `whole` is a whole part here; no product is past DGX_CO_PART * 65536 */
    const int32_t q = DGX_CO_PART * 65536 / (yb - ya);
    const int32_t w = whole < 0 ? -1 : 1;
    int32_t       r = ra < 0 ? 0 : ra, x = r == ra ? 0 : ((256 * r - ya) * q) >> 16;
    for (; r <= rb && r < rows; ++r) {
        const int32_t e = r == rb ? DGX_CO_PART : ((256 * (r + 1) - ya) * q) >> 16;
        const int32_t t = r == ra ? ya - 256 * r : 0, u = r == rb ? yb - 256 * r : 256;
        part[r] += w * (x + (((e - x) * (512 - t - u)) >> 9));
        x = e;
    }
    if (rb < rows) from[rb + 1] += whole;
}

/* four weights at once */
typedef uint32_t __attribute__((may_alias)) dgx_co_four_t;

/* the weights painted, a row at a time; the rows sa..sb-1 are of the weight `full` from side to side */
static void dgx_co_put(dgx_sh_out_t *o, const uint8_t *w, int x, int y, int from, int cols, int r0, int r1, int sa, int sb, uint32_t full)
{
    const bool plain = o->mode == DGX_SH_MEM16 && !o->lut && !o->paper_on && !o->grain;
    for (int r = r0; r <= r1; ++r) {
        const uint8_t *row = w + r * DGX_SHAPE_COLUMNS;
        dgx_sh_row_begin(o, y + r);
        if (r >= sa && r < sb) {
            dgx_sh_span_of(o, x + from, cols - from, full);
            dgx_sh_flush(o);
            continue;
        }
        uint16_t *to = plain ? (uint16_t *)(o->memory + o->y * o->pitch) + x : NULL;
        for (int c = 0; c < cols;) {
            if (!(c & 3) && !*(const dgx_co_four_t *)(row + c)) {
                c += 4;
                continue;
            }
            const uint32_t v = row[c];
            if (v) {
                if (plain) to[c] = v == 32u ? dgx_sh_swap(o->color) : dgx_sh_swap(dgx_alpha_mix16(dgx_sh_swap(to[c]), (uint16_t)o->color, v));
                else dgx_sh_put(o, x + c, dgx_sh_color(o, x + c), v);
            }
            ++c;
        }
        dgx_sh_flush(o);
    }
}

/* a piece of the line from (x, y) to x1, its slope, how far above and below it its sides lie, and how far along x they are moved */
typedef struct {
    float x, y, x1, m, v, off;
} dgx_co_piece_t;

static void dgx_co_piece(dgx_co_t *g, const dgx_co_piece_t *p, float next_off, bool link)
{
    /* a line that goes on nearly the same way has no joint: its side is taken on to where the next one begins */
    const float up = link && next_off > p->off ? next_off : p->off, down = link && next_off < p->off ? next_off : p->off;
    dgx_co_side(g, p->x, p->y - p->v, p->m, p->x + p->off, p->x1 + up, true);
    dgx_co_side(g, p->x, p->y + p->v, p->m, p->x - p->off, p->x1 - down, false);
}

/* the line as its points come */
typedef struct {
    dgx_co_t             *g;
    const dgx_co_round_t *round; /* NULL: the line has no width and no joints */
    float                 hw, right, x, y;
    bool                  have;
    dgx_co_piece_t        p;
} dgx_co_line_t;

static void dgx_co_to(dgx_co_line_t *l, float x1, float y1)
{
    const float x = l->x, y = l->y, hw = l->hw;
    l->x = x1, l->y = y1;
    if (x1 + hw < 0 || x - hw > l->right) return; /* does not reach the columns */
    const float          m = (y1 - y) / (x1 - x), v = dgx_sh_sqrt(1.0f + m * m), k = 1.0f / v; /* the length of the piece by its width; its cosine */
    const dgx_co_piece_t q = {.x = x, .y = y, .x1 = x1, .m = m, .v = hw * v, .off = hw * m * k};
    bool                 link = false;
    if (l->have) {
        /* the cosine of the turn from 1, by the steeper side: how far off the side taken on would come */
        const float pv = l->p.v > q.v ? l->p.v : q.v;
        link           = !l->round || (1.0f - hw * k * (1.0f + l->p.m * m) / l->p.v) * pv <= DGX_CO_OFF;
        dgx_co_piece(l->g, &l->p, q.off, link);
    }
    if (!link && l->round) dgx_co_disc(l->g, l->round, x, y, hw);
    l->p = q, l->have = true;
}

static void dgx_co_end(dgx_co_line_t *l)
{
    if (l->have) dgx_co_piece(l->g, &l->p, 0, false);
    if (l->round) dgx_co_disc(l->g, l->round, l->x, l->y, l->hw);
}

static inline int32_t dgx_co_in_row(int32_t v)
{
    return v < 0 ? 0 : v > DGX_SH_ONE ? DGX_SH_ONE : v;
}

/* how much of a row, whose lower edge is `under`, lies under a side: of 8 * 256 */
static inline int32_t dgx_co_row(const int32_t *s, int32_t under)
{
    return dgx_co_in_row(under - s[0]) + 2 * (dgx_co_in_row(under - s[1]) + dgx_co_in_row(under - s[2]) + dgx_co_in_row(under - s[3])) + dgx_co_in_row(under - s[4]);
}

/* the middle row of a side over a pixel */
static inline int32_t dgx_co_mean(const int32_t *s)
{
    return (s[0] + 2 * (s[1] + s[2] + s[3]) + s[4]) >> 3;
}

/* the columns x0..x1 of the rows y0..y1 painted; the places begin at the column l, the sides are counted from the row oy */
static void dgx_co_paint(dgx_sh_out_t *o, const dgx_co_t *g, int l, int oy, int x0, int x1, int y0, int y1)
{
    uint32_t block[DGX_CO_ROWS * DGX_SHAPE_COLUMNS / 4];
    uint8_t      *w    = (uint8_t *)block;
    const uint8_t full = (uint8_t)dgx_sh_weight(o, 256);
    /* the rows every column is covered in whole: under a line nearly all */
    int32_t tm = INT32_MIN, bm = INT32_MAX;
    for (int i = (x0 - l) * DGX_CO_FINE, e = (x1 - l + 1) * DGX_CO_FINE; i <= e; ++i) {
        if (g->top[i] > tm) tm = g->top[i];
        if (g->bottom[i] < bm) bm = g->bottom[i];
    }
    const int wa = bm > tm ? oy + dgx_sh_floor256(tm + 255) : 0, wb = bm > tm ? oy + dgx_sh_floor256(bm) : 0;
    for (int y = y0; y <= y1; y += DGX_CO_ROWS) {
        const int     rows = y1 - y + 1 < DGX_CO_ROWS ? y1 - y + 1 : DGX_CO_ROWS;
        const int32_t up = (int32_t)(y - oy) * DGX_SH_ONE, high = rows * DGX_SH_ONE;
        int           first = rows, last = -1;
        const int     sa = wa <= y ? 0 : wa - y < rows ? wa - y : rows, sb = wb - y < sa ? sa : wb - y < rows ? wb - y : rows; /* sa..sb-1 */
        memset(block, 0, sizeof(block));
        for (int c = x0 - l; c <= x1 - l; ++c) {
            const int32_t *t = g->top + c * DGX_CO_FINE, *b = g->bottom + c * DGX_CO_FINE;
            int32_t        lo = t[0], th = t[0], bl = b[0], hi = b[0];
            for (int i = 1; i <= DGX_CO_FINE; ++i) {
                const int32_t ti = t[i], bi = b[i];
                lo = ti < lo ? ti : lo, th = ti > th ? ti : th;
                bl = bi < bl ? bi : bl, hi = bi > hi ? bi : hi;
            }
            if (lo >= hi) continue;
            lo -= up, hi -= up;
            if (lo >= high || hi <= 0) continue;
            if (th != INT32_MAX && (th - up) >> 8 == lo >> 8 && (bl - up) >> 8 == hi >> 8) {
                /* each side within one row: nearly every column of a line that does not climb */
                const int     rt = lo >> 8, rb = hi >> 8;
                const int32_t at = dgx_co_mean(t) - up - rt * 256, ab = dgx_co_mean(b) - up - rb * 256;
                uint8_t      *to = w + c;
                if (rt == rb) {
                    if (rt >= 0 && rt < rows) to[rt * DGX_SHAPE_COLUMNS] = (uint8_t)dgx_sh_weight(o, ab - at);
                } else {
                    if (rt >= 0) to[rt * DGX_SHAPE_COLUMNS] = (uint8_t)dgx_sh_weight(o, 256 - at);
                    if (rb < rows) to[rb * DGX_SHAPE_COLUMNS] = (uint8_t)dgx_sh_weight(o, ab);
                    const int e = rb < rows ? rb : rows;
                    int       r = rt < 0 ? 0 : rt + 1;
                    if (sa < sb) {
                        for (; r < sa; ++r) to[r * DGX_SHAPE_COLUMNS] = full;
                        r = sb;
                    }
                    for (; r < e; ++r) to[r * DGX_SHAPE_COLUMNS] = full;
                }
                if (rt < first) first = rt < 0 ? 0 : rt;
                if (rb > last) last = rb < rows ? rb : rows - 1;
                continue;
            }
            if (th != INT32_MAX && th - up - lo <= 2 * DGX_SH_ONE && hi - (bl - up) <= 2 * DGX_SH_ONE) {
                /* sides that do not climb much: the share of a row under each from its places, evenly */
                const int rt = lo >> 8, rl = (th - up) >> 8, rm = (bl - up) >> 8, rb = hi >> 8;
                int       r = rt < 0 ? 0 : rt;
                const int e = rb < rows ? rb : rows - 1;
                uint8_t  *to = w + c;
                if (r < first) first = r;
                if (e > last) last = e;
                for (; r <= e; ++r) {
                    if (r > rl && r < rm) {
                        to[r * DGX_SHAPE_COLUMNS] = full;
                        continue;
                    }
                    const int32_t under = up + (r + 1) * DGX_SH_ONE;
                    int32_t       a = r > rl ? DGX_SH_ONE * 8 : dgx_co_row(t, under);
                    if (r >= rm) a -= dgx_co_row(b, under);
                    to[r * DGX_SHAPE_COLUMNS] = (uint8_t)dgx_sh_weight(o, a >> 3);
                }
                continue;
            }
            int32_t part[DGX_CO_ROWS] = {0}, from[DGX_CO_ROWS + 1] = {0};
            for (int i = 0; i < DGX_CO_FINE; ++i) {
                int32_t ta = t[i], tb = t[i + 1], ba = b[i], bb = b[i + 1], whole = DGX_CO_PART;
                if (ta == INT32_MAX && tb == INT32_MAX) continue;
                if (g->cut && (ta == INT32_MAX || tb == INT32_MAX)) {
                    /* cut upright between the two: as wide as it is there */
                    const int32_t at = (c * DGX_CO_FINE + i) * DGX_CO_STEP;
                    whole            = (ta == INT32_MAX ? at + DGX_CO_STEP - g->from : g->to - at) * DGX_CO_PART / DGX_CO_STEP;
                    if (ta == INT32_MAX) ta = tb, ba = bb;
                    else tb = ta, bb = ba;
                } else if (ta == INT32_MAX) {
                    ta = ba = (tb + bb) / 2; /* a round end between the two: it closes there */
                } else if (tb == INT32_MAX) {
                    tb = bb = (ta + ba) / 2;
                }
                dgx_co_under(part, from, rows, ta - up, tb - up, whole);
                dgx_co_under(part, from, rows, ba - up, bb - up, -whole);
            }
            const int r0 = lo < 0 ? 0 : lo >> 8, r1 = hi >= high ? rows - 1 : hi >> 8;
            int32_t   sum = 0;
            for (int r = 0; r <= r1; ++r) {
                sum += from[r];
                if (r < r0 || (r >= sa && r < sb)) continue;
                int32_t a = (sum + part[r]) / (DGX_CO_PART * DGX_CO_FINE / 256);
                w[r * DGX_SHAPE_COLUMNS + c] = (uint8_t)dgx_sh_weight(o, a < 0 ? 0 : a > 256 ? 256 : a);
            }
            if (r0 < first) first = r0;
            if (r1 > last) last = r1;
        }
        dgx_co_put(o, w, l, y, x0 - l, x1 - l + 1, first, last, sa, sb, full);
    }
}

/* a piece of a monotone curve in chords, from the slope m0 to m1; its control points stand at the thirds of x, so its y is a cubic of x */
static void dgx_co_curve(dgx_co_line_t *l, float x1, float y1, float m0, float m1)
{
    const float x0 = l->x, y0 = l->y, h = x1 - x0, dy = y1 - y0;
    if (x1 + l->hw < 0 || x0 - l->hw > l->right) {
        l->x = x1, l->y = y1;
        return;
    }
    /* y = y0 + t (c1 + t (c2 + t c3)) */
    const float c1 = m0 * h, c3 = c1 + m1 * h - 2 * dy, c2 = dy - c1 - c3;
    const float a = fabsf(c2), b = fabsf(c2 + 3 * c3), bend = a > b ? a : b; /* a chord of n lies off the curve by at most bend / (4 n^2) */
    int         n = (int)(dgx_sh_sqrt(bend * (0.25f / DGX_CO_TOLERANCE))) + 1;
    const int   most = (int)(h * (1.0f / DGX_CO_CHORD)) + 1; /* chords shorter than that are lost between the places */
    if (n > most) n = most;
    const float k = 1.0f / (float)n;
    for (int i = 1; i < n; ++i) {
        const float t = (float)i * k;
        dgx_co_to(l, x0 + h * t, y0 + t * (c1 + t * (c2 + t * c3)));
    }
    dgx_co_to(l, x1, y1);
}

/* the sides of the area between a line of no width and the row b */
static void dgx_co_area(dgx_co_t *g, int32_t b)
{
    for (int i = 0; i < g->n; ++i) {
        const int32_t t = g->top[i];
        if (t == INT32_MAX) continue;
        if (t > b) g->top[i] = b, g->bottom[i] = t;
        else g->bottom[i] = b;
    }
}

/* the points of the line as they come */
static void dgx_co_way(dgx_co_line_t *way, const dgx_polyline_t *line, float sx, float sy)
{
    const dgx_point_2d_t *pt = line->points;
    const int             n  = line->count;
    const float           k  = (float)DGX_SH_ONE / DGX_SUBPIXEL;
#define AT(i) ((dgx_sh_pt_t){((float)pt[i].x - sx) * k, ((float)pt[i].y - sy) * k})
    way->x = AT(0).x, way->y = AT(0).y;
    if (line->way != DGX_POLYLINE_MONOTONE || n < 3) {
        for (int i = 1; i < n; ++i) dgx_co_to(way, AT(i).x, AT(i).y);
        return;
    }
    dgx_sh_pt_t q[3] = {AT(0), AT(1), AT(2)}; /* the point the slope is asked at, and those beside it */
    float       next = dgx_sh_slope(q, 1), slope = dgx_sh_end_slope(q, 0, 1, next);
    for (int i = 1; i < n; ++i) {
        dgx_co_curve(way, AT(i).x, AT(i).y, slope, next);
        slope = next;
        if (i + 2 < n) q[0] = q[1], q[1] = q[2], q[2] = AT(i + 2), next = dgx_sh_slope(q, 1);
        else next = dgx_sh_end_slope(q, 2, 1, slope);
    }
#undef AT
}

esp_err_t dgx_shape_columns(dgx_screen_t *scr, const dgx_polyline_t *line, const dgx_paint_t *under, int base, int oy, int l, int r)
{
    const dgx_point_2d_t *pt = line->points;
    const int             n  = line->count;
    if (n < 2) under = NULL;
    esp_err_t err = under ? dgx_sh_paint_check(under) : ESP_OK;
    if (err == ESP_OK) err = dgx_sh_paint_check(&line->paint);
    const int x0 = l > dgx_clip_left(scr) ? l : dgx_clip_left(scr), x1 = r < dgx_clip_right(scr) - 1 ? r : dgx_clip_right(scr) - 1;
    if (err != ESP_OK || x0 > x1) return err;
    /* the rows it may touch */
    int lo = pt[0].y, hi = pt[0].y;
    for (int i = 1; i < n; ++i) {
        if (pt[i].y < lo) lo = pt[i].y;
        if (pt[i].y > hi) hi = pt[i].y;
    }
    if (under) lo = base < lo ? base : lo, hi = base > hi ? base : hi;
    int y0 = dgx_sh_pixel_of(lo - line->width / 2 - 1), y1 = dgx_sh_pixel_of(hi + line->width / 2 + 1);
    if (y0 < dgx_clip_top(scr)) y0 = dgx_clip_top(scr);
    if (y1 > dgx_clip_bottom(scr) - 1) y1 = dgx_clip_bottom(scr) - 1;
    if (y0 > y1) return ESP_OK;
    const float    k = (float)DGX_SH_ONE / DGX_SUBPIXEL, sx = (float)(l * DGX_SUBPIXEL), sy = (float)(oy * DGX_SUBPIXEL);
    dgx_co_t       g;
    dgx_co_round_t round;
    dgx_co_round(&round, line->width);
    g.n    = (r - l + 1) * DGX_CO_FINE + 1;
    g.from = (pt[0].x - l * DGX_SUBPIXEL) * (DGX_SH_ONE / DGX_SUBPIXEL), g.to = (pt[n - 1].x - l * DGX_SUBPIXEL) * (DGX_SH_ONE / DGX_SUBPIXEL);
    /* the area first, then the line over it */
    for (int pass = under ? 0 : 1; pass < 2; ++pass) {
        for (int i = 0; i < g.n; ++i) g.top[i] = INT32_MAX, g.bottom[i] = INT32_MIN;
        dgx_co_line_t way = {.g = &g, .round = pass ? &round : NULL, .hw = pass ? (float)line->width * k * 0.5f : 0, .right = (float)((g.n - 1) * DGX_CO_STEP)};
        g.cut             = !pass;
        dgx_co_way(&way, line, sx, sy);
        dgx_co_end(&way);
        if (!pass) dgx_co_area(&g, (base - oy * DGX_SUBPIXEL) * (DGX_SH_ONE / DGX_SUBPIXEL));
        dgx_sh_out_t o;
        err = dgx_sh_begin(&o, scr, pass ? &line->paint : under);
        if (err != ESP_OK) return err;
        dgx_co_paint(&o, &g, l, oy, x0, x1, y0, y1);
        dgx_sh_end(&o, x0, x1, y0, y1);
    }
    return ESP_OK;
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

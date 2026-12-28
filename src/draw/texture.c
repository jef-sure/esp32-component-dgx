#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_bits.h"
#include "dgx_pixels.h"
#include "dgx_draw.h"
#include "dgx_lut.h"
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

/* Reading texels straight from the buffer needs vscreen.c, which is optional in the component build. */
#if !defined(ESP_PLATFORM) || defined(CONFIG_DGX_ENABLE_VSCREEN)
#define DGX_TEXTURE_VSCREEN_FAST_PATH 1
#endif

static const char TAG[] = "DGX TEXTURE";

/* 16.16 fixed point */
#define DGX_FP_ONE         65536
#define DGX_FP_FLOOR(v)    ((int)((v) >> 16))
#define DGX_FP_ROUND(v)    ((int)(((v) + DGX_FP_ONE / 2) >> 16))
#define DGX_FP_FROM_INT(v) ((int32_t)(v) * DGX_FP_ONE)

/*
 * How the sides of a quad turn at its corners. A convex quad turns the same
 * way at every corner, and with four corners turning one way the sides
 * cannot go round twice. A quad whose sides cross turns both ways, and so
 * does one that bends inward: DGX_TEXTURE_BENT. A corner given twice, or on
 * the line of its neighbours, does not turn: DGX_TEXTURE_FLAT, a triangle or
 * less.
 */
enum { DGX_TEXTURE_CONVEX, DGX_TEXTURE_FLAT, DGX_TEXTURE_BENT };

static int dgx_texture_turns(const int x[4], const int y[4])
{
    bool left = false, right = false, flat = false;
    for (int i = 0; i < 4; ++i) {
        const int     j = (i + 1) & 3, k = (i + 2) & 3;
        const int64_t turn = (int64_t)(x[j] - x[i]) * (y[k] - y[j]) - (int64_t)(y[j] - y[i]) * (x[k] - x[j]);
        left |= turn > 0, right |= turn < 0, flat |= turn == 0;
    }
    return left && right ? DGX_TEXTURE_BENT : flat ? DGX_TEXTURE_FLAT : DGX_TEXTURE_CONVEX;
}

typedef struct {
    dgx_point_2d_t p; /* on the screen */
    dgx_point_2d_t s; /* in the texture */
} dgx_texture_vertex_t;

/* One side of the quad walked down the scanlines. */
typedef struct {
    int32_t x, u, v;
    int32_t dx, du, dv;
} dgx_texture_edge_t;

typedef struct {
    dgx_screen_t  *dst;
    dgx_screen_t  *src;
    uint8_t       *row;      /* one packed scanline in the destination format */
    const uint8_t *texels;   /* 16-bit linear texture: direct access, else NULL */
    int            left, top, right, bottom; /* texture region, inclusive */
    uint32_t       pixel_bits;               /* bits one pixel takes in write_area() data */
    int            y_last;                   /* last scanline that can be drawn */
    /* window left open by the previous span: the next scanline continues it when its x range is the same */
    int            win_x0, win_x1, win_y;
} dgx_texture_ctx_t;

static int32_t dgx_texture_slope(int from, int to, int steps)
{
    return (int32_t)(((int64_t)(to - from) * DGX_FP_ONE) / steps);
}

/* Where a vertex sits inside its scanline, in half rows: the top of the quad, the bottom, or a row center. */
static inline int dgx_texture_vertex_half(int y, int y_start, int y_end)
{
    return y == y_start ? 0 : (y == y_end ? 2 : 1);
}

/*
 * Set the edge a -> b up for scanline y_first. The screen x runs from vertex
 * to vertex. Texture coordinates are sampled at the scanline center, with the
 * quad covering the texture region from its first texel to the far side of
 * its last one, so that every texel gets an equal share of the rows.
 */
static void dgx_texture_edge_init(dgx_texture_edge_t *e, const dgx_texture_vertex_t *a, const dgx_texture_vertex_t *b, int y_first,
                                  int y_start, int y_end)
{
    int dy = b->p.y - a->p.y;
    e->x   = DGX_FP_FROM_INT(a->p.x);
    e->u   = DGX_FP_FROM_INT(a->s.x);
    e->v   = DGX_FP_FROM_INT(a->s.y);
    e->dx = e->du = e->dv = 0;
    if (dy <= 0) return;
    int half_a = dgx_texture_vertex_half(a->p.y, y_start, y_end);
    int half_b = dgx_texture_vertex_half(b->p.y, y_start, y_end);
    int length = 2 * dy + half_b - half_a;          /* edge length in half rows */
    int offset = 2 * (y_first - a->p.y) + 1 - half_a; /* from a to the center of y_first */
    e->dx      = dgx_texture_slope(a->p.x, b->p.x, dy);
    e->x += e->dx * (y_first - a->p.y);
    int64_t span_u = (int64_t)(b->s.x - a->s.x) * DGX_FP_ONE;
    int64_t span_v = (int64_t)(b->s.y - a->s.y) * DGX_FP_ONE;
    e->du          = (int32_t)(span_u * 2 / length);
    e->dv          = (int32_t)(span_v * 2 / length);
    e->u += (int32_t)(span_u * offset / length);
    e->v += (int32_t)(span_v * offset / length);
}

static inline void dgx_texture_edge_step(dgx_texture_edge_t *e)
{
    e->x += e->dx;
    e->u += e->du;
    e->v += e->dv;
}

static void dgx_texture_span(dgx_texture_ctx_t *ctx, int y, const dgx_texture_edge_t *a, const dgx_texture_edge_t *b)
{
    dgx_screen_t *dst = ctx->dst;
    const int     cl = dgx_clip_left(dst), cr = dgx_clip_right(dst);
    if (y < dgx_clip_top(dst) || y >= dgx_clip_bottom(dst)) return;
    int x0 = DGX_FP_ROUND(a->x);
    int x1 = DGX_FP_ROUND(b->x);
    if (x1 < x0) {
        const dgx_texture_edge_t *t = a;
        a                           = b;
        b                           = t;
        int tx                      = x0;
        x0                          = x1;
        x1                          = tx;
    }
    if (x1 < cl || x0 >= cr) return;

    /* sample at pixel centers: the span covers the texture from a's coordinate to b's */
    int     pixels = x1 - x0 + 1;
    int32_t du     = (int32_t)(((int64_t)b->u - a->u) / pixels);
    int32_t dv     = (int32_t)(((int64_t)b->v - a->v) / pixels);
    int32_t u      = a->u + du / 2;
    int32_t v      = a->v + dv / 2;
    if (x0 < cl) {
        u  = (int32_t)(u + (int64_t)du * (cl - x0));
        v  = (int32_t)(v + (int64_t)dv * (cl - x0));
        x0 = cl;
    }
    if (x1 >= cr) x1 = cr - 1;
    int count = x1 - x0 + 1;

    /* the previous scanline may still be on its way to the panel from this buffer */
    if (dst->wait) dst->wait(dst);
    uint8_t *lp = ctx->row;
    if (ctx->texels) {
        const int pitch = ctx->src->width * 2;
        for (int i = 0; i < count; ++i) {
            int tx = DGX_FP_FLOOR(u);
            int ty = DGX_FP_FLOOR(v);
            if (tx < ctx->left) tx = ctx->left;
            else if (tx > ctx->right) tx = ctx->right;
            if (ty < ctx->top) ty = ctx->top;
            else if (ty > ctx->bottom) ty = ctx->bottom;
            const uint8_t *texel = ctx->texels + ty * pitch + tx * 2;
            *lp++                = texel[0];
            *lp++                = texel[1];
            u += du;
            v += dv;
        }
    } else {
        /* packed depths (1, 4, 12 bits) are written with read-modify-write */
        memset(lp, 0, dgx_color_points_to_bytes(dst->color_bits, (uint32_t)count));
        for (int i = 0; i < count; ++i) {
            int tx = DGX_FP_FLOOR(u);
            int ty = DGX_FP_FLOOR(v);
            if (tx < ctx->left) tx = ctx->left;
            else if (tx > ctx->right) tx = ctx->right;
            if (ty < ctx->top) ty = ctx->top;
            else if (ty > ctx->bottom) ty = ctx->bottom;
            lp = dgx_fill_buf_value(dst->color_bits, lp, i, ctx->src->get_pixel(ctx->src, tx, ty));
            u += du;
            v += dv;
        }
    }
    if (y != ctx->win_y || x0 != ctx->win_x0 || x1 != ctx->win_x1) {
        dst->set_area(dst, (uint16_t)x0, (uint16_t)x1, (uint16_t)y, (uint16_t)ctx->y_last);
        ctx->win_x0 = x0;
        ctx->win_x1 = x1;
    }
    /*
     * Pixels that share bytes may end a row inside a byte, and the next row cannot go on from there: it opens
     * a window of its own. A display behind a bus takes whole bytes, and 12-bit pixels go to one: an odd count
     * of them goes with the rest of its last byte, half a pixel that is never finished, or a bus that sends the
     * bits as they are counted cuts the last pixel short. A screen in memory takes no pixel of that half.
     */
    uint32_t lenbits = (uint32_t)count * ctx->pixel_bits;
    if (lenbits % 8u) {
        if (ctx->pixel_bits == 12u) lenbits += 4u;
        ctx->win_y = INT32_MIN;
    } else {
        ctx->win_y = y + 1;
    }
    dst->write_area(dst, ctx->row, lenbits);
}

esp_err_t dgx_draw_texture_quad(dgx_screen_t *scr, const dgx_point_2d_t quad[4], dgx_screen_t *texture, int tx, int ty, int tw, int th)
{
    if (!scr || !quad || !texture) return ESP_ERR_INVALID_ARG;
    if (tw <= 0 || th <= 0) return ESP_OK;
    /* a display behind a bus has a get_pixel() that gives 0: it is not read */
    if (!scr->set_area || !scr->write_area || !dgx_screen_is_readable(texture)) return ESP_ERR_NOT_SUPPORTED;
    if (scr->color_bits != texture->color_bits) {
        ESP_LOGE(TAG, "texture color bits %d != screen %d", texture->color_bits, scr->color_bits);
        return ESP_ERR_INVALID_ARG;
    }
    if (dgx_color_points_to_bytes(scr->color_bits, 1) == 0) return ESP_ERR_NOT_SUPPORTED; /* unsupported depth */
    if (tx < 0 || ty < 0 || tw > texture->width - tx || th > texture->height - ty) {
        ESP_LOGE(TAG, "texture region %d,%d %dx%d is outside the %dx%d texture", tx, ty, tw, th, texture->width, texture->height);
        return ESP_ERR_INVALID_ARG;
    }
    /* 16.16 fixed point: a texture coordinate of 32768 and more does not fit */
    if (tx + tw > INT16_MAX || ty + th > INT16_MAX) {
        ESP_LOGE(TAG, "texture region is too large for 16.16 fixed point");
        return ESP_ERR_INVALID_ARG;
    }
    {
        int cx[4], cy[4];
        for (int i = 0; i < 4; ++i) cx[i] = quad[i].x, cy[i] = quad[i].y;
        if (dgx_texture_turns(cx, cy) == DGX_TEXTURE_BENT) {
            ESP_LOGE(TAG, "the quad is not convex: its sides cross or it bends inward");
            return ESP_ERR_INVALID_ARG;
        }
    }

    /* quad[] follows the texture region corners: top-left, top-right, bottom-right, bottom-left */
    dgx_texture_vertex_t vertices[4];
    int                  top = 0;
    for (int i = 0; i < 4; ++i) {
        vertices[i].p   = quad[i];
        vertices[i].s.x = (int16_t)(i == 1 || i == 2 ? tx + tw : tx); /* far side of the last texel */
        vertices[i].s.y = (int16_t)(i >= 2 ? ty + th : ty);
        if (quad[i].y < quad[top].y || (quad[i].y == quad[top].y && quad[i].x < quad[top].x)) top = i;
    }
    int y_start = quad[top].y;
    int y_end   = y_start;
    int x_min = quad[0].x, x_max = quad[0].x;
    for (int i = 0; i < 4; ++i) {
        if (quad[i].y > y_end) y_end = quad[i].y;
        if (quad[i].x < x_min) x_min = quad[i].x;
        if (quad[i].x > x_max) x_max = quad[i].x;
    }
    if (dgx_clip_misses(scr, x_min, x_max, y_start, y_end)) return ESP_OK;
    /* nor a slope of 32768 pixels and more a row */
    if (x_max - x_min > INT16_MAX) {
        ESP_LOGE(TAG, "quad is too large for 16.16 fixed point");
        return ESP_ERR_INVALID_ARG;
    }

    dgx_texture_ctx_t ctx = {
        .dst        = scr,
        .src        = texture,
        .left       = tx,
        .top        = ty,
        .right      = tx + tw - 1,
        .bottom     = ty + th - 1,
        .pixel_bits = scr->color_bits == 18 ? 24u : scr->color_bits,
        .y_last     = y_end < dgx_clip_bottom(scr) ? y_end : dgx_clip_bottom(scr) - 1,
        .win_y      = INT32_MIN,
    };
#ifdef DGX_TEXTURE_VSCREEN_FAST_PATH
    if (texture->color_bits == 16 && dgx_vscreen_is_linear(texture)) {
        ctx.texels = ((dgx_vscreen_t *)texture)->v_array;
    }
#endif
    /* A panel sends its bus buffer by DMA; a screen without one gets a scanline for the duration of the call. */
    uint32_t row_bytes = dgx_color_points_to_bytes(scr->color_bits, (uint32_t)scr->width);
    ctx.row            = scr->draw_buffer && scr->draw_buffer_len >= row_bytes ? scr->draw_buffer : NULL;
    uint8_t *own_row   = NULL;
    if (!ctx.row) {
        ctx.row = own_row = heap_caps_malloc(row_bytes, MALLOC_CAP_DMA);
        if (!own_row) {
            ESP_LOGE(TAG, "failed to allocate a %u-byte scanline", (unsigned)row_bytes);
            return ESP_ERR_NO_MEM;
        }
    }

#define DGX_QUAD_NEXT(i) (((i) + 1) & 3)
#define DGX_QUAD_PREV(i) (((i) + 3) & 3)
    dgx_texture_edge_t e_prev, e_next;
    dgx_screen_batch_begin(scr);
    if (y_start == y_end) {
        /* a single scanline: from the leftmost vertex to the rightmost one, through the middle of the region */
        int i_min = 0, i_max = 0;
        for (int i = 1; i < 4; ++i) {
            if (quad[i].x < quad[i_min].x) i_min = i;
            if (quad[i].x > quad[i_max].x) i_max = i;
        }
        dgx_texture_edge_init(&e_prev, &vertices[i_min], &vertices[i_min], y_start, y_start, y_end);
        dgx_texture_edge_init(&e_next, &vertices[i_max], &vertices[i_max], y_start, y_start, y_end);
        e_prev.v = e_next.v = DGX_FP_FROM_INT(ty) + DGX_FP_FROM_INT(th) / 2;
        /* and a single pixel through the middle of its columns too */
        if (quad[i_min].x == quad[i_max].x) e_prev.u = e_next.u = DGX_FP_FROM_INT(tx) + DGX_FP_FROM_INT(tw) / 2;
        dgx_texture_span(&ctx, y_start, &e_prev, &e_next);
    } else {
        /* Two chains run from the top vertex to the bottom one, around both sides of the quad. */
        int v_prev = DGX_QUAD_PREV(top);
        int v_next = DGX_QUAD_NEXT(top);
        int from_prev = top, from_next = top;
        /* A horizontal top edge: start that chain from its other end, or the first scanline has no width. */
        if (vertices[v_prev].p.y == y_start) {
            from_prev = v_prev;
            v_prev    = DGX_QUAD_PREV(v_prev);
        }
        if (vertices[v_next].p.y == y_start) {
            from_next = v_next;
            v_next    = DGX_QUAD_NEXT(v_next);
        }
        dgx_texture_edge_init(&e_prev, &vertices[from_prev], &vertices[v_prev], y_start, y_start, y_end);
        dgx_texture_edge_init(&e_next, &vertices[from_next], &vertices[v_next], y_start, y_start, y_end);
        for (int y = y_start; y <= y_end; ++y) {
            dgx_texture_span(&ctx, y, &e_prev, &e_next);
            /* no step past the last row or past a vertex: an edge that runs far aside in a row would leave the 16.16 range */
            if (y == y_end) break;
            /*
             * Past a vertex the next edge of the chain takes over from the following scanline. Vertices on the
             * same scanline (a doubled one: a triangle passed as a quad) are skipped, an edge between them has no rows.
             */
            if (y == vertices[v_prev].p.y) {
                do {
                    from_prev = v_prev;
                    v_prev    = DGX_QUAD_PREV(v_prev);
                } while (y == vertices[v_prev].p.y);
                dgx_texture_edge_init(&e_prev, &vertices[from_prev], &vertices[v_prev], y + 1, y_start, y_end);
            } else {
                dgx_texture_edge_step(&e_prev);
            }
            if (y == vertices[v_next].p.y) {
                do {
                    from_next = v_next;
                    v_next    = DGX_QUAD_NEXT(v_next);
                } while (y == vertices[v_next].p.y);
                dgx_texture_edge_init(&e_next, &vertices[from_next], &vertices[v_next], y + 1, y_start, y_end);
            } else {
                dgx_texture_edge_step(&e_next);
            }
        }
    }
#undef DGX_QUAD_NEXT
#undef DGX_QUAD_PREV
    if (own_row) {
        if (scr->wait) scr->wait(scr);
        free(own_row);
    }
    dgx_screen_touch(scr, x_min, x_max, y_start, y_end);
    dgx_screen_batch_end(scr);
    return ESP_OK;
}

esp_err_t dgx_draw_texture_rect(dgx_screen_t *scr, int x, int y, int w, int h, dgx_screen_t *texture, int tx, int ty, int tw, int th)
{
    if (w <= 0 || h <= 0) return ESP_OK;
    const dgx_point_2d_t quad[4] = {
        {(int16_t)x,           (int16_t)y          },
        {(int16_t)(x + w - 1), (int16_t)y          },
        {(int16_t)(x + w - 1), (int16_t)(y + h - 1)},
        {(int16_t)x,           (int16_t)(y + h - 1)},
    };
    return dgx_draw_texture_quad(scr, quad, texture, tx, ty, tw, th);
}

#ifdef DGX_TEXTURE_VSCREEN_FAST_PATH

/*
 * ---- A texture on a quad whose corners lie between pixels: dgx_draw_texture_quad_with() ----
 *
 * Each pixel the quad may touch is looked at by its centre. Its distance from
 * each side, positive inside, is kept in 1/256 of a pixel and stepped along
 * the row. A soft edge covers a pixel by the share of its area inside the
 * quad, see dgx_tq_cover(); a hard one where the centre is inside. Where it
 * is covered, the point its centre maps to in the texture is found by the
 * projective map of the square onto the quad (Heckbert's). Where the map does
 * not change its scale along a row, in a parallelogram and in a quad with
 * level edges above and below, as a flap that turns over is, the point is
 * stepped along the row in 16.16; elsewhere see dgx_tq_piece(). The pixels to
 * write go into a row as runs, each sent through its own window. A linear
 * virtual screen has the pixels written straight into its memory, as text and
 * segments are. The part of a row the quad covers whole goes by a loop of its
 * own, no coverage there: a texture with no transparent texel to any screen,
 * any texture to such memory. A region put upright at whole pixels, as large
 * as it is, is copied there: dgx_tq_flat().
 */

typedef struct {
    dgx_screen_t             *dst;
    const dgx_texture_quad_t *q;
    const uint8_t            *texels;  /* the rows of the texture */
    int                       pitch;   /* bytes from a row of it to the next */
    bool                      indexed; /* 8 bits: indices into q->lut */
    bool                      read;    /* soft edges and translucent texels are mixed with what lies on the screen */
    uint8_t                  *memory;  /* a linear virtual screen: its pixels, read and written straight; else NULL */
    int                       memory_pitch;
    uint16_t                 *row; /* the run being made, RGB565 as the wire takes it: the high byte first */
    int                       run_x, run_n, y;
    const uint8_t            *alpha_map; /* the opacity of each texel, rows of `alpha_pitch` bytes; else NULL */
    int                       alpha_pitch;
    uint8_t                   bits; /* a pixel of the screen: 16, or 8, where `row` holds bytes */
    const uint32_t           *fine; /* the colors of q->rgb ready for the dither; NULL when each is made where it is put */
} dgx_tq_t;

/* an RGB565 value as the wire takes it, stored as 16 bits on a little-endian chip, and back */
static inline uint16_t dgx_tq_swap(uint16_t c)
{
    return (uint16_t)(c << 8 | c >> 8);
}

static inline uint16_t dgx_tq_texel(const dgx_tq_t *t, int u, int v, uint32_t *alpha)
{
    const dgx_texture_quad_t *q = t->q;
    uint16_t                  c;
    if (t->indexed) {
        const uint8_t i = t->texels[(size_t)(q->ty + v) * (size_t)t->pitch + (size_t)(q->tx + u)];
        *alpha          = q->alpha ? q->alpha[i] : 255u;
        c               = q->lut[i];
    } else {
        const uint8_t *p = t->texels + (size_t)(q->ty + v) * (size_t)t->pitch + (size_t)(q->tx + u) * 2u;
        c                = (uint16_t)(p[0] << 8 | p[1]);
        *alpha           = (q->flags & DGX_TEXTURE_KEY) && c == (uint16_t)q->key ? 0u : 255u;
    }
    if (t->alpha_map) {
        const uint32_t m = t->alpha_map[(size_t)(q->ty + v) * (size_t)t->alpha_pitch + (size_t)(q->tx + u)];
        *alpha           = *alpha == 255u ? m : (*alpha * m + 127u) / 255u;
    }
    return c;
}

static inline int dgx_tq_clamp(int v, int hi)
{
    return v < 0 ? 0 : v > hi ? hi : v;
}

/*
 * Four texels of any opacities mixed by the weights fu and fv, and by their
 * opacities too, so that a transparent one lends its neighbours no color; the
 * opacity of the mix, 0 to 255, in *alpha.
 */
static __attribute__((noinline)) uint16_t dgx_tq_weighted(const uint16_t c[4], const uint32_t a[4], uint32_t fu, uint32_t fv, uint32_t *alpha)
{
    const uint32_t w00 = (32u - fu) * (32u - fv) * a[0], w10 = fu * (32u - fv) * a[1], w01 = (32u - fu) * fv * a[2], w11 = fu * fv * a[3];
    const uint32_t sum = w00 + w10 + w01 + w11;
    *alpha             = sum / 1024u;
    if (!sum) return 0;
    const uint32_t r = ((c[0] >> 11) * w00 + (c[1] >> 11) * w10 + (c[2] >> 11) * w01 + (c[3] >> 11) * w11) / sum;
    const uint32_t g = (((c[0] >> 5) & 63u) * w00 + ((c[1] >> 5) & 63u) * w10 + ((c[2] >> 5) & 63u) * w01 + ((c[3] >> 5) & 63u) * w11) / sum;
    const uint32_t b = ((c[0] & 31u) * w00 + (c[1] & 31u) * w10 + (c[2] & 31u) * w01 + (c[3] & 31u) * w11) / sum;
    return (uint16_t)(r << 11 | g << 5 | b);
}

/*
 * From a point to the texel whose centre is up and to the left of it and the
 * weights of the next ones, in 32 steps and to the nearest of them: half a
 * texel back, and half a step on.
 */
#define DGX_TQ_CENTRE (32768 - 1024)

/* the texture at (s, v) of its region, texels counted in 16.16 from its corner; its opacity, 0 to 255, in *alpha */
static uint16_t dgx_tq_sample(const dgx_tq_t *t, int32_t s, int32_t v, uint32_t *alpha)
{
    const dgx_texture_quad_t *q = t->q;
    if (!(q->flags & DGX_TEXTURE_BILINEAR)) return dgx_tq_texel(t, dgx_tq_clamp(s >> 16, q->tw - 1), dgx_tq_clamp(v >> 16, q->th - 1), alpha);
    /* the four texels whose centres are around the point, and the weights of the right and lower ones in 32 steps */
    const int32_t  s0 = s - DGX_TQ_CENTRE, v0 = v - DGX_TQ_CENTRE;
    const int      u0 = s0 >> 16, w0 = v0 >> 16;
    const uint32_t fu = (uint32_t)(s0 & 0xffff) >> 11, fv = (uint32_t)(v0 & 0xffff) >> 11;
    const int      ua = dgx_tq_clamp(u0, q->tw - 1), ub = dgx_tq_clamp(u0 + 1, q->tw - 1);
    const int      va = dgx_tq_clamp(w0, q->th - 1), vb = dgx_tq_clamp(w0 + 1, q->th - 1);
    uint32_t       a00, a10, a01, a11;
    const uint16_t c00 = dgx_tq_texel(t, ua, va, &a00), c10 = dgx_tq_texel(t, ub, va, &a10);
    const uint16_t c01 = dgx_tq_texel(t, ua, vb, &a01), c11 = dgx_tq_texel(t, ub, vb, &a11);
    if ((a00 & a10 & a01 & a11) == 255u) {
        *alpha = 255u;
        return dgx_alpha_mix16(dgx_alpha_mix16(c00, c01, fv), dgx_alpha_mix16(c10, c11, fv), fu);
    }
    return dgx_tq_weighted((const uint16_t[4]){c00, c10, c01, c11}, (const uint32_t[4]){a00, a10, a01, a11}, fu, fv, alpha);
}

static inline void dgx_tq_flush(dgx_tq_t *t)
{
    if (!t->run_n) return;
    dgx_screen_t *dst = t->dst;
    dst->set_area(dst, (uint16_t)t->run_x, (uint16_t)(t->run_x + t->run_n - 1), (uint16_t)t->y, (uint16_t)t->y);
    dst->write_area(dst, (uint8_t *)t->row, (uint32_t)t->run_n * t->bits);
    t->run_n = 0;
}

/* the run goes on at x: a run that ends elsewhere is sent first, and a new one waits for the row to be free */
static inline uint16_t *dgx_tq_at(dgx_tq_t *t, int x)
{
    if (t->run_n && t->run_x + t->run_n != x) dgx_tq_flush(t);
    /* the run before may still be on its way to the panel from this buffer */
    if (!t->run_n) {
        if (t->dst->wait) t->dst->wait(t->dst);
        t->run_x = x;
    }
    return t->row + t->run_n;
}

/* the pixel (x, y) of a color put over what is there by a weight of 32 */
static void dgx_tq_put(dgx_tq_t *t, int x, uint16_t color, uint32_t w)
{
    const dgx_texture_quad_t *q = t->q;
    if (w < 32u) {
        uint16_t under;
        if (q->flags & DGX_TEXTURE_PAPER) {
            under = (uint16_t)q->paper;
        } else if (t->memory) {
            under = dgx_tq_swap(*((uint16_t *)(t->memory + t->y * t->memory_pitch) + x));
        } else if (t->read) {
            under = (uint16_t)t->dst->get_pixel(t->dst, x, t->y);
        } else {
            /* nothing to mix with: whole from half on */
            if (w < 16u) {
                dgx_tq_flush(t);
                return;
            }
            w = 32u;
        }
        if (w < 32u) color = dgx_alpha_mix16(under, color, w);
    }
    if (t->memory) {
        *((uint16_t *)(t->memory + t->y * t->memory_pitch) + x) = dgx_tq_swap(color);
        return;
    }
    *dgx_tq_at(t, x) = dgx_tq_swap(color);
    ++t->run_n;
}

/*
 * The map along a row: the numerators and the denominator at the first pixel
 * the quad has in the row and their steps, and `k`, the pixel counted from
 * that one. The row goes by pieces of 2 * half pixels, counted from that
 * pixel too, so a pixel has the same point whatever pixel of the row is drawn
 * first. With `half` 0 the whole row is one piece; with -1 every pixel is
 * divided for.
 */
typedef struct {
    float   ns, nt, nw, dns, dnt, dnw, ks, kt;
    int     k, half;
    int     first;        /* the piece the numbers below are of, by its first pixel; -1 for none yet */
    int32_t s, v, ds, dv; /* the point at that pixel, 16.16 texels from the corner of the region, and its step */
    int32_t dds, ddv;     /* the step of the step */
    int32_t end_s, end_v; /* the point at the first pixel of the next piece */
} dgx_tq_map_t;

/* some pixels of a row: the point at the first of them, its step, and the step of the step */
typedef struct {
    int32_t s, v, ds, dv, dds, ddv;
} dgx_tq_piece_t;

/* the point of the pixel k by the projective map */
static inline void dgx_tq_project(const dgx_tq_map_t *m, int k, int32_t *s, int32_t *v)
{
    const float fk = (float)k, inv = 1.0f / (m->nw + fk * m->dnw);
    *s = (int32_t)((m->ns + fk * m->dns) * inv * m->ks), *v = (int32_t)((m->nt + fk * m->dnt) * inv * m->kt);
}

/*
 * How the row goes, by its first and last pixels, whatever the clip leaves of
 * it. A division for every pixel is slow, and between points not far apart the
 * map is close to a parabola: a piece of 2 * half pixels goes by the parabola
 * through the points at its ends and in the middle. It is off by less than
 * 6 r^2 * half^3 / 15 texels, r the share the denominator changes by in a
 * pixel: 1/30 of a texel at most, about a step of the bilinear weights.
 */
static void dgx_tq_map_row(dgx_tq_map_t *m, int last)
{
    m->first = -1, m->dds = m->ddv = 0;
    if (m->dnw == 0.0f) {
        const float ds = m->dns / m->nw * m->ks, dv = m->dnt / m->nw * m->kt, s = m->ns / m->nw * m->ks, v = m->nt / m->nw * m->kt;
        const float most = 1073741824.0f, n = (float)(last + 1);
        /* next to the horizon of a very narrow quad the numbers run out of 16.16 */
        m->half = fabsf(s) + fabsf(ds) * n < most && fabsf(v) + fabsf(dv) * n < most ? 0 : -1;
        if (!m->half)
            m->first = 0, m->s = (int32_t)lroundf(s), m->v = (int32_t)lroundf(v), m->ds = (int32_t)lroundf(ds), m->dv = (int32_t)lroundf(dv);
        return;
    }
    const float a = m->nw, b = m->nw + (float)last * m->dnw, least = fabsf(a) < fabsf(b) ? fabsf(a) : fabsf(b), d = fabsf(m->dnw);
    /* a piece may end past the row: the points there have to fit in 16.16 too */
    const float n = (float)(last + 16), most = least * 536870912.0f;
    const bool  fit = (fabsf(m->ns) + fabsf(m->dns) * n) * m->ks < most && (fabsf(m->nt) + fabsf(m->dnt) * n) * m->kt < most;
    m->half         = !fit || (a > 0) != (b > 0) || least < d * 10.0f ? -1 : least < d * 80.0f ? 2 : 8;
}

/* the parabola of the piece that starts at the pixel `first`: the point at its pixel i is s + i ds + i (i - 1) / 2 dds */
static __attribute__((noinline)) void dgx_tq_piece_of(dgx_tq_map_t *m, int first)
{
    const int half = m->half, size = 2 * half, shift = half == 8 ? 3 : 1;
    int32_t   s0, v0, s1, v1, s2, v2;
    if (m->first >= 0 && m->first + size == first) s0 = m->end_s, v0 = m->end_v;
    else dgx_tq_project(m, first, &s0, &v0);
    dgx_tq_project(m, first + half, &s1, &v1);
    dgx_tq_project(m, first + size, &s2, &v2);
    m->dds = ((s2 - s1) - (s1 - s0)) >> (2 * shift), m->ddv = ((v2 - v1) - (v1 - v0)) >> (2 * shift);
    m->ds = (s2 - s0 - size * (size - 1) / 2 * m->dds) >> (shift + 1), m->dv = (v2 - v0 - size * (size - 1) / 2 * m->ddv) >> (shift + 1);
    m->first = first, m->s = s0, m->v = v0, m->end_s = s2, m->end_v = v2;
}

/* the point of the pixel m->k */
static void dgx_tq_point(dgx_tq_map_t *m, int32_t *s, int32_t *v)
{
    if (m->half < 0) {
        dgx_tq_project(m, m->k, s, v);
        return;
    }
    if (m->half) {
        const int first = m->k & ~(2 * m->half - 1);
        if (first != m->first) dgx_tq_piece_of(m, first);
    }
    const int i = m->k - m->first, sum = m->half ? i * (i - 1) / 2 : 0;
    *s = m->s + i * m->ds + sum * m->dds, *v = m->v + i * m->dv + sum * m->ddv;
}

/* the pixels from m->k on that go by one piece, n at most; returns how many, and the map goes on past them */
static inline __attribute__((always_inline)) int dgx_tq_piece(dgx_tq_map_t *m, int n, dgx_tq_piece_t *p)
{
    dgx_tq_point(m, &p->s, &p->v);
    if (m->half < 0) {
        n = 1, p->ds = p->dv = p->dds = p->ddv = 0;
    } else {
        const int i = m->k - m->first, left = 2 * m->half - i;
        if (m->half && n > left) n = left;
        p->dds = m->dds, p->ddv = m->ddv, p->ds = m->ds + i * p->dds, p->dv = m->dv + i * p->ddv;
    }
    m->k += n;
    return n;
}

/*
 * The channels of an RGB565 color apart, five free bits above each, so that
 * one multiplication takes all three. From the bytes as the wire has them the
 * halves of green come together the other way round, and the channels lie in
 * another order; two colors to mix are taken apart the same way.
 */
#define DGX_TQ_SPREAD      0x07E0F81Fu
#define DGX_TQ_WIRE_SPREAD 0x03E0FC1Fu

static inline __attribute__((always_inline)) uint32_t dgx_tq_spread(uint32_t c, bool wire)
{
    return wire ? (c | c << 16) >> 3 & DGX_TQ_WIRE_SPREAD : (c | c << 16) & DGX_TQ_SPREAD;
}

/* and back, as the wire takes it */
static inline __attribute__((always_inline)) uint16_t dgx_tq_join(uint32_t c, bool wire)
{
    if (wire) return (uint16_t)(c << 3 | c >> 13);
    c |= c >> 16;
    return dgx_tq_swap((uint16_t)c);
}

/* a and b mixed, w of 32 of b */
static inline __attribute__((always_inline)) uint32_t dgx_tq_mix(uint32_t a, uint32_t b, uint32_t w, bool wire)
{
    return ((a << 5) + (b - a) * w) >> 5 & (wire ? DGX_TQ_WIRE_SPREAD : DGX_TQ_SPREAD);
}

/*
 * The four texels whose centres are around a point: where each lies, by the
 * offsets of its column and of its row, and the weights of the right and the
 * lower ones in 32 steps. Inside the region, where most points are, one pair
 * of comparisons says so.
 */
typedef struct {
    int      ua, ub, ra, rb;
    uint32_t fu, fv;
} dgx_tq_around_t;

static inline __attribute__((always_inline)) dgx_tq_around_t dgx_tq_around(int pitch, int umax, int vmax, int32_t s, int32_t v)
{
    const int32_t   s0 = s - DGX_TQ_CENTRE, v0 = v - DGX_TQ_CENTRE;
    dgx_tq_around_t a  = {.ua = s0 >> 16, .fu = (uint32_t)(s0 & 0xffff) >> 11, .fv = (uint32_t)(v0 & 0xffff) >> 11};
    const int       w0 = v0 >> 16;
    a.ub               = a.ua + 1;
    if ((unsigned)a.ua >= (unsigned)umax) a.ua = a.ub = a.ua < 0 ? 0 : umax;
    a.ra = w0 * pitch, a.rb = a.ra + pitch;
    if ((unsigned)w0 >= (unsigned)vmax) a.ra = a.rb = w0 < 0 ? 0 : vmax * pitch;
    return a;
}

/* the texel of a 16-bit texture with nothing left out mixed of the four around the point, as the wire takes it */
static inline uint16_t dgx_tq_bilinear(const uint8_t *base, int pitch, int umax, int vmax, int32_t s, int32_t v)
{
    const dgx_tq_around_t a  = dgx_tq_around(pitch, umax, vmax, s, v);
    const uint8_t        *ra = base + a.ra, *rb = base + a.rb;
    const uint32_t c00 = dgx_tq_spread(*(const uint16_t *)(ra + a.ua * 2), true), c10 = dgx_tq_spread(*(const uint16_t *)(ra + a.ub * 2), true);
    const uint32_t c01 = dgx_tq_spread(*(const uint16_t *)(rb + a.ua * 2), true), c11 = dgx_tq_spread(*(const uint16_t *)(rb + a.ub * 2), true);
    return dgx_tq_join(dgx_tq_mix(dgx_tq_mix(c00, c01, a.fv, true), dgx_tq_mix(c10, c11, a.fv, true), a.fu, true), true);
}

/* a color of an opacity of 0 to 255 over the pixel `at` in memory, or over the paper */
static inline void dgx_tq_over(uint16_t *at, uint16_t color, uint32_t alpha, bool paper, uint16_t paper_color)
{
    const uint32_t w = alpha == 255u ? 32u : (32u * alpha + 127u) / 255u;
    if (!w) return;
    if (w < 32u) color = dgx_alpha_mix16(paper ? paper_color : dgx_tq_swap(*at), color, w);
    *at = dgx_tq_swap(color);
}

/* what the loops below take from the call, read once a run */
typedef struct {
    const uint8_t  *base; /* the first texel of the region */
    int             pitch, umax, vmax;
    const uint16_t *lut;
    const uint8_t  *alphas;
    bool            paper, keyed;
    uint16_t        paper_color, key;
} dgx_tq_run_t;

static inline dgx_tq_run_t dgx_tq_run_of(const dgx_tq_t *t)
{
    const dgx_texture_quad_t *q = t->q;
    return (dgx_tq_run_t){
        .base        = t->texels + q->ty * t->pitch + (t->indexed ? q->tx : q->tx * 2),
        .pitch       = t->pitch,
        .umax        = q->tw - 1,
        .vmax        = q->th - 1,
        .lut         = q->lut,
        .alphas      = q->alpha,
        .paper       = (q->flags & DGX_TEXTURE_PAPER) != 0,
        .keyed       = (q->flags & DGX_TEXTURE_KEY) != 0,
        .paper_color = (uint16_t)q->paper,
        .key         = (uint16_t)q->key,
    };
}

/* a texel at an offset from the first one, its opacity in *alpha: `indexed` is the same for a whole loop */
static inline __attribute__((always_inline)) uint16_t dgx_tq_at_offset(const dgx_tq_run_t *r, bool indexed, int row, int u, uint32_t *alpha)
{
    if (indexed) {
        const uint8_t i = r->base[row + u];
        *alpha          = r->alphas ? r->alphas[i] : 255u;
        return r->lut[i];
    }
    const uint16_t c = dgx_tq_swap(*(const uint16_t *)(r->base + row + u * 2));
    *alpha           = r->keyed && c == r->key ? 0u : 255u;
    return c;
}

/*
 * n pixels from `at` on by a piece of the map: `indexed` says that the texture
 * is one of 8 bits, `opaque` that no texel is transparent, `plain` that the
 * step does not change and every point is in the region. Each is the same for a
 * whole loop, which has a copy of its own.
 */
static inline __attribute__((always_inline)) void dgx_tq_nearest_loop(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p,
                                                                      bool indexed, bool opaque, bool plain)
{
    const uint8_t *const base = r->base;
    const int            umax = r->umax, vmax = r->vmax, pitch = r->pitch;
    const int32_t        dds = plain ? 0 : p->dds, ddv = plain ? 0 : p->ddv;
    int32_t              s = p->s, v = p->v, ds = p->ds, dv = p->dv;
    for (uint16_t *const end = at + n; at < end; ++at) {
        int u = s >> 16, w = v >> 16;
        s += ds, v += dv;
        if (!plain) ds += dds, dv += ddv;
        if (!plain && (unsigned)u > (unsigned)umax) u = u < 0 ? 0 : umax;
        if (!plain && (unsigned)w > (unsigned)vmax) w = w < 0 ? 0 : vmax;
        if (opaque) {
            *at = *(const uint16_t *)(base + w * pitch + u * 2);
            continue;
        }
        uint32_t       alpha;
        const uint16_t color = dgx_tq_at_offset(r, indexed, w * pitch, u, &alpha);
        if (alpha == 255u) *at = dgx_tq_swap(color);
        else if (alpha) dgx_tq_over(at, color, alpha, r->paper, r->paper_color);
    }
}

static inline __attribute__((always_inline)) void dgx_tq_bilinear_loop(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p,
                                                                       bool indexed)
{
    int32_t s = p->s, v = p->v, ds = p->ds, dv = p->dv;
    for (uint16_t *end = at + n; at < end; ++at) {
        const dgx_tq_around_t o = dgx_tq_around(r->pitch, r->umax, r->vmax, s, v);
        s += ds, v += dv, ds += p->dds, dv += p->ddv;
        uint32_t       a00, a10, a01, a11;
        const uint16_t c00 = dgx_tq_at_offset(r, indexed, o.ra, o.ua, &a00), c10 = dgx_tq_at_offset(r, indexed, o.ra, o.ub, &a10);
        const uint16_t c01 = dgx_tq_at_offset(r, indexed, o.rb, o.ua, &a01), c11 = dgx_tq_at_offset(r, indexed, o.rb, o.ub, &a11);
        if ((a00 & a10 & a01 & a11) == 255u) {
            const uint32_t c = dgx_tq_mix(dgx_tq_mix(dgx_tq_spread(c00, false), dgx_tq_spread(c01, false), o.fv, false),
                                          dgx_tq_mix(dgx_tq_spread(c10, false), dgx_tq_spread(c11, false), o.fv, false), o.fu, false);
            *at              = dgx_tq_join(c, false);
        } else if (a00 | a10 | a01 | a11) {
            uint32_t       alpha;
            const uint16_t color =
                dgx_tq_weighted((const uint16_t[4]){c00, c10, c01, c11}, (const uint32_t[4]){a00, a10, a01, a11}, o.fu, o.fv, &alpha);
            dgx_tq_over(at, color, alpha, r->paper, r->paper_color);
        }
    }
}

/* the points of a piece go by one step, and from the first to the last are in the region */
static bool dgx_tq_plain(const dgx_tq_run_t *r, int n, const dgx_tq_piece_t *p)
{
    const uint32_t wide = (uint32_t)(r->umax + 1) << 16, high = (uint32_t)(r->vmax + 1) << 16;
    return !(p->dds | p->ddv) && (uint32_t)p->s < wide && (uint32_t)(p->s + (n - 1) * p->ds) < wide && (uint32_t)p->v < high &&
           (uint32_t)(p->v + (n - 1) * p->dv) < high;
}

/* one pixel of an 8-bit texture with texels around it that are not opaque, from the rows of texels ra and rb on */
static __attribute__((noinline)) void dgx_tq_level_through(const dgx_tq_run_t *r, uint16_t *at, int32_t s, int ra, int rb, uint32_t fv)
{
    const int u = s >> 16, umax = r->umax, ua = dgx_tq_clamp(u, umax), ub = dgx_tq_clamp(u + 1, umax);
    uint16_t  c[4];
    uint32_t  a[4], alpha;
    c[0] = dgx_tq_at_offset(r, true, ra, ua, &a[0]), c[1] = dgx_tq_at_offset(r, true, ra, ub, &a[1]);
    c[2] = dgx_tq_at_offset(r, true, rb, ua, &a[2]), c[3] = dgx_tq_at_offset(r, true, rb, ub, &a[3]);
    if (!(a[0] | a[1] | a[2] | a[3])) return;
    const uint16_t color = dgx_tq_weighted(c, a, (uint32_t)(s & 0xffff) >> 11, fv, &alpha);
    dgx_tq_over(at, color, alpha, r->paper, r->paper_color);
}

/*
 * The same along a row of the texture: every pixel is made of the same two
 * rows of texels by the same weights. The two texels of a column are mixed
 * once, some columns at a time, and then the pixels are made of the columns:
 * two short loops, each with all it needs in registers. A column with a texel
 * that is not opaque has the highest bit set, which no channel takes, and its
 * pixels are made one by one. A 16-bit texture here has nothing left out. The
 * step is within DGX_TQ_LEVEL_STEP, or columns would be made for no pixel.
 */
#define DGX_TQ_COLUMNS    32
#define DGX_TQ_LEVEL_STEP (2 * 65536)

static inline __attribute__((always_inline)) void dgx_tq_level_loop(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p, bool indexed)
{
    const dgx_tq_around_t o    = dgx_tq_around(r->pitch, r->umax, r->vmax, 0, p->v);
    const uint8_t *const  row  = r->base + o.ra;
    const int             down = o.rb - o.ra, umax = r->umax;
    const uint32_t        fv = o.fv;
    const int32_t         ds = p->ds;
    /* the pixels whose columns, one more to the right and one for the start inside a texel, are not too many */
    const int step = ds < 0 ? -ds : ds, most = step ? ((DGX_TQ_COLUMNS - 2) << 16) / step : n;
    int32_t   s = p->s - DGX_TQ_CENTRE;
    uint32_t  columns[DGX_TQ_COLUMNS];
    while (n > 0) {
        const int count = n < most ? n : most;
        const int here = s >> 16, there = (s + (count - 1) * ds) >> 16, left = here < there ? here : there, right = (here < there ? there : here) + 1;
        uint32_t  through = 0;
        {
            const uint16_t *const lut    = r->lut;
            const uint8_t *const  alphas = r->alphas;
            uint32_t             *to     = columns;
            for (int i = left; i <= right; ++i) {
                const int c = (unsigned)i <= (unsigned)umax ? i : i < 0 ? 0 : umax;
                if (indexed) {
                    const uint8_t *const texel = row + c;
                    const uint32_t       a = texel[0], b = texel[down];
                    uint32_t             mixed = dgx_tq_mix(dgx_tq_spread(lut[a], false), dgx_tq_spread(lut[b], false), fv, false);
                    if (alphas && (alphas[a] & alphas[b]) != 255u) mixed |= 0x80000000u, through = 1;
                    *to++ = mixed;
                } else {
                    const uint8_t *const texel = row + c * 2;
                    *to++ =
                        dgx_tq_mix(dgx_tq_spread(*(const uint16_t *)texel, true), dgx_tq_spread(*(const uint16_t *)(texel + down), true), fv, true);
                }
            }
        }
        int32_t t = s - left * 65536; /* from the first of the columns */
        n -= count, s += count * ds;
        if (indexed && through) {
            for (uint16_t *const end = at + count; at < end; ++at, t += ds) {
                const uint32_t *const c = columns + (t >> 16);
                if ((int32_t)(c[0] | c[1]) < 0) dgx_tq_level_through(r, at, t + left * 65536, o.ra, o.rb, fv);
                else *at = dgx_tq_join(dgx_tq_mix(c[0], c[1], (uint32_t)(t & 0xffff) >> 11, false), false);
            }
        } else {
            for (uint16_t *const end = at + count; at < end; ++at, t += ds) {
                const uint32_t *const c = columns + (t >> 16);
                *at                     = dgx_tq_join(dgx_tq_mix(c[0], c[1], (uint32_t)(t & 0xffff) >> 11, !indexed), !indexed);
            }
        }
    }
}

/* the loops of the 8-bit textures, out of line, each at a place of its own in the flash cache */
static __attribute__((noinline, aligned(16))) void dgx_tq_indexed_nearest(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p)
{
    if (dgx_tq_plain(r, n, p)) dgx_tq_nearest_loop(r, at, n, p, true, false, true);
    else dgx_tq_nearest_loop(r, at, n, p, true, false, false);
}

static __attribute__((noinline, aligned(16))) void dgx_tq_indexed_bilinear(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p)
{
    dgx_tq_bilinear_loop(r, at, n, p, true);
}

static __attribute__((noinline, aligned(16))) void dgx_tq_indexed_level(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p)
{
    dgx_tq_level_loop(r, at, n, p, true);
}

/* and those of the 16-bit ones, with nothing left out */
static __attribute__((noinline, aligned(16))) void dgx_tq_opaque_nearest(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p)
{
    if (dgx_tq_plain(r, n, p)) dgx_tq_nearest_loop(r, at, n, p, false, true, true);
    else dgx_tq_nearest_loop(r, at, n, p, false, true, false);
}

static __attribute__((noinline, aligned(16))) void dgx_tq_opaque_bilinear(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p)
{
    const uint8_t *const base = r->base;
    const int            umax = r->umax, vmax = r->vmax, pitch = r->pitch;
    const int32_t        dds = p->dds, ddv = p->ddv;
    int32_t              s = p->s, v = p->v, ds = p->ds, dv = p->dv;
    for (uint16_t *const end = at + n; at < end; ++at, s += ds, v += dv, ds += dds, dv += ddv)
        *at = dgx_tq_bilinear(base, pitch, umax, vmax, s, v);
}

static __attribute__((noinline, aligned(16))) void dgx_tq_opaque_level(const dgx_tq_run_t *r, uint16_t *at, int n, const dgx_tq_piece_t *p)
{
    dgx_tq_level_loop(r, at, n, p, false);
}

/* the texels taken one by one: a 16-bit texture with a key, and an opacity for every texel, alpha_map */
static void dgx_tq_sampled(const dgx_tq_t *t, uint16_t *at, int n, const dgx_tq_piece_t *p)
{
    const dgx_texture_quad_t *q     = t->q;
    const bool                paper = (q->flags & DGX_TEXTURE_PAPER) != 0;
    int32_t                   s = p->s, v = p->v, ds = p->ds, dv = p->dv;
    for (int k = 0; k < n; ++k, s += ds, v += dv, ds += p->dds, dv += p->ddv) {
        uint32_t       alpha;
        const uint16_t color = dgx_tq_sample(t, s, v, &alpha);
        dgx_tq_over(at + k, color, alpha, paper, (uint16_t)q->paper);
    }
}

/*
 * n pixels the quad covers whole from `at` on, the memory of a linear virtual
 * screen, or with no transparent texel a row to send: each its texel by its
 * opacity over what is there, or over the paper.
 */
static void dgx_tq_inside(const dgx_tq_t *t, uint16_t *at, int n, dgx_tq_map_t *map)
{
    const dgx_texture_quad_t *q        = t->q;
    const dgx_tq_run_t        r        = dgx_tq_run_of(t);
    const bool                bilinear = (q->flags & DGX_TEXTURE_BILINEAR) != 0;
    const bool                sampled  = t->alpha_map || (!t->indexed && r.keyed);
    while (n > 0) {
        dgx_tq_piece_t p;
        const int      k     = dgx_tq_piece(map, n, &p);
        const bool     level = bilinear && !map->half && !p.dv && p.ds <= DGX_TQ_LEVEL_STEP && p.ds >= -DGX_TQ_LEVEL_STEP;
        if (sampled) dgx_tq_sampled(t, at, k, &p);
        else if (t->indexed) (level ? dgx_tq_indexed_level : bilinear ? dgx_tq_indexed_bilinear : dgx_tq_indexed_nearest)(&r, at, k, &p);
        else (level ? dgx_tq_opaque_level : bilinear ? dgx_tq_opaque_bilinear : dgx_tq_opaque_nearest)(&r, at, k, &p);
        at += k, n -= k;
    }
}

/*
 * ---- An 8-bit texture dithered on a screen of 16 bits, see dgx_dither_priv.h ----
 *
 * The colors are those of dgx_dither_color(), 8 bits a channel. Four of them
 * are mixed in two words, red and blue together and green alone, first down
 * the columns, two bits finer than they were, then along the row, to 15 bits
 * a channel. The threshold is added there, half a part of the color finer
 * than to a color that is not mixed: a point in the centre of a texel gives
 * the pixel that texel alone does.
 */

typedef struct {
    uint32_t rb, g;
} dgx_tq_fine_t;

/* the color and the opacity of a texel, by its place in the region */
static inline uint32_t dgx_tq_fine_texel(const dgx_tq_t *t, int u, int v, uint32_t *alpha)
{
    const dgx_texture_quad_t *q = t->q;
    const uint8_t             i = t->texels[(size_t)(q->ty + v) * (size_t)t->pitch + (size_t)(q->tx + u)];
    *alpha                      = q->alpha ? q->alpha[i] : 255u;
    if (t->alpha_map) {
        const uint32_t m = t->alpha_map[(size_t)(q->ty + v) * (size_t)t->alpha_pitch + (size_t)(q->tx + u)];
        *alpha           = *alpha == 255u ? m : (*alpha * m + 127u) / 255u;
    }
    return t->fine ? t->fine[i] : dgx_dither_color(q->rgb[i][0], q->rgb[i][1], q->rgb[i][2]);
}

/* two texels of a column mixed, w of 32 of b: 10 bits a channel */
static inline __attribute__((always_inline)) dgx_tq_fine_t dgx_tq_fine_down(uint32_t a, uint32_t b, uint32_t w)
{
    const uint32_t up = 32u - w;
    return (dgx_tq_fine_t){.rb = ((a & 0x00ff00ffu) * up + (b & 0x00ff00ffu) * w) >> 3 & 0x03ff03ffu,
                           .g  = ((a >> 8 & 0xffu) * up + (b >> 8 & 0xffu) * w) >> 3};
}

/* what is added to a mix of 15 bits a channel, for the pixels x to x + 3 of the row y */
static inline void dgx_tq_fine_row(dgx_tq_fine_t at[4], int x, int y)
{
    for (int k = 0; k < 4; ++k) {
        const uint32_t o = dgx_dither_order(x + k, y);
        at[k]            = (dgx_tq_fine_t){.rb = ((15u - o) << 6) * 0x10001u, .g = o << 5};
    }
}

/* two mixed columns mixed, w of 32 of b, and the pixel of that, RGB565 */
static inline __attribute__((always_inline)) uint16_t dgx_tq_fine_across(const dgx_tq_fine_t *a, const dgx_tq_fine_t *b, uint32_t w,
                                                                         const dgx_tq_fine_t *at)
{
    const uint32_t rb = (a->rb << 5) + (b->rb - a->rb) * w + at->rb, g = (a->g << 5) + (b->g - a->g) * w + at->g;
    return (uint16_t)((rb >> 15 & 0xf800u) | (g >> 4 & 0x07e0u) | (rb >> 10 & 0x001fu));
}

/* dgx_tq_weighted() for such colors, 8 bits a channel, with the threshold of the pixel (x, y) */
DGX_ASIDE static uint16_t dgx_tq_fine_weighted(const uint32_t c[4], const uint32_t a[4], uint32_t fu, uint32_t fv, int x, int y,
                                                               uint32_t *alpha)
{
    const uint32_t w[4] = {(32u - fu) * (32u - fv) * a[0], fu * (32u - fv) * a[1], (32u - fu) * fv * a[2], fu * fv * a[3]};
    const uint32_t sum = w[0] + w[1] + w[2] + w[3];
    uint32_t       r = 0, g = 0, b = 0;
    *alpha = sum / 1024u;
    if (!sum) return 0;
    for (int i = 0; i < 4; ++i) r += (c[i] >> 16) * w[i], g += (c[i] >> 8 & 0xffu) * w[i], b += (c[i] & 0xffu) * w[i];
    return dgx_dither_565(((r / sum) << 16 | (g / sum) << 8 | b / sum) + dgx_dither_at(x, y));
}

/* dgx_tq_sample() dithered: the pixel (x, y) of the screen, which has the point (s, v) of the texture */
DGX_ASIDE static uint16_t dgx_tq_fine_sample(const dgx_tq_t *t, int32_t s, int32_t v, int x, uint32_t *alpha)
{
    const dgx_texture_quad_t *q    = t->q;
    const int                 umax = q->tw - 1, vmax = q->th - 1;
    if (!(q->flags & DGX_TEXTURE_BILINEAR))
        return dgx_dither_565(dgx_tq_fine_texel(t, dgx_tq_clamp(s >> 16, umax), dgx_tq_clamp(v >> 16, vmax), alpha) + dgx_dither_at(x, t->y));
    const int32_t  s0 = s - DGX_TQ_CENTRE, v0 = v - DGX_TQ_CENTRE;
    const uint32_t fu = (uint32_t)(s0 & 0xffff) >> 11, fv = (uint32_t)(v0 & 0xffff) >> 11;
    const int      ua = dgx_tq_clamp(s0 >> 16, umax), ub = dgx_tq_clamp((s0 >> 16) + 1, umax);
    const int      va = dgx_tq_clamp(v0 >> 16, vmax), vb = dgx_tq_clamp((v0 >> 16) + 1, vmax);
    uint32_t       c[4], a[4];
    c[0] = dgx_tq_fine_texel(t, ua, va, &a[0]), c[1] = dgx_tq_fine_texel(t, ub, va, &a[1]);
    c[2] = dgx_tq_fine_texel(t, ua, vb, &a[2]), c[3] = dgx_tq_fine_texel(t, ub, vb, &a[3]);
    if ((a[0] & a[1] & a[2] & a[3]) != 255u) return dgx_tq_fine_weighted(c, a, fu, fv, x, t->y, alpha);
    const dgx_tq_fine_t left = dgx_tq_fine_down(c[0], c[2], fv), right = dgx_tq_fine_down(c[1], c[3], fv);
    dgx_tq_fine_t       at[4];
    dgx_tq_fine_row(at, x, t->y);
    *alpha = 255u;
    return dgx_tq_fine_across(&left, &right, fu, at);
}

/* the loops below take the colors in `fine`, and the opacities in r->alphas; at[k & 3] is of their pixel k */

static inline __attribute__((always_inline)) void dgx_tq_fine_nearest_loop(const dgx_tq_run_t *r, const uint32_t *fine, const uint32_t threshold[4],
                                                                           uint16_t *at, int n, const dgx_tq_piece_t *p, bool plain)
{
    const uint8_t *const base = r->base, *const alphas = r->alphas;
    const int            umax = r->umax, vmax = r->vmax, pitch = r->pitch;
    const int32_t        dds = plain ? 0 : p->dds, ddv = plain ? 0 : p->ddv;
    int32_t              s = p->s, v = p->v, ds = p->ds, dv = p->dv;
    for (int k = 0; k < n; ++k, ++at) {
        int u = s >> 16, w = v >> 16;
        s += ds, v += dv;
        if (!plain) ds += dds, dv += ddv;
        if (!plain && (unsigned)u > (unsigned)umax) u = u < 0 ? 0 : umax;
        if (!plain && (unsigned)w > (unsigned)vmax) w = w < 0 ? 0 : vmax;
        const uint8_t  i     = base[w * pitch + u];
        const uint32_t alpha = alphas ? alphas[i] : 255u;
        if (!alpha) continue;
        const uint16_t color = dgx_dither_565(fine[i] + threshold[k & 3]);
        if (alpha == 255u) *at = dgx_tq_swap(color);
        else dgx_tq_over(at, color, alpha, r->paper, r->paper_color);
    }
}

DGX_ASIDE static __attribute__((aligned(16))) void dgx_tq_fine_nearest(const dgx_tq_run_t *r, const uint32_t *fine, uint16_t *at, int x, int y, int n,
                                                                       const dgx_tq_piece_t *p)
{
    uint32_t threshold[4];
    dgx_dither_row(threshold, x, y);
    if (dgx_tq_plain(r, n, p)) dgx_tq_fine_nearest_loop(r, fine, threshold, at, n, p, true);
    else dgx_tq_fine_nearest_loop(r, fine, threshold, at, n, p, false);
}

/* a pixel with texels around it that are not opaque, from the rows of texels ra and rb on */
DGX_ASIDE static void dgx_tq_fine_through(const dgx_tq_run_t *r, const uint32_t *fine, uint16_t *at, int x, int y,
                                                          const dgx_tq_around_t *o)
{
    const uint8_t  i[4] = {r->base[o->ra + o->ua], r->base[o->ra + o->ub], r->base[o->rb + o->ua], r->base[o->rb + o->ub]};
    uint32_t       c[4], a[4], alpha;
    for (int k = 0; k < 4; ++k) c[k] = fine[i[k]], a[k] = r->alphas[i[k]];
    if (!(a[0] | a[1] | a[2] | a[3])) return;
    const uint16_t color = dgx_tq_fine_weighted(c, a, o->fu, o->fv, x, y, &alpha);
    dgx_tq_over(at, color, alpha, r->paper, r->paper_color);
}

DGX_ASIDE static __attribute__((aligned(16))) void dgx_tq_fine_bilinear(const dgx_tq_run_t *r, const uint32_t *fine, uint16_t *at, int x, int y, int n,
                                                                        const dgx_tq_piece_t *p)
{
    const uint8_t *const alphas = r->alphas;
    int32_t              s = p->s, v = p->v, ds = p->ds, dv = p->dv;
    dgx_tq_fine_t        threshold[4];
    dgx_tq_fine_row(threshold, x, y);
    for (int k = 0; k < n; ++k, ++at) {
        const dgx_tq_around_t o  = dgx_tq_around(r->pitch, r->umax, r->vmax, s, v);
        const uint8_t *const  ra = r->base + o.ra, *const rb = r->base + o.rb;
        const uint32_t        i00 = ra[o.ua], i10 = ra[o.ub], i01 = rb[o.ua], i11 = rb[o.ub];
        s += ds, v += dv, ds += p->dds, dv += p->ddv;
        if (alphas && (alphas[i00] & alphas[i10] & alphas[i01] & alphas[i11]) != 255u) {
            dgx_tq_fine_through(r, fine, at, x + k, y, &o);
            continue;
        }
        const dgx_tq_fine_t left = dgx_tq_fine_down(fine[i00], fine[i01], o.fv), right = dgx_tq_fine_down(fine[i10], fine[i11], o.fv);
        *at                      = dgx_tq_swap(dgx_tq_fine_across(&left, &right, o.fu, &threshold[k & 3]));
    }
}

/* a row of the texture, its columns mixed first, as dgx_tq_level_loop() goes; the highest bit marks a column that is not opaque */
DGX_ASIDE static __attribute__((aligned(16))) void dgx_tq_fine_level(const dgx_tq_run_t *r, const uint32_t *fine, uint16_t *at, int x, int y, int n,
                                                                     const dgx_tq_piece_t *p)
{
    dgx_tq_around_t      o    = dgx_tq_around(r->pitch, r->umax, r->vmax, 0, p->v);
    const uint8_t *const row  = r->base + o.ra, *const alphas = r->alphas;
    const int            down = o.rb - o.ra, umax = r->umax;
    const int32_t        ds   = p->ds;
    const int            step = ds < 0 ? -ds : ds, most = step ? ((DGX_TQ_COLUMNS - 2) << 16) / step : n;
    int32_t              s    = p->s - DGX_TQ_CENTRE;
    dgx_tq_fine_t        columns[DGX_TQ_COLUMNS], threshold[4];
    while (n > 0) {
        const int count = n < most ? n : most;
        const int here = s >> 16, there = (s + (count - 1) * ds) >> 16, left = here < there ? here : there, right = (here < there ? there : here) + 1;
        uint32_t  through = 0;
        {
            const uint32_t fv = o.fv;
            dgx_tq_fine_t *to = columns;
            for (int i = left; i <= right; ++i, ++to) {
                const uint8_t *const texel = row + ((unsigned)i <= (unsigned)umax ? i : i < 0 ? 0 : umax);
                const uint32_t       a = texel[0], b = texel[down];
                *to = dgx_tq_fine_down(fine[a], fine[b], fv);
                if (alphas && (alphas[a] & alphas[b]) != 255u) to->rb |= 0x80000000u, through = 1;
            }
        }
        int32_t t = s - left * 65536; /* from the first of the columns */
        dgx_tq_fine_row(threshold, x, y);
        for (int k = 0; k < count; ++k, ++at, t += ds) {
            const dgx_tq_fine_t *const c = columns + (t >> 16);
            if (through && (int32_t)(c[0].rb | c[1].rb) < 0) {
                const int u = (t >> 16) + left;
                o.ua = dgx_tq_clamp(u, umax), o.ub = dgx_tq_clamp(u + 1, umax), o.fu = (uint32_t)(t & 0xffff) >> 11;
                dgx_tq_fine_through(r, fine, at, x + k, y, &o);
                continue;
            }
            *at = dgx_tq_swap(dgx_tq_fine_across(&c[0], &c[1], (uint32_t)(t & 0xffff) >> 11, &threshold[k & 3]));
        }
        n -= count, s += count * ds, x += count;
    }
}

/* the pixels taken one by one: an opacity for every texel, alpha_map, and colors that got no memory */
DGX_ASIDE static void dgx_tq_fine_sampled(const dgx_tq_t *t, uint16_t *at, int x, int n, const dgx_tq_piece_t *p)
{
    const dgx_texture_quad_t *q     = t->q;
    const bool                paper = (q->flags & DGX_TEXTURE_PAPER) != 0;
    int32_t                   s = p->s, v = p->v, ds = p->ds, dv = p->dv;
    for (int k = 0; k < n; ++k, s += ds, v += dv, ds += p->dds, dv += p->ddv) {
        uint32_t       alpha;
        const uint16_t color = dgx_tq_fine_sample(t, s, v, x + k, &alpha);
        dgx_tq_over(at + k, color, alpha, paper, (uint16_t)q->paper);
    }
}

/* dgx_tq_inside() dithered: n pixels from x on, in memory */
DGX_ASIDE static void dgx_tq_fine_inside(const dgx_tq_t *t, uint16_t *at, int x, int n, dgx_tq_map_t *map)
{
    const dgx_tq_run_t r        = dgx_tq_run_of(t);
    const bool         bilinear = (t->q->flags & DGX_TEXTURE_BILINEAR) != 0, sampled = t->alpha_map || !t->fine;
    while (n > 0) {
        dgx_tq_piece_t p;
        const int      k     = dgx_tq_piece(map, n, &p);
        const bool     level = bilinear && !map->half && !p.dv && p.ds <= DGX_TQ_LEVEL_STEP && p.ds >= -DGX_TQ_LEVEL_STEP;
        if (sampled) dgx_tq_fine_sampled(t, at, x, k, &p);
        else (level ? dgx_tq_fine_level : bilinear ? dgx_tq_fine_bilinear : dgx_tq_fine_nearest)(&r, t->fine, at, x, t->y, k, &p);
        at += k, x += k, n -= k;
    }
}

/*
 * ---- The same on a screen of 8 bits ----
 *
 * A pixel there is a value: an index, or an amount of ink. It is copied, or
 * mixed as ink, or mixed in colors and brought back to an index by a table of
 * the colors of 12 bits.
 */

/* the cell of q->inverse an RGB565 color is in */
static inline uint32_t dgx_tq8_cell(uint16_t c)
{
    return (uint32_t)(c >> 12) << 8 | (uint32_t)(c >> 7 & 15u) << 4 | (uint32_t)(c >> 1 & 15u);
}

/* the value of an 8-bit texel as the screen has it, and its opacity */
static inline uint8_t dgx_tq8_texel(const dgx_tq_t *t, int u, int v, uint32_t *alpha)
{
    const dgx_texture_quad_t *q = t->q;
    const uint8_t             i = t->texels[(size_t)(q->ty + v) * (size_t)t->pitch + (size_t)(q->tx + u)];
    *alpha                      = q->alpha ? q->alpha[i] : 255u;
    if (t->alpha_map && *alpha) {
        const uint32_t m = t->alpha_map[(size_t)(q->ty + v) * (size_t)t->alpha_pitch + (size_t)(q->tx + u)];
        *alpha           = *alpha == 255u ? m : (*alpha * m + 127u) / 255u;
    }
    return q->remap ? q->remap[i] : i;
}

/* the ink of the texture at (s, v), and its opacity, as dgx_tq_sample() gives a color */
static uint32_t dgx_tq8_ink(const dgx_tq_t *t, int32_t s, int32_t v, uint32_t *alpha)
{
    const dgx_texture_quad_t *q = t->q;
    if (!(q->flags & DGX_TEXTURE_BILINEAR)) return dgx_tq8_texel(t, dgx_tq_clamp(s >> 16, q->tw - 1), dgx_tq_clamp(v >> 16, q->th - 1), alpha);
    const int32_t  s0 = s - DGX_TQ_CENTRE, v0 = v - DGX_TQ_CENTRE;
    const int      u0 = s0 >> 16, w0 = v0 >> 16;
    const uint32_t fu = (uint32_t)(s0 & 0xffff) >> 11, fv = (uint32_t)(v0 & 0xffff) >> 11;
    const int      ua = dgx_tq_clamp(u0, q->tw - 1), ub = dgx_tq_clamp(u0 + 1, q->tw - 1);
    const int      va = dgx_tq_clamp(w0, q->th - 1), vb = dgx_tq_clamp(w0 + 1, q->th - 1);
    uint32_t       a00, a10, a01, a11;
    const uint32_t c00 = dgx_tq8_texel(t, ua, va, &a00), c10 = dgx_tq8_texel(t, ub, va, &a10);
    const uint32_t c01 = dgx_tq8_texel(t, ua, vb, &a01), c11 = dgx_tq8_texel(t, ub, vb, &a11);
    const uint32_t w00 = (32u - fu) * (32u - fv) * a00, w10 = fu * (32u - fv) * a10, w01 = (32u - fu) * fv * a01, w11 = fu * fv * a11;
    const uint32_t sum = w00 + w10 + w01 + w11;
    *alpha             = sum / 1024u;
    return sum ? (c00 * w00 + c10 * w10 + c01 * w01 + c11 * w11 + sum / 2u) / sum : 0u;
}

/* the value that lies at x, when it can be told: the paper, the memory, the screen read; -1 when not */
static int dgx_tq8_under(const dgx_tq_t *t, int x)
{
    if (t->q->flags & DGX_TEXTURE_PAPER) return (uint8_t)t->q->paper;
    if (t->memory) return t->memory[t->y * t->memory_pitch + x];
    return t->read ? (uint8_t)t->dst->get_pixel(t->dst, x, t->y) : -1;
}

/* the pixel x of the row, by the point of the texture at it and the share of it the quad covers, 1 to 32 */
DGX_ASIDE static void dgx_tq8_put(dgx_tq_t *t, int x, int32_t s, int32_t v, uint32_t cover)
{
    const dgx_texture_quad_t *q = t->q;
    uint32_t                  alpha, value;
    if (q->flags & DGX_TEXTURE_INK) {
        value            = dgx_tq8_ink(t, s, v, &alpha);
        const uint32_t w = alpha == 255u ? cover : (cover * alpha + 127u) / 255u;
        if (w < 32u) {
            const int under = w ? dgx_tq8_under(t, x) : -1;
            if (under < 0 && w < 16u) {
                dgx_tq_flush(t);
                return;
            }
            if (under >= 0) value = ((uint32_t)under * (32u - w) + value * w + 16u) / 32u;
        }
    } else if (q->inverse) {
        const bool nearest = t->indexed && !(q->flags & DGX_TEXTURE_BILINEAR);
        /* a texel with nothing to mix is copied, when the two tables are one or there is a remap from one to the other */
        const bool copied = nearest && (q->remap || !q->screen_lut);
        value             = copied ? dgx_tq8_texel(t, dgx_tq_clamp(s >> 16, q->tw - 1), dgx_tq_clamp(v >> 16, q->th - 1), &alpha) : 0u;
        const uint16_t  color  = dgx_tq_sample(t, s, v, &alpha);
        const uint32_t  w      = alpha == 255u ? cover : (cover * alpha + 127u) / 255u;
        const uint16_t *colors = q->screen_lut ? q->screen_lut : q->lut;
        const int       under  = w && w < 32u && colors ? dgx_tq8_under(t, x) : -1;
        if (under < 0 && w < 16u) {
            dgx_tq_flush(t);
            return;
        }
        if (under >= 0) value = q->inverse[dgx_tq8_cell(dgx_alpha_mix16(colors[under], color, w))];
        else if (!copied) value = q->inverse[dgx_tq8_cell(color)];
    } else {
        value = dgx_tq8_texel(t, dgx_tq_clamp(s >> 16, q->tw - 1), dgx_tq_clamp(v >> 16, q->th - 1), &alpha);
        if (alpha < 128u || cover < 16u) {
            dgx_tq_flush(t);
            return;
        }
    }
    if (t->memory) {
        t->memory[t->y * t->memory_pitch + x] = (uint8_t)value;
        return;
    }
    if (t->run_n && t->run_x + t->run_n != x) dgx_tq_flush(t);
    if (!t->run_n) {
        if (t->dst->wait) t->dst->wait(t->dst);
        t->run_x = x;
    }
    ((uint8_t *)t->row)[t->run_n++] = (uint8_t)value;
}

/* the value by the point (s, v) of a texture with nothing left out */
static inline __attribute__((always_inline)) uint8_t dgx_tq8_nearest(const uint8_t *base, int pitch, int umax, int vmax, int32_t s, int32_t v)
{
    int u = s >> 16, w = v >> 16;
    u = u < 0 ? 0 : u > umax ? umax : u;
    w = w < 0 ? 0 : w > vmax ? vmax : w;
    return base[w * pitch + u];
}

/* n pixels the quad covers whole, from x on; a texture that is copied with nothing left out, in memory, by loops of its own */
DGX_ASIDE static __attribute__((aligned(16))) void dgx_tq8_inside(dgx_tq_t *t, int x, int n, dgx_tq_map_t *map)
{
    const dgx_texture_quad_t *q      = t->q;
    const bool                copied = t->memory && !(q->flags & DGX_TEXTURE_INK) && !q->inverse && !q->alpha && !t->alpha_map;
    while (n > 0) {
        dgx_tq_piece_t p;
        const int      count = dgx_tq_piece(map, n, &p), end = x + count;
        int32_t        s = p.s, v = p.v, ds = p.ds, dv = p.dv;
        n -= count;
        if (!copied) {
            for (; x < end; ++x, s += ds, v += dv, ds += p.dds, dv += p.ddv)
                dgx_tq8_put(t, x, s, v, 32u);
            continue;
        }
        uint8_t       *out   = t->memory + t->y * t->memory_pitch;
        const uint8_t *remap = q->remap, *base = t->texels + q->ty * t->pitch + q->tx;
        const int      pitch = t->pitch, umax = q->tw - 1, vmax = q->th - 1;
        if (remap)
            for (; x < end; ++x, s += ds, v += dv, ds += p.dds, dv += p.ddv)
                out[x] = remap[dgx_tq8_nearest(base, pitch, umax, vmax, s, v)];
        else
            for (; x < end; ++x, s += ds, v += dv, ds += p.dds, dv += p.ddv)
                out[x] = dgx_tq8_nearest(base, pitch, umax, vmax, s, v);
    }
}

/* w pixels, one at least, of a row of dgx_tq_flat() with the colors of a table: a function of its own, so that its loops keep to the registers */
DGX_ASIDE static __attribute__((aligned(16))) void dgx_tq_flat_row(const dgx_tq_run_t *r, const uint8_t *from, uint16_t *at, int w)
{
    const uint8_t *const  alphas = r->alphas;
    const uint16_t *const lut    = r->lut;
    const bool            paper = r->paper;
    const uint16_t        paper_color = r->paper_color;
    if (!alphas) {
        for (int i = 0; i < w; ++i) at[i] = dgx_tq_swap(lut[from[i]]);
        return;
    }
    for (int i = 0; i < w; ++i) {
        const uint8_t  index = from[i];
        const uint32_t a     = alphas[index];
        if (a == 255u) at[i] = dgx_tq_swap(lut[index]);
        else if (a) dgx_tq_over(at + i, lut[index], a, paper, paper_color);
    }
}

/*
 * The region upright at whole pixels, as large as it is: the pixel (x, y) has
 * the texel (u, v) alone, whatever the sampling and the edges, and so on to
 * the right and down, w by h of them, all on the screen, a virtual one with
 * its rows in memory. Rows with nothing to look at are copied.
 */
DGX_ASIDE static __attribute__((aligned(16))) void dgx_tq_flat(dgx_tq_t *t, int x, int y, int u, int v, int w, int h)
{
    const dgx_texture_quad_t *q      = t->q;
    const dgx_tq_run_t        r      = dgx_tq_run_of(t);
    const int                 bytes  = t->bits / 8;
    const bool                same   = t->indexed == (t->bits == 8) && !t->alpha_map;
    const bool                copied = same && (t->indexed ? !q->alpha && !q->remap && !q->inverse : !r.keyed);
    for (; h > 0; --h, ++y, ++v) {
        uint8_t *to = t->memory + y * t->memory_pitch + x * bytes;
        if (copied) {
            const uint8_t *from = r.base + v * r.pitch + u * bytes;
            /* a screen may be its own texture; memmove() is the slower of the two on the ESP32 */
            if (t->texels == t->memory) memmove(to, from, (size_t)(w * bytes));
            else memcpy(to, from, (size_t)(w * bytes));
        } else if (t->bits == 8) {
            dgx_tq_map_t map = {.s = (u - x) * 65536 + 32768, .v = v * 65536 + 32768, .ds = 65536, .k = x};
            t->y             = y;
            dgx_tq8_inside(t, x, w, &map);
        } else if (t->indexed && !t->alpha_map && r.lut) {
            dgx_tq_flat_row(&r, r.base + v * r.pitch + u, (uint16_t *)to, w);
        } else {
            uint16_t *at = (uint16_t *)to;
            for (int i = 0; i < w; ++i) {
                uint32_t       a;
                const uint16_t color = dgx_tq_texel(t, u + i, v, &a);
                dgx_tq_over(at + i, color, a, r.paper, r.paper_color);
            }
        }
    }
}

/* dgx_tq_flat() dithered */
DGX_ASIDE static __attribute__((aligned(16))) void dgx_tq_fine_flat(dgx_tq_t *t, int x, int y, int u, int v, int w, int h)
{
    const dgx_tq_run_t r = dgx_tq_run_of(t);
    for (; h > 0; --h, ++y, ++v) {
        uint16_t      *at = (uint16_t *)(t->memory + y * t->memory_pitch) + x;
        uint32_t       threshold[4], a;
        const uint8_t *from = r.base + v * r.pitch + u, *const alphas = r.alphas;
        const uint32_t *fine = t->fine;
        dgx_dither_row(threshold, x, y);
        if (!fine || t->alpha_map) {
            for (int i = 0; i < w; ++i) {
                const uint32_t c = dgx_tq_fine_texel(t, u + i, v, &a);
                dgx_tq_over(at + i, dgx_dither_565(c + threshold[i & 3]), a, r.paper, r.paper_color);
            }
        } else if (!alphas) {
            for (int i = 0; i < w; ++i) at[i] = dgx_tq_swap(dgx_dither_565(fine[from[i]] + threshold[i & 3]));
        } else {
            for (int i = 0; i < w; ++i) {
                const uint8_t index = from[i];
                a                   = alphas[index];
                if (!a) continue;
                const uint16_t color = dgx_dither_565(fine[index] + threshold[i & 3]);
                if (a == 255u) at[i] = dgx_tq_swap(color);
                else dgx_tq_over(at + i, color, a, r.paper, r.paper_color);
            }
        }
    }
}

/*
 * The sides of a quad for its soft edges. A side cuts the square of a pixel
 * while the centre of the pixel is closer to it than half of |nx| + |ny|, the
 * farthest a corner of the square lies from the centre along the normal; the
 * coverage goes in 32 steps, so a side that cuts off less than 1/64 of the
 * pixel is taken to leave it whole, or, from outside, to cover nothing of it.
 */
typedef struct {
    float   nx[4], ny[4];    /* the normals, inward, of length 1 */
    float   far[4], near[4]; /* (a + b) / 2 and (a - b) / 2 of a >= b, |nx| and |ny| */
    float   lin[4], tri[4];  /* 1 / a and 1 / (2 a b): a division is a call of the library on the S3 */
    int32_t whole[4];        /* in 1/256 px: from this far inside the side leaves the pixel whole, from this far outside empty */
} dgx_tq_sides_t;

/* the distance from a side, in 1/256 px, from which it cuts off less than 1/64 of a pixel */
static int32_t dgx_tq_whole(float a, float b)
{
    const float eps = 1.0f / 64.0f;
    const float d   = b > 2.0f * a * eps ? (a + b) * 0.5f - sqrtf(2.0f * a * b * eps) : (0.5f - eps) * a;
    return (int32_t)ceilf(d * 256.0f);
}

/*
 * The share of a pixel inside side i whose distance from its centre is d,
 * positive inside, a >= b the two parts of the normal: while the side crosses
 * two opposite edges of the square the share is linear in d, past that it
 * cuts a corner off the square, a triangle.
 */
static float dgx_tq_half_plane(const dgx_tq_sides_t *s, int i, float d)
{
    if (d > s->near[i]) {
        const float t = s->far[i] - d;
        return 1.0f - t * t * s->tri[i];
    }
    if (d < -s->near[i]) {
        const float t = s->far[i] + d;
        return t * t * s->tri[i];
    }
    return 0.5f + d * s->lin[i];
}

/* the area of the square of a pixel left by the sides of `cut`: the square cut by each in turn */
static float dgx_tq_clipped(const dgx_tq_sides_t *s, const int32_t *dist, unsigned cut)
{
    float x[12] = {-0.5f, 0.5f, 0.5f, -0.5f}, y[12] = {-0.5f, -0.5f, 0.5f, 0.5f}, cx[12], cy[12];
    int   n = 4;
    for (int i = 0; i < 4; ++i) {
        if (!(cut >> i & 1u)) continue;
        const float nx = s->nx[i], ny = s->ny[i], d = (float)dist[i] * (1.0f / 256.0f);
        int         m = 0;
        for (int k = 0; k < n; ++k) {
            const int   j  = k + 1 == n ? 0 : k + 1;
            const float fk = nx * x[k] + ny * y[k] + d, fj = nx * x[j] + ny * y[j] + d;
            if (fk >= 0) cx[m] = x[k], cy[m] = y[k], ++m;
            if ((fk >= 0) != (fj >= 0)) {
                const float u = fk / (fk - fj);
                cx[m] = x[k] + (x[j] - x[k]) * u, cy[m] = y[k] + (y[j] - y[k]) * u, ++m;
            }
        }
        if (m < 3) return 0.0f;
        for (int k = 0; k < m; ++k) x[k] = cx[k], y[k] = cy[k];
        n = m;
    }
    float area2 = 0;
    for (int k = 0; k < n; ++k) {
        const int j = k + 1 == n ? 0 : k + 1;
        area2 += x[k] * y[j] - x[j] * y[k];
    }
    return (area2 < 0 ? -area2 : area2) * 0.5f;
}

/*
 * The coverage of a pixel by a soft edge, 0 to 32: the share of the pixel
 * inside the quad, its area counted exactly, as the shapes of shape.c count
 * it. One side across the pixel gives it in closed form; two or more, at a
 * corner or across a thin quad, by the square cut by each. Out of line: only
 * the pixels of the edges come here.
 */
static __attribute__((noinline)) uint32_t dgx_tq_cover(const dgx_tq_sides_t *s, const int32_t *dist)
{
    unsigned cut = 0;
    int      one = 0, count = 0;
    for (int i = 0; i < 4; ++i) {
        if (dist[i] >= s->whole[i]) continue;
        if (dist[i] <= -s->whole[i]) return 0;
        cut |= 1u << i, one = i, ++count;
    }
    if (!count) return 32;
    const float area = count == 1 ? dgx_tq_half_plane(s, one, (float)dist[one] * (1.0f / 256.0f)) : dgx_tq_clipped(s, dist, cut);
    const int   c    = (int)(area * 32.0f + 0.5f);
    return c <= 0 ? 0u : c >= 32 ? 32u : (uint32_t)c;
}

/* the colors of a table of RGB888 made ready for the dither; NULL with no memory for them, and each is made where it is put */
DGX_ASIDE static uint32_t *dgx_tq_fine_table(const uint8_t (*rgb)[3])
{
    uint32_t *fine = malloc(256u * sizeof *fine);
    for (int i = 0; fine && i < 256; ++i) fine[i] = dgx_dither_color(rgb[i][0], rgb[i][1], rgb[i][2]);
    return fine;
}

/* the quad with the colors of its table of RGB888 cut down to 16 bits, in `lut` */
DGX_ASIDE static esp_err_t dgx_tq_cut_into(dgx_screen_t *scr, const dgx_texture_quad_t *q, uint16_t *lut)
{
    dgx_texture_quad_t with = *q;
    dgx_lut_from_rgb(lut, 0, 256, q->rgb);
    with.lut = lut;
    return dgx_draw_texture_quad_with(scr, &with);
}

DGX_ASIDE static esp_err_t dgx_tq_cut_on_stack(dgx_screen_t *scr, const dgx_texture_quad_t *q)
{
    uint16_t lut[256];
    return dgx_tq_cut_into(scr, q, lut);
}

/* a table of RGB888 without the dither is one of 16 bits, made for the call, on the stack when the heap has no 512 bytes */
DGX_ASIDE static esp_err_t dgx_tq_cut(dgx_screen_t *scr, const dgx_texture_quad_t *q)
{
    uint16_t *lut = malloc(256u * sizeof *lut);
    if (!lut) return dgx_tq_cut_on_stack(scr, q);
    const esp_err_t err = dgx_tq_cut_into(scr, q, lut);
    free(lut);
    return err;
}

esp_err_t dgx_draw_texture_quad_with(dgx_screen_t *scr, const dgx_texture_quad_t *q)
{
    if (!scr || !q || !q->texture) return ESP_ERR_INVALID_ARG;
    if (q->tw <= 0 || q->th <= 0) return ESP_OK;
    const int turns = dgx_texture_turns(q->x, q->y);
    if (turns == DGX_TEXTURE_BENT) {
        ESP_LOGE(TAG, "the quad is not convex: its sides cross or it bends inward");
        return ESP_ERR_INVALID_ARG;
    }
    const bool eight = scr->color_bits == 8;
    if ((scr->color_bits != 16 && !eight) || !scr->set_area || !scr->write_area) return ESP_ERR_NOT_SUPPORTED;
    dgx_screen_t *texture = q->texture;
    const bool    indexed = texture->color_bits == 8;
    /* the color of a 16-bit texel on a screen of indices is found by the table; amounts of ink are of 8 bits */
    if (eight && !indexed && (!q->inverse || (q->flags & DGX_TEXTURE_INK))) return ESP_ERR_NOT_SUPPORTED;
    if ((texture->color_bits != 16 && !indexed) || !dgx_vscreen_is_linear(texture)) return ESP_ERR_NOT_SUPPORTED;
    /* the texels of a 16-bit texture are read as 16-bit words, which an odd address does not take on every chip */
    if (!indexed && ((uintptr_t)((dgx_vscreen_t *)texture)->v_array & 1u)) {
        ESP_LOGE(TAG, "the pixels of a 16-bit texture start at an odd address, %p", (const void *)((dgx_vscreen_t *)texture)->v_array);
        return ESP_ERR_INVALID_ARG;
    }
    const bool dither = (q->flags & DGX_TEXTURE_DITHER) != 0;
    if (dither && (!indexed || eight || !q->rgb)) {
        ESP_LOGE(TAG, "DGX_TEXTURE_DITHER takes an 8-bit texture with a table of RGB888, rgb, on a screen of 16 bits");
        return ESP_ERR_INVALID_ARG;
    }
    if (indexed && !q->lut && !dither && (!eight || (q->inverse && !(q->flags & DGX_TEXTURE_INK)))) {
        if (q->rgb) return dgx_tq_cut(scr, q);
        ESP_LOGE(TAG, "an 8-bit texture takes the table of its colors, lut or rgb");
        return ESP_ERR_INVALID_ARG;
    }
    dgx_screen_t *alpha_map = q->alpha_map;
    if (alpha_map && (alpha_map->color_bits != 8 || !dgx_vscreen_is_linear(alpha_map))) return ESP_ERR_NOT_SUPPORTED;
    if (alpha_map && (alpha_map->width < texture->width || alpha_map->height < texture->height)) {
        ESP_LOGE(TAG, "alpha map %dx%d is smaller than the %dx%d texture", alpha_map->width, alpha_map->height, texture->width, texture->height);
        return ESP_ERR_INVALID_ARG;
    }
    if (q->tx < 0 || q->ty < 0 || q->tw > texture->width - q->tx || q->th > texture->height - q->ty || q->tx + q->tw > INT16_MAX ||
        q->ty + q->th > INT16_MAX) {
        ESP_LOGE(TAG, "texture region %d,%d %dx%d is outside the %dx%d texture", q->tx, q->ty, q->tw, q->th, texture->width, texture->height);
        return ESP_ERR_INVALID_ARG;
    }
    /*
     * The corners in pixels from (ox, oy), the pixel of the first corner, and
     * the pixels from there too: the quad moved by whole pixels is the same
     * numbers, so its pixels are the same, moved.
     */
    const int ox = q->x[0] >= 0 ? q->x[0] / DGX_SUBPIXEL : -((-q->x[0] + DGX_SUBPIXEL - 1) / DGX_SUBPIXEL);
    const int oy = q->y[0] >= 0 ? q->y[0] / DGX_SUBPIXEL : -((-q->y[0] + DGX_SUBPIXEL - 1) / DGX_SUBPIXEL);
    float     X[4], Y[4], x_lo, x_hi, y_lo, y_hi;
    for (int i = 0; i < 4; ++i) X[i] = (float)(q->x[i] - ox * DGX_SUBPIXEL) / DGX_SUBPIXEL, Y[i] = (float)(q->y[i] - oy * DGX_SUBPIXEL) / DGX_SUBPIXEL;
    x_lo = x_hi = X[0], y_lo = y_hi = Y[0];
    for (int i = 1; i < 4; ++i) {
        if (X[i] < x_lo) x_lo = X[i];
        if (X[i] > x_hi) x_hi = X[i];
        if (Y[i] < y_lo) y_lo = Y[i];
        if (Y[i] > y_hi) y_hi = Y[i];
    }
    if (x_hi - x_lo > (float)INT16_MAX || y_hi - y_lo > (float)INT16_MAX) {
        ESP_LOGE(TAG, "quad is wider than 32767 pixels");
        return ESP_ERR_INVALID_ARG;
    }
    /* twice the signed area: positive when the corners go clockwise on the screen */
    float area2 = 0;
    for (int i = 0; i < 4; ++i) area2 += X[i] * Y[(i + 1) & 3] - X[(i + 1) & 3] * Y[i];
    /* a triangle or less has no map of the square onto it: it draws nothing, as a quad of no area */
    if (turns == DGX_TEXTURE_FLAT || (area2 > -1e-3f && area2 < 1e-3f)) return ESP_OK;
    const bool  soft   = (q->flags & DGX_TEXTURE_SOFT) != 0;
    /* upright at whole pixels and as large as the region, in memory */
    const bool flat = dgx_vscreen_is_linear(scr) && q->x[0] == q->x[3] && q->x[1] == q->x[2] && q->y[0] == q->y[1] && q->y[2] == q->y[3] &&
                      !((q->x[0] | q->y[0]) & (DGX_SUBPIXEL - 1)) && q->x[1] - q->x[0] == q->tw * DGX_SUBPIXEL &&
                      q->y[3] - q->y[0] == q->th * DGX_SUBPIXEL;
    const float margin = soft && !flat ? 0.71f : 0.0f;
    /* the box of the pixels the quad may touch: a soft edge reaches a pixel whose centre is up to half a diagonal outside */
    int bx0 = ox + (int)floorf(x_lo - margin - 0.5f), bx1 = ox + (int)ceilf(x_hi + margin - 0.5f);
    int by0 = oy + (int)floorf(y_lo - margin - 0.5f), by1 = oy + (int)ceilf(y_hi + margin - 0.5f);
    if (dgx_clip_misses(scr, bx0, bx1, by0, by1)) return ESP_OK;
    /* the sides: a distance from each, positive inside, in 1/256 of a pixel at the centre of a pixel, and its step along a row */
    const float orient = area2 > 0 ? 1.0f : -1.0f;
    float          nx[4], ny[4], nc[4];
    dgx_tq_sides_t sides = {0};
    for (int i = 0; i < 4; ++i) {
        const int   j = (i + 1) & 3;
        const float ex = X[j] - X[i], ey = Y[j] - Y[i], len = sqrtf(ex * ex + ey * ey);
        if (len < 1e-6f) {
            nx[i] = ny[i] = 0, nc[i] = 1e9f; /* a corner given twice: a triangle, no side here */
            continue;
        }
        nx[i] = -ey / len * orient, ny[i] = ex / len * orient;
        nc[i] = -(nx[i] * X[i] + ny[i] * Y[i]);
        const float ax = fabsf(nx[i]), ay = fabsf(ny[i]), sa = ax > ay ? ax : ay, sb = ax > ay ? ay : ax;
        sides.nx[i] = nx[i], sides.ny[i] = ny[i];
        sides.far[i] = (sa + sb) * 0.5f, sides.near[i] = (sa - sb) * 0.5f;
        sides.lin[i] = 1.0f / sa, sides.tri[i] = sb > 1e-6f ? 0.5f / (sa * sb) : 0.0f;
        sides.whole[i] = dgx_tq_whole(sa, sb);
    }
    /* the map from the screen to the region of the texture, u and v in texels: the inverse of the square onto the quad */
    /*
     * The corners of a parallelogram, each rounded to 1/16 px, are off one by
     * up to two sixteenths: such a quad is mapped as a parallelogram, the mean
     * of its opposite sides, each corner off by 1/32 px at most. The edges are
     * where the corners are.
     */
    const int  off_x = q->x[0] - q->x[1] + q->x[2] - q->x[3], off_y = q->y[0] - q->y[1] + q->y[2] - q->y[3];
    const bool parallelogram = off_x >= -2 && off_x <= 2 && off_y >= -2 && off_y <= 2;
    float      a, b, c, d, e, f, g = 0, h = 0;
    if (parallelogram) {
        a = (X[1] - X[0] + X[2] - X[3]) * 0.5f, b = (X[3] - X[0] + X[2] - X[1]) * 0.5f, c = (X[0] + X[1] + X[2] + X[3]) * 0.25f - (a + b) * 0.5f;
        d = (Y[1] - Y[0] + Y[2] - Y[3]) * 0.5f, e = (Y[3] - Y[0] + Y[2] - Y[1]) * 0.5f, f = (Y[0] + Y[1] + Y[2] + Y[3]) * 0.25f - (d + e) * 0.5f;
    } else {
        const float dx1 = X[1] - X[2], dx2 = X[3] - X[2], dx3 = X[0] - X[1] + X[2] - X[3];
        const float dy1 = Y[1] - Y[2], dy2 = Y[3] - Y[2], dy3 = Y[0] - Y[1] + Y[2] - Y[3];
        const float den = dx1 * dy2 - dx2 * dy1;
        if (den > -1e-9f && den < 1e-9f) return ESP_OK;
        g = (dx3 * dy2 - dx2 * dy3) / den, h = (dx1 * dy3 - dx3 * dy1) / den;
        a = X[1] - X[0] + g * X[1], b = X[3] - X[0] + h * X[3], c = X[0];
        d = Y[1] - Y[0] + g * Y[1], e = Y[3] - Y[0] + h * Y[3], f = Y[0];
    }
    /* the adjugate: s = (A x + B y + C) / (G x + H y + I), t likewise */
    const float A = e - f * h, B = c * h - b, C = b * f - c * e;
    const float D = f * g - d, E = a - c * g, F = c * d - a * f;
    const float G = d * h - e * g, H = b * g - a * h, I = a * e - b * d;
    if (I > -1e-12f && I < 1e-12f && parallelogram) return ESP_OK;

    /* on a screen of 8 bits the value that is left out is one of no opacity */
    dgx_texture_quad_t keyed;
    uint8_t            keyed_alpha[256];
    if (eight && indexed && (q->flags & DGX_TEXTURE_KEY)) {
        keyed = *q;
        if (q->alpha) memcpy(keyed_alpha, q->alpha, sizeof(keyed_alpha));
        else memset(keyed_alpha, 255, sizeof(keyed_alpha));
        keyed_alpha[(uint8_t)q->key] = 0;
        keyed.alpha                  = keyed_alpha;
        q                            = &keyed;
    }
    uint32_t *fine = dither ? dgx_tq_fine_table(q->rgb) : NULL;
    dgx_tq_t  t    = {
        .fine    = fine,
        .dst     = scr,
        .q       = q,
        .texels  = ((dgx_vscreen_t *)texture)->v_array,
        .pitch   = indexed ? texture->width : texture->width * 2,
        .indexed = indexed,
        .read    = dgx_screen_is_readable(scr),
        .bits    = (uint8_t)scr->color_bits,
    };
    if (alpha_map) t.alpha_map = ((dgx_vscreen_t *)alpha_map)->v_array, t.alpha_pitch = alpha_map->width;
    if (dgx_vscreen_is_linear(scr)) t.memory = ((dgx_vscreen_t *)scr)->v_array, t.memory_pitch = eight ? scr->width : scr->width * 2;
    const uint32_t row_bytes = (uint32_t)scr->width * (eight ? 1u : 2u);
    /* a screen not in memory takes the runs from a row, written 16 bits at a time */
    t.row = scr->draw_buffer && scr->draw_buffer_len >= row_bytes && (eight || !((uintptr_t)scr->draw_buffer & 1u)) ? (uint16_t *)scr->draw_buffer : NULL;
    uint16_t *own_row = NULL;
    if (!t.row && !t.memory) {
        t.row = own_row = heap_caps_malloc(row_bytes, MALLOC_CAP_DMA);
        if (!own_row) {
            ESP_LOGE(TAG, "failed to allocate a %u-byte row", (unsigned)row_bytes);
            free(fine);
            return ESP_ERR_NO_MEM;
        }
    }
    const int cl = dgx_clip_left(scr), cr = dgx_clip_right(scr), ct = dgx_clip_top(scr), cb = dgx_clip_bottom(scr);
    if (by0 < ct) by0 = ct;
    if (by1 > cb - 1) by1 = cb - 1;
    if (flat) {
        /* no row is without a pixel, and nothing of it past the sides of the quad */
        const int x0 = ox > cl ? ox : cl, x1 = ox + q->tw < cr ? ox + q->tw : cr;
        const int y0 = oy > ct ? oy : ct, y1 = oy + q->th < cb ? oy + q->th : cb;
        (dither ? dgx_tq_fine_flat : dgx_tq_flat)(&t, x0, y0, x0 - ox, y0 - oy, x1 - x0, y1 - y0);
        free(fine);
        dgx_screen_touch(scr, x0, x1 - 1, y0, y1 - 1);
        return ESP_OK;
    }
    const int32_t tw16 = q->tw * 65536, th16 = q->th * 65536;
    /* a texture with no transparent texel goes inside the quad by dgx_tq_inside() to any screen */
    const bool    opaque   = !indexed && !(q->flags & DGX_TEXTURE_KEY) && !alpha_map;
    /* a side at least this far from the centre of a pixel, in 1/256 px, leaves the pixel whole */
    int32_t inside[4], step[4]; /* and how much farther the side is a pixel on */
    float   slope[4];           /* how far right the side goes in a row */
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) & 3;
        inside[i]   = soft ? sides.whole[i] : 0;
        step[i]     = nc[i] > 1e8f ? 0 : (int32_t)lroundf(nx[i] * 256.0f);
        slope[i]    = Y[j] == Y[i] ? 0.0f : (X[j] - X[i]) / (Y[j] - Y[i]);
    }
    dgx_screen_batch_begin(scr);
    for (int y = by0; y <= by1; ++y) {
        const float yc = (float)(y - oy) + 0.5f;
        /* the pixels of this row the quad may touch: where its sides cross the band of the row, with the margin */
        float xa = 1e9f, xb = -1e9f;
        for (int i = 0; i < 4; ++i) {
            const int   j = (i + 1) & 3;
            const float ya = Y[i] < Y[j] ? Y[i] : Y[j], yb = Y[i] < Y[j] ? Y[j] : Y[i];
            const float lo = yc - 0.5f - margin, hi = yc + 0.5f + margin;
            if (yb < lo || ya > hi) continue;
            const float y0 = lo < ya ? ya : lo, y1 = hi > yb ? yb : hi;
            for (int k = 0; k < 2; ++k) {
                const float yy = k ? y1 : y0;
                const float xx = Y[j] == Y[i] ? (k ? X[j] : X[i]) : X[i] + slope[i] * (yy - Y[i]);
                if (xx < xa) xa = xx;
                if (xx > xb) xb = xx;
            }
        }
        if (xa > xb) continue;
        /* the first pixel the quad has in the row, xs, counts the steps along it, whatever the clip leaves of the row */
        const int xr = (int)floorf(xa - margin - 0.5f), xs = ox + xr;
        int       x0 = xs, x1 = ox + (int)ceilf(xb + margin - 0.5f);
        const int last = x1 - xs;
        if (x0 < cl) x0 = cl;
        if (x1 > cr - 1) x1 = cr - 1;
        if (x0 > x1) continue;
        t.y = y, t.run_n = 0;
        const float xc   = (float)xr + 0.5f;
        const int   skip = x0 - xs;
        int32_t     dist[4];
        for (int i = 0; i < 4; ++i) {
            dist[i] = (int32_t)lroundf((nx[i] * xc + ny[i] * yc + nc[i]) * 256.0f) + skip * step[i];
            if (nc[i] > 1e8f) dist[i] = INT32_MAX / 2;
        }
        dgx_tq_map_t map = {.ns = A * xc + B * yc + C, .nt = D * xc + E * yc + F, .nw = G * xc + H * yc + I, .dns = A, .dnt = D, .dnw = G,
                            .ks = (float)tw16, .kt = (float)th16, .k = skip};
        dgx_tq_map_row(&map, last);
        /* the pixels x0 + in_lo .. x0 + in_hi have every side at least `inside` away: the quad covers them whole */
        int in_lo = 0, in_hi = opaque || eight || t.memory ? x1 - x0 : -1;
        for (int i = 0; i < 4 && in_lo <= in_hi; ++i) {
            if (dist[i] >= inside[i]) {
                if (step[i] < 0) {
                    const int k = (dist[i] - inside[i]) / -step[i];
                    if (k < in_hi) in_hi = k;
                }
            } else if (step[i] > 0) {
                const int k = (inside[i] - dist[i] + step[i] - 1) / step[i];
                if (k > in_lo) in_lo = k;
            } else {
                in_hi = -1;
            }
        }
        for (int x = x0; x <= x1; ++x) {
            if (x == x0 + in_lo && in_lo <= in_hi) {
                const int n   = in_hi - in_lo + 1;
                if (eight) {
                    dgx_tq8_inside(&t, x, n, &map);
                    for (int i = 0; i < 4; ++i) dist[i] += n * step[i];
                    x += n - 1;
                    continue;
                }
                uint16_t *mem = t.memory ? (uint16_t *)(t.memory + y * t.memory_pitch) + x : NULL;
                if (dither) dgx_tq_fine_inside(&t, mem, x, n, &map);
                else dgx_tq_inside(&t, mem ? mem : dgx_tq_at(&t, x), n, &map);
                if (!mem) t.run_n += n;
                for (int i = 0; i < 4; ++i) dist[i] += n * step[i];
                x += n - 1;
                continue;
            }
            uint32_t cover;
            if (soft) {
                cover = dgx_tq_cover(&sides, dist);
            } else {
                int32_t m = dist[0];
                for (int i = 1; i < 4; ++i)
                    if (dist[i] < m) m = dist[i];
                cover = m >= 0 ? 32u : 0u;
            }
            if (cover) {
                int32_t s, v;
                dgx_tq_point(&map, &s, &v);
                if (eight) {
                    dgx_tq8_put(&t, x, s, v, cover);
                    goto next;
                }
                uint32_t       alpha;
                const uint16_t color = dither ? dgx_tq_fine_sample(&t, s, v, x, &alpha) : dgx_tq_sample(&t, s, v, &alpha);
                const uint32_t w     = alpha == 255u ? cover : (cover * alpha + 127u) / 255u;
                if (w) dgx_tq_put(&t, x, color, w);
                else dgx_tq_flush(&t);
            } else {
                dgx_tq_flush(&t);
            }
next:
            for (int i = 0; i < 4; ++i) dist[i] += step[i];
            ++map.k;
        }
        dgx_tq_flush(&t);
    }
    if (own_row) {
        if (scr->wait) scr->wait(scr);
        free(own_row);
    }
    free(fine);
    dgx_screen_touch(scr, bx0, bx1, by0, by1);
    dgx_screen_batch_end(scr);
    return ESP_OK;
}

#else

/* the texture is a virtual screen, and there are none */
esp_err_t dgx_draw_texture_quad_with(dgx_screen_t *scr, const dgx_texture_quad_t *q)
{
    (void)scr, (void)q;
    return ESP_ERR_NOT_SUPPORTED;
}

#endif

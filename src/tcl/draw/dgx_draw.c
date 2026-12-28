/*
 * dgx_draw.c
 *
 *  The commands dgx of the Tcl interpreter that draw on a screen, described
 *  in dgx_draw.tcmd: each calls one function of DGX, or one of two or three
 *  by its words, with the color of the script, 0xRRGGBB, made a color of the
 *  screen by dgx_screen_rgb(). A shape with paint, or with an edge between
 *  pixels, goes to the shapes of DGX in sixteenths of a pixel, the others
 *  to the calls of whole pixels. And the function of the type of the
 *  screens, which lets go of a screen the scripts made.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../../draw/dgx_draw_priv.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_snapshot.h"
#include "dgx_tcl_draw.h"
#include "dgx_vscreen.h"

#include "draw_memory.h"

#include "dgx_draw_tcl.h"

/* the largest radius of a circle: the bits above it would ask dgx_fill_circle() for a soft edge */
#define RADIUS_MAX 32767
/* the widest pen: a soft one is written for widths up to 1436 pixels, and a hard one is taken as wide */
#define WIDTH_MAX 1436
/* the largest coordinate of a shape in pixels, as DGX takes them: past it a shape is refused */
#define SIDE_MAX 32767
/* the points of a list held on the stack; a longer list takes the common heap for the time of the call */
#define POINTS_LOCAL 32

/* ---- Colors and paint ---------------------------------------------------- */

/* the color 0xRRGGBB of a script as a color of the screen; an error for an integer that is none */
static dgx_tcl_status_t color_of(dgx_tcl_call_t *call, const dgx_screen_t *screen, int32_t rgb, uint32_t *color)
{
    if (rgb < 0 || rgb > 0xffffff) return dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
    *color = dgx_screen_rgb(screen, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
    return DGX_TCL_OK;
}

/* a coordinate or a radius in pixels as sixteenths of a pixel, half a pixel on: a whole x is the middle of pixel x */
static int mid16(float v)
{
    return (int)lroundf(v * 16.0f) + 8;
}

/* a length in pixels as sixteenths of a pixel */
static int len16(float v)
{
    return (int)lroundf(v * 16.0f);
}

/* whether a number of a script is a whole one */
static bool whole(float v)
{
    return v == floorf(v);
}

/* a number of pixels a shape may take: finite, and within SIDE_MAX either way */
static dgx_tcl_status_t in_range(dgx_tcl_call_t *call, const char *what, float v)
{
    if (!isfinite(v) || v < -SIDE_MAX || v > SIDE_MAX) return dgx_tcl_errorf(call, "bad %s %g: must be from -32767 to 32767", what, v);
    return DGX_TCL_OK;
}

/* a gradient of a script, {x0 y0 x1 y1 color}, put into the paint with its flag */
static dgx_tcl_status_t gradient_of(dgx_tcl_call_t *call, const dgx_screen_t *screen, dgx_tcl_list_t list, uint32_t flag, dgx_paint_t *paint)
{
    float   p[4];
    int32_t rgb;
    if (dgx_tcl_list_count(list) != 5) return dgx_tcl_error(call, DGX_TCL_LIT("bad gradient: must be {x0 y0 x1 y1 color}"));
    for (size_t i = 0; i < 4; i++)
        if (dgx_tcl_list_float(call, list, i, &p[i]) != DGX_TCL_OK || in_range(call, "point of a gradient", p[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_list_int(call, list, 4, &rgb) != DGX_TCL_OK || color_of(call, screen, rgb, &paint->color2) != DGX_TCL_OK) return DGX_TCL_ERROR;
    paint->gx[0] = mid16(p[0]), paint->gy[0] = mid16(p[1]);
    paint->gx[1] = mid16(p[2]), paint->gy[1] = mid16(p[3]);
    paint->flags |= flag;
    return DGX_TCL_OK;
}

/*
 * The paint of the words of a command, as the shapes of DGX take it: the color, soft edges, an opacity, a paper and a
 * gradient. painted tells whether any word asked for more than one color with hard edges.
 */
static dgx_tcl_status_t paint_of(dgx_tcl_call_t *call, const dgx_screen_t *screen, int32_t color, bool soft, int32_t opacity, int32_t paper,
                                 dgx_tcl_list_t linear, dgx_tcl_list_t radial, bool dither, dgx_paint_t *paint, bool *painted)
{
    *paint = (dgx_paint_t){0};
    if (color_of(call, screen, color, &paint->color) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (soft) paint->flags |= DGX_PAINT_SOFT;
    if (opacity < 0 || opacity > 255) return dgx_tcl_errorf(call, "bad opacity %d: must be from 0 to 255", (int)opacity);
    if (opacity != 255) {
        paint->opacity = (uint8_t)opacity;
        paint->flags |= DGX_PAINT_OPACITY;
    }
    if (paper != -1) {
        if (color_of(call, screen, paper, &paint->paper) != DGX_TCL_OK) return DGX_TCL_ERROR;
        paint->flags |= DGX_PAINT_PAPER;
    }
    const bool lin = dgx_tcl_list_count(linear) != 0, rad = dgx_tcl_list_count(radial) != 0;
    if (lin && rad) return dgx_tcl_error(call, DGX_TCL_LIT("a gradient is -linear or -radial, not both"));
    if (lin && gradient_of(call, screen, linear, DGX_PAINT_LINEAR, paint) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (rad && gradient_of(call, screen, radial, DGX_PAINT_RADIAL, paint) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dither && (lin || rad)) paint->flags |= DGX_PAINT_DITHER;
    *painted = paint->flags != 0;
    return DGX_TCL_OK;
}

/* the error of a shape of DGX, by what it returned */
static dgx_tcl_status_t shape_done(dgx_tcl_call_t *call, esp_err_t err)
{
    if (err == ESP_OK) return DGX_TCL_OK;
    if (err == ESP_ERR_NO_MEM) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for the outline of the shape"));
    return dgx_tcl_error(call, DGX_TCL_LIT("the shape is too large: it must lie within 32767 pixels"));
}

/* a width of a pen in pixels */
static dgx_tcl_status_t width_ok(dgx_tcl_call_t *call, int32_t width)
{
    if (width < 1 || width > WIDTH_MAX) return dgx_tcl_errorf(call, "bad width %d: must be from 1 to %d", (int)width, WIDTH_MAX);
    return DGX_TCL_OK;
}

/* ---- Lists of points ------------------------------------------------------ */

typedef struct {
    dgx_point_2d_t *p;
    dgx_point_2d_t  local[POINTS_LOCAL];
} points_t;

/* checks a list of points {x0 y0 x1 y1 ...}, from least to most of them, and tells how many and whether all are whole */
static dgx_tcl_status_t points_check(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t least, size_t most, size_t *n, bool *all_whole)
{
    const size_t count = dgx_tcl_list_count(list);
    if (count % 2) return dgx_tcl_errorf(call, "bad points: a list of pairs x y, not of %u numbers", (unsigned)count);
    if (count / 2 < least || count / 2 > most) {
        if (least == most) return dgx_tcl_errorf(call, "bad points: must be %u, not %u", (unsigned)least, (unsigned)(count / 2));
        if (most != SIZE_MAX) return dgx_tcl_errorf(call, "bad points: must be %u to %u, not %u", (unsigned)least, (unsigned)most, (unsigned)(count / 2));
        return dgx_tcl_errorf(call, "bad points: must be at least %u, not %u", (unsigned)least, (unsigned)(count / 2));
    }
    *all_whole = true;
    for (size_t i = 0; i < count; i++) {
        float v;
        if (dgx_tcl_list_float(call, list, i, &v) != DGX_TCL_OK || in_range(call, "point", v) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (!whole(v)) *all_whole = false;
    }
    *n = count / 2;
    return DGX_TCL_OK;
}

/*
 * The n points of a checked list, as whole pixels or as sixteenths of a pixel, with room for one more: the first
 * repeated at the end of a closed outline. Sixteenths hold a point within 2047 pixels either way.
 */
static dgx_tcl_status_t points_make(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t n, bool sixteenths, points_t *pts)
{
    pts->p = n + 1 <= POINTS_LOCAL ? pts->local : malloc((n + 1) * sizeof *pts->p);
    if (!pts->p) return dgx_tcl_errorf(call, "no memory for %u points", (unsigned)n);
    for (size_t i = 0; i < n; i++) {
        float x = 0, y = 0;
        dgx_tcl_list_float(call, list, 2 * i, &x);
        dgx_tcl_list_float(call, list, 2 * i + 1, &y);
        const int px = sixteenths ? mid16(x) : (int)lroundf(x), py = sixteenths ? mid16(y) : (int)lroundf(y);
        if (px < INT16_MIN || px > INT16_MAX || py < INT16_MIN || py > INT16_MAX) {
            if (pts->p != pts->local) free(pts->p);
            pts->p = NULL;
            return dgx_tcl_errorf(call, "bad point %g %g: a shape with paint or an edge between pixels must lie within 2047 pixels", x, y);
        }
        pts->p[i] = (dgx_point_2d_t){(int16_t)px, (int16_t)py};
    }
    pts->p[n] = pts->p[0];
    return DGX_TCL_OK;
}

static void points_free(points_t *pts)
{
    if (pts->p && pts->p != pts->local) free(pts->p);
    pts->p = NULL;
}

/* ---- Shapes --------------------------------------------------------------- */

dgx_tcl_status_t dgx_tcl_draw_fill(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t color)
{
    uint32_t c;
    if (color_of(call, screen, color, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_pixel_set(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t color)
{
    uint32_t c;
    if (color_of(call, screen, color, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_set_pixel(screen, (int)x, (int)y, c);
    return DGX_TCL_OK;
}

/* a line of a pattern of bits, a bit a pixel, the lowest first; it gives the pattern turned to go on with on the next line */
static dgx_tcl_status_t dashed_line(dgx_tcl_call_t *call, dgx_screen_t *screen, const int32_t at[4], uint32_t color, uint32_t dash, int32_t bits,
                                    int32_t bg)
{
    uint32_t gap;
    if (bits < 1 || bits > 32) return dgx_tcl_errorf(call, "bad length %d of the pattern: must be from 1 to 32 bits", (int)bits);
    if (color_of(call, screen, bg, &gap) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* the line is walked pixel by pixel, off the screen too */
    for (int i = 0; i < 4; i++)
        if (at[i] < -SIDE_MAX || at[i] > SIDE_MAX)
            return dgx_tcl_errorf(call, "bad point %d: a dashed line must lie within 32767 pixels", (int)at[i]);
    dash = dgx_draw_line_mask(screen, (int)at[0], (int)at[1], (int)at[2], (int)at[3], color, gap, dash, (uint8_t)bits);
    return dgx_tcl_return_int(call, (int32_t)dash);
}

dgx_tcl_status_t dgx_tcl_draw_line(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t color, int32_t width,
                                   bool round, bool soft, int32_t opacity, int32_t paper, dgx_tcl_list_t linear, dgx_tcl_list_t radial, bool dither,
                                   uint32_t dash, int32_t bits, int32_t bg, uint32_t given)
{
    dgx_paint_t paint;
    bool        painted;
    if (width_ok(call, width) != DGX_TCL_OK || paint_of(call, screen, color, soft, opacity, paper, linear, radial, dither, &paint, &painted) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    const uint32_t dashed = DGX_TCL_DRAW_LINE_GIVEN_DASH | DGX_TCL_DRAW_LINE_GIVEN_BITS | DGX_TCL_DRAW_LINE_GIVEN_BG;
    if (given & dashed) {
        if ((given & dashed) != dashed) return dgx_tcl_error(call, DGX_TCL_LIT("a dashed line takes -dash, -bits and -bg together"));
        if (width != 1 || round || painted) return dgx_tcl_error(call, DGX_TCL_LIT("a dashed line is one pixel wide, without -round and paint"));
        return dashed_line(call, screen, (const int32_t[4]){x0, y0, x1, y1}, paint.color, dash, bits, bg);
    }
    if (painted) {
        /* a line of the shapes of DGX, whose ends are always round */
        if (abs((int)x0) > 2047 || abs((int)y0) > 2047 || abs((int)x1) > 2047 || abs((int)y1) > 2047)
            return dgx_tcl_error(call, DGX_TCL_LIT("bad point: a line with paint must lie within 2047 pixels"));
        const dgx_point_2d_t ends[2] = {{(int16_t)mid16((float)x0), (int16_t)mid16((float)y0)}, {(int16_t)mid16((float)x1), (int16_t)mid16((float)y1)}};
        const dgx_polyline_t line    = {.points = ends, .count = 2, .width = (int)width * 16, .paint = paint};
        return shape_done(call, dgx_draw_polyline_with(screen, &line));
    }
    if (width == 1 && !round) dgx_draw_line(screen, (int)x0, (int)y0, (int)x1, (int)y1, paint.color);
    else
        dgx_draw_thick_segment(screen, (float)x0, (float)y0, (float)x1, (float)y1, (int)width | (round ? DGX_PEN_START_DISC | DGX_PEN_END_DISC : 0),
                               paint.color);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_rect(dgx_tcl_call_t *call, dgx_screen_t *screen, float x, float y, float width, float height, int32_t color, bool fill,
                                   float radius, bool soft, int32_t opacity, int32_t paper, dgx_tcl_list_t linear, dgx_tcl_list_t radial, bool dither)
{
    dgx_paint_t paint;
    bool        painted;
    if (in_range(call, "x", x) != DGX_TCL_OK || in_range(call, "y", y) != DGX_TCL_OK || in_range(call, "width", width) != DGX_TCL_OK ||
        in_range(call, "height", height) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    if (!isfinite(radius) || radius < 0 || radius > SIDE_MAX) return dgx_tcl_errorf(call, "bad radius %g: must be from 0 to 32767", radius);
    if (paint_of(call, screen, color, soft, opacity, paper, linear, radial, dither, &paint, &painted) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (!fill) {
        /* an outline is of whole pixels */
        if (painted) return dgx_tcl_error(call, DGX_TCL_LIT("paint is for the inside of a rectangle: add -fill"));
        const int ix = (int)lroundf(x), iy = (int)lroundf(y), iw = (int)lroundf(width), ih = (int)lroundf(height), ir = (int)lroundf(radius);
        if (ir) dgx_draw_round_rectangle(screen, ix, iy, iw, ih, ir, paint.color);
        else dgx_draw_rectangle(screen, ix, iy, iw, ih, paint.color);
        return DGX_TCL_OK;
    }
    if (!painted && whole(x) && whole(y) && whole(width) && whole(height) && whole(radius)) {
        if (radius > 0) dgx_fill_round_rectangle(screen, (int)x, (int)y, (int)width, (int)height, (int)radius, paint.color);
        else dgx_fill_rectangle(screen, (int)x, (int)y, (int)width, (int)height, paint.color);
        return DGX_TCL_OK;
    }
    /* the edges of a rectangle lie between pixels: a whole x is the left edge of pixel x, as for dgx_fill_rectangle() */
    if (width < 0) x += width, width = -width;
    if (height < 0) y += height, height = -height;
    const dgx_round_rectangle_t rect = {.x = len16(x), .y = len16(y), .w = len16(width), .h = len16(height), .r = len16(radius), .paint = paint};
    return shape_done(call, dgx_fill_round_rectangle_with(screen, &rect));
}

dgx_tcl_status_t dgx_tcl_draw_circle(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t radius, int32_t color, bool fill, bool soft,
                                     int32_t opacity, int32_t paper, dgx_tcl_list_t linear, dgx_tcl_list_t radial, bool dither)
{
    dgx_paint_t paint;
    bool        painted;
    if (radius < 0 || radius > RADIUS_MAX) return dgx_tcl_errorf(call, "bad radius %d: must be from 0 to %d", (int)radius, RADIUS_MAX);
    if (paint_of(call, screen, color, soft, opacity, paper, linear, radial, dither, &paint, &painted) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (!painted) {
        if (fill) dgx_fill_circle(screen, (int)x, (int)y, (int)radius, paint.color);
        else dgx_draw_circle(screen, (int)x, (int)y, (int)radius, paint.color);
        return DGX_TCL_OK;
    }
    if (in_range(call, "x", (float)x) != DGX_TCL_OK || in_range(call, "y", (float)y) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* a disc of the radius 16 r + 8, as DGX takes dgx_fill_circle() for its shapes; the outline is a ring a pixel wide over the pixels r away */
    if (fill) {
        const dgx_ellipse_t disc = {.x = mid16((float)x), .y = mid16((float)y), .rx = mid16((float)radius), .ry = mid16((float)radius), .paint = paint};
        return shape_done(call, dgx_fill_ellipse_with(screen, &disc));
    }
    const dgx_ring_t ring = {.x       = mid16((float)x),
                             .y       = mid16((float)y),
                             .r_inner = radius ? len16((float)radius) - 8 : 0,
                             .r_outer = mid16((float)radius),
                             .from    = 0,
                             .to      = 360,
                             .paint   = paint};
    return shape_done(call, dgx_fill_ring_with(screen, &ring));
}

dgx_tcl_status_t dgx_tcl_draw_ellipse(dgx_tcl_call_t *call, dgx_screen_t *screen, float x, float y, float rx, float ry, int32_t color, bool fill, bool soft,
                                      int32_t opacity, int32_t paper, dgx_tcl_list_t linear, dgx_tcl_list_t radial, bool dither)
{
    dgx_paint_t paint;
    bool        painted;
    if (in_range(call, "x", x) != DGX_TCL_OK || in_range(call, "y", y) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (!isfinite(rx) || !isfinite(ry) || rx < 0 || ry < 0 || rx > SIDE_MAX || ry > SIDE_MAX)
        return dgx_tcl_errorf(call, "bad radii %g %g: each must be from 0 to 32767", rx, ry);
    if (paint_of(call, screen, color, soft, opacity, paper, linear, radial, dither, &paint, &painted) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (!fill) {
        if (painted) return dgx_tcl_error(call, DGX_TCL_LIT("paint is for the inside of an ellipse: add -fill"));
        dgx_draw_ellipse(screen, (int)lroundf(x), (int)lroundf(y), (int)lroundf(rx), (int)lroundf(ry), paint.color);
        return DGX_TCL_OK;
    }
    if (!painted && whole(x) && whole(y) && whole(rx) && whole(ry)) {
        dgx_fill_ellipse(screen, (int)x, (int)y, (int)rx, (int)ry, paint.color);
        return DGX_TCL_OK;
    }
    const dgx_ellipse_t ellipse = {.x = mid16(x), .y = mid16(y), .rx = mid16(rx), .ry = mid16(ry), .paint = paint};
    return shape_done(call, dgx_fill_ellipse_with(screen, &ellipse));
}

/* the angles of a script, in degrees */
static dgx_tcl_status_t angles_ok(dgx_tcl_call_t *call, float from, float to)
{
    if (!isfinite(from) || !isfinite(to)) return dgx_tcl_errorf(call, "bad angles %g %g: must be numbers of degrees", from, to);
    return DGX_TCL_OK;
}

/* the radii of an arc or a sector */
static dgx_tcl_status_t radii_ok(dgx_tcl_call_t *call, int32_t rx, int32_t ry)
{
    if (rx < 0 || ry < 0 || rx > RADIUS_MAX || ry > RADIUS_MAX)
        return dgx_tcl_errorf(call, "bad radii %d %d: each must be from 0 to %d", (int)rx, (int)ry, RADIUS_MAX);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_arc(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t rx, int32_t ry, float from, float to, int32_t color,
                                  int32_t width)
{
    uint32_t c;
    if (radii_ok(call, rx, ry) != DGX_TCL_OK || angles_ok(call, from, to) != DGX_TCL_OK || width_ok(call, width) != DGX_TCL_OK ||
        color_of(call, screen, color, &c) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    dgx_draw_arc(screen, (int)x, (int)y, (int)rx, (int)ry, from, to, (int)width, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_sector(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t rx, int32_t ry, float from, float to,
                                     int32_t color)
{
    uint32_t c;
    if (radii_ok(call, rx, ry) != DGX_TCL_OK || angles_ok(call, from, to) != DGX_TCL_OK || color_of(call, screen, color, &c) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    dgx_fill_sector(screen, (int)x, (int)y, (int)rx, (int)ry, from, to, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_ring(dgx_tcl_call_t *call, dgx_screen_t *screen, float x, float y, float inner, float outer, int32_t color, float from, float to,
                                   bool round, bool soft, int32_t opacity, int32_t paper, dgx_tcl_list_t linear, dgx_tcl_list_t radial, bool dither)
{
    dgx_paint_t paint;
    bool        painted;
    if (in_range(call, "x", x) != DGX_TCL_OK || in_range(call, "y", y) != DGX_TCL_OK || angles_ok(call, from, to) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (!isfinite(inner) || !isfinite(outer) || inner < 0 || outer < inner || outer > SIDE_MAX)
        return dgx_tcl_errorf(call, "bad radii %g %g: from 0 to 32767, the inner one not past the outer one", inner, outer);
    if (paint_of(call, screen, color, soft, opacity, paper, linear, radial, dither, &paint, &painted) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* the pixels from inner to outer away from the middle of pixel x y: the ring of 0 and r is the disc of dgx ellipse r r */
    const int        in16 = len16(inner) - 8;
    const dgx_ring_t ring = {
        .x = mid16(x), .y = mid16(y), .r_inner = in16 > 0 ? in16 : 0, .r_outer = mid16(outer), .from = from, .to = to, .round = round, .paint = paint};
    return shape_done(call, dgx_fill_ring_with(screen, &ring));
}

dgx_tcl_status_t dgx_tcl_draw_wedge(dgx_tcl_call_t *call, dgx_screen_t *screen, float x0, float y0, float x1, float y1, float width0, float width1,
                                    int32_t color, bool round, bool soft, int32_t opacity, int32_t paper, dgx_tcl_list_t linear, dgx_tcl_list_t radial, bool dither)
{
    dgx_paint_t paint;
    bool        painted;
    if (in_range(call, "point", x0) != DGX_TCL_OK || in_range(call, "point", y0) != DGX_TCL_OK || in_range(call, "point", x1) != DGX_TCL_OK ||
        in_range(call, "point", y1) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    if (!isfinite(width0) || !isfinite(width1) || width0 < 0 || width1 < 0 || width0 > SIDE_MAX || width1 > SIDE_MAX)
        return dgx_tcl_errorf(call, "bad widths %g %g: each must be from 0 to 32767", width0, width1);
    if (paint_of(call, screen, color, soft, opacity, paper, linear, radial, dither, &paint, &painted) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const dgx_wedge_t wedge = {
        .x = {mid16(x0), mid16(x1)}, .y = {mid16(y0), mid16(y1)}, .width = {len16(width0), len16(width1)}, .round = round, .paint = paint};
    return shape_done(call, dgx_draw_wedge_with(screen, &wedge));
}

dgx_tcl_status_t dgx_tcl_draw_triangle(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2,
                                       int32_t color, bool fill)
{
    uint32_t c;
    if (color_of(call, screen, color, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (fill) dgx_fill_triangle(screen, (int)x0, (int)y0, (int)x1, (int)y1, (int)x2, (int)y2, c);
    else dgx_draw_triangle(screen, (int)x0, (int)y0, (int)x1, (int)y1, (int)x2, (int)y2, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_polygon(dgx_tcl_call_t *call, dgx_screen_t *screen, dgx_tcl_list_t points, int32_t color, bool fill, bool soft,
                                      int32_t opacity, int32_t paper, dgx_tcl_list_t linear, dgx_tcl_list_t radial, bool dither)
{
    dgx_paint_t      paint;
    bool             painted, all_whole;
    size_t           n;
    points_t         pts;
    dgx_tcl_status_t status;
    if (points_check(call, points, 3, SIZE_MAX, &n, &all_whole) != DGX_TCL_OK ||
        paint_of(call, screen, color, soft, opacity, paper, linear, radial, dither, &paint, &painted) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    if (!fill && !painted) {
        /* the outline of whole pixels: a polyline of a pen of 1 whose last point is its first */
        if (points_make(call, points, n, false, &pts) != DGX_TCL_OK) return DGX_TCL_ERROR;
        dgx_draw_polyline(screen, pts.p, (int)n + 1, 1, paint.color);
        points_free(&pts);
        return DGX_TCL_OK;
    }
    if (points_make(call, points, n, true, &pts) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (fill) {
        const dgx_polygon_t polygon = {.points = pts.p, .count = (int)n, .paint = paint};
        status                      = shape_done(call, dgx_fill_polygon_with(screen, &polygon));
    } else {
        const dgx_polyline_t line = {.points = pts.p, .count = (int)n, .width = 16, .closed = true, .paint = paint};
        status                    = shape_done(call, dgx_draw_polyline_with(screen, &line));
    }
    points_free(&pts);
    return status;
}

dgx_tcl_status_t dgx_tcl_draw_polyline(dgx_tcl_call_t *call, dgx_screen_t *screen, dgx_tcl_list_t points, int32_t color, float width, bool closed,
                                       bool round, bool smooth, bool monotone, bool soft, int32_t opacity, int32_t paper, dgx_tcl_list_t linear,
                                       dgx_tcl_list_t radial, bool dither)
{
    dgx_paint_t      paint;
    bool             painted, all_whole;
    size_t           n;
    points_t         pts;
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (smooth && monotone) return dgx_tcl_error(call, DGX_TCL_LIT("a curve is -smooth or -monotone, not both"));
    if (monotone && closed) return dgx_tcl_error(call, DGX_TCL_LIT("a curve of -monotone goes right and cannot be -closed"));
    if (!isfinite(width) || width < 0.0625f || width > WIDTH_MAX) return dgx_tcl_errorf(call, "bad width %g: must be from 0.0625 to %d", width, WIDTH_MAX);
    if (points_check(call, points, 1, SIZE_MAX, &n, &all_whole) != DGX_TCL_OK ||
        paint_of(call, screen, color, soft, opacity, paper, linear, radial, dither, &paint, &painted) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    if (!painted && !smooth && !monotone && all_whole && whole(width)) {
        if (points_make(call, points, n, false, &pts) != DGX_TCL_OK) return DGX_TCL_ERROR;
        dgx_draw_polyline(screen, pts.p, (int)n + (closed ? 1 : 0), (int)width | (round ? DGX_PEN_START_DISC | DGX_PEN_END_DISC : 0), paint.color);
        points_free(&pts);
        return DGX_TCL_OK;
    }
    if (points_make(call, points, n, true, &pts) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (monotone)
        for (size_t i = 1; i < n && status == DGX_TCL_OK; i++)
            if (pts.p[i].x <= pts.p[i - 1].x) status = dgx_tcl_error(call, DGX_TCL_LIT("the x of the points of a curve of -monotone must grow"));
    if (status == DGX_TCL_OK) {
        const dgx_polyline_t line = {.points = pts.p,
                                     .count  = (int)n,
                                     .width  = len16(width),
                                     .way    = smooth ? DGX_POLYLINE_SMOOTH : monotone ? DGX_POLYLINE_MONOTONE : DGX_POLYLINE_STRAIGHT,
                                     .closed = closed,
                                     .paint  = paint};
        status                    = shape_done(call, dgx_draw_polyline_with(screen, &line));
    }
    points_free(&pts);
    return status;
}

dgx_tcl_status_t dgx_tcl_draw_bezier(dgx_tcl_call_t *call, dgx_screen_t *screen, dgx_tcl_list_t points, int32_t color, int32_t width, int32_t pieces, bool soft)
{
    uint32_t c;
    bool     all_whole;
    size_t   n;
    points_t pts;
    if (points_check(call, points, 3, 4, &n, &all_whole) != DGX_TCL_OK || width_ok(call, width) != DGX_TCL_OK ||
        color_of(call, screen, color, &c) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    if (pieces < 0 || pieces > 1000) return dgx_tcl_errorf(call, "bad pieces %d: must be from 0 to 1000", (int)pieces);
    /* on any other screen DGX draws with a hard pen */
    if (soft && !dgx_pen_is_soft(screen, DGX_PEN_SOFT | 1))
        return dgx_tcl_error(call, DGX_TCL_LIT("-soft draws on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut"));
    if (points_make(call, points, n, false, &pts) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const int pen = (int)width | (soft ? DGX_PEN_SOFT : 0);
    if (n == 3) dgx_draw_bezier3(screen, pts.p, (int)pieces, pen, c);
    else dgx_draw_bezier4(screen, pts.p, (int)pieces, pen, c);
    points_free(&pts);
    return DGX_TCL_OK;
}

/* ---- Text ----------------------------------------------------------------- */

/* the scale of a font: every pixel of it as scale x scale pixels */
static dgx_tcl_status_t scale_ok(dgx_tcl_call_t *call, int32_t scale)
{
    if (scale < 1 || scale > 255) return dgx_tcl_errorf(call, "bad scale %d: must be from 1 to 255", (int)scale);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_text_draw(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, dgx_tcl_str_t text, const dgx_font_t *font,
                                   int32_t color, int32_t bg, int32_t paper, bool mono, bool hard, int32_t scale, int32_t field,
                                   dgx_tcl_draw_align_t align)
{
    dgx_font_context_t ctx = {.scr = screen, .font = font, .scale = (int)scale, .field = (int)field};
    if (!font) return dgx_tcl_error(call, DGX_TCL_LIT("no font: -font names one the program lends or romfs font makes"));
    if (font->f_type == DGX_FONT_HW) return dgx_tcl_error(call, DGX_TCL_LIT("a handwritten font is written by dgx writing draw"));
    if (color_of(call, screen, color, &ctx.color) != DGX_TCL_OK || scale_ok(call, scale) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (field < 0 || field > SIDE_MAX) return dgx_tcl_errorf(call, "bad field %d: must be from 0 to 32767", (int)field);
    if (bg != -1 && paper != -1)
        return dgx_tcl_error(call, DGX_TCL_LIT("-bg fills the cell of the text and -paper is only mixed into its edges: give one of them"));
    /* a paper: the cell of the text filled with it, and the letters drawn over it */
    if (bg != -1) {
        if (color_of(call, screen, bg, &ctx.bg) != DGX_TCL_OK) return DGX_TCL_ERROR;
        ctx.flags |= DGX_FONT_FILL;
    }
    /* a paper the soft edges are mixed with, what lies around the letters left as it is */
    if (paper != -1) {
        if (color_of(call, screen, paper, &ctx.bg) != DGX_TCL_OK) return DGX_TCL_ERROR;
        ctx.flags |= DGX_FONT_BG;
    }
    if (mono) ctx.flags |= DGX_FONT_MONO;
    if (hard) ctx.flags |= DGX_FONT_HARD;
    ctx.align = align == DGX_TCL_DRAW_ALIGN_CENTER ? DGX_FONT_ALIGN_CENTER : align == DGX_TCL_DRAW_ALIGN_RIGHT ? DGX_FONT_ALIGN_RIGHT : DGX_FONT_ALIGN_LEFT;
    return dgx_tcl_return_int(call, dgx_font_draw(&ctx, (int)x, (int)y, text.text));
}

dgx_tcl_status_t dgx_tcl_draw_text_size(dgx_tcl_call_t *call, dgx_tcl_str_t text, const dgx_font_t *font, int32_t scale)
{
    const dgx_font_context_t ctx = {.font = font, .scale = (int)scale};
    int                      top = 0, height = 0;
    if (!font) return dgx_tcl_error(call, DGX_TCL_LIT("no font: -font names one the program lends or romfs font makes"));
    if (font->f_type == DGX_FONT_HW) return dgx_tcl_error(call, DGX_TCL_LIT("a handwritten font is measured by dgx writing size"));
    if (scale_ok(call, scale) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const int advance = dgx_font_bounds(&ctx, text.text, &top, &height);
    if (dgx_tcl_append_int(call, advance) != DGX_TCL_OK || dgx_tcl_append_int(call, top) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, height);
}

/* ---- The screen ----------------------------------------------------------- */

dgx_tcl_status_t dgx_tcl_draw_size(dgx_tcl_call_t *call, dgx_screen_t *screen)
{
    if (dgx_tcl_append_int(call, screen->width) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, screen->height);
}

dgx_tcl_status_t dgx_tcl_draw_scroll(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t width, int32_t height, int32_t dx, int32_t dy,
                                     int32_t fill)
{
    uint32_t  c;
    esp_err_t err;
    if (fill == -1) err = dgx_scroll_no_fill(screen, (int)x, (int)y, (int)width, (int)height, (int)dx, (int)dy);
    else if (color_of(call, screen, fill, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    else err = dgx_scroll(screen, (int)x, (int)y, (int)width, (int)height, (int)dx, (int)dy, c);
    if (err != ESP_OK) return dgx_tcl_error(call, DGX_TCL_LIT("the screen can neither be read nor move this picture itself"));
    return DGX_TCL_OK;
}

/* the error of a texture of DGX, by what it returned */
static dgx_tcl_status_t texture_done(dgx_tcl_call_t *call, esp_err_t err)
{
    if (err == ESP_OK) return DGX_TCL_OK;
    if (err == ESP_ERR_NO_MEM) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a row of the texture"));
    if (err == ESP_ERR_NOT_SUPPORTED) return dgx_tcl_error(call, DGX_TCL_LIT("the texture cannot be read, or the screen takes no windows"));
    return dgx_tcl_error(call, DGX_TCL_LIT("bad texture: of another depth than the screen, a part outside it, or a quad that is not convex"));
}

/* the part of a texture: from tx ty to its edge along a size of 0 */
static void texture_part(const dgx_screen_t *texture, int32_t tx, int32_t ty, int32_t *tw, int32_t *th)
{
    if (*tw == 0) *tw = texture->width - tx;
    if (*th == 0) *th = texture->height - ty;
}

dgx_tcl_status_t dgx_tcl_draw_texture(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t width, int32_t height,
                                      dgx_screen_t *texture, int32_t tx, int32_t ty, int32_t tw, int32_t th)
{
    texture_part(texture, tx, ty, &tw, &th);
    return texture_done(call, dgx_draw_texture_rect(screen, (int)x, (int)y, (int)width, (int)height, texture, (int)tx, (int)ty, (int)tw, (int)th));
}

/* the opacities of the values of a texture of 8 bits whose value 0 is not drawn */
static const uint8_t all_but_0[256] = {[1 ... 255] = 255};

/* what a quad lets through besides its colors, by the words of a script */
typedef struct {
    bool            transparent;
    int32_t         opacity;
    dgx_tcl_list_t  opacities;
    dgx_tcl_value_t alpha;
} seen_t;

static bool opacity_ok(dgx_tcl_call_t *call, int32_t opacity)
{
    return (opacity >= 0 && opacity <= 255) || (dgx_tcl_errorf(call, "bad opacity %d: must be from 0 to 255", (int)opacity), false);
}

/* the opacities of the values of a texture of 8 bits into shares, and those of its pixels; false with the error set */
static bool opacities_of(dgx_tcl_call_t *call, const seen_t *seen, dgx_texture_quad_t *q, uint8_t shares[256])
{
    const size_t n = dgx_tcl_list_count(seen->opacities);
    dgx_tcl_str_t alpha;
    if (!opacity_ok(call, seen->opacity) || dgx_tcl_value_str(call, seen->alpha, &alpha) != DGX_TCL_OK) return false;
    if (n % 2) return dgx_tcl_error(call, DGX_TCL_LIT("bad opacities: must be {value opacity ?value opacity ...?}")), false;
    if (alpha.len) {
        void *object;
        if (dgx_tcl_value_ref(call, seen->alpha, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return false;
        q->alpha_map = object;
        if (q->alpha_map->color_bits != 8 || q->alpha_map->width < q->texture->width || q->alpha_map->height < q->texture->height)
            return dgx_tcl_error(call, DGX_TCL_LIT("-alpha is a screen in memory of 8 bits at least as large as the texture")), false;
    }
    if (seen->opacity == 255 && !n) {
        if (seen->transparent && q->texture->color_bits == 8) q->alpha = all_but_0;
        else if (seen->transparent) q->flags |= DGX_TEXTURE_KEY; /* the key 0 */
        return true;
    }
    if (q->texture->color_bits != 8) return dgx_tcl_error(call, DGX_TCL_LIT("-opacity and -opacities are for a texture of 8 bits: one of 16 takes -alpha")), false;
    memset(shares, (int)seen->opacity, 256);
    if (seen->transparent) shares[0] = 0;
    for (size_t i = 0; i < n; i += 2) {
        int32_t value, share;
        if (dgx_tcl_list_int(call, seen->opacities, i, &value) != DGX_TCL_OK || dgx_tcl_list_int(call, seen->opacities, i + 1, &share) != DGX_TCL_OK)
            return false;
        if (value < 0 || value > 255) return dgx_tcl_errorf(call, "bad value %d: must be from 0 to 255", (int)value), false;
        if (!opacity_ok(call, share)) return false;
        shares[value] = (uint8_t)((share * seen->opacity + 127) / 255);
    }
    q->alpha = shares;
    return true;
}

/* a quad by the words that ask for more than whole pixels: its corners in sixteenths of a pixel, a whole x its left edge */
static dgx_tcl_status_t quad_with(dgx_tcl_call_t *call, dgx_screen_t *screen, dgx_tcl_list_t points, dgx_texture_quad_t *q, const seen_t *seen,
                                  bool soft, bool bilinear, int32_t paper)
{
    const int from = q->texture->color_bits, to = screen->color_bits;
    const bool colored = q->lut || q->rgb;
    if (colored ? from != 8 || to != 16 : from != to || (to != 8 && to != 16)) {
        if (colored) return dgx_tcl_errorf(call, "-lut puts a texture of 8 bits on a screen of 16, not one of %d bits on one of %d", from, to);
        return dgx_tcl_errorf(call, "a texture of %d bits on a screen of %d: these options take 16 on 16, 8 on 8, or 8 on 16 with -lut", from, to);
    }
    for (size_t i = 0; i < 4; i++) {
        float x = 0, y = 0;
        dgx_tcl_list_float(call, points, 2 * i, &x);
        dgx_tcl_list_float(call, points, 2 * i + 1, &y);
        q->x[i] = len16(x), q->y[i] = len16(y);
    }
    if (soft) q->flags |= DGX_TEXTURE_SOFT;
    if (bilinear) q->flags |= DGX_TEXTURE_BILINEAR;
    if (paper != -1) {
        if (color_of(call, screen, paper, &q->paper) != DGX_TCL_OK) return DGX_TCL_ERROR;
        q->flags |= DGX_TEXTURE_PAPER;
    }
    /* a screen of 8 bits holds brightness here, as the colors drawn on it become */
    uint8_t shares[256];
    if (!opacities_of(call, seen, q, shares)) return DGX_TCL_ERROR;
    if (to == 8 && (soft || bilinear || q->alpha == shares || q->alpha_map)) q->flags |= DGX_TEXTURE_INK;
    return texture_done(call, dgx_draw_texture_quad_with(screen, q));
}

dgx_tcl_status_t dgx_tcl_draw_quad(dgx_tcl_call_t *call, dgx_screen_t *screen, dgx_tcl_list_t points, dgx_screen_t *texture, int32_t tx, int32_t ty,
                                   int32_t tw, int32_t th, dgx_tcl_value_t lut, bool transparent, bool soft, bool bilinear, int32_t paper, int32_t opacity,
                                   dgx_tcl_list_t opacities, dgx_tcl_value_t alpha, bool dither)
{
    dgx_tcl_draw_colors_t colors;
    bool     all_whole;
    size_t   n;
    points_t pts;
    if (points_check(call, points, 4, 4, &n, &all_whole) != DGX_TCL_OK) return DGX_TCL_ERROR;
    texture_part(texture, tx, ty, &tw, &th);
    if (!dgx_tcl_draw_colors_of(call, lut, &colors)) return DGX_TCL_ERROR;
    if (dither && !colors.rgb) return dgx_tcl_error(call, DGX_TCL_LIT("-dither takes a table of exact colors by -lut, one of dgx lut new -rgb888"));
    const seen_t  seen = {transparent, opacity, opacities, alpha};
    dgx_tcl_str_t map;
    if (dgx_tcl_value_str(call, alpha, &map) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (colors.lut || colors.rgb || transparent || soft || bilinear || paper != -1 || opacity != 255 || dgx_tcl_list_count(opacities) || map.len) {
        dgx_texture_quad_t q = {.texture = texture, .tx = (int)tx, .ty = (int)ty, .tw = (int)tw, .th = (int)th, .lut = colors.lut, .rgb = colors.rgb,
                                .flags = dither ? DGX_TEXTURE_DITHER : 0u};
        return quad_with(call, screen, points, &q, &seen, soft, bilinear, paper);
    }
    if (points_make(call, points, n, false, &pts) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const esp_err_t err = dgx_draw_texture_quad(screen, pts.p, texture, (int)tx, (int)ty, (int)tw, (int)th);
    points_free(&pts);
    return texture_done(call, err);
}

dgx_tcl_status_t dgx_tcl_draw_clip(dgx_tcl_call_t *call, dgx_screen_t *screen, dgx_tcl_list_t args)
{
    int32_t r[4];
    if (dgx_tcl_list_count(args) == 0) {
        int x, y, w, h;
        dgx_screen_clip_get(screen, &x, &y, &w, &h);
        if (dgx_tcl_append_int(call, x) != DGX_TCL_OK || dgx_tcl_append_int(call, y) != DGX_TCL_OK || dgx_tcl_append_int(call, w) != DGX_TCL_OK)
            return DGX_TCL_ERROR;
        return dgx_tcl_append_int(call, h);
    }
    if (dgx_tcl_list_count(args) != 4) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"dgx clip screen ?x y width height?\""));
    for (size_t i = 0; i < 4; i++)
        if (dgx_tcl_list_int(call, args, i, &r[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_screen_clip(screen, (int)r[0], (int)r[1], (int)r[2], (int)r[3]);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_unclip(dgx_tcl_call_t *call, dgx_screen_t *screen)
{
    (void)call;
    dgx_screen_unclip(screen);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_batch(dgx_tcl_call_t *call, dgx_screen_t *screen, dgx_tcl_body_t body)
{
    if (call->entry == 0) {
        dgx_screen_batch_begin(screen);
        return dgx_tcl_run(call, body);
    }
    /* the body has run, or the script ended while it paused: what it drew goes to the screen as one update either way */
    dgx_screen_batch_end(screen);
    return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : call->code;
}

dgx_tcl_status_t dgx_tcl_draw_flush(dgx_tcl_call_t *call, dgx_screen_t *screen)
{
    (void)call;
    dgx_screen_flush(screen);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_snapshot(dgx_tcl_call_t *call, dgx_screen_t *screen, dgx_tcl_str_t name, int32_t x, int32_t y, int32_t width, int32_t height)
{
    const esp_err_t err = dgx_screen_snapshot_print(screen, (int)x, (int)y, (int)width, (int)height, name.text, NULL);
    if (err == ESP_OK) return DGX_TCL_OK;
    if (err == ESP_ERR_NOT_SUPPORTED) return dgx_tcl_error(call, DGX_TCL_LIT("the screen does not give its pixels back, or a file holds no pixels of its depth"));
    if (err == ESP_ERR_INVALID_ARG)
        return dgx_tcl_error(call, DGX_TCL_LIT("bad snapshot: a name of letters, digits, -, _ and . and a rectangle on the screen"));
    return dgx_tcl_error(call, DGX_TCL_LIT("the snapshot could not be written"));
}

void dgx_tcl_draw_font_release(const dgx_font_t *font)
{
    dgx_tcl_draw_record_release(font);
}

void dgx_tcl_draw_screen_release(dgx_screen_t *screen)
{
    dgx_tcl_memory_t *memory = (dgx_tcl_memory_t *)screen->user_data;
    if (!memory) {
        dgx_screen_destroy(&screen);
        return;
    }
    /* a screen of dgx vscreen new: its pixels lie in the memory of the record, which the screen does not free */
    uint8_t     *pixels = ((dgx_vscreen_t *)screen)->v_array;
    const size_t size   = dgx_color_points_to_bytes(screen->color_bits, (uint32_t)screen->width * (uint32_t)screen->height);
    const bool   held   = dgx_tcl_draw_pixels_leave(screen, memory, pixels, size);
    dgx_screen_destroy(&screen);
    if (!held) dgx_tcl_draw_free(memory, pixels, size);
}

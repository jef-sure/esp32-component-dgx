/*
 * dgx_stroke.c
 *
 *  The commands dgx stroke of the Tcl interpreter, described in
 *  dgx_stroke.tcmd: a straight line or a Bezier curve drawn part by part, by
 *  dgx_draw_thick_segment_part() and dgx_bezier_draw_to(), and its length.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdlib.h>

#include "../../draw/dgx_draw_priv.h"
#include "dgx_draw.h"
#include "dgx_tcl_draw.h"

#include "dgx_stroke_tcl.h"

/* the widest pen, as the other commands dgx take it */
#define WIDTH_MAX 1436

struct dgx_tcl_stroke_t
{
    dgx_tcl_t      *tcl;
    dgx_tcl_value_t on;     /* the reference the script gave, held; the object is found by it at every step */
    dgx_screen_t   *screen;
    bool            curve;
    union {
        dgx_bezier_t bezier;
        struct {
            dgx_point_2d_t     a, b;
            int                pen;
            uint32_t           color;
            dgx_segment_part_t part;
        } line;
    };
};

void dgx_tcl_strokes_release(dgx_tcl_stroke_t *s)
{
    dgx_tcl_value_release(s->tcl, &s->on);
    free(s);
}

dgx_tcl_status_t dgx_tcl_strokes_stroke_new(dgx_tcl_call_t *call, dgx_tcl_value_t on, dgx_tcl_list_t points, int32_t rgb, int32_t width, int32_t pieces,
                                            bool soft)
{
    void          *object;
    dgx_point_2d_t p[4];
    const size_t   n = dgx_tcl_list_count(points);
    if (dgx_tcl_value_ref(call, on, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_screen_t *screen = object;
    if (n % 2) return dgx_tcl_errorf(call, "bad points: a list of pairs x y, not of %u numbers", (unsigned)n);
    if (n < 4 || n > 8) return dgx_tcl_errorf(call, "bad points: must be 2 to 4, not %u", (unsigned)(n / 2));
    for (size_t i = 0; i < n; i++) {
        float v;
        if (dgx_tcl_list_float(call, points, i, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (!(v >= -32767 && v <= 32766)) return dgx_tcl_errorf(call, "bad point %g: must be from -32767 to 32766", (double)v);
        *(i % 2 ? &p[i / 2].y : &p[i / 2].x) = (int16_t)lroundf(v);
    }
    if (rgb < 0 || rgb > 0xffffff) return dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
    if (width < 1 || width > WIDTH_MAX) return dgx_tcl_errorf(call, "bad width %d: must be from 1 to %d", (int)width, WIDTH_MAX);
    if (pieces < 0 || pieces > 1000) return dgx_tcl_errorf(call, "bad pieces %d: must be from 0 to 1000", (int)pieces);
    /* on any other screen DGX draws with a hard pen */
    if (soft && !dgx_pen_is_soft(screen, DGX_PEN_SOFT | 1))
        return dgx_tcl_error(call, DGX_TCL_LIT("-soft draws on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut"));

    dgx_tcl_stroke_t *s = calloc(1, sizeof *s);
    if (!s) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a stroke"));
    const uint32_t color = dgx_screen_rgb(screen, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
    const int      pen   = (int)width | (soft ? DGX_PEN_SOFT : 0);
    s->curve             = n > 4;
    if (n == 6) dgx_bezier3_begin(&s->bezier, screen, p, (int)pieces, pen, color);
    else if (n == 8) dgx_bezier4_begin(&s->bezier, screen, p, (int)pieces, pen, color);
    else s->line.a = p[0], s->line.b = p[1], s->line.pen = pen | DGX_PEN_START_DISC | DGX_PEN_END_DISC, s->line.color = color;
    s->tcl    = call->tcl;
    s->screen = screen;
    s->on     = dgx_tcl_value_keep(call->tcl, on);
    /* a failure lets the stroke go by its type */
    return dgx_tcl_return_ref(call, &dgx_tcl_strokes_stroke_type, s);
}

/* the screen of a stroke still there; false with the error set */
static bool screen_lives(dgx_tcl_call_t *call, const dgx_tcl_stroke_t *s)
{
    void *screen;
    if (dgx_tcl_value_ref(call, s->on, &dgx_tcl_draw_screen_type, &screen) != DGX_TCL_OK) return false;
    /* another screen under the name the first one had */
    if (screen != s->screen) return dgx_tcl_error(call, DGX_TCL_LIT("the screen the stroke was begun on is gone")), false;
    return true;
}

dgx_tcl_status_t dgx_tcl_strokes_stroke_step(dgx_tcl_call_t *call, dgx_tcl_stroke_t *s, float t)
{
    if (!screen_lives(call, s)) return DGX_TCL_ERROR;
    if (t != t) return dgx_tcl_error(call, DGX_TCL_LIT("bad time NaN: must be from 0 to 1"));
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    if (s->curve) return dgx_tcl_return_bool(call, dgx_bezier_draw_to(&s->bezier, t));
    /* nothing at 0, as of a curve: the discs would be there before the pen has gone */
    if (t <= 0 && s->line.part.drawn <= 0) return dgx_tcl_return_bool(call, false);
    s->line.part.t = t;
    return dgx_tcl_return_bool(call, dgx_draw_thick_segment_part(s->screen, s->line.a.x, s->line.a.y, s->line.b.x, s->line.b.y, s->line.pen, s->line.color,
                                                                 &s->line.part));
}

dgx_tcl_status_t dgx_tcl_strokes_stroke_length(dgx_tcl_call_t *call, dgx_tcl_stroke_t *s)
{
    if (s->curve) return dgx_tcl_return_float(call, dgx_bezier_length(&s->bezier));
    return dgx_tcl_return_float(call, hypotf((float)(s->line.b.x - s->line.a.x), (float)(s->line.b.y - s->line.a.y)));
}

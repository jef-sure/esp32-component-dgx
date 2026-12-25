/*
 * dgx_writing.c
 *
 *  The commands dgx writing of the Tcl interpreter, described in
 *  dgx_writing.tcmd: a text of a handwritten font written at once, the
 *  place it takes, and a text written on step by step, as a pen goes.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>
#include <string.h>

#include "dgx_draw.h"
#include "dgx_hw_font.h"
#include "dgx_tcl_draw.h"
#include "draw_memory.h"

#include "../../draw/dgx_draw_priv.h"
#include "dgx_writing_tcl.h"

/* the largest scale, in pixels of a cell, and the widest pen, as the other commands dgx take them */
#define SCALE_MAX 255
#define WIDTH_MAX 1436
/* past this a text is off any screen, whatever its font and scale */
#define PLACE_MAX 0x1000000
/* what a straight piece of a curve adds to its effort, in cells: the pen slows down where a stroke bends */
#define BEND_EFFORT 6.0f

struct dgx_tcl_writing_t
{
    dgx_tcl_t        *tcl;
    dgx_tcl_value_t   screen; /* the reference the script gave, held; the object is found by it at every step */
    dgx_hw_writing_t  state;
    float             effort; /* of the whole text */
    bool              off;    /* the text starts too far away to be drawn */
    char              text[];
};

void dgx_tcl_writings_release(dgx_tcl_writing_t *w)
{
    dgx_tcl_draw_record_release(w->state.writer.font);
    dgx_tcl_value_release(w->tcl, &w->screen);
    free(w);
}

/* the font, the size and the pen of a text; false with the error set */
static bool pen_of(dgx_tcl_call_t *call, dgx_tcl_value_t font, float scale, int32_t width, bool joined, dgx_hw_context_t *ctx)
{
    void *object;
    if (dgx_tcl_value_ref(call, font, &dgx_tcl_draw_font_type, &object) != DGX_TCL_OK) return false;
    *ctx = (dgx_hw_context_t){.font = object, .scale_x = scale, .width = (int)width, .joined = joined};
    if (ctx->font->f_type != DGX_FONT_HW) {
        dgx_tcl_error(call, DGX_TCL_LIT("the font is not a handwritten one: dgx text draw draws with it"));
        return false;
    }
    if (!(scale > 0 && scale <= SCALE_MAX)) {
        dgx_tcl_errorf(call, "bad scale %g: must be above 0 and up to %d", (double)scale, SCALE_MAX);
        return false;
    }
    if (width < 1 || width > WIDTH_MAX) {
        dgx_tcl_errorf(call, "bad width %d: must be from 1 to %d", (int)width, WIDTH_MAX);
        return false;
    }
    return true;
}

/* the same with the screen, the color and the edge of the pen */
static bool ink_of(dgx_tcl_call_t *call, dgx_tcl_value_t on, dgx_tcl_value_t font, float scale, int32_t width, int32_t rgb, bool soft, bool joined,
                   dgx_hw_context_t *ctx)
{
    void *object;
    if (dgx_tcl_value_ref(call, on, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK || !pen_of(call, font, scale, width, joined, ctx)) return false;
    ctx->scr = object;
    if (rgb < 0 || rgb > 0xffffff) {
        dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
        return false;
    }
    ctx->color = dgx_screen_rgb(ctx->scr, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
    if (soft) {
        /* on any other screen DGX writes with a hard pen */
        if (!dgx_pen_is_soft(ctx->scr, DGX_PEN_SOFT | 1)) {
            dgx_tcl_error(call, DGX_TCL_LIT("-soft writes on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut"));
            return false;
        }
        ctx->width |= DGX_PEN_SOFT;
    }
    return true;
}

static bool off_place(int32_t x, int32_t y)
{
    return x < -PLACE_MAX || x > PLACE_MAX || y < -PLACE_MAX || y > PLACE_MAX;
}

dgx_tcl_status_t dgx_tcl_writings_writing_draw(dgx_tcl_call_t *call, dgx_tcl_value_t on, int32_t x, int32_t y, dgx_tcl_str_t text, dgx_tcl_value_t font,
                                               float scale, int32_t width, int32_t color, bool soft, bool joined)
{
    dgx_hw_context_t ctx;
    if (!ink_of(call, on, font, scale, width, color, soft, joined, &ctx)) return DGX_TCL_ERROR;
    if (!off_place(x, y)) dgx_hw_draw(&ctx, (int)x, (int)y, text.text);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_writings_writing_size(dgx_tcl_call_t *call, dgx_tcl_str_t text, dgx_tcl_value_t font, float scale, int32_t width, bool joined)
{
    dgx_hw_context_t ctx;
    int              box[4]; /* zeros for a text that paints nothing */
    if (!pen_of(call, font, scale, width, joined, &ctx)) return DGX_TCL_ERROR;
    dgx_hw_bounds(&ctx, text.text, &box[0], &box[1], &box[2], &box[3]);
    for (int i = 0; i < 4; i++)
        if (dgx_tcl_append_int(call, box[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_writings_writing_new(dgx_tcl_call_t *call, dgx_tcl_value_t on, int32_t x, int32_t y, dgx_tcl_str_t text, dgx_tcl_value_t font,
                                              float scale, int32_t width, int32_t color, bool soft, bool joined)
{
    dgx_hw_context_t ctx;
    if (!ink_of(call, on, font, scale, width, color, soft, joined, &ctx)) return DGX_TCL_ERROR;
    dgx_tcl_writing_t *w = calloc(1, sizeof *w + text.len + 1);
    if (!w) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a writing"));
    memcpy(w->text, text.text, text.len);
    ctx.pace = dgx_hw_pace(ctx.font, BEND_EFFORT);
    w->off   = off_place(x, y);
    dgx_hw_writing_begin_with(&w->state, &ctx, (int)x, (int)y, w->text);
    w->effort = dgx_hw_text_effort(ctx.font, w->text, joined, &ctx.pace);
    w->tcl    = call->tcl;
    w->screen = dgx_tcl_value_keep(call->tcl, on);
    /* a font of a pack stays while the text is written; one of the program does by itself */
    dgx_tcl_draw_record_hold(ctx.font);
    /* a failure lets the writing go by its type */
    return dgx_tcl_return_ref(call, &dgx_tcl_writings_writing_type, w);
}

dgx_tcl_status_t dgx_tcl_writings_writing_step(dgx_tcl_call_t *call, dgx_tcl_writing_t *w, float t)
{
    void *screen;
    if (dgx_tcl_value_ref(call, w->screen, &dgx_tcl_draw_screen_type, &screen) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* another screen under the name the first one had */
    if (screen != w->state.scr) return dgx_tcl_error(call, DGX_TCL_LIT("the screen the text was written on is gone"));
    if (t != t) return dgx_tcl_error(call, DGX_TCL_LIT("bad time NaN: must be from 0 to 1"));
    if (w->off) return dgx_tcl_return_bool(call, t >= 1);
    /* at 1 past the sum of the efforts, whose rounding must not leave the last stroke short */
    return dgx_tcl_return_bool(call, dgx_hw_writing_draw_to(&w->state, t >= 1 ? 2 * w->effort + 1 : t * w->effort));
}

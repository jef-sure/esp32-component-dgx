/*
 * dgx_draw.c
 *
 *  The commands dgx of the Tcl interpreter that draw on a screen, described
 *  in dgx_draw.tcmd: each calls one function of DGX, with the color of the
 *  script, 0xRRGGBB, made a color of the screen by dgx_screen_rgb(). And
 *  the function of the type of the screens, which lets go of a screen the
 *  scripts made.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_tcl_draw.h"
#include "dgx_vscreen.h"

#include "dgx_draw_tcl.h"

/* the largest radius of a circle: the bits above it would ask dgx_fill_circle() for a soft edge */
#define RADIUS_MAX 32767

/* the color 0xRRGGBB of a script as a color of the screen; an error for an integer that is none */
static dgx_tcl_status_t color_of(dgx_tcl_call_t *call, const dgx_screen_t *screen, int32_t rgb, uint32_t *color)
{
    if (rgb < 0 || rgb > 0xffffff) return dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
    *color = dgx_screen_rgb(screen, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_fill(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t color)
{
    uint32_t c;
    if (color_of(call, screen, color, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_pixel(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t color)
{
    uint32_t c;
    if (color_of(call, screen, color, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_set_pixel(screen, (int)x, (int)y, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_line(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t color)
{
    uint32_t c;
    if (color_of(call, screen, color, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_draw_line(screen, (int)x0, (int)y0, (int)x1, (int)y1, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_rect(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t width, int32_t height, int32_t color,
                                   bool fill)
{
    uint32_t c;
    if (color_of(call, screen, color, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (fill) dgx_fill_rectangle(screen, (int)x, (int)y, (int)width, (int)height, c);
    else dgx_draw_rectangle(screen, (int)x, (int)y, (int)width, (int)height, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_circle(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, int32_t radius, int32_t color, bool fill)
{
    uint32_t c;
    if (radius < 0 || radius > RADIUS_MAX) return dgx_tcl_errorf(call, "bad radius %d: must be from 0 to %d", (int)radius, RADIUS_MAX);
    if (color_of(call, screen, color, &c) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (fill) dgx_fill_circle(screen, (int)x, (int)y, (int)radius, c);
    else dgx_draw_circle(screen, (int)x, (int)y, (int)radius, c);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_draw_text(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t x, int32_t y, dgx_tcl_str_t text, const dgx_font_t *font,
                                   int32_t color, int32_t bg)
{
    dgx_font_context_t ctx = {.scr = screen, .font = font};
    if (!font) return dgx_tcl_error(call, DGX_TCL_LIT("no font: -font names one the program lends"));
    if (color_of(call, screen, color, &ctx.color) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* a paper: the cell of the text filled with it, and the letters drawn over it */
    if (bg != -1) {
        if (color_of(call, screen, bg, &ctx.bg) != DGX_TCL_OK) return DGX_TCL_ERROR;
        ctx.flags = DGX_FONT_FILL;
    }
    return dgx_tcl_return_int(call, dgx_font_draw(&ctx, (int)x, (int)y, text.text));
}

dgx_tcl_status_t dgx_tcl_draw_size(dgx_tcl_call_t *call, dgx_screen_t *screen)
{
    if (dgx_tcl_append_int(call, screen->width) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, screen->height);
}

void dgx_tcl_draw_screen_release(dgx_screen_t *screen)
{
    dgx_tcl_memory_t *memory = (dgx_tcl_memory_t *)screen->user_data;
    if (!memory) {
        dgx_screen_destroy(&screen);
        return;
    }
    /* a screen of dgx vscreen: its pixels lie in the memory of the record, which the screen does not free */
    uint8_t     *pixels = ((dgx_vscreen_t *)screen)->v_array;
    const size_t size   = dgx_color_points_to_bytes(screen->color_bits, (uint32_t)screen->width * (uint32_t)screen->height);
    dgx_screen_destroy(&screen);
    memory->free(memory->arg, pixels, size);
    memory->used -= size;
}

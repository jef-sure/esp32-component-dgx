/*
 * dgx_morph.c
 *
 *  The commands dgx morph of the Tcl interpreter, described in
 *  dgx_morph.tcmd: a morph of one character into another made, and a frame
 *  of it drawn. A morph is of one of three kinds: dot to dot in the order
 *  of the font, dots to the nearest cells, or the strokes of a handwritten
 *  font. It copies what it needs of the font, so the font may go before it.
 *  Built with DGX_ENABLE_MORPH.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>

#include "dgx_hw_font.h"
#include "dgx_morph_render.h"
#include "dgx_morph_sources.h"
#include "dgx_tcl_draw.h"
#include "dgx_vscreen.h"

#include "../../text/dgx_morph_glyph_priv.h"
#include "dgx_morph_tcl.h"

/* the largest scale, and the widest dot, in pixels */
#define SCALE_MAX 255
/* the widest pen, as the other commands dgx take it */
#define WIDTH_MAX 1436
/* past this a frame is off any screen, whatever its font and scale */
#define PLACE_MAX 0x1000000

/* one of the three is set, by the kind; strokes may be NULL, for two characters with nothing to draw */
struct dgx_tcl_morph_t
{
    dgx_tcl_morphs_by_t by;
    dgx_morph_glyph_t  *order;
    dgx_morph_t        *cells;
    int                 left, top; /* the corner of the grid of cells from the start of the character on its base line */
    dgx_hw_morph_t     *strokes;
};

void dgx_tcl_morphs_release(dgx_tcl_morph_t *m)
{
    dgx_morph_glyph_destroy(&m->order);
    dgx_morph_destroy(&m->cells);
    dgx_hw_morph_destroy(&m->strokes);
    free(m);
}

/* the one character of a word, a space for an empty one; false with the error set */
static bool char_of(dgx_tcl_call_t *call, dgx_tcl_str_t text, uint32_t *code)
{
    size_t at = 0;
    *code     = ' ';
    if (!text.len) return true;
    *code = dgx_utf8_next(text.text, &at);
    if (at >= text.len) return true;
    dgx_tcl_errorf(call, "bad character \"%s\": must be one character, or {} for none", text.text);
    return false;
}

/* the dots of one character into the nearest of the other; false for no memory */
static bool plan_cells(dgx_tcl_morph_t *m, const dgx_font_t *font, uint32_t from, uint32_t to)
{
    dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, from), *b = dgx_morph_glyph_matrix(font, to);
    if (a && b) m->cells = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL);
    dgx_matrix_destroy(&a);
    dgx_matrix_destroy(&b);
    return m->cells != NULL;
}

/* the strokes of one character into those of the other; false for no memory */
static bool plan_strokes(dgx_tcl_morph_t *m, const dgx_font_t *font, const char *from, const char *to)
{
    const dgx_hw_context_t ctx = {.font = font};
    m->strokes                 = dgx_hw_morph_create(font, from, to, false);
    /* there is no morph of two texts that have no strokes: it draws nothing */
    return m->strokes || (!dgx_hw_bounds(&ctx, from, NULL, NULL, NULL, NULL) && !dgx_hw_bounds(&ctx, to, NULL, NULL, NULL, NULL));
}

dgx_tcl_status_t dgx_tcl_morphs_morph_new(dgx_tcl_call_t *call, dgx_tcl_str_t from, dgx_tcl_str_t to, dgx_tcl_value_t font, dgx_tcl_morphs_by_t by,
                                          uint32_t given)
{
    uint32_t a, b;
    void    *object;
    if (!char_of(call, from, &a) || !char_of(call, to, &b)) return DGX_TCL_ERROR;
    if (dgx_tcl_value_ref(call, font, &dgx_tcl_draw_font_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const dgx_font_t *f       = object;
    const bool        written = f->f_type == DGX_FONT_HW;
    if (!(given & DGX_TCL_MORPHS_MORPH_NEW_GIVEN_BY)) by = written ? DGX_TCL_MORPHS_BY_STROKES : DGX_TCL_MORPHS_BY_ORDER;
    if (written && by != DGX_TCL_MORPHS_BY_STROKES)
        return dgx_tcl_error(call, DGX_TCL_LIT("a handwritten font has no dots: its characters morph -by strokes"));
    if (!written && by == DGX_TCL_MORPHS_BY_STROKES)
        return dgx_tcl_error(call, DGX_TCL_LIT("the font has no strokes: its characters morph -by order or -by cells"));

    dgx_tcl_morph_t *m = calloc(1, sizeof *m);
    if (!m) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a morph"));
    m->by     = by;
    bool made = false;
    switch (by) {
    case DGX_TCL_MORPHS_BY_ORDER: made = (m->order = dgx_morph_glyph_create(f, a, b)) != NULL; break;
    case DGX_TCL_MORPHS_BY_CELLS: {
        int right, bottom;
        if (!dgx_morph_font_box(f, &m->left, &m->top, &right, &bottom)) {
            dgx_tcl_morphs_release(m);
            return dgx_tcl_error(call, DGX_TCL_LIT("the font has no characters"));
        }
        made = plan_cells(m, f, a, b);
        break;
    }
    case DGX_TCL_MORPHS_BY_STROKES: made = plan_strokes(m, f, from.text, to.text); break;
    }
    if (!made) {
        dgx_tcl_morphs_release(m);
        return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a morph"));
    }
    return dgx_tcl_return_ref(call, &dgx_tcl_morphs_morph_type, m);
}

/* a round soft dot of a color, for a screen in memory; NULL for no memory */
static dgx_morph_sprite_t *dot_of(dgx_screen_t *screen, int diameter, int32_t rgb)
{
    dgx_morph_sprite_t *dot = dgx_morph_sprite_create(diameter);
    uint32_t           *lut = malloc(256 * sizeof *lut);
    if (dot && lut) {
        /* from black to the color; a screen of 8 bits takes the brightness of the color, for a table of colors later */
        const uint32_t r = (uint32_t)rgb >> 16, g = (uint32_t)rgb >> 8 & 0xff, b = (uint32_t)rgb & 0xff;
        for (uint32_t i = 0; i < 256; i++)
            lut[i] = dgx_screen_rgb(screen, (uint8_t)(r * i / 255), (uint8_t)(g * i / 255), (uint8_t)(b * i / 255));
        dgx_morph_sprite_set_lut(dot, lut);
        dgx_morph_sprite_set_target(dot, screen);
    } else dgx_morph_sprite_destroy(&dot);
    free(lut);
    return dot;
}

dgx_tcl_status_t dgx_tcl_morphs_morph_draw(dgx_tcl_call_t *call, dgx_tcl_value_t on, int32_t x, int32_t y, dgx_tcl_morph_t *m, float t, float scale,
                                           int32_t rgb, int32_t dot, int32_t width)
{
    void *object;
    if (dgx_tcl_value_ref(call, on, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_screen_t *screen = object;
    if (rgb < 0 || rgb > 0xffffff) return dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
    if (t != t) return dgx_tcl_error(call, DGX_TCL_LIT("bad time NaN: must be from 0 to 1"));
    const bool off = x < -PLACE_MAX || x > PLACE_MAX || y < -PLACE_MAX || y > PLACE_MAX;

    if (m->by == DGX_TCL_MORPHS_BY_STROKES) {
        if (!(scale > 0 && scale <= SCALE_MAX)) return dgx_tcl_errorf(call, "bad scale %g: must be above 0 and up to %d", (double)scale, SCALE_MAX);
        if (dot) return dgx_tcl_error(call, DGX_TCL_LIT("-dot is for a morph of dots: the pen of strokes is -width"));
        if (width < 0 || width > WIDTH_MAX) return dgx_tcl_errorf(call, "bad width %d: must be from 1 to %d", (int)width, WIDTH_MAX);
        const dgx_hw_context_t ctx = {
            .scr     = screen,
            .scale_x = scale,
            .width   = (int)width,
            .color   = dgx_screen_rgb(screen, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb),
        };
        if (!off) dgx_hw_morph_draw_with(&ctx, (int)x, (int)y, m->strokes, t);
        return DGX_TCL_OK;
    }

    if (!(scale >= 1 && scale <= SCALE_MAX) || scale != (float)(int)scale)
        return dgx_tcl_errorf(call, "bad scale %g: must be a whole number from 1 to %d for a morph of dots", (double)scale, SCALE_MAX);
    if (width) return dgx_tcl_error(call, DGX_TCL_LIT("-width is for a morph of strokes: the size of the dots is -dot"));
    if (dot < 0 || dot > SCALE_MAX) return dgx_tcl_errorf(call, "bad dot %d: must be from 1 to %d", (int)dot, SCALE_MAX);
    const int bits = screen->color_bits;
    if (!dgx_vscreen_is_linear(screen) || (bits != 8 && bits != 16 && bits != 18 && bits != 24))
        return dgx_tcl_error(call, DGX_TCL_LIT("a morph of dots is drawn on a screen in memory of 8, 16, 18, or 24 bits"));
    if (off) return DGX_TCL_OK;
    const int           cell   = (int)scale;
    dgx_morph_sprite_t *sprite = dot_of(screen, dot ? (int)dot : cell, rgb);
    if (!sprite) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for the dot of a morph"));
    dgx_screen_batch_begin(screen);
    if (m->order) dgx_morph_glyph_draw(m->order, t, (int)x, (int)y, cell, dgx_morph_sprite_dot, sprite);
    else dgx_morph_draw(m->cells, t, (int)x + m->left * cell, (int)y + m->top * cell, cell, false, dgx_morph_sprite_dot, sprite);
    dgx_screen_batch_end(screen);
    dgx_morph_sprite_destroy(&sprite);
    return DGX_TCL_OK;
}

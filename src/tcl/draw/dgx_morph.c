/*
 * dgx_morph.c
 *
 *  The commands dgx morph of the Tcl interpreter, described in
 *  dgx_morph.tcmd: a morph of one text into another made, letter by letter,
 *  a frame of it drawn and the place its frames take. A morph is of one of
 *  four kinds: dot to dot in the order of the font, dots to the nearest
 *  cells, dots out of the neighbors as in Life, or the strokes of a
 *  handwritten font. Dots morph from a picture into a picture too. A morph
 *  copies what it needs of the font or the picture, which may go before it. And the commands dgx glow, the
 *  light of the dots of morphs. Built with DGX_ENABLE_MORPH.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>

#include "../../draw/dgx_draw_priv.h"
#include "dgx_bits.h"
#include "dgx_hw_font.h"
#include "dgx_morph_render.h"
#include "dgx_morph_sources.h"
#include "dgx_tcl_draw.h"
#include "dgx_vscreen.h"
#include "draw_memory.h"

#include "../../text/dgx_morph_glyph_priv.h"
#include "dgx_morph_tcl.h"

/* the largest scale, and the widest dot, in pixels */
#define SCALE_MAX 255
/* the widest pen, as the other commands dgx take it */
#define WIDTH_MAX 1436
/* past this a frame is off any screen, whatever its font and scale */
#define PLACE_MAX 0x1000000
/* past this every letter waits for a hundred others */
#define STAGGER_MAX 100

/* a letter of a morph of dots: one of the two is set, by the kind; its place in each text, in dots of the font */
typedef struct {
    dgx_morph_glyph_t *order;
    dgx_morph_t       *cells;
    int32_t            from_x, to_x;
    bool               changes;
} letter_t;

/* strokes is of one character into one, written of longer texts; all are NULL for two texts with nothing to draw */
struct dgx_tcl_morph_t
{
    dgx_tcl_morphs_by_t  by;
    dgx_hw_morph_t      *strokes;
    dgx_hw_morph_text_t *written;
    int                  left, top, right, bottom; /* the box of the characters of a font of dots, from the start of one on its base line */
    size_t               changed;                  /* the letters that change */
    size_t               length;                   /* the letters of dots */
    letter_t             letters[];
};

void dgx_tcl_morphs_release(dgx_tcl_morph_t *m)
{
    for (size_t i = 0; i < m->length; i++) {
        dgx_morph_glyph_destroy(&m->letters[i].order);
        dgx_morph_destroy(&m->letters[i].cells);
    }
    dgx_hw_morph_destroy(&m->strokes);
    dgx_hw_morph_text_destroy(&m->written);
    free(m);
}

/* the next character of a text and its place in a line, *pen moved past it; a space, which takes no place, after the end */
static uint32_t char_of(const dgx_font_t *font, dgx_tcl_str_t text, size_t *at, int32_t *pen, int32_t *x, bool *drawn)
{
    int advance = 0;
    *x          = *pen;
    *drawn      = false;
    if (*at >= text.len) return ' ';
    const uint32_t     code = dgx_utf8_next(text.text, at);
    const dgx_glyph_t *g    = dgx_font_glyph(font, code, &advance);
    *drawn                  = g && g->width > 0;
    *pen += advance;
    return code;
}

/* how the dots of cells find each other */
typedef struct {
    dgx_morph_from_func_t sources;
    int                   radius;
    dgx_morph_options_t   options;
} way_t;

static bool way_of(dgx_tcl_call_t *call, dgx_tcl_morphs_by_t by, int32_t radius, bool merge, int32_t merge_radius, way_t *way)
{
    *way = (way_t){.sources = dgx_morph_from_cells, .radius = (int)radius};
    if (radius < 0 || radius > INT16_MAX) return dgx_tcl_errorf(call, "bad radius %d: must be from 0 to %d", (int)radius, INT16_MAX), false;
    if (merge_radius < 0 || merge_radius > INT16_MAX)
        return dgx_tcl_errorf(call, "bad mergeradius %d: must be from 0 to %d", (int)merge_radius, INT16_MAX), false;
    if (radius && by != DGX_TCL_MORPHS_BY_CELLS) return dgx_tcl_error(call, DGX_TCL_LIT("-radius is for a morph -by cells")), false;
    if (merge && by != DGX_TCL_MORPHS_BY_CELLS && by != DGX_TCL_MORPHS_BY_LIFE)
        return dgx_tcl_error(call, DGX_TCL_LIT("-merge is for a morph -by cells or -by life")), false;
    if (merge_radius && !merge) return dgx_tcl_error(call, DGX_TCL_LIT("-mergeradius goes with -merge")), false;
    if (by == DGX_TCL_MORPHS_BY_LIFE) way->sources = dgx_morph_from_life;
    else if (radius) way->sources = dgx_morph_from_cells_within;
    if (merge) way->options = (dgx_morph_options_t){.orphans = DGX_MORPH_ORPHANS_MERGE, .merge_radius = (int)merge_radius};
    return true;
}

/* the dots of one character into those of the other; NULL for no memory */
static dgx_morph_t *plan_cells(const dgx_font_t *font, uint32_t from, uint32_t to, way_t *way)
{
    dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, from), *b = dgx_morph_glyph_matrix(font, to);
    dgx_morph_t      *m = a && b ? dgx_morph_plan(a, b, way->sources, &way->radius, &way->options) : NULL;
    dgx_matrix_destroy(&a);
    dgx_matrix_destroy(&b);
    return m;
}

/* the letters of a morph of dots; false for no memory */
static bool plan_dots(dgx_tcl_morph_t *m, const dgx_font_t *font, dgx_tcl_str_t from, dgx_tcl_str_t to, size_t length, way_t *way)
{
    size_t  at_a = 0, at_b = 0;
    int32_t pen_a = 0, pen_b = 0;
    for (size_t i = 0; i < length; i++) {
        letter_t      *l = &m->letters[i];
        bool           has_a, has_b;
        const uint32_t a = char_of(font, from, &at_a, &pen_a, &l->from_x, &has_a), b = char_of(font, to, &at_b, &pen_b, &l->to_x, &has_b);
        /* a letter out of nothing, or into it, stays in its own place */
        if (!has_a) l->from_x = l->to_x;
        else if (!has_b) l->to_x = l->from_x;
        l->changes = (has_a || has_b) && (a != b || l->from_x != l->to_x);
        m->changed += l->changes;
        m->length = i + 1; /* what is made so far, for the release */
        if (m->by == DGX_TCL_MORPHS_BY_ORDER) l->order = dgx_morph_glyph_create(font, a, b);
        else l->cells = plan_cells(font, a, b, way);
        if (!l->order && !l->cells) return false;
    }
    return true;
}

/* the strokes of one text into those of the other; false for no memory */
static bool plan_strokes(dgx_tcl_morph_t *m, const dgx_font_t *font, const char *from, const char *to, size_t length, bool joined)
{
    if (length > 1) {
        m->written = dgx_hw_morph_text_create(font, from, to, joined);
        for (size_t i = 0; m->written && i < m->written->length; i++) m->changed += m->written->letters[i] && m->written->letters[i]->changes;
        return m->written != NULL;
    }
    const dgx_hw_context_t ctx = {.font = font};
    m->strokes                 = dgx_hw_morph_create(font, from, to, joined);
    /* there is no morph of two texts that have no strokes: it draws nothing */
    return m->strokes || (!dgx_hw_bounds(&ctx, from, NULL, NULL, NULL, NULL) && !dgx_hw_bounds(&ctx, to, NULL, NULL, NULL, NULL));
}

dgx_tcl_status_t dgx_tcl_morphs_morph_new(dgx_tcl_call_t *call, dgx_tcl_str_t from, dgx_tcl_str_t to, dgx_tcl_value_t font, dgx_tcl_morphs_by_t by,
                                          bool joined, int32_t radius, bool merge, int32_t merge_radius, uint32_t given)
{
    void *object;
    way_t way;
    if (dgx_tcl_value_ref(call, font, &dgx_tcl_draw_font_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const dgx_font_t *f       = object;
    const bool        written = f->f_type == DGX_FONT_HW;
    if (!(given & DGX_TCL_MORPHS_MORPH_NEW_GIVEN_BY)) by = written ? DGX_TCL_MORPHS_BY_STROKES : DGX_TCL_MORPHS_BY_ORDER;
    if (written && by != DGX_TCL_MORPHS_BY_STROKES)
        return dgx_tcl_error(call, DGX_TCL_LIT("a handwritten font has no dots: its characters morph -by strokes"));
    if (!written && by == DGX_TCL_MORPHS_BY_STROKES)
        return dgx_tcl_error(call, DGX_TCL_LIT("the font has no strokes: its characters morph -by order, -by cells, or -by life"));
    if (!written && joined) return dgx_tcl_error(call, DGX_TCL_LIT("-joined is for a handwritten font"));

    if (!way_of(call, by, radius, merge, merge_radius, &way)) return DGX_TCL_ERROR;

    const size_t     a = dgx_utf8_length(from.text), b = dgx_utf8_length(to.text), length = a > b ? a : b;
    dgx_tcl_morph_t *m = calloc(1, sizeof *m + (written ? 0 : length * sizeof m->letters[0]));
    if (!m) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a morph"));
    m->by = by;
    if (!written && !dgx_morph_font_box(f, &m->left, &m->top, &m->right, &m->bottom)) {
        dgx_tcl_morphs_release(m);
        return dgx_tcl_error(call, DGX_TCL_LIT("the font has no characters"));
    }
    if (written ? !plan_strokes(m, f, from.text, to.text, length, joined) : !plan_dots(m, f, from, to, length, &way)) {
        dgx_tcl_morphs_release(m);
        return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a morph"));
    }
    return dgx_tcl_return_ref(call, &dgx_tcl_morphs_morph_type, m);
}

/* the pixels of a screen that are not black as cells, none for an empty word; false with the error set, *cells NULL then */
static bool cells_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, dgx_bit_matrix_t **cells)
{
    dgx_tcl_str_t text;
    void         *object;
    *cells = NULL;
    if (dgx_tcl_value_str(call, word, &text) != DGX_TCL_OK) return false;
    if (!text.len) return true;
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return false;
    dgx_screen_t *s = object;
    if (!dgx_screen_is_readable(s))
        return dgx_tcl_error(call, DGX_TCL_LIT("the screen does not give its pixels back: a display behind a bus keeps them in the panel")), false;
    dgx_bit_matrix_t *m = dgx_matrix_create(s->width, s->height);
    if (!m) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a morph")), false;
    const uint32_t black = dgx_screen_rgb(s, 0, 0, 0);
    for (int y = 0; y < s->height; y++)
        for (int x = 0; x < s->width; x++)
            if (dgx_get_pixel(s, x, y) != black) dgx_matrix_set_point(m, x, y, true);
    *cells = m;
    return true;
}

dgx_tcl_status_t dgx_tcl_morphs_morph_picture(dgx_tcl_call_t *call, dgx_tcl_value_t from, dgx_tcl_value_t to, dgx_tcl_morphs_by_t by, int32_t radius,
                                              bool merge, int32_t merge_radius)
{
    way_t             way;
    dgx_bit_matrix_t *a, *b = NULL;
    dgx_tcl_morph_t  *m = NULL;
    if (by != DGX_TCL_MORPHS_BY_CELLS && by != DGX_TCL_MORPHS_BY_LIFE) return dgx_tcl_error(call, DGX_TCL_LIT("pictures morph -by cells or -by life"));
    if (!way_of(call, by, radius, merge, merge_radius, &way)) return DGX_TCL_ERROR;
    const bool ok = cells_of(call, from, &a) && cells_of(call, to, &b);
    if (ok) {
        /* one letter of dots, whose box is that of the pictures */
        m = calloc(1, sizeof *m + sizeof m->letters[0]);
        if (m) {
            m->by = by, m->length = m->changed = 1;
            m->letters[0].changes = true;
            m->letters[0].cells   = dgx_morph_plan(a, b, way.sources, &way.radius, &way.options);
            if (!m->letters[0].cells) dgx_tcl_morphs_release(m), m = NULL;
        }
        if (m) m->right = m->letters[0].cells->width, m->bottom = m->letters[0].cells->height;
        else dgx_tcl_error(call, DGX_TCL_LIT("no memory for a morph"));
    }
    dgx_matrix_destroy(&a);
    dgx_matrix_destroy(&b);
    return m ? dgx_tcl_return_ref(call, &dgx_tcl_morphs_morph_type, m) : DGX_TCL_ERROR;
}

/* the scale, the dots and the pen of a morph; false with the error set */
static bool sizes_ok(dgx_tcl_call_t *call, const dgx_tcl_morph_t *m, float scale, int32_t dot, int32_t width)
{
    if (m->by == DGX_TCL_MORPHS_BY_STROKES) {
        if (!(scale > 0 && scale <= SCALE_MAX))
            return dgx_tcl_errorf(call, "bad scale %g: must be above 0 and up to %d", (double)scale, SCALE_MAX), false;
        if (dot) return dgx_tcl_error(call, DGX_TCL_LIT("-dot is for a morph of dots: the pen of strokes is -width")), false;
        if (width < 0 || width > WIDTH_MAX) return dgx_tcl_errorf(call, "bad width %d: must be from 1 to %d", (int)width, WIDTH_MAX), false;
        return true;
    }
    if (!(scale >= 1 && scale <= SCALE_MAX) || scale != (float)(int)scale)
        return dgx_tcl_errorf(call, "bad scale %g: must be a whole number from 1 to %d for a morph of dots", (double)scale, SCALE_MAX), false;
    if (width) return dgx_tcl_error(call, DGX_TCL_LIT("-width is for a morph of strokes: the size of the dots is -dot")), false;
    if (dot < 0 || dot > SCALE_MAX) return dgx_tcl_errorf(call, "bad dot %d: must be from 1 to %d", (int)dot, SCALE_MAX), false;
    return true;
}

/*
 * The time of the next letter that changes, when each starts stagger of the time of a letter after the one before it and
 * the last ends at 1; *n counts them. A letter that does not change is the same at any time.
 */
static float time_of(const dgx_tcl_morph_t *m, float t, float stagger, bool changes, size_t *n)
{
    if (!changes || m->changed < 2 || t >= 1) return t;
    t = t * (1 + (float)(m->changed - 1) * stagger) - (float)(*n)++ * stagger;
    return t < 0 ? 0 : t > 1 ? 1 : t;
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

/* a renderer of light with what it does not tell; its dot is kept here, so a firmware that makes no glow has none of it */
struct dgx_tcl_glow_t {
    dgx_morph_glow_t    *glow;
    dgx_morph_dot_func_t dot;
    int                  bits;
    int                  blur; /* the passes, which the filter reads at every frame */
};

/* the letters of a morph of dots, each at its place and time, put out by dot */
static void draw_letters(const dgx_tcl_morph_t *m, int32_t x, int32_t y, int cell, float t, float stagger, dgx_morph_dot_func_t dot, void *to)
{
    size_t n = 0;
    for (size_t i = 0; i < m->length; i++) {
        const letter_t *l    = &m->letters[i];
        const float     at_t = time_of(m, t, stagger, l->changes, &n);
        /* the letter moves from its place in the one text to that in the other, to the nearest pixel */
        const float   way = (float)(l->to_x - l->from_x) * (float)cell * at_t;
        const int64_t at  = (int64_t)x + (int64_t)l->from_x * cell + (int64_t)(way < 0 ? way - 0.5f : way + 0.5f);
        if (at < -PLACE_MAX || at > PLACE_MAX) continue;
        if (l->order) dgx_morph_glyph_draw(l->order, at_t, (int)at, (int)y, cell, dot, to);
        else dgx_morph_draw(l->cells, at_t, (int)at + m->left * cell, (int)y + m->top * cell, cell, false, dot, to);
    }
}

dgx_tcl_status_t dgx_tcl_morphs_morph_draw(dgx_tcl_call_t *call, dgx_tcl_value_t on, int32_t x, int32_t y, dgx_tcl_morph_t *m, float t, float scale,
                                           int32_t rgb, int32_t dot, int32_t width, float stagger, bool soft, uint32_t given)
{
    void                 *object;
    const dgx_tcl_glow_t *glow   = NULL;
    dgx_screen_t         *screen = NULL;
    if (dgx_tcl_value_ref(call, on, &dgx_tcl_morphs_glow_type, &object) == DGX_TCL_OK) glow = object;
    else if (dgx_tcl_value_ref(call, on, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    else screen = object;
    if (rgb < 0 || rgb > 0xffffff) return dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
    if (t != t) return dgx_tcl_error(call, DGX_TCL_LIT("bad time NaN: must be from 0 to 1"));
    if (!(stagger >= 0 && stagger <= STAGGER_MAX)) return dgx_tcl_errorf(call, "bad stagger %g: must be from 0 to %d", (double)stagger, STAGGER_MAX);
    if (!sizes_ok(call, m, scale, dot, width)) return DGX_TCL_ERROR;
    const bool off = x < -PLACE_MAX || x > PLACE_MAX || y < -PLACE_MAX || y > PLACE_MAX;
    t              = t < 0 ? 0 : t > 1 ? 1 : t;

    if (glow) {
        if (m->by == DGX_TCL_MORPHS_BY_STROKES) return dgx_tcl_error(call, DGX_TCL_LIT("a glow takes a morph of dots: strokes are drawn on a screen"));
        if (given & (DGX_TCL_MORPHS_MORPH_DRAW_GIVEN_COLOR | DGX_TCL_MORPHS_MORPH_DRAW_GIVEN_DOT))
            return dgx_tcl_error(call, DGX_TCL_LIT("a glow has the size of its dots and the colors of its -lut: no -dot and no -color"));
    }
    if (soft && m->by != DGX_TCL_MORPHS_BY_STROKES) return dgx_tcl_error(call, DGX_TCL_LIT("-soft is for a morph of strokes: dots are soft as they are"));
    /* on any other screen DGX draws with a hard pen */
    if (soft && !dgx_pen_is_soft(screen, DGX_PEN_SOFT | 1))
        return dgx_tcl_error(call, DGX_TCL_LIT("-soft draws on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut"));

    if (m->by == DGX_TCL_MORPHS_BY_STROKES) {
        const dgx_hw_context_t ctx = {
            .scr     = screen,
            .scale_x = scale,
            .width   = soft ? (width ? (int)width : 1) | DGX_PEN_SOFT : (int)width,
            .color   = dgx_screen_rgb(screen, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb),
        };
        size_t n = 0;
        if (off) return DGX_TCL_OK;
        dgx_screen_batch_begin(screen);
        dgx_hw_morph_draw_with(&ctx, (int)x, (int)y, m->strokes, t);
        for (size_t i = 0; m->written && i < m->written->length; i++) {
            const dgx_hw_morph_t *l = m->written->letters[i];
            if (l) dgx_hw_morph_draw_with(&ctx, (int)x, (int)y, l, time_of(m, t, stagger, l->changes, &n));
        }
        dgx_screen_batch_end(screen);
        return DGX_TCL_OK;
    }

    if (glow) {
        if (!off) draw_letters(m, x, y, (int)scale, t, stagger, glow->dot, glow->glow);
        return DGX_TCL_OK;
    }
    const int bits = screen->color_bits;
    if (!dgx_vscreen_is_linear(screen) || (bits != 8 && bits != 16 && bits != 18 && bits != 24))
        return dgx_tcl_error(call, DGX_TCL_LIT("a morph of dots is drawn on a screen in memory of 8, 16, 18, or 24 bits"));
    if (off) return DGX_TCL_OK;
    const int           cell   = (int)scale;
    dgx_morph_sprite_t *sprite = dot_of(screen, dot ? (int)dot : cell, rgb);
    if (!sprite) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for the dot of a morph"));
    dgx_screen_batch_begin(screen);
    draw_letters(m, x, y, cell, t, stagger, dgx_morph_sprite_dot, sprite);
    dgx_screen_batch_end(screen);
    dgx_morph_sprite_destroy(&sprite);
    return DGX_TCL_OK;
}

/* a box, its right and bottom past its last pixels, made to hold another; one of no width holds nothing yet */
static void box_add(int64_t box[4], int64_t left, int64_t top, int64_t right, int64_t bottom)
{
    const bool first = box[0] == box[2];
    if (first || left < box[0]) box[0] = left;
    if (first || top < box[1]) box[1] = top;
    if (first || right > box[2]) box[2] = right;
    if (first || bottom > box[3]) box[3] = bottom;
}

dgx_tcl_status_t dgx_tcl_morphs_morph_size(dgx_tcl_call_t *call, dgx_tcl_morph_t *m, float scale, int32_t dot, int32_t width)
{
    int64_t box[4] = {0};
    if (!sizes_ok(call, m, scale, dot, width)) return DGX_TCL_ERROR;
    if (m->by == DGX_TCL_MORPHS_BY_STROKES) {
        const dgx_hw_context_t ctx    = {.scale_x = scale, .width = (int)width};
        const size_t           length = m->written ? m->written->length : 1;
        for (size_t i = 0; i < length; i++) {
            int left, top, w, h;
            if (dgx_hw_morph_bounds(&ctx, m->written ? m->written->letters[i] : m->strokes, &left, &top, &w, &h))
                box_add(box, left, top, (int64_t)left + w, (int64_t)top + h);
        }
    } else {
        /* a dot larger than its cell stands out of it */
        const int64_t cell = (int64_t)scale, out = dot > cell ? (dot - cell + 1) / 2 : 0;
        for (size_t i = 0; i < m->length; i++) {
            const int64_t a = m->letters[i].from_x, b = m->letters[i].to_x;
            box_add(box, ((a < b ? a : b) + m->left) * cell - out, m->top * cell - out, ((a > b ? a : b) + m->right) * cell + out, m->bottom * cell + out);
        }
    }
    const int64_t size[4] = {box[0], box[1], box[2] - box[0], box[3] - box[1]};
    for (int i = 0; i < 4; i++)
        if (dgx_tcl_append_int(call, (int32_t)(size[i] > INT32_MAX ? INT32_MAX : size[i])) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

/* ---- The glow ------------------------------------------------------------ */

/* a side of a glow and its pixels: they go to int in DGX, and a display has no more of them */
#define GLOW_SIDE_MAX 4096
#define BLUR_MAX      16

void dgx_tcl_morphs_glow_release(dgx_tcl_glow_t *g)
{
    dgx_morph_glow_destroy(&g->glow);
    free(g);
}

/* the colors of a table, RGB565, as a glow of the depth takes them */
static void glow_lut(dgx_tcl_glow_t *g, const uint16_t *lut, uint32_t *colors)
{
    for (int i = 0; i < 256; i++) {
        /* the bits of a part repeated below it: the full 31 or 63 is 255 */
        const uint32_t c = lut[i], r = c >> 11, green = c >> 5 & 63, b = c & 31;
        const uint8_t  r8 = (uint8_t)(r << 3 | r >> 2), g8 = (uint8_t)(green << 2 | green >> 4), b8 = (uint8_t)(b << 3 | b >> 2);
        colors[i] = g->bits == 16 ? c : g->bits == 18 ? dgx_rgb_to_18(r8, g8, b8) : dgx_rgb_to_24(r8, g8, b8);
    }
    dgx_morph_glow_set_lut(g->glow, colors);
}

dgx_tcl_status_t dgx_tcl_morphs_glow_new(dgx_tcl_call_t *call, int32_t width, int32_t height, int32_t cell, dgx_tcl_value_t table, int32_t blur,
                                         int32_t bits)
{
    const uint16_t *lut;
    if (width < 1 || width > GLOW_SIDE_MAX || height < 1 || height > GLOW_SIDE_MAX)
        return dgx_tcl_errorf(call, "bad size %dx%d: a glow is from 1x1 to %dx%d", (int)width, (int)height, GLOW_SIDE_MAX, GLOW_SIDE_MAX);
    if (cell < 1 || cell > SCALE_MAX) return dgx_tcl_errorf(call, "bad cell %d: must be from 1 to %d", (int)cell, SCALE_MAX);
    if (blur < 0 || blur > BLUR_MAX) return dgx_tcl_errorf(call, "bad blur %d: must be from 0 to %d", (int)blur, BLUR_MAX);
    if (bits != 16 && bits != 18 && bits != 24) return dgx_tcl_errorf(call, "bad bits %d: a glow is of 16, 18, or 24", (int)bits);
    if (!dgx_tcl_draw_lut_of(call, table, &lut)) return DGX_TCL_ERROR;

    dgx_tcl_glow_t *g      = calloc(1, sizeof *g);
    uint32_t       *colors = g && lut ? malloc(256 * sizeof *colors) : NULL;
    if (g) {
        g->bits = (int)bits, g->blur = (int)blur, g->dot = dgx_morph_glow_dot;
        if (!lut || colors) g->glow = dgx_morph_glow_create((int)width, (int)height, (int)cell, (uint8_t)bits);
    }
    if (!g || !g->glow || (blur && dgx_morph_glow_set_filter(g->glow, dgx_morph_glow_blur, &g->blur) != ESP_OK)) {
        free(colors);
        if (g) dgx_tcl_morphs_glow_release(g);
        return dgx_tcl_errorf(call, "no memory for a glow of %dx%d", (int)width, (int)height);
    }
    if (lut) glow_lut(g, lut, colors);
    free(colors);
    return dgx_tcl_return_ref(call, &dgx_tcl_morphs_glow_type, g);
}

dgx_tcl_status_t dgx_tcl_morphs_glow_show(dgx_tcl_call_t *call, dgx_tcl_glow_t *g, dgx_tcl_value_t on, int32_t x, int32_t y, float t)
{
    void *object;
    if (dgx_tcl_value_ref(call, on, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_screen_t *screen = object;
    if (t != t) return dgx_tcl_error(call, DGX_TCL_LIT("bad time NaN: must be from 0 to 1"));
    if (screen->color_bits != g->bits)
        return dgx_tcl_errorf(call, "the glow is of %d bits and the screen of %d: -bits of dgx glow new sets them", g->bits, (int)screen->color_bits);
    /* off the screen the frame is taken all the same */
    if (x < -PLACE_MAX || x > PLACE_MAX || y < -PLACE_MAX || y > PLACE_MAX) screen = NULL;
    dgx_morph_glow_present(g->glow, t, screen, (int)x, (int)y);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_morphs_glow_clear(dgx_tcl_call_t *call, dgx_tcl_glow_t *g)
{
    (void)call;
    dgx_morph_glow_reset(g->glow);
    return DGX_TCL_OK;
}

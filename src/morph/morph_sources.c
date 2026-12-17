#include <stdlib.h>
#include <string.h>

#include "dgx_bitmap.h"
#include "dgx_morph_sources.h"
#include "../text/dgx_morph_glyph_priv.h"
#include "../text/dgx_font_priv.h"

typedef struct {
    dgx_bit_matrix_t *matrix;
    int x0;
    int y0;
} dgx_morph_glyph_ctx_t;

static bool dgx_morph_glyph_set(void *user_data, int x, int y)
{
    dgx_morph_glyph_ctx_t *ctx = user_data;
    dgx_matrix_set_point(ctx->matrix, ctx->x0 + x, ctx->y0 + y, true);
    return true;
}

/* Fonts generated before yBottomMax/xOffsetLowest/xRightMax fall back to a glyph scan. */
static bool dgx_morph_font_box(const dgx_font_t *font, int *left, int *top, int *right, int *bottom)
{
    if (font->x_right_max > font->x_offset_lowest && font->y_bottom_max > font->y_offset_lowest) {
        *left = font->x_offset_lowest;
        *top = font->y_offset_lowest;
        *right = font->x_right_max;
        *bottom = font->y_bottom_max;
        return true;
    }
    bool any = false;
    for (const dgx_glyph_array_t *r = font->glyph_ranges; r && r->number; ++r) {
        for (uint32_t i = 0; i < r->number; ++i) {
            const dgx_glyph_t *g = &font->glyphs[r->glyph + i];
            if (g->width <= 0 || g->height <= 0) continue;
            int l = g->x_offset, t = g->y_offset;
            int rr = l + g->width, b = t + g->height;
            if (!any || l < *left) *left = l;
            if (!any || t < *top) *top = t;
            if (!any || rr > *right) *right = rr;
            if (!any || b > *bottom) *bottom = b;
            any = true;
        }
    }
    return any;
}

dgx_bit_matrix_t *dgx_morph_glyph_matrix(const dgx_font_t *font, uint32_t code_point)
{
    if (!font || font->f_type == DGX_FONT_HW) return NULL; /* a handwritten font has pen paths, not pixels */
    int left, top, right, bottom;
    if (!dgx_morph_font_box(font, &left, &top, &right, &bottom)) return NULL;
    dgx_bit_matrix_t *m = dgx_matrix_create((uint16_t)(right - left), (uint16_t)(bottom - top));
    if (!m) return NULL;

    int16_t x_advance;
    const dgx_glyph_t *g = dgx_font_glyph(font, code_point, &x_advance);
    if (!g) return m;
    dgx_morph_glyph_ctx_t ctx = {
        .matrix = m,
        .x0 = g->x_offset - left,
        .y0 = g->y_offset - top,
    };
    if (font->f_type == DGX_FONT_DOTS) {
        const dgx_font_dot_t *dots = (const dgx_font_dot_t *)dgx_glyph_bits(font, g);
        for (int i = 0; dots && i < g->count; ++i) {
            dgx_morph_glyph_set(&ctx, dots[i].x, dots[i].y);
        }
    } else if (dgx_glyph_bits(font, g)) {
        /* a font of 2 or 4 bits a pixel gives the pixels DGX_FONT_MONO draws */
        dgx_font_glyph_foreach_ink(font, g, dgx_morph_glyph_set, &ctx);
    }
    return m;
}

dgx_bit_matrix_t *dgx_matrix_from_bw_bitmap(dgx_bw_bitmap_t *bmap)
{
    if (!bmap || !bmap->bitmap || bmap->width <= 0 || bmap->height <= 0 ||
        bmap->width > UINT16_MAX || bmap->height > UINT16_MAX) {
        return NULL;
    }
    dgx_bit_matrix_t *m = dgx_matrix_create((uint16_t)bmap->width, (uint16_t)bmap->height);
    if (!m) return NULL;
    dgx_morph_glyph_ctx_t ctx = { .matrix = m, .x0 = 0, .y0 = 0 };
    dgx_bw_bitmap_foreach_set(bmap, dgx_morph_glyph_set, &ctx);
    return m;
}


/* Returns ' ' past the end of the string. */
static uint32_t dgx_morph_text_next(const char *utf8, size_t len, size_t *idx)
{
    return utf8 && *idx < len ? dgx_utf8_next(utf8, idx) : ' ';
}

dgx_morph_text_t *dgx_morph_text_plan(
    const dgx_font_t          *font,
    const char                *from,
    const char                *to,
    size_t                     length,
    dgx_morph_from_func_t      sources,
    void                      *user_data,
    const dgx_morph_options_t *options)
{
    if (!font) return NULL;
    if (!length) {
        size_t a = dgx_utf8_length(from), b = dgx_utf8_length(to);
        length = a > b ? a : b;
    }
    dgx_morph_text_t *text = calloc(1, sizeof(*text) + length * sizeof(dgx_morph_t *));
    if (!text) return NULL;
    text->length = length;
    text->letters = (dgx_morph_t **)(text + 1);

    size_t from_len = from ? strlen(from) : 0, to_len = to ? strlen(to) : 0;
    size_t from_idx = 0, to_idx = 0;
    for (size_t i = 0; i < length; ++i) {
        uint32_t f = dgx_morph_text_next(from, from_len, &from_idx);
        uint32_t t = dgx_morph_text_next(to, to_len, &to_idx);
        dgx_bit_matrix_t *fm = dgx_morph_glyph_matrix(font, f);
        dgx_bit_matrix_t *tm = dgx_morph_glyph_matrix(font, t);
        if (fm && tm) {
            if (!dgx_matrix_equals(fm, tm)) text->changed = i + 1;
            text->width = fm->width;
            text->height = fm->height;
            text->letters[i] = dgx_morph_plan(fm, tm, sources, user_data, options);
        }
        dgx_matrix_destroy(&fm);
        dgx_matrix_destroy(&tm);
        if (!text->letters[i]) {
            dgx_morph_text_destroy(&text);
            return NULL;
        }
    }
    return text;
}

/* sources of the old form, called through one of the new, as dgx_morph_create_with() calls them */
DGX_DEPRECATED_USE_BEGIN
typedef struct {
    dgx_morph_sources_func_t sources;
    void                    *user_data;
} dgx_morph_text_old_sources_t;

static int dgx_morph_text_old_sources(
    void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES])
{
    const dgx_morph_text_old_sources_t *old = (const dgx_morph_text_old_sources_t *)user_data;
    return old->sources(ctx, x, y, pass, out, old->user_data);
}

dgx_morph_text_t *dgx_morph_text_create(
    const dgx_font_t        *font,
    const char              *from,
    const char              *to,
    size_t                   length,
    dgx_morph_sources_func_t sources,
    void                    *user_data)
{
    /* the sources of DGX as their new forms, so that the planner knows them and searches on words of bits */
    if (!sources) return dgx_morph_text_plan(font, from, to, length, NULL, user_data, NULL);
    if (sources == dgx_morph_sources_life) return dgx_morph_text_plan(font, from, to, length, dgx_morph_from_life, user_data, NULL);
    if (sources == dgx_morph_sources_cells) return dgx_morph_text_plan(font, from, to, length, dgx_morph_from_cells, user_data, NULL);
    if (sources == dgx_morph_sources_cells_within)
        return dgx_morph_text_plan(font, from, to, length, dgx_morph_from_cells_within, user_data, NULL);
    dgx_morph_text_old_sources_t old = {.sources = sources, .user_data = user_data};
    return dgx_morph_text_plan(font, from, to, length, dgx_morph_text_old_sources, &old, NULL);
}
DGX_DEPRECATED_USE_END

void dgx_morph_text_destroy(dgx_morph_text_t **text)
{
    if (!text || !*text) return;
    for (size_t i = 0; i < (*text)->length; ++i) {
        dgx_morph_destroy(&(*text)->letters[i]);
    }
    free(*text);
    *text = NULL;
}

/* a coordinate a part t of the way from a to b, to the nearest pixel */
static int dgx_morph_symbol_step(int a, int b, float t)
{
    float d = (float)(b - a) * t;
    return a + (int)(d < 0.0f ? d - 0.5f : d + 0.5f);
}

void dgx_morph_glyph_draw(const dgx_morph_glyph_t *morph, float t, int x, int y, int cell, dgx_morph_dot_func_t dot, void *user_data)
{
    if (!morph || !dot || morph->number_of_dots <= 0 || cell < 1) return;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    /* a glyph out of nothing comes out of the middle of the other and lights up; one into nothing goes there and fades */
    float   lit       = !morph->to ? 1.0f - t : !morph->from ? t : 1.0f;
    uint8_t intensity = (uint8_t)(255.0f * lit + 0.5f);
    if (!intensity) return;
    const int64_t  mx   = (int64_t)x + (int64_t)morph->middle_at.x * cell + (int64_t)morph->middle_size.x * cell / 2;
    const int64_t  my   = (int64_t)y + (int64_t)morph->middle_at.y * cell + (int64_t)morph->middle_size.y * cell / 2;
    const int      half = cell / 2;
    dgx_point_2d_t last = {0};
    for (int i = 0; i < morph->number_of_dots; ++i) {
        const int64_t sx = morph->from ? (int64_t)x + (int64_t)morph->from[i].x * cell : mx;
        const int64_t sy = morph->from ? (int64_t)y + (int64_t)morph->from[i].y * cell : my;
        const int64_t ex = morph->to ? (int64_t)x + (int64_t)morph->to[i].x * cell : mx;
        const int64_t ey = morph->to ? (int64_t)y + (int64_t)morph->to[i].y * cell : my;
        if (sx < INT16_MIN || sx > INT16_MAX || sy < INT16_MIN || sy > INT16_MAX || ex < INT16_MIN || ex > INT16_MAX || ey < INT16_MIN ||
            ey > INT16_MAX)
            continue;
        int px = dgx_morph_symbol_step((int16_t)sx, (int16_t)ex, t) + half;
        int py = dgx_morph_symbol_step((int16_t)sy, (int16_t)ey, t) + half;
        if (px < INT16_MIN || px > INT16_MAX || py < INT16_MIN || py > INT16_MAX) continue;
        dgx_point_2d_t p = {.x = (int16_t)px, .y = (int16_t)py};
        if (i && p.x == last.x && p.y == last.y) continue;
        last = p;
        dot(user_data, &p, intensity);
    }
}

DGX_DEPRECATED_USE_BEGIN
void dgx_morph_symbol_draw(const dgx_font_symbol_morph_t *morph, float t, dgx_morph_dot_func_t dot, void *user_data)
{
    if (!morph || !dot || morph->number_of_dots <= 0) return;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    /* a glyph out of nothing comes out of its middle and lights up; one into nothing goes there and fades */
    float   lit = morph->is_to_empty ? 1.0f - t : morph->is_from_empty ? t : 1.0f;
    uint8_t intensity = (uint8_t)(255.0f * lit + 0.5f);
    if (!intensity) return;
    int            half = morph->scale / 2;
    dgx_point_2d_t last = { 0 };
    for (int i = 0; i < morph->number_of_dots; ++i) {
        int x = dgx_morph_symbol_step(morph->m_start[i].x, morph->m_end[i].x, t) + half;
        int y = dgx_morph_symbol_step(morph->m_start[i].y, morph->m_end[i].y, t) + half;
        if (x < INT16_MIN || x > INT16_MAX || y < INT16_MIN || y > INT16_MAX) continue;
        dgx_point_2d_t p = { .x = (int16_t)x, .y = (int16_t)y };
        if (i && p.x == last.x && p.y == last.y) continue;
        last = p;
        dot(user_data, &p, intensity);
    }
}
DGX_DEPRECATED_USE_END

int64_t dgx_morph_text_duration_us(const dgx_morph_text_t *text, int64_t duration_us, int64_t stagger_us)
{
    if (!text || !text->changed) return 0;
    return (int64_t)(text->changed - 1) * stagger_us + duration_us;
}

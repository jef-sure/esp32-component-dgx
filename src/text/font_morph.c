#include <stdlib.h>

#include "dgx_bits.h"
#include "dgx_font.h"
#include "dgx_font_priv.h"
#include "dgx_morph_glyph_priv.h"
#include "esp_log.h"

static const char TAG[] = "DGX FONT MORPH";

typedef struct {
    dgx_point_2d_t *dots;
    int             count;
} _dgx_dots_collect_ctx_t;

static bool _dgx_dots_collect(void *user_data, int x, int y)
{
    _dgx_dots_collect_ctx_t *ctx = user_data;
    ctx->dots[ctx->count++] = (dgx_point_2d_t){ .x = (int16_t)x, .y = (int16_t)y };
    return true;
}

/*
 * The set pixels of a bitmap glyph as its dots. They are kept in 16 bits, as
 * the glyph itself is: a glyph of 128 pixels and more does not fit the 8 bits
 * of dgx_font_dot_t of a dot font. NULL with no dots for no glyph or one
 * without set pixels; NULL with the dots counted when there is no memory.
 */
static dgx_point_2d_t *_dgx_dots_from_bitmap(const dgx_font_t *font, const dgx_glyph_t *g, int *number_of_dots)
{
    if (!g) {
        *number_of_dots = 0;
        return NULL;
    }
    int count = dgx_font_glyph_foreach_ink(font, g, NULL, NULL);
    *number_of_dots       = count;
    if (count == 0) return NULL;
    dgx_point_2d_t *ret   = calloc((size_t)count, sizeof(dgx_point_2d_t));
    if (!ret) {
        ESP_LOGE(TAG, "Memory allocation for temporary dots array failed");
        return NULL;
    }
    _dgx_dots_collect_ctx_t ctx = { ret, 0 };
    dgx_font_glyph_foreach_ink(font, g, _dgx_dots_collect, &ctx);
    return ret;
}

/* dot i of a glyph: of the font itself for a dot font, else taken from its bitmap */
static inline dgx_point_2d_t _dgx_dot_at(const dgx_font_dot_t *dots, const dgx_point_2d_t *from_bitmap, int i)
{
    if (from_bitmap) return from_bitmap[i];
    return (dgx_point_2d_t){ .x = dots[i].x, .y = dots[i].y };
}

dgx_morph_glyph_t *dgx_morph_glyph_create(const dgx_font_t *font, uint32_t from_cp, uint32_t to_cp)
{
    if (!font) return NULL;
    if (font->f_type == DGX_FONT_HW) {
        ESP_LOGE(TAG, "A handwritten font has no dots to morph");
        return NULL;
    }
    dgx_morph_glyph_t *ret = calloc(1, sizeof(*ret));
    if (!ret) {
        ESP_LOGE(TAG, "Memory allocation for dgx_morph_glyph_t failed");
        return NULL;
    }
    int16_t               advance;
    const dgx_glyph_t    *g_from = dgx_font_glyph(font, from_cp, &advance);
    const dgx_glyph_t    *g_to   = dgx_font_glyph(font, to_cp, &advance);
    int                   from_number_of_dots;
    int                   to_number_of_dots;
    const dgx_font_dot_t *from_dots     = NULL;
    const dgx_font_dot_t *to_dots       = NULL;
    dgx_point_2d_t       *from_dots_tmp = NULL;
    dgx_point_2d_t       *to_dots_tmp   = NULL;
    int                   max_sym_height = g_from ? g_from->height : 0;
    int                   max_sym_width  = g_from ? g_from->width : 0;
    if (g_to) {
        max_sym_height = DGX_MAX(g_to->height, max_sym_height);
        max_sym_width  = DGX_MAX(g_to->width, max_sym_width);
    }
    if (font->f_type == DGX_FONT_DOTS) {
        from_dots           = g_from ? (const dgx_font_dot_t *)dgx_glyph_bits(font, g_from) : NULL;
        from_number_of_dots = from_dots ? g_from->count : 0;
        to_dots             = g_to ? (const dgx_font_dot_t *)dgx_glyph_bits(font, g_to) : NULL;
        to_number_of_dots   = to_dots ? g_to->count : 0;
    } else {
        from_dots_tmp = _dgx_dots_from_bitmap(font, g_from, &from_number_of_dots);
        to_dots_tmp   = _dgx_dots_from_bitmap(font, g_to, &to_number_of_dots);
        if ((from_number_of_dots && !from_dots_tmp) || (to_number_of_dots && !to_dots_tmp)) {
            /* a glyph without its dots would morph as an empty one: no morph is given instead */
            free(from_dots_tmp);
            free(to_dots_tmp);
            free(ret);
            return NULL;
        }
    }
    if ((from_number_of_dots == 0 && to_number_of_dots == 0) || max_sym_height == 0 || max_sym_width == 0) {
        /* nothing to draw */
        free(from_dots_tmp);
        free(to_dots_tmp);
        return ret;
    }
    const int maxp = DGX_MAX(from_number_of_dots, to_number_of_dots);
    dgx_point_2d_t *dots = calloc((size_t)maxp * ((from_number_of_dots != 0) + (to_number_of_dots != 0)), sizeof(dgx_point_2d_t));
    if (!dots) {
        ESP_LOGE(TAG, "Memory allocation for dots array failed");
        free(from_dots_tmp);
        free(to_dots_tmp);
        free(ret);
        return NULL;
    }
    ret->number_of_dots = maxp;
    if (from_number_of_dots) ret->from = dots, dots += maxp;
    if (to_number_of_dots) ret->to = dots;
    for (int i = 0; i < maxp; i++) {
        if (ret->from) {
            const dgx_point_2d_t dot = _dgx_dot_at(from_dots, from_dots_tmp, i < from_number_of_dots ? i : from_number_of_dots - 1);
            ret->from[i]             = (dgx_point_2d_t){.x = (int16_t)(g_from->x_offset + dot.x), .y = (int16_t)(g_from->y_offset + dot.y)};
        }
        if (ret->to) {
            const dgx_point_2d_t dot = _dgx_dot_at(to_dots, to_dots_tmp, i < to_number_of_dots ? i : to_number_of_dots - 1);
            ret->to[i]               = (dgx_point_2d_t){.x = (int16_t)(g_to->x_offset + dot.x), .y = (int16_t)(g_to->y_offset + dot.y)};
        }
    }
    /* a glyph out of nothing comes out of the middle of the other, one into nothing goes there */
    const dgx_glyph_t *there = ret->from ? g_from : g_to;
    ret->middle_at   = (dgx_point_2d_t){.x = there->x_offset, .y = there->y_offset};
    ret->middle_size = (dgx_point_2d_t){.x = (int16_t)(there->width - 1), .y = (int16_t)(there->height - 1)};
    free(from_dots_tmp);
    free(to_dots_tmp);
    return ret;
}

void dgx_morph_glyph_destroy(dgx_morph_glyph_t **morph)
{
    if (!morph || !*morph) return;
    /* one allocation holds the dots of both glyphs: it starts with the first of them */
    free((*morph)->from ? (*morph)->from : (*morph)->to);
    free(*morph);
    *morph = NULL;
}

/* The form of 0.12.20 and before: placed and sized when made, in pixels; the dots of dgx_morph_glyph_create(). */
DGX_DEPRECATED_USE_BEGIN
dgx_font_symbol_morph_t *dgx_font_morph_create( //
    const dgx_font_t *font,                     //
    uint32_t          fromCP,                   //
    uint32_t          toCP,                     //
    int               from_x,                   //
    int               from_y,                   //
    int               to_x,                     //
    int               to_y,                     //
    int               scale                     //
)
{
    dgx_morph_glyph_t *g = dgx_morph_glyph_create(font, fromCP, toCP);
    if (!g) return NULL;
    dgx_font_symbol_morph_t *ret = calloc(1, sizeof(*ret));
    if (!ret) {
        ESP_LOGE(TAG, "Memory allocation for dgx_font_symbol_morph_t failed");
        dgx_morph_glyph_destroy(&g);
        return NULL;
    }
    ret->from_cp       = fromCP;
    ret->to_cp         = toCP;
    ret->scale         = scale;
    ret->is_from_empty = !g->from;
    ret->is_to_empty   = !g->to;
    const int maxp     = g->number_of_dots;
    if (maxp) {
        ret->m_start = (dgx_point_2d_t *)calloc((size_t)maxp * 2, sizeof(dgx_point_2d_t));
        if (!ret->m_start) {
            ESP_LOGE(TAG, "Memory allocation for dots array failed");
            dgx_morph_glyph_destroy(&g);
            free(ret);
            return NULL;
        }
        ret->m_end          = ret->m_start + maxp;
        ret->number_of_dots = maxp;
        /* an empty glyph comes out of the middle of the other where that stands, or goes into it */
        const dgx_point_2d_t middle_from = {.x = (int16_t)(to_x + g->middle_at.x * scale + g->middle_size.x * scale / 2),
                                            .y = (int16_t)(to_y + g->middle_at.y * scale + g->middle_size.y * scale / 2)};
        const dgx_point_2d_t middle_to   = {.x = (int16_t)(from_x + g->middle_at.x * scale + g->middle_size.x * scale / 2),
                                            .y = (int16_t)(from_y + g->middle_at.y * scale + g->middle_size.y * scale / 2)};
        for (int i = 0; i < maxp; i++) {
            ret->m_start[i] = g->from ? (dgx_point_2d_t){.x = (int16_t)(from_x + g->from[i].x * scale), .y = (int16_t)(from_y + g->from[i].y * scale)}
                                      : middle_from;
            ret->m_end[i]   = g->to ? (dgx_point_2d_t){.x = (int16_t)(to_x + g->to[i].x * scale), .y = (int16_t)(to_y + g->to[i].y * scale)}
                                    : middle_to;
        }
    }
    dgx_morph_glyph_destroy(&g);
    return ret;
}

void dgx_font_morph_destroy(dgx_font_symbol_morph_t **ms)
{
    /* the NULL dgx_font_morph_create() gives is destroyed as it is */
    if (!ms || !*ms) return;
    free((*ms)->m_start);
    (*ms)->m_start = 0;
    free(*ms);
    *ms = 0;
}
DGX_DEPRECATED_USE_END

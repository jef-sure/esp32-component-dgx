#pragma once

#include <stddef.h>
#include <stdint.h>

#include "dgx_bitmap.h"
#include "dgx_font.h"
#include "dgx_matrix_morph.h"
#include "dgx_morph.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Convert a 1-bpp bitmap into a matrix of the same size.
 * @return Owned matrix, or NULL for NULL/empty/oversized bitmap or allocation failure.
 */
dgx_bit_matrix_t *dgx_matrix_from_bw_bitmap(dgx_bw_bitmap_t *bmap);

/**
 * @brief Rasterize a glyph into a matrix of the font-wide box.
 *
 * All glyphs of a font get the same box (union of all glyph boxes) with a
 * shared baseline, so matrices of different glyphs line up. A missing
 * or blank glyph yields an empty matrix. Works for dot and bitmap fonts.
 *
 * @return Owned matrix, or NULL on failure. Release with dgx_matrix_destroy().
 */
dgx_bit_matrix_t *dgx_morph_glyph_matrix(const dgx_font_t *font, uint32_t code_point);

/**
 * @brief Letter-by-letter morph of one string into another.
 *
 * Letter i morphs glyph i of `from` into glyph i of `to`; both share the
 * font-wide box of dgx_morph_glyph_matrix(), `width` x `height` cells.
 */
typedef struct {
    size_t        length;   ///< Number of letters.
    size_t        changed;  ///< 1 + index of the last letter whose glyph changes; 0 if none.
    int           width;    ///< Letter box width in cells.
    int           height;   ///< Letter box height in cells.
    dgx_morph_t **letters;  ///< `length` morphs, left to right.
} dgx_morph_text_t;

/** @deprecated The name dgx_utf8_length() of dgx_font.h had here before. */
DGX_DEPRECATED("use dgx_utf8_length()")
static inline size_t dgx_morph_text_length(const char *str) { return dgx_utf8_length(str); }

/**
 * @brief Plan a per-letter morph between two UTF-8 strings.
 * @param from,to   Strings; NULL means empty. The shorter one is padded with spaces.
 * @param length    Letter count; 0 means the longer string's length. Longer strings are cut.
 * @param sources   Where the dots of a new cell fly in from, for every letter, see dgx_morph_plan().
 * @param user_data Given to @p sources with every call.
 * @param options   For every letter, as dgx_morph_plan() takes them; NULL for the defaults.
 * @return Owned text, or NULL on failure. Release with dgx_morph_text_destroy().
 */
dgx_morph_text_t *dgx_morph_text_plan(
    const dgx_font_t          *font,
    const char                *from,
    const char                *to,
    size_t                     length,
    dgx_morph_from_func_t      sources,
    void                      *user_data,
    const dgx_morph_options_t *options
);

DGX_DEPRECATED_USE_BEGIN
/** @deprecated dgx_morph_text_plan() with NULL options and sources that take user_data first. */
DGX_DEPRECATED("use dgx_morph_text_plan(), whose sources take user_data first")
dgx_morph_text_t *dgx_morph_text_create(
    const dgx_font_t        *font,
    const char              *from,
    const char              *to,
    size_t                   length,
    dgx_morph_sources_func_t sources,
    void                    *user_data
);
DGX_DEPRECATED_USE_END

void dgx_morph_text_destroy(dgx_morph_text_t **text);

/**
 * @brief The morph of one glyph into another by the order of their dots, in dots of the font: placed and sized when it
 * is drawn, as the other morphs are.
 */
typedef struct dgx_morph_glyph_t dgx_morph_glyph_t;

/**
 * @brief Make the morph of one glyph into another by the order of their dots.
 *
 * Dot i of one glyph flies to dot i of the other, so a font whose dots are listed in an order chosen for that, as
 * CasusDotView, morphs stroke into stroke. The dots one glyph has more than the other come out of its last dot, or go
 * into it; a glyph out of nothing comes out of the middle of the other, and one into nothing goes there. A bitmap font
 * morphs too, its set pixels as its dots, row by row.
 *
 * @param font            A dot or bitmap font; a handwritten one has no dots and gives NULL.
 * @param from_cp,to_cp   The two code points; one the font does not have, or a space, is a glyph of no dots.
 * @return The morph, freed by dgx_morph_glyph_destroy(); NULL for no memory or a handwritten font. Two glyphs of no
 *         dots give a morph that draws nothing.
 */
dgx_morph_glyph_t *dgx_morph_glyph_create(const dgx_font_t *font, uint32_t from_cp, uint32_t to_cp);

/**
 * @brief Emit the dots of a glyph morph at progress t, the glyphs standing at x, y, a dot of the font cell pixels.
 *
 * Dots go to the same renderers as those of dgx_morph_draw(): a point is the middle of a dot, in pixels, cell / 2 past
 * its top left corner. x, y is the origin of the glyph as dgx_font_draw() takes it, the base line; dot (dx, dy) of the
 * font has its corner at x + dx * cell, y + dy * cell. Each dot moves on a straight line, so t is eased by the caller
 * if at all. Both glyphs present, the dots are at full brightness; a glyph out of nothing lights up with t, one into
 * nothing goes out, and nothing is emitted at brightness 0. A dot on the same pixel as the one before it is not
 * emitted again: the dots that one glyph has more than the other meet in its last dot, and an adding renderer, as the
 * glow, would make it brighter and wider than the rest. Dots outside the int16_t range are skipped.
 *
 * @param cell The size of a dot in pixels, 1 and up; below 1 nothing is drawn.
 */
void dgx_morph_glyph_draw(const dgx_morph_glyph_t *morph, float t, int x, int y, int cell, dgx_morph_dot_func_t dot, void *user_data);

/** NULL and a pointer to NULL are valid; the pointer is cleared. */
void dgx_morph_glyph_destroy(dgx_morph_glyph_t **morph);

DGX_DEPRECATED_USE_BEGIN
/**
 * @brief Emit the dots of a morph of dgx_font_morph_create(), placed and sized when it was made, at progress t.
 * @deprecated dgx_morph_glyph_draw() with a morph of dgx_morph_glyph_create(): the same dots.
 */
DGX_DEPRECATED("use dgx_morph_glyph_draw() with dgx_morph_glyph_create()")
void dgx_morph_symbol_draw(const dgx_font_symbol_morph_t *morph, float t, dgx_morph_dot_func_t dot, void *user_data);
DGX_DEPRECATED_USE_END

/**
 * @brief Time until the last changed letter finishes when letter i starts at
 * i * stagger_us and each letter takes duration_us; 0 if nothing changes.
 */
int64_t dgx_morph_text_duration_us(const dgx_morph_text_t *text, int64_t duration_us, int64_t stagger_us);

#ifdef __cplusplus
}
#endif

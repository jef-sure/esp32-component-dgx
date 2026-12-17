#pragma once

#include <stddef.h>
#include <stdint.h>

#include "dgx_bitmap.h"
#include "dgx_deprecated.h"
#include "dgx_screen.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

typedef struct dgx_font_dot_ {
    int8_t x;
    int8_t y;
} dgx_font_dot_t;

/*
 * @brief Quasi-constructor for dgx_font_dot_t
 *
 * @param x
 * @param y
 * @return dgx_font_dot_t
 */
static inline dgx_font_dot_t dgx_font_dot_new(int8_t x, int8_t y) {
    dgx_font_dot_t ret = {
        .x = x,  //
        .y = y   //
    };
    return ret;
}

DGX_DEPRECATED_USE_BEGIN
struct dgx_font_sym8_params_;

/* The dot function and its parameters of the calls before dgx_font_context_t; deprecated with them. */
typedef void (*dgx_font_dot_func_t)(dgx_screen_t *_scr_dst, int x_dst, int y_dst, struct dgx_font_sym8_params_ *params)
    DGX_DEPRECATED("use dgx_font_context_t.dot_func");

typedef struct dgx_font_sym8_params_ {
    dgx_screen_t *vpoint;
    uint16_t *lut;
    dgx_font_dot_func_t dot_func;
} dgx_font_sym8_params_t DGX_DEPRECATED("use dgx_font_context_t.dot_func");
DGX_DEPRECATED_USE_END

typedef enum {                   //
    DGX_FONT_BITMAP_LINES = 1,   //
    DGX_FONT_BITMAP_STREAM = 2,  //
    DGX_FONT_DOTS = 3,           //
    DGX_FONT_HW = 4,             ///< Handwritten: pen paths of Bezier curves, see dgx_hw_font.h
    /**
     * Bitmaps of 2 or 4 bits a pixel, font2c -b 2 or -b 4: a pixel is how much of it the glyph covers, 0 to 3 or 0
     * to 15, for soft edges. Rows as in DGX_FONT_BITMAP_LINES, each from a new byte, the leftmost pixel in the high
     * bits: (width * 2 + 7) / 8 or (width * 4 + 7) / 8 bytes a row.
     */
    DGX_FONT_BITMAP_DEPTH2 = 5,
    DGX_FONT_BITMAP_DEPTH4 = 6
} dgx_font_model_t;

struct dgx_hw_font_;

/**
 * A glyph of a font. Its data lies at font->data + offset, as
 * dgx_font_glyph_data() gives it: the rows of its picture in a bitmap font,
 * `count` dgx_font_dot_t of a dot font, `count` dgx_hw_element_t, the pen
 * path of the symbol, of a handwritten one. The table has no pointer, so a
 * font of bytes (dgx_font_file.h) is read where it lies; 16 bytes a glyph on
 * every target. A font made by font2c gives its glyphs in this order, by
 * place.
 */
typedef struct dgx_glyph_t {
    uint32_t offset;    ///< Of its data from font->data, in bytes
    int16_t  width;     ///< Bitmap dimensions in pixels; DGX_FONT_HW: of the drawing in cells of its grid, as all below
    int16_t  height;    ///< Bitmap dimensions in pixels
    int16_t  x_advance; ///< Distance to advance cursor (x axis); xAdvance before 0.12
    int16_t  x_offset;  ///< xOffset before 0.12
    int16_t  y_offset;  ///< yOffset before 0.12
    uint16_t count;     ///< DGX_FONT_DOTS: its dots; DGX_FONT_HW: the elements of its pen path; 0 for a bitmap
} dgx_glyph_t;

/** A run of glyphs of consecutive code points, from `first`: the glyph of `first` is font->glyphs[glyph]. */
typedef struct dgx_glyph_array_t {
    uint32_t first, number;
    uint32_t glyph;
} dgx_glyph_array_t;

/** The names the two types had before 0.12. */
typedef dgx_glyph_t       glyph_t DGX_DEPRECATED("use dgx_glyph_t");
typedef dgx_glyph_array_t glyph_array_t DGX_DEPRECATED("use dgx_glyph_array_t");

typedef struct {
    union {
        uint32_t from_cp;
        uint32_t fromCP DGX_DEPRECATED("use from_cp");
    };
    union {
        uint32_t to_cp;
        uint32_t toCP DGX_DEPRECATED("use to_cp");
    };
    int number_of_dots;
    dgx_point_2d_t *m_start;
    dgx_point_2d_t *m_end;
    bool is_from_empty;
    bool is_to_empty;
    int scale;  ///< A dot is scale x scale pixels; m_start and m_end are their top left corners.
} dgx_font_symbol_morph_t DGX_DEPRECATED("use dgx_morph_glyph_t of dgx_morph_sources.h, placed and sized when drawn");

struct dgx_font_;
/* The glyph function of the calls before dgx_font_context_t; deprecated with them. */
typedef int (*dgx_font_draw_sym_func_t)(  //
    dgx_screen_t *scr,                    //
    int16_t x,                            //
    int16_t y,                            //
    uint32_t code_point,                  //
    uint32_t color,                       //
    dgx_output_orientation_t orientation, //
    int scale,                            //
    struct dgx_font_ *font,               //
    void *param                           //
) DGX_DEPRECATED("use dgx_font_context_t");

/*
 * The measures of a font have the names of before 0.12 beside their own, for
 * the fonts an older font2c made, which give them by name: a program that
 * reads one by its old name is warned.
 */
typedef struct dgx_font_ {
    const dgx_glyph_array_t *glyph_ranges;
    union {
        int16_t y_advance; ///< From one base line to the next
        int16_t yAdvance DGX_DEPRECATED("use y_advance");
    };
    union {
        int16_t y_offset_lowest; ///< The highest top of a glyph, from the base line
        int16_t yOffsetLowest DGX_DEPRECATED("use y_offset_lowest");
    };
    union {
        int16_t x_widest;
        int16_t xWidest DGX_DEPRECATED("use x_widest");
    };
    union {
        int16_t x_width_average;
        int16_t xWidthAverage DGX_DEPRECATED("use x_width_average");
    };
    dgx_font_model_t f_type;
    union {
        int16_t y_bottom_max; ///< The lowest bottom of a glyph, from the base line
        int16_t yBottomMax DGX_DEPRECATED("use y_bottom_max");
    };
    union {
        int16_t x_offset_lowest;
        int16_t xOffsetLowest DGX_DEPRECATED("use x_offset_lowest");
    };
    union {
        int16_t x_right_max;
        int16_t xRightMax DGX_DEPRECATED("use x_right_max");
    };
    int16_t number_of_ranges;       ///< Ranges in glyph_ranges, ascending, for a search by halving; 0: not told, they are tried in order
    const struct dgx_hw_font_ *hw;  ///< DGX_FONT_HW: what the font has besides its glyphs
    const dgx_glyph_t *glyphs;      ///< The glyphs; glyph_ranges give the place of each in this table
    const uint8_t     *data;        ///< Where the offsets of the glyphs count from
} dgx_font_t;

/**
 * @brief The data of a glyph: the rows of its picture, its dots or its pen
 * path, as the model of the font has them (see dgx_glyph_t).
 */
static inline const void *dgx_font_glyph_data(const dgx_font_t *font, const dgx_glyph_t *glyph) { return font->data + glyph->offset; }

/*
 * A font is a constant since DGX 0.12: `extern const dgx_font_t Name;` in
 * its header, and a program gives &Name where a font is asked for. The call
 * a font was taken by before, Name(), is kept until DGX 1.0: the header of a
 * font defines it as DGX_FONT_CALLED(Name), which the compiler warns at and
 * which gives the font without const, as the function did. DGX writes into
 * no font.
 */
DGX_DEPRECATED("a font is a constant since DGX 0.12: write &Name where Name() was")
static inline void dgx_font_called(void) {}
#define DGX_FONT_CALLED(name) ((dgx_font_t *)(dgx_font_called(), &(name)))

/**
 * @brief Decode the next UTF-8 code point from a string.
 *
 * The way to walk a string character by character:
 * `for (size_t i = 0; str[i];) { uint32_t cp = dgx_utf8_next(str, &i); ... }`.
 * A byte that begins no valid sequence gives U+FFFD and is skipped; the
 * terminator gives 0 and is not passed.
 *
 * @param str The UTF-8 string.
 * @param idx In/out byte index; advanced past the decoded code point.
 * @return The decoded Unicode code point.
 */
uint32_t dgx_utf8_next(const char *str, size_t *idx);

/** @return The number of code points in a UTF-8 string, as dgx_utf8_next() walks it; 0 for NULL. */
size_t dgx_utf8_length(const char *str);

/** @deprecated The name dgx_utf8_next() had before. */
DGX_DEPRECATED("use dgx_utf8_next()")
static inline uint32_t decodeUTF8next(const char *str, size_t *idx) { return dgx_utf8_next(str, idx); }

/**
 * @brief Look up the glyph for a code point in a font.
 * @param font       Font to search.
 * @param code_point Unicode code point.
 * @param advance    Out: cursor advance for this glyph (may be NULL).
 * @return Pointer to the glyph, or NULL if not present in the font.
 */
const dgx_glyph_t *dgx_font_glyph(const dgx_font_t *font, uint32_t code_point, int16_t *advance);

/** @deprecated The call dgx_font_glyph() was before 0.12, with the font second. */
DGX_DEPRECATED("use dgx_font_glyph(font, code_point, &advance)")
static inline const dgx_glyph_t *dgx_font_find_glyph(uint32_t code_point, const dgx_font_t *font, int16_t *advance)
{
    return dgx_font_glyph(font, code_point, advance);
}

/**
 * @brief Render a single code point onto a screen.
 *
 * Fonts of bitmaps and dots only. A DGX_FONT_HW font is drawn by its own
 * functions; here nothing is drawn for it.
 * @param scr         Target screen.
 * @param x,y         Baseline origin of the glyph.
 * @param codePoint   Unicode code point to draw.
 * @param color       Foreground color.
 * @param orientation Text orientation (see dgx_output_orientation_t): the
 *                    upright glyph turned around the top left corner of
 *                    pixel x, y.
 * @param scale       Integer scale factor (1 = native size).
 * @param font        Font accessor.
 * @param draw_func   Optional custom per-glyph draw callback (NULL for default).
 * @param param       Optional callback parameter.
 * @return Cursor advance in pixels.
 * @deprecated Use dgx_font_draw_char() with a dgx_font_context_t.
 */
DGX_DEPRECATED_USE_BEGIN
DGX_DEPRECATED("use dgx_font_draw_char() with a dgx_font_context_t")
int dgx_font_char_to_screen(             //
    dgx_screen_t *scr,                   //
    int16_t x,                           //
    int16_t y,                           //
    uint32_t codePoint,                  //
    uint32_t color,                      //
    dgx_output_orientation_t orientation,//
    int scale,                           //
    const struct dgx_font_ *font,              //
    dgx_font_draw_sym_func_t draw_func,  //
    void *param                          //
);

/**
 * @brief Compute the vertical bounds of a string in a font.
 * @param str    UTF-8 string.
 * @param font   Font accessor.
 * @param ycorner Out: top Y offset relative to baseline.
 * @param height  Out: total height in pixels.
 * @return Total width in pixels, counted in 16 bits: up to 32767.
 * @deprecated Use dgx_font_bounds() with a dgx_font_context_t.
 */
DGX_DEPRECATED("use dgx_font_bounds() with a dgx_font_context_t")
int dgx_font_string_bounds(const char *str, const dgx_font_t *font, int16_t *ycorner, int16_t *height);

/**
 * @brief Render a UTF-8 string onto a screen.
 * @param scr         Target screen.
 * @param x,y         Baseline origin of the first glyph.
 * @param str         UTF-8 string to draw.
 * @param color       Foreground color.
 * @param orientation Text orientation (see dgx_output_orientation_t): the
 *                    upright text turned around the top left corner of
 *                    pixel x, y.
 * @param scale       Integer scale factor (1 = native size).
 * @param font        Font accessor.
 * @param draw_func   Optional custom per-glyph draw callback (NULL for default).
 * @param param       Optional callback parameter.
 * @deprecated Use dgx_font_draw() with a dgx_font_context_t.
 */
DGX_DEPRECATED("use dgx_font_draw() with a dgx_font_context_t")
void dgx_font_string_utf8_screen(        //
    dgx_screen_t *scr,                   //
    int16_t x,                           //
    int16_t y,                           //
    const char *str,                     //
    uint32_t color,                      //
    dgx_output_orientation_t orientation,//
    int scale,                           //
    const struct dgx_font_ *font,              //
    dgx_font_draw_sym_func_t draw_func,  //
    void *param                          //
);
DGX_DEPRECATED_USE_END

/*
 * Flags of a dgx_font_context_t.
 */
/**
 * Mix the soft edges of the letters with ctx->bg instead of with what lies on
 * the screen: the screen is not read, so the edges are soft on a display
 * behind a bus too. The pixels the letters do not touch stay as they are:
 * for text on a paper of a known color where what lies near the letters must
 * stay, a line or a frame crossing the cell, another line of text set close.
 * See "The paper of a text" in docs/api-en.md.
 */
#define DGX_FONT_BG   0x1u
/**
 * Fill the cell of the text with ctx->bg and draw the letters over it, their
 * edges mixed with it; implies DGX_FONT_BG. For text drawn again over itself,
 * a clock, a counter: the old text goes in the same call, and everything else
 * in the cell with it. The cell is as high as the font,
 * y_offset_lowest to y_bottom_max, whatever the letters, and runs from x to the
 * end of the text, wider where a letter sticks out: a number drawn again over
 * itself leaves nothing of the one before when it is as long. On a display
 * of 16 bits a pixel behind a bus, which cannot be read, the cell is made by
 * bands of its rows and sent through the colors of the levels of the font,
 * every pixel once, so the text does not blink; the pixels are those the
 * paper and the letters drawn over it give. Elsewhere the cell is filled
 * first and the letters drawn after: on a display of 18 or 24 bits behind a
 * bus the cell shows only the paper for the time the letters take, and text
 * that must not blink there is drawn into a virtual screen and sent whole.
 */
#define DGX_FONT_FILL 0x2u
/**
 * Draw a font of 2 or 4 bits a pixel as one of one bit: a pixel covered by
 * 110/255 or more takes the color, the rest is left. This is how a font of
 * one bit is cut from the same render, and how a screen that cannot mix
 * draws such a font anyway.
 */
#define DGX_FONT_MONO 0x4u
/**
 * Draw a font of 2 or 4 bits a pixel with hard edges: every pixel a letter
 * touches takes the color whole. To erase soft text: drawn again in the color
 * of the paper, soft text leaves a halo, which this does not. Wins over
 * DGX_FONT_MONO.
 */
#define DGX_FONT_HARD 0x8u

/**
 * Where a text is set in its field, dgx_font_context_t::field: at its start,
 * in its middle or at its end, by the advances of the letters.
 */
typedef enum {
    DGX_FONT_ALIGN_LEFT = 0, ///< at the start of the field
    DGX_FONT_ALIGN_CENTER,   ///< in the middle of it
    DGX_FONT_ALIGN_RIGHT,    ///< at its end: digits of a number that changes stay in their places
} dgx_font_align_t;

/**
 * @brief How text is drawn: the screen, the font, the colors and the rest that
 * stays the same from one text to the next.
 *
 * A program keeps a few of these and passes one to dgx_font_draw() with the
 * place and the text. Fill it by the names of its members: zero is the
 * default of each, so `{.scr = display, .font = f, .color = c}` is a text in
 * one color, upright, at the size of the font. Members may be added at the
 * end. The calls do not change it: one context may serve the whole program,
 * and a text in another color is a copy with that member changed.
 *
 * The edges of a font of 2 or 4 bits a pixel (DGX_FONT_BITMAP_DEPTH2,
 * DGX_FONT_BITMAP_DEPTH4) are soft: an edge pixel is the color mixed with
 * what is under it by how much of the pixel the letter covers. Without
 * DGX_FONT_BG the color under it is read from the screen, which a screen in
 * memory can do: a virtual screen of 12, 16, 18 or 24 bits, a DSI display, an
 * 8-bit virtual screen, where a pixel is an amount of ink and the amounts are
 * mixed, and a 4-bit one, where a pixel is a gray level in the high nibble, as
 * on the SSD1322. A screen of 4 or 8 bits whose pixels are indices into a
 * table of colors gets wrong colors at the edges: draw on it with
 * DGX_FONT_MONO. A display behind a bus cannot be read, nor does a screen of
 * one bit or of 32 bits have colors DGX mixes: there such a font is drawn as
 * with DGX_FONT_MONO, unless DGX_FONT_BG gives the color under it to a
 * display. A font of one bit draws the same with or without any flag but
 * DGX_FONT_FILL.
 *
 * Drawn again over itself without the paper put back, soft text grows darker
 * at its edges, and drawn in the color of the paper it leaves a halo: erase it
 * with DGX_FONT_HARD, or draw the new text with DGX_FONT_FILL.
 */
typedef struct dgx_font_context_t {
    dgx_screen_t            *scr;         ///< Where the text goes.
    const dgx_font_t              *font;        ///< The font; a handwritten one is drawn by dgx_hw_font.h, here only measured.
    uint32_t                 color;       ///< The color of the letters, in the format of the screen.
    uint32_t                 bg;          ///< The paper, with DGX_FONT_BG or DGX_FONT_FILL.
    uint32_t                 flags;       ///< DGX_FONT_BG, DGX_FONT_FILL, DGX_FONT_MONO, DGX_FONT_HARD.
    dgx_output_orientation_t orientation; ///< 0 is DgxOutputNormal: the upright text turned around the top left corner of pixel x, y.
    int                      scale;       ///< Every pixel of the font as scale x scale pixels; 0 is the same as 1.
    /**
     * A dot font (DGX_FONT_DOTS): draws one dot whose top left corner is at x,
     * y, scale x scale pixels; NULL draws it as a square of ctx->color.
     */
    void (*dot_func)(const struct dgx_font_context_t *ctx, int x, int y);
    void *user_data; ///< The program's own, for dot_func; DGX does not touch it.
    /**
     * The width of a field, in pixels of the screen along the line; 0 for
     * none. The text is set in the field by `align`, and the whole field, as
     * high as the cell of DGX_FONT_FILL, takes ctx->bg where the letters are
     * not: what was drawn there before goes in the same call, however long
     * it was, so a program draws a line of a table, a clock or a counter by
     * one call and keeps nothing of what it drew. Implies DGX_FONT_FILL, and
     * as with it, on a display of 16 bits a pixel behind a bus every pixel of
     * the field is written once, so the text does not blink. Nothing goes out
     * of the field: a text longer than it is cut at its ends. The whole width
     * goes over the bus every time, also when one digit has changed.
     */
    int              field;
    dgx_font_align_t align; ///< Where the text is set in its field: DGX_FONT_ALIGN_LEFT, _CENTER or _RIGHT.
} dgx_font_context_t;

/**
 * @brief Draw a UTF-8 text.
 * @param ctx How: see dgx_font_context_t.
 * @param x,y The start of the base line of the first letter; with a field,
 *            the start of the base line of the field.
 * @param str The text.
 * @return How far the text goes along its line, in pixels of the screen, the
 *         scale counted: the next text of the line starts that far on, along
 *         x for a text that is not turned, along y for one that is. With a
 *         field, the width of the field.
 */
int dgx_font_draw(const dgx_font_context_t *ctx, int x, int y, const char *str);

/**
 * @brief Draw one character, as dgx_font_draw() draws each of a text.
 *
 * With DGX_FONT_FILL its own cell is filled: the cell of a text is one, which
 * a text of these calls is not. With a field, the character is a text of one
 * character in it.
 * @return How far the next character starts along the line, scale counted;
 *         with a field, the width of the field.
 */
int dgx_font_draw_char(const dgx_font_context_t *ctx, int x, int y, uint32_t code_point);

/**
 * @brief Measure a text as dgx_font_draw() would draw it, the scale counted.
 *
 * The text itself: dgx_font_context_t::field is not taken, so a text measured
 * for a field tells whether it fits in it, and how much room it leaves.
 * @param ctx  Its font and scale are taken.
 * @param str  UTF-8 text.
 * @param top    Out, may be NULL: the top of the highest letter, from the base line (negative above it).
 * @param height Out, may be NULL: from that top to the bottom of the lowest letter.
 * @return How far the text goes along its line, as dgx_font_draw() returns
 *         without a field.
 */
int dgx_font_bounds(const dgx_font_context_t *ctx, const char *str, int *top, int *height);

/**
 * @brief A round soft dot as large as the screen, as dgx_morph_make_dot8() of dgx_morph_render.h paints it.
 * @deprecated Use dgx_morph_make_dot8(), which refuses a screen that is not square or not of 8 bits.
 */
DGX_DEPRECATED("use dgx_morph_make_dot8() of dgx_morph_render.h")
void dgx_font_make_point8(dgx_screen_t *vpoint);

/*
 * The morph of one glyph into another by the order of their dots, placed and sized when it is made: deprecated, it
 * goes in 1.0. dgx_morph_glyph_create() of dgx_morph_sources.h makes the same morph, placed and sized when
 * dgx_morph_glyph_draw() draws it.
 */
DGX_DEPRECATED_USE_BEGIN
/**
 * @brief Build a morph descriptor that interpolates between two dot-model glyphs, in pixels.
 * @deprecated dgx_morph_glyph_create(), with the place and the size given to dgx_morph_glyph_draw().
 *
 * @param from_x,from_y Position of the source glyph.
 * @param to_x,to_y     Position of the target glyph.
 * @param scale  Integer scale factor.
 * @return Newly allocated morph descriptor, or NULL on failure.
 */
DGX_DEPRECATED("use dgx_morph_glyph_create() of dgx_morph_sources.h, placed and sized by dgx_morph_glyph_draw()")
dgx_font_symbol_morph_t *dgx_font_morph_create(  //
    const dgx_font_t *font,                      //
    uint32_t          fromCP,                    //
    uint32_t          toCP,                      //
    int               from_x,                    //
    int               from_y,                    //
    int               to_x,                      //
    int               to_y,                      //
    int               scale                      //
);

/**
 * @brief Destroy a morph descriptor created by dgx_font_morph_create().
 * @deprecated dgx_morph_glyph_destroy().
 */
DGX_DEPRECATED("use dgx_morph_glyph_destroy() with dgx_morph_glyph_create()")
void dgx_font_morph_destroy(dgx_font_symbol_morph_t **ms);

/** @deprecated The names dgx_font_morph_create() and dgx_font_morph_destroy() had before. */
DGX_DEPRECATED("use dgx_morph_glyph_create() of dgx_morph_sources.h")
static inline dgx_font_symbol_morph_t *dgx_font_make_morph_struct(const dgx_font_t *font, uint32_t from_cp, uint32_t to_cp, int from_x, int from_y,
                                                                  int to_x, int to_y, int scale)
{
    return dgx_font_morph_create(font, from_cp, to_cp, from_x, from_y, to_x, to_y, scale);
}
DGX_DEPRECATED("use dgx_morph_glyph_destroy()")
static inline void dgx_font_make_morph_struct_destroy(dgx_font_symbol_morph_t **ms) { dgx_font_morph_destroy(ms); }
DGX_DEPRECATED_USE_END

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif


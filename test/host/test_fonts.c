#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "check.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_morph_render.h"
#include "dgx_vscreen.h"
#include "fonts/CasusDotView.h"
#include "fonts/DejaVuSansBook32.h"
#include "fonts/DroidSansRegular9.h"
#include "fonts/IBMCGALight8x16Light8x1616.h"
#include "fonts/IBMPlexMonoMedium28.h"
#include "fonts/LiberationSansRegular12.h"
#include "fonts/NotoMonoRegular28.h"
#include "fonts/TerminusTTFMedium12.h"
#include "fonts/WeatherDotView25.h"
#include "fonts/WeatherIconsRegular13.h"
#include "fonts/WeatherIconsRegular27.h"
#include "fonts/font0ss.h"

/* the calls of before, deprecated until DGX 1.0, are checked here beside those of now; they warn everywhere else */
DGX_DEPRECATED_USE_BEGIN

/* Generated metrics must match a scan over the glyphs. */
static void check_metrics(const char *name, const dgx_font_t *font)
{
    int left = 0, top = 0, right = 0, bottom = 0;
    bool any = false;
    for (const dgx_glyph_array_t *r = font->glyph_ranges; r && r->number; ++r) {
        for (uint32_t i = 0; i < r->number; ++i) {
            const dgx_glyph_t *g = &font->glyphs[r->glyph + i];
            if (g->width <= 0 || g->height <= 0) continue;
            int l = g->x_offset, t = g->y_offset, rr = l + g->width, b = t + g->height;
            if (!any || l < left) left = l;
            if (!any || t < top) top = t;
            if (!any || rr > right) right = rr;
            if (!any || b > bottom) bottom = b;
            any = true;
        }
    }
    CHECK(any);
    if (font->x_offset_lowest != left || font->y_offset_lowest != top ||
        font->x_right_max != right || font->y_bottom_max != bottom) {
        fprintf(stderr, "%s: font box %d,%d..%d,%d, glyph scan %d,%d..%d,%d\n", name,
                font->x_offset_lowest, font->y_offset_lowest, font->x_right_max, font->y_bottom_max,
                left, top, right, bottom);
        ++check_failures;
    }
}

static void check_covers(const dgx_font_t *font, const char *text)
{
    size_t len = strlen(text), idx = 0;
    while (idx < len) {
        uint32_t cp = dgx_utf8_next(text, &idx);
        int16_t advance;
        if (!dgx_font_glyph(font, cp, &advance)) {
            fprintf(stderr, "missing U+%04X in \"%s\"\n", (unsigned)cp, text);
            ++check_failures;
        }
    }
}

/*
 * Drawing a string moves the pen as far as dgx_font_string_bounds() measures
 * it times the scale (0 counts as 1), a character the font lacks included.
 */
static void check_advance(const char *name, const dgx_font_t *font, const char *text)
{
    dgx_screen_t *scr = dgx_vscreen_init(64, 64, 16, DgxScreenRGB);
    CHECK(scr != NULL);
    int width = dgx_font_string_bounds(text, font, NULL, NULL);
    for (int scale = 0; scale <= 4; ++scale) {
        int pen = 0;
        size_t idx = 0;
        while (text[idx]) {
            uint32_t cp = dgx_utf8_next(text, &idx);
            pen += dgx_font_char_to_screen(scr, 0, 32, cp, 0xffff, DgxOutputNormal, scale, font, NULL, NULL);
        }
        int want = width * (scale ? scale : 1);
        if (pen != want) {
            fprintf(stderr, "%s, \"%s\" at scale %d: drawn %d, measured %d\n", name, text, scale, pen, want);
            ++check_failures;
        }
    }
    dgx_screen_destroy(&scr);
}

/* the pixels set in a screen, cut to their box */
typedef struct
{
    int left, top, width, height;
} lit_box_t;

static lit_box_t lit_box(dgx_screen_t *scr)
{
    int x0 = scr->width, y0 = scr->height, x1 = -1, y1 = -1;
    for (int y = 0; y < scr->height; ++y) {
        for (int x = 0; x < scr->width; ++x) {
            if (!dgx_get_pixel(scr, x, y)) continue;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    return (lit_box_t){x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

#define SIDE 128 /* of the screens the text is turned on */

/*
 * Text turned by the font code is the same text drawn upright and turned by
 * a transfer, wherever it lies: with DgxOutputRotate90CW the left column of
 * a letter is its top row, and the text goes down. Two equal letters show
 * the way it goes on, which a letter alone does not; two letters of other
 * boxes show that each is turned around the pen, not inside its own box.
 */
static void check_turns(const char *name, const dgx_font_t *font, const char *text, int scale)
{
    dgx_screen_t *upright = dgx_vscreen_init(SIDE, SIDE, 16, DgxScreenRGB);
    dgx_screen_t *drawn   = dgx_vscreen_init(SIDE, SIDE, 16, DgxScreenRGB);
    dgx_screen_t *moved   = dgx_vscreen_init(SIDE, SIDE, 16, DgxScreenRGB);
    dgx_fill_rectangle(upright, 0, 0, SIDE, SIDE, 0);
    dgx_font_string_utf8_screen(upright, SIDE / 2, SIDE / 2, text, 0xffff, DgxOutputNormal, scale, font, NULL, NULL);
    for (int o = DgxOutputNormal; o <= DgxOutputTransverse; ++o) {
        dgx_fill_rectangle(drawn, 0, 0, SIDE, SIDE, 0), dgx_fill_rectangle(moved, 0, 0, SIDE, SIDE, 0);
        dgx_font_string_utf8_screen(drawn, SIDE / 2, SIDE / 2, text, 0xffff, (dgx_output_orientation_t)o, scale, font, NULL, NULL);
        dgx_vscreen_to_screen(moved, 0, 0, upright, DGX_VSCREEN_ORIENTED(o));
        const lit_box_t a = lit_box(drawn), b = lit_box(moved);
        int             wrong = a.width != b.width || a.height != b.height || a.width <= 0;
        for (int y = 0; !wrong && y < a.height; ++y) {
            for (int x = 0; x < a.width; ++x)
                wrong += dgx_get_pixel(drawn, a.left + x, a.top + y) != dgx_get_pixel(moved, b.left + x, b.top + y);
        }
        if (wrong) {
            fprintf(stderr, "%s, \"%s\" at scale %d turned %d: not the upright text turned so\n", name, text, scale, o);
            ++check_failures;
        }
    }
    dgx_screen_destroy(&moved);
    dgx_screen_destroy(&drawn);
    dgx_screen_destroy(&upright);
}

/* what is not UTF-8 comes out as U+FFFD; every byte is consumed but the terminator, so a loop over a string ends */
static void test_utf8(void)
{
    static const struct {
        const char *text;
        uint32_t    first;
        size_t      after;
    } cases[] = {
        {"\xC3\xA4", 0xE4, 2},           {"\xE2\x88\x92", 0x2212, 3},    {"\xF0\x9F\x98\x80", 0x1F600, 4},
        {"\xB0", 0xFFFD, 1},             {"\xC0\xAF", 0xFFFD, 1},         {"\xE0\x80\xAF", 0xFFFD, 3},
        {"\xED\xA0\x80", 0xFFFD, 3},     {"\xF4\x90\x80\x80", 0xFFFD, 4}, {"\xE2\x88", 0xFFFD, 2},
        {"\xF8\x88\x80", 0xFFFD, 1},     {"\xE2\x88" "A", 0xFFFD, 2},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        size_t         idx = 0;
        const uint32_t cp  = dgx_utf8_next(cases[i].text, &idx);
        if (cp != cases[i].first || idx != cases[i].after) fprintf(stderr, "case %u: U+%04X after %u\n", (unsigned)i, (unsigned)cp, (unsigned)idx);
        CHECK(cp == cases[i].first && idx == cases[i].after);
    }
    size_t idx = 2;
    CHECK(dgx_utf8_next("\xE2\x88", &idx) == 0 && idx == 2); /* the terminator is not consumed */
    idx = 2;
    CHECK(dgx_utf8_next("\xE2\x88" "A", &idx) == 'A' && idx == 3);
}

/* a soft dot of any size is at full brightness in its middle */
static void test_soft_dots(void)
{
    for (int size = 1; size <= 12; ++size) {
        dgx_screen_t *dot = dgx_vscreen_init(size, size, 8, DgxScreenRGB);
        CHECK(dgx_morph_make_dot8(dot) == ESP_OK);
        uint32_t most = 0;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (dgx_get_pixel(dot, x, y) > most) most = dgx_get_pixel(dot, x, y);
        if (most != 255) fprintf(stderr, "a dot of %d: %u at most\n", size, (unsigned)most);
        CHECK(most == 255);
        dgx_screen_destroy(&dot);
    }
    /* refused, and left as it was: NULL, a screen not square, one not of 8 bits */
    CHECK(dgx_morph_make_dot8(NULL) == ESP_ERR_INVALID_ARG);
    dgx_screen_t *wide = dgx_vscreen_init(6, 5, 8, DgxScreenRGB);
    dgx_screen_t *deep = dgx_vscreen_init(5, 5, 16, DgxScreenRGB);
    CHECK(wide && deep);
    CHECK(dgx_morph_make_dot8(wide) == ESP_ERR_INVALID_ARG && dgx_morph_make_dot8(deep) == ESP_ERR_INVALID_ARG);
    bool untouched = true;
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 5; ++x) untouched = untouched && dgx_get_pixel(wide, x, y) == 0 && dgx_get_pixel(deep, x, y) == 0;
    CHECK(untouched);
    dgx_screen_destroy(&wide);
    dgx_screen_destroy(&deep);
}

int main(void)
{
    test_utf8();
    test_soft_dots();
#define FONT(f) check_metrics(#f, f())
    FONT(CasusDotView);
    FONT(DejaVuSansBook32);
    FONT(DroidSansRegular9);
    FONT(IBMCGALight8x16Light8x1616);
    FONT(IBMPlexMonoMedium28);
    FONT(LiberationSansRegular12);
    FONT(NotoMonoRegular28);
    FONT(TerminusTTFMedium12);
    FONT(WeatherDotView25);
    FONT(WeatherIconsRegular13);
    FONT(WeatherIconsRegular27);
#undef FONT

    /* words of examples/morph_demo */
    check_covers(&TerminusTTFMedium12, " приветучастникамсоревнований");

    /* U+2014 and U+10FFFF are in none of these fonts */
    CHECK(dgx_font_glyph(&TerminusTTFMedium12, 0x2014, NULL) == NULL);
    check_advance("TerminusTTFMedium12", &TerminusTTFMedium12, "\u2014 \u041f\u0440\u0438\u0432\u0435\u0442 \U0010FFFF!");
    check_advance("CasusDotView", &CasusDotView, "1\U0010FFFF2");
    check_advance("font0ss", &font0ss, "a\U0010FFFFb");

    /* fonts of rows of bits and of a stream of them, a letter with a descender */
    check_turns("LiberationSansRegular12", &LiberationSansRegular12, "FF", 1);
    check_turns("LiberationSansRegular12", &LiberationSansRegular12, "gg", 1);
    check_turns("NotoMonoRegular28", &NotoMonoRegular28, "FF", 1);
    check_turns("NotoMonoRegular28", &NotoMonoRegular28, "gg", 1);
    /* letters of other boxes: a capital and a descender, a wide letter and a narrow one, a dot on the base line */
    check_turns("LiberationSansRegular12", &LiberationSansRegular12, "Fg", 1);
    check_turns("LiberationSansRegular12", &LiberationSansRegular12, "Fg", 2);
    check_turns("LiberationSansRegular12", &LiberationSansRegular12, "mi", 1);
    check_turns("NotoMonoRegular28", &NotoMonoRegular28, "F.", 1);
    /* a font of dots is turned as a font of bitmaps is */
    check_turns("CasusDotView", &CasusDotView, "11", 1);
    check_turns("CasusDotView", &CasusDotView, "12", 1);
    check_turns("CasusDotView", &CasusDotView, "12", 3);

    /* the advance is not always wanted */
    CHECK(dgx_font_glyph(&TerminusTTFMedium12, 'A', NULL) != NULL);
    CHECK(dgx_font_glyph(&TerminusTTFMedium12, 0x10FFFF, NULL) == NULL);

    /* a string walked by its code points and counted: 1, 2, 3 and 4 bytes, a byte that begins nothing, the end not passed */
    {
        const char *s   = "a\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80\xFFz";
        size_t      idx = 0;
        CHECK(dgx_utf8_next(s, &idx) == 'a' && idx == 1);
        CHECK(dgx_utf8_next(s, &idx) == 0xE4 && idx == 3);
        CHECK(dgx_utf8_next(s, &idx) == 0x20AC && idx == 6);
        CHECK(dgx_utf8_next(s, &idx) == 0x1F600 && idx == 10);
        CHECK(dgx_utf8_next(s, &idx) == 0xFFFD && idx == 11);
        CHECK(dgx_utf8_next(s, &idx) == 'z' && idx == 12);
        CHECK(dgx_utf8_next(s, &idx) == 0 && idx == 12);
        CHECK(dgx_utf8_length(s) == 6 && dgx_utf8_length("") == 0 && dgx_utf8_length(NULL) == 0);
        /* the names of before are the same functions */
        idx = 1;
        CHECK(dgx_utf8_next(s, &idx) == 0xE4 && idx == 3);
    }
    CHECK_DONE();
}

DGX_DEPRECATED_USE_END

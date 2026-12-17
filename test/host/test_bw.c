#include <stdint.h>
#include <string.h>

#include "area_walk_ref.h"
#include "check.h"
#include "dgx_bits.h"
#include "dgx_bw_screen.h"
#include "vscreen/dgx_bw_screen_priv.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_morph_sources.h"
#include "dgx_vscreen.h"
#include "fonts/TerminusTTFMedium12.h"

/* the calls of before, deprecated until DGX 1.0, are checked here beside those of now; they warn everywhere else */
DGX_DEPRECATED_USE_BEGIN

static int count_set(dgx_screen_t *s)
{
    int n = 0;
    for (int y = 0; y < s->height; ++y)
        for (int x = 0; x < s->width; ++x) n += !!s->get_pixel(s, x, y);
    return n;
}

static bool same_pixels(dgx_screen_t *a, dgx_screen_t *b)
{
    for (int y = 0; y < a->height; ++y)
        for (int x = 0; x < a->width; ++x)
            if (!a->get_pixel(a, x, y) != !b->get_pixel(b, x, y)) return false;
    return true;
}

static void test_bw_screen(void)
{
    dgx_screen_t *s = dgx_bw_init(32, 16);
    CHECK(s->screen_subtype == DgxVirtualBackScreen);
    CHECK(!dgx_vscreen_is_linear(s));

    /* out-of-range pixels are ignored (ASan catches the write otherwise) */
    dgx_set_pixel(s, -1, 0, 1);
    dgx_set_pixel(s, 0, -1, 1);
    dgx_set_pixel(s, 32, 0, 1);
    dgx_set_pixel(s, 0, 16, 1);
    dgx_set_pixel(s, 1000, 1000, 1);
    CHECK(count_set(s) == 0);
    CHECK(s->get_pixel(s, -1, -1) == 0 && s->get_pixel(s, 32, 16) == 0);
    dgx_set_pixel(s, 31, 15, 1);
    CHECK(s->get_pixel(s, 31, 15) == 1 && count_set(s) == 1);
    dgx_set_pixel(s, 31, 15, 0);

    /* a rectangle hanging over the top edge is clipped, not dropped */
    dgx_fill_rectangle(s, 2, -3, 4, 5, 1);
    CHECK(count_set(s) == 4 * 2);
    CHECK(s->get_pixel(s, 2, 0) && s->get_pixel(s, 5, 1) && !s->get_pixel(s, 2, 2));
    dgx_fill_rectangle(s, 0, 0, 32, 16, 0);

    /* one value at a time fills the area like write_area does, wraps in it and mixes with write_area */
    s->set_area(s, 3, 5, 6, 9);
    for (int i = 0; i < 12; ++i) dgx_bw_write_value(s, i % 5 != 0);
    for (int i = 0; i < 12; ++i) CHECK(s->get_pixel(s, 3 + i % 3, 6 + i / 3) == (uint32_t)(i % 5 != 0));
    CHECK(count_set(s) == 9);
    dgx_bw_write_value(s, 1); /* wrapped back to the first pixel of the area */
    CHECK(s->get_pixel(s, 3, 6) == 1 && count_set(s) == 10);
    uint8_t two_bits = 0x40;
    s->write_area(s, &two_bits, 2);
    dgx_bw_write_value(s, 0);
    CHECK(!s->get_pixel(s, 4, 6) && s->get_pixel(s, 5, 6) && !s->get_pixel(s, 3, 7) && count_set(s) == 8);
    dgx_fill_rectangle(s, 0, 0, 32, 16, 0);

    /* over the other edges, and fully outside */
    dgx_fill_rectangle(s, 30, 14, 10, 10, 1);
    CHECK(count_set(s) == 2 * 2);
    dgx_fill_rectangle(s, 0, 16, 4, 4, 1);
    dgx_fill_rectangle(s, 32, 0, 4, 4, 1);
    dgx_fill_rectangle(s, -8, -8, 4, 4, 1);
    CHECK(count_set(s) == 2 * 2);
    dgx_fill_rectangle(s, -5, -5, 100, 100, 0);
    CHECK(count_set(s) == 0);

    dgx_bw_fast_vline(s, 3, -4, 100, 1);
    CHECK(count_set(s) == 16);
    dgx_bw_fast_vline(s, 40, 0, 4, 1);
    CHECK(count_set(s) == 16);

    /* shapes crossing the border go through the same primitives */
    dgx_draw_line(s, -10, -10, 50, 30, 1);
    dgx_fill_circle(s, 31, 15, 9, 1);
    dgx_draw_circle(s, 0, 0, 12, 1);

    /* writing more than the area holds wraps inside the area */
    dgx_fill_rectangle(s, 0, 0, 32, 16, 0);
    uint8_t ones[8];
    memset(ones, 0xff, sizeof(ones));
    s->set_area(s, 0, 7, 14, 15);
    s->write_area(s, ones, 16);
    s->write_area(s, ones, 64);
    CHECK(count_set(s) == 16);

    /* a window off the screen takes nothing, not the window before it; one over the edge is clipped to it */
    uint8_t zeros[8] = {0};
    s->set_area(s, 40, 50, 0, 3);
    s->write_area(s, zeros, 16);
    dgx_bw_write_value(s, 0);
    CHECK(count_set(s) == 16);
    s->set_area(s, 28, 40, 0, 0);
    s->write_area(s, ones, 4);
    CHECK(count_set(s) == 20 && s->get_pixel(s, 28, 0) && s->get_pixel(s, 31, 0));

    dgx_screen_destroy(&s);
}

/* Thin thick-lines used to lose the pieces that started above the top edge. */
static void test_bw_thick_lines(void)
{
    for (int width = 1; width <= 3; ++width) {
        for (int dx = -12; dx <= 12; dx += 3) {
            for (int dy = -12; dy <= 12; dy += 3) {
                dgx_screen_t *bw  = dgx_bw_init(32, 32);
                dgx_screen_t *ref = dgx_vscreen_init(32, 32, 8, DgxScreenRGB);
                dgx_draw_thick_line(bw, 2, 2, 2 + dx, 2 + dy, width, 1);
                dgx_draw_thick_line(ref, 2, 2, 2 + dx, 2 + dy, width, 1);
                CHECK(same_pixels(ref, bw));
                dgx_screen_destroy(&bw);
                dgx_screen_destroy(&ref);
            }
        }
    }
}

/* Text on a page-organised screen must match the same text on a linear one. */
static void test_bw_text(void)
{
    for (int width = 40; width <= 43; ++width) {
        dgx_screen_t *bw  = dgx_bw_init(width, 24);
        dgx_screen_t *lin = dgx_vscreen_init(width, 24, 1, DgxScreenRGB);
        dgx_screen_t *ref = dgx_vscreen_init(width, 24, 8, DgxScreenRGB);
        CHECK(dgx_vscreen_is_linear(lin));
        for (int x = -6; x <= width - 6; x += 9) {
            dgx_font_string_utf8_screen(bw, x, 14, "Ag", 1, DgxOutputNormal, 1, &TerminusTTFMedium12, NULL, NULL);
            dgx_font_string_utf8_screen(lin, x, 14, "Ag", 1, DgxOutputNormal, 1, &TerminusTTFMedium12, NULL, NULL);
            dgx_font_string_utf8_screen(ref, x, 14, "Ag", 1, DgxOutputNormal, 1, &TerminusTTFMedium12, NULL, NULL);
        }
        CHECK(count_set(ref) > 20);
        CHECK(same_pixels(ref, bw));
        CHECK(same_pixels(ref, lin));
        /* raw copies between the two layouts are refused */
        CHECK(!dgx_vscreen_copy(bw, lin) || bw->height % 8 != 0);
        CHECK(dgx_vscreen_clone(bw) == NULL);
        dgx_screen_destroy(&bw);
        dgx_screen_destroy(&lin);
        dgx_screen_destroy(&ref);
    }
}

/* Rectangles on both 1-bit layouts against a pixel-by-pixel reference, set and clear, every alignment. */
static void test_fills(void)
{
    static const int sizes[][2] = {{1, 1}, {3, 2}, {7, 9}, {8, 8}, {9, 7}, {16, 17}, {29, 23}};
    for (int kind = 0; kind < 2; ++kind) {
        for (size_t k = 0; k < sizeof(sizes) / sizeof(sizes[0]); ++k) {
            for (int x = -2; x < 12; ++x) {
                for (int y = -2; y < 12; ++y) {
                    for (int color = 0; color < 2; ++color) {
                        /* 29 wide: rows of the linear layout do not start on a byte */
                        dgx_screen_t *got = kind ? dgx_bw_init(29, 26) : dgx_vscreen_init(29, 26, 1, DgxScreenRGB);
                        dgx_screen_t *ref = dgx_vscreen_init(29, 26, 8, DgxScreenRGB);
                        if (!color) {
                            dgx_fill_rectangle(got, 0, 0, 29, 26, 1);
                            dgx_fill_rectangle(ref, 0, 0, 29, 26, 1);
                        }
                        dgx_fill_rectangle(got, x, y, sizes[k][0], sizes[k][1], (uint32_t)color);
                        for (int ry = y; ry < y + sizes[k][1]; ++ry)
                            for (int rx = x; rx < x + sizes[k][0]; ++rx) dgx_set_pixel(ref, rx, ry, (uint32_t)color);
                        if (!same_pixels(ref, got)) {
                            fprintf(stderr, "fill: kind %d, %dx%d at %d,%d color %d differs\n", kind, sizes[k][0], sizes[k][1], x, y, color);
                            ++check_failures;
                        }
                        dgx_screen_destroy(&got);
                        dgx_screen_destroy(&ref);
                    }
                }
            }
        }
    }
}

/* One pixel at a time, the way glyphs were drawn before runs were merged. */
static int reference_char(dgx_screen_t *scr, int x, int y, uint32_t cp, dgx_output_orientation_t o, int scale, const dgx_font_t *font)
{
    dgx_orientation_t xdir = dgx_output_orientation_xdir(o);
    dgx_orientation_t ydir = dgx_output_orientation_ydir(o);
    bool              swap = dgx_output_orientation_swap_xy(o);
    int16_t           advance;
    const dgx_glyph_t    *g = dgx_font_glyph(font, cp, &advance);
    if (!g) return advance;
    dgx_bw_bitmap_t bmap   = dgx_bw_bitmap_make_of((uint8_t *)dgx_font_glyph_data(font, g), g->width, g->height, font->f_type == DGX_FONT_BITMAP_STREAM);
    int             right  = g->width - 1, bottom = g->height - 1;
    int             x_shift = g->x_offset * scale, y_shift = g->y_offset * scale;
    if (swap) {
        int t   = x_shift;
        x_shift = y_shift;
        y_shift = t;
        t       = right;
        right   = bottom;
        bottom  = t;
    }
    /* a flipped axis turns the glyph around the pen: its box goes to the other side of it */
    if (xdir == DgxScreenRightLeft) x_shift = -x_shift - (right + 1) * scale;
    if (ydir == DgxScreenBottomTop) y_shift = -y_shift - (bottom + 1) * scale;
    dgx_point_2d_t p = ref_area_first_pixel(0, right, 0, bottom, xdir, ydir);
    for (int by = 0; by < g->height; ++by) {
        for (int bx = 0; bx < g->width; ++bx) {
            if (dgx_bw_bitmap_get_pixel(&bmap, bx, by)) {
                for (int dy = 0; dy < scale; ++dy)
                    for (int dx = 0; dx < scale; ++dx) dgx_set_pixel(scr, x + x_shift + p.x * scale + dx, y + y_shift + p.y * scale + dy, 1);
            }
            p = ref_area_next_pixel(p, 0, right, 0, bottom, xdir, ydir, swap);
        }
    }
    return advance * scale;
}

static void test_text_orientations(void)
{
    const dgx_font_t *font = &TerminusTTFMedium12;
    for (int o = DgxOutputNormal; o <= DgxOutputTransverse; ++o) {
        for (int scale = 1; scale <= 3; ++scale) {
            dgx_screen_t *got = dgx_vscreen_init(90, 90, 8, DgxScreenRGB);
            dgx_screen_t *ref = dgx_vscreen_init(90, 90, 8, DgxScreenRGB);
            dgx_font_string_utf8_screen(got, 45, 45, "Ag#1", 1, (dgx_output_orientation_t)o, scale, font, NULL, NULL);
            int  x = 45, y = 45;
            bool swap = dgx_output_orientation_swap_xy((dgx_output_orientation_t)o);
            for (const char *c = "Ag#1"; *c; ++c) {
                int step = reference_char(ref, x, y, (uint32_t)*c, (dgx_output_orientation_t)o, scale, font);
                if (swap) y += step * dgx_output_orientation_ydir((dgx_output_orientation_t)o);
                else x += step * dgx_output_orientation_xdir((dgx_output_orientation_t)o);
            }
            CHECK(count_set(ref) > 30);
            if (!same_pixels(ref, got)) {
                fprintf(stderr, "text: orientation %d, scale %d differs\n", o, scale);
                ++check_failures;
            }
            dgx_screen_destroy(&got);
            dgx_screen_destroy(&ref);
        }
    }
}

static void test_utf8(void)
{
    /* exact-size heap copies so that ASan sees any read past the terminator */
    static const char *const broken[] = { "a\xd0", "\xe2\x82", "\xf0\x9f", "\xf0", "\xe2", "\xd0" };
    for (size_t i = 0; i < sizeof(broken) / sizeof(broken[0]); ++i) {
        size_t len = strlen(broken[i]);
        char  *str = malloc(len + 1);
        memcpy(str, broken[i], len + 1);
        size_t idx = 0;
        int    n   = 0;
        while (str[idx] && n < 10) {
            dgx_utf8_next(str, &idx);
            ++n;
        }
        CHECK(idx == len);
        dgx_font_string_bounds(str, &TerminusTTFMedium12, NULL, NULL);
        free(str);
    }
    /* a character after a broken sequence is not swallowed */
    size_t idx = 0;
    dgx_utf8_next("\xd0Z", &idx);
    CHECK(idx == 1);
    CHECK(dgx_utf8_next("\xd0Z", &idx) == 'Z');
    idx = 0;
    CHECK(dgx_utf8_next("\xd0\x96", &idx) == 0x416 && idx == 2);
    idx = 0;
    CHECK(dgx_utf8_next("\xe2\x82\xac", &idx) == 0x20ac && idx == 3);
    idx = 0;
    CHECK(dgx_utf8_next("\xf0\x9f\x98\x80", &idx) == 0x1f600 && idx == 4);
}

static void test_packed_depths(void)
{
    /* 4 bits: value lives in the high nibble */
    uint8_t  buf4[2] = { 0, 0 };
    uint8_t *lp      = buf4;
    lp               = dgx_fill_buf_value_4(lp, 0, 0xa0);
    lp               = dgx_fill_buf_value_4(lp, 1, 0x50);
    lp               = dgx_fill_buf_value_4(lp, 2, 0xf0);
    CHECK(buf4[0] == 0xa5 && buf4[1] == 0xf0);
    lp = buf4;
    CHECK(dgx_read_buf_value_4(&lp, 0) == 0xa0);
    CHECK(dgx_read_buf_value_4(&lp, 1) == 0x50);
    CHECK(dgx_read_buf_value_4(&lp, 2) == 0xf0);

    for (int bits = 4; bits <= 12; bits += 8) {
        /* odd sizes: the last pixel ends exactly at the end of the buffer */
        dgx_screen_t *s = dgx_vscreen_init(5, 3, (uint8_t)bits, DgxScreenRGB);
        for (int pass = 0; pass < 2; ++pass) {
            for (int i = 0; i < 15; ++i) {
                int      p     = pass ? 14 - i : i; /* both write orders: neighbours must survive */
                uint32_t color = bits == 4 ? (uint32_t)((p + 1) << 4) : DGX_RGB_12((p * 16 + 16) & 0xff, (p * 48) & 0xff, 0xf0 - p * 16);
                dgx_set_pixel(s, p % 5, p / 5, color);
            }
            for (int p = 0; p < 15; ++p) {
                uint32_t color = bits == 4 ? (uint32_t)((p + 1) << 4) : DGX_RGB_12((p * 16 + 16) & 0xff, (p * 48) & 0xff, 0xf0 - p * 16);
                CHECK(s->get_pixel(s, p % 5, p / 5) == color);
            }
        }
        uint32_t fill = bits == 4 ? 0x70 : DGX_RGB_12(0x10, 0x20, 0x30);
        uint32_t keep = s->get_pixel(s, 0, 1);
        dgx_fill_rectangle(s, 1, 1, 3, 2, fill);
        CHECK(s->get_pixel(s, 1, 1) == fill && s->get_pixel(s, 3, 2) == fill);
        CHECK(s->get_pixel(s, 0, 1) == keep && s->get_pixel(s, 4, 2) != fill);
        dgx_screen_destroy(&s);
    }
}

static void count_dot(void *user_data, const dgx_point_2d_t *p, uint8_t intensity)
{
    (void)p;
    if (intensity) ++*(int *)user_data;
}

static void test_font_morph(void)
{
    const dgx_font_t *font = &TerminusTTFMedium12;
    int16_t     adv;
    CHECK(dgx_font_glyph(font, 'A', &adv) != NULL);
    CHECK(dgx_font_glyph(font, 0x10ffff, &adv) == NULL);

    /* a glyph the font does not have is one of no dots: the other goes out into its middle, or comes out of it */
    int                dots = 0;
    dgx_morph_glyph_t *m    = dgx_morph_glyph_create(font, 'A', 0x10ffff);
    dgx_morph_glyph_draw(m, 0.0f, 0, 12, 1, count_dot, &dots);
    CHECK(m && dots > 0);
    dots = 0;
    dgx_morph_glyph_draw(m, 1.0f, 0, 12, 1, count_dot, &dots);
    CHECK(dots == 0);
    dgx_morph_glyph_destroy(&m);

    m = dgx_morph_glyph_create(font, 0x10ffff, 'A');
    dgx_morph_glyph_draw(m, 0.0f, 0, 12, 1, count_dot, &dots);
    CHECK(m && dots == 0);
    dgx_morph_glyph_draw(m, 1.0f, 0, 12, 1, count_dot, &dots);
    CHECK(dots > 0);
    dgx_morph_glyph_destroy(&m);

    dots = 0;
    m    = dgx_morph_glyph_create(font, 0x10ffff, 0x10fffe);
    for (float t = 0.0f; t <= 1.0f; t += 0.25f) dgx_morph_glyph_draw(m, t, 0, 12, 1, count_dot, &dots);
    CHECK(m && dots == 0);
    dgx_morph_glyph_destroy(&m);
}

/* src pixel (x, y) holds x + 16 * y + 1; dst starts at zero */
static bool region_matches(dgx_screen_t *dst, int x_dst, int y_dst, int x_src, int y_src, int w, int h,
                           dgx_output_orientation_t o)
{
    for (int y = 0; y < dst->height; ++y) {
        for (int x = 0; x < dst->width; ++x) {
            int ox = x - x_dst, oy = y - y_dst; /* position inside the output rectangle */
            int sx, sy;
            switch (o) {
            case DgxOutputMirrorX: sx = w - 1 - ox, sy = oy; break;
            case DgxOutputMirrorY: sx = ox, sy = h - 1 - oy; break;
            case DgxOutputRotate180: sx = w - 1 - ox, sy = h - 1 - oy; break;
            case DgxOutputTranspose: sx = oy, sy = ox; break;
            case DgxOutputRotate90CCW: sx = w - 1 - oy, sy = ox; break;
            case DgxOutputRotate90CW: sx = oy, sy = h - 1 - ox; break;
            case DgxOutputTransverse: sx = w - 1 - oy, sy = h - 1 - ox; break;
            default: sx = ox, sy = oy; break;
            }
            uint32_t want = 0;
            if (sx >= 0 && sy >= 0 && sx < w && sy < h) {
                int ax = x_src + sx, ay = y_src + sy;
                if (ax >= 0 && ay >= 0 && ax < 8 && ay < 8) want = (uint32_t)(ax + 16 * ay + 1);
            }
            if (dst->get_pixel(dst, x, y) != want) return false;
        }
    }
    return true;
}

static void test_region_crop(void)
{
    static const int cases[][6] = {
        /* x_dst, y_dst, x_src, y_src, w, h */
        { 2, 3, 1, 2, 4, 3 },     /* nothing cropped */
        { 4, 4, -2, -3, 6, 7 },   /* source hangs over its left/top edge */
        { 1, 1, 5, 6, 6, 5 },     /* source hangs over its right/bottom edge */
        { -3, -2, 1, 1, 6, 6 },   /* destination hangs over its left/top edge */
        { 9, 8, 0, 0, 8, 8 },     /* destination hangs over its right/bottom edge */
        { -2, 7, -3, 4, 12, 12 }, /* both at once */
    };
    dgx_screen_t *src = dgx_vscreen_init(8, 8, 8, DgxScreenRGB);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) dgx_set_pixel(src, x, y, (uint32_t)(x + 16 * y + 1));
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const int *c = cases[i];
        for (int o = DgxOutputNormal; o <= DgxOutputTransverse; ++o) {
            dgx_screen_t *dst = dgx_vscreen_init(12, 11, 8, DgxScreenRGB);
            dgx_vscreen_region_to_screen(dst, c[0], c[1], src, c[2], c[3], c[4], c[5], DGX_VSCREEN_ORIENTED(o));
            if (!region_matches(dst, c[0], c[1], c[2], c[3], c[4], c[5], (dgx_output_orientation_t)o)) {
                fprintf(stderr, "region crop: case %d, orientation %d\n", (int)i, o);
                ++check_failures;
            }
            dgx_screen_destroy(&dst);
        }
    }
    dgx_screen_destroy(&src);
}

/* a page screen of more than 256 pages, 2048 rows: a pixel, a column and a rectangle land in the page of their row */
static void test_tall_pages(void)
{
    dgx_screen_t  *s      = dgx_bw_init(16, 4096);
    const uint8_t *memory = ((dgx_bw_vscreen_t *)s)->v_array;
    dgx_set_pixel(s, 5, 3000, 1);
    CHECK(s->get_pixel(s, 5, 3000) == 1 && s->get_pixel(s, 5, 3000 - 2048) == 0 && (memory[(3000 >> 3) * 16 + 5] & 1u << (3000 & 7)));
    dgx_fill_rectangle(s, 7, 3000, 2, 2, 1);
    CHECK(s->get_pixel(s, 7, 3000) == 1 && s->get_pixel(s, 8, 3001) == 1 && s->get_pixel(s, 7, 3000 - 2048) == 0);
    dgx_bw_fast_vline(s, 9, 2990, 20, 1);
    CHECK(s->get_pixel(s, 9, 2990) == 1 && s->get_pixel(s, 9, 3009) == 1 && s->get_pixel(s, 9, 2990 - 2048) == 0);
    CHECK(count_set(s) == 1 + 4 + 20);
    dgx_screen_destroy(&s);
}

/* memory a bus gives, not cleared: the pages of dgx_bw_init_with() come from it and start dark */
static int given;

static uint8_t *bus_memory(uint32_t len)
{
    ++given;
    uint8_t *m = (uint8_t *)malloc(len);
    if (m) memset(m, 0xa5, len);
    return m;
}

static void test_bw_memory_of_a_bus(void)
{
    dgx_screen_t *s = dgx_bw_init_with(30, 20, bus_memory);
    CHECK(s && given == 1);
    if (!s) return;
    int lit = 0;
    for (int y = 0; y < s->height; ++y)
        for (int x = 0; x < s->width; ++x) lit += dgx_get_pixel(s, x, y) != 0;
    CHECK(lit == 0);
    dgx_set_pixel(s, 29, 19, 1);
    CHECK(dgx_get_pixel(s, 29, 19) == 1);
    dgx_screen_destroy(&s);
    /* without one, the memory of dgx_bw_init() */
    s = dgx_bw_init_with(8, 8, NULL);
    CHECK(s && given == 1);
    dgx_screen_destroy(&s);
}

int main(void)
{
    test_bw_screen();
    test_bw_memory_of_a_bus();
    test_bw_thick_lines();
    test_bw_text();
    test_fills();
    test_text_orientations();
    test_utf8();
    test_packed_depths();
    test_font_morph();
    test_region_crop();
    test_tall_pages();
    CHECK_DONE();
}

DGX_DEPRECATED_USE_END

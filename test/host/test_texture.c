#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "check.h"
#include "dgx_bits.h"
#include "dgx_pixels.h"
#include "dgx_bw_screen.h"
#include "dgx_draw.h"
#include "dgx_screen_functions.h"
#include "dgx_screen_with_bus.h"
#include "dgx_vscreen.h"

#define TEX_W 8
#define TEX_H 6

static int calls;

static void record(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    (void)scr, (void)left, (void)right, (void)top, (void)bottom;
    ++calls;
}

/* texel (x, y) holds x + 16 * y + 1, never 0 */
static uint32_t texel(int x, int y)
{
    return (uint32_t)(x + 16 * y + 1);
}

static dgx_screen_t *make_texture(uint8_t bits)
{
    dgx_screen_t *t = dgx_vscreen_init(TEX_W, TEX_H, bits, DgxScreenRGB);
    for (int y = 0; y < TEX_H; ++y)
        for (int x = 0; x < TEX_W; ++x) dgx_set_pixel(t, x, y, texel(x, y));
    return t;
}

static int count_set(dgx_screen_t *s)
{
    int n = 0;
    for (int y = 0; y < s->height; ++y)
        for (int x = 0; x < s->width; ++x) n += s->get_pixel(s, x, y) != 0;
    return n;
}

/* The 8-bit path goes through get_pixel, the 16-bit one reads the buffer directly. */
static void test_copy_and_scale(uint8_t bits)
{
    dgx_screen_t *tex = make_texture(bits);
    dgx_screen_t *dst = dgx_vscreen_init(40, 30, bits, DgxScreenRGB);
    dst->update_screen = record;

    /* same size: an exact copy of the region, nothing around it */
    calls = 0;
    dgx_draw_texture_rect(dst, 5, 4, 6, 4, tex, 1, 2, 6, 4);
    CHECK(calls == 1);
    for (int y = 0; y < dst->height; ++y) {
        for (int x = 0; x < dst->width; ++x) {
            bool     inside = x >= 5 && x < 11 && y >= 4 && y < 8;
            uint32_t want   = inside ? texel(x - 5 + 1, y - 4 + 2) : 0;
            CHECK(dst->get_pixel(dst, x, y) == want);
        }
    }

    /* three times larger: every texel becomes a 3x3 block */
    dgx_fill_rectangle(dst, 0, 0, 40, 30, 0);
    dgx_draw_texture_rect(dst, 2, 3, TEX_W * 3, TEX_H * 3, tex, 0, 0, TEX_W, TEX_H);
    CHECK(count_set(dst) == TEX_W * 3 * TEX_H * 3);
    CHECK(dst->get_pixel(dst, 2, 3) == texel(0, 0));
    CHECK(dst->get_pixel(dst, 2 + TEX_W * 3 - 1, 3) == texel(TEX_W - 1, 0));
    CHECK(dst->get_pixel(dst, 2, 3 + TEX_H * 3 - 1) == texel(0, TEX_H - 1));
    CHECK(dst->get_pixel(dst, 2 + TEX_W * 3 - 1, 3 + TEX_H * 3 - 1) == texel(TEX_W - 1, TEX_H - 1));
    for (int y = 0; y < TEX_H * 3; ++y) {
        for (int x = 0; x < TEX_W * 3; ++x) {
            CHECK(dst->get_pixel(dst, 2 + x, 3 + y) == texel(x / 3, y / 3));
        }
    }

    /* mirrored: quad vertices in the opposite horizontal order */
    dgx_fill_rectangle(dst, 0, 0, 40, 30, 0);
    const dgx_point_2d_t mirrored[4] = {{12, 4}, {5, 4}, {5, 9}, {12, 9}};
    dgx_draw_texture_quad(dst, mirrored, tex, 0, 0, TEX_W, TEX_H);
    for (int y = 0; y < TEX_H; ++y)
        for (int x = 0; x < TEX_W; ++x) CHECK(dst->get_pixel(dst, 12 - x, 4 + y) == texel(x, y));

    /* upside down */
    dgx_fill_rectangle(dst, 0, 0, 40, 30, 0);
    const dgx_point_2d_t flipped[4] = {{5, 9}, {12, 9}, {12, 4}, {5, 4}};
    dgx_draw_texture_quad(dst, flipped, tex, 0, 0, TEX_W, TEX_H);
    for (int y = 0; y < TEX_H; ++y)
        for (int x = 0; x < TEX_W; ++x) CHECK(dst->get_pixel(dst, 5 + x, 9 - y) == texel(x, y));

    dgx_screen_destroy(&dst);
    dgx_screen_destroy(&tex);
}

static void test_shapes_and_clipping(void)
{
    dgx_screen_t *tex = make_texture(16);
    dgx_screen_t *dst = dgx_vscreen_init(40, 30, 16, DgxScreenRGB);

    /* trapezoid: wide top, narrow bottom; stays inside its outline and has no holes in a row */
    const dgx_point_2d_t trapezoid[4] = {{4, 5}, {35, 5}, {25, 24}, {14, 24}};
    dgx_draw_texture_quad(dst, trapezoid, tex, 0, 0, TEX_W, TEX_H);
    for (int y = 0; y < dst->height; ++y) {
        int first = -1, last = -1, n = 0;
        for (int x = 0; x < dst->width; ++x) {
            if (!dst->get_pixel(dst, x, y)) continue;
            if (first < 0) first = x;
            last = x;
            ++n;
        }
        if (y < 5 || y > 24) {
            CHECK(n == 0);
        } else {
            CHECK(n > 0 && n == last - first + 1);
            CHECK(first >= 4 && last <= 35);
        }
    }
    CHECK(dst->get_pixel(dst, 4, 5) == texel(0, 0) && dst->get_pixel(dst, 35, 5) == texel(TEX_W - 1, 0));
    CHECK(dst->get_pixel(dst, 14, 24) == texel(0, TEX_H - 1) && dst->get_pixel(dst, 25, 24) == texel(TEX_W - 1, TEX_H - 1));

    /* rotated by 45 degrees: a diamond with a single top vertex */
    dgx_fill_rectangle(dst, 0, 0, 40, 30, 0);
    const dgx_point_2d_t diamond[4] = {{20, 2}, {32, 14}, {20, 26}, {8, 14}};
    dgx_draw_texture_quad(dst, diamond, tex, 0, 0, TEX_W, TEX_H);
    CHECK(dst->get_pixel(dst, 20, 2) == texel(0, 0));
    CHECK(dst->get_pixel(dst, 32, 14) == texel(TEX_W - 1, 0));
    CHECK(dst->get_pixel(dst, 20, 26) == texel(TEX_W - 1, TEX_H - 1));
    CHECK(dst->get_pixel(dst, 8, 14) == texel(0, TEX_H - 1));
    CHECK(dst->get_pixel(dst, 20, 14) != 0 && dst->get_pixel(dst, 8, 2) == 0);

    /* a triangle passed as a quad: the doubled vertex sits on a side, in either chain; both halves taper */
    static const dgx_point_2d_t triangles[][4] = {
        {{2, 1}, {30, 11}, {30, 11}, {2, 21}},
        {{2, 1}, {2, 21}, {30, 11}, {30, 11}},
        {{2, 1}, {30, 11}, {2, 21}, {2, 21}},
    };
    for (size_t t = 0; t < sizeof(triangles) / sizeof(triangles[0]); ++t) {
        dgx_fill_rectangle(dst, 0, 0, 40, 30, 0);
        dgx_draw_texture_quad(dst, triangles[t], tex, 0, 0, TEX_W, TEX_H);
        for (int y = 1; y <= 21; ++y) {
            int last = -1;
            for (int x = 0; x < dst->width; ++x)
                if (dst->get_pixel(dst, x, y)) last = x;
            int edge = 2 + 28 * (y <= 11 ? y - 1 : 21 - y) / 10;
            CHECK(dst->get_pixel(dst, 2, y) != 0);
            CHECK(last >= edge - 1 && last <= edge + 1);
        }
    }

    /* hanging over every edge: the visible part matches the unclipped picture (ASan guards the rest) */
    dgx_screen_t *big = dgx_vscreen_init(120, 110, 16, DgxScreenRGB);
    const dgx_point_2d_t over[4]    = {{-20, -15}, {70, -25}, {60, 50}, {-10, 45}};
    const dgx_point_2d_t shifted[4] = {{20, 25}, {110, 15}, {100, 90}, {30, 85}};
    dgx_fill_rectangle(dst, 0, 0, 40, 30, 0);
    dgx_draw_texture_quad(dst, over, tex, 0, 0, TEX_W, TEX_H);
    dgx_draw_texture_quad(big, shifted, tex, 0, 0, TEX_W, TEX_H);
    for (int y = 0; y < dst->height; ++y)
        for (int x = 0; x < dst->width; ++x) CHECK(dst->get_pixel(dst, x, y) == big->get_pixel(big, x + 40, y + 40));
    dgx_screen_destroy(&big);

    /* fully outside, degenerate and invalid input draw nothing */
    dgx_fill_rectangle(dst, 0, 0, 40, 30, 0);
    const dgx_point_2d_t outside[4] = {{50, 5}, {60, 5}, {60, 15}, {50, 15}};
    dgx_draw_texture_quad(dst, outside, tex, 0, 0, TEX_W, TEX_H);
    dgx_draw_texture_rect(dst, 5, 5, 0, 4, tex, 0, 0, TEX_W, TEX_H);
    dgx_draw_texture_rect(dst, 5, 5, 4, 4, tex, 0, 0, 0, TEX_H);
    dgx_draw_texture_rect(dst, 5, 5, 4, 4, tex, 4, 0, TEX_W, TEX_H);
    dgx_draw_texture_rect(dst, 5, 5, 4, 4, tex, -1, 0, 4, 4);
    /* wider than 16.16 fixed point can step over in one scanline: refused, not drawn wrong */
    const dgx_point_2d_t huge[4] = {{-30000, 5}, {30000, 6}, {30000, 15}, {-30000, 15}};
    dgx_draw_texture_quad(dst, huge, tex, 0, 0, TEX_W, TEX_H);
    dgx_screen_t *other = dgx_vscreen_init(4, 4, 8, DgxScreenRGB);
    dgx_draw_texture_rect(dst, 5, 5, 4, 4, other, 0, 0, 4, 4);
    dgx_screen_destroy(&other);
    CHECK(count_set(dst) == 0);
    /* a single point and a single row */
    dgx_draw_texture_rect(dst, 7, 7, 1, 1, tex, 3, 2, 1, 1);
    CHECK(count_set(dst) == 1 && dst->get_pixel(dst, 7, 7) == texel(3, 2));
    dgx_draw_texture_rect(dst, 0, 0, 40, 1, tex, 0, 0, TEX_W, 1);
    CHECK(dst->get_pixel(dst, 0, 0) == texel(0, 0) && dst->get_pixel(dst, 39, 0) == texel(TEX_W - 1, 0));

    dgx_screen_destroy(&dst);
    dgx_screen_destroy(&tex);
}

/* Packed depths: the same picture on a page screen, a 1-bit and a 12-bit virtual screen. */
static void test_packed_depths(void)
{
    dgx_screen_t *tex1 = dgx_vscreen_init(TEX_W, TEX_H, 1, DgxScreenRGB);
    dgx_screen_t *tex8 = dgx_vscreen_init(TEX_W, TEX_H, 8, DgxScreenRGB);
    dgx_screen_t *tex12 = dgx_vscreen_init(TEX_W, TEX_H, 12, DgxScreenRGB);
    for (int y = 0; y < TEX_H; ++y) {
        for (int x = 0; x < TEX_W; ++x) {
            bool on = (x ^ y) & 1 || x == 3;
            dgx_set_pixel(tex1, x, y, on);
            dgx_set_pixel(tex8, x, y, on);
            dgx_set_pixel(tex12, x, y, on ? DGX_RGB_12(0xf0, 0x80, 0x10) : 0);
        }
    }
    static const dgx_point_2d_t quads[][4] = {
        {{3, 2}, {27, 4}, {22, 21}, {6, 17}},
        {{-4, -3}, {35, 1}, {30, 26}, {2, 20}},
        {{5, 5}, {11, 5}, {11, 9}, {5, 9}},
    };
    for (size_t q = 0; q < sizeof(quads) / sizeof(quads[0]); ++q) {
        dgx_screen_t *ref = dgx_vscreen_init(31, 24, 8, DgxScreenRGB);
        dgx_screen_t *lin = dgx_vscreen_init(31, 24, 1, DgxScreenRGB);
        dgx_screen_t *bw  = dgx_bw_init(31, 24);
        dgx_screen_t *d12 = dgx_vscreen_init(31, 24, 12, DgxScreenRGB);
        dgx_draw_texture_quad(ref, quads[q], tex8, 0, 0, TEX_W, TEX_H);
        dgx_draw_texture_quad(lin, quads[q], tex1, 0, 0, TEX_W, TEX_H);
        dgx_draw_texture_quad(bw, quads[q], tex1, 0, 0, TEX_W, TEX_H);
        dgx_draw_texture_quad(d12, quads[q], tex12, 0, 0, TEX_W, TEX_H);
        CHECK(count_set(ref) > 10);
        for (int y = 0; y < ref->height; ++y) {
            for (int x = 0; x < ref->width; ++x) {
                bool on = ref->get_pixel(ref, x, y) != 0;
                CHECK(on == (lin->get_pixel(lin, x, y) != 0));
                CHECK(on == (bw->get_pixel(bw, x, y) != 0));
                CHECK(d12->get_pixel(d12, x, y) == (on ? DGX_RGB_12(0xf0, 0x80, 0x10) : 0));
            }
        }
        dgx_screen_destroy(&ref);
        dgx_screen_destroy(&lin);
        dgx_screen_destroy(&bw);
        dgx_screen_destroy(&d12);
    }
    dgx_screen_destroy(&tex1);
    dgx_screen_destroy(&tex8);
    dgx_screen_destroy(&tex12);
}

/*
 * Quads far off and edges that run aside by thousands of pixels in a row, and
 * texture regions too large to add up: no int overflows under UBSan, and what
 * is drawn stays on the screen.
 */
static void test_far(void)
{
    dgx_screen_t *tex = make_texture(16), *scr = dgx_vscreen_init(40, 30, 16, DgxScreenRGB);
    static const int16_t xs[] = {INT16_MIN, -20000, -1000, 0, 39, 1000, 20000, INT16_MAX};
    const int            n    = (int)(sizeof(xs) / sizeof(xs[0]));
    for (int a = 0; a < n; ++a) {
        for (int b = 0; b < n; ++b) {
            /* the top edge from xs[a] to xs[b], one row down to a bottom edge as wide */
            const dgx_point_2d_t quad[4] = {{xs[a], 5}, {xs[b], 6}, {xs[b], 7}, {xs[a], 8}};
            dgx_draw_texture_quad(scr, quad, tex, 0, 0, TEX_W, TEX_H);
            const dgx_point_2d_t tall[4] = {{xs[a], -30000}, {xs[b], -29999}, {xs[b], 30000}, {xs[a], 29999}};
            dgx_draw_texture_quad(scr, tall, tex, 0, 0, TEX_W, TEX_H);
        }
    }
    const dgx_point_2d_t quad[4] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    dgx_draw_texture_quad(scr, quad, tex, 1, 1, INT32_MAX, INT32_MAX);
    dgx_draw_texture_quad(scr, quad, tex, INT32_MAX, INT32_MAX, 2, 2);
    CHECK(count_set(scr) > 0);
    dgx_screen_destroy(&tex), dgx_screen_destroy(&scr);
}

/*
 * A display of 12 bits a pixel behind a bus, as an ST7789 can be. A window
 * starts the bytes the panel takes its pixels from, one after another, and
 * only whole bytes reach it: an SPI panel drops a byte the chip select cuts
 * short. What it shows has to be what a virtual screen of 12 bits gets,
 * rows of an odd count of pixels among them.
 */
#define PANEL_W 40
#define PANEL_H 30

static uint8_t  panel_bytes[PANEL_W * PANEL_H * 2];
static uint32_t panel_got;
static int      panel_left, panel_right, panel_top, panel_bottom;
static uint32_t panel[PANEL_H][PANEL_W];

/* the pixels of the bytes taken since the window, put where the window has them; past its end it begins again */
static void panel_take(void)
{
    const int width = panel_right - panel_left + 1, height = panel_bottom - panel_top + 1;
    const int n     = (int)(panel_got * 8u / 12u);
    for (int i = 0; i < n; ++i) {
        uint8_t *lp = panel_bytes + i / 2 * 3 + (i & 1); /* an odd pixel starts in the middle byte of its pair */
        panel[panel_top + i / width % height][panel_left + i % width] = dgx_read_buf_value(12, &lp, i & 1);
    }
    panel_got = 0;
}

static void panel_set_area(dgx_screen_t *scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    (void)scr;
    panel_take();
    panel_left = left, panel_right = right, panel_top = top, panel_bottom = bottom;
}

static void panel_write_area(dgx_screen_t *scr, uint8_t *data, uint32_t lenbits)
{
    (void)scr;
    const uint32_t bytes = lenbits / 8u;
    CHECK(panel_got + bytes <= sizeof(panel_bytes));
    if (panel_got + bytes > sizeof(panel_bytes)) return;
    memcpy(panel_bytes + panel_got, data, bytes);
    panel_got += bytes;
}

static void panel_wait(dgx_screen_t *scr)
{
    (void)scr;
}

static void test_panel_12(void)
{
    dgx_screen_t *tex = dgx_vscreen_init(TEX_W, TEX_H, 12, DgxScreenRGB);
    for (int y = 0; y < TEX_H; ++y)
        for (int x = 0; x < TEX_W; ++x) dgx_set_pixel(tex, x, y, texel(x, y) << 4); /* a 12-bit color is the upper 12 bits of 16 */
    static uint8_t        buffer[256];
    dgx_bus_protocols_t   bus  = {.buffer = buffer, .buffer_len = sizeof(buffer)};
    dgx_screen_with_bus_t sbus = {.bus = &bus};
    dgx_screen_t         *lcd  = &sbus.scr;
    lcd->width = PANEL_W, lcd->height = PANEL_H, lcd->color_bits = 12, lcd->screen_subtype = DgxPhysicalScreenWithBus;
    dgx_scr_init_slow_bus_optimized_funcs(lcd);
    lcd->set_area = panel_set_area, lcd->write_area = panel_write_area, lcd->wait = panel_wait;
    dgx_screen_t *ref = dgx_vscreen_init(PANEL_W, PANEL_H, 12, DgxScreenRGB);
    /* rectangles of an odd and of an even width, a trapezoid, a diamond and a quad over the edges */
    static const dgx_point_2d_t quads[][4] = {
        {{5, 5}, {9, 5}, {9, 7}, {5, 7}},
        {{3, 4}, {10, 4}, {10, 12}, {3, 12}},
        {{4, 5}, {35, 5}, {25, 24}, {14, 24}},
        {{20, 2}, {32, 14}, {20, 26}, {8, 14}},
        {{-4, -3}, {35, 1}, {30, 26}, {2, 20}},
    };
    for (size_t q = 0; q < sizeof(quads) / sizeof(quads[0]); ++q) {
        memset(panel, 0, sizeof(panel));
        panel_got = 0, panel_left = panel_right = panel_top = panel_bottom = 0;
        dgx_fill_rectangle(ref, 0, 0, PANEL_W, PANEL_H, 0);
        dgx_draw_texture_quad(lcd, quads[q], tex, 0, 0, TEX_W, TEX_H);
        dgx_draw_texture_quad(ref, quads[q], tex, 0, 0, TEX_W, TEX_H);
        panel_take();
        int wrong = 0;
        for (int y = 0; y < PANEL_H; ++y)
            for (int x = 0; x < PANEL_W; ++x) wrong += panel[y][x] != ref->get_pixel(ref, x, y);
        if (wrong) fprintf(stderr, "quad %u on a 12-bit panel: %d pixels wrong\n", (unsigned)q, wrong);
        CHECK(wrong == 0);
    }
    /* the display, which is not read, is no texture: refused, nothing sent */
    panel_got = 0;
    CHECK(dgx_draw_texture_quad(ref, quads[0], lcd, 0, 0, TEX_W, TEX_H) == ESP_ERR_NOT_SUPPORTED && panel_got == 0);
    dgx_screen_destroy(&ref);
    dgx_screen_destroy(&tex);
}

/* a quad of a single pixel takes the texel in the middle of the region, not one at its edge */
static void test_single_pixel(void)
{
    dgx_screen_t        *tex = make_texture(16);
    dgx_screen_t        *dst = dgx_vscreen_init(8, 8, 16, DgxScreenRGB);
    const dgx_point_2d_t one[4] = {{3, 3}, {3, 3}, {3, 3}, {3, 3}};
    dgx_draw_texture_quad(dst, one, tex, 2, 1, 6, 4);
    CHECK(dgx_get_pixel(dst, 3, 3) == texel(2 + 3, 1 + 2));
    dgx_screen_destroy(&dst);
    dgx_screen_destroy(&tex);
}

int main(void)
{
    test_single_pixel();
    test_far();
    test_panel_12();
    test_copy_and_scale(8);
    test_copy_and_scale(16);
    test_copy_and_scale(18); /* three bytes a pixel, as 24 */
    test_copy_and_scale(24);
    test_shapes_and_clipping();
    test_packed_depths();
    CHECK_DONE();
}

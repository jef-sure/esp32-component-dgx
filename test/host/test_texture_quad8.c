/*
 * dgx_draw_texture_quad_with() on a screen of 8 bits. Values copied: what
 * the same quad draws on a 16-bit screen with a color of its own for every
 * value, taken back to the values, for any quad, opacity, remap, key and
 * clip, in memory and behind a bus. Mixed in colors and brought back by the
 * inverse table: the index of the color the same quad gives on a 16-bit
 * screen, pixel for pixel, for 8-bit and 16-bit textures. Amounts of ink:
 * means of two, half edges, opacities, paper.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "check.h"

#include "dgx_draw.h"
#include "dgx_lut.h"
#include "dgx_screen_functions.h"
#include "dgx_screen_with_bus.h"
#include "dgx_vscreen.h"

#define SW 70
#define SH 60
#define TW 24
#define TH 18

static uint32_t seed = 90210;

static int rnd(int lo, int hi)
{
    /* xorshift: the low bits of a linear generator repeat soon, and some choices would never meet */
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return lo + (int)(seed % (uint32_t)(hi - lo + 1));
}

/* ---- a display of 8 bits behind a bus, which cannot be read ---- */

static uint8_t panel[SW * SH], params[4];
static int     command, params_n, wl, wr, wt, wb, ax, ay;

static void bus_command(dgx_bus_protocols_t *b, uint8_t c)
{
    (void)b;
    command = c, params_n = 0;
    if (c == 0x2C) ax = wl, ay = wt;
}

static void bus_data(dgx_bus_protocols_t *b, const uint8_t *data, uint32_t len)
{
    (void)b;
    for (uint32_t i = 0; i < len / 8u; ++i) {
        if (command == 0x2C) {
            panel[ax + ay * SW] = data[i];
            if (++ax > wr) ax = wl, ++ay;
        } else if (params_n < 4) {
            params[params_n++] = data[i];
            if (params_n == 4) {
                const int from = params[0] << 8 | params[1], to = params[2] << 8 | params[3];
                CHECK(from <= to && to < (command == 0x2A ? SW : SH));
                if (command == 0x2A) wl = from, wr = to;
                else wt = from, wb = to;
            }
        }
    }
}

static void bus_sync(dgx_bus_protocols_t *b)
{
    (void)b;
}

static dgx_screen_t *panel_screen(void)
{
    static uint8_t               buffer[200];
    static dgx_bus_protocols_t   bus;
    static dgx_screen_with_bus_t s;
    bus = (dgx_bus_protocols_t){.bus_type = DGX_BUS_SPI, .write_command = bus_command, .write_data = bus_data, .write_data_async = bus_data, .sync_write = bus_sync, .buffer = buffer, .buffer_len = sizeof(buffer)};
    memset(&s, 0, sizeof(s));
    s.bus       = &bus;
    s.scr.width = SW, s.scr.height = SH, s.scr.color_bits = 8, s.scr.screen_subtype = DgxPhysicalScreenWithBus;
    dgx_screen_with_bus_init_area(&s, 0x2A, 0x2B, 0x2C, DGX_SCREEN_AREA_PROTO_STD16);
    dgx_scr_init_slow_bus_optimized_funcs(&s.scr);
    return &s.scr;
}

/* a quad that is convex, a parallelogram or not, in sixteenths of a pixel */
static void random_quad(dgx_texture_quad_t *q)
{
    const int cx = rnd(0, SW) * 16 + rnd(0, 15), cy = rnd(0, SH) * 16 + rnd(0, 15), ax_ = rnd(-300, 300), ay_ = rnd(-300, 300), bx = rnd(-300, 300), by = rnd(-300, 300);
    const int x[4] = {cx - ax_ - bx, cx + ax_ - bx, cx + ax_ + bx, cx - ax_ + bx}, y[4] = {cy - ay_ - by, cy + ay_ - by, cy + ay_ + by, cy - ay_ + by};
    for (int i = 0; i < 4; ++i) q->x[i] = x[i], q->y[i] = y[i];
    if (rnd(0, 1)) q->x[2] += rnd(-60, 60), q->y[2] += rnd(-60, 60);
}

static void test_copied(void)
{
    static uint16_t lut[256];
    static uint8_t  alpha[256], remap[256], back[65536];
    long            drawn = 0;
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)(0x100 + i * 251), back[lut[i]] = (uint8_t)i;
    dgx_screen_t *tex = dgx_vscreen_init(TW, TH, 8, DgxScreenRGB), *map = dgx_vscreen_init(TW + 3, TH + 1, 8, DgxScreenRGB);
    dgx_screen_t *wide = dgx_vscreen_init(SW, SH, 16, DgxScreenRGB), *eight = dgx_vscreen_init(SW, SH, 8, DgxScreenRGB);
    for (int round = 0; round < 3000; ++round) {
        for (int i = 0; i < TW * TH; ++i) dgx_set_pixel(tex, i % TW, i / TW, (uint32_t)rnd(1, 255));
        for (int i = 0; i < 256; ++i) alpha[i] = (uint8_t)(rnd(0, 3) ? rnd(128, 255) : rnd(0, 127)), remap[i] = (uint8_t)rnd(1, 255);
        for (int i = 0; i < (TW + 3) * (TH + 1); ++i) dgx_set_pixel(map, i % (TW + 3), i / (TW + 3), rnd(0, 2) ? 255 : 0);
        dgx_texture_quad_t q = {.texture = tex, .tx = rnd(0, 5), .ty = rnd(0, 5), .tw = rnd(1, TW - 5), .th = rnd(1, TH - 5)};
        random_quad(&q);
        const bool alphas = rnd(0, 1), remapped = rnd(0, 1), mapped = rnd(0, 2) == 0, keyed = rnd(0, 2) == 0, on_panel = rnd(0, 2) == 0;
        const int  key = rnd(1, 255);
        /* the reference: opacities only 0 and 255, a color a value */
        uint8_t hard[256];
        for (int i = 0; i < 256; ++i) hard[i] = keyed && i == key ? 0 : !alphas || alpha[i] >= 128 ? 255 : 0;
        dgx_texture_quad_t r = q;
        r.lut = lut, r.alpha = hard, r.alpha_map = mapped ? map : NULL;
        q.alpha = alphas ? alpha : NULL, q.remap = remapped ? remap : NULL, q.alpha_map = mapped ? map : NULL;
        /* what mixes is of no effect where values are copied, but for a soft edge, whole from half on */
        if (keyed) q.flags |= DGX_TEXTURE_KEY, q.key = (uint32_t)key;
        if (rnd(0, 1)) q.flags |= DGX_TEXTURE_BILINEAR;
        dgx_screen_t *scr = on_panel ? panel_screen() : eight;
        dgx_fill_rectangle(wide, 0, 0, SW, SH, 0);
        dgx_fill_rectangle(scr, 0, 0, SW, SH, 0);
        if (rnd(0, 2) == 0) {
            const int cx = rnd(0, 30), cy = rnd(0, 30), cw = rnd(1, SW - cx), ch = rnd(1, SH - cy);
            dgx_screen_clip(wide, cx, cy, cw, ch), dgx_screen_clip(scr, cx, cy, cw, ch);
        }
        const esp_err_t a = dgx_draw_texture_quad_with(wide, &r), b = dgx_draw_texture_quad_with(scr, &q);
        CHECK(a == b);
        dgx_screen_unclip(wide), dgx_screen_unclip(scr);
        dgx_screen_wait(scr);
        int wrong = 0;
        for (int i = 0; i < SW * SH; ++i) {
            const uint32_t c = dgx_get_pixel(wide, i % SW, i / SW), has = on_panel ? panel[i] : dgx_get_pixel(scr, i % SW, i / SW);
            const uint32_t v = !c ? 0u : remapped ? remap[back[c]] : back[c];
            wrong += has != v, drawn += c != 0;
        }
        CHECK(wrong == 0);
        if (wrong) {
            fprintf(stderr, "round %d: %d wrong; alphas %d remap %d map %d key %d panel %d flags %x\n", round, wrong, alphas, remapped, mapped, keyed, on_panel, (unsigned)q.flags);
            break;
        }
    }
    CHECK(drawn > 500000);
    dgx_screen_destroy(&tex), dgx_screen_destroy(&map), dgx_screen_destroy(&wide), dgx_screen_destroy(&eight);
}

static uint32_t cell_of(uint32_t c)
{
    return (c >> 12) << 8 | (c >> 7 & 15u) << 4 | (c >> 1 & 15u);
}

static void test_inverse(void)
{
    static uint16_t lut[256], screen_lut[256];
    static uint8_t  inverse[4096], alpha[256], remap[256];
    long            mixed = 0;
    dgx_screen_t *tex8 = dgx_vscreen_init(TW, TH, 8, DgxScreenRGB), *tex16 = dgx_vscreen_init(TW, TH, 16, DgxScreenRGB), *map = dgx_vscreen_init(TW, TH, 8, DgxScreenRGB);
    dgx_screen_t *wide = dgx_vscreen_init(SW, SH, 16, DgxScreenRGB), *eight = dgx_vscreen_init(SW, SH, 8, DgxScreenRGB);
    for (int round = 0; round < 1500; ++round) {
        const bool own = rnd(0, 1);
        for (int i = 0; i < 256; ++i) {
            screen_lut[i] = (uint16_t)rnd(0, 0xffff);
            lut[i]        = own ? (uint16_t)rnd(0, 0xffff) : screen_lut[i];
            alpha[i]      = (uint8_t)rnd(0, 255);
        }
        if (round % 50 == 0 || round < 4) dgx_lut_inverse(screen_lut, 256, inverse);
        else for (int i = 0; i < 4096; ++i) inverse[i] = (uint8_t)rnd(0, 255); /* any table: what is found in it is what is put */
        for (int i = 0; i < 256; ++i) remap[i] = inverse[cell_of(lut[i])];
        for (int i = 0; i < TW * TH; ++i) {
            dgx_set_pixel(tex8, i % TW, i / TW, (uint32_t)rnd(0, 255)), dgx_set_pixel(tex16, i % TW, i / TW, (uint32_t)rnd(0, 0xffff));
            dgx_set_pixel(map, i % TW, i / TW, (uint32_t)rnd(0, 255));
        }
        const bool indexed = rnd(0, 1);
        dgx_texture_quad_t q = {.texture = indexed ? tex8 : tex16, .tw = TW, .th = TH, .lut = indexed ? lut : NULL, .alpha = indexed && rnd(0, 1) ? alpha : NULL, .alpha_map = rnd(0, 2) ? NULL : map};
        random_quad(&q);
        q.flags = (rnd(0, 1) ? DGX_TEXTURE_SOFT : 0) | (rnd(0, 1) ? DGX_TEXTURE_BILINEAR : 0);
        if (!indexed && rnd(0, 2) == 0) q.flags |= DGX_TEXTURE_KEY, q.key = dgx_get_pixel(tex16, 3, 4);
        dgx_texture_quad_t r = q;
        uint8_t under[SW * SH];
        for (int i = 0; i < SW * SH; ++i) {
            under[i] = (uint8_t)rnd(0, 255);
            dgx_set_pixel(eight, i % SW, i / SW, under[i]), dgx_set_pixel(wide, i % SW, i / SW, screen_lut[under[i]]);
        }
        if (rnd(0, 3) == 0) {
            const int paper = rnd(0, 255);
            q.flags |= DGX_TEXTURE_PAPER, r.flags |= DGX_TEXTURE_PAPER, q.paper = (uint32_t)paper, r.paper = screen_lut[paper];
        }
        q.inverse = inverse, q.screen_lut = own || !indexed ? screen_lut : NULL;
        const bool remapped = indexed && own && rnd(0, 1);
        if (remapped) q.remap = remap;
        CHECK(dgx_draw_texture_quad_with(wide, &r) == dgx_draw_texture_quad_with(eight, &q));
        int wrong = 0;
        if (indexed && !(q.flags & (DGX_TEXTURE_SOFT | DGX_TEXTURE_BILINEAR)) && !q.alpha && !q.alpha_map) {
            /* nothing to mix: the values copied, as without the inverse table, or the colors brought back */
            dgx_texture_quad_t c = q;
            c.inverse = NULL, c.remap = own ? remap : NULL;
            dgx_screen_t *copy = dgx_vscreen_init(SW, SH, 8, DgxScreenRGB);
            for (int i = 0; i < SW * SH; ++i) dgx_set_pixel(copy, i % SW, i / SW, under[i]);
            dgx_draw_texture_quad_with(copy, &c);
            for (int i = 0; i < SW * SH; ++i) wrong += dgx_get_pixel(copy, i % SW, i / SW) != dgx_get_pixel(eight, i % SW, i / SW);
            CHECK(wrong == 0);
            dgx_screen_destroy(&copy);
        }
        for (int i = 0; i < SW * SH; ++i) {
            const uint32_t c = dgx_get_pixel(wide, i % SW, i / SW), has = dgx_get_pixel(eight, i % SW, i / SW);
            /* as it was, or the index of the color, or a texel copied */
            const bool as_it_was = c == screen_lut[under[i]] && has == under[i];
            const bool copied    = indexed && !own && !(q.flags & DGX_TEXTURE_BILINEAR) && lut[has] == c;
            wrong += !as_it_was && !copied && has != inverse[cell_of(c)];
            mixed += c != screen_lut[under[i]];
        }
        CHECK(wrong == 0);
        if (wrong) {
            fprintf(stderr, "round %d: %d wrong; indexed %d own %d flags %x\n", round, wrong, indexed, own, (unsigned)q.flags);
            break;
        }
    }
    CHECK(mixed > 300000);
    dgx_screen_destroy(&tex8), dgx_screen_destroy(&tex16), dgx_screen_destroy(&map), dgx_screen_destroy(&wide), dgx_screen_destroy(&eight);
}

/* the nearest color of the table, by its definition, and an exact color found as itself where it is one of 12 bits */
static void test_lut_inverse(void)
{
    static uint16_t lut[256];
    static uint8_t  inverse[4097];
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)rnd(0, 0xffff);
    inverse[4096] = 77;
    dgx_lut_inverse(lut, 200, inverse);
    CHECK(inverse[4096] == 77);
    for (int cell = 0; cell < 4096; cell += 7) {
        const int r = (cell >> 8) * 17, g = (cell >> 4 & 15) * 17, b = (cell & 15) * 17;
        long      least = -1;
        for (int i = 0; i < 200; ++i) {
            const int  dr = r - ((lut[i] >> 11) * 33 >> 2), dg = g - ((lut[i] >> 5 & 63) * 65 >> 4), db = b - ((lut[i] & 31) * 33 >> 2);
            const long d = 2L * dr * dr + 4L * dg * dg + 3L * db * db;
            if (least < 0 || d < least) least = d;
        }
        const uint16_t c = lut[inverse[cell]];
        const int      dr = r - ((c >> 11) * 33 >> 2), dg = g - ((c >> 5 & 63) * 65 >> 4), db = b - ((c & 31) * 33 >> 2);
        CHECK(inverse[cell] < 200 && 2L * dr * dr + 4L * dg * dg + 3L * db * db == least);
    }
}

static void test_ink(void)
{
    dgx_screen_t *tex = dgx_vscreen_init(4, 4, 8, DgxScreenRGB), *scr = dgx_vscreen_init(20, 20, 8, DgxScreenRGB);
    for (int i = 0; i < 16; ++i) dgx_set_pixel(tex, i % 4, i / 4, (uint32_t)(i % 4) * 60u);
    const int s = DGX_SUBPIXEL;
    /* at whole pixels: the texels one for one, whatever mixes */
    dgx_texture_quad_t q = {.x = {4 * s, 8 * s, 8 * s, 4 * s}, .y = {5 * s, 5 * s, 9 * s, 9 * s}, .texture = tex, .tw = 4, .th = 4, .flags = DGX_TEXTURE_INK | DGX_TEXTURE_SOFT};
    dgx_fill_rectangle(scr, 0, 0, 20, 20, 10);
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_OK);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 20; ++x) CHECK(dgx_get_pixel(scr, x, y) == (x >= 4 && x < 8 && y >= 5 && y < 9 ? (uint32_t)(x - 4) * 60u : 10u));
    /* half a pixel to the right, bilinear and soft: the mean of two inside, half of the edge texel over what is there at the ends */
    for (int i = 0; i < 4; ++i) q.x[i] += s / 2;
    q.flags |= DGX_TEXTURE_BILINEAR;
    dgx_fill_rectangle(scr, 0, 0, 20, 20, 10);
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_OK);
    CHECK(dgx_get_pixel(scr, 3, 6) == 10 && dgx_get_pixel(scr, 4, 6) == 5 && dgx_get_pixel(scr, 5, 6) == 30 && dgx_get_pixel(scr, 6, 6) == 90 && dgx_get_pixel(scr, 7, 6) == 150);
    CHECK(dgx_get_pixel(scr, 8, 6) == 95 && dgx_get_pixel(scr, 9, 6) == 10);
    /* the same over paper */
    q.flags |= DGX_TEXTURE_PAPER, q.paper = 100;
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_OK && dgx_get_pixel(scr, 4, 6) == 50 && dgx_get_pixel(scr, 8, 6) == 140);
    /* an opacity of half, and the value that is left out */
    uint8_t alpha[256];
    memset(alpha, 255, sizeof(alpha));
    alpha[120] = 128;
    q          = (dgx_texture_quad_t){.x = {4 * s, 8 * s, 8 * s, 4 * s}, .y = {5 * s, 5 * s, 9 * s, 9 * s}, .texture = tex, .tw = 4, .th = 4, .alpha = alpha, .key = 60, .flags = DGX_TEXTURE_INK | DGX_TEXTURE_KEY};
    dgx_fill_rectangle(scr, 0, 0, 20, 20, 10);
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_OK);
    CHECK(dgx_get_pixel(scr, 4, 6) == 0 && dgx_get_pixel(scr, 5, 6) == 10 && dgx_get_pixel(scr, 6, 6) == 65 && dgx_get_pixel(scr, 7, 6) == 180);
    CHECK(alpha[60] == 255); /* the program's table is as it was */
    /* a display that is not read: whole from half on */
    dgx_screen_t *lcd = panel_screen();
    dgx_fill_rectangle(lcd, 0, 0, SW, SH, 10);
    alpha[120] = 127, alpha[180] = 130;
    CHECK(dgx_draw_texture_quad_with(lcd, &q) == ESP_OK);
    dgx_screen_wait(lcd);
    CHECK(panel[4 + 6 * SW] == 0 && panel[5 + 6 * SW] == 10 && panel[7 + 6 * SW] == 180);
    /* a soft edge of copied values is whole from half on as well */
    q = (dgx_texture_quad_t){.x = {4 * s + 4, 8 * s + 4, 8 * s + 4, 4 * s + 4}, .y = {5 * s, 5 * s, 9 * s, 9 * s}, .texture = tex, .tw = 4, .th = 4, .flags = DGX_TEXTURE_SOFT};
    dgx_fill_rectangle(scr, 0, 0, 20, 20, 10);
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_OK);
    CHECK(dgx_get_pixel(scr, 4, 6) == 0 && dgx_get_pixel(scr, 7, 6) == 180 && dgx_get_pixel(scr, 8, 6) == 10);
    /* on the very half of a pixel it is whole */
    for (int i = 0; i < 4; ++i) q.x[i] += 4;
    dgx_fill_rectangle(scr, 0, 0, 20, 20, 10);
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_OK && dgx_get_pixel(scr, 4, 6) == 0);
    for (int i = 0; i < 4; ++i) q.x[i] -= 4;
    /* a mean between two whole values goes up */
    dgx_set_pixel(tex, 1, 1, 61);
    dgx_texture_quad_t m = {.x = {72, 136, 136, 72}, .y = {5 * s, 5 * s, 9 * s, 9 * s}, .texture = tex, .tw = 4, .th = 4, .flags = DGX_TEXTURE_INK | DGX_TEXTURE_BILINEAR};
    CHECK(dgx_draw_texture_quad_with(scr, &m) == ESP_OK && dgx_get_pixel(scr, 5, 6) == 31);
    dgx_set_pixel(tex, 1, 1, 60);
    /* what it does not take */
    dgx_screen_t *tex16 = dgx_vscreen_init(4, 4, 16, DgxScreenRGB), *gray = dgx_vscreen_init(20, 20, 4, DgxScreenRGB);
    static uint8_t inverse[4096];
    q.texture = tex16;
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_ERR_NOT_SUPPORTED);
    q.inverse = inverse;
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_OK); /* nothing to mix with: whole from half on */
    q.flags = DGX_TEXTURE_INK;
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_ERR_NOT_SUPPORTED);
    q.texture = tex, q.flags = 0;
    CHECK(dgx_draw_texture_quad_with(scr, &q) == ESP_ERR_INVALID_ARG); /* indices mixed in colors, and no colors */
    q.inverse = NULL;
    CHECK(dgx_draw_texture_quad_with(gray, &q) == ESP_ERR_NOT_SUPPORTED);
    dgx_screen_destroy(&tex), dgx_screen_destroy(&tex16), dgx_screen_destroy(&gray), dgx_screen_destroy(&scr);
}

int main(void)
{
    test_lut_inverse();
    test_ink();
    test_copied();
    test_inverse();
    CHECK_DONE();
}

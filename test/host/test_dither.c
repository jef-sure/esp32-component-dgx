/*
 * Dithered RGB565: a table of RGB888 put through dgx_vscreen8_rgb_to_screen16()
 * and dgx_draw_texture_quad_with(), and the gradients of the shapes.
 *
 * - The pixels of a transfer, over every flag it takes, are those of a model
 *   written here from the rule: an index map made by the transfer of indices,
 *   the color of each in parts of a step, the threshold of the place.
 * - Without the flag the pixels are those of a table of RGB565.
 * - The mean of 4 by 4 pixels of a color is that color.
 * - The same pixels into memory, through the window of a display, pixel by
 *   pixel and when there is no memory for the table of a call.
 * - A quad with a texel a pixel has the pixels of the copy, a bilinear one
 *   mixes colors, not indices, and a piece under a clip is that piece of the
 *   whole, for quads and for gradients.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "check.h"

#include "driver/gpio.h" /* the waits of the init table, for nothing on the host */
#include "drivers/dgx_lcd_init.c"
#include "drivers/panel.c"

#include "dgx_draw.h"
#include "dgx_lut.h"
#include "dgx_overlay.h"
#include "dgx_vscreen.h"
#include "vscreen/dgx_alpha_priv.h"

#define W 48
#define H 40

void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size);

/* the tables of 512 bytes and of 1 KB a call asks for are refused */
static bool   refuse;
static int    refused;

void *__wrap_malloc(size_t size)
{
    if (refuse && (size == 512 || size == 1024)) return ++refused, NULL;
    return __real_malloc(size);
}

static uint32_t seed = 4242;

static int rnd(int lo, int hi)
{
    seed = seed * 1664525u + 1013904223u;
    return lo + (int)((seed >> 8) % (uint32_t)(hi - lo + 1));
}

/* ---- a display behind a bus: a memory written through windows ---- */

static uint8_t  command, params[8], part[2];
static int      params_n, part_n;
static uint16_t sc, ec, sp, ep, column, page, glass[H][W];

static void bus_command(struct dgx_bus_protocols_t *bus, uint8_t value)
{
    (void)bus;
    command = value, params_n = 0, part_n = 0;
    if (value == 0x2C) column = sc, page = sp;
}

static void bus_data(struct dgx_bus_protocols_t *bus, const uint8_t *data, uint32_t bits)
{
    (void)bus;
    for (uint32_t i = 0; i < bits / 8; ++i) {
        if (command == 0x2C) {
            part[part_n++] = data[i];
            if (part_n == 2) {
                if (column < W && page < H) glass[page][column] = (uint16_t)(part[0] << 8 | part[1]);
                part_n = 0;
                if (++column > ec) column = sc, ++page;
            }
            continue;
        }
        if (params_n < (int)sizeof(params)) params[params_n] = data[i];
        const int n = ++params_n;
        if (command == 0x2A && n == 4) sc = (uint16_t)(params[0] << 8 | params[1]), ec = (uint16_t)(params[2] << 8 | params[3]);
        if (command == 0x2B && n == 4) sp = (uint16_t)(params[0] << 8 | params[1]), ep = (uint16_t)(params[2] << 8 | params[3]);
    }
}

static void bus_sync(struct dgx_bus_protocols_t *bus)
{
    (void)bus;
}

static const dgx_lcd_init_cmd_t no_init[] = {
    {0, 0, 0xff, 0, {0}}
};
static const dgx_panel_t small = {.name = "small", .width = W, .height = H, .colmod = {0, 0x55}, .init = no_init};

static uint8_t             bus_buffer[130];
static dgx_bus_protocols_t bus = {.bus_type = DGX_BUS_SPI, .write_command = bus_command, .write_data = bus_data, .write_data_async = bus_data,
                                  .sync_write = bus_sync, .buffer = bus_buffer, .buffer_len = sizeof(bus_buffer)};
static dgx_screen_t       *lcd;

/* ---- the model ---- */

static const int order[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

/* a color of 8 bits a channel as the pixel (x, y): red and blue in eighths of a step, green in quarters */
static uint16_t model(const uint8_t c[3], int x, int y)
{
    const int t = order[y & 3][x & 3];
    const int r = (int)floor(c[0] * 248.0 / 255 + 0.5), g = (int)floor(c[1] * 252.0 / 255 + 0.5), b = (int)floor(c[2] * 248.0 / 255 + 0.5);
    return (uint16_t)((r + (15 - t) / 2) / 8 << 11 | (g + t / 4) / 4 << 5 | (b + (15 - t) / 2) / 8);
}

static uint8_t       table[256][3];
static dgx_screen_t *card;

static void noise(dgx_screen_t *s)
{
    uint8_t *p = ((dgx_vscreen_t *)s)->v_array;
    for (int i = 0; i < s->width * s->height * s->color_bits / 8; ++i) p[i] = (uint8_t)rnd(0, 255);
}

static bool same(dgx_screen_t *a, dgx_screen_t *b)
{
    return !memcmp(((dgx_vscreen_t *)a)->v_array, ((dgx_vscreen_t *)b)->v_array, (size_t)(a->width * a->height * a->color_bits / 8));
}

/* the picture of the screen `from` on the glass is the same */
static bool on_glass(dgx_screen_t *from)
{
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (glass[y][x] != (uint16_t)dgx_get_pixel(from, x, y)) return false;
    return true;
}

static void to_glass(dgx_screen_t *from)
{
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) glass[y][x] = (uint16_t)dgx_get_pixel(from, x, y);
}

/* ---- transfers ---- */

static uint32_t flags_of(int round, bool dithered)
{
    static const uint32_t larger[] = {0, DGX_VSCREEN_SCALE(2), DGX_VSCREEN_SCALE(3), DGX_VSCREEN_SCALE(5), DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_SMOOTH,
                                      DGX_VSCREEN_SCALE(3) | DGX_VSCREEN_SMOOTH, DGX_VSCREEN_SCALE(4) | DGX_VSCREEN_SMOOTH_SFX, DGX_VSCREEN_SCALE(1.5)};
    uint32_t flags = round % 3 ? larger[rnd(0, dithered ? 6 : 7)] : 0u;
    if (rnd(0, 1)) flags |= DGX_VSCREEN_TRANSPARENT;
    if (!rnd(0, 2)) flags |= DGX_VSCREEN_ORIENTED(rnd(0, 7));
    if (!rnd(0, 2)) flags |= DGX_VSCREEN_ALPHA(rnd(0, 255));
    return flags;
}

static void test_transfers(void)
{
    static uint16_t itself[256];
    for (int i = 0; i < 256; ++i) itself[i] = (uint16_t)i;
    dgx_screen_t *places = dgx_vscreen_init(W, H, 16, DgxScreenRGB), *under = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    dgx_screen_t *want = dgx_vscreen_init(W, H, 16, DgxScreenRGB), *got = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    dgx_screen_t *layer = dgx_vscreen_init(20, 16, 8, DgxScreenRGB);
    static uint16_t layer_lut[256];
    for (int i = 0; i < 256; ++i) layer_lut[i] = (uint16_t)rnd(0, 0xffff);
    noise(layer);
    dgx_screen_t *layer2 = dgx_vscreen_clone(layer); /* a layer lies over one screen */
    int wrong = 0, wrong_glass = 0, wrong_err = 0;
    for (int round = 0; round < 4000; ++round) {
        const uint32_t flags = flags_of(round, true);
        const int      x = rnd(-20, W), y = rnd(-20, H), rx = rnd(-3, 20), ry = rnd(-3, 20), rw = rnd(1, 40), rh = rnd(1, 40);
        const bool     over = !rnd(0, 3);
        refuse = rnd(0, 1);
        /* which index goes where; 0xffff where none does */
        memset(((dgx_vscreen_t *)places)->v_array, 0xff, W * H * 2);
        dgx_vscreen8_region_to_screen16(places, x, y, card, rx, ry, rw, rh, itself, flags & 0x00ffffffu);
        noise(under);
        if (over) dgx_overlay_set(got, layer, 11, 9, layer_lut, 100), dgx_overlay_set(lcd, layer2, 11, 9, layer_lut, 100);
        const uint32_t weight = dgx_alpha_weight(flags);
        for (int j = 0; j < H; ++j) {
            for (int i = 0; i < W; ++i) {
                const uint16_t index = (uint16_t)dgx_get_pixel(places, i, j), below = (uint16_t)dgx_get_pixel(under, i, j);
                uint16_t       color = index == 0xffff ? below : model(table[index], i, j);
                if (index != 0xffff && weight < 32) color = dgx_alpha_mix16(below, color, weight);
                dgx_set_pixel(want, i, j, color);
            }
        }
        memcpy(((dgx_vscreen_t *)got)->v_array, ((dgx_vscreen_t *)under)->v_array, W * H * 2);
        wrong_err += dgx_vscreen8_rgb_region_to_screen16(got, x, y, card, rx, ry, rw, rh, table, flags | DGX_VSCREEN_DITHER) != ESP_OK;
        if (over) {
            /* the layer is mixed over what the picture puts, and over nothing else */
            for (int j = 0; j < H; ++j)
                for (int i = 0; i < W; ++i)
                    if (i >= 11 && i < 31 && j >= 9 && j < 25) dgx_set_pixel(got, i, j, dgx_get_pixel(want, i, j));
        }
        wrong += !same(want, got);
        /* a display that is not read has black under a translucent picture */
        to_glass(under);
        dgx_vscreen8_rgb_region_to_screen16(lcd, x, y, card, rx, ry, rw, rh, table, flags | DGX_VSCREEN_DITHER);
        int off = 0;
        for (int j = 0; j < H; ++j) {
            for (int i = 0; i < W; ++i) {
                if (over && i >= 11 && i < 31 && j >= 9 && j < 25) continue;
                const uint16_t index = (uint16_t)dgx_get_pixel(places, i, j), below = (uint16_t)dgx_get_pixel(under, i, j);
                uint16_t       color = index == 0xffff ? below : model(table[index], i, j);
                if (index != 0xffff && weight < 32) color = dgx_alpha_mix16(0, color, weight);
                off += glass[j][i] != color;
            }
        }
        wrong_glass += off != 0;
        if (over) dgx_overlay_clear(got), dgx_overlay_clear(lcd);
        refuse = false;
    }
    CHECK(wrong == 0 && wrong_glass == 0 && wrong_err == 0);
    CHECK(refused > 100);

    /* the layer over a dithered picture, in memory and on the glass: mixed with the pixels the picture has without it */
    noise(under);
    memcpy(((dgx_vscreen_t *)got)->v_array, ((dgx_vscreen_t *)under)->v_array, W * H * 2);
    dgx_vscreen8_rgb_to_screen16(want, 0, 0, card, table, DGX_VSCREEN_DITHER);
    dgx_overlay_set(got, layer, 11, 9, layer_lut, 100), dgx_overlay_set(lcd, layer2, 11, 9, layer_lut, 100);
    dgx_vscreen8_rgb_to_screen16(got, 0, 0, card, table, DGX_VSCREEN_DITHER);
    dgx_vscreen8_rgb_to_screen16(lcd, 0, 0, card, table, DGX_VSCREEN_DITHER);
    int off = 0, changed = 0;
    for (int j = 0; j < 32; ++j) {
        for (int i = 0; i < 40; ++i) {
            const uint16_t a = (uint16_t)dgx_get_pixel(want, i, j), b = (uint16_t)dgx_get_pixel(got, i, j);
            const bool     inside = i >= 11 && i < 31 && j >= 9 && j < 25;
            off += (!inside && a != b) || b != glass[j][i];
            changed += inside && a != b;
        }
    }
    CHECK(off == 0 && changed > 100);
    dgx_overlay_clear(got), dgx_overlay_clear(lcd);

    /* without the flag: the pixels of a table of RGB565, half again as large and a mask too */
    static uint16_t lut[256];
    dgx_lut_from_rgb(lut, 0, 256, table);
    wrong = 0;
    for (int round = 0; round < 3000; ++round) {
        uint32_t  flags = flags_of(round, false);
        const int x = rnd(-20, W), y = rnd(-20, H);
        if (!rnd(0, 5)) flags |= DGX_VSCREEN_MASK;
        const bool own = (flags & DGX_VSCREEN_MASK) || (flags & DGX_VSCREEN_SCALE_PART_);
        noise(want);
        memcpy(((dgx_vscreen_t *)got)->v_array, ((dgx_vscreen_t *)want)->v_array, W * H * 2);
        dgx_vscreen8_to_screen16(want, x, y, card, lut, flags);
        refuse = !own && rnd(0, 1);
        wrong += dgx_vscreen8_rgb_to_screen16(got, x, y, card, table, flags) != ESP_OK || !same(want, got);
        refuse = false;
    }
    CHECK(wrong == 0);

    /* a picture in pieces that start at any place is the whole, and one moved has the grain of the screen */
    dgx_vscreen8_rgb_to_screen16(want, 3, 2, card, table, DGX_VSCREEN_DITHER);
    memcpy(((dgx_vscreen_t *)got)->v_array, ((dgx_vscreen_t *)want)->v_array, W * H * 2);
    dgx_fill_rectangle(got, 3, 2, 40, 32, 0);
    for (int j = 0; j < 32; j += 7)
        for (int i = 0; i < 40; i += 9) dgx_vscreen8_rgb_region_to_screen16(got, 3 + i, 2 + j, card, i, j, 9, 7, table, DGX_VSCREEN_DITHER);
    CHECK(same(want, got));

    /* what does not go together, and the calls with no exact colors */
    CHECK(dgx_vscreen8_rgb_to_screen16(got, 0, 0, card, table, DGX_VSCREEN_DITHER | DGX_VSCREEN_SCALE(1.5)) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_vscreen8_rgb_to_screen16(got, 0, 0, card, table, DGX_VSCREEN_DITHER | DGX_VSCREEN_MASK) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_vscreen8_to_screen16(got, 0, 0, card, lut, DGX_VSCREEN_DITHER) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_vscreen_to_screen(got, 0, 0, want, DGX_VSCREEN_DITHER) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_vscreen8_rgb_to_screen16(got, 0, 0, card, table, DGX_VSCREEN_SCALE(1.25)) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_vscreen8_rgb_to_screen16(got, 0, 0, want, table, 0) == ESP_ERR_INVALID_ARG);
    CHECK(same(want, got));
    dgx_screen_destroy(&places), dgx_screen_destroy(&under), dgx_screen_destroy(&want), dgx_screen_destroy(&got), dgx_screen_destroy(&layer), dgx_screen_destroy(&layer2);
}

/* pixels read and set one by one: a screen in memory whose own reading call is hidden, by which it is known for one */
static dgx_screen_t *hidden;
static uint32_t (*hidden_get)(struct dgx_screen_t *, int, int);

static uint32_t get_hidden(struct dgx_screen_t *scr, int x, int y)
{
    return hidden_get(scr, x, y);
}

static void shape(dgx_screen_t *s, int kind, dgx_paint_t paint);

static void test_pixel_by_pixel(void)
{
    dgx_screen_t *want = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    hidden             = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    hidden_get         = hidden->get_pixel;
    noise(want);
    memcpy(((dgx_vscreen_t *)hidden)->v_array, ((dgx_vscreen_t *)want)->v_array, W * H * 2);
    hidden->get_pixel = get_hidden;
    CHECK(!dgx_vscreen_is_linear(hidden));
    for (int round = 0; round < 400; ++round) {
        const uint32_t flags = flags_of(round, true) | DGX_VSCREEN_DITHER;
        const int      x = rnd(-9, 20), y = rnd(-9, 20);
        dgx_vscreen8_rgb_to_screen16(want, x, y, card, table, flags);
        dgx_vscreen8_rgb_to_screen16(hidden, x, y, card, table, flags);
    }
    CHECK(same(want, hidden));
    /* the gradients too, down, across and aslant */
    for (int round = 0; round < 60; ++round) {
        const dgx_paint_t p = {.color  = (uint32_t)rnd(0, 0xffff),
                               .color2 = (uint32_t)rnd(0, 0xffff),
                               .gx     = {0, (int16_t)(round % 3 ? 700 : 0)},
                               .gy     = {0, (int16_t)(round % 3 != 1 ? 600 : 0)},
                               .flags  = DGX_PAINT_DITHER | DGX_PAINT_LINEAR | (round & 1 ? DGX_PAINT_SOFT : 0u)};
        shape(want, round & 3, p), shape(hidden, round & 3, p);
    }
    CHECK(same(want, hidden));
    hidden->get_pixel = hidden_get;
    dgx_screen_destroy(&want), dgx_screen_destroy(&hidden);
}

/* the mean of 4 by 4 pixels of a color, in parts of 255, is the color: within the half of an eighth or a quarter of a step it is rounded to */
static void test_mean(void)
{
    dgx_screen_t *one = dgx_vscreen_init(4, 4, 8, DgxScreenRGB), *out = dgx_vscreen_init(7, 6, 16, DgxScreenRGB);
    dgx_fill_rectangle(one, 0, 0, 4, 4, 9);
    static uint8_t rgb[256][3];
    double         most = 0;
    for (int k = 0; k < 256; ++k) {
        rgb[9][0] = (uint8_t)k, rgb[9][1] = (uint8_t)(k * 7), rgb[9][2] = (uint8_t)(255 - k);
        dgx_vscreen8_rgb_to_screen16(out, k % 4, k % 3, one, rgb, DGX_VSCREEN_DITHER);
        double sum[3] = {0};
        for (int j = 0; j < 4; ++j) {
            for (int i = 0; i < 4; ++i) {
                const uint32_t c = dgx_get_pixel(out, k % 4 + i, k % 3 + j);
                sum[0] += (c >> 11) * 255.0 / 31, sum[1] += (c >> 5 & 63) * 255.0 / 63, sum[2] += (c & 31) * 255.0 / 31;
            }
        }
        for (int i = 0; i < 3; ++i) most = fmax(most, fabs(sum[i] / 16 - rgb[9][i]));
    }
    CHECK(most < 0.52);
    /* white and black are whole */
    memset(rgb[9], 255, 3);
    dgx_vscreen8_rgb_to_screen16(out, 0, 0, one, rgb, DGX_VSCREEN_DITHER);
    int white = 0, black = 0;
    for (int i = 0; i < 16; ++i) white += dgx_get_pixel(out, i % 4, i / 4) == 0xffff;
    memset(rgb[9], 0, 3);
    dgx_vscreen8_rgb_to_screen16(out, 0, 0, one, rgb, DGX_VSCREEN_DITHER);
    for (int i = 0; i < 16; ++i) black += dgx_get_pixel(out, i % 4, i / 4) == 0;
    CHECK(white == 16 && black == 16);
    dgx_screen_destroy(&one), dgx_screen_destroy(&out);
}

/* ---- quads ---- */

static void random_quad(dgx_texture_quad_t *q, int kind)
{
    const int s = DGX_SUBPIXEL, x = rnd(-10, 20) * s, y = rnd(-10, 20) * s;
    if (kind == 0) {
        q->x[0] = q->x[3] = x, q->x[1] = q->x[2] = x + q->tw * s, q->y[0] = q->y[1] = y, q->y[2] = q->y[3] = y + q->th * s;
        return;
    }
    const int w = rnd(6, 40) * s, h = rnd(4, 34) * s;
    q->x[0] = x + rnd(0, 60), q->x[1] = x + w, q->x[2] = x + w - rnd(0, 60), q->x[3] = x;
    q->y[0] = y, q->y[1] = y + (kind == 2 ? rnd(0, 40) : 0), q->y[2] = y + h, q->y[3] = y + h - (kind == 2 ? rnd(0, 20) : 0);
    if (kind == 3) q->x[0] = x, q->x[2] = x + w;
}

static void test_quads(void)
{
    dgx_screen_t *a = dgx_vscreen_init(W, H, 16, DgxScreenRGB), *b = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    dgx_screen_t *map = dgx_vscreen_init(40, 32, 8, DgxScreenRGB);
    static uint8_t  alpha[256], holes[256];
    static uint16_t lut[256];
    dgx_lut_from_rgb(lut, 0, 256, table);
    for (int i = 0; i < 256; ++i) alpha[i] = (uint8_t)(rnd(0, 1) ? 255 : rnd(0, 255)), holes[i] = i % 5 ? 255 : 0;
    noise(map);
    int flat = 0, small_table = 0, clipped = 0, plain = 0, panel = 0, failed = 0;
    for (int round = 0; round < 6000; ++round) {
        dgx_texture_quad_t q = {.texture = card, .tx = rnd(0, 8), .ty = rnd(0, 8), .rgb = table, .paper = 0x1234};
        q.tw = rnd(1, 40 - q.tx), q.th = rnd(1, 32 - q.ty);
        q.alpha = (const uint8_t *[]){NULL, holes, alpha}[rnd(0, 2)];
        if (!rnd(0, 5)) q.alpha_map = map;
        q.flags = DGX_TEXTURE_DITHER | (rnd(0, 1) ? DGX_TEXTURE_BILINEAR : 0) | (rnd(0, 1) ? DGX_TEXTURE_SOFT : 0) | (rnd(0, 3) ? 0 : DGX_TEXTURE_PAPER);
        random_quad(&q, round & 3);
        noise(a);
        to_glass(a);
        memcpy(((dgx_vscreen_t *)b)->v_array, ((dgx_vscreen_t *)a)->v_array, W * H * 2);
        dgx_screen_t *before = dgx_vscreen_clone(a);
        failed += dgx_draw_texture_quad_with(a, &q) != ESP_OK;
        /* no memory for the table: the same pixels, one at a time */
        refuse = true;
        failed += dgx_draw_texture_quad_with(b, &q) != ESP_OK;
        refuse = false;
        small_table += !same(a, b);
        /* pieces under a clip */
        memcpy(((dgx_vscreen_t *)b)->v_array, ((dgx_vscreen_t *)before)->v_array, W * H * 2);
        for (int j = 0; j < H; j += 11) {
            for (int i = 0; i < W; i += 13) {
                dgx_screen_clip(b, i, j, 13, 11);
                dgx_draw_texture_quad_with(b, &q);
                dgx_screen_unclip(b);
            }
        }
        clipped += !same(a, b);
        /* a texel a pixel: what the copy puts, however the quad is asked for */
        if ((round & 3) == 0 && !q.alpha && !q.alpha_map) {
            memcpy(((dgx_vscreen_t *)b)->v_array, ((dgx_vscreen_t *)before)->v_array, W * H * 2);
            dgx_vscreen8_rgb_region_to_screen16(b, q.x[0] / DGX_SUBPIXEL, q.y[0] / DGX_SUBPIXEL, card, q.tx, q.ty, q.tw, q.th, table, DGX_VSCREEN_DITHER);
            flat += !same(a, b);
        }
        /* a display: with nothing to mix the pixels are those in memory */
        if (!q.alpha && !q.alpha_map && !(q.flags & DGX_TEXTURE_SOFT)) {
            dgx_draw_texture_quad_with(lcd, &q);
            panel += !on_glass(a);
        }
        /* without the flag: the pixels of a table of RGB565 */
        q.flags &= ~DGX_TEXTURE_DITHER;
        dgx_texture_quad_t r = q;
        r.rgb = NULL, r.lut = lut;
        memcpy(((dgx_vscreen_t *)b)->v_array, ((dgx_vscreen_t *)a)->v_array, W * H * 2);
        dgx_draw_texture_quad_with(a, &r);
        refuse = rnd(0, 1);
        failed += dgx_draw_texture_quad_with(b, &q) != ESP_OK;
        refuse = false;
        plain += !same(a, b);
        dgx_screen_destroy(&before);
    }
    CHECK(failed == 0);
    CHECK(small_table == 0);
    CHECK(clipped == 0);
    CHECK(flat == 0);
    CHECK(panel == 0);
    CHECK(plain == 0);

    /* turned and mirrored, which is not copied, with a texel in the centre of each pixel: the pixels of the turned copy */
    static const int8_t corners[4][4] = {{1, 0, 3, 2}, {3, 2, 1, 0}, {2, 3, 0, 1}, {0, 1, 2, 3}};
    for (int way = 0; way < 4; ++way) {
        const int          px4[4] = {32, 32 + 640, 32 + 640, 32}, py4[4] = {48, 48, 48 + 512, 48 + 512};
        dgx_texture_quad_t q = {.texture = card, .tw = 40, .th = 32, .rgb = table, .flags = DGX_TEXTURE_DITHER | DGX_TEXTURE_BILINEAR};
        for (int i = 0; i < 4; ++i) q.x[i] = px4[corners[way][i]], q.y[i] = py4[corners[way][i]];
        dgx_fill_rectangle(a, 0, 0, W, H, 0), dgx_fill_rectangle(b, 0, 0, W, H, 0);
        dgx_draw_texture_quad_with(a, &q);
        dgx_vscreen8_rgb_to_screen16(b, 2, 3, card, table, DGX_VSCREEN_DITHER | DGX_VSCREEN_ORIENTED(way == 0 ? 1 : way == 1 ? 2 : way == 2 ? 3 : 0));
        CHECK(same(a, b));
    }

    /* colors are mixed, not indices: between index 0, red, and index 2, blue, lies purple, whatever index 1 is */
    dgx_screen_t *two = dgx_vscreen_init(2, 1, 8, DgxScreenRGB);
    dgx_set_pixel(two, 1, 0, 2);
    static uint8_t colors[256][3] = {{200, 20, 0}, {0, 255, 0}, {0, 20, 200}};
    dgx_texture_quad_t m = {.x = {0, W * 16, W * 16, 0}, .y = {0, 0, H * 16, H * 16}, .texture = two, .tw = 2, .th = 1, .rgb = colors,
                            .flags = DGX_TEXTURE_DITHER | DGX_TEXTURE_BILINEAR};
    CHECK(dgx_draw_texture_quad_with(a, &m) == ESP_OK);
    double red = 0, green = 0, blue = 0;
    for (int j = 0; j < 40; ++j)
        for (int i = 22; i < 26; ++i) {
            const uint32_t c = dgx_get_pixel(a, i, j);
            red += (c >> 11) * 255.0 / 31 / 160, green += (c >> 5 & 63) * 255.0 / 63 / 160, blue += (c & 31) * 255.0 / 31 / 160;
        }
    CHECK(fabs(red - 100) < 1.5 && fabs(green - 20) < 1 && fabs(blue - 100) < 1.5);

    /* what the flag does not take */
    dgx_screen_t *eight = dgx_vscreen_init(W, H, 8, DgxScreenRGB);
    CHECK(dgx_draw_texture_quad_with(eight, &m) == ESP_ERR_INVALID_ARG);
    m.rgb = NULL, m.lut = lut;
    CHECK(dgx_draw_texture_quad_with(a, &m) == ESP_ERR_INVALID_ARG);
    m.lut = NULL, m.flags = 0;
    CHECK(dgx_draw_texture_quad_with(a, &m) == ESP_ERR_INVALID_ARG);
    m.texture = b, m.rgb = table, m.flags = DGX_TEXTURE_DITHER;
    CHECK(dgx_draw_texture_quad_with(a, &m) == ESP_ERR_INVALID_ARG);
    dgx_screen_destroy(&a), dgx_screen_destroy(&b), dgx_screen_destroy(&map), dgx_screen_destroy(&two), dgx_screen_destroy(&eight);
}

/* ---- gradients ---- */

static void shape(dgx_screen_t *s, int kind, dgx_paint_t paint)
{
    switch (kind) {
    case 0: {
        const dgx_round_rectangle_t r = {.x = 35, .y = 50, .w = 600, .h = 480, .paint = paint};
        dgx_fill_round_rectangle_with(s, &r);
        break;
    }
    case 1: {
        const dgx_round_rectangle_t r = {.x = 16, .y = 32, .w = 640, .h = 512, .r = 90, .paint = paint};
        dgx_fill_round_rectangle_with(s, &r);
        break;
    }
    case 2: {
        const dgx_ellipse_t e = {.x = 380, .y = 310, .rx = 300, .ry = 260, .paint = paint};
        dgx_fill_ellipse_with(s, &e);
        break;
    }
    default: {
        static const dgx_point_2d_t at[4] = {{20, 300}, {300, 30}, {500, 420}, {740, 100}};
        const dgx_polyline_t        l     = {.points = at, .count = 4, .width = 90, .paint = paint};
        dgx_draw_polyline_with(s, &l);
        break;
    }
    }
}

static void test_gradients(void)
{
    dgx_screen_t *a = dgx_vscreen_init(W, H, 16, DgxScreenRGB), *b = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    int           clipped = 0, panel = 0, ignored = 0;
    for (int round = 0; round < 3000; ++round) {
        dgx_paint_t p = {.color = (uint32_t)rnd(0, 0xffff), .color2 = (uint32_t)rnd(0, 0xffff), .paper = (uint32_t)rnd(0, 0xffff), .opacity = (uint8_t)rnd(0, 255)};
        p.flags = DGX_PAINT_DITHER | (rnd(0, 1) ? DGX_PAINT_SOFT : 0) | (rnd(0, 2) ? 0 : DGX_PAINT_PAPER) | (rnd(0, 2) ? 0 : DGX_PAINT_OPACITY) |
                  (rnd(0, 3) ? DGX_PAINT_LINEAR : DGX_PAINT_RADIAL);
        for (int i = 0; i < 2; ++i) p.gx[i] = (int16_t)rnd(-100, 800), p.gy[i] = (int16_t)rnd(-100, 700);
        const int way = rnd(0, 2);
        if (way == 0) p.gx[1] = p.gx[0]; /* straight down */
        if (way == 1) p.gy[1] = p.gy[0]; /* straight across */
        noise(a);
        to_glass(a);
        memcpy(((dgx_vscreen_t *)b)->v_array, ((dgx_vscreen_t *)a)->v_array, W * H * 2);
        shape(a, round & 3, p);
        for (int j = 0; j < H; j += 7) {
            for (int i = 0; i < W; i += 11) {
                dgx_screen_clip(b, i, j, 11, 7);
                shape(b, round & 3, p);
                dgx_screen_unclip(b);
            }
        }
        clipped += !same(a, b);
        if ((p.flags & DGX_PAINT_PAPER) || !(p.flags & (DGX_PAINT_SOFT | DGX_PAINT_OPACITY))) {
            shape(lcd, round & 3, p);
            panel += !on_glass(a);
        }
        /* paint of one color is as it was */
        noise(a);
        memcpy(((dgx_vscreen_t *)b)->v_array, ((dgx_vscreen_t *)a)->v_array, W * H * 2);
        p.flags &= ~(uint32_t)(DGX_PAINT_LINEAR | DGX_PAINT_RADIAL);
        shape(a, round & 3, p);
        p.flags &= ~DGX_PAINT_DITHER;
        shape(b, round & 3, p);
        ignored += !same(a, b);
    }
    CHECK(clipped == 0);
    CHECK(panel == 0);
    CHECK(ignored == 0);

    /* the mean of four rows of four is the color there: down, across and aslant */
    double most = 0;
    for (int way = 0; way < 3; ++way) {
        dgx_round_rectangle_t r = {.w = W * 16, .h = H * 16, .paint = {.color = 0x18E3, .color2 = 0x4A8A, .flags = DGX_PAINT_LINEAR | DGX_PAINT_DITHER}};
        r.paint.gx[1] = way == 0 ? 0 : W * 16, r.paint.gy[1] = way == 1 ? 0 : H * 16;
        dgx_fill_round_rectangle_with(a, &r);
        const double vx = r.paint.gx[1] / 16.0, vy = r.paint.gy[1] / 16.0;
        for (int y = 0; y < H; y += 4) {
            for (int x = 0; x < W; x += 4) {
                double sum[3] = {0}, want[3];
                for (int k = 0; k < 16; ++k) {
                    const uint32_t c = dgx_get_pixel(a, x + k % 4, y + k / 4);
                    sum[0] += (c >> 11) / 16.0, sum[1] += (c >> 5 & 63) / 16.0, sum[2] += (c & 31) / 16.0;
                }
                const double t = ((x + 2) * vx + (y + 2) * vy) / (vx * vx + vy * vy);
                want[0] = 3 + 6 * t, want[1] = 7 + 13 * t, want[2] = 3 + 7 * t;
                for (int i = 0; i < 3; ++i) most = fmax(most, fabs(sum[i] - want[i]));
            }
        }
    }
    /* of a step: without a dither it is off by half of one */
    CHECK(most < 0.32);

    /* the pixels of a screen of another depth are as without the flag */
    dgx_screen_t *c = dgx_vscreen_init(W, H, 24, DgxScreenRGB), *d = dgx_vscreen_init(W, H, 24, DgxScreenRGB);
    dgx_paint_t   p = {.color = 0x102030, .color2 = 0x405060, .gy = {0, 600}, .flags = DGX_PAINT_LINEAR | DGX_PAINT_SOFT};
    shape(c, 1, p);
    p.flags |= DGX_PAINT_DITHER;
    shape(d, 1, p);
    CHECK(same(c, d));
    dgx_screen_destroy(&a), dgx_screen_destroy(&b), dgx_screen_destroy(&c), dgx_screen_destroy(&d);
}

/* ---- tables ---- */

static void test_tables(void)
{
    static uint8_t  rgb[256][3], a[256][3], b[256][3];
    static uint16_t lut[256], want[256];
    int             wrong = 0;
    for (int round = 0; round < 1500; ++round) {
        const int      first = rnd(-30, 260), count = rnd(-2, 300);
        const uint32_t from = (uint32_t)rnd(0, 0xffffff), to = (uint32_t)rnd(0, 0xffffff);
        const uint8_t  t = (uint8_t)rnd(0, 255);
        for (int i = 0; i < 256; ++i)
            for (int k = 0; k < 3; ++k) rgb[i][k] = (uint8_t)rnd(0, 255), a[i][k] = (uint8_t)rnd(0, 255), b[i][k] = (uint8_t)rnd(0, 255);
        dgx_lut_from_rgb(want, 0, 256, rgb);
        switch (round % 3) {
        case 0:
            dgx_rgb_gradient(rgb, first, count, from, to), dgx_lut_gradient(want, first, count, from, to);
            break;
        case 1:
            dgx_rgb_mix(rgb, first, count > 256 ? 256 : count, a, b, t), dgx_lut_mix(want, first, count > 256 ? 256 : count, a, b, t);
            break;
        default:
            dgx_rgb_mix_color(rgb, first, count > 256 ? 256 : count, a, from, t), dgx_lut_mix_color(want, first, count > 256 ? 256 : count, a, from, t);
            break;
        }
        dgx_lut_from_rgb(lut, 0, 256, rgb);
        wrong += memcmp(lut, want, sizeof lut) != 0;
    }
    CHECK(wrong == 0);
    dgx_rgb_gradient(rgb, 0, 256, 0x102030, 0xf0e0d0);
    CHECK(rgb[0][0] == 0x10 && rgb[0][2] == 0x30 && rgb[255][0] == 0xf0 && rgb[255][2] == 0xd0);
}

int main(void)
{
    lcd  = dgx_panel_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, &small);
    card = dgx_vscreen_init(40, 32, 8, DgxScreenRGB);
    CHECK(lcd && card && !dgx_screen_is_readable(lcd));
    /* values near each other, holes among them, so that smoothing finds equal neighbours */
    for (int j = 0; j < 32; ++j)
        for (int i = 0; i < 40; ++i) dgx_set_pixel(card, i, j, rnd(0, 5) ? (uint32_t)((i / 3 + j / 2) * 9) & 255u : 0u);
    for (int i = 0; i < 256; ++i)
        for (int k = 0; k < 3; ++k) table[i][k] = (uint8_t)rnd(0, 255);
    test_tables();
    test_mean();
    test_transfers();
    test_pixel_by_pixel();
    test_quads();
    test_gradients();
    CHECK_DONE();
}

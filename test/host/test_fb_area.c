#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bus/dgx_fb_area_priv.h"
#include "check.h"
#include "dgx_draw.h"
#include "dgx_vscreen.h"
#include "scale_ref.h"

/*
 * A frame buffer written as a display behind a bus is: commands set a
 * window, then pixels follow, the high byte first. What lands in the frame
 * buffer is checked against a model that places every pixel on its own.
 */

#define FW 13 /* of the panel */
#define FH 7

static uint32_t seed = 2026;

static int rnd(int from, int to)
{
    seed = seed * 1664525u + 1013904223u;
    return from + (int)((seed >> 8) % (uint32_t)(to - from + 1));
}

static uint8_t fb[FW * FH * 3 + 8], model[FW * FH * 3 + 8];

/* the frame buffer keeps 16-bit pixels the high byte first, as for a video interface that exchanges them itself */
static bool high_first;

/* where the pixel (x, y) of the screen lies in the frame buffer */
static uint8_t *model_pixel(const dgx_fb_area_t *area, int x, int y)
{
    int px = area->swap_xy ? y : x, py = area->swap_xy ? x : y;
    if (area->mirror_x) px = FW - 1 - px;
    if (area->mirror_y) py = FH - 1 - py;
    return model + (py * FW + px) * area->pixel_bytes;
}

/* a color of the screen as the frame buffer holds it */
static void model_put(const dgx_fb_area_t *area, int x, int y, uint32_t color)
{
    uint8_t *p = model_pixel(area, x, y);
    if (area->pixel_bytes == 2) {
        if (area->swap_rb) color = (color & 0x07e0u) | (color >> 11) | ((color & 0x1fu) << 11);
        p[high_first ? 1 : 0] = (uint8_t)color;
        p[high_first ? 0 : 1] = (uint8_t)(color >> 8);
    } else {
        uint8_t r = (uint8_t)(color >> 16), g = (uint8_t)(color >> 8), b = (uint8_t)color;
        p[0] = area->swap_rb ? r : b;
        p[1] = g;
        p[2] = area->swap_rb ? b : r;
    }
}

/* a color as DGX keeps it in a buffer */
static uint8_t *buffer_put(uint8_t *lp, uint8_t pixel_bytes, uint32_t color)
{
    if (pixel_bytes == 3) *lp++ = (uint8_t)(color >> 16);
    *lp++ = (uint8_t)(color >> 8);
    *lp++ = (uint8_t)color;
    return lp;
}

/* the window, set the way dgx_screen_with_bus_set_area_window() does it */
static void set_window(dgx_fb_area_t *area, int left, int right, int top, int bottom, uint8_t memory_command)
{
    uint8_t columns[4] = {(uint8_t)(left >> 8), (uint8_t)left, (uint8_t)(right >> 8), (uint8_t)right};
    uint8_t rows[4]    = {(uint8_t)(top >> 8), (uint8_t)top, (uint8_t)(bottom >> 8), (uint8_t)bottom};
    CHECK(dgx_fb_area_command(area, DGX_FB_AREA_SET_COLUMNS));
    CHECK(dgx_fb_area_data(area, columns, 4));
    CHECK(dgx_fb_area_command(area, DGX_FB_AREA_SET_ROWS));
    CHECK(dgx_fb_area_data(area, rows, 4));
    CHECK(dgx_fb_area_command(area, memory_command));
}

static void test_windows(uint8_t pixel_bytes, bool swap_rb, bool mirror_x, bool mirror_y, bool swap_xy)
{
    dgx_fb_area_t area;
    memset(fb, 0xa5, sizeof(fb));
    memset(model, 0xa5, sizeof(model));
    dgx_fb_area_init(&area, fb + 4, FW, FH, pixel_bytes, swap_rb);
    dgx_fb_area_high_first(&area, high_first);
    dgx_fb_area_orientation(&area, mirror_x, mirror_y, swap_xy);
    int w = dgx_fb_area_width(&area), h = dgx_fb_area_height(&area);
    CHECK(w == (swap_xy ? FH : FW) && h == (swap_xy ? FW : FH));
    uint32_t color_mask = pixel_bytes == 2 ? 0xffffu : 0xffffffu;
    for (int round = 0; round < 200; ++round) {
        int left = rnd(0, w - 1), right = rnd(left, w - 1), top = rnd(0, h - 1), bottom = rnd(top, h - 1);
        int count = (right - left + 1) * (bottom - top + 1);
        uint8_t  data[FW * FH * 3];
        uint8_t *lp = data;
        memcpy(model, fb + 4, FW * FH * 3); /* the model goes on from what the frame buffer holds */
        uint32_t low = UINT32_MAX, high = 0;
        for (int y = top; y <= bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                uint32_t color = ((uint32_t)rnd(0, 0xffff) << 8 | (uint32_t)rnd(0, 0xff)) & color_mask;
                lp             = buffer_put(lp, pixel_bytes, color);
                model_put(&area, x, y, color);
                uint32_t at = (uint32_t)(model_pixel(&area, x, y) - model);
                if (at < low) low = at;
                if (at + pixel_bytes > high) high = at + pixel_bytes;
            }
        }
        /* sent in pieces of any length, as a draw buffer is */
        set_window(&area, left, right, top, bottom, DGX_FB_AREA_WRITE);
        for (int sent = 0; sent < count;) {
            int piece = rnd(1, count - sent);
            CHECK(dgx_fb_area_data(&area, data + sent * pixel_bytes, (uint32_t)piece * pixel_bytes));
            sent += piece;
        }
        CHECK(memcmp(fb + 4, model, FW * FH * 3) == 0);
        /* nothing outside the frame buffer is touched */
        CHECK(fb[0] == 0xa5 && fb[3] == 0xa5 && fb[4 + FW * FH * pixel_bytes] == 0xa5);
        /* after the last pixel of the window comes its first */
        CHECK(area.x == left && area.y == top);
        uint32_t from, length;
        CHECK(dgx_fb_area_take_dirty(&area, &from, &length));
        CHECK(from == low && from + length == high);
        CHECK(!dgx_fb_area_take_dirty(&area, &from, &length));
        /* written on past its end, two to three times its size: after the last pixel the first comes again, wherever a piece ends */
        static uint8_t again[FW * FH * 3 * 3];
        const int      width = right - left + 1, height = bottom - top + 1, total = count * 2 + rnd(0, count);
        lp                   = again;
        for (int i = 0; i < total; ++i) {
            uint32_t color = ((uint32_t)rnd(0, 0xffff) << 8 | (uint32_t)rnd(0, 0xff)) & color_mask;
            lp             = buffer_put(lp, pixel_bytes, color);
            model_put(&area, left + i % width, top + i / width % height, color);
        }
        set_window(&area, left, right, top, bottom, DGX_FB_AREA_WRITE);
        for (int sent = 0; sent < total;) {
            int piece = rnd(0, 2) ? rnd(1, total - sent) : rnd(1, 3);
            if (piece > total - sent) piece = total - sent;
            CHECK(dgx_fb_area_data(&area, again + sent * pixel_bytes, (uint32_t)piece * pixel_bytes));
            sent += piece;
        }
        CHECK(memcmp(fb + 4, model, FW * FH * 3) == 0);
        CHECK(fb[0] == 0xa5 && fb[3] == 0xa5 && fb[4 + FW * FH * pixel_bytes] == 0xa5);
        CHECK(area.x == left + total % width && area.y == top + total / width % height);
        dgx_fb_area_take_dirty(&area, &from, &length);
    }
}

/* a pixel and a rectangle put past the window: the same pixels as through it, and the window is left alone */
static void test_direct(uint8_t pixel_bytes, bool swap_rb, bool mirror_x, bool mirror_y, bool swap_xy)
{
    dgx_fb_area_t area;
    memset(fb, 0xa5, sizeof(fb));
    dgx_fb_area_init(&area, fb + 4, FW, FH, pixel_bytes, swap_rb);
    CHECK(area.plain_16 == (pixel_bytes == 2 && !swap_rb)); /* as the frame buffer is taken, before the order of its bytes is told */
    dgx_fb_area_high_first(&area, high_first);
    dgx_fb_area_orientation(&area, mirror_x, mirror_y, swap_xy);
    int      w = dgx_fb_area_width(&area), h = dgx_fb_area_height(&area);
    uint32_t color_mask = pixel_bytes == 2 ? 0xffffu : 0xffffffu;
    set_window(&area, 1, 3, 2, 4, DGX_FB_AREA_WRITE);
    uint32_t from, length;
    for (int round = 0; round < 200; ++round) {
        int      left = rnd(0, w - 1), right = rnd(left, w - 1), top = rnd(0, h - 1), bottom = rnd(top, h - 1);
        uint32_t color = ((uint32_t)rnd(0, 0xffff) << 8 | (uint32_t)rnd(0, 0xff)) & color_mask;
        memcpy(model, fb + 4, FW * FH * 3);
        uint32_t low = UINT32_MAX, high = 0;
        for (int y = top; y <= bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                model_put(&area, x, y, color);
                uint32_t at = (uint32_t)(model_pixel(&area, x, y) - model);
                if (at < low) low = at;
                if (at + pixel_bytes > high) high = at + pixel_bytes;
            }
        }
        if (round & 1) {
            dgx_fb_area_fill(&area, (uint16_t)left, (uint16_t)top, (uint16_t)(right - left + 1), (uint16_t)(bottom - top + 1), color);
        } else {
            /* the same rectangle pixel by pixel, every other time in place where the frame buffer takes a color as it comes */
            CHECK(area.plain_16 == (pixel_bytes == 2 && !swap_rb && !high_first));
            for (int y = top; y <= bottom; ++y) {
                for (int x = left; x <= right; ++x) {
                    if (area.plain_16 && (round & 2)) dgx_fb_area_set_pixel_16(&area, (uint32_t)x, (uint32_t)y, color);
                    else dgx_fb_area_set_pixel(&area, (uint16_t)x, (uint16_t)y, color);
                }
            }
        }
        CHECK(memcmp(fb + 4, model, FW * FH * 3) == 0);
        CHECK(fb[0] == 0xa5 && fb[3] == 0xa5 && fb[4 + FW * FH * pixel_bytes] == 0xa5);
        CHECK(dgx_fb_area_take_dirty(&area, &from, &length));
        CHECK(from == low && from + length == high);
        CHECK(dgx_fb_area_get_pixel(&area, (uint16_t)left, (uint16_t)top) == color);
        CHECK(dgx_fb_area_get_pixel(&area, (uint16_t)right, (uint16_t)bottom) == color);
        CHECK(area.left == 1 && area.right == 3 && area.top == 2 && area.bottom == 4 && area.x == 1 && area.y == 2);
        /* where the rectangle lies on the panel: the bounds of where its pixels went */
        uint16_t x0, y0, x1, y1;
        int      px0 = FW, py0 = FH, px1 = -1, py1 = -1;
        for (int y = top; y <= bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                int at = (int)(model_pixel(&area, x, y) - model) / pixel_bytes, px = at % FW, py = at / FW;
                if (px < px0) px0 = px;
                if (px > px1) px1 = px;
                if (py < py0) py0 = py;
                if (py > py1) py1 = py;
            }
        }
        dgx_fb_area_to_panel(&area, left, right, top, bottom, &x0, &y0, &x1, &y1);
        CHECK(x0 == px0 && y0 == py0 && x1 == px1 && y1 == py1);
        /* and one pixel of it */
        int at = (int)(model_pixel(&area, right, top) - model) / pixel_bytes;
        dgx_fb_area_point_to_panel(&area, right, top, &x0, &y0);
        CHECK(x0 == at % FW && y0 == at / FW);
    }
    CHECK(!dgx_fb_area_take_dirty(&area, &from, &length));
}

/*
 * Long rows of 16-bit pixels are moved by words. Every way the buffer and the
 * frame buffer can lie against the boundaries of a word, lengths around the
 * one words start from, buffers at odd addresses too, the screen mirrored.
 */
#define LW 83
#define LH 4
/* a rectangle moved to another place of the screen: every pixel of it is where it was that far away, the rest is as it was */
static void test_move(uint8_t pixel_bytes, bool swap_rb, bool mirror_x, bool mirror_y, bool swap_xy)
{
    static uint32_t before[FW > FH ? FW : FH][FW > FH ? FW : FH];
    dgx_fb_area_t   area;
    memset(fb, 0xa5, sizeof(fb));
    dgx_fb_area_init(&area, fb + 4, FW, FH, pixel_bytes, swap_rb);
    dgx_fb_area_high_first(&area, high_first);
    dgx_fb_area_orientation(&area, mirror_x, mirror_y, swap_xy);
    const int w = dgx_fb_area_width(&area), h = dgx_fb_area_height(&area);
    uint32_t  from, length;
    for (int round = 0; round < 300; ++round) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                dgx_fb_area_set_pixel(&area, (uint16_t)x, (uint16_t)y, ((uint32_t)rnd(0, 0xffff) << 8 | (uint32_t)rnd(0, 0xff)) & (pixel_bytes == 2 ? 0xffffu : 0xffffffu));
                before[y][x] = dgx_fb_area_get_pixel(&area, (uint16_t)x, (uint16_t)y);
            }
        }
        dgx_fb_area_take_dirty(&area, &from, &length);
        const int width = rnd(1, w), height = rnd(1, h), x = rnd(0, w - width), y = rnd(0, h - height);
        const int to_x = rnd(0, w - width), to_y = rnd(0, h - height);
        dgx_fb_area_move(&area, (uint16_t)x, (uint16_t)y, (uint16_t)width, (uint16_t)height, (uint16_t)to_x, (uint16_t)to_y);
        int      wrong = 0;
        uint32_t low = UINT32_MAX, high = 0;
        for (int j = 0; j < h; ++j) {
            for (int i = 0; i < w; ++i) {
                const bool moved = i >= to_x && i < to_x + width && j >= to_y && j < to_y + height;
                wrong += dgx_fb_area_get_pixel(&area, (uint16_t)i, (uint16_t)j) != (moved ? before[j - to_y + y][i - to_x + x] : before[j][i]);
                if (moved) {
                    /* the place of the pixel in the frame buffer, to tell what was written */
                    memcpy(model, fb + 4, FW * FH * 3);
                    const uint32_t at = (uint32_t)(model_pixel(&area, i, j) - model);
                    if (at < low) low = at;
                    if (at + pixel_bytes > high) high = at + pixel_bytes;
                }
            }
        }
        CHECK(wrong == 0);
        CHECK(fb[0] == 0xa5 && fb[3] == 0xa5 && fb[4 + FW * FH * pixel_bytes] == 0xa5);
        if (x == to_x && y == to_y) {
            CHECK(!dgx_fb_area_take_dirty(&area, &from, &length));
        } else {
            CHECK(dgx_fb_area_take_dirty(&area, &from, &length));
            CHECK(from == low && from + length == high);
        }
    }
}

/* rows of a picture put at once: the same as pixel after pixel, and nothing past them */
static void test_put_rows(bool mirror_x, bool mirror_y, bool swap_xy, int bytes, bool high_first)
{
    static uint8_t picture[81 * 80 * 3], big[70 * 45 * 3 + 8], want[70 * 45 * 3 + 8];
    dgx_fb_area_t  area, one;
    dgx_fb_area_init(&area, big + 4, 70, 45, (uint8_t)bytes, false);
    dgx_fb_area_high_first(&area, high_first);
    dgx_fb_area_orientation(&area, mirror_x, mirror_y, swap_xy);
    one    = area;
    one.fb = want + 4;
    const int w = dgx_fb_area_width(&area), h = dgx_fb_area_height(&area);
    for (int round = 0; round < 300; ++round) {
        for (size_t i = 0; i < sizeof(big); ++i) big[i] = want[i] = (uint8_t)rnd(0, 255);
        for (size_t i = 0; i < sizeof(picture); ++i) picture[i] = (uint8_t)rnd(0, 255);
        const int      width = rnd(1, w), height = rnd(1, h), x = rnd(0, w - width), y = rnd(0, h - height), pitch = rnd(width, 80);
        const uint8_t *rows = picture + rnd(0, 1) * bytes;
        for (int j = 0; j < height; ++j)
            for (int i = 0; i < width; ++i) {
                const uint8_t *from = rows + (j * pitch + i) * bytes;
                dgx_fb_area_set_pixel(&one, (uint16_t)(x + i), (uint16_t)(y + j),
                                      bytes == 2 ? (uint32_t)from[0] << 8 | from[1] : (uint32_t)from[0] << 16 | (uint32_t)from[1] << 8 | from[2]);
            }
        dgx_fb_area_put_rows(&area, (uint16_t)x, (uint16_t)y, (uint16_t)width, (uint16_t)height, rows, (uint32_t)(pitch * bytes));
        CHECK(!memcmp(big, want, sizeof(big)));
    }
}

static void test_long_rows(void)
{
    static _Alignas(8) uint8_t long_fb[LW * LH * 2 + 32], long_model[LW * LH * 2 + 32], pixels[LW * LH * 2 + 32];
    for (int mirror = 0; mirror < 2; ++mirror) {
        for (int fb_at = 0; fb_at < 4; ++fb_at) {
            for (int data_at = 0; data_at < 4; ++data_at) {
                dgx_fb_area_t area;
                memset(long_fb, 0xa5, sizeof(long_fb));
                dgx_fb_area_init(&area, long_fb + 8 + fb_at, LW, LH, 2, false);
                dgx_fb_area_orientation(&area, mirror, false, false);
                for (int round = 0; round < 300; ++round) {
                    int left = rnd(0, LW - 1), right = rnd(left, LW - 1), top = rnd(0, LH - 1), bottom = rnd(top, LH - 1);
                    int count = (right - left + 1) * (bottom - top + 1);
                    uint8_t *data = pixels + 8 + data_at, *lp = data;
                    memcpy(long_model, long_fb, sizeof(long_fb));
                    for (int y = top; y <= bottom; ++y) {
                        for (int x = left; x <= right; ++x) {
                            uint32_t color = (uint32_t)rnd(0, 0xffff);
                            lp[0] = (uint8_t)(color >> 8), lp[1] = (uint8_t)color, lp += 2;
                            int      px = mirror ? LW - 1 - x : x;
                            uint8_t *p  = long_model + 8 + fb_at + (y * LW + px) * 2;
                            p[0] = (uint8_t)color, p[1] = (uint8_t)(color >> 8);
                        }
                    }
                    set_window(&area, left, right, top, bottom, DGX_FB_AREA_WRITE);
                    for (int sent = 0; sent < count;) {
                        int piece = rnd(1, count - sent);
                        CHECK(dgx_fb_area_data(&area, data + sent * 2, (uint32_t)piece * 2));
                        sent += piece;
                    }
                    if (memcmp(long_fb, long_model, sizeof(long_fb)) != 0) {
                        fprintf(stderr, "long rows: frame buffer at +%d, buffer at +%d, mirror %d, window %d..%d x %d..%d differ\n", fb_at, data_at,
                                mirror, left, right, top, bottom);
                        ++check_failures;
                        memcpy(long_fb, long_model, sizeof(long_fb));
                    }
                }
            }
        }
    }
}

/*
 * Rows of the panel made from indices through a table: every index a square of `scale` pixels, or the
 * picture smoothed by Scale2x, Scale3x or their SFX kin, the picture turned on the screen in any of
 * its eight ways and the screen on the panel in any of its eight. Copied into the frame buffer as they
 * come, by bands of any height, they give the pixels of the screen the model puts one by one, from the
 * point-at-a-time shaders of scale_ref.h, and nothing outside the rectangle changes.
 */
#define IW 9 /* of the picture of indices */
#define IH 6

/* the point (u, v) of the picture made larger, `wide` by `high`, before it is turned, that its turned point (tx, ty) is */
static void unturned(unsigned turn, int wide, int high, int tx, int ty, int *u, int *v)
{
    if (!(turn & 4u)) {
        *u = turn & 1u ? wide - 1 - tx : tx;
        *v = turn & 2u ? high - 1 - ty : ty;
    } else {
        *u = turn & 1u ? wide - 1 - ty : ty;
        *v = turn & 2u ? high - 1 - tx : tx;
    }
}

static void test_pictures(bool mirror_x, bool mirror_y, bool swap_xy)
{
    static const uint8_t bus_smooth[3] = {0, DGX_BUS_SMOOTH, DGX_BUS_SMOOTH_SFX};
    static const int     ref_smooth_of[3] = {REF_BLOCKS, REF_SMOOTH, REF_SFX};
    static uint16_t      table[256];
    static uint32_t      values[IW * IH];
    static uint8_t       ink[IW * IH], band[FW * FH * 2];
    for (int i = 0; i < 256; ++i) table[i] = (uint16_t)rnd(0, 0xffff);
    dgx_fb_area_t area;
    dgx_fb_area_init(&area, fb, FW, FH, 2, false);
    dgx_fb_area_orientation(&area, mirror_x, mirror_y, swap_xy);
    const int           sw = dgx_fb_area_width(&area), sh = dgx_fb_area_height(&area);
    const ref_picture_t ref = {values, IW, IH};
    for (int round = 0; round < 1600; ++round) {
        if (round % 40 == 0) {
            /* many indices for squares, few for smoothing to find equal neighbours */
            const int kinds = round % 80 ? 3 : 256;
            for (int i = 0; i < IW * IH; ++i) ink[i] = (uint8_t)(values[i] = (uint32_t)rnd(0, kinds - 1));
        }
        const int      kind = round % 3, scale = kind ? rnd(2, 4) : rnd(1, 5);
        const unsigned turn = (unsigned)(round / 3) % 8u;
        const int      wide = scale * IW, high = scale * IH, tw = turn & 4u ? high : wide, th = turn & 4u ? wide : high;
        /* the rectangle no larger than the turned picture covers, and where in it it starts */
        const int left = rnd(0, sw - 1), top = rnd(0, sh - 1);
        const int width = rnd(1, sw - left < tw ? sw - left : tw), height = rnd(1, sh - top < th ? sh - top : th);
        const int px = rnd(0, tw - width), py = rnd(0, th - height);
        for (int i = 0; i < FW * FH * 2; ++i) fb[i] = model[i] = (uint8_t)rnd(0, 255);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int u, v;
                unturned(turn, wide, high, px + x, py + y, &u, &v);
                model_put(&area, left + x, top + y, table[ref_larger(&ref, scale, ref_smooth_of[kind], u, v)]);
            }
        }
        uint16_t x0, y0, x1, y1;
        dgx_fb_area_to_panel(&area, left, left + width - 1, top, top + height - 1, &x0, &y0, &x1, &y1);
        const int               columns = x1 - x0 + 1, rows = y1 - y0 + 1;
        const dgx_bus_indexed_t picture = {.pixels = ink, .pitch = IW, .width = IW, .height = IH, .x = (uint32_t)px, .y = (uint32_t)py,
                                           .scale = (uint8_t)scale, .smooth = bus_smooth[kind], .orientation = (uint8_t)turn, .lut = table};
        uint8_t          *scratch = malloc(dgx_fb_area_indexed_scratch(&picture, (uint32_t)columns));
        dgx_scale_lines_t lines;
        dgx_fb_area_indexed_lines(&area, &lines, (uint16_t)left, (uint16_t)top, (uint16_t)width, (uint16_t)height, &picture, scratch);
        for (int r = 0; r < rows;) {
            const int n = rnd(1, rows - r);
            dgx_fb_area_indexed_rows(&area, band, (uint16_t)left, (uint16_t)top, (uint16_t)width, (uint16_t)height, &picture, (uint16_t)r,
                                     (uint16_t)n, kind ? &lines : NULL);
            for (int i = 0; i < n; ++i) memcpy(fb + ((y0 + r + i) * FW + x0) * 2, band + i * columns * 2, (size_t)columns * 2);
            r += n;
        }
        free(scratch);
        if (memcmp(fb, model, FW * FH * 2) != 0) {
            fprintf(stderr, "picture rows: screen mirror %d %d swap %d, picture turned %u, %dx%d at %d,%d from %d,%d, scale %d smooth %d differ\n",
                    mirror_x, mirror_y, swap_xy, turn, width, height, left, top, px, py, scale, kind);
            ++check_failures;
        }
        if (kind) continue;
        /* the same squares from colors of 16 bits, kept the high byte first: the same rows */
        static uint8_t colors[IW * IH * 2];
        for (int i = 0; i < IW * IH; ++i) colors[2 * i] = (uint8_t)(table[ink[i]] >> 8), colors[2 * i + 1] = (uint8_t)table[ink[i]];
        const dgx_bus_indexed_t wide_picture = {.pixels = colors, .bytes = 2, .pitch = IW * 2, .width = IW, .height = IH, .x = (uint32_t)px,
                                                .y = (uint32_t)py, .scale = (uint8_t)scale, .orientation = (uint8_t)turn};
        /* the frame buffer as the model has it, the rectangle spoilt: the rows must put it right again */
        memcpy(fb, model, FW * FH * 2);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) fb[(y * FW + x) * 2] ^= 0xff;
        for (int r = 0; r < rows;) {
            const int n = rnd(1, rows - r);
            dgx_fb_area_indexed_rows(&area, band, (uint16_t)left, (uint16_t)top, (uint16_t)width, (uint16_t)height, &wide_picture, (uint16_t)r,
                                     (uint16_t)n, NULL);
            for (int i = 0; i < n; ++i) memcpy(fb + ((y0 + r + i) * FW + x0) * 2, band + i * columns * 2, (size_t)columns * 2);
            r += n;
        }
        if (memcmp(fb, model, FW * FH * 2) != 0) {
            fprintf(stderr, "rows of 16-bit colors: screen mirror %d %d swap %d, picture turned %u, %dx%d at %d,%d from %d,%d, scale %d differ\n",
                    mirror_x, mirror_y, swap_xy, turn, width, height, left, top, px, py, scale);
            ++check_failures;
        }
        if (scale != 1) continue;
        /* the same by blocks of the picture, each turned and mirrored as hardware that turns a block would, the bytes of a pixel exchanged */
        memcpy(fb, model, FW * FH * 2);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) fb[(y * FW + x) * 2] ^= 0xff;
        for (int r = 0; r < rows;) {
            const int           n = rnd(1, rows - r);
            dgx_fb_area_block_t b;
            dgx_fb_area_picture_block(&area, (uint16_t)left, (uint16_t)top, (uint16_t)width, (uint16_t)height, &wide_picture, (uint16_t)r,
                                      (uint16_t)n, &b);
            CHECK(b.u + b.w <= IW && b.v + b.h <= IH);
            const int tw_b = b.quarters ? b.h : b.w, th_b = b.quarters ? b.w : b.h;
            CHECK(tw_b == columns && th_b == n && b.x0 == x0 && b.y0 == y0 + r);
            for (int j = 0; j < b.h; ++j) {
                for (int i = 0; i < b.w; ++i) {
                    /* a quarter counter-clockwise: the column i goes to the row w - 1 - i, the row j to the column j */
                    int X = b.quarters ? j : i, Y = b.quarters ? b.w - 1 - i : j;
                    if (b.mirror_x) X = tw_b - 1 - X;
                    if (b.mirror_y) Y = th_b - 1 - Y;
                    const uint8_t *c  = colors + ((b.v + j) * IW + b.u + i) * 2;
                    uint8_t       *to = fb + ((b.y0 + Y) * FW + b.x0 + X) * 2;
                    to[0] = c[1], to[1] = c[0];
                }
            }
            r += n;
        }
        if (memcmp(fb, model, FW * FH * 2) != 0) {
            fprintf(stderr, "turned blocks: screen mirror %d %d swap %d, picture turned %u, %dx%d at %d,%d from %d,%d differ\n", mirror_x,
                    mirror_y, swap_xy, turn, width, height, left, top, px, py);
            ++check_failures;
        }
    }
}

/* a window larger than the screen is cut, a command of the display is left to it */
static void test_bounds(void)
{
    dgx_fb_area_t area;
    memset(fb, 0, sizeof(fb));
    dgx_fb_area_init(&area, fb, FW, FH, 2, false);
    set_window(&area, 5, 500, 3, 400, DGX_FB_AREA_WRITE);
    CHECK(area.left == 5 && area.right == FW - 1 && area.top == 3 && area.bottom == FH - 1);
    set_window(&area, 9, 2, 6, 1, DGX_FB_AREA_WRITE);
    CHECK(area.left == 2 && area.right == 9 && area.top == 1 && area.bottom == 6);
    uint8_t one[2] = {0x12, 0x34};
    CHECK(dgx_fb_area_data(&area, one, 2));
    CHECK(fb[(1 * FW + 2) * 2] == 0x34 && fb[(1 * FW + 2) * 2 + 1] == 0x12);
    /* the rest of a pixel cut short is dropped */
    CHECK(dgx_fb_area_data(&area, one, 1));
    CHECK(area.x == 3 && area.y == 1);
    /* writing goes on where it stopped */
    CHECK(dgx_fb_area_command(&area, DGX_FB_AREA_WRITE_CONTINUE));
    CHECK(dgx_fb_area_data(&area, one, 2));
    CHECK(fb[(1 * FW + 3) * 2] == 0x34 && area.x == 4);
    CHECK(!dgx_fb_area_command(&area, 0x11));
    CHECK(!dgx_fb_area_data(&area, one, 2));
    CHECK(area.x == 4);
}

/*
 * The turn dgx_output_orientation_make() gives for the way the screen lies
 * on the panel is the turn of a transfer that puts the screen onto the
 * panel, and the three functions that go back give the way again.
 */
static void test_orientation_make(void)
{
    for (int bits = 0; bits < 8; ++bits) {
        const bool                     mirror_x = bits & 4, mirror_y = bits & 2, swap_xy = bits & 1;
        const dgx_orientation_t        xdir = mirror_x ? DgxScreenRightLeft : DgxScreenLeftRight;
        const dgx_orientation_t        ydir = mirror_y ? DgxScreenBottomTop : DgxScreenTopBottom;
        const dgx_output_orientation_t o    = dgx_output_orientation_make(xdir, ydir, swap_xy);
        CHECK(dgx_output_orientation_xdir(o) == xdir && dgx_output_orientation_ydir(o) == ydir && dgx_output_orientation_swap_xy(o) == swap_xy);
        dgx_fb_area_t area;
        dgx_fb_area_init(&area, fb, FW, FH, 2, false);
        dgx_fb_area_orientation(&area, mirror_x, mirror_y, swap_xy);
        /* the screen, every pixel told by its value, turned onto a picture of the panel */
        const int     w = dgx_fb_area_width(&area), h = dgx_fb_area_height(&area);
        dgx_screen_t *screen = dgx_vscreen_init(w, h, 16, DgxScreenRGB), *panel = dgx_vscreen_init(FW, FH, 16, DgxScreenRGB);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x)
                dgx_set_pixel(screen, x, y, (uint32_t)(y * w + x + 1));
        }
        dgx_vscreen_to_screen(panel, 0, 0, screen, DGX_VSCREEN_ORIENTED(o));
        int wrong = 0;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const ptrdiff_t at = (model_pixel(&area, x, y) - model) / 2;
                wrong += dgx_get_pixel(panel, (int)(at % FW), (int)(at / FW)) != (uint32_t)(y * w + x + 1);
            }
        }
        if (wrong) {
            fprintf(stderr, "mirror_x %d, mirror_y %d, swap_xy %d: turn %d puts %d pixels elsewhere\n", mirror_x, mirror_y, swap_xy, o, wrong);
            ++check_failures;
        }
        dgx_screen_destroy(&panel);
        dgx_screen_destroy(&screen);
    }
}

/*
 * A rectangle narrower than a line of a cache and some rows long counted by
 * the rows of its band it adds: dgx_fb_area_count_rows(). A panel whose rows
 * are a whole number of lines long, in a frame buffer that starts at a line.
 * What a write changed is found by comparing the frame buffer with what it
 * was: the lines those bytes lie in are the lines written.
 */
#define COUNT_ROWS 8u /* DGX_FB_AREA_COUNT_ROWS as the Makefile gives it to fb_area.c: a strip of fewer rows of the panel is counted as before */
#define CW 128 /* of the panel: rows of 256 and of 384 bytes */
#define CH 80
#define LINE 64u

static uint8_t            rows_memory[CW * CH * 3 + 2 * LINE];
static uint8_t            rows_seen[sizeof(rows_memory) / LINE + 2]; /* the lines written since the range was last taken */
static dgx_fb_area_rows_t rows_bands[CW * 3 / LINE];

/* the lines changed by one write, added to those seen; the frame buffer is made ready for the next */
static void rows_changed(uint8_t *frame, size_t bytes)
{
    for (size_t i = 0; i < bytes; ++i) {
        if (frame[i]) rows_seen[i / LINE] = 1;
    }
    memset(frame, 0, bytes);
}

static uint32_t rows_lines(void)
{
    uint32_t n = 0;
    for (size_t i = 0; i < sizeof(rows_seen); ++i) n += rows_seen[i];
    return n;
}

static void test_rows(uint8_t pixel_bytes, bool mirror_x, bool mirror_y, bool swap_xy)
{
    dgx_fb_area_t area;
    uint8_t      *frame = rows_memory + (LINE - (uintptr_t)rows_memory % LINE) % LINE; /* from a line of the cache on */
    const size_t  bytes = (size_t)CW * CH * pixel_bytes;
    memset(rows_memory, 0, sizeof(rows_memory));
    memset(rows_seen, 0, sizeof(rows_seen));
    uint32_t from, length;

    /* a frame buffer that starts inside a line, or rows that are not whole lines long: not counted so */
    dgx_fb_area_init(&area, frame + 4, CW, CH, pixel_bytes, false);
    CHECK(dgx_fb_area_rows_size(&area) == 0);
    dgx_fb_area_count_rows(&area, rows_bands);
    CHECK(area.dirty_rows == NULL);
    dgx_fb_area_init(&area, frame, CW - 1, CH, pixel_bytes, false);
    CHECK(dgx_fb_area_rows_size(&area) == 0);

    dgx_fb_area_init(&area, frame, CW, CH, pixel_bytes, false);
    dgx_fb_area_orientation(&area, mirror_x, mirror_y, swap_xy);
    CHECK(dgx_fb_area_rows_size(&area) == (size_t)CW * pixel_bytes / LINE * sizeof(dgx_fb_area_rows_t));
    const int w = dgx_fb_area_width(&area), h = dgx_fb_area_height(&area);
    /* a strip `across` pixels of the panel wide and `along` rows of it long, as the screen has it */
#define STRIP(panel_x, panel_y, across, along, color)                                                                                    \
    do {                                                                                                                                  \
        const int sx_ = mirror_x ? CW - (panel_x) - (across) : (panel_x), sy_ = mirror_y ? CH - (panel_y) - (along) : (panel_y);         \
        if (swap_xy) dgx_fb_area_fill(&area, (uint16_t)sy_, (uint16_t)sx_, (uint16_t)(along), (uint16_t)(across), color);                 \
        else dgx_fb_area_fill(&area, (uint16_t)sx_, (uint16_t)sy_, (uint16_t)(across), (uint16_t)(along), color);                         \
    } while (0)

    /* without the memory a strip is a line and its bytes for every row, however often it is filled */
    const uint32_t strip = 10u * (LINE + pixel_bytes);
    STRIP(40, 5, 1, 10, 0x5a5a5au);
    STRIP(40, 5, 1, 10, 0xa5a5a5u);
    CHECK(area.dirty_weight == 2u * strip && !area.dirty_counted);
    dgx_fb_area_take_dirty(&area, &from, &length);
    memset(frame, 0, bytes);

    dgx_fb_area_count_rows(&area, rows_bands);
    CHECK(area.dirty_rows == rows_bands && area.dirty_bands == CW * pixel_bytes / LINE);

    /* what is not such a strip is counted as it was, and no band gets rows of it */
    for (int round = 0; round < 300; ++round) {
        const uint32_t color = 0x010101u * (uint32_t)(1 + round % 250);
        const uint32_t was   = area.dirty_weight;
        const int      kind  = rnd(0, 3);
        if (kind == 0) {
            dgx_fb_area_set_pixel(&area, (uint16_t)rnd(0, w - 1), (uint16_t)rnd(0, h - 1), color);
            CHECK(area.dirty_weight == was + (swap_xy ? LINE : LINE + pixel_bytes));
        } else if (kind == 1) {
            /* narrower than a line but short: the run of a slanted line */
            const int across = rnd(1, (int)((LINE - 1u) / pixel_bytes)), along = rnd(1, (int)COUNT_ROWS - 1);
            STRIP(rnd(0, CW - across), rnd(0, CH - along), across, along, color);
            CHECK(area.dirty_weight == was + (uint32_t)along * (LINE + (uint32_t)across * pixel_bytes));
        } else if (kind == 2) {
            /* long but as wide as a line of the cache or wider */
            const int across = rnd((int)((LINE + pixel_bytes - 1u) / pixel_bytes), CW), along = rnd(1, 2 * (int)COUNT_ROWS);
            STRIP(rnd(0, CW - across), rnd(0, CH - along), across, along, color);
            CHECK(area.dirty_weight == was + (uint32_t)along * (LINE + (uint32_t)across * pixel_bytes));
        } else {
            dgx_fb_area_take_dirty(&area, &from, &length);
            CHECK(area.dirty_weight == 0);
        }
        CHECK(!area.dirty_counted);
        for (int i = 0; i < area.dirty_bands; ++i) CHECK(rows_bands[i].from == 0 && rows_bands[i].to == 0);
    }
    dgx_fb_area_take_dirty(&area, &from, &length);
    memset(frame, 0, bytes);

    /* strips of any place and length that are counted by rows: never fewer lines than were written, whatever the order */
    for (int round = 0; round < 500; ++round) {
        const uint32_t color = 0x010101u * (uint32_t)(1 + round % 250);
        const int      across = rnd(1, (int)((LINE - 1u) / pixel_bytes)), along = rnd((int)COUNT_ROWS, CH);
        STRIP(rnd(0, CW - across), rnd(0, CH - along), across, along, color);
        CHECK(area.dirty_counted);
        rows_changed(frame, bytes);
        if (area.dirty_weight < rows_lines() * LINE) {
            fprintf(stderr, "%u bytes a pixel, mirror %d %d, swap %d, round %d: counted %u, written %u\n", (unsigned)pixel_bytes, mirror_x, mirror_y,
                    swap_xy, round, (unsigned)area.dirty_weight, (unsigned)(rows_lines() * LINE));
        }
        CHECK(area.dirty_weight >= rows_lines() * LINE);
        if (round % 25 == 24) {
            CHECK(dgx_fb_area_take_dirty(&area, &from, &length));
            CHECK(area.dirty_weight == 0 && !area.dirty_counted);
            for (int i = 0; i < area.dirty_bands; ++i) CHECK(rows_bands[i].from == 0 && rows_bands[i].to == 0);
            memset(rows_seen, 0, sizeof(rows_seen));
        }
    }
    dgx_fb_area_take_dirty(&area, &from, &length);
    memset(rows_seen, 0, sizeof(rows_seen));

    /*
     * The rows of a figure on a turned screen: strips a pixel wide, one
     * beside the other, each a little longer than the one before. As many
     * lines as the longest has rows for every band they lie in, to the line.
     */
    const int per_band = (int)(LINE / pixel_bytes); /* columns of the panel in a band, when a pixel does not lie across two */
    for (int i = 0; i < 2 * per_band; ++i) {
        STRIP(per_band + i, 30 - i / 4, 1, (int)COUNT_ROWS + i / 2, 0x214365u); /* no byte of it 0 at either depth */
        rows_changed(frame, bytes);
        if (area.dirty_weight != rows_lines() * LINE) {
            fprintf(stderr, "%u bytes a pixel, mirror %d %d, swap %d, strip %d: counted %u, written %u\n", (unsigned)pixel_bytes, mirror_x, mirror_y,
                    swap_xy, i, (unsigned)area.dirty_weight, (unsigned)(rows_lines() * LINE));
        }
        CHECK(area.dirty_weight == rows_lines() * LINE);
    }
    /* the same strip again, and one inside it: nothing new */
    const uint32_t figure = area.dirty_weight;
    STRIP(per_band + 5, 30, 1, (int)COUNT_ROWS, 0x214365u);
    CHECK(area.dirty_weight == figure);
    dgx_fb_area_take_dirty(&area, &from, &length);
    memset(frame, 0, bytes);
    memset(rows_seen, 0, sizeof(rows_seen));

    /* a strip apart from what its band has is counted whole, and the band goes on from it: the next to it adds its one row more */
    STRIP(2, 0, 1, (int)COUNT_ROWS, 0x1111u);
    STRIP(3, 40, 1, (int)COUNT_ROWS, 0x1111u);
    CHECK(area.dirty_weight == 2u * COUNT_ROWS * LINE);
    STRIP(4, 40, 1, (int)COUNT_ROWS + 1, 0x1111u);
    CHECK(area.dirty_weight == (2u * COUNT_ROWS + 1u) * LINE);
    /* back at the first one, which the band has forgotten: counted again */
    STRIP(5, 0, 1, (int)COUNT_ROWS, 0x1111u);
    CHECK(area.dirty_weight == (3u * COUNT_ROWS + 1u) * LINE);
    /* a strip that begins where the band ends goes on with it: one over both of them adds nothing */
    STRIP(6, (int)COUNT_ROWS, 1, (int)COUNT_ROWS, 0x1111u);
    CHECK(area.dirty_weight == (4u * COUNT_ROWS + 1u) * LINE);
    STRIP(7, 0, 1, 2 * (int)COUNT_ROWS, 0x1111u);
    CHECK(area.dirty_weight == (4u * COUNT_ROWS + 1u) * LINE);
    dgx_fb_area_take_dirty(&area, &from, &length);
    /* and so does one that ends where the band begins */
    STRIP(2, 20, 1, (int)COUNT_ROWS, 0x1111u);
    STRIP(3, 20 - (int)COUNT_ROWS, 1, (int)COUNT_ROWS, 0x1111u);
    CHECK(area.dirty_weight == 2u * COUNT_ROWS * LINE);
    STRIP(4, 20 - (int)COUNT_ROWS, 1, 2 * (int)COUNT_ROWS, 0x1111u);
    CHECK(area.dirty_weight == 2u * COUNT_ROWS * LINE);
    dgx_fb_area_take_dirty(&area, &from, &length);
    memset(frame, 0, bytes);

    /*
     * A strip that lies across the edge of two bands takes its rows in both:
     * of two bytes a pixel the columns 31 and 32 of the panel, bytes 62 to 65
     * of a row; of three the column 21 alone, bytes 63 to 65.
     */
    if (pixel_bytes == 3) STRIP(21, 10, 1, (int)COUNT_ROWS, 0x222222u);
    else STRIP(31, 10, 2, (int)COUNT_ROWS, 0x2222u);
    CHECK(area.dirty_weight == 2u * COUNT_ROWS * LINE);
    dgx_fb_area_take_dirty(&area, &from, &length);
    memset(frame, 0, bytes);

    dgx_fb_area_count_rows(&area, NULL);
    STRIP(40, 5, 1, 10, 0x5a5a5au);
    CHECK(area.dirty_weight == strip && !area.dirty_counted);
    dgx_fb_area_take_dirty(&area, &from, &length);
#undef STRIP
}

int main(void)
{
    for (int bits = 0; bits < 16; ++bits) test_rows(bits & 8 ? 3 : 2, bits & 4, bits & 2, bits & 1);
    for (int bits = 0; bits < 32; ++bits) {
        test_windows(bits & 16 ? 3 : 2, bits & 8, bits & 4, bits & 2, bits & 1);
        test_direct(bits & 16 ? 3 : 2, bits & 8, bits & 4, bits & 2, bits & 1);
        test_move(bits & 16 ? 3 : 2, bits & 8, bits & 4, bits & 2, bits & 1);
    }
    /* 16-bit pixels the high byte first */
    high_first = true;
    for (int bits = 0; bits < 16; ++bits) {
        test_windows(2, bits & 8, bits & 4, bits & 2, bits & 1);
        test_direct(2, bits & 8, bits & 4, bits & 2, bits & 1);
        test_move(2, bits & 8, bits & 4, bits & 2, bits & 1);
    }
    high_first = false;
    for (int bits = 0; bits < 8; ++bits) {
        test_pictures(bits & 4, bits & 2, bits & 1);
        for (int kept = 0; kept < 3; ++kept) test_put_rows(bits & 4, bits & 2, bits & 1, kept ? 2 : 3, kept == 2);
    }
    test_long_rows();
    test_bounds();
    test_orientation_make();
    CHECK_DONE();
}

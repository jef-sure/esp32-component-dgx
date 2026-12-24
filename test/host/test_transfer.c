/*
 * A virtual screen put on a screen with every flag: transparent, made larger
 * by squares or smoothed, turned in its eight ways, a region or the whole of
 * it, anywhere, to a display behind a bus (with its window only, or with the
 * faster ways of a DSI display) and to virtual screens. The model is worked
 * out the other way round from the library: every point of the larger
 * picture is carried forward to the pixel of the destination it lands on,
 * where the library asks of every pixel of the destination which point it
 * shows.
 */
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_bw_screen.h"
#include "dgx_draw.h"
#include "dgx_overlay.h"
#include "dgx_screen_with_bus.h"
#include "dgx_vscreen.h"
#include "scale_ref.h"

/* the calls of 0.6 are checked here beside those of now; they warn everywhere else, until DGX 1.0 takes them away */
DGX_DEPRECATED_USE_BEGIN

#define DW 37
#define DH 29
#define SW 9
#define SH 7
#define MARK 0x5a5a5a5au

static uint32_t seed = 31337;

static int rnd(int from, int to)
{
    seed = seed * 1664525u + 1013904223u;
    return from + (int)((seed >> 8) % (uint32_t)(to - from + 1));
}

/* what the destination is expected to hold */
static uint32_t model[DW * DH];

/*
 * The source of SW by SH values, shown at (x, y) by its region (rx, ry, rw, rh), made n times as large with
 * `smooth` and turned by `turn`; through `lut` when there is one; values of 0 left out when transparent.
 */
static void model_transfer(const uint32_t *values, int x, int y, int rx, int ry, int rw, int rh, int n, int smooth, unsigned turn, bool transparent,
                           const uint16_t *lut)
{
    const ref_picture_t p = {values, SW, SH};
    const int           wide = n * SW, high = n * SH;
    /* a point of the larger picture carried by the turn */
#define FORWARD(U, V, u, v)                                                 \
    do {                                                                    \
        if (!(turn & 4u)) {                                                 \
            u = turn & 1u ? wide - 1 - (U) : (U);                           \
            v = turn & 2u ? high - 1 - (V) : (V);                           \
        } else {                                                            \
            u = turn & 2u ? high - 1 - (V) : (V);                           \
            v = turn & 1u ? wide - 1 - (U) : (U);                           \
        }                                                                   \
    } while (0)
    /* the corner of the region asked for, turned: the least of its corners */
    int bu = 1 << 30, bv = 1 << 30;
    for (int c = 0; c < 4; ++c) {
        const int U = c & 1 ? (rx + rw) * n - 1 : rx * n, V = c & 2 ? (ry + rh) * n - 1 : ry * n;
        int       u, v;
        FORWARD(U, V, u, v);
        if (u < bu) bu = u;
        if (v < bv) bv = v;
    }
    for (int V = (ry > 0 ? ry : 0) * n; V < (ry + rh < SH ? ry + rh : SH) * n; ++V) {
        for (int U = (rx > 0 ? rx : 0) * n; U < (rx + rw < SW ? rx + rw : SW) * n; ++U) {
            int u, v;
            FORWARD(U, V, u, v);
            const int dx = x + u - bu, dy = y + v - bv;
            if (dx < 0 || dy < 0 || dx >= DW || dy >= DH) continue;
            const uint32_t value = ref_larger(&p, n, smooth, U, V);
            if (transparent && !value) continue;
            model[dy * DW + dx] = lut ? lut[value] : value;
        }
    }
#undef FORWARD
}

/*
 * A display behind a bus: a window, then the bytes of its pixels, `pixel_bytes` a pixel, row by row. As a bus
 * that sends by DMA it reads the bytes of a piece only when it is done with it, so a piece written over before
 * it has gone shows up as wrong pixels.
 */
static uint32_t       panel[DW * DH];
static int            pixel_bytes;
static int            area_l, area_r, area_b, area_x, area_y;
static long           windows, single_pixels, sent_pixels;
static const uint8_t *pending;
static uint32_t       pending_bits;

static void panel_take(void)
{
    if (!pending) return;
    for (uint32_t i = 0; i + pixel_bytes <= pending_bits / 8; i += pixel_bytes) {
        uint32_t color = 0;
        for (int k = 0; k < pixel_bytes; ++k) color = color << 8 | pending[i + k];
        CHECK(area_y <= area_b);
        if (area_y <= area_b && area_x < DW && area_y < DH) panel[area_x + area_y * DW] = color;
        ++sent_pixels;
        if (++area_x > area_r) area_x = area_l, ++area_y;
    }
    pending = NULL;
}

static void panel_set_area(dgx_screen_t *scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    (void)scr;
    panel_take();
    CHECK(left <= right && top <= bottom && right < DW && bottom < DH);
    area_l = left, area_r = right, area_b = bottom, area_x = left, area_y = top;
    ++windows;
}

static void panel_write_area(dgx_screen_t *scr, uint8_t *data, uint32_t lenbits)
{
    (void)scr;
    panel_take();
    CHECK(lenbits % (8u * (uint32_t)pixel_bytes) == 0);
    pending = data, pending_bits = lenbits;
}

static void panel_wait(dgx_screen_t *scr)
{
    (void)scr;
    panel_take();
}

static void panel_set_pixel(dgx_screen_t *scr, int x, int y, uint32_t color)
{
    (void)scr;
    panel_take();
    ++single_pixels;
    if (x >= 0 && y >= 0 && x < DW && y < DH) panel[x + y * DW] = color;
}

static void panel_update(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    (void)scr, (void)left, (void)right, (void)top, (void)bottom;
}

/* a display whose pixels are memory, as a DSI one: they are read back, and a pixel set alone costs no window */
static uint32_t panel_get_pixel(dgx_screen_t *scr, int x, int y)
{
    (void)scr;
    panel_take();
    return x >= 0 && y >= 0 && x < DW && y < DH ? panel[x + y * DW] : 0;
}

/* the faster ways of a DSI display: rows put as they lie, and indices through a table; each refuses now and then */
static int rows_taken, indexed_taken, indexed_turned, indexed_smoothed, refuse_every, calls;

static bool panel_write_rows(struct _dgx_bus_protocols_t *bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *rows,
                             uint32_t pitch)
{
    (void)bus;
    if (refuse_every && ++calls % refuse_every == 0) return false;
    CHECK(left + width <= DW && top + height <= DH);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint32_t color = 0;
            for (int k = 0; k < pixel_bytes; ++k) color = color << 8 | rows[y * pitch + x * pixel_bytes + k];
            panel[left + x + (top + y) * DW] = color;
        }
    }
    ++rows_taken;
    return true;
}

static uint32_t source_values[SW * SH];

/* the pixels of the rectangle as the picture tells them: its point (x, y) of the turned larger picture at the corner */
static bool panel_write_indexed(struct _dgx_bus_protocols_t *bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height,
                                const dgx_bus_indexed_t *picture)
{
    (void)bus;
    if (picture->bytes == 2) return false; /* colors of 16 bits: this bus takes indices only */
    if (refuse_every && ++calls % refuse_every == 0) return false;
    CHECK(left + width <= DW && top + height <= DH && picture->width == SW && picture->height == SH && picture->pitch == SW);
    const ref_picture_t p     = {source_values, SW, SH};
    const int           n     = picture->scale, wide = n * SW, high = n * SH;
    const unsigned      turn  = picture->orientation;
    const int           smooth = picture->smooth == DGX_BUS_SMOOTH_SFX ? REF_SFX : picture->smooth ? REF_SMOOTH : REF_BLOCKS;
    for (int j = 0; j < height; ++j) {
        for (int i = 0; i < width; ++i) {
            const int tx = (int)picture->x + i, ty = (int)picture->y + j;
            int       u, v;
            if (!(turn & 4u)) {
                u = turn & 1u ? wide - 1 - tx : tx;
                v = turn & 2u ? high - 1 - ty : ty;
            } else {
                u = turn & 1u ? wide - 1 - ty : ty;
                v = turn & 2u ? high - 1 - tx : tx;
            }
            CHECK(u >= 0 && v >= 0 && u < wide && v < high);
            panel[left + i + (top + j) * DW] = picture->lut[ref_larger(&p, n, smooth, u, v)];
        }
    }
    ++indexed_taken;
    indexed_turned += turn != 0;
    indexed_smoothed += picture->smooth != 0;
    return true;
}

static uint8_t       bus_buffer[64];
static dgx_bus_protocols_t   bus;
static dgx_screen_with_bus_t sbus;

static dgx_screen_t *panel_screen(int bits, size_t buffer_len, bool fast, bool readable)
{
    memset(&bus, 0, sizeof(bus));
    memset(&sbus, 0, sizeof(sbus));
    bus.buffer = bus_buffer, bus.buffer_len = buffer_len;
    bus.write_rows    = fast ? panel_write_rows : NULL;
    bus.write_indexed = fast ? panel_write_indexed : NULL;
    sbus.bus          = &bus;
    dgx_screen_t *lcd = &sbus.scr;
    lcd->width = DW, lcd->height = DH, lcd->color_bits = (uint8_t)bits, lcd->screen_subtype = DgxPhysicalScreenWithBus;
    lcd->set_area = panel_set_area, lcd->write_area = panel_write_area, lcd->wait = panel_wait;
    lcd->set_pixel = panel_set_pixel, lcd->update_screen = panel_update;
    lcd->get_pixel = readable ? panel_get_pixel : NULL;
    return lcd;
}

/* a value of a few kinds spread over the depth, 0 among them, as set_pixel() takes it and get_pixel() gives it */
static uint32_t spread(int kind, int bits)
{
    if (!kind) return 0;
    const uint32_t v = (uint32_t)kind * 0x9e3779b1u;
    switch (bits) {
    case 1:
        return 1;
    case 4:
        return (uint32_t)(kind * 0x30) & 0xf0u;
    case 8:
        return (v >> 24) | 1u;
    case 16:
        return (v >> 16) | 1u;
    case 18:
        return ((v >> 8) & 0xfcfcfcu) | 4u;
    case 24:
        return (v >> 8) | 1u;
    default:
        return v | 1u;
    }
}

static const int     ref_smooth_of[3] = {REF_BLOCKS, REF_SMOOTH, REF_SFX};
static const uint32_t smooth_flag[3]  = {0, DGX_VSCREEN_SMOOTH, DGX_VSCREEN_SMOOTH_SFX};

static void test_same_depth(void)
{
    static const int depths[] = {16, 8, 24, 18, 32, 4, 1};
    static const int buffers[] = {64, 37, 9, 4};
    long             transparent_rounds = 0, turned = 0, scaled = 0, smoothed = 0, to_bus = 0;
    for (int round = 0; round < 6000; ++round) {
        const int bits = depths[round % 7];
        pixel_bytes    = bits == 16 ? 2 : bits == 8 ? 1 : bits == 32 ? 4 : 3;
        dgx_screen_t *src = dgx_vscreen_init(SW, SH, (uint8_t)bits, DgxScreenRGB);
        const int     kinds = rnd(2, 4);
        for (int i = 0; i < SW * SH; ++i) {
            const uint32_t value = spread(rnd(0, kinds - 1), bits);
            dgx_set_pixel(src, i % SW, i / SW, value);
            source_values[i] = dgx_get_pixel(src, i % SW, i / SW);
        }
        /* the destination: a display behind a bus, plain, with the ways of a DSI display, or read back as one is; or a virtual screen of the depth */
        const int     where = bits % 8 && bits != 18 ? 2 : rnd(0, 3);
        const bool    fast = where == 1, display = where != 2;
        refuse_every        = fast ? rnd(0, 3) : 0;
        dgx_screen_t *dst   = display ? panel_screen(bits, (size_t)buffers[rnd(0, 3)], fast, where == 3) : dgx_vscreen_init(DW, DH, (uint8_t)bits, DgxScreenRGB);
        const uint32_t mark = display ? MARK : dgx_get_pixel(dst, 0, 0);
        for (int i = 0; i < DW * DH; ++i) model[i] = panel[i] = mark;
        const bool     transparent = rnd(0, 2) == 0;
        const int      n = rnd(0, 2) ? 1 : rnd(2, 4), kind = n > 1 ? rnd(0, 2) : 0;
        const unsigned turn = (unsigned)rnd(0, 7);
        const bool     whole = rnd(0, 4) == 0;
        const int      rx = whole ? 0 : rnd(-3, SW), ry = whole ? 0 : rnd(-3, SH), rw = whole ? SW : rnd(0, SW + 4), rh = whole ? SH : rnd(0, SH + 4);
        const int      x = rnd(-n * SW, DW), y = rnd(-n * SH, DH);
        const uint32_t flags = (transparent ? DGX_VSCREEN_TRANSPARENT : 0) | DGX_VSCREEN_SCALE(n) | smooth_flag[kind] | DGX_VSCREEN_ORIENTED(turn);
        windows = single_pixels = sent_pixels = 0;
        if (whole) dgx_vscreen_to_screen(dst, x, y, src, flags);
        else dgx_vscreen_region_to_screen(dst, x, y, src, rx, ry, rw, rh, flags);
        model_transfer(source_values, x, y, rx, ry, rw, rh, n, ref_smooth_of[kind], turn, transparent, NULL);
        int wrong = 0, drawn = 0;
        for (int i = 0; i < DW * DH; ++i) {
            const uint32_t got = display ? panel[i] : dgx_get_pixel(dst, i % DW, i / DW);
            wrong += got != model[i];
            drawn += model[i] != mark;
        }
        if (wrong) {
            fprintf(stderr, "same depth: %d bits to %s, %s n %d smooth %d turn %u, region %d,%d %dx%d at %d,%d: %d wrong\n", bits,
                    where == 0 ? "a bus" : where == 1 ? "a DSI bus" : where == 3 ? "a display read back" : "a virtual screen",
                    transparent ? "transparent," : "", n, kind, turn, rx, ry, rw, rh, x, y, wrong);
            ++check_failures;
        }
        /* to a display a picture goes through windows, never a pixel on its own, but for one with holes onto a display read back; one window when nothing is left out */
        if (display && pixel_bytes) {
            if (!(transparent && where == 3)) CHECK(single_pixels == 0);
            if (!transparent && !fast) CHECK(windows <= 1 && sent_pixels == drawn);
            to_bus += drawn > 0;
        }
        transparent_rounds += transparent && drawn;
        turned += turn && drawn;
        scaled += n > 1 && drawn;
        smoothed += kind && drawn;
        dgx_screen_destroy(&src);
        if (!display) dgx_screen_destroy(&dst);
    }
    CHECK(transparent_rounds > 500 && turned > 2000 && scaled > 700 && smoothed > 400 && to_bus > 1500);
}

static void test_lut(void)
{
    static const int buffers[] = {64, 37, 9, 4};
    static uint16_t  lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)(i * 2654435761u >> 16);
    pixel_bytes = 2;
    long indexed_rounds = 0;
    for (int round = 0; round < 6000; ++round) {
        dgx_screen_t *src   = dgx_vscreen_init(SW, SH, 8, DgxScreenRGB);
        const int     kinds = rnd(0, 3) ? rnd(2, 4) : 256;
        for (int i = 0; i < SW * SH; ++i) {
            source_values[i] = (uint32_t)rnd(0, kinds - 1);
            dgx_set_pixel(src, i % SW, i / SW, source_values[i]);
        }
        const int     where = rnd(0, 3);
        const bool    fast = where == 1, display = where != 2;
        refuse_every        = fast ? rnd(0, 3) : 0;
        dgx_screen_t *dst   = display ? panel_screen(16, (size_t)buffers[rnd(0, 3)], fast, where == 3) : dgx_vscreen_init(DW, DH, 16, DgxScreenRGB);
        const uint32_t mark = display ? MARK : 0;
        for (int i = 0; i < DW * DH; ++i) model[i] = panel[i] = mark;
        const bool     transparent = rnd(0, 2) == 0;
        const int      n = rnd(0, 2) ? 1 : rnd(2, 4), kind = n > 1 ? rnd(0, 2) : 0;
        const unsigned turn = (unsigned)rnd(0, 7);
        const bool     whole = rnd(0, 4) == 0;
        const int      rx = whole ? 0 : rnd(-3, SW), ry = whole ? 0 : rnd(-3, SH), rw = whole ? SW : rnd(0, SW + 4), rh = whole ? SH : rnd(0, SH + 4);
        const int      x = rnd(-n * SW, DW), y = rnd(-n * SH, DH);
        const uint32_t flags = (transparent ? DGX_VSCREEN_TRANSPARENT : 0) | DGX_VSCREEN_SCALE(n) | smooth_flag[kind] | DGX_VSCREEN_ORIENTED(turn);
        const int      taken_before = indexed_taken;
        windows = single_pixels = sent_pixels = 0;
        if (whole) dgx_vscreen8_to_screen16(dst, x, y, src, lut, flags);
        else dgx_vscreen8_region_to_screen16(dst, x, y, src, rx, ry, rw, rh, lut, flags);
        indexed_rounds += indexed_taken != taken_before;
        model_transfer(source_values, x, y, rx, ry, rw, rh, n, ref_smooth_of[kind], turn, transparent, lut);
        int wrong = 0, drawn = 0;
        for (int i = 0; i < DW * DH; ++i) {
            const uint32_t got = display ? panel[i] : dgx_get_pixel(dst, i % DW, i / DW);
            wrong += got != model[i];
            drawn += model[i] != mark;
        }
        if (wrong) {
            fprintf(stderr, "through a table to %s, %s n %d smooth %d turn %u, region %d,%d %dx%d at %d,%d: %d wrong\n",
                    where == 0 ? "a bus" : where == 1 ? "a DSI bus" : where == 3 ? "a display read back" : "a virtual screen",
                    transparent ? "transparent," : "", n, kind, turn, rx, ry, rw, rh, x, y, wrong);
            ++check_failures;
        }
        if (display) {
            if (!(transparent && where == 3)) CHECK(single_pixels == 0);
            if (!transparent && !fast) CHECK(windows <= 1 && sent_pixels == drawn);
        }
        dgx_screen_destroy(&src);
        if (!display) dgx_screen_destroy(&dst);
    }
    /* the faster way took turned and smoothed pictures too */
    CHECK(indexed_rounds > 250 && indexed_turned > 200 && indexed_smoothed > 50);
}

/* a 1-bit picture onto a screen of pages, as an SSD1306 keeps it: pixel by pixel, every flag */
static void test_pages(void)
{
    for (int round = 0; round < 800; ++round) {
        dgx_screen_t *src = dgx_vscreen_init(SW, SH, 1, DgxScreenRGB), *dst = dgx_bw_init(DW, 32);
        for (int i = 0; i < SW * SH; ++i) {
            source_values[i] = (uint32_t)rnd(0, 1);
            dgx_set_pixel(src, i % SW, i / SW, source_values[i]);
        }
        for (int i = 0; i < DW * DH; ++i) model[i] = 0;
        const bool     transparent = rnd(0, 1);
        const int      n = rnd(1, 4), kind = n > 1 ? rnd(0, 2) : 0;
        const unsigned turn = (unsigned)rnd(0, 7);
        const int      x = rnd(-n * SW, DW), y = rnd(-n * SH, DH);
        if (transparent) {
            /* what is not put stays: the destination is all set first */
            dgx_fill_rectangle(dst, 0, 0, DW, 32, 1);
            for (int i = 0; i < DW * DH; ++i) model[i] = 1;
        }
        dgx_vscreen_to_screen(dst, x, y, src, (transparent ? DGX_VSCREEN_TRANSPARENT : 0) | DGX_VSCREEN_SCALE(n) | smooth_flag[kind] | DGX_VSCREEN_ORIENTED(turn));
        model_transfer(source_values, x, y, 0, 0, SW, SH, n, ref_smooth_of[kind], turn, transparent, NULL);
        int wrong = 0;
        for (int i = 0; i < DW * 32 && i < DW * DH; ++i) wrong += dgx_get_pixel(dst, i % DW, i / DW) != model[i];
        if (wrong) {
            fprintf(stderr, "pages: n %d smooth %d turn %u at %d,%d: %d wrong\n", n, kind, turn, x, y, wrong);
            ++check_failures;
        }
        dgx_screen_destroy(&src);
        dgx_screen_destroy(&dst);
    }
}

/* the calls of release 0.6 the header keeps: the pixels of the calls they stand for, and the names still functions */
static void test_old_calls(void)
{
    esp_err_t (*const whole)(dgx_screen_t *, int, int, dgx_screen_t *, uint32_t) = dgx_vscreen_to_screen;
    esp_err_t (*const region)(dgx_screen_t *, int, int, dgx_screen_t *, int, int, int, int, uint32_t) = dgx_vscreen_region_to_screen;
    dgx_screen_t *src = dgx_vscreen_init(SW, SH, 16, DgxScreenRGB);
    dgx_screen_t *old = dgx_vscreen_init(DW, DH, 16, DgxScreenRGB), *now = dgx_vscreen_init(DW, DH, 16, DgxScreenRGB);
    for (int round = 0; round < 200; ++round) {
        for (int i = 0; i < SW * SH; ++i) dgx_set_pixel(src, i % SW, i / SW, (uint32_t)rnd(0, 2) * 0x1234u);
        dgx_fill_rectangle(old, 0, 0, DW, DH, 0x5555), dgx_fill_rectangle(now, 0, 0, DW, DH, 0x5555);
        const int  x = rnd(-SW, DW), y = rnd(-SH, DH), rx = rnd(0, SW - 1), ry = rnd(0, SH - 1), rw = rnd(1, SW), rh = rnd(1, SH);
        const bool holes = rnd(0, 1);
        switch (round % 3) {
        case 0:
            dgx_vscreen_to_screen(old, x, y, src);
            whole(now, x, y, src, 0);
            break;
        case 1:
            dgx_vscreen_region_to_screen(old, x, y, src, rx, ry, rw, rh);
            region(now, x, y, src, rx, ry, rw, rh, 0);
            break;
        default:
            dgx_vscreen_to_vscreen(old, x, y, src, holes);
            whole(now, x, y, src, holes ? DGX_VSCREEN_TRANSPARENT : 0);
            break;
        }
        int wrong = 0;
        for (int i = 0; i < DW * DH; ++i) wrong += dgx_get_pixel(old, i % DW, i / DW) != dgx_get_pixel(now, i % DW, i / DW);
        CHECK(wrong == 0);
    }
    dgx_screen_destroy(&src), dgx_screen_destroy(&old), dgx_screen_destroy(&now);
}

/* regions and places far off any screen, at every turn and the largest scale: no int overflows under UBSan, and nothing is drawn */
static void test_far(void)
{
    static const int far[] = {INT_MIN, -(1 << 30), -(1 << 23) - 5, -(1 << 21) - 1, -100000, 100000, (1 << 21) + 1, (1 << 23) + 5, (1 << 30), INT_MAX};
    const int        n     = (int)(sizeof(far) / sizeof(far[0]));
    dgx_screen_t    *src = dgx_vscreen_init(SW, SH, 16, DgxScreenRGB), *dst = dgx_vscreen_init(DW, DH, 16, DgxScreenRGB);
    for (int i = 0; i < SW * SH; ++i) dgx_set_pixel(src, i % SW, i / SW, 0x1234u);
    dgx_fill_rectangle(dst, 0, 0, DW, DH, 0);
    for (unsigned turn = 0; turn < 8; ++turn) {
        for (int a = 0; a < n; ++a) {
            for (int b = 0; b < n; ++b) {
                const uint32_t flags = ((a + b) & 1 ? DGX_VSCREEN_SCALE(1.5) : DGX_VSCREEN_SCALE(255)) | DGX_VSCREEN_ORIENTED(turn);
                /* the place far off, the region whole */
                dgx_vscreen_region_to_screen(dst, far[a], far[b], src, 0, 0, SW, SH, flags);
                /* the region far off and as wide as can be, the place on the screen */
                dgx_vscreen_region_to_screen(dst, 0, 0, src, far[a], far[b], INT_MAX, INT_MAX, flags);
            }
        }
    }
    /* around the bound of the place worked out in an int: below it nothing overflows, above it the place is worked out in 64 bits */
    static const int edge[] = {(1 << 21) - 1, 1 << 21, (1 << 21) + 1, (3 << 21) - 1, 3 << 21};
    for (unsigned turn = 0; turn < 8; ++turn) {
        for (int a = 0; a < (int)(sizeof(edge) / sizeof(edge[0])); ++a) {
            const uint32_t flags = DGX_VSCREEN_SCALE(255) | DGX_VSCREEN_ORIENTED(turn);
            dgx_vscreen_region_to_screen(dst, 0, 0, src, edge[a], edge[a], edge[a], edge[a], flags);
            dgx_vscreen_region_to_screen(dst, 0, 0, src, -edge[a], -edge[a], edge[a], edge[a], flags);
            dgx_vscreen_region_to_screen(dst, -edge[a], -edge[a], src, 0, 0, edge[a], edge[a], flags);
        }
    }
    int drawn = 0;
    for (int i = 0; i < DW * DH; ++i) drawn += dgx_get_pixel(dst, i % DW, i / DW) != 0;
    CHECK(drawn == 0);
    /* a region from far off that reaches into the source: what of it the source has goes where the whole region puts it */
    dgx_vscreen_region_to_screen(dst, -(1 << 30), 0, src, -(1 << 30), 0, (1 << 30) + 5, SH, 0);
    for (int i = 0; i < DW * DH; ++i) CHECK((dgx_get_pixel(dst, i % DW, i / DW) != 0) == (i % DW < 5 && i / DW < SH));
    dgx_screen_destroy(&src), dgx_screen_destroy(&dst);
}

/*
 * A display whose bus has no buffer: the pixels go to it one by one, through
 * a table or as they are, and none is written through the buffer it lacks.
 * The scale macro keeps 255 for anything larger.
 */
static void test_no_buffer(void)
{
    static uint16_t lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)(i * 40503u);
    pixel_bytes = 2;
    for (int round = 0; round < 200; ++round) {
        dgx_screen_t *src8 = dgx_vscreen_init(SW, SH, 8, DgxScreenRGB), *src16 = dgx_vscreen_init(SW, SH, 16, DgxScreenRGB);
        dgx_screen_t *lcd  = panel_screen(16, 0, false, false);
        bus.buffer         = NULL;
        const bool table = rnd(0, 1);
        for (int i = 0; i < SW * SH; ++i) {
            source_values[i] = (uint32_t)rnd(0, table ? 255 : 0xffff);
            dgx_set_pixel(table ? src8 : src16, i % SW, i / SW, source_values[i]);
        }
        for (int i = 0; i < DW * DH; ++i) model[i] = panel[i] = MARK;
        const int      n = rnd(1, 3), x = rnd(-n * SW, DW), y = rnd(-n * SH, DH);
        const uint32_t flags = DGX_VSCREEN_SCALE(n);
        single_pixels        = 0;
        if (table) dgx_vscreen8_to_screen16(lcd, x, y, src8, lut, flags);
        else dgx_vscreen_to_screen(lcd, x, y, src16, flags);
        model_transfer(source_values, x, y, 0, 0, SW, SH, n, REF_BLOCKS, 0, false, table ? lut : NULL);
        int wrong = 0, drawn = 0;
        for (int i = 0; i < DW * DH; ++i) wrong += panel[i] != model[i], drawn += model[i] != MARK;
        CHECK(wrong == 0 && single_pixels == drawn);
        dgx_screen_destroy(&src8), dgx_screen_destroy(&src16);
    }
    CHECK(DGX_VSCREEN_SCALE(4) == 0x400u && DGX_VSCREEN_SCALE(255) == 0xff00u && DGX_VSCREEN_SCALE(256) == 0xff00u && DGX_VSCREEN_SCALE(300) == 0xff00u);
}

/*
 * 16-bit pixels at an odd address, of the source or of the destination, which
 * a chip that has no such loads cannot take two bytes at once: made larger
 * and turned as at an even one. The sanitizer tells of a load that is not
 * aligned.
 */
static void test_odd_address(void)
{
    static uint8_t from_bytes[13 * 9 * 2 + 1], to_bytes[2][60 * 50 * 2 + 1];
    for (int n = 1; n <= 3; ++n)
        for (int turn = 0; turn < 8; ++turn)
            for (int odd = 1; odd < 4; ++odd) {
                dgx_screen_t *src = dgx_vscreen_from_array(from_bytes + (odd & 1), 13, 9, 16, DgxScreenRGB);
                dgx_screen_t *dst = dgx_vscreen_from_array(to_bytes[0] + (odd >> 1), 60, 50, 16, DgxScreenRGB);
                dgx_screen_t *even_src = dgx_vscreen_init(13, 9, 16, DgxScreenRGB), *even_dst = dgx_vscreen_init(60, 50, 16, DgxScreenRGB);
                dgx_fill_rectangle(dst, 0, 0, 60, 50, 0x1357), dgx_fill_rectangle(even_dst, 0, 0, 60, 50, 0x1357);
                for (int i = 0; i < 13 * 9; ++i) {
                    const uint32_t c = (uint32_t)rnd(0, 0xffff);
                    dgx_set_pixel(src, i % 13, i / 13, c), dgx_set_pixel(even_src, i % 13, i / 13, c);
                }
                const int      x = rnd(-5, 40), y = rnd(-5, 40);
                const uint32_t flags = DGX_VSCREEN_SCALE(n) | DGX_VSCREEN_ORIENTED(turn);
                dgx_vscreen_to_screen(dst, x, y, src, flags), dgx_vscreen_to_screen(even_dst, x, y, even_src, flags);
                int wrong = 0;
                for (int i = 0; i < 60 * 50; ++i) wrong += dgx_get_pixel(dst, i % 60, i / 60) != dgx_get_pixel(even_dst, i % 60, i / 60);
                CHECK(wrong == 0);
                dgx_screen_destroy(&src), dgx_screen_destroy(&dst), dgx_screen_destroy(&even_src), dgx_screen_destroy(&even_dst);
            }
}

/* a screen of every depth, or of pages of eight rows, with values of 0 among the others */
static dgx_screen_t *onto_screen(int kind, int width, int height, const dgx_screen_t *like)
{
    static const uint8_t bits[] = {1, 4, 8, 12, 16, 24};
    dgx_screen_t        *scr    = kind < 6 ? dgx_vscreen_init(width, height, bits[kind], DgxScreenRGB) : dgx_bw_init(width, height);
    for (int i = 0; i < width * height; ++i) {
        const int x = i % width, y = i / width;
        if (like) dgx_set_pixel(scr, x, y, dgx_get_pixel((dgx_screen_t *)like, x, y));
        else dgx_set_pixel(scr, x, y, rnd(0, 2) ? (uint32_t)rnd(1, 0x7fffffff) & (kind < 6 ? (1u << bits[kind]) - 1u : 1u) : 0u);
    }
    return scr;
}

/*
 * A screen put onto itself, the place a few pixels off the region so that
 * it covers what is read: the pixels of a transfer from a copy of the screen
 * as it was, at every depth, with holes, under a layer, made larger and
 * turned.
 */
static void test_onto_itself(void)
{
    static uint16_t layer_lut[256];
    for (int i = 0; i < 256; ++i) layer_lut[i] = (uint16_t)rnd(0, 0xffff);
    int plain = 0, moved = 0, layered = 0, larger = 0;
    for (int round = 0; round < 6000; ++round) {
        /* rows longer than the pieces a row moving along itself goes by, too */
        const int      kind = rnd(0, 6), width = rnd(0, 3) ? DW : 150, height = kind == 6 ? 32 : DH;
        dgx_screen_t  *self = onto_screen(kind, width, height, NULL), *dst = onto_screen(kind, width, height, self);
        dgx_screen_t  *copy = onto_screen(kind, width, height, self);
        dgx_screen_t  *layer = NULL, *layer_too = NULL;
        const bool     transparent = rnd(0, 1), upright = rnd(0, 3);
        const int      n = upright ? 1 : rnd(1, 3), smooth = n > 1 ? rnd(0, 2) : 0, reach = upright ? 4 : 10;
        const unsigned turn = upright ? 0u : (unsigned)rnd(0, 7);
        const int      rx = rnd(-2, width - 1), ry = rnd(-2, height - 1), rw = rnd(1, width), rh = rnd(1, height);
        const int      x = rx + rnd(-reach, reach), y = ry + rnd(-reach, reach);
        if (kind == 4 && rnd(0, 2) == 0) {
            /* the same layer over both screens, each a layer of its own */
            layer = dgx_vscreen_init(20, 15, 8, DgxScreenRGB);
            for (int i = 0; i < 20 * 15; ++i) dgx_set_pixel(layer, i % 20, i / 20, rnd(0, 1) ? (uint32_t)rnd(1, 255) : 0u);
            layer_too        = dgx_vscreen_clone(layer);
            const int lx = rnd(-5, width - 10), ly = rnd(-5, height - 8), alpha = rnd(0, 255);
            CHECK(dgx_overlay_set(self, layer, lx, ly, layer_lut, (uint8_t)alpha) && dgx_overlay_set(dst, layer_too, lx, ly, layer_lut, (uint8_t)alpha));
            ++layered;
        }
        const bool     half_again = n == 3 && rnd(0, 1);
        const uint32_t flags = (transparent ? DGX_VSCREEN_TRANSPARENT : 0) | (half_again ? DGX_VSCREEN_SCALE(1.5) : DGX_VSCREEN_SCALE(n)) |
                               smooth_flag[smooth] | DGX_VSCREEN_ORIENTED(turn);
        dgx_vscreen_region_to_screen(self, x, y, self, rx, ry, rw, rh, flags);
        dgx_vscreen_region_to_screen(dst, x, y, copy, rx, ry, rw, rh, flags);
        int wrong = 0, changed = 0;
        for (int i = 0; i < width * height; ++i) {
            const uint32_t got = dgx_get_pixel(self, i % width, i / width);
            wrong += got != dgx_get_pixel(dst, i % width, i / width);
            changed += got != dgx_get_pixel(copy, i % width, i / width);
        }
        if (wrong) {
            fprintf(stderr, "onto itself: kind %d width %d transparent %d layer %d n %d%s smooth %d turn %u region %d,%d %dx%d to %d,%d: %d wrong\n", kind, width,
                    transparent, layer != NULL, n, half_again ? " / 2" : "", smooth, turn, rx, ry, rw, rh, x, y, wrong);
            ++check_failures;
        }
        if (changed) ++*(n > 1 || turn ? &larger : x != rx || y != ry ? &moved : &plain);
        dgx_screen_destroy(&self), dgx_screen_destroy(&dst), dgx_screen_destroy(&copy);
        dgx_screen_destroy(&layer), dgx_screen_destroy(&layer_too);
    }
    CHECK(moved > 3000 && larger > 600 && layered > 200);
}

/*
 * DGX_VSCREEN_SCALE(1.5): the picture made three times as large, as the
 * smoothing asks, and then every square of 2x2 of its pixels one pixel. The
 * larger picture is worked out by scale_ref.h, and each channel of a pixel is
 * the mean of the four, halves up. A transparent picture has a hole where
 * three or four of them are holes, else the mean of those that are not.
 */
#define HALF_W ((3 * SW + 1) / 2)
#define HALF_H ((3 * SH + 1) / 2)

/* the channels of a value: how many, how wide, and where each begins */
static int channels_of(int bits, int shift[4], int width[4])
{
    switch (bits) {
    case 1:
        return shift[0] = 0, width[0] = 1, 1;
    case 4:
        return shift[0] = 4, width[0] = 4, 1;
    case 8:
        return shift[0] = 0, width[0] = 8, 1;
    case 12:
        return shift[0] = 12, shift[1] = 8, shift[2] = 4, width[0] = width[1] = width[2] = 4, 3;
    case 16:
        return shift[0] = 11, shift[1] = 5, shift[2] = 0, width[0] = width[2] = 5, width[1] = 6, 3;
    case 18:
        return shift[0] = 18, shift[1] = 10, shift[2] = 2, width[0] = width[1] = width[2] = 6, 3;
    default:
        for (int c = 0; c < 4; ++c) shift[c] = 8 * c, width[c] = 8;
        return bits / 8;
    }
}

/* the pixel (x, y) of the picture half again as large; false for a hole */
static bool model_3_2_pixel(const ref_picture_t *p, int smooth, int x, int y, bool transparent, const uint16_t *lut, int bits, uint32_t *color)
{
    uint32_t put[4];
    int      n = 0, shift[4], width[4];
    for (int k = 0; k < 4; ++k) {
        const uint32_t value = ref_larger(p, 3, smooth, 2 * x + (k & 1), 2 * y + (k >> 1));
        if (transparent && !value) continue;
        put[n++] = lut ? lut[value] : value;
    }
    if (n < 2) return false;
    *color             = 0;
    const int channels = channels_of(bits, shift, width);
    for (int c = 0; c < channels; ++c) {
        double sum = 0;
        for (int k = 0; k < n; ++k) sum += (put[k] >> shift[c]) & ((1u << width[c]) - 1u);
        *color |= (uint32_t)(sum / n + 0.5) << shift[c];
    }
    return true;
}

/* the first pixel a point of the source is in, and the one after the last */
static int from_3_2(int point)
{
    return ref_floor_div(3 * point, 2);
}

static int to_3_2(int point)
{
    return ref_floor_div(3 * point + 1, 2);
}

/* a region of the source put half again as large into the model; with `mask` its indices are how much of `ink` goes over it */
static void model_3_2(int x, int y, int rx, int ry, int rw, int rh, int smooth, unsigned turn, bool transparent, const uint16_t *lut, int bits, bool mask,
                      uint16_t ink)
{
    const ref_picture_t p = {source_values, SW, SH};
    const int           l = from_3_2(rx), r = to_3_2(rx + rw), t = from_3_2(ry), b = to_3_2(ry + rh);
    if (rw <= 0 || rh <= 0) return;
    for (int V = t; V < b; ++V) {
        for (int U = l; U < r; ++U) {
            if (U < 0 || V < 0 || U >= HALF_W || V >= HALF_H) continue;
            /* from the corner of the region, the way the turn takes it */
            const int a = turn & 1u ? r - 1 - U : U - l, c = turn & 2u ? b - 1 - V : V - t;
            const int dx = x + (turn & 4u ? c : a), dy = y + (turn & 4u ? a : c);
            if (dx < 0 || dy < 0 || dx >= DW || dy >= DH) continue;
            uint32_t color;
            if (!model_3_2_pixel(&p, smooth, U, V, transparent, mask ? NULL : lut, mask ? 8 : bits, &color)) continue;
            uint32_t *to = &model[dy * DW + dx];
            if (mask) {
                /* the weight of an index in 32 steps, each channel mixed by it */
                const uint32_t w = (color * 32u + 127u) / 255u;
                uint32_t       mixed = 0;
                int            shift[4], width[4];
                channels_of(16, shift, width);
                for (int k = 0; k < 3; ++k) {
                    const uint32_t m = (1u << width[k]) - 1u;
                    mixed |= ((((ink >> shift[k]) & m) * w + ((*to >> shift[k]) & m) * (32u - w)) >> 5) << shift[k];
                }
                color = mixed;
            }
            *to = color;
        }
    }
}

static void test_3_2(void)
{
    static const int depths[]  = {16, 8, 24, 18, 32, 4, 1, 12};
    static const int buffers[] = {64, 37, 9, 4};
    static uint16_t  lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)(i * 2654435761u >> 16);
    long drawn_rounds = 0, table_rounds = 0, mask_rounds = 0, holes = 0;
    for (int round = 0; round < 16000; ++round) {
        /* half of the rounds through a table, the others from depth to depth */
        const bool table = round & 1;
        const int  bits = table ? 16 : depths[round / 2 % 8], from_bits = table ? 8 : bits;
        pixel_bytes       = bits == 16 ? 2 : bits == 8 ? 1 : bits == 32 ? 4 : 3;
        dgx_screen_t *src = dgx_vscreen_init(SW, SH, (uint8_t)from_bits, DgxScreenRGB);
        /* few indices, for many neighbours to be equal; far apart, as a mask of 0 to 3 of 255 would put nothing */
        const int     kinds = rnd(0, 5) ? rnd(2, 4) : 200, amount = rnd(1, 85);
        /* every third picture is of patches of one color, as those of games are: a point mostly goes on with the one before it or above it */
        const bool patches = round % 3 == 0;
        int        kind_of[SW * SH];
        for (int i = 0; i < SW * SH; ++i) {
            int k = rnd(0, kinds - 1);
            if (patches && rnd(0, 24)) k = i >= SW && (i % SW == 0 || rnd(0, 7)) ? kind_of[i - SW] : i % SW ? kind_of[i - 1] : k;
            kind_of[i] = k;
            dgx_set_pixel(src, i % SW, i / SW, table ? (uint32_t)(kinds == 200 ? k : k * amount) : from_bits == 12 ? (uint32_t)(k * 0x3570) & 0xfff0u : spread(k, from_bits));
            source_values[i] = dgx_get_pixel(src, i % SW, i / SW);
        }
        const int  where = bits % 8 && bits != 18 ? 2 : rnd(0, 3);
        const bool fast = where == 1, display = where != 2;
        refuse_every    = 0;
        dgx_screen_t  *dst  = display ? panel_screen(bits, (size_t)buffers[rnd(0, 3)], fast, where == 3) : dgx_vscreen_init(DW, DH, (uint8_t)bits, DgxScreenRGB);
        const bool     mask = round % 4 == 3 && where >= 2;
        const uint32_t mark = display ? MARK & (bits == 16 ? 0xffffu : 0xffffffffu) : dgx_get_pixel(dst, 0, 0);
        for (int i = 0; i < DW * DH; ++i) model[i] = panel[i] = mark;
        const bool     transparent = rnd(0, 2) == 0;
        const int      kind = rnd(0, 2);
        const unsigned turn = (unsigned)rnd(0, 7);
        const bool     whole = rnd(0, 4) == 0;
        const int      rx = whole ? 0 : rnd(-3, SW), ry = whole ? 0 : rnd(-3, SH), rw = whole ? SW : rnd(0, SW + 4), rh = whole ? SH : rnd(0, SH + 4);
        const int      x = rnd(-HALF_W, DW), y = rnd(-HALF_H, DH);
        const uint32_t flags = (transparent ? DGX_VSCREEN_TRANSPARENT : 0) | DGX_VSCREEN_SCALE(1.5) | smooth_flag[kind] | DGX_VSCREEN_ORIENTED(turn) |
                               (mask ? DGX_VSCREEN_MASK : 0);
        windows = single_pixels = sent_pixels = 0;
        esp_err_t err;
        if (table) err = whole ? dgx_vscreen8_to_screen16(dst, x, y, src, lut, flags) : dgx_vscreen8_region_to_screen16(dst, x, y, src, rx, ry, rw, rh, lut, flags);
        else err = whole ? dgx_vscreen_to_screen(dst, x, y, src, flags) : dgx_vscreen_region_to_screen(dst, x, y, src, rx, ry, rw, rh, flags);
        CHECK(err == ESP_OK);
        model_3_2(x, y, rx, ry, rw, rh, ref_smooth_of[kind], turn, transparent, table ? lut : NULL, bits, mask, lut[255]);
        int wrong = 0, drawn = 0;
        for (int i = 0; i < DW * DH; ++i) {
            const uint32_t got = display ? panel[i] : dgx_get_pixel(dst, i % DW, i / DW);
            wrong += got != model[i];
            drawn += model[i] != mark;
        }
        if (wrong) {
            fprintf(stderr, "3:2: %d bits to %d, to %d, %s%s smooth %d turn %u, region %d,%d %dx%d at %d,%d: %d wrong\n", from_bits, bits, where,
                    transparent ? "transparent," : "", mask ? "mask," : "", kind, turn, rx, ry, rw, rh, x, y, wrong);
            ++check_failures;
        }
        /* through one window when nothing is left out, as any larger picture */
        if (display && !(transparent && where == 3) && !mask) CHECK(single_pixels == 0);
        if (display && !transparent && !mask) CHECK(windows <= 1);
        drawn_rounds += drawn > 0, table_rounds += table && drawn, mask_rounds += mask && drawn, holes += transparent && drawn;
        dgx_screen_destroy(&src);
        if (!display) dgx_screen_destroy(&dst);
    }
    CHECK(drawn_rounds > 6000 && table_rounds > 3000 && mask_rounds > 300 && holes > 2000);
}

/* a frame put region by region, wherever the regions are cut, is the frame put whole */
static void test_3_2_regions(void)
{
    static uint16_t lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)(i * 2654435761u >> 16);
    dgx_screen_t *src = dgx_vscreen_init(20, 14, 8, DgxScreenRGB);
    dgx_screen_t *whole = dgx_vscreen_init(30, 21, 16, DgxScreenRGB), *parts = dgx_vscreen_init(30, 21, 16, DgxScreenRGB);
    for (int round = 0; round < 300; ++round) {
        /* every other picture has long runs of one color */
        for (int i = 0; i < 20 * 14; ++i) {
            const int  x  = i % 20, y = i / 20;
            const bool on = round % 2 && x && rnd(0, 15);
            dgx_set_pixel(src, x, y, on ? dgx_get_pixel(src, x - 1, y ? y - 1 : 0) : (uint32_t)rnd(0, 3));
        }
        const uint32_t flags = DGX_VSCREEN_SCALE(1.5) | smooth_flag[rnd(0, 2)];
        const int      cx = rnd(1, 19), cy = rnd(1, 13);
        dgx_vscreen8_to_screen16(whole, 0, 0, src, lut, flags);
        dgx_fill_rectangle(parts, 0, 0, 30, 21, 0);
        for (int k = 0; k < 4; ++k) {
            const int rx = k & 1 ? cx : 0, ry = k & 2 ? cy : 0;
            dgx_vscreen8_region_to_screen16(parts, rx * 3 / 2, ry * 3 / 2, src, rx, ry, k & 1 ? 20 - cx : cx, k & 2 ? 14 - cy : cy, lut, flags);
        }
        CHECK(!memcmp(((dgx_vscreen_t *)whole)->v_array, ((dgx_vscreen_t *)parts)->v_array, 30u * 21u * 2u));
    }
    dgx_screen_destroy(&src), dgx_screen_destroy(&whole), dgx_screen_destroy(&parts);
}

/* mixed over what lies there and under an overlay layer: as the larger picture made first and then put so */
static void test_3_2_over(void)
{
    static uint16_t lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)(i * 2654435761u >> 16);
    dgx_screen_t *src = dgx_vscreen_init(SW, SH, 8, DgxScreenRGB), *larger = dgx_vscreen_init(HALF_W, HALF_H, 16, DgxScreenRGB);
    dgx_screen_t *at_once = dgx_vscreen_init(DW, DH, 16, DgxScreenRGB), *in_two = dgx_vscreen_init(DW, DH, 16, DgxScreenRGB);
    for (int round = 0; round < 400; ++round) {
        for (int i = 0; i < SW * SH; ++i) dgx_set_pixel(src, i % SW, i / SW, (uint32_t)rnd(0, 3));
        for (int i = 0; i < DW * DH; ++i) {
            const uint32_t under = (uint32_t)rnd(0, 0xffff);
            dgx_set_pixel(at_once, i % DW, i / DW, under), dgx_set_pixel(in_two, i % DW, i / DW, under);
        }
        dgx_screen_t *layers[2] = {dgx_vscreen_init(12, 9, 8, DgxScreenRGB), NULL};
        for (int i = 0; i < 12 * 9; ++i) dgx_set_pixel(layers[0], i % 12, i / 12, (uint32_t)rnd(0, 2));
        layers[1]          = dgx_vscreen_clone(layers[0]);
        const bool layered = round & 1;
        const int  lx = rnd(0, 20), ly = rnd(0, 15);
        if (layered) CHECK(dgx_overlay_set(at_once, layers[0], lx, ly, lut, 128) && dgx_overlay_set(in_two, layers[1], lx, ly, lut, 128));
        const uint32_t made = DGX_VSCREEN_SCALE(1.5) | smooth_flag[rnd(0, 2)], put = DGX_VSCREEN_ALPHA(rnd(0, 255));
        const int      x = rnd(-5, DW - 5), y = rnd(-5, DH - 5);
        dgx_vscreen8_to_screen16(at_once, x, y, src, lut, made | put);
        dgx_vscreen8_to_screen16(larger, 0, 0, src, lut, made);
        dgx_vscreen_to_screen(in_two, x, y, larger, put);
        CHECK(!memcmp(((dgx_vscreen_t *)at_once)->v_array, ((dgx_vscreen_t *)in_two)->v_array, DW * DH * 2u));
        dgx_overlay_clear(at_once), dgx_overlay_clear(in_two);
        dgx_screen_destroy(&layers[0]), dgx_screen_destroy(&layers[1]);
    }
    dgx_screen_destroy(&src), dgx_screen_destroy(&larger), dgx_screen_destroy(&at_once), dgx_screen_destroy(&in_two);
}

/* the scale of DGX_VSCREEN_SCALE() of any type of number, as a constant and not, and the fractions that are refused */
static void test_scale_values(void)
{
    static const uint32_t table[] = {DGX_VSCREEN_SCALE(1), DGX_VSCREEN_SCALE(1.0), DGX_VSCREEN_SCALE(4), DGX_VSCREEN_SCALE(4.0f), DGX_VSCREEN_SCALE(1.5),
                                     DGX_VSCREEN_SCALE(1.5f), DGX_VSCREEN_SCALE(300), DGX_VSCREEN_SCALE(480 / 320.0)};
    CHECK(table[0] == 0x100u && table[1] == table[0] && table[2] == 0x400u && table[3] == table[2] && table[6] == 0xff00u);
    CHECK(table[4] != table[0] && table[5] == table[4] && table[7] == table[4]);
    CHECK(DGX_VSCREEN_SCALE(0) == 0 && DGX_VSCREEN_SCALE(255) == 0xff00u && DGX_VSCREEN_SCALE(256.0) == 0xff00u && DGX_VSCREEN_SCALE(-1) == 0xff00u);
    /* a flag of its own beside those of every other kind */
    CHECK((table[4] & (DGX_VSCREEN_SMOOTH_SFX | DGX_VSCREEN_TRANSPARENT | DGX_VSCREEN_EXACT | DGX_VSCREEN_MASK | DGX_VSCREEN_ORIENTED(7) | DGX_VSCREEN_ALPHA(0))) == 0);
    for (int n = 0; n <= 255; ++n) {
        const float    f = (float)n;
        const double   d = n;
        const uint8_t  u = (uint8_t)n;
        const uint32_t whole = (uint32_t)n << 8;
        CHECK(DGX_VSCREEN_SCALE(n) == whole && DGX_VSCREEN_SCALE(f) == whole && DGX_VSCREEN_SCALE(d) == whole && DGX_VSCREEN_SCALE(u) == whole);
    }
    static uint16_t lut[256];
    dgx_screen_t   *src = dgx_vscreen_init(SW, SH, 8, DgxScreenRGB), *dst = dgx_vscreen_init(DW, DH, 16, DgxScreenRGB);
    dgx_screen_t   *same = dgx_vscreen_init(DW, DH, 8, DgxScreenRGB);
    dgx_fill_rectangle(src, 0, 0, SW, SH, 7);
    dgx_fill_rectangle(dst, 0, 0, DW, DH, 0);
    dgx_fill_rectangle(same, 0, 0, DW, DH, 0);
    lut[7] = 0x1234;
    static const float refused[] = {0.5f, 0.25f, 1.25f, 1.4f, 1.6f, 1.75f, 2.5f, 3.5f, 254.5f, 255.5f};
    for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        const uint32_t flags = DGX_VSCREEN_SCALE(refused[i]) | DGX_VSCREEN_SMOOTH;
        CHECK(dgx_vscreen8_to_screen16(dst, 0, 0, src, lut, flags) == ESP_ERR_INVALID_ARG);
        CHECK(dgx_vscreen8_region_to_screen16(dst, 0, 0, src, 1, 1, 3, 3, lut, flags) == ESP_ERR_INVALID_ARG);
        CHECK(dgx_vscreen_to_screen(same, 0, 0, src, flags) == ESP_ERR_INVALID_ARG);
        CHECK(dgx_vscreen_region_to_screen(same, 0, 0, src, 1, 1, 3, 3, flags) == ESP_ERR_INVALID_ARG);
    }
    CHECK(dgx_get_pixel(dst, 0, 0) == 0 && dgx_get_pixel(same, 0, 0) == 0);
    float half_again = 1.5f;
    CHECK(dgx_vscreen8_to_screen16(dst, 0, 0, src, lut, DGX_VSCREEN_SCALE(half_again)) == ESP_OK && dgx_get_pixel(dst, HALF_W - 1, HALF_H - 1) == 0x1234u &&
          dgx_get_pixel(dst, HALF_W, HALF_H - 1) == 0);
    dgx_screen_destroy(&src), dgx_screen_destroy(&dst), dgx_screen_destroy(&same);
}

int main(void)
{
    test_scale_values();
    test_same_depth();
    test_lut();
    test_pages();
    test_old_calls();
    test_far();
    test_no_buffer();
    test_odd_address();
    test_onto_itself();
    test_3_2();
    test_3_2_regions();
    test_3_2_over();
    CHECK_DONE();
}

DGX_DEPRECATED_USE_END

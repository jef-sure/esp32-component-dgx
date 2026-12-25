/*
 * vscreen.c
 *
 *  A virtual screen: a picture in memory, drawn on as on any screen.
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_arch.h"
#include "dgx_bits.h"
#include "dgx_pixels.h"
#include "dgx_draw.h"
#include "dgx_screen_functions.h"
#include "dgx_vscreen.h"
#include "dgx_overlay_priv.h"
#include "dgx_vscreen_priv.h"
#include "../dgx_clip_priv.h"
#include "../draw/dgx_draw_priv.h"

/* dgx_vscreen_t is defined publicly in dgx_vscreen.h; what moves pictures between screens is in transfer.c */

static const char TAG[] = "DGX V-Screen";

/*
 * The cache in front of the PSRAM of an ESP32-P4, its second level: the one
 * chip where a screen whose column the cache does not hold was measured,
 * see "The same board turned" in docs/benchmarks-en.md.
 */
#if defined(ESP_PLATFORM) && CONFIG_IDF_TARGET_ESP32P4
#include "esp_memory_utils.h"
#ifdef CONFIG_CACHE_L2_CACHE_SIZE
#define DGX_VSCREEN_CACHE_BYTES CONFIG_CACHE_L2_CACHE_SIZE
#else
#define DGX_VSCREEN_CACHE_BYTES 0x20000
#endif
#ifdef CONFIG_CACHE_L2_CACHE_LINE_SIZE
#define DGX_VSCREEN_CACHE_LINE CONFIG_CACHE_L2_CACHE_LINE_SIZE
#else
#define DGX_VSCREEN_CACHE_LINE 64
#endif
#endif

/*
 * The window of write_area(), cut by the screen as a display behind a bus
 * cuts it. A window that lies off the screen is no window: what is written
 * into it goes nowhere, not into the window before. It is marked so by a
 * left edge past the right one.
 */
static void dgx_vscreen_set_area(dgx_screen_t *_scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    dgx_vscreen_t *scr = (dgx_vscreen_t *)_scr;
    if (left > right) DGX_INT_SWAP(left, right);
    if (top > bottom) DGX_INT_SWAP(top, bottom);
    if (left >= scr->base.width || top >= scr->base.height) {
        scr->area.left = 1, scr->area.right = 0;
        return;
    }
    if (right >= scr->base.width) right = (uint16_t)(scr->base.width - 1);
    if (bottom >= scr->base.height) bottom = (uint16_t)(scr->base.height - 1);
    scr->area.left     = left;
    scr->area.right    = right;
    scr->area.top      = top;
    scr->area.bottom   = bottom;
    scr->area.x_offset = left;
    scr->area.y_offset = top;
}

static inline void _dgx_move_to_next_area_pixel_v(dgx_screen_t *_scr)
{
    dgx_vscreen_t *scr = (dgx_vscreen_t *)_scr;
    if (scr->area.x_offset >= scr->area.right) {
        scr->area.x_offset = scr->area.left;
        if (scr->area.y_offset >= scr->area.bottom) {
            scr->area.y_offset = scr->area.top;
        } else {
            scr->area.y_offset++;
        }
    } else {
        scr->area.x_offset++;
    }
}

/*
 * The pixels that went into the window, from (x, y) on, marked as changed,
 * so that a screen that sends what has changed, such as the copy of an
 * AXS15231B or a CO5300, sends them: part of one row, whole rows, or the
 * whole window when they went round it.
 */
static void dgx_vscreen_area_touch(dgx_screen_t *_scr, uint16_t x, uint16_t y, uint32_t pixels)
{
    const dgx_vscreen_t *scr   = (const dgx_vscreen_t *)_scr;
    const uint32_t       width = (uint32_t)(scr->area.right - scr->area.left) + 1u;
    const uint32_t       ahead = (uint32_t)(scr->area.right - x) + 1u + (uint32_t)(scr->area.bottom - y) * width;
    if (!pixels) return;
    if (pixels > ahead) {
        dgx_screen_touch_inside(_scr, scr->area.left, scr->area.right, scr->area.top, scr->area.bottom);
    } else if (pixels <= (uint32_t)(scr->area.right - x) + 1u) {
        dgx_screen_touch_inside(_scr, x, x + (int)pixels - 1, y, y);
    } else {
        const uint32_t past = pixels - ((uint32_t)(scr->area.right - x) + 1u);
        dgx_screen_touch_inside(_scr, scr->area.left, scr->area.right, y, y + (int)((past + width - 1u) / width));
    }
}

static void dgx_vscreen_write_area(dgx_screen_t *_scr, uint8_t *data, uint32_t lenbits)
{
    dgx_vscreen_t *scr   = (dgx_vscreen_t *)_scr;
    const uint8_t  bytes = dgx_vscreen_pixel_bytes(_scr->color_bits);
    if (scr->area.left > scr->area.right) return; /* the window lies off the screen */
    const uint16_t x0 = scr->area.x_offset, y0 = scr->area.y_offset;
    if (bytes) {
        /* pixels of whole bytes lie in memory as they do in a buffer: what falls on a row of the window goes at once */
        for (uint32_t pixels = lenbits / (8u * bytes); pixels;) {
            const uint16_t x   = scr->area.x_offset;
            uint32_t       run = x < scr->area.right ? (uint32_t)(scr->area.right - x) + 1u : 1u;
            if (run > pixels) run = pixels;
            memcpy(DGX_VSCR_PTR(scr, DGX_VSCR_OFFSET(scr, x, scr->area.y_offset)), data, run * bytes);
            data += run * bytes;
            pixels -= run;
            scr->area.x_offset = (uint16_t)(x + run - 1u);
            _dgx_move_to_next_area_pixel_v(_scr);
        }
        /* marked once they are there: outside a batch a screen that sends them does at once */
        dgx_vscreen_area_touch(_scr, x0, y0, lenbits / (8u * bytes));
        return;
    }
    int            idx        = 0;
    uint32_t       written    = 0;
    const uint32_t pixel_bits = _scr->color_bits;
    while (lenbits >= pixel_bits) {
        uint32_t offset = DGX_VSCR_OFFSET(scr, scr->area.x_offset, scr->area.y_offset);
        uint8_t *lp     = DGX_VSCR_PTR(scr, offset);
        uint32_t color  = dgx_read_buf_value(_scr->color_bits, &data, idx);
        ++idx;
        dgx_fill_buf_value(_scr->color_bits, lp, offset, color);
        _dgx_move_to_next_area_pixel_v(_scr);
        lenbits -= pixel_bits;
        ++written;
    }
    dgx_vscreen_area_touch(_scr, x0, y0, written);
}
/*
 * A pixel at a depth of `bits`. The depth is known when the screen is made,
 * and each depth gets its own function with it as a constant: the place of
 * the pixel and the way it is stored are worked out with no test of the depth
 * at every pixel, which is a third of the time of a pixel set alone.
 */
static inline __attribute__((always_inline)) void dgx_vscreen_put_pixel(dgx_screen_t *_scr, int x, int y, uint32_t color, uint8_t bits)
{
    dgx_vscreen_t *scr = (dgx_vscreen_t *)_scr;
    if (!dgx_clip_has(_scr, x, y)) return;
    uint32_t offset = DGX_VSCR_OFFSET(scr, x, y);
    uint8_t *lp     = DGX_VSCR_PTR_BITS(scr, offset, bits);
    dgx_fill_buf_value(bits, lp, offset, color);
    dgx_screen_touch_inside(_scr, x, x, y, y);
}

static void dgx_vscreen_set_pixel(dgx_screen_t *_scr, int x, int y, uint32_t color)
{
    dgx_vscreen_put_pixel(_scr, x, y, color, _scr->color_bits);
}

#define DGX_VSCREEN_SET_PIXEL_OF(bits)                                                             \
    static void dgx_vscreen_set_pixel_##bits(dgx_screen_t *_scr, int x, int y, uint32_t color)     \
    {                                                                                              \
        dgx_vscreen_put_pixel(_scr, x, y, color, bits);                                            \
    }
DGX_VSCREEN_SET_PIXEL_OF(1)
DGX_VSCREEN_SET_PIXEL_OF(4)
DGX_VSCREEN_SET_PIXEL_OF(8)
DGX_VSCREEN_SET_PIXEL_OF(12)
DGX_VSCREEN_SET_PIXEL_OF(16)
DGX_VSCREEN_SET_PIXEL_OF(18)
DGX_VSCREEN_SET_PIXEL_OF(24)
DGX_VSCREEN_SET_PIXEL_OF(32)

/* set_pixel of a virtual screen of the depth */
static dgx_scr_draw_pixel_func dgx_vscreen_set_pixel_of(uint8_t color_bits)
{
    switch (color_bits) {
    case 1: return dgx_vscreen_set_pixel_1;
    case 4: return dgx_vscreen_set_pixel_4;
    case 8: return dgx_vscreen_set_pixel_8;
    case 12: return dgx_vscreen_set_pixel_12;
    case 16: return dgx_vscreen_set_pixel_16;
    case 18: return dgx_vscreen_set_pixel_18;
    case 24: return dgx_vscreen_set_pixel_24;
    case 32: return dgx_vscreen_set_pixel_32;
    default: return dgx_vscreen_set_pixel;
    }
}

static uint32_t dgx_vscreen_get_pixel(dgx_screen_t *_scr, int x, int y)
{
    dgx_vscreen_t *scr = (dgx_vscreen_t *)_scr;
    if (x < 0 || y < 0 || x >= _scr->width || y >= _scr->height) return 0;
    uint32_t offset = DGX_VSCR_OFFSET(scr, x, y);
    uint8_t *lp     = DGX_VSCR_PTR(scr, offset);
    uint32_t color  = dgx_read_buf_value(_scr->color_bits, &lp, offset);
    return color;
}

bool dgx_vscreen_is_linear(const dgx_screen_t *scr)
{
    return scr && scr->get_pixel == dgx_vscreen_get_pixel;
}

static void dgx_vscreen_wait_buffer_dummy(dgx_screen_t *_scr)
{
}
static void dgx_vscreen_screen_destroy(dgx_screen_t **_pscr)
{
    if (*_pscr) {
        dgx_vscreen_t *scr = (dgx_vscreen_t *)(*_pscr);
        free(scr->v_array);
        free(*_pscr);
        *_pscr = 0;
    }
}

/* the memory of dgx_vscreen_from_array() stays with its owner */
static void dgx_vscreen_array_destroy(dgx_screen_t **_pscr)
{
    free(*_pscr);
    *_pscr = 0;
}

/* a row of w pixels from (x, y) in memory, of a depth of whole bytes: no clip, nothing marked */
static inline __attribute__((always_inline)) void dgx_vscreen_put_row(dgx_vscreen_t *scr, int x, int y, int w, uint32_t color, uint8_t bits)
{
    const size_t bytes = bits == 18 ? 3u : bits / 8u;
    uint8_t     *lp    = scr->v_array + ((size_t)y * (size_t)scr->base.width + (size_t)x) * bytes;
    if (bits == 8) {
        /* the runs of a line are a pixel or a few: a call of memset() costs more than they do */
        if (w < 8) {
            for (int k = 0; k < w; ++k) lp[k] = (uint8_t)color;
        } else {
            memset(lp, (int)color, (size_t)w);
        }
    } else if (bits != 16) {
        dgx_fill_pixels(bits, lp, 0, (uint32_t)w, color);
    } else if (w < 8) {
        const uint8_t hi = (uint8_t)(color >> 8), lo = (uint8_t)color;
        for (int k = 0; k < w; ++k, lp += 2) lp[0] = hi, lp[1] = lo;
    } else {
        dgx_fill_pixels_16(lp, (uint32_t)w, color);
    }
}

/* a column of h pixels from (x, y) in memory, of a depth of whole bytes: no clip, nothing marked */
static inline __attribute__((always_inline)) void dgx_vscreen_put_column(dgx_vscreen_t *scr, int x, int y, int h, uint32_t color, uint8_t bits)
{
    const size_t bytes = bits == 18 ? 3u : bits / 8u;
    const size_t pitch = (size_t)scr->base.width * bytes;
    uint8_t     *lp    = scr->v_array + (size_t)y * pitch + (size_t)x * bytes;
    switch (bytes) {
    case 1:
        for (int k = 0; k < h; ++k, lp += pitch) lp[0] = (uint8_t)color;
        break;
    case 2:
        for (int k = 0; k < h; ++k, lp += pitch) lp[0] = (uint8_t)(color >> 8), lp[1] = (uint8_t)color;
        break;
    case 3:
        for (int k = 0; k < h; ++k, lp += pitch) lp[0] = (uint8_t)(color >> 16), lp[1] = (uint8_t)(color >> 8), lp[2] = (uint8_t)color;
        break;
    default:
        for (int k = 0; k < h; ++k, lp += pitch) dgx_fill_buf_value_32(lp, 0, color);
        break;
    }
}

static void dgx_vscreen_fill_rectangle(dgx_screen_t *_scr, int x, int y, int w, int h, uint32_t color)
{
    dgx_vscreen_t *scr = (dgx_vscreen_t *)_scr;
    /* a negative width or height goes to the left of x or up from y, as on a display behind a bus */
    if (w < 0) x += w, w = -w;
    if (h < 0) y += h, h = -h;
    /*
     * A row and a column first. Lines and circles are made of them, and for
     * one of a few pixels the checks a rectangle needs cost more than the
     * pixels; a column taken as rows of one pixel costs several times more.
     * Depths where pixels share bytes go the common way.
     */
    const uint8_t bits = _scr->color_bits;
    const int     cl = dgx_clip_left(_scr), cr = dgx_clip_right(_scr), ct = dgx_clip_top(_scr), cb = dgx_clip_bottom(_scr);
    if ((h == 1 || w == 1) && bits >= 8 && bits != 12) {
        if (h == 1) {
            if (y < ct || y >= cb) return;
            if (x < cl) {
                w -= cl - x;
                x = cl;
            }
            if (x + w > cr) w = cr - x;
            if (w <= 0) return;
            dgx_vscreen_put_row(scr, x, y, w, color, bits);
            dgx_screen_touch_inside(_scr, x, x + w - 1, y, y);
            return;
        }
        if (x < cl || x >= cr) return;
        if (y < ct) {
            h -= ct - y;
            y = ct;
        }
        if (y + h > cb) h = cb - y;
        if (h <= 0) return;
        dgx_vscreen_put_column(scr, x, y, h, color, bits);
        dgx_screen_touch_inside(_scr, x, x, y, y + h - 1);
        return;
    }
    if (x < cl) {
        w -= cl - x;
        x = cl;
    }
    if (x + w > cr) {
        w = cr - x;
    }
    if (y < ct) {
        h -= ct - y;
        y = ct;
    }
    if (y + h > cb) {
        h = cb - y;
    }
    if (h <= 0 || w <= 0) return;
    if (x == 0 && w == _scr->width && y == 0 && h == _scr->height && color == 0) {
        uint32_t asize = dgx_color_points_to_bytes(_scr->color_bits, _scr->width * _scr->height);
        memset(scr->v_array, 0, asize);
    } else if (_scr->color_bits == 16 && w < 8) {
        /*
         * Short rows: the runs of a line, the caps of a circle, a column. Two bytes a pixel
         * set in place cost less than a fill by words set up for each row.
         */
        const uint8_t hi    = (uint8_t)(color >> 8), lo = (uint8_t)color;
        const size_t  pitch = (size_t)_scr->width * 2u;
        uint8_t      *row   = scr->v_array + (size_t)y * pitch + (size_t)x * 2u;
        for (int i = 0; i < h; ++i, row += pitch) {
            uint8_t *lp = row;
            for (int k = 0; k < w; ++k, lp += 2) lp[0] = hi, lp[1] = lo;
        }
    } else if (_scr->color_bits == 16) {
        /* longer rows by words, all the rows in one call */
        const size_t pitch = (size_t)_scr->width * 2u;
        dgx_fill_rows_16(scr->v_array + (size_t)y * pitch + (size_t)x * 2u, pitch, (uint32_t)w, (uint32_t)h, color);
    } else {
        for (int i = 0; i < h; ++i) {
            uint32_t offset = DGX_VSCR_OFFSET(scr, x, y + i);
            if (_scr->color_bits == 1) {
                dgx_fill_bits_msb(scr->v_array, offset, (size_t)w, color != 0);
                continue;
            }
            uint8_t *lp = DGX_VSCR_PTR(scr, offset);
            if (_scr->color_bits == 8) {
                memset(lp, (int)color, (size_t)w); // a byte a pixel: nothing to work out
                continue;
            }
            dgx_fill_pixels(_scr->color_bits, lp, offset, (uint32_t)w, color);
        }
    }
    dgx_screen_touch_inside(_scr, x, x + w - 1, y, y + h - 1);
}
/* a depth the pixels of a virtual screen are kept in, and a size that has pixels */
static bool dgx_vscreen_fits(int width, int height, uint8_t color_bits)
{
    switch (color_bits) {
    case 1:
    case 4:
    case 8:
    case 12:
    case 16:
    case 18:
    case 24:
    case 32:
        break;
    default:
        ESP_LOGE(TAG, "a virtual screen of %u bits a pixel cannot be: 1, 4, 8, 12, 16, 18, 24 or 32", (unsigned)color_bits);
        return false;
    }
    if (width <= 0 || height <= 0) {
        ESP_LOGE(TAG, "a virtual screen of %dx%d has no pixels", width, height);
        return false;
    }
    return true;
}

/*
 * A slanted line of a screen of whole bytes a pixel, walked as every screen
 * walks it, DGX_LINE_WALK(), so that it has the same pixels: its runs go
 * straight into memory, cut by the clip, and what they changed is marked once
 * for the whole line. A run through the rectangles of the screen would be a
 * call, the checks of a rectangle and a mark each, and a steep line is many
 * runs of a pixel or two. A point, a row or a column goes as on every screen.
 */
typedef struct {
    dgx_vscreen_t *scr;
    uint32_t       color;
    int            cl, cr, ct, cb; /* the clip */
    int            l, r, t, b;     /* what has been drawn, both ends included */
} dgx_vscreen_line_t;

static inline __attribute__((always_inline)) void dgx_vscreen_line_row(dgx_vscreen_line_t *ln, int xa, int xb, int y, uint8_t bits)
{
    if (xa > xb) DGX_INT_SWAP(xa, xb);
    if (y < ln->ct || y >= ln->cb) return;
    if (xa < ln->cl) xa = ln->cl;
    if (xb >= ln->cr) xb = ln->cr - 1;
    if (xa > xb) return;
    dgx_vscreen_put_row(ln->scr, xa, y, xb - xa + 1, ln->color, bits);
    if (xa < ln->l) ln->l = xa;
    if (xb > ln->r) ln->r = xb;
    if (y < ln->t) ln->t = y;
    if (y > ln->b) ln->b = y;
}

static inline __attribute__((always_inline)) void dgx_vscreen_line_column(dgx_vscreen_line_t *ln, int x, int ya, int yb, uint8_t bits)
{
    if (ya > yb) DGX_INT_SWAP(ya, yb);
    if (x < ln->cl || x >= ln->cr) return;
    if (ya < ln->ct) ya = ln->ct;
    if (yb >= ln->cb) yb = ln->cb - 1;
    if (ya > yb) return;
    dgx_vscreen_put_column(ln->scr, x, ya, yb - ya + 1, ln->color, bits);
    if (x < ln->l) ln->l = x;
    if (x > ln->r) ln->r = x;
    if (ya < ln->t) ln->t = ya;
    if (yb > ln->b) ln->b = yb;
}

static inline __attribute__((always_inline)) void dgx_vscreen_draw_line_at(dgx_screen_t *_scr, int x1, int y1, int x2, int y2, uint32_t color, uint8_t bits)
{
    if (x1 == x2 || y1 == y2) {
        dgx_draw_line_runs(_scr, x1, y1, x2, y2, color);
        return;
    }
    if (dgx_clip_misses(_scr, DGX_MIN(x1, x2), DGX_MAX(x1, x2), DGX_MIN(y1, y2), DGX_MAX(y1, y2))) return;
    dgx_vscreen_line_t ln = {
        .scr   = (dgx_vscreen_t *)_scr,
        .color = color,
        .cl    = dgx_clip_left(_scr),
        .cr    = dgx_clip_right(_scr),
        .ct    = dgx_clip_top(_scr),
        .cb    = dgx_clip_bottom(_scr),
        .l     = INT32_MAX,
        .r     = INT32_MIN,
        .t     = INT32_MAX,
        .b     = INT32_MIN,
    };
#define DGX_VLINE_ROW(xa, xb, y)    dgx_vscreen_line_row(&ln, xa, xb, y, bits)
#define DGX_VLINE_COLUMN(x, ya, yb) dgx_vscreen_line_column(&ln, x, ya, yb, bits)
#define DGX_VLINE_PIXEL(x, y)       dgx_vscreen_line_row(&ln, x, x, y, bits)
    DGX_LINE_WALK(x1, y1, x2, y2, DGX_VLINE_ROW, DGX_VLINE_COLUMN, DGX_VLINE_PIXEL);
#undef DGX_VLINE_ROW
#undef DGX_VLINE_COLUMN
#undef DGX_VLINE_PIXEL
    if (ln.l <= ln.r) dgx_screen_touch_inside(_scr, ln.l, ln.r, ln.t, ln.b);
}

/* the outline of a circle the same way: the walk of every screen, the runs into memory, one mark */
static inline __attribute__((always_inline)) void dgx_vscreen_circle_at(dgx_screen_t *_scr, int x, int y, int r, uint32_t color, uint8_t bits)
{
    if (r < 0) return;
    if (dgx_clip_misses(_scr, x - r, x + r, y - r, y + r)) return;
    if (r == 0) {
        _scr->set_pixel(_scr, x, y, color);
        return;
    }
    dgx_vscreen_line_t ln = {
        .scr   = (dgx_vscreen_t *)_scr,
        .color = color,
        .cl    = dgx_clip_left(_scr),
        .cr    = dgx_clip_right(_scr),
        .ct    = dgx_clip_top(_scr),
        .cb    = dgx_clip_bottom(_scr),
        .l     = INT32_MAX,
        .r     = INT32_MIN,
        .t     = INT32_MAX,
        .b     = INT32_MIN,
    };
#define DGX_VLINE_ROW(xa, xb, y_)    dgx_vscreen_line_row(&ln, xa, xb, y_, bits)
#define DGX_VLINE_COLUMN(x_, ya, yb) dgx_vscreen_line_column(&ln, x_, ya, yb, bits)
#define DGX_VLINE_EIGHTHS(yoff, xa, xb) DGX_CIRCLE_EIGHTHS(x, y, yoff, xa, xb, DGX_VLINE_ROW, DGX_VLINE_COLUMN)
    DGX_CIRCLE_WALK(r, DGX_VLINE_EIGHTHS);
#undef DGX_VLINE_ROW
#undef DGX_VLINE_COLUMN
#undef DGX_VLINE_EIGHTHS
    if (ln.l <= ln.r) dgx_screen_touch_inside(_scr, ln.l, ln.r, ln.t, ln.b);
}

#define DGX_VSCREEN_DRAW_LINE_OF(bits)                                                                           \
    static void dgx_vscreen_draw_line_##bits(dgx_screen_t *_scr, int x1, int y1, int x2, int y2, uint32_t color) \
    {                                                                                                            \
        dgx_vscreen_draw_line_at(_scr, x1, y1, x2, y2, color, bits);                                             \
    }
DGX_VSCREEN_DRAW_LINE_OF(8)
DGX_VSCREEN_DRAW_LINE_OF(16)
DGX_VSCREEN_DRAW_LINE_OF(18)
DGX_VSCREEN_DRAW_LINE_OF(24)
DGX_VSCREEN_DRAW_LINE_OF(32)

#define DGX_VSCREEN_CIRCLE_OF(bits)                                                             \
    static void dgx_vscreen_circle_##bits(dgx_screen_t *_scr, int x, int y, int r, uint32_t color) \
    {                                                                                           \
        dgx_vscreen_circle_at(_scr, x, y, r, color, bits);                                      \
    }
DGX_VSCREEN_CIRCLE_OF(8)
DGX_VSCREEN_CIRCLE_OF(16)
DGX_VSCREEN_CIRCLE_OF(18)
DGX_VSCREEN_CIRCLE_OF(24)
DGX_VSCREEN_CIRCLE_OF(32)

/* circle of a virtual screen of the depth: its own where pixels are whole bytes, that of every screen elsewhere */
static dgx_scr_circle_func dgx_vscreen_circle_of(uint8_t color_bits)
{
    switch (color_bits) {
    case 8: return dgx_vscreen_circle_8;
    case 16: return dgx_vscreen_circle_16;
    case 18: return dgx_vscreen_circle_18;
    case 24: return dgx_vscreen_circle_24;
    case 32: return dgx_vscreen_circle_32;
    default: return dgx_draw_circle_runs;
    }
}

/* draw_line of a virtual screen of the depth: its own where pixels are whole bytes, that of every screen elsewhere */
static dgx_scr_line_func dgx_vscreen_draw_line_of(uint8_t color_bits)
{
    switch (color_bits) {
    case 8: return dgx_vscreen_draw_line_8;
    case 16: return dgx_vscreen_draw_line_16;
    case 18: return dgx_vscreen_draw_line_18;
    case 24: return dgx_vscreen_draw_line_24;
    case 32: return dgx_vscreen_draw_line_32;
    default: return dgx_draw_line_runs;
    }
}

// A virtual screen with no pixels yet
static dgx_vscreen_t *dgx_vscreen_without_array(int width, int height, uint8_t color_bits, dgx_color_order_t cbo)
{
    if (!dgx_vscreen_fits(width, height, color_bits)) return 0;
    dgx_vscreen_t *scr = (dgx_vscreen_t *)calloc(1, sizeof(dgx_vscreen_t));
    if (!scr) {
        ESP_LOGE(TAG, "Screen structure memory allocation failed");
        return 0;
    }
    scr->base.cg_row_shift    = 0;
    scr->base.cg_col_shift    = 0;
    scr->base.width           = width;
    scr->base.height          = height;
    scr->base.color_bits      = color_bits;
    scr->base.rgb_order       = cbo;
    scr->base.dir_x           = DgxScreenLeftRight;
    scr->base.dir_y           = DgxScreenTopBottom;
    scr->base.swap_xy         = false;
    scr->base.screen_name     = "V-SCREEN";
    scr->base.screen_submodel = 0;
    // must be set before dgx_scr_init_slow_bus_optimized_funcs(), which takes subtype 0 for a screen with a bus
    scr->base.screen_subtype  = DgxVirtualScreen;
    dgx_screen_dirty_clear(&scr->base); /* nothing changed yet */
    // lines and circles are those of every screen, made of the pixels and the rectangles of this one
    dgx_scr_init_slow_bus_optimized_funcs(&scr->base);
    scr->base.destroy         = dgx_vscreen_screen_destroy;
    scr->base.set_pixel       = dgx_vscreen_set_pixel_of(color_bits);
    scr->base.fill_rectangle  = dgx_vscreen_fill_rectangle;
    scr->base.draw_line       = dgx_vscreen_draw_line_of(color_bits);
    scr->base.circle          = dgx_vscreen_circle_of(color_bits);
    scr->base.get_pixel       = dgx_vscreen_get_pixel;
    scr->base.set_area        = dgx_vscreen_set_area;
    scr->base.write_area      = dgx_vscreen_write_area;
    scr->base.wait     = dgx_vscreen_wait_buffer_dummy;
    scr->base.update_screen   = dgx_screen_update_nothing;
    return scr;
}

dgx_screen_t *dgx_vscreen_init_with(int width, int height, uint8_t color_bits, dgx_color_order_t cbo, dgx_bus_malloc_func alloc)
{
    dgx_vscreen_t *scr = dgx_vscreen_without_array(width, height, color_bits, cbo);
    if (!scr) return 0;
    uint32_t asize = dgx_color_points_to_bytes(color_bits, width * height);
    scr->v_array   = alloc ? alloc(asize) : (uint8_t *)calloc(asize, 1);
    if (!scr->v_array) {
        ESP_LOGE(TAG, "Impossible to allocation memory");
        free(scr);
        return 0;
    }
    if (alloc) memset(scr->v_array, 0, asize);
    return (dgx_screen_t *)scr;
}

uint32_t dgx_vscreen_width_for_cache(int width, int height, uint8_t color_bits, uint32_t cache_bytes, uint32_t line_bytes, uint32_t *rows_held)
{
    if (width <= 0 || height <= 0 || !cache_bytes || !line_bytes) return 0;
    const uint64_t bits  = color_bits == 18 ? 24u : color_bits; /* 18 bits are kept in three bytes */
    const uint64_t line  = (uint64_t)line_bytes * 8u, cache = (uint64_t)cache_bytes * 8u;
    const uint64_t row   = (uint64_t)width * bits; /* bits from a row to the next */
    const uint64_t power = row & (~row + 1u);      /* the largest power of two the length of a row divides by */
    if (power <= line) return 0;                   /* a column reaches every set of the cache */
    const uint64_t held = cache / power ? cache / power : 1u;
    if ((uint64_t)height <= held) return 0;
    if (rows_held) *rows_held = (uint32_t)held;
    /* a line that leans by the added pixels a row has crossed the width in half of the rows held */
    uint64_t more = (((uint64_t)width * 2u + held - 1u) / held + 7u) / 8u * 8u;
    for (int tries = 0; tries < 64; ++tries, more += 8u) {
        const uint64_t wider = ((uint64_t)width + more) * bits;
        if ((wider & (~wider + 1u)) <= line) break;
    }
    return (uint32_t)((uint64_t)width + more);
}

// Initialize the display
dgx_screen_t *dgx_vscreen_init(int width, int height, uint8_t color_bits, dgx_color_order_t cbo)
{
    dgx_screen_t *scr = dgx_vscreen_init_with(width, height, color_bits, cbo, NULL);
#ifdef DGX_VSCREEN_CACHE_BYTES
    /* the memory came from the heap: only now is it known whether the screen lies in PSRAM */
    uint32_t       rows  = 0;
    const uint32_t wider = scr && esp_ptr_external_ram(((dgx_vscreen_t *)scr)->v_array)
                               ? dgx_vscreen_width_for_cache(width, height, color_bits, DGX_VSCREEN_CACHE_BYTES, DGX_VSCREEN_CACHE_LINE, &rows)
                               : 0;
    if (wider) {
        const unsigned bits = color_bits == 18 ? 24u : color_bits;
        ESP_LOGW(TAG,
                 "a screen of %dx%d at %u bits in PSRAM has rows of %u bytes: the cache holds %u rows of a column, and a line down the screen costs "
                 "about 1 us a pixel. Make it %u wide, clip it to %d and send that region: see docs/cookbook-en.md, \"When lines down a virtual "
                 "screen are slow\"",
                 width, height, (unsigned)color_bits, (unsigned)(((uint32_t)width * bits + 7u) / 8u), (unsigned)rows, (unsigned)wider, width);
    }
#endif
    return scr;
}

dgx_screen_t *dgx_vscreen_from_array(void *v_array, int width, int height, uint8_t color_bits, dgx_color_order_t cbo)
{
    if (!v_array || width <= 0 || height <= 0) {
        ESP_LOGE(TAG, "dgx_vscreen_from_array: no memory, or a size of no pixels");
        return 0;
    }
    dgx_vscreen_t *scr = dgx_vscreen_without_array(width, height, color_bits, cbo);
    if (!scr) return 0;
    scr->base.destroy = dgx_vscreen_array_destroy;
    scr->v_array      = (uint8_t *)v_array;
    return (dgx_screen_t *)scr;
}

esp_err_t dgx_vscreen_array_set(dgx_screen_t *_scr, void *pixels, int width, int height)
{
    /*
     * Another screen would lose its own memory. A layer over this screen,
     * or this screen laid over another, keeps where the pixels lie and their
     * size; a layer taken away has left only the place it changed, which is
     * forgotten with the rest.
     */
    const dgx_overlay_t *overlay = _scr->overlay;
    const bool           laid    = overlay && (overlay->display != _scr || overlay->layer);
    if (_scr->destroy != dgx_vscreen_array_destroy || laid || !pixels || !dgx_vscreen_fits(width, height, _scr->color_bits)) {
        ESP_LOGE(TAG, "dgx_vscreen_array_set: not a free screen of dgx_vscreen_from_array(), no memory, or a size of no pixels");
        return ESP_ERR_INVALID_ARG;
    }
    if (overlay) dgx_overlay_forget(_scr);
    dgx_vscreen_t *scr = (dgx_vscreen_t *)_scr;
    scr->v_array       = (uint8_t *)pixels;
    _scr->width        = width;
    _scr->height       = height;
    /* the window, the dirty area and the clip are of the old pixels, and may lie outside the new ones */
    memset(&scr->area, 0, sizeof(scr->area));
    dgx_screen_dirty_clear(_scr);
    dgx_screen_unclip(_scr);
    return ESP_OK;
}

esp_err_t dgx_vscreen_copy(dgx_screen_t *_scr_dst, dgx_screen_t *_scr_src)
{
    if (_scr_src->height != _scr_dst->height || _scr_src->width != _scr_dst->width || _scr_src->color_bits != _scr_dst->color_bits) return ESP_ERR_INVALID_ARG;
    if (_scr_src->screen_subtype != DgxVirtualScreen && _scr_src->screen_subtype != DgxVirtualBackScreen) {
        ESP_LOGE(TAG, "dgx_vscreen_copy: source is not virtual");
        return ESP_ERR_INVALID_ARG;
    }
    if (_scr_dst->screen_subtype != DgxVirtualScreen && _scr_dst->screen_subtype != DgxVirtualBackScreen) {
        ESP_LOGE(TAG, "dgx_vscreen_copy: destination is not virtual");
        return ESP_ERR_INVALID_ARG;
    }
    if (!dgx_vscreen_is_linear(_scr_src) || !dgx_vscreen_is_linear(_scr_dst)) {
        ESP_LOGE(TAG, "dgx_vscreen_copy: screens with a non-linear buffer layout are not supported");
        return ESP_ERR_NOT_SUPPORTED;
    }
    dgx_vscreen_t *scr_dst = (dgx_vscreen_t *)_scr_dst;
    dgx_vscreen_t *scr_src = (dgx_vscreen_t *)_scr_src;
    if (!scr_dst->v_array || !scr_src->v_array) return ESP_ERR_INVALID_ARG;
    if (!dgx_clip_is_whole(_scr_dst)) {
        /* only the clip of the destination changes: its rows, by the transfer that keeps to it */
        const int cl = dgx_clip_left(_scr_dst), ct = dgx_clip_top(_scr_dst);
        return dgx_vscreen_region_to_screen(_scr_dst, cl, ct, _scr_src, cl, ct, dgx_clip_right(_scr_dst) - cl, dgx_clip_bottom(_scr_dst) - ct, 0);
    }
    uint32_t asize = dgx_color_points_to_bytes(_scr_src->color_bits, _scr_src->width * _scr_src->height);
    memcpy(scr_dst->v_array, scr_src->v_array, asize);
    dgx_screen_touch(_scr_dst, 0, _scr_dst->width - 1, 0, _scr_dst->height - 1);
    return ESP_OK;
}

dgx_screen_t *dgx_vscreen_clone(dgx_screen_t *_scr_src)
{
    if (_scr_src->screen_subtype != DgxVirtualScreen && _scr_src->screen_subtype != DgxVirtualBackScreen) {
        ESP_LOGE(TAG, "dgx_vscreen_clone: source is not virtual");
        return 0;
    }
    if (!dgx_vscreen_is_linear(_scr_src)) {
        ESP_LOGE(TAG, "dgx_vscreen_clone: screens with a non-linear buffer layout are not supported");
        return 0;
    }
    dgx_screen_t *_scr = dgx_vscreen_init(_scr_src->width, _scr_src->height, _scr_src->color_bits, _scr_src->rgb_order);
    if (!_scr) return 0;
    dgx_vscreen_t *scr_src = (dgx_vscreen_t *)_scr_src;
    dgx_vscreen_t *scr     = (dgx_vscreen_t *)_scr;
    uint32_t       csize   = dgx_color_points_to_bytes(_scr_src->color_bits, _scr_src->width * _scr_src->height);
    memcpy(scr->v_array, scr_src->v_array, csize);
    return _scr;
}

/* a channel of n bits widened to 8, its high bits repeated below: the largest value becomes 0xff */
static inline uint32_t dgx_widen_channel(uint32_t c, unsigned n)
{
    return (c << (8 - n)) | (c >> (2 * n - 8));
}

static inline uint32_t dgx_argb_of_16(uint32_t v)
{
    return 0xff000000u | dgx_widen_channel((v >> 11) & 0x1f, 5) << 16 | dgx_widen_channel((v >> 5) & 0x3f, 6) << 8
           | dgx_widen_channel(v & 0x1f, 5);
}

static inline uint32_t dgx_argb_of(uint8_t color_bits, uint32_t v, const uint16_t *lut)
{
    switch (color_bits) {
    case 1:
        return v ? 0xffffffffu : 0xff000000u;
    case 4:
        v >>= 4; /* the index is read in the high bits */
        return lut ? dgx_argb_of_16(lut[v]) : 0xff000000u | (v * 0x11u) * 0x010101u;
    case 8:
        return lut ? dgx_argb_of_16(lut[v & 0xff]) : 0xff000000u | (v & 0xff) * 0x010101u;
    case 12:
        return 0xff000000u | ((v >> 12) & 0xf) * 0x110000u | ((v >> 8) & 0xf) * 0x1100u | ((v >> 4) & 0xf) * 0x11u;
    case 16:
        return dgx_argb_of_16(v);
    case 18:
        return 0xff000000u | dgx_widen_channel((v >> 18) & 0x3f, 6) << 16 | dgx_widen_channel((v >> 10) & 0x3f, 6) << 8
               | dgx_widen_channel((v >> 2) & 0x3f, 6);
    default:
        return 0xff000000u | (v & 0xffffffu);
    }
}

esp_err_t dgx_vscreen_to_argb8888(dgx_screen_t *_scr, int x, int y, int width, int height, const uint16_t *lut, uint32_t *dst,
                             int dst_stride)
{
    if (!_scr || !dst || width < 0 || height < 0 || dst_stride < width) return ESP_ERR_INVALID_ARG;
    if (x < 0 || y < 0 || x + width > _scr->width || y + height > _scr->height) return ESP_ERR_INVALID_ARG;
    const uint8_t bits = _scr->color_bits;
    if (dgx_vscreen_is_linear(_scr)) {
        dgx_vscreen_t *scr = (dgx_vscreen_t *)_scr;
        for (int j = 0; j < height; ++j, dst += dst_stride) {
            uint32_t offset = DGX_VSCR_OFFSET(scr, x, y + j);
            uint8_t *lp     = DGX_VSCR_PTR(scr, offset);
            if (bits == 16) {
                for (int i = 0; i < width; ++i, lp += 2) dst[i] = dgx_argb_of_16((uint32_t)lp[0] << 8 | lp[1]);
                continue;
            }
            for (int i = 0; i < width; ++i) dst[i] = dgx_argb_of(bits, dgx_read_buf_value(bits, &lp, (int)offset + i), lut);
        }
        return ESP_OK;
    }
    if (!dgx_screen_is_readable(_scr)) return ESP_ERR_NOT_SUPPORTED;
    for (int j = 0; j < height; ++j, dst += dst_stride)
        for (int i = 0; i < width; ++i) dst[i] = dgx_argb_of(bits, dgx_get_pixel(_scr, x + i, y + j), lut);
    return ESP_OK;
}

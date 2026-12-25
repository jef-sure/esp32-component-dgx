#include <stdlib.h>
#include <string.h>

#include "dgx_bits.h"
#include "dgx_bw_screen.h"
#include "dgx_bw_screen_functions.h"
#include "dgx_bw_screen_priv.h"
#include "dgx_screen_functions.h"
#include "../dgx_clip_priv.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char TAG[] = "DGX BW-Screen";

void dgx_bw_set_area(dgx_screen_t *_scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)_scr;
    if (left > right) DGX_INT_SWAP(left, right);
    if (top > bottom) DGX_INT_SWAP(top, bottom);
    /* a window off the screen takes nothing, rather than the pixels going into the window before it */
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
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)_scr;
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
 * The pixels that went into the window from the position (x, y) on, marked
 * as changed, so that the display behind the screen is sent them: part of one
 * row, whole rows, or the whole window when they went round it. A position
 * past the right edge is the start of the next row, as the writes take it.
 */
static void dgx_bw_area_touch(dgx_screen_t *scr_, uint16_t x, uint16_t y, uint32_t pixels)
{
    const dgx_bw_vscreen_t *scr = (const dgx_bw_vscreen_t *)scr_;
    if (!pixels) return;
    if (x > scr->area.right) {
        x = scr->area.left;
        y = y >= scr->area.bottom ? scr->area.top : (uint16_t)(y + 1);
    }
    const uint32_t width = (uint32_t)(scr->area.right - scr->area.left) + 1u;
    const uint32_t row   = (uint32_t)(scr->area.right - x) + 1u;
    if (pixels > row + (uint32_t)(scr->area.bottom - y) * width) {
        dgx_screen_touch_inside(scr_, scr->area.left, scr->area.right, scr->area.top, scr->area.bottom);
    } else if (pixels <= row) {
        dgx_screen_touch_inside(scr_, x, x + (int)pixels - 1, y, y);
    } else {
        dgx_screen_touch_inside(scr_, scr->area.left, scr->area.right, y, y + (int)((pixels - row + width - 1u) / width));
    }
}

void dgx_bw_write_data(dgx_screen_t *scr_, uint8_t *data, uint32_t lenbits)
{
    dgx_bw_vscreen_t *scr    = (dgx_bw_vscreen_t *)scr_;
    if (!lenbits || scr->area.left > scr->area.right) return; /* nothing, or the window lies off the screen */
    const uint16_t    left   = scr->area.left;
    const uint16_t    right  = scr->area.right;
    const uint16_t    top    = scr->area.top;
    const uint16_t    bottom = scr->area.bottom;
    const int         width  = scr->base.width;
    uint8_t          *fb     = scr->v_array;
    uint16_t          x      = scr->area.x_offset;
    uint16_t          y      = scr->area.y_offset;
    const uint16_t    x0 = x, y0 = y;
    const uint32_t    pixels = lenbits;
    uint8_t           smask  = 0x80;
    uint8_t           sbyte  = *data;

    while (lenbits) {
        if (x > right) {
            x = left;
            if (y >= bottom) y = top;
            else y++;
        }
        const uint8_t rmask = (uint8_t)(1u << (y & 7));
        const uint8_t rclr  = (uint8_t)~rmask;
        uint8_t      *pb    = fb + (uint32_t)(y >> 3) * width + x;
        uint32_t      run   = (uint32_t)(right - x + 1);
        if (run > lenbits) run = lenbits;
        lenbits -= run;
        x = (uint16_t)(x + run);
        /* Byte-aligned fast path: consume whole source bytes 8 pixels at a time. */
        while (smask == 0x80 && run >= 8) {
            uint8_t s = sbyte;
            pb[0] = (s & 0x80) ? (uint8_t)(pb[0] | rmask) : (uint8_t)(pb[0] & rclr);
            pb[1] = (s & 0x40) ? (uint8_t)(pb[1] | rmask) : (uint8_t)(pb[1] & rclr);
            pb[2] = (s & 0x20) ? (uint8_t)(pb[2] | rmask) : (uint8_t)(pb[2] & rclr);
            pb[3] = (s & 0x10) ? (uint8_t)(pb[3] | rmask) : (uint8_t)(pb[3] & rclr);
            pb[4] = (s & 0x08) ? (uint8_t)(pb[4] | rmask) : (uint8_t)(pb[4] & rclr);
            pb[5] = (s & 0x04) ? (uint8_t)(pb[5] | rmask) : (uint8_t)(pb[5] & rclr);
            pb[6] = (s & 0x02) ? (uint8_t)(pb[6] | rmask) : (uint8_t)(pb[6] & rclr);
            pb[7] = (s & 0x01) ? (uint8_t)(pb[7] | rmask) : (uint8_t)(pb[7] & rclr);
            pb += 8;
            run -= 8;
            if (run || lenbits) sbyte = *++data;
        }
        while (run--) {
            if (!smask) {
                sbyte = *++data;
                smask = 0x80;
            }
            if (sbyte & smask) *pb |= rmask;
            else *pb &= rclr;
            ++pb;
            smask >>= 1;
        }
    }
    scr->area.x_offset = x;
    scr->area.y_offset = y;
    /* marked once they are there: outside a batch the display is sent them at once */
    dgx_bw_area_touch(scr_, x0, y0, pixels);
}

void dgx_bw_write_value(dgx_screen_t *scr_, uint32_t value)
{
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)scr_;
    if (scr->area.left > scr->area.right) return; /* the window lies off the screen */
    uint16_t          x   = scr->area.x_offset;
    uint16_t          y   = scr->area.y_offset;
    /* dgx_bw_write_data() leaves the position past the right edge until the next pixel arrives */
    if (x > scr->area.right) {
        x = scr->area.left;
        if (y >= scr->area.bottom) y = scr->area.top;
        else y++;
    }
    const uint8_t mask = (uint8_t)(1u << (y & 7));
    uint8_t      *pb   = scr->v_array + (uint32_t)(y >> 3) * scr->base.width + x;
    if (value) *pb |= mask;
    else *pb &= (uint8_t)~mask;
    scr->area.x_offset = (uint16_t)(x + 1);
    scr->area.y_offset = y;
    dgx_bw_area_touch(scr_, x, y, 1);
}

void dgx_bw_set_pixel(dgx_screen_t *scr_, int x, int y, uint32_t color)
{
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)scr_;
    if (!dgx_clip_has(scr_, x, y)) return;
    /* the page in an int: a screen of more than 256 pages, 2048 rows, has them too */
    const int page = y >> 3;
    uint8_t   bit  = y & 7;
    uint8_t   mask = 1 << bit;
    uint8_t  *pb   = scr->v_array + (size_t)page * (size_t)scr->base.width + (size_t)x;
    if (color) *pb |= mask;
    else *pb &= ~mask;
    dgx_screen_touch_inside(scr_, x, x, y, y);
}

uint32_t dgx_bw_get_pixel(dgx_screen_t *scr_, int x, int y)
{
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)scr_;
    if (x < 0 || y < 0 || x >= scr->base.width || y >= scr->base.height) return 0;
    const int page = y >> 3;
    uint8_t   bit  = y & 7;
    uint8_t   mask = 1 << bit;
    uint8_t  *pb   = scr->v_array + (size_t)page * (size_t)scr->base.width + (size_t)x;
    return !!(*pb & mask);
}

bool dgx_bw_screen_is_paged(const dgx_screen_t *scr)
{
    return scr && scr->get_pixel == dgx_bw_get_pixel;
}

void dgx_bw_blit_or(dgx_screen_t *scr_, int x, int y, const dgx_bw_bitmap_t *bmap)
{
    if (!dgx_bw_screen_is_paged(scr_) || !bmap || !bmap->bitmap || bmap->is_stream) return;
    dgx_bw_vscreen_t *scr   = (dgx_bw_vscreen_t *)scr_;
    const int         width = scr->base.width;
    const int         pitch = (bmap->width + 7) / 8;
    const int         cl = dgx_clip_left(scr_), cr = dgx_clip_right(scr_), ct = dgx_clip_top(scr_), cb = dgx_clip_bottom(scr_);
    int               row0  = y < ct ? ct - y : 0;
    int               row1  = y + bmap->height > cb ? cb - y : bmap->height;
    for (int row = row0; row < row1; ++row) {
        const uint8_t *src  = bmap->bitmap + row * pitch;
        const int      sy   = y + row;
        const uint8_t  mask = (uint8_t)(1u << (sy & 7));
        uint8_t       *page = scr->v_array + (sy >> 3) * width;
        for (int xb = 0; xb < pitch; ++xb) {
            uint8_t bits = src[xb];
            if (bits == 0) continue; // whole byte empty: skip 8 pixels
            int valid = bmap->width - xb * 8;
            if (valid < 8) bits &= (uint8_t)(0xffu << (8 - valid)); // drop row padding
            int sx = x + xb * 8;
            if (sx >= cl && sx + 8 <= cr) {
                uint8_t *pb = page + sx;
                if (bits & 0x80) pb[0] |= mask;
                if (bits & 0x40) pb[1] |= mask;
                if (bits & 0x20) pb[2] |= mask;
                if (bits & 0x10) pb[3] |= mask;
                if (bits & 0x08) pb[4] |= mask;
                if (bits & 0x04) pb[5] |= mask;
                if (bits & 0x02) pb[6] |= mask;
                if (bits & 0x01) pb[7] |= mask;
            } else {
                for (int bit = 0; bit < 8; ++bit) {
                    if ((bits & (0x80u >> bit)) && sx + bit >= cl && sx + bit < cr) page[sx + bit] |= mask;
                }
            }
        }
    }
    dgx_screen_touch(scr_, x, x + bmap->width - 1, y, y + bmap->height - 1);
}

void dgx_bw_wait_data(dgx_screen_t *scr)
{
    return;
}

void dgx_bw_fast_vline(dgx_screen_t *scr_, int x, int y, int h, uint32_t color)
{
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)scr_;
    if (x < dgx_clip_left(scr_) || x >= dgx_clip_right(scr_)) return;
    const int ct = dgx_clip_top(scr_), cb = dgx_clip_bottom(scr_);
    if (y < ct) {
        h -= ct - y;
        y = ct;
    }
    if (y + h > cb) h = cb - y;
    if (h <= 0) return;
    int       y2   = y + h - 1;
    const int page = y >> 3;
    uint8_t  *pb   = scr->v_array + (size_t)page * (size_t)scr->base.width + (size_t)x;
    for (int yl = y; yl <= y2; yl += 8 - (yl & 7), pb += scr->base.width) {
        uint8_t mask = 0xff << (yl & 7);
        if ((yl & ~7) == (y2 & ~7)) mask &= 0xff >> (7 - (y2 & 7));
        if (color) *pb |= mask;
        else *pb &= ~mask;
    }
    dgx_screen_touch_inside(scr_, x, x, y, y + h - 1);
}

void dgx_bw_fill_rectangle(dgx_screen_t *scr_, int x, int y, int w, int h, uint32_t color)
{
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)scr_;
    /* a negative width or height goes to the left of x or up from y, as on a display behind a bus */
    if (w < 0) x += w, w = -w;
    if (h < 0) y += h, h = -h;
    /* a column and a row first: lines and circles are made of them, and each has a shorter way than a rectangle */
    if (w == 1) {
        dgx_bw_fast_vline(scr_, x, y, h, color);
        return;
    }
    const int cl = dgx_clip_left(scr_), cr = dgx_clip_right(scr_), ct = dgx_clip_top(scr_), cb = dgx_clip_bottom(scr_);
    if (h == 1) {
        if (y < ct || y >= cb) return;
        if (x < cl) {
            w -= cl - x;
            x = cl;
        }
        if (x + w > cr) w = cr - x;
        if (w <= 0) return;
        const uint8_t mask = (uint8_t)(1u << (y & 7));
        uint8_t      *pb   = scr->v_array + (y >> 3) * scr->base.width + x;
        if (color) {
            for (int i = 0; i < w; ++i) pb[i] |= mask;
        } else {
            for (int i = 0; i < w; ++i) pb[i] &= (uint8_t)~mask;
        }
        dgx_screen_touch_inside(scr_, x, x + w - 1, y, y);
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
    dgx_screen_batch_begin(scr_);
    if (x == 0 && w == scr->base.width && y == 0 && h == scr->base.height) {
        // full screen fill
        memset(scr->v_array, color ? 0xFF : 0x00, ((scr->base.height + 7) / 8) * scr->base.width);
    } else {
        /* One pass per page: every byte of a page row gets the same bit mask. */
        const int y2 = y + h - 1;
        for (int page = y >> 3; page <= y2 >> 3; ++page) {
            uint8_t mask = 0xff;
            if (page == y >> 3) mask &= (uint8_t)(0xff << (y & 7));
            if (page == y2 >> 3) mask &= (uint8_t)(0xff >> (7 - (y2 & 7)));
            uint8_t *pb = scr->v_array + page * scr->base.width + x;
            if (mask == 0xff) {
                memset(pb, color ? 0xff : 0x00, (size_t)w);
            } else if (color) {
                for (int i = 0; i < w; ++i) pb[i] |= mask;
            } else {
                for (int i = 0; i < w; ++i) pb[i] &= (uint8_t)~mask;
            }
        }
    }
    dgx_screen_touch_inside(scr_, x, x + w - 1, y, y + h - 1);
    dgx_screen_batch_end(scr_);
}

void dgx_bw_update_screen(dgx_screen_t *scr_, int left, int right, int top, int bottom)
{
}

void dgx_bw_destroy_screen(dgx_screen_t **scr_)
{
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)*scr_;
    free(scr->v_array);
    free(*scr_);
    *scr_ = 0;
}

dgx_screen_t *dgx_bw_init_with(int width, int height, dgx_bus_malloc_func alloc)
{
    dgx_bw_vscreen_t *scr = (dgx_bw_vscreen_t *)calloc(1, sizeof(dgx_bw_vscreen_t));
    if (!scr) {
        ESP_LOGE(TAG, "Impossible to allocate memory for BW virtual screen");
        return 0;
    }
    scr->base.in_progress = 0;
    scr->base.width       = width;
    scr->base.height      = height;
    scr->base.color_bits  = 1;
    scr->base.dir_x       = DgxScreenLeftRight;
    scr->base.dir_y       = DgxScreenTopBottom;
    scr->base.swap_xy     = false;
    // must be set before dgx_scr_init_slow_bus_optimized_funcs(), which takes subtype 0 for a screen with a bus
    scr->base.screen_subtype = DgxVirtualBackScreen;
    dgx_screen_dirty_clear(&scr->base); /* nothing changed yet */
    /* sent by DMA as it lies by the drivers on SPI */
    const size_t bytes = (size_t)((height + 7) / 8) * (size_t)width;
    scr->v_array       = alloc ? alloc((uint32_t)bytes) : (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_DMA);
    if (!scr->v_array) {
        free(scr);
        ESP_LOGE(TAG, "Impossible to allocate memory for BW virtual screen buffer");
        return 0;
    }
    memset(scr->v_array, 0, bytes);
    dgx_scr_init_slow_bus_optimized_funcs(&scr->base);
    scr->base.set_area       = dgx_bw_set_area;
    scr->base.set_pixel      = dgx_bw_set_pixel;
    scr->base.get_pixel      = dgx_bw_get_pixel;
    scr->base.write_area     = dgx_bw_write_data;
    scr->base.wait    = dgx_bw_wait_data;
    scr->base.fill_rectangle = dgx_bw_fill_rectangle;
    scr->base.update_screen  = dgx_bw_update_screen;
    scr->base.destroy        = dgx_bw_destroy_screen;
    dgx_bw_set_area((dgx_screen_t *)scr, 0, width - 1, 0, height - 1);
    return (dgx_screen_t *)scr;
}

dgx_screen_t *dgx_bw_init(int width, int height)
{
    return dgx_bw_init_with(width, height, NULL);
}

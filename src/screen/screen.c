/*
 * screen.c
 *
 *  What a screen does by default: a display behind a bus sets a window and
 *  sends pixels into it, and every screen draws its lines and circles by
 *  its own pixels and rectangles.
 *  Created on: 16.12.2022
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <malloc.h>
#include <string.h>

#include "dgx_bits.h"
#include "dgx_pixels.h"
#include "dgx_screen.h"
#include "dgx_screen_functions.h"
#include "dgx_screen_with_bus.h"
#include "dgx_spi_area_protocol.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "../draw/dgx_draw_priv.h"
#include "../dgx_clip_priv.h"
#include "../dgx_hot_priv.h"
#include "dgx_bands_priv.h"

static void dgx_scr_set_area_sb(dgx_screen_t *scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom);

DGX_HOT static void dgx_scr_fill_rectangle_sb(dgx_screen_t *scr, int x, int y, int w, int h, uint32_t color)
{
    if (w < 0) {
        x += w;
        w = -w;
    }
    const int cl = dgx_clip_left(scr), cr = dgx_clip_right(scr), ct = dgx_clip_top(scr), cb = dgx_clip_bottom(scr);
    if (x < cl) {
        w -= cl - x;
        x = cl;
    }
    if (x + w > cr) {
        w = cr - x;
    }
    if (h < 0) {
        y += h;
        h = -h;
    }
    if (y < ct) {
        h -= ct - y;
        y = ct;
    }
    if (y + h > cb) {
        h = cb - y;
    }
    if (w <= 0 || h <= 0) return;
    dgx_screen_batch_begin(scr);
    uint32_t fill_scr_size   = h * w;
    uint8_t *draw_buffer     = 0;
    size_t   draw_buffer_len = 0;
    if (scr->screen_subtype == DgxPhysicalScreenWithBus) {
        draw_buffer_len = scr->draw_buffer_len;
        draw_buffer     = scr->draw_buffer;
    } else {
        draw_buffer_len = scr->draw_buffer_len;
        draw_buffer     = scr->draw_buffer;
        if (draw_buffer == NULL || draw_buffer_len == 0) {
            draw_buffer_len = dgx_color_points_to_bytes(scr->color_bits, fill_scr_size);
            if (draw_buffer_len > 4096) draw_buffer_len = 4096; // limit temporary buffer size for virtual screens
            /* as much as there is memory for, down to 64 bytes; a small rectangle needs less than that */
            for (;;) {
                draw_buffer = heap_caps_malloc(draw_buffer_len, MALLOC_CAP_DMA);
                if (draw_buffer != NULL || draw_buffer_len <= 64) break;
                draw_buffer_len /= 2;
            }
        }
    }
    uint8_t *lp  = draw_buffer;
    uint32_t pic = draw_buffer ? dgx_bytes_to_color_points(scr->color_bits, draw_buffer_len) : 0;
    if (pic > fill_scr_size) pic = fill_scr_size;
    /* pixels in steps of `whole` end on a whole byte, as 12-bit ones do by pairs; the bytes of 8 pixels are the bits
     * of one. A buffer sent more than once ends on one, or the pixels after it would start inside a byte. */
    const uint32_t pixel_bits = dgx_color_points_to_bytes(scr->color_bits, 8u);
    uint32_t       whole      = 1;
    while (whole * pixel_bits % 8u) ++whole;
    if (pic < fill_scr_size) pic -= pic % whole;
    if (pic == 0) {
        /* no buffer to send from, as a bus that was given none has, or a depth pixels are not counted in */
        ESP_LOGE("DGX SLOW BUS FUNC", "no draw buffer for fill_rectangle");
        if (draw_buffer != scr->draw_buffer) free(draw_buffer);
        dgx_screen_batch_end(scr);
        return;
    }
    if (scr->wait) scr->wait(scr);
    /* What is left over after whole buffers goes first: the wire starts once that much is filled, and the rest of
     * the buffer is filled while it is on its way. The pieces are as many, so this is never slower. A leftover that
     * does not end on a whole byte stays last, as the pieces after it start at the beginning of the buffer. */
    uint32_t first = fill_scr_size % pic;
    if (first % whole) first = 0;
    dgx_fill_pixels(scr->color_bits, lp, 0, first ? first : pic, color); // index inside the buffer, not on the screen
    uint32_t pic_lenbits = dgx_color_points_to_bytes(scr->color_bits, pic) * 8u;
    scr->set_area(scr, x, x + w - 1, y, y + h - 1);
    if (first) {
        const uint32_t first_bytes = dgx_color_points_to_bytes(scr->color_bits, first);
        scr->write_area(scr, draw_buffer, first_bytes * 8u);
        fill_scr_size -= first;
        dgx_fill_pixels(scr->color_bits, lp + first_bytes, 0, pic - first, color); // past the bytes on their way
    }
    while (fill_scr_size != 0) {
        uint32_t lenbits;
        if (fill_scr_size >= pic) {
            lenbits = pic_lenbits;
            fill_scr_size -= pic;
        } else {
            lenbits       = dgx_color_points_to_bytes(scr->color_bits, fill_scr_size) * 8u;
            fill_scr_size = 0;
        }
        /* the buffer holds the same pixels for every piece: the next one is queued behind the one on its way */
        scr->write_area(scr, draw_buffer, lenbits);
    }
    if (draw_buffer != scr->draw_buffer) {
        free(draw_buffer);
    }
    dgx_screen_touch_inside(scr, x, x + w - 1, y, y + h - 1);
    dgx_screen_batch_end(scr);
}

/*
 * The bytes of the pixel go from the screen, not from the stack: a bus that
 * sends them after the call returns has them still, and only the pixel before
 * is waited for, before its bytes are written over.
 */
DGX_HOT static void dgx_scr_set_pixel_sb(dgx_screen_t *scr, int x, int y, uint32_t color)
{
    if (!dgx_clip_has(scr, x, y) || scr->screen_subtype != DgxPhysicalScreenWithBus) return;
    uint8_t *pixel = ((dgx_screen_with_bus_t *)scr)->pixel;
    if (scr->wait) scr->wait(scr);
    memset(pixel, 0, 4);
    dgx_fill_buf_value(scr->color_bits, pixel, 0, color);
    scr->set_area(scr, x, x, y, y);
    scr->write_area(scr, pixel, dgx_color_points_to_bytes(scr->color_bits, 1) * 8u);
    dgx_screen_touch_inside(scr, x, x, y, y);
}

/*
 * A display behind a bus is not read back: many SPI panels have no MISO, and
 * where the command that reads memory works it is too slow. Nothing is sent.
 */
uint32_t dgx_scr_get_pixel_sb(dgx_screen_t *_scr, int x, int y)
{
    (void)_scr, (void)x, (void)y;
    return 0;
}

bool dgx_screen_is_readable(const dgx_screen_t *scr)
{
    return scr && scr->get_pixel && scr->get_pixel != dgx_scr_get_pixel_sb;
}

// NOP for physical not virtually backed screens

/* a drawing is done: the bus its windows held is let go of, for the other devices on it */
DGX_HOT static void dgx_scr_update_area_sb(struct dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    if (scr->screen_subtype == DgxPhysicalScreenWithBus) {
        dgx_bus_protocols_t *bus = ((dgx_screen_with_bus_t *)scr)->bus;
        if (bus->release) bus->release(bus);
    }
}

static void dgx_scr_with_bus_destroy(struct dgx_screen_t **pscr)
{
    if (*pscr) {
        /* the last pixel of dgx_set_pixel() is sent from the screen itself, maybe still by DMA */
        if ((*pscr)->wait) (*pscr)->wait(*pscr);
        free(*pscr);
        *pscr = 0;
    }
}

DGX_HOT static void dgx_scr_set_area_sb(dgx_screen_t *scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    if (scr->screen_subtype == DgxPhysicalScreenWithBus) {
        dgx_screen_with_bus_t *sbus = (dgx_screen_with_bus_t *)scr;
        if (left > right) DGX_INT_SWAP(left, right);
        if (top > bottom) DGX_INT_SWAP(top, bottom);
        /* a window off the screen is no window: what is sent into it must not land in the one before */
        sbus->area_void = left >= scr->width || top >= scr->height;
        if (sbus->area_void) return;
        if (right > scr->width - 1) right = scr->width - 1;
        if (bottom > scr->height - 1) bottom = scr->height - 1;
        left += scr->cg_col_shift;
        right += scr->cg_col_shift;
        top += scr->cg_row_shift;
        bottom += scr->cg_row_shift;
        dgx_screen_with_bus_set_area_window(sbus, left, right, top, bottom);
    }
}

DGX_HOT static void dgx_scr_write_area_sb(dgx_screen_t *scr, uint8_t *data, uint32_t lenbits)
{
    if (scr->screen_subtype == DgxPhysicalScreenWithBus) {
        dgx_screen_with_bus_t *sbus = (dgx_screen_with_bus_t *)scr;
        dgx_bus_protocols_t   *bus = sbus->bus;
        if (sbus->area_void) return;
        if (dgx_screen_with_bus_window_is_deferred(sbus)) {
            /* a bus that takes pixels only with their command: the window goes with them */
            dgx_screen_with_bus_write_window(sbus, data, lenbits);
        } else {
            bus->write_data_async(bus, data, lenbits);
        }
        /* outside a batch the window and these pixels were the whole drawing */
        if (!scr->in_progress && bus->release) bus->release(bus);
    }
}

DGX_HOT static void dgx_scr_wait_buffer_sb(dgx_screen_t *scr)
{
    if (scr->screen_subtype == DgxPhysicalScreenWithBus) {
        dgx_bus_protocols_t *bus = ((dgx_screen_with_bus_t *)scr)->bus;
        bus->sync_write(bus);
    }
}

void dgx_screen_update_nothing(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    (void)scr, (void)left, (void)right, (void)top, (void)bottom;
}

void dgx_screen_touch_now(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    dgx_screen_dirty_widen(scr, left, right, top, bottom);
    dgx_screen_flush(scr);
}

void dgx_scr_init_slow_bus_optimized_funcs(dgx_screen_t *scr)
{
    dgx_screen_dirty_clear(scr); /* nothing changed yet */
    if (scr->screen_subtype == DgxPhysicalScreenWithBus) {
        dgx_bus_protocols_t *bus = ((dgx_screen_with_bus_t *)scr)->bus;
        scr->draw_buffer = bus->buffer;
        scr->draw_buffer_len = bus->buffer_len;
    }
    scr->circle         = dgx_draw_circle_runs;
    scr->destroy        = dgx_scr_with_bus_destroy;
    scr->set_pixel      = dgx_scr_set_pixel_sb;
    scr->fill_rectangle = dgx_scr_fill_rectangle_sb;
    scr->draw_line      = dgx_draw_line_runs;
    scr->get_pixel      = dgx_scr_get_pixel_sb;
    scr->set_area       = dgx_scr_set_area_sb;
    scr->write_area     = dgx_scr_write_area_sb;
    scr->wait    = dgx_scr_wait_buffer_sb;
    scr->solid_circle   = dgx_draw_solid_circle_rows;
    scr->update_screen  = dgx_scr_update_area_sb;
    scr->dir_x          = DgxScreenLeftRight;
    scr->dir_y          = DgxScreenTopBottom;
    scr->swap_xy        = false;
}

void dgx_screen_destroy(dgx_screen_t **_pscr)
{
    if (!_pscr || !*_pscr) return;
    /* by a pointer: a program that sends nothing by bands has none of their code */
    if ((*_pscr)->bands) (*_pscr)->bands->stop(*_pscr);
    if ((*_pscr)->overlay) dgx_overlay_forget(*_pscr);
    if ((*_pscr)->destroy) (*_pscr)->destroy(_pscr);
    *_pscr = NULL;
}

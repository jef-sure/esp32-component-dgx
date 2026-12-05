#pragma once
/*
 * dgx_vscreen_priv.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Where a pixel of a virtual screen lies in its memory: rows one after
 *  another, the pixels of a row one after another, packed into bytes when
 *  they are smaller than a byte. The screen has to be linear,
 *  dgx_vscreen_is_linear().
 */

#include <stdint.h>

#include "bus/dgx_bus_protocols.h"
#include "dgx_bits.h"
#include "dgx_vscreen.h"

/*
 * As dgx_vscreen_init(), the pixels from `alloc`, the memory_allocator of
 * the bus a driver sends them on straight from the screen, which gives
 * memory the bus sends from as it lies; NULL for the memory
 * dgx_vscreen_init() takes. The destructor of the screen frees them with
 * free(), as a bus frees what it gives.
 */
dgx_screen_t *dgx_vscreen_init_with(int width, int height, uint8_t color_bits, dgx_color_order_t cbo, dgx_bus_malloc_func alloc);

/*
 * A width at which a cache holds a whole column of the screen, or 0 when it
 * holds one already.
 *
 * The pixels of a column lie a row apart in memory. When the length of a
 * row in bytes divides by a high power of two, they fall into few sets of
 * the cache: a cache of `cache_bytes` in lines of `line_bytes` then holds
 * as many rows of a column as it has bytes for each byte of that power, 128
 * rows at rows of 1024 bytes in 128 KB. A screen of more rows loses the
 * lines of the column it has just drawn, and a line down the screen next to
 * it loads every one of them again.
 *
 * The width returned is some pixels more, by eights, and *rows_held gets
 * the rows the cache holds as the screen is. In the wider screen the same
 * step in memory belongs to a line that leans by the added pixels a row:
 * enough are added for it to cross the width in half of those rows. Made
 * for lines of the cache of 64 bytes and more; with shorter ones the width
 * may still leave a column out.
 */
uint32_t dgx_vscreen_width_for_cache(int width, int height, uint8_t color_bits, uint32_t cache_bytes, uint32_t line_bytes, uint32_t *rows_held);

/* the number of the pixel (x, y) counted from (0, 0) row by row */
#define DGX_VSCR_OFFSET(vscr, x, y) ((x) + (y) * (vscr)->base.width)

/* the byte the pixel `offset` starts in, at a depth of `bits` */
#define DGX_VSCR_PTR_BITS(vscr, offset, bits)                                                                        \
    ((vscr)->v_array + ((bits) < 8u ? (offset) / (8u / (bits)) : (bits) == 12u ? (offset) * 3u / 2u : (offset) * (((bits) + 7u) / 8u)))

/* the byte the pixel `offset` starts in */
#define DGX_VSCR_PTR(vscr, offset) DGX_VSCR_PTR_BITS(vscr, offset, (vscr)->base.color_bits)

/* bytes a pixel takes in memory when it takes whole bytes: 8, 16, 18, 24 and 32 bits; 0 for the others */
static inline uint8_t dgx_vscreen_pixel_bytes(uint8_t color_bits)
{
    switch (color_bits) {
    case 8:
        return 1;
    case 16:
        return 2;
    case 18:
    case 24:
        return 3;
    case 32:
        return 4;
    default:
        return 0;
    }
}

/*
 * The value of a pixel of whole bytes, the high byte first as a virtual
 * screen keeps it, and the other way. A loop over the bytes of every pixel
 * costs as much again as the pixel.
 */
static inline uint32_t dgx_vscreen_value(const uint8_t *at, uint8_t bytes)
{
    switch (bytes) {
    case 1:
        return at[0];
    case 2:
        return (uint32_t)at[0] << 8 | at[1];
    case 3:
        return (uint32_t)at[0] << 16 | (uint32_t)at[1] << 8 | at[2];
    default:
        return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | at[3];
    }
}

static inline void dgx_vscreen_put_value(uint8_t *at, uint8_t bytes, uint32_t value)
{
    switch (bytes) {
    case 1:
        at[0] = (uint8_t)value;
        return;
    case 2:
        at[0] = (uint8_t)(value >> 8), at[1] = (uint8_t)value;
        return;
    case 3:
        at[0] = (uint8_t)(value >> 16), at[1] = (uint8_t)(value >> 8), at[2] = (uint8_t)value;
        return;
    default:
        at[0] = (uint8_t)(value >> 24), at[1] = (uint8_t)(value >> 16), at[2] = (uint8_t)(value >> 8), at[3] = (uint8_t)value;
        return;
    }
}

#pragma once
/*
 * dgx_dither_priv.h
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Ordered dither of RGB565. A color is kept finer than a pixel has it, in one
 *  word: red in the bits 16 to 23 and blue in 0 to 7, 8 parts of a step of
 *  their 5 bits each, green in 8 to 15, 4 parts of a step of its 6 bits. The
 *  threshold of a pixel is added to the three at once, none of them reaches
 *  the next one, and the high bits of each are the pixel.
 *
 *  The threshold goes by the place of the pixel on the screen, 4 by 4 of them
 *  over and over. Green has it one way and red and blue the other: a pixel
 *  brighter by its green is darker by the other two, and the grain is two
 *  thirds of what one threshold for all three gives.
 */

#include <stdint.h>

/*
 * The place of a pixel among the 4 by 4 in the order they light up, 0 to 15:
 * the rows {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9} and {15, 7, 13, 5},
 * 4 bits each, the first pixel in the low ones. They are constants of the code
 * and not a table, which on an ESP32 would take its own line of the cache of
 * the flash, and there may put out one of a loop that reads it.
 */
static inline uint32_t dgx_dither_order(int x, int y)
{
    const uint32_t two = y & 2 ? 0x5d7f91b3u : 0x6e4ca280u;
    return two >> ((y & 1) * 16 + (x & 3) * 4) & 15u;
}

/* c * parts / 255, rounded to the nearest */
static inline uint32_t dgx_dither_parts(uint32_t c, uint32_t parts)
{
    const uint32_t t = c * parts + 128u;
    return (t + (t >> 8)) >> 8;
}

/* a color of 8 bits a channel: 255 is 31 whole steps of red and blue, 63 of green */
static inline uint32_t dgx_dither_color(uint32_t r, uint32_t g, uint32_t b)
{
    return dgx_dither_parts(r, 248u) << 16 | dgx_dither_parts(g, 252u) << 8 | dgx_dither_parts(b, 248u);
}

/* what is added to a color for the pixel (x, y) of the screen */
static inline uint32_t dgx_dither_at(int x, int y)
{
    const uint32_t t = dgx_dither_order(x, y);
    return ((15u - t) >> 1) * 0x10001u | (t >> 2) << 8;
}

/* for the pixels x, x + 1, x + 2 and x + 3 of the row y; the pixel x + k has that of k & 3 */
static inline void dgx_dither_row(uint32_t at[4], int x, int y)
{
    for (int k = 0; k < 4; ++k) at[k] = dgx_dither_at(x + k, y);
}

/* the pixel, RGB565, of a color with what is added to it */
static inline uint16_t dgx_dither_565(uint32_t c)
{
    return (uint16_t)((c >> 8 & 0xf800u) | (c >> 5 & 0x07e0u) | (c >> 3 & 0x001fu));
}

#pragma once
/*
 * dgx_pixels.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Pixels in the memory of a screen, as they lie there at every depth, and rows
 *  of one bit a pixel.
 *
 *  For drivers: what is here is not kept stable between versions as the calls
 *  of a program are.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/**
 * @brief Pack a left-justified MSB-first bit run into a linear 1-bpp byte array.
 *
 * Writes @p len bits (1..8) from the top of @p msb_value into @p array starting
 * at bit position @p idx. Bits outside the run are preserved (read-modify-write).
 *
 * Bit layout: pixel/bit at index @p idx lives in @p array[idx/8] at mask
 * (0x80 >> (idx & 7)). @p msb_value must be left-justified — the bits to write
 * occupy its top @p len bits; lower bits are ignored.
 *
 * Preconditions: 1 <= len <= 8. Caller must ensure idx + len does not exceed
 * the array's bit capacity.
 *
 * Used by 1-bpp packed blits. For per-pixel writes prefer dgx_fill_buf_value_1.
 */
static inline void dgx_pack_bits_msb(uint8_t *array, size_t idx, uint8_t msb_value, uint8_t len)
{
    size_t ai  = idx >> 3;
    size_t bi  = idx & 7;
    size_t aei = (idx + len - 1) >> 3;
    if (ai == aei) {
        if (bi == 0 && len == 8) {
            array[ai] = msb_value;
        } else {
            uint8_t shifted = msb_value >> bi;
            uint8_t mask    = ((uint8_t)0xff << (8 - len - bi)) & ((uint8_t)0xff >> bi);
            array[ai]       = (array[ai] & ~mask) | (shifted & mask);
        }
    } else {
        /* head: bottom (8 - bi) bits of array[ai] */
        uint8_t evalue = msb_value >> bi;
        uint8_t mask   = (uint8_t)0xff << (8 - bi);
        array[ai]      = (array[ai] & mask) | (evalue & ~mask);
        /* tail: top (bei) bits of array[aei], where bei = (idx + len) & 7 */
        evalue     = (uint8_t)(msb_value << (8 - bi));
        size_t bei = (idx + len) & 7;
        mask       = (uint8_t)0xff >> bei;
        array[aei] = (array[aei] & mask) | (evalue & ~mask);
    }
}

/**
 * @brief OR-pack a left-justified MSB-first bit run into a linear 1-bpp byte
 *        array. Existing destination bits are preserved by OR (set-only blit).
 *
 * Same layout and preconditions as dgx_pack_bits_msb. Differs in that bits in
 * @p msb_value that are 0 do not clear the destination — useful for glyph
 * stamping where the source bitmap is a foreground mask.
 */
static inline void dgx_or_bits_msb(uint8_t *array, size_t idx, uint8_t msb_value, uint8_t len)
{
    size_t ai  = idx >> 3;
    size_t bi  = idx & 7;
    size_t aei = (idx + len - 1) >> 3;
    uint8_t mask_run; /* ones in the run, MSB-numbered within a byte */
    if (ai == aei) {
        mask_run  = (uint8_t)(((uint8_t)0xff << (8 - len - bi)) & ((uint8_t)0xff >> bi));
        array[ai] |= (uint8_t)(msb_value >> bi) & mask_run;
    } else {
        /* head */
        mask_run  = (uint8_t)((uint8_t)0xff >> bi);
        array[ai] |= (uint8_t)(msb_value >> bi) & mask_run;
        /* tail */
        size_t bei = (idx + len) & 7;
        mask_run   = (uint8_t)((uint8_t)0xff << (8 - bei));
        array[aei] |= (uint8_t)(msb_value << (8 - bi)) & mask_run;
    }
}

/**
 * @brief AND-NOT-pack: clear bits of a linear 1-bpp byte array where source
 *        mask bits are set. Useful for "erase glyph" passes.
 */
static inline void dgx_andnot_bits_msb(uint8_t *array, size_t idx, uint8_t msb_value, uint8_t len)
{
    size_t ai  = idx >> 3;
    size_t bi  = idx & 7;
    size_t aei = (idx + len - 1) >> 3;
    uint8_t mask_run;
    if (ai == aei) {
        mask_run  = (uint8_t)(((uint8_t)0xff << (8 - len - bi)) & ((uint8_t)0xff >> bi));
        array[ai] &= (uint8_t)~((uint8_t)(msb_value >> bi) & mask_run);
    } else {
        mask_run  = (uint8_t)((uint8_t)0xff >> bi);
        array[ai] &= (uint8_t)~((uint8_t)(msb_value >> bi) & mask_run);
        size_t bei = (idx + len) & 7;
        mask_run   = (uint8_t)((uint8_t)0xff << (8 - bei));
        array[aei] &= (uint8_t)~((uint8_t)(msb_value << (8 - bi)) & mask_run);
    }
}

/**
 * @brief Set or clear a run of @p len bits in a linear 1-bpp byte array,
 *        starting at bit position @p idx (same layout as dgx_pack_bits_msb).
 *
 * Whole bytes inside the run are written at once; only its ends are masked.
 */
static inline void dgx_fill_bits_msb(uint8_t *array, size_t idx, size_t len, bool value)
{
    if (len == 0) return;
    size_t  first     = idx >> 3;
    size_t  last      = (idx + len - 1) >> 3;
    uint8_t head_mask = (uint8_t)(0xff >> (idx & 7));
    uint8_t tail_mask = (uint8_t)(0xff << (7 - ((idx + len - 1) & 7)));
    if (first == last) {
        head_mask &= tail_mask;
        array[first] = value ? (array[first] | head_mask) : (array[first] & (uint8_t)~head_mask);
        return;
    }
    array[first] = value ? (array[first] | head_mask) : (array[first] & (uint8_t)~head_mask);
    for (size_t i = first + 1; i < last; ++i) array[i] = value ? 0xff : 0x00;
    array[last] = value ? (array[last] | tail_mask) : (array[last] & (uint8_t)~tail_mask);
}

static inline uint8_t dgx_bit_reverse(uint8_t b)
{
    b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
    b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
    b = (b & 0xAA) >> 1 | (b & 0x55) << 1;
    return b;
}

static inline uint8_t *dgx_fill_buf_value_1(uint8_t *lp, int idx, uint32_t value)
{
    uint8_t mask = 0x80 >> (idx & 7);
    if (value) {
        *lp |= mask;
    } else {
        *lp &= ~mask;
    }
    lp += mask & 1;
    return lp;
}

static inline uint8_t *dgx_fill_buf_value_4(uint8_t *lp, int idx, uint32_t value)
{
    /*
     * mask:
     *    0f when idx is even
     *    f0 when idx is odd
     */
    uint8_t idx_shift = (idx & 1) << 2;
    uint8_t mask      = 0x0fu << idx_shift;
    uint8_t pb        = *lp & mask;
    *lp               = pb | (((uint8_t)value & 0xf0u) >> idx_shift);
    lp += idx & 1;
    return lp;
}

static inline uint8_t *dgx_fill_buf_value_8(uint8_t *lp, int idx, uint32_t value)
{
    (void)idx;
    *lp = (uint8_t)value;
    return lp + 1;
}

static inline uint8_t *dgx_fill_buf_value_12(uint8_t *lp, int idx, uint32_t value)
{
    if ((idx & 1) == 0) {
        *lp++ = (uint8_t)(value >> 8);
        *lp   = (uint8_t)((*lp & 0x0fu) | (value & 0xf0u)); // low nibble belongs to the next pixel
    } else {
        uint8_t pb = *lp & 0xf0u;
        *lp++      = pb | (uint8_t)((value >> 12) & 0x0fu); // the bits of a color above 16 would go into the pixel before
        *lp++      = (uint8_t)(value >> 4);
    }
    return lp;
}

static inline uint8_t *dgx_fill_buf_value_16(uint8_t *lp, int idx, uint32_t value)
{
    (void)idx;
    lp[0] = (uint8_t)((value & 0xff00u) >> 8);
    lp[1] = (uint8_t)(value & 0xffu);
    return lp + 2;
}

static inline uint8_t *dgx_fill_buf_value_24(uint8_t *lp, int idx, uint32_t value)
{
    (void)idx;
    *lp++ = (uint8_t)(value >> 16);
    *lp++ = (uint8_t)(value >> 8);
    *lp++ = (uint8_t)value;
    return lp;
}

static inline uint8_t *dgx_fill_buf_value_32(uint8_t *lp, int idx, uint32_t value)
{
    (void)idx;
    *lp++ = (uint8_t)(value >> 24);
    *lp++ = (uint8_t)(value >> 16);
    *lp++ = (uint8_t)(value >> 8);
    *lp++ = (uint8_t)value;
    return lp;
}

static inline uint32_t dgx_read_buf_value_1(uint8_t **lp, int idx)
{
    uint8_t  mask  = 0x80 >> (idx & 7);
    uint32_t value = !!(**lp & mask);
    *lp += mask & 1;
    return value;
}

static inline uint32_t dgx_read_buf_value_4(uint8_t **lp, int idx)
{
    uint8_t value = **lp;
    *lp += idx & 1;
    if (idx & 1) {
        value <<= 4;
    }
    return value & 0xf0u;
}

static inline uint32_t dgx_read_buf_value_8(uint8_t **lp, int idx)
{
    (void)idx;
    uint32_t value = **lp;
    ++*lp;
    return value;
}

static inline uint32_t dgx_read_buf_value_12(uint8_t **lp, int idx)
{
    uint32_t value = **lp << 8;
    ++*lp;
    if ((idx & 1) == 0) {
        value |= **lp & 0xf0;
    } else {
        value |= **lp;
        value <<= 4;
        value &= 0xfff0;
        ++*lp;
    }
    return value;
}

static inline uint32_t dgx_read_buf_value_16(uint8_t **lp, int idx)
{
    (void)idx;
    uint32_t value = (**lp << 8) | (*(*lp + 1));
    *lp += 2;
    return value;
}

static inline uint32_t dgx_read_buf_value_24(uint8_t **lp, int idx)
{
    (void)idx;
    uint32_t value = (**lp << 16) | (*(*lp + 1) << 8) | (*(*lp + 2));
    *lp += 3;
    return value;
}

static inline uint32_t dgx_read_buf_value_32(uint8_t **lp, int idx)
{
    (void)idx;
    uint32_t value = ((uint32_t)**lp << 24) | (*(*lp + 1) << 16) | (*(*lp + 2) << 8) | (*(*lp + 3));
    *lp += 4;
    return value;
}

static inline uint32_t dgx_read_buf_value(uint8_t color_bits, uint8_t **lp, int idx)
{
    switch (color_bits) {
    case 1:
        return dgx_read_buf_value_1(lp, idx);
    case 4:
        return dgx_read_buf_value_4(lp, idx);
    case 8:
        return dgx_read_buf_value_8(lp, idx);
    case 12:
        return dgx_read_buf_value_12(lp, idx);
    case 16:
        return dgx_read_buf_value_16(lp, idx);
    case 18:
    case 24:
        return dgx_read_buf_value_24(lp, idx);
    case 32:
        return dgx_read_buf_value_32(lp, idx);
    default:
        return 0;
    }
}

static inline uint8_t *dgx_fill_buf_value(uint8_t color_bits, uint8_t *lp, int idx, uint32_t value)
{
    switch (color_bits) {
    case 1:
        return dgx_fill_buf_value_1(lp, idx, value);
    case 4:
        return dgx_fill_buf_value_4(lp, idx, value);
    case 8:
        return dgx_fill_buf_value_8(lp, idx, value);
    case 12:
        return dgx_fill_buf_value_12(lp, idx, value);
    case 16:
        return dgx_fill_buf_value_16(lp, idx, value);
    case 18:
    case 24:
        return dgx_fill_buf_value_24(lp, idx, value);
    case 32:
        return dgx_fill_buf_value_32(lp, idx, value);
    default:
        return 0;
    }
}

/**
 * @brief Fill a run of 16-bit pixels with one color; for a row of a screen, where a call would cost as much as a short row.
 *
 * Two pixels are one 4-byte word, so a run goes by words; one shorter than
 * 8 pixels is faster byte by byte than with the words set up (measured on an
 * ESP32). Words are written at their own boundaries only.
 *
 * @param lp    Where the run starts.
 * @param count Number of pixels.
 * @param color The color; its high byte goes first, as to a display.
 */
static inline void dgx_fill_pixels_16(uint8_t *lp, uint32_t count, uint32_t color)
{
    const uint8_t hi = (uint8_t)(color >> 8), lo = (uint8_t)color;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if (count >= 8u && !((uintptr_t)lp & 1u)) {
        typedef uint32_t __attribute__((may_alias)) dgx_pixel_word_t;
        if ((uintptr_t)lp & 2u) {
            lp[0] = hi, lp[1] = lo;
            lp += 2, --count;
        }
        uint32_t          word = (uint32_t)hi | (uint32_t)lo << 8;
        dgx_pixel_word_t *wp   = (dgx_pixel_word_t *)(void *)lp;
        word |= word << 16;
        for (uint32_t pairs = count >> 1; pairs; --pairs) *wp++ = word;
        if (!(count & 1u)) return;
        lp    = (uint8_t *)wp;
        count = 1;
    }
#endif
    for (; count; --count, lp += 2) lp[0] = hi, lp[1] = lo;
}

/**
 * @brief Fill rows of 16-bit pixels that lie one under another, as a rectangle of a screen does.
 *
 * @param row    Where the first row starts.
 * @param pitch  Bytes from a row to the next one.
 * @param width  Pixels in a row.
 * @param height Number of rows.
 * @param color  The color.
 */
void dgx_fill_rows_16(uint8_t *row, size_t pitch, uint32_t width, uint32_t height, uint32_t color);

/**
 * @brief Fill a run of pixels in a buffer with one color.
 *
 * The buffer holds pixels as DGX keeps them everywhere: as they go to a
 * display, the high byte of a pixel first. Long runs are written by words
 * where the bytes of a pixel repeat (8, 16, 18 and 24 bits), so a run costs
 * a pixel several times less than a pixel set alone.
 *
 * @param color_bits Pixel depth in bits; an unsupported depth leaves the buffer as it is.
 * @param buffer     Where the first pixel of the run starts: the byte it is in, for depths below 8 bits.
 * @param first      Index of the first pixel in its row; it tells where in a byte, or in the
 *                   three bytes two 12-bit pixels share, the run starts. 0 for a buffer filled from its start.
 * @param count      Number of pixels.
 * @param color      The color.
 */
void dgx_fill_pixels(uint8_t color_bits, uint8_t *buffer, uint32_t first, uint32_t count, uint32_t color);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

#define DGX_ABS(a)    ((a) < 0 ? -(a) : (a))
#define DGX_MIN(a, b) ((a) < (b) ? (a) : (b))
#define DGX_MAX(a, b) ((a) < (b) ? (b) : (a))
/* through a third, so that a variable swapped with itself keeps its value */
#define DGX_INT_SWAP(a, b)                 \
    do {                                   \
        __typeof__(a) dgx_int_swap_ = (a); \
        (a) = (b);                         \
        (b) = dgx_int_swap_;               \
    } while (0)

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

/*
 * A pattern of `bits` bits, the lowest bits of `a`, turned round by `n`: to
 * the left (rol), its top bit coming to bit 0, or to the right (ror), bit 0
 * coming to the top. A dashed line turns its pattern so from pixel to pixel,
 * and rol undoes ror. Nothing above `bits` is in the result. `bits` is from
 * 1 to 32 and `n` from 1 to bits - 1.
 */
static inline uint32_t dgx_rol_nbits(uint32_t a, uint8_t bits, uint8_t n)
{
    /* as in dgx_ror_nbits(): the value is its lowest bits, and what lies above must not come into it on turning */
    uint32_t low = bits < 32 ? (1u << bits) - 1 : UINT32_MAX;
    a &= low;
    return ((a << n) | (a >> (bits - n))) & low;
}

static inline uint32_t dgx_ror_nbits(uint32_t a, uint8_t bits, uint8_t n)
{
    /* the value is its lowest bits; what lies above must not come into it on turning */
    uint32_t low = bits < 32 ? (1u << bits) - 1 : UINT32_MAX;
    a &= low;
    return ((a << (bits - n)) | (a >> n)) & low;
}

/* the same by one step: once the type of the result cut the pattern, which a uint32_t does only at 32 bits */
static inline uint32_t dgx_rol_bits(uint32_t a, uint8_t bits)
{
    return dgx_rol_nbits(a, bits, 1);
}

static inline uint32_t dgx_ror_bits(uint32_t a, uint8_t bits)
{
    return dgx_ror_nbits(a, bits, 1);
}

static inline uint8_t dgx_bit_reverse(uint8_t b)
{
    b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
    b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
    b = (b & 0xAA) >> 1 | (b & 0x55) << 1;
    return b;
}

/*
 * Always MSB RGB order
 */

#define DGX_RGB_12(r, g, b) ((((r) & 0xf0u) << 8) | (((g) & 0xf0u) << 4) | ((b) & 0xf0u))
#define DGX_RGB_16(r, g, b) ((((r) & 0xf8u) << 8) | (((g) & 0xfcu) << 3) | (((b) & 0xf8u) >> 3))
/* 18 bits go as three bytes, each channel in the high six bits of its own byte, as the panels take them */
#define DGX_RGB_18(r, g, b) ((((r) & 0xfcu) << 16) | (((g) & 0xfcu) << 8) | ((b) & 0xfcu))
#define DGX_RGB_24(r, g, b) (((r) << 16) | ((g) << 8) | (b))

#define DGX_R_FROM_12(value) ((uint8_t)(((value) >> 8) & 0xf0u))
#define DGX_G_FROM_12(value) ((uint8_t)(((value) >> 4) & 0xf0u))
#define DGX_B_FROM_12(value) ((uint8_t)((value) & 0xf0u))

#define DGX_R_FROM_16(value) ((uint8_t)(((value) >> 8) & 0xf8u))
#define DGX_G_FROM_16(value) ((uint8_t)(((value) >> 3) & 0xfcu))
#define DGX_B_FROM_16(value) ((uint8_t)(((value) << 3) & 0xf8u))

static inline uint32_t dgx_rgb_to_12(uint8_t r, uint8_t g, uint8_t b)
{
    return DGX_RGB_12(r, g, b);
}

static inline uint32_t dgx_rgb_to_16(uint8_t r, uint8_t g, uint8_t b)
{
    return DGX_RGB_16(r, g, b);
}

static inline uint32_t dgx_rgb_to_18(uint8_t r, uint8_t g, uint8_t b)
{
    return DGX_RGB_18(r, g, b);
}

static inline uint32_t dgx_rgb_to_24(uint8_t r, uint8_t g, uint8_t b)
{
    return DGX_RGB_24(r, g, b);
}

/* the three colors of an e-paper panel of black, white and red, as its screen takes them, a byte a pixel */
#define DGX_BWR_BLACK 0u
#define DGX_BWR_WHITE 1u
#define DGX_BWR_RED   2u

/*
 * The nearest of black, white and red: DGX_RED(dgx_rgb_to_bwr). Red is
 * nearer than black when r >= 128, and nearer than white when
 * g + b <= 255; between white and black it is the sum r + g + b, white
 * from 383. Yellow goes to red, grey from 128 to white.
 */
static inline uint32_t dgx_rgb_to_bwr(uint8_t r, uint8_t g, uint8_t b)
{
    if (r >= 128) return (unsigned)g + b <= 255u ? DGX_BWR_RED : DGX_BWR_WHITE;
    return (unsigned)r + g + b >= 383u ? DGX_BWR_WHITE : DGX_BWR_BLACK;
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

static inline uint32_t dgx_bytes_to_color_points(uint8_t color_bits, uint32_t bc)
{
    switch (color_bits) {
    case 1:
        return bc * 8u;
    case 2:
        return bc * 4u;
    case 4:
        return bc * 2u;
    case 8:
        return bc;
    case 12:
        return bc * 2u / 3u;
    case 16:
        return bc / 2u;
    case 18:
    case 24:
        return bc / 3u;
    case 32:
        return bc / 4u;
    default:
        return 0;
    }
}

static inline uint32_t dgx_color_points_to_bytes(uint8_t color_bits, uint32_t cp)
{
    switch (color_bits) {
    case 1:
        return (cp + 7u) / 8u;
    case 2:
        return (cp + 3u) / 4u;
    case 4:
        return (cp + 1u) / 2u;
    case 8:
        return cp;
    case 12:
        return (cp * 3u + 1u) / 2u;
    case 16:
        return cp * 2u;
    case 18:
    case 24:
        return cp * 3u;
    case 32:
        return cp * 4u;
    default:
        return 0;
    }
}

static inline uint32_t dgx_color_bits_to_bytes(uint8_t color_bits)
{
    return (color_bits + 7u) >> 3;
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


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

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on

#endif


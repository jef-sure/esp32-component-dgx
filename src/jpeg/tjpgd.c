/*----------------------------------------------------------------------------/
/ TJpgDec - Tiny JPEG Decompressor R0.03                      (C)ChaN, 2021
/-----------------------------------------------------------------------------/
/ The TJpgDec is a generic JPEG decompressor module for tiny embedded systems.
/ This is a free software that opened for education, research and commercial
/  developments under license policy of following terms.
/
/  Copyright (C) 2021, ChaN, all right reserved.
/
/ * The TJpgDec module is a free software and there is NO WARRANTY.
/ * No restriction on use. You can use, modify and redistribute it for
/   personal, non-profit or commercial products UNDER YOUR RESPONSIBILITY.
/ * Redistributions of source code must retain the above copyright notice.
/
/-----------------------------------------------------------------------------/
/ Oct 04, 2011 R0.01  First release.
/ Feb 19, 2012 R0.01a Fixed decompression fails when scan starts with an escape seq.
/ Sep 03, 2012 R0.01b Added JD_TBLCLIP option.
/ Mar 16, 2019 R0.01c Supprted stdint.h.
/ Jul 01, 2020 R0.01d Fixed wrong integer type usage.
/ May 08, 2021 R0.02  Supprted grayscale image. Separated configuration options.
/ Jun 11, 2021 R0.02a Some performance improvement.
/ Jul 01, 2021 R0.03  Added JD_FASTDECODE option.
/                     Some performance improvement.
/-----------------------------------------------------------------------------/
/ Changed for DGX by Anton Petrusevich, 2026. The pixels are the same as R0.03
/ gives with JD_FASTDECODE 1, JD_USE_SCALE 1 and JD_FORMAT 0, to the bit:
/ - the bits of the input are kept in local variables while an MCU is read;
/ - a Huffman code is found by the largest code of each length, as libjpeg
/   does, in place of a search through every code; the tables are smaller;
/ - a column of a block with no AC element skips the IDCT;
/ - the color of a pixel is written where the caller asks, as 16 bits the
/   high byte first or as 24, the chroma reckoned once for the pixels that
/   share it; there is no RGB buffer of an MCU;
/ - the caller asks for a part of the picture: the blocks outside it are
/   read and not transformed, and the decoding ends below it;
/ - a picture without Huffman tables of its own, as a frame of MJPEG, takes
/   those of Annex K.3 of the JPEG standard;
/ - only the 32-bit way of R0.03 is here, without its table of Huffman codes.
/ Built with -fwrapv: the numbers of a spoiled file wrap around, as on the chip.
/----------------------------------------------------------------------------*/

#include "tjpgd.h"

#include <string.h>

#include "../dgx_hot_priv.h"

/* zigzag order to raster order */
static const uint8_t dgx_jd_zig[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

/* the input scale factors of the Arai algorithm, scaled up 13 bits */
#define IPSF(v) (uint16_t)((v) * 8192)
static const uint16_t dgx_jd_ipsf[64] = {
    IPSF(1.00000), IPSF(1.38704), IPSF(1.30656), IPSF(1.17588), IPSF(1.00000), IPSF(0.78570), IPSF(0.54120), IPSF(0.27590),
    IPSF(1.38704), IPSF(1.92388), IPSF(1.81226), IPSF(1.63099), IPSF(1.38704), IPSF(1.08979), IPSF(0.75066), IPSF(0.38268),
    IPSF(1.30656), IPSF(1.81226), IPSF(1.70711), IPSF(1.53636), IPSF(1.30656), IPSF(1.02656), IPSF(0.70711), IPSF(0.36048),
    IPSF(1.17588), IPSF(1.63099), IPSF(1.53636), IPSF(1.38268), IPSF(1.17588), IPSF(0.92388), IPSF(0.63638), IPSF(0.32442),
    IPSF(1.00000), IPSF(1.38704), IPSF(1.30656), IPSF(1.17588), IPSF(1.00000), IPSF(0.78570), IPSF(0.54120), IPSF(0.27590),
    IPSF(0.78570), IPSF(1.08979), IPSF(1.02656), IPSF(0.92388), IPSF(0.78570), IPSF(0.61732), IPSF(0.42522), IPSF(0.21677),
    IPSF(0.54120), IPSF(0.75066), IPSF(0.70711), IPSF(0.63638), IPSF(0.54120), IPSF(0.42522), IPSF(0.29290), IPSF(0.14932),
    IPSF(0.27590), IPSF(0.38268), IPSF(0.36048), IPSF(0.32442), IPSF(0.27590), IPSF(0.21678), IPSF(0.14932), IPSF(0.07612),
};
#undef IPSF

/*
 * The Huffman tables of Annex K.3 of the JPEG standard, as a DHT segment holds
 * them: for a picture that has none of its own, as the frames of MJPEG that
 * leave them out.
 */
static const uint8_t dgx_jd_std_dht[416] = {
    /* DC of Y */
    0x00, 0x00, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02,
    0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
    /* AC of Y */
    0x10, 0x00, 0x02, 0x01, 0x03, 0x03, 0x02, 0x04, 0x03, 0x05, 0x05, 0x04, 0x04, 0x00, 0x00, 0x01, 0x7D, 0x01, 0x02, 0x03,
    0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xA1,
    0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17, 0x18, 0x19,
    0x1A, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74,
    0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
    0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9,
    0xBA, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1,
    0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA,
    /* DC of Cb and Cr */
    0x01, 0x00, 0x03, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02,
    0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
    /* AC of Cb and Cr */
    0x11, 0x00, 0x02, 0x01, 0x02, 0x04, 0x04, 0x03, 0x04, 0x07, 0x05, 0x04, 0x04, 0x00, 0x01, 0x02, 0x77, 0x00, 0x01, 0x02,
    0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42,
    0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0, 0x15, 0x62, 0x72, 0xD1, 0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25, 0xF1,
    0x17, 0x18, 0x19, 0x1A, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47,
    0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73,
    0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95,
    0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7,
    0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9,
    0xDA, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA,
};

static void *dgx_jd_alloc(dgx_jdec_t *jd, size_t n)
{
    n = (n + sizeof(void *) - 1) & ~(sizeof(void *) - 1); /* what a pointer in a table wants */
    if (jd->sz_pool < n) return NULL;
    char *p = (char *)jd->pool;
    jd->sz_pool -= n;
    jd->pool = p + n;
    return p;
}

/* dequantizers from a DQT segment, with the scale factors of the Arai algorithm */
static dgx_jd_result_t dgx_jd_qt(dgx_jdec_t *jd, const uint8_t *data, size_t n)
{
    while (n) {
        if (n < 65) return DGX_JDR_FMT1;
        n -= 65;
        const uint8_t d = *data++;
        if (d & 0xF0) return DGX_JDR_FMT1; /* not of 8 bits */
        int32_t *pb = (int32_t *)dgx_jd_alloc(jd, 64 * sizeof(int32_t));
        if (!pb) return DGX_JDR_MEM1;
        jd->qttbl[d & 3] = pb;
        for (unsigned i = 0; i < 64; i++) {
            const unsigned zi = dgx_jd_zig[i];
            pb[zi]            = (int32_t)((uint32_t)*data++ * dgx_jd_ipsf[zi]);
        }
    }
    return DGX_JDR_OK;
}

/* Huffman tables from a DHT segment */
static dgx_jd_result_t dgx_jd_ht(dgx_jdec_t *jd, const uint8_t *data, size_t n)
{
    while (n) {
        if (n < 17) return DGX_JDR_FMT1;
        n -= 17;
        const uint8_t d = *data++;
        if (d & 0xEE) return DGX_JDR_FMT1;
        const unsigned cls = d >> 4, num = d & 0x0F; /* DC 0 or AC 1, table 0 or 1 */
        const uint8_t *bits = data;
        data += 16;
        size_t np = 0;
        for (unsigned i = 0; i < 16; i++) np += bits[i];
        if (n < np) return DGX_JDR_FMT1;
        n -= np;
        dgx_jd_huff_t *h   = (dgx_jd_huff_t *)dgx_jd_alloc(jd, sizeof(dgx_jd_huff_t));
        uint8_t       *val = (uint8_t *)dgx_jd_alloc(jd, np);
        if (!h || !val) return DGX_JDR_MEM1;
        for (size_t i = 0; i < np; i++) {
            if (!cls && data[i] > 11) return DGX_JDR_FMT1;
            val[i] = data[i];
        }
        data += np;
        /* canonical codes: those of a length count up from one more than the last of the length before, shifted */
        int32_t code = 0, k = 0;
        for (unsigned l = 1; l <= 16; l++) {
            const int32_t c = bits[l - 1];
            h->maxcode[l]   = c ? code + c - 1 : -1;
            h->valofs[l]    = k - code;
            code            = (code + c) << 1;
            k += c;
        }
        h->val                 = val;
        jd->huff[num & 1][cls] = h;
    }
    return DGX_JDR_OK;
}

/* ---- the bits of the input ---- */

typedef struct {
    uint32_t       w;    /* the low n bits are not taken yet */
    unsigned       n;
    const uint8_t *p;    /* the next byte of the input buffer */
    size_t         left; /* and how many there are */
} dgx_jd_bits_t;

static int dgx_jd_more(dgx_jdec_t *jd, dgx_jd_bits_t *b)
{
    b->p    = jd->inbuf;
    b->left = jd->infunc(jd, jd->inbuf, DGX_JD_SZBUF);
    return b->left != 0;
}

/* at least `need` bits, up to 23; after a marker the data is stuffed with ones, as R0.03 does */
static inline __attribute__((always_inline)) int dgx_jd_fill(dgx_jdec_t *jd, dgx_jd_bits_t *b, unsigned need)
{
    while (b->n < need) {
        unsigned d = 0xFF;
        if (!jd->marker) {
            if (!b->left && !dgx_jd_more(jd, b)) return 0;
            d = *b->p++, b->left--;
            if (d == 0xFF) {
                /* 0xFF 0x00 is a byte 0xFF of the data, another is a marker */
                if (!b->left && !dgx_jd_more(jd, b)) return 0;
                const unsigned m = *b->p++;
                b->left--;
                if (m) jd->marker = (uint8_t)m;
            }
        }
        b->w = b->w << 8 | d, b->n += 8;
    }
    return 1;
}

/* a Huffman coded value, or 0 - the error */
static inline __attribute__((always_inline)) int dgx_jd_huff(dgx_jdec_t *jd, dgx_jd_bits_t *b, const dgx_jd_huff_t *h)
{
    if (b->n < 16 && !dgx_jd_fill(jd, b, 16)) return 0 - (int)DGX_JDR_INP;
    for (unsigned l = 1; l <= 16; l++) {
        const int32_t code = (int32_t)(b->w >> (b->n - l));
        if (code <= h->maxcode[l]) {
            b->n -= l;
            b->w &= (1u << b->n) - 1u;
            return h->val[code + h->valofs[l]];
        }
    }
    return 0 - (int)DGX_JDR_FMT1;
}

/* n bits, 1 to 16, or 0 - the error */
static inline __attribute__((always_inline)) int dgx_jd_take(dgx_jdec_t *jd, dgx_jd_bits_t *b, unsigned n)
{
    if (b->n < n && !dgx_jd_fill(jd, b, n)) return 0 - (int)DGX_JDR_INP;
    b->n -= n;
    const int v = (int)(b->w >> b->n);
    b->w &= (1u << b->n) - 1u;
    return v;
}

/* a restart marker: the DC values begin anew */
static dgx_jd_result_t dgx_jd_restart(dgx_jdec_t *jd, uint16_t rstn)
{
    uint16_t marker = 0;
    if (jd->marker) {
        marker     = 0xFF00 | jd->marker;
        jd->marker = 0;
    } else {
        const uint8_t *dp = jd->dptr;
        size_t         dc = jd->dctr;
        for (unsigned i = 0; i < 2; i++) {
            if (!dc) {
                dp = jd->inbuf;
                dc = jd->infunc(jd, jd->inbuf, DGX_JD_SZBUF);
                if (!dc) return DGX_JDR_INP;
            }
            marker = (uint16_t)(marker << 8 | *dp++);
            dc--;
        }
        jd->dptr = dp, jd->dctr = dc;
    }
    if ((marker & 0xFFD8) != 0xFFD0 || (marker & 7) != (rstn & 7)) return DGX_JDR_FMT1;
    jd->dbit = 0, jd->wreg = 0; /* the stuffing bits go */
    jd->dcv[2] = jd->dcv[1] = jd->dcv[0] = 0;
    return DGX_JDR_OK;
}

/* ---- a block ---- */

/*
 * The inverse DCT by the Arai algorithm, see aa_idct.png of TJpgDec. A
 * column with no AC element is that value all along: more than half of the
 * columns of a photo. A row so is rare after the columns, and not looked for.
 */
DGX_HOT static __attribute__((noinline)) void dgx_jd_idct(int32_t *src, int16_t *dst)
{
    const int32_t M13 = (int32_t)(1.41421 * 4096), M2 = (int32_t)(1.08239 * 4096), M4 = (int32_t)(2.61313 * 4096), M5 = (int32_t)(1.84776 * 4096);
    int32_t       v0, v1, v2, v3, v4, v5, v6, v7, t10, t11, t12, t13;

    for (int i = 0; i < 8; i++, src++) {
        if (!(src[8 * 1] | src[8 * 2] | src[8 * 3] | src[8 * 4] | src[8 * 5] | src[8 * 6] | src[8 * 7])) {
            /* what the transform below gives for it */
            src[8 * 1] = src[8 * 2] = src[8 * 3] = src[8 * 4] = src[8 * 5] = src[8 * 6] = src[8 * 7] = src[0];
            continue;
        }
        v0  = src[8 * 0];
        v1  = src[8 * 2];
        v2  = src[8 * 4];
        v3  = src[8 * 6];
        t10 = v0 + v2;
        t12 = v0 - v2;
        t11 = (v1 - v3) * M13 >> 12;
        v3 += v1;
        t11 -= v3;
        v0  = t10 + v3;
        v3  = t10 - v3;
        v1  = t11 + t12;
        v2  = t12 - t11;
        v4  = src[8 * 7];
        v5  = src[8 * 1];
        v6  = src[8 * 5];
        v7  = src[8 * 3];
        t10 = v5 - v4;
        t11 = v5 + v4;
        t12 = v6 - v7;
        v7 += v6;
        v5 = (t11 - v7) * M13 >> 12;
        v7 += t11;
        t13 = (t10 + t12) * M5 >> 12;
        v4  = t13 - (t10 * M2 >> 12);
        v6  = t13 - (t12 * M4 >> 12) - v7;
        v5 -= v6;
        v4 -= v5;
        src[8 * 0] = v0 + v7;
        src[8 * 7] = v0 - v7;
        src[8 * 1] = v1 + v6;
        src[8 * 6] = v1 - v6;
        src[8 * 2] = v2 + v5;
        src[8 * 5] = v2 - v5;
        src[8 * 3] = v3 + v4;
        src[8 * 4] = v3 - v4;
    }

    src -= 8;
    for (int i = 0; i < 8; i++, src += 8, dst += 8) {
        v0  = src[0] + (128L << 8); /* the level shift of -128 goes here */
        v1  = src[2];
        v2  = src[4];
        v3  = src[6];
        t10 = v0 + v2;
        t12 = v0 - v2;
        t11 = (v1 - v3) * M13 >> 12;
        v3 += v1;
        t11 -= v3;
        v0  = t10 + v3;
        v3  = t10 - v3;
        v1  = t11 + t12;
        v2  = t12 - t11;
        v4  = src[7];
        v5  = src[1];
        v6  = src[5];
        v7  = src[3];
        t10 = v5 - v4;
        t11 = v5 + v4;
        t12 = v6 - v7;
        v7 += v6;
        v5 = (t11 - v7) * M13 >> 12;
        v7 += t11;
        t13 = (t10 + t12) * M5 >> 12;
        v4  = t13 - (t10 * M2 >> 12);
        v6  = t13 - (t12 * M4 >> 12) - v7;
        v5 -= v6;
        v4 -= v5;
        dst[0] = (int16_t)((v0 + v7) >> 8);
        dst[7] = (int16_t)((v0 - v7) >> 8);
        dst[1] = (int16_t)((v1 + v6) >> 8);
        dst[6] = (int16_t)((v1 - v6) >> 8);
        dst[2] = (int16_t)((v2 + v5) >> 8);
        dst[5] = (int16_t)((v2 - v5) >> 8);
        dst[3] = (int16_t)((v3 + v4) >> 8);
        dst[4] = (int16_t)((v3 - v4) >> 8);
    }
}

/* the blocks of an MCU; one not wanted is only read */
DGX_HOT static __attribute__((noinline)) dgx_jd_result_t dgx_jd_mcu_load(dgx_jdec_t *jd, int want)
{
    int32_t        *tmp = jd->workbuf;
    int16_t        *bp  = jd->mcubuf;
    const unsigned  nby = (unsigned)jd->msx * jd->msy; /* Y blocks: 1, 2 or 4 */
    dgx_jd_bits_t   b   = {jd->wreg, jd->dbit, jd->dptr, jd->dctr};
    dgx_jd_result_t rc  = DGX_JDR_OK;

    for (unsigned blk = 0; blk < nby + 2; blk++, bp += 64) {
        const unsigned cmp = blk < nby ? 0 : blk - nby + 1; /* Y, Cb, Cr */
        if (cmp && jd->ncomp != 3) {
            /* gray: no chroma */
            if (want)
                for (unsigned i = 0; i < 64; i++) bp[i] = 128;
            continue;
        }
        const unsigned       id = cmp ? 1 : 0;
        const dgx_jd_huff_t *ac = jd->huff[id][1];
        int                  d  = dgx_jd_huff(jd, &b, jd->huff[id][0]);
        if (d < 0) {
            rc = (dgx_jd_result_t)(0 - d);
            break;
        }
        unsigned bc = (unsigned)d;
        d           = jd->dcv[cmp];
        if (bc) {
            int e = dgx_jd_take(jd, &b, bc);
            if (e < 0) {
                rc = (dgx_jd_result_t)(0 - e);
                break;
            }
            bc = 1u << (bc - 1);
            if (!(e & (int)bc)) e -= (int)(bc << 1) - 1;
            d += e;
            jd->dcv[cmp] = (int16_t)d;
        }
        if (!want) {
            for (unsigned z = 1; z < 64; z++) {
                const int s = dgx_jd_huff(jd, &b, ac);
                if (!s) break;
                if (s < 0) {
                    rc = (dgx_jd_result_t)(0 - s);
                    goto out;
                }
                z += (unsigned)s >> 4;
                if (z >= 64) {
                    rc = DGX_JDR_FMT1;
                    goto out;
                }
                if (s & 15) {
                    const int e = dgx_jd_take(jd, &b, (unsigned)s & 15);
                    if (e < 0) {
                        rc = (dgx_jd_result_t)(0 - e);
                        goto out;
                    }
                }
            }
            continue;
        }
        const int32_t *dqf = jd->qttbl[jd->qtid[cmp]];
        tmp[0]             = d * dqf[0] >> 8;
        memset(&tmp[1], 0, 63 * sizeof(int32_t));
        unsigned z = 1;
        do {
            const int s = dgx_jd_huff(jd, &b, ac);
            if (!s) break;
            if (s < 0) {
                rc = (dgx_jd_result_t)(0 - s);
                goto out;
            }
            z += (unsigned)s >> 4;
            if (z >= 64) {
                rc = DGX_JDR_FMT1;
                goto out;
            }
            if ((bc = (unsigned)s & 15) != 0) {
                int e = dgx_jd_take(jd, &b, bc);
                if (e < 0) {
                    rc = (dgx_jd_result_t)(0 - e);
                    goto out;
                }
                bc = 1u << (bc - 1);
                if (!(e & (int)bc)) e -= (int)(bc << 1) - 1;
                const unsigned i = dgx_jd_zig[z];
                tmp[i]           = e * dqf[i] >> 8;
            }
        } while (++z < 64);
        if (z == 1 || jd->scale == 3) {
            /* no AC element, or only the DC is wanted */
            const int16_t v = (int16_t)((*tmp / 256) + 128);
            for (unsigned i = 0; i < 64; i++) bp[i] = v;
        } else {
            dgx_jd_idct(tmp, bp);
        }
    }
out:
    jd->wreg = b.w, jd->dbit = (uint8_t)b.n, jd->dptr = b.p, jd->dctr = b.left;
    return rc;
}

/* ---- the pixels ---- */

#define DGX_JD_CV 1024 /* the accuracy of R0.03 on 32 bits */

static inline __attribute__((always_inline)) int dgx_jd_clip(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

/* a pixel of brightness yy and what the chroma gives red, takes from green and gives blue */
static inline __attribute__((always_inline)) uint8_t *dgx_jd_pixel(uint8_t *o, int fmt, int yy, int ar, int ag, int ab)
{
    const int r = dgx_jd_clip(yy + ar), g = dgx_jd_clip(yy - ag), b = dgx_jd_clip(yy + ab);
    if (fmt == DGX_JD_565) {
        /* the high byte first, one store: the pieces are of whole pixels */
        *(uint16_t *)(void *)o = (uint16_t)((r & 0xF8) | g >> 5 | (((g << 3 & 0xE0) | b >> 3) << 8));
        return o + 2;
    }
    o[0] = (uint8_t)r, o[1] = (uint8_t)g, o[2] = (uint8_t)b;
    return o + 3;
}

/* the same of colors already in range */
static inline __attribute__((always_inline)) uint8_t *dgx_jd_rgb(uint8_t *o, int fmt, int r, int g, int b)
{
    return dgx_jd_pixel(o, fmt, 0, r, -g, b);
}

/* what the chroma samples of rows first..last of the chroma blocks give red, take from green and give blue, as R0.03 reckons it */
static inline __attribute__((always_inline)) void dgx_jd_chroma(const dgx_jdec_t *jd, int16_t add[3][64], unsigned first, unsigned last)
{
    const int16_t *cb = jd->mcubuf + jd->msx * jd->msy * 64;
    for (unsigned i = first * 8; i < (last + 1) * 8; i++) {
        const int b = cb[i] - 128, r = cb[i + 64] - 128;
        add[0][i]   = (int16_t)(((int)(1.402 * DGX_JD_CV) * r) / DGX_JD_CV);
        add[1][i]   = (int16_t)(((int)(0.344 * DGX_JD_CV) * b + (int)(0.714 * DGX_JD_CV) * r) / DGX_JD_CV);
        add[2][i]   = (int16_t)(((int)(1.772 * DGX_JD_CV) * b) / DGX_JD_CV);
    }
}

/*
 * A part of an MCU, its pixels lx0..lx1 and ly0..ly1, not smaller. What the
 * chroma gives red, green and blue is reckoned first, once for each sample
 * of the rows that are put; then each pixel takes it, a Y block of 8 pixels
 * at a time.
 */
static inline __attribute__((always_inline)) void dgx_jd_put1(const dgx_jdec_t *jd, uint8_t *to, size_t pitch, unsigned lx0, unsigned lx1, unsigned ly0, unsigned ly1, int fmt)
{
    const unsigned msx = jd->msx, hs = msx == 2, vs = jd->msy == 2;
    int16_t        add[3][64]; /* red, green taken, blue; by the chroma sample, where two pixels or more share it */
    if (jd->ncomp == 1) {
        /* gray: the brightness alone */
        for (unsigned iy = ly0; iy <= ly1; iy++, to += pitch) {
            const int16_t *yrow = jd->mcubuf + (iy >> 3) * msx * 64 + (iy & 7) * 8;
            uint8_t       *o    = to;
            for (unsigned ix = lx0; ix <= lx1; ix++) {
                const int v = dgx_jd_clip(yrow[(ix >> 3) * 64 + (ix & 7)]);
                o           = dgx_jd_rgb(o, fmt, v, v, v);
            }
        }
        return;
    }
    if (hs) dgx_jd_chroma(jd, add, ly0 >> vs, ly1 >> vs);
    for (unsigned iy = ly0; iy <= ly1; iy++, to += pitch) {
        const int16_t *yrow = jd->mcubuf + (iy >> 3) * msx * 64 + (iy & 7) * 8;
        const unsigned c    = (iy >> vs) * 8;
        uint8_t       *o    = to;
        for (unsigned bx = lx0 >> 3; bx <= lx1 >> 3; bx++) {
            const int16_t *py = yrow + bx * 64;
            const unsigned k  = c + ((bx * 8) >> hs); /* the chroma of the first pixel of the block */
            const int16_t *ar = add[0] + k, *ag = add[1] + k, *ab = add[2] + k;
            unsigned       i = bx == lx0 >> 3 ? lx0 & 7 : 0, end = bx == lx1 >> 3 ? lx1 & 7 : 7;
            if (!hs) {
                /* 4:4:4, one block across: a chroma sample to each pixel, reckoned here, not loaded thrice */
                const int16_t *pc = jd->mcubuf + 64 + c;
                for (; i <= end; i++) {
                    const int b = pc[i] - 128, r = pc[i + 64] - 128;
                    o           = dgx_jd_pixel(o, fmt, py[i], ((int)(1.402 * DGX_JD_CV) * r) / DGX_JD_CV,
                                               ((int)(0.344 * DGX_JD_CV) * b + (int)(0.714 * DGX_JD_CV) * r) / DGX_JD_CV, ((int)(1.772 * DGX_JD_CV) * b) / DGX_JD_CV);
                }
                continue;
            }
            if (i & 1) o = dgx_jd_pixel(o, fmt, py[i], ar[i >> 1], ag[i >> 1], ab[i >> 1]), i++;
            for (; i < end; i += 2) {
                const unsigned h = i >> 1;
                const int      r = ar[h], g = ag[h], b = ab[h];
                o                = dgx_jd_pixel(o, fmt, py[i], r, g, b);
                o                = dgx_jd_pixel(o, fmt, py[i + 1], r, g, b);
            }
            if (i == end) o = dgx_jd_pixel(o, fmt, py[i], ar[i >> 1], ag[i >> 1], ab[i >> 1]);
        }
    }
}

DGX_HOT static __attribute__((noinline)) void dgx_jd_put565(const dgx_jdec_t *jd, uint8_t *to, size_t pitch, unsigned lx0, unsigned lx1, unsigned ly0, unsigned ly1)
{
    dgx_jd_put1(jd, to, pitch, lx0, lx1, ly0, ly1, DGX_JD_565);
}

static __attribute__((noinline)) void dgx_jd_put888(const dgx_jdec_t *jd, uint8_t *to, size_t pitch, unsigned lx0, unsigned lx1, unsigned ly0, unsigned ly1)
{
    dgx_jd_put1(jd, to, pitch, lx0, lx1, ly0, ly1, DGX_JD_888);
}

/* smaller 2 or 4 times: the mean of the colors of a square, as R0.03 reckons it */
static __attribute__((noinline)) void dgx_jd_put_mean(const dgx_jdec_t *jd, uint8_t *to, size_t pitch, unsigned lx0, unsigned lx1, unsigned ly0, unsigned ly1)
{
    const unsigned msx = jd->msx, hs = msx == 2, vs = jd->msy == 2, sc = jd->scale, w = 1u << sc;
    int16_t        add[3][64];
    dgx_jd_chroma(jd, add, (ly0 << sc) >> vs, (((ly1 + 1) << sc) - 1) >> vs);
    for (unsigned oy = ly0; oy <= ly1; oy++, to += pitch) {
        uint8_t *o = to;
        for (unsigned ox = lx0; ox <= lx1; ox++) {
            unsigned r = 0, g = 0, b = 0;
            for (unsigned sy = oy << sc; sy < (oy + 1) << sc; sy++) {
                const int16_t *yrow = jd->mcubuf + (sy >> 3) * msx * 64 + (sy & 7) * 8;
                const unsigned c    = (sy >> vs) * 8;
                for (unsigned sx = ox << sc; sx < (ox << sc) + w; sx++) {
                    const unsigned k  = c + (sx >> hs);
                    const int      yy = yrow[(sx >> 3) * 64 + (sx & 7)];
                    r += (unsigned)dgx_jd_clip(yy + add[0][k]);
                    g += (unsigned)dgx_jd_clip(yy - add[1][k]);
                    b += (unsigned)dgx_jd_clip(yy + add[2][k]);
                }
            }
            o = dgx_jd_rgb(o, jd->format, (int)(r >> (2 * sc)), (int)(g >> (2 * sc)), (int)(b >> (2 * sc)));
        }
    }
}

/* smaller 8 times: the DC of each Y block, the chroma of the MCU */
static __attribute__((noinline)) void dgx_jd_put_dc(const dgx_jdec_t *jd, uint8_t *to, size_t pitch, unsigned lx0, unsigned lx1, unsigned ly0, unsigned ly1)
{
    const unsigned msx = jd->msx;
    const int16_t *pc  = jd->mcubuf + msx * jd->msy * 64;
    const int      cb = pc[0] - 128, cr = pc[64] - 128;
    for (unsigned iy = ly0; iy <= ly1; iy++, to += pitch) {
        uint8_t *o = to;
        for (unsigned ix = lx0; ix <= lx1; ix++) {
            const int yy = jd->mcubuf[(iy * msx + ix) * 64];
            o            = dgx_jd_pixel(o, jd->format, yy, (int)(1.402 * DGX_JD_CV) * cr / DGX_JD_CV,
                                        ((int)(0.344 * DGX_JD_CV) * cb + (int)(0.714 * DGX_JD_CV) * cr) / DGX_JD_CV, (int)(1.772 * DGX_JD_CV) * cb / DGX_JD_CV);
        }
    }
}

/* the part `v` of the MCU whose left top output pixel is at (ox, oy) */
DGX_HOT static dgx_jd_result_t dgx_jd_mcu_output(dgx_jdec_t *jd, dgx_jd_place_t place, dgx_jd_done_t done, const dgx_jd_rect_t *v, unsigned ox, unsigned oy)
{
    size_t   pitch = 0;
    uint8_t *to    = place(jd, v, &pitch);
    if (!to) return DGX_JDR_INTR;
    const unsigned lx0 = v->left - ox, lx1 = v->right - ox, ly0 = v->top - oy, ly1 = v->bottom - oy;
    if (!jd->scale) {
        if (jd->format == DGX_JD_565)
            dgx_jd_put565(jd, to, pitch, lx0, lx1, ly0, ly1);
        else
            dgx_jd_put888(jd, to, pitch, lx0, lx1, ly0, ly1);
    } else if (jd->scale == 3) {
        dgx_jd_put_dc(jd, to, pitch, lx0, lx1, ly0, ly1);
    } else {
        dgx_jd_put_mean(jd, to, pitch, lx0, lx1, ly0, ly1);
    }
    return done(jd, v) ? DGX_JDR_OK : DGX_JDR_INTR;
}

/* ---- the calls ---- */

#define DGX_JD_WORD(ptr) (uint16_t)(((uint16_t) * ((const uint8_t *)(ptr)) << 8) | (uint16_t) * (const uint8_t *)((ptr) + 1))

dgx_jd_result_t dgx_jd_prepare(dgx_jdec_t *jd, size_t (*infunc)(dgx_jdec_t *, uint8_t *, size_t), void *pool, size_t sz_pool, void *dev)
{
    uint8_t        *seg, b;
    uint16_t        marker;
    unsigned int    n, i, ofs;
    size_t          len;
    dgx_jd_result_t rc;

    memset(jd, 0, sizeof(*jd));
    jd->pool    = pool;
    jd->sz_pool = sz_pool;
    jd->infunc  = infunc;
    jd->device  = dev;
    jd->format  = DGX_JD_888;
    jd->want    = (dgx_jd_rect_t){0, 0xFFFF, 0, 0xFFFF};

    jd->inbuf = seg = (uint8_t *)dgx_jd_alloc(jd, DGX_JD_SZBUF);
    if (!seg) return DGX_JDR_MEM1;

    ofs = marker = 0; /* the SOI marker */
    do {
        if (jd->infunc(jd, seg, 1) != 1) return DGX_JDR_INP;
        ofs++;
        marker = (uint16_t)(marker << 8 | seg[0]);
    } while (marker != 0xFFD8);

    for (;;) {
        if (jd->infunc(jd, seg, 4) != 4) return DGX_JDR_INP;
        marker = DGX_JD_WORD(seg);
        len    = DGX_JD_WORD(seg + 2);
        if (len <= 2 || (marker >> 8) != 0xFF) return DGX_JDR_FMT1;
        len -= 2;
        ofs += 4 + len;

        switch (marker & 0xFF) {
        case 0xC0: /* SOF0, baseline */
            if (len > DGX_JD_SZBUF) return DGX_JDR_MEM2;
            if (jd->infunc(jd, seg, len) != len) return DGX_JDR_INP;
            jd->width  = DGX_JD_WORD(&seg[3]);
            jd->height = DGX_JD_WORD(&seg[1]);
            jd->ncomp  = seg[5];
            if (jd->ncomp != 3 && jd->ncomp != 1) return DGX_JDR_FMT3;
            for (i = 0; i < jd->ncomp; i++) {
                b = seg[7 + 3 * i]; /* the sampling factors */
                if (i == 0) {
                    if (b != 0x11 && b != 0x22 && b != 0x21) return DGX_JDR_FMT3; /* 4:4:4, 4:2:0 or 4:2:2 */
                    jd->msx = b >> 4;
                    jd->msy = b & 15;
                } else {
                    if (b != 0x11) return DGX_JDR_FMT3;
                }
                jd->qtid[i] = seg[8 + 3 * i];
                if (jd->qtid[i] > 3) return DGX_JDR_FMT3;
            }
            break;

        case 0xDD: /* DRI */
            if (len > DGX_JD_SZBUF) return DGX_JDR_MEM2;
            if (jd->infunc(jd, seg, len) != len) return DGX_JDR_INP;
            jd->nrst = DGX_JD_WORD(seg);
            break;

        case 0xC4: /* DHT */
            if (len > DGX_JD_SZBUF) return DGX_JDR_MEM2;
            if (jd->infunc(jd, seg, len) != len) return DGX_JDR_INP;
            rc = dgx_jd_ht(jd, seg, len);
            if (rc) return rc;
            break;

        case 0xDB: /* DQT */
            if (len > DGX_JD_SZBUF) return DGX_JDR_MEM2;
            if (jd->infunc(jd, seg, len) != len) return DGX_JDR_INP;
            rc = dgx_jd_qt(jd, seg, len);
            if (rc) return rc;
            break;

        case 0xDA: /* SOS */
            if (len > DGX_JD_SZBUF) return DGX_JDR_MEM2;
            if (jd->infunc(jd, seg, len) != len) return DGX_JDR_INP;
            if (!jd->width || !jd->height) return DGX_JDR_FMT1;
            if (seg[0] != jd->ncomp) return DGX_JDR_FMT3;
            /* a table the picture has not given is the standard one */
            for (const uint8_t *t = dgx_jd_std_dht; t < dgx_jd_std_dht + sizeof(dgx_jd_std_dht);) {
                size_t tn = 17;
                for (i = 1; i <= 16; i++) tn += t[i];
                if (!jd->huff[t[0] & 1][t[0] >> 4]) {
                    rc = dgx_jd_ht(jd, t, tn);
                    if (rc) return rc;
                }
                t += tn;
            }
            for (i = 0; i < jd->ncomp; i++) {
                b = seg[2 + 2 * i]; /* the Huffman tables */
                if (b != 0x00 && b != 0x11) return DGX_JDR_FMT3;
                n = i ? 1 : 0;
                if (!jd->huff[n][0] || !jd->huff[n][1]) return DGX_JDR_FMT1;
                if (!jd->qttbl[jd->qtid[i]]) return DGX_JDR_FMT1;
            }
            n = (unsigned)jd->msy * jd->msx;
            if (!n) return DGX_JDR_FMT1; /* no SOF0 */
            jd->workbuf = (int32_t *)dgx_jd_alloc(jd, 64 * sizeof(int32_t));
            if (!jd->workbuf) return DGX_JDR_MEM1;
            jd->mcubuf = (int16_t *)dgx_jd_alloc(jd, (n + 2) * 64 * sizeof(int16_t));
            if (!jd->mcubuf) return DGX_JDR_MEM1;
            /* the reads that follow are aligned to the input buffer in the stream */
            if ((ofs %= DGX_JD_SZBUF) != 0) jd->dctr = jd->infunc(jd, seg + ofs, (size_t)(DGX_JD_SZBUF - ofs));
            jd->dptr = seg + ofs;
            return DGX_JDR_OK;

        case 0xC1: /* SOF1 */
        case 0xC2: /* SOF2: progressive */
        case 0xC3:
        case 0xC5:
        case 0xC6:
        case 0xC7:
        case 0xC9:
        case 0xCA:
        case 0xCB:
        case 0xCD:
        case 0xCE:
        case 0xCF:
        case 0xD9: /* EOI */
            return DGX_JDR_FMT3;

        default: /* comments, EXIF and the like are skipped */
            if (jd->infunc(jd, NULL, len) != len) return DGX_JDR_INP;
        }
    }
}

DGX_HOT dgx_jd_result_t dgx_jd_decomp(dgx_jdec_t *jd, dgx_jd_place_t place, dgx_jd_done_t done, uint8_t scale)
{
    if (scale > 3) return DGX_JDR_PAR;
    jd->scale         = scale;
    const unsigned mx = jd->msx * 8u, my = jd->msy * 8u;
    const int      wl = jd->want.left, wr = jd->want.right, wt = jd->want.top, wb = jd->want.bottom;
    uint16_t       rst = 0, rsc = 0;
    jd->dcv[2] = jd->dcv[1] = jd->dcv[0] = 0;

    for (unsigned y = 0; y < jd->height; y += my) {
        const int oy = (int)(y >> scale);
        if (oy > wb) break; /* below what is wanted */
        const int ry = (int)((y + my <= jd->height ? my : jd->height - y) >> scale);
        const int t = oy > wt ? oy : wt, bt = oy + ry - 1 < wb ? oy + ry - 1 : wb;
        for (unsigned x = 0; x < jd->width; x += mx) {
            if (jd->nrst && rst++ == jd->nrst) {
                const dgx_jd_result_t rc = dgx_jd_restart(jd, rsc++);
                if (rc != DGX_JDR_OK) return rc;
                rst = 1;
            }
            const int ox = (int)(x >> scale), rx = (int)((x + mx <= jd->width ? mx : jd->width - x) >> scale);
            const int l = ox > wl ? ox : wl, r = ox + rx - 1 < wr ? ox + rx - 1 : wr;
            const int want = rx > 0 && ry > 0 && l <= r && t <= bt;
            dgx_jd_result_t rc = dgx_jd_mcu_load(jd, want);
            if (rc != DGX_JDR_OK) return rc;
            if (want) {
                const dgx_jd_rect_t v = {(uint16_t)l, (uint16_t)r, (uint16_t)t, (uint16_t)bt};
                rc                    = dgx_jd_mcu_output(jd, place, done, &v, (unsigned)ox, (unsigned)oy);
                if (rc != DGX_JDR_OK) return rc;
            }
        }
    }
    return DGX_JDR_OK;
}

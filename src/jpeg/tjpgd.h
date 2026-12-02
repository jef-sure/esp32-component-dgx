#pragma once
/*----------------------------------------------------------------------------/
/ TJpgDec - Tiny JPEG Decompressor R0.03 include file         (C)ChaN, 2021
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
/ Changed for DGX by Anton Petrusevich, 2026: names of its own, so that the
/ decoder lives beside the one in the ROM of a chip and that of esp_jpeg;
/ pixels written where the caller asks, 16 bits the high byte first or 24;
/ a part of the picture asked for, the rest only read; see tjpgd.c.
/----------------------------------------------------------------------------*/

#include <stddef.h>
#include <stdint.h>

/* the size of the input buffer */
#define DGX_JD_SZBUF 512

typedef enum {
    DGX_JDR_OK = 0, /* succeeded */
    DGX_JDR_INTR,   /* stopped by the output */
    DGX_JDR_INP,    /* the input failed or ended too soon */
    DGX_JDR_MEM1,   /* the memory pool is too small */
    DGX_JDR_MEM2,   /* the input buffer is too small for a segment */
    DGX_JDR_PAR,    /* a wrong parameter */
    DGX_JDR_FMT1,   /* the data is spoiled */
    DGX_JDR_FMT2,   /* a right format, not taken */
    DGX_JDR_FMT3    /* a JPEG this decoder does not take: progressive and the like */
} dgx_jd_result_t;

/* what the output pixels are */
enum { DGX_JD_565 = 2 /* 16 bits, the high byte first */, DGX_JD_888 = 3 /* red, green, blue */ };

/* a rectangle of the output picture, its sides included */
typedef struct {
    uint16_t left, right, top, bottom;
} dgx_jd_rect_t;

typedef struct dgx_jdec dgx_jdec_t;

/* bits a Huffman code is looked up by at once, as libjpeg does */
#define DGX_JD_LOOK 8

/* a canonical Huffman table: the largest code of each length and where its values start */
typedef struct {
    int32_t        maxcode[17]; /* [1..16]; -1: no code so long */
    int32_t        valofs[17];  /* the value of a code of length l is val[code + valofs[l]] */
    const uint8_t *val;
    /* by the next DGX_JD_LOOK bits: the length of a code no longer, by 8 bits, and its value; 0 for a longer code */
    uint16_t       look[1 << DGX_JD_LOOK];
    /*
     * Of an AC table, NULL for one of DC: by the next DGX_JD_FAST_AC bits, a
     * code and the bits of its value that are no longer: the value, -128 to
     * 127, times 256, the run of zeros before it times 16, and the bits of
     * both; 0 for the others.
     */
    int16_t       *fast;
} dgx_jd_huff_t;

/* bits an AC element, its code and value, is looked up by at once, as stb_image and libjpeg-turbo do */
#define DGX_JD_FAST_AC 9

struct dgx_jdec {
    size_t         dctr;              /* bytes left in the input buffer */
    const uint8_t *dptr;              /* the next of them */
    uint8_t       *inbuf;             /* the input buffer */
    uint32_t       wreg;              /* bits read and not taken yet, the low dbit of it */
    uint8_t        dbit;              /* how many */
    uint8_t        marker;            /* a marker met in the data, 0: none */
    uint8_t        scale;             /* the output is smaller 1 << scale times */
    uint8_t        format;            /* DGX_JD_565 or DGX_JD_888 */
    /* the IDCT of R0.03 to the bit; 0: a faster one where the chip has one, its pixels within a step */
    uint8_t        exact;
    uint8_t        msx, msy;          /* the MCU in blocks */
    uint8_t        qtid[3];           /* the quantizer table of each component */
    uint8_t        ncomp;             /* 1: gray, 3: color */
    int16_t        dcv[3];            /* the DC value of the block before, each component */
    uint16_t       nrst;              /* the restart interval */
    uint16_t       width, height;     /* of the picture, not reduced */
    dgx_jd_rect_t  want;              /* the part of the output asked for; all of it after dgx_jd_prepare() */
    dgx_jd_huff_t *huff[2][2];        /* [table][DC, AC] */
    int32_t       *qttbl[4];          /* the dequantizers */
    int32_t       *workbuf;           /* a block for the IDCT */
    int16_t       *mcubuf;            /* the blocks of an MCU */
    void          *pool;              /* the memory left */
    size_t         sz_pool;
    size_t (*infunc)(dgx_jdec_t *, uint8_t *, size_t); /* reads, or skips with a NULL buffer */
    void *device;                                      /* of the caller */
};

/*
 * Where the pixels of `r` go: the left top one, the rows `*pitch` bytes
 * apart; pixels of 16 bits at an even address, each written at once. NULL
 * stops the decoding with DGX_JDR_INTR.
 */
typedef uint8_t *(*dgx_jd_place_t)(dgx_jdec_t *jd, const dgx_jd_rect_t *r, size_t *pitch);
/* the pixels of `r` are there; 0 stops the decoding with DGX_JDR_INTR */
typedef int (*dgx_jd_done_t)(dgx_jdec_t *jd, const dgx_jd_rect_t *r);

dgx_jd_result_t dgx_jd_prepare(dgx_jdec_t *jd, size_t (*infunc)(dgx_jdec_t *, uint8_t *, size_t), void *pool, size_t sz_pool, void *dev);

/*
 * The picture smaller 1 << scale times (scale 0 to 3), in jd->format; only
 * the part jd->want, in pixels of the smaller picture, is put: the blocks
 * outside it are only read, and the decoding ends below it.
 */
dgx_jd_result_t dgx_jd_decomp(dgx_jdec_t *jd, dgx_jd_place_t place, dgx_jd_done_t done, uint8_t scale);

/* an MCU read and turned into blocks, waiting to be put */
typedef struct {
    int16_t *blocks; /* dgx_jd_mcu_bytes() of them: the Y blocks, then Cb and Cr */
    /*
     * NULL, or dgx_jd_list_bytes() on 16 bytes where the loading half only
     * lists what the Huffman codes give, and the putting half makes the
     * blocks of it in `blocks`, which it gives: so the two share the work
     * more evenly. Each block has DGX_JD_LIST_BLOCK bytes of it: the DC as
     * 16 bits, a byte of how many coefficients there are and whether the
     * block has no AC code at all (the high bit); from byte 4 on the place of
     * each in the block, row after row, a byte; from byte 80 on their values,
     * 16 bits each. A byte 0xFF for how many: the block is made already, 16
     * bytes on.
     */
    uint8_t      *list;
    /* set when it is taken: the loading half makes the chroma blocks itself, or the block of a grayscale picture, as the putting half is behind */
    uint8_t       make;
    dgx_jd_rect_t v;      /* the part of it that is put, in pixels of the output */
    uint16_t      ox, oy; /* its left top pixel there */
} dgx_jd_mcu_t;

/* bytes of the blocks of an MCU, after dgx_jd_prepare() */
static inline size_t dgx_jd_mcu_bytes(const dgx_jdec_t *jd)
{
    return ((size_t)jd->msx * jd->msy + 2u) * 64u * sizeof(int16_t);
}

/* bytes of the list of a block: the most it has, values from 80 on, 80 + 63 * 2, on 16; and a block made, 16 + 128 */
#define DGX_JD_LIST_BLOCK 208u
/* where the places and the values of the coefficients start in it */
#define DGX_JD_LIST_AT     4u
#define DGX_JD_LIST_VALUES 80u

/* bytes of the list of an MCU, after dgx_jd_prepare() */
static inline size_t dgx_jd_list_bytes(const dgx_jdec_t *jd)
{
    return ((size_t)jd->msx * jd->msy + 2u) * DGX_JD_LIST_BLOCK;
}

/*
 * dgx_jd_decomp() in two halves, which two processors may do at once. This
 * one reads the picture and turns every MCU of jd->want into blocks, in the
 * order dgx_jd_decomp() puts them: each into the MCU `take` gives, handed
 * on by `loaded`. NULL from `take` stops it with DGX_JDR_INTR. It reads the
 * input and writes the state of the reading; the other half reads only the
 * size of the MCUs, the scale and the format, set before.
 */
dgx_jd_result_t dgx_jd_decomp_load(dgx_jdec_t *jd, uint8_t scale, dgx_jd_mcu_t *(*take)(void *ctx), void (*loaded)(void *ctx, dgx_jd_mcu_t *mcu),
                                   void *ctx);

/* the other half: an MCU loaded put as dgx_jd_decomp() puts it, the MCUs in the order they were loaded */
dgx_jd_result_t dgx_jd_mcu_put(dgx_jdec_t *jd, dgx_jd_place_t place, dgx_jd_done_t done, dgx_jd_mcu_t *mcu);

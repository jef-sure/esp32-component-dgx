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

/* a canonical Huffman table: the largest code of each length and where its values start */
typedef struct {
    int32_t        maxcode[17]; /* [1..16]; -1: no code so long */
    int32_t        valofs[17];  /* the value of a code of length l is val[code + valofs[l]] */
    const uint8_t *val;
} dgx_jd_huff_t;

struct dgx_jdec {
    size_t         dctr;              /* bytes left in the input buffer */
    const uint8_t *dptr;              /* the next of them */
    uint8_t       *inbuf;             /* the input buffer */
    uint32_t       wreg;              /* bits read and not taken yet, the low dbit of it */
    uint8_t        dbit;              /* how many */
    uint8_t        marker;            /* a marker met in the data, 0: none */
    uint8_t        scale;             /* the output is smaller 1 << scale times */
    uint8_t        format;            /* DGX_JD_565 or DGX_JD_888 */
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

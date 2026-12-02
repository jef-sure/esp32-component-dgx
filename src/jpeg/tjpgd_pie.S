/*
 * tjpgd_pie.S: the pixels of TJpgDec by the vector instructions of the
 * ESP32-S3 (PIE), eight at a time, the same to the bit as dgx_jd_pixel() in
 * tjpgd.c makes them.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * void dgx_jd_pie565_rows(uint8_t *to, size_t pitch, const int16_t *y, const int16_t *add, unsigned how, const uint16_t *k)
 *
 * Rows of 16 pixels of an MCU whose chroma is shared by two pixels across
 * (4:2:2 and 4:2:0), as many as the low byte of `how` tells, from its row
 * given by the next byte, the rows of the place `pitch` bytes apart. `y` is
 * the first row in the left Y block, the right one is 64 samples further,
 * and the row after the last of a block is that of the block below, 128
 * further; `add` is what the chroma gives red for the first row, takes from
 * green 64 further and gives blue 128 further, 8 samples each, a sample to
 * two pixels; the next row of chroma is for the next row of pixels, or with
 * bit 16 of `how`, as at 4:2:0, for the next but one. The pixels go as
 * RGB565, the high byte first. `y` and `add` lie on 16 bytes; a row of the
 * place is stored on 16 bytes at once, on 4 by words, else by halves of
 * words. `k` holds 32, 2048, 255, 0xF8, 0x1C and 1.
 *
 * Each pixel: r, g, b = y + red, y - green, y + blue, each kept in 0..255;
 * then the two bytes (r & 0xF8) | g >> 5 and (g << 3 & 0xE0) | b >> 3, the
 * second in the high byte of the stored 16 bits:
 * (r & 0xF8) | (b & 0xF8) << 5 | (g & 0x1C) << 11 | g >> 5.
 * The multiplications shift right by SAR: 0 for the products, 5 for g >> 5.
 */

    .text
    .align  4
    .global dgx_jd_pie565_rows
    .type   dgx_jd_pie565_rows, @function

/* the word \lane of q1, two pixels, stored as two halves at \at of a12 */
.macro DGX_JD_PIE_HALVES lane, at
    ee.movi.32.a    q1, a13, \lane
    s16i            a13, a12, \at
    srli            a13, a13, 16
    s16i            a13, a12, \at + 2
.endm

/*
 * q0 the brightness, q1 q2 q3 what red, green and blue take of the chroma;
 * the result in q1, stored at a12, which moves on: \words 0 at once on 16
 * bytes, 1 as four words on 4, 2 as eight halves of words on 2. a7 holds
 * the address of 0x1C, a8 that of 1, a11 is 0, a15 is free.
 */
.macro DGX_JD_PIE_PIX8 words
    ee.vadds.s16    q1, q0, q1      /* r = y + red */
    ee.vsubs.s16    q2, q0, q2      /* g = y - green */
    ee.vadds.s16    q3, q0, q3      /* b = y + blue */
    ee.zero.q       q0
    ee.vmax.s16     q1, q1, q0
    ee.vmax.s16     q2, q2, q0
    ee.vmax.s16     q3, q3, q0
    ee.vmin.s16     q1, q1, q6
    ee.vmin.s16     q2, q2, q6
    ee.vmin.s16     q3, q3, q6
    ee.andq         q1, q1, q7      /* r & 0xF8 */
    ee.andq         q3, q3, q7      /* b & 0xF8 */
    wsr.sar         a11             /* 0 */
    ee.vmul.u16     q3, q3, q4      /* (b & 0xF8) << 5 */
    ee.orq          q1, q1, q3
    ee.vldbc.16     q0, a7          /* 0x1C */
    ee.andq         q3, q2, q0
    ee.vmul.u16     q3, q3, q5      /* (g & 0x1C) << 11 */
    ee.orq          q1, q1, q3
    movi            a15, 5
    wsr.sar         a15
    ee.vldbc.16     q0, a8          /* 1 */
    ee.vmul.u16     q2, q2, q0      /* g >> 5 */
    ee.orq          q1, q1, q2
.if \words == 2
    DGX_JD_PIE_HALVES 0, 0
    DGX_JD_PIE_HALVES 1, 4
    DGX_JD_PIE_HALVES 2, 8
    DGX_JD_PIE_HALVES 3, 12
    addi            a12, a12, 16
.elseif \words
    ee.movi.32.a    q1, a13, 0
    s32i            a13, a12, 0
    ee.movi.32.a    q1, a13, 1
    s32i            a13, a12, 4
    ee.movi.32.a    q1, a13, 2
    s32i            a13, a12, 8
    ee.movi.32.a    q1, a13, 3
    s32i            a13, a12, 12
    addi            a12, a12, 16
.else
    ee.vst.128.ip   q1, a12, 16
.endif
.endm

/* one row: the place at a2, the brightness at a4, the chroma at a5 */
.macro DGX_JD_PIE_ROW1 words
    mov             a12, a2
    /* the left block: the first four samples, each twice */
    mov             a14, a5
    ee.vldhbc.16.incp q1, q0, a14
    addi            a14, a5, 128    /* green */
    ee.vldhbc.16.incp q2, q0, a14
    addi            a14, a5, 256    /* blue */
    ee.vldhbc.16.incp q3, q0, a14
    mov             a15, a4
    ee.vld.128.ip   q0, a15, 0
    DGX_JD_PIE_PIX8 \words
    /* the right block: the last four */
    mov             a14, a5
    ee.vldhbc.16.incp q0, q1, a14
    addi            a14, a5, 128
    ee.vldhbc.16.incp q0, q2, a14
    addi            a14, a5, 256
    ee.vldhbc.16.incp q0, q3, a14
    addi            a15, a4, 128
    ee.vld.128.ip   q0, a15, 0
    DGX_JD_PIE_PIX8 \words
.endm

dgx_jd_pie565_rows:
    entry           a1, 32
    ee.vldbc.16     q4, a7          /* 32 */
    addi            a13, a7, 2
    ee.vldbc.16     q5, a13         /* 2048 */
    addi            a13, a7, 4
    ee.vldbc.16     q6, a13         /* 255 */
    addi            a13, a7, 6
    ee.vldbc.16     q7, a13         /* 0xF8 */
    addi            a8, a7, 10      /* 1 */
    addi            a7, a7, 8       /* 0x1C */
    extui           a9, a6, 8, 8    /* the row of the MCU */
    extui           a10, a6, 16, 1  /* the chroma shared down too */
    extui           a6, a6, 0, 8    /* rows */
    movi            a11, 0
    beqz            a6, 9f
1:
    /* the place on 16 bytes, on 4, or on 2 */
    extui           a13, a2, 0, 4
    beqz            a13, 3f
    extui           a13, a2, 0, 2
    beqz            a13, 2f
    DGX_JD_PIE_ROW1 2
    j               4f
2:
    DGX_JD_PIE_ROW1 1
    j               4f
3:
    DGX_JD_PIE_ROW1 0
4:
    add             a2, a2, a3
    /* the next row of the block, or after its last that of the block below, past the right one */
    addi            a4, a4, 16
    extui           a13, a9, 0, 3
    bnei            a13, 7, 5f
    addi            a4, a4, 128
5:
    /* the next row of chroma: after every row, or after an odd one when it is shared down */
    beqz            a10, 6f
    bbci            a9, 0, 7f
6:
    addi            a5, a5, 16
7:
    addi            a9, a9, 1
    addi            a6, a6, -1
    bnez            a6, 1b
9:
    retw.n

    .size   dgx_jd_pie565_rows, . - dgx_jd_pie565_rows

/*
 * void dgx_jd_pie565_rows8(uint8_t *to, size_t pitch, const int16_t *y, const int16_t *add, unsigned rows, const uint16_t *k)
 *
 * Rows of 8 pixels of an MCU of one block, of 4:4:4 or of a grayscale
 * picture: `rows` of them, the rows of the place `pitch` bytes apart, the
 * brightness from `y`, 8 samples a row. `add` is what the chroma gives red,
 * takes from green 64 samples further and gives blue 128 further, a sample to
 * each pixel, 8 a row; NULL for gray, where red, green and blue are the
 * brightness. The rest as for dgx_jd_pie565_rows().
 */
    .align  4
    .global dgx_jd_pie565_rows8
    .type   dgx_jd_pie565_rows8, @function

/* one row: the place at a2, the brightness at a4, the chroma at a5 unless \gray */
.macro DGX_JD_PIE_ROW8 words, gray
    mov             a12, a2
.if \gray
    ee.zero.q       q1
    ee.zero.q       q2
    ee.zero.q       q3
.else
    mov             a14, a5
    ee.vld.128.ip   q1, a14, 128    /* red */
    ee.vld.128.ip   q2, a14, 128    /* green */
    ee.vld.128.ip   q3, a14, 0      /* blue */
.endif
    ee.vld.128.ip   q0, a4, 16
    DGX_JD_PIE_PIX8 \words
.endm

/* the rows, \gray or not */
.macro DGX_JD_PIE_ROWS8 gray
1:
    extui           a13, a2, 0, 4
    beqz            a13, 3f
    extui           a13, a2, 0, 2
    beqz            a13, 2f
    DGX_JD_PIE_ROW8 2, \gray
    j               4f
2:
    DGX_JD_PIE_ROW8 1, \gray
    j               4f
3:
    DGX_JD_PIE_ROW8 0, \gray
4:
    add             a2, a2, a3
.if !\gray
    addi            a5, a5, 16
.endif
    addi            a6, a6, -1
    bnez            a6, 1b
.endm

dgx_jd_pie565_rows8:
    entry           a1, 32
    ee.vldbc.16     q4, a7          /* 32 */
    addi            a13, a7, 2
    ee.vldbc.16     q5, a13         /* 2048 */
    addi            a13, a7, 4
    ee.vldbc.16     q6, a13         /* 255 */
    addi            a13, a7, 6
    ee.vldbc.16     q7, a13         /* 0xF8 */
    addi            a8, a7, 10      /* 1 */
    addi            a7, a7, 8       /* 0x1C */
    movi            a11, 0
    beqz            a6, 9f
    beqz            a5, 8f
    DGX_JD_PIE_ROWS8 0
    retw.n
8:
    DGX_JD_PIE_ROWS8 1
9:
    retw.n

    .size   dgx_jd_pie565_rows8, . - dgx_jd_pie565_rows8

/*
 * void dgx_jd_pie_idct(const int16_t *in, int16_t *out, const int16_t *k)
 *
 * The inverse DCT of a block by the Arai algorithm of TJpgDec, the same
 * steps on 16 bits, eight lanes at a time. `in` is the block transposed, in
 * 1/8 of the scale tjpgd.c keeps it: the element of row u and column v at
 * v * 8 + u. The first pass runs along the rows of the block, the second,
 * after the result is transposed, along its columns, and `out` gets the
 * brightness row after row, as dgx_jd_idct() gives it, within one step. `k`
 * holds 1.41421, 1.08239, 2.61313 and 1.84776 in 1/4096, the level shift
 * 128 in 1/32, and 1. `in` and `out` lie on 16 bytes; the rest is on the
 * stack.
 */
    .align  4
    .global dgx_jd_pie_idct
    .type   dgx_jd_pie_idct, @function

/* one pass over the 8 vectors at \ain into \aout; \ae 4 vectors of room; \last: level shift first and 1/32 at the end */
.macro DGX_JD_PIE_IDCT8 ain, aout, ae, ak, t, u, last
    /* the even part: vectors 0, 2, 4, 6 */
    mov             \t, \ain
    ee.vld.128.ip   q0, \t, 32      /* v0 */
    ee.vld.128.ip   q1, \t, 32      /* v1 */
    ee.vld.128.ip   q2, \t, 32      /* v2 */
    ee.vld.128.ip   q3, \t, 0       /* v3 */
.if \last
    addi            \u, \ak, 8
    ee.vldbc.16     q5, \u          /* the level shift */
    ee.vadds.s16    q0, q0, q5
.endif
    ee.vadds.s16    q4, q0, q2      /* t10 = v0 + v2 */
    ee.vsubs.s16    q0, q0, q2      /* t12 = v0 - v2 */
    ee.vsubs.s16    q2, q1, q3      /* v1 - v3 */
    ee.vldbc.16     q5, \ak         /* M13 */
    ee.vmul.s16     q2, q2, q5      /* t11 = (v1 - v3) * M13 >> 12 */
    ee.vadds.s16    q3, q3, q1      /* v3 += v1 */
    ee.vsubs.s16    q2, q2, q3      /* t11 -= v3 */
    ee.vadds.s16    q1, q4, q3      /* v0 = t10 + v3 */
    ee.vsubs.s16    q3, q4, q3      /* v3 = t10 - v3 */
    ee.vadds.s16    q4, q2, q0      /* v1 = t11 + t12 */
    ee.vsubs.s16    q0, q0, q2      /* v2 = t12 - t11 */
    mov             \t, \ae
    ee.vst.128.ip   q1, \t, 16
    ee.vst.128.ip   q4, \t, 16
    ee.vst.128.ip   q0, \t, 16
    ee.vst.128.ip   q3, \t, 0
    /* the odd part: vectors 7, 1, 5, 3 */
    addi            \t, \ain, 112
    ee.vld.128.ip   q0, \t, 0       /* v4 */
    addi            \t, \ain, 16
    ee.vld.128.ip   q1, \t, 0       /* v5 */
    addi            \t, \ain, 80
    ee.vld.128.ip   q2, \t, 0       /* v6 */
    addi            \t, \ain, 48
    ee.vld.128.ip   q3, \t, 0       /* v7 */
    ee.vsubs.s16    q4, q1, q0      /* t10 = v5 - v4 */
    ee.vadds.s16    q5, q1, q0      /* t11 = v5 + v4 */
    ee.vsubs.s16    q6, q2, q3      /* t12 = v6 - v7 */
    ee.vadds.s16    q3, q3, q2      /* v7 += v6 */
    ee.vsubs.s16    q1, q5, q3      /* t11 - v7 */
    ee.vldbc.16     q7, \ak         /* M13 */
    ee.vmul.s16     q1, q1, q7      /* v5 = (t11 - v7) * M13 >> 12 */
    ee.vadds.s16    q3, q3, q5      /* v7 += t11 */
    ee.vadds.s16    q5, q4, q6      /* t10 + t12 */
    addi            \u, \ak, 6
    ee.vldbc.16     q7, \u          /* M5 */
    ee.vmul.s16     q5, q5, q7      /* t13 */
    addi            \u, \ak, 2
    ee.vldbc.16     q7, \u          /* M2 */
    ee.vmul.s16     q0, q4, q7      /* t10 * M2 >> 12 */
    ee.vsubs.s16    q0, q5, q0      /* v4 = t13 - that */
    addi            \u, \ak, 4
    ee.vldbc.16     q7, \u          /* M4 */
    ee.vmul.s16     q2, q6, q7      /* t12 * M4 >> 12 */
    ee.vsubs.s16    q2, q5, q2
    ee.vsubs.s16    q2, q2, q3      /* v6 = t13 - that - v7 */
    ee.vsubs.s16    q1, q1, q2      /* v5 -= v6 */
    ee.vsubs.s16    q0, q0, q1      /* v4 -= v5 */
.if \last
    /* the scale was 32 times a pixel: multiplied by 1 and shifted right by 5 */
    movi            \u, 5
    wsr.sar         \u
    addi            \u, \ak, 10
    ee.vldbc.16     q7, \u
.endif
    /* out[i] = even[i] + odd, out[7 - i] = even[i] - odd: v7, v6, v5, v4 */
    mov             \t, \ae
    DGX_JD_PIE_OUT  q3, 0, 7, \aout, \t, \u, \last
    DGX_JD_PIE_OUT  q2, 1, 6, \aout, \t, \u, \last
    DGX_JD_PIE_OUT  q1, 2, 5, \aout, \t, \u, \last
    DGX_JD_PIE_OUT  q0, 3, 4, \aout, \t, \u, \last
.endm

/* the even vector at \t, then \t moves on; its sum with \odd to vector \i, difference to \j */
.macro DGX_JD_PIE_OUT odd, i, j, aout, t, u, last
    ee.vld.128.ip   q4, \t, 16
    ee.vadds.s16    q5, q4, \odd
    ee.vsubs.s16    q4, q4, \odd
.if \last
    ee.vmul.s16     q5, q5, q7
    ee.vmul.s16     q4, q4, q7
.endif
    addi            \u, \aout, \i * 16
    ee.vst.128.ip   q5, \u, 0
    addi            \u, \aout, \j * 16
    ee.vst.128.ip   q4, \u, 0
.endm

dgx_jd_pie_idct:
    entry           a1, 368
    /* room on the stack on 16 bytes: the first pass 128 bytes, the even part 64, the transposed 128 */
    addi            a6, a1, 31
    movi            a7, -16
    and             a6, a6, a7      /* the first pass */
    addi            a8, a6, 128     /* the even part */
    addi            a9, a6, 192     /* the transposed */
    movi            a10, 12
    wsr.sar         a10
    DGX_JD_PIE_IDCT8 a2, a6, a8, a4, a11, a12, 0
    /* transposed: pairs of 16 bits, then of 32, then halves of 64 put in place */
    mov             a11, a6
    ee.vld.128.ip   q0, a11, 16
    ee.vld.128.ip   q1, a11, 16
    ee.vld.128.ip   q2, a11, 16
    ee.vld.128.ip   q3, a11, 16
    ee.vld.128.ip   q4, a11, 16
    ee.vld.128.ip   q5, a11, 16
    ee.vld.128.ip   q6, a11, 16
    ee.vld.128.ip   q7, a11, 0
    ee.vzip.16      q0, q1
    ee.vzip.16      q2, q3
    ee.vzip.16      q4, q5
    ee.vzip.16      q6, q7
    ee.vzip.32      q0, q2
    ee.vzip.32      q1, q3
    ee.vzip.32      q4, q6
    ee.vzip.32      q5, q7
    mov             a11, a9
    ee.vst.l.64.ip  q0, a11, 8      /* row 0: columns 0-3, then 4-7 */
    ee.vst.l.64.ip  q4, a11, 8
    ee.vst.h.64.ip  q0, a11, 8      /* row 1 */
    ee.vst.h.64.ip  q4, a11, 8
    ee.vst.l.64.ip  q2, a11, 8      /* row 2 */
    ee.vst.l.64.ip  q6, a11, 8
    ee.vst.h.64.ip  q2, a11, 8      /* row 3 */
    ee.vst.h.64.ip  q6, a11, 8
    ee.vst.l.64.ip  q1, a11, 8      /* row 4 */
    ee.vst.l.64.ip  q5, a11, 8
    ee.vst.h.64.ip  q1, a11, 8      /* row 5 */
    ee.vst.h.64.ip  q5, a11, 8
    ee.vst.l.64.ip  q3, a11, 8      /* row 6 */
    ee.vst.l.64.ip  q7, a11, 8
    ee.vst.h.64.ip  q3, a11, 8      /* row 7 */
    ee.vst.h.64.ip  q7, a11, 8
    DGX_JD_PIE_IDCT8 a9, a3, a8, a4, a11, a12, 1
    retw.n

    .size   dgx_jd_pie_idct, . - dgx_jd_pie_idct

/*
 * void dgx_jd_pie_chroma(const int16_t *cb, int16_t *add, unsigned rows, const int16_t *k)
 *
 * What the chroma gives red, takes from green and gives blue, as
 * dgx_jd_chroma() reckons it, to the bit: `rows` rows of 8 samples of Cb from
 * `cb`, of Cr 64 samples further; red into `add`, green 64 further, blue 128
 * further. With b = Cb - 128 and r = Cr - 128: 1435 r / 1024, (352 b + 731 r)
 * / 1024 and 1814 b / 1024, divided as C does, the fraction dropped towards
 * 0: the quotient of x when x is not below 0, minus that of -x when it is.
 * Green is summed before it is divided, in the accumulator of 40 bits. `k`
 * holds 128, 1435, 1814, 352, 731. `cb` and `add` lie on 16 bytes.
 */
    .align  4
    .global dgx_jd_pie_chroma
    .type   dgx_jd_pie_chroma, @function

/* \f the quotient of x, \g that of -x, both rounded down: \f becomes that of x with the fraction dropped; q7 is 0 */
.macro DGX_JD_PIE_TRUNC f, g, t
    ee.vcmp.lt.s16  \t, \f, q7      /* where x is below 0 */
    ee.vsubs.s16    \g, q7, \g      /* minus the quotient of -x */
    ee.xorq         \g, \f, \g
    ee.andq         \g, \g, \t
    ee.xorq         \f, \f, \g
.endm

dgx_jd_pie_chroma:
    entry           a1, 32
    beqz            a4, 2f
    movi            a6, 10
    wsr.sar         a6
    addi            a7, a5, 2       /* 1435 */
    addi            a8, a5, 4       /* 1814 */
    addi            a9, a5, 6       /* 352 */
    addi            a10, a5, 8      /* 731 */
1:
    mov             a11, a2
    ee.vld.128.ip   q0, a11, 0      /* Cb */
    addi            a11, a2, 128
    ee.vld.128.ip   q1, a11, 0      /* Cr */
    addi            a2, a2, 16
    ee.vldbc.16     q7, a5          /* 128 */
    ee.vsubs.s16    q0, q0, q7      /* b */
    ee.vsubs.s16    q1, q1, q7      /* r */
    ee.zero.q       q7
    ee.vsubs.s16    q2, q7, q0      /* -b */
    ee.vsubs.s16    q3, q7, q1      /* -r */
    /* red */
    ee.vldbc.16     q6, a7
    ee.vmul.s16     q4, q1, q6
    ee.vmul.s16     q5, q3, q6
    DGX_JD_PIE_TRUNC q4, q5, q6
    mov             a11, a3
    ee.vst.128.ip   q4, a11, 0
    /* blue */
    ee.vldbc.16     q6, a8
    ee.vmul.s16     q4, q0, q6
    ee.vmul.s16     q5, q2, q6
    DGX_JD_PIE_TRUNC q4, q5, q6
    addi            a11, a3, 256
    ee.vst.128.ip   q4, a11, 0
    /* green, of the sum */
    ee.zero.qacc
    ee.vldbc.16     q6, a9
    ee.vmulas.s16.qacc q0, q6
    ee.vldbc.16     q6, a10
    ee.vmulas.s16.qacc q1, q6
    ee.srcmb.s16.qacc q4, a6, 0
    ee.zero.qacc
    ee.vldbc.16     q6, a9
    ee.vmulas.s16.qacc q2, q6
    ee.vldbc.16     q6, a10
    ee.vmulas.s16.qacc q3, q6
    ee.srcmb.s16.qacc q5, a6, 0
    DGX_JD_PIE_TRUNC q4, q5, q6
    addi            a11, a3, 128
    ee.vst.128.ip   q4, a11, 0
    addi            a3, a3, 16
    addi            a4, a4, -1
    bnez            a4, 1b
2:
    retw.n

    .size   dgx_jd_pie_chroma, . - dgx_jd_pie_chroma

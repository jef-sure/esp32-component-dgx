#pragma once
/*
 * dgx_jpeg_priv.h
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  What the decoders of JPEG pictures put their pixels through, one file a
 *  decoder: jpeg_tjpgd.c, DGX's own, always; jpeg_new.c and jpeg_p4.c when
 *  the program has the decoder, DGX_JPEG_NEW, DGX_JPEG_P4.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dgx_jpeg.h"

/* what the header of a picture tells; width 0: not known, the picture is read */
typedef struct {
    int     width, height; /* not reduced */
    uint8_t components;    /* 1: gray, 3 */
    uint8_t mcu_w, mcu_h;  /* the blocks of the picture: 8 or 16 pixels */
    bool    baseline;      /* progressive and the like otherwise */
} dgx_jpeg_head_t;

/* what a pixel is as a decoder gives it, also its bytes */
enum { DGX_JPEG_GRAY = 1, DGX_JPEG_565 = 2 /* the high byte first */, DGX_JPEG_888 = 3 /* red, green, blue */ };

typedef struct {
    dgx_screen_t *dst;
    int           x, y, width, height; /* the place of the picture on the screen, and its size reduced */
    uint32_t      flags;
    int           scale, turn;
    bool          exact;  /* the colors of the JPEG to a rounding, whatever the time */
    bool          direct; /* a window and its pixels straight to the bus */
    int           vl, vt, vr, vb; /* the part of the picture that is seen, its sides included; vr < vl: none */
    dgx_screen_t *block;  /* the piece put last as a virtual screen of the depth of the destination */
} dgx_jpeg_sink_t;

/*
 * The size of the picture is known now: the part of it that is seen is
 * found, and whether it goes straight to the bus is chosen. `parts`: the
 * decoder puts only the part that is seen, otherwise the whole picture.
 */
void dgx_jpeg_sink_size(dgx_jpeg_sink_t *s, int width, int height, bool parts);

/*
 * A piece of the picture, rows one after another of `pitch` bytes. Straight
 * to the bus (s->direct, 16 bits, rows without gaps) it may still be on its
 * way when this returns, and is gone when the next piece is put: a decoder
 * fills two pieces in turn.
 */
esp_err_t dgx_jpeg_put(dgx_jpeg_sink_t *s, int left, int top, int w, int h, const uint8_t *pixels, size_t pitch, int kind);

/*
 * The memory of the screen, when the decoder may write the seen part of the
 * picture straight into it, as the screen keeps 16 bits: a virtual screen, or
 * the copy in memory a display keeps of its picture, the picture as it is,
 * no overlay layer over the part. *pitch is the bytes of a row. NULL when it
 * may not: the pieces go by dgx_jpeg_put() then. What is written there is
 * told to the screen by dgx_jpeg_memory_written().
 */
uint8_t *dgx_jpeg_memory(const dgx_jpeg_sink_t *s, size_t *pitch);
void     dgx_jpeg_memory_written(dgx_jpeg_sink_t *s);

/* memory for a piece: what the bus of the display sends from, when it goes straight there */
uint8_t *dgx_jpeg_piece(const dgx_jpeg_sink_t *s, size_t bytes);
void     dgx_jpeg_piece_free(uint8_t *piece);

/* each gives ESP_ERR_NOT_FOUND when the picture is none of its own, and nothing has been put then */
esp_err_t dgx_jpeg_by_tjpgd(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s);
#if DGX_JPEG_NEW
esp_err_t dgx_jpeg_by_new(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s);
#endif
#if DGX_JPEG_P4
esp_err_t dgx_jpeg_by_p4(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s);
#endif

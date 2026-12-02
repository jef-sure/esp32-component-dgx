/*
 * jpeg_tjpgd.c: pictures decoded by TJpgDec, DGX's own copy of it in tjpgd.c.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  The decoder puts only the part of the picture that is seen, block by
 *  block, in the pixels of the screen. Blocks next to each other are
 *  gathered into pieces of about 1 KB, as a short piece costs a display
 *  behind a bus as much to start as a long one, and SPI sends pieces under
 *  256 bytes with the processor waiting.
 */
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "tjpgd.h"

#include "../dgx_hot_priv.h"

#include "dgx_jpeg_priv.h"

static const char TAG[] = "DGX JPEG TJPGD";

/* the input buffer, the tables and the blocks of an MCU: 3468 bytes at most on 32 bits, four tables of quantizers and 4:2:0 */
#define DGX_TJPGD_WORK 3520u

#define DGX_TJPGD_PIECE 1024u

typedef struct {
    const dgx_jpeg_t *jpeg;
    size_t            at; /* of the data in memory */
    dgx_jpeg_sink_t  *s;
    uint8_t          *piece[2];
    int               which;
    int               kind;       /* of the pixels of a piece: 565, or 888 for a screen that is not of 16 bits */
    int               across;     /* blocks of a piece */
    int               block_w;    /* a block is so wide, reduced */
    int               left, w;    /* the piece being gathered; w 0: none */
    esp_err_t         rc;
} dgx_tjpgd_job_t;

static size_t dgx_tjpgd_in(dgx_jdec_t *d, uint8_t *to, size_t len)
{
    dgx_tjpgd_job_t  *j    = (dgx_tjpgd_job_t *)d->device;
    const dgx_jpeg_t *jpeg = j->jpeg;
    if (!jpeg->data) {
        /* a connection gives what it has: the decoder takes less for the end */
        size_t got = 0;
        while (got < len) {
            const size_t n = jpeg->read(jpeg->arg, to ? to + got : NULL, len - got);
            if (!n || n > len - got) break;
            got += n;
        }
        return got;
    }
    const size_t left = jpeg->size - j->at, n = len < left ? len : left;
    if (to) memcpy(to, (const uint8_t *)jpeg->data + j->at, n);
    j->at += n;
    return n;
}

/* where the decoder writes the pixels of a block: into the piece being gathered */
DGX_HOT static uint8_t *dgx_tjpgd_place(dgx_jdec_t *d, const dgx_jd_rect_t *r, size_t *pitch)
{
    dgx_tjpgd_job_t *j = (dgx_tjpgd_job_t *)d->device;
    if (!j->w) {
        /* a piece starts: so many blocks as it takes, the first one maybe cut by what is seen */
        const int end = r->left - r->left % j->block_w + j->across * j->block_w;
        j->left       = r->left;
        j->w          = (end <= j->s->vr ? end : j->s->vr + 1) - j->left;
    }
    *pitch = (size_t)j->w * (size_t)j->kind;
    return j->piece[j->which] + (size_t)(r->left - j->left) * (size_t)j->kind;
}

/* a block is there: a whole piece goes */
DGX_HOT static int dgx_tjpgd_done(dgx_jdec_t *d, const dgx_jd_rect_t *r)
{
    dgx_tjpgd_job_t *j = (dgx_tjpgd_job_t *)d->device;
    if (r->right + 1 < j->left + j->w) return 1;
    j->rc = dgx_jpeg_put(j->s, j->left, r->top, j->w, r->bottom - r->top + 1, j->piece[j->which], (size_t)j->w * (size_t)j->kind, j->kind);
    j->w  = 0;
    if (j->piece[1]) j->which ^= 1;
    return j->rc == ESP_OK;
}

esp_err_t dgx_jpeg_by_tjpgd(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s)
{
    (void)head;
    const int       reduce = jpeg->reduce ? jpeg->reduce : 1, shift = reduce == 8 ? 3 : reduce == 4 ? 2 : reduce == 2 ? 1 : 0;
    dgx_tjpgd_job_t j      = {.jpeg = jpeg, .s = s, .kind = s->dst->color_bits == 16 ? DGX_JPEG_565 : DGX_JPEG_888};
    dgx_jdec_t     *d      = (dgx_jdec_t *)malloc(sizeof(dgx_jdec_t));
    uint32_t       *work   = (uint32_t *)malloc(DGX_TJPGD_WORK);
    esp_err_t       rc     = ESP_ERR_NO_MEM;
    if (d && work) {
        dgx_jd_result_t r = dgx_jd_prepare(d, dgx_tjpgd_in, work, DGX_TJPGD_WORK, &j);
        if (r == DGX_JDR_OK) {
            dgx_jpeg_sink_size(s, d->width >> shift, d->height >> shift, true);
            /* blocks of 8 or 16 pixels a side, smaller by what is reduced */
            j.block_w            = (d->msx * 8) >> shift;
            const int    block_h = (d->msy * 8) >> shift;
            const size_t block   = (size_t)(j.block_w * block_h) * (size_t)j.kind;
            j.across             = block < DGX_TJPGD_PIECE ? (int)(DGX_TJPGD_PIECE / block) : 1;
            const size_t piece   = (size_t)j.across * block;
            rc                   = ESP_OK;
            if (s->vl <= s->vr && s->vt <= s->vb) {
                j.piece[0] = dgx_jpeg_piece(s, piece);
                /* a second piece is filled while the first is on its way; without memory for it every piece is waited for */
                if (j.piece[0] && s->direct) {
                    j.piece[1] = dgx_jpeg_piece(s, piece);
                    if (!j.piece[1]) s->direct = false;
                }
                rc = ESP_ERR_NO_MEM;
                if (j.piece[0]) {
                    d->format = j.kind == DGX_JPEG_565 ? DGX_JD_565 : DGX_JD_888;
                    d->want   = (dgx_jd_rect_t){(uint16_t)s->vl, (uint16_t)s->vr, (uint16_t)s->vt, (uint16_t)s->vb};
                    r         = dgx_jd_decomp(d, dgx_tjpgd_place, dgx_tjpgd_done, (uint8_t)shift);
                    rc        = r == DGX_JDR_OK ? ESP_OK : r == DGX_JDR_INTR ? j.rc : ESP_FAIL;
                }
            }
        } else {
            rc = r == DGX_JDR_FMT2 || r == DGX_JDR_FMT3 ? ESP_ERR_NOT_SUPPORTED : r == DGX_JDR_MEM1 || r == DGX_JDR_MEM2 ? ESP_ERR_NO_MEM : ESP_FAIL;
        }
        if (rc == ESP_ERR_NOT_SUPPORTED)
            ESP_LOGE(TAG, "a JPEG of a kind TJpgDec does not take: progressive and the like");
        else if (rc == ESP_FAIL)
            ESP_LOGE(TAG, "the JPEG is cut or spoiled: %d of TJpgDec", (int)r);
    }
    if (rc == ESP_ERR_NO_MEM) ESP_LOGE(TAG, "no memory to decode a JPEG: %u bytes and the pieces", (unsigned)(DGX_TJPGD_WORK + sizeof(dgx_jdec_t)));
    /* a piece on its way is out before its memory goes */
    if (s->direct) s->dst->wait(s->dst);
    dgx_jpeg_piece_free(j.piece[0]);
    dgx_jpeg_piece_free(j.piece[1]);
    free(work);
    free(d);
    return rc;
}

/*
 * jpeg_tjpgd.c: pictures decoded by TJpgDec, the decoder of esp_jpeg.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  esp_jpeg itself gives a picture only whole, into one buffer. The decoder
 *  under it gives blocks, so DGX calls that one: in the ROM of the chip with
 *  CONFIG_JD_USE_ROM, in the source of esp_jpeg without it. Blocks next to
 *  each other are gathered into pieces of about 1 KB, as a short piece costs
 *  a display behind a bus as much to start as a long one, and SPI sends
 *  pieces under 256 bytes with the processor waiting.
 */
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "sdkconfig.h"

#if CONFIG_JD_USE_ROM
#include "rom/tjpgd.h"
typedef UINT         dgx_tjpgd_in_t;
typedef unsigned int dgx_tjpgd_out_t;
#define DGX_TJPGD_FORMAT 0
#define DGX_TJPGD_ROM    1
/* what a picture of 4:2:0 takes, measured: 3096 bytes */
#define DGX_TJPGD_WORK 3100u
#else
#include "tjpgd.h"
typedef size_t dgx_tjpgd_in_t;
typedef int    dgx_tjpgd_out_t;
#define DGX_TJPGD_FORMAT JD_FORMAT
#define DGX_TJPGD_ROM    0
/* measured with 512 bytes of input: 3480; the tables of the fastest way come on top */
#define DGX_TJPGD_WORK (JD_FASTDECODE == 2 ? 65472u : 3500u + JD_SZBUF - 512u)
#endif

#include "dgx_jpeg_priv.h"

static const char TAG[] = "DGX JPEG TJPGD";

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

static dgx_tjpgd_in_t dgx_tjpgd_in(JDEC *d, uint8_t *to, dgx_tjpgd_in_t len)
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
        return (dgx_tjpgd_in_t)got;
    }
    const size_t left = jpeg->size - j->at, n = len < left ? len : left;
    if (to) memcpy(to, (const uint8_t *)jpeg->data + j->at, n);
    j->at += n;
    return (dgx_tjpgd_in_t)n;
}

/* n pixels of a row of a block into a row of a piece */
static void dgx_tjpgd_row(uint8_t *to, const uint8_t *from, int n, int kind)
{
#if DGX_TJPGD_FORMAT == 1
    /* a 16-bit number each */
    for (; n; --n, from += 2) {
        uint16_t c;
        memcpy(&c, from, 2);
        if (kind == DGX_JPEG_565) {
            to[0] = (uint8_t)(c >> 8), to[1] = (uint8_t)c, to += 2;
        } else {
            to[0] = (uint8_t)(c >> 8 & 0xF8) | c >> 13, to[1] = (uint8_t)(c >> 3 & 0xFC) | (c >> 9 & 3), to[2] = (uint8_t)(c << 3) | (c >> 2 & 7), to += 3;
        }
    }
#else
    if (kind != DGX_JPEG_565) {
        memcpy(to, from, (size_t)n * 3u);
        return;
    }
    /* two bytes at once, the high one first; a piece is aligned and its rows are of whole pixels */
    uint16_t *px = (uint16_t *)(void *)to;
    for (; n; --n, from += 3) *px++ = (uint16_t)((from[0] & 0xF8u) | from[1] >> 5 | (uint32_t)(from[1] & 0x1Cu) << 11 | (uint32_t)(from[2] & 0xF8u) << 5);
#endif
}

static dgx_tjpgd_out_t dgx_tjpgd_out(JDEC *d, void *bitmap, JRECT *r)
{
    dgx_tjpgd_job_t *j = (dgx_tjpgd_job_t *)d->device;
    const int        w = r->right - r->left + 1, h = r->bottom - r->top + 1, width = j->s->width;
    if (!j->w) {
        /* a piece starts: as many blocks as it takes, or to the end of the row */
        const int most = j->across * j->block_w;
        j->left        = r->left;
        j->w           = width - j->left < most ? width - j->left : most;
    }
    const size_t pitch = (size_t)j->w * (size_t)j->kind, from = (size_t)w * (DGX_TJPGD_FORMAT == 1 ? 2u : 3u);
    uint8_t     *to    = j->piece[j->which] + (size_t)(r->left - j->left) * (size_t)j->kind;
    for (int y = 0; y < h; ++y) dgx_tjpgd_row(to + (size_t)y * pitch, (const uint8_t *)bitmap + (size_t)y * from, w, j->kind);
    if (r->right + 1 < j->left + j->w) return 1;
    j->rc = dgx_jpeg_put(j->s, j->left, r->top, j->w, h, j->piece[j->which], pitch, j->kind);
    j->w  = 0;
    if (j->piece[1]) j->which ^= 1;
    return j->rc == ESP_OK;
}

esp_err_t dgx_jpeg_by_tjpgd(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s)
{
    const int reduce = jpeg->reduce ? jpeg->reduce : 1, shift = reduce == 8 ? 3 : reduce == 4 ? 2 : reduce == 2 ? 1 : 0;
    dgx_tjpgd_job_t j    = {.jpeg = jpeg, .s = s, .kind = s->dst->color_bits == 16 ? DGX_JPEG_565 : DGX_JPEG_888};
    JDEC           *d    = (JDEC *)malloc(sizeof(JDEC));
    uint32_t       *work = (uint32_t *)malloc(DGX_TJPGD_WORK);
    esp_err_t       rc   = ESP_ERR_NO_MEM;
    if (d && work) {
        JRESULT r = jd_prepare(d, dgx_tjpgd_in, work, DGX_TJPGD_WORK, &j);
        if (r == JDR_OK) {
            dgx_jpeg_sink_size(s, d->width >> shift, d->height >> shift);
            /* blocks of 8 or 16 pixels a side, smaller by what is reduced */
            j.block_w              = (d->msx * 8) >> shift;
            const int    block_h   = (d->msy * 8) >> shift;
            const size_t block     = (size_t)(j.block_w * block_h) * (size_t)j.kind;
            j.across               = block < DGX_TJPGD_PIECE ? (int)(DGX_TJPGD_PIECE / block) : 1;
            const size_t piece     = (size_t)j.across * block;
            j.piece[0]             = dgx_jpeg_piece(s, piece);
            /* a second piece is filled while the first is on its way; without memory for it every piece is waited for */
            if (j.piece[0] && s->direct) {
                j.piece[1] = dgx_jpeg_piece(s, piece);
                if (!j.piece[1]) s->direct = false;
            }
            if (j.piece[0]) {
                r  = s->width && s->height ? jd_decomp(d, dgx_tjpgd_out, (uint8_t)shift) : JDR_OK;
                rc = r == JDR_OK ? ESP_OK : r == JDR_INTR ? j.rc : r == JDR_PAR ? ESP_ERR_NOT_SUPPORTED : ESP_FAIL;
            }
        } else {
            rc = r == JDR_FMT2 || r == JDR_FMT3 ? ESP_ERR_NOT_SUPPORTED : r == JDR_MEM1 || r == JDR_MEM2 ? ESP_ERR_NO_MEM : ESP_FAIL;
        }
        if (rc == ESP_ERR_NOT_SUPPORTED && r == JDR_PAR)
            ESP_LOGE(TAG, "esp_jpeg is built without reducing: set CONFIG_JD_USE_SCALE");
        else if (rc == ESP_ERR_NOT_SUPPORTED && DGX_TJPGD_ROM && head->components == 1)
            ESP_LOGE(TAG, "the decoder in the ROM takes no grayscale JPEG: unset CONFIG_JD_USE_ROM of esp_jpeg");
        else if (rc == ESP_ERR_NOT_SUPPORTED)
            ESP_LOGE(TAG, "a JPEG of a kind TJpgDec does not take: progressive, or grayscale with the decoder in the ROM");
        else if (rc == ESP_FAIL)
            ESP_LOGE(TAG, "the JPEG is cut or spoiled: %d of TJpgDec", (int)r);
    }
    if (rc == ESP_ERR_NO_MEM) ESP_LOGE(TAG, "no memory to decode a JPEG: %u bytes and the pieces", (unsigned)(DGX_TJPGD_WORK + sizeof(JDEC)));
    /* a piece on its way is out before its memory goes */
    if (s->direct) s->dst->wait(s->dst);
    dgx_jpeg_piece_free(j.piece[0]);
    dgx_jpeg_piece_free(j.piece[1]);
    free(work);
    free(d);
    return rc;
}

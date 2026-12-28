/*
 * qr.c
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  QR codes, dgx_qr.h: the encoder of Project Nayuki, qrcodegen_priv.h, given
 *  buffers of the size the text needs, and the code drawn by the runs of its
 *  rows.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_draw.h"
#include "dgx_qr.h"
#include "dgx_qr_priv.h"
#include "esp_log.h"
#include "qrcodegen_priv.h"

static const char TAG[] = "DGX QR";

struct dgx_qr_
{
    uint8_t size;   /* modules along a side */
    uint8_t code[]; /* as the encoder keeps them */
};

/* the version of the smallest code that holds a text, 0 when none does */
static int qr_version(const char *text, enum qrcodegen_Ecc ecc)
{
    const size_t             length = strlen(text);
    struct qrcodegen_Segment seg    = {.mode = qrcodegen_isNumeric(text)      ? qrcodegen_Mode_NUMERIC
                                             : qrcodegen_isAlphanumeric(text) ? qrcodegen_Mode_ALPHANUMERIC
                                                                              : qrcodegen_Mode_BYTE};
    seg.bitLength                   = calcSegmentBitLength(seg.mode, length);
    if (seg.bitLength < 0) return 0;
    seg.numChars = (int)length;
    for (int version = qrcodegen_VERSION_MIN; version <= qrcodegen_VERSION_MAX; ++version) {
        const int bits = getTotalBits(&seg, 1, version);
        if (bits >= 0 && bits <= getNumDataCodewords(version, ecc) * 8) return version;
    }
    return 0;
}

esp_err_t dgx_qr_make(const char *text, dgx_qr_ecc_t ecc, dgx_qr_t **made)
{
    static const enum qrcodegen_Ecc levels[] = {[DGX_QR_ECC_LOW]      = qrcodegen_Ecc_LOW,
                                                [DGX_QR_ECC_MEDIUM]   = qrcodegen_Ecc_MEDIUM,
                                                [DGX_QR_ECC_QUARTILE] = qrcodegen_Ecc_QUARTILE,
                                                [DGX_QR_ECC_HIGH]     = qrcodegen_Ecc_HIGH};
    *made                                    = NULL;
    if (!text || (unsigned)ecc > DGX_QR_ECC_HIGH) {
        ESP_LOGE(TAG, "no text, or no such level of correction");
        return ESP_ERR_INVALID_ARG;
    }
    const int version = qr_version(text, levels[ecc]);
    if (!version) {
        ESP_LOGE(TAG, "a text of %u bytes is too long for a QR code", (unsigned)strlen(text));
        return ESP_ERR_INVALID_ARG;
    }
    const size_t length = qrcodegen_BUFFER_LEN_FOR_VERSION(version);
    dgx_qr_t    *qr     = malloc(sizeof *qr + length);
    uint8_t     *work   = qr ? malloc(length) : NULL;
    if (!work) {
        ESP_LOGE(TAG, "no memory for a QR code: two blocks of %u bytes", (unsigned)length);
        free(qr);
        return ESP_ERR_NO_MEM;
    }
    /* cannot fail: the text fits this version */
    qrcodegen_encodeText(text, work, qr->code, levels[ecc], version, version, qrcodegen_Mask_AUTO, true);
    free(work);
    qr->size = (uint8_t)qrcodegen_getSize(qr->code);
    *made    = qr;
    return ESP_OK;
}

size_t dgx_qr_bytes(const dgx_qr_t *qr)
{
    return sizeof *qr + qrcodegen_BUFFER_LEN_FOR_VERSION((qr->size - 17) / 4);
}

dgx_qr_t *dgx_qr_create(const char *text, dgx_qr_ecc_t ecc)
{
    dgx_qr_t *qr;
    dgx_qr_make(text, ecc, &qr);
    return qr;
}

void dgx_qr_destroy(dgx_qr_t **qr)
{
    if (!qr) return;
    free(*qr);
    *qr = NULL;
}

int dgx_qr_size(const dgx_qr_t *qr)
{
    return qr ? qr->size : 0;
}

bool dgx_qr_module(const dgx_qr_t *qr, int x, int y)
{
    return qr && qrcodegen_getModule(qr->code, x, y);
}

esp_err_t dgx_qr_draw(dgx_screen_t *scr, int x, int y, int w, int h, const dgx_qr_t *qr)
{
    if (!scr || !qr) return ESP_ERR_INVALID_ARG;
    const int all  = qr->size + 2 * DGX_QR_QUIET; /* modules with the margin */
    const int side = (w < h ? w : h) / all;       /* pixels of a module */
    if (side < 1) {
        ESP_LOGE(TAG, "a QR code of %dx%d modules with its margin does not fit in %dx%d pixels", all, all, w, h);
        return ESP_ERR_INVALID_SIZE;
    }
    const uint32_t light = dgx_screen_rgb(scr, 255, 255, 255), dark = dgx_screen_rgb(scr, 0, 0, 0);
    const int      margin = DGX_QR_QUIET * side, whole = all * side;
    x += (w - whole) / 2;
    y += (h - whole) / 2;
    dgx_screen_batch_begin(scr);
    dgx_fill_rectangle(scr, x, y, whole, margin, light);
    for (int row = 0; row < qr->size; ++row) {
        /* runs of one color; the margin at either side goes with the first and the last light one */
        bool color = false;
        int  from  = -DGX_QR_QUIET;
        for (int col = 0; col <= qr->size + DGX_QR_QUIET; ++col) {
            const bool end = col == qr->size + DGX_QR_QUIET;
            if (!end && dgx_qr_module(qr, col, row) == color) continue;
            dgx_fill_rectangle(scr, x + margin + from * side, y + margin + row * side, (col - from) * side, side, color ? dark : light);
            color = !color;
            from  = col;
        }
    }
    dgx_fill_rectangle(scr, x, y + whole - margin, whole, margin, light);
    dgx_screen_batch_end(scr);
    return ESP_OK;
}

esp_err_t dgx_qr_draw_text(dgx_screen_t *scr, int x, int y, int w, int h, const char *text)
{
    if (!scr) return ESP_ERR_INVALID_ARG;
    dgx_qr_t *qr;
    esp_err_t err = dgx_qr_make(text, DGX_QR_ECC_LOW, &qr);
    if (err != ESP_OK) return err;
    err = dgx_qr_draw(scr, x, y, w, h, qr);
    dgx_qr_destroy(&qr);
    return err;
}

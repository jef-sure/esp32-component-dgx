/*
 * jpeg_new.c: pictures decoded by esp_new_jpeg, fast on an ESP32-S3.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  By strips as high as the blocks of the picture where its sides are
 *  divisible by 8, as the decoder asks of that way; another picture, and one
 *  made smaller, is decoded whole into a buffer, where its sides allow it.
 */
#include <stdlib.h>

#include "esp_heap_caps.h"
#include "esp_jpeg_common.h"
#include "esp_jpeg_dec.h"
#include "esp_log.h"

#include "dgx_jpeg_priv.h"

static const char TAG[] = "DGX JPEG NEW";

static esp_err_t dgx_new_error(jpeg_error_t e)
{
    return e == JPEG_ERR_OK ? ESP_OK : e == JPEG_ERR_NO_MEM ? ESP_ERR_NO_MEM : e == JPEG_ERR_UNSUPPORT_FMT || e == JPEG_ERR_UNSUPPORT_STD ? ESP_ERR_NOT_SUPPORTED : ESP_FAIL;
}

esp_err_t dgx_jpeg_by_new(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s)
{
    const int  reduce = jpeg->reduce ? jpeg->reduce : 1, w = head->width / reduce, h = head->height / reduce;
    const bool strips = reduce == 1 && head->width % 8 == 0 && head->height % 8 == 0;
    /* made smaller, its sides are to be divisible by 8 */
    if (reduce != 1 && (w % 8 || h % 8 || w * reduce != head->width || h * reduce != head->height)) return ESP_ERR_NOT_FOUND;
    if (!w || !h) return ESP_OK;
    const int         kind   = s->dst->color_bits == 16 ? DGX_JPEG_565 : DGX_JPEG_888;
    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    config.output_type       = kind == DGX_JPEG_565 ? JPEG_PIXEL_FORMAT_RGB565_BE : JPEG_PIXEL_FORMAT_RGB888;
    config.block_enable      = strips;
    if (reduce != 1) config.scale.width = (uint16_t)w, config.scale.height = (uint16_t)h;
    jpeg_dec_handle_t      dec  = NULL;
    jpeg_dec_io_t          io   = {.inbuf = (uint8_t *)jpeg->data, .inbuf_len = (int)jpeg->size};
    jpeg_dec_header_info_t info = {0};
    int                    size = 0, count = 0;
    uint8_t               *piece[2] = {NULL, NULL};
    jpeg_error_t           e = jpeg_dec_open(&config, &dec);
    if (e == JPEG_ERR_OK) e = jpeg_dec_parse_header(dec, &io, &info);
    if (e == JPEG_ERR_OK) e = jpeg_dec_get_outbuf_len(dec, &size);
    if (e == JPEG_ERR_OK) e = jpeg_dec_get_process_count(dec, &count);
    esp_err_t rc = dgx_new_error(e);
    if (rc == ESP_OK) {
        dgx_jpeg_sink_size(s, w, h, false);
        if (strips) {
            piece[0] = dgx_jpeg_piece(s, (size_t)size);
            /* a second strip is decoded while the first is on its way, where there is memory for it */
            if (piece[0] && s->direct) {
                piece[1] = dgx_jpeg_piece(s, (size_t)size);
                if (!piece[1]) s->direct = false;
            }
        } else {
            s->direct = false;
            piece[0]  = (uint8_t *)heap_caps_aligned_alloc(16, ((size_t)size + 15u) & ~(size_t)15u, MALLOC_CAP_DEFAULT);
        }
        if (!piece[0]) rc = ESP_ERR_NO_MEM;
    }
    for (int k = 0, top = 0; rc == ESP_OK && k < count; ++k) {
        io.outbuf = piece[piece[1] ? k & 1 : 0];
        e         = jpeg_dec_process(dec, &io);
        rc        = dgx_new_error(e);
        if (rc != ESP_OK) break;
        const size_t pitch = (size_t)w * (size_t)kind;
        const int    rows  = strips ? (int)((size_t)io.out_size / pitch) : h, left = h - top;
        rc                 = dgx_jpeg_put(s, 0, top, w, rows < left ? rows : left, io.outbuf, pitch, kind);
        top += rows;
    }
    if (rc == ESP_ERR_NO_MEM) ESP_LOGE(TAG, "no memory to decode a JPEG of %dx%d: 10 KB and %d bytes for pixels", head->width, head->height, size);
    else if (rc == ESP_FAIL) ESP_LOGE(TAG, "the JPEG is cut or spoiled: %d of esp_new_jpeg", (int)e);
    if (s->direct) s->dst->wait(s->dst);
    if (dec) jpeg_dec_close(dec);
    heap_caps_free(piece[0]);
    heap_caps_free(piece[1]);
    /* one of a kind it does not take is for the next decoder, if nothing has been put */
    return rc == ESP_ERR_NOT_SUPPORTED ? ESP_ERR_NOT_FOUND : rc;
}

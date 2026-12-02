/*
 * jpeg_p4.c: pictures decoded by the JPEG decoder of an ESP32-P4.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  The decoder takes sides divisible by 8 and gives whole blocks of the
 *  picture, so a picture of 4:2:0 comes with both sides divisible by 16. Of
 *  its 16-bit pixels it can put the high byte first, as a virtual screen
 *  keeps them: a picture goes straight into one that has the rows for it.
 */
#include <stdlib.h>

#include "driver/jpeg_decode.h"
#include "esp_cache.h"
#include "esp_private/esp_cache_private.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_memory_utils.h"

#include "../dgx_clip_priv.h"
#include "../vscreen/dgx_overlay_priv.h"
#include "../vscreen/dgx_vscreen_priv.h"
#include "dgx_jpeg_priv.h"

static const char TAG[] = "DGX JPEG P4";

/* the memory of a virtual screen a picture of w by h may be decoded straight into; NULL when there is none */
static uint8_t *dgx_p4_straight(const dgx_jpeg_sink_t *s, int w, int h, size_t bytes)
{
    dgx_screen_t *dst = s->dst;
    size_t        line = 0;
    if (s->flags || dst->color_bits != 16 || dst->screen_subtype != DgxVirtualScreen || !dgx_vscreen_is_linear(dst) || s->x || dst->width != w) return NULL;
    if (s->y < dgx_clip_top(dst) || s->y + h > dgx_clip_bottom(dst) || dgx_clip_left(dst) || dgx_clip_right(dst) != w) return NULL;
    if (dgx_overlay_over(dst, 0, s->y, w - 1, s->y + h - 1)) return NULL;
    uint8_t *to = ((dgx_vscreen_t *)dst)->v_array + (size_t)s->y * (size_t)w * 2u;
    if (!esp_ptr_external_ram(to) || esp_cache_get_alignment(MALLOC_CAP_SPIRAM, &line) != ESP_OK || !line) return NULL;
    return ((uintptr_t)to | bytes) % line ? NULL : to;
}

esp_err_t dgx_jpeg_by_p4(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s)
{
    if ((jpeg->reduce && jpeg->reduce != 1) || head->width % 8 || head->height % 8) return ESP_ERR_NOT_FOUND;
    if (head->mcu_w > 16 || head->mcu_h > 16 || (head->mcu_w == 8 && head->mcu_h == 16)) return ESP_ERR_NOT_FOUND; /* 4:4:4, 4:2:2, 4:2:0 and gray */
    jpeg_decoder_handle_t          engine = NULL;
    /* a file that is cut leaves the decoder waiting for the rest: far longer than the picture takes, 12 ms for 1280x720 */
    const jpeg_decode_engine_cfg_t config = {.intr_priority = 0, .timeout_ms = 100 + head->width * head->height / 8192};
    /* none is free, or no memory for it: another decoder */
    if (jpeg_new_decoder_engine(&config, &engine) != ESP_OK) return ESP_ERR_NOT_FOUND;
    const int    w = head->width, h = head->height;
    const int    aw = (w + head->mcu_w - 1) / head->mcu_w * head->mcu_w, ah = (h + head->mcu_h - 1) / head->mcu_h * head->mcu_h;
    const int    kind  = head->components == 1 ? DGX_JPEG_GRAY : s->dst->color_bits == 16 ? DGX_JPEG_565 : DGX_JPEG_888;
    const size_t bytes = (size_t)aw * (size_t)ah * (size_t)kind;
    size_t       room  = bytes;
    dgx_jpeg_sink_size(s, w, h, false);
    s->direct = false; /* the picture is whole when it goes: by the halves of the bus */
    uint8_t *straight = kind == DGX_JPEG_565 && aw == w && ah == h ? dgx_p4_straight(s, w, h, bytes) : NULL, *own = NULL;
    if (!straight) {
        /* as jpeg_alloc_decoder_mem() does, but not cleared: the decoder writes all of it, and clearing 1.8 MB takes as long as decoding them */
        size_t line = 16;
        if (esp_cache_get_alignment(MALLOC_CAP_SPIRAM, &line) != ESP_OK || line < 16) line = 16;
        room = (bytes + line - 1) / line * line;
        own  = (uint8_t *)heap_caps_aligned_alloc(line, room, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    /* what the processor has written there, and the cache still keeps, does not come over the picture later */
    if (straight || own) esp_cache_msync(straight ? straight : own, straight ? bytes : room, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    esp_err_t rc = straight || own ? ESP_OK : ESP_ERR_NO_MEM;
    if (rc == ESP_OK) {
        const jpeg_decode_cfg_t how = {
            .output_format = kind == DGX_JPEG_565 ? JPEG_DECODE_OUT_FORMAT_RGB565 : kind == DGX_JPEG_888 ? JPEG_DECODE_OUT_FORMAT_RGB888 : JPEG_DECODE_OUT_FORMAT_GRAY,
            .rgb_order     = JPEG_DEC_RGB_ELEMENT_ORDER_RGB, /* 16 bits the high byte first; 24 bits red first */
            .conv_std      = JPEG_YUV_RGB_CONV_STD_BT601,    /* as JPEG files have it */
        };
        uint32_t out = 0;
        rc           = jpeg_decoder_process(engine, &how, (const uint8_t *)jpeg->data, (uint32_t)jpeg->size, straight ? straight : own, (uint32_t)room, &out);
        if (rc == ESP_ERR_NOT_SUPPORTED) rc = ESP_ERR_NOT_FOUND;
        else if (rc != ESP_OK) rc = ESP_FAIL;
    }
    if (rc == ESP_OK) {
        if (straight) dgx_screen_touch(s->dst, 0, w - 1, s->y, s->y + h - 1);
        else rc = dgx_jpeg_put(s, 0, 0, w, h, own, (size_t)aw * (size_t)kind, kind);
    } else if (rc == ESP_FAIL) {
        ESP_LOGE(TAG, "the JPEG is cut or spoiled");
    } else if (rc == ESP_ERR_NO_MEM) {
        ESP_LOGE(TAG, "no memory for a picture of %dx%d, %u bytes", aw, ah, (unsigned)bytes);
    }
    heap_caps_free(own);
    jpeg_del_decoder_engine(engine);
    return rc;
}

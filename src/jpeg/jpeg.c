/*
 * jpeg.c: a JPEG picture drawn on a screen, see dgx_jpeg.h.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  The header read, the decoder chosen, and the pieces it gives put on the
 *  screen. Nothing here depends on the platform.
 */
#include "dgx_jpeg.h"

#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "dgx_draw.h"
#include "esp_log.h"

#include "../dgx_clip_priv.h"
#include "../vscreen/dgx_halves_priv.h"
#include "../vscreen/dgx_overlay_priv.h"
#include "dgx_jpeg_priv.h"

static const char TAG[] = "DGX JPEG";

/* ---- the header ---- */

typedef struct {
    const dgx_jpeg_t *jpeg;
    size_t            at;
} dgx_jpeg_bytes_t;

static size_t dgx_jpeg_take(dgx_jpeg_bytes_t *b, void *to, size_t len)
{
    if (!b->jpeg->data) {
        size_t got = 0;
        while (got < len) {
            const size_t n = b->jpeg->read(b->jpeg->user_data, to ? (uint8_t *)to + got : NULL, len - got);
            if (!n || n > len - got) break;
            got += n;
        }
        return got;
    }
    const size_t left = b->jpeg->size - b->at, n = len < left ? len : left;
    if (to) memcpy(to, (const uint8_t *)b->jpeg->data + b->at, n);
    b->at += n;
    return n;
}

static esp_err_t dgx_jpeg_head(const dgx_jpeg_t *jpeg, dgx_jpeg_head_t *head)
{
    dgx_jpeg_bytes_t b = {.jpeg = jpeg};
    uint8_t          m[8];
    memset(head, 0, sizeof(*head));
    if (dgx_jpeg_take(&b, m, 2) != 2 || m[0] != 0xFF || m[1] != 0xD8) {
        ESP_LOGE(TAG, "not a JPEG");
        return ESP_ERR_INVALID_ARG;
    }
    for (;;) {
        if (dgx_jpeg_take(&b, m, 2) != 2 || m[0] != 0xFF) break;
        while (m[1] == 0xFF) /* a marker may be filled up before it */
            if (dgx_jpeg_take(&b, m + 1, 1) != 1) m[1] = 0;
        if (!m[1] || dgx_jpeg_take(&b, m + 2, 2) != 2) break;
        const uint32_t len = (uint32_t)m[2] << 8 | m[3];
        if (len < 2) break;
        if (m[1] >= 0xC0 && m[1] <= 0xCF && m[1] != 0xC4 && m[1] != 0xC8 && m[1] != 0xCC) {
            /* a frame: 8 bits a sample, the height and the width, the components with their sampling */
            uint8_t f[6], c[3];
            if (len < 8 || dgx_jpeg_take(&b, f, 6) != 6) break;
            head->height     = f[1] << 8 | f[2];
            head->width      = f[3] << 8 | f[4];
            head->components = f[5];
            head->baseline   = m[1] == 0xC0 && f[0] == 8 && (f[5] == 1 || f[5] == 3);
            head->mcu_w = head->mcu_h = 8;
            if (f[5] == 3) {
                if (dgx_jpeg_take(&b, c, 3) != 3) break;
                head->mcu_w = (uint8_t)((c[1] >> 4) * 8), head->mcu_h = (uint8_t)((c[1] & 15) * 8);
                if (!head->mcu_w || !head->mcu_h) break;
            }
            if (!head->width || !head->height) break;
            return ESP_OK;
        }
        if (m[1] == 0xDA || m[1] == 0xD9) break; /* pixels before a frame, or the end */
        if (dgx_jpeg_take(&b, NULL, len - 2) != len - 2) break;
    }
    ESP_LOGE(TAG, "the header of the JPEG is cut or spoiled");
    return ESP_ERR_INVALID_ARG;
}

static int dgx_jpeg_reduce(const dgx_jpeg_t *jpeg)
{
    return jpeg->reduce ? jpeg->reduce : 1;
}

static esp_err_t dgx_jpeg_check(const dgx_jpeg_t *jpeg)
{
    const int r = jpeg ? dgx_jpeg_reduce(jpeg) : 0;
    if ((r != 1 && r != 2 && r != 4 && r != 8) || (!jpeg->data && !jpeg->read)) {
        ESP_LOGE(TAG, "a picture is its data or a function that reads it, reduced 1, 2, 4 or 8 times");
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

esp_err_t dgx_jpeg_size(const dgx_jpeg_t *jpeg, int *width, int *height)
{
    esp_err_t       rc = dgx_jpeg_check(jpeg);
    dgx_jpeg_head_t head;
    if (rc == ESP_OK) rc = dgx_jpeg_head(jpeg, &head);
    if (rc != ESP_OK) return rc;
    if (width) *width = head.width / dgx_jpeg_reduce(jpeg);
    if (height) *height = head.height / dgx_jpeg_reduce(jpeg);
    return head.baseline ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
}

/* ---- the pieces ---- */

void dgx_jpeg_sink_size(dgx_jpeg_sink_t *s, int width, int height, bool parts)
{
    dgx_screen_t *dst = s->dst;
    s->width          = width;
    s->height         = height;
    /* the part of the screen the picture covers, made larger and turned, under the clip */
    const int n = s->scale, sw = (s->turn & 4 ? height : width) * n, sh = (s->turn & 4 ? width : height) * n;
    const int l = s->x > dgx_clip_left(dst) ? s->x : dgx_clip_left(dst), t = s->y > dgx_clip_top(dst) ? s->y : dgx_clip_top(dst);
    const int r = s->x + sw < dgx_clip_right(dst) ? s->x + sw : dgx_clip_right(dst), b = s->y + sh < dgx_clip_bottom(dst) ? s->y + sh : dgx_clip_bottom(dst);
    s->vl = s->vt = 0, s->vr = s->vb = -1;
    if (l < r && t < b) {
        /* its corners in the picture, as the pixels of the larger one are taken */
        int c0 = l - s->x, c1 = r - 1 - s->x, r0 = t - s->y, r1 = b - 1 - s->y;
        if (s->turn & 4) {
            int k = c0;
            c0 = r0, r0 = k, k = c1, c1 = r1, r1 = k;
        }
        if (s->turn & 1) c0 = width * n - 1 - c0, c1 = width * n - 1 - c1;
        if (s->turn & 2) r0 = height * n - 1 - r0, r1 = height * n - 1 - r1;
        s->vl = (c0 < c1 ? c0 : c1) / n, s->vr = (c0 < c1 ? c1 : c0) / n;
        s->vt = (r0 < r1 ? r0 : r1) / n, s->vb = (r0 < r1 ? r1 : r0) / n;
    }
    /* straight to the bus: the picture as it is, the part that is put inside the clip and under no overlay */
    const int pl = parts ? s->vl : 0, pt = parts ? s->vt : 0, pr = parts ? s->vr : width - 1, pb = parts ? s->vb : height - 1;
    s->direct = !s->flags && dst->color_bits == 16 && dgx_transfer_bus_takes(dst, 2) && dst->set_area && dst->write_area && dst->wait && pl <= pr &&
                pt <= pb && s->x + pl >= dgx_clip_left(dst) && s->y + pt >= dgx_clip_top(dst) && s->x + pr < dgx_clip_right(dst) &&
                s->y + pb < dgx_clip_bottom(dst) && !dgx_overlay_over(dst, s->x + pl, s->y + pt, s->x + pr, s->y + pb);
}

uint8_t *dgx_jpeg_memory(const dgx_jpeg_sink_t *s, size_t *pitch)
{
    dgx_screen_t *dst = s->dst;
    if (s->flags || dst->color_bits != 16 || !dgx_vscreen_is_linear(dst)) return NULL;
    if (dst->screen_subtype != DgxVirtualScreen && dst->screen_subtype != DgxVirtualBackScreen) return NULL;
    if (s->vl > s->vr || s->vt > s->vb || dgx_overlay_over(dst, s->x + s->vl, s->y + s->vt, s->x + s->vr, s->y + s->vb)) return NULL;
    *pitch = (size_t)dst->width * 2u;
    return ((dgx_vscreen_t *)dst)->v_array;
}

void dgx_jpeg_memory_written(dgx_jpeg_sink_t *s)
{
    dgx_screen_touch(s->dst, s->x + s->vl, s->x + s->vr, s->y + s->vt, s->y + s->vb);
}

uint8_t *dgx_jpeg_piece(const dgx_jpeg_sink_t *s, size_t bytes)
{
    /* 16: what the vector instructions of esp_new_jpeg ask of where they write */
    return (uint8_t *)heap_caps_aligned_alloc(16, (bytes + 15u) & ~(size_t)15u, MALLOC_CAP_INTERNAL | (s->direct ? MALLOC_CAP_DMA : MALLOC_CAP_8BIT));
}

void dgx_jpeg_piece_free(uint8_t *piece)
{
    heap_caps_free(piece);
}

/* a virtual screen of w by h pixels of the depth of the destination, kept from piece to piece while they are as large */
static dgx_screen_t *dgx_jpeg_block(dgx_jpeg_sink_t *s, int w, int h, uint8_t *pixels)
{
    if (s->block && pixels && dgx_vscreen_array_set(s->block, pixels, w, h) == ESP_OK) return s->block;
    if (s->block && !pixels && s->block->width == w && s->block->height == h) return s->block;
    dgx_screen_destroy(&s->block);
    s->block = pixels ? dgx_vscreen_from_array(pixels, w, h, s->dst->color_bits, s->dst->rgb_order) : dgx_vscreen_init(w, h, s->dst->color_bits, s->dst->rgb_order);
    return s->block;
}

static inline void dgx_jpeg_rgb(const uint8_t *p, int kind, uint8_t *r, uint8_t *g, uint8_t *b)
{
    /* 16 bits are asked of a decoder only for a screen of 16 bits, where they go as they are */
    if (kind == DGX_JPEG_GRAY) *r = *g = *b = p[0];
    else *r = p[0], *g = p[1], *b = p[2];
}

/* a piece that does not go straight to the bus: through a virtual screen of its depth */
static esp_err_t dgx_jpeg_put_screen(dgx_jpeg_sink_t *s, int left, int top, int w, int h, const uint8_t *pixels, size_t pitch, int kind)
{
    dgx_screen_t *dst = s->dst;
    /* the corner of the piece in the picture made larger and turned */
    const int  n = s->scale, wide = s->width * n, high = s->height * n;
    const int  cl = s->turn & 1 ? wide - (left + w) * n : left * n, rl = s->turn & 2 ? high - (top + h) * n : top * n;
    const int  px = s->x + (s->turn & 4 ? rl : cl), py = s->y + (s->turn & 4 ? cl : rl);
    /* 16 bits the high byte first, and 24 bits red first, are what a virtual screen of the depth keeps */
    const bool as_it_is = (kind == DGX_JPEG_565 && dst->color_bits == 16) || (kind == DGX_JPEG_888 && dst->color_bits == 24);
    if (as_it_is && pitch == (size_t)w * (size_t)kind) {
        dgx_screen_t *b = dgx_jpeg_block(s, w, h, (uint8_t *)pixels);
        return b ? dgx_vscreen_to_screen(dst, px, py, b, s->flags) : ESP_ERR_NO_MEM;
    }
    if (as_it_is) {
        /* a picture whose rows are longer than what is shown of them */
        dgx_screen_t *whole = dgx_vscreen_from_array((uint8_t *)pixels, (int)(pitch / (size_t)kind), h, dst->color_bits, dst->rgb_order);
        if (!whole) return ESP_ERR_NO_MEM;
        const esp_err_t rc = dgx_vscreen_region_to_screen(dst, px, py, whole, 0, 0, w, h, s->flags);
        dgx_screen_destroy(&whole);
        return rc;
    }
    /* into the depth of the destination, so many rows at a time as a piece may have */
    const int most = h < 16 ? h : 16;
    for (int at = 0; at < h; at += most) {
        const int     rows = h - at < most ? h - at : most;
        dgx_screen_t *b    = dgx_jpeg_block(s, w, rows, NULL);
        if (!b) return ESP_ERR_NO_MEM;
        for (int r = 0; r < rows; ++r) {
            const uint8_t *p = pixels + (size_t)(at + r) * pitch;
            for (int c = 0; c < w; ++c, p += kind) {
                uint8_t red, green, blue;
                dgx_jpeg_rgb(p, kind, &red, &green, &blue);
                dgx_set_pixel(b, c, r, dgx_screen_rgb(dst, red, green, blue));
            }
        }
        const int       t  = top + at, rl2 = s->turn & 2 ? high - (t + rows) * n : t * n;
        const esp_err_t rc = dgx_vscreen_to_screen(dst, s->x + (s->turn & 4 ? rl2 : cl), s->y + (s->turn & 4 ? cl : rl2), b, s->flags);
        if (rc != ESP_OK) return rc;
    }
    return ESP_OK;
}

/* a piece of the picture: straight to the bus where it can, through a virtual screen elsewhere */
esp_err_t dgx_jpeg_put(dgx_jpeg_sink_t *s, int left, int top, int w, int h, const uint8_t *pixels, size_t pitch, int kind)
{
    dgx_screen_t *dst = s->dst;
    if (w <= 0 || h <= 0) return ESP_OK;
    if (s->direct && kind == DGX_JPEG_565 && pitch == (size_t)w * 2u) {
        dst->wait(dst); /* the piece before is out, and the window is not told ahead of it */
        dst->set_area(dst, (uint16_t)(s->x + left), (uint16_t)(s->x + left + w - 1), (uint16_t)(s->y + top), (uint16_t)(s->y + top + h - 1));
        dst->write_area(dst, (uint8_t *)pixels, (uint32_t)(w * h) * 16u);
        /* drawn: the batch of the call ends with update_screen(), which lets go of the bus the window took */
        dgx_screen_touch(dst, s->x + left, s->x + left + w - 1, s->y + top, s->y + top + h - 1);
        return ESP_OK;
    }
    return dgx_jpeg_put_screen(s, left, top, w, h, pixels, pitch, kind);
}

/* ---- the call ---- */

/* the decoder of the chip, esp_new_jpeg where it is asked for, then TJpgDec of DGX; that one alone where its colors are asked for */
static esp_err_t dgx_jpeg_decode(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s)
{
    esp_err_t rc = ESP_ERR_NOT_FOUND;
    if (s->exact) return dgx_jpeg_by_tjpgd(jpeg, head, s);
#if DGX_JPEG_P4
    if (rc == ESP_ERR_NOT_FOUND && jpeg->data) rc = dgx_jpeg_by_p4(jpeg, head, s);
#endif
#if DGX_JPEG_NEW
    if (rc == ESP_ERR_NOT_FOUND && jpeg->data) rc = dgx_jpeg_by_new(jpeg, head, s);
#endif
    if (rc == ESP_ERR_NOT_FOUND) rc = dgx_jpeg_by_tjpgd(jpeg, head, s);
    return rc;
}

esp_err_t dgx_jpeg_draw(dgx_screen_t *scr, int x, int y, const dgx_jpeg_t *jpeg, uint32_t flags)
{
    esp_err_t rc = scr ? dgx_jpeg_check(jpeg) : ESP_ERR_INVALID_ARG;
    if (rc != ESP_OK) return rc;
    if (flags & (DGX_VSCREEN_TRANSPARENT | DGX_VSCREEN_SMOOTH)) {
        ESP_LOGE(TAG, "a JPEG is drawn neither smoothed nor transparent");
        return ESP_ERR_INVALID_ARG;
    }
    if (flags & DGX_VSCREEN_SCALE_PART_) {
        ESP_LOGE(TAG, "a JPEG is drawn by whole scales only");
        return ESP_ERR_INVALID_ARG;
    }
    dgx_jpeg_head_t head = {0};
    if (jpeg->data) rc = dgx_jpeg_head(jpeg, &head);
    if (rc == ESP_OK && jpeg->data && !head.baseline) {
        ESP_LOGE(TAG, "a progressive JPEG, or of more than 8 bits a sample, is decoded by none of the decoders");
        rc = ESP_ERR_NOT_SUPPORTED;
    }
    if (rc == ESP_OK) {
        dgx_jpeg_sink_t s = {.dst = scr, .x = x, .y = y, .flags = flags, .scale = (int)(flags >> 8 & 0xFFu), .turn = (int)(flags >> 16 & 7u)};
        if (!s.scale) s.scale = 1;
        s.exact = (flags & DGX_VSCREEN_EXACT) != 0;
        /* no flag left but one that changes nothing: the picture as it is */
        if (s.scale == 1 && !s.turn && !(flags & ~(0xFF00u | DGX_VSCREEN_EXACT))) s.flags = 0;
        dgx_screen_batch_begin(scr);
        rc = dgx_jpeg_decode(jpeg, &head, &s);
        dgx_screen_destroy(&s.block);
        dgx_screen_batch_end(scr);
    }
    return rc;
}

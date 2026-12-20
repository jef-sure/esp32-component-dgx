/*
 * dgxi_make.h
 *
 *  Small .dgxi files made in memory for the tests, laid out as tools/dgx_images.py writes them: the head, the table
 *  of pictures, the palette, the pixels and their planes of opacity, the delays of an animation, the text.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "dgx_image_file.h"

static void dgxi_put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static void dgxi_put32(uint8_t *p, uint32_t v) { dgxi_put16(p, v), dgxi_put16(p + 2, v >> 16); }
static uint32_t dgxi_up4(uint32_t n) { return (n + 3u) & ~3u; }

typedef struct {
    uint8_t     bits, kind;
    int         count;
    int         w[3], h[3];
    int         colors;
    bool        plane;
    const char *about;
    int         delays[3]; /* an animation: the delay of every picture, or 0 */
    int         loops;
} dgxi_spec_t;

static uint32_t dgxi_bytes_of(const dgxi_spec_t *s, int w, int h)
{
    if (s->kind != DGX_IMAGE_FILE_PIXELS) return (uint32_t)((w * s->bits + 7) / 8 * h);
    return (uint32_t)(((uint64_t)w * h * (s->bits == 18 ? 24 : s->bits) + 7) / 8);
}

/* a file as tools/dgx_images.py writes one: the head, the table, the palette, the pixels and planes, the text */
static uint32_t dgxi_make(const dgxi_spec_t *s, uint8_t *out)
{
    memset(out, 0, 4096);
    uint32_t at = dgxi_up4(64 + 16 * s->count), palette = 0;
    if (s->kind != DGX_IMAGE_FILE_PIXELS) palette = at, at = dgxi_up4(at + 4 * s->colors);
    for (int i = 0; i < s->colors; ++i) out[palette + 4 * i] = (uint8_t)(10 * i), out[palette + 4 * i + 3] = 255;
    for (int k = 0; k < s->count; ++k) {
        uint8_t *e = out + 64 + 16 * k;
        dgxi_put16(e, s->w[k]), dgxi_put16(e + 2, s->h[k]), dgxi_put16(e + 4, (uint32_t)-k), dgxi_put16(e + 6, k);
        const uint32_t n = dgxi_bytes_of(s, s->w[k], s->h[k]);
        dgxi_put32(e + 8, at);
        for (uint32_t i = 0; i < n; ++i) out[at + i] = (uint8_t)(i * 7 + k);
        if (s->kind == DGX_IMAGE_FILE_INDEXED && s->bits == 4)
            for (uint32_t i = 0; i < n; ++i) out[at + i] &= 0x11; /* values 0 and 1: an entry for each */
        at = dgxi_up4(at + n);
        if (s->plane) {
            dgxi_put32(e + 12, at);
            for (int i = 0; i < s->w[k] * s->h[k]; ++i) out[at + i] = (uint8_t)(i * 13);
            at = dgxi_up4(at + (uint32_t)(s->w[k] * s->h[k]));
        }
    }
    if (s->delays[0]) {
        dgxi_put32(out + 32, at), dgxi_put16(out + 36, (uint32_t)s->loops);
        for (int k = 0; k < s->count; ++k) dgxi_put16(out + at + 2 * k, (uint32_t)s->delays[k]);
        at = dgxi_up4(at + 2 * (uint32_t)s->count);
    }
    const uint32_t about = s->about ? at : 0, about_length = s->about ? (uint32_t)strlen(s->about) : 0;
    if (s->about) memcpy(out + at, s->about, about_length), at += about_length;
    memcpy(out, "DGXI", 4);
    dgxi_put16(out + 4, s->kind == DGX_IMAGE_FILE_MASK ? 2 : 1);
    out[6] = s->bits, out[7] = s->kind;
    dgxi_put16(out + 8, s->count), dgxi_put16(out + 10, s->colors);
    dgxi_put32(out + 12, at), dgxi_put32(out + 16, 64), dgxi_put32(out + 20, palette), dgxi_put32(out + 24, about), dgxi_put32(out + 28, about_length);
    return at;
}

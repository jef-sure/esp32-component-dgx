/*
 * vector_priv.h
 *
 *  What vector.c, vector_for.c and the executor share.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#pragma once

#include "../dgx_tcl_priv.h"
#include "dgx_bits.h"
#include "dgx_tcl_vector.h"

static inline bool dgxt_vector_color(uint32_t kind)
{
    return kind >= DGX_TCL_VECTOR_RGB565;
}

/* whether several elements share a byte */
static inline bool dgxt_vector_small(uint32_t kind)
{
    return kind - DGX_TCL_VECTOR_UINT1 <= DGX_TCL_VECTOR_UINT4 - DGX_TCL_VECTOR_UINT1;
}

/* how many of these there are in a byte, as a power of two */
static inline uint32_t dgxt_vector_small_shift(uint32_t kind)
{
    return kind == DGX_TCL_VECTOR_UINT1 ? 3 : 1;
}

/* element i of such a vector, by its place from data on without those before the first one */
static inline int32_t dgxt_vector_small_at(const dgx_tcl_vector_t *v, size_t i)
{
    const uint8_t *data = v->data;
    i += v->first;
    return v->kind == DGX_TCL_VECTOR_UINT1 ? data[i / 8] >> (7 - i % 8) & 1 : data[i / 2] >> (i % 2 ? 0 : 4) & 15;
}

static inline void dgxt_vector_small_put(const dgx_tcl_vector_t *v, size_t i, uint32_t n)
{
    i += v->first;
    const uint32_t one = v->kind == DGX_TCL_VECTOR_UINT1, mask = one ? 1 : 15, shift = one ? 7 - i % 8 : i % 2 ? 0 : 4;
    uint8_t *const d = (uint8_t *)v->data + (one ? i / 8 : i / 2);
    *d               = (uint8_t)((*d & ~(mask << shift)) | (n & mask) << shift);
}

/* n elements of such a vector from the place at on, to d, added to it when add is set */
void dgxt_vector_small_load(int32_t *d, const dgx_tcl_vector_t *v, size_t at, int n, bool add);
/* the low bits of n numbers to such elements from the place at on; those beside them in their bytes stay */
void dgxt_vector_small_store(const int32_t *s, const dgx_tcl_vector_t *v, size_t at, int n);

/* whether the elements lie one after another, with no gaps between rows */
static inline bool dgxt_vector_together(const dgx_tcl_vector_t *v)
{
    return v->stride == v->width;
}

/* where element i, counted row by row, lies from data on, in elements */
static inline size_t dgxt_vector_place(const dgx_tcl_vector_t *v, size_t i)
{
    return dgxt_vector_together(v) ? i : i / v->width * v->stride + i % v->width;
}

/* the bytes from the first element to the end of the last one, with those that UINT1 and UINT4 share at the ends */
static inline size_t dgxt_vector_span(const dgx_tcl_vector_t *v)
{
    return dgx_tcl_vector_bytes((dgx_tcl_vector_kind_t)v->kind, dgxt_vector_place(v, v->count - 1) + 1 + v->first);
}

/* an element of any type as a number, a float by its bits; i is its place, dgxt_vector_place() */
int32_t dgxt_vector_int_at(const dgx_tcl_vector_t *v, size_t i);

/* 0xRRGGBB of RGB565, the high bits of a channel repeated below, as dgx pixel get gives one */
static inline uint32_t dgxt_vector_rgb16(uint16_t color)
{
    const uint32_t r = color >> 11, g = (color >> 5) & 0x3fu, b = color & 0x1fu;
    return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

static inline uint32_t dgxt_vector_rgb24(const uint8_t *c)
{
    return (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
}

/* false with the error set when the vector is constant */
bool dgxt_vector_writable(dgx_tcl_call_t *call, const dgx_tcl_vector_t *v);

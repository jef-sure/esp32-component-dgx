/*
 * vector_pie.c
 *
 *  The steps of src/tcl/vector/vector_pie.S in C, for the tests of a computer: they do what the instructions do, also
 *  where that is not what C does. A sum stops at the ends of its type, a product that does not fit after its shift is
 *  spoiled, as is a negative number shifted left, and numbers are taken by 16 bytes, those past the last lane as well;
 *  a step between registers takes two vectors a turn.
 *  So a step that is taken where its numbers do not fit gives a wrong value here.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "vector/vector_steps.h"

typedef int16_t l16;
typedef int32_t l32;

static int64_t stop(int64_t v, int bits)
{
    const int64_t most = ((int64_t)1 << (bits - 1)) - 1;
    return v > most ? most : v < -most - 1 ? -most - 1 : v;
}

static void aligned(const void *d, const void *a, int n)
{
    if (((uintptr_t)d | (uintptr_t)a) & 15 || n < 1) abort();
}

#define F(name) void name(void *d, const void *a, const void *b, int n, uintptr_t more)

#define EVEN(n) (((n) + 1) / 2 * 2)

#define TWO(name, w, value)                           \
    F(name)                                           \
    {                                                 \
        l##w       *o = d;                            \
        const l##w *p = a, *q = b;                    \
        (void)more;                                   \
        aligned(d, a, n), aligned(d, b, n);           \
        for (int i = 0; i < EVEN(n) * 128 / w; i++) { \
            const int64_t x = p[i], y = q[i];         \
            o[i] = (l##w)(value);                     \
        }                                             \
    }
#define NUMBER(name, w, value)                        \
    F(name)                                           \
    {                                                 \
        l##w       *o = d;                            \
        const l##w *p = a;                            \
        l##w        y;                                \
        (void)more;                                   \
        memcpy(&y, b, sizeof y);                      \
        aligned(d, a, n);                             \
        for (int i = 0; i < EVEN(n) * 128 / w; i++) { \
            const int64_t x = p[i];                   \
            o[i]            = (l##w)(value);          \
        }                                             \
    }
#define ONE(name, w, value)                           \
    F(name)                                           \
    {                                                 \
        l##w       *o = d;                            \
        const l##w *p = a;                            \
        (void)more, (void)b;                          \
        aligned(d, a, n);                             \
        for (int i = 0; i < EVEN(n) * 128 / w; i++) { \
            const int64_t x = p[i];                   \
            o[i]            = (l##w)(value);          \
        }                                             \
    }

TWO(dgxt_v_and, 32, x &y)
TWO(dgxt_v_or, 32, x | y)
TWO(dgxt_v_xor, 32, x ^ y)
ONE(dgxt_v_not, 32, ~x)

#define WIDTH(w)                                                                 \
    TWO(dgxt_v_add##w, w, stop(x + y, w))                                        \
    TWO(dgxt_v_sub##w, w, stop(x - y, w))                                        \
    TWO(dgxt_v_min##w, w, x < y ? x : y)                                         \
    TWO(dgxt_v_max##w, w, x > y ? x : y)                                         \
    TWO(dgxt_v_lt##w, w, x < y)                                                  \
    TWO(dgxt_v_le##w, w, x <= y)                                                 \
    TWO(dgxt_v_eq##w, w, x == y)                                                 \
    TWO(dgxt_v_ne##w, w, x != y)                                                 \
    NUMBER(dgxt_v_add##w##_k, w, stop(x + y, w))                                 \
    NUMBER(dgxt_v_min##w##_k, w, x < y ? x : y)                                  \
    NUMBER(dgxt_v_max##w##_k, w, x > y ? x : y)                                  \
    NUMBER(dgxt_v_and##w##_k, w, x &y)                                           \
    NUMBER(dgxt_v_or##w##_k, w, x | y)                                           \
    ONE(dgxt_v_neg##w, w, stop(-x, w))                                           \
    ONE(dgxt_v_abs##w, w, x < 0 ? stop(-x, w) : x)                               \
    ONE(dgxt_v_truth##w, w, x != 0)                                              \
    ONE(dgxt_v_false##w, w, x == 0)                                              \
    F(dgxt_v_splat##w)                                                           \
    {                                                                            \
        l##w y;                                                                  \
        (void)a, (void)more;                                                     \
        memcpy(&y, b, sizeof y);                                                 \
        aligned(d, d, n);                                                        \
        for (int i = 0; i < n * 128 / w; i++)                                    \
            ((l##w *)d)[i] = y;                                                  \
    }                                                                            \
    F(dgxt_v_select##w)                                                          \
    {                                                                            \
        const l##w *m = (const l##w *)more;                                      \
        aligned(d, a, n), aligned(b, m, n);                                      \
        for (int i = 0; i < EVEN(n) * 128 / w; i++)                              \
            ((l##w *)d)[i] = m[i] ? ((const l##w *)a)[i] : ((const l##w *)b)[i]; \
    }
WIDTH(16)
WIDTH(32)

/* what a product that does not fit leaves differs from chip to chip */
static l16 shifted(int64_t x, uintptr_t by)
{
    const int64_t v = x >> by;
    return (l16)(v == (l16)v ? v : 0x5A5A);
}

TWO(dgxt_v_mul16, 16, shifted(x *y, more))
NUMBER(dgxt_v_mul16_k, 16, shifted(x *y, more))
TWO(mul32, 32, (l16)x *(l16)y)
NUMBER(mul32_k, 32, (l16)x *(l16)y)
F(dgxt_v_mul32)
{
    mul32(d, a, b, n, more);
}
F(dgxt_v_mul32_k)
{
    mul32_k(d, a, b, n, more);
}
ONE(dgxt_v_shr32_k, 32, x >> more)
ONE(dgxt_v_shl32_k, 32, x < 0 ? 0x5A5A5A5A : stop(x << more, 32))

#define LOAD(name, from, to, sum)                                            \
    F(name)                                                                  \
    {                                                                        \
        (void)b, (void)more;                                                 \
        aligned(d, d, n);                                                    \
        for (int i = 0; i < n * 16 / (int)sizeof(from); i++) {               \
            from x;                                                          \
            to  *o = (to *)d + i;                                            \
            memcpy(&x, (const char *)a + (size_t)i * sizeof x, sizeof x);    \
            *o = (to)(sum ? stop((int64_t)*o + x, 8 * (int)sizeof(to)) : x); \
        }                                                                    \
    }
LOAD(dgxt_v_load16_u8, uint8_t, l16, 0)
LOAD(dgxt_v_load16_s8, int8_t, l16, 0)
LOAD(dgxt_v_load32_u8, uint8_t, l32, 0)
LOAD(dgxt_v_load32_s8, int8_t, l32, 0)
LOAD(dgxt_v_load32_s16, l16, l32, 0)
LOAD(dgxt_v_copy, l16, l16, 0)
LOAD(dgxt_v_add_load16_u8, uint8_t, l16, 1)
LOAD(dgxt_v_add_load16_s8, int8_t, l16, 1)
LOAD(dgxt_v_add_load32_u8, uint8_t, l32, 1)
LOAD(dgxt_v_add_load32_s8, int8_t, l32, 1)
LOAD(dgxt_v_add_load32_s16, l16, l32, 1)

#define STORE(name, from, to)                              \
    F(name)                                                \
    {                                                      \
        (void)b, (void)more;                               \
        aligned(d, a, n);                                  \
        for (int i = 0; i < n * 16 / (int)sizeof(to); i++) \
            ((to *)d)[i] = (to)((const from *)a)[i];       \
    }
STORE(dgxt_v_store16_8, l16, uint8_t)
STORE(dgxt_v_store32_16, l32, uint16_t)
STORE(dgxt_v_store32_8, l32, uint8_t)

F(dgxt_v_dot16)
{
    int64_t sum = 0;
    (void)more;
    aligned(a, b, n);
    for (int i = 0; i < n * 8; i++)
        sum += (int64_t)((const l16 *)a)[i] * ((const l16 *)b)[i];
    *(l32 *)d = (l32)(uint32_t)(uint64_t)sum;
}
F(dgxt_v_sum16)
{
    int64_t sum = 0;
    l16     k;
    (void)more;
    memcpy(&k, b, sizeof k);
    aligned(a, a, n);
    for (int i = 0; i < n * 8; i++)
        sum += (int64_t)((const l16 *)a)[i] * k;
    *(l32 *)d = (l32)(uint32_t)(uint64_t)sum;
}

#define EDGE(name, op)                         \
    F(name)                                    \
    {                                          \
        const l16 *x = a;                      \
        l16       *o = d;                      \
        (void)b, (void)more;                   \
        aligned(d, a, n);                      \
        for (int i = 0; i < 8; i++) {          \
            l16 e = x[i];                      \
            for (int j = i; j < n * 8; j += 8) \
                if (x[j] op e) e = x[j];       \
            o[i] = e;                          \
        }                                      \
    }
EDGE(dgxt_v_least16, <)
EDGE(dgxt_v_greatest16, >)

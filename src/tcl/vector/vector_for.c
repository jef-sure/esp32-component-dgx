/*
 * vector_for.c
 *
 *  vector for: an expression of every element of a vector. The compiler of Tcl makes it into a code of a stack
 *  (DGXT_FOR_CODE of code.h); here that becomes a list of steps on registers of 64 elements, each step a short loop over
 *  numbers of one type, and the list runs once for each 64 elements of a row. So the choice of what to do is made once
 *  for 64 elements, and an element costs little more than its arithmetic.
 *
 *  vector reduce: the same with an accumulator, which each element takes from the one before it. Where the expression
 *  only adds something to it, multiplies it or the like, the steps work out that something for 64 elements, and one more
 *  loop puts them into the accumulator (fold_t). In any other expression the steps that have nothing of the accumulator
 *  are done for 64 elements first, and the rest for each element alone (part_steps()).
 *
 *  On a chip with vector instructions vector_simd.c chooses those for the steps that have them, where it pays.
 *  vector_kept.c keeps the steps from call to call.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_vector_tcl.h"
#include "vector_priv.h"
#include "vector_steps.h"

#define NOINLINE __attribute__((noinline))

/* a chip that calls a function for each operation on floats: there a loop of four elements a turn gains nothing */
#if defined(__XTENSA_SOFT_FLOAT__) || (defined(__riscv) && !defined(__riscv_flen))
#define SOFT_FLOAT 1
#else
#define SOFT_FLOAT 0
#endif

/* ---- Running ------------------------------------------------------------ */

/* the loops of what is read, written and added up; the most common ones take four elements a turn */
#define EACH      for (int i = 0; i < n; i++)
#define EACH_FOUR _Pragma("GCC unroll 4") for (int i = 0; i < n; i++)
/* the loop of a step, whose lanes begin at from */
#define EACH_LANE for (int i = from; i < n; i++)

/* as expr divides: rounded down, the remainder with the sign of the divisor; by the rules of C for what does not fit */
static inline int32_t div_down(int32_t a, int32_t b)
{
    if (b == -1) return (int32_t)(0u - (uint32_t)a);
    const int32_t q = a / b, r = a % b;
    return q - (r && (r ^ b) < 0);
}

static inline int32_t mod_down(int32_t a, int32_t b)
{
    if (b == -1) return 0;
    const int32_t r = a % b;
    return r && (r ^ b) < 0 ? r + b : r;
}

static int32_t power(int32_t a, int32_t b)
{
    uint32_t r = 1, base = (uint32_t)a;
    if (b < 0) return a == 1 ? 1 : a == -1 ? (b & 1 ? -1 : 1) : 0;
    for (; b; b >>= 1, base *= base)
        if (b & 1) r *= base;
    return (int32_t)r;
}

/* a float as the nearest whole number of 32 bits below it in size; NaN gives 0 */
static inline int32_t whole(float f)
{
    if (f > -2147483648.0f && f < 2147483648.0f) return (int32_t)f;
    return f != f ? 0 : f < 0 ? INT32_MIN : INT32_MAX;
}

/* do_ for the elements of a kind: S their type, V the number of element E */
#define KINDS(kind, do_)                           \
    switch (kind) {                                \
    case DGX_TCL_VECTOR_INT8:                      \
        do_(int8_t, 1, *s);                        \
        break;                                     \
    case DGX_TCL_VECTOR_UINT8:                     \
        do_(uint8_t, 1, *s);                       \
        break;                                     \
    case DGX_TCL_VECTOR_INT16:                     \
        do_(int16_t, 1, *s);                       \
        break;                                     \
    case DGX_TCL_VECTOR_UINT16:                    \
        do_(uint16_t, 1, *s);                      \
        break;                                     \
    case DGX_TCL_VECTOR_RGB565:                    \
        do_(uint16_t, 1, dgxt_vector_rgb16(*s));   \
        break;                                     \
    case DGX_TCL_VECTOR_RGB888:                    \
        do_(uint8_t, 3, dgxt_vector_rgb24(s));     \
        break;                                     \
    default: /* the bits of a float as they are */ \
        do_(int32_t, 1, *s);                       \
    }

/* n elements from data on, in elements, to d, added to it when add is set */
static NOINLINE void load_run(int32_t *d, const void *data, uint32_t kind, int n, bool add)
{
#define LOAD(type, step, value)                                                             \
    do {                                                                                    \
        const type *s = data;                                                               \
        if (add) EACH_FOUR d[i] = (int32_t)((uint32_t)d[i] + (uint32_t)(value)), s += step; \
        else EACH_FOUR d[i] = (int32_t)(value), s += step;                                  \
    } while (0)
    KINDS(kind, LOAD)
#undef LOAD
}

/* S_LOAD and S_ADD_LOAD */
static void load(const step_t *s, const at_t *at, int32_t *d, const int32_t *past)
{
    const bool   add = s->op == S_ADD_LOAD;
    int          from, to;
    const size_t place = dgxt_load_from(s, at, &from, &to);
    if (from == to) {
    } else if (dgxt_vector_small(s->kind)) dgxt_vector_small_load(d + from, s->v, place, to - from, add);
    else load_run(d + from, (const uint8_t *)s->v->data + place * dgxt_element_size(s->kind), s->kind, to - from, add);
    if (add || (!from && to == at->n)) return;
    if (from == to) from = 0, to = 0;
    for (int i = 0; i < at->n; i++) {
        if (i == from && to > from) i = to;
        if (i < at->n) d[i] = past ? past[i] : s->past;
    }
}

bool dgxt_same_at(const step_t *s, int32_t y, int32_t *k)
{
    const dgx_tcl_vector_t *v = s->v;
    const uint32_t          a = (uint32_t)(s->x_by_y ? y : 0) + (uint32_t)s->dx, b = (uint32_t)(s->by_y ? y : 0) + (uint32_t)s->dy;
    const bool              rows = s->m != NONE;
    if (rows ? a >= v->width || b >= v->height : a >= v->count) return false;
    *k = dgxt_vector_int_at(v, rows ? (size_t)b * v->stride + a : dgxt_vector_place(v, a));
    return true;
}

#define INLINE static inline __attribute__((always_inline))

/* S_SAME */
static NOINLINE void same(const step_t *s, int32_t y, int32_t *d, const int32_t *past, int n)
{
    int32_t k = s->past;
    if (!dgxt_same_at(s, y, &k) && past) memcpy(d, past, (size_t)n * sizeof *d);
    else EACH_FOUR d[i] = k;
}

/* S_PLACE */
INLINE void places(const step_t *s, int32_t *d, const int32_t *a, const int32_t *b, int n)
{
    const dgx_tcl_vector_t *v = s->v;
    if (b) {
        const uint32_t width = v->width, height = v->height, stride = v->stride;
        EACH           d[i] = (uint32_t)a[i] < width && (uint32_t)b[i] < height ? (int32_t)((uint32_t)b[i] * stride + (uint32_t)a[i]) : -1;
    } else {
        const uint32_t count = v->count;
        if (dgxt_vector_together(v)) EACH d[i] = (uint32_t)a[i] < count ? a[i] : -1;
        else
            for (int i = 0; i < n; i++)
                d[i] = (uint32_t)a[i] < count ? (int32_t)dgxt_vector_place(v, (uint32_t)a[i]) : -1;
    }
}

/* the same of UINT1 and UINT4 */
static NOINLINE void gather_small(const step_t *g, int32_t *d, const int32_t *past, int n)
{
    EACH d[i] = d[i] >= 0 ? dgxt_vector_small_at(g->v, (size_t)d[i]) : past ? past[i] : g->past;
}

/* S_GATHER */
INLINE void gather(const step_t *g, int32_t *d, const int32_t *past, int n)
{
    if (dgxt_vector_small(g->kind)) {
        gather_small(g, d, past, n);
        return;
    }
    const void   *data = g->v->data;
    const int32_t k    = g->past;
#define GATHER(type, step, value)                                             \
    do {                                                                      \
        const type *all = data;                                               \
        EACH                                                                  \
        {                                                                     \
            const int32_t p = d[i];                                           \
            const type   *s = all + (p < 0 ? 0 : (size_t)p * step);           \
            d[i]            = p >= 0 ? (int32_t)(value) : past ? past[i] : k; \
        }                                                                     \
    } while (0)
    KINDS(g->kind, GATHER)
#undef GATHER
}

NOINLINE void dgxt_vector_store(const reg_t *r, void *data, uint32_t kind, int n)
{
    switch (kind) {
    case DGX_TCL_VECTOR_INT8:
    case DGX_TCL_VECTOR_UINT8: {
        uint8_t  *d    = data;
        EACH_FOUR d[i] = (uint8_t)r->i[i];
        break;
    }
    case DGX_TCL_VECTOR_INT16:
    case DGX_TCL_VECTOR_UINT16: {
        uint16_t *d    = data;
        EACH      d[i] = (uint16_t)r->i[i];
        break;
    }
    case DGX_TCL_VECTOR_RGB565: {
        uint16_t *d = data;
        for (int i = 0; i < n; i++) {
            const uint32_t c = (uint32_t)r->i[i];
            d[i]             = dgx_rgb_to_16((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
        }
        break;
    }
    case DGX_TCL_VECTOR_RGB888: {
        uint8_t *d = data;
        for (int i = 0; i < n; i++, d += 3) {
            const uint32_t c = (uint32_t)r->i[i];
            d[0]             = (uint8_t)(c >> 16);
            d[1]             = (uint8_t)(c >> 8);
            d[2]             = (uint8_t)c;
        }
        break;
    }
    default: /* a float by its bits */
        memcpy(data, r, (size_t)n * sizeof(int32_t));
    }
}

/*
 * The steps for a portion, or for its lane from alone when one is set, a constant that leaves no loop; false when one of
 * them divides by 0.
 */
INLINE bool steps_of(const step_t *s, const step_t *end, reg_t *regs, const at_t *at, const int from, const bool one)
{
    const int n = one ? from + 1 : at->n;
    /*
     * The common steps take four lanes a turn, and a last turn of fewer works out all four, too: a register has room for
     * them, and no lane from n on is read by what stores or adds up. Not for a division, which must not see a 0 there.
     */
    const int fours = (at->n + 3) & ~3;
#define I(op, value)                          \
    case op:                                  \
        EACH_LANE d->i[i] = (int32_t)(value); \
        break
#define FOUR(to, value)               \
    if (one) {                        \
        const int i = from;           \
        to          = (value);        \
    } else                            \
        for (int j = 0; j < fours;) { \
            int i = j;                \
            to    = (value);          \
            i     = j + 1;            \
            to    = (value);          \
            i     = j + 2;            \
            to    = (value);          \
            i     = j + 3;            \
            to    = (value);          \
            j += 4;                   \
        }
#define H(op, value)                    \
    case op:                            \
        FOUR(d->i[i], (int32_t)(value)) \
        break
#define F(op, value)                 \
    case op:                         \
        EACH_LANE d->f[i] = (value); \
        break
#if SOFT_FLOAT
#define G F
#else
#define G(op, value)         \
    case op:                 \
        FOUR(d->f[i], value) \
        break
#endif
    for (; s < end; s++) {
        reg_t        *d = &regs[s->d];
        const reg_t  *a = s->a == NONE ? NULL : &regs[s->a], *b = s->b == NONE ? NULL : &regs[s->b];
        const int32_t k  = s->k;
        const float   kf = s->kf;
        switch ((op_t)s->op) {
            I(S_SPLAT, k);
            I(S_X, (uint32_t)at->x + (uint32_t)k + (uint32_t)i);
            I(S_Y, (uint32_t)at->y + (uint32_t)k);
        case S_ACC:
            break;
        case S_SAME:
            same(s, at->y, d->i + from, b ? b->i + from : NULL, one ? 1 : n);
            break;
        case S_LOAD:
        case S_ADD_LOAD:
            if (one) {
                const at_t alone = {.x = at->x + from, .y = at->y, .n = 1};
                load(s, &alone, d->i + from, b ? b->i + from : NULL);
            } else load(s, at, d->i, b ? b->i : NULL);
            break;
        case S_PLACE:
            places(s, d->i + from, a->i + from, b ? b->i + from : NULL, one ? 1 : n);
            break;
        case S_GATHER:
            gather(s, d->i + from, b ? b->i + from : NULL, one ? 1 : n);
            break;
            H(S_ADD, (uint32_t)a->i[i] + (uint32_t)b->i[i]);
            H(S_SUB, (uint32_t)a->i[i] - (uint32_t)b->i[i]);
            H(S_MUL, (uint32_t)a->i[i] * (uint32_t)b->i[i]);
        case S_DIV:
        case S_MOD: {
            const int32_t *m = s->m == NONE ? NULL : regs[s->m].i;
            EACH_LANE
            {
                const int32_t p = a->i[i], q = b->i[i];
                if (!q) {
                    if (!m || m[i]) return false;
                    d->i[i] = 0;
                } else d->i[i] = s->op == S_DIV ? div_down(p, q) : mod_down(p, q);
            }
            break;
        }
        case S_POW:
            EACH_LANE
            d->i[i] = power(a->i[i], b->i[i]);
            break;
            /* a count of bits that is none of 0 to 31 moves them all out */
            I(S_SHL, (uint32_t)b->i[i] < 32 ? (uint32_t)a->i[i] << b->i[i] : 0u);
            I(S_SHR, a->i[i] >> ((uint32_t)b->i[i] < 32 ? b->i[i] : 31));
            I(S_SHRU, (uint32_t)b->i[i] < 32 ? (uint32_t)a->i[i] >> b->i[i] : 0u);
            H(S_AND, a->i[i] & b->i[i]);
            H(S_OR, a->i[i] | b->i[i]);
            H(S_XOR, a->i[i] ^ b->i[i]);
            H(S_MIN, b->i[i] < a->i[i] ? b->i[i] : a->i[i]);
            H(S_MAX, b->i[i] > a->i[i] ? b->i[i] : a->i[i]);
            I(S_LT, a->i[i] < b->i[i]);
            I(S_LE, a->i[i] <= b->i[i]);
            I(S_EQ, a->i[i] == b->i[i]);
            I(S_NE, a->i[i] != b->i[i]);
            H(S_ADD_K, (uint32_t)a->i[i] + (uint32_t)k);
            H(S_MUL_K, (uint32_t)a->i[i] * (uint32_t)k);
            I(S_DIV_K, div_down(a->i[i], k));
            I(S_MOD_K, mod_down(a->i[i], k));
            H(S_SHL_K, (uint32_t)a->i[i] << k);
            H(S_SHR_K, a->i[i] >> k);
            H(S_AND_K, a->i[i] & k);
            H(S_OR_K, a->i[i] | k);
            H(S_MIN_K, a->i[i] < k ? a->i[i] : k);
            H(S_MAX_K, a->i[i] > k ? a->i[i] : k);
            I(S_NEG, 0u - (uint32_t)a->i[i]);
            I(S_NOT, ~a->i[i]);
            I(S_ABS, a->i[i] < 0 ? 0u - (uint32_t)a->i[i] : (uint32_t)a->i[i]);
            I(S_BITS, __builtin_popcount((uint32_t)a->i[i]));
            I(S_TRUTH, a->i[i] != 0);
            I(S_FALSE, a->i[i] == 0);
            G(S_FADD, a->f[i] + b->f[i]);
            G(S_FSUB, a->f[i] - b->f[i]);
            G(S_FMUL, a->f[i] * b->f[i]);
            F(S_FDIV, a->f[i] / b->f[i]);
            F(S_FMIN, b->f[i] < a->f[i] ? b->f[i] : a->f[i]);
            F(S_FMAX, b->f[i] > a->f[i] ? b->f[i] : a->f[i]);
            I(S_FLT, a->f[i] < b->f[i]);
            I(S_FLE, a->f[i] <= b->f[i]);
            I(S_FEQ, a->f[i] == b->f[i]);
            I(S_FNE, a->f[i] != b->f[i]);
            G(S_FADD_K, a->f[i] + kf);
            G(S_FMUL_K, a->f[i] * kf);
            F(S_FNEG, -a->f[i]);
            F(S_FABS, fabsf(a->f[i]));
            I(S_FTRUTH, a->f[i] != 0);
            I(S_FFALSE, a->f[i] == 0);
        case S_FN1:
            EACH_LANE
            d->f[i] = s->fn1(a->f[i]);
            break;
        case S_FN2:
            EACH_LANE
            d->f[i] = s->fn2(a->f[i], b->f[i]);
            break;
            G(S_FLOAT, (float)a->i[i]);
            I(S_INT, whole(a->f[i]));
            I(S_ROUND, whole(roundf(a->f[i])));
        case S_SELECT: {
            const int32_t *m = regs[s->m].i;
            FOUR(d->i[i], m[i] ? a->i[i] : b->i[i])
            break;
        }
        }
    }
#undef I
#undef H
#undef F
#undef G
#undef FOUR
    return true;
}

static NOINLINE bool run_loops(const step_t *s, const step_t *end, reg_t *regs, const at_t *at)
{
    return steps_of(s, end, regs, at, 0, false);
}

/* the same, by the vector instructions of the chip where a step has them; bits is of run_t */
static bool run_steps(const step_t *s, const step_t *end, reg_t *regs, const at_t *at, int bits)
{
#if DGXT_SIMD
    if (!bits) return run_loops(s, end, regs, at);
    while ((s = dgxt_simd_steps(s, end, at, bits)) < end) {
        const step_t *const first = s;
        while (s < end && !s->vec)
            s++;
        if (!run_loops(first, s, regs, at)) return false;
    }
    return true;
#else
    return run_loops(s, end, regs, at);
#endif
}

/*
 * The steps for one lane of a portion after another: the register so_far gets the accumulator, and the register last has
 * it after them.
 */
static NOINLINE bool run_lanes(const step_t *steps, const step_t *end, reg_t *regs, const at_t *at, uint32_t so_far, uint32_t last, int32_t *acc)
{
    int32_t a = *acc;
    for (int i = 0; i < at->n; i++) {
        regs[so_far].i[i] = a;
        if (!steps_of(steps, end, regs, at, i, true)) return false;
        a = regs[last].i[i];
    }
    *acc = a;
    return true;
}

/* how the accumulator takes a value: after acc - a value is taken away from it, and F_LAST has nothing of it left */
typedef enum
{
    F_NONE, /* of an entry: the accumulator is not in it */
    F_ACC,  /* the accumulator alone */
    F_ADD,
    F_SUB,
    F_MUL,
    F_AND,
    F_OR,
    F_XOR,
    F_MIN,
    F_MAX,
    F_LAST,
} fold_t;

/* the accumulator after the n values of r, all of them and it floats when flt is set */
static NOINLINE int32_t fold(fold_t f, bool flt, int32_t acc, const reg_t *r, int n)
{
#define INTS(value)   \
    EACH a = (value); \
    break
#define FLOATS(value) \
    EACH x = (value); \
    break
    if (f == F_LAST) return r->i[n - 1];
    if (flt) {
        float x;
        memcpy(&x, &acc, sizeof x);
        switch (f) {
        case F_ADD:
            FLOATS(x + r->f[i]);
        case F_SUB:
            FLOATS(x - r->f[i]);
        case F_MUL:
            FLOATS(x * r->f[i]);
        case F_MIN:
            FLOATS(r->f[i] < x ? r->f[i] : x);
        default:
            FLOATS(r->f[i] > x ? r->f[i] : x);
        }
        memcpy(&acc, &x, sizeof x);
        return acc;
    }
    uint32_t a = (uint32_t)acc;
    switch (f) {
    case F_ADD:
        EACH_FOUR a += (uint32_t)r->i[i];
        break;
    case F_SUB:
        INTS(a - (uint32_t)r->i[i]);
    case F_MUL:
        INTS(a * (uint32_t)r->i[i]);
    case F_AND:
        INTS(a & (uint32_t)r->i[i]);
    case F_OR:
        INTS(a | (uint32_t)r->i[i]);
    case F_XOR:
        INTS(a ^ (uint32_t)r->i[i]);
    case F_MIN:
        INTS(r->i[i] < (int32_t)a ? (uint32_t)r->i[i] : a);
    default:
        INTS(r->i[i] > (int32_t)a ? (uint32_t)r->i[i] : a);
    }
    return (int32_t)a;
#undef INTS
#undef FLOATS
}

/*
 * Done once for a call, and most often read from the flash anew. On an ESP32-S31 this code and that of vector_simd.c,
 * built for speed, push each other out of the instruction cache, and a call takes 0.1 ms more.
 */
#if DGXT_SIMD && defined __riscv
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif

/* ---- Making the steps --------------------------------------------------- */

/* while they are made: the registers of the stack from 0, those of the masks from MASKS, those of constants from CONSTS */
#define DEEP   48
#define MASKS  64
#define LEVELS 16
#define CONSTS 128
#define NCONST 64
#define NPATCH 24
#define FIRST  16

typedef enum
{
    E_CONST, /* k */
    E_X,     /* the first variable + k */
    E_Y,
    E_REG, /* the register of its place on the stack */
} what_t;

typedef struct
{
    uint8_t what;
    bool    flt;
    uint8_t fold; /* fold_t: the entry is what the accumulator takes, and how */
    uint8_t as;   /* what_t: what the entry would be if the steps followed no number */
    int32_t k;    /* of a float the bits */
    /* k is value from - 1 of the expression, a number the steps follow, negated when negative is set, plus add; from is 0 when it is none */
    uint16_t from;
    bool     negative;
    int32_t  add;
    int      load; /* the step that loaded it, S_SAME, S_LOAD or S_GATHER, with nothing worked out since; -1 for none */
} entry_t;

typedef struct
{
    dgx_tcl_call_t         *call;
    const char             *name; /* of the command */
    const dgx_tcl_vector_t *to;   /* the vector whose elements are written, or told through by vector reduce */
    dgx_tcl_list_t          given;
    uint32_t                axes;
    step_t                 *steps, *more; /* more: the block they moved to when those behind this struct were too few */
    int                     nsteps, room;
    int                     depth, deepest, nconsts, level, deepest_level;
    /* vector reduce */
    bool reduce;
    bool alone;    /* the accumulator is in a register, and what is made of it is worked out for one element at a time */
    bool flt;      /* the accumulator is a float */
    bool whole;    /* two whole numbers became one for an accumulator that was taken for one */
    bool not_fold; /* the expression does more to the accumulator than a fold_t */
    /* the steps are to follow the numbers that change from call to call, as this entry has them; NULL when they are for the numbers as they are */
    const dgxt_kept_t *follow;
    int                npatches; /* the places that follow one */
    /* from here on nothing is set at the start */
    struct
    {
        uint8_t at;    /* the place of the condition on the stack */
        bool    other; /* where it is false */
        bool    made;  /* the register MASKS + level holds it, and that of the levels below */
    } masks[LEVELS];
    entry_t      stack[DEEP];
    int32_t      consts[NCONST];
    dgxt_patch_t patches[NPATCH];
    step_t       first[]; /* FIRST of them, enough for most expressions */
} make_t;

static bool too_long(make_t *p)
{
    dgx_tcl_errorf(p->call, "the expression of %s is too long", p->name);
    return false;
}

/* a new step with no registers; NULL with the error set without memory */
static step_t *step(make_t *p, op_t op, uint32_t d, uint32_t a)
{
    if (p->nsteps == p->room) {
        const int room = 2 * p->room;
        step_t   *more = realloc(p->more, (size_t)room * sizeof *more);
        if (!more) {
            dgx_tcl_errorf(p->call, "no memory for %s", p->name);
            return NULL;
        }
        if (!p->more) memcpy(more, p->steps, (size_t)p->nsteps * sizeof *more);
        p->steps = p->more = more;
        p->room            = room;
    }
    step_t *s = &p->steps[p->nsteps++];
    *s        = (step_t){.op = (uint8_t)op, .d = (uint8_t)d, .a = (uint8_t)a, .b = NONE, .m = NONE};
    return s;
}

static bool push(make_t *p, what_t what, bool flt, int32_t k)
{
    if (p->depth == DEEP) return too_long(p);
    p->stack[p->depth++] = (entry_t){.what = (uint8_t)what, .flt = flt, .as = (uint8_t)what, .k = k, .load = -1};
    if (p->depth > p->deepest) p->deepest = p->depth;
    return true;
}

static int32_t bits_of_float(float f)
{
    int32_t k;
    memcpy(&k, &f, sizeof k);
    return k;
}

/* what tells the number of e that lies at place at, as a float when flt is set */
static dgxt_patch_t patch_of(const entry_t *e, dgxt_where_t where, uint32_t at, bool flt)
{
    return (dgxt_patch_t){.at = (uint16_t)at, .value = (uint8_t)(e->from - 1), .where = where, .negative = e->negative, .flt = flt, .add = e->add};
}

/* another place that follows a number; false when there are too many, and the steps are made for the numbers as they are */
static bool patch(make_t *p, dgxt_patch_t new)
{
    if (p->npatches == NPATCH) return false;
    p->patches[p->npatches++] = new;
    return true;
}

/* k, dx or dy of step s, which entry e gives, follows its number where it is one */
static bool follow(make_t *p, step_t *s, dgxt_where_t where, const entry_t *e, bool flt)
{
    if (!e->from) return true;
    if (!s->tag) s->tag = (uint8_t)(p->npatches + 1);
    return patch(p, patch_of(e, where, s->tag, flt));
}

/* the patch of constant c, or NULL */
static const dgxt_patch_t *patch_at(const make_t *p, int c)
{
    for (const dgxt_patch_t *a = p->patches, *const end = a + p->npatches; a < end; a++)
        if (a->where == P_CONST && a->at == c) return a;
    return NULL;
}

/* the register that holds in all its lanes the number of e, an E_CONST; NONE with the error set, or when it cannot follow it */
static uint32_t constant(make_t *p, const entry_t *e)
{
    int c = 0;
    for (; c < p->nconsts; c++) {
        if (p->consts[c] != e->k) continue;
        const dgxt_patch_t *const a = patch_at(p, c);
        if (!a && !e->from) break;
        if (a && a->value + 1 == e->from && a->negative == e->negative && a->flt == e->flt && a->add == e->add) break;
    }
    if (c == NCONST) {
        too_long(p);
        return NONE;
    }
    if (c == p->nconsts) {
        if (e->from && !patch(p, patch_of(e, P_CONST, (uint32_t)c, e->flt))) return NONE;
        p->consts[p->nconsts++] = e->k;
    }
    return (uint32_t)(CONSTS + c);
}

/* makes entry e, at place at, a register, as a float when flt is set; the register, or NONE with the error or not_fold set */
static uint32_t reg(make_t *p, int at, bool flt)
{
    entry_t *e = &p->stack[at];
    step_t  *s;
    if (e->fold) {
        p->not_fold = true;
        return NONE;
    }
    if (e->what == E_CONST) {
        if (flt && !e->flt) e->k = bits_of_float((float)e->k), e->flt = true;
        return constant(p, e);
    }
    if (e->what != E_REG) {
        if (!(s = step(p, e->what == E_X ? S_X : S_Y, (uint32_t)at, NONE))) return NONE;
        s->k = e->k;
        if (!follow(p, s, P_K, e, false)) return NONE;
        e->what = e->as = E_REG;
        e->from         = 0;
    }
    if (flt && !e->flt) {
        if (!step(p, S_FLOAT, (uint32_t)at, (uint32_t)at)) return NONE;
        e->flt  = true;
        e->load = -1;
    }
    return (uint32_t)at;
}

/* what the top entries of the stack, n of them, leave: a register in the place of the first one */
static void leave(make_t *p, int n, bool flt)
{
    p->depth -= n - 1;
    p->stack[p->depth - 1] = (entry_t){.what = E_REG, .as = E_REG, .flt = flt, .load = -1};
}

/* a step of one operand on top */
static step_t *unary(make_t *p, op_t op, bool from_float, bool to_float)
{
    const int      at = p->depth - 1;
    const uint32_t a  = reg(p, at, from_float);
    step_t        *s  = a == NONE ? NULL : step(p, op, (uint32_t)at, a);
    if (s) leave(p, 1, to_float);
    return s;
}

/* a step of the two operands on top */
static step_t *binary(make_t *p, op_t op, bool from_float, bool to_float)
{
    const int      at = p->depth - 2;
    const uint32_t a = reg(p, at, from_float), b = a == NONE ? NONE : reg(p, at + 1, from_float);
    step_t        *s = b == NONE ? NULL : step(p, op, (uint32_t)at, a);
    if (!s) return NULL;
    s->b = (uint8_t)b;
    leave(p, 2, to_float);
    return s;
}

/* a step of the operand under the top and the constant k, which is that of the top where it follows a number */
static bool with_k(make_t *p, op_t op, bool flt, int32_t k)
{
    p->depth--;
    const entry_t e = p->stack[p->depth];
    step_t       *s = unary(p, op, flt, flt);
    if (!s) return false;
    s->k = k;
    return follow(p, s, P_K, &e, flt);
}

/*
 * The register that tells the lanes whose value counts in the operands of ?:, && and || around, made when a division asks
 * for it; NONE in *r when all do.
 */
static bool mask(make_t *p, uint32_t *r)
{
    *r = NONE;
    for (int l = 0; l < p->level; l++) {
        const uint32_t d = (uint32_t)(MASKS + l);
        if (!p->masks[l].made) {
            const int      at = p->masks[l].at;
            const uint32_t a  = reg(p, at, false);
            step_t        *s  = a == NONE        ? NULL
                              : p->stack[at].flt ? step(p, p->masks[l].other ? S_FFALSE : S_FTRUTH, d, a)
                                                 : step(p, p->masks[l].other ? S_FALSE : S_TRUTH, d, a);
            if (!s) return false;
            if (*r != NONE) {
                if (!(s = step(p, S_AND, d, d))) return false;
                s->b = (uint8_t)*r;
            }
            p->masks[l].made = true;
            if (l + 1 > p->deepest_level) p->deepest_level = l + 1;
        }
        *r = d;
    }
    return true;
}

static bool open_mask(make_t *p, bool other)
{
    if (p->level == LEVELS) return too_long(p);
    p->masks[p->level].at    = (uint8_t)(p->depth - 1);
    p->masks[p->level].other = other;
    p->masks[p->level].made  = false;
    p->level++;
    return true;
}

/* can't use floating-point value as operand of "op", as expr says it */
static bool float_refused(make_t *p, const char *op)
{
    dgx_tcl_errorf(p->call, "can't use floating-point value as operand of \"%s\"", op);
    return false;
}

/* 2^n for k, or -1 */
static int power_of_2(int32_t k)
{
    return k > 0 && !(k & (k - 1)) ? __builtin_ctz((unsigned)k) : -1;
}

static bool not_fold(make_t *p)
{
    p->not_fold = true;
    return false;
}

/* moves the top entry to the place below it, whose own is dropped */
static bool move_down(make_t *p)
{
    const int     at = p->depth - 2;
    const entry_t e  = p->stack[at + 1];
    if (e.what == E_REG) {
        step_t *s = &p->steps[p->nsteps - 1];
        if (s->d != at + 1 || s->op == S_ADD_LOAD) {
            if (!step(p, S_ADD_K, (uint32_t)at, (uint32_t)at + 1)) return false;
        } else {
            s->d = (uint8_t)at;
            /* it finds its places in the register it writes */
            if (s->op == S_GATHER) s[-1].d = (uint8_t)at;
        }
    }
    p->stack[at] = e;
    p->depth--;
    return true;
}

static bool make_binary(make_t *p, uint32_t op);

/* an operator with the accumulator in one of its operands: what it takes stays an entry, with the fold_t of it */
static bool fold_binary(make_t *p, uint32_t op)
{
    entry_t   *a = &p->stack[p->depth - 2], *b = a + 1;
    const bool left = a->fold != F_NONE;
    uint8_t    f;
    switch (op) {
    case DGXT_OP_ADD:
        f = F_ADD;
        break;
    case DGXT_OP_SUB:
        f = F_SUB;
        break;
    case DGXT_OP_MUL:
        f = F_MUL;
        break;
    case DGXT_OP_BITAND:
        f = F_AND;
        break;
    case DGXT_OP_BITOR:
        f = F_OR;
        break;
    case DGXT_OP_BITXOR:
        f = F_XOR;
        break;
    default:
        return not_fold(p);
    }
    if ((a->fold && b->fold) || (!left && f == F_SUB)) return not_fold(p);
    const uint8_t old = left ? a->fold : b->fold;
    if (old == F_ACC) {
        if (f >= F_AND && (p->flt || (left ? b : a)->flt)) return float_refused(p, op == DGXT_OP_BITAND ? "&" : op == DGXT_OP_BITOR ? "|" : "^");
        if (left && !move_down(p)) return false;
        if (!left) p->depth--;
        p->stack[p->depth - 1].fold = f;
        return true;
    }
    /* (acc + a) + b is acc + (a + b), and so with the others */
    const bool sum = old <= F_SUB && f <= F_SUB;
    if (old != f && !sum) return not_fold(p);
    a->fold = b->fold = F_NONE;
    if (!a->flt && !b->flt) {
        /* what an accumulator that is a float takes, it takes as floats */
        if (p->flt && f <= F_MUL && reg(p, p->depth - 2, true) == NONE) return false;
        p->whole = !p->flt;
    }
    if (sum) {
        op = left ? (old == f ? DGXT_OP_ADD : DGXT_OP_SUB) : old == F_ADD ? DGXT_OP_ADD : DGXT_OP_SUB;
        f  = left ? old : (uint8_t)F_ADD;
    }
    if (!make_binary(p, op)) return false;
    p->stack[p->depth - 1].fold = f;
    return true;
}

static bool make_binary(make_t *p, uint32_t op)
{
    static const struct
    {
        uint8_t ints, floats; /* the steps */
        uint8_t k, floats_k;  /* with a constant on the right, 0 for none: S_SPLAT is no such step */
        char    text[4];
    } ops[] = {
        [DGXT_OP_POW]    = {S_POW,  S_FN2,  0,       0,        "**" },
        [DGXT_OP_MUL]    = {S_MUL,  S_FMUL, S_MUL_K, S_FMUL_K, "*"  },
        [DGXT_OP_DIV]    = {S_DIV,  S_FDIV, S_DIV_K, 0,        "/"  },
        [DGXT_OP_MOD]    = {S_MOD,  0,      S_MOD_K, 0,        "%"  },
        [DGXT_OP_ADD]    = {S_ADD,  S_FADD, S_ADD_K, S_FADD_K, "+"  },
        [DGXT_OP_SUB]    = {S_SUB,  S_FSUB, S_ADD_K, 0,        "-"  },
        [DGXT_OP_SHL]    = {S_SHL,  0,      0,       0,        "<<" },
        [DGXT_OP_SHR]    = {S_SHR,  0,      0,       0,        ">>" },
        [DGXT_OP_SHLU]   = {S_SHL,  0,      0,       0,        "<<<"},
        [DGXT_OP_SHRU]   = {S_SHRU, 0,      0,       0,        ">>>"},
        [DGXT_OP_LT]     = {S_LT,   S_FLT,  0,       0,        "<"  },
        [DGXT_OP_GT]     = {S_LT,   S_FLT,  0,       0,        ">"  },
        [DGXT_OP_LE]     = {S_LE,   S_FLE,  0,       0,        "<=" },
        [DGXT_OP_GE]     = {S_LE,   S_FLE,  0,       0,        ">=" },
        [DGXT_OP_EQ]     = {S_EQ,   S_FEQ,  0,       0,        "==" },
        [DGXT_OP_NE]     = {S_NE,   S_FNE,  0,       0,        "!=" },
        [DGXT_OP_BITAND] = {S_AND,  0,      S_AND_K, 0,        "&"  },
        [DGXT_OP_BITXOR] = {S_XOR,  0,      0,       0,        "^"  },
        [DGXT_OP_BITOR]  = {S_OR,   0,      S_OR_K,  0,        "|"  },
    };
    entry_t *a = &p->stack[p->depth - 2], *b = a + 1;
    if (op >= sizeof ops / sizeof *ops || !ops[op].ints) return too_long(p);
    if (a->fold || b->fold) return fold_binary(p, op);
    const bool flt = a->flt || b->flt;
    if (flt && !ops[op].floats) return float_refused(p, ops[op].text);
    const bool compare = op >= DGXT_OP_LT && op <= DGXT_OP_NE;
    /* a variable and a number is a variable, below; with two numbers the steps follow it is one only in name */
    const uint8_t as = !flt && (op == DGXT_OP_ADD || op == DGXT_OP_SUB) && b->as == E_CONST ? a->as : (uint8_t)E_REG;
    /* a > b is b < a; a constant on the left of an operation that takes them either way goes to the right */
    const bool turn = op == DGXT_OP_GT || op == DGXT_OP_GE;
    if (a->what == E_CONST && b->what != E_CONST && (op == DGXT_OP_ADD || op == DGXT_OP_MUL || op == DGXT_OP_BITAND || op == DGXT_OP_BITOR)) {
        const uint32_t at = (uint32_t)(p->depth - 2), r = reg(p, (int)at + 1, flt);
        step_t        *s = r == NONE ? NULL : step(p, flt ? ops[op].floats_k : ops[op].k, at, r);
        if (!s) return false;
        s->k = flt && !a->flt ? bits_of_float((float)a->k) : a->k;
        if (!follow(p, s, P_K, a, flt)) return false;
        leave(p, 2, flt);
        p->stack[at].as = as;
        return true;
    }
    if (b->what == E_CONST && !flt) {
        const int32_t k = b->k;
        if (op == DGXT_OP_ADD || op == DGXT_OP_SUB) {
            const int32_t add = op == DGXT_OP_ADD ? k : (int32_t)(0u - (uint32_t)k);
            if (op == DGXT_OP_SUB) b->negative = !b->negative, b->add = (int32_t)(0u - (uint32_t)b->add);
            /* a variable and a number is still a variable, whose elements lie in a row */
            if (a->what != E_REG && !(a->from && b->from)) {
                a->k = (int32_t)((uint32_t)a->k + (uint32_t)add);
                if (b->from) {
                    b->add  = (int32_t)((uint32_t)b->add + (uint32_t)a->k - (uint32_t)add);
                    a->from = b->from, a->negative = b->negative, a->add = b->add;
                } else a->add = (int32_t)((uint32_t)a->add + (uint32_t)add);
                p->depth--;
                return true;
            }
            if (!with_k(p, S_ADD_K, false, add)) return false;
            p->stack[p->depth - 1].as = as;
            return true;
        }
        /* the step does not depend on a number that will be another one: that divides or shifts from a register */
        const int two = b->from ? -1 : power_of_2(k);
        if (op == DGXT_OP_DIV && two >= 0) return with_k(p, S_SHR_K, false, two);
        if (op == DGXT_OP_MOD && two >= 0) return with_k(p, S_AND_K, false, k - 1);
        if ((op == DGXT_OP_SHL || op == DGXT_OP_SHLU) && (uint32_t)k < 32 && !b->from) return with_k(p, S_SHL_K, false, k);
        if (op == DGXT_OP_MUL && two >= 0) return with_k(p, S_SHL_K, false, two);
        if (op == DGXT_OP_SHR && (uint32_t)k < 32 && !b->from) return with_k(p, S_SHR_K, false, k);
        if (ops[op].k && ((op != DGXT_OP_DIV && op != DGXT_OP_MOD) || (k && !b->from))) return with_k(p, ops[op].k, false, k);
    }
    if (b->what == E_CONST && flt && ops[op].floats_k) return with_k(p, ops[op].floats_k, true, b->flt ? b->k : bits_of_float((float)b->k));
    /* elements in a row added to a sum: in one step */
    if (op == DGXT_OP_ADD && !flt && a->what == E_REG && b->load == p->nsteps - 1 && b->load >= 0 && !p->alone) {
        step_t *s = &p->steps[b->load];
        if (s->op == S_LOAD && s->b == NONE && !s->past) {
            s->op = S_ADD_LOAD;
            s->d  = (uint8_t)(p->depth - 2);
            leave(p, 2, false);
            return true;
        }
    }
    uint32_t m = NONE;
    if (!flt && (op == DGXT_OP_DIV || op == DGXT_OP_MOD) && !mask(p, &m)) return false;
    step_t *s = binary(p, flt ? ops[op].floats : ops[op].ints, flt, flt && !compare);
    if (!s) return false;
    s->m                      = (uint8_t)m;
    p->stack[p->depth - 1].as = as;
    if (turn) {
        const uint8_t r = s->a;
        s->a            = s->b;
        s->b            = r;
    }
    if (flt && op == DGXT_OP_POW) s->fn2 = powf;
    return true;
}

static bool make_unary(make_t *p, uint32_t op)
{
    const bool flt = p->stack[p->depth - 1].flt;
    switch (op) {
    case DGXT_OP_PLUS:
        p->stack[p->depth - 1].load = -1;
        return true;
    case DGXT_OP_NEG:
        return unary(p, flt ? S_FNEG : S_NEG, flt, flt) != NULL;
    case DGXT_OP_NOT:
        return unary(p, flt ? S_FFALSE : S_FALSE, flt, false) != NULL;
    default:
        return flt ? float_refused(p, "~") : unary(p, S_NOT, false, false) != NULL;
    }
}

static float smoothstep(float t)
{
    return t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t);
}

static bool make_call(make_t *p, uint32_t fn, uint32_t n)
{
    const bool flt             = p->stack[p->depth - 1].flt;
    float (*fn1)(float)        = NULL;
    float (*fn2)(float, float) = NULL;
    step_t *s;
    int     acc = -1; /* the place of the accumulator among the arguments */
    for (int i = p->depth - (int)n; i < p->depth; i++) {
        if (!p->stack[i].fold) continue;
        if (acc >= 0 || p->stack[i].fold != F_ACC || (fn != DGXT_FN_MIN && fn != DGXT_FN_MAX)) return not_fold(p);
        acc = i;
    }
    switch (fn) {
    case DGXT_FN_MIN:
    case DGXT_FN_MAX: {
        const bool max = fn == DGXT_FN_MAX;
        /* two at a time, from the first ones: each new one is moved next to what the ones before it gave */
        const int lowest = p->depth - (int)n, last = p->depth, first = lowest + (acc == lowest);
        bool      any = false;
        if (first == last) return true;
        for (int i = first; i < last; i++)
            any = any || p->stack[i].flt;
        for (int i = first + 1; i < last; i++) {
            if (i == acc) continue;
            const entry_t *e = &p->stack[i];
            if (e->what == E_CONST && !any) {
                const uint32_t a = reg(p, first, false);
                if (a == NONE || !(s = step(p, max ? S_MAX_K : S_MIN_K, (uint32_t)first, a))) return false;
                s->k = e->k;
                if (!follow(p, s, P_K, e, false)) return false;
            } else {
                const uint32_t a = reg(p, first, any), b = a == NONE ? NONE : reg(p, i, any);
                if (b == NONE || !(s = step(p, any ? (max ? S_FMAX : S_FMIN) : max ? S_MAX : S_MIN, (uint32_t)first, a))) return false;
                s->b = (uint8_t)b;
            }
            p->stack[first] = (entry_t){.what = E_REG, .as = E_REG, .flt = any, .load = -1};
        }
        p->depth = first + 1;
        if (first > lowest && !move_down(p)) return false;
        if (acc >= 0) p->stack[lowest].fold = max ? F_MAX : F_MIN;
        return true;
    }
    case DGXT_FN_ABS:
        return unary(p, flt ? S_FABS : S_ABS, flt, flt) != NULL;
    case DGXT_FN_BOOL:
        return unary(p, flt ? S_FTRUTH : S_TRUTH, flt, false) != NULL;
    case DGXT_FN_INT:
    case DGXT_FN_ROUND:
        return !flt || unary(p, fn == DGXT_FN_INT ? S_INT : S_ROUND, true, false);
    case DGXT_FN_BITS:
        if (!flt) return unary(p, S_BITS, false, false) != NULL;
        dgx_tcl_error(p->call, DGX_TCL_LIT("can't use a floating-point value as the argument of bits()"));
        return false;
    case DGXT_FN_DOUBLE:
        return flt || unary(p, S_FLOAT, false, true);
    case DGXT_FN_FLOOR:
        fn1 = floorf;
        break;
    case DGXT_FN_CEIL:
        fn1 = ceilf;
        break;
    case DGXT_FN_SQRT:
        fn1 = sqrtf;
        break;
    case DGXT_FN_SIN:
        fn1 = sinf;
        break;
    case DGXT_FN_COS:
        fn1 = cosf;
        break;
    case DGXT_FN_TAN:
        fn1 = tanf;
        break;
    case DGXT_FN_ASIN:
        fn1 = asinf;
        break;
    case DGXT_FN_ACOS:
        fn1 = acosf;
        break;
    case DGXT_FN_ATAN:
        fn1 = atanf;
        break;
    case DGXT_FN_EXP:
        fn1 = expf;
        break;
    case DGXT_FN_LOG:
        fn1 = logf;
        break;
    case DGXT_FN_LOG10:
        fn1 = log10f;
        break;
    case DGXT_FN_SMOOTHSTEP:
        fn1 = smoothstep;
        break;
    case DGXT_FN_ATAN2:
        fn2 = atan2f;
        break;
    case DGXT_FN_POW:
        fn2 = powf;
        break;
    case DGXT_FN_FMOD:
        fn2 = fmodf;
        break;
    case DGXT_FN_HYPOT:
        fn2 = hypotf;
        break;
    default:
        return too_long(p);
    }
    if (fn2) {
        if ((s = binary(p, S_FN2, true, true))) s->fn2 = fn2;
    } else if ((s = unary(p, S_FN1, true, true))) s->fn1 = fn1;
    return s != NULL;
}

bool dgxt_vector_overlap(const dgx_tcl_vector_t *a, const dgx_tcl_vector_t *b)
{
    const uintptr_t x = (uintptr_t)a->data, y = (uintptr_t)b->data;
    if (x + dgxt_vector_span(a) <= y || y + dgxt_vector_span(b) <= x) return false;
    int64_t delta = (int64_t)y - (int64_t)x; /* from the first element of a to that of b, in elements */
    if (dgxt_vector_small(a->kind)) {
        if (a->kind != b->kind) return true;
        delta = delta * (1 << dgxt_vector_small_shift(a->kind)) + b->first - a->first;
        /* side by side, with a byte they share */
        if (delta > (int64_t)dgxt_vector_place(a, a->count - 1) || -delta > (int64_t)dgxt_vector_place(b, b->count - 1)) return false;
    } else {
        const int64_t size = (int64_t)dgx_tcl_vector_element(a->kind);
        if (size != (int64_t)dgx_tcl_vector_element(b->kind) || delta % size) return true;
        delta /= size;
    }
    /* two rectangles of rows of one length, which may lie side by side */
    if (!a->height || !b->height || a->stride != b->stride) return true;
    const int64_t stride = a->stride;
    int64_t       row = delta / stride, column = delta % stride;
    if (column < 0) column += stride, row--;
    for (int i = 0; i < 2; i++, row++, column -= stride)
        if (column < a->width && -column < b->width && row < a->height && -row < b->height) return true;
    return false;
}

/* an element of a vector by the n indices on the stack, and what is past the edge above them */
static bool make_elem(make_t *p, uint32_t k, uint32_t n, bool other)
{
    void *object;
    for (int i = p->depth - (int)n - other; i < p->depth; i++)
        if (p->stack[i].fold) return not_fold(p);
    if (dgx_tcl_value_ref(p->call, dgx_tcl_list_item(p->given, k), &dgx_tcl_vector_vector_type, &object) != DGX_TCL_OK) return false;
    const dgx_tcl_vector_t *v  = object;
    const int               at = p->depth - (int)n - other;
    const entry_t          *x = &p->stack[at], *y = n > 1 ? x + 1 : NULL;
    entry_t                *past = other ? &p->stack[p->depth - 1] : NULL;
    const bool              flt  = v->kind == DGX_TCL_VECTOR_FLOAT;
    if (n > 1 && !v->height) {
        dgx_tcl_error(p->call, DGX_TCL_LIT("the vector has no rows, and its element two indices"));
        return false;
    }
    if (x->flt || (y && y->flt)) {
        dgx_tcl_error(p->call, DGX_TCL_LIT("can't use a floating-point value as an index: take int() of it"));
        return false;
    }
    if (past && past->flt && !flt) {
        dgx_tcl_error(p->call, DGX_TCL_LIT("can't use a floating-point value after \"??\" of whole numbers"));
        return false;
    }
    /* elements that follow one another as the first variable goes, in one row or in that of the second */
    const bool    line = x->as == E_X && (!y || y->as == E_CONST || y->as == E_Y) && (y || dgxt_vector_together(v));
    const bool    row  = x->what == E_X && (!y || y->what == E_CONST || y->what == E_Y) && (y || dgxt_vector_together(v));
    const int32_t dx = x->k, dy = y ? y->k : 0;
    const bool    by_y = y && y->what == E_Y;
    /* one element for a whole row */
    const bool still = (x->what == E_Y || x->what == E_CONST) && (!y || y->what == E_CONST || by_y);
    /* read one by one, at places worked out for each, where the numbers as they are give a row */
    if (line && !row) return false;
    if (!p->reduce && dgxt_vector_overlap(v, p->to)) {
        /* whether that may be hangs on the numbers */
        if (x->from || (y && y->from)) return false;
        /* the element that is written may be read: a portion is read before it is written */
        const bool begins = v->data == p->to->data && v->first == p->to->first && v->kind == p->to->kind && v->count == p->to->count;
        const bool same   = row && !dx && !dy && begins &&
                          (p->axes > 1 ? by_y && v->width == p->to->width && v->stride == p->to->stride : !y && dgxt_vector_together(p->to));
        const bool rows = p->axes == 1 && !y && x->what == E_X && !dx && begins && v->width == p->to->width && v->stride == p->to->stride;
        if (!same && !rows) {
            dgx_tcl_error(p->call, DGX_TCL_LIT("the vector written is read at another element: write to another vector"));
            return false;
        }
    }
    int32_t  k_past = 0;
    uint32_t r_past = NONE;
    if (past && past->what == E_CONST && !past->from) k_past = flt && !past->flt ? bits_of_float((float)past->k) : past->k;
    else if (past && (r_past = reg(p, p->depth - 1, flt)) == NONE) return false;
    step_t *s;
    if (row || still) {
        if (!(s = step(p, row ? S_LOAD : S_SAME, (uint32_t)at, NONE))) return false;
        s->dx     = dx;
        s->dy     = dy;
        s->by_y   = by_y;
        s->x_by_y = x->what == E_Y;
        s->m      = y ? 0 : NONE; /* whether the vector is taken by its rows */
        if (!follow(p, s, P_DX, x, false) || (y && !follow(p, s, P_DY, y, false))) return false;
    } else {
        const uint32_t a = reg(p, at, false), b = a != NONE && y ? reg(p, at + 1, false) : NONE;
        if (a == NONE || (y && b == NONE) || !(s = step(p, S_PLACE, (uint32_t)at, a))) return false;
        s->b = (uint8_t)b;
        s->v = v;
        if (!(s = step(p, S_GATHER, (uint32_t)at, NONE))) return false;
    }
    s->v    = v;
    s->kind = v->kind;
    s->b    = (uint8_t)r_past;
    s->past = k_past;
    leave(p, (int)n + other, flt);
    p->stack[at].load = p->nsteps - 1;
    return true;
}

/* a ? b : c, a && b, a || b, whose operands lie on the stack */
static bool make_choice(make_t *p, uint32_t op)
{
    step_t   *s;
    const int at = p->depth - (op == DGXT_FOR_COND ? 3 : 2);
    p->level--;
    if (op != DGXT_FOR_COND) {
        /* the truth of both, 0 or 1 */
        for (int i = at; i < p->depth; i++) {
            const bool     flt = p->stack[i].flt;
            const uint32_t r   = reg(p, i, flt);
            if (r == NONE || !step(p, flt ? S_FTRUTH : S_TRUTH, (uint32_t)i, r)) return false;
            p->stack[i] = (entry_t){.what = E_REG, .as = E_REG, .load = -1};
        }
        return binary(p, op == DGXT_FOR_AND ? S_AND : S_OR, false, false) != NULL;
    }
    const bool     flt = p->stack[at + 1].flt || p->stack[at + 2].flt, when = p->stack[at].flt;
    const uint32_t c = reg(p, at, when);
    if (c == NONE) return false;
    uint32_t m = c;
    if (when) {
        m = (uint32_t)at;
        if (!step(p, S_FTRUTH, m, c)) return false;
    }
    const uint32_t a = reg(p, at + 1, flt), b = a == NONE ? NONE : reg(p, at + 2, flt);
    if (b == NONE || !(s = step(p, S_SELECT, (uint32_t)at, a))) return false;
    s->b = (uint8_t)b;
    s->m = (uint8_t)m;
    leave(p, 3, flt);
    return true;
}

static int32_t i32_at(const uint8_t *c)
{
    return (int32_t)((uint32_t)c[0] | (uint32_t)c[1] << 8 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24);
}

/* a number the call gives, which may be the text of a variable; it is value i of the expression, or the start of vector reduce when i is -1 */
static bool number(make_t *p, dgx_tcl_value_t v, int i)
{
    dgxt_num_t            num;
    dgx_tcl_str_t         text;
    const dgxt_num_kind_t kind = dgxt_num_of(v, &num);
    switch (kind) {
    case DGXT_NUM_INT:
        if (!push(p, E_CONST, false, num.i)) return false;
        break;
    case DGXT_NUM_FLOAT:
        if (!push(p, E_CONST, true, bits_of_float(num.f))) return false;
        break;
    default:
        if (dgx_tcl_value_str(p->call, v, &text) == DGX_TCL_OK) dgx_tcl_errorf(p->call, "expected a number but got \"%.255s\"", text.text);
        return false;
    }
    if (i >= 0 && p->follow && dgxt_kept_varies(p->follow, (uint32_t)i)) p->stack[p->depth - 1].from = (uint16_t)(i + 1);
    return true;
}

/* whether the instruction at c, of those before end, has its bytes, its k and its operands on the stack; then *size of it */
static bool sound(const make_t *p, const uint8_t *c, const uint8_t *end, uint32_t *size)
{
    static const uint8_t sizes[DGXT_FOR_OPS] = {
        [DGXT_FOR_SCALAR] = 2, [DGXT_FOR_AXIS] = 2,      [DGXT_FOR_ACC] = 1,   [DGXT_FOR_INT8] = 2,   [DGXT_FOR_INT] = 5,  [DGXT_FOR_FLOAT] = 5,
        [DGXT_FOR_ELEM] = 3,   [DGXT_FOR_ELEM_ELSE] = 3, [DGXT_FOR_UNARY] = 2, [DGXT_FOR_BINARY] = 2, [DGXT_FOR_CALL] = 3, [DGXT_FOR_THEN] = 1,
        [DGXT_FOR_OTHER] = 1,  [DGXT_FOR_SWITCH] = 1,    [DGXT_FOR_COND] = 1,  [DGXT_FOR_AND] = 1,    [DGXT_FOR_OR] = 1};
    static const uint8_t operands[DGXT_FOR_OPS] = {[DGXT_FOR_UNARY] = 1,  [DGXT_FOR_BINARY] = 2, [DGXT_FOR_THEN] = 1, [DGXT_FOR_OTHER] = 1,
                                                   [DGXT_FOR_SWITCH] = 1, [DGXT_FOR_COND] = 3,   [DGXT_FOR_AND] = 2,  [DGXT_FOR_OR] = 2};
    if (*c >= DGXT_FOR_OPS || end - c < sizes[*c]) return false;
    uint32_t need = operands[*c];
    *size         = sizes[*c];
    if (*c == DGXT_FOR_ELEM || *c == DGXT_FOR_ELEM_ELSE) {
        if (c[2] != 1 && c[2] != 2) return false;
        need = c[2] + (*c == DGXT_FOR_ELEM_ELSE);
    }
    if (*c == DGXT_FOR_CALL) {
        need = c[2];
        if (c[1] >= DGXT_FN_COUNT || need < dgxt_fns[c[1]].min || need > dgxt_fns[c[1]].max || !need) return false;
    }
    if ((*c == DGXT_FOR_SCALAR || *c == DGXT_FOR_ELEM || *c == DGXT_FOR_ELEM_ELSE) && c[1] >= dgx_tcl_list_count(p->given)) return false;
    if ((*c == DGXT_FOR_AXIS && c[1] >= p->axes) || (*c == DGXT_FOR_ACC && !p->reduce)) return false;
    if (*c >= DGXT_FOR_SWITCH && !p->level) return false;
    return (uint32_t)p->depth >= need;
}

/* the steps of the code from c on, whose value is the one entry left */
static bool make(make_t *p, const uint8_t *c, const uint8_t *end)
{
    for (uint32_t size; c < end; c += size) {
        bool ok = false;
        if (!sound(p, c, end, &size)) break;
        switch (*c) {
        case DGXT_FOR_SCALAR:
            ok = number(p, dgx_tcl_list_item(p->given, c[1]), c[1]);
            break;
        case DGXT_FOR_AXIS:
            ok = push(p, c[1] ? E_Y : E_X, false, 0);
            break;
        case DGXT_FOR_ACC:
            if (p->alone) ok = push(p, E_REG, p->flt, 0) && step(p, S_ACC, (uint32_t)(p->depth - 1), NONE);
            else if ((ok = push(p, E_CONST, false, 0))) p->stack[p->depth - 1].fold = F_ACC;
            break;
        case DGXT_FOR_INT8:
            ok = push(p, E_CONST, false, (int8_t)c[1]);
            break;
        case DGXT_FOR_INT:
        case DGXT_FOR_FLOAT:
            ok = push(p, E_CONST, *c == DGXT_FOR_FLOAT, i32_at(c + 1));
            break;
        case DGXT_FOR_ELEM:
        case DGXT_FOR_ELEM_ELSE:
            ok = make_elem(p, c[1], c[2], *c == DGXT_FOR_ELEM_ELSE);
            break;
        case DGXT_FOR_UNARY:
            ok = make_unary(p, c[1]);
            break;
        case DGXT_FOR_BINARY:
            ok = make_binary(p, c[1]);
            break;
        case DGXT_FOR_CALL:
            ok = make_call(p, c[1], c[2]);
            break;
        case DGXT_FOR_THEN:
        case DGXT_FOR_OTHER:
            ok = open_mask(p, *c == DGXT_FOR_OTHER);
            break;
        case DGXT_FOR_SWITCH:
            p->masks[p->level - 1].other = true;
            p->masks[p->level - 1].made  = false;
            ok                           = true;
            break;
        default:
            ok = make_choice(p, *c);
            break;
        }
        if (!ok) return false;
    }
    if (c == end && p->depth == 1 && !p->level) return true;
    dgx_tcl_errorf(p->call, "bad code of %s", p->name);
    return false;
}

/* the last value in register 0, as a float when flt is set */
static bool last_value(make_t *p, bool flt)
{
    const uint32_t r = reg(p, 0, flt);
    if (r == NONE) return false;
    if (!r) return true;
    step_t *s = step(p, S_SPLAT, 0, NONE);
    if (!s) return false;
    s->k = p->stack[0].k;
    return follow(p, s, P_K, &p->stack[0], p->stack[0].flt);
}

/* the last value of vector for, of the kind of the elements of the vector; *kind is how they are stored */
static bool finish(make_t *p, uint32_t *kind)
{
    entry_t   *e   = &p->stack[0];
    const bool flt = p->to->kind == DGX_TCL_VECTOR_FLOAT;
    *kind          = p->to->kind;
    if (*kind == DGX_TCL_VECTOR_RGB565 && e->load >= 0 && e->load == p->nsteps - 1) {
        step_t *s = &p->steps[e->load];
        if (s->kind == DGX_TCL_VECTOR_RGB565 && s->b == NONE) {
            const uint32_t c = (uint32_t)s->past;
            /* the bits as they are: nothing is worked out */
            s->kind = DGX_TCL_VECTOR_UINT16;
            s->past = dgx_rgb_to_16((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
            *kind   = DGX_TCL_VECTOR_UINT16;
        }
    }
    return last_value(p, flt || e->flt) && (flt || !e->flt || step(p, S_INT, 0, 0));
}

/*
 * The steps of vector reduce, whose value in register 0 the accumulator takes as *kind, a fold_t, says; acc is what it
 * starts with. It is a float from the start when the expression gives one, which is known when the steps are made: then
 * they are made again if a whole number was in them where a float is.
 */
static bool make_reduce(make_t *p, const uint8_t *c, const uint8_t *end, entry_t *acc, uint32_t *kind)
{
    for (p->flt = acc->flt;;) {
        p->nsteps = p->depth = p->deepest = p->nconsts = p->npatches = p->level = p->deepest_level = 0;
        p->whole = p->not_fold = false;
        if (!make(p, c, end)) {
            if (!p->not_fold) return false;
            p->alone = true;
            continue;
        }
        if (p->flt || !p->stack[0].flt) break;
        p->flt = true;
        if (!p->alone && !p->whole) break;
    }
    if (p->flt && !acc->flt) acc->k = bits_of_float((float)acc->k);
    entry_t *e = &p->stack[0];
    *kind      = e->fold;
    /* the expression is the accumulator itself, or has nothing of it */
    if (*kind == F_ACC) *kind = F_ADD;
    if (*kind == F_NONE) *kind = F_LAST;
    e->fold = F_NONE;
    return last_value(p, p->flt);
}

/* the elements that follow one another: those of a row, or all */
static uint32_t row_width(const dgx_tcl_vector_t *v)
{
    return v->height ? v->width : v->count;
}

#if DGXT_SIMD
/*
 * Whether the vector instructions make up for the time it takes to choose them. Where the most of the steps have none, as
 * a table read at an index, the others gain too little; and where there are floats, hardly any step has. own tells of the
 * steps for the numbers as they are: one that divides or shifts by a number it follows may have an instruction then.
 */
static inline bool simd_pays(const make_t *p, bool own)
{
    const uint32_t count = p->to->count, n = (uint32_t)p->nsteps;
    if (DGXT_SIMD_FROM && ((int64_t)((uint64_t)count * n) < DGXT_SIMD_FROM || row_width(p->to) < DGXT_SIMD_ROW)) return false;
    uint32_t have = 0;
    for (const step_t *s = p->steps, *const end = s + n; s < end; s++) {
        if (s->op >= S_FADD && s->op != S_SELECT) return false;
        if (own && (s->op == S_DIV || s->op == S_SHL || s->op == S_SHR)) have++;
        else if (s->op >= S_ADD) have += s->op == S_SELECT || s->op > S_BITS || !(DGXT_NO_SIMD >> (s->op - S_ADD) & 1);
        else if (s->op == S_SAME) have++;
        else have += (s->op == S_LOAD || s->op == S_ADD_LOAD) && s->kind <= DGX_TCL_VECTOR_FLOAT && s->kind != DGX_TCL_VECTOR_UINT16;
    }
    return !DGXT_SIMD_FROM || (2 * have >= n && (int64_t)((uint64_t)have * count) >= DGXT_SIMD_FROM);
}

/* whether steps for the numbers as they are may be faster than these, which follow some */
static inline bool is_slow(const make_t *p)
{
    bool moves = true; /* only which elements are read hangs on the numbers */
    for (int i = 0; i < p->npatches; i++)
        moves = moves && (p->patches[i].where == P_DX || p->patches[i].where == P_DY);
    return !moves && !p->alone && simd_pays(p, true);
}

/* the ends of a number the steps follow, as it lies in them */
static dgxt_ends_t ends_of(const make_t *p, const dgxt_patch_t *a)
{
    const dgxt_ends_t r  = dgxt_kept_ends(p->follow, a->value);
    const int64_t     lo = (a->negative ? -(int64_t)r.hi : r.lo) + (int64_t)a->add, hi = (a->negative ? -(int64_t)r.lo : r.hi) + (int64_t)a->add;
    /* out of 32 bits it wraps around, and the bits of a float are no number at all */
    if (a->flt || lo < INT32_MIN || hi > INT32_MAX) return (dgxt_ends_t){INT32_MIN, INT32_MAX};
    return (dgxt_ends_t){(int32_t)lo, (int32_t)hi};
}

/* the vector instructions for the steps; kind and sum are of dgxt_simd_t */
static NOINLINE void plan(make_t *p, dgxt_ready_t *r, int kind, bool sum)
{
    dgxt_ends_t patch_ends[NPATCH];
    for (int i = 0; i < p->npatches; i++)
        patch_ends[i] = ends_of(p, &p->patches[i]);
    /* the stack has done its work */
    dgxt_simd_t simd = {.steps       = p->steps,
                        .nsteps      = p->nsteps,
                        .consts      = p->consts,
                        .nconsts     = p->nconsts,
                        .first_const = r->consts,
                        .patches     = p->patches,
                        .patch_ends  = patch_ends,
                        .npatches    = p->npatches,
                        .x_last      = (int64_t)(p->axes > 1 ? p->to->width : p->to->count) - 1,
                        .y_last      = p->to->height ? p->to->height - 1 : 0,
                        .store       = kind,
                        .sum         = sum,
                        .ranges      = (dgxt_ends_t *)(void *)p->stack,
                        .nranges     = (int)(sizeof p->stack / (sizeof(dgxt_ends_t))),
                        .nregs       = r->nregs};
    r->bits          = (uint8_t)dgxt_simd_plan(&simd);
    r->sum           = simd.sum_of;
    p->nsteps        = simd.nsteps;
}
#endif

/* the numbers of the registers: those of the stack, of the masks, of the constants */
static void number_registers(make_t *p)
{
    const int masks = p->deepest, consts = masks + p->deepest_level;
    for (int s = 0; s < p->nsteps; s++) {
        uint8_t *const all[] = {&p->steps[s].d, &p->steps[s].a, &p->steps[s].b, &p->steps[s].m};
        for (int i = 0; i < 4; i++)
            if (*all[i] != NONE && *all[i] >= MASKS) *all[i] = (uint8_t)(*all[i] >= CONSTS ? consts + *all[i] - CONSTS : masks + *all[i] - MASKS);
    }
}

/*
 * Moves the steps that have nothing of the accumulator before the others, both in their order; *first is the first one of
 * the others, *more the registers this takes, *so_far the one of the accumulator and *last the one of the value. The steps
 * of the accumulator get registers of their own, and one of another step that they read is not written again. False with
 * the error set.
 */
static bool part_steps(make_t *p, int *first, int *more, uint8_t *so_far, uint8_t *last)
{
    enum
    {
        ALL = 256
    };
    const int places = p->deepest + p->deepest_level, own = places + p->nconsts;
    const int acc_at = own + places;
    int       next = acc_at + 1, nfree = 0;
    struct
    {
        uint8_t at[ALL];   /* where the value of a register is now */
        bool    kept[ALL]; /* a register that is not written again */
    }      *map  = calloc(1, sizeof *map);
    step_t *rest = malloc((size_t)p->nsteps * sizeof *rest);
    int     n    = 0;
    if (!map || !rest) {
        free(map);
        free(rest);
        dgx_tcl_errorf(p->call, "no memory for %s", p->name);
        return false;
    }
    for (int i = 0; i < own; i++)
        map->at[i] = (uint8_t)i;
    for (int i = 0; i < p->nsteps; i++) {
        step_t         s     = p->steps[i];
        uint8_t *const in[3] = {&s.a, &s.b, &s.m};
        bool           acc   = false;
        const uint8_t  to    = s.d;
        const bool     same  = s.op == S_GATHER; /* it reads the register it writes, too */
        if (s.op == S_ACC) {
            map->at[to] = (uint8_t)acc_at;
            continue;
        }
        /* m of a load is no register */
        const int inputs = s.op == S_DIV || s.op == S_MOD || s.op == S_SELECT ? 3 : 2;
        for (int k = 0; k < inputs; k++) {
            if (*in[k] == NONE) continue;
            *in[k] = map->at[*in[k]];
            acc    = acc || (*in[k] >= own && *in[k] <= acc_at);
        }
        s.d = map->at[to];
        if (same) acc = acc || (s.d >= own && s.d <= acc_at);
        if (acc) {
            if (same && !(s.d >= own && s.d <= acc_at)) {
                /* what is past the edge has the accumulator, and the places, found by the step before, have not: they go with it */
                rest[n]              = p->steps[--nfree];
                rest[n].d            = (uint8_t)(own + to);
                map->kept[rest[n].a] = true;
                if (rest[n].b != NONE) map->kept[rest[n].b] = true;
                n++;
            }
            for (int k = 0; k < inputs; k++)
                if (*in[k] != NONE) map->kept[*in[k]] = true;
            s.d       = (uint8_t)(own + to);
            rest[n++] = s;
        } else {
            if (!same && (map->kept[s.d] || s.d >= own)) {
                /* the one of the stack may still be free after that of the accumulator was there */
                s.d = !map->kept[to] ? to : (uint8_t)next++;
                if (next >= (int)NONE) {
                    free(map);
                    free(rest);
                    return too_long(p);
                }
            }
            p->steps[nfree++] = s;
        }
        map->at[to] = s.d;
    }
    memcpy(p->steps + nfree, rest, (size_t)n * sizeof *rest);
    p->nsteps = nfree + n;
    *first    = nfree;
    *more     = next - own;
    *so_far   = (uint8_t)acc_at;
    *last     = map->at[0];
    free(map);
    free(rest);
    return true;
}

/* what there is to know to run the steps made; how: dgxt_ready_t, slow: dgxt_kept_t. False with the error set. */
static bool settle(make_t *p, uint32_t how, dgxt_ready_t *r, bool *slow)
{
    int     first = p->nsteps, more = 0;
    uint8_t so_far = 0, last = 0;
    number_registers(p);
    if (p->alone && !part_steps(p, &first, &more, &so_far, &last)) return false;
    const int consts = p->deepest + p->deepest_level;
    *r               = (dgxt_ready_t){.first   = (uint16_t)first,
                                      .nregs   = (uint16_t)(consts + p->nconsts + more),
                                      .consts  = (uint8_t)consts,
                                      .nconsts = (uint8_t)p->nconsts,
                                      .how     = (uint8_t)how,
                                      .so_far  = so_far,
                                      .last    = last,
                                      .axes    = (uint8_t)p->axes,
                                      .reduce  = p->reduce,
                                      .alone   = p->alone,
                                      .flt     = p->flt};
    *slow            = false;
#if DGXT_SIMD
    const bool other = is_slow(p);
    if (!p->alone && simd_pays(p, false)) plan(p, r, p->reduce ? -1 : (int)how, p->reduce && !p->flt && (how == F_ADD || how == F_SUB));
    /* in lanes of 16 bits every step has its instruction, and nothing is faster */
    *slow = other && r->bits != 16;
#endif
    r->nsteps = (uint16_t)p->nsteps;
    /* the steps lie where they stay: their places for the tags */
    for (dgxt_patch_t *a = p->patches, *const end = a + p->npatches; a < end; a++) {
        if (a->where == P_CONST) continue;
        uint16_t i = 0;
        while (i < p->nsteps && p->steps[i].tag != a->at)
            i++;
        /* the vector instructions add up without the last product, whose k is that of the sum then */
        if (i == p->nsteps) a->where = P_SUM;
        a->at = i;
    }
    return true;
}

#if DGXT_SIMD && defined __riscv
#pragma GCC pop_options
#endif

/* ---- Running them -------------------------------------------------------- */

/* what the steps run with */
typedef struct
{
    dgx_tcl_call_t         *call;
    const dgx_tcl_vector_t *to;
    const dgxt_ready_t     *ready;
    step_t                 *steps;
    const int32_t          *consts;
    reg_t                  *regs;
} run_t;

/*
 * The registers in one block, which is given back: those of the stack, of the masks, of the constants, and those of steps
 * done one element at a time. placed: those the steps were placed for before. NULL with the error set.
 */
static void *registers(run_t *run, const void **placed)
{
    const dgxt_ready_t *const r     = run->ready;
    void *const               block = malloc((size_t)r->nregs * sizeof(reg_t) + 15);
    if (!block) {
        dgx_tcl_errorf(run->call, "no memory for %s", r->reduce ? "vector reduce" : "vector for");
        return NULL;
    }
    /* the vector instructions take 16 bytes at a multiple of 16 */
    run->regs           = (reg_t *)(((uintptr_t)block + 15) & ~(uintptr_t)15);
    reg_t *const consts = run->regs + r->consts;
#if DGXT_SIMD
    if (r->bits && *placed != run->regs) dgxt_simd_place(run->steps, run->steps + r->nsteps, run->regs), *placed = run->regs;
    if (r->bits == 16) {
        for (int c = 0; c < r->nconsts; c++)
            dgxt_simd_constant(&consts[c], run->consts[c]);
        return block;
    }
#else
    (void)placed;
#endif
    const uint32_t width = row_width(run->to);
    const int      lanes = width < LANES ? ((int)width + 3) & ~3 : LANES;
    for (int c = 0; c < r->nconsts; c++)
        for (int i = 0; i < lanes; i++)
            consts[c].i[i] = run->consts[c];
    return block;
}

static at_t portion(const run_t *run, uint32_t x, uint32_t y)
{
    const uint32_t width = row_width(run->to);
    /* the one variable of a vector with rows counts all elements */
    return (at_t){.x = (int32_t)(run->ready->axes > 1 ? x : y * width + x), .y = (int32_t)y, .n = width - x < LANES ? (int)(width - x) : LANES};
}

/* false when a divisor is 0 */
static bool run_for(run_t *run)
{
    const dgx_tcl_vector_t *to    = run->to;
    const uint32_t          width = row_width(to), rows = to->height ? to->height : 1, kind = run->ready->how;
    const size_t            size  = dgx_tcl_vector_element(to->kind);
    const bool              small = dgxt_vector_small(kind);
    const step_t *const     end   = run->steps + run->ready->nsteps;
    const int               bits  = run->ready->bits;
    for (uint32_t y = 0; y < rows; y++) {
        uint8_t *d = (uint8_t *)to->data + (size_t)y * to->stride * size;
#if DGXT_SIMD
        if (bits) dgxt_simd_row(run->steps, end, (int32_t)y);
#endif
        for (uint32_t x = 0; x < width; x += LANES) {
            const at_t at = portion(run, x, y);
            if (!run_steps(run->steps, end, run->regs, &at, bits)) return false;
#if DGXT_SIMD
            if (bits && dgxt_simd_store(run->regs, d + x * size, kind, at.n, bits)) continue;
#endif
            if (small) dgxt_vector_small_store(run->regs->i, to, (size_t)y * to->stride + x, at.n);
            else dgxt_vector_store(run->regs, d + x * size, kind, at.n);
        }
    }
    return true;
}

/* the accumulator after the n values of register 0 */
static int32_t take(const run_t *run, int32_t acc, int n)
{
    const fold_t how = (fold_t)run->ready->how;
    const bool   flt = run->ready->flt;
#if DGXT_SIMD
    if (run->ready->bits == 16) {
        if (how == F_ADD) return (int32_t)((uint32_t)acc + (uint32_t)dgxt_simd_sum(&run->ready->sum, run->regs, n));
        if (how == F_SUB) return (int32_t)((uint32_t)acc - (uint32_t)dgxt_simd_sum(&run->ready->sum, run->regs, n));
        if (!flt && (how == F_MIN || how == F_MAX)) {
            const int32_t e = dgxt_simd_edge(run->regs, n, how == F_MAX);
            return (how == F_MAX ? e > acc : e < acc) ? e : acc;
        }
        reg_t wide;
        dgxt_simd_widen(&wide, run->regs);
        return fold(how, flt, acc, &wide, n);
    }
#endif
    return fold(how, flt, acc, run->regs, n);
}

/* *acc is the accumulator before and after; false when a divisor is 0 */
static bool run_reduce(run_t *run, int32_t *acc)
{
    const dgxt_ready_t *const r     = run->ready;
    const uint32_t            width = row_width(run->to), rows = run->to->height ? run->to->height : 1;
    const step_t *const end = run->steps + r->nsteps, *const lanes = r->alone ? run->steps + r->first : end;
    for (uint32_t y = 0; y < rows; y++) {
#if DGXT_SIMD
        if (r->bits) dgxt_simd_row(run->steps, lanes, (int32_t)y);
#endif
        for (uint32_t x = 0; x < width; x += LANES) {
            const at_t at = portion(run, x, y);
            if (!run_steps(run->steps, lanes, run->regs, &at, r->bits)) return false;
            if (!r->alone) *acc = take(run, *acc, at.n);
            else if (!run_lanes(lanes, end, run->regs, &at, r->so_far, r->last, acc)) return false;
        }
    }
    return true;
}

/* runs steps, those of an entry when placed is of one; acc is NULL for vector for */
static dgx_tcl_status_t run_ready(dgx_tcl_call_t *call, const dgx_tcl_vector_t *to, const dgxt_ready_t *ready, step_t *steps, const int32_t *consts,
                                  const void **placed, int32_t *acc)
{
    run_t       run   = {.call = call, .to = to, .ready = ready, .steps = steps, .consts = consts};
    void *const block = registers(&run, placed);
    if (!block) return DGX_TCL_ERROR;
    const bool ok = acc ? run_reduce(&run, acc) : run_for(&run);
    free(block);
    return ok ? DGX_TCL_OK : dgx_tcl_error(call, DGX_TCL_LIT("divide by zero"));
}

/* ---- The commands -------------------------------------------------------- */

/* the code of a call after its first two bytes, *axes the second one, and the values it reads; false with the error set */
static bool begin(dgx_tcl_call_t *call, const dgx_tcl_vector_t *v, dgx_tcl_value_t names, dgx_tcl_value_t expression, bool reduce,
                  dgx_tcl_str_t *code, uint32_t *axes, dgx_tcl_list_t *given)
{
    if (dgx_tcl_value_str(call, expression, code) != DGX_TCL_OK) return false;
    if (code->len < 2 || (uint8_t)code->text[0] != (reduce ? DGXT_REDUCE_CODE : DGXT_FOR_CODE)) {
        dgx_tcl_errorf(call, "the names and the expression of %s must be written in the call itself", reduce ? "vector reduce" : "vector for");
        return false;
    }
    if (!reduce && !dgxt_vector_writable(call, v)) return false;
    *axes = (uint8_t)code->text[1];
    if (*axes > 1 && !v->height) {
        dgx_tcl_errorf(call, "two %s need a vector of rows, {width height}", reduce ? "indices" : "variables");
        return false;
    }
    code->text += 2;
    code->len -= 2;
    return dgx_tcl_value_list(call, names, given) == DGX_TCL_OK;
}

/*
 * Makes the steps for the call that p tells of, *how as dgxt_ready_t has it: to follow the numbers that change when follow
 * is set. start, acc and flt as in make_and_run(). False with the error set.
 */
static bool make_steps(make_t *p, const uint8_t *c, const uint8_t *end, const dgxt_kept_t *follow, const dgx_tcl_value_t *start, uint32_t *how,
                       int32_t *acc, bool *flt)
{
    p->steps  = p->first;
    p->room   = FIRST;
    p->follow = follow;
    *how      = 0;
    if (!start) return make(p, c, end) && finish(p, how);
    if (!number(p, *start, -1)) return false;
    /* the start is read as the numbers of the expression are */
    entry_t    from = p->stack[0];
    const bool made = make_reduce(p, c, end, &from, how);
    *acc            = from.k;
    *flt            = p->flt;
    return made;
}

/*
 * Makes the steps and runs them, for a call that has none kept; kept is its entry, or NULL. start is what the accumulator
 * begins with and acc where it goes, *flt whether that is a float; NULL for vector for.
 */
static NOINLINE dgx_tcl_status_t make_and_run(dgx_tcl_call_t *call, dgx_tcl_vector_t *v, const dgx_tcl_str_t *code, uint32_t axes,
                                              dgx_tcl_list_t given, dgxt_kept_t *kept, const dgx_tcl_value_t *start, int32_t *acc, bool *flt)
{
    const char *const    name = start ? "vector reduce" : "vector for";
    const uint8_t *const c = (const uint8_t *)code->text, *const end = c + code->len;
    make_t *p = malloc(sizeof *p + FIRST * sizeof *p->first);
    if (!p) return dgx_tcl_errorf(call, "no memory for %s", name);
    dgx_tcl_status_t st = DGX_TCL_ERROR;
    dgxt_ready_t     ready;
    uint32_t         how;
    bool             made, slow = false, keep = kept && kept->again;
    for (const dgxt_kept_t *follow = kept && kept->follows ? kept : NULL;; follow = NULL) {
        memset(p, 0, offsetof(make_t, masks));
        p->call   = call;
        p->name   = name;
        p->to     = v;
        p->axes   = axes;
        p->given  = given;
        p->reduce = start != NULL;
        made      = make_steps(p, c, end, follow, start, &how, acc, flt) && settle(p, how, &ready, &slow);
        if (!follow) break;
        if (made) {
            keep = true;
            break;
        }
        /* once more for the numbers as they are, which tells of an error, too, if there is one */
        free(p->more);
        dgx_tcl_return_str(call, "", 0);
        kept->fixed = true;
    }
    if (made) {
        const void *placed = NULL;
        if (keep && (kept = dgxt_kept_put(call->tcl, kept, &ready, p->steps, p->consts, p->patches, p->npatches, slow))) {
            free(p->more);
            free(p);
            return run_ready(call, v, &kept->ready, kept->steps, kept->consts, &kept->placed, acc);
        }
        st = run_ready(call, v, &ready, p->steps, p->consts, &placed, acc);
    }
    free(p->more);
    free(p);
    return st;
}

/* names and expression as the compiler gives them: the values its code reads, and the code */
dgx_tcl_status_t dgx_tcl_vector_for(dgx_tcl_call_t *call, dgx_tcl_vector_t *v, dgx_tcl_value_t names, dgx_tcl_value_t expression)
{
    dgx_tcl_str_t  code;
    dgx_tcl_list_t given;
    uint32_t       axes;
    if (!begin(call, v, names, expression, false, &code, &axes, &given)) return DGX_TCL_ERROR;
    dgxt_kept_t *k = dgxt_kept_find(call, v, &code, given, false);
    if (k && k->steps) return run_ready(call, v, &k->ready, k->steps, k->consts, &k->placed, NULL);
    return make_and_run(call, v, &code, axes, given, k, NULL, NULL, NULL);
}

dgx_tcl_status_t dgx_tcl_vector_reduce(dgx_tcl_call_t *call, dgx_tcl_vector_t *v, dgx_tcl_value_t names, dgx_tcl_value_t start,
                                       dgx_tcl_value_t expression)
{
    dgx_tcl_str_t    code;
    dgx_tcl_list_t   given;
    dgxt_num_t       num;
    uint32_t         axes;
    int32_t          acc = 0;
    dgx_tcl_status_t st;
    if (!begin(call, v, names, expression, true, &code, &axes, &given)) return DGX_TCL_ERROR;
    const dgxt_num_kind_t from = dgxt_num_of(start, &num);
    bool                  flt  = from == DGXT_NUM_FLOAT;
    dgxt_kept_t          *k    = flt || from == DGXT_NUM_INT ? dgxt_kept_find(call, v, &code, given, flt) : NULL;
    if (k && k->steps) {
        acc = flt ? bits_of_float(num.f) : k->ready.flt ? bits_of_float((float)num.i) : num.i;
        flt = k->ready.flt;
        st  = run_ready(call, v, &k->ready, k->steps, k->consts, &k->placed, &acc);
    } else {
        st = make_and_run(call, v, &code, axes, given, k, &start, &acc, &flt);
    }
    if (st != DGX_TCL_OK) return st;
    float f;
    memcpy(&f, &acc, sizeof f);
    return flt ? dgx_tcl_return_float(call, f) : dgx_tcl_return_int(call, acc);
}

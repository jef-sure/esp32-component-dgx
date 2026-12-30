/*
 * vector_simd.c
 *
 *  The steps of vector for and vector reduce by the vector instructions of the chip, which vector_pie.S holds: 8 lanes of
 *  16 bits at a time, or 4 of 32.
 *
 *  The value of an expression is the same as by the loops of vector_for.c, where a sum that does not fit wraps around.
 *  The instructions do otherwise, so they are taken only where it is known beforehand that all fits: the elements of a
 *  vector have the ends of their type, and from these come the ends of each number of the expression. Four elements of
 *  uint8 added are 0 to 1020, for which 16 bits do. Floats have no such instructions.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "vector_steps.h"

#if DGXT_SIMD

#include <string.h>

dgxt_kernel_t dgxt_v_and, dgxt_v_or, dgxt_v_xor, dgxt_v_not, dgxt_v_mul16, dgxt_v_mul16_k, dgxt_v_mul32, dgxt_v_mul32_k, dgxt_v_shr32_k,
    dgxt_v_shl32_k;
#define BOTH(name)   dgxt_v_##name##16, dgxt_v_##name##32
#define BOTH_K(name) dgxt_v_##name##16_k, dgxt_v_##name##32_k
dgxt_kernel_t BOTH(add), BOTH(sub), BOTH(min), BOTH(max), BOTH(lt), BOTH(le), BOTH(eq), BOTH(ne), BOTH(select), BOTH(neg), BOTH(abs), BOTH(truth),
    BOTH(false), BOTH(splat), BOTH_K(add), BOTH_K(min), BOTH_K(max), BOTH_K(and), BOTH_K(or);
dgxt_kernel_t dgxt_v_load16_u8, dgxt_v_load16_s8, dgxt_v_load32_u8, dgxt_v_load32_s8, dgxt_v_load32_s16, dgxt_v_copy, dgxt_v_add_load16_u8,
    dgxt_v_add_load16_s8, dgxt_v_add_load32_u8, dgxt_v_add_load32_s8, dgxt_v_add_load32_s16;
dgxt_kernel_t dgxt_v_store16_8, dgxt_v_store32_16, dgxt_v_store32_8, dgxt_v_dot16, dgxt_v_sum16, dgxt_v_least16, dgxt_v_greatest16;

/* of 16 and of 32 bits; none for the steps that are not here, and of these some have more to ask, see plan_step() */
static dgxt_kernel_t *const kernels[][2] = {
    [S_SAME]   = {BOTH(splat)},
    [S_ADD]    = {BOTH(add)},
    [S_SUB]    = {BOTH(sub)},
    [S_MUL]    = {dgxt_v_mul16, dgxt_v_mul32},
    [S_AND]    = {dgxt_v_and, dgxt_v_and},
    [S_OR]     = {dgxt_v_or, dgxt_v_or},
    [S_XOR]    = {dgxt_v_xor, dgxt_v_xor},
    [S_MIN]    = {BOTH(min)},
    [S_MAX]    = {BOTH(max)},
    [S_LT]     = {BOTH(lt)},
    [S_LE]     = {BOTH(le)},
    [S_EQ]     = {BOTH(eq)},
    [S_NE]     = {BOTH(ne)},
    [S_ADD_K]  = {BOTH_K(add)},
    [S_MUL_K]  = {dgxt_v_mul16_k, dgxt_v_mul32_k},
    [S_DIV_K]  = {dgxt_v_mul16_k, NULL},
    [S_SHL_K]  = {dgxt_v_mul16_k, dgxt_v_shl32_k},
    [S_SHR_K]  = {dgxt_v_mul16_k, dgxt_v_shr32_k},
    [S_AND_K]  = {BOTH_K(and)},
    [S_OR_K]   = {BOTH_K(or)},
    [S_MIN_K]  = {BOTH_K(min)},
    [S_MAX_K]  = {BOTH_K(max)},
    [S_NEG]    = {BOTH(neg)},
    [S_NOT]    = {dgxt_v_not, dgxt_v_not},
    [S_ABS]    = {BOTH(abs)},
    [S_TRUTH]  = {BOTH(truth)},
    [S_FALSE]  = {BOTH(false)},
    [S_SELECT] = {BOTH(select)},
};

/*
 * This is done once for a call, and most often read from the flash anew: the shorter it is, the sooner it is done.
 */
#pragma GCC push_options
#pragma GCC optimize("Os")

/* ---- What a number of the expression may be ------------------------------ */

static const dgxt_ends_t any = {INT32_MIN, INT32_MAX};

static dgxt_ends_t of_kind(uint32_t kind)
{
    switch (kind) {
    case DGX_TCL_VECTOR_INT8:
        return (dgxt_ends_t){INT8_MIN, INT8_MAX};
    case DGX_TCL_VECTOR_UINT8:
        return (dgxt_ends_t){0, UINT8_MAX};
    case DGX_TCL_VECTOR_INT16:
        return (dgxt_ends_t){INT16_MIN, INT16_MAX};
    case DGX_TCL_VECTOR_UINT1:
        return (dgxt_ends_t){0, 1};
    case DGX_TCL_VECTOR_UINT4:
        return (dgxt_ends_t){0, 15};
    case DGX_TCL_VECTOR_UINT16:
        return (dgxt_ends_t){0, UINT16_MAX};
    case DGX_TCL_VECTOR_RGB565:
    case DGX_TCL_VECTOR_RGB888:
        return (dgxt_ends_t){0, 0xFFFFFF};
    default:
        return any;
    }
}

static dgxt_ends_t either(dgxt_ends_t a, dgxt_ends_t b)
{
    return (dgxt_ends_t){a.lo < b.lo ? a.lo : b.lo, a.hi > b.hi ? a.hi : b.hi};
}

static bool in16(dgxt_ends_t r)
{
    return r.lo >= INT16_MIN && r.hi <= INT16_MAX;
}

/* the ends of a sum or of a product; false when some of it does not fit in 32 bits, and any number may come out */
static bool ends(dgxt_ends_t *r, int64_t lo, int64_t hi)
{
    if (lo < INT32_MIN || hi > INT32_MAX) {
        *r = any;
        return false;
    }
    *r = (dgxt_ends_t){(int32_t)lo, (int32_t)hi};
    return true;
}

static bool product(dgxt_ends_t *r, dgxt_ends_t a, dgxt_ends_t b)
{
    const int64_t c[4] = {(int64_t)a.lo * b.lo, (int64_t)a.lo * b.hi, (int64_t)a.hi * b.lo, (int64_t)a.hi * b.hi};
    int64_t       lo = c[0], hi = c[0];
    for (int i = 1; i < 4; i++) {
        if (c[i] < lo) lo = c[i];
        if (c[i] > hi) hi = c[i];
    }
    return ends(r, lo, hi);
}

/* of &, | and ^: no more bits than those of the operands */
static dgxt_ends_t bits_of(op_t op, dgxt_ends_t a, dgxt_ends_t b)
{
    const dgxt_ends_t r = either(a, b);
    if (op == S_AND && (a.lo >= 0 || b.lo >= 0)) return (dgxt_ends_t){0, a.lo < 0 ? b.hi : b.lo < 0 ? a.hi : a.hi < b.hi ? a.hi : b.hi};
    const uint32_t most = (uint32_t)(r.hi < 0 ? ~r.hi : r.hi) | (uint32_t)(r.lo < 0 ? ~r.lo : r.lo);
    const int32_t  ones = most ? (int32_t)(UINT32_MAX >> __builtin_clz(most)) : 0;
    return (dgxt_ends_t){r.lo < 0 ? ~ones : 0, ones};
}

/*
 * a / k, a from 0 to hi, as a * *m >> *shift: m is 2^shift / k with 1 more in its last bit, and the quotient is right as
 * long as that much, a times over, makes no whole one.
 */
static bool as_product(int32_t hi, int32_t k, int32_t *m, int32_t *shift)
{
    int s = 0;
    if (k < 2) return false;
    while (s < 30 && ((int64_t)1 << (s + 1)) / k + 1 <= INT16_MAX)
        s++;
    const int64_t one = (int64_t)1 << s, by = one / k + 1;
    if (hi * (by * k - one) >= one) return false;
    *m     = (int32_t)by;
    *shift = s;
    return true;
}

/* ---- The choice ---------------------------------------------------------- */

static dgxt_kernel_t *load_kernel(uint32_t kind, bool add, int bits)
{
    static dgxt_kernel_t *const loads[][2][2] = {
        /* of 16 and of 32 bits; the second of each adds, but for the elements whose range leaves no room for a sum */
        [DGX_TCL_VECTOR_INT8]  = {{dgxt_v_load16_s8, dgxt_v_add_load16_s8}, {dgxt_v_load32_s8, dgxt_v_add_load32_s8}  },
        [DGX_TCL_VECTOR_UINT8] = {{dgxt_v_load16_u8, dgxt_v_add_load16_u8}, {dgxt_v_load32_u8, dgxt_v_add_load32_u8}  },
        [DGX_TCL_VECTOR_INT16] = {{dgxt_v_copy, NULL},                      {dgxt_v_load32_s16, dgxt_v_add_load32_s16}},
        [DGX_TCL_VECTOR_INT32] = {{NULL, NULL},                             {dgxt_v_copy, NULL}                       },
        [DGX_TCL_VECTOR_FLOAT] = {{NULL, NULL},                             {dgxt_v_copy, NULL}                       },
    };
    return kind < sizeof loads / sizeof *loads ? loads[kind][bits == 32][add] : NULL;
}

/* the range of the second operand of step s: of a register, or of k */
static dgxt_ends_t second(const dgxt_simd_t *p, const step_t *s)
{
    if (s->b != NONE) return p->ranges[s->b];
    return s->tag ? p->patch_ends[s->tag - 1] : (dgxt_ends_t){s->k, s->k};
}

/*
 * The range of what step s leaves in its register, and its instructions for lanes of 32 bits: none when its number may
 * not fit in these and wraps around.
 */
static void plan_step(const dgxt_simd_t *p, step_t *s)
{
    dgxt_ends_t *const r = p->ranges, *const d = &r[s->d];
    const dgxt_ends_t a = s->a != NONE ? r[s->a] : any, b = second(p, s);
    bool              fits = true;
    s->vec                 = s->op < sizeof kernels / sizeof *kernels ? kernels[s->op][1] : NULL;
    s->shift               = 0;
    switch ((op_t)s->op) {
    case S_SPLAT:
        *d = b;
        break;
    case S_X:
        fits = ends(d, b.lo, p->x_last + b.hi);
        break;
    case S_Y:
        fits = ends(d, b.lo, p->y_last + b.hi);
        break;
    case S_LOAD:
    case S_ADD_LOAD: {
        const dgxt_ends_t e = either(of_kind(s->kind), s->b != NONE ? r[s->b] : (dgxt_ends_t){s->past, s->past});
        s->vec              = load_kernel(s->kind, s->op == S_ADD_LOAD, 32);
        if (s->op == S_LOAD) *d = e;
        else fits = ends(d, (int64_t)d->lo + e.lo, (int64_t)d->hi + e.hi);
        break;
    }
    case S_SAME:
    case S_GATHER:
        *d = either(of_kind(s->kind), s->b != NONE ? r[s->b] : (dgxt_ends_t){s->past, s->past});
        break;
    case S_ADD:
    case S_ADD_K:
        fits = ends(d, (int64_t)a.lo + b.lo, (int64_t)a.hi + b.hi);
        break;
    case S_SUB:
        fits = ends(d, (int64_t)a.lo - b.hi, (int64_t)a.hi - b.lo);
        break;
    case S_MUL:
    case S_MUL_K:
        /* the instructions multiply 16 bits by 16 */
        if (!in16(a) || !in16(b)) s->vec = NULL;
        fits = product(d, a, b);
        break;
    case S_DIV_K:
        if (s->k > 0) *d = (dgxt_ends_t){a.lo / s->k - (a.lo < 0), a.hi / s->k};
        else *d = any;
        break;
    case S_MOD_K:
        *d = s->k > 0 ? (dgxt_ends_t){0, s->k - 1} : (dgxt_ends_t){s->k + (s->k < 0), 0};
        break;
    case S_SHL_K: {
        const int64_t one = (int64_t)1 << s->k;
        fits              = ends(d, a.lo * one, a.hi * one);
        s->shift          = s->k;
        if (a.lo < 0) s->vec = NULL;
        break;
    }
    case S_SHR_K:
        s->shift = s->k;
        *d       = (dgxt_ends_t){a.lo >> s->k, a.hi >> s->k};
        break;
    case S_AND:
    case S_AND_K:
        *d = bits_of(S_AND, a, b);
        break;
    case S_OR:
    case S_OR_K:
    case S_XOR:
        *d = bits_of(S_OR, a, b);
        break;
    case S_MIN:
    case S_MIN_K:
        *d = (dgxt_ends_t){a.lo < b.lo ? a.lo : b.lo, a.hi < b.hi ? a.hi : b.hi};
        break;
    case S_MAX:
    case S_MAX_K:
        *d = (dgxt_ends_t){a.lo > b.lo ? a.lo : b.lo, a.hi > b.hi ? a.hi : b.hi};
        break;
    case S_NEG:
        fits = ends(d, -(int64_t)a.hi, -(int64_t)a.lo);
        break;
    case S_NOT:
        *d = (dgxt_ends_t){~a.hi, ~a.lo};
        break;
    case S_ABS: {
        const int64_t lo = a.lo < 0 ? -(int64_t)a.lo : a.lo, hi = a.hi < 0 ? -(int64_t)a.hi : a.hi;
        fits = ends(d, a.lo <= 0 && a.hi >= 0 ? 0 : lo < hi ? lo : hi, lo > hi ? lo : hi);
        break;
    }
    case S_LT:
    case S_LE:
    case S_EQ:
    case S_NE:
    case S_TRUTH:
    case S_FALSE:
    case S_FLT:
    case S_FLE:
    case S_FEQ:
    case S_FNE:
    case S_FTRUTH:
    case S_FFALSE:
        *d = (dgxt_ends_t){0, 1};
        break;
    case S_BITS:
        *d = (dgxt_ends_t){0, 32};
        break;
    case S_SELECT:
        *d = either(a, r[s->b]);
        break;
    default:
        *d = any;
    }
    if (!fits) s->vec = NULL;
}

static bool multiplies(const step_t *s)
{
    return s->op == S_MUL || s->op == S_MUL_K || s->op == S_SHL_K;
}

/*
 * Whether lanes of 16 bits do for step s, whose operands have the ranges a and b, and whose own is in its register by
 * now. next is the step after it, NULL for the last one; *joined tells that the step before it is a product this one
 * shifts, and is set for the next one. A product may have 32 bits when it is shifted into 16, or only added up.
 */
static bool does_16(const dgxt_simd_t *p, step_t *s, dgxt_ends_t a, dgxt_ends_t b, const step_t *next, bool *joined)
{
    const bool fits = in16(p->ranges[s->d]), shifted = *joined;
    *joined = false;
    switch ((op_t)s->op) {
    case S_SPLAT:
    case S_X:
    case S_Y:
    case S_SAME:
        return fits;
    case S_LOAD:
    case S_ADD_LOAD:
        return fits && load_kernel(s->kind, s->op == S_ADD_LOAD, 16);
    case S_SHL_K:
    case S_MUL_K:
    case S_MUL:
        if (!in16(a) || (s->op == S_SHL_K ? s->k > 14 : !in16(b))) return false;
        if (fits) return true;
        if (!next) return p->sum;
        return *joined = next->op == S_SHR_K && next->a == s->d && next->d == s->d;
    case S_SHR_K:
        return fits && (shifted || in16(a));
    case S_DIV_K:
        return fits && a.lo >= 0 && as_product(a.hi, s->k, &s->past, &s->shift);
    case S_ADD_K:
    case S_AND_K:
    case S_OR_K:
    case S_MIN_K:
    case S_MAX_K:
        return fits && in16(a) && in16(b);
    default:
        return fits && s->op < sizeof kernels / sizeof *kernels && kernels[s->op][0] && in16(a) && (s->b == NONE || in16(b)) &&
               (s->op != S_SELECT || in16(p->ranges[s->m]));
    }
}

/* the instructions of 16 bits for all steps, which does_16() found to do */
static void take_16(dgxt_simd_t *p)
{
    int n = 0;
    for (int i = 0; i < p->nsteps; i++) {
        step_t s = p->steps[i];
        if (s.op == S_SHL_K) s.op = S_MUL_K, s.k = 1 << s.k;
        if (p->sum && i == p->nsteps - 1 && multiplies(&s)) {
            p->sum_of.a = s.a, p->sum_of.b = s.b;
            if (s.op == S_MUL_K) p->sum_of.k = s.k;
            break;
        }
        s.vec = s.op == S_X                          ? dgxt_v_add16_k
              : s.op == S_SPLAT || s.op == S_Y       ? dgxt_v_splat16
              : s.op == S_LOAD || s.op == S_ADD_LOAD ? load_kernel(s.kind, s.op == S_ADD_LOAD, 16)
                                                     : kernels[s.op][0];
        if (multiplies(&s)) {
            s.shift = 0;
            if (s.joined) s.shift = p->steps[++i].k;
        } else if (s.op == S_SHR_K) {
            s.shift = s.k > 15 ? 15 : s.k;
            s.k     = 1;
        } else if (s.op == S_DIV_K) s.k = s.past;
        p->steps[n++] = s;
    }
    p->nsteps = n;
}

_Static_assert(S_BITS - S_ADD < 32, "DGXT_NO_SIMD has no bit for every step it names");

int dgxt_simd_plan(dgxt_simd_t *p)
{
    bool narrow = p->store <= (int)DGX_TCL_VECTOR_INT32, joined = false;
    p->sum_of = (dgxt_sum_t){.a = 0, .b = NONE, .k = 1};
    for (int i = 0; i < p->nsteps; i++)
        p->steps[i].vec = NULL;
    if (p->nregs > p->nranges) return 32;
    for (int i = 0; i < p->nregs; i++)
        p->ranges[i] = any;
    for (int i = 0; i < p->nconsts; i++)
        p->ranges[p->first_const + i] = (dgxt_ends_t){p->consts[i], p->consts[i]};
    for (int i = 0; i < p->npatches; i++)
        if (p->patches[i].where == P_CONST) p->ranges[p->first_const + p->patches[i].at] = p->patch_ends[i];
    for (int i = 0; i < p->nsteps; i++) {
        step_t *const     s = &p->steps[i];
        const dgxt_ends_t a = s->a != NONE ? p->ranges[s->a] : any, b = second(p, s);
        plan_step(p, s);
        narrow    = narrow && does_16(p, s, a, b, i + 1 < p->nsteps ? s + 1 : NULL, &joined);
        s->joined = joined;
    }
    if (!narrow) return 32;
    take_16(p);
    return 16;
}

#pragma GCC pop_options

/* ---- Running ------------------------------------------------------------ */

#define ALIGNED __attribute__((aligned(16)))

static int16_t *lanes_16(const reg_t *r)
{
    return (int16_t *)(void *)r;
}

/* the vectors of 16 bytes that hold n lanes */
static int vectors(int n, int bits)
{
    return (n * bits + 127) / 128;
}

/* a load whose portion lies past the edge for a part, or ends where the vector does */
static __attribute__((noinline)) void load_some(const step_t *s, const at_t *at, int bits)
{
    const bool   add  = s->op == S_ADD_LOAD;
    const int    size = (int)dgxt_element_size(s->v->kind), blocks = (at->n * size + 15) / 16;
    int          from, to;
    const size_t place = dgxt_load_from(s, at, &from, &to);
    if (from < to) {
        /* the instructions read by 16 bytes, which past the elements may be no memory */
        uint8_t ALIGNED some[LANES * 4];
        if (add) memset(some, 0, (size_t)blocks * 16);
        memcpy(some + from * size, (const uint8_t *)s->v->data + place * (size_t)size, (size_t)((to - from) * size));
        s->vec(s->to, some, NULL, blocks, 0);
    }
    if (add) return;
    for (int i = 0; i < at->n; i++) {
        if (i == from && to > from) i = to;
        if (i == at->n) break;
        if (bits == 16) ((int16_t *)s->to)[i] = s->y ? ((const int16_t *)s->y)[i] : (int16_t)s->past;
        else ((int32_t *)s->to)[i] = s->y ? ((const int32_t *)s->y)[i] : s->past;
    }
}

/* S_LOAD and S_ADD_LOAD, as load() of vector_for.c */
static inline void load(const step_t *s, const at_t *at, int bits)
{
    const uint32_t       x = (uint32_t)at->x + (uint32_t)s->dx, n = (uint32_t)at->n, size = s->shift;
    const uint8_t *const data   = s->row + (uintptr_t)(at->x * (int32_t)size);
    const uint32_t       blocks = (n * size + 15) / 16;
    if (x >= s->length || n > s->length - x || (n < LANES && blocks * 16 > (uintptr_t)s->x - (uintptr_t)data)) load_some(s, at, bits);
    else s->vec(s->to, data, NULL, (int)blocks, 0);
}

void dgxt_simd_row(step_t *s, const step_t *end, int32_t y)
{
    for (; s < end; s++) {
        if (!s->vec) continue;
        if (s->op == S_SAME) s->length = dgxt_same_at(s, y, &s->k_row);
        if (s->op != S_LOAD && s->op != S_ADD_LOAD) continue;
        const dgx_tcl_vector_t *v    = s->v;
        const bool              rows = v->height && s->m != NONE;
        const uint32_t          at   = (uint32_t)(s->by_y ? y : 0) + (uint32_t)s->dy;
        s->length                    = at >= (rows ? v->height : 1u) ? 0 : rows ? v->width : v->count;
        if (s->length) s->row = (const uint8_t *)v->data + (int32_t)((at * v->stride + (uint32_t)s->dx) * (uint32_t)s->shift);
    }
}

void dgxt_simd_place(step_t *s, const step_t *end, reg_t *regs)
{
#define EIGHT(i) i, i + 1, i + 2, i + 3, i + 4, i + 5, i + 6, i + 7
    static const int16_t ALIGNED count[LANES] = {EIGHT(0), EIGHT(8), EIGHT(16), EIGHT(24), EIGHT(32), EIGHT(40), EIGHT(48), EIGHT(56)};
#undef EIGHT
    for (; s < end; s++) {
        const bool load = s->op == S_LOAD || s->op == S_ADD_LOAD;
        s->to           = &regs[s->d];
        s->x            = s->op == S_X ? (const void *)count : s->a == NONE ? NULL : &regs[s->a];
        s->y            = s->b != NONE ? (const void *)&regs[s->b] : load ? NULL : s->op == S_SAME ? &s->past : &s->k;
        s->more         = s->op == S_SELECT ? (uintptr_t)&regs[s->m] : (uintptr_t)s->shift;
        if (!load || !s->vec) continue;
        /* the size of an element, and where the last one ends */
        s->shift = (int32_t)dgxt_element_size(s->v->kind);
        s->x     = (const uint8_t *)s->v->data + (dgxt_vector_place(s->v, s->v->count - 1) + 1) * (size_t)s->shift;
    }
}

const step_t *dgxt_simd_steps(const step_t *s, const step_t *end, const at_t *at, int bits)
{
    const int n = vectors(at->n, bits);
    for (; s < end && s->vec; s++) {
        if (s->op > S_ADD_LOAD) {
            s->vec(s->to, s->x, s->y, n, s->more);
        } else if (s->op >= S_LOAD) {
            load(s, at, bits);
        } else if (s->op == S_SAME) {
            if (s->length || s->b == NONE) s->vec(s->to, NULL, s->length ? &s->k_row : s->y, n, 0);
            else dgxt_v_copy(s->to, s->y, NULL, n, 0);
        } else {
            const int32_t k = (int32_t)((uint32_t)s->k + (uint32_t)(s->op == S_X ? at->x : s->op == S_Y ? at->y : 0));
            s->vec(s->to, s->x, &k, n, 0);
        }
    }
    return s;
}

bool dgxt_simd_store(const reg_t *r, void *data, uint32_t kind, int n, int bits)
{
    dgxt_kernel_t *store;
    int            size = 1;
    switch (kind) {
    case DGX_TCL_VECTOR_INT8:
    case DGX_TCL_VECTOR_UINT8:
        store = bits == 16 ? dgxt_v_store16_8 : dgxt_v_store32_8;
        break;
    case DGX_TCL_VECTOR_INT16:
    case DGX_TCL_VECTOR_UINT16:
        store = bits == 16 ? dgxt_v_copy : dgxt_v_store32_16;
        size  = 2;
        break;
    case DGX_TCL_VECTOR_INT32:
        store = bits == 16 ? dgxt_v_load32_s16 : dgxt_v_copy;
        size  = 4;
        break;
    default:
        return false;
    }
    /* what n counts: the vectors of the source for those that are loads */
    const int to = vectors(n, size * 8), count = store == dgxt_v_load32_s16 ? vectors(n, 16) : to;
    if (n == LANES && !((uintptr_t)data & 15)) {
        store(data, r, NULL, count, 0);
        return true;
    }
    reg_t ALIGNED some;
    store(&some, r, NULL, count, 0);
    memcpy(data, &some, (size_t)(n * size));
    return true;
}

void dgxt_simd_constant(reg_t *r, int32_t k)
{
    dgxt_v_splat16(r, NULL, &k, LANES / 8, 0);
}

int32_t dgxt_simd_sum(const dgxt_sum_t *p, const reg_t *regs, int n)
{
    static const int32_t one = 1;
    const int16_t *const a = lanes_16(&regs[p->a]), *const b = p->b == NONE ? NULL : lanes_16(&regs[p->b]);
    const int full = n / 8;
    int32_t   sum  = 0;
    if (full && b) dgxt_v_dot16(&sum, a, b, full, 0);
    else if (full) dgxt_v_sum16(&sum, a, &one, full, 0);
    for (int i = full * 8; i < n; i++)
        sum = (int32_t)((uint32_t)sum + (uint32_t)(b ? a[i] * b[i] : a[i]));
    return (int32_t)((uint32_t)sum * (uint32_t)p->k);
}

int32_t dgxt_simd_edge(const reg_t *r, int n, bool greatest)
{
    const int16_t *const a    = lanes_16(r);
    const int            full = n / 8;
    int16_t ALIGNED      some[8];
    int32_t              e = a[0];
    if (full) (greatest ? dgxt_v_greatest16 : dgxt_v_least16)(some, a, NULL, full, 0);
    for (int i = 0; full && i < 8; i++)
        e = (greatest ? some[i] > e : some[i] < e) ? some[i] : e;
    for (int i = full * 8; i < n; i++)
        e = (greatest ? a[i] > e : a[i] < e) ? a[i] : e;
    return e;
}

void dgxt_simd_widen(reg_t *to, const reg_t *r)
{
    dgxt_v_load32_s16(to, r, NULL, LANES / 8, 0);
}

#endif

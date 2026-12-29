/*
 * wide.c
 *
 *  Integers of 64 bits of the Tcl interpreter, int64_t: how they are kept,
 *  their text and arithmetic, the command int64_t, and the calls of
 *  dgx_tcl.h that take and give them. The rest of the interpreter comes here
 *  through dgxt_wide_ops, a weak symbol: a build where nothing makes such a
 *  number leaves the whole file out (dgx_tcl_priv.h).
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <string.h>

#include "dgx_tcl_build.h"
#include "dgx_tcl_priv.h"

/* an operand: an integer of 64 bits, or a float */
typedef struct
{
    bool floating;
    union
    {
        int64_t i;
        float   f;
    };
} operand_t;

/* ---- Values ------------------------------------------------------------- */

static dgxt_status_t wide_make(dgxt_mem_t *m, int64_t i, dgxt_value_t *out)
{
    const uint32_t low  = (uint32_t)i;
    const int32_t  high = (int32_t)(uint32_t)((uint64_t)i >> 32);
    if (high >= -(1 << 23) && high < 1 << 23) {
        *out = (dgxt_value_t){.kind = DGXT_WIDE, .aux8 = (uint8_t)((uint32_t)high >> 16), .aux16 = (uint16_t)high, .i = (int32_t)low};
        return DGXT_OK;
    }
    dgxt_wide_t *w = dgxt_alloc(m, sizeof *w);
    if (!w) return DGXT_ERR_NOMEM;
    *w   = (dgxt_wide_t){1, low, high};
    *out = (dgxt_value_t){.kind = DGXT_WIDEBOX, .obj = w};
    return DGXT_OK;
}

static size_t wide_text(dgxt_value_t v, char out[DGXT_NUM_TEXT_MAX])
{
    return dgxt_num_int64_text(dgxt_wide_get(v), out);
}

static dgxt_num_kind_t wide_read(dgxt_value_t v, int64_t *i, dgxt_num_t *num)
{
    if (v.kind == DGXT_INT || DGXT_IS_WIDE(v.kind)) {
        *i = dgxt_wide_get(v);
        return num->kind = DGXT_NUM_INT;
    }
    dgxt_text_t t;
    if (dgxt_num_of(v, num) == DGXT_NUM_INT) *i = num->i;
    if (num->kind != DGXT_NUM_OVERFLOW) return num->kind;
    /* more than 32 bits: a text, read again, or the one element of a list, which stands for it (scalar_of() of value.c) */
    while (v.kind == DGXT_LIST && v.list->count == 1)
        v = v.list->items[0];
    if (DGXT_IS_WIDE(v.kind)) {
        *i = dgxt_wide_get(v);
        return num->kind = DGXT_NUM_INT;
    }
    if (!dgxt_text_peek(v, &t)) return num->kind;
    return dgxt_num_parse_64(t.bytes, t.len, i, num);
}

/* an int64_t as the result of an operation */
static int32_t give(dgxt_ctx_t *x, int64_t i, dgxt_value_t *r, dgxt_value_t *out)
{
    return wide_make(x->tcl->config.memory, i, r) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* ---- Operators ---------------------------------------------------------- */

/* an operand of op, or the error the operator gives for any other value */
static int32_t take(dgxt_ctx_t *x, dgxt_value_t v, int op, operand_t *o, dgxt_value_t *out)
{
    dgxt_num_t num;
    o->floating = false;
    if (wide_read(v, &o->i, &num) == DGXT_NUM_INT) return DGX_TCL_OK;
    int32_t c = dgxt_wide_operand(x, v, op, &num, out);
    if (c) return c;
    o->floating = true;
    o->f        = num.f;
    return DGX_TCL_OK;
}

static float to_float(const operand_t *o)
{
    return o->floating ? o->f : (float)o->i;
}

/* an integer against a float, exactly as their values compare; 2 when unordered */
static int cmp_int_float(int64_t a, float f)
{
    if (f != f) return 2;
    if (f >= 9223372036854775808.0f) return -1;
    if (f < -9223372036854775808.0f) return 1;
    const int64_t t = (int64_t)f; /* toward zero; f - t is exact */
    if (a != t) return a < t ? -1 : 1;
    const float frac = f - (float)t;
    return frac > 0 ? -1 : frac < 0 ? 1 : 0;
}

static int cmp(const operand_t *a, const operand_t *b)
{
    if (!a->floating && !b->floating) return (a->i > b->i) - (a->i < b->i);
    if (a->floating && b->floating) return a->f != a->f || b->f != b->f ? 2 : (a->f > b->f) - (a->f < b->f);
    if (b->floating) return cmp_int_float(a->i, b->f);
    const int c = cmp_int_float(b->i, a->f);
    return c == 2 ? 2 : -c;
}

/* a / b rounded down, and a % b with the sign of b, as those of 32 bits are */
static dgxt_num_status_t divide(int64_t a, int64_t b, int64_t *q, int64_t *rest)
{
    if (!b) return DGXT_NUM_ERR_DIVZERO;
    /* the one quotient past 64 bits, whose division a processor may trap; its remainder is 0 */
    if (b == -1) {
        *rest = 0;
        return __builtin_sub_overflow((int64_t)0, a, q) ? DGXT_NUM_ERR_OVERFLOW : DGXT_NUM_OK;
    }
    *q    = a / b;
    *rest = a % b;
    if (*rest && (*rest < 0) != (b < 0)) --*q, *rest += b;
    return DGXT_NUM_OK;
}

static dgxt_num_status_t power(int64_t a, int64_t b, int64_t *r)
{
    if (b < 0) {
        if (!a) return DGXT_NUM_ERR_ZEROPOW;
        *r = a == 1 ? 1 : a == -1 ? (b & 1 ? -1 : 1) : 0;
        return DGXT_NUM_OK;
    }
    int64_t v = 1;
    if (a == 1 || a == -1 || a == 0) b = b ? 2 - (b & 1) : 0;
    while (b) {
        if (b & 1 && __builtin_mul_overflow(v, a, &v)) return DGXT_NUM_ERR_OVERFLOW;
        b >>= 1;
        if (b && __builtin_mul_overflow(a, a, &a)) return DGXT_NUM_ERR_OVERFLOW;
    }
    *r = v;
    return DGXT_NUM_OK;
}

static int32_t wide_binary(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t b, dgxt_value_t *r, dgxt_value_t *out)
{
    const bool shift = op == DGXT_OP_SHL || op == DGXT_OP_SHR || op == DGXT_OP_SHLU || op == DGXT_OP_SHRU;
    /* a shift is of the bits of its left operand: 32 of an integer of 32 bits, which a count past those shifts all out */
    if (shift && !DGXT_IS_WIDE(a.kind)) {
        const int64_t n = dgxt_wide_get(b);
        return dgxt_wide_binary(x, op, a, dgxt_value_int(n > INT32_MAX ? INT32_MAX : n < INT32_MIN ? INT32_MIN : (int32_t)n), r, out);
    }
    operand_t         l, m;
    int64_t           v = 0, other;
    dgxt_num_status_t st = DGXT_NUM_OK;
    int32_t           c;
    if ((c = take(x, a, op, &l, out)) || (c = take(x, b, op, &m, out))) return c;
    if (l.floating || m.floating) {
        const float f = to_float(&l), g = to_float(&m);
        float       s;
        switch (op) {
        case DGXT_OP_ADD:
            s = f + g;
            break;
        case DGXT_OP_SUB:
            s = f - g;
            break;
        case DGXT_OP_MUL:
            s = f * g;
            break;
        case DGXT_OP_DIV:
            s = f / g;
            break;
        case DGXT_OP_POW:
            if (f == 0 && g < 0) return dgxt_wide_fail(x, out, DGXT_NUM_ERR_ZEROPOW);
            s = powf(f, g);
            break;
        default:
            return dgxt_wide_no_float(x, op, out);
        }
        return dgxt_wide_float(x, s, r, out);
    }
    switch (op) {
    case DGXT_OP_ADD:
        if (__builtin_add_overflow(l.i, m.i, &v)) st = DGXT_NUM_ERR_OVERFLOW;
        break;
    case DGXT_OP_SUB:
        if (__builtin_sub_overflow(l.i, m.i, &v)) st = DGXT_NUM_ERR_OVERFLOW;
        break;
    case DGXT_OP_MUL:
        if (__builtin_mul_overflow(l.i, m.i, &v)) st = DGXT_NUM_ERR_OVERFLOW;
        break;
    case DGXT_OP_DIV:
        st = divide(l.i, m.i, &v, &other);
        break;
    case DGXT_OP_MOD:
        /* the remainder by -1 is 0, though the quotient may overflow */
        st = divide(l.i, m.i, &other, &v);
        if (st == DGXT_NUM_ERR_OVERFLOW) st = DGXT_NUM_OK;
        break;
    case DGXT_OP_POW:
        st = power(l.i, m.i, &v);
        break;
    case DGXT_OP_SHL:
        if (m.i < 0) st = DGXT_NUM_ERR_NEGSHIFT;
        else if (l.i && m.i > 63) st = DGXT_NUM_ERR_OVERFLOW;
        else if (l.i) {
            v = (int64_t)((uint64_t)l.i << m.i);
            if (v >> m.i != l.i) st = DGXT_NUM_ERR_OVERFLOW;
        }
        break;
    case DGXT_OP_SHR:
        if (m.i < 0) st = DGXT_NUM_ERR_NEGSHIFT;
        else v = l.i >> (m.i > 63 ? 63 : m.i);
        break;
    case DGXT_OP_SHLU:
        v = (uint64_t)m.i > 63 ? 0 : (int64_t)((uint64_t)l.i << m.i);
        break;
    case DGXT_OP_SHRU:
        v = (uint64_t)m.i > 63 ? 0 : (int64_t)((uint64_t)l.i >> m.i);
        break;
    case DGXT_OP_BITAND:
        v = l.i & m.i;
        break;
    case DGXT_OP_BITXOR:
        v = l.i ^ m.i;
        break;
    default:
        v = l.i | m.i;
        break;
    }
    return st == DGXT_NUM_OK ? give(x, v, r, out) : dgxt_wide_fail(x, out, st);
}

static int32_t wide_unary(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t *r, dgxt_value_t *out)
{
    int64_t i = dgxt_wide_get(a);
    if (op == DGXT_OP_PLUS) {
        *r = dgxt_ref(a);
        return DGX_TCL_OK;
    }
    if (op != DGXT_OP_NEG) i = ~i;
    else if (__builtin_sub_overflow((int64_t)0, i, &i)) return dgxt_wide_fail(x, out, DGXT_NUM_ERR_OVERFLOW);
    return give(x, i, r, out);
}

static int32_t wide_equal(dgxt_ctx_t *x, dgxt_value_t a, dgxt_value_t b, int *res, bool *numbers, dgxt_value_t *out)
{
    const dgxt_value_t v[2] = {a, b};
    operand_t          o[2];
    for (int k = 0; k < 2; k++) {
        dgxt_num_t num;
        switch (wide_read(v[k], &o[k].i, &num)) {
        case DGXT_NUM_INT:
            o[k].floating = false;
            break;
        case DGXT_NUM_FLOAT:
            o[k].floating = true;
            o[k].f        = num.f;
            break;
        case DGXT_NUM_OVERFLOW:
            return dgxt_wide_fail(x, out, DGXT_NUM_ERR_OVERFLOW);
        default:
            *numbers = false;
            return DGX_TCL_OK;
        }
    }
    *res = cmp(&o[0], &o[1]);
    return DGX_TCL_OK;
}

static int32_t wide_order(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t b, int *res, dgxt_value_t *out)
{
    operand_t l, m;
    int32_t   c;
    if ((c = take(x, a, op, &l, out)) || (c = take(x, b, op, &m, out))) return c;
    *res = cmp(&l, &m);
    return DGX_TCL_OK;
}

static int32_t wide_incr(dgxt_ctx_t *x, dgxt_value_t a, dgxt_value_t b, dgxt_value_t *r, bool *second, dgxt_value_t *out)
{
    const dgxt_value_t v[2] = {a, b};
    int64_t            i[2];
    for (int k = 0; k < 2; k++) {
        dgxt_num_t num;
        int32_t    unused;
        if (wide_read(v[k], &i[k], &num) == DGXT_NUM_INT) continue;
        *second = k;
        return dgxt_wide_int_of(x, v[k], &unused, out);
    }
    if (__builtin_add_overflow(i[0], i[1], &i[0])) return dgxt_wide_fail(x, out, DGXT_NUM_ERR_OVERFLOW);
    return give(x, i[0], r, out);
}

/* ---- Functions ---------------------------------------------------------- */

/* an argument of a function, or the error the function gives for any other value */
static int32_t argument(dgxt_ctx_t *x, dgxt_value_t v, bool integer, bool floating, operand_t *o, dgxt_value_t *out)
{
    dgxt_num_t num;
    o->floating = false;
    if (wide_read(v, &o->i, &num) == DGXT_NUM_INT) return DGX_TCL_OK;
    int32_t c = dgxt_wide_arg(x, v, integer, floating, &num, out);
    if (c) return c;
    o->floating = true;
    o->f        = num.f;
    return DGX_TCL_OK;
}

static int32_t wide_fn(dgxt_ctx_t *x, uint32_t fn, const dgxt_value_t *args, uint32_t n, dgxt_value_t *r, dgxt_value_t *out)
{
    operand_t         a, b;
    int64_t           v[3], rest;
    dgxt_num_status_t st = DGXT_NUM_OK;
    int32_t           c;
    switch (fn) {
    case DGXT_FN_ROUND:
        *r = dgxt_ref(args[0]);
        return DGX_TCL_OK;
    case DGXT_FN_INT:
        v[0] = dgxt_wide_get(args[0]);
        if (v[0] != (int32_t)v[0]) return dgxt_wide_fail(x, out, DGXT_NUM_ERR_OVERFLOW);
        *r = dgxt_value_int((int32_t)v[0]);
        return DGX_TCL_OK;
    case DGXT_FN_ABS:
        v[0] = dgxt_wide_get(args[0]);
        return v[0] < 0 ? wide_unary(x, DGXT_OP_NEG, args[0], r, out) : (*r = dgxt_ref(args[0]), DGX_TCL_OK);
    case DGXT_FN_BITS:
        *r = dgxt_value_int(__builtin_popcountll((uint64_t)dgxt_wide_get(args[0])));
        return DGX_TCL_OK;
    case DGXT_FN_MULDIV:
        for (uint32_t k = 0; k < 3; k++) {
            if ((c = argument(x, args[k], true, false, &a, out))) return c;
            v[k] = a.i;
        }
        if (!v[2]) st = DGXT_NUM_ERR_DIVZERO;
        else if (__builtin_mul_overflow(v[0], v[1], &v[0])) st = DGXT_NUM_ERR_OVERFLOW;
        else st = divide(v[0], v[2], &v[1], &rest);
        return st == DGXT_NUM_OK ? give(x, v[1], r, out) : dgxt_wide_fail(x, out, st);
    default:
        /* min and max: the least or the greatest, an integer among them of 64 bits */
        for (uint32_t k = 0; k < n; k++) {
            if ((c = argument(x, args[k], false, true, &b, out))) {
                dgxt_error_code(x, out, DGXT_EC_NONE, NULL, 0, true);
                return c;
            }
            const int o = k ? cmp(&b, &a) : 0;
            if (!k || o == (fn == DGXT_FN_MIN ? -1 : 1)) a = b;
        }
        if (!a.floating) return give(x, a.i, r, out);
        *r = dgxt_value_float(a.f);
        return DGX_TCL_OK;
    }
}

/* ---- The command and the words ------------------------------------------ */

/* int64_t number: the number as an integer of 64 bits, a float toward zero; int64_t(number) of expr is the same */
int32_t dgxt_cmd_int64(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    operand_t    o;
    dgxt_value_t r;
    int32_t      c = argument(x, w[0], false, false, &o, out);
    if (c) return c;
    if (o.floating) {
        if (!(o.f >= -9223372036854775808.0f && o.f < 9223372036854775808.0f)) return dgxt_wide_fail(x, out, DGXT_NUM_ERR_OVERFLOW);
        o.i = (int64_t)o.f;
    }
    if ((c = give(x, o.i, &r, out))) return c;
    *out = r;
    return DGX_TCL_OK;
}

static int32_t wide_word(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *r, dgxt_value_t *out)
{
    dgxt_num_t num;
    int64_t    i;
    int32_t    unused;
    if (wide_read(v, &i, &num) != DGXT_NUM_INT) return dgxt_get_int(x, v, &unused, out);
    return give(x, i, r, out);
}

const dgxt_wide_ops_t dgxt_wide_ops = {
    .make   = wide_make,
    .text   = wide_text,
    .read   = wide_read,
    .unary  = wide_unary,
    .binary = wide_binary,
    .equal  = wide_equal,
    .order  = wide_order,
    .fn     = wide_fn,
    .incr   = wide_incr,
    .word   = wide_word,
};

/* ---- Calls from C ------------------------------------------------------- */

int64_t dgx_tcl_word_int64(const dgx_tcl_value_t *w)
{
    return w->kind == DGXT_INT || DGXT_IS_WIDE(w->kind) ? dgxt_wide_get(*w) : 0;
}

dgx_tcl_status_t dgx_tcl_return_int64(dgx_tcl_call_t *call, int64_t value)
{
    dgxt_mem_t  *m = call->tcl->config.memory;
    dgxt_value_t v;
    if (wide_make(m, value, &v) != DGXT_OK) return dgxt_call_nomem(call);
    dgx_tcl_status_t st = dgx_tcl_return_value(call, v);
    dgxt_drop(m, v);
    return st;
}

dgx_tcl_status_t dgx_tcl_append_int64(dgx_tcl_call_t *call, int64_t value)
{
    dgxt_mem_t  *m = call->tcl->config.memory;
    dgxt_value_t v;
    if (wide_make(m, value, &v) != DGXT_OK) return dgxt_call_nomem(call);
    dgx_tcl_status_t st = dgx_tcl_append_value(call, v);
    dgxt_drop(m, v);
    return st;
}

static dgx_tcl_status_t value_of(dgx_tcl_t *tcl, dgx_tcl_call_t *call, dgx_tcl_value_t v, int64_t *value)
{
    static const dgx_tcl_word_t word = {.kind = DGX_TCL_INT64};
    dgxt_value_t                a;
    dgx_tcl_status_t            st = dgxt_read_word(tcl, call, &word, v, &a);
    if (st != DGX_TCL_OK) return st;
    *value = dgxt_wide_get(a);
    dgxt_drop(tcl->config.memory, a);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_value_int64(dgx_tcl_call_t *call, dgx_tcl_value_t v, int64_t *value)
{
    return value_of(call->tcl, call, v, value);
}

dgx_tcl_status_t dgx_tcl_list_int64(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t i, int64_t *value)
{
    return dgx_tcl_value_int64(call, dgx_tcl_list_item(list, i), value);
}

dgx_tcl_status_t dgx_tcl_dict_int64(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key, int64_t *value)
{
    dgx_tcl_value_t v;
    if (dgx_tcl_dict_get(call, dict, key, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_value_int64(call, v, value);
}

dgx_tcl_status_t dgx_tcl_var_int64(dgx_tcl_t *tcl, dgx_tcl_var_t var, int64_t *value)
{
    dgx_tcl_value_t v;
    if (dgx_tcl_var_get(tcl, var, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return value_of(tcl, tcl->call, v, value);
}

dgx_tcl_status_t dgx_tcl_var_set_int64(dgx_tcl_t *tcl, dgx_tcl_var_t var, int64_t value)
{
    dgxt_value_t v;
    if (wide_make(tcl->config.memory, value, &v) != DGXT_OK) return tcl->call ? dgxt_call_nomem(tcl->call) : DGX_TCL_ERROR;
    dgx_tcl_status_t st = dgx_tcl_var_set(tcl, var, v);
    dgxt_drop(tcl->config.memory, v);
    return st;
}

dgx_tcl_status_t dgx_tcl_link_int64(dgx_tcl_t *tcl, const char *name, int64_t *memory)
{
    return dgxt_link_field(tcl, name, memory, DGX_TCL_FIELD_INT64, sizeof *memory);
}

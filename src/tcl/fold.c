/*
 * fold.c
 *
 *  Expressions of constants folded while compiling: the value of a
 *  constant written as [expr {...}], in a script or in a file of
 *  descriptions. Numbers, the constants a caller gives by their names,
 *  the operators on numbers and ?: fold, each as the executor computes it
 *  when the code runs, its errors included; anything else, a math
 *  function, a command, a variable, a text, is an error.
 *
 *  The nodes are folded in the order of their numbers, an operand before
 *  the operator that takes it, with no recursion: a long chain of
 *  operators is as cheap on the stack of a task as a short one. An error
 *  is a value of its node, which && || ?: let go when they do not read
 *  that operand, as the executor never computes it.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdarg.h>
#include <string.h>

#include "dgx_tcl_priv.h"

/* what a node folded to: a number, or an error */
typedef enum
{
    V_NUM,
    V_STATUS,        /* an error of numbers: st */
    V_NAN_OPERAND,   /* NaN read by op */
    V_FLOAT_OPERAND, /* a float read by op, which takes integers */
    V_NO_CONSTANT,   /* $name of no constant with a number, at node */
    V_NO_NUMBER,     /* a word or a node that is no number, at node */
    V_NO_OPERATOR,   /* an operator on texts, at node */
    V_DOMAIN,        /* a float operation that gives NaN */
    V_CALL,          /* a math function op */
    V_NOMEM,         /* no memory for the text of a long word */
} vkind_t;

typedef struct
{
    dgxt_num_t        num;
    uint8_t           kind; /* vkind_t */
    uint8_t           op;
    dgxt_num_status_t st;
    uint32_t          node;
} val_t;

/* the operators as written, for the errors */
static const char *const op_texts[] = {
    [DGXT_OP_NEG] = "-",     [DGXT_OP_PLUS] = "+",    [DGXT_OP_NOT] = "!",     [DGXT_OP_BITNOT] = "~",  [DGXT_OP_POW] = "**",
    [DGXT_OP_MUL] = "*",     [DGXT_OP_DIV] = "/",     [DGXT_OP_MOD] = "%",     [DGXT_OP_ADD] = "+",     [DGXT_OP_SUB] = "-",
    [DGXT_OP_SHL] = "<<",    [DGXT_OP_SHR] = ">>",    [DGXT_OP_SHLU] = "<<<",  [DGXT_OP_SHRU] = ">>>",  [DGXT_OP_LT] = "<",
    [DGXT_OP_GT] = ">",      [DGXT_OP_LE] = "<=",     [DGXT_OP_GE] = ">=",     [DGXT_OP_EQ] = "==",     [DGXT_OP_NE] = "!=",
    [DGXT_OP_STR_EQ] = "eq", [DGXT_OP_STR_NE] = "ne", [DGXT_OP_STR_LT] = "lt", [DGXT_OP_STR_GT] = "gt", [DGXT_OP_STR_LE] = "le",
    [DGXT_OP_STR_GE] = "ge", [DGXT_OP_IN] = "in",     [DGXT_OP_NI] = "ni",     [DGXT_OP_BITAND] = "&",  [DGXT_OP_BITXOR] = "^",
    [DGXT_OP_BITOR] = "|",   [DGXT_OP_AND] = "&&",    [DGXT_OP_OR] = "||",
};

/* the pieces of a text joined into text, up to a NULL, cut to cap bytes with its NUL */
static void join(char *text, size_t cap, ...)
{
    size_t  n = 0;
    va_list ap;
    va_start(ap, cap);
    for (const char *s; (s = va_arg(ap, const char *));)
        for (; *s && n + 1 < cap; s++)
            text[n++] = *s;
    va_end(ap);
    if (cap) text[n] = 0;
}

static float to_float(const dgxt_num_t *n)
{
    return n->kind == DGXT_NUM_INT ? (float)n->i : n->f;
}

/* an integer against a float, exactly as their values compare: -1, 0, 1, or 2 when unordered, as the executor does */
static int cmp_int_float(int32_t a, float f)
{
    if (f != f) return 2;
    if (f >= 2147483648.0f) return -1;
    if (f < -2147483648.0f) return 1;
    int32_t t = (int32_t)f;
    if (a != t) return a < t ? -1 : 1;
    float frac = f - (float)t;
    return frac > 0 ? -1 : frac < 0 ? 1 : 0;
}

static int num_cmp(const dgxt_num_t *a, const dgxt_num_t *b)
{
    if (a->kind == DGXT_NUM_INT && b->kind == DGXT_NUM_INT) return (a->i > b->i) - (a->i < b->i);
    if (a->kind == DGXT_NUM_FLOAT && b->kind == DGXT_NUM_FLOAT) {
        if (a->f != a->f || b->f != b->f) return 2;
        return (a->f > b->f) - (a->f < b->f);
    }
    if (a->kind == DGXT_NUM_INT) return cmp_int_float(a->i, b->f);
    int c = cmp_int_float(b->i, a->f);
    return c == 2 ? 2 : -c;
}

static val_t v_int(int32_t i)
{
    return (val_t){
        .num = {DGXT_NUM_INT, {.i = i}},
          .kind = V_NUM
    };
}

/* a float result: NaN is an error, as it is when the code runs */
static val_t v_float(float f)
{
    if (f != f) return (val_t){.kind = V_DOMAIN};
    return (val_t){
        .num = {.kind = DGXT_NUM_FLOAT, .f = f},
          .kind = V_NUM
    };
}

static val_t v_status(dgxt_num_status_t st)
{
    return (val_t){.kind = V_STATUS, .st = st};
}

static val_t v_error(vkind_t kind, uint8_t op, uint32_t node)
{
    return (val_t){.kind = (uint8_t)kind, .op = op, .node = node};
}

/* operand i of op: a number, a float that is not NaN; *v the error else */
static bool operand(const val_t *vals, uint32_t i, uint8_t op, dgxt_num_t *n, val_t *v)
{
    if (vals[i].kind != V_NUM) {
        *v = vals[i];
        return false;
    }
    *n = vals[i].num;
    if (n->kind == DGXT_NUM_FLOAT && n->f != n->f) {
        *v = v_error(V_NAN_OPERAND, op, i);
        return false;
    }
    return true;
}

/* operand i of op that must be an integer; of <<< and >>> one up to 2^32 - 1 as well, as its 32 bits */
static bool int_operand(const dgxt_parse_t *p, const val_t *vals, uint32_t i, uint8_t op, int32_t *r, val_t *v)
{
    const dgxt_expr_t *e = &p->nodes[i];
    dgxt_num_t         n;
    if (e->kind == DGXT_EXPR_INT && e->op == DGXT_EXPR_U32 && (op == DGXT_OP_SHLU || op == DGXT_OP_SHRU)) {
        *r = e->i;
        return true;
    }
    if (!operand(vals, i, op, &n, v)) return false;
    if (n.kind == DGXT_NUM_FLOAT) {
        *v = v_error(V_FLOAT_OPERAND, op, i);
        return false;
    }
    *r = n.i;
    return true;
}

/* the truth of operand i, as && || ! ?: read it */
static bool truth(const val_t *vals, uint32_t i, uint8_t op, bool *t, val_t *v)
{
    dgxt_num_t n;
    /* NaN is no truth, the error the executor gives for it */
    if (vals[i].kind == V_NUM && vals[i].num.kind == DGXT_NUM_FLOAT && vals[i].num.f != vals[i].num.f) {
        *v = v_status(DGXT_NUM_ERR_NAN);
        return false;
    }
    if (!operand(vals, i, op, &n, v)) return false;
    *t = n.kind == DGXT_NUM_INT ? n.i != 0 : n.f != 0;
    return true;
}

/* a word: a constant by its name, or a number written as it is */
static val_t fold_word(dgxt_mem_t *m, const dgxt_parse_t *p, uint32_t i, dgxt_fold_name_t names, void *arg)
{
    const dgxt_expr_t *e = &p->nodes[i];
    const dgxt_word_t *w = &p->words[e->word];
    dgxt_num_t         n;
    if (!w->expand && w->nparts == 1 && p->parts[w->part].kind == DGXT_PART_VAR) {
        const dgxt_part_t *part = &p->parts[w->part];
        if (names && names(arg, p->src + part->start, part->len, &n)) return (val_t){.num = n, .kind = V_NUM};
        return v_error(V_NO_CONSTANT, 0, i);
    }
    char   small[64], *buf = small;
    size_t len = w->expand ? DGXT_PARSE_SUBST : dgxt_parse_text(p, w->part, w->nparts, buf, sizeof small);
    if (len == DGXT_PARSE_SUBST) return v_error(V_NO_NUMBER, 0, i);
    /* a number may be written long, with zeros or spaces around it: its text in the heap then */
    if (len >= sizeof small) {
        if (!(buf = dgxt_alloc(m, len))) return v_error(V_NOMEM, 0, i);
        dgxt_parse_text(p, w->part, w->nparts, buf, len);
    }
    val_t v = v_error(V_NO_NUMBER, 0, i);
    switch (dgxt_num_parse(buf, len, &n)) {
    case DGXT_NUM_INT:
    case DGXT_NUM_FLOAT:
        v = (val_t){.num = n, .kind = V_NUM};
        break;
    case DGXT_NUM_OVERFLOW:
        v = v_status(DGXT_NUM_ERR_OVERFLOW);
        break;
    default:
        break;
    }
    if (buf != small) dgxt_free(m, buf, len);
    return v;
}

static val_t fold_unary(const dgxt_parse_t *p, const val_t *vals, const dgxt_expr_t *e)
{
    dgxt_num_status_t st;
    dgxt_num_t        n;
    int32_t           i;
    bool              t;
    val_t             v;
    switch (e->op) {
    case DGXT_OP_NEG:
    case DGXT_OP_PLUS:
        if (!operand(vals, e->a, e->op, &n, &v)) return v;
        if (e->op == DGXT_OP_PLUS) return (val_t){.num = n, .kind = V_NUM};
        if (n.kind == DGXT_NUM_FLOAT) return v_float(-n.f);
        if ((st = dgxt_int_neg(n.i, &i)) != DGXT_NUM_OK) return v_status(st);
        return v_int(i);
    case DGXT_OP_NOT:
        return truth(vals, e->a, e->op, &t, &v) ? v_int(!t) : v;
    default:
        return int_operand(p, vals, e->a, e->op, &i, &v) ? v_int(~i) : v;
    }
}

static val_t fold_binary(const dgxt_parse_t *p, const val_t *vals, const dgxt_expr_t *e, uint32_t node)
{
    dgxt_num_t        a, b;
    dgxt_num_status_t st = DGXT_NUM_OK;
    int32_t           ia, ib, ir = 0;
    bool              t;
    val_t             v;
    switch (e->op) {
    case DGXT_OP_ADD:
    case DGXT_OP_SUB:
    case DGXT_OP_MUL:
    case DGXT_OP_DIV:
    case DGXT_OP_POW: {
        if (!operand(vals, e->a, e->op, &a, &v) || !operand(vals, e->b, e->op, &b, &v)) return v;
        if (a.kind == DGXT_NUM_INT && b.kind == DGXT_NUM_INT) {
            st = e->op == DGXT_OP_ADD ? dgxt_int_add(a.i, b.i, &ir)
               : e->op == DGXT_OP_SUB ? dgxt_int_sub(a.i, b.i, &ir)
               : e->op == DGXT_OP_MUL ? dgxt_int_mul(a.i, b.i, &ir)
               : e->op == DGXT_OP_DIV ? dgxt_int_div(a.i, b.i, &ir)
                                      : dgxt_int_pow(a.i, b.i, &ir);
            return st != DGXT_NUM_OK ? v_status(st) : v_int(ir);
        }
        float fa = to_float(&a), fb = to_float(&b);
        switch (e->op) {
        case DGXT_OP_ADD:
            return v_float(fa + fb);
        case DGXT_OP_SUB:
            return v_float(fa - fb);
        case DGXT_OP_MUL:
            return v_float(fa * fb);
        case DGXT_OP_DIV:
            return v_float(fa / fb);
        default:
            if (fa == 0 && fb < 0) return v_status(DGXT_NUM_ERR_ZEROPOW);
            return v_float(powf(fa, fb));
        }
    }
    case DGXT_OP_MOD:
    case DGXT_OP_SHL:
    case DGXT_OP_SHR:
    case DGXT_OP_SHLU:
    case DGXT_OP_SHRU:
    case DGXT_OP_BITAND:
    case DGXT_OP_BITXOR:
    case DGXT_OP_BITOR:
        if (!int_operand(p, vals, e->a, e->op, &ia, &v) || !int_operand(p, vals, e->b, e->op, &ib, &v)) return v;
        switch (e->op) {
        case DGXT_OP_MOD:
            st = dgxt_int_mod(ia, ib, &ir);
            break;
        case DGXT_OP_SHL:
            st = dgxt_int_shl(ia, ib, &ir);
            break;
        case DGXT_OP_SHR:
            st = dgxt_int_shr(ia, ib, &ir);
            break;
        case DGXT_OP_SHLU:
            st = dgxt_bits_shl(ia, ib, &ir);
            break;
        case DGXT_OP_SHRU:
            st = dgxt_bits_shr(ia, ib, &ir);
            break;
        case DGXT_OP_BITAND:
            ir = ia & ib;
            break;
        case DGXT_OP_BITXOR:
            ir = ia ^ ib;
            break;
        default:
            ir = ia | ib;
            break;
        }
        return st != DGXT_NUM_OK ? v_status(st) : v_int(ir);
    case DGXT_OP_LT:
    case DGXT_OP_GT:
    case DGXT_OP_LE:
    case DGXT_OP_GE:
    case DGXT_OP_EQ:
    case DGXT_OP_NE: {
        /* < > <= >= take no NaN; == and != find it unordered */
        bool order = e->op <= DGXT_OP_GE;
        if (vals[e->a].kind != V_NUM) return vals[e->a];
        if (vals[e->b].kind != V_NUM) return vals[e->b];
        if (order && (!operand(vals, e->a, e->op, &a, &v) || !operand(vals, e->b, e->op, &b, &v))) return v;
        a     = vals[e->a].num;
        b     = vals[e->b].num;
        int c = num_cmp(&a, &b);
        return v_int(e->op == DGXT_OP_LT   ? c == -1
                     : e->op == DGXT_OP_GT ? c == 1
                     : e->op == DGXT_OP_LE ? c == -1 || c == 0
                     : e->op == DGXT_OP_GE ? c == 1 || c == 0
                     : e->op == DGXT_OP_EQ ? c == 0
                                           : c != 0);
    }
    case DGXT_OP_AND:
    case DGXT_OP_OR:
        if (!truth(vals, e->a, e->op, &t, &v)) return v;
        /* the second operand counts only when the first leaves the result open, as when the code runs */
        if (t == (e->op == DGXT_OP_AND) && !truth(vals, e->b, e->op, &t, &v)) return v;
        return v_int(t);
    default:
        return v_error(V_NO_OPERATOR, e->op, node);
    }
}

/* the text of node i as written, cut, in quotes after what, then why a constant does not fold it */
static void put_node(const dgxt_parse_t *p, uint32_t i, const char *what, char *text, size_t cap)
{
    const dgxt_expr_t *e = &p->nodes[i];
    char               quoted[48];
    size_t             n = e->len < sizeof quoted - 4 ? e->len : sizeof quoted - 4;
    memcpy(quoted, p->src + e->start, n);
    if (n < e->len) memcpy(quoted + n, "...", 3), n += 3;
    quoted[n] = 0;
    join(text, cap, what, " \"", quoted, "\": a constant folds only numbers, constants, the operators on numbers and ?:", NULL);
}

/* the text of the error of value v */
static void error_text(const dgxt_parse_t *p, const val_t *v, char *text, size_t cap)
{
    switch (v->kind) {
    case V_STATUS:
        join(text, cap, dgxt_num_status_text(v->st), NULL);
        break;
    case V_NAN_OPERAND:
        join(text, cap, "can't use non-numeric floating-point value as operand of \"", op_texts[v->op], "\"", NULL);
        break;
    case V_FLOAT_OPERAND:
        join(text, cap, "can't use floating-point value as operand of \"", op_texts[v->op], "\"", NULL);
        break;
    case V_NO_CONSTANT:
        put_node(p, v->node, "no constant with a number:", text, cap);
        break;
    case V_NO_OPERATOR:
        put_node(p, v->node, "no operator on numbers:", text, cap);
        break;
    case V_DOMAIN:
        join(text, cap, "domain error: argument not in valid range", NULL);
        break;
    case V_NOMEM:
        /* the text stays empty, as without memory for the values */
        break;
    case V_CALL: {
        /* the name as written, float too */
        char               name[16];
        const dgxt_expr_t *e = &p->nodes[v->node];
        size_t             n = e->len < sizeof name ? e->len : sizeof name - 1;
        memcpy(name, p->src + e->start, n);
        name[n] = 0;
        join(text, cap, "math function \"", name, "\" does not fold: a constant folds only numbers, constants, the operators on numbers and ?:", NULL);
        break;
    }
    default:
        put_node(p, v->node, "no number:", text, cap);
        break;
    }
}

bool dgxt_fold(dgxt_mem_t *m, const dgxt_parse_t *p, uint32_t first, uint32_t root, dgxt_fold_name_t names, void *arg, dgxt_num_t *out, char *text,
               size_t cap)
{
    /* vals[i] is the value of node i, those before first unused; an operand has a smaller number than its operator */
    uint32_t n    = root + 1;
    val_t   *vals = dgxt_alloc(m, (size_t)n * sizeof *vals), *at = vals;
    bool     t;
    /* without memory the text stays empty */
    if (cap) text[0] = 0;
    if (!vals) return false;
    for (uint32_t i = first; i <= root; i++) {
        const dgxt_expr_t *e = &p->nodes[i];
        switch (e->kind) {
        case DGXT_EXPR_INT:
            at[i] = e->op == DGXT_EXPR_U32 ? v_status(DGXT_NUM_ERR_OVERFLOW) : v_int(e->i);
            break;
        case DGXT_EXPR_FLOAT:
            at[i] = (val_t){
                .num = {.kind = DGXT_NUM_FLOAT, .f = e->f},
                  .kind = V_NUM
            };
            break;
        case DGXT_EXPR_WORD:
            at[i] = fold_word(m, p, i, names, arg);
            break;
        case DGXT_EXPR_UNARY:
            at[i] = fold_unary(p, at, e);
            break;
        case DGXT_EXPR_BINARY:
            at[i] = fold_binary(p, at, e, i);
            break;
        case DGXT_EXPR_COND:
            if (truth(at, e->a, DGXT_OP_OR, &t, &at[i])) at[i] = at[t ? e->b : e->c];
            break;
        case DGXT_EXPR_CALL:
            at[i] = v_error(V_CALL, e->op, i);
            break;
        default:
            at[i] = v_error(V_NO_NUMBER, 0, i);
            break;
        }
    }
    val_t v  = at[root];
    bool  ok = v.kind == V_NUM;
    /* NaN, a literal that no operator changed, is no value: the error expr gives for it */
    if (ok && v.num.kind == DGXT_NUM_FLOAT && v.num.f != v.num.f) {
        ok = false;
        join(text, cap, "domain error: argument not in valid range", NULL);
    } else if (ok) *out = v.num;
    else error_text(p, &v, text, cap);
    dgxt_free(m, vals, (size_t)n * sizeof *vals);
    return ok;
}

/*
 * expr.c
 *
 *  Parsing of Tcl expressions into a tree of nodes: the operators of Tcl
 *  8.6, and lt gt le ge of Tcl 9, with their precedence and associativity,
 *  operands, math functions, and the errors of the text with the messages
 *  of Tcl.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

// clang-format off
const dgxt_fn_info_t dgxt_fns[DGXT_FN_COUNT] = {
    [DGXT_FN_ABS]        = {"abs",        1, 1},
    [DGXT_FN_INT]        = {"int",        1, 1},
    [DGXT_FN_DOUBLE]     = {"double",     1, 1},
    [DGXT_FN_ROUND]      = {"round",      1, 1},
    [DGXT_FN_FLOOR]      = {"floor",      1, 1},
    [DGXT_FN_CEIL]       = {"ceil",       1, 1},
    [DGXT_FN_SQRT]       = {"sqrt",       1, 1},
    [DGXT_FN_SIN]        = {"sin",        1, 1},
    [DGXT_FN_COS]        = {"cos",        1, 1},
    [DGXT_FN_TAN]        = {"tan",        1, 1},
    [DGXT_FN_ASIN]       = {"asin",       1, 1},
    [DGXT_FN_ACOS]       = {"acos",       1, 1},
    [DGXT_FN_ATAN]       = {"atan",       1, 1},
    [DGXT_FN_ATAN2]      = {"atan2",      2, 2},
    [DGXT_FN_POW]        = {"pow",        2, 2},
    [DGXT_FN_EXP]        = {"exp",        1, 1},
    [DGXT_FN_LOG]        = {"log",        1, 1},
    [DGXT_FN_LOG10]      = {"log10",      1, 1},
    [DGXT_FN_FMOD]       = {"fmod",       2, 2},
    [DGXT_FN_HYPOT]      = {"hypot",      2, 2},
    [DGXT_FN_MIN]        = {"min",        1, DGXT_FN_ANY},
    [DGXT_FN_MAX]        = {"max",        1, DGXT_FN_ANY},
    [DGXT_FN_BOOL]       = {"bool",       1, 1},
    [DGXT_FN_RAND]       = {"rand",       0, 0},
    [DGXT_FN_SRAND]      = {"srand",      1, 1},
    [DGXT_FN_BITS]       = {"bits",       1, 1},
    [DGXT_FN_SMOOTHSTEP] = {"smoothstep", 1, 1},
    [DGXT_FN_MULDIV]     = {"muldiv",     3, 3},
    [DGXT_FN_INT64]      = {"int64_t",    1, 1},
};
// clang-format on

/* the precedence of each binary operator, 2 binding loosest; ?: is 1 and handled apart */
static const uint8_t precedence[] = {
    [DGXT_OP_POW] = 12,   [DGXT_OP_MUL] = 11,   [DGXT_OP_DIV] = 11,   [DGXT_OP_MOD] = 11,   [DGXT_OP_ADD] = 10,   [DGXT_OP_SUB] = 10,
    [DGXT_OP_SHL] = 9,    [DGXT_OP_SHR] = 9,    [DGXT_OP_SHLU] = 9,   [DGXT_OP_SHRU] = 9,   [DGXT_OP_LT] = 8,     [DGXT_OP_GT] = 8,
    [DGXT_OP_LE] = 8,     [DGXT_OP_GE] = 8,     [DGXT_OP_STR_LT] = 8, [DGXT_OP_STR_GT] = 8, [DGXT_OP_STR_LE] = 8, [DGXT_OP_STR_GE] = 8,
    [DGXT_OP_EQ] = 7,     [DGXT_OP_NE] = 7,     [DGXT_OP_STR_EQ] = 7, [DGXT_OP_STR_NE] = 7, [DGXT_OP_IN] = 7,     [DGXT_OP_NI] = 7,
    [DGXT_OP_BITAND] = 6, [DGXT_OP_BITXOR] = 5, [DGXT_OP_BITOR] = 4,  [DGXT_OP_AND] = 3,    [DGXT_OP_OR] = 2,
};

#define PREC_LOWEST 2
#define PREC_POW    12

typedef enum
{
    T_END,
    T_NUM,    /* a number: num */
    T_WORD,   /* the first character of "...", {...}, $name or [script] */
    T_BARE,   /* a bareword: a function name when func, else a boolean word or an error */
    T_OP,     /* an operator: op, which is the binary one for + and - */
    T_LPAREN, /* ( */
    T_RPAREN, /* ) */
    T_COMMA,  /* , */
    T_QUEST,  /* ? */
    T_COLON,  /* : */
    T_ELSE,   /* ?? */
} tok_kind_t;

typedef struct
{
    tok_kind_t kind;
    uint8_t    op;
    bool       binary; /* T_OP: it joins two operands */
    bool       unary;  /* T_OP: it stands before one: + - ! ~ */
    uint8_t    unary_op;
    bool       func;  /* T_BARE: a ( follows, at paren */
    uint32_t   start; /* after white space */
    uint32_t   len;
    uint32_t   paren;
    dgxt_num_t num;
} tok_t;

/* what came before the token: it decides which error an operand missing there is */
typedef enum
{
    PREV_START,   /* nothing */
    PREV_OPEN,    /* ( */
    PREV_FUNC,    /* the ( of a function */
    PREV_COMMA,   /* , between arguments */
    PREV_OP,      /* an operator, ? or : */
    PREV_OPERAND, /* an operand */
} prev_t;

typedef struct
{
    dgxt_parse_t *p;
    uint32_t      from, to; /* the expression */
    uint32_t      pos;      /* where the next token's white space begins */
    bool          have;     /* tok is the token at pos */
    tok_t         tok;
    prev_t        prev;
    uint32_t      open;  /* the last ( read, for an error of it left open */
    uint32_t      stray; /* a : without ? in the group being read, or DGXT_PARSE_NONE */
} expr_t;

static bool is_alpha(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* a character of a bareword: ASCII letters, digits and _; a bareword begins with a letter */
static bool is_bare(int c)
{
    return is_alpha(c) || (c >= '0' && c <= '9') || c == '_';
}

static uint32_t skip_space(const expr_t *x, uint32_t pos)
{
    const char *s = x->p->src;
    while (pos < x->to) {
        char c = s[pos];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r') pos++;
        else if (c == '\\' && pos + 1 < x->to && s[pos + 1] == '\n') pos += 2;
        else break;
    }
    return pos;
}

/* eq, ne, lt, gt, le, ge, in, ni at pos, not followed by a letter: "in1" is in, "int" is not; -1 when none */
static int op_word(const expr_t *x, uint32_t pos)
{
    const char *s = x->p->src;
    if (pos + 1 >= x->to) return -1;
    char a = s[pos], b = s[pos + 1];
    int  op = a == 'e' && b == 'q' ? DGXT_OP_STR_EQ
            : a == 'n' && b == 'e' ? DGXT_OP_STR_NE
            : a == 'l' && b == 't' ? DGXT_OP_STR_LT
            : a == 'g' && b == 't' ? DGXT_OP_STR_GT
            : a == 'l' && b == 'e' ? DGXT_OP_STR_LE
            : a == 'g' && b == 'e' ? DGXT_OP_STR_GE
            : a == 'i' && b == 'n' ? DGXT_OP_IN
            : a == 'n' && b == 'i' ? DGXT_OP_NI
                                   : -1;
    if (op >= 0 && pos + 2 < x->to && is_alpha((unsigned char)s[pos + 2])) return -1;
    return op;
}

/* an error that quotes the expression around a piece, or with _@_ at a place when len is 0 and mark is set */
static bool fail_at(expr_t *x, dgxt_perr_t err, uint32_t pos, uint32_t len, bool mark)
{
    dgxt_parse_t *p = x->p;
    dgxt_parse_fail(p, err, pos, len);
    p->ctx       = true;
    p->ctx_pos   = pos;
    p->ctx_len   = len;
    p->ctx_mark  = mark;
    p->expr_from = x->from;
    p->expr_to   = x->to;
    return false;
}

/* an error found at the end of the expression, about something earlier: an open parenthesis */
static bool fail_at_end(expr_t *x, dgxt_perr_t err, uint32_t pos)
{
    fail_at(x, err, x->to, 0, false);
    x->p->err_pos = pos;
    return false;
}

/* an error Tcl finds only when it runs: kept, and reported when the text has no other */
static void pend(expr_t *x, dgxt_perr_t err, uint32_t pos, uint32_t len, int fn)
{
    dgxt_parse_t *p = x->p;
    if (p->pend != DGXT_PERR_NONE) return;
    p->pend      = err;
    p->pend_pos  = pos;
    p->pend_len  = len;
    p->pend_fn   = (uint8_t)fn;
    p->pend_node = p->nnodes;
}

/* reads the token at pos into tok, unless it is there already */
static bool lex(expr_t *x)
{
    if (x->have) return true;
    const char *s   = x->p->src;
    uint32_t    pos = skip_space(x, x->pos), end = x->to;
    tok_t      *t = &x->tok;
    memset(t, 0, sizeof *t);
    t->start = pos;
    t->kind  = T_OP;
    t->len   = 1;
    x->have  = true;
    if (pos >= end) {
        t->kind = T_END;
        t->len  = 0;
        return true;
    }
    char c = s[pos], d = pos + 1 < end ? s[pos + 1] : '\0';
    int  op = -1, len = 1;
    switch (c) {
    case '(':
        t->kind = T_LPAREN;
        return true;
    case ')':
        t->kind = T_RPAREN;
        return true;
    case ',':
        t->kind = T_COMMA;
        return true;
    case '?':
        t->kind = d == '?' ? T_ELSE : T_QUEST;
        t->len  = d == '?' ? 2 : 1;
        return true;
    case ':':
        t->kind = T_COLON;
        return true;
    case '$':
    case '[':
    case '"':
    case '{':
        t->kind = T_WORD;
        t->len  = 0;
        return true;
    case '*':
        op = DGXT_OP_MUL;
        if (d == '*') op = DGXT_OP_POW, len = 2;
        break;
    case '/':
        op = DGXT_OP_DIV;
        break;
    case '%':
        op = DGXT_OP_MOD;
        break;
    case '+':
        op          = DGXT_OP_ADD;
        t->unary    = true;
        t->unary_op = DGXT_OP_PLUS;
        break;
    case '-':
        op          = DGXT_OP_SUB;
        t->unary    = true;
        t->unary_op = DGXT_OP_NEG;
        break;
    case '<':
        op = DGXT_OP_LT;
        if (d == '<') op = DGXT_OP_SHL, len = 2;
        else if (d == '=') op = DGXT_OP_LE, len = 2;
        if (op == DGXT_OP_SHL && pos + 2 < end && s[pos + 2] == '<') op = DGXT_OP_SHLU, len = 3;
        break;
    case '>':
        op = DGXT_OP_GT;
        if (d == '>') op = DGXT_OP_SHR, len = 2;
        else if (d == '=') op = DGXT_OP_GE, len = 2;
        if (op == DGXT_OP_SHR && pos + 2 < end && s[pos + 2] == '>') op = DGXT_OP_SHRU, len = 3;
        break;
    case '=':
        if (d != '=') return fail_at(x, DGXT_PERR_INCOMPLETE, pos, 1, false);
        op = DGXT_OP_EQ, len = 2;
        break;
    case '!':
        if (d == '=') {
            op = DGXT_OP_NE, len = 2;
            break;
        }
        t->unary    = true;
        t->unary_op = DGXT_OP_NOT;
        return true;
    case '~':
        t->unary    = true;
        t->unary_op = DGXT_OP_BITNOT;
        return true;
    case '&':
        op = DGXT_OP_BITAND;
        if (d == '&') op = DGXT_OP_AND, len = 2;
        break;
    case '|':
        op = DGXT_OP_BITOR;
        if (d == '|') op = DGXT_OP_OR, len = 2;
        break;
    case '^':
        op = DGXT_OP_BITXOR;
        break;
    default:
        op  = op_word(x, pos);
        len = 2;
        break;
    }
    if (op >= 0) {
        t->op     = (uint8_t)op;
        t->binary = true;
        t->len    = (uint32_t)len;
        return true;
    }

    /*
     * A number, unless bareword characters follow it: then, if the number
     * itself is all bareword characters and what follows is not an
     * operator of letters, eq or another, the whole run is one bareword, as
     * 1e5x and 0x1g are.
     */
    uint32_t bare = pos;
    size_t   n    = dgxt_num_scan(s + pos, end - pos, 0, &t->num);
    if (n) {
        uint32_t after = pos + (uint32_t)n;
        bool     word  = after < end && is_bare((unsigned char)s[after]) && op_word(x, after) < 0;
        for (uint32_t q = pos; word && q < after; q++)
            word = is_bare((unsigned char)s[q]);
        if (!word) {
            t->kind = T_NUM;
            t->len  = (uint32_t)n;
            return true;
        }
    } else if (!is_alpha((unsigned char)c)) {
        uint32_t cp;
        return fail_at(x, DGXT_PERR_CHAR, pos, (uint32_t)dgxt_utf8_get(s + pos, end - pos, &cp), false);
    }
    while (bare < end && is_bare((unsigned char)s[bare]))
        bare++;
    t->kind    = T_BARE;
    t->len     = bare - pos;
    uint32_t q = skip_space(x, bare);
    t->func    = q < end && s[q] == '(';
    t->paren   = q;
    return true;
}

static void take(expr_t *x)
{
    x->pos  = x->tok.start + x->tok.len;
    x->have = false;
}

static bool new_node(expr_t *x, dgxt_expr_kind_t kind, uint32_t start, uint32_t len, uint32_t *index)
{
    dgxt_parse_t *p = x->p;
    if (p->nnodes >= p->nodes_cap) return dgxt_parse_fail(p, DGXT_PERR_FULL, start, 0);
    dgxt_expr_t *e = &p->nodes[p->nnodes];
    memset(e, 0, sizeof *e);
    e->kind   = (uint8_t)kind;
    e->start  = start;
    e->len    = len;
    e->a      = DGXT_PARSE_NONE;
    e->b      = DGXT_PARSE_NONE;
    e->c      = DGXT_PARSE_NONE;
    e->next   = DGXT_PARSE_NONE;
    e->parent = DGXT_PARSE_NONE;
    *index    = p->nnodes++;
    return true;
}

/* a node of operator op over operands a, b, c, which become its children */
static bool op_node(expr_t *x, dgxt_expr_kind_t kind, int op, uint32_t start, uint32_t len, uint32_t a, uint32_t b, uint32_t c, uint32_t *index)
{
    if (!new_node(x, kind, start, len, index)) return false;
    dgxt_expr_t *nodes = x->p->nodes;
    nodes[*index].op   = (uint8_t)op;
    nodes[*index].a    = a;
    nodes[*index].b    = b;
    nodes[*index].c    = c;
    if (a != DGXT_PARSE_NONE) nodes[a].parent = *index;
    if (b != DGXT_PARSE_NONE) nodes[b].parent = *index;
    if (c != DGXT_PARSE_NONE) nodes[c].parent = *index;
    return true;
}

static bool is_boolean(const expr_t *x, const tok_t *t)
{
    dgxt_bool_t b = dgxt_num_bool(x->p->src + t->start, t->len);
    return b == DGXT_BOOL_TRUE || b == DGXT_BOOL_FALSE;
}

static bool can_begin_operand(const tok_t *t)
{
    return t->kind == T_NUM || t->kind == T_WORD || t->kind == T_BARE || t->kind == T_LPAREN || (t->kind == T_OP && !t->binary);
}

/*
 * The error of a bareword. One that begins as a number of 0b or 0o and is
 * none, 0b, 0b2, 0b12 or 0o8, is told as one that may be meant as a number,
 * as Tcl tells it: Tcl reads the number up to where it stops, at the 0
 * alone when no digit of its base follows the prefix, and tells so when it
 * stops there or before a digit. Any other, 0b1x and 0x among them, is a
 * bareword alone.
 */
static dgxt_perr_t bare_error(const expr_t *x, const tok_t *t)
{
    const char *s = x->p->src + t->start;
    uint32_t    n = t->len, i = 2;
    if (n < 2 || s[0] != '0' || (s[1] != 'b' && s[1] != 'o')) return DGXT_PERR_BAREWORD;
    char top = s[1] == 'b' ? '1' : '7';
    while (i < n && s[i] >= '0' && s[i] <= top)
        i++;
    if (i > 2 && !(i < n && s[i] >= '0' && s[i] <= '9')) return DGXT_PERR_BAREWORD;
    return s[1] == 'b' ? DGXT_PERR_BAD_BINARY : DGXT_PERR_BAD_OCTAL;
}

/* the error for the token where an operator, or the end of what is being read, should be */
static bool unexpected(expr_t *x)
{
    const tok_t *t = &x->tok;
    if (t->kind == T_BARE && !t->func && !is_boolean(x, t)) return fail_at(x, bare_error(x, t), t->start, t->len, false);
    if (can_begin_operand(t)) return fail_at(x, DGXT_PERR_OPERATOR, t->start, 0, true);
    if (t->kind == T_COLON) return fail_at(x, DGXT_PERR_STRAY_COLON, t->start, 1, false);
    if (t->kind == T_COMMA) return fail_at(x, DGXT_PERR_COMMA, t->start, 1, false);
    if (t->kind == T_ELSE) return fail_at(x, DGXT_PERR_ELSE, t->start, 2, false);
    return fail_at(x, DGXT_PERR_CLOSE_PAREN, t->start, 1, false);
}

/* the error for the token where an operand should be: it depends on what came before */
static bool missing_operand(expr_t *x)
{
    const tok_t *t = &x->tok;
    switch (t->kind) {
    case T_END:
        if (x->prev == PREV_START) return fail_at_end(x, DGXT_PERR_EMPTY, x->from);
        if (x->prev == PREV_OPEN || x->prev == PREV_FUNC) return fail_at_end(x, DGXT_PERR_OPEN_PAREN, x->open);
        if (x->prev == PREV_COMMA) return fail_at(x, DGXT_PERR_ARG, t->start, 0, true);
        break;
    case T_RPAREN:
        if (x->prev == PREV_START) return fail_at(x, DGXT_PERR_CLOSE_PAREN, t->start, 1, false);
        if (x->prev == PREV_OPEN) return fail_at(x, DGXT_PERR_EMPTY_SUB, t->start, 0, true);
        if (x->prev == PREV_COMMA) return fail_at(x, DGXT_PERR_ARG, t->start, 0, true);
        break;
    case T_COMMA:
        if (x->prev == PREV_FUNC) return fail_at(x, DGXT_PERR_ARG, t->start, 0, true);
        break;
    default:
        break;
    }
    return fail_at(x, DGXT_PERR_OPERAND, t->start, 0, true);
}

static bool parse_cond(expr_t *x, uint32_t depth, bool middle, uint32_t *node);

/*
 * A : without a ? before it is read as an operator, as Tcl reads it, and
 * reported where its group ends: at the ) or , that closes the parentheses
 * or the argument it is in, or at the end. Errors of the text after it come
 * first.
 */
static bool stray_colon(expr_t *x, uint32_t closer)
{
    uint32_t colon = x->stray;
    fail_at(x, DGXT_PERR_STRAY_COLON, closer, closer < x->to ? 1 : 0, false);
    x->p->err_pos = colon;
    return false;
}

/*
 * A number literal; one outside int32_t is an error once the text has no
 * other. One that fits 32 bits without a sign, or 64 bits, is kept, marked,
 * and checked when the whole expression is read: it may be an operand of <<<
 * or >>>, or the argument of int64_t().
 */
static bool number(expr_t *x, const dgxt_num_t *num, uint32_t start, uint32_t len, uint32_t *node)
{
    dgxt_expr_kind_t kind = num->kind == DGXT_NUM_FLOAT ? DGXT_EXPR_FLOAT : DGXT_EXPR_INT;
    dgxt_num_t       bits = {.kind = DGXT_NUM_NONE};
    uint8_t          op   = 0;
    if (num->kind == DGXT_NUM_OVERFLOW) {
        int64_t    wide;
        dgxt_num_t n;
        if (dgxt_num_scan(x->p->src + start, len, DGXT_NUM_U32, &bits) == len && bits.kind == DGXT_NUM_INT) op = DGXT_EXPR_U32;
        else if (dgxt_num_parse_64(x->p->src + start, len, &wide, &n) == DGXT_NUM_INT) op = DGXT_EXPR_I64;
        else pend(x, DGXT_PERR_OVERFLOW, start, len, 0);
    }
    if (!new_node(x, kind, start, len, node)) return false;
    if (kind == DGXT_EXPR_FLOAT) x->p->nodes[*node].f = num->f;
    else x->p->nodes[*node].i = num->kind == DGXT_NUM_INT ? num->i : op == DGXT_EXPR_U32 ? bits.i : 0;
    if (op) x->p->nodes[*node].op = op;
    return true;
}

/*
 * A literal above 2^31 - 1 that fits 32 bits without a sign is allowed only
 * as an operand of <<< or >>>, which read their operands so, and it or a
 * larger one as the argument of int64_t(); anywhere else it overflows, reported as the first error Tcl would find when it runs.
 */
static void check_u32(dgxt_parse_t *p, uint32_t first, uint32_t root)
{
    for (uint32_t n = first; n <= root; n++) {
        const dgxt_expr_t *e = &p->nodes[n];
        if (e->kind != DGXT_EXPR_INT || !e->op) continue;
        const dgxt_expr_t *par = e->parent == DGXT_PARSE_NONE ? NULL : &p->nodes[e->parent];
        if (par && e->op == DGXT_EXPR_U32 && par->kind == DGXT_EXPR_BINARY && (par->op == DGXT_OP_SHLU || par->op == DGXT_OP_SHRU)) continue;
        if (par && par->kind == DGXT_EXPR_CALL && par->op == DGXT_FN_INT64) continue;
        /* nodes are made in the order of reading: one made before the error kept was read before it */
        if (p->pend == DGXT_PERR_NONE || n < p->pend_node) {
            p->pend     = DGXT_PERR_OVERFLOW;
            p->pend_pos = e->start;
            p->pend_len = e->len;
            p->pend_fn  = 0;
        }
        return;
    }
}

static bool parse_unary(expr_t *x, uint32_t depth, uint32_t *node);

/* whether a word is $name(index) alone */
static bool is_element(const dgxt_parse_t *p, const dgxt_word_t *w)
{
    const dgxt_part_t *t = &p->parts[w->part];
    return w->kind == DGXT_WORD_BARE && w->nparts && t->kind == DGXT_PART_ELEM && t->count + 1 == w->nparts;
}

static bool word(expr_t *x, uint32_t depth, uint32_t *node)
{
    dgxt_parse_t *p     = x->p;
    uint32_t      start = x->tok.start, pos = start, w;
    if (p->src[start] == '$' && !dgxt_parse_var_begins(p, start, x->to)) return fail_at(x, DGXT_PERR_CHAR, start, 1, false);
    if (!dgxt_parse_operand(p, &pos, x->to, depth, &w)) {
        /*
         * An error of the text quotes the expression around where the
         * parse of the operand failed: at an extra character after a
         * close-brace or close-quote, or at the last character of an
         * opening left open.
         */
        if (p->err == DGXT_PERR_EXTRA_BRACE || p->err == DGXT_PERR_EXTRA_QUOTE) fail_at(x, p->err, p->err_pos, 0, false);
        else if (p->err != DGXT_PERR_FULL && p->err != DGXT_PERR_DEEP) {
            uint32_t at = p->err_pos;
            fail_at(x, p->err, at + p->err_len - 1, 1, false);
            p->err_pos = at;
        }
        return false;
    }
    x->pos  = pos;
    x->have = false;
    if (!new_node(x, DGXT_EXPR_WORD, start, pos - start, node)) return false;
    p->nodes[*node].word = w;
    /* $name(index) ?? value: an operand itself, so that it binds tighter than any operator */
    if (!lex(x)) return false;
    if (x->tok.kind != T_ELSE) return true;
    uint32_t at = x->tok.start, b;
    if (!is_element(p, &p->words[w])) return fail_at(x, DGXT_PERR_ELSE, at, 2, false);
    take(x);
    x->prev = PREV_OP;
    if (!parse_unary(x, depth + 1, &b)) return false;
    x->prev = PREV_OPERAND;
    return op_node(x, DGXT_EXPR_ELSE, 0, at, 2, *node, b, DGXT_PARSE_NONE, node);
}

/* the function of a name in the source, -1 for none; float() is another name of double(), whose number has 32 bits */
static int find_function(const expr_t *x, uint32_t start, uint32_t len)
{
    if (len == 5 && !memcmp("float", x->p->src + start, len)) return DGXT_FN_DOUBLE;
    for (int fn = 0; fn < DGXT_FN_COUNT; fn++)
        if (strlen(dgxt_fns[fn].name) == len && !memcmp(dgxt_fns[fn].name, x->p->src + start, len)) return fn;
    return -1;
}

/* name(arguments): the token is the name, and a ( follows it */
static bool call(expr_t *x, uint32_t depth, uint32_t *node)
{
    uint32_t start = x->tok.start, len = x->tok.len, paren = x->tok.paren;
    int      fn    = find_function(x, start, len);
    uint32_t first = DGXT_PARSE_NONE, last = DGXT_PARSE_NONE, nargs = 0, stray = x->stray;
    x->stray = DGXT_PARSE_NONE;
    x->pos   = paren + 1;
    x->have  = false;
    x->prev  = PREV_FUNC;
    x->open  = paren;
    if (!lex(x)) return false;
    if (x->tok.kind == T_RPAREN) take(x);
    else
        for (;;) {
            uint32_t arg;
            if (!parse_cond(x, depth + 1, false, &arg) || !lex(x)) return false;
            if (last == DGXT_PARSE_NONE) first = arg;
            else x->p->nodes[last].next = arg;
            last = arg;
            nargs++;
            if ((x->tok.kind == T_RPAREN || x->tok.kind == T_COMMA) && x->stray != DGXT_PARSE_NONE) return stray_colon(x, x->tok.start);
            if (x->tok.kind == T_RPAREN) {
                take(x);
                break;
            }
            if (x->tok.kind == T_COMMA) {
                take(x);
                x->prev = PREV_COMMA;
                continue;
            }
            if (x->tok.kind == T_END) return fail_at_end(x, DGXT_PERR_OPEN_PAREN, paren);
            return unexpected(x);
        }
    x->prev  = PREV_OPERAND;
    x->stray = stray;
    if (fn < 0) pend(x, DGXT_PERR_FN_UNKNOWN, start, len, 0);
    else if (nargs < dgxt_fns[fn].min) pend(x, DGXT_PERR_FN_FEW, start, len, fn);
    else if ((dgxt_fns[fn].max != DGXT_FN_ANY && nargs > dgxt_fns[fn].max) || nargs > UINT16_MAX) pend(x, DGXT_PERR_FN_MANY, start, len, fn);
    if (!op_node(x, DGXT_EXPR_CALL, fn < 0 ? DGXT_FN_COUNT : fn, start, len, first, DGXT_PARSE_NONE, DGXT_PARSE_NONE, node)) return false;
    x->p->nodes[*node].nargs = (uint16_t)nargs;
    for (uint32_t a = first; a != DGXT_PARSE_NONE; a = x->p->nodes[a].next)
        x->p->nodes[a].parent = *node;
    return true;
}

/* (expression): the token is the ( */
static bool parens(expr_t *x, uint32_t depth, uint32_t *node)
{
    uint32_t open = x->tok.start, stray = x->stray;
    take(x);
    x->prev  = PREV_OPEN;
    x->open  = open;
    x->stray = DGXT_PARSE_NONE;
    if (!parse_cond(x, depth + 1, false, node) || !lex(x)) return false;
    if (x->tok.kind == T_RPAREN) {
        if (x->stray != DGXT_PARSE_NONE) return stray_colon(x, x->tok.start);
        take(x);
        x->prev  = PREV_OPERAND;
        x->stray = stray;
        return true;
    }
    if (x->tok.kind == T_END) return fail_at_end(x, DGXT_PERR_OPEN_PAREN, open);
    return unexpected(x);
}

/* a unary operator and its operand: the token is the operator */
static bool unary(expr_t *x, uint32_t depth, uint32_t *node)
{
    uint32_t start = x->tok.start, a;
    int      op    = x->tok.unary_op;
    take(x);
    x->prev = PREV_OP;
    if (!lex(x)) return false;
    /* -2147483648: a minus right before a literal that overflows alone is read with it, when the two fit 32 bits, or 64 */
    const tok_t *n = &x->tok;
    if (op == DGXT_OP_NEG && n->kind == T_NUM && n->start == start + 1 && n->num.kind == DGXT_NUM_OVERFLOW) {
        dgxt_num_t num;
        size_t     used = dgxt_num_scan(x->p->src + start, x->to - start, DGXT_NUM_SIGN, &num);
        int64_t    wide;
        dgxt_num_t all;
        if (start + used == n->start + n->len &&
            (num.kind == DGXT_NUM_INT || dgxt_num_parse_64(x->p->src + start, used, &wide, &all) == DGXT_NUM_INT)) {
            take(x);
            x->prev = PREV_OPERAND;
            return number(x, &num, start, (uint32_t)used, node);
        }
    }
    if (!parse_unary(x, depth + 1, &a)) return false;
    return op_node(x, DGXT_EXPR_UNARY, op, start, 1, a, DGXT_PARSE_NONE, DGXT_PARSE_NONE, node);
}

/* an operand, with the unary operators before it */
static bool parse_unary(expr_t *x, uint32_t depth, uint32_t *node)
{
    dgxt_parse_t *p = x->p;
    if (!lex(x)) return false;
    const tok_t *t = &x->tok;
    if (depth > p->depth_max) return dgxt_parse_fail(p, DGXT_PERR_DEEP, t->start, 0);
    switch (t->kind) {
    case T_NUM:
        take(x);
        x->prev = PREV_OPERAND;
        return number(x, &t->num, t->start, t->len, node);
    case T_WORD:
        x->prev = PREV_OPERAND;
        return word(x, depth, node);
    case T_BARE: {
        if (t->func) return call(x, depth, node);
        if (!is_boolean(x, t)) return fail_at(x, bare_error(x, t), t->start, t->len, false);
        uint32_t start = t->start, len = t->len, w;
        take(x);
        x->prev = PREV_OPERAND;
        if (!dgxt_parse_literal(p, start, len, &w) || !new_node(x, DGXT_EXPR_WORD, start, len, node)) return false;
        p->nodes[*node].word = w;
        return true;
    }
    case T_LPAREN:
        return parens(x, depth, node);
    case T_OP:
        if (t->unary) return unary(x, depth, node);
        break;
    default:
        break;
    }
    return missing_operand(x);
}

/*
 * Binary operators of precedence min and above after the operand *lhs:
 * those of one precedence join left to right, but ** right to left; an
 * operator that binds tighter than the one before takes the operand first.
 */
static bool climb(expr_t *x, uint32_t depth, int min, uint32_t *lhs)
{
    for (;;) {
        if (!lex(x)) return false;
        if (x->tok.kind != T_OP || !x->tok.binary || precedence[x->tok.op] < min) return true;
        uint32_t start = x->tok.start, len = x->tok.len;
        int      op = x->tok.op, po = precedence[op];
        take(x);
        x->prev = PREV_OP;
        uint32_t rhs;
        if (!parse_unary(x, depth, &rhs)) return false;
        for (;;) {
            if (!lex(x)) return false;
            const tok_t *next = &x->tok;
            if (next->kind != T_OP || !next->binary) break;
            int pn = precedence[next->op];
            if (pn > po) {
                if (!climb(x, depth + 1, po + 1, &rhs)) return false;
            } else if (pn == po && po == PREC_POW) {
                if (!climb(x, depth + 1, po, &rhs)) return false;
            } else break;
        }
        if (!op_node(x, DGXT_EXPR_BINARY, op, start, len, *lhs, rhs, DGXT_PARSE_NONE, lhs)) return false;
    }
}

/*
 * A whole expression: binary operators, then ?: of right associativity. In
 * the middle of ?: a : ends the expression; elsewhere it is a stray one.
 */
static bool parse_cond(expr_t *x, uint32_t depth, bool middle, uint32_t *node)
{
    uint32_t a, b, c;
    if (!parse_unary(x, depth, &a) || !climb(x, depth, PREC_LOWEST, &a) || !lex(x)) return false;
    if (x->tok.kind == T_QUEST) {
        uint32_t quest = x->tok.start;
        take(x);
        x->prev = PREV_OP;
        if (!parse_cond(x, depth + 1, true, &b) || !lex(x)) return false;
        if (x->tok.kind != T_COLON) {
            tok_kind_t k = x->tok.kind;
            if (k == T_END || k == T_RPAREN || k == T_COMMA) return fail_at(x, DGXT_PERR_COLON, x->tok.start, 0, true);
            return unexpected(x);
        }
        take(x);
        x->prev = PREV_OP;
        if (!parse_cond(x, depth + 1, middle, &c) || !op_node(x, DGXT_EXPR_COND, 0, quest, 1, a, b, c, &a) || !lex(x)) return false;
    }
    while (!middle && x->tok.kind == T_COLON) {
        /* a second stray : in one group is reported where it stands */
        if (x->stray != DGXT_PARSE_NONE) return fail_at(x, DGXT_PERR_STRAY_COLON, x->tok.start, 1, false);
        x->stray = x->tok.start;
        take(x);
        x->prev = PREV_OP;
        if (!parse_cond(x, depth + 1, true, &b) || !lex(x)) return false;
    }
    *node = a;
    return true;
}

dgxt_parse_status_t dgxt_parse_expr(dgxt_parse_t *p, uint32_t pos, uint32_t end, uint32_t depth, uint32_t *root)
{
    uint32_t nwords = p->nwords, nparts = p->nparts, nnodes = p->nnodes, node = DGXT_PARSE_NONE;
    p->err   = DGXT_PERR_NONE;
    p->pend  = DGXT_PERR_NONE;
    p->ctx   = false;
    p->quiet = 0;
    if (end > p->len) end = p->len;
    if (pos > end) pos = end;
    expr_t x = {.p = p, .from = pos, .to = end, .pos = pos, .prev = PREV_START, .open = pos, .stray = DGXT_PARSE_NONE};
    bool   ok;
    if (depth > p->depth_max) ok = dgxt_parse_fail(p, DGXT_PERR_DEEP, pos, 0);
    else {
        ok = parse_cond(&x, depth, false, &node) && lex(&x);
        if (ok && x.tok.kind != T_END) ok = unexpected(&x);
        if (ok && x.stray != DGXT_PARSE_NONE) ok = stray_colon(&x, end);
        if (ok) check_u32(p, nnodes, node);
    }
    if (ok && p->pend != DGXT_PERR_NONE) {
        ok        = dgxt_parse_fail(p, p->pend, p->pend_pos, p->pend_len);
        p->err_fn = p->pend_fn;
    }
    if (!ok) {
        p->nwords = nwords;
        p->nparts = nparts;
        p->nnodes = nnodes;
        *root     = DGXT_PARSE_NONE;
        return p->err == DGXT_PERR_FULL ? DGXT_PARSE_FULL : DGXT_PARSE_ERROR;
    }
    *root = node;
    return DGXT_PARSE_OK;
}

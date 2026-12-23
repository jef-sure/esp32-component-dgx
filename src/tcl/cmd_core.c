/*
 * cmd_core.c
 *
 *  The core commands of the Tcl interpreter at run time: those the
 *  compiler leaves as calls, such as error, lindex, llength, puts and
 *  return with options, and every core command whose name is known only
 *  when it runs or whose words come from {*}.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* the text of a word; a list made by list has it made now, which may take memory */
static int32_t text_of(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_text_of(x->tcl->config.memory, v, t) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* *is: whether the text of a word is kw */
static int32_t word_is(dgxt_ctx_t *x, dgxt_value_t v, const char *kw, bool *is, dgxt_value_t *out)
{
    dgxt_text_t t;
    size_t      n = strlen(kw);
    int32_t     c = text_of(x, v, &t, out);
    *is           = !c && t.len == n && !memcmp(t.bytes, kw, n);
    return c;
}

/* an error quoting the text of a word, with its code */
static int32_t fail_word(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, dgxt_value_t v, const char *after, dgxt_ecode_t ec, bool detail)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    if (c) return c;
    c = dgxt_fail(x, out, before, t.bytes, t.len, after);
    dgxt_error_code(x, out, ec, t.bytes, detail ? t.len : 0, false);
    return c;
}

static int32_t usage(dgxt_ctx_t *x, dgxt_core_t core, dgxt_value_t *out)
{
    char text[DGXT_USAGE_MAX];
    dgxt_core_usage(core, text);
    int32_t c = dgxt_fail(x, out, text, NULL, 0, NULL);
    dgxt_error_code(x, out, DGXT_EC_WRONGARGS, NULL, 0, true);
    return c;
}

static int32_t ok(dgxt_value_t *out)
{
    *out = dgxt_value_empty();
    return DGX_TCL_OK;
}

/* ---- Variables ---------------------------------------------------------- */

int32_t dgxt_core_set(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return dgxt_var_named(x, n == 1 ? DGXT_VAR_LOAD : DGXT_VAR_STORE, w[0], w + 1, n - 1, 0, out);
}

/* unset ?-nocomplain? ?--? ?name ...?: -nocomplain only first, -- right after it or first */
int32_t dgxt_core_unset(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    uint32_t i     = 0;
    uint8_t  flags = 0;
    bool     is;
    int32_t  c;
    if (i < n && (c = word_is(x, w[i], "-nocomplain", &is, out))) return c;
    if (i < n && is) flags = DGXT_UNSET_NOCOMPLAIN, i++;
    if (i < n && (c = word_is(x, w[i], "--", &is, out))) return c;
    if (i < n && is) i++;
    for (; i < n; i++) {
        int32_t c = dgxt_var_named(x, DGXT_VAR_UNSET, w[i], NULL, 0, flags, out);
        if (c) return c;
    }
    return ok(out);
}

int32_t dgxt_core_incr(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_value_t one = dgxt_value_int(1);
    return dgxt_var_named(x, DGXT_VAR_INCR, w[0], n == 2 ? &w[1] : &one, 1, 0, out);
}

/* append varName ?value ...?: with no value it reads the variable */
int32_t dgxt_core_append(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return dgxt_var_named(x, n == 1 ? DGXT_VAR_LOAD : DGXT_VAR_APPEND, w[0], w + 1, n - 1, 0, out);
}

int32_t dgxt_core_lappend(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return dgxt_var_named(x, DGXT_VAR_LAPPEND, w[0], w + 1, n - 1, 0, out);
}

int32_t dgxt_core_global(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    for (uint32_t i = 0; i < n; i++) {
        int32_t c = dgxt_global_named(x, w[i], out);
        if (c) return c;
    }
    return ok(out);
}

/* ---- Flow and errors ---------------------------------------------------- */

int32_t dgxt_core_break(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    (void)x, (void)w, (void)n;
    *out = dgxt_value_empty();
    return DGX_TCL_BREAK;
}

int32_t dgxt_core_continue(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    (void)x, (void)w, (void)n;
    *out = dgxt_value_empty();
    return DGX_TCL_CONTINUE;
}

/* an error quoting the text of a value: before "text" after, with a code and no detail */
static int32_t fail_value(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, dgxt_value_t v, const char *after, dgxt_ecode_t ec)
{
    return fail_word(x, out, before, v, after, ec, false);
}

/*
 * Adds the pairs of a dictionary of options to those read so far: -options
 * {...}. Tcl reads that of return -options o result as one dictionary
 * first, whose error is expected dict but got "o"; whole says it is that
 * one. Any other, one with more words or nested within the pairs, is bad
 * -options value: expected dictionary but got "o".
 */
static int32_t merge_options(dgxt_ctx_t *x, dgxt_value_t *opts, dgxt_value_t dict, bool whole, dgxt_value_t *out)
{
    dgxt_mem_t   *m   = x->tcl->config.memory;
    dgxt_error_t  err = {0};
    dgxt_value_t  d   = dgxt_ref(dict);
    dgxt_status_t st  = dgxt_dict_get(m, &d, &err);
    if (st == DGXT_ERR_NOMEM) {
        dgxt_drop(m, d);
        return dgxt_fail_nomem(out);
    }
    if (st != DGXT_OK) {
        dgxt_drop(m, d);
        return fail_value(x, out, whole ? "expected dict but got \"" : "bad -options value: expected dictionary but got \"", dict, "\"",
                          DGXT_EC_ILLEGAL_OPTS);
    }
    for (size_t i = 0, n = dgxt_dict_count(d); i < n && st == DGXT_OK; i++)
        st = dgxt_dict_put(m, opts, dgxt_dict_key(d, i), dgxt_dict_value(d, i), &err);
    dgxt_drop(m, d);
    return st == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* the value of a key of the options read, or none */
static int32_t find_option(dgxt_ctx_t *x, dgxt_value_t opts, const char *key, dgxt_value_t *v, size_t *pos, dgxt_value_t *out)
{
    *v = dgxt_value_none();
    if (opts.kind == DGXT_EMPTY) return DGX_TCL_OK;
    if (dgxt_dict_find(x->tcl->config.memory, opts, dgxt_value_ctext(key, (uint32_t)strlen(key)), pos) != DGXT_OK) return dgxt_fail_nomem(out);
    if (*pos != DGXT_DICT_NONE) *v = dgxt_dict_value(opts, *pos);
    return DGX_TCL_OK;
}

/* removes a key from the options read */
static int32_t drop_option(dgxt_ctx_t *x, dgxt_value_t *opts, const char *key, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    if (dgxt_dict_remove(x->tcl->config.memory, opts, dgxt_value_ctext(key, (uint32_t)strlen(key)), &err) != DGXT_OK) return dgxt_fail_nomem(out);
    return DGX_TCL_OK;
}

int32_t dgxt_return_options(dgxt_ctx_t *x, const dgxt_value_t *w, uint32_t n, bool whole, int32_t *code, uint32_t *level, dgxt_value_t *ropts,
                            dgxt_value_t *out)
{
    dgxt_mem_t  *m    = x->tcl->config.memory;
    dgxt_error_t err  = {0};
    dgxt_value_t opts = dgxt_value_empty(), v;
    size_t       pos;
    bool         is;
    int32_t      c = DGX_TCL_OK;
    *code          = DGX_TCL_OK;
    *level         = 1;
    for (uint32_t i = 0; i + 1 < n && !c; i += 2) {
        if ((c = word_is(x, w[i], "-options", &is, out))) break;
        if (!is) {
            if (dgxt_dict_put(m, &opts, w[i], w[i + 1], &err) != DGXT_OK) c = dgxt_fail_nomem(out);
            continue;
        }
        /* a dictionary of options, which may hold -options of its own */
        dgxt_value_t d = dgxt_ref(w[i + 1]);
        for (bool first = whole;; first = false) {
            c = merge_options(x, &opts, d, first, out);
            dgxt_drop(m, d);
            if (c || (c = find_option(x, opts, "-options", &v, &pos, out)) || v.kind == DGXT_NONE) break;
            d = dgxt_ref(v);
            if ((c = drop_option(x, &opts, "-options", out))) {
                dgxt_drop(m, d);
                break;
            }
        }
    }
    /* -code and -level are taken out; -errorcode and -errorstack are checked */
    if (!c && !(c = find_option(x, opts, "-code", &v, &pos, out)) && v.kind != DGXT_NONE) {
        dgxt_text_t t;
        if (!(c = text_of(x, v, &t, out)) && !dgxt_completion_code(t.bytes, t.len, code))
            c = fail_value(x, out, "bad completion code \"", v, DGXT_BAD_CODE_TEXT, DGXT_EC_ILLEGAL_CODE);
        if (!c) c = drop_option(x, &opts, "-code", out);
    }
    if (!c && !(c = find_option(x, opts, "-level", &v, &pos, out)) && v.kind != DGXT_NONE) {
        dgxt_num_t num;
        if (dgxt_num_of(v, &num) != DGXT_NUM_INT || num.i < 0)
            c = fail_value(x, out, "bad -level value: expected non-negative integer but got \"", v, "\"", DGXT_EC_ILLEGAL_LEVEL);
        else *level = (uint32_t)num.i;
        if (!c) c = drop_option(x, &opts, "-level", out);
    }
    if (!c && !(c = find_option(x, opts, "-errorcode", &v, &pos, out)) && v.kind != DGXT_NONE) {
        dgxt_value_t  l  = dgxt_ref(v);
        dgxt_status_t st = dgxt_list_get(m, &l, &err);
        dgxt_drop(m, l);
        if (st == DGXT_ERR_NOMEM) c = dgxt_fail_nomem(out);
        else if (st != DGXT_OK) c = fail_value(x, out, "bad -errorcode value: expected a list but got \"", v, "\"", DGXT_EC_ILLEGAL_ECODE);
    }
    if (!c && !(c = find_option(x, opts, "-errorstack", &v, &pos, out)) && v.kind != DGXT_NONE) {
        dgxt_value_t  l     = dgxt_ref(v);
        dgxt_status_t st    = dgxt_list_get(m, &l, &err);
        size_t        count = st == DGXT_OK ? dgxt_list_count(l) : 0;
        dgxt_drop(m, l);
        if (st == DGXT_ERR_NOMEM) c = dgxt_fail_nomem(out);
        else if (st != DGXT_OK) c = fail_value(x, out, "bad -errorstack value: expected a list but got \"", v, "\"", DGXT_EC_NONLIST_STACK);
        else if (count % 2) c = fail_value(x, out, "forbidden odd-sized list for -errorstack: \"", v, "\"", DGXT_EC_ODD_STACK);
    }
    if (c) {
        dgxt_drop(m, opts);
        return c;
    }
    /* return -code return -level n is return -code ok -level n + 1 */
    if (*code == DGX_TCL_RETURN) {
        if (*level == UINT32_MAX) {
            dgxt_drop(m, opts);
            return dgxt_fail_overflow(x, out);
        }
        ++*level;
        *code = DGX_TCL_OK;
    }
    *ropts = opts;
    return DGX_TCL_OK;
}

/*
 * return ?-option value ...? ?result?: the words before an odd last one are
 * pairs of options. -code and -level say how the procedure ends and how
 * many procedures the return ends; the other options are kept and given
 * by catch with the exception, -errorcode, -errorinfo and -errorline those
 * of an error.
 */
int32_t dgxt_core_return(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    int32_t      code;
    uint32_t     level;
    dgxt_value_t ropts;
    int32_t      c = dgxt_return_options(x, w, n & ~1u, n == 3, &code, &level, &ropts, out);
    if (c) return c;
    return dgxt_process_return(x, code, level, ropts, n & 1 ? dgxt_ref(w[n - 1]) : dgxt_value_empty(), out);
}

/*
 * error message ?errorInfo? ?errorCode?: return -code error -level 0 with
 * -errorinfo and -errorcode, as Tcl makes it. The code is taken as it is,
 * not checked to be a list, as Tcl's compiled error does.
 */
int32_t dgxt_core_error(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_value_t kv[4] = {dgxt_value_ctext("-errorinfo", 10), n > 1 ? w[1] : dgxt_value_none(), dgxt_value_ctext("-errorcode", 10),
                          n > 2 ? w[2] : dgxt_value_none()},
                 ropts;
    if (dgxt_dict_new(x->tcl->config.memory, kv, n - 1, &ropts) != DGXT_OK) return dgxt_fail_nomem(out);
    return dgxt_process_return(x, DGX_TCL_ERROR, 0, ropts, dgxt_ref(w[0]), out);
}

DGXT_USTR_CONST(empty_type, "type must be non-empty list");

/* throw type message: an error of -errorcode type, which is a list of a word at least */
int32_t dgxt_core_throw(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m    = x->tcl->config.memory;
    dgxt_error_t err  = {0};
    dgxt_value_t type = dgxt_ref(w[0]), ropts;
    (void)n;
    dgxt_status_t st    = dgxt_list_get(m, &type, &err);
    size_t        count = st == DGXT_OK ? dgxt_list_count(type) : 0;
    dgxt_drop(m, type);
    if (st != DGXT_OK) {
        /* the chain begins with the message, as Tcl's compiled throw has it */
        int32_t c = dgxt_fail_status(x, out, &err);
        if (st != DGXT_ERR_NOMEM) dgxt_chain_begin(x, *out, NULL);
        return c;
    }
    dgxt_value_t kv[2] = {dgxt_value_ctext("-errorcode", 10), w[0]}, words[4], code;
    if (!count) {
        /* raised as throw raises its errors, its -errorcode its only option */
        static const char *const bad[] = {"TCL", "OPERATION", "THROW", "BADEXCEPTION"};
        for (int i = 0; i < 4; i++)
            words[i] = dgxt_value_ctext(bad[i], (uint32_t)strlen(bad[i]));
        if (dgxt_list_new(m, words, 4, &code) != DGXT_OK) return dgxt_fail_nomem(out);
        kv[1] = code;
        st    = dgxt_dict_new(m, kv, 1, &ropts);
        dgxt_drop(m, code);
        if (st != DGXT_OK) return dgxt_fail_nomem(out);
        return dgxt_process_return(x, DGX_TCL_ERROR, 0, ropts, dgxt_value_ustr(&empty_type.ustr), out);
    }
    if (dgxt_dict_new(m, kv, 1, &ropts) != DGXT_OK) return dgxt_fail_nomem(out);
    return dgxt_process_return(x, DGX_TCL_ERROR, 0, ropts, dgxt_ref(w[1]), out);
}

/* ---- Lists -------------------------------------------------------------- */

int32_t dgxt_core_list(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    if (dgxt_list_new(x->tcl->config.memory, w, n, out) != DGXT_OK) return dgxt_fail_nomem(out);
    return DGX_TCL_OK;
}

int32_t dgxt_core_llength(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    (void)n;
    if (dgxt_list_get(x->tcl->config.memory, &w[0], &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
    size_t count = dgxt_list_count(w[0]);
    if (count > INT32_MAX) return dgxt_fail_overflow(x, out);
    *out = dgxt_value_int((int32_t)count);
    return DGX_TCL_OK;
}

typedef dgxt_index_t index_t;

/*
 * An integer that takes the whole of text, its sign included. Tcl takes
 * one as far as 32 bits without a sign go, either way from 0, which may
 * well lie beyond any list.
 */
DGXT_STEP static bool whole_int(const char *text, size_t len, int64_t *v)
{
    dgxt_num_t num;
    if (!len || dgxt_num_scan(text, len, DGXT_NUM_SIGN, &num) != len) return false;
    if (num.kind == DGXT_NUM_INT) {
        *v = num.i;
        return true;
    }
    if (num.kind != DGXT_NUM_OVERFLOW) return false;
    size_t sign = text[0] == '-' || text[0] == '+';
    if (dgxt_num_parse_u32(text + sign, len - sign, &num) != DGXT_NUM_INT) return false;
    *v = text[0] == '-' ? -(int64_t)(uint32_t)num.i : (int64_t)(uint32_t)num.i;
    return true;
}

/*
 * integer?[+-]integer? or end?[+-]integer?. White space may surround the
 * first form but not the second, and e and en stand for end, as in Tcl.
 */
DGXT_STEP bool dgxt_index_parse(const char *s, size_t n, index_t *ix)
{
    int64_t a, b;
    ix->end = n && s[0] == 'e';
    if (ix->end) {
        ix->off = 0;
        if (n <= 3) return !memcmp(s, "end", n);
        if (memcmp(s, "end", 3)) return false;
        if ((s[3] != '+' && s[3] != '-') || !whole_int(s + 4, n - 4, &b)) return false;
        ix->off = s[3] == '+' ? b : -b;
        return true;
    }
    while (n && (*s == ' ' || (*s >= '\t' && *s <= '\r')))
        s++, n--;
    while (n && (s[n - 1] == ' ' || (s[n - 1] >= '\t' && s[n - 1] <= '\r')))
        n--;
    if (whole_int(s, n, &a)) {
        ix->off = a;
        return true;
    }
    /* N+M or N-M: the operator is the first + or - after the first character */
    for (size_t i = 1; i < n; i++)
        if (s[i] == '+' || s[i] == '-') {
            if (!whole_int(s, i, &a) || !whole_int(s + i + 1, n - i - 1, &b)) return false;
            ix->off = s[i] == '+' ? a + b : a - b;
            return true;
        }
    return false;
}

/* *is: whether a word is an index, then in *ix; an integer, as expr gives one, is an index without its text */
DGXT_STEP static int32_t index_of(dgxt_ctx_t *x, dgxt_value_t v, index_t *ix, bool *is, dgxt_value_t *out)
{
    if (v.kind == DGXT_INT) {
        *ix = (index_t){.off = v.i};
        *is = true;
        return DGX_TCL_OK;
    }
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    *is           = !c && dgxt_index_parse(t.bytes, t.len, ix);
    return c;
}

static int32_t bad_index(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *out)
{
    return fail_word(x, out, "bad index \"", v, "\": must be integer?[+-]integer? or end?[+-]integer?", DGXT_EC_INDEX, false);
}

/* the indexes of lindex: the words after the list, or the elements of the one word after it */
typedef struct
{
    const dgxt_value_t *words;
    dgxt_value_t        list;
    size_t              count;
} indexes_t;

static dgxt_value_t index_at(const indexes_t *ix, size_t k)
{
    return ix->words ? ix->words[k] : dgxt_list_item(ix->list, k);
}

/*
 * lindex list ?index ...?: each index goes one list deeper; past either
 * end the result is empty, once the indexes left are found to be indexes.
 * A single word after the list that is no index is a list of indexes.
 */
DGXT_STEP int32_t dgxt_core_lindex(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = x->tcl->config.memory;
    dgxt_error_t err = {0};
    indexes_t    ixs = {w + 1, dgxt_value_none(), n - 1};
    index_t      ix;
    bool         is;
    int32_t      c = DGX_TCL_OK; /* lindex list, with no index, gives the list */
    if (n == 2) {
        if ((c = index_of(x, w[1], &ix, &is, out))) return c;
        if (!is) {
            if (dgxt_list_get(m, &w[1], &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
            ixs = (indexes_t){NULL, w[1], dgxt_list_count(w[1])};
        }
    }
    dgxt_value_t cur = dgxt_ref(w[0]);
    for (size_t k = 0; k < ixs.count; k++) {
        if (dgxt_list_get(m, &cur, &err) != DGXT_OK) {
            c = dgxt_fail_status(x, out, &err);
            break;
        }
        if ((c = index_of(x, index_at(&ixs, k), &ix, &is, out))) break;
        if (!is) {
            c = bad_index(x, index_at(&ixs, k), out);
            break;
        }
        int64_t count = (int64_t)dgxt_list_count(cur), i = ix.end ? count - 1 + ix.off : ix.off;
        if (i >= 0 && i < count) {
            dgxt_value_t next = dgxt_ref(dgxt_list_item(cur, (size_t)i));
            dgxt_drop(m, cur);
            cur = next;
            continue;
        }
        /* past an end: the result is empty once the other indexes are found to be indexes */
        while (++k < ixs.count && !c) {
            if ((c = index_of(x, index_at(&ixs, k), &ix, &is, out))) break;
            if (!is) c = bad_index(x, index_at(&ixs, k), out);
        }
        dgxt_drop(m, cur);
        return c ? c : ok(out);
    }
    if (c) {
        dgxt_drop(m, cur);
        return c;
    }
    *out = cur;
    return DGX_TCL_OK;
}

/* ---- Output ------------------------------------------------------------- */

/* bytes with no text made written in pieces of their text, which is not kept, so that puts takes no memory for it */
static void put_bytes(dgxt_ctx_t *x, const dgxt_bytes_t *b, bool newline)
{
    char   piece[64];
    size_t n = 0;
    for (uint32_t i = 0; i < b->len; i++) {
        uint8_t c = b->data[i];
        if (c < 0x80) piece[n++] = (char)c;
        else {
            piece[n++] = (char)(0xc0 | c >> 6);
            piece[n++] = (char)(0x80 | (c & 0x3f));
        }
        if (n >= sizeof piece - 1) {
            dgxt_output(x, piece, n, false);
            n = 0;
        }
    }
    dgxt_output(x, piece, n, newline);
}

/*
 * puts ?-nonewline? ?channelId? string, and the old form puts channelId
 * string nonewline that Tcl 8.6 still takes: stdout and stderr both go to
 * the output of the interpreter.
 */
int32_t dgxt_core_puts(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    bool          newline = true, is, is2;
    dgxt_value_t *chan = NULL, *text = &w[n - 1];
    int32_t       c;
    if (n >= 2 && (c = word_is(x, w[0], "-nonewline", &is, out))) return c;
    if (n == 2) {
        if (is) newline = false;
        else chan = &w[0];
    } else if (n == 3) {
        if (!is && (c = word_is(x, w[2], "nonewline", &is2, out))) return c;
        if (!is && !is2) return usage(x, DGXT_CORE_PUTS, out);
        newline = false;
        chan    = is ? &w[1] : &w[0];
        text    = is ? &w[2] : &w[1];
    }
    if (chan) {
        if ((c = word_is(x, *chan, "stdout", &is, out)) || (!is && (c = word_is(x, *chan, "stderr", &is, out)))) return c;
        if (!is) return fail_word(x, out, "can not find channel named \"", *chan, "\"", DGXT_EC_CHANNEL, true);
    }
    dgxt_text_t t;
    if (text->kind == DGXT_BYTES && !dgxt_text_peek(*text, &t)) {
        put_bytes(x, text->bytes, newline);
        return ok(out);
    }
    if ((c = text_of(x, *text, &t, out))) return c;
    dgxt_output(x, t.bytes, t.len, newline);
    return ok(out);
}

/*
 * cmd_dict.c
 *
 *  The dict command of the Tcl interpreter at run time: append create
 *  exists get incr keys lappend merge remove replace set size unset values.
 *  for is compiled (compile_dict.c); with, update, filter, map and info are
 *  not there. A subcommand may be written shorter, as in Tcl, to a
 *  beginning no other subcommand of Tcl's dict has.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* ---- Helpers ------------------------------------------------------------ */

static dgxt_mem_t *mem_of(dgxt_ctx_t *x)
{
    return x->tcl->config.memory;
}

/* the text of a word; a list made by list has it made now, which may take memory */
static int32_t text_of(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_text_of(mem_of(x), v, t) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* an error with the code that tells what failed, as Tcl gives */
static int32_t coded(dgxt_ctx_t *x, int32_t c, dgxt_value_t *out, dgxt_ecode_t ec)
{
    dgxt_error_code(x, out, ec, NULL, 0, true);
    return c;
}

/* the error of reading a value as a dictionary, worded and coded as Tcl words and codes the errors of a dictionary */
static int32_t fail_dict(dgxt_ctx_t *x, dgxt_value_t *out, const dgxt_error_t *err)
{
    switch (err->status) {
    case DGXT_ERR_DICT_ODD:
        return coded(x, dgxt_fail(x, out, "missing value to go with key", NULL, 0, NULL), out, DGXT_EC_DICT);
    case DGXT_ERR_LIST_BRACE:
        return coded(x, dgxt_fail(x, out, "unmatched open brace in dict", NULL, 0, NULL), out, DGXT_EC_DICT_BRACE);
    case DGXT_ERR_LIST_QUOTE:
        return coded(x, dgxt_fail(x, out, "unmatched open quote in dict", NULL, 0, NULL), out, DGXT_EC_DICT_QUOTE);
    case DGXT_ERR_LIST_AFTER_BRACE:
        return coded(x, dgxt_fail(x, out, "dict element in braces followed by \"", err->quote, err->quote_len, "\" instead of space"), out,
                     DGXT_EC_DICT_JUNK);
    case DGXT_ERR_LIST_AFTER_QUOTE:
        return coded(x, dgxt_fail(x, out, "dict element in quotes followed by \"", err->quote, err->quote_len, "\" instead of space"), out,
                     DGXT_EC_DICT_JUNK);
    default:
        return dgxt_fail_nomem(out);
    }
}

/* reads a word as a dictionary in place: the cell is the stack's, or a reference of ours */
static int32_t dict_of(dgxt_ctx_t *x, dgxt_value_t *v, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    if (dgxt_dict_get(mem_of(x), v, &err) != DGXT_OK) return fail_dict(x, out, &err);
    return DGX_TCL_OK;
}

static int32_t fail_key(dgxt_ctx_t *x, dgxt_value_t key, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, key, &t, out);
    if (c) return c;
    c = dgxt_fail(x, out, "key \"", t.bytes, t.len, "\" not known in dictionary");
    dgxt_error_code(x, out, DGXT_EC_DICT_KEY, t.bytes, t.len, false);
    return c;
}

/* ---- Reading ------------------------------------------------------------ */

/* dict create ?key value ...? */
static int32_t sub_create(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    if (dgxt_dict_new(mem_of(x), w, n / 2, out) != DGXT_OK) return dgxt_fail_nomem(out);
    return DGX_TCL_OK;
}

/*
 * dict get dictionary ?key ...?: each key goes one dictionary deeper. The
 * value is read as a dictionary here, and what a structure is read as, in
 * dgxt_dict_get(), so this is where it learns structures.
 */
static int32_t sub_get(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t *m = mem_of(x);
    int32_t     c = dict_of(x, &w[0], out);
    if (c) return c;
    dgxt_value_t cur = dgxt_ref(w[0]);
    /* with no key the dictionary is given back as a dictionary whose text is made again, as Tcl does */
    if (n == 1 && dgxt_dict_unique(m, &cur, 0, NULL) != DGXT_OK) {
        dgxt_drop(m, cur);
        return dgxt_fail_nomem(out);
    }
    for (uint32_t i = 1; i < n; i++) {
        size_t pos;
        if ((c = dict_of(x, &cur, out))) break;
        if (dgxt_dict_find(m, cur, w[i], &pos) != DGXT_OK) {
            c = dgxt_fail_nomem(out);
            break;
        }
        if (pos == DGXT_DICT_NONE) {
            c = fail_key(x, w[i], out);
            break;
        }
        dgxt_value_t next = dgxt_ref(dgxt_dict_value(cur, pos));
        dgxt_drop(m, cur);
        cur = next;
    }
    if (c) {
        dgxt_drop(m, cur);
        return c;
    }
    *out = cur;
    return DGX_TCL_OK;
}

/* dict exists dictionary key ?key ...?: a value that is no dictionary, anywhere on the way, is not an error but 0 */
static int32_t sub_exists(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_value_t cur = dgxt_ref(w[0]);
    int32_t      c   = DGX_TCL_OK;
    bool         has = true;
    for (uint32_t i = 1; i < n && has; i++) {
        dgxt_error_t err = {0};
        size_t       pos;
        if (dgxt_dict_get(m, &cur, &err) != DGXT_OK) {
            if (err.status == DGXT_ERR_NOMEM) c = dgxt_fail_nomem(out);
            has = false;
            break;
        }
        if (dgxt_dict_find(m, cur, w[i], &pos) != DGXT_OK) {
            c = dgxt_fail_nomem(out);
            break;
        }
        has = pos != DGXT_DICT_NONE;
        if (has) {
            dgxt_value_t next = dgxt_ref(dgxt_dict_value(cur, pos));
            dgxt_drop(m, cur);
            cur = next;
        }
    }
    dgxt_drop(m, cur);
    if (c) return c;
    *out = dgxt_value_int(has);
    return DGX_TCL_OK;
}

/* dict size dictionary */
static int32_t sub_size(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    (void)n;
    int32_t c = dict_of(x, &w[0], out);
    if (c) return c;
    *out = dgxt_value_int((int32_t)dgxt_dict_count(w[0]));
    return DGX_TCL_OK;
}

/* dict keys dictionary ?pattern?, and dict values: the keys or the values whose text the pattern matches, in order */
static int32_t keys_or_values(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out, bool values)
{
    dgxt_mem_t *m = mem_of(x);
    dgxt_text_t pat, t;
    int32_t     c = dict_of(x, &w[0], out);
    if (c) return c;
    if (n == 2 && (c = text_of(x, w[1], &pat, out))) return c;
    size_t count = dgxt_dict_count(w[0]), hits = 0;
    for (size_t i = 0; i < count; i++) {
        dgxt_value_t e = values ? dgxt_dict_value(w[0], i) : dgxt_dict_key(w[0], i);
        if (n == 2) {
            if ((c = text_of(x, e, &t, out))) return c;
            if (!dgxt_glob_match(pat.bytes, pat.len, t.bytes, t.len, false)) continue;
        }
        hits++;
    }
    dgxt_value_t list = dgxt_value_empty();
    dgxt_error_t err  = {0};
    if (hits && dgxt_list_unique(m, &list, hits, &err) != DGXT_OK) return dgxt_fail_nomem(out);
    for (size_t i = 0; hits && i < count; i++) {
        dgxt_value_t e = values ? dgxt_dict_value(w[0], i) : dgxt_dict_key(w[0], i);
        if (n == 2) {
            dgxt_text_peek(e, &t);
            if (!dgxt_glob_match(pat.bytes, pat.len, t.bytes, t.len, false)) continue;
        }
        list.list->items[list.list->count++] = dgxt_ref(e);
    }
    *out = list;
    return DGX_TCL_OK;
}

static int32_t sub_keys(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return keys_or_values(x, w, n, out, false);
}

static int32_t sub_values(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return keys_or_values(x, w, n, out, true);
}

/* ---- New dictionaries from others --------------------------------------- */

/* sets every pair of dictionary src in *res, a dictionary made by the caller */
static int32_t put_all(dgxt_ctx_t *x, dgxt_value_t *res, dgxt_value_t src, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    for (size_t i = 0, count = dgxt_dict_count(src); i < count; i++)
        if (dgxt_dict_put(mem_of(x), res, dgxt_dict_key(src, i), dgxt_dict_value(src, i), &err) != DGXT_OK) return fail_dict(x, out, &err);
    return DGX_TCL_OK;
}

/* dict merge ?dictionary ...?: the pairs of the later ones win; a single dictionary is returned as it is */
static int32_t sub_merge(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_value_t res = dgxt_value_empty();
    int32_t      c   = DGX_TCL_OK;
    for (uint32_t i = 0; i < n && !c; i++) {
        if ((c = dict_of(x, &w[i], out))) break;
        if (!i) res = dgxt_ref(w[0]);
        else c = put_all(x, &res, w[i], out);
    }
    if (c) {
        dgxt_drop(mem_of(x), res);
        return c;
    }
    *out = res;
    return DGX_TCL_OK;
}

/* dict remove dictionary ?key ...?: the text of the result is made again even when no key was there, as Tcl does */
static int32_t sub_remove(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    int32_t      c   = dict_of(x, &w[0], out);
    if (c) return c;
    dgxt_value_t  res = dgxt_ref(w[0]);
    dgxt_status_t st  = dgxt_dict_unique(m, &res, 0, &err);
    for (uint32_t i = 1; i < n && st == DGXT_OK; i++)
        st = dgxt_dict_remove(m, &res, w[i], &err);
    if (st != DGXT_OK) {
        dgxt_drop(m, res);
        return fail_dict(x, out, &err);
    }
    *out = res;
    return DGX_TCL_OK;
}

/* dict replace dictionary ?key value ...?: the same, with pairs set instead of keys removed */
static int32_t sub_replace(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    int32_t      c   = dict_of(x, &w[0], out);
    if (c) return c;
    dgxt_value_t  res = dgxt_ref(w[0]);
    dgxt_status_t st  = dgxt_dict_unique(m, &res, 0, &err);
    for (uint32_t i = 1; i + 1 < n && st == DGXT_OK; i += 2)
        st = dgxt_dict_put(m, &res, w[i], w[i + 1], &err);
    if (st != DGXT_OK) {
        dgxt_drop(m, res);
        return fail_dict(x, out, &err);
    }
    *out = res;
    return DGX_TCL_OK;
}

/* ---- Writing a variable ------------------------------------------------- */

/*
 * The commands that write a dictionary variable take the dictionary out of
 * it (dgxt_var_take()), change it, and store it back, so that a dictionary
 * only the variable held has one reference while it is changed, and is
 * changed in place; a field of a structure as well. The variable has no
 * value meanwhile and is given the old one back on any error, which a
 * program that watches it is told of neither: only the new value is a
 * write. A value that is no dictionary yet, which reading it as one would
 * change, is given back as it was; a variable of the program keeps its
 * value all along. A variable with no value gives an empty dictionary.
 */
typedef struct
{
    bool         back; /* the variable gives its value up while it is changed, and gets it back on an error */
    dgxt_value_t was;  /* a value that is no dictionary yet, as the variable had it; none else */
} taken_t;

static int32_t var_take(dgxt_ctx_t *x, dgxt_value_t name, dgxt_value_t *d, taken_t *t, dgxt_value_t *out)
{
    dgxt_value_t r;
    int32_t      c = dgxt_var_named(x, DGXT_VAR_EXISTS, name, NULL, 0, 0, &r);
    *t             = (taken_t){false, dgxt_value_none()};
    *d             = dgxt_value_empty();
    if (c) {
        *out = r;
        return c;
    }
    if (!r.i) return DGX_TCL_OK;
    if ((c = dgxt_var_take(x, DGXT_VAR_LOAD, name, &t->back, d))) {
        *out = *d;
        *d   = dgxt_value_empty();
        return c;
    }
    if (t->back && d->kind != DGXT_DICT && d->kind != DGXT_STRUCT && d->kind != DGXT_EMPTY) t->was = dgxt_ref(*d);
    return DGX_TCL_OK;
}

/* the variable has the value it had again, whatever came of the change: after an error */
static void var_restore(dgxt_ctx_t *x, dgxt_value_t name, dgxt_value_t d, taken_t t)
{
    dgxt_value_t r, v = t.was.kind != DGXT_NONE ? t.was : d;
    if (t.back) {
        dgxt_var_named(x, DGXT_VAR_STORE, name, &v, 1, DGXT_VAR_QUIET, &r);
        dgxt_drop(mem_of(x), r);
    }
    dgxt_drop(mem_of(x), d);
    dgxt_drop(mem_of(x), t.was);
}

/* the variable is given the new dictionary, which is the result; it takes the reference of d */
static int32_t var_give(dgxt_ctx_t *x, dgxt_value_t name, dgxt_value_t d, taken_t t, dgxt_value_t *out)
{
    int32_t c = dgxt_var_named(x, DGXT_VAR_STORE, name, &d, 1, 0, out);
    dgxt_drop(mem_of(x), d);
    dgxt_drop(mem_of(x), t.was);
    return c;
}

/* an error of changing d, the variable having its value again before the error goes on */
static int32_t restore_fail(dgxt_ctx_t *x, dgxt_value_t name, dgxt_value_t d, taken_t t, int32_t c)
{
    var_restore(x, name, d, t);
    return c;
}

/* dict set dictVarName key ?key ...? value */
static int32_t sub_set(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    dgxt_value_t d;
    taken_t      had;
    int32_t      c = var_take(x, w[0], &d, &had, out);
    if (c) return c;
    if (dgxt_dict_set_path(mem_of(x), &d, w + 1, n - 2, w[n - 1], &err) != DGXT_OK) return restore_fail(x, w[0], d, had, fail_dict(x, out, &err));
    return var_give(x, w[0], d, had, out);
}

/* dict unset dictVarName key ?key ...?: a last key that is not there is no error, one before it is */
static int32_t sub_unset(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_error_t err     = {0};
    size_t       missing = DGXT_DICT_NONE;
    dgxt_value_t d;
    taken_t      had;
    int32_t      c = var_take(x, w[0], &d, &had, out);
    if (c) return c;
    if (dgxt_dict_unset_path(mem_of(x), &d, w + 1, n - 1, &err, &missing) != DGXT_OK) return restore_fail(x, w[0], d, had, fail_dict(x, out, &err));
    if (missing != DGXT_DICT_NONE) return restore_fail(x, w[0], d, had, fail_key(x, w[1 + missing], out));
    return var_give(x, w[0], d, had, out);
}

/* the integer a value holds, for incr: any other text is an error with the code ec, as is an integer of more than 32 bits */
static int32_t int_word(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_ecode_t ec, dgxt_value_t *out)
{
    dgxt_num_t num;
    switch (dgxt_num_of(v, &num)) {
    case DGXT_NUM_INT:
        *i = num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        return dgxt_fail_overflow(x, out);
    default: {
        dgxt_text_t t;
        int32_t     c = text_of(x, v, &t, out);
        if (c) return c;
        c = dgxt_fail(x, out, "expected integer but got \"", t.bytes, dgxt_quote_limit(t.bytes, t.len), "\"");
        dgxt_error_code(x, out, ec, NULL, 0, true);
        return c;
    }
    }
}

/* dict incr dictVarName key ?increment?: a key that is not there starts from 0 */
static int32_t sub_incr(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    int32_t      add = 1, cur = 0, sum;
    int32_t      c;
    dgxt_value_t d;
    taken_t      had;
    if ((c = var_take(x, w[0], &d, &had, out))) return c;
    size_t pos = DGXT_DICT_NONE;
    if (dgxt_dict_get(m, &d, &err) != DGXT_OK) return restore_fail(x, w[0], d, had, fail_dict(x, out, &err));
    if (dgxt_dict_find(m, d, w[1], &pos) != DGXT_OK) return restore_fail(x, w[0], d, had, dgxt_fail_nomem(out));
    if (pos != DGXT_DICT_NONE && (c = int_word(x, dgxt_dict_value(d, pos), &cur, DGXT_EC_INTEGER, out))) return restore_fail(x, w[0], d, had, c);
    /* the value there is checked before the increment, as Tcl does, which reads an increment for a key not there as any number */
    if (n == 3 && (c = int_word(x, w[2], &add, pos == DGXT_DICT_NONE ? DGXT_EC_NUMBER : DGXT_EC_INTEGER, out)))
        return restore_fail(x, w[0], d, had, c);
    dgxt_num_status_t st = dgxt_int_add(cur, add, &sum);
    if (st != DGXT_NUM_OK) return restore_fail(x, w[0], d, had, dgxt_fail_overflow(x, out));
    if (dgxt_dict_put(m, &d, w[1], dgxt_value_int(sum), &err) != DGXT_OK) return restore_fail(x, w[0], d, had, fail_dict(x, out, &err));
    return var_give(x, w[0], d, had, out);
}

/*
 * What dict append and dict lappend do to the value of a key, after the
 * dictionary is single and has room for the key: the value is taken out of
 * its place while it grows, as a variable's is, so that one only the
 * dictionary held grows in place.
 */
static int32_t grow_value(dgxt_ctx_t *x, dgxt_value_t *d, size_t pos, dgxt_value_t key, bool lappend, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    dgxt_value_t add = dgxt_value_empty(), v = dgxt_value_empty();
    int32_t      c = DGX_TCL_OK;
    if (!lappend && n) {
        /* the texts joined first, so that either all of them are appended or none */
        dgxt_text_t t;
        if (n == 1) add = dgxt_ref(w[0]);
        for (uint32_t i = 0; n > 1 && i < n; i++) {
            if (dgxt_text_of(m, w[i], &t) != DGXT_OK || dgxt_str_append(m, &add, t.bytes, t.len) != DGXT_OK) {
                dgxt_drop(m, add);
                return dgxt_fail_nomem(out);
            }
        }
    }
    dgxt_value_t *slot = pos == DGXT_DICT_NONE ? NULL : &d->dict->kv[2 * pos + 1];
    if (slot) {
        v     = *slot;
        *slot = dgxt_value_empty();
    }
    if (lappend && n) {
        dgxt_status_t st = pos == DGXT_DICT_NONE ? dgxt_list_new(m, w, n, &v) : dgxt_list_unique(m, &v, n, &err);
        if (st != DGXT_OK) c = pos == DGXT_DICT_NONE ? dgxt_fail_nomem(out) : dgxt_fail_status(x, out, &err);
        else if (pos != DGXT_DICT_NONE)
            for (uint32_t i = 0; i < n; i++)
                v.list->items[v.list->count++] = dgxt_ref(w[i]);
    } else if (!lappend && n) {
        dgxt_text_t t;
        if (dgxt_text_of(m, add, &t) != DGXT_OK || dgxt_str_append(m, &v, t.bytes, t.len) != DGXT_OK) c = dgxt_fail_nomem(out);
    }
    dgxt_drop(m, add);
    if (slot) {
        *slot = v;
    } else if (!c) {
        /* a key that was not there: it takes room that the dictionary has */
        c = dgxt_dict_put(m, d, key, v, &err) == DGXT_OK ? DGX_TCL_OK : fail_dict(x, out, &err);
        dgxt_drop(m, v);
    } else {
        dgxt_drop(m, v);
    }
    return c;
}

/* dict append dictVarName key ?string ...?, dict lappend dictVarName key ?value ...? */
static int32_t append_or_lappend(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out, bool lappend)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    dgxt_value_t d;
    taken_t      had;
    int32_t      c = var_take(x, w[0], &d, &had, out);
    if (c) return c;
    size_t pos;
    if (dgxt_dict_get(m, &d, &err) != DGXT_OK) return restore_fail(x, w[0], d, had, fail_dict(x, out, &err));
    if (dgxt_dict_find(m, d, w[1], &pos) != DGXT_OK) return restore_fail(x, w[0], d, had, dgxt_fail_nomem(out));
    /* single, with room for the key: nothing below can fail for want of room */
    if (dgxt_dict_unique(m, &d, pos == DGXT_DICT_NONE, &err) != DGXT_OK) return restore_fail(x, w[0], d, had, fail_dict(x, out, &err));
    if ((c = grow_value(x, &d, pos, w[1], lappend, w + 2, n - 2, out))) return restore_fail(x, w[0], d, had, c);
    return var_give(x, w[0], d, had, out);
}

static int32_t sub_append(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return append_or_lappend(x, w, n, out, false);
}

static int32_t sub_lappend(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return append_or_lappend(x, w, n, out, true);
}

/* ---- The command -------------------------------------------------------- */

typedef int32_t (*sub_fn_t)(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

/* each subcommand of Tcl's dict, in the order Tcl lists them; fn is NULL where there is none here */
typedef struct
{
    const char *name;
    sub_fn_t    fn;
    uint8_t     min, max; /* words after the name of the subcommand */
    uint8_t     parity;   /* 1: an even number of them, 2: an odd number */
    const char *usage;    /* the message of a wrong number of words */
} sub_t;

#define ANY DGXT_CORE_ANY
#define WA  "wrong # args: should be \"dict "

// clang-format off
static const sub_t subs[] = {
    {"append",  sub_append,  2, ANY, 0, WA "append dictVarName key ?value ...?\""},
    {"create",  sub_create,  0, ANY, 1, WA "create ?key value ...?\""},
    {"exists",  sub_exists,  2, ANY, 0, WA "exists dictionary key ?key ...?\""},
    {"filter",  NULL,        0, 0,   0, NULL},
    {"for",     NULL,        3, 3,   0, WA "for {keyVarName valueVarName} dictionary script\""},
    {"get",     sub_get,     1, ANY, 0, WA "get dictionary ?key ...?\""},
    {"incr",    sub_incr,    2, 3,   0, WA "incr dictVarName key ?increment?\""},
    {"info",    NULL,        0, 0,   0, NULL},
    {"keys",    sub_keys,    1, 2,   0, WA "keys dictionary ?pattern?\""},
    {"lappend", sub_lappend, 2, ANY, 0, WA "lappend dictVarName key ?value ...?\""},
    {"map",     NULL,        0, 0,   0, NULL},
    {"merge",   sub_merge,   0, ANY, 0, WA "merge ?dictionary ...?\""},
    {"remove",  sub_remove,  1, ANY, 0, WA "remove dictionary ?key ...?\""},
    {"replace", sub_replace, 1, ANY, 2, WA "replace dictionary ?key value ...?\""},
    {"set",     sub_set,     3, ANY, 0, WA "set dictVarName key ?key ...? value\""},
    {"size",    sub_size,    1, 1,   0, WA "size dictionary\""},
    {"unset",   sub_unset,   2, ANY, 0, WA "unset dictVarName key ?key ...?\""},
    {"update",  NULL,        0, 0,   0, NULL},
    {"values",  sub_values,  1, 2,   0, WA "values dictionary ?pattern?\""},
    {"with",    NULL,        0, 0,   0, NULL},
};
// clang-format on

#define NSUBS (sizeof subs / sizeof subs[0])

/* the subcommand a word names, in full or by a beginning no other one has; -1 when it names none */
static int find_sub(const dgxt_text_t *t)
{
    int found = -1;
    if (!t->len) return -1;
    for (size_t i = 0; i < NSUBS; i++) {
        size_t len = strlen(subs[i].name);
        if (t->len > len || memcmp(subs[i].name, t->bytes, t->len)) continue;
        if (t->len == len) return (int)i;
        found = found < 0 ? (int)i : -2;
    }
    return found;
}

int32_t dgxt_cmd_dict(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, w[0], &t, out);
    if (c) return c;
    int sub = find_sub(&t);
    if (sub >= 0 && !subs[sub].usage) return dgxt_fail(x, out, "dict ", subs[sub].name, strlen(subs[sub].name), " is not supported");
    if (sub < 0) {
        c = dgxt_fail(x, out, "unknown or ambiguous subcommand \"", t.bytes, t.len,
                      "\": must be append, create, exists, filter, for, get, incr, info, keys, lappend, map, merge, remove, replace, set, size, "
                      "unset, update, values, or with");
        dgxt_error_code(x, out, DGXT_EC_SUBCOMMAND, t.bytes, t.len, false);
        return c;
    }
    const sub_t *s = &subs[sub];
    uint32_t     k = n - 1;
    if (k < s->min || (s->max != DGXT_CORE_ANY && k > s->max) || (s->parity && (k & 1) != (uint32_t)(s->parity == 2))) {
        c = dgxt_fail(x, out, s->usage, NULL, 0, NULL);
        dgxt_error_code(x, out, DGXT_EC_WRONGARGS, NULL, 0, true);
        return c;
    }
    if (!s->fn) {
        /* for runs only where it is written: it takes a script */
        return dgxt_fail(x, out, "a command that is compiled cannot run by a name known only at run time", NULL, 0, NULL);
    }
    return s->fn(x, w + 1, k, out);
}

/*
 * What dict for goes over: the pairs of the dictionary as a list of keys
 * and values, a key set twice shown once, so foreach {key value} reads
 * them one pair at a time. The list is a copy, so the dictionary may
 * change under the loop.
 */
int32_t dgxt_cmd_dict_pairs(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    (void)n;
    int32_t c = dict_of(x, &w[0], out);
    if (c) return c;
    if (dgxt_list_get(mem_of(x), &w[0], &err) != DGXT_OK) return dgxt_fail_nomem(out);
    *out = dgxt_ref(w[0]);
    return DGX_TCL_OK;
}

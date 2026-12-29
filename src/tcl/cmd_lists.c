/*
 * cmd_lists.c
 *
 *  The core commands on lists, at run time: lrange, linsert, lreplace,
 *  lset, lsearch, lsort, lreverse, lrepeat, lassign, join, split and
 *  concat, and lmap when it is reached by a name known only when it runs.
 *  lmap itself is compiled with foreach (compile_lists.c).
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

static int32_t ok(dgxt_value_t *out)
{
    *out = dgxt_value_empty();
    return DGX_TCL_OK;
}

/* the text of a word; a list made by list has it made now, which may take memory */
static int32_t text_of(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_text_of(mem_of(x), v, t) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* an error quoting the whole text of a word, with its code */
static int32_t fail_word(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, dgxt_value_t v, const char *after, dgxt_ecode_t ec)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    if (c) return c;
    c = dgxt_fail(x, out, before, t.bytes, t.len, after);
    dgxt_error_code(x, out, ec, t.bytes, 0, false);
    return c;
}

/* an error of a fixed message */
static int32_t fail_text(dgxt_ctx_t *x, dgxt_value_t *out, const char *message)
{
    return dgxt_fail(x, out, message, NULL, 0, NULL);
}

/* an option of lsort or lsearch without its value: TCL ARGUMENT MISSING */
static int32_t missing(dgxt_ctx_t *x, dgxt_value_t *out, const char *message)
{
    int32_t c = fail_text(x, out, message);
    dgxt_error_code(x, out, DGXT_EC_ARG_MISSING, NULL, 0, true);
    return c;
}

/* an error of lsort or lsearch of a fixed message and the fixed words of its code */
static int32_t sort_fail(dgxt_ctx_t *x, dgxt_value_t *out, const char *message, const char *code)
{
    int32_t c = fail_text(x, out, message);
    dgxt_error_code_value(x, out, DGXT_EC_CUSTOM, dgxt_value_ctext(code, (uint32_t)strlen(code)));
    return c;
}

static int32_t bad_index(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *out)
{
    return fail_word(x, out, "bad index \"", v, "\": must be integer?[+-]integer? or end?[+-]integer?", DGXT_EC_INDEX);
}

/* reads a word as a list in place */
static int32_t list_of(dgxt_ctx_t *x, dgxt_value_t *v, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    return dgxt_list_get(mem_of(x), v, &err) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_status(x, out, &err);
}

/* the value of an index word; end stands for endval */
static int32_t index_val(dgxt_ctx_t *x, dgxt_value_t v, int64_t endval, int64_t *i, dgxt_value_t *out)
{
    if (v.kind == DGXT_INT) {
        *i = v.i;
        return DGX_TCL_OK;
    }
    dgxt_text_t  t;
    dgxt_index_t ix;
    int32_t      c = text_of(x, v, &t, out);
    if (c) return c;
    if (!dgxt_index_parse(t.bytes, t.len, &ix)) return bad_index(x, v, out);
    *i = ix.end ? endval + ix.off : ix.off;
    return DGX_TCL_OK;
}

/* a list with room for `total` more elements, in *l, which holds nothing yet */
static int32_t list_room(dgxt_ctx_t *x, dgxt_value_t *l, size_t total, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    *l               = dgxt_value_empty();
    if (total && (total > UINT32_MAX || dgxt_list_unique(mem_of(x), l, total, &err) != DGXT_OK)) return dgxt_fail_nomem(out);
    return DGX_TCL_OK;
}

/* adds a reference to v and puts it at the end of a list made by list_room() */
static void list_put(dgxt_value_t *l, dgxt_value_t v)
{
    l->list->items[l->list->count++] = dgxt_ref(v);
}

/* the list of src with the nins values of ins in place of the skip elements from at on */
static int32_t splice(dgxt_ctx_t *x, dgxt_value_t src, size_t at, size_t skip, const dgxt_value_t *ins, size_t nins, dgxt_value_t *out)
{
    size_t       count = dgxt_list_count(src), total = count - skip + nins;
    dgxt_value_t l;
    int32_t      c = list_room(x, &l, total, out);
    if (c) return c;
    for (size_t i = 0; i < at; i++)
        list_put(&l, dgxt_list_item(src, i));
    for (size_t i = 0; i < nins; i++)
        list_put(&l, ins[i]);
    for (size_t i = at + skip; i < count; i++)
        list_put(&l, dgxt_list_item(src, i));
    *out = l;
    return DGX_TCL_OK;
}

/* the list of the elements from..to-1 of src */
static int32_t sub_list(dgxt_ctx_t *x, dgxt_value_t src, size_t from, size_t to, dgxt_value_t *out)
{
    dgxt_value_t l;
    int32_t      c = list_room(x, &l, to - from, out);
    if (c) return c;
    for (size_t i = from; i < to; i++)
        list_put(&l, dgxt_list_item(src, i));
    *out = l;
    return DGX_TCL_OK;
}

/* ---- lrange, linsert, lreplace, lreverse, lrepeat ----------------------- */

/* lrange list first last */
int32_t dgxt_cmd_lrange(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    int64_t first, last;
    int32_t c;
    (void)n;
    if ((c = list_of(x, &w[0], out))) return c;
    int64_t count = (int64_t)dgxt_list_count(w[0]);
    if ((c = index_val(x, w[1], count - 1, &first, out)) || (c = index_val(x, w[2], count - 1, &last, out))) return c;
    if (first < 0) first = 0;
    if (last >= count) last = count - 1;
    if (first > last) return ok(out);
    return sub_list(x, w[0], (size_t)first, (size_t)last + 1, out);
}

/* linsert list index ?element ...?: end is the place after the last element */
int32_t dgxt_cmd_linsert(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    int64_t at;
    int32_t c;
    if ((c = list_of(x, &w[0], out))) return c;
    int64_t count = (int64_t)dgxt_list_count(w[0]);
    if ((c = index_val(x, w[1], count, &at, out))) return c;
    if (at < 0) at = 0;
    if (at > count) at = count;
    return splice(x, w[0], (size_t)at, 0, w + 2, n - 2, out);
}

/* lreplace list first last ?element ...? */
int32_t dgxt_cmd_lreplace(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    int64_t first, last;
    int32_t c;
    if ((c = list_of(x, &w[0], out))) return c;
    int64_t count = (int64_t)dgxt_list_count(w[0]);
    if ((c = index_val(x, w[1], count - 1, &first, out)) || (c = index_val(x, w[2], count - 1, &last, out))) return c;
    if (first < 0) first = 0;
    if (first > count) first = count;
    if (last >= count) last = count - 1;
    return splice(x, w[0], (size_t)first, last < first ? 0 : (size_t)(last - first + 1), w + 3, n - 3, out);
}

/* lreverse list */
int32_t dgxt_cmd_lreverse(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_value_t l;
    int32_t      c;
    (void)n;
    if ((c = list_of(x, &w[0], out))) return c;
    size_t count = dgxt_list_count(w[0]);
    /* an empty list is given back as it was written, " " as well, as in Tcl */
    if (!count) return *out = dgxt_ref(w[0]), DGX_TCL_OK;
    if ((c = list_room(x, &l, count, out))) return c;
    for (size_t i = count; i; i--)
        list_put(&l, dgxt_list_item(w[0], i - 1));
    *out = l;
    return DGX_TCL_OK;
}

/* lrepeat count ?value ...? */
int32_t dgxt_cmd_lrepeat(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_num_t   num;
    dgxt_value_t l;
    int32_t      c;
    switch (dgxt_num_of(w[0], &num)) {
    case DGXT_NUM_INT:
        break;
    case DGXT_NUM_OVERFLOW:
        /* a count past 32 bits, which Tcl 8.6 wraps around into one below 0 */
        return dgxt_fail_overflow(x, out);
    default:
        return fail_word(x, out, "expected integer but got \"", w[0], "\"", DGXT_EC_INTEGER);
    }
    if (num.i < 0) {
        c = fail_word(x, out, "bad count \"", w[0], "\": must be integer >= 0", DGXT_EC_NONE);
        DGXT_ERROR_CODE_TEXT(x, out, "TCL OPERATION LREPEAT NEGARG");
        return c;
    }
    size_t reps = (size_t)num.i, per = n - 1;
    if (!reps || !per) return ok(out);
    if (reps > UINT32_MAX / per) return dgxt_fail_nomem(out);
    if ((c = list_room(x, &l, reps * per, out))) return c;
    for (size_t i = 0; i < reps; i++)
        for (size_t j = 1; j <= per; j++)
            list_put(&l, w[j]);
    *out = l;
    return DGX_TCL_OK;
}

/* ---- lset, lassign ------------------------------------------------------ */

/* a list lset goes through, with the place in it of the element it goes on to */
typedef struct
{
    dgxt_value_t list; /* a reference of ours, or none once it has gone into the result */
    int64_t      at;
    bool         taken; /* the list was taken out of the list above, whose element is none meanwhile */
} level_t;

/*
 * lset listVar ?index ...? value: a single index word is a list of
 * indexes, unless it is no list. An index may name the place after the
 * last element, which appends; below that place is an empty list. The
 * lists on the way down are found first, then rebuilt from the deepest up,
 * each one copied unless nothing else holds it.
 */
/* the value taken out of a variable given back, its reference with it, as no write: after an error */
static void give_back(dgxt_ctx_t *x, dgxt_value_t name, dgxt_value_t v)
{
    dgxt_value_t r;
    dgxt_var_named(x, DGXT_VAR_STORE, name, &v, 1, DGXT_VAR_QUIET, &r);
    dgxt_drop(mem_of(x), r);
    dgxt_drop(mem_of(x), v);
}

static __attribute__((noinline)) int32_t lset_long(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t         *m          = mem_of(x);
    dgxt_value_t        index_list = dgxt_value_empty(), cur, value = w[n - 1], result, was = dgxt_value_none();
    const dgxt_value_t *ixs = w + 1;
    level_t             small[8], *lv = small;
    size_t              nix = n - 2, built = 0;
    int32_t             c;
    bool                taken;
    if (n == 3 && w[1].kind != DGXT_INT) {
        /* a word that is no list is one index, to be found bad, or good, below */
        index_list        = dgxt_ref(w[1]);
        dgxt_error_t  err = {0};
        dgxt_status_t st  = dgxt_list_get(m, &index_list, &err);
        if (st == DGXT_ERR_NOMEM) {
            c = dgxt_fail_nomem(out);
            goto done;
        }
        if (st == DGXT_OK) {
            ixs = NULL;
            nix = dgxt_list_count(index_list);
        }
    }
    /*
     * The list is taken out of the variable, so that a list only the variable held is changed in place; the variable
     * gets it back on an error, and the new list when it is made, before any script runs. A value that is no list
     * yet, which reading it as one would change, is given back as it was: a structure, a dictionary, a text.
     */
    if ((c = dgxt_var_take(x, DGXT_VAR_LOAD_LIST, w[0], &taken, &cur))) {
        *out = cur; /* the message */
        goto done;
    }
    if (taken && cur.kind != DGXT_LIST) was = dgxt_ref(cur);
    if (!nix) {
        dgxt_drop(m, cur);
        c = dgxt_var_named(x, DGXT_VAR_STORE, w[0], &value, 1, 0, out);
        goto done;
    }
    if (nix > sizeof small / sizeof small[0] && !(lv = dgxt_alloc(m, nix * sizeof *lv))) {
        if (taken) give_back(x, w[0], was.kind != DGXT_NONE ? dgxt_ref(was) : dgxt_ref(cur));
        dgxt_drop(m, cur);
        lv = small;
        c  = dgxt_fail_nomem(out);
        goto done;
    }
    lv[0].list  = cur;
    lv[0].taken = false;
    built       = 1;
    for (size_t k = 0; k < nix; k++) {
        if ((c = list_of(x, &lv[k].list, out))) goto cleanup;
        int64_t count = (int64_t)dgxt_list_count(lv[k].list);
        if ((c = index_val(x, ixs ? ixs[k] : dgxt_list_item(index_list, k), count - 1, &lv[k].at, out))) goto cleanup;
        if (lv[k].at < 0 || lv[k].at > count) {
            c = fail_text(x, out, "list index out of range");
            DGXT_ERROR_CODE_TEXT(x, out, "TCL OPERATION LSET BADINDEX");
            goto cleanup;
        }
        if (k + 1 < nix) {
            /*
             * The place after the last element holds a list of its own, empty so far. A list that is an element of
             * a list ours alone is taken out of it, to be changed in place too, and put back on an error; any other
             * element stays, as reading it as a list would change it.
             */
            dgxt_value_t *item = lv[k].at == count ? NULL : &lv[k].list.list->items[lv[k].at];
            lv[k + 1].taken    = item && item->kind == DGXT_LIST && lv[k].list.kind == DGXT_LIST && lv[k].list.list->refs == 1;
            lv[k + 1].list     = !item ? dgxt_value_empty() : lv[k + 1].taken ? *item : dgxt_ref(*item);
            if (lv[k + 1].taken) *item = dgxt_value_none();
            built++;
        }
    }
    result = dgxt_ref(value);
    for (size_t k = nix; k; k--) {
        dgxt_error_t err = {0};
        dgxt_value_t l   = lv[k - 1].list;
        int64_t      at  = lv[k - 1].at;
        bool         add = at == (int64_t)dgxt_list_count(l);
        if (dgxt_list_unique(m, &l, add, &err) != DGXT_OK) {
            c = dgxt_fail_nomem(out);
            break;
        }
        if (add) l.list->items[l.list->count++] = result;
        else {
            dgxt_drop(m, l.list->items[at]);
            l.list->items[at] = result;
        }
        lv[k - 1].list = dgxt_value_none();
        result         = l;
    }
    /* the variable and the result each take a reference of their own; a write refused leaves the variable as it is */
    if (!c) c = dgxt_var_named(x, DGXT_VAR_STORE, w[0], &result, 1, 0, out);
    dgxt_drop(m, result);
cleanup:
    /* an error before the lists taken out were changed: each list above has its element again, the variable its list */
    for (size_t k = built; c && k-- > 1;)
        if (lv[k].taken && lv[k - 1].list.kind != DGXT_NONE) {
            lv[k - 1].list.list->items[lv[k - 1].at] = lv[k].list;
            lv[k].list                               = dgxt_value_none();
        }
    if (c && lv[0].list.kind != DGXT_NONE && taken) {
        give_back(x, w[0], was.kind != DGXT_NONE ? dgxt_ref(was) : lv[0].list);
        if (was.kind != DGXT_NONE) dgxt_drop(m, lv[0].list);
        lv[0].list = dgxt_value_none();
    }
    for (size_t k = 0; k < built; k++)
        dgxt_drop(m, lv[k].list);
    if (lv != small) dgxt_free(m, lv, nix * sizeof *lv);
done:
    dgxt_drop(m, was);
    dgxt_drop(m, index_list);
    return c;
}

DGXT_STEP int32_t dgxt_cmd_lset(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    bool set = false;
    if (n > 2) {
        int32_t c = dgxt_var_set_item(x, w[0], w + 1, n - 2, w[n - 1], &set, out);
        if (c || set) return c;
    }
    return lset_long(x, w, n, out);
}

/*
 * lassign list ?varName ...?: the variables take the elements in order,
 * the empty string where the list has no more; the result is the elements
 * left over.
 */
int32_t dgxt_cmd_lassign(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x);
    dgxt_value_t list;
    int32_t      c;
    if ((c = list_of(x, &w[0], out))) return c;
    list         = dgxt_ref(w[0]);
    size_t count = dgxt_list_count(list), vars = n - 1;
    for (size_t i = 0; i < vars; i++) {
        dgxt_value_t v = i < count ? dgxt_list_item(list, i) : dgxt_value_empty(), res;
        if ((c = dgxt_var_named(x, DGXT_VAR_STORE, w[1 + i], &v, 1, DGXT_VAR_ASIDE, &res))) {
            *out = res;
            dgxt_drop(m, list);
            return c;
        }
        dgxt_drop(m, res);
    }
    c = count <= vars ? ok(out) : sub_list(x, list, vars, count, out);
    dgxt_drop(m, list);
    return c;
}

/* ---- join, split, concat ------------------------------------------------ */

/* join list ?joinString?: the texts of the elements, one joinString between each two */
int32_t dgxt_cmd_join(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t, sep = {.bytes = " ", .len = 1};
    int32_t     c;
    if ((c = list_of(x, &w[0], out)) || (n == 2 && (c = text_of(x, w[1], &sep, out)))) return c;
    size_t count = dgxt_list_count(w[0]), total = 0;
    if (!count) return ok(out);
    /* the sum is checked before it can wrap around, as it would on 32 bits */
    for (size_t i = 0; i < count; i++) {
        if (dgxt_text_of(mem_of(x), dgxt_list_item(w[0], i), &t) != DGXT_OK || t.len > SIZE_MAX / 2 - total) return dgxt_fail_nomem(out);
        total += t.len;
    }
    if (sep.len && count - 1 > (SIZE_MAX / 2 - total) / sep.len) return dgxt_fail_nomem(out);
    total += (count - 1) * sep.len;
    if (!total) return ok(out);
    dgxt_str_t *s = dgxt_str_alloc(mem_of(x), total);
    if (!s) return dgxt_fail_nomem(out);
    size_t at = 0;
    for (size_t i = 0; i < count; i++) {
        if (i) memcpy(s->bytes + at, sep.bytes, sep.len), at += sep.len;
        dgxt_text_of(mem_of(x), dgxt_list_item(w[0], i), &t);
        memcpy(s->bytes + at, t.bytes, t.len);
        at += t.len;
    }
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_OK;
}

/* whether the character at text[0] is one of those of set */
static bool in_set(const char *text, size_t clen, const char *set, size_t slen)
{
    for (size_t k = 0; k < slen;) {
        uint32_t cp;
        size_t   step = dgxt_utf8_get(set + k, slen - k, &cp);
        if (step == clen && !memcmp(set + k, text, clen)) return true;
        k += step;
    }
    return false;
}

/* the place of the first character from s[k] on that is one of set, whose starts are given, and its bytes in *step; len when there is none */
static size_t next_in_set(const char *s, size_t len, size_t k, const dgxt_text_t *set, const dgxt_starts_t *starts, size_t *step)
{
    for (size_t n = 1; k < len; k += n, n = 1) {
        unsigned char c = (unsigned char)s[k];
        if (!dgxt_starts_has(starts, c)) continue;
        if (c >= 0x80) {
            uint32_t cp;
            n = dgxt_utf8_get(s + k, len - k, &cp);
            if (!in_set(s + k, n, set->bytes, set->len)) continue;
        }
        *step = n;
        break;
    }
    return k;
}

/* split string ?splitChars?: at each of the characters; with none, into characters */
int32_t dgxt_cmd_split(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    static const char blanks[] = " \t\n\r";
    dgxt_text_t       str, set = {.bytes = blanks, .len = 4};
    dgxt_starts_t     starts = {{0}};
    dgxt_value_t      l;
    int32_t           c;
    if ((c = text_of(x, w[0], &str, out))) return c;
    if (n == 2 && (c = text_of(x, w[1], &set, out))) return c;
    const char *s   = str.bytes;
    size_t      len = str.len, pieces = 1, step = 1;
    if (!len) return ok(out);
    for (size_t k = 0; k < set.len; k++)
        dgxt_starts_add(&starts, (unsigned char)set.bytes[k]);
    if (!set.len) pieces = dgxt_utf8_count(s, len);
    else
        for (size_t k = 0; (k = next_in_set(s, len, k, &set, &starts, &step)) < len; k += step)
            pieces++;
    if ((c = list_room(x, &l, pieces, out))) return c;
    for (size_t from = 0; pieces--;) {
        size_t to, next;
        if (set.len) {
            to   = next_in_set(s, len, from, &set, &starts, &step);
            next = to + step;
        } else {
            uint32_t cp;
            to = next = from + ((unsigned char)s[from] < 0x80 ? 1 : dgxt_utf8_get(s + from, len - from, &cp));
        }
        if (dgxt_str_new(mem_of(x), s + from, to - from, &l.list->items[l.list->count]) != DGXT_OK) {
            dgxt_drop(mem_of(x), l);
            return dgxt_fail_nomem(out);
        }
        l.list->count++;
        from = next;
    }
    *out = l;
    return DGX_TCL_OK;
}

static bool is_space(char ch)
{
    return ch == ' ' || (ch >= '\t' && ch <= '\r');
}

/*
 * The part of a text concat joins: white space off both ends, except that
 * a white space character that follows a backslash is kept. Returns the
 * start; *len is the length left.
 */
static const char *concat_trim(const char *s, size_t *len)
{
    size_t n = *len;
    while (n && is_space(*s))
        s++, n--;
    size_t end = n;
    while (end && is_space(s[end - 1]))
        end--;
    if (end && end < n && s[end - 1] == '\\') end++;
    *len = end;
    return s;
}

/* whether a word of concat is a list with no text of its own, as list makes one, or empty */
static bool concat_list(dgxt_value_t v)
{
    return v.kind == DGXT_EMPTY || (v.kind == DGXT_LIST && v.list->text.kind == DGXT_NONE);
}

/*
 * concat ?arg ...?: the arguments trimmed and joined with single spaces,
 * empty ones left out. When each of them is a list with no text of its
 * own, or empty, the result is the list of all their elements, with no
 * text of its own either, as Tcl makes it: eval and uplevel then run it as
 * one command. Not when a list after the first begins with an element that
 * begins with #: the text of such a list writes that element in braces,
 * which the text of the joined list would not, so the texts are joined,
 * as Tcl joins them then.
 */
int32_t dgxt_cmd_concat(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    size_t      total = 0, used = 0, last = 0;
    int32_t     c;
    uint32_t    lists = 0;
    for (; lists < n && concat_list(w[lists]); lists++) {
        if (!dgxt_list_count(w[lists])) continue;
        if (used++ && dgxt_text_peek(dgxt_list_item(w[lists], 0), &t) && t.len && t.bytes[0] == '#') break;
        /*
         * the most a list holds, checked before the sum can wrap around, as it would on 32 bits; their texts, which
         * would be joined, are longer still
         */
        if (dgxt_list_count(w[lists]) > UINT32_MAX - total) return dgxt_fail_nomem(out);
        total += dgxt_list_count(w[lists]);
        last = lists;
    }
    if (lists == n) {
        dgxt_mem_t  *m   = mem_of(x);
        dgxt_error_t err = {0};
        if (!total) return ok(out);
        /* one list stays as it is */
        if (used == 1) {
            *out = dgxt_ref(w[last]);
            return DGX_TCL_OK;
        }
        dgxt_value_t l = dgxt_value_empty();
        if (dgxt_list_unique(m, &l, total, &err) != DGXT_OK) return dgxt_fail_nomem(out);
        for (uint32_t i = 0; i < n; i++)
            for (size_t j = 0, count = dgxt_list_count(w[i]); j < count; j++)
                l.list->items[l.list->count++] = dgxt_ref(dgxt_list_item(w[i], j));
        *out = l;
        return DGX_TCL_OK;
    }
    total = used = last = 0;
    for (uint32_t i = 0; i < n; i++) {
        if ((c = text_of(x, w[i], &t, out))) return c;
        size_t len = t.len;
        concat_trim(t.bytes, &len);
        if (!len) continue;
        /* the sum is checked before it can wrap around, as it would on 32 bits */
        if (len >= SIZE_MAX / 2 - total) return dgxt_fail_nomem(out);
        total += len + (used > 0);
        used++;
        last = i;
    }
    if (!used) return ok(out);
    if (used == 1) {
        /* one argument stays as it is when nothing is trimmed from it */
        text_of(x, w[last], &t, out);
        size_t len = t.len;
        concat_trim(t.bytes, &len);
        if (len == t.len) {
            *out = dgxt_ref(w[last]);
            return DGX_TCL_OK;
        }
    }
    dgxt_str_t *s = dgxt_str_alloc(mem_of(x), total);
    if (!s) return dgxt_fail_nomem(out);
    size_t at = 0;
    for (uint32_t i = 0; i < n; i++) {
        dgxt_text_of(mem_of(x), w[i], &t);
        size_t      len  = t.len;
        const char *from = concat_trim(t.bytes, &len);
        if (!len) continue;
        if (at) s->bytes[at++] = ' ';
        memcpy(s->bytes + at, from, len);
        at += len;
    }
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_OK;
}

/* lmap is compiled where it is written; a name known only at run time cannot reach it */
int32_t dgxt_cmd_lmap(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    (void)w, (void)n;
    return fail_text(x, out, "a command that is compiled cannot run by a name known only at run time");
}

/* ---- Options, comparison and matching of lsort and lsearch -------------- */

/*
 * The option an argument names, a unique beginning of one of names being
 * enough, as Tcl takes them; names ends with NULL and is in the order
 * Tcl's message gives. Returns the number in *which, or an error with the
 * message of Tcl.
 */
static int32_t option_of(dgxt_ctx_t *x, dgxt_value_t v, const char *const *names, int *which, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c     = text_of(x, v, &t, out);
    int         found = -1, count = 0;
    if (c) return c;
    for (int i = 0; names[i]; i++) {
        size_t len = strlen(names[i]);
        if (t.len > len || memcmp(names[i], t.bytes, t.len)) continue;
        found = i;
        if (t.len == len) {
            count = 1;
            break;
        }
        count++;
    }
    if (count == 1 && t.len) {
        *which = found;
        return DGX_TCL_OK;
    }
    /* the message lists the names, the last after "or" */
    char   after[400] = "\": must be ";
    size_t at         = strlen(after);
    for (int i = 0; names[i]; i++) {
        const char *sep = !i ? "" : names[i + 1] ? ", " : ", or ";
        size_t      sl = strlen(sep), nl = strlen(names[i]);
        if (at + sl + nl + 1 > sizeof after) break;
        memcpy(after + at, sep, sl);
        memcpy(after + at + sl, names[i], nl);
        at += sl + nl;
    }
    after[at] = 0;
    c         = dgxt_fail(x, out, count ? "ambiguous option \"" : "bad option \"", t.bytes, t.len, after);
    dgxt_error_code(x, out, DGXT_EC_OPTION, t.bytes, t.len, false);
    return c;
}

typedef enum
{
    SORT_ASCII,
    SORT_DICT,
    SORT_INT,
    SORT_REAL,
} sortmode_t;

typedef struct
{
    sortmode_t mode;
    bool       nocase, decreasing;
    bool       wide; /* -integer: a key made is an int64_t, so that all are compared in 64 bits */
} order_t;

/* what an element is sorted or looked up by: its value, with the number when the order is by numbers, else the place of its text */
typedef struct
{
    dgxt_value_t v; /* a reference of ours */
    union
    {
        int64_t    i; /* -integer: of 32 bits or of 64 */
        dgxt_num_t n; /* -real: an integer stays one, since a float holds no integer above 2^24 exactly */
        struct
        {
            const char *bytes; /* NULL for a number, whose text is made each time it is needed */
            uint32_t    len;
        } t;
    };
} skey_t;

/* a character in lower case */
static uint32_t fold(uint32_t cp)
{
    return cp < 0x80 ? (cp >= 'A' && cp <= 'Z' ? cp + ('a' - 'A') : cp) : dgxt_uc_lower(cp);
}

/* makes the key of a value, a reference taken; an error when the order is by numbers and the value is none */
static int32_t key_make(dgxt_ctx_t *x, order_t *o, dgxt_value_t v, skey_t *k, dgxt_value_t *out)
{
    dgxt_num_t  num;
    dgxt_text_t t;
    k->v = dgxt_value_none();
    if (o->mode == SORT_INT || o->mode == SORT_REAL) {
        dgxt_num_kind_t kind = dgxt_num_of(v, &num);
        if (DGXT_IS_WIDE(v.kind) && (kind == DGXT_NUM_OVERFLOW || o->mode == SORT_INT)) {
            /* -real compares an int64_t past 32 bits as the float nearest to it */
            if (o->mode == SORT_INT) k->i = dgxt_wide_get(v), o->wide = true;
            else k->n = (dgxt_num_t){.kind = DGXT_NUM_FLOAT, .f = (float)dgxt_wide_get(v)};
            k->v = dgxt_ref(v);
            return DGX_TCL_OK;
        }
        if (kind == DGXT_NUM_OVERFLOW && o->mode == SORT_INT) return dgxt_fail_overflow(x, out);
        if (kind == DGXT_NUM_NONE || kind == DGXT_NUM_OVERFLOW || (kind == DGXT_NUM_FLOAT && o->mode == SORT_INT))
            return fail_word(x, out, o->mode == SORT_INT ? "expected integer but got \"" : "expected floating-point number but got \"", v, "\"",
                             DGXT_EC_NUMBER);
        if (o->mode == SORT_INT) k->i = num.i;
        else {
            k->n = num;
            if (kind == DGXT_NUM_FLOAT && num.f != num.f) {
                int32_t c = fail_text(x, out, "floating point value is Not a Number");
                dgxt_error_code(x, out, DGXT_EC_NAN, NULL, 0, true);
                return c;
            }
        }
    } else {
        /* the text is made now and kept with the value */
        if (text_of(x, v, &t, out)) return DGX_TCL_ERROR;
        k->t.bytes = t.bytes == t.buf ? NULL : t.bytes;
        k->t.len   = (uint32_t)t.len;
    }
    k->v = dgxt_ref(v);
    return DGX_TCL_OK;
}

static bool is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

/* the order of a dictionary: numbers inside the text count as numbers, case counts last */
static int dict_cmp(const char *a, size_t al, const char *b, size_t bl)
{
    size_t i = 0, j = 0;
    int    second = 0;
    for (;;) {
        if (i < al && j < bl && is_digit(a[i]) && is_digit(b[j])) {
            int zeros = 0;
            while (b[j] == '0' && j + 1 < bl && is_digit(b[j + 1]))
                j++, zeros--;
            while (a[i] == '0' && i + 1 < al && is_digit(a[i + 1]))
                i++, zeros++;
            if (!second) second = zeros;
            /* the digits are compared by their count, then one by one, with no conversion */
            int diff = 0;
            for (;;) {
                if (!diff) diff = (unsigned char)a[i] - (unsigned char)b[j];
                i++, j++;
                bool bd = j < bl && is_digit(b[j]), ad = i < al && is_digit(a[i]);
                if (!bd) {
                    if (ad) return 1;
                    if (diff) return diff;
                    break;
                }
                if (!ad) return -1;
            }
            continue;
        }
        if (i < al && j < bl) {
            uint32_t ca, cb;
            i += dgxt_utf8_get(a + i, al - i, &ca);
            j += dgxt_utf8_get(b + j, bl - j, &cb);
            int diff = (int)fold(ca) - (int)fold(cb);
            if (diff) return diff;
            if (!second) {
                if (dgxt_uc_is(DGXT_UC_UPPER, ca) && dgxt_uc_is(DGXT_UC_LOWER, cb)) second = -1;
                else if (dgxt_uc_is(DGXT_UC_UPPER, cb) && dgxt_uc_is(DGXT_UC_LOWER, ca)) second = 1;
            }
            continue;
        }
        int diff = (i < al ? (unsigned char)a[i] : 0) - (j < bl ? (unsigned char)b[j] : 0);
        return diff ? diff : second;
    }
}

/* the text of a key, made when the key was */
static inline void key_text(const skey_t *k, dgxt_text_t *t)
{
    t->bytes = k->t.bytes;
    t->len   = k->t.len;
    if (!t->bytes) dgxt_text_peek(k->v, t);
}

/* the order of two keys, without the direction */
static int key_cmp(const order_t *o, const skey_t *a, const skey_t *b)
{
    dgxt_text_t ta, tb;
    switch (o->mode) {
    case SORT_INT:
        if (o->wide) return a->i < b->i ? -1 : a->i > b->i;
        return (int32_t)a->i < (int32_t)b->i ? -1 : (int32_t)a->i > (int32_t)b->i;
    case SORT_REAL:
        return dgxt_num_cmp(&a->n, &b->n); /* never 2: a NaN makes no key */
    default:
        break;
    }
    key_text(a, &ta);
    key_text(b, &tb);
    if (o->mode == SORT_DICT) return dict_cmp(ta.bytes, ta.len, tb.bytes, tb.len);
    if (!o->nocase) {
        size_t n = ta.len < tb.len ? ta.len : tb.len;
        int    r = n ? memcmp(ta.bytes, tb.bytes, n) : 0;
        return r ? (r < 0 ? -1 : 1) : ta.len < tb.len ? -1 : ta.len > tb.len;
    }
    size_t i = 0, j = 0;
    while (i < ta.len && j < tb.len) {
        uint32_t ca, cb;
        i += dgxt_utf8_get(ta.bytes + i, ta.len - i, &ca);
        j += dgxt_utf8_get(tb.bytes + j, tb.len - j, &cb);
        if (ca != cb && fold(ca) != fold(cb)) return fold(ca) < fold(cb) ? -1 : 1;
    }
    return i < ta.len ? 1 : j < tb.len ? -1 : 0;
}

/* the element a list of indexes selects out of nested lists, the places it went through in path unless NULL; the error names the sublist that lacks
 * it */
static int32_t sub_select(dgxt_ctx_t *x, dgxt_value_t elem, const dgxt_value_t *ixs, size_t nix, int64_t *path, dgxt_value_t *res, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_value_t cur = dgxt_ref(elem);
    int32_t      c   = DGX_TCL_OK;
    for (size_t k = 0; k < nix && !c; k++) {
        int64_t i;
        /* mostly a place in a list in memory */
        if (cur.kind == DGXT_LIST && ixs[k].kind == DGXT_INT) i = ixs[k].i;
        else if ((c = list_of(x, &cur, out)) || (c = index_val(x, ixs[k], (int64_t)dgxt_list_count(cur) - 1, &i, out))) break;
        if (i < 0 || i >= (int64_t)dgxt_list_count(cur)) {
            char        num[DGXT_NUM_TEXT_MAX], before[64] = "element ";
            dgxt_text_t t;
            size_t      nl = dgxt_num_int_text((int32_t)i, num);
            memcpy(before + 8, num, nl);
            memcpy(before + 8 + nl, " missing from sublist \"", 24);
            if ((c = text_of(x, cur, &t, out))) break;
            c = dgxt_fail(x, out, before, t.bytes, t.len, "\"");
            DGXT_ERROR_CODE_TEXT(x, out, "TCL OPERATION LSORT INDEXFAILED");
            break;
        }
        if (path) {
            /* as Tcl gives them: a place counted from the end shows one more than it is */
            dgxt_text_t  t;
            dgxt_index_t ix;
            dgxt_text_peek(ixs[k], &t);
            path[k] = dgxt_index_parse(t.bytes, t.len, &ix) && ix.end ? i + 1 : i;
        }
        dgxt_value_t next = dgxt_ref(dgxt_list_item(cur, (size_t)i));
        dgxt_drop(m, cur);
        cur = next;
    }
    if (c) dgxt_drop(m, cur);
    else *res = cur;
    return c;
}

/* the words of the value of -index, read as a list, each of them checked to be an index */
static int32_t index_option(dgxt_ctx_t *x, dgxt_value_t *list, dgxt_value_t *out)
{
    int32_t c = list_of(x, list, out);
    for (size_t k = 0; !c && k < dgxt_list_count(*list); k++) {
        dgxt_text_t  t;
        dgxt_index_t ix;
        if ((c = text_of(x, dgxt_list_item(*list, k), &t, out))) break;
        if (!dgxt_index_parse(t.bytes, t.len, &ix)) c = bad_index(x, dgxt_list_item(*list, k), out);
        else if (ix.end ? ix.off > 0 : ix.off < 0) {
            /* a place that lies outside every list */
            c = dgxt_fail(x, out, "index \"", t.bytes, t.len, "\" cannot select an element from any list");
            DGXT_ERROR_CODE_TEXT(x, out, "TCL VALUE INDEXOUTOFRANGE");
        }
    }
    return c;
}

/* ---- lsort -------------------------------------------------------------- */

/* a stable merge sort of the n numbers in a, tmp being as long; returns the one that holds the result */
static uint32_t *merge_sort(uint32_t *a, uint32_t *tmp, size_t n, const skey_t *keys, const order_t *o)
{
    for (size_t width = 1; width < n; width *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * width) {
            size_t mid = lo + width < n ? lo + width : n, hi = lo + 2 * width < n ? lo + 2 * width : n, i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                int order = key_cmp(o, &keys[a[i]], &keys[a[j]]);
                tmp[k++]  = (o->decreasing ? -order : order) <= 0 ? a[i++] : a[j++];
            }
            while (i < mid)
                tmp[k++] = a[i++];
            while (j < hi)
                tmp[k++] = a[j++];
        }
        uint32_t *t = a;
        a           = tmp;
        tmp         = t;
    }
    return a;
}

/*
 * lsort ?-option ...? list: the options of Tcl 8.6 but -command, which
 * would run a script of the caller from inside the sort.
 */
int32_t dgxt_cmd_lsort(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    enum
    {
        O_ASCII,
        O_COMMAND,
        O_DEC,
        O_DICT,
        O_INC,
        O_INDEX,
        O_INDICES,
        O_INTEGER,
        O_NOCASE,
        O_REAL,
        O_STRIDE,
        O_UNIQUE
    };
    static const char *const names[] = {"-ascii",   "-command", "-decreasing", "-dictionary", "-increasing", "-index", "-indices",
                                        "-integer", "-nocase",  "-real",       "-stride",     "-unique",     NULL};
    dgxt_mem_t              *m       = mem_of(x);
    order_t                  ord     = {.mode = SORT_ASCII};
    bool                     unique = false, indices = false;
    dgxt_value_t             index_list = dgxt_value_empty();
    size_t                   stride     = 1;
    int32_t                  c          = DGX_TCL_OK;
    uint32_t                *a          = NULL;
    skey_t                  *keys       = NULL;
    size_t                   groups = 0, block = 0, made = 0; /* made: the keys to release */
    for (uint32_t i = 0; i + 1 < n && !c; i++) {
        int which;
        if ((c = option_of(x, w[i], names, &which, out))) break;
        switch (which) {
        case O_ASCII:
            ord.mode = SORT_ASCII;
            break;
        case O_DICT:
            ord.mode = SORT_DICT;
            break;
        case O_INTEGER:
            ord.mode = SORT_INT;
            break;
        case O_REAL:
            ord.mode = SORT_REAL;
            break;
        case O_DEC:
            ord.decreasing = true;
            break;
        case O_INC:
            ord.decreasing = false;
            break;
        case O_NOCASE:
            ord.nocase = true;
            break;
        case O_UNIQUE:
            unique = true;
            break;
        case O_INDICES:
            indices = true;
            break;
        case O_COMMAND:
            if (i + 2 >= n) c = missing(x, out, "\"-command\" option must be followed by comparison command");
            else c = fail_text(x, out, "lsort -command is not supported");
            break;
        case O_INDEX:
            if (i + 2 >= n) {
                c = missing(x, out, "\"-index\" option must be followed by list index");
                break;
            }
            dgxt_drop(m, index_list);
            index_list = dgxt_ref(w[++i]);
            c          = index_option(x, &index_list, out);
            break;
        case O_STRIDE: {
            dgxt_num_t num;
            if (i + 2 >= n) {
                c = missing(x, out, "\"-stride\" option must be followed by stride length");
                break;
            }
            dgxt_num_kind_t kind = dgxt_num_of(w[++i], &num);
            if (kind == DGXT_NUM_OVERFLOW) c = dgxt_fail_overflow(x, out);
            else if (kind != DGXT_NUM_INT) c = fail_word(x, out, "expected integer but got \"", w[i], "\"", DGXT_EC_INTEGER);
            else if (num.i < 2) c = sort_fail(x, out, "stride length must be at least 2", "TCL OPERATION LSORT BADSTRIDE");
            else stride = (size_t)num.i;
            break;
        }
        }
    }
    if (c) goto done;
    if ((c = list_of(x, &w[n - 1], out))) goto done;
    size_t count = dgxt_list_count(w[n - 1]), nix = dgxt_list_count(index_list);
    size_t first = 0; /* the place in a group of the element the keys come from */
    if (stride > 1) {
        if (count % stride) {
            c = sort_fail(x, out, "list size must be a multiple of the stride length", "TCL OPERATION LSORT BADSTRIDE");
            goto done;
        }
        if (nix) {
            int64_t i;
            if ((c = index_val(x, dgxt_list_item(index_list, 0), (int64_t)stride - 1, &i, out))) goto done;
            if (i < 0 || i >= (int64_t)stride) {
                c = sort_fail(x, out, "when used with \"-stride\", the leading \"-index\" value must be within the group",
                              "TCL OPERATION LSORT BADINDEX");
                goto done;
            }
            first = (size_t)i;
        }
    }
    groups = count / stride;
    if (groups) {
        if (groups > UINT32_MAX || groups > SIZE_MAX / (sizeof *keys + 2 * sizeof *a)) {
            c = dgxt_fail_nomem(out);
            goto done;
        }
        block = groups * (sizeof *keys + 2 * sizeof *a);
        keys  = dgxt_alloc(m, block);
        if (!keys) {
            c = dgxt_fail_nomem(out);
            goto done;
        }
        a = (uint32_t *)(keys + groups);
        for (size_t i = 0; i < groups; i++)
            keys[i].v = dgxt_value_none();
        made = groups; /* all of them are released, those not made being none */
        /* the rest of the indexes go down into the element */
        size_t       skip = stride > 1 && nix ? 1 : 0, nr = nix - skip;
        dgxt_value_t rest[8], *r = rest;
        if (nr > 8 && !(r = dgxt_alloc(m, nr * sizeof *r))) c = dgxt_fail_nomem(out);
        for (size_t k = 0; r && k < nr; k++)
            r[k] = dgxt_list_item(index_list, skip + k);
        for (size_t g = 0; g < groups && !c; g++) {
            dgxt_value_t elem = dgxt_list_item(w[n - 1], g * stride + first), sel;
            if (nr) {
                if ((c = sub_select(x, elem, r, nr, NULL, &sel, out))) break;
                c = key_make(x, &ord, sel, &keys[g], out);
                dgxt_drop(m, sel);
            } else c = key_make(x, &ord, elem, &keys[g], out);
            a[g] = (uint32_t)g;
        }
        if (r && r != rest) dgxt_free(m, r, nr * sizeof *r);
        if (c) goto done;
        uint32_t *sorted = merge_sort(a, a + groups, groups, keys, &ord);
        size_t    kept   = groups;
        if (unique) {
            /* of keys that compare equal the last one stays */
            kept = 0;
            for (size_t i = 0; i < groups; i++)
                if (i + 1 == groups || key_cmp(&ord, &keys[sorted[i]], &keys[sorted[i + 1]]) != 0) sorted[kept++] = sorted[i];
        }
        dgxt_value_t l;
        if ((c = list_room(x, &l, kept * stride, out))) goto done;
        for (size_t i = 0; i < kept; i++) {
            for (size_t k = 0; k < stride; k++) {
                size_t at = (size_t)sorted[i] * stride + k;
                if (indices) l.list->items[l.list->count++] = dgxt_value_int((int32_t)at);
                else list_put(&l, dgxt_list_item(w[n - 1], at));
            }
        }
        *out = l;
    } else c = ok(out);
done:
    if (keys) {
        for (size_t i = 0; i < made; i++)
            dgxt_drop(m, keys[i].v);
        dgxt_free(m, keys, block);
    }
    dgxt_drop(m, index_list);
    return c;
}

/* ---- lsearch ------------------------------------------------------------ */

typedef enum
{
    SEARCH_GLOB,
    SEARCH_EXACT,
    SEARCH_SORTED,
} search_t;

/* what a search needs, with the pattern */
typedef struct
{
    order_t             ord;
    search_t            mode;
    bool                not_, bisect, subindices;
    skey_t              pat;
    dgxt_text_t         glob;
    const dgxt_value_t *ixs;
    size_t              nix;
} find_t;

/* the element to compare, or to give as a result when it is a part of the list element */
static int32_t find_part(dgxt_ctx_t *x, const find_t *f, dgxt_value_t elem, dgxt_value_t *part, dgxt_value_t *out)
{
    if (!f->nix) {
        *part = dgxt_ref(elem);
        return DGX_TCL_OK;
    }
    return sub_select(x, elem, f->ixs, f->nix, NULL, part, out);
}

/*
 * What -subindices gives where the element is not: the place of the element
 * and the places inside it that were looked at, as a list; where nothing was
 * found, -1 and the indexes as they were written.
 */
static int32_t find_path(dgxt_ctx_t *x, const find_t *f, dgxt_value_t list, int64_t at, dgxt_value_t *res, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x);
    dgxt_value_t l, part;
    int64_t      small[8], *path = small;
    int32_t      c;
    if (f->nix > 8 && !(path = dgxt_alloc(m, f->nix * sizeof *path))) return dgxt_fail_nomem(out);
    c = DGX_TCL_OK;
    if (at >= 0) c = sub_select(x, dgxt_list_item(list, (size_t)at), f->ixs, f->nix, path, &part, out);
    if (!c) {
        if (at >= 0) dgxt_drop(m, part);
        c = list_room(x, &l, 1 + f->nix, out);
    }
    if (!c) {
        l.list->items[l.list->count++] = dgxt_value_int((int32_t)at);
        for (size_t k = 0; k < f->nix; k++)
            if (at >= 0) l.list->items[l.list->count++] = dgxt_value_int((int32_t)path[k]);
            else list_put(&l, f->ixs[k]);
        *res = l;
    }
    if (path != small) dgxt_free(m, path, f->nix * sizeof *path);
    return c;
}

/* the order of the part of an element against the pattern, with the direction: set in *order; an error when the element is none */
static int32_t find_order(dgxt_ctx_t *x, find_t *f, dgxt_value_t part, int *order, dgxt_value_t *out)
{
    skey_t  k;
    int32_t c = key_make(x, &f->ord, part, &k, out);
    if (c) return c;
    *order = key_cmp(&f->ord, &k, &f->pat);
    dgxt_drop(mem_of(x), k.v);
    if (f->ord.decreasing) *order = -*order;
    return DGX_TCL_OK;
}

/* whether the part of an element matches the pattern, before -not is applied */
static int32_t find_match(dgxt_ctx_t *x, find_t *f, dgxt_value_t part, bool *match, dgxt_value_t *out)
{
    dgxt_text_t t;
    int         order;
    int32_t     c;
    if (f->mode == SEARCH_GLOB) {
        if ((c = text_of(x, part, &t, out))) return c;
        *match = dgxt_glob_match(f->glob.bytes, f->glob.len, t.bytes, t.len, f->ord.nocase);
        return DGX_TCL_OK;
    }
    if ((c = find_order(x, f, part, &order, out))) return c;
    *match = !order;
    return DGX_TCL_OK;
}

/* lsearch ?-option value ...? list pattern: all the options of Tcl 8.6 but -regexp */
int32_t dgxt_cmd_lsearch(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    enum
    {
        O_ALL,
        O_ASCII,
        O_BISECT,
        O_DEC,
        O_DICT,
        O_EXACT,
        O_GLOB,
        O_INC,
        O_INDEX,
        O_INLINE,
        O_INTEGER,
        O_NOCASE,
        O_NOT,
        O_REAL,
        O_REGEXP,
        O_SORTED,
        O_START,
        O_SUBINDICES
    };
    static const char *const names[] = {"-all",        "-ascii",  "-bisect", "-decreasing", "-dictionary", "-exact", "-glob",
                                        "-increasing", "-index",  "-inline", "-integer",    "-nocase",     "-not",   "-real",
                                        "-regexp",     "-sorted", "-start",  "-subindices", NULL};
    dgxt_mem_t              *m       = mem_of(x);
    find_t                   f       = {
                                .ord = {SORT_ASCII, false, false},
                                  .mode = SEARCH_GLOB, .pat = {.v = {.kind = DGXT_NONE}}
    };
    bool         all = false, inl = false;
    dgxt_value_t index_list = dgxt_value_empty(), result = dgxt_value_none(), start_word = dgxt_value_none();
    int32_t      c = DGX_TCL_OK;
    for (uint32_t i = 0; i + 2 < n && !c; i++) {
        int which;
        if ((c = option_of(x, w[i], names, &which, out))) break;
        switch (which) {
        case O_ALL:
            all = true;
            break;
        case O_ASCII:
            f.ord.mode = SORT_ASCII;
            break;
        case O_DICT:
            f.ord.mode = SORT_DICT;
            break;
        case O_INTEGER:
            f.ord.mode = SORT_INT;
            break;
        case O_REAL:
            f.ord.mode = SORT_REAL;
            break;
        case O_BISECT:
            f.bisect = true;
            f.mode   = SEARCH_SORTED;
            break;
        case O_DEC:
            f.ord.decreasing = true;
            break;
        case O_INC:
            f.ord.decreasing = false;
            break;
        case O_EXACT:
            f.mode = SEARCH_EXACT;
            break;
        case O_GLOB:
            f.mode = SEARCH_GLOB;
            break;
        case O_SORTED:
            f.mode = SEARCH_SORTED;
            break;
        case O_REGEXP:
            c = fail_text(x, out, "lsearch -regexp is not supported");
            break;
        case O_INLINE:
            inl = true;
            break;
        case O_NOCASE:
            f.ord.nocase = true;
            break;
        case O_NOT:
            f.not_ = true;
            break;
        case O_SUBINDICES:
            f.subindices = true;
            break;
        case O_INDEX:
            if (i + 3 >= n) {
                c = missing(x, out, "\"-index\" option must be followed by list index");
                break;
            }
            dgxt_drop(m, index_list);
            index_list = dgxt_ref(w[++i]);
            c          = index_option(x, &index_list, out);
            break;
        case O_START:
            if (i + 3 >= n) {
                c = missing(x, out, "missing starting index");
                break;
            }
            start_word = w[++i];
            break;
        }
    }
    if (c) goto done;
    if (f.bisect && (all || f.not_)) {
        c = sort_fail(x, out, "-bisect is not compatible with -all or -not", "TCL OPERATION LSEARCH BAD_OPTION_MIX");
        goto done;
    }
    if (f.subindices && !dgxt_list_count(index_list)) {
        c = sort_fail(x, out, "-subindices cannot be used without -index option", "TCL OPERATION LSEARCH BAD_OPTION_MIX");
        goto done;
    }
    if ((c = list_of(x, &w[n - 2], out))) goto done;
    size_t count = dgxt_list_count(w[n - 2]);
    if (index_list.kind == DGXT_LIST) {
        f.ixs = index_list.list->items;
        f.nix = index_list.list->count;
    }
    int64_t start = 0;
    if (start_word.kind != DGXT_NONE) {
        if ((c = index_val(x, start_word, (int64_t)count - 1, &start, out))) goto done;
        if (start < 0) start = 0;
    }
    /* with -all or -not a sorted list is searched as for -exact */
    if (f.mode == SEARCH_SORTED && (all || f.not_)) f.mode = SEARCH_EXACT;
    if (f.mode == SEARCH_GLOB) {
        if ((c = text_of(x, w[n - 1], &f.glob, out))) goto done;
    } else if ((c = key_make(x, &f.ord, w[n - 1], &f.pat, out))) goto done;

    dgxt_value_t list = w[n - 2];
    int64_t      at   = -1;
    if (all && (c = list_room(x, &result, 0, out))) goto done;
    if (start >= (int64_t)count) at = -1;
    else if (f.mode == SEARCH_SORTED) {
        /* binary search: lower is before the elements that precede or equal the pattern, upper at those that follow it */
        int64_t lower = start - 1, upper = (int64_t)count;
        while (lower + 1 != upper) {
            int64_t      mid = lower + (upper - lower) / 2;
            dgxt_value_t part;
            int          order;
            if ((c = find_part(x, &f, dgxt_list_item(list, (size_t)mid), &part, out))) goto done;
            c = find_order(x, &f, part, &order, out);
            dgxt_drop(m, part);
            if (c) goto done;
            if (order > 0) upper = mid;
            else if (order < 0) lower = mid;
            else if (f.bisect) lower = mid;
            else upper = mid;
        }
        if (f.bisect) at = lower;
        else if (upper < (int64_t)count) {
            dgxt_value_t part;
            bool         match;
            if ((c = find_part(x, &f, dgxt_list_item(list, (size_t)upper), &part, out))) goto done;
            c = find_match(x, &f, part, &match, out);
            dgxt_drop(m, part);
            if (c) goto done;
            if (match) at = upper;
        }
    } else {
        for (size_t i = (size_t)start; i < count; i++) {
            dgxt_value_t part;
            bool         match;
            if ((c = find_part(x, &f, dgxt_list_item(list, i), &part, out))) goto done;
            c = find_match(x, &f, part, &match, out);
            dgxt_drop(m, part);
            if (c) goto done;
            if (match == f.not_) continue;
            if (!all) {
                at = (int64_t)i;
                break;
            }
            dgxt_error_t err   = {0};
            dgxt_value_t item  = dgxt_value_int((int32_t)i), shown;
            bool         owned = inl || f.subindices;
            if (inl) {
                /* the element, or with -subindices the part of it that was looked at */
                if (f.subindices) {
                    if ((c = find_part(x, &f, dgxt_list_item(list, i), &shown, out))) goto done;
                } else shown = dgxt_ref(dgxt_list_item(list, i));
                item = shown;
            } else if (f.subindices && (c = find_path(x, &f, list, (int64_t)i, &item, out))) goto done;
            if (dgxt_list_append(m, &result, item, &err) != DGXT_OK) c = dgxt_fail_nomem(out);
            if (owned) dgxt_drop(m, item);
            if (c) goto done;
        }
    }
    if (all) {
        *out   = result;
        result = dgxt_value_none();
    } else if (inl) {
        if (at < 0) *out = dgxt_value_empty();
        else *out = dgxt_ref(dgxt_list_item(list, (size_t)at));
    } else if (f.subindices && start < (int64_t)count) c = find_path(x, &f, list, at, out, out);
    else *out = dgxt_value_int((int32_t)at);
done:
    dgxt_drop(m, result);
    if (f.pat.v.kind != DGXT_NONE) dgxt_drop(m, f.pat.v);
    dgxt_drop(m, index_list);
    return c;
}

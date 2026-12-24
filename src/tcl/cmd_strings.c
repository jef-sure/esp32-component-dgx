/*
 * cmd_strings.c
 *
 *  The string command of the Tcl interpreter at run time: length, index,
 *  range, comparing, searching, glob matching, mapping, case, trimming,
 *  replacing and the classes of string is. Strings are UTF-8; lengths and
 *  indexes count characters.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

#define MEM(x) ((x)->tcl->config.memory)

/* ---- Helpers ------------------------------------------------------------ */

/* the text of a word; a list made by list has it made now, which may take memory */
static int32_t text_of(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_text_of(MEM(x), v, t) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

static int32_t ok_int(dgxt_value_t *out, int32_t i)
{
    *out = dgxt_value_int(i);
    return DGX_TCL_OK;
}

/* a string with a copy of the text */
static int32_t ok_text(dgxt_value_t *out, dgxt_ctx_t *x, const char *text, size_t len)
{
    return dgxt_str_new(MEM(x), text, len, out) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* wrong # args: should be "usage" */
int32_t dgxt_wrong_args(dgxt_ctx_t *x, dgxt_value_t *out, const char *usage)
{
    int32_t c = dgxt_fail(x, out, "wrong # args: should be \"", usage, strlen(usage), "\"");
    dgxt_error_code(x, out, DGXT_EC_WRONGARGS, NULL, 0, true);
    return c;
}

/* an error quoting a text, with a code and the text as its detail */
int32_t dgxt_fail_quoted(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, dgxt_value_t v, const char *after, dgxt_ecode_t ec, bool detail)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    if (c) return c;
    c = dgxt_fail(x, out, before, t.bytes, t.len, after);
    dgxt_error_code(x, out, ec, t.bytes, detail ? t.len : 0, false);
    return c;
}

/* an integer word: expected integer but got "text", with the code TCL VALUE INTEGER, as Tcl_GetIntFromObj() gives it */
int32_t dgxt_get_int(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_value_t *out)
{
    dgxt_num_t num;
    switch (dgxt_num_of(v, &num)) {
    case DGXT_NUM_INT:
        *i = num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        return dgxt_fail_overflow(x, out);
    default:
        return dgxt_fail_quoted(x, out, "expected integer but got \"", v, "\"", DGXT_EC_INTEGER, false);
    }
}

/* an index into a string of nchars characters: the character it names, which may lie outside the string */
static int32_t get_index(dgxt_ctx_t *x, dgxt_value_t v, size_t nchars, int64_t *at, dgxt_value_t *out)
{
    if (v.kind == DGXT_INT) {
        *at = v.i;
        return DGX_TCL_OK;
    }
    dgxt_text_t  t;
    dgxt_index_t ix;
    int32_t      c = text_of(x, v, &t, out);
    if (c) return c;
    if (!dgxt_index_parse(t.bytes, t.len, &ix))
        return dgxt_fail_quoted(x, out, "bad index \"", v, "\": must be integer?[+-]integer? or end?[+-]integer?", DGXT_EC_INDEX, false);
    *at = ix.end ? (int64_t)nchars - 1 + ix.off : ix.off;
    return DGX_TCL_OK;
}

/* the character at text[p], with the bytes it takes */
static uint32_t char_at(const char *text, size_t len, size_t p, size_t *step)
{
    uint32_t cp;
    *step = dgxt_utf8_get(text + p, len - p, &cp);
    return cp;
}

dgxt_sink_t dgxt_sink_new(dgxt_ctx_t *x)
{
    return (dgxt_sink_t){MEM(x), dgxt_value_empty(), false};
}

void dgxt_sink_put(dgxt_sink_t *s, const char *text, size_t len)
{
    if (!s->fail && dgxt_str_append(s->m, &s->v, text, len) != DGXT_OK) s->fail = true;
}

void dgxt_sink_char(dgxt_sink_t *s, uint32_t cp)
{
    char   buf[DGXT_UTF8_MAX];
    size_t n = dgxt_utf8_put(cp, buf);
    dgxt_sink_put(s, buf, n);
}

int32_t dgxt_sink_done(dgxt_sink_t *s, dgxt_value_t *out)
{
    if (s->fail) {
        dgxt_drop(s->m, s->v);
        return dgxt_fail_nomem(out);
    }
    *out = s->v;
    return DGX_TCL_OK;
}

/*
 * Sets of characters and the case of one: the characters of a set given as
 * text, or white space and NUL when there is none.
 */
static bool in_set(uint32_t cp, const char *set, size_t set_len)
{
    if (!set) return cp == 0 || dgxt_uc_space(cp);
    for (size_t p = 0, step; p < set_len; p += step)
        if (char_at(set, set_len, p, &step) == cp) return true;
    return false;
}

static uint32_t fold(uint32_t cp)
{
    return dgxt_uc_lower(cp);
}

/* ---- Names of options ---------------------------------------------------- */

/* the position of the name that text is, or begins and no other name does; -1 for none, -2 for several */
static int match_name(const char *const *names, size_t count, const char *text, size_t len)
{
    int found = -1;
    for (size_t i = 0; i < count; i++) {
        if (strlen(names[i]) == len && !memcmp(names[i], text, len)) return (int)i;
        if (len && strlen(names[i]) > len && !memcmp(names[i], text, len)) found = found == -1 ? (int)i : -2;
    }
    return found;
}

/*
 * The option an option word names, among those written in names as "-a"
 * and "-b"; errors as Tcl words them: bad option "-x": must be -a or -b.
 */
static int32_t get_option(dgxt_ctx_t *x, dgxt_value_t v, const char *const *names, size_t count, int *which, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    if (c) return c;
    *which = match_name(names, count, t.bytes, t.len);
    if (*which >= 0) return DGX_TCL_OK;
    dgxt_sink_t s = dgxt_sink_new(x);
    dgxt_sink_put(&s, "bad option \"", 12);
    dgxt_sink_put(&s, t.bytes, t.len);
    dgxt_sink_put(&s, "\": must be ", 11);
    for (size_t i = 0; i < count && !s.fail; i++) {
        if (i) dgxt_sink_put(&s, count == 2 ? " or " : i + 1 == count ? ", or " : ", ", count == 2 ? 4 : i + 1 == count ? 5 : 2);
        dgxt_sink_put(&s, names[i], strlen(names[i]));
    }
    c = dgxt_sink_done(&s, out);
    if (c) return c;
    dgxt_error_code(x, out, DGXT_EC_OPTION, t.bytes, t.len, false);
    return DGX_TCL_ERROR;
}

/* ---- length, index, range, cat ------------------------------------------- */

/* bytes, each a character, which are read where they lie, with no text made of them */
static dgxt_bytes_t *bytes_of(dgxt_value_t v)
{
    return v.kind == DGXT_BYTES ? v.bytes : NULL;
}

/* a value of bytes of data, a part of b, or b itself when it is all of it */
static int32_t ok_bytes(dgxt_value_t *out, dgxt_ctx_t *x, dgxt_bytes_t *b, size_t from, size_t len)
{
    if (from == 0 && len == b->len) return *out = dgxt_ref((dgxt_value_t){.kind = DGXT_BYTES, .bytes = b}), DGX_TCL_OK;
    return dgxt_bytes_new(MEM(x), b->data + from, len, out) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

int32_t dgxt_cmd_string_length(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c;
    if (n != 1) return dgxt_wrong_args(x, out, "string length string");
    if (bytes_of(w[0])) return w[0].bytes->len > INT32_MAX ? dgxt_fail_overflow(x, out) : ok_int(out, (int32_t)w[0].bytes->len);
    if ((c = text_of(x, w[0], &t, out))) return c;
    size_t count = dgxt_utf8_count(t.bytes, t.len);
    return count > INT32_MAX ? dgxt_fail_overflow(x, out) : ok_int(out, (int32_t)count);
}

static int32_t s_bytelength(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c;
    if (n != 1) return dgxt_wrong_args(x, out, "string bytelength string");
    /* the bytes of the text of bytes, made or not */
    if (bytes_of(w[0])) {
        size_t len = (size_t)w[0].bytes->len + w[0].bytes->high;
        return len > INT32_MAX ? dgxt_fail_overflow(x, out) : ok_int(out, (int32_t)len);
    }
    if ((c = text_of(x, w[0], &t, out))) return c;
    return t.len > INT32_MAX ? dgxt_fail_overflow(x, out) : ok_int(out, (int32_t)t.len);
}

static int32_t s_cat(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_sink_t s = dgxt_sink_new(x);
    for (uint32_t i = 0; i < n && !s.fail; i++) {
        dgxt_text_t t;
        int32_t     c = text_of(x, w[i], &t, out);
        if (c) {
            dgxt_drop(s.m, s.v);
            return c;
        }
        dgxt_sink_put(&s, t.bytes, t.len);
    }
    return dgxt_sink_done(&s, out);
}

int32_t dgxt_cmd_string_index(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int64_t     at;
    int32_t     c;
    if (n != 2) return dgxt_wrong_args(x, out, "string index string charIndex");
    dgxt_bytes_t *b = bytes_of(w[0]);
    if (b) {
        if ((c = get_index(x, w[1], b->len, &at, out))) return c;
        if (at < 0 || at >= (int64_t)b->len) return *out = dgxt_value_empty(), DGX_TCL_OK;
        return ok_bytes(out, x, b, (size_t)at, 1);
    }
    if ((c = text_of(x, w[0], &t, out))) return c;
    /* the characters are counted only for an index that may count from their end */
    if ((c = get_index(x, w[1], w[1].kind == DGXT_INT ? 0 : dgxt_utf8_count(t.bytes, t.len), &at, out))) return c;
    if (at < 0) return *out = dgxt_value_empty(), DGX_TCL_OK;
    size_t p = dgxt_utf8_offset(t.bytes, t.len, (size_t)at);
    if (p >= t.len) return *out = dgxt_value_empty(), DGX_TCL_OK;
    size_t step;
    char_at(t.bytes, t.len, p, &step);
    return ok_text(out, x, t.bytes + p, step);
}

/* the characters first to last of a text of count characters, as bytes [*from, *to); false when none */
static bool char_range(const char *text, size_t len, size_t count, int64_t first, int64_t last, size_t *from, size_t *to)
{
    if (first < 0) first = 0;
    if (last >= (int64_t)count) last = (int64_t)count - 1;
    if (first > last) return false;
    if (count == len) {
        /* characters of a byte each */
        *from = (size_t)first;
        *to   = (size_t)last + 1;
        return true;
    }
    *from = dgxt_utf8_offset(text, len, (size_t)first);
    *to   = *from + dgxt_utf8_offset(text + *from, len - *from, (size_t)(last - first + 1));
    return true;
}

int32_t dgxt_cmd_string_range(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int64_t     first, last;
    int32_t     c;
    if (n != 3) return dgxt_wrong_args(x, out, "string range string first last");
    dgxt_bytes_t *b = bytes_of(w[0]);
    if (b) {
        if ((c = get_index(x, w[1], b->len, &first, out)) || (c = get_index(x, w[2], b->len, &last, out))) return c;
        if (first < 0) first = 0;
        if (last >= (int64_t)b->len) last = (int64_t)b->len - 1;
        if (first > last) return *out = dgxt_value_empty(), DGX_TCL_OK;
        return ok_bytes(out, x, b, (size_t)first, (size_t)(last - first + 1));
    }
    if ((c = text_of(x, w[0], &t, out))) return c;
    size_t count = dgxt_utf8_count(t.bytes, t.len);
    if ((c = get_index(x, w[1], count, &first, out)) || (c = get_index(x, w[2], count, &last, out))) return c;
    size_t from, to;
    if (!char_range(t.bytes, t.len, count, first, last, &from, &to)) return *out = dgxt_value_empty(), DGX_TCL_OK;
    if (from == 0 && to == t.len) return *out = dgxt_ref(w[0]), DGX_TCL_OK;
    return ok_text(out, x, t.bytes + from, to - from);
}

static int32_t s_replace(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t, r = {.bytes = "", .len = 0};
    int64_t     first, last;
    int32_t     c;
    if (n < 3 || n > 4) return dgxt_wrong_args(x, out, "string replace string first last ?string?");
    if ((c = text_of(x, w[0], &t, out))) return c;
    size_t count = dgxt_utf8_count(t.bytes, t.len);
    if ((c = get_index(x, w[1], count, &first, out)) || (c = get_index(x, w[2], count, &last, out))) return c;
    if (n == 4 && (c = text_of(x, w[3], &r, out))) return c;
    size_t from, to;
    if (!char_range(t.bytes, t.len, count, first, last, &from, &to)) return *out = dgxt_ref(w[0]), DGX_TCL_OK;
    dgxt_sink_t s = dgxt_sink_new(x);
    dgxt_sink_put(&s, t.bytes, from);
    dgxt_sink_put(&s, r.bytes, r.len);
    dgxt_sink_put(&s, t.bytes + to, t.len - to);
    return dgxt_sink_done(&s, out);
}

/* ---- compare, equal, first, last ----------------------------------------- */

int dgxt_compare_chars(const char *a, size_t alen, const char *b, size_t blen, bool nocase, int64_t maxchars)
{
    size_t pa = 0, pb = 0;
    for (int64_t k = 0; maxchars < 0 || k < maxchars; k++) {
        if (pa >= alen || pb >= blen) return pa < alen ? 1 : pb < blen ? -1 : 0;
        size_t   sa, sb;
        uint32_t ca = char_at(a, alen, pa, &sa), cb = char_at(b, blen, pb, &sb);
        if (nocase) ca = fold(ca), cb = fold(cb);
        if (ca != cb) return ca < cb ? -1 : 1;
        pa += sa, pb += sb;
    }
    return 0;
}

/* the characters of a word of string equal or compare: those of its text, or bytes that have none made, each a character */
typedef struct
{
    const char *p;
    size_t      len;
    bool        bytes;
} chars_t;

/* the text of a number lies in *t, which the caller keeps while it reads the characters */
static int32_t chars_of(dgxt_ctx_t *x, dgxt_value_t v, chars_t *s, dgxt_text_t *t, dgxt_value_t *out)
{
    if (v.kind == DGXT_BYTES && !dgxt_text_peek(v, t)) {
        *s = (chars_t){(const char *)v.bytes->data, v.bytes->len, true};
        return DGX_TCL_OK;
    }
    int32_t c = text_of(x, v, t, out);
    *s        = (chars_t){t->bytes, t->len, false};
    return c;
}

static uint32_t chars_get(const chars_t *s, size_t p, size_t *step)
{
    if (!s->bytes) return char_at(s->p, s->len, p, step);
    *step = 1;
    return (uint8_t)s->p[p];
}

/* dgxt_compare_chars() of characters of either kind */
static int compare_mixed(const chars_t *a, const chars_t *b, bool nocase, int64_t maxchars)
{
    size_t pa = 0, pb = 0;
    for (int64_t k = 0; maxchars < 0 || k < maxchars; k++) {
        if (pa >= a->len || pb >= b->len) return pa < a->len ? 1 : pb < b->len ? -1 : 0;
        size_t   sa, sb;
        uint32_t ca = chars_get(a, pa, &sa), cb = chars_get(b, pb, &sb);
        if (nocase) ca = fold(ca), cb = fold(cb);
        if (ca != cb) return ca < cb ? -1 : 1;
        pa += sa, pb += sb;
    }
    return 0;
}

/* string equal and string compare: ?-nocase? ?-length int? string1 string2 */
static int32_t equal_or_compare(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out, bool equal)
{
    static const char *const opts[] = {"-nocase", "-length"};
    const char *usage  = equal ? "string equal ?-nocase? ?-length int? string1 string2" : "string compare ?-nocase? ?-length int? string1 string2";
    bool        nocase = false;
    int32_t     length = -1, c;
    /* at most -nocase, -length int and the strings: more words are wrong # args, whatever they are, as in Tcl */
    if (n < 2 || n > 5) return dgxt_wrong_args(x, out, usage);
    for (uint32_t i = 0; i + 2 < n; i++) {
        int which;
        if ((c = get_option(x, w[i], opts, 2, &which, out))) return c;
        if (which == 0) nocase = true;
        else {
            if (i + 3 >= n) return dgxt_wrong_args(x, out, usage);
            if ((c = dgxt_get_int(x, w[++i], &length, out))) return c;
        }
    }
    chars_t     a, b;
    dgxt_text_t ta, tb;
    if ((c = chars_of(x, w[n - 2], &a, &ta, out)) || (c = chars_of(x, w[n - 1], &b, &tb, out))) return c;
    int r = 0;
    if (length && (a.bytes || b.bytes)) r = compare_mixed(&a, &b, nocase, length);
    else if (length) r = dgxt_compare_chars(a.p, a.len, b.p, b.len, nocase, length);
    return ok_int(out, equal ? r == 0 : r);
}

static int32_t s_equal(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return equal_or_compare(x, w, n, out, true);
}

static int32_t s_compare(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return equal_or_compare(x, w, n, out, false);
}

/* string first needle haystack ?startIndex?, string last needle haystack ?startIndex? */
static int32_t first_or_last(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out, bool last)
{
    dgxt_text_t needle, hay;
    int64_t     at = last ? INT64_MAX : 0;
    int32_t     c;
    if (n < 2 || n > 3)
        return dgxt_wrong_args(
            x, out, last ? "string last needleString haystackString ?startIndex?" : "string first needleString haystackString ?startIndex?");
    if ((c = text_of(x, w[0], &needle, out)) || (c = text_of(x, w[1], &hay, out))) return c;
    if (n == 3) {
        if ((c = get_index(x, w[2], dgxt_utf8_count(hay.bytes, hay.len), &at, out))) return c;
        if (!last && at < 0) at = 0;
    }
    int64_t found = -1, k = 0;
    if (needle.len) {
        /* the last character of the needle is not to lie after at */
        int64_t rest = last ? (int64_t)dgxt_utf8_count(needle.bytes, needle.len) - 1 : 0;
        for (size_t p = 0, step = 1; p + needle.len <= hay.len; p += step, k++) {
            if ((unsigned char)hay.bytes[p] >= 0x80) char_at(hay.bytes, hay.len, p, &step);
            else step = 1;
            if (hay.bytes[p] != needle.bytes[0]) continue;
            if (last && k + rest > at) break;
            if ((!last && k < at) || memcmp(hay.bytes + p, needle.bytes, needle.len)) continue;
            found = k;
            if (!last) break;
        }
    }
    return ok_int(out, (int32_t)found);
}

static int32_t s_first(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return first_or_last(x, w, n, out, false);
}

static int32_t s_last(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return first_or_last(x, w, n, out, true);
}

/* ---- match --------------------------------------------------------------- */

/*
 * Glob matching as Tcl does it: * for any characters, ? for one, [...] for
 * one of a set with ranges a-z (written either way round), and a backslash
 * that quotes the character after it. A set not closed runs to the end of
 * the pattern; a backslash in a set is itself. A backslash that ends the
 * pattern quotes nothing, and the pattern matches no string.
 */
bool dgxt_glob_match(const char *pat, size_t plen, const char *str, size_t slen, bool nocase)
{
    size_t pp = 0, sp = 0;
    size_t star_p = 0, star_s = 0;
    bool   star = false;
    while (true) {
        if (pp < plen && pat[pp] == '*') {
            while (pp < plen && pat[pp] == '*')
                pp++;
            if (pp == plen) return true;
            star   = true;
            star_p = pp;
            star_s = sp;
            continue;
        }
        bool matched = false;
        if (pp >= plen) {
            if (sp == slen) return true;
        } else if (sp < slen) {
            size_t   ss;
            uint32_t sc = char_at(str, slen, sp, &ss);
            if (nocase) sc = fold(sc);
            if (pat[pp] == '?') {
                pp++, sp += ss;
                matched = true;
            } else if (pat[pp] == '[') {
                size_t q  = pp + 1, ps;
                bool   in = false;
                while (q < plen && pat[q] != ']') {
                    uint32_t lo = char_at(pat, plen, q, &ps), hi;
                    if (nocase) lo = fold(lo);
                    q += ps;
                    hi = lo;
                    if (q < plen && pat[q] == '-') {
                        q++;
                        if (q >= plen) break;
                        hi = char_at(pat, plen, q, &ps);
                        if (nocase) hi = fold(hi);
                        q += ps;
                    }
                    if ((lo <= sc && sc <= hi) || (hi <= sc && sc <= lo)) {
                        in = true;
                        break;
                    }
                }
                if (in) {
                    /* skip the rest of the set */
                    while (q < plen && pat[q] != ']')
                        q++;
                    pp = q < plen ? q + 1 : q;
                    sp += ss;
                    matched = true;
                }
            } else {
                size_t q = pp;
                if (pat[q] == '\\' && ++q == plen) return false;
                size_t   ps;
                uint32_t pc = char_at(pat, plen, q, &ps);
                if (nocase) pc = fold(pc);
                if (pc == sc) {
                    pp = q + ps;
                    sp += ss;
                    matched = true;
                }
            }
        }
        if (matched) continue;
        /* no match here: the last * takes one more character */
        if (!star || star_s >= slen) return false;
        size_t ss;
        char_at(str, slen, star_s, &ss);
        star_s += ss;
        sp = star_s;
        pp = star_p;
    }
}

static int32_t s_match(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    static const char *const opts[] = {"-nocase"};
    bool                     nocase = false;
    int32_t                  c;
    if (n < 2 || n > 3) return dgxt_wrong_args(x, out, "string match ?-nocase? pattern string");
    for (uint32_t i = 0; i + 2 < n; i++) {
        int which;
        if ((c = get_option(x, w[i], opts, 1, &which, out))) return c;
        nocase = true;
    }
    dgxt_text_t pat, str;
    if ((c = text_of(x, w[n - 2], &pat, out)) || (c = text_of(x, w[n - 1], &str, out))) return c;
    return ok_int(out, dgxt_glob_match(pat.bytes, pat.len, str.bytes, str.len, nocase));
}

/* ---- map, repeat, reverse ------------------------------------------------ */

/* whether key matches the text at its start, comparing characters; *used is the bytes of the text it covers */
static bool key_matches(const char *key, size_t klen, const char *text, size_t tlen, bool nocase, size_t *used)
{
    size_t kp = 0, tp = 0;
    while (kp < klen) {
        if (tp >= tlen) return false;
        size_t   ks, ts;
        uint32_t kc = char_at(key, klen, kp, &ks), tc = char_at(text, tlen, tp, &ts);
        if (nocase) kc = fold(kc), tc = fold(tc);
        if (kc != tc) return false;
        kp += ks, tp += ts;
    }
    *used = tp;
    return true;
}

static int32_t s_map(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    static const char *const opts[] = {"-nocase"};
    bool                     nocase = false;
    int32_t                  c;
    if (n < 2 || n > 3) return dgxt_wrong_args(x, out, "string map ?-nocase? charMap string");
    if (n == 3) {
        int which;
        if ((c = get_option(x, w[0], opts, 1, &which, out))) return c;
        nocase = true;
    }
    dgxt_value_t *map = &w[n - 2];
    dgxt_error_t  err = {0};
    if (dgxt_list_get(MEM(x), map, &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
    size_t pairs = dgxt_list_count(*map);
    if (pairs & 1) {
        c = dgxt_fail(x, out, "char map list unbalanced", NULL, 0, NULL);
        DGXT_ERROR_CODE_TEXT(x, out, "TCL OPERATION MAP UNBALANCED");
        return c;
    }
    pairs /= 2;
    dgxt_text_t str, key, val;
    if ((c = text_of(x, w[n - 1], &str, out))) return c;
    if (!pairs || !str.len) return *out = dgxt_ref(w[n - 1]), DGX_TCL_OK;
    /* the bytes a key begins with; with -nocase a character may be a key's in other bytes, and all are looked at */
    dgxt_starts_t starts;
    memset(&starts, nocase ? 0xff : 0, sizeof starts);
    for (size_t k = 0; k < pairs; k++) {
        if ((c = text_of(x, dgxt_list_item(*map, 2 * k), &key, out))) return c;
        if (key.len) dgxt_starts_add(&starts, (unsigned char)key.bytes[0]);
    }
    dgxt_sink_t s    = dgxt_sink_new(x);
    size_t      from = 0; /* the text from here to p stays as it is, and is copied whole */
    for (size_t p = 0, step; p < str.len && !s.fail; p += step) {
        step = 1;
        if (!dgxt_starts_has(&starts, (unsigned char)str.bytes[p])) continue;
        char_at(str.bytes, str.len, p, &step);
        for (size_t k = 0; k < pairs; k++) {
            size_t used;
            text_of(x, dgxt_list_item(*map, 2 * k), &key, out); /* made above */
            if (!key.len || !key_matches(key.bytes, key.len, str.bytes + p, str.len - p, nocase, &used)) continue;
            if ((c = text_of(x, dgxt_list_item(*map, 2 * k + 1), &val, out))) {
                dgxt_drop(s.m, s.v);
                return c;
            }
            dgxt_sink_put(&s, str.bytes + from, p - from);
            dgxt_sink_put(&s, val.bytes, val.len);
            step = used;
            from = p + used;
            break;
        }
    }
    if (!from) return *out = dgxt_ref(w[n - 1]), DGX_TCL_OK;
    dgxt_sink_put(&s, str.bytes + from, str.len - from);
    return dgxt_sink_done(&s, out);
}

static int32_t s_repeat(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     count, c;
    if (n != 2) return dgxt_wrong_args(x, out, "string repeat string count");
    if ((c = text_of(x, w[0], &t, out)) || (c = dgxt_get_int(x, w[1], &count, out))) return c;
    if (count <= 0 || !t.len) return *out = dgxt_value_empty(), DGX_TCL_OK;
    if (count == 1) return *out = dgxt_ref(w[0]), DGX_TCL_OK;
    if ((uint64_t)t.len * (uint64_t)count > INT32_MAX) return dgxt_fail_nomem(out);
    dgxt_str_t *s = dgxt_str_alloc(MEM(x), t.len * (size_t)count);
    if (!s) return dgxt_fail_nomem(out);
    for (int32_t i = 0; i < count; i++)
        memcpy(s->bytes + (size_t)i * t.len, t.bytes, t.len);
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_OK;
}

static int32_t s_reverse(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c;
    if (n != 1) return dgxt_wrong_args(x, out, "string reverse string");
    if ((c = text_of(x, w[0], &t, out))) return c;
    if (t.len <= 1) return *out = dgxt_ref(w[0]), DGX_TCL_OK;
    dgxt_str_t *s = dgxt_str_alloc(MEM(x), t.len);
    if (!s) return dgxt_fail_nomem(out);
    size_t to = t.len;
    for (size_t p = 0, step; p < t.len; p += step) {
        char_at(t.bytes, t.len, p, &step);
        to -= step;
        memcpy(s->bytes + to, t.bytes + p, step);
    }
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_OK;
}

/* ---- tolower, toupper, totitle ------------------------------------------- */

typedef enum
{
    CASE_LOWER,
    CASE_UPPER,
    CASE_TITLE,
} case_t;

static int32_t change_case(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out, case_t how)
{
    static const char *const usage[] = {"string tolower string ?first? ?last?", "string toupper string ?first? ?last?",
                                        "string totitle string ?first? ?last?"};
    dgxt_text_t              t;
    int64_t                  first = 0, last = INT64_MAX;
    int32_t                  c;
    if (n < 1 || n > 3) return dgxt_wrong_args(x, out, usage[how]);
    if ((c = text_of(x, w[0], &t, out))) return c;
    size_t count = dgxt_utf8_count(t.bytes, t.len);
    if (n >= 2) {
        if ((c = get_index(x, w[1], count, &first, out))) return c;
        /* a first before the string is its start, and without last the one character changed, as in Tcl */
        if (first < 0) first = 0;
        last = first;
        if (n == 3 && (c = get_index(x, w[2], count, &last, out))) return c;
    }
    if (count == t.len && t.len) {
        /* characters of a byte each: the bytes of a copy are changed, unless one of those to change is not of ASCII */
        dgxt_str_t *r = dgxt_str_alloc(MEM(x), t.len);
        if (!r) return dgxt_fail_nomem(out);
        memcpy(r->bytes, t.bytes, t.len);
        size_t k = first < (int64_t)t.len ? (size_t)first : t.len, end = last < 0 ? 0 : last < (int64_t)t.len ? (size_t)last + 1 : t.len;
        bool   upper = how != CASE_LOWER;
        for (; k < end; k++) {
            unsigned c = (unsigned char)r->bytes[k];
            if (c >= 0x80) break;
            if (c - (upper ? 'a' : 'A') < 26u) r->bytes[k] = (char)(c ^ 0x20);
            if (how == CASE_TITLE) upper = false;
        }
        if (k >= end) return *out = (dgxt_value_t){.kind = DGXT_STR, .str = r}, DGX_TCL_OK;
        dgxt_drop(MEM(x), (dgxt_value_t){.kind = DGXT_STR, .str = r});
    }
    dgxt_sink_t s = dgxt_sink_new(x);
    int64_t     k = 0;
    for (size_t p = 0, step; p < t.len && !s.fail; p += step, k++) {
        uint32_t cp = char_at(t.bytes, t.len, p, &step), to = cp;
        if (k >= first && k <= last) {
            if (how == CASE_LOWER || (how == CASE_TITLE && k > first)) to = dgxt_uc_lower(cp);
            else to = how == CASE_UPPER ? dgxt_uc_upper(cp) : dgxt_uc_title(cp);
        }
        if (to == cp) dgxt_sink_put(&s, t.bytes + p, step);
        else dgxt_sink_char(&s, to);
    }
    return dgxt_sink_done(&s, out);
}

static int32_t s_tolower(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return change_case(x, w, n, out, CASE_LOWER);
}

static int32_t s_toupper(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return change_case(x, w, n, out, CASE_UPPER);
}

static int32_t s_totitle(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return change_case(x, w, n, out, CASE_TITLE);
}

/* ---- trim ---------------------------------------------------------------- */

#define TRIM_LEFT  1
#define TRIM_RIGHT 2

static int32_t trim(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out, unsigned sides, const char *usage)
{
    dgxt_text_t t, set;
    int32_t     c;
    if (n < 1 || n > 2) return dgxt_wrong_args(x, out, usage);
    if ((c = text_of(x, w[0], &t, out)) || (n == 2 && (c = text_of(x, w[1], &set, out)))) return c;
    const char *chars = n == 2 ? set.bytes : NULL;
    size_t      first = t.len, last = 0;
    bool        kept = false;
    for (size_t p = 0, step; p < t.len; p += step) {
        uint32_t cp = char_at(t.bytes, t.len, p, &step);
        if (in_set(cp, chars, n == 2 ? set.len : 0)) continue;
        if (!kept) first = p, kept = true;
        last = p + step;
    }
    size_t from = (sides & TRIM_LEFT) ? first : 0, to = (sides & TRIM_RIGHT) ? last : t.len;
    if (from >= to) return *out = dgxt_value_empty(), DGX_TCL_OK;
    if (from == 0 && to == t.len) return *out = dgxt_ref(w[0]), DGX_TCL_OK;
    return ok_text(out, x, t.bytes + from, to - from);
}

static int32_t s_trim(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return trim(x, w, n, out, TRIM_LEFT | TRIM_RIGHT, "string trim string ?chars?");
}

static int32_t s_trimleft(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return trim(x, w, n, out, TRIM_LEFT, "string trimleft string ?chars?");
}

static int32_t s_trimright(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return trim(x, w, n, out, TRIM_RIGHT, "string trimright string ?chars?");
}

/* ---- is ------------------------------------------------------------------ */

/* the classes of Tcl 8.6, in the order its message lists them */
static const char *const classes[] = {"alnum",  "alpha", "ascii", "control", "boolean",     "digit",    "double",
                                      "entier", "false", "graph", "integer", "list",        "lower",    "print",
                                      "punct",  "space", "true",  "upper",   "wideinteger", "wordchar", "xdigit"};
#define NCLASSES (sizeof classes / sizeof classes[0])

typedef enum
{
    CLASS_ALNUM,
    CLASS_ALPHA,
    CLASS_ASCII,
    CLASS_CONTROL,
    CLASS_BOOLEAN,
    CLASS_DIGIT,
    CLASS_DOUBLE,
    CLASS_ENTIER,
    CLASS_FALSE,
    CLASS_GRAPH,
    CLASS_INTEGER,
    CLASS_LIST,
    CLASS_LOWER,
    CLASS_PRINT,
    CLASS_PUNCT,
    CLASS_SPACE,
    CLASS_TRUE,
    CLASS_UPPER,
    CLASS_WIDEINTEGER,
    CLASS_WORDCHAR,
    CLASS_XDIGIT,
} class_t;

static bool char_in_class(class_t cls, uint32_t cp)
{
    switch (cls) {
    case CLASS_ALNUM:
        return dgxt_uc_is(DGXT_UC_ALPHA, cp) || dgxt_uc_digit(cp);
    case CLASS_ALPHA:
        return dgxt_uc_is(DGXT_UC_ALPHA, cp);
    case CLASS_DIGIT:
        return dgxt_uc_digit(cp);
    case CLASS_LOWER:
        return dgxt_uc_is(DGXT_UC_LOWER, cp);
    case CLASS_UPPER:
        return dgxt_uc_is(DGXT_UC_UPPER, cp);
    case CLASS_SPACE:
        return dgxt_uc_space(cp);
    default:
        return false;
    }
}

static bool is_ws(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/*
 * Whether a text is an integer, or any number: white space may surround it,
 * and an integer may be as large as 32 bits without a sign, of either sign.
 * When not, *fail is the index of the character where reading stopped, or
 * -1 for an integer too large.
 */
static bool number_is(const char *text, size_t len, bool integer, int64_t *fail)
{
    size_t     p = 0;
    dgxt_num_t num;
    while (p < len && is_ws(text[p]))
        p++;
    size_t sign  = p < len && (text[p] == '-' || text[p] == '+');
    size_t flags = integer ? DGXT_NUM_U32 : 0;
    size_t used  = dgxt_num_scan(text + p + sign, len - p - sign, (unsigned)flags, &num);
    if (!used) {
        *fail = p < len ? (int64_t)dgxt_utf8_count(text, p) : 0;
        return false;
    }
    if (integer && num.kind == DGXT_NUM_OVERFLOW) {
        *fail = -1;
        return false;
    }
    size_t end = p + sign + used;
    if (integer && num.kind == DGXT_NUM_FLOAT) {
        /* the integer that begins it; the point or the exponent is where reading stops */
        size_t k = used;
        while (k > 0 && !(dgxt_num_scan(text + p + sign, k, DGXT_NUM_U32, &num) == k && num.kind == DGXT_NUM_INT))
            k--;
        end = p + sign + k;
        if (!k) end = p;
        *fail = (int64_t)dgxt_utf8_count(text, end);
        return false;
    }
    while (end < len && is_ws(text[end]))
        end++;
    if (end < len) {
        *fail = (int64_t)dgxt_utf8_count(text, end);
        return false;
    }
    return true;
}

static int32_t s_is(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    static const char *const usage = "string is class ?-strict? ?-failindex var? str";
    dgxt_text_t              t;
    dgxt_value_t            *fail_var = NULL;
    bool                     strict   = false;
    int32_t                  c;
    if (n < 2 || n > 5) return dgxt_wrong_args(x, out, usage);
    if ((c = text_of(x, w[0], &t, out))) return c;
    /* the empty text begins every class: ambiguous, as Tcl_GetIndexFromObj says */
    int cls = t.len ? match_name(classes, NCLASSES, t.bytes, t.len) : -2;
    if (cls < 0) {
        static const char list[] =
            "alnum, alpha, ascii, control, boolean, digit, double, entier, false, graph, integer, list, lower, print, punct, space, true, upper, "
            "wideinteger, wordchar, or xdigit";
        dgxt_value_t head;
        dgxt_sink_t  s = dgxt_sink_new(x);
        dgxt_sink_put(&s, cls == -2 ? "ambiguous class \"" : "bad class \"", cls == -2 ? 17 : 11);
        dgxt_sink_put(&s, t.bytes, t.len);
        dgxt_sink_put(&s, "\": must be ", 11);
        dgxt_sink_put(&s, list, sizeof list - 1);
        c = dgxt_sink_done(&s, &head);
        if (c) return *out = head, c;
        *out = head;
        dgxt_error_code(x, out, DGXT_EC_CLASS, t.bytes, t.len, false);
        return DGX_TCL_ERROR;
    }
    for (uint32_t i = 1; i + 1 < n; i++) {
        if ((c = text_of(x, w[i], &t, out))) return c;
        if (t.len > 1 && t.len <= 7 && !memcmp("-strict", t.bytes, t.len)) strict = true;
        else if (t.len > 1 && t.len <= 10 && !memcmp("-failindex", t.bytes, t.len)) {
            if (i + 2 >= n) {
                char msg[96] = "string is ";
                strcat(msg, classes[cls]);
                strcat(msg, " ?-strict? ?-failindex var? str");
                return dgxt_wrong_args(x, out, msg);
            }
            fail_var = &w[++i];
        } else {
            /* the empty text and - begin both */
            bool ambiguous = !t.len || (t.len == 1 && t.bytes[0] == '-');
            return dgxt_fail_quoted(x, out, ambiguous ? "ambiguous option \"" : "bad option \"", w[i], "\": must be -strict or -failindex",
                                    DGXT_EC_OPTION, true);
        }
    }
    dgxt_text_t str;
    if ((c = text_of(x, w[n - 1], &str, out))) return c;
    bool    result  = true;
    int64_t fail_at = 0;
    if (!str.len) result = !strict;
    else switch ((class_t)cls) {
        case CLASS_INTEGER:
        case CLASS_DOUBLE: {
            /* a double is any number, an integer too large for 32 bits among them */
            result = number_is(str.bytes, str.len, cls == CLASS_INTEGER, &fail_at);
            break;
        }
        case CLASS_BOOLEAN: {
            /* a word of Tcl's, or a 0 or a 1: other numbers are no boolean here, as in a string */
            static const char *const words[] = {"yes", "no", "true", "false", "on", "off"};
            int                      hits    = 0;
            for (size_t i = 0; i < 6; i++) {
                size_t wl = strlen(words[i]);
                if (str.len > wl) continue;
                size_t k = 0;
                while (k < str.len && (str.bytes[k] | 0x20) == words[i][k])
                    k++;
                if (k == str.len) hits++;
            }
            result  = hits == 1 || (str.len == 1 && (str.bytes[0] == '0' || str.bytes[0] == '1'));
            fail_at = 0;
            break;
        }
        case CLASS_ALNUM:
        case CLASS_ALPHA:
        case CLASS_DIGIT:
        case CLASS_LOWER:
        case CLASS_SPACE:
        case CLASS_UPPER: {
            int64_t k = 0;
            for (size_t p = 0, step; p < str.len; p += step, k++) {
                if (!char_in_class((class_t)cls, char_at(str.bytes, str.len, p, &step))) {
                    result  = false;
                    fail_at = k;
                    break;
                }
            }
            break;
        }
        default: {
            dgxt_sink_t s = dgxt_sink_new(x);
            dgxt_sink_put(&s, "bad class \"", 11);
            dgxt_sink_put(&s, classes[cls], strlen(classes[cls]));
            {
                static const char list[] = "\": must be alnum, alpha, boolean, digit, double, integer, lower, space, or upper";
                dgxt_sink_put(&s, list, sizeof list - 1);
            }
            dgxt_value_t msg;
            c    = dgxt_sink_done(&s, &msg);
            *out = msg;
            return c ? c : DGX_TCL_ERROR;
        }
        }
    if (!result && fail_var) {
        dgxt_value_t idx = dgxt_value_int((int32_t)fail_at);
        c                = dgxt_var_named(x, DGXT_VAR_STORE, *fail_var, &idx, 1, DGXT_VAR_ASIDE, out);
        if (c) return c;
        dgxt_drop(MEM(x), *out);
    }
    return ok_int(out, result);
}

/* ---- The command --------------------------------------------------------- */

typedef int32_t (*sub_fn_t)(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

static int32_t s_unavailable(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    (void)w;
    (void)n;
    return dgxt_fail(x, out, "this string subcommand is not available", NULL, 0, NULL);
}

static const char *const subs[] = {"bytelength", "cat",     "compare", "equal",    "first",     "index",   "is",       "last",
                                   "length",     "map",     "match",   "range",    "repeat",    "replace", "reverse",  "tolower",
                                   "totitle",    "toupper", "trim",    "trimleft", "trimright", "wordend", "wordstart"};
#define NSUBS (sizeof subs / sizeof subs[0])

/* their places by the first letter (dgxt_name_find()) */
static const uint8_t place[27] = {0, 0, 1, 3, 3, 4, 5, 5, 5, 7, 7, 7, 9, 11, 11, 11, 11, 11, 15, 15, 21, 21, 21, 23, 23, 23, 23};

static const sub_fn_t sub_fns[NSUBS] = {s_bytelength,  s_cat,        s_compare,
                                        s_equal,       s_first,      dgxt_cmd_string_index,
                                        s_is,          s_last,       dgxt_cmd_string_length,
                                        s_map,         s_match,      dgxt_cmd_string_range,
                                        s_repeat,      s_replace,    s_reverse,
                                        s_tolower,     s_totitle,    s_toupper,
                                        s_trim,        s_trimleft,   s_trimright,
                                        s_unavailable, s_unavailable};

int32_t dgxt_cmd_string(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, w[0], &t, out);
    if (c) return c;
    int which = dgxt_name_find(subs, place, t.bytes, t.len);
    if (which < 0) {
        dgxt_sink_t s = dgxt_sink_new(x);
        dgxt_sink_put(&s, "unknown or ambiguous subcommand \"", 33);
        dgxt_sink_put(&s, t.bytes, t.len);
        dgxt_sink_put(&s, "\": must be ", 11);
        for (size_t i = 0; i < NSUBS && !s.fail; i++) {
            if (i) dgxt_sink_put(&s, i + 1 == NSUBS ? ", or " : ", ", i + 1 == NSUBS ? 5 : 2);
            dgxt_sink_put(&s, subs[i], strlen(subs[i]));
        }
        dgxt_value_t msg;
        c    = dgxt_sink_done(&s, &msg);
        *out = msg;
        if (c) return c;
        dgxt_error_code(x, out, DGXT_EC_SUBCOMMAND, t.bytes, t.len, false);
        return DGX_TCL_ERROR;
    }
    return sub_fns[which](x, w + 1, n - 1, out);
}

/*
 * list.c
 *
 *  Lists of the Tcl interpreter: parsing the text of a list into elements
 *  and writing elements into the text of a list, both by the rules of Tcl
 *  8.6; making lists, copying them before a change, growing and freeing
 *  them.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <string.h>

#include "dgx_tcl_priv.h"

static bool is_space(int c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* ---- Writing an element ------------------------------------------------- */

/*
 * An element is written as it is unless something in it would read
 * differently in a list. Braces protect everything except an unbalanced
 * brace, a trailing backslash and a backslash before a newline; those need
 * a backslash before every special character instead. When the only
 * characters that need quoting are ] and ", a backslash before each is
 * shorter than braces, and the element's braces, being balanced, are left
 * as they are.
 */
dgxt_quote_t dgxt_quote_scan(const char *text, size_t len, bool first)
{
    if (!len) return DGXT_QUOTE_BRACE;
    bool      quote = false, brace = false, mask = false, escape = false;
    ptrdiff_t depth = 0;
    if (text[0] == '{' || text[0] == '"' || (text[0] == '#' && first)) quote = brace = true;
    for (size_t i = 0; i < len; i++) {
        switch (text[i]) {
        case '{':
            depth++;
            break;
        case '}':
            if (--depth < 0) escape = true;
            break;
        case ']':
        case '"':
            quote = mask = true;
            break;
        case '[':
        case '$':
        case ';':
        case ' ':
        case '\t':
        case '\n':
        case '\v':
        case '\f':
        case '\r':
            quote = brace = true;
            break;
        case '\\':
            if (i + 1 == len) escape = true;
            else if (text[i + 1] == '\n') escape = true, i++;
            else if (text[i + 1] == '{' || text[i + 1] == '}' || text[i + 1] == '\\') i++;
            quote = brace = true;
            break;
        default:
            break;
        }
    }
    if (depth != 0) escape = true;
    if (escape) return DGXT_QUOTE_ESCAPE;
    if (!quote) return DGXT_QUOTE_NONE;
    return mask && !brace ? DGXT_QUOTE_MASK : DGXT_QUOTE_BRACE;
}

size_t dgxt_quote_write(const char *text, size_t len, dgxt_quote_t quote, bool first, char *out)
{
    if (quote == DGXT_QUOTE_NONE) {
        if (out) memcpy(out, text, len);
        return len;
    }
    if (quote == DGXT_QUOTE_BRACE) {
        if (out) {
            out[0] = '{';
            memcpy(out + 1, text, len);
            out[len + 1] = '}';
        }
        return len + 2;
    }
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        char c = text[i], letter = 0;
        switch (c) {
        case '\n':
            letter = 'n';
            break;
        case '\t':
            letter = 't';
            break;
        case '\v':
            letter = 'v';
            break;
        case '\f':
            letter = 'f';
            break;
        case '\r':
            letter = 'r';
            break;
        case '{':
        case '}':
            if (quote == DGXT_QUOTE_ESCAPE) letter = c;
            break;
        case '#':
            if (i == 0 && first) letter = c;
            break;
        case '[':
        case ']':
        case '$':
        case ';':
        case '"':
        case '\\':
        case ' ':
            letter = c;
            break;
        default:
            break;
        }
        if (letter) {
            if (out) out[n] = '\\', out[n + 1] = letter;
            n += 2;
        } else {
            if (out) out[n] = c;
            n++;
        }
    }
    return n;
}

/* ---- Lists in memory ---------------------------------------------------- */

static size_t list_size(uint32_t cap)
{
    return offsetof(dgxt_list_t, items) + (size_t)cap * sizeof(dgxt_value_t);
}

/* an empty list with a single reference and room for cap elements */
DGXT_HOT DGXT_NEAR static dgxt_list_t *list_alloc(dgxt_mem_t *m, size_t cap)
{
    if (cap > UINT32_MAX || cap > (SIZE_MAX - offsetof(dgxt_list_t, items)) / sizeof(dgxt_value_t)) return NULL;
    dgxt_list_t *l = dgxt_alloc(m, list_size((uint32_t)cap));
    if (!l) return NULL;
    l->refs  = 1;
    l->count = 0;
    l->cap   = (uint32_t)cap;
    l->text  = dgxt_value_none();
    return l;
}

/* room for need elements, or for grow when that is more; the exact room when more does not fit */
static dgxt_list_t *list_alloc_grow(dgxt_mem_t *m, size_t need, size_t grow)
{
    dgxt_list_t *l = grow > need ? list_alloc(m, grow) : NULL;
    return l ? l : list_alloc(m, need);
}

/*
 * The values a list, a dictionary or a structure holds references to: the
 * elements of a list, the keys and values of a dictionary, the fields of a
 * structure, whose names are its type's; and the slot of its text.
 */
static dgxt_value_t *container_items(dgxt_value_t v, uint32_t *count)
{
    switch (v.kind) {
    case DGXT_LIST:
        *count = v.list->count;
        return v.list->items;
    case DGXT_DICT:
        *count = v.dict->count * 2;
        return v.dict->kv;
    default:
        *count = v.strct->count;
        return v.strct->fields;
    }
}

static dgxt_value_t *container_text_slot(dgxt_value_t v)
{
    return v.kind == DGXT_LIST ? &v.list->text : v.kind == DGXT_DICT ? &v.dict->text : &v.strct->text;
}

static bool is_container(dgxt_value_t v)
{
    return v.kind == DGXT_LIST || v.kind == DGXT_DICT || v.kind == DGXT_STRUCT;
}

DGXT_HOT DGXT_NEAR void dgxt_container_free(dgxt_mem_t *m, dgxt_value_t v)
{
    /* objects freed along with this one wait in a chain linked through their text slots, which they no longer need;
     * a link is a whole value, so the chain holds lists, dictionaries and structures alike */
    dgxt_value_t *slot = container_text_slot(v);
    dgxt_drop(m, *slot);
    *slot = dgxt_value_none();
    while (v.kind != DGXT_NONE) {
        dgxt_value_t cur = v;
        uint32_t     count;
        v                  = *container_text_slot(cur);
        dgxt_value_t *item = container_items(cur, &count);
        for (uint32_t i = 0; i < count; i++) {
            dgxt_value_t e = item[i];
            if (!is_container(e)) {
                dgxt_drop(m, e);
            } else if (!--*(uint32_t *)e.obj) {
                slot = container_text_slot(e);
                dgxt_drop(m, *slot);
                *slot = v;
                v     = e;
            }
        }
        if (cur.kind == DGXT_LIST) dgxt_free(m, cur.list, list_size(cur.list->cap));
        else if (cur.kind == DGXT_DICT) dgxt_dict_release(m, cur.dict);
        else dgxt_struct_release(m, cur.strct);
    }
}

void dgxt_list_free(dgxt_mem_t *m, dgxt_list_t *list)
{
    dgxt_container_free(m, (dgxt_value_t){.kind = DGXT_LIST, .list = list});
}

DGXT_STEP DGXT_NEAR_STEP dgxt_status_t dgxt_list_new(dgxt_mem_t *m, const dgxt_value_t *items, size_t count, dgxt_value_t *out)
{
    if (!count) {
        *out = dgxt_value_empty();
        return DGXT_OK;
    }
    dgxt_list_t *l = list_alloc(m, count);
    if (!l) return DGXT_ERR_NOMEM;
    for (size_t i = 0; i < count; i++)
        l->items[i] = dgxt_ref(items[i]);
    l->count = (uint32_t)count;
    *out     = (dgxt_value_t){.kind = DGXT_LIST, .list = l};
    return DGXT_OK;
}

DGXT_STEP DGXT_NEAR_STEP size_t dgxt_list_count(dgxt_value_t v)
{
    switch (v.kind) {
    case DGXT_LIST:
        return v.list->count;
    case DGXT_ULIST:
        return v.ulist->count;
    default:
        return 0;
    }
}

DGXT_HOT DGXT_NEAR dgxt_value_t dgxt_list_item(dgxt_value_t v, size_t i)
{
    if (v.kind == DGXT_LIST) return v.list->items[i];
    if (v.kind == DGXT_ULIST) return dgxt_ulist_value(v.ulist, i);
    return dgxt_value_none();
}

/* ---- Reading the text of a list ----------------------------------------- */

typedef struct
{
    size_t start, len; /* the text of the element, inside its braces or quotes */
    bool   literal;    /* no backslash sequences to substitute */
} element_t;

static dgxt_status_t fail(dgxt_error_t *err, dgxt_status_t status, const char *after, size_t len)
{
    if (err) {
        /* up to white space, in whole characters, DGXT_ERROR_QUOTE_MAX bytes at most */
        size_t   n = 0, step;
        uint32_t cp;
        while (n < len && !is_space((unsigned char)after[n]) && (step = dgxt_utf8_get(after + n, len - n, &cp)) <= DGXT_ERROR_QUOTE_MAX - n)
            n += step;
        err->status    = status;
        err->quote_len = (uint8_t)n;
        if (n) memcpy(err->quote, after, n);
    }
    return status;
}

/* the length of the backslash sequence at text[0] */
static size_t backslash_len(const char *text, size_t len)
{
    char   out[DGXT_UTF8_MAX];
    size_t used;
    dgxt_backslash(text, len, out, &used);
    return used;
}

/*
 * Finds the element at or after text[*at]: sets *found, and *at past the
 * element. An element in braces is taken literally, a backslash only keeping
 * the character after it from counting as a brace; in an element in quotes
 * or a bare one, backslash sequences are substituted.
 */
static dgxt_status_t next_element(const char *text, size_t len, size_t *at, element_t *e, bool *found, dgxt_error_t *err)
{
    size_t p = *at;
    while (p < len && is_space((unsigned char)text[p]))
        p++;
    *found = p < len;
    *at    = p;
    if (!*found) return DGXT_OK;
    size_t q   = p;
    e->literal = true;
    if (text[p] == '{') {
        size_t depth = 1;
        for (q = p + 1; q < len; q++) {
            if (text[q] == '\\') q += backslash_len(text + q, len - q) - 1;
            else if (text[q] == '{') depth++;
            else if (text[q] == '}' && !--depth) break;
        }
        if (q >= len) return fail(err, DGXT_ERR_LIST_BRACE, NULL, 0);
        e->start = p + 1;
        e->len   = q - p - 1;
        if (++q < len && !is_space((unsigned char)text[q])) return fail(err, DGXT_ERR_LIST_AFTER_BRACE, text + q, len - q);
    } else if (text[p] == '"') {
        for (q = p + 1; q < len && text[q] != '"';) {
            if (text[q] == '\\') {
                e->literal = false;
                q += backslash_len(text + q, len - q);
            } else {
                q++;
            }
        }
        if (q >= len) return fail(err, DGXT_ERR_LIST_QUOTE, NULL, 0);
        e->start = p + 1;
        e->len   = q - p - 1;
        if (++q < len && !is_space((unsigned char)text[q])) return fail(err, DGXT_ERR_LIST_AFTER_QUOTE, text + q, len - q);
    } else {
        while (q < len && !is_space((unsigned char)text[q])) {
            if (text[q] == '\\') {
                e->literal = false;
                q += backslash_len(text + q, len - q);
            } else {
                q++;
            }
        }
        e->start = p;
        e->len   = q - p;
    }
    *at = q;
    return DGXT_OK;
}

dgxt_status_t dgxt_list_element(const char *text, size_t len, size_t *at, size_t *start, size_t *elen, bool *literal, bool *found, dgxt_error_t *err)
{
    element_t     e  = {0, 0, true};
    dgxt_status_t st = next_element(text, len, at, &e, found, err);
    *start           = e.start;
    *elen            = e.len;
    *literal         = e.literal;
    return st;
}

bool dgxt_exact_number(const char *text, size_t len, dgxt_value_t *out)
{
    dgxt_num_t num;
    char       back[DGXT_NUM_TEXT_MAX];
    size_t     n;
    if (!len || len >= DGXT_NUM_TEXT_MAX || dgxt_num_scan(text, len, DGXT_NUM_SIGN, &num) != len) return false;
    if (num.kind == DGXT_NUM_INT) n = dgxt_num_int_text(num.i, back);
    else if (num.kind == DGXT_NUM_FLOAT) n = dgxt_num_float_text(num.f, back);
    else return false;
    if (n != len || memcmp(back, text, len)) return false;
    *out = num.kind == DGXT_NUM_INT ? dgxt_value_int(num.i) : dgxt_value_float(num.f);
    return true;
}

static dgxt_status_t make_element(dgxt_mem_t *m, const char *text, const element_t *e, dgxt_value_t *out)
{
    const char *s = text + e->start;
    if (e->literal) return dgxt_exact_number(s, e->len, out) ? DGXT_OK : dgxt_str_new(m, s, e->len, out);
    char   piece[DGXT_UTF8_MAX];
    size_t used, n = 0;
    for (size_t p = 0; p < e->len; n++)
        if (s[p] == '\\') n += dgxt_backslash(s + p, e->len - p, piece, &used) - 1, p += used;
        else p++;
    dgxt_str_t *str = dgxt_str_alloc(m, n);
    if (!str) return DGXT_ERR_NOMEM;
    n = 0;
    for (size_t p = 0; p < e->len;) {
        if (s[p] == '\\') {
            n += dgxt_backslash(s + p, e->len - p, str->bytes + n, &used);
            p += used;
        } else {
            str->bytes[n++] = s[p++];
        }
    }
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = str};
    return DGXT_OK;
}

/*
 * A dictionary or a structure read as a list: its keys and values in order,
 * the names of the fields of a structure being the module strings of its
 * type; its text, if it has one, stays the text of the list.
 */
static dgxt_status_t pairs_to_list(dgxt_mem_t *m, dgxt_value_t *v, dgxt_error_t *err)
{
    size_t       pairs = dgxt_dict_count(*v);
    dgxt_list_t *l     = list_alloc(m, pairs * 2);
    if (!l) return fail(err, DGXT_ERR_NOMEM, NULL, 0);
    for (size_t i = 0; i < pairs; i++) {
        l->items[2 * i]     = dgxt_ref(dgxt_dict_key(*v, i));
        l->items[2 * i + 1] = dgxt_ref(dgxt_dict_value(*v, i));
    }
    l->count = (uint32_t)pairs * 2;
    l->text  = dgxt_ref(*container_text_slot(*v));
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_LIST, .list = l};
    return DGXT_OK;
}

DGXT_STEP dgxt_status_t dgxt_list_get(dgxt_mem_t *m, dgxt_value_t *v, dgxt_error_t *err)
{
    if (dgxt_is_list(*v)) return DGXT_OK;
    if (v->kind == DGXT_DICT || v->kind == DGXT_STRUCT) return pairs_to_list(m, v, err);
    if (v->kind == DGXT_NONE) {
        *v = dgxt_value_empty();
        return DGXT_OK;
    }
    if (v->kind == DGXT_INT || v->kind == DGXT_FLOAT || v->kind == DGXT_REF || DGXT_IS_WIDE(v->kind)) {
        /* the text of a number is a single element, the number itself; so is that of a reference, which then holds its object as an element */
        dgxt_list_t *l = list_alloc(m, 1);
        if (!l) return fail(err, DGXT_ERR_NOMEM, NULL, 0);
        l->items[0] = *v;
        l->count    = 1;
        l->text     = dgxt_ref(*v);
        *v          = (dgxt_value_t){.kind = DGXT_LIST, .list = l};
        return DGXT_OK;
    }
    dgxt_text_t   t;
    dgxt_status_t st = dgxt_text_of(m, *v, &t);
    if (st != DGXT_OK) return fail(err, st, NULL, 0);
    size_t    count = 0, at = 0;
    element_t e;
    bool      found;
    for (;;) {
        st = next_element(t.bytes, t.len, &at, &e, &found, err);
        if (st != DGXT_OK) return st;
        if (!found) break;
        count++;
    }
    dgxt_list_t *l = list_alloc(m, count);
    if (!l) return fail(err, DGXT_ERR_NOMEM, NULL, 0);
    at = 0;
    for (size_t i = 0; i < count; i++) {
        next_element(t.bytes, t.len, &at, &e, &found, NULL);
        if (make_element(m, t.bytes, &e, &l->items[i]) != DGXT_OK) {
            dgxt_list_free(m, l);
            return fail(err, DGXT_ERR_NOMEM, NULL, 0);
        }
        l->count++;
    }
    /* the parsed value stays as the text of the list, which takes over the reference *v held */
    l->text = *v;
    *v      = (dgxt_value_t){.kind = DGXT_LIST, .list = l};
    return DGXT_OK;
}

/* ---- Changing a list ---------------------------------------------------- */

DGXT_STEP DGXT_NEAR_STEP dgxt_status_t dgxt_list_unique(dgxt_mem_t *m, dgxt_value_t *v, size_t room, dgxt_error_t *err)
{
    dgxt_status_t st = dgxt_list_get(m, v, err);
    if (st != DGXT_OK) return st;
    size_t count = dgxt_list_count(*v);
    if (room > UINT32_MAX - count) return fail(err, DGXT_ERR_NOMEM, NULL, 0);
    size_t need = count + room;
    if (v->kind == DGXT_LIST && v->list->refs == 1) {
        dgxt_list_t *l = v->list;
        if (l->cap < need) {
            dgxt_list_t *n = list_alloc_grow(m, need, (size_t)l->cap * 2);
            if (!n) return fail(err, DGXT_ERR_NOMEM, NULL, 0);
            memcpy(n->items, l->items, (size_t)l->count * sizeof(dgxt_value_t));
            n->count = l->count;
            n->text  = l->text;
            dgxt_free(m, l, list_size(l->cap));
            v->list = l = n;
        }
        dgxt_drop(m, l->text);
        l->text = dgxt_value_none();
        return DGXT_OK;
    }
    dgxt_list_t *l = list_alloc_grow(m, need, 4);
    if (!l) return fail(err, DGXT_ERR_NOMEM, NULL, 0);
    for (size_t i = 0; i < count; i++)
        l->items[i] = dgxt_ref(dgxt_list_item(*v, i));
    l->count = (uint32_t)count;
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_LIST, .list = l};
    return DGXT_OK;
}

dgxt_status_t dgxt_list_append(dgxt_mem_t *m, dgxt_value_t *v, dgxt_value_t item, dgxt_error_t *err)
{
    /* the reference is added first, so a list appended to itself is shared and copied: it never contains itself */
    dgxt_ref(item);
    dgxt_status_t st = dgxt_list_unique(m, v, 1, err);
    if (st != DGXT_OK) {
        dgxt_drop(m, item);
        return st;
    }
    v->list->items[v->list->count++] = item;
    return DGXT_OK;
}

/* ---- Making the text of a list ------------------------------------------ */

/* element i of the text of a container: an item, or for a structure each field after its name */
static dgxt_value_t text_element(dgxt_value_t v, const dgxt_value_t *item, uint32_t i)
{
    if (v.kind != DGXT_STRUCT) return item[i];
    return i & 1 ? item[i / 2] : dgxt_struct_key(v.strct, i / 2);
}

/* the bytes on the stack a short text of a container is written to first */
#define SHORT_TEXT 48

/* generates the text of a list, a dictionary or a structure whose elements all have their text */
static dgxt_status_t make_text(dgxt_mem_t *m, dgxt_value_t v)
{
    uint32_t      count;
    dgxt_value_t *item = container_items(v, &count);
    dgxt_value_t *slot = container_text_slot(v);
    if (v.kind == DGXT_STRUCT) count *= 2;
    if (!count) {
        *slot = dgxt_value_empty();
        return DGXT_OK;
    }
    /* a short text, as that of a few numbers for a key of a dictionary, is written at once and copied: its elements are gone through once */
    size_t      len = 0;
    dgxt_text_t t;
    char        small[SHORT_TEXT];
    for (uint32_t i = 0;; i++) {
        if (i == count) {
            dgxt_value_t made;
            if (dgxt_str_new(m, small, len, &made) != DGXT_OK) return DGXT_ERR_NOMEM;
            *slot = made;
            return DGXT_OK;
        }
        dgxt_value_t e = text_element(v, item, i);
        dgxt_text_peek(e, &t);
        /* a space before it, and a backslash before each byte or two braces around it */
        if (t.len > SHORT_TEXT || len + 1 + 2 * t.len + 2 > SHORT_TEXT) break;
        if (i) small[len++] = ' ';
        len += dgxt_quote_write(t.bytes, t.len, e.kind == DGXT_INT ? DGXT_QUOTE_NONE : dgxt_quote_scan(t.bytes, t.len, i == 0), i == 0, small + len);
    }
    len = 0;
    for (uint32_t i = 0; i < count; i++) {
        dgxt_text_peek(text_element(v, item, i), &t);
        size_t n = dgxt_quote_write(t.bytes, t.len, dgxt_quote_scan(t.bytes, t.len, i == 0), i == 0, NULL) + (i > 0);
        if (n > SIZE_MAX - len) return DGXT_ERR_NOMEM;
        len += n;
    }
    dgxt_str_t *s = dgxt_str_alloc(m, len);
    if (!s) return DGXT_ERR_NOMEM;
    len = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (i) s->bytes[len++] = ' ';
        dgxt_text_peek(text_element(v, item, i), &t);
        len += dgxt_quote_write(t.bytes, t.len, dgxt_quote_scan(t.bytes, t.len, i == 0), i == 0, s->bytes + len);
    }
    *slot = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGXT_OK;
}

typedef struct
{
    dgxt_value_t obj;   /* a list, a dictionary or a structure */
    uint32_t     index; /* the element being looked at */
} frame_t;

#define FRAMES 8

/* whether the value a text slot holds has its text: a reference, the text of a list made of it, may have none yet */
static bool slot_has_text(dgxt_value_t slot)
{
    return slot.kind != DGXT_NONE && (slot.kind != DGXT_REF || slot.ref->text.kind != DGXT_NONE);
}

/* a list, a dictionary or a structure whose text is not generated yet */
static bool lacks_text(dgxt_value_t e)
{
    return is_container(e) && !slot_has_text(*container_text_slot(e));
}

/* the text of a container whose elements all have theirs: made of them, or that of the reference it was made of */
static dgxt_status_t make_slot(dgxt_mem_t *m, dgxt_value_t v)
{
    dgxt_value_t slot = *container_text_slot(v);
    return slot.kind == DGXT_REF ? dgxt_object_text(m, slot) : make_text(m, v);
}

/*
 * The text slot of a container nested in the one dgxt_container_text() is
 * making the text of, which it made the text of: aux8 MADE, and aux16 the
 * place on its stack of frames the container had then. One nested deeper
 * than a place can number keeps its text, which is no more than a cache.
 */
#define MADE       1
#define MADE_PLACE UINT16_MAX

/* whether the walk made the text of element e, which it now comes to at place at, at that place */
static bool made_at(dgxt_value_t e, size_t at)
{
    if (!is_container(e)) return false;
    dgxt_value_t slot = *container_text_slot(e);
    return slot.kind == DGXT_STR && slot.aux8 == MADE && slot.aux16 == at;
}

/*
 * The marks of the texts made below the container of frames[base], in its
 * elements [0, stop) and those nested in them, go; with drop the texts go
 * too, memory having failed. An element is gone into only at the place it
 * had when its text was made, so that the frames above have room for those
 * made below it, as they had: held twice, it is passed over at the other
 * place, and comes to its marks where it was made, a frame nearer the top.
 */
static void sweep(dgxt_mem_t *m, frame_t *frames, size_t cap, size_t base, uint32_t stop, bool drop)
{
    size_t   depth = base + 1;
    uint32_t at    = 0;
    for (;;) {
        frame_t      *f = &frames[depth - 1];
        uint32_t      count, *i = depth - 1 == base ? &at : &f->index;
        dgxt_value_t *item = container_items(f->obj, &count);
        if (depth - 1 == base) count = stop;
        while (*i < count && !(depth < cap && made_at(item[*i], depth)))
            ++*i;
        if (*i < count) {
            dgxt_value_t  e    = item[(*i)++];
            dgxt_value_t *slot = container_text_slot(e);
            slot->aux8         = 0;
            slot->aux16        = 0;
            if (drop) {
                dgxt_drop(m, *slot);
                *slot = dgxt_value_none();
            }
            frames[depth++] = (frame_t){e, 0};
            continue;
        }
        if (depth - 1 == base) return;
        depth--;
    }
}

/* the text of an element that holds no values, made here: that of a reference or of bytes; nothing to make for the others */
static dgxt_status_t leaf_text(dgxt_mem_t *m, dgxt_value_t e)
{
    if (e.kind == DGXT_REF) return dgxt_object_text(m, e);
    if (e.kind == DGXT_BYTES) return dgxt_bytes_text(m, e.bytes);
    return DGXT_OK;
}

/*
 * The texts of nested lists, dictionaries and structures are generated
 * first, the deepest first, and kept. A stack of the objects on the way
 * down replaces recursion; it takes memory only for objects nested deeper
 * than FRAMES. The texts made below the container are marked while it
 * runs: when memory fails they go again, as a text is no more than a
 * cache, so that a script that takes the error has its memory back.
 */
static __attribute__((noinline)) dgxt_status_t nested_text(dgxt_mem_t *m, dgxt_value_t v)
{
    frame_t       first[FRAMES], *frames = first;
    size_t        depth = 0, cap = FRAMES, made = 0;
    dgxt_status_t st = DGXT_OK;
    frames[depth++]  = (frame_t){v, 0};
    while (depth) {
        frame_t      *f = &frames[depth - 1];
        uint32_t      count;
        dgxt_value_t *item = container_items(f->obj, &count);
        /* a reference or bytes among the elements has its text made here: they hold no values */
        while (f->index < count && !lacks_text(item[f->index]) && (st = leaf_text(m, item[f->index])) == DGXT_OK)
            f->index++;
        if (st != DGXT_OK) break;
        if (f->index < count) {
            if (depth == cap) {
                frame_t *more = cap <= SIZE_MAX / 2 / sizeof(frame_t) ? dgxt_alloc(m, cap * 2 * sizeof(frame_t)) : NULL;
                if (!more) {
                    st = DGXT_ERR_NOMEM;
                    break;
                }
                memcpy(more, frames, cap * sizeof(frame_t));
                if (frames != first) dgxt_free(m, frames, cap * sizeof(frame_t));
                frames = more;
                cap *= 2;
            }
            frames[depth] = (frame_t){item[frames[depth - 1].index], 0};
            depth++;
            continue;
        }
        st = make_slot(m, f->obj);
        if (st != DGXT_OK) break;
        dgxt_value_t *slot = container_text_slot(f->obj);
        if (depth > 1 && depth - 1 < MADE_PLACE && slot->kind == DGXT_STR) {
            slot->aux8  = MADE;
            slot->aux16 = (uint16_t)(depth - 1);
            made++;
        }
        depth--;
    }
    if (made && st == DGXT_OK) {
        uint32_t count;
        container_items(v, &count);
        frames[0] = (frame_t){v, 0};
        sweep(m, frames, cap, 0, count, false);
    }
    /* the frames left on the stack, the deepest first: the elements of each before the one the walk was in */
    for (size_t k = depth; made && k--;)
        sweep(m, frames, cap, k, frames[k].index, true);
    if (frames != first) dgxt_free(m, frames, cap * sizeof(frame_t));
    return st;
}

dgxt_status_t dgxt_container_text(dgxt_mem_t *m, dgxt_value_t v)
{
    if (!is_container(v)) return leaf_text(m, v);
    if (slot_has_text(*container_text_slot(v))) return DGXT_OK;
    /* a list or a dictionary of values that hold no others and have their texts, the common one, needs no walk */
    if (v.kind != DGXT_STRUCT && container_text_slot(v)->kind == DGXT_NONE) {
        uint32_t      count, i = 0;
        dgxt_value_t *item = container_items(v, &count);
        while (i < count && !is_container(item[i]) && item[i].kind != DGXT_REF && item[i].kind != DGXT_BYTES)
            i++;
        if (i == count) return make_text(m, v);
    }
    return nested_text(m, v);
}

dgxt_status_t dgxt_list_text(dgxt_mem_t *m, dgxt_list_t *list)
{
    return dgxt_container_text(m, (dgxt_value_t){.kind = DGXT_LIST, .list = list});
}

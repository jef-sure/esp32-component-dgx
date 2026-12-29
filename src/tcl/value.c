/*
 * value.c
 *
 *  Values of the Tcl interpreter: cells and references, strings, the text
 *  of a value and the number or truth value it reads as, error messages.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <string.h>

#include "dgx_tcl_priv.h"

_Static_assert(sizeof(dgxt_value_t) == 2 * sizeof(void *), "a value is a kind and a word");
_Static_assert(sizeof(dgxt_ustr_t) == 12 && sizeof(dgxt_ulist_t) == 8, "records of a module have fixed sizes");
_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "a module is read in place, least significant byte first");
_Static_assert(DGXT_REF < 32, "dgxt_text_stays() tells the kinds by the bits of a word");

/* ---- Strings ------------------------------------------------------------ */

static size_t str_size(uint32_t cap)
{
    return offsetof(dgxt_str_t, bytes) + (size_t)cap + 1;
}

/* an empty string with a single reference and room for cap bytes */
static dgxt_str_t *str_alloc(dgxt_mem_t *m, size_t cap)
{
    if (cap >= UINT32_MAX || cap > SIZE_MAX - offsetof(dgxt_str_t, bytes) - 1) return NULL;
    dgxt_str_t *s = dgxt_alloc(m, str_size((uint32_t)cap));
    if (!s) return NULL;
    s->refs     = 1;
    s->len      = 0;
    s->cap      = (uint32_t)cap;
    s->i        = 0;
    s->num      = 0;
    s->bytes[0] = 0;
    return s;
}

DGXT_HOT dgxt_str_t *dgxt_str_alloc(dgxt_mem_t *m, size_t len)
{
    dgxt_str_t *s = str_alloc(m, len);
    if (s) {
        s->len        = (uint32_t)len;
        s->bytes[len] = 0;
    }
    return s;
}

/* the characters of ASCII, each a constant text with a NUL after it */
#define C1(c)  {(char)(c), 0}
#define C8(c)  C1(c), C1((c) + 1), C1((c) + 2), C1((c) + 3), C1((c) + 4), C1((c) + 5), C1((c) + 6), C1((c) + 7)
#define C32(c) C8(c), C8((c) + 8), C8((c) + 16), C8((c) + 24)
static const char ascii[0x80][2] = {C32(0), C32(0x20), C32(0x40), C32(0x60)};

DGXT_STEP dgxt_status_t dgxt_str_new(dgxt_mem_t *m, const char *text, size_t len, dgxt_value_t *out)
{
    /* one character of ASCII takes no memory; a digit is no integer here, as callers want a text that has a place of its own */
    if (len == 1 && (unsigned char)text[0] < 0x80) {
        *out = dgxt_value_ctext(ascii[(unsigned char)text[0]], 1);
        return DGXT_OK;
    }
    if (!len) {
        *out = dgxt_value_empty();
        return DGXT_OK;
    }
    dgxt_str_t *s = dgxt_str_alloc(m, len);
    if (!s) return DGXT_ERR_NOMEM;
    memcpy(s->bytes, text, len);
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGXT_OK;
}

DGXT_STEP dgxt_status_t dgxt_str_append(dgxt_mem_t *m, dgxt_value_t *v, const char *text, size_t len)
{
    if (!len) return DGXT_OK;
    if (v->kind == DGXT_STR && v->str->refs == 1 && v->str->cap - v->str->len >= len) {
        dgxt_str_t *s = v->str;
        memmove(s->bytes + s->len, text, len);
        s->len += (uint32_t)len;
        s->bytes[s->len] = 0;
        s->num           = 0;
        return DGXT_OK;
    }
    dgxt_text_t   old;
    dgxt_status_t st = dgxt_text_of(m, *v, &old);
    if (st != DGXT_OK) return st;
    if (len > SIZE_MAX / 2 - old.len) return DGXT_ERR_NOMEM;
    size_t need = old.len + len;
    /* room to grow, as appends tend to follow each other; the exact size when that does not fit */
    dgxt_str_t *s = str_alloc(m, need * 2);
    if (!s) s = str_alloc(m, need);
    if (!s) return DGXT_ERR_NOMEM;
    memcpy(s->bytes, old.bytes, old.len);
    memcpy(s->bytes + old.len, text, len);
    s->len         = (uint32_t)need;
    s->bytes[need] = 0;
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGXT_OK;
}

/* ---- Bytes -------------------------------------------------------------- */

static size_t bytes_size(uint32_t cap)
{
    return offsetof(dgxt_bytes_t, data) + (size_t)cap + 1;
}

/* empty bytes with a single reference and room for cap */
static dgxt_bytes_t *bytes_alloc(dgxt_mem_t *m, size_t cap)
{
    if (cap >= UINT32_MAX || cap > SIZE_MAX - offsetof(dgxt_bytes_t, data) - 1) return NULL;
    dgxt_bytes_t *b = dgxt_alloc(m, bytes_size((uint32_t)cap));
    if (!b) return NULL;
    b->refs    = 1;
    b->len     = 0;
    b->cap     = (uint32_t)cap;
    b->high    = 0;
    b->text    = dgxt_value_none();
    b->data[0] = 0;
    return b;
}

dgxt_bytes_t *dgxt_bytes_alloc(dgxt_mem_t *m, size_t len)
{
    dgxt_bytes_t *b = bytes_alloc(m, len);
    if (b) b->len = (uint32_t)len;
    return b;
}

static uint32_t count_high(const uint8_t *data, size_t len)
{
    uint32_t n = 0;
    for (size_t i = 0; i < len; i++)
        n += data[i] >> 7;
    return n;
}

dgxt_value_t dgxt_bytes_done(dgxt_bytes_t *b)
{
    b->high         = count_high(b->data, b->len);
    b->data[b->len] = 0;
    return (dgxt_value_t){.kind = DGXT_BYTES, .bytes = b};
}

dgxt_status_t dgxt_bytes_new(dgxt_mem_t *m, const uint8_t *data, size_t len, dgxt_value_t *out)
{
    if (!len) {
        *out = dgxt_value_empty();
        return DGXT_OK;
    }
    dgxt_bytes_t *b = dgxt_bytes_alloc(m, len);
    if (!b) return DGXT_ERR_NOMEM;
    memcpy(b->data, data, len);
    *out = dgxt_bytes_done(b);
    return DGXT_OK;
}

static void bytes_free(dgxt_mem_t *m, dgxt_bytes_t *b)
{
    dgxt_drop(m, b->text);
    dgxt_free(m, b, bytes_size(b->cap));
}

DGXT_RARE dgxt_status_t dgxt_bytes_room(dgxt_mem_t *m, dgxt_value_t *v, size_t add)
{
    dgxt_bytes_t *b = v->kind == DGXT_BYTES ? v->bytes : NULL;
    if (b && b->refs == 1 && b->cap - b->len >= add) return DGXT_OK;
    size_t old = b ? b->len : 0;
    if (add > SIZE_MAX / 4 - old) return DGXT_ERR_NOMEM;
    size_t need = old + add;
    /* room to grow, as appends tend to follow each other; the exact size when that does not fit */
    dgxt_bytes_t *n = bytes_alloc(m, need * 2);
    if (!n) n = bytes_alloc(m, need);
    if (!n) return DGXT_ERR_NOMEM;
    if (old) memcpy(n->data, b->data, old + 1);
    n->len  = (uint32_t)old;
    n->high = b ? b->high : 0;
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_BYTES, .bytes = n};
    return DGXT_OK;
}

dgxt_status_t dgxt_bytes_append(dgxt_mem_t *m, dgxt_value_t *v, const uint8_t *data, size_t len)
{
    if (!len) return DGXT_OK;
    /* data in the bytes themselves, which may move */
    dgxt_bytes_t *b      = v->kind == DGXT_BYTES ? v->bytes : NULL;
    size_t        inside = b && data >= b->data && data < b->data + b->len ? (size_t)(data - b->data) : SIZE_MAX;
    if (dgxt_bytes_room(m, v, len) != DGXT_OK) return DGXT_ERR_NOMEM;
    b = v->bytes;
    if (inside != SIZE_MAX) data = b->data + inside;
    memmove(b->data + b->len, data, len);
    b->high += count_high(b->data + b->len, len);
    b->len += (uint32_t)len;
    b->data[b->len] = 0;
    /* the text no longer is that of the bytes */
    dgxt_drop(m, b->text);
    b->text = dgxt_value_none();
    return DGXT_OK;
}

dgxt_status_t dgxt_bytes_text(dgxt_mem_t *m, dgxt_bytes_t *b)
{
    if (!b->high || b->text.kind != DGXT_NONE) return DGXT_OK;
    dgxt_str_t *s = dgxt_str_alloc(m, (size_t)b->len + b->high);
    if (!s) return DGXT_ERR_NOMEM;
    char *p = s->bytes;
    for (uint32_t i = 0; i < b->len; i++) {
        uint8_t c = b->data[i];
        if (c < 0x80) *p++ = (char)c;
        else {
            *p++ = (char)(0xc0 | c >> 6);
            *p++ = (char)(0x80 | (c & 0x3f));
        }
    }
    b->text = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGXT_OK;
}

/* the first byte from 0x80 on in a text, or len */
static size_t first_high(const char *text, size_t len)
{
    size_t i = 0;
    while (i < len && (unsigned char)text[i] < 0x80)
        i++;
    return i;
}

DGXT_RARE dgxt_status_t dgxt_bytes_of(dgxt_mem_t *m, dgxt_value_t v, dgxt_bin_t *t, dgxt_value_t *made, size_t *wide, uint32_t *cp)
{
    *made = dgxt_value_none();
    *wide = SIZE_MAX;
    if (v.kind == DGXT_BYTES) {
        t->data = v.bytes->data;
        t->len  = v.bytes->len;
        return DGXT_OK;
    }
    dgxt_text_t   text;
    dgxt_status_t st = dgxt_text_of(m, v, &text);
    if (st != DGXT_OK) return st;
    size_t at = first_high(text.bytes, text.len);
    if (at == text.len) {
        /* a text of ASCII is its own bytes; that of a number lies in the buffer of t */
        if (text.bytes == text.buf) {
            memcpy(t->buf, text.buf, text.len + 1);
            text.bytes = t->buf;
        }
        t->data = (const uint8_t *)text.bytes;
        t->len  = text.len;
        return DGXT_OK;
    }
    /* the characters, each a byte: no more bytes than the text has */
    size_t n = at, chars = at;
    for (size_t p = at; p < text.len; chars++) {
        uint32_t c;
        p += dgxt_utf8_get(text.bytes + p, text.len - p, &c);
        if (c > 0xff) {
            *wide = chars;
            *cp   = c;
            return DGXT_OK;
        }
        n++;
    }
    dgxt_bytes_t *b = dgxt_bytes_alloc(m, n);
    if (!b) return DGXT_ERR_NOMEM;
    memcpy(b->data, text.bytes, at);
    for (size_t p = at, k = at; p < text.len; k++) {
        uint32_t c;
        p += dgxt_utf8_get(text.bytes + p, text.len - p, &c);
        b->data[k] = (uint8_t)c;
    }
    *made   = dgxt_bytes_done(b);
    t->data = b->data;
    t->len  = n;
    return DGXT_OK;
}

/* ---- Objects of references ---------------------------------------------- */

uint32_t dgxt_object_place(const dgx_tcl_t *tcl, uintptr_t a)
{
    uint32_t lo = 0, hi = tcl->nobjects;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if ((uintptr_t)tcl->objects[mid] < a) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

void dgxt_objects_remove(dgx_tcl_t *tcl, dgxt_object_t ***array, uint32_t *count, uint32_t *cap, uint32_t at)
{
    dgxt_mem_t *m = tcl->config.memory;
    memmove(&(*array)[at], &(*array)[at + 1], (*count - at - 1) * sizeof **array);
    if (--*count && *count >= *cap / 4) return;
    /* an array a quarter full gives back half of it, an empty one all; without memory for the smaller one it stays */
    uint32_t        half = *count ? *cap / 2 : 0;
    dgxt_object_t **less = half ? dgxt_alloc(m, half * sizeof **array) : NULL;
    if (half && !less) return;
    if (half) memcpy(less, *array, *count * sizeof **array);
    dgxt_free(m, *array, *cap * sizeof **array);
    *array = less;
    *cap   = half;
}

void dgxt_object_unlist(dgx_tcl_t *tcl, dgxt_object_t *o)
{
    uint32_t at = dgxt_object_place(tcl, (uintptr_t)o);
    if (at < tcl->nobjects && tcl->objects[at] == o) dgxt_objects_remove(tcl, &tcl->objects, &tcl->nobjects, &tcl->objects_cap, at);
}

void dgxt_object_let_go(dgxt_object_t *o)
{
    void      *ptr = o->ptr;
    dgx_tcl_t *tcl = o->tcl;
    o->flags |= DGXT_OBJECT_DEAD;
    o->ptr = NULL;
    /* a vector: what is kept for it goes first */
    if (tcl->kept && o->type->elements) tcl->kept->drop(tcl, ptr);
    if (!(o->flags & DGXT_OBJECT_OWNED) || !o->type->release) return;
    /* the function runs inside the interpreter, which refuses to be run, loaded, started or ended meanwhile, as in a watch */
    tcl->notifying++;
    o->type->release(ptr);
    tcl->notifying--;
}

void dgxt_object_unpend(dgxt_object_t *o)
{
    dgx_tcl_t *tcl = o->tcl;
    o->flags &= (uint8_t)~DGXT_OBJECT_PENDING;
    for (uint32_t i = tcl->npending; i--;)
        if (tcl->pending[i] == o) {
            dgxt_objects_remove(tcl, &tcl->pending, &tcl->npending, &tcl->pending_cap, i);
            return;
        }
}

/* the last value of a reference has gone: a live object without a name goes with it, and the path of a call no instance was made at */
static void object_free(dgxt_mem_t *m, dgxt_object_t *o)
{
    if (!(o->flags & DGXT_OBJECT_DEAD)) {
        dgxt_object_unlist(o->tcl, o);
        dgxt_object_let_go(o);
    } else if (o->flags & DGXT_OBJECT_PENDING) {
        dgxt_object_unpend(o);
        /* a constructor in C called at once that paused: its type lets the object it was called for go, when it made no object in C */
        if (o->flags & DGXT_OBJECT_DIRECT) o->type->release(o);
    }
    dgxt_drop(m, o->text);
    /* an object of a class of a module has its variables after its record, let go when it was destroyed */
    dgxt_free(m, o, sizeof *o + (o->flags & DGXT_OBJECT_OO ? sizeof(dgxt_oo_t) + dgxt_oo_of(o)->nvars * sizeof(dgxt_value_t) : 0));
}

dgxt_status_t dgxt_object_text(dgxt_mem_t *m, dgxt_value_t v)
{
    dgxt_object_t *o = v.ref;
    if (o->text.kind != DGXT_NONE) return DGXT_OK;
    /* &, the name of the type, .0x and the address in hex, as a pointer prints */
    char      hex[2 * sizeof(uintptr_t)];
    size_t    nhex = 0, nlen = strlen(o->type->name);
    uintptr_t a = (uintptr_t)o;
    do
        hex[sizeof hex - ++nhex] = "0123456789abcdef"[a & 15];
    while (a >>= 4);
    dgxt_str_t *s = dgxt_str_alloc(m, 1 + nlen + 3 + nhex);
    if (!s) return DGXT_ERR_NOMEM;
    s->bytes[0] = '&';
    memcpy(s->bytes + 1, o->type->name, nlen);
    memcpy(s->bytes + 1 + nlen, ".0x", 3);
    memcpy(s->bytes + 4 + nlen, hex + sizeof hex - nhex, nhex);
    o->text = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGXT_OK;
}

/* ---- References --------------------------------------------------------- */

DGXT_HOT DGXT_NEAR void dgxt_drop(dgxt_mem_t *m, dgxt_value_t v)
{
    if (!DGXT_COUNTED(v.kind) || --*(uint32_t *)v.obj) return;
    switch (v.kind) {
    case DGXT_STR:
        dgxt_free(m, v.str, str_size(v.str->cap));
        break;
    case DGXT_BYTES:
        bytes_free(m, v.bytes);
        break;
    case DGXT_LIST:
    case DGXT_DICT:
    case DGXT_STRUCT:
        dgxt_container_free(m, v);
        break;
    default:
        /* a reference is told apart here, not by a case of its own, which would add a comparison to the switch for the other kinds */
        if (v.kind == DGXT_REF) object_free(m, v.ref);
        else dgxt_free(m, v.obj, sizeof(dgxt_wide_t));
        break;
    }
}

/* ---- Text --------------------------------------------------------------- */

DGXT_HOT DGXT_NEAR bool dgxt_text_peek(dgxt_value_t v, dgxt_text_t *t)
{
    /* most texts asked for are strings, made or of a module: told before the table of the switch is read */
    if (v.kind == DGXT_STR) {
        t->bytes = v.str->bytes;
        t->len   = v.str->len;
        return true;
    }
    if (v.kind == DGXT_USTR) {
        t->bytes = dgxt_ustr_bytes(v.ustr);
        t->len   = v.ustr->len;
        return true;
    }
    switch (v.kind) {
    case DGXT_INT:
        t->len   = dgxt_num_int_text(v.i, t->buf);
        t->bytes = t->buf;
        return true;
    case DGXT_FLOAT:
        t->len   = dgxt_num_float_text(v.f, t->buf);
        t->bytes = t->buf;
        return true;
    case DGXT_CTEXT:
        t->bytes = v.ctext;
        t->len   = dgxt_ctext_len(v);
        return true;
    case DGXT_ULIST:
        return dgxt_text_peek(dgxt_value_ustr(dgxt_ulist_text(v.ulist)), t);
    case DGXT_BYTES:
        /* bytes below 0x80 alone are their own text */
        if (v.bytes->high) return v.bytes->text.kind != DGXT_NONE && dgxt_text_peek(v.bytes->text, t);
        t->bytes = (const char *)v.bytes->data;
        t->len   = v.bytes->len;
        return true;
    case DGXT_LIST:
        /* the text of a list is never a list */
        return v.list->text.kind != DGXT_NONE && dgxt_text_peek(v.list->text, t);
    case DGXT_DICT:
        return v.dict->text.kind != DGXT_NONE && dgxt_text_peek(v.dict->text, t);
    case DGXT_STRUCT:
        return v.strct->text.kind != DGXT_NONE && dgxt_text_peek(v.strct->text, t);
    default:
        /* a reference is told apart here, not by a case of its own, which would add a comparison to the switch for the other kinds */
        if (v.kind == DGXT_REF) return v.ref->text.kind != DGXT_NONE && dgxt_text_peek(v.ref->text, t);
        if (DGXT_IS_WIDE(v.kind)) {
            t->len   = dgxt_wide_ops.text(v, t->buf);
            t->bytes = t->buf;
            return true;
        }
        t->bytes = "";
        t->len   = 0;
        return true;
    }
}

DGXT_HOT DGXT_NEAR dgxt_status_t dgxt_text_of(dgxt_mem_t *m, dgxt_value_t v, dgxt_text_t *t)
{
    if (dgxt_text_peek(v, t)) return DGXT_OK;
    dgxt_status_t st = dgxt_container_text(m, v);
    if (st != DGXT_OK) return st;
    dgxt_text_peek(v, t);
    return DGXT_OK;
}

/* ---- Numbers and truth -------------------------------------------------- */

static bool is_space(int c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/*
 * Finds, without memory, the value whose text stands for the text of v. A
 * list whose text is not generated yet and that has a single element stands
 * for that element, which the list writes as it is if it reads as a number
 * or a boolean; *in_list is then set, as white space at either end of the
 * element would be quoted. Returns false for a list of two elements or
 * more, whose text has a space inside and is never a number or a boolean.
 */
DGXT_STEP static bool scalar_of(dgxt_value_t *v, bool *in_list)
{
    *in_list = false;
    for (;;) {
        /* a dictionary has pairs: its text has a space inside, or is empty */
        if (v->kind == DGXT_DICT) {
            if (v->dict->count) return false;
            *v = dgxt_value_empty();
            break;
        }
        /* a structure has a field, so its text has a space inside; that of a reference, the last kind, begins with & */
        if (v->kind >= DGXT_STRUCT) return false;
        if (v->kind != DGXT_LIST || v->list->text.kind != DGXT_NONE) break;
        if (v->list->count == 0) {
            *v = dgxt_value_empty();
            break;
        }
        if (v->list->count > 1) return false;
        *v       = v->list->items[0];
        *in_list = true;
    }
    return true;
}

/* the number of a value; a list here has its text */
DGXT_STEP static dgxt_num_kind_t scalar_num(dgxt_value_t v, dgxt_num_t *num)
{
    switch (v.kind) {
    case DGXT_INT:
        num->kind = DGXT_NUM_INT;
        num->i    = v.i;
        return DGXT_NUM_INT;
    case DGXT_FLOAT:
        num->kind = DGXT_NUM_FLOAT;
        num->f    = v.f;
        return DGXT_NUM_FLOAT;
    case DGXT_STR: {
        dgxt_str_t *s = v.str;
        if (!s->num) {
            dgxt_num_parse(s->bytes, s->len, num);
            s->num = (uint8_t)(num->kind + 1);
            if (num->kind == DGXT_NUM_INT) s->i = num->i;
            else if (num->kind == DGXT_NUM_FLOAT) s->f = num->f;
        }
        num->kind = (dgxt_num_kind_t)(s->num - 1);
        if (num->kind == DGXT_NUM_INT) num->i = s->i;
        else if (num->kind == DGXT_NUM_FLOAT) num->f = s->f;
        return num->kind;
    }
    case DGXT_ULIST:
        v = dgxt_value_ustr(dgxt_ulist_text(v.ulist));
        /* fall through */
    case DGXT_USTR: {
        const dgxt_ustr_t *u = v.ustr;
        if (!u->num) return dgxt_num_parse(dgxt_ustr_bytes(u), u->len, num);
        num->kind = (dgxt_num_kind_t)(u->num - 1);
        if (num->kind == DGXT_NUM_INT) num->i = u->i;
        else if (num->kind == DGXT_NUM_FLOAT) num->f = u->f;
        return num->kind;
    }
    case DGXT_CTEXT:
        /* not kept: the text is the program's, and a cell has no room for the number */
        return dgxt_num_parse(v.ctext, dgxt_ctext_len(v), num);
    case DGXT_BYTES:
        /* nor that of bytes, which a number is seldom read from; a byte from 0x80 on is in no number */
        if (v.bytes->high) {
            num->kind = DGXT_NUM_NONE;
            return DGXT_NUM_NONE;
        }
        return dgxt_num_parse((const char *)v.bytes->data, v.bytes->len, num);
    case DGXT_LIST:
        return scalar_num(v.list->text, num);
    case DGXT_DICT:
        return scalar_num(v.dict->text, num);
    case DGXT_WIDE:
    case DGXT_WIDEBOX: {
        /* an int64_t where an integer of 32 bits is read: one that fits is that integer */
        const int64_t i = dgxt_wide_get(v);
        num->i          = (int32_t)i;
        return num->kind = num->i == i ? DGXT_NUM_INT : DGXT_NUM_OVERFLOW;
    }
    default:
        num->kind = DGXT_NUM_NONE;
        return DGXT_NUM_NONE;
    }
}

/* white space at either end of the text of a value; a list here has its text, and bytes without one are no number */
static bool spaced(dgxt_value_t v)
{
    dgxt_text_t t;
    if (!dgxt_text_peek(v, &t)) return false;
    return t.len && (is_space((unsigned char)t.bytes[0]) || is_space((unsigned char)t.bytes[t.len - 1]));
}

DGXT_STEP DGXT_NEAR_STEP dgxt_num_kind_t dgxt_num_of(dgxt_value_t v, dgxt_num_t *num)
{
    if (v.kind == DGXT_INT) {
        num->i = v.i;
        return num->kind = DGXT_NUM_INT;
    }
    bool in_list;
    num->kind = DGXT_NUM_NONE;
    if (!scalar_of(&v, &in_list)) return DGXT_NUM_NONE;
    if (scalar_num(v, num) != DGXT_NUM_NONE && in_list && spaced(v)) num->kind = DGXT_NUM_NONE;
    return num->kind;
}

DGXT_STEP dgxt_bool_t dgxt_bool_of(dgxt_value_t v)
{
    bool in_list;
    if (!scalar_of(&v, &in_list)) return DGXT_BOOL_NONE;
    if (in_list && spaced(v)) return DGXT_BOOL_NONE;
    dgxt_num_t num;
    switch (scalar_num(v, &num)) {
    case DGXT_NUM_INT:
        return num.i ? DGXT_BOOL_TRUE : DGXT_BOOL_FALSE;
    case DGXT_NUM_FLOAT:
        return num.f != num.f ? DGXT_BOOL_NAN : num.f != 0 ? DGXT_BOOL_TRUE : DGXT_BOOL_FALSE;
    case DGXT_NUM_OVERFLOW:
        return DGXT_IS_WIDE(v.kind) ? DGXT_BOOL_TRUE : DGXT_BOOL_OVERFLOW;
    default:
        break;
    }
    /* not a number, so it can only be one of the words, which bytes without a text of their own are not */
    dgxt_text_t t;
    if (!dgxt_text_peek(v, &t)) return DGXT_BOOL_NONE;
    return dgxt_num_bool(t.bytes, t.len);
}

/* ---- Errors ------------------------------------------------------------- */

static size_t put(char *out, size_t at, const char *text)
{
    size_t n = strlen(text);
    memcpy(out + at, text, n);
    return at + n;
}

size_t dgxt_error_text(const dgxt_error_t *err, char out[DGXT_ERROR_TEXT_MAX])
{
    size_t n = 0;
    switch (err->status) {
    case DGXT_OK:
        break;
    case DGXT_ERR_NOMEM:
        n = put(out, n, "out of memory");
        break;
    case DGXT_ERR_LIST_BRACE:
        n = put(out, n, "unmatched open brace in list");
        break;
    case DGXT_ERR_LIST_QUOTE:
        n = put(out, n, "unmatched open quote in list");
        break;
    case DGXT_ERR_DICT_ODD:
        n = put(out, n, "missing value to go with key");
        break;
    case DGXT_ERR_LIST_AFTER_BRACE:
    case DGXT_ERR_LIST_AFTER_QUOTE: {
        n = put(out, n, err->status == DGXT_ERR_LIST_AFTER_BRACE ? "list element in braces followed by \"" : "list element in quotes followed by \"");
        size_t quote = err->quote_len < DGXT_ERROR_QUOTE_MAX ? err->quote_len : DGXT_ERROR_QUOTE_MAX;
        memcpy(out + n, err->quote, quote);
        n = put(out, n + quote, "\" instead of space");
        break;
    }
    }
    out[n] = 0;
    return n;
}

DGXT_USTR_CONST(nomem_text, "out of memory");

dgxt_value_t dgxt_error_value(dgxt_mem_t *m, const dgxt_error_t *err)
{
    char         text[DGXT_ERROR_TEXT_MAX];
    size_t       len = dgxt_error_text(err, text);
    dgxt_value_t v;
    if (err->status == DGXT_ERR_NOMEM || dgxt_str_new(m, text, len, &v) != DGXT_OK) return dgxt_value_ustr(&nomem_text.ustr);
    return v;
}

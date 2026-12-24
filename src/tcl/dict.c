/*
 * dict.c
 *
 *  Dictionaries of the Tcl interpreter: a value that keeps its pairs of key
 *  and value in the order they were added; reading one from the text of a
 *  list by the rules of Tcl 8.6, finding a key, changing a dictionary after
 *  copying it when others hold it, and changing one nested in others.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <string.h>

#include "dgx_tcl_priv.h"

/* ---- Dictionaries in memory --------------------------------------------- */

static size_t dict_size(size_t cap)
{
    return offsetof(dgxt_dict_t, kv) + cap * 2 * sizeof(dgxt_value_t);
}

/* the slots of the hash table of a dictionary of room for cap pairs: a power of two, at least twice cap */
static size_t index_slots(uint32_t cap)
{
    size_t n = 32;
    while (n < (size_t)cap * 2)
        n <<= 1;
    return n;
}

/* an empty dictionary with a single reference and room for cap >= 1 pairs */
static dgxt_dict_t *dict_alloc(dgxt_mem_t *m, size_t cap)
{
    if (!cap || cap > UINT32_MAX / 2 || cap > (SIZE_MAX - offsetof(dgxt_dict_t, kv)) / (2 * sizeof(dgxt_value_t))) return NULL;
    dgxt_dict_t *d = dgxt_alloc(m, dict_size(cap));
    if (!d) return NULL;
    d->refs  = 1;
    d->count = 0;
    d->cap   = (uint32_t)cap;
    d->text  = dgxt_value_none();
    d->index = NULL;
    return d;
}

/* room for need pairs, or for grow when that is more; the exact room when more does not fit */
static dgxt_dict_t *dict_alloc_grow(dgxt_mem_t *m, size_t need, size_t grow)
{
    dgxt_dict_t *d = grow > need ? dict_alloc(m, grow) : NULL;
    return d ? d : dict_alloc(m, need);
}

/* a slot of the hash table numbers a pair in 16 bits while the room of the dictionary fits, else in 32 */
static bool wide(const dgxt_dict_t *d)
{
    return d->cap >= UINT16_MAX;
}

static size_t slot_size(const dgxt_dict_t *d)
{
    return wide(d) ? sizeof(uint32_t) : sizeof(uint16_t);
}

static size_t slot_get(const dgxt_dict_t *d, size_t slot)
{
    return wide(d) ? ((const uint32_t *)d->index)[slot] : ((const uint16_t *)d->index)[slot];
}

static void index_free(dgxt_mem_t *m, dgxt_dict_t *d)
{
    if (d->index) dgxt_free(m, d->index, index_slots(d->cap) * slot_size(d));
    d->index = NULL;
}

DGXT_HOT void dgxt_dict_release(dgxt_mem_t *m, dgxt_dict_t *d)
{
    index_free(m, d);
    dgxt_free(m, d, dict_size(d->cap));
}

/* ---- Finding a key ------------------------------------------------------ */

#define NOT_FOUND DGXT_DICT_NONE

/* FNV-1a */
static uint32_t hash_text(const char *bytes, size_t len)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++)
        h = (h ^ (unsigned char)bytes[i]) * 16777619u;
    return h;
}

/* the text of a key a dictionary holds, which it has had since the key went in */
static void key_text(const dgxt_dict_t *d, size_t pos, dgxt_text_t *t)
{
    dgxt_text_peek(d->kv[2 * pos], t);
}

/* enters pair pos into the hash table, which has room for it */
static void index_add(dgxt_dict_t *d, size_t pos)
{
    size_t      mask = index_slots(d->cap) - 1;
    dgxt_text_t t;
    key_text(d, pos, &t);
    size_t slot = hash_text(t.bytes, t.len) & mask;
    while (slot_get(d, slot))
        slot = (slot + 1) & mask;
    if (wide(d)) ((uint32_t *)d->index)[slot] = (uint32_t)(pos + 1);
    else ((uint16_t *)d->index)[slot] = (uint16_t)(pos + 1);
}

/*
 * Small dictionaries are searched by comparing keys one after another,
 * which takes no memory but the pairs themselves. From DGXT_DICT_INDEX_MIN
 * pairs a table of pair numbers is made when a key is first looked for, 4
 * bytes for each pair there is room for at least, 8 from 65535 pairs of
 * room, which 16 bits cannot number. It is a cache: when memory for it is
 * not there the search goes on without, and it is dropped when a pair is
 * removed.
 */
static void index_build(dgxt_mem_t *m, dgxt_dict_t *d)
{
    if (d->index || d->count < DGXT_DICT_INDEX_MIN) return;
    size_t n = index_slots(d->cap);
    if (n > SIZE_MAX / slot_size(d)) return;
    void *ix = dgxt_alloc(m, n * slot_size(d));
    if (!ix) return;
    memset(ix, 0, n * slot_size(d));
    d->index = ix;
    for (size_t i = 0; i < d->count; i++)
        index_add(d, i);
}

DGXT_STEP static size_t lookup(dgxt_mem_t *m, dgxt_dict_t *d, const char *bytes, size_t len)
{
    dgxt_text_t t;
    index_build(m, d);
    if (d->index) {
        size_t mask = index_slots(d->cap) - 1;
        for (size_t slot = hash_text(bytes, len) & mask; slot_get(d, slot); slot = (slot + 1) & mask) {
            size_t pos = slot_get(d, slot) - 1;
            key_text(d, pos, &t);
            if (t.len == len && !memcmp(t.bytes, bytes, len)) return pos;
        }
        return NOT_FOUND;
    }
    for (size_t i = 0; i < d->count; i++) {
        key_text(d, i, &t);
        if (t.len == len && !memcmp(t.bytes, bytes, len)) return i;
    }
    return NOT_FOUND;
}

DGXT_STEP dgxt_status_t dgxt_dict_find(dgxt_mem_t *m, dgxt_value_t dict, dgxt_value_t key, size_t *pos)
{
    dgxt_text_t   t;
    dgxt_status_t st = dgxt_text_of(m, key, &t);
    *pos             = NOT_FOUND;
    if (st != DGXT_OK) return st;
    if (dict.kind == DGXT_DICT) *pos = lookup(m, dict.dict, t.bytes, t.len);
    else if (dict.kind == DGXT_STRUCT) *pos = dgxt_struct_find(dict.strct, t.bytes, t.len);
    return DGXT_OK;
}

static dgxt_status_t fail_with(dgxt_error_t *err, dgxt_status_t st)
{
    if (err) err->status = st, err->quote_len = 0;
    return st;
}

/* ---- Reading a dictionary ----------------------------------------------- */

/* a structure is read where it lies: its fields are the values, the names of its type the keys */

size_t dgxt_dict_count(dgxt_value_t v)
{
    return v.kind == DGXT_DICT ? v.dict->count : v.kind == DGXT_STRUCT ? v.strct->count : 0;
}

dgxt_value_t dgxt_dict_key(dgxt_value_t v, size_t i)
{
    return v.kind == DGXT_STRUCT ? dgxt_struct_key(v.strct, i) : v.dict->kv[2 * i];
}

dgxt_value_t dgxt_dict_value(dgxt_value_t v, size_t i)
{
    return v.kind == DGXT_STRUCT ? v.strct->fields[i] : v.dict->kv[2 * i + 1];
}

/*
 * Sets key, whose text is t, to val in a dictionary with a single reference
 * and room for one pair more: the value of a key it holds is replaced, a
 * new key goes last.
 */
DGXT_STEP static void set_text(dgxt_mem_t *m, dgxt_dict_t *d, dgxt_value_t key, const dgxt_text_t *t, dgxt_value_t val)
{
    size_t pos = lookup(m, d, t->bytes, t->len);
    if (pos != NOT_FOUND) {
        dgxt_value_t old   = d->kv[2 * pos + 1];
        d->kv[2 * pos + 1] = dgxt_ref(val);
        dgxt_drop(m, old);
        return;
    }
    pos                = d->count++;
    d->kv[2 * pos]     = dgxt_ref(key);
    d->kv[2 * pos + 1] = dgxt_ref(val);
    if (d->index) index_add(d, pos);
}

/* the same with a key whose text is made here when it has none yet: only the memory for it can fail */
static dgxt_status_t set_pair(dgxt_mem_t *m, dgxt_dict_t *d, dgxt_value_t key, dgxt_value_t val)
{
    dgxt_text_t   t;
    dgxt_status_t st = dgxt_text_of(m, key, &t);
    if (st == DGXT_OK) set_text(m, d, key, &t, val);
    return st;
}

DGXT_STEP dgxt_status_t dgxt_dict_get(dgxt_mem_t *m, dgxt_value_t *v, dgxt_error_t *err)
{
    if (dgxt_is_dict(*v)) return DGXT_OK;
    if (v->kind == DGXT_NONE) {
        *v = dgxt_value_empty();
        return DGXT_OK;
    }
    dgxt_status_t st = dgxt_list_get(m, v, err);
    if (st != DGXT_OK) return st;
    /* *v is now a list, which holds the value it was read from as its text */
    size_t count = dgxt_list_count(*v);
    if (!count) {
        dgxt_drop(m, *v);
        *v = dgxt_value_empty();
        return DGXT_OK;
    }
    if (count & 1) {
        return fail_with(err, DGXT_ERR_DICT_ODD);
    }
    dgxt_dict_t *d = dict_alloc(m, count / 2);
    if (!d) return fail_with(err, DGXT_ERR_NOMEM);
    for (size_t i = 0; i < count; i += 2) {
        /* the keys of a list read from text have their text, so this takes no memory; a list made of values may need some */
        st = set_pair(m, d, dgxt_list_item(*v, i), dgxt_list_item(*v, i + 1));
        if (st != DGXT_OK) {
            dgxt_container_free(m, (dgxt_value_t){.kind = DGXT_DICT, .dict = d});
            return fail_with(err, st);
        }
    }
    if (v->kind == DGXT_LIST) d->text = dgxt_ref(v->list->text);
    else if (v->kind == DGXT_ULIST) d->text = dgxt_value_ustr(dgxt_ulist_text(v->ulist));
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_DICT, .dict = d};
    return DGXT_OK;
}

/* ---- Changing a dictionary ---------------------------------------------- */

dgxt_status_t dgxt_dict_unique(dgxt_mem_t *m, dgxt_value_t *v, size_t room, dgxt_error_t *err)
{
    dgxt_status_t st = dgxt_dict_get(m, v, err);
    if (st != DGXT_OK) return st;
    size_t count = dgxt_dict_count(*v);
    if (!count && !room) return DGXT_OK;
    if (room > UINT32_MAX / 2 - count) return fail_with(err, DGXT_ERR_NOMEM);
    size_t need = count + room;
    if (v->kind == DGXT_DICT && v->dict->refs == 1) {
        dgxt_dict_t *d = v->dict;
        if (d->cap < need) {
            dgxt_dict_t *n = dict_alloc_grow(m, need, (size_t)d->cap * 2);
            if (!n) return fail_with(err, DGXT_ERR_NOMEM);
            memcpy(n->kv, d->kv, (size_t)d->count * 2 * sizeof(dgxt_value_t));
            n->count = d->count;
            n->text  = d->text;
            d->count = 0;
            d->text  = dgxt_value_none();
            dgxt_dict_release(m, d);
            v->dict = d = n;
        }
        dgxt_drop(m, d->text);
        d->text = dgxt_value_none();
        return DGXT_OK;
    }
    /* a shared dictionary, or a structure, whose names are no keys a dictionary can change */
    dgxt_dict_t *d = dict_alloc_grow(m, need, 4);
    if (!d) return fail_with(err, DGXT_ERR_NOMEM);
    for (size_t i = 0; i < count; i++) {
        d->kv[2 * i]     = dgxt_ref(dgxt_dict_key(*v, i));
        d->kv[2 * i + 1] = dgxt_ref(dgxt_dict_value(*v, i));
    }
    d->count = (uint32_t)count;
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_DICT, .dict = d};
    return DGXT_OK;
}

DGXT_STEP dgxt_status_t dgxt_dict_put(dgxt_mem_t *m, dgxt_value_t *v, dgxt_value_t key, dgxt_value_t val, dgxt_error_t *err)
{
    /* the text of the key is made first, while *v still stands unchanged */
    dgxt_text_t   t;
    dgxt_status_t st = dgxt_text_of(m, key, &t);
    if (st != DGXT_OK) return fail_with(err, st);
    st = dgxt_dict_unique(m, v, 1, err);
    if (st == DGXT_OK) set_text(m, v->dict, key, &t, val);
    return st;
}

dgxt_status_t dgxt_dict_remove(dgxt_mem_t *m, dgxt_value_t *v, dgxt_value_t key, dgxt_error_t *err)
{
    dgxt_status_t st = dgxt_dict_unique(m, v, 0, err);
    if (st != DGXT_OK || v->kind != DGXT_DICT) return st;
    size_t pos;
    st = dgxt_dict_find(m, *v, key, &pos);
    if (st != DGXT_OK) return fail_with(err, st);
    if (pos == NOT_FOUND) return DGXT_OK;
    dgxt_dict_t *d = v->dict;
    dgxt_value_t k = d->kv[2 * pos], old = d->kv[2 * pos + 1];
    index_free(m, d);
    memmove(&d->kv[2 * pos], &d->kv[2 * pos + 2], (size_t)(d->count - pos - 1) * 2 * sizeof(dgxt_value_t));
    d->count--;
    dgxt_drop(m, k);
    dgxt_drop(m, old);
    if (!d->count) {
        dgxt_drop(m, *v);
        *v = dgxt_value_empty();
    }
    return DGXT_OK;
}

dgxt_status_t dgxt_dict_new(dgxt_mem_t *m, const dgxt_value_t *kv, size_t pairs, dgxt_value_t *out)
{
    if (!pairs) {
        *out = dgxt_value_empty();
        return DGXT_OK;
    }
    dgxt_dict_t *d = dict_alloc(m, pairs);
    if (!d) return DGXT_ERR_NOMEM;
    for (size_t i = 0; i < pairs; i++) {
        dgxt_status_t st = set_pair(m, d, kv[2 * i], kv[2 * i + 1]);
        if (st != DGXT_OK) {
            dgxt_container_free(m, (dgxt_value_t){.kind = DGXT_DICT, .dict = d});
            return st;
        }
    }
    *out = (dgxt_value_t){.kind = DGXT_DICT, .dict = d};
    return DGXT_OK;
}

/* ---- Changing a dictionary nested in others ------------------------------ */

/* a level of a path: the dictionary there, and the place of the key that leads down from it */
typedef struct
{
    dgxt_value_t dict;
    size_t       pos;
} level_t;

#define LEVELS_SMALL 4

/* the place in level j - 1 of the dictionary of level j, a value that stays out of it while that level is worked on */
static dgxt_value_t *level_slot(const level_t *lv, size_t j)
{
    return &lv[j - 1].dict.dict->kv[2 * lv[j - 1].pos + 1];
}

/*
 * Sets or unsets the key at the end of a path of keys, in the dictionary it
 * leads to, however deep. Nothing changes unless it all succeeds: the path
 * is walked first without changing anything, so a value on it that is no
 * dictionary, or an unset key that is not on the path, leaves *v as it was,
 * its text with it. Then each dictionary on the path is made single (copied
 * where others hold it) and taken out of the one above it, so that it is
 * changed in place and not copied again for being held twice; at the end
 * they are put back.
 *
 * Setting creates the dictionaries the path lacks. Unsetting a key the last
 * dictionary does not have is no error; a key before it that is not there is:
 * *missing is then its number in keys and *v is left alone.
 */
static dgxt_status_t path_modify(dgxt_mem_t *m, dgxt_value_t *v, const dgxt_value_t *keys, size_t nkeys, const dgxt_value_t *val, dgxt_error_t *err,
                                 size_t *missing)
{
    level_t       small[LEVELS_SMALL], *lv = small;
    dgxt_status_t st;
    if (missing) *missing = DGXT_DICT_NONE;
    if (nkeys > LEVELS_SMALL && !(lv = dgxt_alloc(m, nkeys * sizeof *lv))) return fail_with(err, DGXT_ERR_NOMEM);
    st = dgxt_dict_get(m, v, err);
    if (st != DGXT_OK) goto done;
    lv[0].dict = *v; /* the root is the caller's value, held by no reference of ours */

    /* the path as far as it goes: levels 1 to depth are held by references of ours */
    size_t       depth = 0, detached = 0;
    dgxt_value_t leaf_key = keys[nkeys - 1], chain = dgxt_value_none();
    for (size_t i = 0; i + 1 < nkeys; i++) {
        st = dgxt_dict_find(m, lv[i].dict, keys[i], &lv[i].pos);
        if (st != DGXT_OK) {
            fail_with(err, st);
            goto release;
        }
        if (lv[i].pos == DGXT_DICT_NONE) {
            if (val) break;
            *missing = i;
            goto release;
        }
        dgxt_value_t child = dgxt_ref(dgxt_dict_value(lv[i].dict, lv[i].pos));
        st                 = dgxt_dict_get(m, &child, err);
        if (st != DGXT_OK) {
            dgxt_drop(m, child);
            goto release;
        }
        lv[++depth].dict = child;
    }

    /* the dictionaries the path lacks, made first, from the innermost out: they are one value under keys[depth] */
    if (val && depth + 1 < nkeys) {
        chain = dgxt_ref(*val);
        for (size_t j = nkeys - 1; j > depth; j--) {
            dgxt_value_t pair[2] = {keys[j], chain}, made;
            st                   = dgxt_dict_new(m, pair, 1, &made);
            dgxt_drop(m, chain);
            chain = dgxt_value_none();
            if (st != DGXT_OK) {
                fail_with(err, st);
                goto release;
            }
            chain = made;
        }
        leaf_key = keys[depth];
    }

    /* each level on the way down made single, and the one under it taken out of it */
    for (size_t i = 0; i < depth; i++) {
        st = dgxt_dict_unique(m, i ? &lv[i].dict : v, 0, err);
        if (!i) lv[0].dict = *v;
        if (st != DGXT_OK) goto release;
        dgxt_value_t *slot = level_slot(lv, i + 1);
        dgxt_value_t  old  = *slot;
        *slot              = dgxt_value_empty();
        dgxt_drop(m, old);
        detached = i + 1;
    }
    if (val) {
        st = dgxt_dict_put(m, depth ? &lv[depth].dict : v, leaf_key, chain.kind != DGXT_NONE ? chain : *val, err);
    } else {
        st = dgxt_dict_remove(m, depth ? &lv[depth].dict : v, leaf_key, err);
    }
    if (!depth) lv[0].dict = *v;

release:
    /* the levels go back where they came from, changed or not, and the references of levels not taken out are let go */
    for (size_t j = 1; j <= depth; j++) {
        if (j <= detached) *level_slot(lv, j) = lv[j].dict;
        else dgxt_drop(m, lv[j].dict);
    }
    if (chain.kind != DGXT_NONE) dgxt_drop(m, chain);
done:
    if (lv != small) dgxt_free(m, lv, nkeys * sizeof *lv);
    return st;
}

dgxt_status_t dgxt_dict_set_path(dgxt_mem_t *m, dgxt_value_t *v, const dgxt_value_t *keys, size_t nkeys, dgxt_value_t val, dgxt_error_t *err)
{
    /* one key leads to no other dictionary */
    return nkeys == 1 ? dgxt_dict_put(m, v, keys[0], val, err) : path_modify(m, v, keys, nkeys, &val, err, NULL);
}

dgxt_status_t dgxt_dict_unset_path(dgxt_mem_t *m, dgxt_value_t *v, const dgxt_value_t *keys, size_t nkeys, dgxt_error_t *err, size_t *missing)
{
    return path_modify(m, v, keys, nkeys, NULL, err, missing);
}

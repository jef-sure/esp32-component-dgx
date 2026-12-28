/*
 * struct.c
 *
 *  Structures of the Tcl interpreter: values of named fields whose type
 *  lies in a module, or is the description of a structure of the program,
 *  made from the values of the fields, copied before a field changes while
 *  others hold them, and a field found by its name.
 *  Their text, and their freeing, are those of lists and dictionaries
 *  (list.c); read as a dictionary, they are read where they lie (dict.c).
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <string.h>

#include "dgx_tcl_priv.h"

_Static_assert(sizeof(void *) != 4 || (sizeof(dgxt_struct_t) == 20 && sizeof(dgxt_value_t) == 8),
               "a structure takes 20 bytes and 8 for each field on a chip");

static size_t struct_size(uint32_t count)
{
    return offsetof(dgxt_struct_t, fields) + (size_t)count * sizeof(dgxt_value_t);
}

dgxt_struct_t *dgxt_struct_make(dgxt_mem_t *m, uint8_t tkind, const void *type, uint32_t count)
{
    if (count > UINT16_MAX) return NULL;
    dgxt_struct_t *s = dgxt_alloc(m, struct_size(count));
    if (!s) return NULL;
    s->refs     = 1;
    s->count    = (uint16_t)count;
    s->tkind    = tkind;
    s->dotted   = false;
    s->type     = type;
    s->text     = dgxt_value_none();
    for (uint32_t i = 0; i < count; i++)
        s->fields[i] = dgxt_value_empty();
    return s;
}

void dgxt_struct_release(dgxt_mem_t *m, dgxt_struct_t *s)
{
    dgxt_free(m, s, struct_size(s->count));
}

/* ---- The type ----------------------------------------------------------- */

/* element i of the list of a type of a module */
static const dgxt_ustr_t *type_item(const dgxt_struct_t *s, size_t i)
{
    return dgxt_ulist_item((const dgxt_ulist_t *)s->type, i);
}

/* a type in C: the table of the fields of a structure of the program, whose names are constant texts with a NUL after them */
static const dgx_tcl_struct_t *ctype(const dgxt_struct_t *s)
{
    return (const dgx_tcl_struct_t *)s->type;
}

static dgxt_value_t ctext(const char *text)
{
    return dgxt_value_ctext(text, (uint32_t)strlen(text));
}

int dgxt_cstruct_find(const dgx_tcl_struct_t *d, const char *name, size_t len)
{
    for (uint32_t i = 0; i < d->count; i++)
        if (strlen(d->fields[i].name) == len && !memcmp(d->fields[i].name, name, len)) return (int)i;
    return -1;
}

dgxt_value_t dgxt_struct_name(const dgxt_struct_t *s)
{
    return s->tkind == DGXT_STYPE_C ? ctext(ctype(s)->name) : dgxt_value_ustr(type_item(s, 0));
}

dgxt_value_t dgxt_struct_key(const dgxt_struct_t *s, size_t i)
{
    return s->tkind == DGXT_STYPE_C ? ctext(ctype(s)->fields[i].name) : dgxt_value_ustr(type_item(s, 1 + 2 * i));
}

/*
 * The names are compared one after another: a struct has few fields. A
 * name a script writes in the same module as the declaration is the very
 * module string of the type: it is looked for by its place first, which
 * reads the places in the list and none of the names. On an ESP32 each name
 * read is a line of the flash cache more.
 */
DGXT_PATHS size_t dgxt_struct_find(const dgxt_struct_t *s, const char *name, size_t len)
{
    if (s->tkind == DGXT_STYPE_C) {
        int i = dgxt_cstruct_find(ctype(s), name, len);
        return i < 0 ? DGXT_DICT_NONE : (size_t)i;
    }
    const size_t at = dgxt_struct_place(s, name);
    if (at != DGXT_DICT_NONE && type_item(s, 1 + 2 * at)->len == len) return at;
    for (size_t i = 0; i < s->count; i++) {
        const dgxt_ustr_t *u = type_item(s, 1 + 2 * i);
        if (u->len == len && !memcmp(dgxt_ustr_bytes(u), name, len)) return i;
    }
    return DGXT_DICT_NONE;
}

/* ---- Making and changing ------------------------------------------------ */

dgxt_status_t dgxt_struct_new(dgxt_mem_t *m, const dgxt_ulist_t *type, const dgxt_value_t *vals, size_t n, dgxt_value_t *out)
{
    uint32_t       count = dgxt_stype_fields(type);
    dgxt_struct_t *s     = dgxt_struct_make(m, DGXT_STYPE_MODULE, type, count);
    if (!s) return DGXT_ERR_NOMEM;
    for (uint32_t i = 0; i < count; i++) {
        if (i < n) {
            s->fields[i] = dgxt_ref(vals[i]);
            continue;
        }
        /* a default value is a module string; the empty one is the empty string, as every other is */
        const dgxt_ustr_t *d = dgxt_ulist_item(type, 2 + 2 * (size_t)i);
        s->fields[i]         = d->len ? dgxt_value_ustr(d) : dgxt_value_empty();
    }
    *out = (dgxt_value_t){.kind = DGXT_STRUCT, .strct = s};
    return DGXT_OK;
}

DGXT_PATHS dgxt_status_t dgxt_struct_unique(dgxt_mem_t *m, dgxt_value_t *v)
{
    dgxt_struct_t *s = v->strct;
    if (s->refs == 1) {
        dgxt_drop(m, s->text);
        s->text = dgxt_value_none();
        return DGXT_OK;
    }
    dgxt_struct_t *copy = dgxt_struct_make(m, s->tkind, s->type, s->count);
    if (!copy) return DGXT_ERR_NOMEM;
    copy->dotted = s->dotted;
    for (uint32_t i = 0; i < s->count; i++)
        copy->fields[i] = dgxt_ref(s->fields[i]);
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_STRUCT, .strct = copy};
    return DGXT_OK;
}

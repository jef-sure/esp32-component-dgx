/*
 * ref.c
 *
 *  References to objects of libraries and of the program: their records,
 *  the names of an interpreter, and the record a text leads to, which is
 *  looked up among the records the interpreter keeps before anything is
 *  read at the address the text gives. A text that leads to none is the
 *  error of Tcl. The instances of classes, references named by their
 *  paths, and the paths of the calls that make them. Also the calls of the
 *  program that lend an object under a name and take it back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>
#include <string.h>

#include "dgx_tcl_build.h"
#include "dgx_tcl_priv.h"

/* code of errors, out of the way of the rest */
#define COLD __attribute__((noinline, cold))

static dgxt_mem_t *mem_of(const dgx_tcl_t *tcl)
{
    return tcl->config.memory;
}

/* ---- The arrays of records ---------------------------------------------- */

/* room for one more record in an array of n; false without memory */
static bool room(dgxt_mem_t *m, dgxt_object_t ***a, uint32_t n, uint32_t *cap)
{
    if (n < *cap) return true;
    uint32_t c = *cap ? *cap * 2 : 4;
    if (c > UINT32_MAX / 2 / sizeof **a) return false;
    dgxt_object_t **b = dgxt_alloc(m, c * sizeof *b);
    if (!b) return false;
    if (n) memcpy(b, *a, n * sizeof *b);
    if (*a) dgxt_free(m, *a, *cap * sizeof *b);
    *a   = b;
    *cap = c;
    return true;
}

/*
 * The order of the names. A name new gives, class#N, whose N counts up, goes after every other name, by its number,
 * then by its text; so a new object takes the last place, and the names of many objects made one after another never
 * move. A name is numbered so when it ends with # and digits after a byte of its own: its number is its digits, the
 * zeros before them left out but the last, ordered by their count, then by themselves; any other name by its text.
 */
typedef struct
{
    const char *text;
    size_t      len;
    size_t      digits; /* where the digits of its number begin, the zeros before them skipped */
    size_t      count;  /* how many there are; 0 for a name that is not numbered */
} name_key_t;

static name_key_t name_key(const char *text, size_t len)
{
    name_key_t k = {text, len, 0, 0};
    size_t     i = len;
    while (i && text[i - 1] >= '0' && text[i - 1] <= '9')
        i--;
    if (i == len || i < 2 || text[i - 1] != '#') return k;
    while (i + 1 < len && text[i] == '0')
        i++;
    k.digits = i;
    k.count  = len - i;
    return k;
}

/* the order of a name, as name_key() gives it, and the name of a record */
static int name_order(const name_key_t *a, const dgxt_object_t *o)
{
    name_key_t b;
    /* a name is a string or a constant text, whose text is always there */
    if (o->text.kind == DGXT_STR) b = name_key(o->text.str->bytes, o->text.str->len);
    else {
        dgxt_text_t t;
        dgxt_text_peek(o->text, &t);
        b = name_key(t.bytes, t.len);
    }
    if (a->count != b.count) return !a->count ? -1 : !b.count ? 1 : a->count < b.count ? -1 : 1;
    /* the digits, a few, compared here */
    for (size_t i = 0; i < a->count; i++)
        if (a->text[a->digits + i] != b.text[b.digits + i]) return (int)(uint8_t)a->text[a->digits + i] - (int)(uint8_t)b.text[b.digits + i];
    size_t n = a->len < b.len ? a->len : b.len;
    int    c = n ? memcmp(a->text, b.text, n) : 0;
    return c ? c : (a->len > b.len) - (a->len < b.len);
}

/* the place of a name among the names, by halving: where it is, *found then, or where it would go */
static uint32_t name_place(const dgx_tcl_t *tcl, const char *text, size_t len, bool *found)
{
    name_key_t key = name_key(text, len);
    uint32_t   lo = 0, hi = tcl->nnames;
    int        c;
    *found = false;
    /* a name new gives goes after the last, which is compared first */
    if (key.count && hi && (c = name_order(&key, tcl->names[hi - 1])) >= 0) {
        *found = !c;
        return c ? hi : hi - 1;
    }
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (!(c = name_order(&key, tcl->names[mid]))) {
            *found = true;
            return mid;
        }
        if (c > 0) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

dgxt_object_status_t dgxt_object_new(dgx_tcl_t *tcl, const dgx_tcl_type_t *type, void *ptr, const char *name, size_t len, uint8_t flags,
                                     dgxt_object_t **made)
{
    dgxt_mem_t *m        = mem_of(tcl);
    bool        constant = len & DGX_TCL_CONST_FLAG, taken;
    uint32_t    at       = 0;
    len &= ~DGX_TCL_CONST_FLAG;
    if (!ptr || !type || !dgxt_type_name_ok(type->name)) return DGXT_OBJECT_BAD_TYPE;
    if (name) {
        if (dgxt_ref_bad_name(name, len)) return DGXT_OBJECT_BAD_NAME;
        at = name_place(tcl, name, len, &taken);
        if (taken) return DGXT_OBJECT_TAKEN;
    }
    dgxt_object_t *o = dgxt_alloc(m, sizeof *o);
    if (!o) return DGXT_OBJECT_NOMEM;
    *o = (dgxt_object_t){.refs = 1, .made = dgxt_made_next(tcl), .flags = flags, .type = type, .ptr = ptr, .tcl = tcl, .text = dgxt_value_none()};
    if (name) {
        /* a constant name with its NUL after it lies where it is, as a constant text of the program */
        if (constant && !name[len]) o->text = dgxt_value_ctext(name, (uint32_t)len);
        else if (dgxt_str_new(m, name, len, &o->text) != DGXT_OK) goto nomem;
        if (!room(m, &tcl->names, tcl->nnames, &tcl->names_cap)) goto nomem;
        memmove(&tcl->names[at + 1], &tcl->names[at], (tcl->nnames - at) * sizeof *tcl->names);
        tcl->names[at] = o;
        tcl->nnames++;
        /* the names hold a reference of their own */
        o->refs++;
        o->flags |= DGXT_OBJECT_NAMED;
    } else {
        if (!room(m, &tcl->objects, tcl->nobjects, &tcl->objects_cap)) goto nomem;
        at = dgxt_object_place(tcl, (uintptr_t)o);
        memmove(&tcl->objects[at + 1], &tcl->objects[at], (tcl->nobjects - at) * sizeof *tcl->objects);
        tcl->objects[at] = o;
        tcl->nobjects++;
    }
    *made = o;
    return DGXT_OBJECT_OK;
nomem:
    dgxt_drop(m, o->text);
    dgxt_free(m, o, sizeof *o);
    return DGXT_OBJECT_NOMEM;
}

/* whether o is among the names of its interpreter, at *at then */
static bool listed(const dgxt_object_t *o, uint32_t *at)
{
    dgxt_text_t t;
    bool        found;
    if (!(o->flags & DGXT_OBJECT_NAMED) || (o->flags & DGXT_OBJECT_DEAD)) return false;
    dgxt_text_peek(o->text, &t);
    *at = name_place(o->tcl, t.bytes, t.len, &found);
    return found && o->tcl->names[*at] == o;
}

bool dgxt_object_listed(const dgxt_object_t *o)
{
    uint32_t at;
    return listed(o, &at);
}

/* o is taken out of the names, which held it: whether it was there */
static bool unname(dgxt_object_t *o)
{
    dgx_tcl_t *tcl = o->tcl;
    uint32_t   at;
    if (!listed(o, &at)) return false;
    dgxt_objects_remove(tcl, &tcl->names, &tcl->nnames, &tcl->names_cap, at);
    return true;
}

void dgxt_object_unname(dgxt_object_t *o)
{
    /* the hold of the names goes: the caller holds the object */
    if (unname(o)) o->refs--;
}

void dgxt_object_kill(dgxt_object_t *o)
{
    dgx_tcl_t   *tcl = o->tcl;
    dgxt_value_t own = {.kind = DGXT_REF, .ref = o};
    if (o->flags & DGXT_OBJECT_DEAD) return;
    /* the record is held while the function of the type runs, which may let go of values that refer to it */
    o->refs++;
    /* a name whose hold dgxt_object_unname() let go already is no longer among the names */
    bool held = unname(o);
    if (!(o->flags & DGXT_OBJECT_NAMED)) dgxt_object_unlist(tcl, o);
    dgxt_object_let_go(o);
    /* an object of a class of a module, which only a build that keeps the objects makes */
    if (o->flags & DGXT_OBJECT_OO) dgxt_build.objects->kill(o);
    /* the hold of the names, then that of the kill, either of which may be the last */
    if (held) dgxt_drop(mem_of(tcl), own);
    dgxt_drop(mem_of(tcl), own);
}

/* the order of two records, the one made later first, for qsort() */
static int made_later(const void *a, const void *b)
{
    int32_t d = (int32_t)((*(dgxt_object_t *const *)b)->made - (*(dgxt_object_t *const *)a)->made);
    return (d > 0) - (d < 0);
}

/* the live record made last of an array, after *last; *last stays when none is */
static void last_made(dgxt_object_t *const *a, uint32_t n, dgxt_object_t **last)
{
    for (uint32_t i = 0; i < n; i++)
        if (!(a[i]->flags & DGXT_OBJECT_DEAD) && (!*last || (int32_t)(a[i]->made - (*last)->made) > 0)) *last = a[i];
}

dgxt_object_t **dgxt_objects_hold(dgx_tcl_t *tcl, uint32_t *n)
{
    uint32_t        count = tcl->nobjects + tcl->nnames;
    dgxt_object_t **held  = count ? dgxt_alloc(mem_of(tcl), (size_t)count * sizeof *held) : NULL;
    *n                    = held ? count : 0;
    if (!held) return NULL;
    if (tcl->nobjects) memcpy(held, tcl->objects, tcl->nobjects * sizeof *held);
    if (tcl->nnames) memcpy(held + tcl->nobjects, tcl->names, tcl->nnames * sizeof *held);
    for (uint32_t i = 0; i < count; i++)
        held[i]->refs++;
    return held;
}

/* the modules have gone before: a live object of a class of one holds none */
static void modules_gone(dgxt_object_t *const *a, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if ((a[i]->flags & (DGXT_OBJECT_OO | DGXT_OBJECT_DEAD)) == DGXT_OBJECT_OO) dgxt_oo_of(a[i])->mod = NULL;
}

DGXT_RARE void dgxt_objects_free(dgx_tcl_t *tcl, dgxt_object_t **held, uint32_t nheld)
{
    dgxt_mem_t *m = mem_of(tcl);
    /*
     * Every record is held while the functions of the types run, which may let go of values: none goes, and the
     * arrays stay as they are, as the functions cannot add or remove a name. The objects go in the order opposite
     * to that they were made in, so that a bus outlives a device made on it after it: those held from the start of
     * the end too, which a name may no longer list.
     */
    for (uint32_t i = 0; i < tcl->nobjects; i++)
        tcl->objects[i]->refs++;
    for (uint32_t i = 0; i < tcl->nnames; i++)
        tcl->names[i]->refs++;
    modules_gone(tcl->objects, tcl->nobjects);
    modules_gone(tcl->names, tcl->nnames);
    modules_gone(held, nheld);
    /*
     * Those held from the start of the end are all there were, the last made first once sorted: no object is made at the
     * end, and none goes but the one let go, as every record is held. The search below finds what is left, nothing
     * unless the memory for those held ran out.
     */
    if (nheld) qsort(held, nheld, sizeof *held, made_later);
    for (uint32_t i = 0; i < nheld; i++)
        if (!(held[i]->flags & DGXT_OBJECT_DEAD)) {
            dgxt_object_let_go(held[i]);
            if (held[i]->flags & DGXT_OBJECT_OO) dgxt_build.objects->kill(held[i]);
        }
    for (;;) {
        dgxt_object_t *last = NULL;
        last_made(tcl->objects, tcl->nobjects, &last);
        last_made(tcl->names, tcl->nnames, &last);
        last_made(held, nheld, &last);
        if (!last) break;
        dgxt_object_let_go(last);
        /* objects that hold one another, by their variables, let go of each other so */
        if (last->flags & DGXT_OBJECT_OO) dgxt_build.objects->kill(last);
    }
    /* the records the program holds by values stay, dead; the others go with the holds of their names */
    dgxt_object_t **objects = tcl->objects, **names = tcl->names;
    uint32_t        nobjects = tcl->nobjects, nnames = tcl->nnames, objects_cap = tcl->objects_cap, names_cap = tcl->names_cap;
    tcl->objects = tcl->names = NULL;
    tcl->nobjects = tcl->objects_cap = tcl->nnames = tcl->names_cap = 0;
    for (uint32_t i = 0; i < nobjects; i++)
        dgxt_drop(m, (dgxt_value_t){.kind = DGXT_REF, .ref = objects[i]});
    for (uint32_t i = 0; i < nnames; i++) {
        dgxt_drop(m, (dgxt_value_t){.kind = DGXT_REF, .ref = names[i]});
        dgxt_drop(m, (dgxt_value_t){.kind = DGXT_REF, .ref = names[i]});
    }
    if (objects) dgxt_free(m, objects, objects_cap * sizeof *objects);
    if (names) dgxt_free(m, names, names_cap * sizeof *names);
    for (uint32_t i = 0; i < nheld; i++)
        dgxt_drop(m, (dgxt_value_t){.kind = DGXT_REF, .ref = held[i]});
    if (held) dgxt_free(m, held, (size_t)nheld * sizeof *held);
    /* the paths of calls held still, by values the program keeps, are no longer pending */
    for (uint32_t i = 0; i < tcl->npending; i++)
        tcl->pending[i]->flags &= (uint8_t)~DGXT_OBJECT_PENDING;
    if (tcl->pending) dgxt_free(m, tcl->pending, tcl->pending_cap * sizeof *tcl->pending);
    tcl->pending  = NULL;
    tcl->npending = tcl->pending_cap = 0;
}

/* ---- Finding the object of a value -------------------------------------- */

/* expected reference to thing but got "x", or but "x" refers to other */
static COLD int32_t not_reference(dgxt_ctx_t *x, const dgx_tcl_type_t *type, const dgxt_text_t *t, const dgxt_object_t *o, dgxt_value_t *out)
{
    int         q    = (int)dgxt_quote_limit(t->bytes, t->len);
    const char *to   = type ? " to " : "";
    const char *name = type ? type->name : "";
    int32_t     c    = o ? dgxt_failf(x, out, "expected reference%s%s but \"%.*s\" refers to %s", to, name, q, t->bytes, o->type->name)
                         : dgxt_failf(x, out, "expected reference%s%s but got \"%.*s\"", to, name, q, t->bytes);
    dgxt_error_code(x, out, DGXT_EC_REF_VALUE, NULL, 0, true);
    return c;
}

/* can not find thing named "x", as Tcl names a channel it cannot find */
static COLD int32_t not_found(dgxt_ctx_t *x, const dgx_tcl_type_t *type, const dgxt_text_t *t, dgxt_value_t *out)
{
    int32_t c = dgxt_failf(x, out, "can not find %s named \"%.*s\"", type ? type->name : "object", (int)t->len, t->bytes);
    dgxt_error_code(x, out, DGXT_EC_REFERENCE, t->bytes, t->len, false);
    return c;
}

/* the live record of the interpreter a text names, a reference or an instance; NULL when none */
static dgxt_object_t *named(const dgx_tcl_t *tcl, const dgxt_text_t *t, bool *no_reference)
{
    size_t    klen;
    uintptr_t a;
    bool      hex, found;
    uint32_t  at;
    *no_reference = false;
    switch (dgxt_ref_form(t->bytes, t->len, &klen, &a, &hex)) {
    case DGXT_REF_NAME:
        at = name_place(tcl, t->bytes, t->len, &found);
        return found ? tcl->names[at] : NULL;
    case DGXT_REF_NONE:
        /* the path of an instance is a name too, and so is the name of an object, in a build that keeps them */
        if (dgxt_path_form(t->bytes, t->len) != DGXT_PATH) {
            dgxt_object_t *o = dgxt_build.objects ? dgxt_build.objects->named(tcl, t->bytes, t->len) : NULL;
            if (o) return o;
            break;
        }
        at = name_place(tcl, t->bytes, t->len, &found);
        return found ? tcl->names[at] : NULL;
    case DGXT_REF_AUTO: {
        /* the address is read only when it is that of a live record of the interpreter, whose type the text names */
        at = dgxt_object_place(tcl, a);
        if (at == tcl->nobjects || (uintptr_t)tcl->objects[at] != a) return NULL;
        dgxt_object_t *o = tcl->objects[at];
        return strlen(o->type->name) == klen && !memcmp(o->type->name, t->bytes + 1, klen) ? o : NULL;
    }
    default:
        break;
    }
    *no_reference = true;
    return NULL;
}

/*
 * the error of an object of a class of a module below a class in C whose
 * constructor has not made its object in C yet, which no command in C takes
 */
COLD int32_t dgxt_object_unmade(dgxt_ctx_t *x, const dgxt_object_t *o, dgxt_value_t *out)
{
    dgxt_text_t t;
    dgxt_text_peek(o->text, &t);
    return dgxt_failf(x, out, "object \"%.*s\" has no %s in C yet: the constructor of its class makes one by next",
                      (int)dgxt_quote_limit(t.bytes, t.len), t.bytes, o->cls->name);
}

int32_t dgxt_object_find(dgxt_ctx_t *x, const dgx_tcl_type_t *type, dgxt_value_t v, dgxt_object_t **found, dgxt_value_t *out)
{
    dgxt_object_t *o    = NULL;
    bool           none = false, live = v.kind == DGXT_REF && v.ref->tcl == x->tcl && !(v.ref->flags & DGXT_OBJECT_DEAD);
    dgxt_text_t    t;
    if (live && (!type || v.ref->type == type)) o = v.ref;
    else {
        if (dgxt_text_of(mem_of(x->tcl), v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        if (live) o = v.ref;
        /*
         * A reference of another interpreter is read as its text. A destroyed reference with a name leads where its name
         * leads now, as its text does. A destroyed one without a name leads nowhere: the reference holds its record, so
         * no other record has its address.
         */
        else if (v.kind != DGXT_REF || v.ref->tcl != x->tcl || (v.ref->flags & DGXT_OBJECT_NAMED)) o = named(x->tcl, &t, &none);
        if (!o || (type && o->type != type)) return none || o ? not_reference(x, type, &t, o, out) : not_found(x, type, &t, out);
    }
    /* a live record has its object, but one of a class below a class in C, which only a build that keeps such classes makes */
    if (!o->ptr) return dgxt_build.cbase->unmade(x, o, out);
    *found = o;
    return DGX_TCL_OK;
}

/* whether the text of a value is empty, which takes no memory to tell */
static bool is_empty(dgxt_value_t v)
{
    dgxt_text_t t;
    if (v.kind == DGXT_EMPTY) return true;
    return dgxt_text_stays(v) && dgxt_text_peek(v, &t) && !t.len;
}

int32_t dgxt_object_word(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out)
{
    dgxt_object_t *o;
    if (v->kind == DGXT_REF && v->ref->type == w->type && v->ref->tcl == x->tcl && !(v->ref->flags & DGXT_OBJECT_DEAD) && v->ref->ptr)
        return DGX_TCL_OK;
    /* a word that may be left out, left out or given as the empty string, is no object */
    if ((w->flags & DGX_TCL_WORD_OPTIONAL) && is_empty(*v)) {
        dgxt_drop(mem_of(x->tcl), *v);
        *v = (dgxt_value_t){.kind = DGXT_EMPTY, .ref = NULL};
        return DGX_TCL_OK;
    }
    int32_t c = dgxt_object_find(x, w->type, *v, &o, out);
    if (c) return c;
    o->refs++;
    dgxt_drop(mem_of(x->tcl), *v);
    *v = (dgxt_value_t){.kind = DGXT_REF, .ref = o};
    return DGX_TCL_OK;
}

/* ---- Instances ---------------------------------------------------------- */

dgxt_object_t *dgxt_instance_find(const dgx_tcl_t *tcl, const char *path, size_t len)
{
    bool     found;
    uint32_t at = name_place(tcl, path, len, &found);
    return found && tcl->names[at]->cls ? tcl->names[at] : NULL;
}

/* whether a name is taken, as dgxt_object_taken() tells, and the place it has or would have among the names */
static bool taken_at(dgx_tcl_t *tcl, const char *name, size_t len, uint32_t *at)
{
    bool taken;
    *at = name_place(tcl, name, len, &taken);
    return taken || dgxt_command_find(tcl, name, len) || dgxt_core_find(name, len) >= 0 || dgxt_c_named(tcl, name, len) ||
           dgxt_class_find(tcl, name, len, NULL) || dgxt_ooclass_named(tcl, name, len, NULL, NULL);
}

bool dgxt_object_taken(dgx_tcl_t *tcl, const char *name, size_t len)
{
    uint32_t at;
    return taken_at(tcl, name, len, &at);
}

/*
 * the name of a new object of class name: the class, # and the count of the objects new named, written into buf, NUL
 * after it; a count whose name is taken as create finds one taken is passed over
 */
static size_t made_name(dgx_tcl_t *tcl, const char *name, char *buf, size_t cap, uint32_t *at)
{
    size_t n = strlen(name), len;
    if (n + 2 + DGXT_NUM_TEXT_MAX > cap) n = cap - 2 - DGXT_NUM_TEXT_MAX;
    memcpy(buf, name, n);
    buf[n++] = '#';
    do {
        len      = n + dgxt_num_int_text((int32_t)(++tcl->onew & 0x7fffffffu), buf + n);
        buf[len] = 0;
    } while (taken_at(tcl, buf, len, at));
    return len;
}

COLD int32_t dgxt_object_bad(dgxt_ctx_t *x, const dgxt_text_t *t, const char *why, dgxt_value_t *out)
{
    int q = (int)dgxt_quote_limit(t->bytes, t->len);
    if (!why) {
        int32_t c = dgxt_failf(x, out, "can't create object \"%.*s\": command already exists with that name", q, t->bytes);
        DGXT_ERROR_CODE_TEXT(x, out, "TCL OO OVERWRITE_OBJECT");
        return c;
    }
    if (!t->len) return dgxt_failf(x, out, "%s", why);
    return dgxt_failf(x, out, "can't create object \"%.*s\": %s", q, t->bytes, why);
}

int32_t dgxt_object_name(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out)
{
    /* an object of a class of a module below the class, whose object in C the constructor makes, by next or at once */
    if (v->kind == DGXT_REF && (v->ref->flags & DGXT_OBJECT_OO) && dgxt_build.cbase) {
        int32_t c = dgxt_build.cbase->attach(x, w, v, out);
        if (c != DGXT_NO_OBJECT) return c ? c : DGXT_ATTACHED;
    }
    dgx_tcl_t  *tcl = x->tcl;
    dgxt_mem_t *m   = mem_of(tcl);
    dgxt_text_t t;
    char        made[DGXT_OBJECT_NAME_MAX];
    if (dgxt_text_of(m, *v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    /* the name of its class for one new names, else one create gives */
    if (t.len == strlen(w->cls->name) && !memcmp(t.bytes, w->cls->name, t.len)) {
        uint32_t at;
        size_t   n = made_name(tcl, w->cls->name, made, sizeof made, &at);
        dgxt_drop(m, *v);
        *v = dgxt_value_empty();
        return dgxt_str_new(m, made, n, v) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
    }
    const char *why = dgxt_object_bad_name(t.bytes, t.len);
    return why || dgxt_object_taken(tcl, t.bytes, t.len) ? dgxt_object_bad(x, &t, why, out) : DGX_TCL_OK;
}

int32_t dgxt_object_path(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out)
{
    dgx_tcl_t  *tcl = x->tcl;
    dgxt_mem_t *m   = mem_of(tcl);
    dgxt_text_t t;
    bool        taken;
    /*
     * the name of an object, which a module that makes objects has only where the build keeps them, or an object of a
     * class of a module below the class, whose object in C the constructor makes
     */
    if (w->cls->ctor) {
        int32_t c = dgxt_build.objects ? dgxt_build.objects->name(x, w, v, out) : dgxt_fail(x, out, "", "", 0, "objects are left out");
        if (c) return c == DGXT_ATTACHED ? DGX_TCL_OK : c;
    }
    if (dgxt_text_of(m, *v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    int         q    = (int)dgxt_quote_limit(t.bytes, t.len);
    bool        none = !t.len && (w->flags & DGX_TCL_WORD_OPTIONAL);
    const char *why  = none || w->cls->ctor ? NULL : dgxt_path_bad(t.bytes, t.len);
    if (why) return dgxt_failf(x, out, "bad path \"%.*s\": %s", q, t.bytes, why);
    name_place(tcl, t.bytes, t.len, &taken);
    if (taken) {
        int32_t c = dgxt_failf(x, out, "\"%.*s\" already exists", q, t.bytes);
        dgxt_error_code(x, out, DGXT_EC_REF_EXISTS, NULL, 0, true);
        return c;
    }
    if (!room(m, &tcl->pending, tcl->npending, &tcl->pending_cap)) return dgxt_fail_nomem(out);
    dgxt_object_t *o = dgxt_alloc(m, sizeof *o);
    if (!o) return dgxt_fail_nomem(out);
    /* the number of the call the words are converted for, the next one: dgx_tcl_return_instance() is called by it */
    *o = (dgxt_object_t){.refs  = 1,
                         .made  = tcl->calls + 1,
                         .flags = DGXT_OBJECT_DEAD | DGXT_OBJECT_PENDING,
                         .type  = w->cls->type,
                         .ptr   = NULL,
                         .tcl   = tcl,
                         .text  = dgxt_value_none(),
                         .cls   = w->cls};
    /* no path: the call makes no instance; the name of an instance may outlive a module: a string of the interpreter */
    if (none) o->text = dgxt_value_ctext("", 0);
    else if (v->kind == DGXT_STR) o->text = dgxt_ref(*v);
    else if (dgxt_str_new(m, t.bytes, t.len, &o->text) != DGXT_OK) {
        dgxt_free(m, o, sizeof *o);
        return dgxt_fail_nomem(out);
    }
    tcl->pending[tcl->npending++] = o;
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_REF, .ref = o};
    return DGX_TCL_OK;
}

dgxt_object_status_t dgxt_instance_make(dgxt_object_t *o, void *object)
{
    dgx_tcl_t  *tcl = o->tcl;
    dgxt_mem_t *m   = mem_of(tcl);
    dgxt_text_t t;
    bool        taken;
    if (!object) return DGXT_OBJECT_BAD_TYPE;
    dgxt_text_peek(o->text, &t);
    uint32_t at = name_place(tcl, t.bytes, t.len, &taken);
    if (taken) return DGXT_OBJECT_TAKEN;
    if (!room(m, &tcl->names, tcl->nnames, &tcl->names_cap)) return DGXT_OBJECT_NOMEM;
    dgxt_object_unpend(o);
    memmove(&tcl->names[at + 1], &tcl->names[at], (tcl->nnames - at) * sizeof *tcl->names);
    tcl->names[at] = o;
    tcl->nnames++;
    /* a live instance, held by its name, made now */
    o->refs++;
    o->made  = dgxt_made_next(tcl);
    o->flags = DGXT_OBJECT_NAMED | DGXT_OBJECT_OWNED;
    o->ptr   = object;
    return DGXT_OBJECT_OK;
}

int32_t dgxt_object_self(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out)
{
    dgxt_mem_t    *m = mem_of(x->tcl);
    dgxt_text_t    t;
    dgxt_object_t *o;
    /* the instance itself, as a call by its path gives it */
    if (v->kind == DGXT_REF && v->ref->cls == w->cls && v->ref->tcl == x->tcl && !(v->ref->flags & DGXT_OBJECT_DEAD)) o = v->ref;
    else {
        if (dgxt_text_of(m, *v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        if (!(o = dgxt_instance_find(x->tcl, t.bytes, t.len))) {
            int32_t c = dgxt_fail(x, out, "invalid command name \"", t.bytes, t.len, "\"");
            dgxt_error_code(x, out, DGXT_EC_COMMAND, t.bytes, t.len, false);
            return c;
        }
        /* a subcommand of one class laid out for an instance of another, made at the path again */
        if (o->cls != w->cls)
            return dgxt_failf(x, out, "\"%.*s\" is an instance of %s, not of %s", (int)dgxt_quote_limit(t.bytes, t.len), t.bytes, o->cls->name,
                              w->cls->name);
        if (o->ptr) {
            o->refs++;
            dgxt_drop(m, *v);
            *v = (dgxt_value_t){.kind = DGXT_REF, .ref = o};
        }
    }
    /* an object of a class below the class, once it has its object in C, which only a build that keeps such classes makes */
    return o->ptr ? DGX_TCL_OK : dgxt_build.cbase->unmade(x, o, out);
}

/* ---- Objects ------------------------------------------------------------ */

/* the type of the objects of the classes of modules: what they hold goes with their records */
const dgx_tcl_type_t dgxt_oo_type = {"object", NULL, NULL};

void dgxt_oo_kill(dgxt_object_t *o)
{
    dgxt_oo_t *oo = dgxt_oo_of(o);
    if (oo->mod) dgxt_release(o->tcl, oo->mod);
    oo->mod = NULL;
    /*
     * Its variables, which may hold objects that hold it, go; their cells stay with the record, for the links of a
     * method of it that runs still
     */
    for (uint32_t i = 0; i < oo->nvars; i++) {
        dgxt_value_t v = oo->vars[i];
        oo->vars[i]    = dgxt_value_none();
        dgxt_drop(mem_of(o->tcl), v);
    }
}

dgxt_object_t *dgxt_object_named(const dgx_tcl_t *tcl, const char *name, size_t len)
{
    bool found, made;
    if (!dgxt_object_form(name, len, &made)) return NULL;
    uint32_t at = name_place(tcl, name, len, &found);
    return found ? tcl->names[at] : NULL;
}

dgxt_object_status_t dgxt_oo_new(dgx_tcl_t *tcl, dgxt_module_t *mod, uint32_t cls, const char *name, size_t len, const dgx_tcl_class_t *cc,
                                 dgxt_object_t **made)
{
    dgxt_mem_t         *m = mem_of(tcl);
    const dgxt_class_t *k = &mod->unit.classes[cls];
    char                buf[DGXT_OBJECT_NAME_MAX];
    bool                taken = false;
    uint32_t            at;
    /* a name new gives is one no name has, found where it goes */
    if (!name) {
        const dgxt_ustr_t *s = dgxt_unit_str(&mod->unit, k->name);
        len                  = made_name(tcl, dgxt_ustr_bytes(s), buf, sizeof buf, &at);
        name                 = buf;
    } else at = name_place(tcl, name, len, &taken);
    if (taken) return DGXT_OBJECT_TAKEN;
    size_t         size = sizeof(dgxt_object_t) + sizeof(dgxt_oo_t) + k->nparams * sizeof(dgxt_value_t);
    dgxt_object_t *o    = dgxt_alloc(m, size);
    if (!o) return DGXT_OBJECT_NOMEM;
    *o            = (dgxt_object_t){.refs  = 2,
                                    .made  = dgxt_made_next(tcl),
                                    .flags = DGXT_OBJECT_NAMED | DGXT_OBJECT_OWNED | DGXT_OBJECT_OO,
                                    .type  = &dgxt_oo_type,
                                    .tcl   = tcl,
                                    .text  = dgxt_value_none()};
    dgxt_oo_t *oo = dgxt_oo_of(o);
    oo->mod       = mod;
    oo->cls       = (uint16_t)cls;
    oo->nvars     = k->nparams;
    for (uint32_t i = 0; i < oo->nvars; i++)
        oo->vars[i] = dgxt_value_none();
    o->ptr = oo;
    /*
     * an object of a class below a class in C is of that class and its type, as its object in C is, which it holds once the
     * constructor in C has made it, and lets go by the type
     */
    if (cc) {
        o->ptr  = NULL;
        o->cls  = cc;
        o->type = cc->type;
        o->flags &= (uint8_t)~DGXT_OBJECT_OWNED;
    }
    if (dgxt_str_new(m, name, len, &o->text) != DGXT_OK || !room(m, &tcl->names, tcl->nnames, &tcl->names_cap)) {
        dgxt_drop(m, o->text);
        dgxt_free(m, o, size);
        return DGXT_OBJECT_NOMEM;
    }
    memmove(&tcl->names[at + 1], &tcl->names[at], (tcl->nnames - at) * sizeof *tcl->names);
    tcl->names[at] = o;
    tcl->nnames++;
    /* the module of its class stays while the object lives */
    dgxt_hold(mod);
    *made = o;
    return DGXT_OBJECT_OK;
}

int32_t dgxt_object_attach(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out)
{
    dgx_tcl_t     *tcl = x->tcl;
    dgxt_mem_t    *m   = mem_of(tcl);
    dgxt_object_t *t   = v->ref;
    /* any other value, an object of another class, is taken as a name, as create takes it */
    if (t->tcl != tcl || t->cls != w->cls) return DGXT_NO_OBJECT;
    if (t->flags & DGXT_OBJECT_DEAD) return dgxt_failf(x, out, "object deleted in constructor");
    if (t->ptr) {
        dgxt_text_t n;
        dgxt_text_peek(t->text, &n);
        return dgxt_failf(x, out, "object \"%.*s\" has its %s in C already", (int)dgxt_quote_limit(n.bytes, n.len), n.bytes, w->cls->name);
    }
    if (!room(m, &tcl->pending, tcl->npending, &tcl->pending_cap)) return dgxt_fail_nomem(out);
    dgxt_object_t *o = dgxt_alloc(m, sizeof *o);
    if (!o) return dgxt_fail_nomem(out);
    /* numbered by the call, as the path of an instance is, and holding the object it makes the object in C of */
    *o                            = (dgxt_object_t){.refs  = 1,
                                                    .made  = tcl->calls + 1,
                                                    .flags = DGXT_OBJECT_DEAD | DGXT_OBJECT_PENDING | DGXT_OBJECT_ATTACH,
                                                    .type  = w->cls->type,
                                                    .ptr   = NULL,
                                                    .tcl   = tcl,
                                                    .text  = dgxt_ref(*v),
                                                    .cls   = w->cls};
    tcl->pending[tcl->npending++] = o;
    dgxt_drop(m, *v);
    *v = (dgxt_value_t){.kind = DGXT_REF, .ref = o};
    return DGX_TCL_OK;
}

/* ---- The program -------------------------------------------------------- */

/* tells the program why a call on a name is refused: before "name": why, or out of memory alone; DGX_TCL_ERROR */
static COLD dgx_tcl_status_t refuse(dgx_tcl_t *tcl, const char *before, const char *name, const char *why)
{
    const char *const parts[] = {before, " \"", name, "\": ", why};
    return strcmp(why, "out of memory") ? dgxt_refuse(tcl, parts, 5) : dgxt_refuse(tcl, parts + 4, 1);
}

dgx_tcl_status_t dgx_tcl_ref_add(dgx_tcl_t *tcl, const char *name, const dgx_tcl_type_t *type, void *object)
{
    static const char what[] = "can't add reference";
    dgxt_object_t    *o;
    if (dgxt_refused_inside(tcl, "dgx_tcl_ref_add()")) return DGX_TCL_ERROR;
    if (!name) return refuse(tcl, what, "", "no name");
    switch (dgxt_object_new(tcl, type, object, name, strlen(name), 0, &o)) {
    case DGXT_OBJECT_OK:
        /* the names hold it alone */
        o->refs--;
        return DGX_TCL_OK;
    case DGXT_OBJECT_BAD_TYPE:
        return refuse(tcl, what, name, "no object, or a type not named by letters, digits and _");
    case DGXT_OBJECT_BAD_NAME:
        return refuse(tcl, what, name, dgxt_ref_bad_name(name, strlen(name)));
    case DGXT_OBJECT_TAKEN:
        return refuse(tcl, what, name, "the name is taken");
    default:
        return refuse(tcl, what, name, "out of memory");
    }
}

dgx_tcl_status_t dgx_tcl_ref_remove(dgx_tcl_t *tcl, const char *name)
{
    bool found = false;
    if (dgxt_refused_inside(tcl, "dgx_tcl_ref_remove()")) return DGX_TCL_ERROR;
    uint32_t at = name ? name_place(tcl, name, strlen(name), &found) : 0;
    if (!found) return refuse(tcl, "can't remove reference", name ? name : "", "no reference has the name");
    dgxt_object_kill(tcl->names[at]);
    return DGX_TCL_OK;
}

/*
 * vector_kept.c
 *
 *  The steps of vector for and vector reduce kept from call to call. A script that draws calls them with the same
 *  expression and the same vectors in every frame, and to make the steps takes longer than to run them for a few hundred
 *  elements: on the chips the code that makes them is most often read from the flash anew.
 *
 *  An entry is of an expression of the script and of the vector it writes, or goes through. It remembers all that the
 *  steps were made of: the bytes of the expression, the numbers, and of each vector where its elements lie, how many
 *  and of what kind they are. Steps are used only when all of this is as it was, so nothing has to tell the entries of a
 *  change. They are kept from the second call with the same values on: an expression with a number that is another one at
 *  every call has an entry without steps.
 *
 *  The entries take DGXT_KEPT_MOST bytes at most. A frame is a loop, in which the entry used longest ago is the one
 *  needed next: giving up that one, a frame of one call more than there is room for would find none of its steps. So an
 *  entry with steps gives way only when it has not been used for much longer than it took to come back before; until then
 *  a new one is not kept.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>
#include <string.h>

#include "vector_steps.h"

/* a vector as the steps were made for it */
typedef struct
{
    const dgx_tcl_vector_t *v;
    const void             *data;
    uint32_t                count, width, height, stride;
    uint8_t                 kind;
    bool                    constant;
    uint8_t                 first;
} seen_t;

/* a number the expression takes from the script */
typedef struct
{
    dgxt_num_kind_t kind; /* DGXT_NUM_NONE: a vector */
    int32_t         bits;
} given_t;

/*
 * What lies behind an entry: a seen_t for the vector written and for each one read, a given_t for each value given, the
 * bytes of the expression, and once they are kept the steps and the constants.
 */
static seen_t *seen_of(dgxt_kept_t *k)
{
    return (seen_t *)(void *)(k + 1);
}

static given_t *given_of(dgxt_kept_t *k)
{
    return (given_t *)(void *)(seen_of(k) + k->nvectors);
}

/* the calls an entry that has not come back yet is waited for */
#define FIRST_WAIT 32u

/* takes the entry at *at out */
static void drop_at(dgxt_kept_all_t *all, dgxt_kept_t **at)
{
    dgxt_kept_t *const k = *at;
    *at                  = k->next;
    all->size -= k->size;
    free(k);
}

/*
 * Room for size bytes more, for which entries not used for long go; false when those left take too much. For the steps of
 * the entry keep, those that have none go too, the one used last first: in a frame it is the one needed latest.
 */
static bool room(dgxt_kept_all_t *all, size_t size, const dgxt_kept_t *keep)
{
    while (all->size + size > DGXT_KEPT_MOST) {
        dgxt_kept_t **oldest = NULL, **last = NULL;
        uint32_t      most = 0, least = UINT32_MAX;
        for (dgxt_kept_t **at = &all->first; *at; at = &(*at)->next) {
            const uint32_t age = all->calls - (*at)->used, gap = (*at)->gap > FIRST_WAIT ? (*at)->gap : FIRST_WAIT;
            if (age / 2 > gap && age > most) most = age, oldest = at;
            if (keep && *at != keep && !(*at)->steps && age < least) least = age, last = at;
        }
        if (!oldest) oldest = last;
        if (!oldest) return false;
        drop_at(all, oldest);
    }
    return true;
}

/* the entries of a vector that goes, or all of them and what holds them when it is NULL */
static void drop(dgx_tcl_t *tcl, const void *vector)
{
    dgxt_kept_all_t *const all = tcl->kept;
    for (dgxt_kept_t **at = &all->first; *at;) {
        int i = 0;
        while (vector && i < (*at)->nvectors && seen_of(*at)[i].v != vector)
            i++;
        if (i < (*at)->nvectors) drop_at(all, at);
        else at = &(*at)->next;
    }
    if (vector) return;
    free(all);
    tcl->kept = NULL;
}

/* whether the vector is as it was seen, which it is afterwards */
static bool see(seen_t *s, const dgx_tcl_vector_t *v)
{
    if (s->v == v && s->data == v->data && s->count == v->count && s->width == v->width && s->height == v->height && s->stride == v->stride &&
        s->kind == v->kind && s->constant == v->constant && s->first == v->first)
        return true;
    *s = (seen_t){v, v->data, v->count, v->width, v->height, v->stride, v->kind, v->constant, v->first};
    return false;
}

/* value as a number, in *g, or as a vector; NULL with g->kind DGXT_NUM_NONE when it is neither */
static const dgx_tcl_vector_t *read(dgx_tcl_call_t *call, dgx_tcl_value_t value, given_t *g)
{
    void      *object;
    dgxt_num_t num;
    g->bits = 0;
    g->kind = dgxt_num_of(value, &num);
    if (g->kind == DGXT_NUM_INT) g->bits = num.i;
    else if (g->kind == DGXT_NUM_FLOAT) memcpy(&g->bits, &num.f, sizeof g->bits);
    else {
        g->kind = DGXT_NUM_NONE;
        if (dgx_tcl_value_ref(call, value, &dgx_tcl_vector_vector_type, &object) == DGX_TCL_OK) return object;
    }
    return NULL;
}

/* a new entry, which has seen nothing yet; NULL when it is not kept */
static __attribute__((noinline)) dgxt_kept_t *add(dgx_tcl_call_t *call, const dgx_tcl_vector_t *to, const dgx_tcl_str_t *code, dgx_tcl_list_t given,
                                                  bool flt)
{
    dgxt_kept_all_t *const all      = call->tcl->kept;
    const size_t           n        = dgx_tcl_list_count(given);
    uint32_t               nvectors = 1;
    given_t                g;
    for (size_t i = 0; i < n; i++)
        nvectors += read(call, dgx_tcl_list_item(given, i), &g) != NULL;
    const size_t size = sizeof(dgxt_kept_t) + nvectors * sizeof(seen_t) + n * sizeof(given_t) + code->len;
    if (n > UINT8_MAX || nvectors > UINT8_MAX || !room(all, size, NULL)) return NULL;
    dgxt_kept_t *k = calloc(1, size);
    if (!k) return NULL;
    k->text     = code->text;
    k->to       = to;
    k->length   = (uint32_t)code->len;
    k->size     = (uint32_t)size;
    k->ngiven   = (uint8_t)n;
    k->nvectors = (uint8_t)nvectors;
    k->flt      = flt;
    k->used     = all->calls;
    k->next     = all->first;
    memcpy(given_of(k) + n, code->text, code->len);
    all->first = k;
    all->size += k->size;
    return k;
}

dgxt_kept_t *dgxt_kept_find(dgx_tcl_call_t *call, const dgx_tcl_vector_t *to, const dgx_tcl_str_t *code, dgx_tcl_list_t given, bool flt)
{
    dgxt_kept_all_t *all = call->tcl->kept;
    if (!all) {
        if (!(all = calloc(1, sizeof *all))) return NULL;
        all->drop       = drop;
        call->tcl->kept = all;
    }
    all->calls++;
    dgxt_kept_t **at = &all->first, *k;
    while ((k = *at) && (k->text != code->text || k->to != to || k->flt != flt))
        at = &k->next;
    const uint32_t n = (uint32_t)dgx_tcl_list_count(given);
    if (k && (k->length != code->len || k->ngiven != n || memcmp(given_of(k) + n, code->text, code->len))) {
        /* another script came to lie where that of the entry was */
        drop_at(all, at);
        k = NULL;
    }
    if (k) k->gap = all->calls - k->used, k->used = all->calls;
    else if (!(k = add(call, to, code, given, flt))) return NULL;
    seen_t *s = seen_of(k), *const end = s + k->nvectors;
    bool same = see(s++, to);
    for (uint32_t i = 0; i < n; i++) {
        given_t *const          was = given_of(k) + i;
        given_t                 g;
        const dgx_tcl_vector_t *v = read(call, dgx_tcl_list_item(given, i), &g);
        /* what is neither a number nor a vector is an error when the steps are made */
        if (v ? s == end : g.kind == DGXT_NUM_NONE) return NULL;
        if (v) same = see(s++, v) && same;
        if (was->kind != g.kind || was->bits != g.bits) *was = g, same = false;
    }
    if (s != end) return NULL;
    k->again = same;
    if (!same && k->steps) {
        /* the steps lie last */
        k->steps            = NULL;
        const uint32_t size = (uint32_t)((const uint8_t *)(given_of(k) + n) + k->length - (const uint8_t *)k);
        all->size -= k->size - size;
        k->size                 = size;
        dgxt_kept_t *const less = realloc(k, size);
        for (at = &all->first; *at != k;)
            at = &(*at)->next;
        if (less) *at = k = less;
    }
    return k;
}

dgxt_kept_t *dgxt_kept_put(dgx_tcl_t *tcl, dgxt_kept_t *k, const dgxt_ready_t *ready, const step_t *steps, const int32_t *consts)
{
    dgxt_kept_all_t *const all = tcl->kept;
    const size_t           at = (k->size + _Alignof(step_t) - 1) / _Alignof(step_t) * _Alignof(step_t), nsteps = ready->nsteps * sizeof *steps;
    const size_t           size = at + nsteps + ready->nconsts * sizeof *consts;
    if (!room(all, size - k->size, k)) return NULL;
    dgxt_kept_t **link = &all->first;
    while (*link != k)
        link = &(*link)->next;
    if (!(k = realloc(k, size))) return NULL;
    *link = k;
    all->size += (uint32_t)size - k->size;
    k->size   = (uint32_t)size;
    k->ready  = *ready;
    k->placed = NULL;
    k->steps  = (step_t *)(void *)((uint8_t *)k + at);
    k->consts = (int32_t *)(void *)((uint8_t *)k->steps + nsteps);
    memcpy(k->steps, steps, nsteps);
    memcpy(k->consts, consts, ready->nconsts * sizeof *consts);
    return k;
}

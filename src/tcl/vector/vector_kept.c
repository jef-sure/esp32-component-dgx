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
 *  change. They are kept from the second call with the same values on.
 *
 *  A number that is another one at every call, as the time in an animation, would have the steps made every time. So
 *  once it has changed, the steps are made so that they are right for any value of it, and it is told where the number
 *  lies in them, dgxt_patch_t: a later call only writes the new one there. The vector instructions are chosen by how
 *  great the numbers get, so there the steps are right for all that the number has been so far, and on to the next power
 *  of 2, and made again when it leaves that: ten times until it has come to 1000. Not every expression is made to follow
 *  its numbers, dgxt_kept_t.fixed; it has an entry without steps while they change.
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

/*
 * After so many calls with the same numbers the steps that follow them give way to faster ones made for these numbers: it
 * was a setting that changed, and not the time.
 */
#define STILL 16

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
    uint8_t     kind;   /* dgxt_num_kind_t; DGXT_NUM_NONE: a vector */
    bool        varies; /* it was another number of this kind at an earlier call */
    int32_t     bits;
    dgxt_ends_t ends; /* of a whole number that varies: dgxt_kept_ends() */
} given_t;

/*
 * What lies behind an entry: a seen_t for the vector written and for each one read, a given_t for each value given, the
 * bytes of the expression, and once they are kept the steps, the constants and the places of numbers in both.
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

/* where the list has the entry */
static dgxt_kept_t **link_of(dgxt_kept_all_t *all, const dgxt_kept_t *k)
{
    dgxt_kept_t **at = &all->first;
    while (*at != k)
        at = &(*at)->next;
    return at;
}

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
    g->kind = (uint8_t)dgxt_num_of(value, &num);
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

bool dgxt_kept_varies(const dgxt_kept_t *k, uint32_t i)
{
    return i < k->ngiven && given_of((dgxt_kept_t *)(uintptr_t)k)[i].varies;
}

dgxt_ends_t dgxt_kept_ends(const dgxt_kept_t *k, uint32_t i)
{
    return given_of((dgxt_kept_t *)(uintptr_t)k)[i].ends;
}

/* makes the ends wide enough for n and for more of its kind; false when they were */
static bool widen(dgxt_ends_t *e, int32_t n)
{
    if (n >= e->lo && n <= e->hi) return false;
    /* all bits up to the highest one of n, or of ~n when it is negative */
    const uint32_t most = (uint32_t)(n < 0 ? ~n : n);
    const int32_t  ones = most ? (int32_t)(UINT32_MAX >> __builtin_clz(most)) : 0;
    if (n < 0) e->lo = ~ones;
    else e->hi = ones;
    return true;
}

/* writes the numbers of this call where the steps kept have them */
static void renew(dgxt_kept_t *k)
{
    for (const dgxt_patch_t *a = k->patches, *const end = a + k->npatches; a < end; a++) {
        const given_t *const g = given_of(k) + a->value;
        int32_t              n = g->bits;
        if (g->kind == DGXT_NUM_INT) {
            n = (int32_t)((a->negative ? 0u - (uint32_t)n : (uint32_t)n) + (uint32_t)a->add);
            if (a->flt) {
                const float f = (float)n;
                memcpy(&n, &f, sizeof n);
            }
        }
        switch ((dgxt_where_t)a->where) {
        case P_CONST:
            k->consts[a->at] = n;
            break;
        case P_K:
            k->steps[a->at].k = n;
            break;
        case P_DX:
            k->steps[a->at].dx = n;
            break;
        case P_DY:
            k->steps[a->at].dy = n;
            break;
        case P_SUM:
            k->ready.sum.k = n;
            break;
        }
    }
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
    /* same: the vectors; news: numbers that are others; known: the steps follow all of these */
    bool same = see(s++, to), news = false, known = k->steps && k->npatches;
    for (uint32_t i = 0; i < n; i++) {
        given_t *const          was = given_of(k) + i;
        given_t                 g;
        const dgx_tcl_vector_t *v = read(call, dgx_tcl_list_item(given, i), &g);
        if (v ? s == end : g.kind == DGXT_NUM_NONE) {
            /*
             * What is neither a number nor a vector is an error when the steps are made. The entry has seen a part of the
             * values already, which its steps know nothing of, so it goes.
             */
            drop_at(all, link_of(all, k));
            return NULL;
        }
        if (v) same = see(s++, v) && same;
        if (was->kind != g.kind) {
            /* where a vector was there is no number whose steps could be right */
            was->kind = g.kind, was->bits = g.bits, same = false;
            was->ends = (dgxt_ends_t){0, 0};
            if (g.kind == DGXT_NUM_INT) widen(&was->ends, g.bits);
        } else if (was->bits != g.bits) {
            known = known && was->varies;
            if (g.kind == DGXT_NUM_INT) {
                /* the vector instructions were chosen for the ends */
                const bool wider = widen(&was->ends, was->bits), more = widen(&was->ends, g.bits);
                if ((wider || more) && known && k->ready.bits) known = false;
            }
            was->varies = news = true;
            was->bits          = g.bits;
        }
    }
    if (s != end) {
        drop_at(all, link_of(all, k));
        return NULL;
    }
    if (!same) k->fixed = false;
    k->again   = same && !news;
    k->follows = same && !k->fixed;
    k->still   = k->again && k->slow ? k->still + 1 : 0;
    /* the steps for the numbers as they are take the place of those that follow them */
    const bool settled = k->still == STILL;
    if (settled) k->follows = k->slow = false, k->still = 0;
    if (same && news && known) {
        renew(k);
    } else if ((!k->again || settled) && k->steps) {
        /* the steps lie last */
        k->steps            = NULL;
        k->patches          = NULL;
        k->npatches         = 0;
        k->slow             = false;
        const uint32_t size = (uint32_t)((const uint8_t *)(given_of(k) + n) + k->length - (const uint8_t *)k);
        all->size -= k->size - size;
        k->size                  = size;
        dgxt_kept_t **const link = link_of(all, k), *const less = realloc(k, size);
        if (less) *link = k = less;
    }
    return k;
}

dgxt_kept_t *dgxt_kept_put(dgx_tcl_t *tcl, dgxt_kept_t *k, const dgxt_ready_t *ready, const step_t *steps, const int32_t *consts,
                           const dgxt_patch_t *patches, int npatches, bool slow)
{
    dgxt_kept_all_t *const all = tcl->kept;
    const size_t           at = (k->size + _Alignof(step_t) - 1) / _Alignof(step_t) * _Alignof(step_t), nsteps = ready->nsteps * sizeof *steps;
    const size_t           size = at + nsteps + ready->nconsts * sizeof *consts + (size_t)npatches * sizeof *patches;
    if (!room(all, size - k->size, k)) return NULL;
    dgxt_kept_t **const link = link_of(all, k);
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
    k->patches  = (dgxt_patch_t *)(void *)(k->consts + ready->nconsts);
    k->npatches = (uint8_t)npatches;
    k->slow     = slow;
    k->still    = 0;
    memcpy(k->patches, patches, (size_t)npatches * sizeof *patches);
    return k;
}

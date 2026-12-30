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
 *  change. They are kept from the first call on; when the vectors are of another shape than before, from the second call
 *  with these on, as they may be of another one every time.
 *
 *  Of a vector the steps hold where it is, and nothing else but its shape decides what they are. So other vectors of the
 *  same shape take the places of those before: a frame that makes its vectors anew has the steps made once.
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

/* the bytes of the expression */
static char *code_of(dgxt_kept_t *k)
{
    return (char *)(given_of(k) + k->ngiven);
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
 * Room for size bytes more, for which entries go: those whose vectors have gone, the one not used for longest first, and
 * then those not used for long. False when those left take too much. For the steps of the entry keep, those that have none
 * go too, the one used last first: in a frame it is the one needed latest.
 */
static bool room(dgxt_kept_all_t *all, size_t size, const dgxt_kept_t *keep)
{
    while (all->size + size > DGXT_KEPT_MOST) {
        dgxt_kept_t **gone = NULL, **oldest = NULL, **last = NULL;
        uint32_t      longest = 0, most = 0, least = UINT32_MAX;
        for (dgxt_kept_t **at = &all->first; *at; at = &(*at)->next) {
            const uint32_t age = all->calls - (*at)->used, gap = (*at)->gap > FIRST_WAIT ? (*at)->gap : FIRST_WAIT;
            if ((*at)->gone && *at != keep && age > longest) longest = age, gone = at;
            if (age / 2 > gap && age > most) most = age, oldest = at;
            if (keep && *at != keep && !(*at)->steps && age < least) least = age, last = at;
        }
        if (gone) oldest = gone;
        if (!oldest) oldest = last;
        if (!oldest) return false;
        drop_at(all, oldest);
    }
    return true;
}

/*
 * A vector goes: the entries it was in are the first to give way, and wait for others of its shape until then. All of them
 * and what holds them go when it is NULL.
 */
static void drop(dgx_tcl_t *tcl, const void *vector)
{
    dgxt_kept_all_t *const all = tcl->kept;
    if (vector) {
        for (dgxt_kept_t *k = all->first; k; k = k->next)
            for (int i = 0; i < k->nvectors; i++)
                if (seen_of(k)[i].v == vector) k->gone = true;
        return;
    }
    while (all->first)
        drop_at(all, &all->first);
    free(all);
    tcl->kept = NULL;
}

/* whether the vector has the shape of the one seen, which is what the steps hang on */
static bool alike(const seen_t *s, const dgx_tcl_vector_t *v)
{
    return s->count == v->count && s->width == v->width && s->height == v->height && s->stride == v->stride && s->kind == v->kind &&
           s->first == v->first;
}

/* whether it is the one seen, as it was */
static bool same_as(const seen_t *s, const dgx_tcl_vector_t *v)
{
    return s->v == v && s->data == v->data && alike(s, v);
}

static seen_t sight(const dgx_tcl_vector_t *v)
{
    return (seen_t){v, v->data, v->count, v->width, v->height, v->stride, v->kind, v->first};
}

/* not a part of its callers: what a call with the steps ready does not run stays out of the way of what it does */
#define ASIDE __attribute__((noinline))

/* value as a number, in *g; false with g->kind DGXT_NUM_NONE when it is none */
static ASIDE bool number(dgx_tcl_value_t value, given_t *g)
{
    dgxt_num_t num;
    g->bits = 0;
    g->kind = (uint8_t)dgxt_num_of(value, &num);
    if (g->kind == DGXT_NUM_INT) g->bits = num.i;
    else if (g->kind == DGXT_NUM_FLOAT) memcpy(&g->bits, &num.f, sizeof g->bits);
    else g->kind = DGXT_NUM_NONE;
    return g->kind != DGXT_NUM_NONE;
}

/* value as a vector, or NULL */
static const dgx_tcl_vector_t *vector_of(dgx_tcl_call_t *call, dgx_tcl_value_t value)
{
    void *object;
    return dgx_tcl_value_ref(call, value, &dgx_tcl_vector_vector_type, &object) == DGX_TCL_OK ? object : NULL;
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

/* a number seen for the first time where it is */
static void begins(given_t *was, const given_t *g)
{
    *was = (given_t){.kind = g->kind, .bits = g->bits};
    if (g->kind == DGXT_NUM_INT) widen(&was->ends, g->bits);
}

/* whether an entry is of this expression; it is not when another script came to lie where that of the entry was */
static bool is_of(dgxt_kept_t *k, const dgx_tcl_str_t *code, uint32_t n)
{
    return k->length == code->len && k->ngiven == n && !memcmp(code_of(k), code->text, code->len);
}

/* whether the vectors of a call are those the entry has seen last */
static bool same_vectors(dgx_tcl_call_t *call, dgxt_kept_t *k, const dgx_tcl_vector_t *to, dgx_tcl_list_t given)
{
    const seen_t  *s = seen_of(k);
    const given_t *g = given_of(k);
    if (!same_as(s, to)) return false;
    for (uint32_t i = 0; i < k->ngiven; i++) {
        if (g[i].kind != DGXT_NUM_NONE) continue;
        const dgx_tcl_vector_t *const v = vector_of(call, dgx_tcl_list_item(given, i));
        if (!v || !same_as(++s, v)) return false;
    }
    return true;
}

/* whether the entry can be of these vectors, with its steps if it has any */
static bool fits(dgx_tcl_call_t *call, dgxt_kept_t *k, const dgx_tcl_vector_t *to, dgx_tcl_list_t given)
{
    const seen_t *const  first = seen_of(k), *s = first;
    const given_t *const g = given_of(k);
    if (!alike(s, to)) return false;
    for (uint32_t i = 0; i < k->ngiven; i++) {
        if (g[i].kind != DGXT_NUM_NONE) continue;
        const dgx_tcl_vector_t *const v = vector_of(call, dgx_tcl_list_item(given, i));
        if (!v || !alike(++s, v)) return false;
        if (!k->steps) continue;
        /* one vector of two values is one in the steps, too */
        for (const seen_t *other = first + 1; other < s; other++)
            if (other->v == s->v) return false;
        /* read where it is written: only as the steps were made to, the vector itself */
        if (!k->ready.reduce && !(v == to && s->v == first->v) && dgxt_vector_overlap(v, to)) return false;
    }
    return true;
}

/* gives the entry and its steps these vectors, which it fits; false when a value is of another kind than before */
static bool take(dgx_tcl_call_t *call, dgxt_kept_t *k, const dgx_tcl_vector_t *to, dgx_tcl_list_t given)
{
    seen_t *const        first = seen_of(k), *s = first;
    const given_t *const g   = given_of(k);
    step_t *const        end = k->steps ? k->steps + k->ready.nsteps : NULL;
    for (step_t *a = k->steps; a < end; a++) {
        if (a->op < S_LOAD || a->op > S_GATHER) continue;
        int32_t i = 1;
        while (first[i].v != a->v)
            i++;
        a->k = i;
    }
    k->to   = to;
    *s++    = sight(to);
    k->gone = false;
    for (uint32_t i = 0; i < k->ngiven; i++) {
        if (g[i].kind != DGXT_NUM_NONE) continue;
        const dgx_tcl_vector_t *const v = vector_of(call, dgx_tcl_list_item(given, i));
        if (!v) return false;
        *s++ = sight(v);
    }
    for (step_t *a = k->steps; a < end; a++)
        if (a->op >= S_LOAD && a->op <= S_GATHER) a->v = first[a->k].v;
    k->placed = NULL;
    return true;
}

/* a new entry of a call; NULL when it is not kept */
static dgxt_kept_t *add(dgx_tcl_call_t *call, const dgx_tcl_vector_t *to, const dgx_tcl_str_t *code, dgx_tcl_list_t given, bool flt)
{
    dgxt_kept_all_t *const all      = call->tcl->kept;
    const size_t           n        = dgx_tcl_list_count(given);
    uint32_t               nvectors = 1;
    given_t                g;
    for (size_t i = 0; i < n; i++)
        nvectors += !number(dgx_tcl_list_item(given, i), &g);
    const size_t size = sizeof(dgxt_kept_t) + nvectors * sizeof(seen_t) + n * sizeof(given_t) + code->len;
    if (n > UINT8_MAX || nvectors > UINT8_MAX || !room(all, size, NULL)) return NULL;
    dgxt_kept_t *k = calloc(1, size);
    if (!k) return NULL;
    k->text     = code->text;
    k->length   = (uint32_t)code->len;
    k->size     = (uint32_t)size;
    k->ngiven   = (uint8_t)n;
    k->nvectors = (uint8_t)nvectors;
    k->flt      = flt;
    k->used     = all->calls;
    memcpy(code_of(k), code->text, code->len);
    for (size_t i = 0; i < n; i++)
        if (number(dgx_tcl_list_item(given, i), &g)) begins(given_of(k) + i, &g);
    /* what is neither a number nor a vector is an error when the steps are made */
    if (!take(call, k, to, given)) {
        free(k);
        return NULL;
    }
    k->next    = all->first;
    all->first = k;
    all->size += k->size;
    return k;
}

/* a copy of an entry with steps, for other vectors beside those it has; NULL when there is no room */
static dgxt_kept_t *twin(dgxt_kept_all_t *all, const dgxt_kept_t *e)
{
    dgxt_kept_t *const k = all->size + e->size <= DGXT_KEPT_MOST ? malloc(e->size) : NULL;
    if (!k) return NULL;
    memcpy(k, e, e->size);
    k->steps   = (step_t *)(void *)((uint8_t *)k + ((const uint8_t *)e->steps - (const uint8_t *)e));
    k->consts  = (int32_t *)(void *)((uint8_t *)k + ((const uint8_t *)e->consts - (const uint8_t *)e));
    k->patches = (dgxt_patch_t *)(void *)((uint8_t *)k + ((const uint8_t *)e->patches - (const uint8_t *)e));
    k->next    = all->first;
    all->first = k;
    all->size += k->size;
    return k;
}

/*
 * The entry of a call none has the vectors of: one with the steps for vectors of these shapes, or k without what it had,
 * *same false then, or a new one, *fresh. k has the vector that is written, or is NULL. NULL when nothing is kept.
 */
static ASIDE dgxt_kept_t *other(dgx_tcl_call_t *call, dgxt_kept_t *k, const dgx_tcl_vector_t *to, const dgx_tcl_str_t *code, dgx_tcl_list_t given,
                                bool flt, bool *same, bool *fresh)
{
    dgxt_kept_all_t *const all  = call->tcl->kept;
    const uint32_t         n    = (uint32_t)dgx_tcl_list_count(given);
    dgxt_kept_t           *fit  = NULL;
    int                    best = 0;
    for (dgxt_kept_t **at = &all->first, *e; (e = *at);) {
        if (e->text != code->text || e->flt != flt) {
            at = &e->next;
            continue;
        }
        const bool of = is_of(e, code, n), can = of && fits(call, e, to, given);
        /* one that has the vector written, or one whose vectors have gone, before those that will be asked for again */
        const int fitness = !can ? 0 : e->gone ? 2 : e->to == to ? 3 : 1;
        if (fitness > best) best = fitness, fit = e;
        /* of what lay there before, or of vectors that have gone and had another shape */
        if (!of || (e->gone && !can)) drop_at(all, at);
        else at = &e->next;
    }
    if (fit) {
        /* two vectors that take turns, as the picture before and the next one: each has its own */
        dgxt_kept_t *const own = best == 1 && fit->steps ? twin(all, fit) : NULL;
        if (own) fit = own;
        take(call, fit, to, given);
        return fit;
    }
    if (k) {
        /* its steps are given up by the one that asks */
        step_t *const steps = k->steps;
        k->steps            = NULL;
        const bool taken    = take(call, k, to, given);
        k->steps            = steps;
        *same               = false;
        if (taken) return k;
        drop_at(all, link_of(all, k));
    }
    *fresh = *same = true;
    return add(call, to, code, given, flt);
}

/* gives up the steps, which lie last; the entry may have moved */
static ASIDE dgxt_kept_t *without_steps(dgxt_kept_all_t *all, dgxt_kept_t *k)
{
    k->steps            = NULL;
    k->patches          = NULL;
    k->npatches         = 0;
    k->slow             = false;
    const uint32_t size = (uint32_t)((const uint8_t *)code_of(k) + k->length - (const uint8_t *)k);
    all->size -= k->size - size;
    k->size                  = size;
    dgxt_kept_t **const link = link_of(all, k), *const less = realloc(k, size);
    if (less) *link = k = less;
    return k;
}

/* the first call of either command: false without memory */
static ASIDE bool begin(dgx_tcl_t *tcl)
{
    dgxt_kept_all_t *const all = calloc(1, sizeof *all);
    if (all) all->drop = drop;
    tcl->kept = all;
    return all != NULL;
}

/* a number that is another one than before; false when it is of another kind. *known: whether the steps follow it */
static ASIDE bool changes(dgxt_kept_t *k, given_t *was, const given_t *g, bool *known)
{
    if (was->kind != g->kind) {
        begins(was, g);
        return false;
    }
    *known = *known && was->varies;
    /* the vector instructions were chosen for the ends */
    if (g->kind == DGXT_NUM_INT && widen(&was->ends, g->bits) && k->ready.bits) *known = false;
    was->varies = true;
    was->bits   = g->bits;
    return true;
}

bool dgxt_kept_varies(const dgxt_kept_t *k, uint32_t i)
{
    return i < k->ngiven && given_of((dgxt_kept_t *)(uintptr_t)k)[i].varies;
}

dgxt_ends_t dgxt_kept_ends(const dgxt_kept_t *k, uint32_t i)
{
    return given_of((dgxt_kept_t *)(uintptr_t)k)[i].ends;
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
    if (!call->tcl->kept && !begin(call->tcl)) return NULL;
    dgxt_kept_all_t *const all = call->tcl->kept;
    all->calls++;
    const uint32_t n = (uint32_t)dgx_tcl_list_count(given);
    dgxt_kept_t   *k = NULL, *e = all->first;
    /* k: one that has the vector written, at least, if none has them all */
    for (; e; e = e->next) {
        if (e->text != code->text || e->to != to || e->flt != flt || e->gone || !is_of(e, code, n)) continue;
        if (same_vectors(call, e, to, given)) break;
        if (!k) k = e;
    }
    /* same: the vectors, and the kinds of the numbers; news: numbers that are others; known: the steps follow all of these */
    bool same = true, news = false, fresh = false;
    if (!(k = e ? e : other(call, k, to, code, given, flt, &same, &fresh))) return NULL;
    if (!fresh) k->gap = all->calls - k->used, k->used = all->calls;
    bool     known = k->steps && k->npatches;
    given_t *was   = given_of(k);
    for (uint32_t i = 0; i < n; i++, was++) {
        given_t g;
        if (was->kind == DGXT_NUM_NONE) continue;
        if (!number(dgx_tcl_list_item(given, i), &g)) {
            /* the entry has seen a part of the values already, which its steps know nothing of, so it goes */
            drop_at(all, link_of(all, k));
            return NULL;
        }
        if (was->kind == g.kind && was->bits == g.bits) continue;
        news = true;
        if (!changes(k, was, &g, &known)) same = false;
    }
    if (!same) k->fixed = false;
    k->again   = fresh || (same && !news);
    k->follows = same && !k->fixed;
    k->still   = k->again && k->slow ? k->still + 1 : 0;
    /* the steps for the numbers as they are take the place of those that follow them */
    const bool settled = k->still == STILL;
    if (settled) k->follows = k->slow = false, k->still = 0;
    if (same && news && known) renew(k);
    else if ((!k->again || settled) && k->steps) k = without_steps(all, k);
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

/*
 * dgx_tcl_host_ring.c
 *
 *  The ring of the messages of dgx_tcl_method_post() on a computer: the
 *  messages in a list in the order they were sent, each in memory of its
 *  own, at most a given count of bytes of them at once, under a mutex of
 *  pthreads, as the ring of freertos.c holds them under a lock of FreeRTOS.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>

#include "dgx_tcl_host_ring.h"

/* a message, its room reserved, sent or not, and the next one sent */
typedef struct message
{
    struct message *next;
    size_t          len;
    unsigned char   bytes[]; /* after a pointer and a size, aligned for the pointers of a message */
} message_t;

typedef struct
{
    pthread_mutex_t lock;
    message_t      *first, *last; /* those sent, the oldest first */
    size_t          used, bytes;  /* the bytes of the messages reserved and not done, and the most of them */
    bool            woken;        /* a message was sent since take last found none */
} ring_t;

static void *ring_reserve(void *arg, size_t len)
{
    ring_t    *r = arg;
    message_t *m = NULL;
    pthread_mutex_lock(&r->lock);
    if (len <= r->bytes - r->used && (m = malloc(sizeof *m + len))) {
        m->next = NULL;
        m->len  = len;
        r->used += len;
    }
    pthread_mutex_unlock(&r->lock);
    return m ? m->bytes : NULL;
}

static bool ring_send(void *arg, void *bytes)
{
    ring_t    *r = arg;
    message_t *m = (message_t *)((unsigned char *)bytes - offsetof(message_t, bytes));
    pthread_mutex_lock(&r->lock);
    if (r->last) r->last->next = m;
    else r->first = m;
    r->last   = m;
    bool wake = !r->woken;
    r->woken  = true;
    pthread_mutex_unlock(&r->lock);
    return wake;
}

static const void *ring_take(void *arg, size_t *len)
{
    ring_t    *r = arg;
    message_t *m;
    pthread_mutex_lock(&r->lock);
    /* the next message sent wakes the task again when there is none now */
    if (!(m = r->first)) r->woken = false;
    else {
        r->first = m->next;
        if (!r->first) r->last = NULL;
        *len = m->len;
    }
    pthread_mutex_unlock(&r->lock);
    return m ? m->bytes : NULL;
}

static void ring_done(void *arg, const void *bytes)
{
    ring_t    *r = arg;
    message_t *m = (message_t *)((const unsigned char *)bytes - offsetof(message_t, bytes));
    pthread_mutex_lock(&r->lock);
    r->used -= m->len;
    pthread_mutex_unlock(&r->lock);
    free(m);
}

dgx_tcl_status_t dgx_tcl_ring_init(dgx_tcl_ring_t *ring, size_t bytes)
{
    ring_t *r = calloc(1, sizeof *r);
    if (!r || pthread_mutex_init(&r->lock, NULL)) {
        free(r);
        *ring = (dgx_tcl_ring_t){0};
        return DGX_TCL_ERROR;
    }
    r->bytes = bytes;
    *ring    = (dgx_tcl_ring_t){ring_reserve, ring_send, ring_take, ring_done, r};
    return DGX_TCL_OK;
}

void dgx_tcl_ring_deinit(dgx_tcl_ring_t *ring)
{
    ring_t *r = ring->arg;
    if (ring->reserve != ring_reserve || !r) return;
    while (r->first) {
        message_t *m = r->first;
        r->first     = m->next;
        free(m);
    }
    pthread_mutex_destroy(&r->lock);
    free(r);
    *ring = (dgx_tcl_ring_t){0};
}

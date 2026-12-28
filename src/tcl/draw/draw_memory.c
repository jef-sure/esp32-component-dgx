/*
 * draw_memory.c
 *
 *  The drawing memory of the commands dgx, which the program gives by dgx_tcl_draw_memory(): the screens of
 *  dgx vscreen new take their pixels from it, the charts of dgx chart new their records and values, and the pictures and
 *  fonts of romfs their records, apart from the memory of the interpreter, with a limit of their own.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../dgx_tcl_priv.h"
#include "dgx_tcl_draw.h"
#include "draw_memory.h"

/* the records of dgx_tcl_draw_record(), of every interpreter, in a list */
typedef struct record_t
{
    struct record_t  *next;
    dgx_tcl_memory_t *memory;
    void             *bytes; /* the copy the object reads, or NULL */
    size_t            length, size;
    uint32_t          holds;
} record_t;

/* the object follows its record, aligned as malloc() aligns */
#define RECORD_HEAD ((sizeof(record_t) + 15u) & ~(size_t)15u)

static record_t *records;

/* one lock, for interpreters of different tasks: of the list of records and of the counters of the drawing memories */
#ifdef ESP_PLATFORM
/* the linux target of ESP-IDF too: a task spinning there for the lock of a task it preempted would spin for ever */
#include "freertos/FreeRTOS.h"
static portMUX_TYPE draw_mux = portMUX_INITIALIZER_UNLOCKED;
#define LOCK()   portENTER_CRITICAL(&draw_mux)
#define UNLOCK() portEXIT_CRITICAL(&draw_mux)
#else
static char draw_flag;
#define LOCK() \
    while (__atomic_test_and_set(&draw_flag, __ATOMIC_ACQUIRE)) {}
#define UNLOCK() __atomic_clear(&draw_flag, __ATOMIC_RELEASE)
#endif

/* the drawing memory, NULL for none */
static dgx_tcl_memory_t *drawing;

void dgx_tcl_draw_memory(dgx_tcl_memory_t *memory)
{
    drawing = memory;
}

dgx_tcl_memory_t *dgx_tcl_draw_memory_of(void)
{
    return drawing;
}

void *dgx_tcl_draw_take(dgx_tcl_memory_t *m, size_t size, bool *past, size_t *held)
{
    /* the bytes are counted before the allocator is asked, so that another task does not get the same room */
    LOCK();
    *held = m->used;
    *past = m->limit && (m->used > m->limit || size > m->limit - m->used);
    if (!*past) m->used += size;
    UNLOCK();
    if (*past) return NULL;
    void *p = m->alloc(m->arg, size);
    if (p) memset(p, 0, size);
    LOCK();
    if (!p) m->used -= size;
    else if (m->used > m->peak) m->peak = m->used;
    UNLOCK();
    return p;
}

void *dgx_tcl_draw_alloc_in(dgx_tcl_call_t *call, dgx_tcl_memory_t *m, size_t size, const char *what)
{
    bool   past;
    size_t held;
    void  *p = dgx_tcl_draw_take(m, size, &past, &held);
    if (p) return p;
    if (past)
        dgx_tcl_errorf(call, "no memory for %s of %u bytes: the drawing memory holds %u of the %u bytes it may", what, (unsigned)size,
                       (unsigned)held, (unsigned)m->limit);
    else dgx_tcl_errorf(call, "no memory for %s of %u bytes", what, (unsigned)size);
    return NULL;
}

void *dgx_tcl_draw_alloc(dgx_tcl_call_t *call, size_t size, const char *what, const char *kind, dgx_tcl_memory_t **from)
{
    dgx_tcl_memory_t *memory = drawing; /* read once: the program may give another meanwhile */
    if (!memory) {
        dgx_tcl_errorf(call, "no memory for %s: the program gives it by dgx_tcl_draw_memory()", kind);
        return NULL;
    }
    void *p = dgx_tcl_draw_alloc_in(call, memory, size, what);
    if (p) *from = memory;
    return p;
}

void dgx_tcl_draw_free(dgx_tcl_memory_t *memory, void *p, size_t size)
{
    if (!p) return;
    memory->free(memory->arg, p, size);
    LOCK();
    memory->used -= size;
    UNLOCK();
}

void *dgx_tcl_draw_record(dgx_tcl_call_t *call, size_t size, void *bytes, size_t length, dgx_tcl_memory_t *memory, const char *what)
{
    /* beside its bytes, or from the memory given now */
    record_t *r = bytes ? dgx_tcl_draw_alloc_in(call, memory, RECORD_HEAD + size, what)
                        : dgx_tcl_draw_alloc(call, RECORD_HEAD + size, what, what, &memory);
    if (!r) {
        if (bytes) dgx_tcl_draw_free(memory, bytes, length);
        return NULL;
    }
    *r = (record_t){.memory = memory, .bytes = bytes, .length = length, .size = size, .holds = 1};
    LOCK();
    r->next = records;
    records = r;
    UNLOCK();
    return (char *)r + RECORD_HEAD;
}

/* the link of the list that leads to the record of object, under the lock; that at the end of the list for none */
static record_t **record_of(const void *object)
{
    record_t **at = &records;
    while (*at && (const char *)*at + RECORD_HEAD != object)
        at = &(*at)->next;
    return at;
}

bool dgx_tcl_draw_record_hold(const void *object)
{
    if (!object) return false;
    LOCK();
    record_t *r = *record_of(object);
    if (r) r->holds++;
    UNLOCK();
    return r != NULL;
}

void dgx_tcl_draw_record_release(const void *object)
{
    if (!object) return;
    LOCK();
    record_t **at = record_of(object);
    record_t  *r  = *at;
    if (r && !--r->holds) *at = r->next;
    else r = NULL;
    UNLOCK();
    if (!r) return;
    dgx_tcl_draw_free(r->memory, r->bytes, r->length);
    dgx_tcl_draw_free(r->memory, r, RECORD_HEAD + r->size);
}

/* ---- Pixels held by vectors ----------------------------------------------- */

/*
 * One for each screen whose pixels vectors hold. The screens know nothing of it: one that goes finds its own here by its
 * address, and leaves its pixels to it. The pixels of a screen of the program stay the program's.
 */
typedef struct pixels_t
{
    struct pixels_t    *next;
    const dgx_screen_t *screen; /* NULL when it is gone */
    uint32_t            holds;  /* the vectors */
    dgx_tcl_memory_t   *memory; /* what the last vector gives back, once the screen is gone */
    void               *bytes;
    size_t              size;
} pixels_t;

static pixels_t *held;

/* that of a screen, under the lock */
static pixels_t *pixels_of(const dgx_screen_t *screen)
{
    pixels_t *p = held;
    while (p && p->screen != screen)
        p = p->next;
    return p;
}

void *dgx_tcl_draw_pixels_hold(const dgx_screen_t *screen)
{
    /* one screen belongs to one interpreter at a time, so no other call adds a record of it meanwhile */
    LOCK();
    pixels_t *p = pixels_of(screen);
    if (p) p->holds++;
    UNLOCK();
    if (p || !(p = malloc(sizeof *p))) return p;
    *p = (pixels_t){.screen = screen, .holds = 1};
    LOCK();
    p->next = held;
    held    = p;
    UNLOCK();
    return p;
}

void dgx_tcl_draw_pixels_release(void *hold)
{
    pixels_t *const p = hold;
    LOCK();
    const bool last = !--p->holds;
    if (last) {
        pixels_t **at = &held;
        while (*at != p)
            at = &(*at)->next;
        *at = p->next;
    }
    UNLOCK();
    if (!last) return;
    if (p->bytes) dgx_tcl_draw_free(p->memory, p->bytes, p->size);
    free(p);
}

bool dgx_tcl_draw_pixels_leave(const dgx_screen_t *screen, dgx_tcl_memory_t *memory, void *pixels, size_t size)
{
    LOCK();
    pixels_t *const p = pixels_of(screen);
    if (p) p->screen = NULL, p->memory = memory, p->bytes = pixels, p->size = size;
    UNLOCK();
    return p != NULL;
}

/* ---- Tables of colors ----------------------------------------------------- */

const dgx_tcl_type_t dgx_tcl_lut_type = {"lut", NULL, NULL};

/* weak: a firmware whose scripts have no vector and whose program lends none is built without the vectors, dgx_tcl_vector.h */
#pragma weak dgx_tcl_vector_vector_type

dgx_tcl_vector_t *dgx_tcl_draw_vector_of(dgx_tcl_call_t *call, dgx_tcl_value_t word)
{
    void *object;
    /* a list is no reference, and its text, which may be long, is not made to tell so */
    if (word.kind == DGXT_LIST || word.kind == DGXT_EMPTY) return NULL;
    return &dgx_tcl_vector_vector_type && dgx_tcl_value_ref(call, word, &dgx_tcl_vector_vector_type, &object) == DGX_TCL_OK ? object : NULL;
}

bool dgx_tcl_draw_is_table(dgx_tcl_call_t *call, const dgx_tcl_vector_t *v)
{
    if ((v->kind == DGX_TCL_VECTOR_RGB565 || v->kind == DGX_TCL_VECTOR_RGB888) && v->count == DGX_TCL_DRAW_COLORS && v->stride == v->width) return true;
    dgx_tcl_error(call, DGX_TCL_LIT("a table of colors is a vector of rgb565 or rgb888 of 256 elements, one after another"));
    return false;
}

bool dgx_tcl_draw_colors_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, dgx_tcl_draw_colors_t *colors)
{
    dgx_tcl_str_t t;
    void         *object;
    *colors = (dgx_tcl_draw_colors_t){NULL, NULL};
    if (dgx_tcl_value_str(call, word, &t) != DGX_TCL_OK) return false;
    if (!t.len) return true;
    /* a value tried one way may be tried another: a word that is neither keeps the error of a table the program lends */
    const dgx_tcl_vector_t *v = dgx_tcl_draw_vector_of(call, word);
    if (v) {
        if (!dgx_tcl_draw_is_table(call, v)) return false;
        if (v->kind == DGX_TCL_VECTOR_RGB888) colors->rgb = v->data;
        else colors->lut = v->data;
        return true;
    }
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_lut_type, &object) != DGX_TCL_OK) return false;
    colors->lut = object;
    return true;
}

/* a JPEG of romfs jpeg goes back by its record; one the program lends has none and is left alone */
static void jpeg_release(void *jpeg)
{
    dgx_tcl_draw_record_release(jpeg);
}

const dgx_tcl_type_t dgx_tcl_jpeg_type = {"jpeg", jpeg_release, NULL};

/*
 * draw_memory.c
 *
 *  The drawing memory of the commands dgx, which the program gives by dgx_tcl_draw_memory(): the screens of
 *  dgx vscreen take their pixels from it, the charts of dgx chart their records and values, and the pictures and
 *  fonts of romfs their records, apart from the memory of the interpreter, with a limit of their own.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <string.h>

#include "dgx_tcl_draw.h"
#include "draw_memory.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

/* the records of dgx_tcl_draw_record(), of every interpreter, in a list locked for interpreters of different tasks */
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

#if defined(ESP_PLATFORM) && !CONFIG_IDF_TARGET_LINUX
#include "freertos/FreeRTOS.h"
static portMUX_TYPE records_mux = portMUX_INITIALIZER_UNLOCKED;
#define LOCK()   portENTER_CRITICAL(&records_mux)
#define UNLOCK() portEXIT_CRITICAL(&records_mux)
#else
static char records_flag;
#define LOCK() \
    while (__atomic_test_and_set(&records_flag, __ATOMIC_ACQUIRE)) {}
#define UNLOCK() __atomic_clear(&records_flag, __ATOMIC_RELEASE)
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

void *dgx_tcl_draw_alloc_in(dgx_tcl_call_t *call, dgx_tcl_memory_t *m, size_t size, const char *what)
{
    if (m->limit && (m->used > m->limit || size > m->limit - m->used)) {
        dgx_tcl_errorf(call, "no memory for %s of %u bytes: the drawing memory holds %u of the %u bytes it may", what, (unsigned)size,
                       (unsigned)m->used, (unsigned)m->limit);
        return NULL;
    }
    void *p = m->alloc(m->arg, size);
    if (!p) {
        dgx_tcl_errorf(call, "no memory for %s of %u bytes", what, (unsigned)size);
        return NULL;
    }
    memset(p, 0, size);
    m->used += size;
    if (m->used > m->peak) m->peak = m->used;
    return p;
}

void *dgx_tcl_draw_alloc(dgx_tcl_call_t *call, size_t size, const char *what, const char *kind, dgx_tcl_memory_t **from)
{
    if (!drawing) {
        dgx_tcl_errorf(call, "no memory for %s: the program gives it by dgx_tcl_draw_memory()", kind);
        return NULL;
    }
    void *p = dgx_tcl_draw_alloc_in(call, drawing, size, what);
    if (p) *from = drawing;
    return p;
}

void dgx_tcl_draw_free(dgx_tcl_memory_t *memory, void *p, size_t size)
{
    if (!p) return;
    memory->free(memory->arg, p, size);
    memory->used -= size;
}

void *dgx_tcl_draw_record(dgx_tcl_call_t *call, size_t size, void *bytes, size_t length, const char *what)
{
    dgx_tcl_memory_t *memory;
    record_t         *r = dgx_tcl_draw_alloc(call, RECORD_HEAD + size, what, what, &memory);
    if (!r) {
        /* the bytes came from the drawing memory, which is there then */
        if (bytes) dgx_tcl_draw_free(drawing, bytes, length);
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

void dgx_tcl_draw_record_hold(const void *object)
{
    LOCK();
    record_t *r = *record_of(object);
    if (r) r->holds++;
    UNLOCK();
}

void dgx_tcl_draw_record_release(const void *object)
{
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

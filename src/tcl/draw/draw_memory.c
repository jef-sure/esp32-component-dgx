/*
 * draw_memory.c
 *
 *  The drawing memory of the commands dgx, which the program gives by dgx_tcl_draw_memory(): the screens of
 *  dgx vscreen take their pixels from it and the charts of dgx chart their records and values, apart from the memory
 *  of the interpreter, with a limit of their own.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_draw.h"
#include "draw_memory.h"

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

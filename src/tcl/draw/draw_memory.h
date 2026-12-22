/*
 * draw_memory.h
 *
 *  The drawing memory the program gives the commands dgx by dgx_tcl_draw_memory(): the pixels of the screens of
 *  dgx vscreen and the records and values of the charts of dgx chart, counted against one limit.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#pragma once

#include <stddef.h>

#include "dgx_tcl.h"

/**
 * The 256 colors of RGB565 of a table a word refers to, one a script made by dgx lut or one the program lends; NULL
 * for {}. False with the error of Tcl set for a word that is neither. In dgx_vscreen.c, which a firmware without
 * DGX_ENABLE_VSCREEN does not have.
 */
bool dgx_tcl_draw_lut_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, const uint16_t **lut);

/** The drawing memory given now, NULL for none. */
dgx_tcl_memory_t *dgx_tcl_draw_memory_of(void);

/**
 * Bytes of the drawing memory, zeroed, for what a command makes: NULL with the error of Tcl set when there is no
 * drawing memory, when the bytes would pass its limit, or when its allocator refuses them. @p what names the thing in
 * the error, "a chart", and @p kind what the program gives the memory for, "charts". *@p from tells the memory to
 * give them back to.
 */
void *dgx_tcl_draw_alloc(dgx_tcl_call_t *call, size_t size, const char *what, const char *kind, dgx_tcl_memory_t **from);

/**
 * Bytes of a given drawing memory, zeroed: the record a chart took its own record from, so that what it takes later
 * goes back where it came from. NULL with the error of Tcl set when the bytes would pass its limit or its allocator
 * refuses them.
 */
void *dgx_tcl_draw_alloc_in(dgx_tcl_call_t *call, dgx_tcl_memory_t *memory, size_t size, const char *what);

/** Give back bytes of dgx_tcl_draw_alloc() or dgx_tcl_draw_alloc_in(). */
void dgx_tcl_draw_free(dgx_tcl_memory_t *memory, void *p, size_t size);

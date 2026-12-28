/*
 * draw_memory.h
 *
 *  The drawing memory the program gives the commands dgx by dgx_tcl_draw_memory(): the pixels of the screens of
 *  dgx vscreen new, the tables of colors of dgx lut new, the records and values of the charts of dgx chart new and the pictures and
 *  fonts of romfs, counted against one limit.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "dgx_screen.h"
#include "dgx_tcl.h"
#include "dgx_tcl_vector.h"

/** The colors of a table, one for each value of a screen of 8 bits. */
#define DGX_TCL_DRAW_COLORS 256

/** The vector a word refers to, of any type and size; NULL for another word, which the command goes on reading. */
dgx_tcl_vector_t *dgx_tcl_draw_vector_of(dgx_tcl_call_t *call, dgx_tcl_value_t word);

/** Whether a vector is a table of colors: 256 of RGB565 or of RGB888, one after another. False with the error of Tcl set. */
bool dgx_tcl_draw_is_table(dgx_tcl_call_t *call, const dgx_tcl_vector_t *v);

/** The colors of a table: one of the two, as the table holds them, and neither for {}. */
typedef struct {
    const uint16_t *lut;       /**< RGB565 */
    const uint8_t (*rgb)[3];   /**< RGB888 */
} dgx_tcl_draw_colors_t;

/**
 * The colors of a table a word refers to: a vector, as dgx lut new makes one, or an array of RGB565 the program lends
 * as a reference of dgx_tcl_lut_type; neither for {}. False with the error of Tcl set for a word that is no table.
 */
bool dgx_tcl_draw_colors_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, dgx_tcl_draw_colors_t *colors);

/** A color of a table as 0xRRGGBB, the high bits of each channel repeated below, as dgx pixel get gives one of 16 bits. */
static inline int32_t dgx_tcl_draw_rgb_of_16(uint16_t color)
{
    const uint32_t r = color >> 11, g = (color >> 5) & 0x3fu, b = color & 0x1fu;
    return (int32_t)((r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2));
}

/** The color at a place of a table that has colors, as 0xRRGGBB. */
static inline int32_t dgx_tcl_draw_color_at(const dgx_tcl_draw_colors_t *colors, int place)
{
    if (!colors->rgb) return dgx_tcl_draw_rgb_of_16(colors->lut[place]);
    const uint8_t *c = colors->rgb[place];
    return (int32_t)((uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2]);
}

/** The drawing memory given now, NULL for none. */
dgx_tcl_memory_t *dgx_tcl_draw_memory_of(void);

/**
 * @p size zeroed bytes of a drawing memory, counted against its limit and given back by dgx_tcl_draw_free(), for a
 * command with errors of its own: no error is set. NULL when they would pass the limit, *@p past true then, or when
 * the allocator refuses them; *@p held tells what the memory held before. The counters are changed under a lock, the
 * allocator is called outside it.
 */
void *dgx_tcl_draw_take(dgx_tcl_memory_t *memory, size_t size, bool *past, size_t *held);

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

/** Give back bytes of dgx_tcl_draw_take(), dgx_tcl_draw_alloc() or dgx_tcl_draw_alloc_in(). */
void dgx_tcl_draw_free(dgx_tcl_memory_t *memory, void *p, size_t size);

/**
 * Leaves the pixels of a screen that is about to go, of dgx vscreen new, to the vectors of dgx vscreen pixels that hold
 * them: the last gives them back to their memory. False when there are none, and the caller gives the pixels back.
 */
bool dgx_tcl_draw_pixels_leave(const dgx_screen_t *screen, dgx_tcl_memory_t *memory, void *pixels, size_t size);

/**
 * Tells that a vector with the pixels of a screen is made, or goes. The first gives what the second takes, NULL without
 * memory. The second may be called from any task.
 */
void *dgx_tcl_draw_pixels_hold(const dgx_screen_t *screen);
void  dgx_tcl_draw_pixels_release(void *hold);

/*
 * Records of what a command makes in the drawing memory and gives the scripts as a reference of a type the program
 * lends objects of too, a picture or a font: the release of the type finds the record by its object, and leaves alone
 * an object no record has, one of the program.
 */

/**
 * An object of @p size zeroed bytes, aligned as malloc() aligns, with a record holding it once. The record takes
 * @p bytes, a copy of @p length bytes of dgx_tcl_draw_alloc() the object reads, or NULL, which go with it; @p memory
 * is the one they came from, which the record comes from too, and is not read without them. They are given back at
 * once when no record can be made, NULL with the error of Tcl set.
 */
void *dgx_tcl_draw_record(dgx_tcl_call_t *call, size_t size, void *bytes, size_t length, dgx_tcl_memory_t *memory, const char *what);

/**
 * One holder more for the object of a record: a chart that draws with a font keeps it. false for another object, or
 * NULL, which is left alone and needs no release.
 */
bool dgx_tcl_draw_record_hold(const void *object);

/** One holder less: the last gives the record and its bytes back. Another object is left alone. */
void dgx_tcl_draw_record_release(const void *object);

#pragma once
/*
 * dgx_tcl_vector.h: vectors of the Tcl interpreter, arrays of numbers or colors of one type and a fixed length.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *     vector new ?name? type size ?-memory memory?     a vector of zeros; type is int8, uint8, int16, uint16, int32,
 *                                                      float, uint1, uint4, rgb565 or rgb888, memory is heap, internal,
 *                                                      dma or psram; the size is a count, or {width height} for a
 *                                                      vector of rows
 *     vector part ?name? vector from size              a part of a vector: the same numbers, not a copy; from is an
 *                                                      index or {x y}
 *     vector size vector                               the count of its elements, or {width height}
 *     vector get vector ?index? ?count?                an element, or a list of them
 *     vector set vector index values                   a number, or a list of them from the index on
 *     vector fill vector value ?-to value? ?-random value?
 *     vector for vector names expression               each element by an expression, {x y} {$from($x,$y) + 1}
 *     vector reduce vector names start expression      one value of all elements, {sum i} 0 {$sum + $v($i)}
 *     vector copy source to                            the types may differ, the counts are the same
 *     vector destroy vector
 *
 * A list of Tcl takes 8 bytes an element and gives C one value at a time; a vector is an array of C. A command in C takes
 * one as a word of the kind value and reads it by dgx_tcl_vector_of():
 *
 *     command mic read {samples value}
 *
 *     dgx_tcl_vector_t *v;
 *     if (!dgx_tcl_vector_of(call, samples, DGX_TCL_VECTOR_INT16, true, &v)) return DGX_TCL_ERROR;
 *     read_samples(v->data, v->count);
 *
 * One that goes on using the memory after it returned, a transfer by DMA or another task, holds the vector meanwhile by
 * dgx_tcl_vector_hold(): the script may destroy it at any time.
 *
 * The program lends an array of its own, in the memory it has already:
 *
 *     static uint8_t pixels[128 * 64];
 *     static dgx_tcl_vector_t field = DGX_TCL_VECTOR(DGX_TCL_VECTOR_UINT8, pixels, 128 * 64);
 *
 *     dgx_tcl_ref_add(&tcl, "&field", &dgx_tcl_vector_vector_type, &field);
 *
 * The array and the dgx_tcl_vector_t stay as long as the interpreter lives, or a part of the vector does.
 */
#include <stdbool.h>
#include <stdint.h>

#include "dgx_tcl.h"

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/** @brief The type of the elements of a vector. */
typedef enum
{
    DGX_TCL_VECTOR_INT8,
    DGX_TCL_VECTOR_UINT8,
    DGX_TCL_VECTOR_INT16,
    DGX_TCL_VECTOR_UINT16,
    DGX_TCL_VECTOR_INT32,
    DGX_TCL_VECTOR_FLOAT,
    DGX_TCL_VECTOR_UINT1,  /**< 0 or 1, eight in a byte from its high bit on, as a virtual screen of 1 bit keeps its pixels */
    DGX_TCL_VECTOR_UINT4,  /**< 0 to 15, two in a byte, the first one in its high half, as a virtual screen of 4 bits does */
    DGX_TCL_VECTOR_RGB565, /**< uint16_t, as dgx_rgb_to_16() and the tables of dgx_lut.h have it */
    DGX_TCL_VECTOR_RGB888, /**< three bytes: red, green, blue */
} dgx_tcl_vector_kind_t;

/** @brief A vector. A program that lends one fills it with DGX_TCL_VECTOR(); the others come from dgx_tcl_vector_new_in(). */
typedef struct dgx_tcl_vector_t
{
    void    *data;     /**< count elements of the type kind */
    uint32_t count;    /**< at least 1 */
    uint32_t width;    /**< of a vector of rows: the elements of a row; else 0 */
    uint32_t height;   /**< of a vector of rows: how many there are; else 0 */
    uint32_t stride;   /**< of a vector of rows: elements from a row to the next one, more than width in a part of wider rows */
    uint8_t  kind;     /**< dgx_tcl_vector_kind_t */
    bool     constant; /**< the commands only read it: an array in flash */
    uint8_t  first;    /**< of UINT1 and UINT4: how many elements lie in the first byte before the first one; else 0 */
    /* of the vectors made here: how many hold it besides the first, what lets it go, and what that needs */
    uint32_t holds;
    void (*let_go)(struct dgx_tcl_vector_t *vector);
    void *from;
} dgx_tcl_vector_t;

/** @brief An array of the program as a vector, to lend to the scripts: an initializer of a dgx_tcl_vector_t. */
#define DGX_TCL_VECTOR(kind_, array, count_) {.data = (array), .count = (count_), .kind = (kind_)}

/** @brief An array of rows of the program, uint8_t cells[height][width], as DGX_TCL_VECTOR(). */
#define DGX_TCL_VECTOR_ROWS(kind_, array, width_, height_) \
    {.data = (array), .count = (width_) * (height_), .width = (width_), .height = (height_), .stride = (width_), .kind = (kind_)}

/** @brief An array of constants, which the scripts only read, as DGX_TCL_VECTOR(). */
#define DGX_TCL_VECTOR_CONST(kind_, array, count_) {.data = (void *)(array), .count = (count_), .kind = (kind_), .constant = true}

/** @brief The type of the references to vectors, for dgx_tcl_return_ref() and dgx_tcl_ref_add(). */
extern const dgx_tcl_type_t dgx_tcl_vector_vector_type;

/** @brief The bytes an element of a type takes; 0 for UINT1 and UINT4, which share a byte. */
size_t dgx_tcl_vector_element(dgx_tcl_vector_kind_t kind);

/** @brief The bytes that count elements of a type take, one after another. */
size_t dgx_tcl_vector_bytes(dgx_tcl_vector_kind_t kind, size_t count);

/**
 * @brief A new vector of zeros, for a command that gives its result in one: dgx_tcl_return_ref() with
 * dgx_tcl_vector_vector_type takes it over, and dgx_tcl_vector_release() lets it go where it goes nowhere.
 *
 * The elements begin at an address divisible by 16 and have room up to the next one behind them, as the vector
 * instructions of the ESP32-S3 and the ESP32-P4 want.
 *
 * @param width  The elements of a row, or of the whole vector when height is 0.
 * @param height The rows; 0 for a vector without them.
 * @param caps What heap_caps_malloc() of ESP-IDF takes, MALLOC_CAP_DMA; 0 for the common heap, as malloc() takes it.
 * @return NULL when there is no such memory, or for a width of 0 or a size whose bytes a size_t does not hold.
 */
dgx_tcl_vector_t *dgx_tcl_vector_new_in(dgx_tcl_vector_kind_t kind, uint32_t width, uint32_t height, uint32_t caps);

/**
 * @brief The vector a word refers to, of the type a command needs: count elements one after another at data. A part
 * with gaps between its rows is an error, and so is one of UINT1 or UINT4 that does not begin at a byte.
 *
 * @param write Whether the command changes the elements: a constant vector is an error then.
 * @return false with the error of Tcl set: `expected a vector of int16 but got one of uint8`.
 */
bool dgx_tcl_vector_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, dgx_tcl_vector_kind_t kind, bool write, dgx_tcl_vector_t **vector);

/** @brief One holder more: the elements stay until its dgx_tcl_vector_release(), whatever the scripts do. */
void dgx_tcl_vector_hold(dgx_tcl_vector_t *vector);

/** @brief One holder less, from any task, not from an interrupt: the last lets the memory go. One the program lends stays. */
void dgx_tcl_vector_release(dgx_tcl_vector_t *vector);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

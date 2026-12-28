/*
 * dgx_lut.c
 *
 *  The commands dgx lut of the Tcl interpreter and dgx image lut, described in dgx_vscreen.tcmd: tables of colors for
 *  screens of 8 bits and for pictures with a palette. A table is a vector of 256 colors of rgb565 or, exact ones, of
 *  rgb888, dgx_tcl_vector.h, and one made here comes from the memory the program gives by dgx_tcl_draw_memory(), within its limit. In a file of
 *  its own, so that a firmware whose scripts make screens but no tables is built without the vectors. Built with
 *  DGX_ENABLE_VSCREEN.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>

#include "dgx_bits.h"
#include "dgx_image.h"
#include "dgx_lut.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_vector.h"
#include "draw_memory.h"

#include "dgx_vscreen_tcl.h"

/* where the vector instructions of the chips want the elements to begin */
#define ROOM 16u

/* a table a script makes: a vector of colors in one block of the drawing memory */
static size_t table_bytes(uint8_t kind)
{
    return sizeof(dgx_tcl_vector_t) + ROOM - 1u + DGX_TCL_DRAW_COLORS * (kind == DGX_TCL_VECTOR_RGB888 ? 3u : sizeof(uint16_t));
}

static void table_let_go(dgx_tcl_vector_t *table)
{
    dgx_tcl_draw_free(table->from, table, table_bytes(table->kind));
}

/* one of black; NULL with the error set */
static dgx_tcl_vector_t *table_new(dgx_tcl_call_t *call, bool exact)
{
    dgx_tcl_memory_t *memory;
    const uint8_t     kind  = exact ? DGX_TCL_VECTOR_RGB888 : DGX_TCL_VECTOR_RGB565;
    dgx_tcl_vector_t *table = dgx_tcl_draw_alloc(call, table_bytes(kind), "a table of colors", "tables of colors", &memory);
    if (!table) return NULL;
    *table = (dgx_tcl_vector_t){.data   = (void *)(((uintptr_t)(table + 1) + ROOM - 1u) & ~(uintptr_t)(ROOM - 1u)),
                                .count  = DGX_TCL_DRAW_COLORS,
                                .kind   = kind,
                                .let_go = table_let_go,
                                .from   = memory};
    return table;
}

/* an even ramp in a table of either kind */
static void ramp(const dgx_tcl_vector_t *table, int first, int count, uint32_t rgb_from, uint32_t rgb_to)
{
    if (table->kind == DGX_TCL_VECTOR_RGB888) dgx_rgb_gradient(table->data, first, count, rgb_from, rgb_to);
    else dgx_lut_gradient(table->data, first, count, rgb_from, rgb_to);
}

/* checks the colors of a script, place color place color ..., the places growing within 0 to 255 */
static bool colors_ok(dgx_tcl_call_t *call, dgx_tcl_list_t colors)
{
    const size_t n    = dgx_tcl_list_count(colors);
    int32_t      last = -1;
    if (!n || n % 2) return dgx_tcl_error(call, DGX_TCL_LIT("bad colors: must be {place color ?place color ...?}")), false;
    for (size_t i = 0; i < n; i += 2) {
        int32_t place, rgb;
        if (dgx_tcl_list_int(call, colors, i, &place) != DGX_TCL_OK || dgx_tcl_list_int(call, colors, i + 1, &rgb) != DGX_TCL_OK) return false;
        if (place < 0 || place > 255) return dgx_tcl_errorf(call, "bad place %d: must be from 0 to 255", (int)place), false;
        if (place <= last) return dgx_tcl_errorf(call, "bad place %d after %d: the places must grow", (int)place, (int)last), false;
        if (rgb < 0 || rgb > 0xffffff) return dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb), false;
        last = place;
    }
    return true;
}

/*
 * Puts checked colors into a table: even ramps between the places, and with
 * ends the first and the last color out to the ends of the table, which keeps
 * its colors there without.
 */
static void colors_put(dgx_tcl_call_t *call, dgx_tcl_list_t colors, bool ends, const dgx_tcl_vector_t *lut)
{
    const size_t n    = dgx_tcl_list_count(colors);
    int32_t      from = 0, rgb_from = 0;
    for (size_t i = 0; i < n; i += 2) {
        int32_t place = 0, rgb = 0;
        dgx_tcl_list_int(call, colors, i, &place);
        dgx_tcl_list_int(call, colors, i + 1, &rgb);
        if (!i) rgb_from = rgb;
        if (!i && !ends) from = place;
        ramp(lut, (int)from, (int)(place - from) + 1, (uint32_t)rgb_from, (uint32_t)rgb);
        from = place, rgb_from = rgb;
    }
    if (ends) ramp(lut, (int)from, 256 - (int)from, (uint32_t)rgb_from, (uint32_t)rgb_from);
}

/* the table a command may change; NULL with the error, which names that command */
static const dgx_tcl_vector_t *lut_to_change(dgx_tcl_call_t *call, dgx_tcl_value_t word, const char *command)
{
    void                   *object;
    const dgx_tcl_vector_t *v = dgx_tcl_draw_vector_of(call, word);
    if (v) {
        if (!dgx_tcl_draw_is_table(call, v)) return NULL;
        if (!v->constant) return v;
        return dgx_tcl_error(call, DGX_TCL_LIT("the vector is constant")), NULL;
    }
    /* an array of the program may be a constant in flash */
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_lut_type, &object) == DGX_TCL_OK)
        dgx_tcl_errorf(call, "the table is the program's: %s changes one of dgx lut new", command);
    return NULL;
}

/* dgx lut new ?name? colors ?-rgb888?: the name of a table before its colors, as that of a screen before its size */
dgx_tcl_status_t dgx_tcl_vscreen_lut_new(dgx_tcl_call_t *call, dgx_tcl_list_t args, bool exact)
{
    const size_t      n    = dgx_tcl_list_count(args);
    dgx_tcl_str_t     name = {NULL, 0};
    dgx_tcl_list_t    colors;
    if (n != 1 && n != 2) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"dgx lut new ?name? colors ?-rgb888?\""));
    if (n == 2 && dgx_tcl_value_str(call, dgx_tcl_list_item(args, 0), &name) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_value_list(call, dgx_tcl_list_item(args, n - 1), &colors) != DGX_TCL_OK || !colors_ok(call, colors)) return DGX_TCL_ERROR;
    dgx_tcl_vector_t *lut = table_new(call, exact);
    if (!lut) return DGX_TCL_ERROR;
    colors_put(call, colors, true, lut);
    /* a failure lets the table go by its type */
    if (n == 2) return dgx_tcl_return_named_ref(call, name.text, name.len, &dgx_tcl_vector_vector_type, lut);
    return dgx_tcl_return_ref(call, &dgx_tcl_vector_vector_type, lut);
}

/* the colors of the palette of a file in a table of their own; a value without an entry is black there */
dgx_tcl_status_t dgx_tcl_vscreen_image_lut(dgx_tcl_call_t *call, dgx_tcl_value_t picture, bool exact)
{
    void *object;
    if (dgx_tcl_value_ref(call, picture, &dgx_tcl_image_picture_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const dgx_image_file_t *file = object;
    if (file->kind != DGX_IMAGE_FILE_INDEXED)
        return dgx_tcl_error(call, DGX_TCL_LIT("the file has no palette: a mask takes one color, and a picture of colors has its own"));
    dgx_tcl_vector_t *lut = table_new(call, exact);
    if (!lut) return DGX_TCL_ERROR;
    for (unsigned i = 0; i < file->colors; i++) {
        const uint8_t *c   = file->palette + 4 * i;
        const uint32_t rgb = (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
        ramp(lut, (int)(file->first + i), 1, rgb, rgb);
    }
    return dgx_tcl_return_ref(call, &dgx_tcl_vector_vector_type, lut);
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_get(dgx_tcl_call_t *call, dgx_tcl_value_t lut, int32_t place)
{
    dgx_tcl_draw_colors_t colors;
    void                 *object;
    if (!dgx_tcl_draw_colors_of(call, lut, &colors)) return DGX_TCL_ERROR;
    /* an empty word is no table for -lut, and an error here */
    if (!colors.lut && !colors.rgb) return dgx_tcl_value_ref(call, lut, &dgx_tcl_lut_type, &object);
    if (place < 0 || place > 255) return dgx_tcl_errorf(call, "bad place %d: must be from 0 to 255", (int)place);
    return dgx_tcl_return_int(call, dgx_tcl_draw_color_at(&colors, (int)place));
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_set(dgx_tcl_call_t *call, dgx_tcl_value_t lut, dgx_tcl_list_t colors)
{
    const size_t n = dgx_tcl_list_count(colors);
    if (!n || n % 2) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"dgx lut set lut place color ?place color ...?\""));
    const dgx_tcl_vector_t *table = lut_to_change(call, lut, "dgx lut set");
    if (!table || !colors_ok(call, colors)) return DGX_TCL_ERROR;
    colors_put(call, colors, false, table);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_fill(dgx_tcl_call_t *call, dgx_tcl_value_t lut, dgx_tcl_list_t colors)
{
    const dgx_tcl_vector_t *table = lut_to_change(call, lut, "dgx lut fill");
    if (!table || !colors_ok(call, colors)) return DGX_TCL_ERROR;
    colors_put(call, colors, true, table);
    return DGX_TCL_OK;
}

/* count colors of a table from a place on, as parts of 8 bits */
static void parts_of(const dgx_tcl_draw_colors_t *colors, int at, int count, uint8_t (*parts)[3])
{
    for (int i = 0; i < count; i++) {
        const uint32_t rgb = (uint32_t)dgx_tcl_draw_color_at(colors, at + i);
        parts[i][0] = (uint8_t)(rgb >> 16), parts[i][1] = (uint8_t)(rgb >> 8), parts[i][2] = (uint8_t)rgb;
    }
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_mix(dgx_tcl_call_t *call, dgx_tcl_value_t lut, dgx_tcl_value_t a, dgx_tcl_value_t b, float t)
{
    const dgx_tcl_vector_t *table = lut_to_change(call, lut, "dgx lut mix");
    dgx_tcl_draw_colors_t   from, to = {NULL, NULL};
    int32_t                 rgb = 0;
    void                   *object;
    if (!table || !dgx_tcl_draw_colors_of(call, a, &from)) return DGX_TCL_ERROR;
    /* an empty word is no table for -lut, and an error here */
    if (!from.lut && !from.rgb) return dgx_tcl_value_ref(call, a, &dgx_tcl_lut_type, &object);
    const bool one_color = dgx_tcl_value_int(call, b, &rgb) == DGX_TCL_OK;
    if (one_color) {
        if (rgb < 0 || rgb > 0xffffff) return dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
    } else if (!dgx_tcl_draw_colors_of(call, b, &to)) return DGX_TCL_ERROR;
    else if (!to.lut && !to.rgb) return dgx_tcl_value_ref(call, b, &dgx_tcl_lut_type, &object);
    if (t != t) return dgx_tcl_error(call, DGX_TCL_LIT("bad time NaN: must be from 0 to 1"));
    const uint8_t share = t <= 0 ? 0 : t >= 1 ? 255 : (uint8_t)(t * 255 + 0.5f);
    const bool    exact = table->kind == DGX_TCL_VECTOR_RGB888;
    /* a part at a time, for the stack; each is read before it is written, so the table may be one of the two */
    enum { PART = 32 };
    for (int at = 0; at < DGX_TCL_DRAW_COLORS; at += PART) {
        uint8_t one[PART][3], other[PART][3];
        parts_of(&from, at, PART, one);
        if (one_color) {
            if (exact) dgx_rgb_mix_color(table->data, at, PART, one, (uint32_t)rgb, share);
            else dgx_lut_mix_color(table->data, at, PART, one, (uint32_t)rgb, share);
            continue;
        }
        parts_of(&to, at, PART, other);
        if (exact) dgx_rgb_mix(table->data, at, PART, one, other, share);
        else dgx_lut_mix(table->data, at, PART, one, other, share);
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t lut)
{
    const dgx_tcl_vector_t *v = dgx_tcl_draw_vector_of(call, lut);
    if (!v) return dgx_tcl_ref_destroy(call, lut, &dgx_tcl_lut_type);
    /* no other vector goes by mistake */
    return dgx_tcl_draw_is_table(call, v) ? dgx_tcl_ref_destroy(call, lut, &dgx_tcl_vector_vector_type) : DGX_TCL_ERROR;
}

/*
 * dgx_vscreen.c
 *
 *  The commands dgx of the Tcl interpreter for screens in memory, described
 *  in dgx_vscreen.tcmd: a screen made, put on another, a pixel read back,
 *  a screen destroyed; and the tables of colors of screens of 8 bits and of
 *  pictures with a palette. The pixels of a screen a script makes come from
 *  the memory the program gives by dgx_tcl_draw_memory(), within its limit,
 *  and the screen is one of dgx_vscreen_from_array() over them, so that
 *  dgx_tcl_draw_screen_release() gives them back there. Built with
 *  DGX_ENABLE_VSCREEN.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_lut.h"
#include "dgx_tcl_draw.h"
#include "dgx_vscreen.h"
#include "draw_memory.h"

#include "dgx_vscreen_tcl.h"

/* the largest side of a screen in pixels, as DGX keeps the places it changed */
#define SIDE_MAX 32767

/* the depths a screen in memory may have */
static bool depth_ok(int32_t bits)
{
    return bits == 1 || bits == 4 || bits == 8 || bits == 12 || bits == 16 || bits == 18 || bits == 24 || bits == 32;
}

/* the screen a value refers to; NULL with the error set */
static dgx_screen_t *screen_of(dgx_tcl_call_t *call, dgx_tcl_value_t value)
{
    void *screen;
    return dgx_tcl_value_ref(call, value, &dgx_tcl_draw_screen_type, &screen) == DGX_TCL_OK ? (dgx_screen_t *)screen : NULL;
}

dgx_tcl_status_t dgx_tcl_vscreen_vscreen_new(dgx_tcl_call_t *call, dgx_tcl_list_t args, int32_t bits)
{
    const size_t  n    = dgx_tcl_list_count(args);
    dgx_tcl_str_t name = {NULL, 0};
    int32_t       width, height;
    if (n != 2 && n != 3) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"dgx vscreen new ?name? width height ?-bits bits?\""));
    if (n == 3 && dgx_tcl_value_str(call, dgx_tcl_list_item(args, 0), &name) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_list_int(call, args, n - 2, &width) != DGX_TCL_OK || dgx_tcl_list_int(call, args, n - 1, &height) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (width < 1 || height < 1 || width > SIDE_MAX || height > SIDE_MAX)
        return dgx_tcl_errorf(call, "bad size %dx%d: each side must be from 1 to %d", (int)width, (int)height, SIDE_MAX);
    if (!depth_ok(bits)) return dgx_tcl_errorf(call, "bad depth %d: must be 1, 4, 8, 12, 16, 18, 24, or 32 bits", (int)bits);
    dgx_tcl_memory_t *pixels = dgx_tcl_draw_memory_of();
    if (!pixels) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for screens: the program gives it by dgx_tcl_draw_memory()"));

    const size_t size = dgx_color_points_to_bytes((uint8_t)bits, (uint32_t)width * (uint32_t)height);
    bool     past;
    size_t   held;
    uint8_t *p = dgx_tcl_draw_take(pixels, size, &past, &held);
    if (!p && past)
        return dgx_tcl_errorf(call, "no memory for a screen of %dx%d at %d bits, %u bytes: the drawing memory holds %u of the %u bytes it may", (int)width,
                              (int)height, (int)bits, (unsigned)size, (unsigned)held, (unsigned)pixels->limit);
    if (!p) return dgx_tcl_errorf(call, "no memory for a screen of %dx%d at %d bits, %u bytes", (int)width, (int)height, (int)bits, (unsigned)size);
    dgx_screen_t *screen = dgx_vscreen_from_array(p, (int)width, (int)height, (uint8_t)bits, DgxScreenRGB);
    if (!screen) {
        dgx_tcl_draw_free(pixels, p, size);
        return dgx_tcl_error(call, DGX_TCL_LIT("no memory for the record of a screen"));
    }
    /* which tells dgx_tcl_draw_screen_release() where the pixels go back to; a failure below lets the screen go by it */
    screen->user_data = pixels;
    if (n == 3) return dgx_tcl_return_named_ref(call, name.text, name.len, &dgx_tcl_draw_screen_type, screen);
    return dgx_tcl_return_ref(call, &dgx_tcl_draw_screen_type, screen);
}

/* ---- Tables of colors ----------------------------------------------------- */

/* a table a script made: its colors, and the memory it goes back to */
struct dgx_tcl_lut_t {
    uint16_t          colors[256];
    dgx_tcl_memory_t *memory;
};

const dgx_tcl_type_t dgx_tcl_lut_type = {"lut", NULL};

void dgx_tcl_vscreen_lut_release(dgx_tcl_lut_t *lut)
{
    dgx_tcl_draw_free(lut->memory, lut, sizeof *lut);
}

bool dgx_tcl_draw_lut_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, const uint16_t **lut)
{
    dgx_tcl_str_t t;
    void         *object;
    *lut = NULL;
    if (dgx_tcl_value_str(call, word, &t) != DGX_TCL_OK) return false;
    if (!t.len) return true;
    /* a value tried one way may be tried another: a word that is neither keeps the error of a table of a script */
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_lut_type, &object) == DGX_TCL_OK) {
        *lut = object;
        return true;
    }
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_vscreen_lut_type, &object) != DGX_TCL_OK) return false;
    *lut = ((const dgx_tcl_lut_t *)object)->colors;
    return true;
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
static void colors_put(dgx_tcl_call_t *call, dgx_tcl_list_t colors, bool ends, uint16_t *lut)
{
    const size_t n    = dgx_tcl_list_count(colors);
    int32_t      from = 0, rgb_from = 0;
    for (size_t i = 0; i < n; i += 2) {
        int32_t place = 0, rgb = 0;
        dgx_tcl_list_int(call, colors, i, &place);
        dgx_tcl_list_int(call, colors, i + 1, &rgb);
        if (!i) rgb_from = rgb;
        if (!i && !ends) from = place;
        dgx_lut_gradient(lut, (int)from, (int)(place - from) + 1, (uint32_t)rgb_from, (uint32_t)rgb);
        from = place, rgb_from = rgb;
    }
    if (ends) dgx_lut_gradient(lut, (int)from, 256 - (int)from, (uint32_t)rgb_from, (uint32_t)rgb_from);
}

/* the table of a script a word refers to, whose colors a command may change; NULL with the error, which names that command */
static dgx_tcl_lut_t *lut_to_change(dgx_tcl_call_t *call, dgx_tcl_value_t word, const char *command)
{
    void *object;
    /* a table of the program may be a constant in flash */
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_lut_type, &object) == DGX_TCL_OK)
        return dgx_tcl_errorf(call, "the table is the program's: %s changes one of dgx lut new", command), NULL;
    return dgx_tcl_value_ref(call, word, &dgx_tcl_vscreen_lut_type, &object) == DGX_TCL_OK ? object : NULL;
}

/* dgx lut new ?name? colors: the name of a table before its colors, as that of a screen before its size */
dgx_tcl_status_t dgx_tcl_vscreen_lut_new(dgx_tcl_call_t *call, dgx_tcl_list_t args)
{
    const size_t      n    = dgx_tcl_list_count(args);
    dgx_tcl_str_t     name = {NULL, 0};
    dgx_tcl_list_t    colors;
    dgx_tcl_memory_t *memory;
    if (n != 1 && n != 2) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"dgx lut new ?name? colors\""));
    if (n == 2 && dgx_tcl_value_str(call, dgx_tcl_list_item(args, 0), &name) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_value_list(call, dgx_tcl_list_item(args, n - 1), &colors) != DGX_TCL_OK || !colors_ok(call, colors)) return DGX_TCL_ERROR;
    dgx_tcl_lut_t *lut = dgx_tcl_draw_alloc(call, sizeof *lut, "a table of colors", "tables of colors", &memory);
    if (!lut) return DGX_TCL_ERROR;
    lut->memory = memory;
    colors_put(call, colors, true, lut->colors);
    /* a failure lets the table go by its type */
    if (n == 2) return dgx_tcl_return_named_ref(call, name.text, name.len, &dgx_tcl_vscreen_lut_type, lut);
    return dgx_tcl_return_ref(call, &dgx_tcl_vscreen_lut_type, lut);
}

/* the colors of the palette of a file in a table of their own; a value without an entry is black there */
dgx_tcl_status_t dgx_tcl_vscreen_image_lut(dgx_tcl_call_t *call, dgx_tcl_value_t picture)
{
    void             *object;
    dgx_tcl_memory_t *memory;
    if (dgx_tcl_value_ref(call, picture, &dgx_tcl_image_picture_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const dgx_image_file_t *file = object;
    if (file->kind != DGX_IMAGE_FILE_INDEXED)
        return dgx_tcl_error(call, DGX_TCL_LIT("the file has no palette: a mask takes one color, and a picture of colors has its own"));
    dgx_tcl_lut_t *lut = dgx_tcl_draw_alloc(call, sizeof *lut, "a table of colors", "tables of colors", &memory);
    if (!lut) return DGX_TCL_ERROR;
    lut->memory = memory;
    for (unsigned i = 0; i < file->colors; i++) {
        const uint8_t *c            = file->palette + 4 * i;
        lut->colors[file->first + i] = (uint16_t)dgx_rgb_to_16(c[0], c[1], c[2]);
    }
    return dgx_tcl_return_ref(call, &dgx_tcl_vscreen_lut_type, lut);
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_get(dgx_tcl_call_t *call, dgx_tcl_value_t lut, int32_t place)
{
    const uint16_t *colors;
    void           *object;
    if (!dgx_tcl_draw_lut_of(call, lut, &colors)) return DGX_TCL_ERROR;
    /* an empty word is no table for -lut, and an error here */
    if (!colors) return dgx_tcl_value_ref(call, lut, &dgx_tcl_vscreen_lut_type, &object);
    if (place < 0 || place > 255) return dgx_tcl_errorf(call, "bad place %d: must be from 0 to 255", (int)place);
    return dgx_tcl_return_int(call, dgx_tcl_draw_rgb_of_16(colors[place]));
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_set(dgx_tcl_call_t *call, dgx_tcl_value_t lut, dgx_tcl_list_t colors)
{
    const size_t n = dgx_tcl_list_count(colors);
    if (!n || n % 2) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"dgx lut set lut place color ?place color ...?\""));
    dgx_tcl_lut_t *table = lut_to_change(call, lut, "dgx lut set");
    if (!table || !colors_ok(call, colors)) return DGX_TCL_ERROR;
    colors_put(call, colors, false, table->colors);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_fill(dgx_tcl_call_t *call, dgx_tcl_value_t lut, dgx_tcl_list_t colors)
{
    dgx_tcl_lut_t *table = lut_to_change(call, lut, "dgx lut fill");
    if (!table || !colors_ok(call, colors)) return DGX_TCL_ERROR;
    colors_put(call, colors, true, table->colors);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_vscreen_lut_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t lut)
{
    void *object;
    /* the error of a table the program lends is that of its type; a word that is no table keeps the error of one of a script */
    const bool lent = dgx_tcl_value_ref(call, lut, &dgx_tcl_lut_type, &object) == DGX_TCL_OK;
    return dgx_tcl_ref_destroy(call, lut, lent ? &dgx_tcl_lut_type : &dgx_tcl_vscreen_lut_type);
}

/* ---- Screens put on others ------------------------------------------------ */

dgx_tcl_status_t dgx_tcl_vscreen_vscreen_copy(dgx_tcl_call_t *call, dgx_tcl_value_t from, dgx_tcl_value_t to, int32_t x, int32_t y, bool transparent,
                                      int32_t scale, dgx_tcl_value_t lut)
{
    const uint16_t *colors;
    dgx_screen_t   *src = screen_of(call, from), *dst = src ? screen_of(call, to) : NULL;
    if (!dst) return DGX_TCL_ERROR;
    if (scale < 1 || scale > 255) return dgx_tcl_errorf(call, "bad scale %d: must be from 1 to 255", (int)scale);
    if (!dgx_tcl_draw_lut_of(call, lut, &colors)) return DGX_TCL_ERROR;
    if (colors && (src->color_bits != 8 || dst->color_bits != 16))
        return dgx_tcl_errorf(call, "-lut puts a screen of 8 bits on one of 16, not one of %d bits on one of %d", (int)src->color_bits,
                              (int)dst->color_bits);
    if (!colors && src->color_bits != dst->color_bits)
        return dgx_tcl_errorf(call, "the screens differ in depth: %d bits and %d bits", (int)src->color_bits, (int)dst->color_bits);
    const uint32_t  flags = (transparent ? DGX_VSCREEN_TRANSPARENT : 0u) | DGX_VSCREEN_SCALE(scale);
    const esp_err_t err   = colors ? dgx_vscreen8_to_screen16(dst, (int)x, (int)y, src, colors, flags)
                                   : dgx_vscreen_to_screen(dst, (int)x, (int)y, src, flags);
    if (err == ESP_ERR_NO_MEM) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for the lines of the copy"));
    if (err != ESP_OK) return dgx_tcl_error(call, DGX_TCL_LIT("the screen copied from is not one in memory"));
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_vscreen_pixel_get(dgx_tcl_call_t *call, dgx_tcl_value_t screen, int32_t x, int32_t y)
{
    dgx_screen_t *s = screen_of(call, screen);
    uint32_t      argb;
    if (!s) return DGX_TCL_ERROR;
    if (x < 0 || y < 0 || x >= s->width || y >= s->height)
        return dgx_tcl_errorf(call, "pixel %d,%d is off the screen of %dx%d", (int)x, (int)y, s->width, s->height);
    if (dgx_vscreen_to_argb8888(s, (int)x, (int)y, 1, 1, NULL, &argb, 1) != ESP_OK)
        return dgx_tcl_error(call, DGX_TCL_LIT("the screen does not give its pixels back: a display behind a bus keeps them in the panel"));
    return dgx_tcl_return_int(call, (int32_t)(argb & 0xffffffu));
}

dgx_tcl_status_t dgx_tcl_vscreen_vscreen_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t screen)
{
    return dgx_tcl_ref_destroy(call, screen, &dgx_tcl_draw_screen_type);
}

/*
 * dgx_vscreen.c
 *
 *  The commands dgx of the Tcl interpreter for screens in memory, described
 *  in dgx_vscreen.tcmd: a screen made, put on another, a pixel read back,
 *  a screen destroyed; the tables of colors of screens of 8 bits and of
 *  pictures with a palette; and a layer over a part of a screen. The pixels of a screen a script makes come from
 *  the memory the program gives by dgx_tcl_draw_memory(), within its limit,
 *  and the screen is one of dgx_vscreen_from_array() over them, so that
 *  dgx_tcl_draw_screen_release() gives them back there. Built with
 *  DGX_ENABLE_VSCREEN.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>
#include <string.h>

#include "../../vscreen/dgx_overlay_priv.h"
#include "dgx_draw.h"
#include "dgx_lut.h"
#include "dgx_overlay.h"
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

const dgx_tcl_type_t dgx_tcl_lut_type = {"lut", NULL, NULL};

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

/* the ways -turn names, as DGX_VSCREEN_ORIENTED() takes them */
static const uint8_t turns[] = {
    [DGX_TCL_VSCREEN_TURN_NONE] = DgxOutputNormal,         [DGX_TCL_VSCREEN_TURN_90] = DgxOutputRotate90CW,
    [DGX_TCL_VSCREEN_TURN_180] = DgxOutputRotate180,       [DGX_TCL_VSCREEN_TURN_270] = DgxOutputRotate90CCW,
    [DGX_TCL_VSCREEN_TURN_MIRRORX] = DgxOutputMirrorX,     [DGX_TCL_VSCREEN_TURN_MIRRORY] = DgxOutputMirrorY,
    [DGX_TCL_VSCREEN_TURN_TRANSPOSE] = DgxOutputTranspose, [DGX_TCL_VSCREEN_TURN_TRANSVERSE] = DgxOutputTransverse,
};

/* the part of a screen that is copied, and where its corner goes */
typedef struct {
    int     x, y;
    int32_t from[4]; /* x y width height in the source */
} part_t;

/*
 * A screen of 8 bits as a shape of one color. Without a paper DGX mixes the color over what lies there. With one the
 * values are colors between the paper and the color, the opacity in them too, so nothing has to be read back. The table,
 * 512 bytes, is on the stack of this call alone.
 */
static __attribute__((noinline)) esp_err_t copy_mask(dgx_screen_t *dst, dgx_screen_t *src, const part_t *part, uint32_t color, int32_t paper,
                                                     int32_t opacity, uint32_t flags)
{
    uint16_t colors[256];
    if (paper == -1) {
        flags |= DGX_VSCREEN_MASK | DGX_VSCREEN_ALPHA(opacity);
        paper = (int32_t)color;
    } else {
        uint32_t ink = 0;
        for (int shift = 0; shift <= 16; shift += 8) {
            const uint32_t over = color >> shift & 0xff, under = (uint32_t)paper >> shift & 0xff;
            ink |= (over * (uint32_t)opacity + under * (uint32_t)(255 - opacity) + 127) / 255 << shift;
        }
        color = ink;
    }
    dgx_lut_gradient(colors, 0, 256, (uint32_t)paper, color);
    return dgx_vscreen8_region_to_screen16(dst, part->x, part->y, src, (int)part->from[0], (int)part->from[1], (int)part->from[2], (int)part->from[3],
                                           colors, flags);
}

static bool rgb_ok(dgx_tcl_call_t *call, int32_t rgb)
{
    if (rgb >= 0 && rgb <= 0xffffff) return true;
    dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
    return false;
}

dgx_tcl_status_t dgx_tcl_vscreen_vscreen_copy(dgx_tcl_call_t *call, dgx_tcl_value_t source, dgx_tcl_value_t to, int32_t x, int32_t y, bool transparent,
                                              float scale, dgx_tcl_value_t lut, dgx_tcl_vscreen_smooth_t smooth, dgx_tcl_vscreen_turn_t turn,
                                              int32_t opacity, int32_t mask, int32_t paper, dgx_tcl_list_t region)
{
    const uint16_t *colors;
    dgx_screen_t   *src = screen_of(call, source), *dst = src ? screen_of(call, to) : NULL;
    if (!dst) return DGX_TCL_ERROR;
    const bool half = scale == 1.5f;
    /* the bounds first: an integer made of a number past them would be undefined */
    if (!half && !(scale >= 1.0f && scale <= 255.0f && scale == (float)(int)scale))
        return dgx_tcl_errorf(call, "bad scale %g: must be 1.5 or a whole number from 1 to 255", (double)scale);
    if (smooth != DGX_TCL_VSCREEN_SMOOTH_NONE && !half && !(scale >= 2.0f && scale <= 4.0f))
        return dgx_tcl_errorf(call, "-smooth is for -scale 1.5, 2, 3 or 4, not %g", (double)scale);
    if (opacity < 0 || opacity > 255) return dgx_tcl_errorf(call, "bad opacity %d: must be from 0 to 255", (int)opacity);
    if (!dgx_tcl_draw_lut_of(call, lut, &colors)) return DGX_TCL_ERROR;
    if (mask == -1 && paper != -1) return dgx_tcl_error(call, DGX_TCL_LIT("-paper is the color under a -mask"));
    if (mask != -1) {
        if (!rgb_ok(call, mask) || (paper != -1 && !rgb_ok(call, paper))) return DGX_TCL_ERROR;
        if (colors) return dgx_tcl_error(call, DGX_TCL_LIT("-lut and -mask exclude each other"));
        if (paper == -1 && !dgx_screen_is_readable(dst))
            return dgx_tcl_error(call, DGX_TCL_LIT("the display does not give its pixels back: give the color under the mask by -paper"));
    }
    if ((colors || mask != -1) && (src->color_bits != 8 || dst->color_bits != 16))
        return dgx_tcl_errorf(call, "%s puts a screen of 8 bits on one of 16, not one of %d bits on one of %d", colors ? "-lut" : "-mask",
                              (int)src->color_bits, (int)dst->color_bits);
    if (!colors && mask == -1 && src->color_bits != dst->color_bits)
        return dgx_tcl_errorf(call, "the screens differ in depth: %d bits and %d bits", (int)src->color_bits, (int)dst->color_bits);

    part_t       part = {.x = (int)x, .y = (int)y, .from = {0, 0, src->width, src->height}};
    const size_t n    = dgx_tcl_list_count(region);
    if (n && n != 4) return dgx_tcl_error(call, DGX_TCL_LIT("bad part: must be {x y width height}"));
    for (size_t i = 0; i < n; i++)
        if (dgx_tcl_list_int(call, region, i, &part.from[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;

    uint32_t flags = DGX_VSCREEN_ORIENTED(turns[turn]) | (half ? DGX_VSCREEN_SCALE(1.5) : DGX_VSCREEN_SCALE((int)scale));
    if (transparent) flags |= DGX_VSCREEN_TRANSPARENT;
    if (smooth == DGX_TCL_VSCREEN_SMOOTH_PLAIN) flags |= DGX_VSCREEN_SMOOTH;
    if (smooth == DGX_TCL_VSCREEN_SMOOTH_SFX) flags |= DGX_VSCREEN_SMOOTH_SFX;
    esp_err_t err;
    if (mask != -1) {
        err = copy_mask(dst, src, &part, (uint32_t)mask, paper, opacity, flags);
    } else {
        flags |= DGX_VSCREEN_ALPHA(opacity);
        const int sx = (int)part.from[0], sy = (int)part.from[1], w = (int)part.from[2], h = (int)part.from[3];
        err = colors ? dgx_vscreen8_region_to_screen16(dst, part.x, part.y, src, sx, sy, w, h, colors, flags)
                     : dgx_vscreen_region_to_screen(dst, part.x, part.y, src, sx, sy, w, h, flags);
    }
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

/* ---- The layer over a screen ----------------------------------------------- */

/* where a layer may lie, so that no sum of a place and a size leaves int */
#define OVERLAY_PLACE_MAX 32767

struct dgx_tcl_overlay_t {
    dgx_overlay_t  *overlay; /* NULL once DGX has taken the layer away: a screen destroyed, another layer laid */
    dgx_tcl_t      *tcl;
    dgx_tcl_value_t screen, layer; /* held while the layer lies */
};

/* the layer taken away and what it leaves to be put again; false when there is nothing */
static bool overlay_off(dgx_tcl_overlay_t *o, int place[4])
{
    if (!o->overlay) return false;
    dgx_screen_t *display = o->overlay->display;
    dgx_overlay_clear(display);
    /* which lets the record of the screen go too */
    return dgx_overlay_take_dirty(display, &place[0], &place[1], &place[2], &place[3]);
}

void dgx_tcl_vscreen_overlay_release(dgx_tcl_overlay_t *o)
{
    int place[4];
    overlay_off(o, place);
    dgx_tcl_value_release(o->tcl, &o->screen);
    dgx_tcl_value_release(o->tcl, &o->layer);
    free(o);
}

static bool overlay_place_ok(dgx_tcl_call_t *call, int32_t x, int32_t y)
{
    if (x >= -OVERLAY_PLACE_MAX && x <= OVERLAY_PLACE_MAX && y >= -OVERLAY_PLACE_MAX && y <= OVERLAY_PLACE_MAX) return true;
    dgx_tcl_errorf(call, "bad place %d %d: must be from %d to %d", (int)x, (int)y, -OVERLAY_PLACE_MAX, OVERLAY_PLACE_MAX);
    return false;
}

static bool opacity_ok(dgx_tcl_call_t *call, int32_t opacity)
{
    if (opacity >= 0 && opacity <= 255) return true;
    dgx_tcl_errorf(call, "bad opacity %d: must be from 0 to 255", (int)opacity);
    return false;
}

/* the opacities of a list of a script, 255 for the indices it does not name; false with the error set */
static bool opacities_of(dgx_tcl_call_t *call, dgx_tcl_list_t list, uint8_t *shares)
{
    const size_t n = dgx_tcl_list_count(list);
    if (n % 2) {
        dgx_tcl_error(call, DGX_TCL_LIT("bad opacities: must be {index opacity ?index opacity ...?}"));
        return false;
    }
    memset(shares, 255, 256);
    for (size_t i = 0; i < n; i += 2) {
        int32_t index, share;
        if (dgx_tcl_list_int(call, list, i, &index) != DGX_TCL_OK || dgx_tcl_list_int(call, list, i + 1, &share) != DGX_TCL_OK)
            return false;
        if (index < 1 || index > 255) {
            dgx_tcl_errorf(call, "bad index %d: must be from 1 to 255, 0 is empty", (int)index);
            return false;
        }
        if (!opacity_ok(call, share)) return false;
        shares[index] = (uint8_t)share;
    }
    return true;
}

dgx_tcl_status_t dgx_tcl_vscreen_overlay_new(dgx_tcl_call_t *call, dgx_tcl_value_t on, dgx_tcl_value_t from, int32_t x, int32_t y, dgx_tcl_value_t lut,
                                             int32_t opacity, dgx_tcl_list_t opacities)
{
    void           *object;
    const uint16_t *colors;
    uint8_t         shares[256];
    if (dgx_tcl_value_ref(call, on, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_screen_t *screen = object;
    if (dgx_tcl_value_ref(call, from, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_screen_t *layer = object;
    if (screen->color_bits != 16) return dgx_tcl_errorf(call, "a layer lies over a screen of 16 bits, and this one is of %d", (int)screen->color_bits);
    if (layer->color_bits != 8 || !dgx_vscreen_is_linear(layer)) return dgx_tcl_error(call, DGX_TCL_LIT("a layer is a screen in memory of 8 bits"));
    if (!overlay_place_ok(call, x, y) || !opacity_ok(call, opacity) || !opacities_of(call, opacities, shares) ||
        !dgx_tcl_draw_lut_of(call, lut, &colors))
        return DGX_TCL_ERROR;
    if (!colors) return dgx_tcl_error(call, DGX_TCL_LIT("a layer needs a table of colors, of dgx lut new"));
    /* one a script or the program has laid is not put out silently */
    if (screen->overlay && screen->overlay->layer) return dgx_tcl_error(call, DGX_TCL_LIT("the screen has a layer already"));
    if (layer->overlay) return dgx_tcl_error(call, DGX_TCL_LIT("the layer lies over a screen already"));

    dgx_tcl_overlay_t *o = calloc(1, sizeof *o);
    if (!o || dgx_overlay_set(screen, layer, (int)x, (int)y, colors, (uint8_t)opacity) != ESP_OK) {
        free(o);
        return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a layer"));
    }
    if (dgx_tcl_list_count(opacities)) dgx_overlay_set_alphas(screen, shares);
    o->overlay        = screen->overlay;
    o->overlay->owner = &o->overlay;
    o->tcl            = call->tcl;
    o->screen         = dgx_tcl_value_keep(call->tcl, on);
    o->layer          = dgx_tcl_value_keep(call->tcl, from);
    return dgx_tcl_return_ref(call, &dgx_tcl_vscreen_overlay_type, o);
}

/* the layer still lying; false with the error set */
static bool overlay_lies(dgx_tcl_call_t *call, const dgx_tcl_overlay_t *o)
{
    if (o->overlay) return true;
    dgx_tcl_error(call, DGX_TCL_LIT("the layer is gone: its screen, or the one under it, was destroyed, or the program took it away"));
    return false;
}

/* the layer with its own colors at a place, with an opacity */
static dgx_tcl_status_t overlay_again(dgx_overlay_t *l, int32_t x, int32_t y, int32_t opacity)
{
    dgx_overlay_set(l->display, l->layer, (int)x, (int)y, l->lut, (uint8_t)opacity);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_vscreen_overlay_move(dgx_tcl_call_t *call, dgx_tcl_overlay_t *o, int32_t x, int32_t y)
{
    if (!overlay_lies(call, o) || !overlay_place_ok(call, x, y)) return DGX_TCL_ERROR;
    return overlay_again(o->overlay, x, y, o->overlay->alpha);
}

dgx_tcl_status_t dgx_tcl_vscreen_overlay_opacity(dgx_tcl_call_t *call, dgx_tcl_overlay_t *o, int32_t opacity)
{
    if (!overlay_lies(call, o) || !opacity_ok(call, opacity)) return DGX_TCL_ERROR;
    return overlay_again(o->overlay, o->overlay->bus.x, o->overlay->bus.y, opacity);
}

static dgx_tcl_status_t return_place(dgx_tcl_call_t *call, const int place[4])
{
    for (int i = 0; i < 4; i++)
        if (dgx_tcl_append_int(call, place[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_vscreen_overlay_dirty(dgx_tcl_call_t *call, dgx_tcl_overlay_t *o)
{
    int place[4];
    if (!overlay_lies(call, o)) return DGX_TCL_ERROR;
    if (!dgx_overlay_take_dirty(o->overlay->display, &place[0], &place[1], &place[2], &place[3])) return DGX_TCL_OK;
    return return_place(call, place);
}

dgx_tcl_status_t dgx_tcl_vscreen_overlay_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t overlay)
{
    void *object;
    int   place[4];
    if (dgx_tcl_value_ref(call, overlay, &dgx_tcl_vscreen_overlay_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const bool changed = overlay_off(object, place);
    if (dgx_tcl_ref_destroy(call, overlay, &dgx_tcl_vscreen_overlay_type) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return changed ? return_place(call, place) : DGX_TCL_OK;
}

/*
 * test_tcl_draw.c
 *
 *  The commands dgx of src/tcl/draw on screens in memory of DGX, built for
 *  the computer: the picture each command draws against the function of DGX
 *  it calls, colors that are none, fonts by name and the one named &font,
 *  screens a script makes within the memory the program gives them, copies
 *  onto another screen, pixels read back, screens destroyed and let go,
 *  calls the compiler lays out and those it refuses, a build without
 *  screens in memory, and the script of examples/tcl_draw on a screen of
 *  the size of the CYD.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_draw.h"
#include "dgx_chart.h"
#include "dgx_chart_tcl.h"
#include "dgx_draw_tcl.h"
#include "dgx_font.h"
#include "dgx_image_file.h"
#include "dgx_image_tcl.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_priv.h"
#include "dgx_lut.h"
#include "dgx_hw_font.h"
#include "dgx_morph_render.h"
#include "dgx_morph_sources.h"
#include "dgx_morph_tcl.h"
#include "dgx_vscreen.h"
#include "dgx_vscreen_tcl.h"
#include "fonts/CasusDotView.h"
#include "fonts/GLCD5x7.h"
#include "fonts/font0ss.h"
#include "../images/dgxi_make.h"

/* ---- Interpreters ------------------------------------------------------- */

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);
static char             out[2048], error[2048];

static void put_out(void *arg, const char *text, size_t len)
{
    size_t n = strlen(out);
    (void)arg;
    snprintf(out + n, sizeof out - n, "%.*s", (int)len, text);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    size_t n = strlen(error);
    (void)arg, (void)file, (void)line, (void)info;
    snprintf(error + n, sizeof error - n, "%s\n", message);
}

/* whether the output so far is text, which is then taken */
static bool said(const char *text)
{
    bool same = !strcmp(out, text);
    if (!same) fprintf(stderr, "    output \"%s\", not \"%s\"\n", out, text);
    out[0] = 0;
    return same;
}

/* whether the output so far begins with text, which is then taken */
static bool began(const char *text)
{
    bool same = !strncmp(out, text, strlen(text));
    if (!same) fprintf(stderr, "    output \"%s\", not beginning \"%s\"\n", out, text);
    out[0] = 0;
    return same;
}

/* the descriptions of both files, and of the one without screens in memory */
static dgxt_tcmd_t cmds, draw_only;

static void read_file(const char *path, char *text, size_t cap, size_t *n)
{
    FILE *f = fopen(path, "rb");
    *n      = f ? fread(text, 1, cap - 1, f) : 0;
    if (f) fclose(f);
    text[*n] = 0;
    CHECK(*n > 0);
}

static void read_cmds(void)
{
    static char          draw[16384], vscreen[4096], image[4096], chart[8192], morph[4096];
    size_t               nd, nv, ni, nc, nm;
    dgxt_compile_error_t err;
    read_file("../../src/tcl/draw/dgx_draw.tcmd", draw, sizeof draw, &nd);
    read_file("../../src/tcl/draw/dgx_vscreen.tcmd", vscreen, sizeof vscreen, &nv);
    read_file("../../src/tcl/draw/dgx_image.tcmd", image, sizeof image, &ni);
    read_file("../../src/tcl/draw/dgx_chart.tcmd", chart, sizeof chart, &nc);
    read_file("../../src/tcl/draw/dgx_morph.tcmd", morph, sizeof morph, &nm);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(dgxt_tcmd_read(&cmds, "dgx_draw.tcmd", draw, nd, &err) && dgxt_tcmd_read(&cmds, "dgx_vscreen.tcmd", vscreen, nv, &err) &&
          dgxt_tcmd_read(&cmds, "dgx_image.tcmd", image, ni, &err) && dgxt_tcmd_read(&cmds, "dgx_chart.tcmd", chart, nc, &err) &&
          dgxt_tcmd_read(&cmds, "dgx_morph.tcmd", morph, nm, &err));
    dgxt_tcmd_init(&draw_only, &cmem);
    CHECK(dgxt_tcmd_read(&draw_only, "dgx_draw.tcmd", draw, nd, &err));
}

/* the modules loaded, whose bytes stay until the end */
static uint8_t *modules[64];
static size_t   sizes[64];
static int      nmodules;

static void free_modules(void)
{
    while (nmodules--)
        dgxt_free(&cmem, modules[nmodules], sizes[nmodules]);
    nmodules = 0;
}

static uint32_t now_ms;

static int64_t uptime(void)
{
    return (int64_t)now_ms * 1000;
}

/* the screen the program lends as &screen, and the picture the same calls of DGX make, compared with it */
static dgx_screen_t *screen, *expect;

/* an interpreter with both sets, the screen of the program as &screen and a font as &font */
static bool setup(dgx_tcl_t *tcl, uint32_t stack)
{
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = stack, .uptime_us = uptime, .output = put_out, .error = put_error};
    out[0] = error[0] = 0;
    now_ms            = 0;
    return dgx_tcl_init(tcl, &config) == DGX_TCL_OK && dgx_tcl_add_commands(tcl, &dgx_tcl_draw_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_vscreen_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_image_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_charts_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_morphs_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_ref_add(tcl, "&screen", &dgx_tcl_draw_screen_type, screen) == DGX_TCL_OK &&
           dgx_tcl_ref_add(tcl, "&font", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK;
}

/* a script compiled with the descriptions given, loaded and started; false with the error of compiling */
static bool start_with(dgx_tcl_t *tcl, const dgxt_tcmd_t *with, const char *name, const char *text, dgxt_compile_error_t *err)
{
    const dgxt_compile_opts_t opts = {.cmds = with};
    dgxt_source_t             src  = {name, text, (uint32_t)strlen(text)};
    uint8_t                  *module = NULL;
    size_t                    size   = 0;
    dgx_tcl_unit_t            unit;
    if (nmodules == 64 || !dgxt_compile(&cmem, &src, 1, &opts, &module, &size, err)) return false;
    modules[nmodules] = module;
    sizes[nmodules++] = size;
    return dgx_tcl_load(tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK;
}

/* a script that runs to its end at once */
static bool run(dgx_tcl_t *tcl, const char *text)
{
    dgxt_compile_error_t err;
    if (!start_with(tcl, &cmds, "a.tcl", text, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return false;
    }
    return dgx_tcl_step(tcl, now_ms, 1000000) == -1;
}

static void done(dgx_tcl_t *tcl)
{
    dgx_tcl_deinit(tcl);
    free_modules();
    CHECK(memory.used == 0);
}

/* ---- Pictures of files ---------------------------------------------------- */

/* a set of three pictures and an animation of three, 100, 200 and 50 ms, played twice */
static uint32_t         set_words[1024], anim_words[1024];
static dgx_image_file_t set_file, anim_file;

static void make_pictures(void)
{
    static bool made;
    if (made) return;
    made = true;
    static const dgxi_spec_t set  = {.bits = 4, .kind = DGX_IMAGE_FILE_INDEXED, .count = 3, .w = {4, 2, 5}, .h = {2, 3, 1}, .colors = 2};
    static const dgxi_spec_t anim = {.bits   = 4,
                                .kind   = DGX_IMAGE_FILE_INDEXED,
                                .count  = 3,
                                .w      = {3, 3, 3},
                                .h      = {3, 3, 3},
                                .colors = 2,
                                .delays = {100, 200, 50},
                                .loops  = 2};
    uint8_t *sb = (uint8_t *)set_words, *ab = (uint8_t *)anim_words;
    CHECK(dgx_image_file_open(sb, dgxi_make(&set, sb), &set_file) == ESP_OK);
    CHECK(dgx_image_file_open(ab, dgxi_make(&anim, ab), &anim_file) == ESP_OK);
}

/* how many pictures a file holds, how long each is shown, which one a time shows */
static void test_picture_info(void)
{
    dgx_tcl_t tcl;
    make_pictures();
    CHECK(setup(&tcl, 0));
    CHECK(dgx_tcl_ref_add(&tcl, "&set", &dgx_tcl_image_picture_type, &set_file) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&anim", &dgx_tcl_image_picture_type, &anim_file) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [dgx image count &set]\n") && said("3\n"));
    CHECK(run(&tcl, "puts [dgx image delay &anim 1]\n") && said("200\n"));
    CHECK(run(&tcl, "puts [dgx image delay &set 0]\n") && said("0\n"));
    CHECK(run(&tcl, "foreach t {0 99 100 299 300 349 350 699 5000} {lappend f [dgx image frame &anim $t]}\nputs $f\n") &&
          said("0 0 1 1 2 2 0 2 2\n"));
    CHECK(run(&tcl, "puts [dgx image frame &set 1234]\n") && said("0\n"));
    CHECK(run(&tcl, "puts [catch {dgx image delay &anim 3} e]:$e\n") && said("1:no picture 3: the file holds 3, from 0\n"));
    CHECK(run(&tcl, "puts [catch {dgx image delay &anim -1} e]:$e\n") && said("1:no picture -1: the file holds 3, from 0\n"));
    CHECK(run(&tcl, "puts [catch {dgx image frame &anim -5} e]:$e\n") && said("1:a time before the start: -5\n"));
    /* the size of a picture of a file, the first unless -index names another, and of a screen */
    CHECK(run(&tcl, "puts [dgx image size &set]\n") && said("4 2\n"));
    CHECK(run(&tcl, "puts [dgx image size &set -index 1]\n") && said("2 3\n"));
    CHECK(run(&tcl, "puts [dgx size &screen]\n") && said("64 48\n"));
    CHECK(run(&tcl, "puts [catch {dgx image size &set -index 9} e]:$e\n") && said("1:no picture 9: the file holds 3, from 0\n"));
    CHECK(run(&tcl, "puts [catch {dgx size &set} e o]:$e:[dict get $o -errorcode]\n") &&
          said("1:expected reference to screen but \"&set\" refers to picture:TCL VALUE REFERENCE\n"));
    CHECK(run(&tcl, "puts [catch {dgx image count &screen} e]:$e\n") &&
          said("1:expected reference to picture but \"&screen\" refers to screen\n"));
    done(&tcl);
}

/* ---- Pictures ----------------------------------------------------------- */

/* a color 0xRRGGBB of a screen, as the commands make it */
static uint32_t rgb(const dgx_screen_t *s, uint32_t c)
{
    return dgx_screen_rgb(s, (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
}

static size_t bytes_of(const dgx_screen_t *s)
{
    return dgx_color_points_to_bytes(s->color_bits, (uint32_t)(s->width * s->height));
}

/* whether two screens of one size and depth hold the same pixels */
static bool same(const dgx_screen_t *a, const dgx_screen_t *b)
{
    bool equal = a->width == b->width && a->height == b->height && a->color_bits == b->color_bits &&
                 !memcmp(((const dgx_vscreen_t *)a)->v_array, ((const dgx_vscreen_t *)b)->v_array, bytes_of(a));
    if (!equal) {
        int n = 0, fx = -1, fy = -1;
        for (int y = 0; y < a->height && a->color_bits == b->color_bits; y++)
            for (int x = 0; x < a->width; x++) {
                uint32_t pa = 0, pb = 0;
                dgx_vscreen_to_argb8888((dgx_screen_t *)a, x, y, 1, 1, NULL, &pa, 1);
                dgx_vscreen_to_argb8888((dgx_screen_t *)b, x, y, 1, 1, NULL, &pb, 1);
                if (pa != pb && !n++) fx = x, fy = y;
            }
        fprintf(stderr, "    the pictures differ in %d pixels, the first at %d,%d\n", n, fx, fy);
    }
    return equal;
}

/* the color 0xRRGGBB of a pixel of a screen in memory */
static uint32_t pixel(dgx_screen_t *s, int x, int y)
{
    uint32_t argb = 0;
    CHECK(dgx_vscreen_to_argb8888(s, x, y, 1, 1, NULL, &argb, 1) == ESP_OK);
    return argb & 0xffffffu;
}

/* a color 0xRRGGBB as a screen of 16 bits gives it back */
static uint32_t on16(uint32_t c)
{
    static dgx_screen_t *one;
    if (!one) one = dgx_vscreen_init(1, 1, 16, DgxScreenRGB);
    CHECK(one != NULL);
    dgx_set_pixel(one, 0, 0, rgb(one, c));
    return pixel(one, 0, 0);
}

static void clear(void)
{
    memset(((dgx_vscreen_t *)screen)->v_array, 0, bytes_of(screen));
    memset(((dgx_vscreen_t *)expect)->v_array, 0, bytes_of(expect));
}

/* ---- Drawing ------------------------------------------------------------ */

/* each command draws what the function of DGX it calls draws, in the color of the screen dgx_screen_rgb() makes */
static void test_shapes(void)
{
    dgx_tcl_t tcl;
    clear();
    CHECK(setup(&tcl, 0));
    CHECK(run(&tcl, "dgx fill &screen 0x123456\n"));
    dgx_fill_rectangle(expect, 0, 0, expect->width, expect->height, rgb(expect, 0x123456));
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx pixel set &screen 3 4 0xff0000; dgx pixel set &screen -1 4 0xff0000; dgx pixel set &screen 63 47 0x00ff00\n"));
    dgx_set_pixel(expect, 3, 4, rgb(expect, 0xff0000));
    dgx_set_pixel(expect, 63, 47, rgb(expect, 0x00ff00));
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx line &screen 1 2 60 40 0xff8000; dgx line &screen 70 -5 -10 30 0x00ffff\n"));
    dgx_draw_line(expect, 1, 2, 60, 40, rgb(expect, 0xff8000));
    dgx_draw_line(expect, 70, -5, -10, 30, rgb(expect, 0x00ffff));
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx rect &screen 5 6 20 10 0xffffff; dgx rect &screen 30 6 -8 12 0x8080ff -fill\n"));
    dgx_draw_rectangle(expect, 5, 6, 20, 10, rgb(expect, 0xffffff));
    dgx_fill_rectangle(expect, 30, 6, -8, 12, rgb(expect, 0x8080ff));
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx circle &screen 40 30 12 0x40ff40; dgx circle &screen 20 30 0 0xffff00 -fill; dgx circle &screen 50 20 7 0xff00ff -fill\n"));
    dgx_draw_circle(expect, 40, 30, 12, rgb(expect, 0x40ff40));
    dgx_fill_circle(expect, 20, 30, 0, rgb(expect, 0xffff00));
    dgx_fill_circle(expect, 50, 20, 7, rgb(expect, 0xff00ff));
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "puts [dgx size &screen]\nlassign [dgx size &screen] w h\nputs $w,$h\n") && said("64 48\n64,48\n"));
    CHECK(same(screen, expect) && !error[0]);
    done(&tcl);
}

/* a color is an integer 0xRRGGBB; any other is an error, and so is a radius that is none */
static void test_colors(void)
{
    dgx_tcl_t tcl;
    clear();
    CHECK(setup(&tcl, 0));
    CHECK(run(&tcl, "puts [catch {dgx fill &screen 0x1000000} e]:$e\n") && said("1:bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff\n"));
    CHECK(run(&tcl, "puts [catch {dgx line &screen 0 0 1 1 -1} e]:$e\n") && said("1:bad color -1: must be 0xRRGGBB, from 0 to 0xffffff\n"));
    CHECK(run(&tcl, "set c red\nputs [catch {dgx pixel set &screen 0 0 $c} e]:$e\n") && said("1:expected integer but got \"red\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx circle &screen 0 0 -1 0} e]:$e\n") && said("1:bad radius -1: must be from 0 to 32767\n"));
    CHECK(run(&tcl, "puts [catch {dgx circle &screen 0 0 0x40000000 0 -fill} e]:$e\n") &&
          said("1:bad radius 1073741824: must be from 0 to 32767\n"));
    /* a color of a script stays as it is on a screen of 24 bits */
    dgx_screen_t *deep = dgx_vscreen_init(4, 4, 24, DgxScreenRGB);
    CHECK(deep && dgx_tcl_ref_add(&tcl, "&deep", &dgx_tcl_draw_screen_type, deep) == DGX_TCL_OK);
    CHECK(run(&tcl, "dgx fill &deep 0x123456\ndgx pixel set &deep 1 1 0xfedcba\n"));
    CHECK(pixel(deep, 0, 0) == 0x123456 && pixel(deep, 1, 1) == 0xfedcba);
    /* the screen of a name the program takes back leads nowhere */
    CHECK(dgx_tcl_ref_remove(&tcl, "&deep") == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {dgx fill &deep 0} e]:$e\n") && said("1:can not find screen named \"&deep\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx fill &font 0} e]:$e\n") && said("1:expected reference to screen but \"&font\" refers to font\n"));
    /* the error names every subcommand, from the first to the last of the sets, in order */
    CHECK(run(&tcl, "set s arcs\nputs [catch {dgx $s &screen} e]:$e\n") &&
          !strncmp(out, "1:unknown or ambiguous subcommand \"arcs\": must be arc, ", strlen("1:unknown or ambiguous subcommand \"arcs\": must be arc, ")) && strstr(out, ", vscreen, or wedge\n"));
    out[0] = 0;
    dgx_screen_destroy(&deep);
    CHECK(!error[0]);
    done(&tcl);
}

/* text in the font named &font or the one -font names, its color, its paper, and how far it goes */
static void test_text(void)
{
    dgx_tcl_t tcl;
    clear();
    CHECK(setup(&tcl, 0));
    dgx_font_context_t ctx = {.scr = expect, .font = &GLCD5x7, .color = rgb(expect, 0xffffff)};
    char               want[64];
    CHECK(run(&tcl, "puts [dgx text draw &screen 2 10 Hello]\n"));
    snprintf(want, sizeof want, "%d\n", dgx_font_draw(&ctx, 2, 10, "Hello"));
    CHECK(said(want) && same(screen, expect));
    /* another font by its name, a color, and a paper, which fills the cell of the text */
    CHECK(dgx_tcl_ref_add(&tcl, "&small", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK);
    CHECK(run(&tcl, "dgx text draw &screen 4 30 \"x = 1\" -font &small -color 0xff0000 -bg 0x000080\n"));
    ctx.color = rgb(expect, 0xff0000);
    ctx.bg    = rgb(expect, 0x000080);
    ctx.flags = DGX_FONT_FILL;
    dgx_font_draw(&ctx, 4, 30, "x = 1");
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "puts [catch {dgx text draw &screen 0 0 hi -font \"\"} e]:$e\n") && said("1:no font: -font names one the program lends or romfs font makes\n"));
    CHECK(run(&tcl, "puts [catch {dgx text draw &screen 0 0 hi -font &screen} e]:$e\n") &&
          said("1:expected reference to font but \"&screen\" refers to screen\n"));
    /* without &font a text needs -font */
    CHECK(dgx_tcl_ref_remove(&tcl, "&font") == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {dgx text draw &screen 0 0 hi} e]:$e\n") && said("1:can not find font named \"&font\"\n"));
    snprintf(want, sizeof want, "%d\n", dgx_font_draw(&ctx, 0, 40, "hi"));
    CHECK(run(&tcl, "puts [dgx text draw &screen 0 40 hi -font &small]\n") && said(want));
    CHECK(!error[0]);
    done(&tcl);
}

/* the paint of a shape as the commands make it: one color, nothing else */
static dgx_paint_t plain(uint32_t c)
{
    return (dgx_paint_t){.color = rgb(expect, c)};
}

/* lines of a width, with round ends, and soft; rectangles with round corners, between pixels, translucent, a gradient */
static void test_pens(void)
{
    dgx_tcl_t tcl;
    clear();
    CHECK(setup(&tcl, 0));
    CHECK(run(&tcl, "dgx line &screen 2 3 50 20 0xff8000 -width 3 -round\ndgx line &screen 5 40 60 30 0x00ff00 -width 2\n"));
    dgx_draw_thick_segment(expect, 2, 3, 50, 20, 3 | DGX_PEN_START_DISC | DGX_PEN_END_DISC, rgb(expect, 0xff8000));
    dgx_draw_thick_segment(expect, 5, 40, 60, 30, 2, rgb(expect, 0x00ff00));
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx line &screen 4 10 40 44 0x8080ff -width 4 -soft\n"));
    {
        dgx_paint_t          paint = plain(0x8080ff);
        const dgx_point_2d_t ends[2] = {{4 * 16 + 8, 10 * 16 + 8}, {40 * 16 + 8, 44 * 16 + 8}};
        paint.flags                  = DGX_PAINT_SOFT;
        CHECK(dgx_draw_polyline_with(expect, &(dgx_polyline_t){.points = ends, .count = 2, .width = 64, .paint = paint}) == ESP_OK);
    }
    CHECK(same(screen, expect));
    clear();
    CHECK(run(&tcl, "dgx rect &screen 2 2 20 12 0xffffff -radius 4\ndgx rect &screen 30 2 20 12 0xff0000 -fill -radius 5\n"
                    "dgx rect &screen 2.5 20 10.25 8 0x00ff00 -fill\ndgx rect &screen 20 20 16 16 0x0000ff -fill -opacity 128\n"
                    "dgx rect &screen 40 20 20 20 0xff0000 -fill -linear {40 20 59 20 0x0000ff}\n"));
    dgx_draw_round_rectangle(expect, 2, 2, 20, 12, 4, rgb(expect, 0xffffff));
    dgx_fill_round_rectangle(expect, 30, 2, 20, 12, 5, rgb(expect, 0xff0000));
    CHECK(dgx_fill_round_rectangle_with(expect, &(dgx_round_rectangle_t){.x = 40, .y = 320, .w = 164, .h = 128, .paint = plain(0x00ff00)}) == ESP_OK);
    {
        dgx_paint_t paint = plain(0x0000ff);
        paint.flags = DGX_PAINT_OPACITY, paint.opacity = 128;
        CHECK(dgx_fill_round_rectangle_with(expect, &(dgx_round_rectangle_t){.x = 320, .y = 320, .w = 256, .h = 256, .paint = paint}) == ESP_OK);
        paint       = plain(0xff0000);
        paint.flags = DGX_PAINT_LINEAR, paint.color2 = rgb(expect, 0x0000ff);
        paint.gx[0] = 40 * 16 + 8, paint.gy[0] = 20 * 16 + 8, paint.gx[1] = 59 * 16 + 8, paint.gy[1] = 20 * 16 + 8;
        CHECK(dgx_fill_round_rectangle_with(expect, &(dgx_round_rectangle_t){.x = 640, .y = 320, .w = 320, .h = 320, .paint = paint}) == ESP_OK);
    }
    CHECK(same(screen, expect));
    CHECK(pixel(screen, 41, 30) != pixel(screen, 58, 30));
    /* the errors of the words of a pen and of paint */
    CHECK(run(&tcl, "puts [catch {dgx line &screen 0 0 1 1 0 -width 0} e]:$e\n") && said("1:bad width 0: must be from 1 to 1436\n"));
    CHECK(run(&tcl, "puts [catch {dgx rect &screen 0 0 4 4 0 -soft} e]:$e\n") && said("1:paint is for the inside of a rectangle: add -fill\n"));
    CHECK(run(&tcl, "puts [catch {dgx rect &screen 0 0 4 4 0 -fill -opacity 300} e]:$e\n") && said("1:bad opacity 300: must be from 0 to 255\n"));
    CHECK(run(&tcl, "puts [catch {dgx rect &screen 0 0 4 4 0 -fill -linear {0 0 1 1}} e]:$e\n") && said("1:bad gradient: must be {x0 y0 x1 y1 color}\n"));
    CHECK(run(&tcl, "puts [catch {dgx rect &screen 0 0 4 4 0 -fill -linear {0 0 1 1 0} -radial {0 0 1 1 0}} e]:$e\n") &&
          said("1:a gradient is -linear or -radial, not both\n"));
    CHECK(run(&tcl, "puts [catch {dgx rect &screen 0 0 4 4 0 -fill -radius -1} e]:$e\n") && said("1:bad radius -1.0: must be from 0 to 32767\n"));
    CHECK(!error[0]);
    done(&tcl);
}

/* circles, ellipses, arcs, sectors, rings and wedges: by whole pixels, or by the shapes of DGX for paint and edges between pixels */
static void test_round(void)
{
    dgx_tcl_t tcl;
    clear();
    CHECK(setup(&tcl, 0));
    /* a ring of 0 and r is the disc of dgx ellipse r r -fill with paint, pixel for pixel */
    CHECK(run(&tcl, "dgx ring &screen 20 20 0 9 0xffffff\ndgx ellipse &screen 44 20 9 9 0xffffff -fill -opacity 254\n"));
    {
        dgx_paint_t paint = plain(0xffffff);
        CHECK(dgx_fill_ellipse_with(expect, &(dgx_ellipse_t){.x = 328, .y = 328, .rx = 152, .ry = 152, .paint = paint}) == ESP_OK);
        paint.flags = DGX_PAINT_OPACITY, paint.opacity = 254;
        CHECK(dgx_fill_ellipse_with(expect, &(dgx_ellipse_t){.x = 712, .y = 328, .rx = 152, .ry = 152, .paint = paint}) == ESP_OK);
    }
    CHECK(same(screen, expect));
    clear();
    CHECK(run(&tcl, "dgx circle &screen 15 15 10 0xff0000 -fill -soft\ndgx circle &screen 45 15 10 0x00ff00 -soft\n"));
    {
        dgx_paint_t paint = plain(0xff0000);
        paint.flags       = DGX_PAINT_SOFT;
        CHECK(dgx_fill_ellipse_with(expect, &(dgx_ellipse_t){.x = 248, .y = 248, .rx = 168, .ry = 168, .paint = paint}) == ESP_OK);
        paint.color = rgb(expect, 0x00ff00);
        CHECK(dgx_fill_ring_with(expect, &(dgx_ring_t){.x = 728, .y = 248, .r_inner = 152, .r_outer = 168, .from = 0, .to = 360, .paint = paint}) == ESP_OK);
    }
    CHECK(same(screen, expect));
    clear();
    CHECK(run(&tcl, "dgx ellipse &screen 15 20 12 7 0xffffff\ndgx ellipse &screen 45 20 12 7 0xff0000 -fill\n"
                    "dgx ellipse &screen 20.5 38 8 5.5 0x00ff00 -fill\n"));
    dgx_draw_ellipse(expect, 15, 20, 12, 7, rgb(expect, 0xffffff));
    dgx_fill_ellipse(expect, 45, 20, 12, 7, rgb(expect, 0xff0000));
    CHECK(dgx_fill_ellipse_with(expect, &(dgx_ellipse_t){.x = 336, .y = 616, .rx = 136, .ry = 96, .paint = plain(0x00ff00)}) == ESP_OK);
    CHECK(same(screen, expect));
    clear();
    CHECK(run(&tcl, "dgx arc &screen 20 24 15 15 0 135 0xffffff -width 3\ndgx sector &screen 45 24 15 10 -30 60 0xff0000\n"));
    dgx_draw_arc(expect, 20, 24, 15, 15, 0, 135, 3, rgb(expect, 0xffffff));
    dgx_fill_sector(expect, 45, 24, 15, 10, -30, 60, rgb(expect, 0xff0000));
    CHECK(same(screen, expect));
    clear();
    CHECK(run(&tcl, "dgx ring &screen 24.5 24 12 20 0x40c0ff -from 200 -to -20 -round -soft\n"
                    "dgx wedge &screen 30 40 55 10 6 1.5 0xff8000 -round\n"));
    {
        dgx_paint_t paint = plain(0x40c0ff);
        paint.flags       = DGX_PAINT_SOFT;
        CHECK(dgx_fill_ring_with(expect, &(dgx_ring_t){.x = 400, .y = 392, .r_inner = 184, .r_outer = 328, .from = 200, .to = -20, .round = true,
                                                       .paint = paint}) == ESP_OK);
        CHECK(dgx_draw_wedge_with(expect, &(dgx_wedge_t){.x = {488, 888}, .y = {648, 168}, .width = {96, 24}, .round = true, .paint = plain(0xff8000)}) ==
              ESP_OK);
    }
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "puts [catch {dgx ring &screen 0 0 5 4 0} e]:$e\n") &&
          said("1:bad radii 5.0 4.0: from 0 to 32767, the inner one not past the outer one\n"));
    CHECK(run(&tcl, "puts [catch {dgx ellipse &screen 0 0 5 4 0 -soft} e]:$e\n") && said("1:paint is for the inside of an ellipse: add -fill\n"));
    CHECK(run(&tcl, "puts [catch {dgx arc &screen 0 0 -5 4 0 90 0} e]:$e\n") && said("1:bad radii -5 4: each must be from 0 to 32767\n"));
    CHECK(!error[0]);
    done(&tcl);
}

/* triangles, polygons, polylines straight and smooth, curves of three and four points; the lists of points they take */
static void test_points(void)
{
    dgx_tcl_t tcl;
    clear();
    CHECK(setup(&tcl, 0));
    CHECK(run(&tcl, "dgx triangle &screen 2 2 30 6 10 30 0xffffff\ndgx triangle &screen 34 2 62 6 40 30 0xff0000 -fill\n"
                    "dgx polygon &screen {5 35 20 33 25 46 3 44} 0x00ff00\n"));
    dgx_draw_triangle(expect, 2, 2, 30, 6, 10, 30, rgb(expect, 0xffffff));
    dgx_fill_triangle(expect, 34, 2, 62, 6, 40, 30, rgb(expect, 0xff0000));
    {
        const dgx_point_2d_t outline[5] = {{5, 35}, {20, 33}, {25, 46}, {3, 44}, {5, 35}};
        dgx_draw_polyline(expect, outline, 5, 1, rgb(expect, 0x00ff00));
    }
    CHECK(same(screen, expect));
    clear();
    CHECK(run(&tcl, "dgx polygon &screen {5 5 30 8 20 30} 0xffff00 -fill -soft\n"
                    "dgx polyline &screen {35 5 45 25 55 5 62 20} 0x00ffff -width 3 -round\n"
                    "dgx polyline &screen {2 40 15 32 30 44 45 33 60 40} 0xff00ff -width 2.5 -smooth\n"));
    {
        dgx_paint_t          paint   = plain(0xffff00);
        const dgx_point_2d_t tri[3]  = {{88, 88}, {488, 136}, {328, 488}};
        const dgx_point_2d_t zig[4]  = {{35, 5}, {45, 25}, {55, 5}, {62, 20}};
        const dgx_point_2d_t wave[5] = {{40, 648}, {248, 520}, {488, 712}, {728, 536}, {968, 648}};
        paint.flags                  = DGX_PAINT_SOFT;
        CHECK(dgx_fill_polygon_with(expect, &(dgx_polygon_t){.points = tri, .count = 3, .paint = paint}) == ESP_OK);
        dgx_draw_polyline(expect, zig, 4, 3 | DGX_PEN_START_DISC | DGX_PEN_END_DISC, rgb(expect, 0x00ffff));
        CHECK(dgx_draw_polyline_with(expect, &(dgx_polyline_t){.points = wave, .count = 5, .width = 40, .way = DGX_POLYLINE_SMOOTH, .paint = plain(0xff00ff)}) ==
              ESP_OK);
    }
    CHECK(same(screen, expect));
    clear();
    CHECK(run(&tcl, "dgx bezier &screen {2 40 30 0 60 40} 0xffffff -width 2\ndgx bezier &screen {2 46 20 20 44 60 62 30} 0xff0000\n"));
    {
        const dgx_point_2d_t three[3] = {{2, 40}, {30, 0}, {60, 40}}, four[4] = {{2, 46}, {20, 20}, {44, 60}, {62, 30}};
        dgx_draw_bezier3(expect, three, 0, 2, rgb(expect, 0xffffff));
        dgx_draw_bezier4(expect, four, 0, 1, rgb(expect, 0xff0000));
    }
    CHECK(same(screen, expect));
    /* a list longer than the points kept on the stack */
    CHECK(run(&tcl, "set p {}\nfor {set i 0} {$i < 40} {incr i} {lappend p $i [expr {$i % 7}]}\ndgx polyline &screen $p 0x123456 -width 2\n"));
    CHECK(run(&tcl, "puts [catch {dgx polygon &screen {1 2 3 4 5} 0} e]:$e\n") && said("1:bad points: a list of pairs x y, not of 5 numbers\n"));
    CHECK(run(&tcl, "puts [catch {dgx polygon &screen {1 2 3 4} 0} e]:$e\n") && said("1:bad points: must be at least 3, not 2\n"));
    CHECK(run(&tcl, "puts [catch {dgx bezier &screen {1 2 3 4} 0} e]:$e\n") && said("1:bad points: must be 3 to 4, not 2\n"));
    CHECK(run(&tcl, "puts [catch {dgx polyline &screen {1 2 x 4} 0} e]:$e\n") && said("1:expected floating-point number but got \"x\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx polyline &screen {1 2 3 4} 0 -smooth -monotone} e]:$e\n") && said("1:a curve is -smooth or -monotone, not both\n"));
    CHECK(run(&tcl, "puts [catch {dgx polyline &screen {5 2 3 4} 0 -monotone} e]:$e\n") &&
          said("1:the x of the points of a curve of -monotone must grow\n"));
    CHECK(run(&tcl, "puts [catch {dgx polygon &screen {0 0 3000 0 0 5} 0 -fill} e]:$e\n") &&
          said("1:bad point 3000.0 0.0: a shape with paint or an edge between pixels must lie within 2047 pixels\n"));
    CHECK(!error[0]);
    done(&tcl);
}

/* text on a paper its soft edges are mixed with, larger, in a field; the size of a text */
static void test_text_more(void)
{
    dgx_tcl_t tcl;
    clear();
    CHECK(setup(&tcl, 0));
    dgx_font_context_t ctx = {.scr = expect, .font = &GLCD5x7, .color = rgb(expect, 0xffffff)};
    CHECK(run(&tcl, "dgx text draw &screen 2 10 ab -paper 0x000080 -scale 2\ndgx text draw &screen 2 30 7 -field 40 -align right -bg 0x800000 -hard\n"));
    ctx.bg = rgb(expect, 0x000080), ctx.flags = DGX_FONT_BG, ctx.scale = 2;
    dgx_font_draw(&ctx, 2, 10, "ab");
    ctx.bg = rgb(expect, 0x800000), ctx.flags = DGX_FONT_FILL | DGX_FONT_HARD, ctx.scale = 1, ctx.field = 40, ctx.align = DGX_FONT_ALIGN_RIGHT;
    dgx_font_draw(&ctx, 2, 30, "7");
    CHECK(same(screen, expect));
    {
        dgx_font_context_t size = {.font = &GLCD5x7, .scale = 3};
        int                top, height;
        char               want[64];
        const int          advance = dgx_font_bounds(&size, "Hi!", &top, &height);
        snprintf(want, sizeof want, "%d %d %d\n", advance, top, height);
        CHECK(run(&tcl, "puts [dgx text size Hi! -scale 3]\n") && said(want));
    }
    CHECK(run(&tcl, "puts [catch {dgx text draw &screen 0 0 a -bg 0 -paper 0} e]:$e\n") &&
          said("1:-bg fills the cell of the text and -paper is only mixed into its edges: give one of them\n"));
    CHECK(run(&tcl, "puts [catch {dgx text size a -scale 0} e]:$e\n") && said("1:bad scale 0: must be from 1 to 255\n"));
    CHECK(!error[0]);
    done(&tcl);
}

/* scrolling, the clip, a batch around a body, flushing, textures, a snapshot */
static void test_screen_ops(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(0);
    clear();
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&pixels);
    CHECK(run(&tcl, "dgx rect &screen 10 10 8 8 0xff0000 -fill\ndgx scroll &screen 0 0 64 48 5 -3 -fill 0x0000ff\n"));
    dgx_fill_rectangle(expect, 10, 10, 8, 8, rgb(expect, 0xff0000));
    CHECK(dgx_scroll(expect, 0, 0, 64, 48, 5, -3, rgb(expect, 0x0000ff)) == ESP_OK);
    CHECK(same(screen, expect));
    /* the clip set, read back and taken away; what is drawn falls inside it only */
    CHECK(run(&tcl, "dgx clip &screen 4 4 10 10\nputs [dgx clip &screen]\ndgx fill &screen 0x00ff00\ndgx unclip &screen\nputs [dgx clip &screen]\n") &&
          said("4 4 10 10\n0 0 64 48\n"));
    dgx_screen_clip(expect, 4, 4, 10, 10);
    dgx_fill_rectangle(expect, 0, 0, 64, 48, rgb(expect, 0x00ff00));
    dgx_screen_unclip(expect);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "puts [catch {dgx clip &screen 1 2} e]:$e\n") && said("1:wrong # args: should be \"dgx clip screen ?x y width height?\"\n"));
    /* a batch is open while its body runs and closed after it, also when the body fails or pauses and the script ends */
    CHECK(run(&tcl, "dgx batch &screen {dgx pixel set &screen 1 1 0xffffff}\ndgx flush &screen\n") && screen->in_progress == 0);
    CHECK(run(&tcl, "puts [catch {dgx batch &screen {error inside}} e]:$e\n") && said("1:inside\n") && screen->in_progress == 0);
    {
        dgxt_compile_error_t err;
        CHECK(start_with(&tcl, &cmds, "b.tcl", "dgx batch &screen {after 100; puts never}\n", &err));
        CHECK(dgx_tcl_step(&tcl, now_ms, 1000000) > 0 && screen->in_progress == 1);
    }
    dgx_tcl_deinit(&tcl);
    free_modules();
    CHECK(screen->in_progress == 0 && memory.used == 0);
    /* a texture of a screen of the script laid onto a rectangle and onto a quad */
    clear();
    CHECK(setup(&tcl, 0));
    CHECK(run(&tcl, "set t [dgx vscreen new 8 8]\ndgx fill $t 0xff0000\ndgx rect $t 0 0 4 8 0x00ff00 -fill\n"
                    "dgx texture &screen 2 2 16 16 $t\ndgx texture &screen 20 2 8 8 $t 4 0 4 8\ndgx quad &screen {30 30 50 28 52 44 32 46} $t\n"));
    {
        dgx_screen_t *t = dgx_vscreen_init(8, 8, 16, DgxScreenRGB);
        CHECK(t != NULL);
        dgx_fill_rectangle(t, 0, 0, 8, 8, rgb(t, 0xff0000));
        dgx_fill_rectangle(t, 0, 0, 4, 8, rgb(t, 0x00ff00));
        const dgx_point_2d_t quad[4] = {{30, 30}, {50, 28}, {52, 44}, {32, 46}};
        CHECK(dgx_draw_texture_rect(expect, 2, 2, 16, 16, t, 0, 0, 8, 8) == ESP_OK);
        CHECK(dgx_draw_texture_rect(expect, 20, 2, 8, 8, t, 4, 0, 4, 8) == ESP_OK);
        CHECK(dgx_draw_texture_quad(expect, quad, t, 0, 0, 8, 8) == ESP_OK);
        dgx_screen_destroy(&t);
    }
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "set d [dgx vscreen new 2 2 -bits 24]\nputs [catch {dgx texture &screen 0 0 4 4 $d} e]:$e\n") &&
          said("1:bad texture: of another depth than the screen, a part outside it, or a quad that is not convex\n"));
    /* a snapshot of a corner, in the lines tools/dgx_snapshot.py reads, to the console */
    {
        char   line[256] = "";
        FILE  *f         = tmpfile();
        int    saved     = dup(1);
        CHECK(f != NULL && saved >= 0);
        fflush(stdout);
        dup2(fileno(f), 1);
        CHECK(run(&tcl, "dgx snapshot &screen corner 0 0 4 2\n"));
        fflush(stdout);
        dup2(saved, 1);
        close(saved);
        rewind(f);
        CHECK(fgets(line, sizeof line, f) && !strcmp(line, "\n"));
        CHECK(fgets(line, sizeof line, f) && !strcmp(line, "DGXSNAP BEGIN corner\n"));
        fclose(f);
    }
    CHECK(run(&tcl, "puts [catch {dgx snapshot &screen {a b}} e]:$e\n") &&
          said("1:bad snapshot: a name of letters, digits, -, _ and . and a rectangle on the screen\n"));
    CHECK(!error[0]);
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
}

/* ---- Screens in memory -------------------------------------------------- */

/* screens of a script: their pixels in the memory the program gives, within its limit, back when they go */
static void test_vscreen(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(4000);
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(NULL);
    CHECK(run(&tcl, "puts [catch {dgx vscreen new 4 4} e]:$e\n") && said("1:no memory for screens: the program gives it by dgx_tcl_draw_memory()\n"));
    dgx_tcl_draw_memory(&pixels);
    /* a screen without a name, held while a value refers to it */
    CHECK(run(&tcl, "set s [dgx vscreen new 10 10]\nputs [string range $s 0 9]\nputs [dgx size $s]\n") && said("&screen.0x\n10 10\n"));
    CHECK(pixels.used == 200 && pixels.peak == 200);
    /* one with a name, held by it, of 24 bits */
    CHECK(run(&tcl, "puts [dgx vscreen new &back 20 20 -bits 24]\n") && said("&back\n") && pixels.used == 1400);
    CHECK(run(&tcl, "puts [catch {dgx vscreen new &back 1 1} e]:$e\n") && said("1:reference \"&back\" already exists\n"));
    CHECK(pixels.used == 1400);
    CHECK(run(&tcl, "puts [catch {dgx vscreen new 50 30} e]:$e\n") &&
          said("1:no memory for a screen of 50x30 at 16 bits, 3000 bytes: the drawing memory holds 1400 of the 4000 bytes it may\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen new 0 5} e]:$e\n") && said("1:bad size 0x5: each side must be from 1 to 32767\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen new 5 5 -bits 7} e]:$e\n") && said("1:bad depth 7: must be 1, 4, 8, 12, 16, 18, 24, or 32 bits\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen new 5} e]:$e\n") && said("1:wrong # args: should be \"dgx vscreen new ?name? width height ?-bits bits?\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen new 5 five} e]:$e\n") && said("1:expected integer but got \"five\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen new back 5 5} e]:$e\n") && said("1:bad name \"back\": a reference is named & and parts of letters, digits and _ joined by dots\n"));
    /* the screen made for it was let go */
    CHECK(pixels.used == 1400 && pixels.peak == 1450);
    /* destroyed by its name, and let go with its last value */
    CHECK(run(&tcl, "dgx vscreen destroy &back\n") && pixels.used == 200);
    CHECK(run(&tcl, "puts [catch {dgx fill &back 0} e]:$e\n") && said("1:can not find screen named \"&back\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen destroy &screen} e]:$e\n") && began("1:"));
    CHECK(run(&tcl, "unset s\n") && pixels.used == 0);
    /* a screen of 1 bit, its bytes rounded up */
    CHECK(run(&tcl, "set m [dgx vscreen new 9 3 -bits 1]\ndgx fill $m 0xffffff\nputs [dgx pixel get $m 8 2]\n") && said("16777215\n"));
    CHECK(pixels.used == 4);
    /* the screens the interpreter holds go when it ends */
    CHECK(run(&tcl, "dgx vscreen new &kept 8 8\n") && pixels.used == 132);
    CHECK(!error[0]);
    done(&tcl);
    CHECK(pixels.used == 0 && pixels.peak == 1450);
    dgx_tcl_draw_memory(NULL);
}

/* a screen of a script copied onto the screen of the program, at a place, transparent and larger */
static void test_copy(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(0);
    clear();
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&pixels);
    CHECK(run(&tcl, "set p [dgx vscreen new 8 6]\ndgx fill $p 0x00ff00\ndgx pixel set $p 2 2 0\ndgx vscreen copy $p &screen 3 4\n"));
    dgx_screen_t *p = dgx_vscreen_init(8, 6, 16, DgxScreenRGB);
    CHECK(p != NULL);
    dgx_fill_rectangle(p, 0, 0, 8, 6, rgb(p, 0x00ff00));
    dgx_set_pixel(p, 2, 2, 0);
    dgx_vscreen_to_screen(expect, 3, 4, p, 0);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx fill &screen 0xff0000\ndgx vscreen copy $p &screen 10 10 -transparent -scale 2\ndgx vscreen copy $p &screen\n"));
    dgx_fill_rectangle(expect, 0, 0, expect->width, expect->height, rgb(expect, 0xff0000));
    dgx_vscreen_to_screen(expect, 10, 10, p, DGX_VSCREEN_TRANSPARENT | DGX_VSCREEN_SCALE(2));
    dgx_vscreen_to_screen(expect, 0, 0, p, 0);
    CHECK(same(screen, expect));
    /* the pixel of value 0, made 2x2, left the red under it */
    CHECK(pixel(screen, 14, 14) == 0xff0000 && pixel(screen, 15, 15) == 0xff0000 && pixel(screen, 13, 13) == 0x00ff00);
    /* screens of one depth only, a scale of a byte, and screens only */
    CHECK(run(&tcl, "set d [dgx vscreen new 2 2 -bits 24]\nputs [catch {dgx vscreen copy $d &screen} e]:$e\n") &&
          said("1:the screens differ in depth: 24 bits and 16 bits\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen copy $p &screen 0 0 -scale 256} e]:$e\n") && said("1:bad scale 256: must be from 1 to 255\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen copy &font &screen} e]:$e\n") && said("1:expected reference to screen but \"&font\" refers to font\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen copy $p hello} e]:$e\n") && said("1:expected reference to screen but got \"hello\"\n"));
    /* a pixel read back as 0xRRGGBB, at the depth of the screen */
    CHECK(run(&tcl, "dgx pixel set &screen 1 1 0x123456\nputs [format 0x%06x [dgx pixel get &screen 1 1]]\n") && said("0x103452\n"));
    CHECK(run(&tcl, "puts [catch {dgx pixel get &screen 64 0} e]:$e\n") && said("1:pixel 64,0 is off the screen of 64x48\n"));
    /* a negative color is a wrong one, never a pixel read */
    CHECK(run(&tcl, "puts [catch {dgx pixel set &screen 1 1 -1} e]:$e\n") && said("1:bad color -1: must be 0xRRGGBB, from 0 to 0xffffff\n"));
    dgx_screen_destroy(&p);
    CHECK(!error[0]);
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
}

/* tables of colors: made, named, changed, lent, destroyed, and a screen of 8 bits put on one of 16 through them */
static void test_lut(void)
{
    static const uint16_t lent[256] = {[5] = 0x1234};
    dgx_tcl_t             tcl;
    uint16_t              lut[256];
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(8192);
    dgx_lut_gradient(lut, 0, 256, 0x000005, 0xffffff);
    clear();
    CHECK(setup(&tcl, 8192));
    dgx_tcl_draw_memory(NULL);
    CHECK(run(&tcl, "puts [catch {dgx lut new {0 0}} e]:$e\n") && said("1:no memory for tables of colors: the program gives it by dgx_tcl_draw_memory()\n"));
    dgx_tcl_draw_memory(&pixels);
    CHECK(run(&tcl, "set l [dgx lut new {0 0x000005 255 0xffffff}]\nputs [string range $l 0 6]\n") && said("&lut.0x\n"));
    CHECK(pixels.used >= 512 && pixels.used <= 528);
    CHECK(run(&tcl, "set p [dgx vscreen new 16 10 -bits 8]\nfor {set i 0} {$i < 160} {incr i} {\n"
                    "set v [expr {$i * 255 / 159}]\ndgx pixel set $p [expr {$i % 16}] [expr {$i / 16}] [expr {$v * 0x10101}]}\n"
                    "dgx vscreen copy $p &screen 3 4 -lut $l\n"));
    dgx_screen_t *p = dgx_vscreen_init(16, 10, 8, DgxScreenRGB);
    CHECK(p != NULL);
    for (int i = 0; i < 160; i++)
        dgx_set_pixel(p, i % 16, i / 16, rgb(p, (uint32_t)(i * 255 / 159) * 0x10101u));
    dgx_vscreen8_to_screen16(expect, 3, 4, p, lut, 0);
    CHECK(same(screen, expect) && pixel(screen, 18, 13) == 0xffffff);
    /* the same table with other colors: three places, the first and the last color out to the ends */
    CHECK(run(&tcl, "puts <[dgx lut fill $l {20 0xff0000 100 0x00ff00 200 0x0000ff}]>\ndgx vscreen copy $p &screen 30 2 -lut $l -transparent -scale 2\n") && said("<>\n"));
    dgx_lut_gradient(lut, 0, 20, 0xff0000, 0xff0000);
    dgx_lut_gradient(lut, 20, 81, 0xff0000, 0x00ff00);
    dgx_lut_gradient(lut, 100, 101, 0x00ff00, 0x0000ff);
    dgx_lut_gradient(lut, 200, 56, 0x0000ff, 0x0000ff);
    dgx_vscreen8_to_screen16(expect, 30, 2, p, lut, DGX_VSCREEN_TRANSPARENT | DGX_VSCREEN_SCALE(2));
    CHECK(same(screen, expect));
    /* a list that is wrong leaves the table as it was */
    CHECK(run(&tcl, "puts [catch {dgx lut fill $l {0 0 9 0x1000000}} e]:$e\n") && said("1:bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut fill $l {0 0 9 1 9 2}} e]:$e\n") && said("1:bad place 9 after 9: the places must grow\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut fill $l {0 0 256 1}} e]:$e\n") && said("1:bad place 256: must be from 0 to 255\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut new {0 0 5}} e]:$e\n") && said("1:bad colors: must be {place color ?place color ...?}\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut new {}} e]:$e\n") && said("1:bad colors: must be {place color ?place color ...?}\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut new {0 red}} e]:$e\n") && said("1:expected integer but got \"red\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut new 1 2 3} e]:$e\n") &&
          said("1:wrong # args: should be \"dgx lut new ?name? colors\"\n"));
    clear();
    CHECK(run(&tcl, "dgx vscreen copy $p &screen -lut $l\n"));
    dgx_vscreen8_to_screen16(expect, 0, 0, p, lut, 0);
    CHECK(same(screen, expect));
    /* the depths a table is for, and what is no table */
    CHECK(run(&tcl, "puts [catch {dgx vscreen copy $p &screen} e]:$e\n") && said("1:the screens differ in depth: 8 bits and 16 bits\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen copy $p $p -lut $l} e]:$e\n") && said("1:-lut puts a screen of 8 bits on one of 16, not one of 8 bits on one of 8\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen copy $p &screen -lut &font} e]:$e\n") && said("1:expected reference to lut but \"&font\" refers to font\n"));
    /* one color, and a part of a table with the rest left as it is */
    CHECK(run(&tcl, "puts <[dgx lut set $l 7 0x123456]>\nputs [format %06x [dgx lut get $l 7]]\n") && said("<>\n103452\n"));
    lut[7] = (uint16_t)dgx_rgb_to_16(0x12, 0x34, 0x56);
    CHECK(run(&tcl, "dgx lut set $l 64 0xff0000 100 0x00ff00 127 0x0000ff\nset i 255\ndgx lut set $l $i 0x808080\ndgx lut set $l 0 0xffffff\n"));
    dgx_lut_gradient(lut, 64, 37, 0xff0000, 0x00ff00);
    dgx_lut_gradient(lut, 100, 28, 0x00ff00, 0x0000ff);
    dgx_lut_gradient(lut, 255, 1, 0x808080, 0x808080);
    dgx_lut_gradient(lut, 0, 1, 0xffffff, 0xffffff);
    CHECK(run(&tcl, "dgx vscreen copy $p &screen -lut $l\n"));
    dgx_vscreen8_to_screen16(expect, 0, 0, p, lut, 0);
    CHECK(same(screen, expect));
    /* a color read and put back is the same color, for each of the 65536 */
    CHECK(run(&tcl, "set bad 0\nfor {set c 0} {$c < 65536} {incr c} {\n"
                    "dgx lut set $l 9 [expr {($c >> 11) << 19 | (($c >> 5) & 63) << 10 | ($c & 31) << 3}]\n"
                    "set a [dgx lut get $l 9]\ndgx lut set $l 9 $a\nif {[dgx lut get $l 9] != $a} {incr bad}}\nputs $bad\n") && said("0\n"));
    lut[9] = 0xffff;
    /* the words of get and set, and an error that changes nothing */
    CHECK(run(&tcl, "puts [catch {dgx lut get $l 256} e]:$e\n") && said("1:bad place 256: must be from 0 to 255\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut get $l -1} e]:$e\n") && said("1:bad place -1: must be from 0 to 255\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut get &font 1} e]:$e\n") && said("1:expected reference to lut but \"&font\" refers to font\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut get {} 1}]\n") && said("1\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut set $l 5} e]:$e\n") && said("1:wrong # args: should be \"dgx lut set lut place color ?place color ...?\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut set $l 5 1 6} e]:$e\n") && said("1:wrong # args: should be \"dgx lut set lut place color ?place color ...?\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut set $l 5 1 5 2} e]:$e\n") && said("1:bad place 5 after 5: the places must grow\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut set $l 5 1 6 0x1000000} e]:$e\n") && said("1:bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff\n"));
    CHECK(run(&tcl, "dgx vscreen copy $p &screen -lut $l\n"));
    dgx_vscreen8_to_screen16(expect, 0, 0, p, lut, 0);
    CHECK(same(screen, expect));
    /* a table of the program is read, never changed nor destroyed */
    CHECK(dgx_tcl_ref_add(&tcl, "&mine", &dgx_tcl_lut_type, (void *)lent) == DGX_TCL_OK);
    CHECK(run(&tcl, "dgx fill $p 0x050505\ndgx vscreen copy $p &screen -lut &mine\n"));
    dgx_fill_rectangle(p, 0, 0, 16, 10, 5);
    dgx_vscreen8_to_screen16(expect, 0, 0, p, lent, 0);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "puts [catch {dgx lut fill &mine {0 0}} e]:$e\n") && said("1:the table is the program's: dgx lut fill changes one of dgx lut new\n"));
    CHECK(run(&tcl, "puts [format %06x [dgx lut get &mine 5]]\n") && said("1045a5\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut set &mine 5 0} e]:$e\n") && said("1:the table is the program's: dgx lut set changes one of dgx lut new\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut destroy &mine} e]:$e\n") && said("1:\"&mine\" is the program's and cannot be destroyed\n"));
    /* a name holds a table until it is destroyed; the memory comes back, also after a name that is refused */
    const size_t before = pixels.used;
    CHECK(run(&tcl, "puts [dgx lut new &heat {0 0 255 0xff0000}]\ndgx vscreen copy $p &screen -lut &heat\n") && said("&heat\n") && pixels.used > before);
    CHECK(run(&tcl, "puts [catch {dgx lut new &heat {0 0}} e]:$e\n") && said("1:reference \"&heat\" already exists\n"));
    CHECK(run(&tcl, "dgx lut destroy &heat\n") && pixels.used == before);
    /* each group destroys what it made */
    CHECK(run(&tcl, "puts [catch {dgx vscreen destroy &font} e]:$e\n") && said("1:expected reference to screen but \"&font\" refers to font\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut destroy &font} e]:$e\n") && said("1:expected reference to lut but \"&font\" refers to font\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen destroy $l} e]\nputs [catch {dgx lut destroy $p} e]\n") && said("1\n1\n"));
    dgx_screen_destroy(&p);
    CHECK(!error[0]);
    done(&tcl);
    CHECK(pixels.used == 0);
}

/* the mask the example lends as &icon, made by make_more_pictures() */
static dgx_image_file_t mask_file;
static void             make_more_pictures(void);

/* a picture with a palette: its colors as a table, and drawn in those of another, its opacities as they are */
static void test_picture_lut(void)
{
    dgx_tcl_t        tcl;
    dgx_image_t      image;
    uint32_t         colors[256];
    uint8_t          alpha[256];
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(8192);
    make_pictures(), make_more_pictures();
    clear();
    CHECK(setup(&tcl, 8192));
    dgx_tcl_draw_memory(&pixels);
    CHECK(dgx_tcl_ref_add(&tcl, "&set", &dgx_tcl_image_picture_type, &set_file) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&mask", &dgx_tcl_image_picture_type, &mask_file) == DGX_TCL_OK);
    CHECK(dgx_image_file_image(&set_file, 2, &image) == ESP_OK && dgx_image_file_colors(&set_file, screen, colors, alpha) == ESP_OK);
    CHECK(set_file.first == 1 && set_file.colors == 2);
    /* the table has the colors of the palette, and black where it has none */
    char want[32];
    snprintf(want, sizeof want, "0 %u %u 0\n", (unsigned)on16((uint32_t)set_file.palette[0] << 16 | (uint32_t)set_file.palette[1] << 8 | set_file.palette[2]),
             (unsigned)on16((uint32_t)set_file.palette[4] << 16 | (uint32_t)set_file.palette[5] << 8 | set_file.palette[6]));
    CHECK(run(&tcl, "set l [dgx image lut &set]\nputs \"[dgx lut get $l 0] [dgx lut get $l 1] [dgx lut get $l 2] [dgx lut get $l 3]\"\n") && said(want));
    CHECK(pixels.used >= 512 && pixels.used <= 528);
    /* drawn through its own table it is the picture as it is */
    CHECK(run(&tcl, "dgx fill &screen 0x204060\ndgx image draw &screen 5 6 &set -index 2 -scale 3 -lut $l\n"));
    dgx_image_blit_t how = {.scale = 3, .colors = colors, .alpha = alpha};
    dgx_fill_rectangle(expect, 0, 0, 64, 48, rgb(expect, 0x204060));
    CHECK(dgx_image_blit(expect, 5, 6, &image, &how) == ESP_OK && same(screen, expect));
    /* one color changed, the value 0 as transparent as before */
    CHECK(run(&tcl, "dgx lut set $l 0 0xffffff\ndgx lut set $l 1 0xff0000\ndgx image draw &screen 5 26 &set -index 2 -scale 3 -lut $l\n"));
    colors[1] = rgb(expect, 0xff0000);
    CHECK(dgx_image_blit(expect, 5, 26, &image, &how) == ESP_OK && same(screen, expect));
    /* what has no palette */
    static const char no[] = "1:-lut gives the colors of a picture with a palette, not of a mask, a silhouette or a picture of colors\n";
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &mask -color 0 -lut $l} e]:$e\n") && said(no));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &set -silhouette -color 0 -lut $l} e]:$e\n") && said(no));
    CHECK(run(&tcl, "puts [catch {dgx image lut &mask} e]:$e\n") &&
          said("1:the file has no palette: a mask takes one color, and a picture of colors has its own\n"));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &set -lut &font} e]:$e\n") && said("1:expected reference to lut but \"&font\" refers to font\n"));
    CHECK(run(&tcl, "puts [catch {dgx image lut &font} e]:$e\n") && said("1:expected reference to picture but \"&font\" refers to font\n"));
    CHECK(run(&tcl, "unset l\n") && pixels.used == 0);
    CHECK(!error[0]);
    done(&tcl);
    dgx_tcl_draw_memory(NULL);
}

/* a quad with corners between pixels, soft, bilinear, through a table, without its zeros, on a paper; and of 8 bits */
static void test_quad_with(void)
{
    static uint8_t opaque[256];
    dgx_tcl_t      tcl;
    uint16_t       lut[256];
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(8192);
    memset(opaque, 255, sizeof opaque), opaque[0] = 0;
    dgx_lut_gradient(lut, 0, 256, 0x000005, 0x808080);
    clear();
    CHECK(setup(&tcl, 8192));
    dgx_tcl_draw_memory(&pixels);
    /* a card with corners cut away, of 8 bits, and one of 16 */
    CHECK(run(&tcl, "dgx fill &screen 0x204060\nset l [dgx lut new {0 0x000005 255 0x808080}]\n"
                    "set c [dgx vscreen new 20 16 -bits 8]\ndgx rect $c 0 0 20 16 0xc0c0c0 -fill -radius 4 -soft\ndgx rect $c 4 4 6 6 0x404040 -fill\n"
                    "set d [dgx vscreen new 20 16]\ndgx rect $d 3 3 14 10 0xff8000 -fill\n"
                    "dgx quad &screen {2.5 1.25 25 3 22.75 20.5 5 20} $c 0 0 20 16 -lut $l -transparent -soft -bilinear\n"));
    dgx_fill_rectangle(expect, 0, 0, 64, 48, rgb(expect, 0x204060));
    dgx_screen_t *c = dgx_vscreen_init(20, 16, 8, DgxScreenRGB), *d = dgx_vscreen_init(20, 16, 16, DgxScreenRGB);
    CHECK(c && d);
    const dgx_round_rectangle_t card = {.w = 320, .h = 256, .r = 64, .paint = {.color = rgb(c, 0xc0c0c0), .flags = DGX_PAINT_SOFT}};
    dgx_fill_round_rectangle_with(c, &card);
    dgx_fill_rectangle(c, 4, 4, 6, 6, rgb(c, 0x404040));
    dgx_fill_rectangle(d, 3, 3, 14, 10, rgb(d, 0xff8000));
    dgx_texture_quad_t q = {.x = {40, 400, 364, 80}, .y = {20, 48, 328, 320}, .texture = c, .tw = 20, .th = 16, .lut = lut, .alpha = opaque,
                            .flags = DGX_TEXTURE_SOFT | DGX_TEXTURE_BILINEAR};
    CHECK(dgx_draw_texture_quad_with(expect, &q) == ESP_OK);
    CHECK(same(screen, expect));
    /* a part of it, whole pixels, the table alone: the pixels of dgx vscreen copy */
    CHECK(run(&tcl, "dgx quad &screen {30 2 50 2 50 10 30 10} $c 0 8 20 8 -lut $l\n"));
    dgx_vscreen8_region_to_screen16(expect, 30, 2, c, 0, 8, 20, 8, lut, 0);
    CHECK(same(screen, expect));
    /* 16 bits on 16, the zeros left out, its soft edges mixed with a paper */
    CHECK(run(&tcl, "dgx quad &screen {30.5 20 55 22 52 40.75 28 38} $d -transparent -soft -paper 0xff0000\n"));
    q = (dgx_texture_quad_t){.x = {488, 880, 832, 448}, .y = {320, 352, 652, 608}, .texture = d, .tw = 20, .th = 16,
                             .paper = rgb(expect, 0xff0000), .flags = DGX_TEXTURE_SOFT | DGX_TEXTURE_KEY | DGX_TEXTURE_PAPER};
    CHECK(dgx_draw_texture_quad_with(expect, &q) == ESP_OK);
    CHECK(same(screen, expect));
    /* 8 bits on 8 mix as brightness */
    CHECK(run(&tcl, "set e [dgx vscreen new 30 30 -bits 8]\ndgx fill $e 0x202020\ndgx quad $e {2.5 1.25 25 3 22.75 20.5 5 20} $c -transparent -soft -bilinear\n"
                    "dgx vscreen copy $e &screen 0 0 -lut $l\n"));
    dgx_screen_t *e = dgx_vscreen_init(30, 30, 8, DgxScreenRGB);
    dgx_fill_rectangle(e, 0, 0, 30, 30, rgb(e, 0x202020));
    q = (dgx_texture_quad_t){.x = {40, 400, 364, 80}, .y = {20, 48, 328, 320}, .texture = c, .tw = 20, .th = 16, .alpha = opaque,
                             .flags = DGX_TEXTURE_SOFT | DGX_TEXTURE_BILINEAR | DGX_TEXTURE_INK};
    CHECK(dgx_draw_texture_quad_with(e, &q) == ESP_OK);
    dgx_vscreen8_to_screen16(expect, 0, 0, e, lut, 0);
    CHECK(same(screen, expect));
    /* errors */
    CHECK(run(&tcl, "puts [catch {dgx quad &screen {0 0 5 0 5 5 0 5} $c -soft} e]:$e\n") &&
          said("1:a texture of 8 bits on a screen of 16: these options take 16 on 16, 8 on 8, or 8 on 16 with -lut\n"));
    CHECK(run(&tcl, "puts [catch {dgx quad &screen {0 0 5 0 5 5 0 5} $d -lut $l} e]:$e\n") &&
          said("1:-lut puts a texture of 8 bits on a screen of 16, not one of 16 bits on one of 16\n"));
    CHECK(run(&tcl, "puts [catch {dgx quad &screen {0 0 5 5 5 0 0 5} $d -soft} e]:$e\n") &&
          said("1:bad texture: of another depth than the screen, a part outside it, or a quad that is not convex\n"));
    CHECK(run(&tcl, "puts [catch {dgx quad &screen {0 0 5 0 5 5 0 5} $d -soft -paper -2} e]:$e\n") &&
          said("1:bad color -2: must be 0xRRGGBB, from 0 to 0xffffff\n"));
    CHECK(run(&tcl, "puts [catch {dgx quad &screen {0 0 5 0 5 5} $d -soft} e]:$e\n") && said("1:bad points: must be 4, not 3\n"));
    CHECK(same(screen, expect) && !error[0]);
    dgx_screen_destroy(&c), dgx_screen_destroy(&d), dgx_screen_destroy(&e);
    done(&tcl);
    CHECK(pixels.used == 0);
}

/* a screen that does not give its pixels back, as a display behind a bus */
static void test_unreadable(void)
{
    dgx_tcl_t    tcl;
    dgx_screen_t panel = {.width = 10, .height = 10, .color_bits = 16, .screen_subtype = DgxPhysicalScreenWithBus, .get_pixel = NULL};
    CHECK(setup(&tcl, 0));
    CHECK(dgx_tcl_ref_add(&tcl, "&panel", &dgx_tcl_draw_screen_type, &panel) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {dgx pixel get &panel 1 1} e]:$e\n") &&
          said("1:the screen does not give its pixels back: a display behind a bus keeps them in the panel\n"));
    CHECK(!error[0]);
    done(&tcl);
}

/* ---- The compiler -------------------------------------------------------- */

/* the error of compiling a script with the descriptions given, "" when it compiles */
static const char *compiled(const dgxt_tcmd_t *with, const char *text)
{
    static dgxt_compile_error_t err;
    const dgxt_compile_opts_t   opts   = {.cmds = with};
    dgxt_source_t               src    = {"c.tcl", text, (uint32_t)strlen(text)};
    uint8_t                    *module = NULL;
    size_t                      size   = 0;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err)) return err.text;
    dgxt_free(&cmem, module, size);
    return "";
}

static bool refused(const dgxt_tcmd_t *with, const char *text, const char *error_text)
{
    const char *got = compiled(with, text);
    if (strcmp(got, error_text)) fprintf(stderr, "    compiling \"%s\": \"%s\", not \"%s\"\n", text, got, error_text);
    return !strcmp(got, error_text);
}

/* calls laid out by the descriptions at build time, and those refused there, with the words of the descriptions */
static void test_compile(void)
{
    CHECK(refused(&cmds, "dgx line &screen 0 0 1 1 0xffffff\ndgx rect &screen 0 0 4 4 0 -fill\ndgx text draw &screen 0 9 hi -bg 0 -font &f\n", ""));
    CHECK(refused(&cmds, "set s [dgx vscreen new 4 4 -bits 8]\ndgx vscreen copy $s &screen -transparent 5 6\ndgx pixel get $s 0 0\ndgx vscreen destroy $s\n", ""));
    CHECK(refused(&cmds, "dgx line &screen 0 0 1 1\n", "wrong # args: should be \"dgx line screen x0 y0 x1 y1 color ?-width value? ?-round? ?-soft? ?-opacity value? ?-paper value? ?-linear value? ?-radial value?\""));
    CHECK(refused(&cmds, "dgx fill &screen red\n", "expected integer but got \"red\""));
    CHECK(refused(&cmds, "dgx circle &screen 1 2 3 4 -fil\n", "bad option \"-fil\": must be -fill, -soft, -opacity, -paper, -linear, or -radial"));
    CHECK(refused(&cmds, "dgx circle &screen 1 2 3 4 5\n", "wrong # args: should be \"dgx circle screen x y radius color ?-fill? ?-soft? ?-opacity value? ?-paper value? ?-linear value? ?-radial value?\""));
    CHECK(refused(&cmds, "dgx text draw &screen 0 0 hi -font title\n", "expected reference to font but got \"title\""));
    /* the options are words of the script as they are: a flag from a variable is a value, here one too many */
    CHECK(refused(&cmds, "set f -fill\ndgx rect &screen 0 0 1 1 0 $f\n", "wrong # args: should be \"dgx rect screen x y width height color ?-fill? ?-radius value? ?-soft? ?-opacity value? ?-paper value? ?-linear value? ?-radial value?\""));
    CHECK(!strncmp(compiled(&cmds, "dgx arcs &screen\n"), "unknown or ambiguous subcommand \"arcs\": must be arc,", 52));
    CHECK(refused(&cmds, "dgx vscreen new 1 1 -bits many\n", "expected integer but got \"many\""));
    /* the words of a group, told apart at build time */
    CHECK(refused(&cmds, "set l [dgx lut new {0 0}]\ndgx lut get $l\n", "wrong # args: should be \"dgx lut get lut place\""));
    CHECK(refused(&cmds, "dgx lut\n", "wrong # args: should be \"dgx lut subcommand ?arg ...?\""));
    CHECK(refused(&cmds, "dgx chart plot &screen &c\n", "unknown or ambiguous subcommand \"plot\": must be at, axis, axissize, draw, hide, new, pie, place, push, redraw, scale, "
                                                         "series, or values"));
    /* a build without screens in memory knows no command of them */
    CHECK(refused(&draw_only, "dgx fill &screen 0\n", ""));
    CHECK(refused(&draw_only, "dgx vscreen new 4 4\n", "unknown or ambiguous subcommand \"vscreen\": must be arc, batch, bezier, circle, clip, ellipse, fill, flush, line, pixel, polygon, "
                                              "polyline, quad, rect, ring, scroll, sector, size, snapshot, text, texture, triangle, unclip, or wedge"));
}

/* ---- The script of examples/tcl_draw ------------------------------------ */

/* every pixel of a rectangle of the screen is the color, or none is */
static bool all_are(dgx_screen_t *s, int x, int y, int w, int h, uint32_t color, bool are)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if ((pixel(s, i, j) == color) != are) {
                fprintf(stderr, "    pixel %d,%d is 0x%06x\n", i, j, (unsigned)pixel(s, i, j));
                return false;
            }
    return true;
}

/* whether a rectangle of the screen holds a pixel of the color */
static bool has(dgx_screen_t *s, int x, int y, int w, int h, uint32_t color)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (pixel(s, i, j) == color) return true;
    return false;
}

/*
 * draw.tcl with the memory and the stack its program gives it, on a screen
 * of 320x240 of 16 bits, a font of DGX lent for both of its own: the
 * picture and the gauge, then a ball that stays in its box, frame by frame, for ten
 * seconds, whose frames the log counts.
 */
static void test_example(void)
{
    static char            text[8192];
    size_t                 n;
    dgx_tcl_memory_t       little = DGX_TCL_MEMORY_HEAP(16 * 1024);
    dgx_tcl_memory_t       pixels = DGX_TCL_MEMORY_HEAP(8 * 1024);
    int32_t                heap_kb = 175;
    const dgx_tcl_config_t config = {.memory = &little, .stack_cells = 128, .uptime_us = uptime, .output = put_out, .error = put_error};
    dgxt_compile_error_t   err;
    dgx_tcl_t              tcl;
    dgx_screen_t          *cyd = dgx_vscreen_init(320, 240, 16, DgxScreenRGB);
    read_file("../../examples/tcl_draw/main/draw.tcl", text, sizeof text, &n);
    out[0] = error[0] = 0;
    now_ms            = 0;
    dgx_tcl_draw_memory(&pixels);
    CHECK(cyd && dgx_tcl_init(&tcl, &config) == DGX_TCL_OK && dgx_tcl_add_commands(&tcl, &dgx_tcl_draw_commands, NULL) == DGX_TCL_OK &&
          dgx_tcl_add_commands(&tcl, &dgx_tcl_vscreen_commands, NULL) == DGX_TCL_OK &&
          dgx_tcl_add_commands(&tcl, &dgx_tcl_image_commands, NULL) == DGX_TCL_OK);
    make_more_pictures();
    CHECK(dgx_tcl_ref_add(&tcl, "&icon", &dgx_tcl_image_picture_type, &mask_file) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, cyd) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&title", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&font", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK &&
          dgx_tcl_link_int(&tcl, "heap_kb", &heap_kb) == DGX_TCL_OK);
    CHECK(start_with(&tcl, &cmds, "draw.tcl", text, &err));
    CHECK(dgx_tcl_step(&tcl, 0, 1000000) == 40);
    CHECK(said("tcl_draw: the picture drawn in 0 ms\n"));
    /* the frame of the screen, the paper, the shapes, a pixel of the square, the texts, the frame of the box */
    const uint32_t paper = on16(0x0a1430), edge = on16(0x2850a0), ball = on16(0xff7828);
    CHECK(pixel(cyd, 5, 60) == paper && pixel(cyd, 300, 200) == paper);
    CHECK(all_are(cyd, 0, 0, 320, 1, edge, true) && all_are(cyd, 0, 239, 320, 1, edge, true));
    CHECK(all_are(cyd, 0, 0, 1, 240, edge, true) && all_are(cyd, 319, 0, 1, 240, edge, true));
    CHECK(pixel(cyd, 40, 90) == on16(0xe04848) && pixel(cyd, 10, 66) == 0xffffff && pixel(cyd, 122, 90) == on16(0x48c060));
    CHECK(pixel(cyd, 122 + 24, 90) == 0xffffff && pixel(cyd, 196, 112) != paper);
    CHECK(pixel(cyd, 256 + 10, 70 + 20) == on16(60 << 16 | 120 << 8 | 0x60));
    CHECK(has(cyd, 10, 22, 120, 9, on16(0xffc828)) && has(cyd, 10, 44, 80, 9, on16(0xa0a8c0)) && has(cyd, 28, 124, 40, 9, on16(0xa0a8c0)));
    /* the icon beside the line of the heap: a mask in yellow, its edges mixed with the paper */
    CHECK(pixel(cyd, 200 + 4, 32 + 2) != paper && pixel(cyd, 200 + 6, 32) == paper);
    CHECK(all_are(cyd, 8, 140, 304, 1, edge, true) && all_are(cyd, 8, 231, 304, 1, edge, true));
    CHECK(all_are(cyd, 8, 140, 1, 92, edge, true) && all_are(cyd, 311, 140, 1, 92, edge, true));
    CHECK(!has(cyd, 9, 141, 302, 90, ball));
    /* the gauge: its gray ring, and the blue part the ball 30 pixels into the box gives it */
    CHECK(has(cyd, 256, 8, 56, 56, on16(0x303848)) && has(cyd, 256, 8, 56, 56, on16(0x40c0ff)) && has(cyd, 256, 8, 56, 56, on16(0xff4040)));
    /* the ball, frame by frame: always inside the box, nothing else of the screen changed */
    dgx_screen_t *before = dgx_vscreen_clone(cyd);
    CHECK(before != NULL);
    for (now_ms = 40; now_ms <= 10000; now_ms += 40) {
        CHECK(dgx_tcl_step(&tcl, now_ms, 1000000) == 40);
        if (now_ms % 1000 && now_ms != 40) continue;
        CHECK(has(cyd, 9, 141, 302, 90, ball));
    }
    for (int row = 141; row <= 230; row++)
        memcpy(((dgx_vscreen_t *)before)->v_array + (row * 320 + 9) * 2, ((dgx_vscreen_t *)cyd)->v_array + (row * 320 + 9) * 2, 302 * 2);
    for (int row = 8; row < 64; row++)
        memcpy(((dgx_vscreen_t *)before)->v_array + (row * 320 + 256) * 2, ((dgx_vscreen_t *)cyd)->v_array + (row * 320 + 256) * 2, 56 * 2);
    CHECK(same(cyd, before));
    CHECK(said("tcl_draw: 250 frames in 10000 ms\n") && !error[0]);
    CHECK(pixels.used == 28 * 28 * 2 + 56 * 56 * 2 && little.peak < little.limit);
    dgx_screen_destroy(&before);
    dgx_tcl_deinit(&tcl);
    free_modules();
    CHECK(little.used == 0 && pixels.used == 0);
    dgx_screen_destroy(&cyd);
    dgx_tcl_draw_memory(NULL);
}

/* ---- Drawing pictures of files ----------------------------------------------- */

/* the screens under the picture: one gray, so that soft edges mix with something */
static void gray(dgx_screen_t *a, dgx_screen_t *b)
{
    dgx_fill_rectangle(a, 0, 0, a->width, a->height, rgb(a, 0x404040));
    dgx_fill_rectangle(b, 0, 0, b->width, b->height, rgb(b, 0x404040));
}

/* what dgx image draw draws, made by the calls of DGX: the colors of an indexed file from its palette unless the picture
   is drawn in one color */
static void blit(dgx_screen_t *s, int x, int y, const dgx_image_file_t *f, unsigned index, dgx_image_blit_t how)
{
    static uint32_t colors[256];
    static uint8_t  alpha[256];
    dgx_image_t     image;
    CHECK(dgx_image_file_image(f, index, &image) == ESP_OK);
    if (f->kind == DGX_IMAGE_FILE_INDEXED && !(how.flags & DGX_IMAGE_SILHOUETTE)) {
        CHECK(dgx_image_file_colors(f, s, colors, alpha) == ESP_OK);
        how.colors = colors, how.alpha = alpha;
    }
    CHECK(dgx_image_blit(s, x, y, &image, &how) == ESP_OK);
}

static uint32_t         soft_words[1024], mask_words[1024], one_words[1024], deep_words[1024];
static dgx_image_file_t soft_file, mask_file, one_file, deep_file;

/* an indexed file whose value 1 is half opaque, a mask of 8 bits, a picture of 1 bit, a picture of 16 bits with a
   plane of opacity */
static void make_more_pictures(void)
{
    static bool made;
    if (made) return;
    made = true;
    static const dgxi_spec_t soft = {.bits = 4, .kind = DGX_IMAGE_FILE_INDEXED, .count = 1, .w = {6}, .h = {4}, .colors = 2};
    static const dgxi_spec_t mask = {.bits = 8, .kind = DGX_IMAGE_FILE_MASK, .count = 1, .w = {5}, .h = {3}, .colors = 1};
    static const dgxi_spec_t one  = {.bits = 1, .kind = DGX_IMAGE_FILE_INDEXED, .count = 1, .w = {9}, .h = {3}, .colors = 2};
    static const dgxi_spec_t deep = {.bits = 16, .kind = DGX_IMAGE_FILE_PIXELS, .count = 1, .w = {4}, .h = {3}, .plane = true};
    uint8_t *b = (uint8_t *)soft_words;
    const uint32_t n = dgxi_make(&soft, b);
    b[dgxi_up4(64 + 16) + 4 + 3] = 128; /* the opacity of the second entry of the palette */
    CHECK(dgx_image_file_open(b, n, &soft_file) == ESP_OK);
    b = (uint8_t *)mask_words;
    CHECK(dgx_image_file_open(b, dgxi_make(&mask, b), &mask_file) == ESP_OK);
    b = (uint8_t *)one_words;
    CHECK(dgx_image_file_open(b, dgxi_make(&one, b), &one_file) == ESP_OK);
    b = (uint8_t *)deep_words;
    CHECK(dgx_image_file_open(b, dgxi_make(&deep, b), &deep_file) == ESP_OK);
}

/* each way dgx image draw draws, against dgx_image_blit() with the same options */
static void test_picture_draw(void)
{
    dgx_tcl_t tcl;
    make_pictures();
    make_more_pictures();
    CHECK(setup(&tcl, 0));
    CHECK(dgx_tcl_ref_add(&tcl, "&set", &dgx_tcl_image_picture_type, &set_file) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&soft", &dgx_tcl_image_picture_type, &soft_file) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&mask", &dgx_tcl_image_picture_type, &mask_file) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&one", &dgx_tcl_image_picture_type, &one_file) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&deep", &dgx_tcl_image_picture_type, &deep_file) == DGX_TCL_OK);
    const uint32_t paper = rgb(expect, 0x102030), orange = rgb(expect, 0xff8000);
    static const struct {
        const char             *script;
        const dgx_image_file_t *file;
        unsigned                index;
        dgx_image_blit_t        how;
    } cases[] = {
        {"dgx image draw &screen 5 5 &set", &set_file, 0, {0}},
        {"dgx image draw &screen 5 5 &set -bg 0x102030", &set_file, 0, {.flags = DGX_IMAGE_OPAQUE, .bg = 1}},
        {"dgx image draw &screen 5 5 &soft -soft", &soft_file, 0, {.flags = DGX_IMAGE_SOFT}},
        {"dgx image draw &screen 5 5 &soft -paper 0x102030", &soft_file, 0, {.flags = DGX_IMAGE_SOFT | DGX_IMAGE_BG, .bg = 1}},
        {"dgx image draw &screen 5 5 &set -scale 3", &set_file, 0, {.scale = 3}},
        {"dgx image draw &screen 20 20 &set -turn 90", &set_file, 0, {.orientation = DgxOutputRotate90CW}},
        {"dgx image draw &screen 20 20 &set -turn 270", &set_file, 0, {.orientation = DgxOutputRotate90CCW}},
        {"dgx image draw &screen 20 20 &set -turn mirrorx", &set_file, 0, {.orientation = DgxOutputMirrorX}},
        {"dgx image draw &screen 5 5 &set -index 2", &set_file, 2, {0}},
        {"dgx image draw &screen 5 5 &mask -color 0xff8000", &mask_file, 0, {.flags = DGX_IMAGE_SILHOUETTE, .color = 2}},
        {"dgx image draw &screen 5 5 &mask -color 0xff8000 -soft", &mask_file, 0, {.flags = DGX_IMAGE_SILHOUETTE | DGX_IMAGE_SOFT, .color = 2}},
        {"dgx image draw &screen 5 5 &one -silhouette -color 0xff8000", &one_file, 0, {.flags = DGX_IMAGE_SILHOUETTE, .color = 2}},
        {"dgx image draw &screen 5 5 &deep -soft", &deep_file, 0, {.flags = DGX_IMAGE_SOFT}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        char             text[128];
        dgx_image_blit_t how = cases[i].how;
        int              x = 5, y = 5;
        if (strstr(cases[i].script, " 20 20 ")) x = y = 20;
        if (how.bg == 1) how.bg = paper;
        if (how.color == 2) how.color = orange;
        gray(screen, expect);
        snprintf(text, sizeof text, "%s\n", cases[i].script);
        CHECK(run(&tcl, text));
        blit(expect, x, y, cases[i].file, cases[i].index, how);
        const bool ok = same(screen, expect);
        if (!ok) fprintf(stderr, "    %s\n", cases[i].script);
        CHECK(ok);
    }
    /* on a screen of 8 bits the colors of the palette are made colors of that screen */
    dgx_screen_t *a = dgx_vscreen_init(16, 16, 8, DgxScreenRGB), *b = dgx_vscreen_init(16, 16, 8, DgxScreenRGB);
    CHECK(a && b && dgx_tcl_ref_add(&tcl, "&eight", &dgx_tcl_draw_screen_type, a) == DGX_TCL_OK);
    gray(a, b);
    CHECK(run(&tcl, "dgx image draw &eight 2 2 &set\n"));
    blit(b, 2, 2, &set_file, 0, (dgx_image_blit_t){0});
    CHECK(same(a, b));
    CHECK(run(&tcl, "dgx image draw &eight 2 2 &mask -color 0xff8000 -soft\n"));
    blit(b, 2, 2, &mask_file, 0, (dgx_image_blit_t){.flags = DGX_IMAGE_SILHOUETTE | DGX_IMAGE_SOFT, .color = rgb(b, 0xff8000)});
    CHECK(same(a, b));
    CHECK(run(&tcl, "dgx image draw &eight 2 2 &one -silhouette -color 0x00ff00 -bg 0x102030\n"));
    blit(b, 2, 2, &one_file, 0,
         (dgx_image_blit_t){.flags = DGX_IMAGE_SILHOUETTE | DGX_IMAGE_OPAQUE, .color = rgb(b, 0x00ff00), .bg = rgb(b, 0x102030)});
    CHECK(same(a, b));
    /* on a screen of 1 bit, a color is lit or dark: a silhouette goes there, and a picture of a palette as well */
    dgx_screen_t *c = dgx_vscreen_init(16, 16, 1, DgxScreenRGB), *d = dgx_vscreen_init(16, 16, 1, DgxScreenRGB);
    CHECK(c && d && dgx_tcl_ref_add(&tcl, "&mono", &dgx_tcl_draw_screen_type, c) == DGX_TCL_OK);
    CHECK(run(&tcl, "dgx image draw &mono 1 1 &one -silhouette -color 0xffffff\n"));
    blit(d, 1, 1, &one_file, 0, (dgx_image_blit_t){.flags = DGX_IMAGE_SILHOUETTE, .color = rgb(d, 0xffffff)});
    CHECK(same(c, d));
    CHECK(run(&tcl, "dgx image draw &mono 4 4 &set -bg 0\n"));
    blit(d, 4, 4, &set_file, 0, (dgx_image_blit_t){.flags = DGX_IMAGE_OPAQUE, .bg = rgb(d, 0)});
    CHECK(same(c, d));
    /* the errors */
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &set -index 3} e]:$e\n") && said("1:no picture 3: the file holds 3, from 0\n"));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &mask} e]:$e\n") && said("1:a mask is drawn in one color: give -color\n"));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &one -silhouette} e]:$e\n") && said("1:a silhouette is drawn in one color: give -color\n"));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &deep -color 0xff0000} e]:$e\n") &&
          said("1:-color is the color of a mask or of a silhouette\n"));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &set -scale 0} e]:$e\n") && said("1:bad scale 0: must be from 1 to 255\n"));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &deep -silhouette -color 0xff0000} e]:$e\n") &&
          said("1:-silhouette is for a picture of 1, 4 or 8 bits, which holds values, not colors\n"));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &set -bg 0 -paper 0} e]:$e\n") && said("1:-bg and -paper exclude each other\n"));
    CHECK(run(&tcl, "puts [catch {dgx image draw &screen 0 0 &set -bg 0x1000000} e]:$e\n") &&
          said("1:bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff\n"));
    done(&tcl);
    dgx_screen_destroy(&a);
    dgx_screen_destroy(&b);
    dgx_screen_destroy(&c);
    dgx_screen_destroy(&d);
}

/* ---- Charts ------------------------------------------------------------------ */

/* a chart a script makes, its series and their values, drawn whole as the same chart made in C draws */
static void test_chart_make(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t draws = DGX_TCL_MEMORY_HEAP(0);
    clear();
    CHECK(setup(&tcl, 0));
    CHECK(run(&tcl, "puts [catch {dgx chart new 10 10 40 20 8} e]:$e\n") && said("1:no memory for charts: the program gives it by dgx_tcl_draw_memory()\n"));
    dgx_tcl_draw_memory(&draws);
    CHECK(run(&tcl, "set c [dgx chart new 10 10 40 20 8 -paper 0x102030 -grid 0x404040]\n"
                    "puts [dgx chart series $c curve 0xff8000]\n"
                    "puts [dgx chart series $c bars 0x4080ff -right]\n"
                    "dgx chart values $c 0 {1 5 3 {} 7 2 6 4}\n"
                    "dgx chart values $c 1 {10 20 30 40 50 60 70 80}\n"
                    "dgx chart draw &screen $c\n") &&
          said("0\n1\n"));
    int32_t            a[8] = {1, 5, 3, DGX_CHART_GAP, 7, 2, 6, 4}, b[8] = {10, 20, 30, 40, 50, 60, 70, 80};
    dgx_chart_series_t two[2] = {{.values = a, .kind = DGX_CHART_CURVE, .paint = {.color = rgb(expect, 0xff8000)}},
                                 {.values = b, .kind = DGX_CHART_BARS, .flags = DGX_CHART_RIGHT, .paint = {.color = rgb(expect, 0x4080ff)}}};
    dgx_chart_t        c      = {.x            = 10,
                                 .y            = 10,
                                 .w            = 40,
                                 .h            = 20,
                                 .series       = two,
                                 .series_count = 2,
                                 .count        = 8,
                                 .paper        = rgb(expect, 0x102030),
                                 .grid         = rgb(expect, 0x404040),
                                 .flags        = DGX_CHART_GRID};
    CHECK(dgx_chart_draw(expect, &c) == ESP_OK);
    CHECK(same(screen, expect));
    /* a series hidden, a line of a width with soft edges and an area under it, a scale the chart is given */
    clear();
    CHECK(run(&tcl, "set d [dgx chart new 4 4 50 30 8 -min 0 -max 100]\n"
                    "dgx chart series $d line 0xffffff -width 2.5 -soft -area 0x203040\n"
                    "dgx chart series $d bars 0xff0000\n"
                    "dgx chart values $d 0 {10 90 40 60 20 80 30 70}\n"
                    "dgx chart values $d 1 {5 5 5 5 5 5 5 5}\n"
                    "dgx chart hide $d 1 yes\n"
                    "dgx chart draw &screen $d\n"));
    int32_t            l[8] = {10, 90, 40, 60, 20, 80, 30, 70}, h[8] = {5, 5, 5, 5, 5, 5, 5, 5};
    dgx_chart_series_t more[2] = {{.values = l,
                                   .kind   = DGX_CHART_LINE,
                                   .width  = 40,
                                   .flags  = DGX_CHART_AREA,
                                   .paint  = {.color = rgb(expect, 0xffffff), .flags = DGX_PAINT_SOFT},
                                   .area   = {.color = rgb(expect, 0x203040)}},
                                  {.values = h, .kind = DGX_CHART_BARS, .flags = DGX_CHART_HIDDEN, .paint = {.color = rgb(expect, 0xff0000)}}};
    dgx_chart_t        d       = {.x = 4, .y = 4, .w = 50, .h = 30, .series = more, .series_count = 2, .count = 8, .min = {0}, .max = {100}};
    CHECK(dgx_chart_draw(expect, &d) == ESP_OK);
    CHECK(same(screen, expect));
    /* the errors */
    CHECK(run(&tcl, "puts [catch {dgx chart new 0 0 4 4 0} e]:$e\n") && said("1:bad count 0: a chart has at least one place\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart new 0 0 2 4 40} e]:$e\n") && said("1:40 values do not fit 2 pixels: at most 16 a pixel\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart new 0 0 0 4 4} e]:$e\n") && said("1:bad field 0x4: each side must be from 1 to 32767\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart values $c 0 {1 2 3}} e]:$e\n") && said("1:3 values to a chart of 8 places\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart values $c 2 {1 2 3 4 5 6 7 8}} e]:$e\n") && said("1:no series 2: the chart has 2, from 0\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart values $c 0 {1 2 3 4 5 6 7 x}} e]:$e\n") && said("1:expected integer but got \"x\"\n"));
    CHECK(run(&tcl, "set e [dgx chart new 0 0 40 20 4]\nfor {set i 0} {$i < 8} {incr i} {dgx chart series $e line 0}\n"
                    "puts [catch {dgx chart series $e line 0} m]:$m\n") &&
          said("1:a chart has at most 8 series\n"));
    done(&tcl);
    dgx_tcl_draw_memory(NULL);
    CHECK(draws.used == 0);
}

/* new values pushed in shift and sweep modes, and places drawn again, as the same calls of DGX draw them */
static void test_chart_push(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t draws = DGX_TCL_MEMORY_HEAP(0);
    char             text[160], want[64];
    clear();
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&draws);
    for (int mode = 0; mode < 2; ++mode) {
        int32_t            a[8], b[8];
        dgx_chart_series_t two[2] = {{.values = a, .kind = DGX_CHART_LINE, .paint = {.color = rgb(expect, 0xffffff)}},
                                     {.values = b, .kind = DGX_CHART_BARS, .flags = DGX_CHART_RIGHT, .paint = {.color = rgb(expect, 0xff0000)}}};
        dgx_chart_t        c      = {.x            = 2,
                                     .y            = 2 + 24 * mode,
                                     .w            = 40,
                                     .h            = 20,
                                     .series       = two,
                                     .series_count = 2,
                                     .count        = 8,
                                     .paper        = rgb(expect, 0x102030),
                                     .grid         = rgb(expect, 0x404040),
                                     .grid_x       = 2,
                                     .flags        = DGX_CHART_GRID,
                                     .mode         = mode ? DGX_CHART_SWEEP : DGX_CHART_SHIFT};
        for (int i = 0; i < 8; ++i) a[i] = b[i] = DGX_CHART_GAP;
        snprintf(text, sizeof text, "set c [dgx chart new 2 %d 40 20 8 -paper 0x102030 -grid 0x404040 -gridx 2%s]\n"
                 "dgx chart series $c line 0xffffff\ndgx chart series $c bars 0xff0000 -right\n", 2 + 24 * mode, mode ? " -sweep" : "");
        CHECK(run(&tcl, text));
        for (int i = 0; i < 20; ++i) {
            const int32_t v[2] = {(i * 7) % 11 + (i > 12 ? 40 : 0), i % 3 ? i * 5 : DGX_CHART_GAP};
            bool          whole;
            snprintf(text, sizeof text, "puts [dgx chart push &screen $c %d %s]\n", (int)v[0], i % 3 ? "" : "{}");
            if (i % 3) snprintf(text, sizeof text, "puts [dgx chart push &screen $c %d %d]\n", (int)v[0], (int)v[1]);
            CHECK(run(&tcl, text));
            CHECK(dgx_chart_push(expect, &c, v, &whole) == ESP_OK);
            snprintf(want, sizeof want, "%d\n", whole ? 1 : 0);
            const bool ok = said(want) && same(screen, expect);
            if (!ok) fprintf(stderr, "    mode %d, push %d\n", mode, i);
            CHECK(ok);
        }
        /* places drawn again after their values have changed */
        CHECK(run(&tcl, "dgx chart values $c 0 {1 2 3 4 5 6 7 8}\nputs [dgx chart redraw &screen $c 2 3]\n"));
        for (int i = 0; i < 8; ++i) a[(c.first + i) % 8] = i + 1;
        bool whole;
        CHECK(dgx_chart_redraw(expect, &c, 2, 3, &whole) == ESP_OK);
        snprintf(want, sizeof want, "%d\n", whole ? 1 : 0);
        CHECK(said(want) && same(screen, expect));
    }
    CHECK(run(&tcl, "puts [catch {dgx chart push &screen $c 1} e]:$e\n") && said("1:1 values to a chart of 2 series\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart redraw &screen $c 6 5} e]:$e\n") && said("1:bad places from 6, 5 of them: the chart has 8, from 0\n"));
    done(&tcl);
    dgx_tcl_draw_memory(NULL);
    CHECK(draws.used == 0);
}

/* the labels of a bottom axis the test gives, by the place counted with the values */
static void abc_label(const dgx_chart_t *chart, int place, char *buf, int size, void *user_data)
{
    static const char *const names[] = {"a", "bb", "c"};
    (void)user_data;
    snprintf(buf, (size_t)size, "%s", names[(chart->shifted + (uint32_t)place) % 3]);
}

/* axes drawn and remembered, and drawn again by the chart when it is drawn whole or its values move */
static void test_chart_axes(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t draws = DGX_TCL_MEMORY_HEAP(0);
    char             text[128];
    clear();
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&draws);
    int32_t            a[6];
    dgx_chart_series_t one = {.values = a, .kind = DGX_CHART_LINE, .paint = {.color = rgb(expect, 0xffffff)}};
    dgx_chart_t c = {.x = 20, .y = 4, .w = 36, .h = 26, .series = &one, .series_count = 1, .count = 6, .paper = rgb(expect, 0x102030)};
    for (int i = 0; i < 6; ++i) a[i] = DGX_CHART_GAP;
    const dgx_font_context_t left_text = {.scr = expect, .font = &GLCD5x7, .color = rgb(expect, 0xc0c0c0), .bg = rgb(expect, 0), .flags = DGX_FONT_BG};
    const dgx_font_context_t low_text  = {.scr = expect, .font = &GLCD5x7, .color = rgb(expect, 0xffff00)};
    const dgx_chart_axis_t   left      = {.side     = DGX_CHART_AXIS_LEFT,
                                          .flags    = DGX_CHART_AXIS_LINE | DGX_CHART_AXIS_PAPER,
                                          .color    = rgb(expect, 0xc0c0c0),
                                          .paper    = rgb(expect, 0),
                                          .tick     = 3,
                                          .gap      = 1,
                                          .text     = &left_text,
                                          .decimals = 1,
                                          .unit     = "c"};
    const dgx_chart_axis_t   low = {.side = DGX_CHART_AXIS_BOTTOM, .color = rgb(expect, 0xffff00), .tick = 2, .gap = 1, .text = &low_text,
                                    .every = 2, .label = abc_label};
    CHECK(run(&tcl, "set c [dgx chart new 20 4 36 26 6 -paper 0x102030]\ndgx chart series $c line 0xffffff\n"
                    "dgx chart axis &screen $c left -color 0xc0c0c0 -line -paper 0 -tick 3 -gap 1 -decimals 1 -unit c\n"
                    "dgx chart axis &screen $c bottom -color 0xffff00 -tick 2 -gap 1 -every 2 -labels {a bb c}\n"));
    CHECK(dgx_chart_axis_draw(expect, &c, &left) == ESP_OK && dgx_chart_axis_draw(expect, &c, &low) == ESP_OK);
    CHECK(same(screen, expect));
    /* pushes: the chart drawn whole draws both axes again, a push that moves the values the bottom one */
    for (int i = 0; i < 14; ++i) {
        const int32_t v = i < 8 ? i * 3 : 100 + i * 40;
        bool          whole;
        snprintf(text, sizeof text, "dgx chart push &screen $c %d\n", (int)v);
        CHECK(run(&tcl, text));
        CHECK(dgx_chart_push(expect, &c, &v, &whole) == ESP_OK);
        if (whole) CHECK(dgx_chart_axis_draw(expect, &c, &left) == ESP_OK);
        CHECK(dgx_chart_axis_draw(expect, &c, &low) == ESP_OK);
        const bool ok = same(screen, expect);
        if (!ok) fprintf(stderr, "    push %d\n", i);
        CHECK(ok);
    }
    /* dgx chart draw draws the chart whole, and its axes with it */
    clear();
    CHECK(run(&tcl, "dgx chart draw &screen $c\n"));
    CHECK(dgx_chart_draw(expect, &c) == ESP_OK && dgx_chart_axis_draw(expect, &c, &left) == ESP_OK &&
          dgx_chart_axis_draw(expect, &c, &low) == ESP_OK);
    CHECK(same(screen, expect));
    /* how far an axis reaches out of the field */
    snprintf(text, sizeof text, "%d %d\n", dgx_chart_axis_size(&c, &left), dgx_chart_axis_size(&c, &low));
    CHECK(run(&tcl, "puts \"[dgx chart axissize $c left -line -tick 3 -gap 1 -decimals 1 -unit c] [dgx chart axissize $c bottom -tick 2 -gap 1]\"\n") &&
          said(text));
    CHECK(run(&tcl, "puts [catch {dgx chart axis &screen $c left -decimals 10} e]:$e\n") && said("1:bad decimals 10: must be from 0 to 9\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart axis &screen $c left -font &screen} e]:$e\n") &&
          said("1:expected reference to font but \"&screen\" refers to screen\n"));
    done(&tcl);
    dgx_tcl_draw_memory(NULL);
    CHECK(draws.used == 0);
}

/* scales, places and points of a chart, pies, and a chart the program lends, against the calls of DGX */
static void test_chart_more(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t draws = DGX_TCL_MEMORY_HEAP(0);
    char             want[256];
    clear();
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&draws);
    int32_t            v[8] = {3, 9, 4, 12, 7, 1, 8, 5};
    dgx_chart_series_t one  = {.values = v, .kind = DGX_CHART_LINE};
    dgx_chart_t        c    = {.x = 10, .y = 10, .w = 40, .h = 20, .series = &one, .series_count = 1, .count = 8};
    dgx_chart_scale_t  sc;
    dgx_chart_scale(&c, DGX_CHART_LEFT_SCALE, &sc);
    snprintf(want, sizeof want, "%d %d %d\n%d\n%.4f\n%.4f %.4f\n", (int)sc.min, (int)sc.max, (int)sc.step, dgx_chart_place_at(&c, 30),
             (dgx_chart_x_of(&c, 3) - 8) / 16.0, (dgx_chart_x_of(&c, 3) - 8) / 16.0, (dgx_chart_y_of(&sc, &c, 12) - 8) / 16.0);
    CHECK(run(&tcl, "set c [dgx chart new 10 10 40 20 8]\ndgx chart series $c line 0xffffff\ndgx chart values $c 0 {3 9 4 12 7 1 8 5}\n"
                    "puts [dgx chart scale $c left]\nputs [dgx chart place $c 30]\nputs [format %.4f [dgx chart at $c 3]]\n"
                    "puts [format {%.4f %.4f} {*}[dgx chart at $c 3 left 12]]\n") &&
          said(want));
    CHECK(run(&tcl, "puts [catch {dgx chart at $c 8} e]:$e\n") && said("1:no place 8: the chart has 8, from 0\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart at $c 1 left} e]:$e\n") &&
          said("1:wrong # args: should be \"dgx chart at chart place ?left|right value?\"\n"));
    /* a pie: a slice for every value, by its share of their sum */
    CHECK(run(&tcl, "dgx chart pie &screen 30 24 5 15 {3 1 2} {0xff0000 0x00ff00 0x0000ff} -turn 30 -gap 1 -soft\n"));
    const dgx_paint_t     paints[3] = {{.color = rgb(expect, 0xff0000), .flags = DGX_PAINT_SOFT},
                                       {.color = rgb(expect, 0x00ff00), .flags = DGX_PAINT_SOFT},
                                       {.color = rgb(expect, 0x0000ff), .flags = DGX_PAINT_SOFT}};
    const int32_t         slices[3] = {3, 1, 2};
    const dgx_chart_pie_t pie       = {
              .x = 30 * 16 + 8, .y = 24 * 16 + 8, .r_inner = 5 * 16 - 8, .r_outer = 15 * 16 + 8, .values = slices, .count = 3, .paints = paints, .turn = 30, .gap = 16};
    CHECK(dgx_chart_pie_draw(expect, &pie) == ESP_OK);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "puts [catch {dgx chart pie &screen 30 24 0 15 {1 2} {0xff0000}} e]:$e\n") && said("1:2 values and 1 colors: a color for every value\n"));
    /* a chart the program lends: its own series and values, pushed and drawn as the same calls of C */
    clear();
    int32_t            lv[6], tv[6];
    dgx_chart_series_t ls = {.values = lv, .kind = DGX_CHART_BARS, .paint = {.color = rgb(expect, 0x40c040)}};
    dgx_chart_series_t ts = {.values = tv, .kind = DGX_CHART_BARS, .paint = {.color = rgb(expect, 0x40c040)}};
    dgx_chart_t        lc = {.x = 4, .y = 4, .w = 30, .h = 20, .series = &ls, .series_count = 1, .count = 6, .paper = rgb(expect, 0x101010)};
    dgx_chart_t        tc = lc;
    tc.series             = &ts;
    for (int i = 0; i < 6; ++i) lv[i] = tv[i] = DGX_CHART_GAP;
    CHECK(dgx_tcl_ref_add(&tcl, "&lent", &dgx_tcl_chart_type, &lc) == DGX_TCL_OK);
    for (int i = 0; i < 9; ++i) {
        const int32_t x = i * 4 + 1;
        char          text[64];
        snprintf(text, sizeof text, "dgx chart push &screen &lent %d\n", (int)x);
        CHECK(run(&tcl, text));
        CHECK(dgx_chart_push(expect, &tc, &x, NULL) == ESP_OK);
        CHECK(same(screen, expect));
    }
    CHECK(run(&tcl, "puts [catch {dgx chart series &lent line 0} e]:$e\n") && said("1:the program set up this chart: its series are its own\n"));
    /* values and hiding go to the program's own series */
    CHECK(run(&tcl, "dgx chart values &lent 0 {1 2 3 4 5 6}\ndgx chart hide &lent 0 yes\n"));
    for (int i = 0; i < 6; ++i) CHECK(lv[(lc.first + i) % 6] == i + 1);
    CHECK(ls.flags & DGX_CHART_HIDDEN);
    CHECK(run(&tcl, "puts [catch {dgx chart draw &screen &font} e]:$e\n") && said("1:expected reference to chart but \"&font\" refers to font\n"));
    done(&tcl);
    dgx_tcl_draw_memory(NULL);
    CHECK(draws.used == 0);
}

/* the script of examples/tcl_chart on a screen of the size of the CYD: a chart pushed a value a second, its axes and a ring */
static void test_chart_example(void)
{
    static char            text[8192];
    size_t                 n;
    dgx_tcl_memory_t       little  = DGX_TCL_MEMORY_HEAP(16 * 1024);
    dgx_tcl_memory_t       drawing = DGX_TCL_MEMORY_HEAP(4 * 1024);
    const dgx_tcl_config_t config  = {.memory = &little, .stack_cells = 128, .uptime_us = uptime, .output = put_out, .error = put_error};
    dgxt_compile_error_t   err;
    dgx_tcl_t              tcl;
    dgx_screen_t          *cyd = dgx_vscreen_init(320, 240, 16, DgxScreenRGB);
    read_file("../../examples/tcl_chart/main/chart.tcl", text, sizeof text, &n);
    out[0] = error[0] = 0;
    now_ms            = 0;
    dgx_tcl_draw_memory(&drawing);
    CHECK(cyd && dgx_tcl_init(&tcl, &config) == DGX_TCL_OK && dgx_tcl_add_commands(&tcl, &dgx_tcl_draw_commands, NULL) == DGX_TCL_OK &&
          dgx_tcl_add_commands(&tcl, &dgx_tcl_charts_commands, NULL) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, cyd) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&font", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK);
    CHECK(start_with(&tcl, &cmds, "chart.tcl", text, &err));
    CHECK(dgx_tcl_step(&tcl, 0, 1000000) == 1000);
    const uint32_t paper = on16(0x0a1430), ink = on16(0xa0a8c0);
    /* the title, the empty field, and the labels of the axes on both sides and below */
    CHECK(has(cyd, 8, 6, 200, 14, on16(0xffc828)) && pixel(cyd, 100, 100) == paper);
    CHECK(has(cyd, 0, 20, 40, 200, ink) && has(cyd, 280, 20, 40, 200, ink) && has(cyd, 30, 208, 260, 24, ink));
    for (now_ms = 1000; now_ms <= 61000; now_ms += 1000) CHECK(dgx_tcl_step(&tcl, now_ms, 1000000) == 1000);
    /* the curve, the bars and the ring */
    CHECK(has(cyd, 40, 28, 240, 180, on16(0xff8040)) && !has(cyd, 0, 28, 38, 180, on16(0xff8040)));
    CHECK(has(cyd, 290, 2, 21, 21, on16(0x4080ff)) && has(cyd, 290, 2, 21, 21, on16(0x303848)));
    CHECK(said("tcl_chart: 60 values in 60000 ms\n") && !error[0]);
    CHECK(drawing.used > 0 && drawing.used < drawing.limit && little.peak < little.limit);
    dgx_tcl_deinit(&tcl);
    free_modules();
    CHECK(little.used == 0 && drawing.used == 0);
    dgx_screen_destroy(&cyd);
    dgx_tcl_draw_memory(NULL);
}

/* the labels of a bottom axis of a sweep chart, a list of 3 for 8 places */
static void xyz_label(const dgx_chart_t *chart, int place, char *buf, int size, void *user_data)
{
    static const char *const names[] = {"x", "yy", "z"};
    (void)user_data;
    snprintf(buf, (size_t)size, "%s", names[(chart->shifted + (uint32_t)place) % 3]);
}

/* the edges of charts: limits, a lent chart of many series or with no drawing memory, memory changed under a chart */
static void test_chart_edges(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t m1 = DGX_TCL_MEMORY_HEAP(0), m2 = DGX_TCL_MEMORY_HEAP(0), tight = DGX_TCL_MEMORY_HEAP(0);
    clear();
    CHECK(setup(&tcl, 0));
    /* a lent chart of ten series takes at most eight values a push */
    int32_t            ten[10][4];
    dgx_chart_series_t many[10];
    for (int i = 0; i < 10; ++i) {
        for (int k = 0; k < 4; ++k) ten[i][k] = DGX_CHART_GAP;
        many[i] = (dgx_chart_series_t){.values = ten[i], .kind = DGX_CHART_LINE};
    }
    dgx_chart_t lc = {.x = 2, .y = 2, .w = 20, .h = 10, .series = many, .series_count = 10, .count = 4};
    CHECK(dgx_tcl_ref_add(&tcl, "&many", &dgx_tcl_chart_type, &lc) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {dgx chart push &screen &many 1 2 3 4 5 6 7 8 9 10} e]:$e\n") &&
          said("1:dgx chart push takes at most 8 values: the chart has 10 series\n"));
    /* an axis of a lent chart needs no drawing memory, and remembers nothing */
    CHECK(run(&tcl, "dgx chart axis &screen &many bottom -labels {a b c} -unit s\n") && !error[0]);
    /* memory changed under a chart: its series and labels go back to the memory they came from */
    dgx_tcl_draw_memory(&m1);
    CHECK(run(&tcl, "set c [dgx chart new 2 2 40 20 8]\n"));
    dgx_tcl_draw_memory(&m2);
    CHECK(run(&tcl, "dgx chart series $c line 0xffffff\ndgx chart axis &screen $c bottom -labels {a b c}\nunset c\n"));
    CHECK(m1.used == 0 && m2.used == 0);
    dgx_tcl_draw_memory(NULL);
    CHECK(run(&tcl, "puts [catch {dgx chart series [dgx chart new 2 2 40 20 8] line 0} e]:$e\n") &&
          said("1:no memory for charts: the program gives it by dgx_tcl_draw_memory()\n"));
    dgx_tcl_draw_memory(&m1);
    /* the field and the words */
    CHECK(run(&tcl, "puts [catch {dgx chart new 200000000 0 10 10 4} e]:$e\n") &&
          said("1:bad field at 200000000 0 of 10x10: a chart must lie within 2047 pixels\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart new 2040 0 10 10 4} e]:$e\n") &&
          said("1:bad field at 2040 0 of 10x10: a chart must lie within 2047 pixels\n"));
    CHECK(run(&tcl, "set d [dgx chart new 2 2 40 20 8]\nputs [catch {dgx chart values $d 0 {}} e]:$e\n") && said("1:the chart has no series\n"));
    CHECK(run(&tcl, "dgx chart series $d line 0\nputs [catch {dgx chart redraw &screen $d 5 2147483647} e]:$e\n") &&
          said("1:bad places from 5, 2147483647 of them: the chart has 8, from 0\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart axis &screen $d left -every 2} e]:$e\n") && said("1:-every is of a bottom axis\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart axis &screen $d left -unit 0123456789abcdef} e]:$e\n") &&
          said("1:a unit of 16 bytes: at most 15\n"));
    CHECK(run(&tcl, "puts [catch {dgx chart axis &screen $d bottom -labels {abcdefghijabcdefghijabcdefghijabcdefghijabcdefghij}} e]:$e\n") &&
          said("1:a label of 50 bytes: at most 47\n"));
    /* an axis replaced near the limit: the old labels go back before the new ones are taken */
    dgx_tcl_draw_memory(&tight);
    CHECK(run(&tcl, "set e [dgx chart new 2 2 40 20 8]\ndgx chart series $e line 0\n"));
    tight.limit = tight.used + 40;
    CHECK(run(&tcl, "dgx chart axis &screen $e bottom -labels {aaaaaaaaaa bbbbbbbbbb}\ndgx chart axis &screen $e bottom -labels {cccccccccc dddddddddd}\n"));
    CHECK(!error[0]);
    tight.limit = 0;
    CHECK(run(&tcl, "unset e\n") && tight.used == 0);
    dgx_tcl_draw_memory(&m1);
    /* the labels of a sweep chart, 3 for 8 places, by the place counted with the values */
    clear();
    int32_t            a[8];
    dgx_chart_series_t one = {.values = a, .kind = DGX_CHART_LINE, .paint = {.color = rgb(expect, 0xffffff)}};
    dgx_chart_t        c   = {.x = 10, .y = 4, .w = 40, .h = 26, .series = &one, .series_count = 1, .count = 8, .mode = DGX_CHART_SWEEP};
    for (int i = 0; i < 8; ++i) a[i] = DGX_CHART_GAP;
    const dgx_font_context_t text = {.scr = expect, .font = &GLCD5x7, .color = rgb(expect, 0xffffff)};
    const dgx_chart_axis_t   low  = {.side = DGX_CHART_AXIS_BOTTOM, .color = rgb(expect, 0xffffff), .tick = 4, .gap = 2, .text = &text,
                                     .every = 3, .label = xyz_label};
    CHECK(run(&tcl, "set w [dgx chart new 10 4 40 26 8 -sweep]\ndgx chart series $w line 0xffffff\ndgx chart axis &screen $w bottom -every 3 -labels {x yy z}\n"));
    CHECK(dgx_chart_axis_draw(expect, &c, &low) == ESP_OK);
    for (int i = 0; i < 11; ++i) {
        const int32_t v = i * 5 % 13;
        bool          whole;
        char          text2[64];
        snprintf(text2, sizeof text2, "dgx chart push &screen $w %d\n", (int)v);
        CHECK(run(&tcl, text2));
        CHECK(dgx_chart_push(expect, &c, &v, &whole) == ESP_OK);
        if (whole) CHECK(dgx_chart_axis_draw(expect, &c, &low) == ESP_OK);
        CHECK(same(screen, expect));
    }
    CHECK(run(&tcl, "unset w d\n"));
    done(&tcl);
    dgx_tcl_draw_memory(NULL);
    CHECK(m1.used == 0 && m2.used == 0);
}

/* ---- Morphs ------------------------------------------------------------- */

/* the dot of a morph in a color of a screen, as dgx morph draw makes it */
static dgx_morph_sprite_t *dot_on(dgx_screen_t *s, int diameter, uint32_t color)
{
    uint32_t            lut[256];
    dgx_morph_sprite_t *dot = dgx_morph_sprite_create(diameter);
    const uint32_t      r = color >> 16, g = color >> 8 & 0xff, b = color & 0xff;
    CHECK(dot != NULL);
    for (uint32_t i = 0; i < 256; i++)
        lut[i] = rgb(s, r * i / 255 << 16 | g * i / 255 << 8 | b * i / 255);
    dgx_morph_sprite_set_lut(dot, lut);
    dgx_morph_sprite_set_target(dot, s);
    return dot;
}

/* a morph in the order of the dots, drawn by the functions of DGX */
static void order_on(dgx_screen_t *s, const dgx_font_t *font, uint32_t from, uint32_t to, float t, int x, int y, int cell, int diameter, uint32_t color)
{
    dgx_morph_glyph_t  *m   = dgx_morph_glyph_create(font, from, to);
    dgx_morph_sprite_t *dot = dot_on(s, diameter, color);
    dgx_morph_glyph_draw(m, t, x, y, cell, dgx_morph_sprite_dot, dot);
    dgx_morph_sprite_destroy(&dot);
    dgx_morph_glyph_destroy(&m);
}

/* the leftmost and topmost pixel that is not black */
static void corner(dgx_screen_t *s, int *left, int *top)
{
    *left = s->width, *top = s->height;
    for (int y = 0; y < s->height; y++)
        for (int x = 0; x < s->width; x++) {
            if (!pixel(s, x, y)) continue;
            if (x < *left) *left = x;
            if (y < *top) *top = y;
        }
}

/* a frame of a morph of dots is that of the functions of DGX, and at its ends both kinds draw the character itself */
static void test_morph_dots(void)
{
    dgx_tcl_t tcl;
    int       l1, t1, l2, t2;
    clear();
    CHECK(setup(&tcl, 0));
    CHECK(dgx_tcl_ref_add(&tcl, "&dots", &dgx_tcl_draw_font_type, (void *)&CasusDotView) == DGX_TCL_OK);
    CHECK(run(&tcl, "set m [dgx morph new 4 5]\ndgx morph draw &screen 5 40 $m 0.4 -scale 4 -color 0xff8040\n"));
    order_on(expect, &GLCD5x7, '4', '5', 0.4f, 5, 40, 4, 4, 0xff8040);
    CHECK(same(screen, expect));
    /* a frame goes over what is there: nothing is erased; a dot of its own size; a font of dots */
    CHECK(run(&tcl, "dgx morph draw &screen 30 40 [dgx morph new 2 7 -font &dots -by order] 0.75 -dot 5\n"));
    order_on(expect, &CasusDotView, '2', '7', 0.75f, 30, 40, 1, 5, 0xffffff);
    CHECK(same(screen, expect));
    /* out of nothing and into nothing, {} and a space alike; a minus is a character, not an option */
    clear();
    CHECK(run(&tcl, "dgx morph draw &screen 2 30 [dgx morph new {} 5] 0.5 -scale 3\n"
                    "dgx morph draw &screen 22 30 [dgx morph new 5 { }] 0.25 -scale 3\n"
                    "dgx morph draw &screen 42 30 [dgx morph new - 5] 0.5 -scale 3\n"));
    order_on(expect, &GLCD5x7, ' ', '5', 0.5f, 2, 30, 3, 3, 0xffffff);
    order_on(expect, &GLCD5x7, '5', ' ', 0.25f, 22, 30, 3, 3, 0xffffff);
    order_on(expect, &GLCD5x7, '-', '5', 0.5f, 42, 30, 3, 3, 0xffffff);
    CHECK(same(screen, expect));
    /* the time is held within 0 and 1 */
    clear();
    CHECK(run(&tcl, "set m [dgx morph new 1 8]\ndgx morph draw &screen 5 30 $m -3 -scale 2\ndgx morph draw &screen 30 30 $m 9 -scale 2\n"));
    order_on(expect, &GLCD5x7, '1', '8', 0.0f, 5, 30, 2, 2, 0xffffff);
    order_on(expect, &GLCD5x7, '1', '8', 1.0f, 30, 30, 2, 2, 0xffffff);
    CHECK(same(screen, expect));

    /* to the nearest cells: at either end the same dots as in the order of the font, in the same place */
    static const char *const fonts[] = {"&font", "&dots"};
    for (int f = 0; f < 2; f++)
        for (int t = 0; t < 2; t++) {
            char text[256];
            clear();
            snprintf(text, sizeof text,
                     "dgx morph draw &screen 20 40 [dgx morph new 3 9 -font %s -by cells] %d -scale %d\n", fonts[f], t, f ? 1 : 4);
            CHECK(run(&tcl, text));
            order_on(expect, f ? &CasusDotView : &GLCD5x7, '3', '9', (float)t, 20, 40, f ? 1 : 4, f ? 1 : 4, 0xffffff);
            CHECK(same(screen, expect));
        }
    /* and where dgx text draw puts the character */
    clear();
    CHECK(run(&tcl, "dgx text draw &screen 20 40 3 -scale 4\n"));
    corner(screen, &l1, &t1);
    clear();
    CHECK(run(&tcl, "dgx morph draw &screen 20 40 [dgx morph new 3 9 -by cells] 0 -scale 4\n"));
    corner(screen, &l2, &t2);
    CHECK(l1 < 64 && l1 == l2 && t1 == t2);
    /* between the ends it is a plan of its own */
    clear();
    CHECK(run(&tcl, "dgx morph draw &screen 20 40 [dgx morph new 3 9 -by cells] 0.5 -scale 4\n"));
    {
        dgx_bit_matrix_t   *a = dgx_morph_glyph_matrix(&GLCD5x7, '3'), *b = dgx_morph_glyph_matrix(&GLCD5x7, '9');
        dgx_morph_t        *m   = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL);
        dgx_morph_sprite_t *dot = dot_on(expect, 4, 0xffffff);
        dgx_morph_draw(m, 0.5f, 20 + GLCD5x7.x_offset_lowest * 4, 40 + GLCD5x7.y_offset_lowest * 4, 4, false, dgx_morph_sprite_dot, dot);
        dgx_morph_sprite_destroy(&dot);
        dgx_morph_destroy(&m);
        dgx_matrix_destroy(&a);
        dgx_matrix_destroy(&b);
    }
    CHECK(same(screen, expect));
    /* off the screen, however far, nothing is drawn */
    clear();
    CHECK(run(&tcl, "set m [dgx morph new 3 9]\nset c [dgx morph new 3 9 -by cells]\n"
                    "foreach x {-2147483648 -40000 40000 2147483647} {\n  foreach k [list $m $c] {\n"
                    "    dgx morph draw &screen $x 10 $k 0.5 -scale 255\n    dgx morph draw &screen 10 $x $k 0.5 -scale 255\n  }\n}\n"));
    CHECK(same(screen, expect) && !error[0]);
    done(&tcl);
}

/* a screen of 8 bits takes the brightness, which a table of colors makes colors; 18 and 24 bits take the color */
static void test_morph_depths(void)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, 0));
    static const int depths[] = {8, 18, 24};
    for (int i = 0; i < 3; i++) {
        dgx_screen_t *got = dgx_vscreen_init(40, 40, depths[i], DgxScreenRGB), *want = dgx_vscreen_init(40, 40, depths[i], DgxScreenRGB);
        char          name[8], text[160];
        snprintf(name, sizeof name, "&s%d", depths[i]);
        CHECK(got && want && dgx_tcl_ref_add(&tcl, name, &dgx_tcl_draw_screen_type, got) == DGX_TCL_OK);
        snprintf(text, sizeof text, "dgx morph draw %s 5 35 [dgx morph new 2 3] 0.5 -scale 4 -color 0x80ff20\n", name);
        CHECK(run(&tcl, text));
        order_on(want, &GLCD5x7, '2', '3', 0.5f, 5, 35, 4, 4, 0x80ff20);
        CHECK(same(got, want));
        dgx_screen_destroy(&got);
        dgx_screen_destroy(&want);
    }
    done(&tcl);
}

/* the strokes of a handwritten font, drawn by its pen */
static void test_morph_strokes(void)
{
    dgx_tcl_t tcl;
    clear();
    CHECK(setup(&tcl, 0));
    CHECK(dgx_tcl_ref_add(&tcl, "&pen", &dgx_tcl_draw_font_type, (void *)&font0ss) == DGX_TCL_OK);
    CHECK(run(&tcl, "set m [dgx morph new 4 5 -font &pen]\ndgx morph draw &screen 5 40 $m 0.3 -scale 0.4 -width 3 -color 0x40ff80\n"
                    "dgx morph draw &screen 35 40 [dgx morph new {} 7 -font &pen -by strokes] 0.6 -scale 0.4\n"));
    dgx_hw_morph_t  *a = dgx_hw_morph_create(&font0ss, "4", "5", false), *b = dgx_hw_morph_create(&font0ss, "", "7", false);
    dgx_hw_context_t ctx = {.scr = expect, .scale_x = 0.4f, .width = 3, .color = rgb(expect, 0x40ff80)};
    CHECK(a && b);
    dgx_hw_morph_draw_with(&ctx, 5, 40, a, 0.3f);
    ctx.width = 1, ctx.color = rgb(expect, 0xffffff);
    dgx_hw_morph_draw_with(&ctx, 35, 40, b, 0.6f);
    dgx_hw_morph_destroy(&a);
    dgx_hw_morph_destroy(&b);
    int l, t;
    corner(screen, &l, &t);
    CHECK(l < 64 && same(screen, expect));
    /* nothing into nothing draws nothing, and a screen of any depth takes strokes */
    CHECK(run(&tcl, "dgx morph draw &screen 5 40 [dgx morph new {} { } -font &pen] 0.5\n"
                    "dgx morph draw &screen 5 40 [dgx morph new {} {}] 0.5\ndgx morph draw &screen 5 40 [dgx morph new {} {} -by cells] 0.5\n"));
    CHECK(same(screen, expect));
    dgx_screen_t *bw = dgx_vscreen_init(40, 40, 1, DgxScreenRGB);
    CHECK(bw && dgx_tcl_ref_add(&tcl, "&bw", &dgx_tcl_draw_screen_type, bw) == DGX_TCL_OK);
    CHECK(run(&tcl, "dgx morph draw &bw 5 35 $m 0.5 -scale 0.3\n") && !error[0]);
    corner(bw, &l, &t);
    CHECK(l < 40);
#define SAYS(command, message) CHECK(run(&tcl, "puts [catch {" command "} e]:$e\n") && said("1:" message "\n"))
    SAYS("dgx morph new 4 5 -font &pen -by order", "a handwritten font has no dots: its characters morph -by strokes");
    SAYS("dgx morph new 4 5 -font &pen -by cells", "a handwritten font has no dots: its characters morph -by strokes");
    SAYS("dgx morph draw &screen 0 0 $m 0 -scale 0", "bad scale 0.0: must be above 0 and up to 255");
    SAYS("dgx morph draw &screen 0 0 $m 0 -scale -1", "bad scale -1.0: must be above 0 and up to 255");
    SAYS("dgx morph draw &screen 0 0 $m 0 -dot 3", "-dot is for a morph of dots: the pen of strokes is -width");
    SAYS("dgx morph draw &screen 0 0 $m 0 -width 2000", "bad width 2000: must be from 1 to 1436");
    dgx_screen_destroy(&bw);
    done(&tcl);
}

/* the errors, those of the build and those of a run */
static void test_morph_errors(void)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, 0));
    dgx_screen_t *bw = dgx_vscreen_init(8, 8, 1, DgxScreenRGB);
    CHECK(bw && dgx_tcl_ref_add(&tcl, "&bw", &dgx_tcl_draw_screen_type, bw) == DGX_TCL_OK);
    CHECK(run(&tcl, "set m [dgx morph new 1 2]\n"));
    SAYS("dgx morph new 12 3", "bad character \"12\": must be one character, or {} for none");
    SAYS("dgx morph new 1 abc", "bad character \"abc\": must be one character, or {} for none");
    SAYS("dgx morph new 1 2 -by strokes", "the font has no strokes: its characters morph -by order or -by cells");
    SAYS("dgx morph new 1 2 -font &screen", "expected reference to font but \"&screen\" refers to screen");
    SAYS("dgx morph draw &font 0 0 $m 0", "expected reference to screen but \"&font\" refers to font");
    SAYS("dgx morph draw &screen 0 0 &screen 0", "expected reference to morph but \"&screen\" refers to screen");
    SAYS("dgx morph draw &screen 0 0 $m 0 -scale 2.5", "bad scale 2.5: must be a whole number from 1 to 255 for a morph of dots");
    SAYS("dgx morph draw &screen 0 0 $m 0 -scale 0", "bad scale 0.0: must be a whole number from 1 to 255 for a morph of dots");
    SAYS("dgx morph draw &screen 0 0 $m 0 -scale 256", "bad scale 256.0: must be a whole number from 1 to 255 for a morph of dots");
    SAYS("dgx morph draw &screen 0 0 $m 0 -dot 256", "bad dot 256: must be from 1 to 255");
    SAYS("dgx morph draw &screen 0 0 $m 0 -width 2", "-width is for a morph of strokes: the size of the dots is -dot");
    SAYS("dgx morph draw &screen 0 0 $m 0 -color 0x1000000", "bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff");
    SAYS("dgx morph draw &bw 0 0 $m 0", "a morph of dots is drawn on a screen in memory of 8, 16, 18, or 24 bits");
#undef SAYS
    CHECK(refused(&cmds, "dgx morph\n", "wrong # args: should be \"dgx morph subcommand ?arg ...?\""));
    CHECK(refused(&cmds, "dgx morph nwe 4 5\n", "unknown or ambiguous subcommand \"nwe\": must be draw, or new"));
    CHECK(refused(&cmds, "dgx morph new 4\n", "wrong # args: should be \"dgx morph new from to ?-font value? ?-by value?\""));
    CHECK(refused(&cmds, "dgx morph new 4 5 -scale 2\n", "bad option \"-scale\": must be -font or -by"));
    CHECK(refused(&cmds, "dgx morph new 4 5 -by dots\n", "bad by \"dots\": must be order, cells, or strokes"));
    dgx_screen_destroy(&bw);
    /* a morph goes with its last reference, and with the interpreter */
    CHECK(run(&tcl, "proc f {} { set m [dgx morph new 1 2 -by cells]; return $m }\nfor {set i 0} {$i < 20} {incr i} {set k [f]}\nunset k\n") && !error[0]);
    done(&tcl);
}

int main(void)
{
    screen = dgx_vscreen_init(64, 48, 16, DgxScreenRGB);
    expect = dgx_vscreen_init(64, 48, 16, DgxScreenRGB);
    CHECK(screen && expect);
    read_cmds();
    test_shapes();
    test_colors();
    test_text();
    test_pens();
    test_round();
    test_points();
    test_text_more();
    test_vscreen();
    test_copy();
    test_lut();
    test_picture_lut();
    test_quad_with();
    test_unreadable();
    test_screen_ops();
    test_compile();
    test_example();
    test_picture_info();
    test_picture_draw();
    test_chart_make();
    test_chart_push();
    test_chart_axes();
    test_chart_more();
    test_chart_example();
    test_chart_edges();
    test_morph_dots();
    test_morph_depths();
    test_morph_strokes();
    test_morph_errors();
    dgxt_tcmd_free(&cmds);
    dgxt_tcmd_free(&draw_only);
    dgx_screen_destroy(&screen);
    dgx_screen_destroy(&expect);
    CHECK_DONE();
}

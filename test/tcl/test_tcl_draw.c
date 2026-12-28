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

#include <math.h>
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
#include "dgx_overlay.h"
#include "dgx_qr.h"
#include "dgx_qr_tcl.h"
#include "dgx_stroke_tcl.h"
#include "dgx_writing_tcl.h"
#include "dgx_jpeg.h"
#include "dgx_jpeg_tcl.h"
#include "../host/test_jpeg_files.h"
#include "dgx_bw_screen.h"
#include "dgx_vscreen.h"
#include "dgx_vscreen_tcl.h"
#include "dgx_vector_tcl.h"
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
    static char          draw[16384], vscreen[8192], image[4096], chart[8192], morph[4096], writing[4096], stroke[4096], jpeg[4096], vector[4096], qr[4096];
    size_t               nd, nv, ni, nc, nm, nw, ns, nj, ne, nq;
    dgxt_compile_error_t err;
    read_file("../../src/tcl/draw/dgx_draw.tcmd", draw, sizeof draw, &nd);
    read_file("../../src/tcl/draw/dgx_vscreen.tcmd", vscreen, sizeof vscreen, &nv);
    read_file("../../src/tcl/draw/dgx_image.tcmd", image, sizeof image, &ni);
    read_file("../../src/tcl/draw/dgx_chart.tcmd", chart, sizeof chart, &nc);
    read_file("../../src/tcl/draw/dgx_morph.tcmd", morph, sizeof morph, &nm);
    read_file("../../src/tcl/draw/dgx_writing.tcmd", writing, sizeof writing, &nw);
    read_file("../../src/tcl/draw/dgx_stroke.tcmd", stroke, sizeof stroke, &ns);
    read_file("../../src/tcl/draw/dgx_jpeg.tcmd", jpeg, sizeof jpeg, &nj);
    read_file("../../src/tcl/vector/dgx_vector.tcmd", vector, sizeof vector, &ne);
    read_file("../../src/tcl/draw/dgx_qr.tcmd", qr, sizeof qr, &nq);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(dgxt_tcmd_read(&cmds, "dgx_draw.tcmd", draw, nd, &err) && dgxt_tcmd_read(&cmds, "dgx_vscreen.tcmd", vscreen, nv, &err) &&
          dgxt_tcmd_read(&cmds, "dgx_image.tcmd", image, ni, &err) && dgxt_tcmd_read(&cmds, "dgx_chart.tcmd", chart, nc, &err) &&
          dgxt_tcmd_read(&cmds, "dgx_morph.tcmd", morph, nm, &err) && dgxt_tcmd_read(&cmds, "dgx_writing.tcmd", writing, nw, &err) &&
          dgxt_tcmd_read(&cmds, "dgx_stroke.tcmd", stroke, ns, &err) &&
          dgxt_tcmd_read(&cmds, "dgx_jpeg.tcmd", jpeg, nj, &err) && dgxt_tcmd_read(&cmds, "dgx_vector.tcmd", vector, ne, &err) &&
          dgxt_tcmd_read(&cmds, "dgx_qr.tcmd", qr, nq, &err));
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
           dgx_tcl_add_commands(tcl, &dgx_tcl_writings_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_strokes_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_jpegs_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_vector_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_qrs_commands, NULL) == DGX_TCL_OK &&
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
          !strncmp(out, "1:unknown or ambiguous subcommand \"arcs\": must be arc, ", strlen("1:unknown or ambiguous subcommand \"arcs\": must be arc, ")) && strstr(out, ", vscreen, wedge, or writing\n"));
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

/* the pixels of a screen as a vector: those the commands dgx draw and read, at every depth a vector has */
static void test_pixels(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(0);
    char             text[600], name[40];
    clear();
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&pixels);
    static const struct
    {
        int         bits;
        const char *type;
    } depths[] = {{1, "uint1"}, {4, "uint4"}, {8, "uint8"}, {16, "uint16"}, {24, "rgb888"}};
    for (size_t d = 0; d < sizeof depths / sizeof *depths; d++) {
        const int bits = depths[d].bits;
        /* rows of 13 pixels, which end within a byte */
        dgx_screen_t *lent = dgx_vscreen_init(13, 5, (uint8_t)bits, DgxScreenRGB);
        CHECK(lent);
        snprintf(name, sizeof name, "&lent%d", bits);
        CHECK(dgx_tcl_ref_add(&tcl, name, &dgx_tcl_draw_screen_type, lent) == DGX_TCL_OK);
        snprintf(text, sizeof text,
                 "set p [dgx vscreen pixels %s]\nset same [vector new %s 1]\nputs [vector size $p]\ndgx line %s 0 0 12 4 0xffffff\n"
                 "vector set $same 0 $p(0)\nputs \"$p(0) $p(5,4) $same(0)\"\nvector for $p {x y} {$x * 3 + $y * 40}\n",
                 name, depths[d].type, name);
        CHECK(run(&tcl, text));
        snprintf(text, sizeof text, "13 5\n%d 0 %d\n", bits == 24 ? 0xffffff : (1 << bits) - 1, bits == 24 ? 0xffffff : (1 << bits) - 1);
        CHECK(said(text));
        for (int y = 0; y < 5; y++)
            for (int x = 0; x < 13; x++) {
                uint32_t n = (uint32_t)(x * 3 + y * 40);
                if (bits < 8) n &= (1u << bits) - 1;
                if (bits == 4) n <<= 4; /* a color of 4 bits is the high half of a byte */
                if (bits == 16) n = n << 8 & 0xff00; /* the number has the high byte of the pixel low */
                CHECK(lent->get_pixel(lent, x, y) == n);
            }
        CHECK(dgx_tcl_ref_remove(&tcl, name) == DGX_TCL_OK);
        CHECK(run(&tcl, "unset p same\n"));
        dgx_screen_destroy(&lent);
    }
    /* 16 bits: a table of the pixels as they lie, filled once, colors a picture of 8 bits */
    CHECK(run(&tcl, "set s [dgx vscreen new 16 8]\nset p [dgx vscreen pixels $s]\nset table [vector new uint16 256]\n"
                    "vector for $table i {($i & 0xe0) | ($i & 7) << 13}\nset heat [vector new uint8 {16 8}]\nvector for $heat {x y} {$x * 16 + $y}\n"
                    "vector for $p {x y} {$table($heat($x,$y))}\ndgx vscreen copy $s &screen\n"));
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 16; x++) {
            const uint32_t i = (uint32_t)(x * 16 + y), n = (i & 0xe0) | (i & 7) << 13;
            CHECK(screen->get_pixel(screen, x, y) == (n >> 8 | (n & 0xff) << 8));
        }
    CHECK(run(&tcl, "unset s p table heat\n") && pixels.used == 0);

    /* the pixels outlive their screen, destroyed or let go, until the last vector of them goes, a part too */
    CHECK(run(&tcl, "dgx vscreen new &s 20 10 -bits 8\nset p [dgx vscreen pixels &s]\nset q [dgx vscreen pixels &s]\ndgx fill &s 0x070707\n"
                    "set part [vector part $q {2 2} {4 4}]\nunset q\ndgx vscreen destroy &s\nputs \"$p(199) $part(3,3)\"\nvector fill $p 9\n") &&
          said("7 7\n") && pixels.used == 200);
    CHECK(run(&tcl, "dgx vscreen new &s 20 10 -bits 8\nset r [dgx vscreen pixels &s]\nputs \"$p(0) $r(0)\"\nunset r\ndgx vscreen destroy &s\n") && said("9 0\n") &&
          pixels.used == 200);
    CHECK(run(&tcl, "unset p\nputs $part(0,0)\n") && said("9\n") && pixels.used == 200);
    CHECK(run(&tcl, "unset part\n") && pixels.used == 0);
    CHECK(run(&tcl, "set s [dgx vscreen new 4 4]\nset p [dgx vscreen pixels $s]\nunset p\nputs [dgx pixel get $s 0 0]\n") && said("0\n") && pixels.used == 32);

    /* what has no such pixels */
    CHECK(run(&tcl, "foreach b {12 18 32} {puts [catch {dgx vscreen pixels [dgx vscreen new 2 2 -bits $b]} e]:$e}\n") &&
          said("1:no vector has pixels of 12 bits: the screen must have 1, 4, 8, 16, or 24\n"
               "1:no vector has pixels of 18 bits: the screen must have 1, 4, 8, 16, or 24\n"
               "1:no vector has pixels of 32 bits: the screen must have 1, 4, 8, 16, or 24\n"));
    dgx_screen_t *paged = dgx_bw_init(16, 16);
    CHECK(paged && dgx_tcl_ref_add(&tcl, "&paged", &dgx_tcl_draw_screen_type, paged) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {dgx vscreen pixels &paged} e]:$e\nputs [catch {dgx vscreen pixels 5} e]:$e\n") &&
          said("1:the screen does not keep its pixels in memory row by row\n1:expected reference to screen but got \"5\"\n"));
    dgx_tcl_ref_remove(&tcl, "&paged");
    dgx_screen_destroy(&paged);
    /* the examples of docs/tcl-reference */
    CHECK(run(&tcl, "set s [dgx vscreen new 64 48 -bits 8]\nset p [dgx vscreen pixels $s]\nvector for $p {x y} {($x ^ $y) * 4}\n"
                    "puts [vector reduce $p {n x y} 0 {$n + ($p($x,$y) > 128)}]\n"
                    "dgx vscreen copy $s &screen 0 0 -lut [dgx lut new {0 0x000040 255 0xffff80}]\n"
                    "set layer [dgx vscreen new 64 16 -bits 8]\nset o [dgx overlay new &screen $layer 10 10 [dgx lut new {0 0 255 0xffffff}]]\n"
                    "dgx overlay dirty $o\nvector fill [vector part [dgx vscreen pixels $layer] {0 8} {32 4}] 200\ndgx vscreen update $layer {0 8 32 4}\n"
                    "puts [dgx overlay dirty $o]\ndgx overlay destroy $o\nunset s p layer o\n"));
    int bright = 0;
    for (int i = 0; i < 64 * 48; i++)
        bright += ((i % 64) ^ (i / 64)) * 4 > 128;
    snprintf(text, sizeof text, "%d\n10 18 32 4\n", bright);
    CHECK(said(text));
    /* the screens and vectors still there go with the interpreter, in whatever order */
    CHECK(run(&tcl, "dgx vscreen new &a 8 8 -bits 1\nset v [dgx vscreen pixels &a]\nset w [vector part &w $v 0 9]\n"));
    CHECK(!error[0]);
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
}

/* the memory of the interpreter ends at any place of a script that holds pixels: they go back all the same */
static void test_pixels_no_memory(void)
{
    int failed = 0, passed = 0;
    for (size_t more = 0; more < 6000 && passed < 3; more += 8) {
        dgx_tcl_t        tcl;
        dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(0);
        CHECK(setup(&tcl, 0));
        dgx_tcl_draw_memory(&pixels);
        memory.limit = memory.used + more;
        const bool ran = run(&tcl, "dgx vscreen new &s 9 9 -bits 4\nset p [dgx vscreen pixels &s]\nset q [vector part $p {1 1} {3 3}]\n"
                                   "dgx vscreen update &s {1 1 3 3}\ndgx vscreen destroy &s\nputs $q(2,2)\n") && !error[0];
        *(ran ? &passed : &failed) += 1;
        memory.limit = 0;
        done(&tcl);
        CHECK(pixels.used == 0);
        dgx_tcl_draw_memory(NULL);
    }
    CHECK(failed > 10 && passed == 3);
}

static int  updates;
static int  updated[4];
static void note_update(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    (void)scr;
    updates++;
    updated[0] = left, updated[1] = top, updated[2] = right - left + 1, updated[3] = bottom - top + 1;
}

/* a part of a screen marked as changed, as what is drawn marks it */
static void test_update(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(0);
    dgx_screen_t    *own    = dgx_vscreen_init(30, 20, 8, DgxScreenRGB);
    CHECK(own && setup(&tcl, 0));
    dgx_tcl_draw_memory(&pixels);
    own->update_screen = note_update;
    CHECK(dgx_tcl_ref_add(&tcl, "&own", &dgx_tcl_draw_screen_type, own) == DGX_TCL_OK);
    static const struct
    {
        const char *area;
        int         sent[4];
    } parts[] = {{"", {0, 0, 30, 20}},           {"{}", {0, 0, 30, 20}},           {"{3 4 5 6}", {3, 4, 5, 6}},
                 {"{-2 -3 5 6}", {0, 0, 3, 3}},  {"{25 15 100 100}", {25, 15, 5, 5}}, {"{0 0 2147483647 1}", {0, 0, 30, 1}},
                 {"{30 0 1 1}", {0}},            {"{0 0 0 5}", {0}},               {"{5 5 -2 3}", {0}},
                 {"{2147483647 0 2147483647 1}", {0}}, {"{-2147483648 0 5 5}", {0}}};
    char script[120];
    for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
        updates = 0, memset(updated, 0, sizeof updated);
        snprintf(script, sizeof script, "dgx vscreen update &own %s\n", parts[i].area);
        CHECK(run(&tcl, script) && updates == (parts[i].sent[2] != 0) && !memcmp(updated, parts[i].sent, sizeof updated));
    }
    /* a clip does not cut what a vector wrote; a batch gathers the parts */
    updates = 0;
    CHECK(run(&tcl, "dgx clip &own 0 0 2 2\ndgx vscreen update &own {10 10 2 2}\ndgx unclip &own\n") && updates == 1 && updated[0] == 10 && updated[2] == 2);
    updates = 0;
    CHECK(run(&tcl, "dgx batch &own {dgx vscreen update &own {1 2 3 4}; dgx vscreen update &own {20 10 5 5}}\n") && updates == 1 && updated[0] == 1 &&
          updated[1] == 2 && updated[2] == 24 && updated[3] == 13);
    CHECK(run(&tcl, "puts [catch {dgx vscreen update &own {1 2 3}} e]:$e\nputs [catch {dgx vscreen update &own {1 2 3 x}} e]:$e\n") &&
          said("1:bad area: must be {x y width height}\n1:expected integer but got \"x\"\n"));
    /* a layer: what the vector wrote is told of by the overlay once it is marked */
    CHECK(run(&tcl, "set layer [dgx vscreen new 20 10 -bits 8]\nset o [dgx overlay new &screen $layer 10 20 [dgx lut new {0 0 255 0xffffff}]]\n"
                    "dgx overlay dirty $o\nset p [dgx vscreen pixels $layer]\nset p(3,2) 200\nputs <[dgx overlay dirty $o]>\n"
                    "dgx vscreen update $layer {3 2 4 1}\nputs [dgx overlay dirty $o]\ndgx overlay destroy $o\n") &&
          said("<>\n13 22 4 1\n"));
    CHECK(!error[0]);
    done(&tcl);
    dgx_screen_destroy(&own);
    CHECK(pixels.used == 0);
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
    CHECK(run(&tcl, "puts [catch {dgx vscreen copy $p &screen 0 0 -scale 256} e]:$e\n") && said("1:bad scale 256.0: must be 1.5 or a whole number from 1 to 255\n"));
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
    CHECK(run(&tcl, "set l [dgx lut new {0 0x000005 255 0xffffff}]\nputs [string range $l 0 9]\n") && said("&vector.0x\n"));
    CHECK(pixels.used >= 512 && pixels.used <= 592);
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
          said("1:wrong # args: should be \"dgx lut new ?name? colors ?-rgb888?\"\n"));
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

/* a table of exact colors, dgx lut new -rgb888: as another one without -dither, and dithered with it */
static void test_exact(void)
{
    dgx_tcl_t        tcl;
    static uint8_t   exact[256][3], other[256][3];
    uint16_t         lut[256];
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(16384);
    clear();
    CHECK(setup(&tcl, 8192));
    dgx_tcl_draw_memory(&pixels);
    CHECK(run(&tcl, "set l [dgx lut new -rgb888 {0 0x000005 255 0x909090}]\nputs [format %06x [dgx lut get $l 1]]\n") && said("010106\n"));
    CHECK(pixels.used >= 768 && pixels.used <= 848);
    dgx_rgb_gradient(exact, 0, 256, 0x000005, 0x909090);
    dgx_lut_from_rgb(lut, 0, 256, exact);
    CHECK(run(&tcl, "set p [dgx vscreen new 20 16 -bits 8]\nfor {set i 0} {$i < 320} {incr i} {\n"
                    "dgx pixel set $p [expr {$i % 20}] [expr {$i / 20}] [expr {$i * 255 / 319 * 0x10101}]}\n"));
    dgx_screen_t *p = dgx_vscreen_init(20, 16, 8, DgxScreenRGB);
    for (int i = 0; i < 320; i++) dgx_set_pixel(p, i % 20, i / 20, rgb(p, (uint32_t)(i * 255 / 319) * 0x10101u));
    /* the word of a dither puts it on, and nothing else is changed */
    CHECK(run(&tcl, "dgx vscreen copy $p &screen 3 4 -lut $l\n"));
    dgx_vscreen8_to_screen16(expect, 3, 4, p, lut, 0);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx vscreen copy $p &screen 3 4 -lut $l -dither\n"));
    CHECK(!same(screen, expect));
    dgx_vscreen8_rgb_to_screen16(expect, 3, 4, p, exact, DGX_VSCREEN_DITHER);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx vscreen copy $p &screen 5 1 -lut $l -dither -scale 2 -turn 90 -transparent -opacity 100 -from {1 2 9 8}\n"));
    dgx_vscreen8_rgb_region_to_screen16(expect, 5, 1, p, 1, 2, 9, 8, exact,
                                        DGX_VSCREEN_DITHER | DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_ORIENTED(DgxOutputRotate90CW) |
                                            DGX_VSCREEN_TRANSPARENT | DGX_VSCREEN_ALPHA(100));
    CHECK(same(screen, expect));
    /* a quad */
    for (int way = 0; way < 2; way++) {
        CHECK(run(&tcl, way ? "dgx quad &screen {4 5 40 6 38 30 2 28} $p -lut $l -dither -soft -bilinear\n"
                            : "dgx quad &screen {4 5 40 6 38 30 2 28} $p -lut $l -soft -bilinear\n"));
        const dgx_texture_quad_t q = {.x = {64, 640, 608, 32}, .y = {80, 96, 480, 448}, .texture = p, .tw = 20, .th = 16, .rgb = exact,
                                      .flags = DGX_TEXTURE_SOFT | DGX_TEXTURE_BILINEAR | (way ? DGX_TEXTURE_DITHER : 0u)};
        CHECK(dgx_draw_texture_quad_with(expect, &q) == ESP_OK && same(screen, expect));
    }
    /* a gradient, and paint of one color, which has nothing to dither */
    CHECK(run(&tcl, "dgx rect &screen 0 0 40 30 0x4a4a4a -fill -linear {0 0 0 30 0x1c1c1c} -dither\n"));
    dgx_round_rectangle_t r = {.w = 640, .h = 480, .paint = {.color = rgb(expect, 0x4a4a4a), .color2 = rgb(expect, 0x1c1c1c), .gx = {8, 8}, .gy = {8, 488},
                                                             .flags = DGX_PAINT_LINEAR | DGX_PAINT_DITHER}};
    CHECK(dgx_fill_round_rectangle_with(expect, &r) == ESP_OK && same(screen, expect));
    CHECK(run(&tcl, "dgx rect &screen 2 2 10 10 0x123456 -fill -dither\ndgx rect &screen 20 2 10 10 0x654321 -dither\n"));
    dgx_fill_rectangle(expect, 2, 2, 10, 10, rgb(expect, 0x123456)), dgx_draw_rectangle(expect, 20, 2, 10, 10, rgb(expect, 0x654321));
    CHECK(same(screen, expect));
    /* the tables changed: a part, the whole, mixes of the two kinds and with a color, into the table itself too */
    CHECK(run(&tcl, "set m [dgx lut new -rgb888 {0 0x102030 255 0x405060}]\ndgx lut set $l 10 0x010203 20 0x0b0c0d\ndgx lut mix $l $l $m 0.4\n"
                    "dgx lut mix $l $l 0x808182 0.1\ndgx vscreen copy $p &screen -lut $l -dither\nputs [format %06x [dgx lut get $l 10]]\n"));
    dgx_rgb_gradient(other, 0, 256, 0x102030, 0x405060);
    dgx_rgb_gradient(exact, 10, 11, 0x010203, 0x0b0c0d);
    dgx_rgb_mix(exact, 0, 256, exact, other, 102);
    dgx_rgb_mix_color(exact, 0, 256, exact, 0x808182, 26);
    char text[16];
    snprintf(text, sizeof text, "%02x%02x%02x\n", exact[10][0], exact[10][1], exact[10][2]);
    CHECK(said(text));
    dgx_vscreen8_rgb_to_screen16(expect, 0, 0, p, exact, DGX_VSCREEN_DITHER);
    CHECK(same(screen, expect));
    /* exact colors mixed into a table of 16 bits, and those of 16 bits into an exact one */
    CHECK(run(&tcl, "set c [dgx lut new {0 0}]\ndgx lut mix $c $l $m 0.5\ndgx vscreen copy $p &screen -lut $c\ndgx lut fill $c {0 0xff8040}\n"
                    "dgx lut mix $m $c 0 0\nputs [format %06x [dgx lut get $m 3]]\n") && said("ff8242\n"));
    dgx_lut_mix(lut, 0, 256, exact, other, 128);
    dgx_vscreen8_to_screen16(expect, 0, 0, p, lut, 0);
    CHECK(same(screen, expect));
    /* a vector of the scripts is such a table, and a layer takes one as its colors of 16 bits */
    CHECK(run(&tcl, "set v [vector new rgb888 256]\ndgx lut fill $v {0 0x112233}\nputs [format %06x [dgx lut get $v 9]]\n"
                    "set s [dgx vscreen new 8 8]\nset q [dgx vscreen new 8 8 -bits 8]\ndgx fill $q 0x050505\nset o [dgx overlay new $s $q 0 0 $v]\n"
                    "set u [dgx vscreen new 8 8]\ndgx vscreen copy $u $s\nputs [format %06x [dgx pixel get $s 1 1]]\ndgx overlay destroy $o\n") &&
          said("112233\n102031\n"));
    /* what the word is not for */
    CHECK(run(&tcl, "puts [catch {dgx vscreen copy $p &screen -lut $c -dither} e]:$e\nputs [catch {dgx quad &screen {0 0 9 0 9 9 0 9} $p -dither} e]:$e\n"
                    "puts [catch {dgx vscreen copy $p &screen -lut $l -dither -scale 1.5} e]:$e\n") &&
          said("1:-dither takes a table of exact colors by -lut, one of dgx lut new -rgb888\n"
               "1:-dither takes a table of exact colors by -lut, one of dgx lut new -rgb888\n1:-dither is for a whole -scale, not 1.5\n"));
    /* the example of docs/tcl-reference: neighbours of a row differ, as in no table of 16 bits */
    CHECK(run(&tcl, "set card [dgx vscreen new 120 80 -bits 8]\ndgx rect $card 0 0 120 80 0xff -fill -linear {0 0 0 80 0x808080}\n"
                    "set shade [dgx lut new {0 0x000005 255 0x505050} -rgb888]\ndgx vscreen copy $card &screen 0 0 -lut $shade -dither\n"
                    "set n 0\nfor {set y 0} {$y < 16} {incr y} {incr n [expr {[dgx pixel get &screen 0 $y] != [dgx pixel get &screen 1 $y]}]}\n"
                    "puts [expr {$n > 8}]\n") && said("1\n"));
    dgx_screen_destroy(&p);
    CHECK(!error[0]);
    done(&tcl);
    CHECK(pixels.used == 0);
}

/* a table of colors is a vector of 256 colors of rgb565: the commands vector change one, and -lut takes any such vector */
static void test_lut_vector(void)
{
    static const uint16_t   flash[256] = {[5] = 0x1234};
    static uint16_t         ram[256]   = {[5] = 0x4321};
    static dgx_tcl_vector_t constant   = DGX_TCL_VECTOR_CONST(DGX_TCL_VECTOR_RGB565, flash, 256);
    static dgx_tcl_vector_t open       = DGX_TCL_VECTOR(DGX_TCL_VECTOR_RGB565, ram, 256);
    dgx_tcl_t               tcl;
    uint16_t                lut[256];
    dgx_tcl_memory_t        pixels = DGX_TCL_MEMORY_HEAP(8192);
    clear();
    CHECK(setup(&tcl, 8192));
    dgx_tcl_draw_memory(&pixels);
    CHECK(run(&tcl, "set l [dgx lut new {0 0x000000 255 0xff0000}]\nset p [dgx vscreen new 16 10 -bits 8]\ndgx fill $p 0x808080\n"
                    "puts \"[vector size $l] [format %06x $l(255)] [expr {$l(255) == [dgx lut get $l 255]}]\"\n") &&
          said("256 ff0000 1\n"));
    dgx_screen_t *p = dgx_vscreen_init(16, 10, 8, DgxScreenRGB);
    dgx_fill_rectangle(p, 0, 0, 16, 10, dgx_screen_rgb(p, 0x80, 0x80, 0x80));
    /* changed by an element and by vector for, it draws so */
    CHECK(run(&tcl, "set l(128) 0x00ff00\ndgx vscreen copy $p &screen -lut $l\n"));
    memset(lut, 0, sizeof lut);
    for (int i = 0; i < 256; i++)
        lut[i] = 0x07e0;
    dgx_vscreen8_to_screen16(expect, 0, 0, p, lut, 0);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "vector for $l i {$i << 16 | 0x4080}\nputs [format %06x [dgx lut get $l 255]]\ndgx vscreen copy $p &screen 20 0 -lut $l\n") && said("ff4184\n"));
    for (int i = 0; i < 256; i++)
        lut[i] = (uint16_t)dgx_rgb_to_16((uint8_t)i, 0x40, 0x80);
    dgx_vscreen8_to_screen16(expect, 20, 0, p, lut, 0);
    CHECK(same(screen, expect));
    /* a vector a script made is a table for every command that takes one, and so is a part of 256 elements */
    CHECK(run(&tcl, "set v [vector new rgb565 512]\nset w [vector part $v 256 256]\ndgx lut fill $w {0 0x0000ff}\ndgx lut set $w 3 0xffffff\n"
                    "puts \"[format %06x $v(256)] [format %06x $v(259)] $v(255)\"\ndgx vscreen copy $p &screen 0 12 -lut $w\n"
                    "dgx quad &screen {30 12 46 12 46 22 30 22} $p 0 0 16 10 -lut $w\n") &&
          said("0000ff ffffff 0\n"));
    for (int i = 0; i < 256; i++)
        lut[i] = 0x001f;
    lut[3] = 0xffff;
    dgx_vscreen8_to_screen16(expect, 0, 12, p, lut, 0);
    dgx_vscreen8_region_to_screen16(expect, 30, 12, p, 0, 0, 16, 10, lut, 0);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "set o [dgx overlay new &screen $p 0 30 $w]\ndgx overlay destroy $o\nset g [dgx glow new 20 20 3 -lut $w]\n"
                    "set rows [vector new rgb565 {16 16}]\ndgx vscreen copy $p &screen -lut $rows\n"));
    /* one the program lends: changed when it may be, only read when it is constant */
    CHECK(dgx_tcl_ref_add(&tcl, "&flash", &dgx_tcl_vector_vector_type, &constant) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&ram", &dgx_tcl_vector_vector_type, &open) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [format %06x [dgx lut get &flash 5]]\ndgx vscreen copy $p &screen -lut &flash\ndgx lut set &ram 5 0xffffff\n") && said("1045a5\n"));
    CHECK(ram[5] == 0xffff && ram[4] == 0);
    CHECK(run(&tcl, "puts [catch {dgx lut set &flash 5 0} e]:$e\nputs [catch {dgx lut fill &flash {0 0}} e]:$e\n") &&
          said("1:the vector is constant\n1:the vector is constant\n"));
    CHECK(run(&tcl, "puts [catch {dgx lut destroy &ram} e]:$e\n") && said("1:\"&ram\" is the program's and cannot be destroyed\n"));
    /* no other vector is one */
    CHECK(run(&tcl, "set a [vector new uint8 256]\nset b [vector new rgb565 16]\nset c [vector part [vector new rgb565 {32 16}] {0 0} {16 16}]\n"
                    "foreach v \"$a $b $c\" {puts [catch {dgx vscreen copy $p &screen -lut $v} e]:$e}\n"
                    "puts [catch {dgx lut set $a 0 0} e]:$e\nputs [catch {dgx lut get $b 0} e]:$e\nputs [catch {dgx lut destroy $b} e]:$e\nputs [vector size $b]\n") &&
          said("1:a table of colors is a vector of rgb565 or rgb888 of 256 elements, one after another\n"
               "1:a table of colors is a vector of rgb565 or rgb888 of 256 elements, one after another\n"
               "1:a table of colors is a vector of rgb565 or rgb888 of 256 elements, one after another\n"
               "1:a table of colors is a vector of rgb565 or rgb888 of 256 elements, one after another\n"
               "1:a table of colors is a vector of rgb565 or rgb888 of 256 elements, one after another\n"
               "1:a table of colors is a vector of rgb565 or rgb888 of 256 elements, one after another\n16\n"));
    /* vector destroy lets a table go too, its memory after the last part of it */
    CHECK(run(&tcl, "dgx vscreen destroy $p\nset g {}\n"));
    const size_t held = pixels.used;
    CHECK(run(&tcl, "set part [vector part $l 0 4]\nvector destroy $l\nputs [catch {dgx lut get $l 0}]\nputs [format %06x $part(1)]\n") && said("1\n004184\n"));
    CHECK(held > 512 && pixels.used == held);
    CHECK(run(&tcl, "vector destroy $part\n") && pixels.used == 0);
    dgx_screen_destroy(&p);
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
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
    CHECK(pixels.used >= 512 && pixels.used <= 592);
    /* and an exact one the colors as the file has them */
    snprintf(want, sizeof want, "0 %u 0\n", (unsigned)((uint32_t)set_file.palette[4] << 16 | (uint32_t)set_file.palette[5] << 8 | set_file.palette[6]));
    CHECK(run(&tcl, "set e [dgx image lut &set -rgb888]\nputs \"[dgx lut get $e 0] [dgx lut get $e 2] [dgx lut get $e 3]\"\n") && said(want));
    CHECK(run(&tcl, "dgx fill &screen 0x204060\ndgx image draw &screen 5 6 &set -index 2 -scale 3 -lut $e\ndgx lut destroy $e\n"));
    dgx_image_blit_t own = {.scale = 3, .colors = colors, .alpha = alpha};
    dgx_fill_rectangle(expect, 0, 0, 64, 48, rgb(expect, 0x204060));
    CHECK(dgx_image_blit(expect, 5, 6, &image, &own) == ESP_OK && same(screen, expect));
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
    CHECK(refused(&cmds, "dgx line &screen 0 0 1 1\n", "wrong # args: should be \"dgx line screen x0 y0 x1 y1 color ?-width value? ?-round? ?-soft? ?-opacity value? ?-paper value? ?-linear value? ?-radial value? ?-dither? ?-dash value? ?-bits value? ?-bg value?\""));
    CHECK(refused(&cmds, "dgx fill &screen red\n", "expected integer but got \"red\""));
    CHECK(refused(&cmds, "dgx circle &screen 1 2 3 4 -fil\n", "bad option \"-fil\": must be -fill, -soft, -opacity, -paper, -linear, -radial, or -dither"));
    CHECK(refused(&cmds, "dgx circle &screen 1 2 3 4 5\n", "wrong # args: should be \"dgx circle screen x y radius color ?-fill? ?-soft? ?-opacity value? ?-paper value? ?-linear value? ?-radial value? ?-dither?\""));
    CHECK(refused(&cmds, "dgx text draw &screen 0 0 hi -font title\n", "expected reference to font but got \"title\""));
    /* the options are words of the script as they are: a flag from a variable is a value, here one too many */
    CHECK(refused(&cmds, "set f -fill\ndgx rect &screen 0 0 1 1 0 $f\n", "wrong # args: should be \"dgx rect screen x y width height color ?-fill? ?-radius value? ?-soft? ?-opacity value? ?-paper value? ?-linear value? ?-radial value? ?-dither?\""));
    CHECK(!strncmp(compiled(&cmds, "dgx arcs &screen\n"), "unknown or ambiguous subcommand \"arcs\": must be arc,", 52));
    CHECK(refused(&cmds, "dgx vscreen new 1 1 -bits many\n", "expected integer but got \"many\""));
    /* the words of a group, told apart at build time */
    CHECK(refused(&cmds, "set l [dgx lut new {0 0}]\ndgx lut get $l\n", "wrong # args: should be \"dgx lut get lut place\""));
    CHECK(refused(&cmds, "dgx lut\n", "wrong # args: should be \"dgx lut subcommand ?arg ...?\""));
    CHECK(refused(&cmds, "dgx chart plot &screen &c\n", "unknown or ambiguous subcommand \"plot\": must be at, axis, axissize, draw, hide, new, pie, place, push, redraw, scale, "
                                                         "series, or values"));
    /* a build without screens in memory knows no command of them */
    CHECK(refused(&draw_only, "dgx fill &screen 0\n", ""));
    CHECK(refused(&draw_only, "dgx vscreen new 4 4\n", "unknown or ambiguous subcommand \"vscreen\": must be arc, batch, bezier, circle, clip, display, ellipse, fill, flush, line, pixel, polygon, "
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

/* expect cleared and a chart made in C drawn there */
static void clear_expect_chart(dgx_chart_t *c)
{
    dgx_fill_rectangle(expect, 0, 0, expect->width, expect->height, 0);
    CHECK(dgx_chart_draw(expect, c) == ESP_OK);
}

/* dgx chart values takes the values of a vector of numbers too */
static void test_chart_vector(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t draws = DGX_TCL_MEMORY_HEAP(0);
    int32_t          a[8];
    clear();
    CHECK(setup(&tcl, 8192));
    dgx_tcl_draw_memory(&draws);
    dgx_chart_series_t one = {.values = a, .kind = DGX_CHART_CURVE, .paint = {.color = rgb(expect, 0xff8000)}};
    dgx_chart_t        c   = {.x = 10, .y = 10, .w = 40, .h = 20, .series = &one, .series_count = 1, .count = 8, .min = {-10}, .max = {100}};
    CHECK(run(&tcl, "set c [dgx chart new 10 10 40 20 8 -min -10 -max 100]\ndgx chart series $c curve 0xff8000\n"));
    static const char *const kinds[] = {"int8", "uint8", "int16", "int32", "float", "uint16", "uint4", "uint1"};
    char                     text[256];
    for (size_t k = 0; k < sizeof kinds / sizeof *kinds; k++) {
        /* a float loses its fraction, as in vector copy */
        snprintf(text, sizeof text, "set v [vector new %s 8]\nvector for $v i {$i * %s + %d}\ndgx chart values $c 0 $v\ndgx chart draw &screen $c\n", kinds[k],
                 k == 4 ? "9.75" : "9", (int)k);
        CHECK(run(&tcl, text));
        for (int i = 0; i < 8; i++)
            a[i] = k == 4 ? (int32_t)((float)i * 9.75f + 4.0f) : (i * 9 + (int32_t)k) & (k == 6 ? 15 : k == 7 ? 1 : -1);
        clear_expect_chart(&c);
        CHECK(same(screen, expect));
    }
    /* after values were pushed the first is still the oldest; a rectangle of rows goes row by row */
    CHECK(run(&tcl, "dgx chart push &screen $c 1\ndgx chart push &screen $c 2\ndgx chart push &screen $c 3\n"
                    "set r [vector new int32 {4 3}]\nvector for $r {x y} {$x * 7 - $y * 5 + 3}\nset s [vector part $r {1 1} {2 2}]\n"
                    "set v [vector new int16 {4 2}]\nvector set $v 0 {90 -2147483648 5 77 -7 60 31 2}\ndgx chart values $c 0 $v\n"));
    a[0] = 90, a[1] = 0, a[2] = 5, a[3] = 77, a[4] = -7, a[5] = 60, a[6] = 31, a[7] = 2;
    CHECK(run(&tcl, "dgx chart draw &screen $c\n"));
    clear_expect_chart(&c);
    CHECK(same(screen, expect));
    /* no value there: the least int32 */
    CHECK(run(&tcl, "set v [vector new int32 8]\nvector for $v i {$i == 3 ? -2147483648 : $i * 5}\ndgx chart values $c 0 $v\ndgx chart draw &screen $c\n"));
    for (int i = 0; i < 8; i++)
        a[i] = i == 3 ? DGX_CHART_GAP : i * 5;
    clear_expect_chart(&c);
    CHECK(same(screen, expect));
    /* the errors leave the values as they were */
    CHECK(run(&tcl, "puts [catch {dgx chart values $c 0 $s} e]:$e\nputs [catch {dgx chart values $c 0 [vector new rgb565 8]} e]:$e\n"
                    "puts [catch {dgx chart values $c 0 &font} e]:$e\nputs [catch {dgx chart values $c 1 $v} e]:$e\ndgx chart draw &screen $c\n") &&
          said("1:4 values to a chart of 8 places\n1:the values of a chart are numbers, not colors\n1:1 values to a chart of 8 places\n"
               "1:no series 1: the chart has 1, from 0\n"));
    CHECK(same(screen, expect));
    /* a list is read as one: no text of it is made to see whether it is a reference */
    CHECK(run(&tcl, "set c2 [dgx chart new 0 0 60 20 400]\ndgx chart series $c2 line 0xffffff\nset long {}\n"
                    "for {set i 0} {$i < 400} {incr i} {lappend long [expr {$i * 1000}]}\n"));
    static const char *const scripts[] = {"dgx chart hide $c2 0 no\n", "dgx chart values $c2 0 $long\n"};
    size_t                   peaks[2];
    for (int i = 0; i < 2; i++) {
        memory.peak = memory.used;
        CHECK(run(&tcl, scripts[i]));
        peaks[i] = memory.peak - memory.used;
    }
    CHECK(peaks[1] < peaks[0] + 1000);
    /* the vector stays the script's: what changes in it later is not in the chart */
    CHECK(run(&tcl, "vector fill $v 1\ndgx chart draw &screen $c\nvector destroy $v\ndgx chart draw &screen $c\n") && same(screen, expect));
    done(&tcl);
    CHECK(draws.used == 0);
    dgx_tcl_draw_memory(NULL);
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

/* the box of what is not black on a screen, as dgx morph size writes it from a place */
static void painted(dgx_screen_t *s, int box[4])
{
    int l = s->width, t = s->height, r = -1, b = -1;
    for (int y = 0; y < s->height; y++)
        for (int x = 0; x < s->width; x++) {
            if (!pixel(s, x, y)) continue;
            if (x < l) l = x;
            if (x > r) r = x;
            if (y < t) t = y;
            if (y > b) b = y;
        }
    box[0] = l, box[1] = t, box[2] = r + 1, box[3] = b + 1;
}

/* whole texts: every letter is the morph of its two characters, on its way from its place in the one text to that in the other */
static void test_morph_texts(void)
{
    static const float       times[] = {0, 0.3f, 0.5f, 1};
    static const char *const by[]    = {"order", "cells"};
    dgx_tcl_t                tcl;
    char                     text[320];
    int                      l, t, w, h, box[4];
    CHECK(setup(&tcl, 0));

    /* 12:59 into 13:00, all at once, then one after another: the last ends at 1, and a letter that stays has no turn */
    for (int k = 0; k < 4; k++) {
        clear();
        snprintf(text, sizeof text, "dgx morph draw &screen 2 30 [dgx morph new 12:59 13:00] %g -scale 2\n", (double)times[k]);
        CHECK(run(&tcl, text));
        for (int i = 0; i < 5; i++) order_on(expect, &GLCD5x7, (uint32_t)"12:59"[i], (uint32_t)"13:00"[i], times[k], 2 + 12 * i, 30, 2, 2, 0xffffff);
        CHECK(same(screen, expect));
        clear();
        snprintf(text, sizeof text, "dgx morph draw &screen 2 30 [dgx morph new 12:59 13:00] %g -scale 2 -stagger 0.5\n", (double)times[k]);
        CHECK(run(&tcl, text));
        for (int i = 0, turn = 0; i < 5; i++) {
            float at = times[k] * 2 - 0.5f * (float)turn;
            if (i != 0 && i != 2) turn++;
            else at = 0;
            order_on(expect, &GLCD5x7, (uint32_t)"12:59"[i], (uint32_t)"13:00"[i], at < 0 ? 0 : at > 1 ? 1 : at, 2 + 12 * i, 30, 2, 2, 0xffffff);
        }
        CHECK(same(screen, expect));
    }

    done(&tcl);

    /* either end looks as dgx text draw has it, in a font whose characters are of different widths too, and the size holds every frame */
    static const struct {
        const char *font, *from, *to;
        int         x;
    } texts[] = {{"&font", "abc", "Hello", 2}, {"&font", "Hello", "", 2}, {"&dots", "1:1", "20", 2}};
    for (size_t k = 0; k < sizeof texts / sizeof texts[0]; k++)
        for (int m = 0; m < 2; m++) {
            CHECK(setup(&tcl, 0) && dgx_tcl_ref_add(&tcl, "&dots", &dgx_tcl_draw_font_type, (void *)&CasusDotView) == DGX_TCL_OK);
            snprintf(text, sizeof text, "set m [dgx morph new {%s} {%s} -font %s -by %s]\nputs [dgx morph size $m -dot 3]\n", texts[k].from, texts[k].to,
                     texts[k].font, by[m]);
            CHECK(run(&tcl, text));
            CHECK(sscanf(out, "%d %d %d %d", &l, &t, &w, &h) == 4 && w > 0 && h > 0);
            out[0] = 0;
            for (int f = 0; f <= 8; f++) {
                clear();
                snprintf(text, sizeof text, "dgx morph draw &screen %d 40 $m %g -dot 3 -stagger 0.25\n", texts[k].x, f / 8.0);
                CHECK(run(&tcl, text));
                painted(screen, box);
                if (box[2] > box[0])
                    CHECK(box[0] >= texts[k].x + l && box[1] >= 40 + t && box[2] <= texts[k].x + l + w && box[3] <= 40 + t + h);
            }
            for (int end = 0; end < 2; end++) {
                const char *const word = end ? texts[k].to : texts[k].from;
                clear();
                snprintf(text, sizeof text, "dgx morph draw &screen %d 40 $m %d\n", texts[k].x, end);
                CHECK(run(&tcl, text));
                const dgx_font_context_t ctx = {.scr = expect, .font = k == 2 ? &CasusDotView : &GLCD5x7, .color = rgb(expect, 0xffffff)};
                dgx_font_draw(&ctx, texts[k].x, 40, word);
                CHECK(same(screen, expect));
            }
            done(&tcl);
        }
    CHECK(setup(&tcl, 0) && dgx_tcl_ref_add(&tcl, "&pen", &dgx_tcl_draw_font_type, (void *)&font0ss) == DGX_TCL_OK);

    /* strokes, letter by letter, each at its own time; joined or not */
    for (int joined = 0; joined < 2; joined++) {
        dgx_hw_morph_text_t *m   = dgx_hw_morph_text_create(&font0ss, "min", "man", joined);
        dgx_hw_context_t     ctx = {.scr = expect, .scale_x = 0.2f, .width = 2, .color = rgb(expect, 0xffffff)};
        size_t               changed = 0, turn = 0;
        CHECK(m);
        for (size_t i = 0; i < m->length; i++) changed += m->letters[i] && m->letters[i]->changes;
        CHECK(changed > 1);
        clear();
        snprintf(text, sizeof text, "set m [dgx morph new min man -font &pen%s]\ndgx morph draw &screen 2 30 $m 0.5 -scale 0.2 -width 2 -stagger 0.5\n",
                 joined ? " -joined" : "");
        CHECK(run(&tcl, text));
        memset(box, 0, sizeof box);
        for (size_t i = 0; i < m->length; i++) {
            float at = 0.5f;
            if (m->letters[i]->changes) at = 0.5f * (1 + 0.5f * (float)(changed - 1)) - 0.5f * (float)turn++;
            dgx_hw_morph_draw_with(&ctx, 2, 30, m->letters[i], at < 0 ? 0 : at > 1 ? 1 : at);
            CHECK(dgx_hw_morph_bounds(&ctx, m->letters[i], &l, &t, &w, &h));
            if (!i || l < box[0]) box[0] = l;
            if (!i || t < box[1]) box[1] = t;
            if (!i || l + w > box[2]) box[2] = l + w;
            if (!i || t + h > box[3]) box[3] = t + h;
        }
        CHECK(same(screen, expect));
        snprintf(text, sizeof text, "%d %d %d %d\n", box[0], box[1], box[2] - box[0], box[3] - box[1]);
        CHECK(run(&tcl, "puts [dgx morph size $m -scale 0.2 -width 2]\n") && said(text));
        dgx_hw_morph_text_destroy(&m);
    }
    /* nothing takes no place */
    CHECK(run(&tcl, "puts [dgx morph size [dgx morph new {} {}]]\nputs [dgx morph size [dgx morph new {} {} -font &pen]]\n") && said("0 0 0 0\n0 0 0 0\n"));
    done(&tcl);
}

/* a glow gets the dots of morphs, and shows frame after frame as dgx_morph_glow_present() does */
static void test_glow(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(0);
    char             text[200];
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&pixels);
    static const int depths[] = {16, 18, 24};
    CHECK(run(&tcl, "set hot [dgx lut new {0 0 128 0xff8040 255 0xffffff}]\nset m [dgx morph new 47 58]\n"));
    for (int k = 0; k < 3; k++) {
        const int     bits = depths[k], passes = k; /* no blur, one pass, two */
        uint32_t      colors[256];
        dgx_screen_t *got = dgx_vscreen_init(64, 48, bits, DgxScreenRGB), *want = dgx_vscreen_init(64, 48, bits, DgxScreenRGB);
        snprintf(text, sizeof text, "&s%d", bits);
        CHECK(got && want && dgx_tcl_ref_add(&tcl, text, &dgx_tcl_draw_screen_type, got) == DGX_TCL_OK);
        dgx_morph_glow_t *g = dgx_morph_glow_create(60, 40, 3, (uint8_t)bits);
        CHECK(g);
        if (k) {
            uint16_t table[256];
            dgx_lut_gradient(table, 0, 129, 0, 0xff8040);
            dgx_lut_gradient(table, 128, 128, 0xff8040, 0xffffff);
            for (int i = 0; i < 256; i++) {
                const int r = table[i] >> 11, gr = table[i] >> 5 & 63, b = table[i] & 31;
                colors[i] = dgx_screen_rgb(want, (uint8_t)(r << 3 | r >> 2), (uint8_t)(gr << 2 | gr >> 4), (uint8_t)(b << 3 | b >> 2));
            }
            dgx_morph_glow_set_lut(g, colors);
            CHECK(dgx_morph_glow_set_filter(g, dgx_morph_glow_blur, (void *)&passes) == ESP_OK);
        }
        snprintf(text, sizeof text, "set g [dgx glow new 60 40 3 -bits %d -blur %d%s]\n", bits, passes, k ? " -lut $hot" : "");
        CHECK(run(&tcl, text));
        for (int f = 0; f < 4; f++) {
            const float t = (float)f / 3;
            if (f == 3) {
                CHECK(run(&tcl, "dgx glow clear $g\n"));
                dgx_morph_glow_reset(g);
            }
            snprintf(text, sizeof text, "dgx morph draw $g 4 30 $m %g -scale 3\ndgx glow show $g &s%d 2 5%s\n", (double)t, bits, f == 3 ? "" : f ? " 0.6" : " 0.2");
            CHECK(run(&tcl, text));
            for (int i = 0; i < 2; i++) {
                dgx_morph_glyph_t *l = dgx_morph_glyph_create(&GLCD5x7, (uint32_t)"47"[i], (uint32_t)"58"[i]);
                dgx_morph_glyph_draw(l, t, 4 + 18 * i, 30, 3, dgx_morph_glow_dot, g);
                dgx_morph_glyph_destroy(&l);
            }
            CHECK(dgx_morph_glow_present(g, f == 3 ? 1 : f ? 0.6f : 0.2f, want, 2, 5) == ESP_OK);
            CHECK(same(got, want) && pixel(got, 2, 5) == pixel(want, 2, 5));
        }
        int box[4];
        painted(got, box);
        CHECK(box[0] < box[2]);
        dgx_morph_glow_destroy(&g);
        /* its screens are of its depth */
        if (bits != 16) {
            snprintf(text, sizeof text, "puts [catch {dgx glow show $g &screen 0 0} e]:$e\n");
            CHECK(run(&tcl, text));
            snprintf(text, sizeof text, "1:the glow is of %d bits and the screen of 16: -bits of dgx glow new sets them\n", bits);
            CHECK(said(text));
        }
        snprintf(text, sizeof text, "&s%d", bits);
        CHECK(dgx_tcl_ref_remove(&tcl, text) == DGX_TCL_OK);
        dgx_screen_destroy(&got);
        dgx_screen_destroy(&want);
    }
    /* far off the screen nothing is drawn; a glow is let go with its last reference */
    clear();
    CHECK(run(&tcl, "set g [dgx glow new 20 20 2]\ndgx morph draw $g 2147483647 0 $m 0\ndgx morph draw $g 0 15 $m 0\n"
                    "foreach x {-2147483648 -40000 40000 2147483647} {dgx glow show $g &screen $x 0}\nunset g\n") &&
          same(screen, expect) && !error[0]);
#define SAYS(command, message) CHECK(run(&tcl, "puts [catch {" command "} e]:$e\n") && said("1:" message "\n"))
    CHECK(dgx_tcl_ref_add(&tcl, "&pen", &dgx_tcl_draw_font_type, (void *)&font0ss) == DGX_TCL_OK);
    CHECK(run(&tcl, "set g [dgx glow new 20 20 2]\nset s [dgx morph new 4 5 -font &pen]\n"));
    SAYS("dgx glow new 0 5 2", "bad size 0x5: a glow is from 1x1 to 4096x4096");
    SAYS("dgx glow new 5 4097 2", "bad size 5x4097: a glow is from 1x1 to 4096x4096");
    SAYS("dgx glow new 5 5 0", "bad cell 0: must be from 1 to 255");
    SAYS("dgx glow new 5 5 2 -blur 17", "bad blur 17: must be from 0 to 16");
    SAYS("dgx glow new 5 5 2 -bits 8", "bad bits 8: a glow is of 16, 18, or 24");
    SAYS("dgx morph draw $g 0 0 $s 0", "a glow takes a morph of dots: strokes are drawn on a screen");
    SAYS("dgx morph draw $g 0 0 $m 0 -color 0xffffff", "a glow has the size of its dots and the colors of its -lut: no -dot and no -color");
    SAYS("dgx morph draw $g 0 0 $m 0 -dot 3", "a glow has the size of its dots and the colors of its -lut: no -dot and no -color");
    SAYS("dgx morph draw &screen 0 0 $m 0 -soft", "-soft is for a morph of strokes: dots are soft as they are");
    SAYS("dgx morph draw &screen 0 0 $s 0 -soft", "-soft draws on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut");
#undef SAYS
    done(&tcl);
    CHECK(!pixels.used);

    /* the soft edge of the strokes, on a screen of 8 bits, within what the size tells */
    dgx_screen_t *ink = dgx_vscreen_init(64, 48, 8, DgxScreenRGB), *want = dgx_vscreen_init(64, 48, 8, DgxScreenRGB);
    CHECK(setup(&tcl, 0) && ink && want && dgx_tcl_ref_add(&tcl, "&ink", &dgx_tcl_draw_screen_type, ink) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&pen", &dgx_tcl_draw_font_type, (void *)&font0ss) == DGX_TCL_OK);
    dgx_hw_morph_t        *a    = dgx_hw_morph_create(&font0ss, "4", "5", false);
    static const int       pens[] = {0, 1, 2, 5};
    for (int k = 0; k < 4; k++) {
        const dgx_hw_context_t ctx = {.scr = want, .scale_x = 0.4f, .width = (pens[k] ? pens[k] : 1) | DGX_PEN_SOFT, .color = 255};
        int                    box[4], l, t, w, h;
        char                   width[20] = "";
        if (pens[k]) snprintf(width, sizeof width, " -width %d", pens[k]);
        dgx_fill_rectangle(want, 0, 0, 64, 48, 0);
        dgx_hw_morph_draw_with(&ctx, 20, 40, a, 0.3f);
        snprintf(text, sizeof text, "dgx fill &ink 0\nset m [dgx morph new 4 5 -font &pen]\ndgx morph draw &ink 20 40 $m 0.3 -scale 0.4 -soft%s\n", width);
        CHECK(run(&tcl, text) && same(ink, want));
        snprintf(text, sizeof text, "dgx morph draw &ink 20 40 $m 0 -scale 0.4 -soft%s\ndgx morph draw &ink 20 40 $m 1 -scale 0.4 -soft%s\n"
                 "puts [dgx morph size $m -scale 0.4%s]\n", width, width, width);
        CHECK(run(&tcl, text) && sscanf(out, "%d %d %d %d", &l, &t, &w, &h) == 4);
        out[0] = 0;
        painted(ink, box);
        CHECK(box[0] >= 20 + l && box[1] >= 40 + t && box[2] <= 20 + l + w && box[3] <= 40 + t + h);
        if (!(box[0] >= 20 + l && box[1] >= 40 + t && box[2] <= 20 + l + w && box[3] <= 40 + t + h))
            fprintf(stderr, "soft %d: %d %d %d %d in %d %d %d %d\n", pens[k], box[0], box[1], box[2], box[3], 20 + l, 40 + t, 20 + l + w, 40 + t + h);
        snprintf(text, sizeof text, "dgx fill &ink 0\ndgx writing draw &ink 20 40 47 -font &pen -scale 0.3 -soft%s\nputs [dgx writing size 47 -font &pen -scale 0.3%s]\n", width, width);
        CHECK(run(&tcl, text) && sscanf(out, "%d %d %d %d", &l, &t, &w, &h) == 4);
        out[0] = 0;
        painted(ink, box);
        CHECK(box[0] >= 20 + l && box[1] >= 40 + t && box[2] <= 20 + l + w && box[3] <= 40 + t + h);
    }
    dgx_hw_morph_destroy(&a);
    done(&tcl);
    dgx_tcl_draw_memory(NULL);
    dgx_screen_destroy(&ink);
    dgx_screen_destroy(&want);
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
    SAYS("dgx morph new 1 2 -joined", "-joined is for a handwritten font");
    SAYS("dgx morph draw &screen 0 0 $m 0 -stagger -1", "bad stagger -1.0: must be from 0 to 100");
    SAYS("dgx morph draw &screen 0 0 $m 0 -stagger 101", "bad stagger 101.0: must be from 0 to 100");
    SAYS("dgx morph size $m -scale 1.5", "bad scale 1.5: must be a whole number from 1 to 255 for a morph of dots");
    SAYS("dgx morph size $m -width 2", "-width is for a morph of strokes: the size of the dots is -dot");
    SAYS("dgx morph new 1 2 -by strokes", "the font has no strokes: its characters morph -by order, -by cells, or -by life");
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
    CHECK(refused(&cmds, "dgx morph nwe 4 5\n", "unknown or ambiguous subcommand \"nwe\": must be draw, new, picture, or size"));
    CHECK(refused(&cmds, "dgx morph new 4\n", "wrong # args: should be \"dgx morph new from to ?-font value? ?-by value? ?-joined? ?-radius value? ?-merge? ?-mergeradius value?\""));
    CHECK(refused(&cmds, "dgx morph new 4 5 -scale 2\n", "bad option \"-scale\": must be -font, -by, -joined, -radius, -merge, or -mergeradius"));
    CHECK(refused(&cmds, "dgx morph new 4 5 -by dots\n", "bad by \"dots\": must be order, cells, strokes, or life"));
    dgx_screen_destroy(&bw);
    /* a morph goes with its last reference, and with the interpreter */
    CHECK(run(&tcl, "proc f {} { set m [dgx morph new 1 2 -by cells]; return $m }\nfor {set i 0} {$i < 20} {incr i} {set k [f]}\nunset k\n") && !error[0]);
    done(&tcl);
}

/* a picture with no symmetry: dots of many values, holes of value 0 among them, and slanted edges for the smoothing */
static void dots_of(dgx_screen_t *s)
{
    for (int y = 0; y < s->height; y++)
        for (int x = 0; x < s->width; x++) dgx_set_pixel(s, x, y, x > y ? (uint32_t)(x * 37 + y * 11 + 1) : (x + y) % 3 ? 0xc8u : 0u);
}

/* what lies under a copy, on both screens */
static void under_both(void)
{
    for (int y = 0; y < screen->height; y++)
        for (int x = 0; x < screen->width; x++) {
            const uint32_t c = (uint32_t)(x * 1031 + y * 517) & 0xffffu;
            dgx_set_pixel(screen, x, y, c);
            dgx_set_pixel(expect, x, y, c);
        }
}

/* the words of a copy of the picture &p, of 16 bits, or &i, of 8, against the flags of C for the same */
static bool copied(dgx_tcl_t *tcl, const char *words, dgx_screen_t *from, const uint16_t *lut, int x, int y, int u, int v, int w, int h, uint32_t flags)
{
    char text[160];
    snprintf(text, sizeof text, "dgx vscreen copy %s\n", words);
    under_both();
    const esp_err_t err = lut ? dgx_vscreen8_region_to_screen16(expect, x, y, from, u, v, w, h, lut, flags)
                              : dgx_vscreen_region_to_screen(expect, x, y, from, u, v, w, h, flags);
    return err == ESP_OK && run(tcl, text) && same(screen, expect);
}

static void test_copy_options(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
    uint16_t      colors[256];
    dgx_screen_t *p = dgx_vscreen_init(12, 9, 16, DgxScreenRGB), *i = dgx_vscreen_init(12, 9, 8, DgxScreenRGB);
    dgx_screen_t  panel = {.width = 10, .height = 10, .color_bits = 16, .screen_subtype = DgxPhysicalScreenWithBus, .get_pixel = NULL};
    CHECK(p && i);
    dots_of(p);
    dots_of(i);
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&memory);
    CHECK(dgx_tcl_ref_add(&tcl, "&p", &dgx_tcl_draw_screen_type, p) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&i", &dgx_tcl_draw_screen_type, i) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&panel", &dgx_tcl_draw_screen_type, &panel) == DGX_TCL_OK);

    CHECK(copied(&tcl, "&p &screen 3 2 -scale 1.5", p, NULL, 3, 2, 0, 0, 12, 9, DGX_VSCREEN_SCALE(1.5)));
    CHECK(copied(&tcl, "&p &screen 3 2 -scale 3.0 -smooth none", p, NULL, 3, 2, 0, 0, 12, 9, DGX_VSCREEN_SCALE(3)));
    CHECK(copied(&tcl, "&p &screen 3 2 -scale 1.5 -smooth plain", p, NULL, 3, 2, 0, 0, 12, 9, DGX_VSCREEN_SCALE(1.5) | DGX_VSCREEN_SMOOTH));
    CHECK(copied(&tcl, "&p &screen 3 2 -scale 3 -smooth sfx", p, NULL, 3, 2, 0, 0, 12, 9, DGX_VSCREEN_SCALE(3) | DGX_VSCREEN_SMOOTH_SFX));
    CHECK(copied(&tcl, "&p &screen 3 2 -opacity 100", p, NULL, 3, 2, 0, 0, 12, 9, DGX_VSCREEN_ALPHA(100)));
    CHECK(copied(&tcl, "&p &screen 3 2 -opacity 0", p, NULL, 3, 2, 0, 0, 12, 9, DGX_VSCREEN_ALPHA(0)));
    CHECK(copied(&tcl, "&p &screen 3 2 -from {4 1 5 6}", p, NULL, 3, 2, 4, 1, 5, 6, 0));
    /* a part past the edge of the source: what is left of it goes where the whole part would put it */
    CHECK(copied(&tcl, "&p &screen 3 2 -from {-2 -1 30 30} -scale 2", p, NULL, 3, 2, -2, -1, 30, 30, DGX_VSCREEN_SCALE(2)));
    CHECK(copied(&tcl, "&p &screen 3 2 -from {50 1 5 6}", p, NULL, 3, 2, 50, 1, 5, 6, 0));

    static const struct {
        const char              *word;
        dgx_output_orientation_t turn;
    } ways[] = {{"none", DgxOutputNormal},      {"90", DgxOutputRotate90CW},   {"180", DgxOutputRotate180},        {"270", DgxOutputRotate90CCW},
                {"mirrorx", DgxOutputMirrorX},  {"mirrory", DgxOutputMirrorY}, {"transpose", DgxOutputTranspose}, {"transverse", DgxOutputTransverse}};
    for (size_t k = 0; k < sizeof ways / sizeof ways[0]; k++) {
        char words[100];
        snprintf(words, sizeof words, "&p &screen 3 2 -turn %s -scale 2 -from {1 2 9 5} -transparent", ways[k].word);
        CHECK(copied(&tcl, words, p, NULL, 3, 2, 1, 2, 9, 5, DGX_VSCREEN_ORIENTED(ways[k].turn) | DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_TRANSPARENT));
    }
    /* clockwise, as the words say: the first pixel of the picture is at the top right */
    under_both();
    CHECK(run(&tcl, "dgx vscreen copy &p &screen 0 0 -turn 90\n"));
    CHECK(dgx_get_pixel(screen, 8, 0) == dgx_get_pixel(p, 0, 0) && dgx_get_pixel(screen, 8, 11) == dgx_get_pixel(p, 11, 0));

    /* through a table, with every option at once */
    dgx_lut_gradient(colors, 0, 256, 0x102030, 0xf0c040);
    CHECK(run(&tcl, "set lut [dgx lut new {0 0x102030 255 0xf0c040}]\n") && !error[0]);
    CHECK(copied(&tcl, "&i &screen 3 2 -lut $lut -scale 2 -smooth plain -turn 270 -opacity 90 -transparent -from {1 2 9 5}", i, colors, 3, 2, 1, 2, 9, 5,
                 DGX_VSCREEN_ORIENTED(DgxOutputRotate90CCW) | DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_SMOOTH | DGX_VSCREEN_ALPHA(90) | DGX_VSCREEN_TRANSPARENT));

    /* a mask over what lies there, and over a paper: colors between the paper and the ink, with the opacity in the ink */
    dgx_lut_gradient(colors, 0, 256, 0x40c0ff, 0x40c0ff);
    CHECK(copied(&tcl, "&i &screen 3 2 -mask 0x40c0ff", i, colors, 3, 2, 0, 0, 12, 9, DGX_VSCREEN_MASK));
    CHECK(copied(&tcl, "&i &screen 3 2 -mask 0x40c0ff -opacity 128 -scale 1.5", i, colors, 3, 2, 0, 0, 12, 9,
                 DGX_VSCREEN_MASK | DGX_VSCREEN_ALPHA(128) | DGX_VSCREEN_SCALE(1.5)));
    dgx_lut_gradient(colors, 0, 256, 0x200040, 0x40c0ff);
    CHECK(copied(&tcl, "&i &screen 3 2 -mask 0x40c0ff -paper 0x200040", i, colors, 3, 2, 0, 0, 12, 9, 0));
    /* half way: 0x20 and 0x40, 0 and 0xc0, 0x40 and 0xff, each by 128 of 255 */
    dgx_lut_gradient(colors, 0, 256, 0x200040, 0x3060a0);
    CHECK(copied(&tcl, "&i &screen 3 2 -mask 0x40c0ff -paper 0x200040 -opacity 128 -transparent", i, colors, 3, 2, 0, 0, 12, 9, DGX_VSCREEN_TRANSPARENT));
    dgx_lut_gradient(colors, 0, 256, 0x200040, 0x200040);
    CHECK(copied(&tcl, "&i &screen 3 2 -mask 0x40c0ff -paper 0x200040 -opacity 0", i, colors, 3, 2, 0, 0, 12, 9, 0));

    static const struct {
        const char *words, *error;
    } wrong[] = {
        {"&p &screen 0 0 -scale 2.5", "bad scale 2.5: must be 1.5 or a whole number from 1 to 255"},
        {"&p &screen 0 0 -scale 0", "bad scale 0.0: must be 1.5 or a whole number from 1 to 255"},
        {"&p &screen 0 0 -scale 1e30", "bad scale 1e+30: must be 1.5 or a whole number from 1 to 255"},
        {"&p &screen 0 0 -smooth sfx", "-smooth is for -scale 1.5, 2, 3 or 4, not 1.0"},
        {"&p &screen 0 0 -smooth plain -scale 5", "-smooth is for -scale 1.5, 2, 3 or 4, not 5.0"},
        {"&p &screen 0 0 -opacity 256", "bad opacity 256: must be from 0 to 255"},
        {"&p &screen 0 0 -opacity -1", "bad opacity -1: must be from 0 to 255"},
        {"&p &screen 0 0 -paper 0", "-paper is the color under a -mask"},
        {"&p &screen 0 0 -mask 0", "-mask puts a screen of 8 bits on one of 16, not one of 16 bits on one of 16"},
        {"&i &screen 0 0 -mask -2", "bad color -2: must be 0xRRGGBB, from 0 to 0xffffff"},
        {"&i &screen 0 0 -mask 1 -paper 0x1000000", "bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff"},
        {"&i &screen 0 0 -mask 1 -lut $lut", "-lut and -mask exclude each other"},
        {"&i &panel 0 0 -mask 1", "the display does not give its pixels back: give the color under the mask by -paper"},
        {"&p &screen 0 0 -from {1 2 3}", "bad part: must be {x y width height}"},
        {"&p &screen 0 0 -from {1 2 3 x}", "expected integer but got \"x\""},
    };
    for (size_t k = 0; k < sizeof wrong / sizeof wrong[0]; k++) {
        char text[200], line[140];
        snprintf(text, sizeof text, "puts [catch {dgx vscreen copy %s} e]:$e\n", wrong[k].words);
        snprintf(line, sizeof line, "1:%s\n", wrong[k].error);
        CHECK(run(&tcl, text) && said(line));
    }
    CHECK(refused(&cmds, "dgx vscreen copy &p &screen 0 0 -turn 45\n",
                  "bad turn \"45\": must be none, 90, 180, 270, mirrorx, mirrory, transpose, or transverse"));
    CHECK(refused(&cmds, "dgx vscreen copy &p &screen 0 0 -smooth xbr\n", "bad smooth \"xbr\": must be none, plain, or sfx"));
    done(&tcl);
    CHECK(memory.used == 0);
    dgx_tcl_draw_memory(NULL);
    dgx_screen_destroy(&p);
    dgx_screen_destroy(&i);
}

/* ---- A layer over a screen ------------------------------------------------- */

static void test_overlay(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(0);
    uint16_t         lut[256];
    uint8_t          shares[256];
    int              x, y, w, h;
    char             text[80];
    clear();
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&pixels);
    /* the same in C, on expect */
    dgx_screen_t *layer = dgx_vscreen_init(20, 10, 8, DgxScreenRGB), *back = dgx_vscreen_init(64, 48, 16, DgxScreenRGB);
    CHECK(layer && back);
    dgx_fill_rectangle(back, 0, 0, 64, 48, rgb(back, 0x204080));
    dgx_fill_rectangle(layer, 2, 2, 10, 5, 1);
    dgx_fill_rectangle(layer, 12, 2, 5, 5, 200);
    dgx_lut_gradient(lut, 0, 256, 0xff0000, 0x00ff00);

    CHECK(run(&tcl, "set back [dgx vscreen new 64 48]\ndgx fill $back 0x204080\nset layer [dgx vscreen new 20 10 -bits 8]\n"
                    "dgx rect $layer 2 2 10 5 0x010101 -fill\ndgx rect $layer 12 2 5 5 0xc8c8c8 -fill\n"
                    "set o [dgx overlay new &screen $layer 30 20 [dgx lut new {0 0xff0000 255 0x00ff00}] -opacity 160]\n"));
    CHECK(dgx_overlay_set(expect, layer, 30, 20, lut, 160) == ESP_OK);
    for (int k = 0; k < 4; k++) {
        /* the place changed is told once, and copied again it shows the layer */
        CHECK(dgx_overlay_take_dirty(expect, &x, &y, &w, &h));
        snprintf(text, sizeof text, "%d %d %d %d\n\n", x, y, w, h);
        CHECK(run(&tcl, "puts [dgx overlay dirty $o]\nputs [dgx overlay dirty $o]\n") && said(text));
        CHECK(run(&tcl, "dgx vscreen copy $back &screen\n"));
        dgx_vscreen_to_screen(expect, 0, 0, back, 0);
        CHECK(same(screen, expect) && pixel(screen, 35, 26) != pixel(screen, 0, 0));
        if (k == 0) {
            CHECK(run(&tcl, "dgx overlay opacity $o 40\n"));
            dgx_overlay_set(expect, layer, 30, 20, lut, 40);
        } else if (k == 1) {
            CHECK(run(&tcl, "dgx overlay move $o -5 40\n"));
            dgx_overlay_set(expect, layer, -5, 40, lut, 40);
            /* half of it is off the screen: the place seen is still there */
            CHECK(run(&tcl, "dgx overlay move $o 32 22\n"));
            dgx_overlay_set(expect, layer, 32, 22, lut, 40);
        } else if (k == 2) {
            CHECK(run(&tcl, "dgx pixel set $layer 0 0 0x808080\n"));
            dgx_set_pixel(layer, 0, 0, 128);
        }
    }
    /* taken away, it gives the place to be copied again, and the reference leads nowhere */
    dgx_overlay_clear(expect);
    CHECK(dgx_overlay_take_dirty(expect, &x, &y, &w, &h));
    snprintf(text, sizeof text, "%d %d %d %d\n1\n", x, y, w, h);
    CHECK(run(&tcl, "puts [dgx overlay destroy $o]\nputs [catch {dgx overlay dirty $o}]\n") && said(text) && !screen->overlay);
    CHECK(run(&tcl, "dgx vscreen copy $back &screen\n") && pixel(screen, 35, 26) == pixel(back, 0, 0));

    /* an opacity for some of the indices, on top of that of the layer */
    memset(shares, 255, sizeof shares);
    shares[1] = 60, shares[200] = 0;
    dgx_overlay_set(expect, layer, 30, 20, lut, 200);
    dgx_overlay_set_alphas(expect, shares);
    CHECK(run(&tcl, "set o [dgx overlay new &screen $layer 30 20 [dgx lut new {0 0xff0000 255 0x00ff00}] -opacity 200 -opacities {1 60 200 0}]\n"
                    "dgx vscreen copy $back &screen\n"));
    dgx_vscreen_to_screen(expect, 0, 0, back, 0);
    CHECK(same(screen, expect));
    dgx_overlay_clear(expect);
    dgx_overlay_take_dirty(expect, &x, &y, &w, &h);

#define SAYS(command, message) CHECK(run(&tcl, "puts [catch {" command "} e]:$e\n") && said("1:" message "\n"))
    CHECK(run(&tcl, "set l [dgx lut new {0 0 255 0xffffff}]\nset deep [dgx vscreen new 8 8 -bits 24]\nset two [dgx vscreen new 8 8 -bits 8]\n"));
    SAYS("dgx overlay new &screen $two 0 0 $l", "the screen has a layer already");
    SAYS("dgx overlay new $back $layer 0 0 $l", "the layer lies over a screen already");
    SAYS("dgx overlay new $deep $two 0 0 $l", "a layer lies over a screen of 16 bits, and this one is of 24");
    SAYS("dgx overlay new $back $back 0 0 $l", "a layer is a screen in memory of 8 bits");
    SAYS("dgx overlay new $back $two 0 0 {}", "a layer needs a table of colors, of dgx lut new");
    SAYS("dgx overlay new $back $two 40000 0 $l", "bad place 40000 0: must be from -32767 to 32767");
    SAYS("dgx overlay new $back $two 0 0 $l -opacity 256", "bad opacity 256: must be from 0 to 255");
    SAYS("dgx overlay new $back $two 0 0 $l -opacities {1 300}", "bad opacity 300: must be from 0 to 255");
    SAYS("dgx overlay new $back $two 0 0 $l -opacities {0 30}", "bad index 0: must be from 1 to 255, 0 is empty");
    SAYS("dgx overlay new $back $two 0 0 $l -opacities 7", "bad opacities: must be {index opacity ?index opacity ...?}");
    SAYS("dgx overlay move $o 0 -40000", "bad place 0 -40000: must be from -32767 to 32767");
    CHECK(!back->overlay);

    /* it goes with its last reference, and holds its screens till then */
    CHECK(run(&tcl, "unset layer\ndgx vscreen copy $back &screen\n") && screen->overlay);
    const size_t held = pixels.used;
    CHECK(run(&tcl, "unset o\n") && !screen->overlay && pixels.used < held);
    /* a screen destroyed takes the layer away: the layer over a screen, or the screen under it */
    CHECK(run(&tcl, "dgx vscreen new &top 10 10 -bits 8\ndgx vscreen new &under 30 30\ndgx fill &top 0xffffff\n"
                    "set o [dgx overlay new &under &top 3 3 $l]\ndgx vscreen destroy &top\n"));
#define GONE "the layer is gone: its screen, or the one under it, was destroyed, or the program took it away"
    SAYS("dgx overlay dirty $o", GONE);
    SAYS("dgx overlay move $o 1 1", GONE);
    CHECK(run(&tcl, "puts <[dgx overlay destroy $o]>\n") && said("<>\n"));
    CHECK(run(&tcl, "set o [dgx overlay new &under $two 3 3 $l]\ndgx vscreen destroy &under\nputs [catch {dgx overlay opacity $o 3} e]:$e\nunset o\n") &&
          said("1:" GONE "\n"));
    /* one the program laid stays the program's */
    dgx_screen_t *own = dgx_vscreen_init(8, 8, 8, DgxScreenRGB);
    CHECK(own && dgx_overlay_set(screen, own, 0, 0, lut, 255) == ESP_OK);
    SAYS("dgx overlay new &screen $two 0 0 $l", "the screen has a layer already");
    dgx_overlay_clear(screen);
    CHECK(run(&tcl, "set o [dgx overlay new &screen $two 0 0 $l]\n") && dgx_overlay_set(screen, own, 0, 0, lut, 255) == ESP_OK);
    SAYS("dgx overlay dirty $o", GONE);
    CHECK(run(&tcl, "unset o\n") && screen->overlay);
    dgx_screen_destroy(&own);
    dgx_overlay_take_dirty(screen, &x, &y, &w, &h);
    /* and one left at the end goes with the interpreter */
    CHECK(run(&tcl, "set o [dgx overlay new &screen $two 0 0 $l]\n") && screen->overlay);
#undef GONE
#undef SAYS
    done(&tcl);
    CHECK(!screen->overlay && !pixels.used);
    dgx_tcl_draw_memory(NULL);
    dgx_screen_destroy(&layer);
    dgx_screen_destroy(&back);
}

/* ---- JPEG pictures --------------------------------------------------------- */

static void test_jpeg(void)
{
    static const dgx_jpeg_t photo = {.data = jpeg_420, .size = sizeof jpeg_420}, slow = {.data = jpeg_progressive, .size = sizeof jpeg_progressive},
                            half = {.data = jpeg_420, .size = 1500};
    static char script[24000];
    dgx_tcl_t   tcl;
    dgx_jpeg_t  small = photo;
    CHECK(setup(&tcl, 0));
    CHECK(dgx_tcl_ref_add(&tcl, "&photo", &dgx_tcl_jpeg_type, (void *)&photo) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&slow", &dgx_tcl_jpeg_type, (void *)&slow) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&half", &dgx_tcl_jpeg_type, (void *)&half) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [dgx jpeg size &photo]\nputs [dgx jpeg size &photo -reduce 4]\n") && said("93 61\n23 15\n"));

    clear();
    CHECK(run(&tcl, "dgx jpeg draw &screen -20 -10 &photo\n"));
    CHECK(dgx_jpeg_draw(expect, -20, -10, &photo, 0) == ESP_OK);
    CHECK(same(screen, expect) && pixel(screen, 10, 10));
    clear();
    small.reduce = 2;
    CHECK(run(&tcl, "dgx jpeg draw &screen 5 0 &photo -reduce 2 -turn 90\n"));
    CHECK(dgx_jpeg_draw(expect, 5, 0, &small, DGX_VSCREEN_ORIENTED(DgxOutputRotate90CW)) == ESP_OK);
    CHECK(same(screen, expect));
    small.reduce = 8;
    CHECK(run(&tcl, "dgx jpeg draw &screen 1 2 &photo -reduce 8 -scale 3 -opacity 100\n"));
    CHECK(dgx_jpeg_draw(expect, 1, 2, &small, DGX_VSCREEN_SCALE(3) | DGX_VSCREEN_ALPHA(100)) == ESP_OK);
    CHECK(same(screen, expect));

    /* the bytes of a script, as they come from a connection */
    clear();
    size_t n = (size_t)snprintf(script, sizeof script, "set b [binary format cu* {");
    for (size_t i = 0; i < sizeof jpeg_420; i++) n += (size_t)snprintf(script + n, sizeof script - n, "%d ", jpeg_420[i]);
    snprintf(script + n, sizeof script - n, "}]\nputs [dgx jpeg size $b]\ndgx jpeg draw &screen 0 0 $b\n");
    CHECK(run(&tcl, script) && said("93 61\n"));
    CHECK(dgx_jpeg_draw(expect, 0, 0, &photo, 0) == ESP_OK && same(screen, expect));
    /* far off the screen nothing is drawn */
    CHECK(run(&tcl, "foreach x {-2147483648 -40000 40000 2147483647} {dgx jpeg draw &screen $x 0 &photo -scale 255\ndgx jpeg draw &screen 0 $x &photo}\n"));
    CHECK(same(screen, expect));

#define SAYS(command, message) CHECK(run(&tcl, "puts [catch {" command "} e]:$e\n") && said("1:" message "\n"))
#define SLOW "a JPEG DGX does not decode: a progressive one, or of more than 8 bits a color"
    SAYS("dgx jpeg draw &screen 0 0 &slow", SLOW);
    SAYS("dgx jpeg size &slow", SLOW);
    SAYS("dgx jpeg draw &screen 0 0 &half", "the picture is cut or spoiled: what has been decoded of it is drawn");
    SAYS("dgx jpeg size hello", "not a JPEG picture");
    SAYS("dgx jpeg draw &screen 0 0 {}", "not a JPEG picture");
    SAYS("dgx jpeg size {}", "not a JPEG picture");
    SAYS("dgx jpeg size &screen", "expected reference to jpeg but \"&screen\" refers to screen");
    SAYS("dgx jpeg size &photo -reduce 3", "bad reduce 3: must be 1, 2, 4, or 8");
    SAYS("dgx jpeg draw &screen 0 0 &photo -scale 0", "bad scale 0: must be from 1 to 255");
    SAYS("dgx jpeg draw &screen 0 0 &photo -opacity -1", "bad opacity -1: must be from 0 to 255");
#undef SLOW
#undef SAYS
    done(&tcl);
}

/* ---- Handwritten text ----------------------------------------------------- */

static void test_writing(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(0);
    int              l, t, w, h;
    char             line[80];
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(&pixels);
    CHECK(dgx_tcl_ref_add(&tcl, "&pen", &dgx_tcl_draw_font_type, (void *)&font0ss) == DGX_TCL_OK);
    dgx_hw_context_t ctx = {.scr = expect, .font = &font0ss, .scale_x = 0.2f, .width = 2, .color = rgb(expect, 0x40ff80), .joined = true};

    /* at once, and the place it takes */
    clear();
    dgx_hw_draw(&ctx, 4, 30, "min");
    CHECK(run(&tcl, "dgx writing draw &screen 4 30 min -font &pen -scale 0.2 -width 2 -color 0x40ff80 -joined\n") && same(screen, expect));
    corner(screen, &l, &t);
    CHECK(l < 64);
    CHECK(dgx_hw_bounds(&ctx, "min", &l, &t, &w, &h));
    snprintf(line, sizeof line, "%d %d %d %d\n", l, t, w, h);
    CHECK(run(&tcl, "puts [dgx writing size min -font &pen -scale 0.2 -width 2 -joined]\n") && said(line));
    ctx.joined = false;
    CHECK(dgx_hw_bounds(&ctx, "min", &l, &t, &w, &h));
    snprintf(line, sizeof line, "%d %d %d %d\n", l, t, w, h);
    CHECK(run(&tcl, "puts [dgx writing size min -font &pen -scale 0.2 -width 2]\nputs [dgx writing size {} -font &pen]\n"));
    strcat(line, "0 0 0 0\n");
    CHECK(said(line));

    /* step by step: every frame is that of the same share of the effort in C, a step back changes nothing, the end is the whole text */
    ctx.pace = dgx_hw_pace(&font0ss, 6);
    dgx_hw_writing_t state;
    clear();
    dgx_hw_writing_begin_with(&state, &ctx, 4, 30, "min\n47");
    const float effort = dgx_hw_text_effort(&font0ss, "min\n47", false, &ctx.pace);
    CHECK(run(&tcl, "set text \"min\\n47\"\nset w [dgx writing new &screen 4 30 $text -font &pen -scale 0.2 -width 2 -color 0x40ff80]\nset text gone\n") &&
          same(screen, expect));
    static const float shares[] = {0, 0.1f, 0.125f, 0.5f, 0.3f, 0.9f};
    float              most     = 0;
    for (size_t k = 0; k < sizeof shares / sizeof shares[0]; k++) {
        char text[60];
        if (shares[k] > most) most = shares[k];
        CHECK(!dgx_hw_writing_draw_to(&state, most * effort));
        snprintf(text, sizeof text, "puts [dgx writing step $w %g]\n", (double)shares[k]);
        CHECK(run(&tcl, text) && said("0\n") && same(screen, expect));
    }
    clear();
    ctx.pace = (dgx_hw_pace_t){0};
    CHECK(run(&tcl, "set w [dgx writing new &screen 4 30 \"min\\n47\" -font &pen -scale 0.2 -width 2 -color 0x40ff80]\n"
                    "set n 0\nwhile {![dgx writing step $w [expr {$n / 7.0}]]} {incr n}\nputs $n\nputs [dgx writing step $w 0]\n") && said("7\n1\n"));
    dgx_hw_draw(&ctx, 4, 30, "min\n47");
    CHECK(same(screen, expect));

    /* a soft pen, on a screen of 8 bits */
    dgx_screen_t *ink = dgx_vscreen_init(64, 48, 8, DgxScreenRGB), *same_ink = dgx_vscreen_init(64, 48, 8, DgxScreenRGB);
    CHECK(ink && same_ink && dgx_tcl_ref_add(&tcl, "&ink", &dgx_tcl_draw_screen_type, ink) == DGX_TCL_OK);
    ctx.scr = same_ink, ctx.color = 255, ctx.width = 3 | DGX_PEN_SOFT;
    dgx_hw_draw(&ctx, 4, 30, "47");
    CHECK(run(&tcl, "dgx writing draw &ink 4 30 47 -font &pen -scale 0.2 -width 3 -soft\n") && same(ink, same_ink));
    CHECK(run(&tcl, "dgx fill &ink 0\nset s [dgx writing new &ink 4 30 47 -font &pen -scale 0.2 -width 3 -soft]\n"
                    "dgx writing step $s 0.4\ndgx writing step $s 1\n") && same(ink, same_ink));

    /* the screen of a writing is held by it, and one destroyed, or another under its name, is an error */
    CHECK(run(&tcl, "set p [dgx vscreen new 20 20]\nset v [dgx writing new $p 0 15 47 -font &pen -scale 0.1]\nunset p\n") && pixels.used == 800);
    CHECK(run(&tcl, "puts [dgx writing step $v 1]\nunset v\n") && said("1\n") && !pixels.used);
    CHECK(run(&tcl, "dgx vscreen new &p 20 20\nset v [dgx writing new &p 0 15 47 -font &pen -scale 0.1]\ndgx vscreen destroy &p\n"
                    "puts [catch {dgx writing step $v 0.5} e]:$e\nunset v\n"));
    CHECK(said("1:can not find screen named \"&p\"\n") && !pixels.used);
    /* far off the screen there is nothing to draw, and the time goes all the same */
    CHECK(run(&tcl, "set v [dgx writing new &screen 100000000 0 47 -font &pen]\nputs [dgx writing step $v 0.5][dgx writing step $v 1]\n") && said("01\n"));

#define SAYS(command, message) CHECK(run(&tcl, "puts [catch {" command "} e]:$e\n") && said("1:" message "\n"))
    SAYS("dgx writing draw &screen 0 0 a", "the font is not a handwritten one: dgx text draw draws with it");
    SAYS("dgx writing size a", "the font is not a handwritten one: dgx text draw draws with it");
    SAYS("dgx text draw &screen 0 9 a -font &pen", "a handwritten font is written by dgx writing draw");
    SAYS("dgx text size a -font &pen", "a handwritten font is measured by dgx writing size");
    SAYS("dgx writing draw &screen 0 0 a -font &pen -scale 0", "bad scale 0.0: must be above 0 and up to 255");
    SAYS("dgx writing draw &screen 0 0 a -font &pen -width 0", "bad width 0: must be from 1 to 1436");
    SAYS("dgx writing new &screen 0 0 a -font &pen -color -1", "bad color -1: must be 0xRRGGBB, from 0 to 0xffffff");
    SAYS("dgx writing new &screen 0 0 a -font &pen -soft",
         "-soft writes on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut");
    CHECK(refused(&cmds, "dgx writing erase &screen\n", "unknown or ambiguous subcommand \"erase\": must be draw, new, size, or step"));
#undef SAYS
    done(&tcl);
    CHECK(!pixels.used);
    dgx_tcl_draw_memory(NULL);
    dgx_screen_destroy(&ink);
    dgx_screen_destroy(&same_ink);
}

/* ---- Dashed lines -------------------------------------------------------- */

static void test_dash(void)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, 0));
    static const struct {
        const char *words;
        int         x0, y0, x1, y1;
        uint32_t    dash;
        uint8_t     bits;
    } lines[] = {
        {"2 5 60 5 0xffc800 -dash 0x0f -bits 6", 2, 5, 60, 5, 0x0f, 6},
        {"60 40 1 7 0xffc800 -dash 0b00010111111 -bits 11", 60, 40, 1, 7, 0xbf, 11},
        {"-9 3 20 90 0xffc800 -dash 0xc0000001 -bits 32", -9, 3, 20, 90, 0xc0000001u, 32},
        /* bits past the length are none of the pattern */
        {"2 5 60 30 0xffc800 -dash -1 -bits 5", 2, 5, 60, 30, 0xffffffffu, 5},
        {"2 5 60 30 0xffc800 -dash 0 -bits 32", 2, 5, 60, 30, 0, 32},
        {"7 7 7 7 0xffc800 -dash 1 -bits 2", 7, 7, 7, 7, 1, 2},
    };
    for (size_t k = 0; k < sizeof lines / sizeof lines[0]; k++) {
        char text[120], line[20];
        under_both();
        const uint32_t next = dgx_draw_line_mask(expect, lines[k].x0, lines[k].y0, lines[k].x1, lines[k].y1, rgb(expect, 0xffc800), rgb(expect, 0x102040),
                                                 lines[k].dash, lines[k].bits);
        snprintf(text, sizeof text, "puts [dgx line &screen %s -bg 0x102040]\n", lines[k].words);
        snprintf(line, sizeof line, "%d\n", (int)(int32_t)next);
        CHECK(run(&tcl, text) && said(line) && same(screen, expect));
    }
    /* the lowest bit is the first pixel */
    under_both();
    CHECK(run(&tcl, "dgx line &screen 10 9 30 9 0xff0000 -dash 0b00111 -bits 5 -bg 0x0000ff\n"));
    CHECK(pixel(screen, 12, 9) == 0xff0000 && pixel(screen, 13, 9) == 0x0000ff && pixel(screen, 14, 9) == 0x0000ff && pixel(screen, 15, 9) == 0xff0000);
    /* a line in pieces, each going on with the pattern the last one gave, is the line in one: the pattern has its highest bit set too */
    under_both();
    dgx_draw_line_mask(expect, 0, 20, 63, 20, rgb(expect, 0xffc800), rgb(expect, 0x102040), 0x9000f0f5u, 32);
    CHECK(run(&tcl, "set d 0x9000f0f5\n"
                    "foreach {from to} {0 6 7 7 8 40 41 63} {\n"
                    "  set d [dgx line &screen $from 20 $to 20 0xffc800 -dash $d -bits 32 -bg 0x102040]\n"
                    "}\n") && same(screen, expect));
    /* a line with no pattern gives nothing */
    CHECK(run(&tcl, "puts <[dgx line &screen 0 0 40 20 0xffc800]>\n") && said("<>\n"));

    static const struct {
        const char *words, *error;
    } wrong[] = {
        {"-dash 0 -bg 0", "a dashed line takes -dash, -bits and -bg together"},
        {"-dash 5 -bits 4", "a dashed line takes -dash, -bits and -bg together"},
        {"-bg 0", "a dashed line takes -dash, -bits and -bg together"},
        {"-dash 5 -bits 0 -bg 0", "bad length 0 of the pattern: must be from 1 to 32 bits"},
        {"-dash 5 -bits 33 -bg 0", "bad length 33 of the pattern: must be from 1 to 32 bits"},
        {"-dash 5 -bits 4 -bg 0x1000000", "bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff"},
        {"-dash 5 -bits 4 -bg 0 -width 2", "a dashed line is one pixel wide, without -round and paint"},
        {"-dash 5 -bits 4 -bg 0 -round", "a dashed line is one pixel wide, without -round and paint"},
        {"-dash 5 -bits 4 -bg 0 -soft", "a dashed line is one pixel wide, without -round and paint"},
    };
    for (size_t k = 0; k < sizeof wrong / sizeof wrong[0]; k++) {
        char text[160], line[120];
        snprintf(text, sizeof text, "puts [catch {dgx line &screen 0 0 9 9 0 %s} e]:$e\n", wrong[k].words);
        snprintf(line, sizeof line, "1:%s\n", wrong[k].error);
        CHECK(run(&tcl, text) && said(line));
    }
    CHECK(run(&tcl, "puts [catch {dgx line &screen 0 0 40000 9 0 -dash 5 -bits 4 -bg 0} e]:$e\n") &&
          said("1:bad point 40000: a dashed line must lie within 32767 pixels\n"));
    done(&tcl);
}

/* ---- The display ---------------------------------------------------------- */

/* what a display was told: its light and its picture as 1 or 0, its brightness; the backlight line fails when asked to */
static int       lit, shown, bright;
static esp_err_t light_err;

static void told_orientation(dgx_screen_t *scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    if (swap_xy != scr->swap_xy) {
        const int w = scr->width;
        scr->width  = scr->height;
        scr->height = w;
    }
    scr->dir_x   = dir_x;
    scr->dir_y   = dir_y;
    scr->swap_xy = swap_xy;
}

static esp_err_t told_backlight(dgx_screen_t *scr, bool on)
{
    (void)scr;
    lit = on;
    return light_err;
}

static esp_err_t told_display(dgx_screen_t *scr, bool on)
{
    (void)scr;
    shown = on;
    return ESP_OK;
}

static esp_err_t told_brightness(dgx_screen_t *scr, uint8_t level)
{
    (void)scr;
    bright = level;
    return ESP_OK;
}

/* where a pixel of the screen is seen on a panel of 64 by 48, whose columns run from the right when it is mirrored */
static void seen(const dgx_screen_t *s, bool mirror, int x, int y, int *column, int *row)
{
    int c = s->swap_xy ? y : x, r = s->swap_xy ? x : y;
    if (s->dir_x == DgxScreenRightLeft) c = 63 - c;
    if (s->dir_y == DgxScreenBottomTop) r = 47 - r;
    *column = mirror ? 63 - c : c;
    *row    = r;
}

/* the way the top edge of the picture runs as it is seen, in quarter turns clockwise from left to right; -1 for a picture seen mirrored */
static int seen_turn(const dgx_screen_t *s, bool mirror)
{
    int c0, r0, cx, rx, cy, ry;
    seen(s, mirror, 0, 0, &c0, &r0);
    seen(s, mirror, 1, 0, &cx, &rx);
    seen(s, mirror, 0, 1, &cy, &ry);
    cx -= c0, rx -= r0, cy -= c0, ry -= r0;
    if (cx * ry - rx * cy != 1) return -1;
    return cx == 1 ? 0 : rx == 1 ? 1 : cx == -1 ? 2 : 3;
}

static void test_display(void)
{
    static const dgx_screen_control_t all   = {.orientation = told_orientation, .backlight = told_backlight, .display = told_display, .brightness = told_brightness};
    static const dgx_screen_control_t bare  = {0};
    static const dgx_orientation_t    way[] = {DgxScreenLeftRight, DgxScreenRightLeft};

    dgx_tcl_t                         tcl;
    const dgx_screen_control_t *const control = screen->control;
    CHECK(setup(&tcl, 0));
    screen->control = &all;
    CHECK(run(&tcl, "dgx display backlight &screen on; dgx display off &screen; dgx display brightness &screen 200\n") && lit == 1 && !shown && bright == 200);
    CHECK(run(&tcl, "dgx display backlight &screen 0; dgx display on &screen; dgx display brightness &screen 0\n") && !lit && shown == 1 && !bright);
    CHECK(run(&tcl, "foreach n {-1 256} {puts [catch {dgx display brightness &screen $n} e]:$e}\n") &&
          said("1:bad brightness -1: must be from 0 to 255\n1:bad brightness 256: must be from 0 to 255\n") && !bright);
    light_err = ESP_FAIL;
    CHECK(run(&tcl, "puts [catch {dgx display backlight &screen on} e o]:$e:[lindex [dict get $o -errorcode] 0]\n") &&
          said("1:the display did not take the command:ESP_ERR\n"));
    light_err = ESP_OK;

    /* from each of the eight ways a program may set a display up, on a panel where that way is not seen mirrored */
    for (int n = 0; n < 8; n++) {
        const dgx_orientation_t x = way[n & 1], y = way[n >> 1 & 1];
        const bool              swap = n >> 2, mirror = (x != y) != swap;
        done(&tcl);
        CHECK(setup(&tcl, 0));
        CHECK(dgx_screen_orientation(screen, x, y, swap) == ESP_OK);
        const int from = seen_turn(screen, mirror);
        CHECK(from >= 0);
        static const int turns[] = {1, 2, 3, 0, 3, 2, 1, 1, 0, 2, 0};
        for (size_t k = 0; k < sizeof turns / sizeof turns[0]; k++) {
            char text[64];
            snprintf(text, sizeof text, "dgx display turn &screen %d\n", turns[k] * 90);
            CHECK(run(&tcl, text));
            CHECK(seen_turn(screen, mirror) == ((from + turns[k]) & 3));
            CHECK(screen->width == (screen->swap_xy ? 48 : 64));
        }
        CHECK(screen->dir_x == x && screen->dir_y == y && screen->swap_xy == swap);
        /* the program sets the display up anew: the degrees are counted from there */
        CHECK(run(&tcl, "dgx display turn &screen 90\n"));
        CHECK(dgx_screen_orientation(screen, x, y, swap) == ESP_OK);
        CHECK(run(&tcl, "dgx display turn &screen 90\n") && seen_turn(screen, mirror) == ((from + 1) & 3));
    }
    CHECK(dgx_screen_orientation(screen, DgxScreenLeftRight, DgxScreenTopBottom, false) == ESP_OK);
    CHECK(run(&tcl, "dgx display turn &screen 270; puts [dgx size &screen]; dgx display turn &screen 0; puts [dgx size &screen]\n") && said("48 64\n64 48\n"));
    CHECK(run(&tcl, "foreach n {45 360 -90} {puts [catch {dgx display turn &screen $n} e]:$e}\n") &&
          said("1:bad turn 45: must be 0, 90, 180, or 270\n1:bad turn 360: must be 0, 90, 180, or 270\n1:bad turn -90: must be 0, 90, 180, or 270\n"));

    /* a display that can do none of it, and a screen in memory */
    static const char *const errors = "the screen has no backlight line of its own\nthe screen has no brightness to set\n"
                                      "the screen cannot be turned on and off\nthe screen cannot be turned on and off\nthe screen cannot be turned\n";
    for (int n = 0; n < 2; n++) {
        screen->control = n ? NULL : &bare;
        CHECK(run(&tcl, "foreach c {{backlight 1} {brightness 9} {on} {off} {turn 90}} {\n"
                        "  set a [lindex $c 1]\n"
                        "  switch [lindex $c 0] {\n"
                        "    backlight {catch {dgx display backlight &screen $a} e}\n"
                        "    brightness {catch {dgx display brightness &screen $a} e}\n"
                        "    on {catch {dgx display on &screen} e}\n"
                        "    off {catch {dgx display off &screen} e}\n"
                        "    turn {catch {dgx display turn &screen $a} e}\n"
                        "  }\n"
                        "  puts $e\n"
                        "}\n") && said(errors));
    }
    CHECK(screen->width == 64 && !screen->swap_xy && !screen->turned);
    screen->control = control;
    CHECK(refused(&cmds, "dgx display\n", "wrong # args: should be \"dgx display subcommand ?arg ...?\""));
    CHECK(refused(&cmds, "dgx display dim &screen\n", "unknown or ambiguous subcommand \"dim\": must be backlight, brightness, busy, contrast, off, on, refresh, or turn"));
    CHECK(refused(&cmds, "dgx display backlight &screen maybe\n", "expected boolean value but got \"maybe\""));
    done(&tcl);
}

/* e-paper: refreshed and asked for its end, its inks nearest to the colors of a script; and the contrast */
static int      refreshes, turns_left, contrast;
static uint32_t ink_of_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return dgx_rgb_to_bwr(r, g, b);
}

static esp_err_t told_refresh(dgx_screen_t *scr)
{
    (void)scr;
    refreshes++;
    turns_left = 2;
    return ESP_OK;
}

static bool told_busy(dgx_screen_t *scr)
{
    (void)scr;
    return turns_left > 0 && turns_left-- > 0;
}

static esp_err_t told_contrast(dgx_screen_t *scr, uint8_t level)
{
    (void)scr;
    contrast = level;
    return ESP_OK;
}

static void test_paper(void)
{
    static const dgx_screen_control_t inks = {.refresh = told_refresh, .busy = told_busy, .rgb = ink_of_rgb, .contrast = told_contrast};
    dgx_tcl_t                         tcl;
    dgx_screen_t                     *paper = dgx_vscreen_init(20, 10, 8, DgxScreenRGB);
    paper->control                          = &inks;
    CHECK(setup(&tcl, 0) && dgx_tcl_ref_add(&tcl, "&paper", &dgx_tcl_draw_screen_type, paper) == DGX_TCL_OK);
    CHECK(run(&tcl, "dgx fill &paper 0xffffff\ndgx pixel set &paper 1 1 0xff0000\ndgx pixel set &paper 2 1 0\ndgx line &paper 0 5 9 5 0xc01010\n"
                    "dgx text draw &paper 0 9 | -mono -color 0\n"));
    CHECK(dgx_get_pixel(paper, 0, 0) == DGX_BWR_WHITE && dgx_get_pixel(paper, 1, 1) == DGX_BWR_RED && dgx_get_pixel(paper, 2, 1) == DGX_BWR_BLACK &&
          dgx_get_pixel(paper, 4, 5) == DGX_BWR_RED);
    /* a refresh is not asked for before the one before it has ended, for that would hold the scripts */
    CHECK(run(&tcl, "puts [dgx display busy &paper]\ndgx display refresh &paper\nputs [catch {dgx display refresh &paper} e]:$e\n"
                    "puts [dgx display busy &paper]\nputs [dgx display busy &paper]\ndgx display refresh &paper\n") &&
          said("0\n1:the panel is still changing its picture: dgx display busy tells when it is done\n1\n0\n") && refreshes == 2);
    CHECK(run(&tcl, "dgx display contrast &paper 77\nputs [catch {dgx display contrast &paper 256} e]:$e\n") && contrast == 77 &&
          said("1:bad contrast 256: must be from 0 to 255\n"));
    CHECK(run(&tcl, "puts [catch {dgx display refresh &screen} e]:$e\nputs [dgx display busy &screen]\nputs [catch {dgx display contrast &screen 1} e]:$e\n") &&
          said("1:the screen shows what is drawn by itself: only e-paper is refreshed\n0\n1:the screen has no contrast to set\n"));
    done(&tcl);
    dgx_screen_destroy(&paper);
}

static bool alike(dgx_screen_t *a, dgx_screen_t *b)
{
    for (int y = 0; y < a->height; y++)
        for (int x = 0; x < a->width; x++)
            if (dgx_get_pixel(a, x, y) != dgx_get_pixel(b, x, y)) {
                fprintf(stderr, "    pixel %d,%d is 0x%x, not 0x%x\n", x, y, (unsigned)dgx_get_pixel(a, x, y), (unsigned)dgx_get_pixel(b, x, y));
                return false;
            }
    return true;
}

/* a line and curves drawn on by steps, each step the picture of the calls of DGX, hard and soft */
static void test_stroke(void)
{
    static const dgx_point_2d_t p[4]     = {{4, 40}, {20, 2}, {44, 60}, {58, 12}};
    static const char *const    points[] = {"{4 40 20 2}", "{4 40 20 2 44 60}", "{4 40 20 2 44 60 58 12}"};
    dgx_tcl_t                   tcl;
    dgx_screen_t               *ink = dgx_vscreen_init(64, 48, 8, DgxScreenRGB), *want = dgx_vscreen_init(64, 48, 8, DgxScreenRGB);
    char                        text[400], says[80];
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(16384);
    dgx_tcl_draw_memory(&pixels);
    CHECK(setup(&tcl, 0) && dgx_tcl_ref_add(&tcl, "&ink", &dgx_tcl_draw_screen_type, ink) == DGX_TCL_OK);
    for (int soft = 0; soft < 2; soft++)
        for (int n = 2; n <= 4; n++) {
            dgx_screen_t *on = soft ? ink : screen, *to = soft ? want : expect;
            const int     pen   = 3 | (soft ? DGX_PEN_SOFT : 0);
            uint32_t      color = dgx_screen_rgb(to, 0xff, 0xff, 0xff);
            dgx_bezier_t  b;
            dgx_segment_part_t part = {0};
            dgx_fill_rectangle(on, 0, 0, 64, 48, 0);
            dgx_fill_rectangle(to, 0, 0, 64, 48, 0);
            if (n == 3) dgx_bezier3_begin(&b, to, p, 0, pen, color);
            if (n == 4) dgx_bezier4_begin(&b, to, p, 0, pen, color);
            snprintf(text, sizeof text, "set s [dgx stroke new %s %s 0xffffff -width 3%s]\nset n [dgx stroke length $s]\nputs [expr {round($n * 10)}]\n",
                     soft ? "&ink" : "&screen", points[n - 2], soft ? " -soft" : "");
            CHECK(run(&tcl, text));
            snprintf(says, sizeof says, "%d\n", (int)lroundf((n == 2 ? hypotf(16, 38) : dgx_bezier_length(&b)) * 10));
            CHECK(said(says));
            static const float at[] = {0, 0.3f, 0.3f, 0.1f, 0.8f, 1, 1};
            for (size_t k = 0; k < sizeof at / sizeof at[0]; k++) {
                snprintf(text, sizeof text, "puts [dgx stroke step $s %g]\n", (double)at[k]);
                CHECK(run(&tcl, text) && said(at[k] >= 1 ? "1\n" : "0\n"));
                part.t = at[k];
                if (n > 2) dgx_bezier_draw_to(&b, at[k]);
                else if (at[k] > 0) dgx_draw_thick_segment_part(to, p[0].x, p[0].y, p[1].x, p[1].y, pen | DGX_PEN_START_DISC | DGX_PEN_END_DISC, color, &part);
                CHECK(alike(on, to));
            }
            /* finished, a curve is that of dgx bezier */
            if (n > 2) {
                dgx_fill_rectangle(to, 0, 0, 64, 48, 0);
                if (n == 3) dgx_draw_bezier3(to, p, 0, pen, color);
                else dgx_draw_bezier4(to, p, 0, pen, color);
                CHECK(alike(on, to));
                snprintf(text, sizeof text, "dgx fill %s 0\ndgx bezier %s %s 0xffffff -width 3%s\n", soft ? "&ink" : "&screen", soft ? "&ink" : "&screen",
                         points[n - 2], soft ? " -soft" : "");
                CHECK(run(&tcl, text) && alike(on, to));
            }
        }
#define FAILS(line, message) CHECK(run(&tcl, "puts [catch {" line "} e]:$e\n") && said("1:" message "\n"))
    CHECK(run(&tcl, "set s [dgx stroke new &screen {20 100 60 10 140 190 180 100} 0xffc040 -width 5]\nset ms [expr {[dgx stroke length $s] * 4}]\n"
                    "puts [expr {$ms > 640}][dgx stroke step $s [expr {0 / $ms}]]\n") && said("10\n"));
    FAILS("dgx stroke new &screen {1 2} 0", "bad points: must be 2 to 4, not 1");
    FAILS("dgx stroke new &screen {1 2 3} 0", "bad points: a list of pairs x y, not of 3 numbers");
    FAILS("dgx stroke new &screen {1 2 3 99999} 0", "bad point 99999.0: must be from -32767 to 32766");
    FAILS("dgx stroke new &screen {1 2 3 4} -1", "bad color -1: must be 0xRRGGBB, from 0 to 0xffffff");
    FAILS("dgx stroke new &screen {1 2 3 4} 0 -width 0", "bad width 0: must be from 1 to 1436");
    FAILS("dgx stroke new &screen {1 2 3 4} 0 -pieces 1001", "bad pieces 1001: must be from 0 to 1000");
    FAILS("dgx stroke new &screen {1 2 3 4} 0 -soft",
          "-soft draws on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut");
    FAILS("dgx bezier &screen {1 2 3 4 5 6} 0 -soft",
          "-soft draws on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut");
    /* the screen destroyed before the line is finished */
    CHECK(run(&tcl, "set v [dgx vscreen new 20 20]\nset s [dgx stroke new $v {1 1 9 9} 1]\ndgx vscreen destroy $v\nputs [catch {dgx stroke step $s 1}]\n") &&
          said("1\n"));
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
    dgx_screen_destroy(&ink);
    dgx_screen_destroy(&want);
}

/* a table mixed of two, and of one and a color; the ends are the tables themselves */
static void test_lut_mix(void)
{
    dgx_tcl_t tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(16384);
    dgx_tcl_draw_memory(&pixels);
    CHECK(setup(&tcl, 0));
    CHECK(run(&tcl, "set a [dgx lut new {0 0 90 0xff8000 255 0x3060ff}]\nset b [dgx lut new {0 0xffffff 255 0x102030}]\nset m [dgx lut new {0 0}]\n"
                    "proc same {x y} {\n  for {set i 0} {$i < 256} {incr i} {if {[dgx lut get $x $i] != [dgx lut get $y $i]} {return $i}}\n  return yes\n}\n"
                    "dgx lut mix $m $a $b 0\nputs [same $m $a]\ndgx lut mix $m $a $b 1\nputs [same $m $b]\n"
                    "dgx lut mix $m $a $b -5\nputs [same $m $a]\ndgx lut mix $m $a 0xff0000 1\nputs [format %x [dgx lut get $m 200]]\n"
                    "dgx lut mix $m $b 0 0.5\nputs [format %x [dgx lut get $m 0]]\n"
                    /* into one of the two themselves */
                    "dgx lut mix $m $a $b 0.25\ndgx lut mix $a $a $b 0.25\nputs [same $m $a]\n") &&
          said("yes\nyes\nyes\nff0000\n7b7d7b\nyes\n"));
    CHECK(run(&tcl, "set day [dgx lut new {0 0x000005 255 0xffffff}]\nset night [dgx lut new {0 0 255 0xff4000}]\ndgx lut mix $m $day $night 0.5\n"
                    "puts [format 0x%06x [dgx lut get $m 255]]\ndgx lut mix $m $day 0x000000 1\nputs [format 0x%06x [dgx lut get $m 255]]\n") &&
          said("0xffa27b\n0x000000\n"));
    FAILS("dgx lut mix $m $a {} 0.5", "expected reference to lut but got \"\"");
    FAILS("dgx lut mix $m $a 0x1000000 0.5", "bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff");
    FAILS("dgx lut mix $m $a &screen 0.5", "expected reference to lut but \"&screen\" refers to screen");
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
}

/* the opacities of a quad: by values, of the whole and by a screen of them */
static void test_quad_opacity(void)
{
    dgx_tcl_t     tcl;
    dgx_screen_t *tex = dgx_vscreen_init(16, 12, 8, DgxScreenRGB), *map = dgx_vscreen_init(16, 12, 8, DgxScreenRGB), *wide = dgx_vscreen_init(16, 12, 16, DgxScreenRGB);
    static uint16_t lut[256];
    uint8_t         alpha[256];
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(16384);
    dgx_tcl_draw_memory(&pixels);
    CHECK(setup(&tcl, 0) && dgx_tcl_ref_add(&tcl, "&tex", &dgx_tcl_draw_screen_type, tex) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&map", &dgx_tcl_draw_screen_type, map) == DGX_TCL_OK && dgx_tcl_ref_add(&tcl, "&wide", &dgx_tcl_draw_screen_type, wide) == DGX_TCL_OK);
    for (int y = 0; y < 12; y++)
        for (int x = 0; x < 16; x++) {
            dgx_set_pixel(tex, x, y, (uint32_t)(x * 16 + y)), dgx_set_pixel(map, x, y, (uint32_t)(y * 23));
            dgx_set_pixel(wide, x, y, (uint32_t)(x * 4000 + y * 100));
        }
    dgx_lut_gradient(lut, 0, 256, 0, 0xffffff);
    CHECK(run(&tcl, "set l [dgx lut new {0 0 255 0xffffff}]\n"));
    for (int k = 0; k < 4; k++) {
        static const char *const words[] = {"&tex -lut $l -opacity 128", "&tex -lut $l -opacity 200 -opacities {0 0 5 100 17 255} -soft", "&tex -lut $l -alpha &map -transparent",
                                            "&wide -alpha &map"};
        char               text[300];
        dgx_texture_quad_t q = {.x = {160, 640, 640, 160}, .y = {160, 160, 480, 480}, .texture = k == 3 ? wide : tex, .tw = 16, .th = 12, .lut = k == 3 ? NULL : lut};
        dgx_fill_rectangle(screen, 0, 0, 64, 48, 0x07e0), dgx_fill_rectangle(expect, 0, 0, 64, 48, 0x07e0);
        for (int i = 0; i < 256; i++) alpha[i] = k == 0 ? 128 : k == 1 ? 200 : i ? 255 : 0;
        if (k == 1) alpha[0] = 0, alpha[5] = 78, alpha[17] = 200, q.flags = DGX_TEXTURE_SOFT;
        if (k < 3) q.alpha = alpha;
        if (k > 1) q.alpha_map = map;
        snprintf(text, sizeof text, "dgx quad &screen {10 10 40 10 40 30 10 30} %s\n", words[k]);
        CHECK(run(&tcl, text) && dgx_draw_texture_quad_with(expect, &q) == ESP_OK && alike(screen, expect));
        CHECK(dgx_get_pixel(screen, 20, 20) != 0x07e0 && dgx_get_pixel(screen, 5, 5) == 0x07e0);
    }
    FAILS("dgx quad &screen {10 10 40 10 40 30 10 30} &wide -opacity 9", "-opacity and -opacities are for a texture of 8 bits: one of 16 takes -alpha");
    FAILS("dgx quad &screen {10 10 40 10 40 30 10 30} &tex -lut $l -opacity 256", "bad opacity 256: must be from 0 to 255");
    FAILS("dgx quad &screen {10 10 40 10 40 30 10 30} &tex -lut $l -opacities 3", "bad opacities: must be {value opacity ?value opacity ...?}");
    FAILS("dgx quad &screen {10 10 40 10 40 30 10 30} &tex -lut $l -opacities {256 1}", "bad value 256: must be from 0 to 255");
    FAILS("dgx quad &screen {10 10 40 10 40 30 10 30} &tex -lut $l -alpha &wide", "-alpha is a screen in memory of 8 bits at least as large as the texture");
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
    dgx_screen_destroy(&tex), dgx_screen_destroy(&map), dgx_screen_destroy(&wide);
}

/* pictures into pictures, and letters, by every way the dots find each other */
static void test_morph_pictures(void)
{
    dgx_tcl_t     tcl;
    dgx_screen_t *one = dgx_vscreen_init(12, 9, 8, DgxScreenRGB), *two = dgx_vscreen_init(10, 11, 16, DgxScreenRGB);
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(16384);
    dgx_tcl_draw_memory(&pixels);
    CHECK(setup(&tcl, 0) && dgx_tcl_ref_add(&tcl, "&one", &dgx_tcl_draw_screen_type, one) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&two", &dgx_tcl_draw_screen_type, two) == DGX_TCL_OK);
    dgx_bit_matrix_t *a = dgx_matrix_create(12, 9), *b = dgx_matrix_create(10, 11);
    for (int i = 0; i < 60; i++) {
        const int x = i * 7 % 12, y = i * 5 % 9, u = i * i % 10, v = i * 3 % 11;
        if (i < 25) dgx_set_pixel(one, x, y, 200), dgx_matrix_set_point(a, x, y, true);
        if (i < 40) dgx_set_pixel(two, u, v, 0xffff), dgx_matrix_set_point(b, u, v, true);
    }
    int               three = 3;
    dgx_morph_options_t merge = {.orphans = DGX_MORPH_ORPHANS_MERGE}, near = {.orphans = DGX_MORPH_ORPHANS_MERGE, .merge_radius = 2};
    const struct {
        const char                *words;
        dgx_morph_from_func_t      by;
        const dgx_morph_options_t *options;
    } ways[] = {{"", dgx_morph_from_cells, NULL},
                {" -by life", dgx_morph_from_life, NULL},
                {" -radius 3", dgx_morph_from_cells_within, NULL},
                {" -merge", dgx_morph_from_cells, &merge},
                {" -by life -merge -mergeradius 2", dgx_morph_from_life, &near}};
    for (size_t k = 0; k < sizeof ways / sizeof ways[0]; k++)
        for (int back = 0; back < 2; back++) {
            char                text[300];
            dgx_morph_t        *m   = dgx_morph_plan(back ? b : a, back ? a : b, ways[k].by, &three, ways[k].options);
            dgx_morph_sprite_t *dot = dot_on(expect, 3, 0xffffff);
            dgx_fill_rectangle(screen, 0, 0, 64, 48, 0), dgx_fill_rectangle(expect, 0, 0, 64, 48, 0);
            dgx_morph_draw(m, 0.4f, 6, 5, 3, false, dgx_morph_sprite_dot, dot);
            snprintf(text, sizeof text, "set m [dgx morph picture %s%s]\ndgx morph draw &screen 6 5 $m 0.4 -scale 3\nputs [dgx morph size $m -scale 3]\n",
                     back ? "&two &one" : "&one &two", ways[k].words);
            CHECK(run(&tcl, text) && said("0 0 36 33\n") && alike(screen, expect));
            dgx_morph_sprite_destroy(&dot);
            dgx_morph_destroy(&m);
            /* the same ways for the letters of a text */
            dgx_bit_matrix_t *c = dgx_morph_glyph_matrix(&GLCD5x7, '3'), *d = dgx_morph_glyph_matrix(&GLCD5x7, '8');
            m   = dgx_morph_plan(back ? d : c, back ? c : d, ways[k].by, &three, ways[k].options);
            dot = dot_on(expect, 4, 0xffffff);
            dgx_fill_rectangle(screen, 0, 0, 64, 48, 0), dgx_fill_rectangle(expect, 0, 0, 64, 48, 0);
            dgx_morph_draw(m, 0.4f, 20 + GLCD5x7.x_offset_lowest * 4, 40 + GLCD5x7.y_offset_lowest * 4, 4, false, dgx_morph_sprite_dot, dot);
            snprintf(text, sizeof text, "dgx morph draw &screen 20 40 [dgx morph new %s -by %s] 0.4 -scale 4\n", back ? "8 3" : "3 8",
                     strncmp(ways[k].words, " -by life", 9) ? "cells" : "life");
            char *end = strstr(text, "] 0.4");
            char  tail[40];
            strcpy(tail, end);
            strcpy(end, strncmp(ways[k].words, " -by life", 9) ? ways[k].words : ways[k].words + 9);
            strcat(text, tail);
            CHECK(run(&tcl, text) && alike(screen, expect));
            dgx_morph_sprite_destroy(&dot);
            dgx_morph_destroy(&m);
            dgx_matrix_destroy(&c);
            dgx_matrix_destroy(&d);
        }
    dgx_matrix_destroy(&a);
    dgx_matrix_destroy(&b);
    CHECK(run(&tcl, "dgx morph draw &screen 0 0 [dgx morph picture {} &one] 0.5\ndgx morph draw &screen 0 0 [dgx morph picture &one {}] 0.5\n"
                    "dgx morph draw &screen 0 0 [dgx morph picture {} {}] 0.5\n"));
    CHECK(run(&tcl, "set play [dgx vscreen new 16 16 -bits 8]\ndgx triangle $play 3 1 3 14 14 7 0xffffff -fill\nset pause [dgx vscreen new 16 16 -bits 8]\n"
                    "dgx rect $pause 2 1 4 14 0xffffff -fill\ndgx rect $pause 10 1 4 14 0xffffff -fill\nset m [dgx morph picture $play $pause -merge]\n"
                    "puts [dgx morph size $m]\n") && said("0 0 16 16\n"));
    FAILS("dgx morph picture &one &two -by order", "pictures morph -by cells or -by life");
    FAILS("dgx morph picture &one &two -by life -radius 2", "-radius is for a morph -by cells");
    FAILS("dgx morph picture &one &two -mergeradius 2", "-mergeradius goes with -merge");
    FAILS("dgx morph picture &one &two -radius -1", "bad radius -1: must be from 0 to 32767");
    FAILS("dgx morph picture &one &font", "expected reference to screen but \"&font\" refers to font");
    FAILS("dgx morph new 1 2 -merge", "-merge is for a morph -by cells or -by life");
    FAILS("dgx morph new 1 2 -radius 4", "-radius is for a morph -by cells");
#undef FAILS
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
    dgx_screen_destroy(&one), dgx_screen_destroy(&two);
}

/* QR codes: of a text at once and made for many drawings, as the same calls of DGX draw them, and what is refused */
static void test_qr(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(400);
    CHECK(setup(&tcl, 0));
    dgx_fill_rectangle(screen, 0, 0, 64, 48, 0x1234);
    dgx_fill_rectangle(expect, 0, 0, 64, 48, 0x1234);
    CHECK(run(&tcl, "set ip 192.168.4.1\nputs <[dgx qr draw &screen 5 2 50 44 http://$ip/]>\n") && said("<>\n"));
    CHECK(dgx_qr_draw_text(expect, 5, 2, 50, 44, "http://192.168.4.1/") == ESP_OK);
    CHECK(same(screen, expect));
    /* a number, a text of letters outside ASCII and one that begins as an option does */
    CHECK(run(&tcl, "dgx qr draw &screen 0 0 64 48 1234567890\n"));
    CHECK(dgx_qr_draw_text(expect, 0, 0, 64, 48, "1234567890") == ESP_OK);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx qr draw &screen 0 0 64 48 -h\u00e9\n"));
    CHECK(dgx_qr_draw_text(expect, 0, 0, 64, 48, "-h\xc3\xa9") == ESP_OK);
    CHECK(same(screen, expect));

    CHECK(run(&tcl, "puts [catch {dgx qr draw &screen 0 0 28 48 hi} e]:$e\n") && said("1:the QR code does not fit in 28x48 pixels\n"));
    CHECK(run(&tcl, "puts [catch {dgx qr draw &screen 0 0 64 48 [string repeat a 2954]} e]:$e\n") &&
          said("1:a text of 2954 bytes is too long for a QR code\n"));
    CHECK(run(&tcl, "puts [catch {dgx qr draw &screen 0 0 64 48 a\\0b} e]:$e\n") && said("1:a character of code 0 in the text of a QR code\n"));
    CHECK(run(&tcl, "puts [catch {dgx qr draw &screen 40000 0 64 48 hi} e]:$e\n") && said("1:bad rectangle: 40000 must be from -32767 to 32767\n"));
    CHECK(run(&tcl, "puts [catch {dgx qr draw &font 0 0 64 48 hi} e]:$e\n") && said("1:expected reference to screen but \"&font\" refers to font\n"));
    CHECK(run(&tcl, "puts [catch {dgx qr draw &screen 0 0 64 48 &font} e]:$e\n") && said("1:expected reference to qr but \"&font\" refers to font\n"));
    CHECK(same(screen, expect));

    /* without a drawing memory there is no code to keep, and a text is drawn all the same */
    CHECK(run(&tcl, "puts [catch {dgx qr new hi} e]:$e\n") &&
          said("1:no memory for a QR code: the program gives it by dgx_tcl_draw_memory()\n"));
    dgx_tcl_draw_memory(&pixels);

    /* a code is drawn again and again, and its modules are those of the code DGX makes, at every level */
    static const char *const level[] = {"low", "medium", "quartile", "high"};
    for (int ecc = DGX_QR_ECC_LOW; ecc <= DGX_QR_ECC_HIGH; ecc++) {
        char      text[400];
        dgx_qr_t *qr = dgx_qr_create("&a-text-of-24-characters", (dgx_qr_ecc_t)ecc);
        CHECK(qr);
        snprintf(text, sizeof text,
                 "set c [dgx qr new &a-text-of-24-characters -ecc %s]\nset n [dgx qr size $c]\nset bits {}\n"
                 "for {set y -1} {$y <= $n} {incr y} {\n  for {set x -1} {$x <= $n} {incr x} { append bits [dgx qr module $c $x $y] }\n}\n"
                 "dgx qr draw &screen 0 0 64 48 $c\nputs $n:$bits\n",
                 level[ecc]);
        dgx_fill_rectangle(screen, 0, 0, 64, 48, 0), dgx_fill_rectangle(expect, 0, 0, 64, 48, 0);
        CHECK(run(&tcl, text));
        static char want[4096];
        const int   n  = dgx_qr_size(qr);
        size_t      at = (size_t)snprintf(want, sizeof want, "%d:", n);
        for (int y = -1; y <= n; y++)
            for (int x = -1; x <= n; x++)
                want[at++] = dgx_qr_module(qr, x, y) ? '1' : '0';
        memcpy(want + at, "\n", 2);
        CHECK(said(want));
        CHECK(dgx_qr_draw(expect, 0, 0, 64, 48, qr) == ESP_OK);
        CHECK(same(screen, expect));
        dgx_qr_destroy(&qr);
    }
    /* the lowest level without -ecc */
    CHECK(run(&tcl, "set c [dgx qr new hi]\ndgx qr draw &screen 0 0 64 48 $c\n") && dgx_qr_draw_text(expect, 0, 0, 64, 48, "hi") == ESP_OK);
    CHECK(same(screen, expect));

    /* a text that begins with & is drawn through a code, which goes at once */
    CHECK(run(&tcl, "set c {}\nset text &hi\ndgx qr draw &screen 0 0 64 48 [dgx qr new $text]\nputs [catch {dgx qr draw &screen 0 0 64 48 $text}]\n") && said("1\n"));
    CHECK(dgx_qr_draw_text(expect, 0, 0, 64, 48, "&hi") == ESP_OK && same(screen, expect) && pixels.used == 0);
    CHECK(run(&tcl, "set c [dgx qr new hi]\ndgx qr draw &screen 0 0 64 48 $c\n") && dgx_qr_draw_text(expect, 0, 0, 64, 48, "hi") == ESP_OK);

    /* its memory goes back with the last reference: of a variable, and of one of a procedure that has returned */
    CHECK(pixels.used > 0);
    CHECK(run(&tcl, "set d $c\nunset c\n") && pixels.used > 0);
    CHECK(run(&tcl, "unset d\n") && pixels.used == 0);
    CHECK(run(&tcl, "proc side {text} {\n  set c [dgx qr new $text]\n  return [dgx qr size $c]\n}\nputs [side hi]\n") && said("21\n") && pixels.used == 0);
    CHECK(run(&tcl, "puts [catch {dgx qr new [string repeat a 300]} e][string match {no memory for a QR code of * bytes: the drawing memory holds 0 of the 400 "
                    "bytes it may} $e]\n") &&
          said("11\n"));
    CHECK(run(&tcl, "puts [catch {dgx qr new [string repeat a 1274] -ecc high} e]:$e\n") && said("1:a text of 1274 bytes is too long for a QR code\n"));
    CHECK(pixels.used == 0);

    CHECK(refused(&cmds, "dgx qr draw &screen 0 0 hi\n", "wrong # args: should be \"dgx qr draw screen x y width height what\""));
    CHECK(refused(&cmds, "dgx qr new hi -ecc best\n", "bad ecc \"best\": must be low, medium, quartile, or high"));

    /* a code the program lends stays the program's */
    dgx_qr_t *lent = dgx_qr_create("hi", DGX_QR_ECC_LOW);
    CHECK(dgx_tcl_ref_add(&tcl, "&code", &dgx_tcl_qrs_qr_type, lent) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [dgx qr size &code]\n") && said("21\n"));
    CHECK(!error[0]);
    done(&tcl);
    CHECK(dgx_qr_size(lent) == 21);
    dgx_qr_destroy(&lent);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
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
    test_pixels();
    test_pixels_no_memory();
    test_update();
    test_copy();
    test_lut();
    test_exact();
    test_lut_vector();
    test_picture_lut();
    test_quad_with();
    test_unreadable();
    test_screen_ops();
    test_compile();
    test_example();
    test_picture_info();
    test_picture_draw();
    test_chart_make();
    test_chart_vector();
    test_chart_push();
    test_chart_axes();
    test_chart_more();
    test_chart_example();
    test_chart_edges();
    test_morph_dots();
    test_morph_texts();
    test_glow();
    test_morph_depths();
    test_morph_strokes();
    test_morph_errors();
    test_copy_options();
    test_writing();
    test_jpeg();
    test_overlay();
    test_dash();
    test_display();
    test_paper();
    test_stroke();
    test_lut_mix();
    test_quad_opacity();
    test_morph_pictures();
    test_qr();
    dgxt_tcmd_free(&cmds);
    dgxt_tcmd_free(&draw_only);
    dgx_screen_destroy(&screen);
    dgx_screen_destroy(&expect);
    CHECK_DONE();
}

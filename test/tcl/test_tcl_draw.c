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

#include "asan_cap.h"
#include "check.h"
#include "dgx_draw.h"
#include "dgx_draw_tcl.h"
#include "dgx_font.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_priv.h"
#include "dgx_vscreen.h"
#include "dgx_vscreen_tcl.h"
#include "fonts/GLCD5x7.h"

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
    static char          draw[4096], vscreen[4096];
    size_t               nd, nv;
    dgxt_compile_error_t err;
    read_file("../../src/tcl/draw/dgx_draw.tcmd", draw, sizeof draw, &nd);
    read_file("../../src/tcl/draw/dgx_vscreen.tcmd", vscreen, sizeof vscreen, &nv);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(dgxt_tcmd_read(&cmds, "dgx_draw.tcmd", draw, nd, &err) && dgxt_tcmd_read(&cmds, "dgx_vscreen.tcmd", vscreen, nv, &err));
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
    if (!equal) fprintf(stderr, "    the pictures differ\n");
    return equal;
}

/* the color 0xRRGGBB of a pixel of a screen in memory */
static uint32_t pixel(dgx_screen_t *s, int x, int y)
{
    uint32_t argb = 0;
    CHECK(dgx_vscreen_to_argb8888(s, x, y, 1, 1, NULL, &argb, 1));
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
    CHECK(run(&tcl, "dgx pixel &screen 3 4 0xff0000; dgx pixel &screen -1 4 0xff0000; dgx pixel &screen 63 47 0x00ff00\n"));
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
    CHECK(run(&tcl, "set c red\nputs [catch {dgx pixel &screen 0 0 $c} e]:$e\n") && said("1:expected integer but got \"red\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx circle &screen 0 0 -1 0} e]:$e\n") && said("1:bad radius -1: must be from 0 to 32767\n"));
    CHECK(run(&tcl, "puts [catch {dgx circle &screen 0 0 0x40000000 0 -fill} e]:$e\n") &&
          said("1:bad radius 1073741824: must be from 0 to 32767\n"));
    /* a color of a script stays as it is on a screen of 24 bits */
    dgx_screen_t *deep = dgx_vscreen_init(4, 4, 24, DgxScreenRGB);
    CHECK(deep && dgx_tcl_ref_add(&tcl, "&deep", &dgx_tcl_draw_screen_type, deep) == DGX_TCL_OK);
    CHECK(run(&tcl, "dgx fill &deep 0x123456\ndgx pixel &deep 1 1 0xfedcba\n"));
    CHECK(pixel(deep, 0, 0) == 0x123456 && pixel(deep, 1, 1) == 0xfedcba);
    /* the screen of a name the program takes back leads nowhere */
    CHECK(dgx_tcl_ref_remove(&tcl, "&deep") == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {dgx fill &deep 0} e]:$e\n") && said("1:can not find screen named \"&deep\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx fill &font 0} e]:$e\n") && said("1:expected reference to screen but \"&font\" refers to font\n"));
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
    CHECK(run(&tcl, "puts [dgx text &screen 2 10 Hello]\n"));
    snprintf(want, sizeof want, "%d\n", dgx_font_draw(&ctx, 2, 10, "Hello"));
    CHECK(said(want) && same(screen, expect));
    /* another font by its name, a color, and a paper, which fills the cell of the text */
    CHECK(dgx_tcl_ref_add(&tcl, "&small", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK);
    CHECK(run(&tcl, "dgx text &screen 4 30 \"x = 1\" -font &small -color 0xff0000 -bg 0x000080\n"));
    ctx.color = rgb(expect, 0xff0000);
    ctx.bg    = rgb(expect, 0x000080);
    ctx.flags = DGX_FONT_FILL;
    dgx_font_draw(&ctx, 4, 30, "x = 1");
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "puts [catch {dgx text &screen 0 0 hi -font \"\"} e]:$e\n") && said("1:no font: -font names one the program lends\n"));
    CHECK(run(&tcl, "puts [catch {dgx text &screen 0 0 hi -font &screen} e]:$e\n") &&
          said("1:expected reference to font but \"&screen\" refers to screen\n"));
    /* without &font a text needs -font */
    CHECK(dgx_tcl_ref_remove(&tcl, "&font") == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {dgx text &screen 0 0 hi} e]:$e\n") && said("1:can not find font named \"&font\"\n"));
    snprintf(want, sizeof want, "%d\n", dgx_font_draw(&ctx, 0, 40, "hi"));
    CHECK(run(&tcl, "puts [dgx text &screen 0 40 hi -font &small]\n") && said(want));
    CHECK(!error[0]);
    done(&tcl);
}

/* ---- Screens in memory -------------------------------------------------- */

/* screens of a script: their pixels in the memory the program gives, within its limit, back when they go */
static void test_vscreen(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(4000);
    CHECK(setup(&tcl, 0));
    dgx_tcl_draw_memory(NULL);
    CHECK(run(&tcl, "puts [catch {dgx vscreen 4 4} e]:$e\n") && said("1:no memory for screens: the program gives it by dgx_tcl_draw_memory()\n"));
    dgx_tcl_draw_memory(&pixels);
    /* a screen without a name, held while a value refers to it */
    CHECK(run(&tcl, "set s [dgx vscreen 10 10]\nputs [string range $s 0 9]\nputs [dgx size $s]\n") && said("&screen.0x\n10 10\n"));
    CHECK(pixels.used == 200 && pixels.peak == 200);
    /* one with a name, held by it, of 24 bits */
    CHECK(run(&tcl, "puts [dgx vscreen &back 20 20 -bits 24]\n") && said("&back\n") && pixels.used == 1400);
    CHECK(run(&tcl, "puts [catch {dgx vscreen &back 1 1} e]:$e\n") && said("1:reference \"&back\" already exists\n"));
    CHECK(pixels.used == 1400);
    CHECK(run(&tcl, "puts [catch {dgx vscreen 50 30} e]:$e\n") &&
          said("1:no memory for a screen of 50x30 at 16 bits, 3000 bytes: the screens hold 1400 of the 4000 bytes they may\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen 0 5} e]:$e\n") && said("1:bad size 0x5: each side must be from 1 to 32767\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen 5 5 -bits 7} e]:$e\n") && said("1:bad depth 7: must be 1, 4, 8, 12, 16, 18, 24, or 32 bits\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen 5} e]:$e\n") && said("1:wrong # args: should be \"dgx vscreen ?name? width height ?-bits bits?\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen 5 five} e]:$e\n") && said("1:expected integer but got \"five\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx vscreen back 5 5} e]:$e\n") && said("1:bad name \"back\": a reference is named & and parts of letters, digits and _ joined by dots\n"));
    /* the screen made for it was let go */
    CHECK(pixels.used == 1400 && pixels.peak == 1450);
    /* destroyed by its name, and let go with its last value */
    CHECK(run(&tcl, "dgx destroy &back\n") && pixels.used == 200);
    CHECK(run(&tcl, "puts [catch {dgx fill &back 0} e]:$e\n") && said("1:can not find screen named \"&back\"\n"));
    CHECK(run(&tcl, "puts [catch {dgx destroy &screen} e]:$e\n") && began("1:"));
    CHECK(run(&tcl, "unset s\n") && pixels.used == 0);
    /* a screen of 1 bit, its bytes rounded up */
    CHECK(run(&tcl, "set m [dgx vscreen 9 3 -bits 1]\ndgx fill $m 0xffffff\nputs [dgx get $m 8 2]\n") && said("16777215\n"));
    CHECK(pixels.used == 4);
    /* the screens the interpreter holds go when it ends */
    CHECK(run(&tcl, "dgx vscreen &kept 8 8\n") && pixels.used == 132);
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
    CHECK(run(&tcl, "set p [dgx vscreen 8 6]\ndgx fill $p 0x00ff00\ndgx pixel $p 2 2 0\ndgx copy $p &screen 3 4\n"));
    dgx_screen_t *p = dgx_vscreen_init(8, 6, 16, DgxScreenRGB);
    CHECK(p != NULL);
    dgx_fill_rectangle(p, 0, 0, 8, 6, rgb(p, 0x00ff00));
    dgx_set_pixel(p, 2, 2, 0);
    dgx_vscreen_to_screen(expect, 3, 4, p, 0);
    CHECK(same(screen, expect));
    CHECK(run(&tcl, "dgx fill &screen 0xff0000\ndgx copy $p &screen 10 10 -transparent -scale 2\ndgx copy $p &screen\n"));
    dgx_fill_rectangle(expect, 0, 0, expect->width, expect->height, rgb(expect, 0xff0000));
    dgx_vscreen_to_screen(expect, 10, 10, p, DGX_VSCREEN_TRANSPARENT | DGX_VSCREEN_SCALE(2));
    dgx_vscreen_to_screen(expect, 0, 0, p, 0);
    CHECK(same(screen, expect));
    /* the pixel of value 0, made 2x2, left the red under it */
    CHECK(pixel(screen, 14, 14) == 0xff0000 && pixel(screen, 15, 15) == 0xff0000 && pixel(screen, 13, 13) == 0x00ff00);
    /* screens of one depth only, a scale of a byte, and screens only */
    CHECK(run(&tcl, "set d [dgx vscreen 2 2 -bits 24]\nputs [catch {dgx copy $d &screen} e]:$e\n") &&
          said("1:the screens differ in depth: 24 bits and 16 bits\n"));
    CHECK(run(&tcl, "puts [catch {dgx copy $p &screen 0 0 -scale 256} e]:$e\n") && said("1:bad scale 256: must be from 1 to 255\n"));
    CHECK(run(&tcl, "puts [catch {dgx copy &font &screen} e]:$e\n") && said("1:expected reference to screen but \"&font\" refers to font\n"));
    CHECK(run(&tcl, "puts [catch {dgx copy $p hello} e]:$e\n") && said("1:expected reference to screen but got \"hello\"\n"));
    /* a pixel read back as 0xRRGGBB, at the depth of the screen */
    CHECK(run(&tcl, "dgx pixel &screen 1 1 0x123456\nputs [format 0x%06x [dgx get &screen 1 1]]\n") && said("0x103452\n"));
    CHECK(run(&tcl, "puts [catch {dgx get &screen 64 0} e]:$e\n") && said("1:pixel 64,0 is off the screen of 64x48\n"));
    dgx_screen_destroy(&p);
    CHECK(!error[0]);
    done(&tcl);
    CHECK(pixels.used == 0);
    dgx_tcl_draw_memory(NULL);
}

/* a screen that does not give its pixels back, as a display behind a bus */
static void test_unreadable(void)
{
    dgx_tcl_t    tcl;
    dgx_screen_t panel = {.width = 10, .height = 10, .color_bits = 16, .screen_subtype = DgxPhysicalScreenWithBus, .get_pixel = NULL};
    CHECK(setup(&tcl, 0));
    CHECK(dgx_tcl_ref_add(&tcl, "&panel", &dgx_tcl_draw_screen_type, &panel) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {dgx get &panel 1 1} e]:$e\n") &&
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
    CHECK(refused(&cmds, "dgx line &screen 0 0 1 1 0xffffff\ndgx rect &screen 0 0 4 4 0 -fill\ndgx text &screen 0 9 hi -bg 0 -font &f\n", ""));
    CHECK(refused(&cmds, "set s [dgx vscreen 4 4 -bits 8]\ndgx copy $s &screen -transparent 5 6\ndgx get $s 0 0\ndgx destroy $s\n", ""));
    CHECK(refused(&cmds, "dgx line &screen 0 0 1 1\n", "wrong # args: should be \"dgx line screen x0 y0 x1 y1 color\""));
    CHECK(refused(&cmds, "dgx fill &screen red\n", "expected integer but got \"red\""));
    CHECK(refused(&cmds, "dgx circle &screen 1 2 3 4 -fil\n", "bad option \"-fil\": must be -fill"));
    CHECK(refused(&cmds, "dgx circle &screen 1 2 3 4 5\n", "wrong # args: should be \"dgx circle screen x y radius color ?-fill?\""));
    CHECK(refused(&cmds, "dgx text &screen 0 0 hi -font title\n", "expected reference to font but got \"title\""));
    /* the options are words of the script as they are: a flag from a variable is a value, here one too many */
    CHECK(refused(&cmds, "set f -fill\ndgx rect &screen 0 0 1 1 0 $f\n", "wrong # args: should be \"dgx rect screen x y width height color ?-fill?\""));
    CHECK(refused(&cmds, "dgx arc &screen\n", "unknown or ambiguous subcommand \"arc\": must be circle, copy, destroy, fill, get, line, pixel, rect, size, text, or vscreen"));
    CHECK(refused(&cmds, "dgx vscreen 1 1 -bits many\n", "expected integer but got \"many\""));
    /* a build without screens in memory knows no command of them */
    CHECK(refused(&draw_only, "dgx fill &screen 0\n", ""));
    CHECK(refused(&draw_only, "dgx vscreen 4 4\n", "unknown or ambiguous subcommand \"vscreen\": must be circle, fill, line, pixel, rect, size, or text"));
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
 * picture, then a ball that stays in its box, frame by frame, for ten
 * seconds, whose frames the log counts.
 */
static void test_example(void)
{
    static char            text[8192];
    size_t                 n;
    dgx_tcl_memory_t       little = DGX_TCL_MEMORY_HEAP(16 * 1024);
    dgx_tcl_memory_t       pixels = DGX_TCL_MEMORY_HEAP(8 * 1024);
    int32_t                build  = 1401;
    const dgx_tcl_config_t config = {.memory = &little, .stack_cells = 128, .uptime_us = uptime, .output = put_out, .error = put_error};
    dgxt_compile_error_t   err;
    dgx_tcl_t              tcl;
    dgx_screen_t          *cyd = dgx_vscreen_init(320, 240, 16, DgxScreenRGB);
    read_file("../../examples/tcl_draw/main/draw.tcl", text, sizeof text, &n);
    out[0] = error[0] = 0;
    now_ms            = 0;
    dgx_tcl_draw_memory(&pixels);
    CHECK(cyd && dgx_tcl_init(&tcl, &config) == DGX_TCL_OK && dgx_tcl_add_commands(&tcl, &dgx_tcl_draw_commands, NULL) == DGX_TCL_OK &&
          dgx_tcl_add_commands(&tcl, &dgx_tcl_vscreen_commands, NULL) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, cyd) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&title", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK &&
          dgx_tcl_ref_add(&tcl, "&font", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK &&
          dgx_tcl_link_int(&tcl, "build", &build) == DGX_TCL_OK);
    CHECK(start_with(&tcl, &cmds, "draw.tcl", text, &err));
    CHECK(dgx_tcl_step(&tcl, 0, 1000000) == 40);
    CHECK(said("tcl_draw: build 1401, the picture drawn in 0 ms\n"));
    /* the frame of the screen, the paper, the shapes, a pixel of the square, the texts, the frame of the box */
    const uint32_t paper = on16(0x0a1430), edge = on16(0x2850a0), ball = on16(0xff7828);
    CHECK(pixel(cyd, 5, 60) == paper && pixel(cyd, 300, 200) == paper);
    CHECK(all_are(cyd, 0, 0, 320, 1, edge, true) && all_are(cyd, 0, 239, 320, 1, edge, true));
    CHECK(all_are(cyd, 0, 0, 1, 240, edge, true) && all_are(cyd, 319, 0, 1, 240, edge, true));
    CHECK(pixel(cyd, 40, 90) == on16(0xe04848) && pixel(cyd, 10, 66) == 0xffffff && pixel(cyd, 122, 90) == on16(0x48c060));
    CHECK(pixel(cyd, 122 + 24, 90) == 0xffffff && pixel(cyd, 196, 112) != paper);
    CHECK(pixel(cyd, 256 + 10, 70 + 20) == on16(60 << 16 | 120 << 8 | 0x60));
    CHECK(has(cyd, 10, 22, 120, 9, on16(0xffc828)) && has(cyd, 10, 44, 80, 9, on16(0xa0a8c0)) && has(cyd, 28, 124, 40, 9, on16(0xa0a8c0)));
    CHECK(all_are(cyd, 8, 140, 304, 1, edge, true) && all_are(cyd, 8, 231, 304, 1, edge, true));
    CHECK(all_are(cyd, 8, 140, 1, 92, edge, true) && all_are(cyd, 311, 140, 1, 92, edge, true));
    CHECK(!has(cyd, 9, 141, 302, 90, ball));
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
    CHECK(same(cyd, before));
    CHECK(said("tcl_draw: 250 frames in 10000 ms\n") && !error[0]);
    CHECK(pixels.used == 28 * 28 * 2 && little.peak < little.limit);
    dgx_screen_destroy(&before);
    dgx_tcl_deinit(&tcl);
    free_modules();
    CHECK(little.used == 0 && pixels.used == 0);
    dgx_screen_destroy(&cyd);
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
    test_vscreen();
    test_copy();
    test_unreadable();
    test_compile();
    test_example();
    dgxt_tcmd_free(&cmds);
    dgxt_tcmd_free(&draw_only);
    dgx_screen_destroy(&screen);
    dgx_screen_destroy(&expect);
    CHECK_DONE();
}

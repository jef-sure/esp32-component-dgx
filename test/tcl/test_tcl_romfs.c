/*
 * test_tcl_romfs.c
 *
 *  The commands romfs of src/tcl/draw, on a pack the Makefile builds: pictures and fonts taken from it drawn as those
 *  of C are, texts and bytes read, directories listed, from a mapped source and from one that is read in pieces, the
 *  drawing memory counted and given back, errors with their paths, a module loaded from the pack, and the releases of
 *  the pictures and fonts, which the interpreter calls for what a command made and never for what the program lends.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_chart_tcl.h"
#include "dgx_draw_tcl.h"
#include "dgx_font.h"
#include "dgx_image_file.h"
#include "dgx_image_tcl.h"
#include "dgx_jpeg.h"
#include "dgx_jpeg_tcl.h"
#include "dgx_romfs.h"
#include "dgx_romfs_tcl.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_priv.h"
#include "dgx_tcl_romfs.h"
#include "dgx_vscreen.h"
#include "dgx_vscreen_tcl.h"
#include "fonts/GLCD5x7.h"
#include "fonts/TerminusTTFMedium12.h"

/* ---- The releases, counted ------------------------------------------------ */

static int picture_releases, font_releases;

void __real_dgx_tcl_image_picture_release(const dgx_image_file_t *file);
void __real_dgx_tcl_draw_font_release(const dgx_font_t *font);

void __wrap_dgx_tcl_image_picture_release(const dgx_image_file_t *file)
{
    ++picture_releases;
    __real_dgx_tcl_image_picture_release(file);
}

void __wrap_dgx_tcl_draw_font_release(const dgx_font_t *font)
{
    ++font_releases;
    __real_dgx_tcl_draw_font_release(font);
}

/* ---- The drawing memory, which may refuse ---------------------------------- */

static int  drawing_allocs, drawing_refuse_at; /* the allocation refused, from 1; 0 for none */
static long drawing_live;

static void *drawing_alloc(void *arg, size_t size)
{
    if (++drawing_allocs == drawing_refuse_at) return NULL;
    drawing_live += (long)size;
    return malloc(size);
}

static void drawing_free(void *arg, void *p, size_t size)
{
    drawing_live -= (long)size;
    free(p);
}

static dgx_tcl_memory_t drawing = {.alloc = drawing_alloc, .free = drawing_free};

/* ---- The pack -------------------------------------------------------------- */

static uint8_t    *pack;
static size_t      pack_size;
static dgx_romfs_t mapped, pieces;
static int         read_fails_from = -1; /* a source that gives no byte from this offset on; -1 for none */
static esp_err_t   read_error      = ESP_FAIL;
static void (*during_read)(void); /* what happens while the bytes at during_offset are read; NULL for nothing */
static uint32_t during_offset;

static esp_err_t read_piece(void *ctx, uint32_t offset, void *buf, size_t n)
{
    if (read_fails_from >= 0 && offset >= (uint32_t)read_fails_from) return read_error;
    if (during_read && offset == during_offset) during_read();
    memcpy(buf, pack + offset, n);
    return ESP_OK;
}

static void open_pack(void)
{
    FILE *f = fopen(ROMFS_PACK, "rb");
    CHECK(f);
    if (!f) exit(1);
    fseek(f, 0, SEEK_END);
    pack_size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    pack = aligned_alloc(16, (pack_size + 15) / 16 * 16);
    CHECK(fread(pack, 1, pack_size, f) == pack_size);
    fclose(f);
    CHECK(dgx_romfs_open_memory(pack, pack_size, &mapped) == ESP_OK);
    const dgx_romfs_source_t source = {.size = (uint32_t)pack_size, .read = read_piece};
    CHECK(dgx_romfs_open_source(&source, &pieces) == ESP_OK);
}

/* the data of a file of the pack */
static const uint8_t *data_of(const char *path, uint32_t *size)
{
    dgx_romfs_file_t file;
    CHECK(dgx_romfs_find(&mapped, path, &file) == ESP_OK);
    *size = file.size;
    return dgx_romfs_data(&mapped, &file);
}

/* ---- Interpreters ---------------------------------------------------------- */

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);
static char             out[4096], error[2048];

static void put_out(void *arg, const char *text, size_t len)
{
    size_t n = strlen(out);
    snprintf(out + n, sizeof out - n, "%.*s", (int)len, text);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    size_t n = strlen(error);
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

static dgxt_tcmd_t cmds;

static void read_cmds(void)
{
    static const char *const paths[] = {"../../src/tcl/draw/dgx_draw.tcmd", "../../src/tcl/draw/dgx_vscreen.tcmd",
                                        "../../src/tcl/draw/dgx_image.tcmd", "../../src/tcl/draw/dgx_chart.tcmd",
                                        "../../src/tcl/draw/dgx_romfs.tcmd", "../../src/tcl/draw/dgx_jpeg.tcmd"};
    static char              text[6][16384];
    dgxt_compile_error_t     err;
    dgxt_tcmd_init(&cmds, &cmem);
    for (int i = 0; i < 6; ++i) {
        FILE  *f = fopen(paths[i], "rb");
        size_t n = f ? fread(text[i], 1, sizeof text[i] - 1, f) : 0;
        if (f) fclose(f);
        CHECK(n > 0 && dgxt_tcmd_read(&cmds, paths[i], text[i], n, &err));
    }
}

static uint8_t *modules[128];
static size_t   sizes[128];
static int      nmodules;

static dgx_screen_t *screen, *expect;

/* an interpreter with the sets of the drawing and, unless left out, of romfs; the pack lent as &res */
static bool setup_of(dgx_tcl_t *tcl, const dgx_romfs_t *fs, bool romfs)
{
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 256, .output = put_out, .error = put_error};
    out[0] = error[0] = 0;
    return dgx_tcl_init(tcl, &config) == DGX_TCL_OK && dgx_tcl_add_commands(tcl, &dgx_tcl_draw_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_vscreen_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_jpegs_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_image_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_add_commands(tcl, &dgx_tcl_charts_commands, NULL) == DGX_TCL_OK &&
           (!romfs || dgx_tcl_add_commands(tcl, &dgx_tcl_romfs_commands, NULL) == DGX_TCL_OK) &&
           dgx_tcl_ref_add(tcl, "&screen", &dgx_tcl_draw_screen_type, screen) == DGX_TCL_OK &&
           dgx_tcl_ref_add(tcl, "&font", &dgx_tcl_draw_font_type, (void *)&GLCD5x7) == DGX_TCL_OK &&
           dgx_tcl_ref_add(tcl, "&terminus", &dgx_tcl_draw_font_type, (void *)&TerminusTTFMedium12) == DGX_TCL_OK &&
           dgx_tcl_ref_add(tcl, "&res", &dgx_tcl_romfs_pack_type, (void *)fs) == DGX_TCL_OK;
}

static bool setup(dgx_tcl_t *tcl, const dgx_romfs_t *fs)
{
    return setup_of(tcl, fs, true);
}

/* a script compiled, loaded and run to its end; false when it does not compile, load or end */
static bool run(dgx_tcl_t *tcl, const char *text)
{
    const dgxt_compile_opts_t opts   = {.cmds = &cmds};
    dgxt_source_t             src    = {"a.tcl", text, (uint32_t)strlen(text)};
    uint8_t                  *module = NULL;
    size_t                    size   = 0;
    dgx_tcl_unit_t            unit;
    dgxt_compile_error_t      err;
    if (nmodules == 128 || !dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return false;
    }
    modules[nmodules] = module;
    sizes[nmodules++] = size;
    return dgx_tcl_load(tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK &&
           dgx_tcl_step(tcl, 0, 1000000) == -1;
}

static void done(dgx_tcl_t *tcl)
{
    dgx_tcl_deinit(tcl);
    while (nmodules)
        --nmodules, dgxt_free(&cmem, modules[nmodules], sizes[nmodules]);
    CHECK(memory.used == 0);
    CHECK(drawing.used == 0 && drawing_live == 0);
}

/* the script raises the message, which catch gives; its errorcode too when given */
static void fails(dgx_tcl_t *tcl, const char *command, const char *message, const char *code)
{
    char script[1024], want[1024];
    snprintf(script, sizeof script, "puts [catch {%s} m]:$m\n%s", command, code ? "puts $::errorCode" : "");
    snprintf(want, sizeof want, "1:%s\n%s%s", message, code ? code : "", code ? "\n" : "");
    out[0] = 0;
    CHECK(run(tcl, script));
    CHECK(said(want));
}

/* ---- Screens --------------------------------------------------------------- */

static size_t screen_bytes(const dgx_screen_t *s)
{
    return (size_t)s->width * s->height * 2;
}

static void clear_screens(void)
{
    memset(((dgx_vscreen_t *)screen)->v_array, 0, screen_bytes(screen));
    memset(((dgx_vscreen_t *)expect)->v_array, 0, screen_bytes(expect));
}

static bool screens_equal(void)
{
    return !memcmp(((dgx_vscreen_t *)screen)->v_array, ((dgx_vscreen_t *)expect)->v_array, screen_bytes(screen));
}

static bool screen_drawn(void)
{
    const uint8_t *p = ((dgx_vscreen_t *)screen)->v_array;
    for (size_t i = 0; i < screen_bytes(screen); ++i)
        if (p[i]) return true;
    return false;
}

/* the picture of the pack drawn by C at x y */
static void draw_icon(int x, int y, unsigned index)
{
    uint32_t         size, colors[256];
    uint8_t          alpha[256];
    dgx_image_file_t file;
    dgx_image_t      image;
    const uint8_t   *bytes = data_of("pictures/icon.dgxi", &size);
    CHECK(dgx_image_file_open(bytes, size, &file) == ESP_OK);
    CHECK(dgx_image_file_colors(&file, expect, colors, alpha) == ESP_OK);
    CHECK(dgx_image_file_image(&file, index, &image) == ESP_OK);
    CHECK(dgx_image_blit(expect, x, y, &image, &(dgx_image_blit_t){.colors = colors, .alpha = alpha, .scale = 1}) == ESP_OK);
}

/* ---- Tests ----------------------------------------------------------------- */

static void test_picture(const dgx_romfs_t *fs, bool copied)
{
    dgx_tcl_t tcl;
    uint32_t  size;
    data_of("pictures/icon.dgxi", &size);
    CHECK(setup(&tcl, fs));
    clear_screens();
    picture_releases = 0;
    CHECK(run(&tcl, "set icon [romfs picture &res pictures/icon.dgxi]\ndgx image draw &screen 3 4 $icon\n"
                    "dgx image draw &screen 40 20 $icon -index 1\nputs [dgx image size $icon]:[dgx image count $icon]"));
    CHECK(said("12 9:2\n"));
    draw_icon(3, 4, 0), draw_icon(40, 20, 1);
    CHECK(screen_drawn() && screens_equal());
    /* the record, and the bytes when the source is not mapped */
    CHECK(copied ? drawing.used > size : drawing.used > 0 && drawing.used < size + 64);
    CHECK(picture_releases == 0);
    CHECK(run(&tcl, "unset icon"));
    CHECK(picture_releases == 1 && drawing.used == 0 && drawing_live == 0);
    /* one that no variable holds goes with its command, and one held to the end goes with the interpreter */
    CHECK(run(&tcl, "puts [dgx image size [romfs picture &res pictures/icon.dgxi]]\nset held [romfs picture &res pictures/icon.dgxi]"));
    CHECK(said("12 9\n"));
    CHECK(drawing.used > 0);
    done(&tcl);
    CHECK(picture_releases == 3);
}

static void test_jpeg(const dgx_romfs_t *fs, bool copied)
{
    dgx_tcl_t      tcl;
    uint32_t       size;
    const uint8_t *bytes = data_of("pictures/card.jpg", &size);
    CHECK(setup(&tcl, fs));
    clear_screens();
    CHECK(run(&tcl, "set card [romfs jpeg &res pictures/card.jpg]\ndgx jpeg draw &screen 3 4 $card\nputs [dgx jpeg size $card]"));
    CHECK(said("93 61\n"));
    CHECK(dgx_jpeg_draw(expect, 3, 4, &(dgx_jpeg_t){.data = bytes, .size = size}, 0) == ESP_OK);
    CHECK(screen_drawn() && screens_equal());
    /* the record, and the bytes when the source is not mapped */
    CHECK(copied ? drawing.used > size : drawing.used > 0 && drawing.used < 256);
    CHECK(run(&tcl, "unset card"));
    CHECK(drawing.used == 0 && drawing_live == 0);
    fails(&tcl, "romfs jpeg &res texts/help.txt", "\"texts/help.txt\" is not a JPEG picture", "ESP_ERR error 258");
    fails(&tcl, "romfs jpeg &res texts/empty.txt", "\"texts/empty.txt\" is not a JPEG picture", NULL);
    CHECK(drawing.used == 0);
    done(&tcl);
}

static void test_font(const dgx_romfs_t *fs, bool copied)
{
    dgx_tcl_t tcl;
    uint32_t  size;
    data_of("fonts/f.dgxf", &size);
    CHECK(setup(&tcl, fs));
    clear_screens();
    font_releases = 0;
    /* the font of the pack draws as the font of C it was made of */
    CHECK(run(&tcl, "set f [romfs font &res fonts/f.dgxf]\ndgx text draw &screen 3 20 {Hello, pack 12} -font $f\n"
                    "puts [dgx text size Hello -font $f]:[dgx text size Hello -font &terminus]"));
    char *colon = strchr(out, ':');
    CHECK(colon && !strncmp(out, colon + 1, (size_t)(colon - out)));
    out[0] = 0;
    dgx_screen_t *lent = screen;
    screen             = expect;
    dgx_tcl_t c;
    CHECK(setup(&c, fs) && run(&c, "dgx text draw &screen 3 20 {Hello, pack 12} -font &terminus"));
    dgx_tcl_deinit(&c);
    screen = lent;
    CHECK(screen_drawn() && screens_equal());
    CHECK(copied ? drawing.used > size : drawing.used > 0 && drawing.used < 256);
    CHECK(run(&tcl, "unset f"));
    CHECK(font_releases == 1 && drawing.used == 0 && drawing_live == 0);
    done(&tcl);
}

/* a chart remembers the font of an axis and draws it again after the script let its last reference go */
static void test_font_of_axis(const dgx_romfs_t *fs)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, fs));
    font_releases = 0;
    CHECK(run(&tcl, "set c [dgx chart new 30 4 80 40 8]\ndgx chart series $c line 0xffffff\n"
                    "set f [romfs font &res fonts/f.dgxf]\n"
                    "dgx chart axis &screen $c left -font $f\ndgx chart axis &screen $c bottom -font $f -labels {a b}\n"
                    "dgx chart axis &screen $c left -font $f\nunset f\n"));
    CHECK(font_releases == 1);
    clear_screens();
    CHECK(run(&tcl, "dgx chart push &screen $c 1 ; dgx chart draw &screen $c"));
    CHECK(screen_drawn() && drawing.used > 0);
    /* another font in place of one axis, none for the other: the font of the pack goes with its last holder */
    CHECK(run(&tcl, "dgx chart axis &screen $c left\ndgx chart axis &screen $c bottom -font {}\ndgx chart draw &screen $c"));
    const size_t without = drawing.used;
    CHECK(run(&tcl, "dgx chart axis &screen $c right -font [romfs font &res fonts/f.dgxf]\ndgx chart draw &screen $c"));
    CHECK(drawing.used > without);
    CHECK(run(&tcl, "unset c"));
    CHECK(drawing.used == 0 && drawing_live == 0);
    /* a chart and its font still there at the end of the interpreter */
    CHECK(run(&tcl, "set c [dgx chart new 30 4 80 40 8]\ndgx chart axis &screen $c left -font [romfs font &res fonts/f.dgxf]"));
    done(&tcl);
}

static void test_read(const dgx_romfs_t *fs)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, fs));
    CHECK(run(&tcl, "set t [romfs read &res texts/help.txt]\nputs -nonewline $t\nputs [string length $t]\n"
                    "set b [romfs read &res texts/help.txt -bytes]\nputs [string length $b]\n"
                    "puts [romfs size &res texts/help.txt]:[romfs size &res pictures/icon.dgxi]"));
    uint32_t size;
    data_of("pictures/icon.dgxi", &size);
    char want[128];
    snprintf(want, sizeof want, "Привет, DGX!\n13\n19\n19:%u\n", (unsigned)size);
    CHECK(said(want));
    /* the text is drawn as the same text of the script */
    clear_screens();
    CHECK(run(&tcl, "dgx text draw &screen 0 20 [string trim [romfs read &res texts/help.txt]]"));
    dgx_screen_t *lent = screen;
    screen             = expect;
    dgx_tcl_t c;
    CHECK(setup(&c, fs) && run(&c, "dgx text draw &screen 0 20 {Привет, DGX!}"));
    dgx_tcl_deinit(&c);
    screen = lent;
    CHECK(screen_drawn() && screens_equal());
    /* a NUL is a character of a string as any other */
    CHECK(run(&tcl, "set t [romfs read &res texts/nul.txt]\nputs [string length $t]:[expr {$t eq \"a\\000b\"}]"));
    CHECK(said("3:1\n"));
    CHECK(run(&tcl, "puts <[romfs read &res texts/empty.txt]>[string length [romfs read &res texts/empty.txt -bytes]]"));
    CHECK(said("<>0\n"));
    /* what is no UTF-8 is refused as a text and given as bytes */
    fails(&tcl, "romfs read &res texts/bad.txt", "\"texts/bad.txt\" is not UTF-8 text: -bytes gives its bytes", "ESP_ERR error 258");
    fails(&tcl, "romfs read &res texts/surrogate.txt", "\"texts/surrogate.txt\" is not UTF-8 text: -bytes gives its bytes", NULL);
    CHECK(run(&tcl, "set b [romfs read &res texts/bad.txt -bytes]\nbinary scan $b H* h\nputs $h"));
    CHECK(said("6f6b20c328\n"));
    CHECK(drawing.used == 0);
    done(&tcl);
}

/* no memory of the interpreter for what is read: the error of Tcl, the interpreter usable after */
static void test_read_memory(const dgx_romfs_t *fs)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, fs));
    /* room for the script, not for the file of 60000 bytes */
    memory.limit = memory.used + 32000;
    fails(&tcl, "romfs read &res texts/big.bin -bytes", "out of memory", NULL);
    fails(&tcl, "romfs read &res texts/big.bin", "out of memory", NULL);
    CHECK(run(&tcl, "puts [romfs size &res texts/big.bin]"));
    CHECK(said("60000\n"));
    memory.limit = 0;
    done(&tcl);
}

static void test_list(const dgx_romfs_t *fs)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, fs));
    CHECK(run(&tcl, "puts [romfs list &res]\nputs [romfs list &res /]\nputs [romfs list &res pictures/]\nputs [romfs list &res tcl]"));
    CHECK(said("fonts/ pictures/ tcl/ texts/ void/\nfonts/ pictures/ tcl/ texts/ void/\ncard.jpg icon.dgxi\nmod.dgxt\n"));
    /* an empty directory, and a name of another alphabet */
    CHECK(run(&tcl, "puts <[romfs list &res void]>[romfs exists &res void]\n"
                    "puts [romfs read &res texts/пример.txt]:[romfs size &res texts/пример.txt]"));
    CHECK(said("<>1\nимя:6\n"));
    CHECK(run(&tcl, "puts [romfs exists &res texts][romfs exists &res texts/help.txt][romfs exists &res /texts/]"
                    "[romfs exists &res none][romfs exists &res texts/help.txt/x]"));
    CHECK(said("11100\n"));
    CHECK(drawing.used == 0);
    done(&tcl);
}

static void test_errors(const dgx_romfs_t *fs)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, fs));
    static const char *const commands[] = {"picture", "font", "read", "size"};
    char                     command[128], message[512];
    for (int i = 0; i < 4; ++i) {
        snprintf(command, sizeof command, "romfs %s &res no/such", commands[i]);
        fails(&tcl, command, "\"no/such\" is not in the pack", "ESP_ERR error 261");
        snprintf(command, sizeof command, "romfs %s &res texts", commands[i]);
        fails(&tcl, command, "\"texts\" is a directory", "ESP_ERR error 258");
    }
    fails(&tcl, "romfs list &res none", "\"none\" is not in the pack", NULL);
    fails(&tcl, "romfs list &res texts/help.txt", "\"texts/help.txt\" is not a directory", "ESP_ERR error 258");
    fails(&tcl, "romfs picture &res texts/help.txt", "\"texts/help.txt\" is not a file of pictures DGX reads", "ESP_ERR error 258");
    fails(&tcl, "romfs font &res texts/help.txt", "\"texts/help.txt\" is not a font file DGX reads", "ESP_ERR error 258");
    fails(&tcl, "romfs picture &res texts/empty.txt", "\"texts/empty.txt\" is not a file of pictures DGX reads", NULL);
    fails(&tcl, "romfs font &res texts/empty.txt", "\"texts/empty.txt\" is not a font file DGX reads", NULL);
    /* paths the reader refuses, and what a string in C would cut */
    fails(&tcl, "romfs size &res texts//help.txt", "bad path \"texts//help.txt\"", "ESP_ERR error 258");
    fails(&tcl, "romfs exists &res texts/../texts", "bad path \"texts/../texts\"", NULL);
    fails(&tcl, "romfs read &res texts/help.txt/", "bad path \"texts/help.txt/\"", NULL);
    fails(&tcl, "romfs read &res \"texts/help.txt\\000x\"", "bad path \"texts/help.txt\": a NUL in it", NULL);
    fails(&tcl, "romfs exists &res \"texts\\000\"", "bad path \"texts\": a NUL in it", NULL);
    char long_path[257];
    memset(long_path, 'a', 256), long_path[256] = 0;
    snprintf(command, sizeof command, "romfs size &res [string repeat a 256]");
    snprintf(message, sizeof message, "bad path \"%.255s\": longer than 255 bytes", long_path);
    fails(&tcl, command, message, "ESP_ERR error 258");
    /* a "/" at either end is not of the length: 255 bytes between them name nothing */
    snprintf(command, sizeof command, "romfs size &res /[string repeat a 255]/");
    snprintf(message, sizeof message, "\"/%.254s\" is not in the pack", long_path);
    fails(&tcl, command, message, NULL);
    static const dgx_romfs_t closed;
    CHECK(dgx_tcl_ref_add(&tcl, "&gone", &dgx_tcl_romfs_pack_type, (void *)&closed) == DGX_TCL_OK);
    for (int i = 0; i < 4; ++i) {
        snprintf(command, sizeof command, "romfs %s &gone x", commands[i]);
        fails(&tcl, command, "can't read \"x\": the pack is not open", "ESP_ERR error 258");
    }
    fails(&tcl, "romfs exists &gone x", "can't read \"x\": the pack is not open", NULL);
    fails(&tcl, "romfs list &gone", "can't read \"\": the pack is not open", NULL);
    fails(&tcl, "romfs list &font", "expected reference to pack but \"&font\" refers to font", NULL);
    CHECK(drawing.used == 0);
    /* no drawing memory, then one too small */
    dgx_tcl_draw_memory(NULL);
    fails(&tcl, "romfs picture &res pictures/icon.dgxi",
          "no memory for the picture \"pictures/icon.dgxi\": the program gives it by dgx_tcl_draw_memory()", NULL);
    fails(&tcl, "romfs font &res fonts/f.dgxf", "no memory for the font \"fonts/f.dgxf\": the program gives it by dgx_tcl_draw_memory()", NULL);
    CHECK(run(&tcl, "puts [romfs size &res fonts/f.dgxf]"));
    out[0] = 0;
    dgx_tcl_draw_memory(&drawing);
    drawing.limit = 8;
    CHECK(run(&tcl, "puts [catch {romfs picture &res pictures/icon.dgxi} m]:$m"));
    CHECK(!strncmp(out, "1:no memory for the picture \"pictures/icon.dgxi\" of ", 50));
    CHECK(drawing.used == 0);
    drawing.limit = 0;
    done(&tcl);
}

/* each allocation of the drawing memory refused in turn: an error, and all given back */
static void test_refused_memory(const dgx_romfs_t *fs)
{
    static const char *const commands[] = {"romfs picture &res pictures/icon.dgxi", "romfs font &res fonts/f.dgxf", "romfs jpeg &res pictures/card.jpg"};
    for (int i = 0; i < 3; ++i) {
        for (int at = 1;; ++at) {
            dgx_tcl_t tcl;
            char      script[128];
            CHECK(setup(&tcl, fs));
            drawing_allocs = 0, drawing_refuse_at = at;
            snprintf(script, sizeof script, "puts [catch {%s} m]:$m", commands[i]);
            CHECK(run(&tcl, script));
            drawing_refuse_at      = 0;
            const bool made        = out[0] == '0';
            CHECK(made || !strncmp(out, "1:no memory for ", 16));
            done(&tcl);
            if (made) break;
        }
    }
}

/* the source fails to give a file after it was found: the error of Tcl with the path, and nothing kept */
static void test_source_fails(void)
{
    static const char *const paths[][2] = {{"picture", "pictures/icon.dgxi"}, {"font", "fonts/f.dgxf"}, {"read", "texts/help.txt"}, {"jpeg", "pictures/card.jpg"}};
    for (int i = 0; i < 4; ++i) {
        dgx_tcl_t        tcl;
        dgx_romfs_file_t file;
        char             command[128], message[256];
        CHECK(setup(&tcl, &pieces));
        CHECK(dgx_romfs_find(&mapped, paths[i][1], &file) == ESP_OK);
        read_fails_from = (int)file.offset;
        snprintf(command, sizeof command, "romfs %s &res %s", paths[i][0], paths[i][1]);
        snprintf(message, sizeof message, "can't read \"%s\": error", paths[i][1]);
        fails(&tcl, command, message, "ESP_ERR error -1");
        if (i == 2) fails(&tcl, "romfs read &res texts/help.txt -bytes", message, NULL);
        CHECK(drawing.used == 0);
        /* the card taken out: nothing is found */
        read_fails_from = 0;
        fails(&tcl, "romfs exists &res texts", "can't read \"texts\": error", NULL);
        fails(&tcl, "romfs list &res", "can't read \"\": error", NULL);
        /* what the reader says of a path, said by the source, is no bad path */
        read_error = ESP_ERR_INVALID_ARG;
        fails(&tcl, "romfs exists &res texts", "can't read \"texts\": error", "ESP_ERR error -1");
        read_error      = ESP_FAIL;
        read_fails_from = -1;
        done(&tcl);
    }
}

/* charts with a font the program lends and with one of the pack, let go in either order */
static void test_charts_of_two_fonts(const dgx_romfs_t *fs)
{
    static const char *const orders[] = {"unset lent ; unset packed", "unset packed ; unset lent"};
    for (int i = 0; i < 2; ++i) {
        dgx_tcl_t tcl;
        CHECK(setup(&tcl, fs));
        CHECK(run(&tcl, "set lent [dgx chart new 2 2 40 20 8]\ndgx chart series $lent line 0xffffff\ndgx chart axis &screen $lent left -font &font\n"
                        "set packed [dgx chart new 50 2 40 20 8]\ndgx chart series $packed line 0xffffff\n"
                        "dgx chart axis &screen $packed left -font [romfs font &res fonts/f.dgxf]\n"));
        CHECK(run(&tcl, orders[i]));
        CHECK(drawing.used == 0 && drawing_live == 0);
        done(&tcl);
    }
}

#define HOLD_ONE                                                                                                        \
    "set p [romfs picture &res pictures/icon.dgxi]\nset f [romfs font &res fonts/f.dgxf]\n"                             \
    "set c [dgx chart new 2 2 40 20 8]\ndgx chart series $c line 0xffffff\ndgx chart axis &screen $c left -font $f\n"

/* two interpreters with records of both at once, dropped in either order */
static void test_two_interpreters(const dgx_romfs_t *fs)
{
    for (int first = 0; first < 2; ++first) {
        dgx_tcl_t tcl[2];
        CHECK(setup(&tcl[0], fs) && run(&tcl[0], HOLD_ONE));
        const size_t one = drawing.used;
        CHECK(setup(&tcl[1], fs) && run(&tcl[1], HOLD_ONE));
        CHECK(drawing.used == 2 * one);
        dgx_tcl_deinit(&tcl[first]);
        CHECK(drawing.used == one);
        clear_screens();
        CHECK(run(&tcl[!first], "dgx image draw &screen 0 0 $p ; dgx text draw &screen 20 20 x -font $f ; dgx chart draw &screen $c"));
        CHECK(screen_drawn());
        done(&tcl[!first]);
    }
}

/* another drawing memory given while records live: each goes back to the memory it came from */
static void test_memory_replaced(const dgx_romfs_t *fs)
{
    static dgx_tcl_memory_t other = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t               tcl;
    CHECK(setup(&tcl, fs));
    CHECK(run(&tcl, HOLD_ONE));
    dgx_tcl_draw_memory(&other);
    CHECK(run(&tcl, "unset p f c"));
    CHECK(drawing.used == 0 && drawing_live == 0 && other.used == 0);
    dgx_tcl_draw_memory(&drawing);
    done(&tcl);
}

static dgx_tcl_memory_t  elsewhere = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t *given_during_read;

static void replace_memory(void)
{
    dgx_tcl_draw_memory(given_during_read);
}

/* another task gives another drawing memory, or none, while a file is read into the first */
static void test_memory_replaced_during_read(void)
{
    static const char *const scripts[] = {"set x [romfs picture &res pictures/icon.dgxi]", "set x [romfs font &res fonts/f.dgxf]"};
    static const char *const paths[] = {"pictures/icon.dgxi", "fonts/f.dgxf"};
    for (int i = 0; i < 4; ++i) {
        dgx_tcl_t        tcl;
        dgx_romfs_file_t file;
        CHECK(setup(&tcl, &pieces));
        CHECK(dgx_romfs_find(&mapped, paths[i & 1], &file) == ESP_OK);
        during_offset     = file.offset;
        given_during_read = i & 2 ? &elsewhere : NULL;
        during_read       = replace_memory;
        CHECK(run(&tcl, scripts[i & 1]));
        during_read = NULL;
        CHECK(!error[0] && drawing.used > file.size && elsewhere.used == 0);
        CHECK(run(&tcl, "unset x"));
        CHECK(drawing.used == 0 && drawing_live == 0 && elsewhere.used == 0);
        dgx_tcl_draw_memory(&drawing);
        done(&tcl);
    }
}

/* what the program lends is never let go, and a release given what no command made does nothing */
static void test_lent(void)
{
    dgx_tcl_t        tcl;
    uint32_t         size;
    dgx_image_file_t file;
    const uint8_t   *bytes = data_of("pictures/icon.dgxi", &size);
    CHECK(dgx_image_file_open(bytes, size, &file) == ESP_OK);
    CHECK(setup(&tcl, &mapped));
    CHECK(dgx_tcl_ref_add(&tcl, "&icon", &dgx_tcl_image_picture_type, &file) == DGX_TCL_OK);
    picture_releases = font_releases = 0;
    CHECK(run(&tcl, "set i &icon ; set f &font\ndgx image draw &screen 0 0 $i\ndgx text draw &screen 0 20 x -font $f\nunset i f"));
    CHECK(dgx_tcl_ref_remove(&tcl, "&icon") == DGX_TCL_OK);
    done(&tcl);
    CHECK(picture_releases == 0 && font_releases == 0);
    __real_dgx_tcl_draw_font_release(&TerminusTTFMedium12);
    __real_dgx_tcl_image_picture_release(&file);
    CHECK(file.count == 2);
}

/* a module of the pack is loaded where it lies; an interpreter without its set refuses it with the name of the command */
static void test_module(void)
{
    uint32_t       size;
    const uint8_t *module = data_of("tcl/mod.dgxt", &size);
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    CHECK(setup(&tcl, &mapped));
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    CHECK(dgx_tcl_step(&tcl, 0, 1000000) == -1);
    CHECK(said("fonts/ pictures/ tcl/ texts/ void/\n19\n"));
    done(&tcl);
    CHECK(setup_of(&tcl, &mapped, false));
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR);
    CHECK(strstr(error, "romfs list"));
    done(&tcl);
}

int main(void)
{
    screen = dgx_vscreen_init(160, 80, 16, DgxScreenRGB);
    expect = dgx_vscreen_init(160, 80, 16, DgxScreenRGB);
    open_pack();
    read_cmds();
    dgx_tcl_draw_memory(&drawing);
    for (int i = 0; i < 2; ++i) {
        const dgx_romfs_t *fs = i ? &pieces : &mapped;
        test_picture(fs, i);
        test_jpeg(fs, i);
        test_font(fs, i);
        test_font_of_axis(fs);
        test_read(fs);
        test_read_memory(fs);
        test_list(fs);
        test_errors(fs);
        test_refused_memory(fs);
        test_charts_of_two_fonts(fs);
        test_two_interpreters(fs);
        test_memory_replaced(fs);
    }
    test_memory_replaced_during_read();
    test_source_fails();
    test_lent();
    test_module();
    dgxt_tcmd_free(&cmds);
    dgx_screen_destroy(&screen);
    dgx_screen_destroy(&expect);
    free(pack);
    CHECK_DONE();
}

/*
 * test_tcl_old.c
 *
 *  Modules compiled with the descriptions the commands in C had before,
 *  run with the commands as they are now (dgx_tclc -H with -O): the words
 *  laid out anew, their defaults those of the module, the bits of the word
 *  given, commands called again after a wait or once more to end, bodies
 *  and expressions, the class of old/old.tcmd; a description that is none
 *  of the old ones refused; and memory that fails at each allocation.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "check.h"
#include "dgx_tcl_priv.h"
#include "old_tcl.h"

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);

static char   out[4096], errors[4096];
static size_t nout, nerrors;
static int    things, cancelled;

static void put(char *buf, size_t *n, const char *text, size_t len)
{
    if (*n + len >= 4096) len = 4095 - *n;
    memcpy(buf + *n, text, len);
    *n += len;
    buf[*n] = 0;
}

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    put(out, &nout, text, len);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)file, (void)line, (void)info;
    put(errors, &nerrors, message, strlen(message));
    put(errors, &nerrors, "\n", 1);
}

static bool taken(char *buf, size_t *n, const char *what, const char *text)
{
    bool same = !strcmp(buf, text);
    if (!same) fprintf(stderr, "    %s \"%s\", not \"%s\"\n", what, buf, text);
    *n     = 0;
    buf[0] = 0;
    return same;
}

static bool said(const char *text)
{
    return taken(out, &nout, "output", text);
}

static bool told(const char *text)
{
    return taken(errors, &nerrors, "told", text);
}

/* ---- The functions of the commands, as they are now ---------------------- */

static dgx_tcl_status_t tell(dgx_tcl_call_t *call, const char *text)
{
    return dgx_tcl_return_str(call, text, strlen(text));
}

/* an option not given shows as -: its value is that of the module's description, or of this one when it has none there */
dgx_tcl_status_t otest_draw(dgx_tcl_call_t *call, float col, int32_t row, int32_t depth, uint32_t tint, float width, otest_align_t align,
                            bool thin, dgx_tcl_value_t note, dgx_tcl_list_t gaps, int32_t side, uint32_t given)
{
    static const char *const aligns[] = {"top", "right", "center", "left"};
    char                     text[200];
    snprintf(text, sizeof text, "%.1f %d %d tint%s%x width%s%.1f align%s%s thin%s%d note%s gaps%s%d side%s%d", (double)col, (int)row, (int)depth,
             given & OTEST_DRAW_GIVEN_TINT ? "=" : "-", (unsigned)tint, given & OTEST_DRAW_GIVEN_WIDTH ? "=" : "-", (double)width,
             given & OTEST_DRAW_GIVEN_ALIGN ? "=" : "-", aligns[align], given & OTEST_DRAW_GIVEN_THIN ? "=" : "-", thin,
             given & OTEST_DRAW_GIVEN_NOTE ? "=" : "-", given & OTEST_DRAW_GIVEN_GAPS ? "=" : "-", (int)dgx_tcl_list_count(gaps),
             given & OTEST_DRAW_GIVEN_SIDE ? "=" : "-", (int)side);
    (void)note;
    return tell(call, text);
}

dgx_tcl_status_t otest_mode(dgx_tcl_call_t *call, otest_how_t how)
{
    return tell(call, how == OTEST_HOW_SLOW ? "slow" : how == OTEST_HOW_OFF ? "off" : "fast");
}

dgx_tcl_status_t otest_keep(dgx_tcl_call_t *call, dgx_tcl_str_t text, dgx_tcl_list_t list)
{
    char t[64];
    snprintf(t, sizeof t, "%.*s of %d", (int)text.len, text.text, (int)dgx_tcl_list_count(list));
    return tell(call, t);
}

dgx_tcl_status_t otest_wait(dgx_tcl_call_t *call, float scale, dgx_tcl_list_t list, int32_t ms)
{
    char t[64];
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        cancelled++;
        return DGX_TCL_OK;
    }
    if (call->entry < 2) return dgx_tcl_wait_ms(call, ms);
    snprintf(t, sizeof t, "%.1f %d %d", (double)scale, (int)dgx_tcl_list_count(list), (int)ms);
    return tell(call, t);
}

dgx_tcl_status_t otest_each(dgx_tcl_call_t *call, dgx_tcl_var_t var, int32_t n, int32_t from, dgx_tcl_body_t body)
{
    if (call->entry && call->code == DGX_TCL_BREAK) return DGX_TCL_OK;
    if (call->entry && call->code != DGX_TCL_OK && call->code != DGX_TCL_CONTINUE) return call->code;
    if ((int32_t)call->entry >= n) return DGX_TCL_OK;
    if (dgx_tcl_var_set_int(call->tcl, var, from + (int32_t)call->entry) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_run(call, body);
}

dgx_tcl_status_t otest_when(dgx_tcl_call_t *call, bool late, dgx_tcl_expr_t cond, dgx_tcl_script_t script)
{
    bool is;
    (void)script;
    if (!call->entry) return dgx_tcl_eval(call, cond);
    if (call->code != DGX_TCL_OK) return call->code;
    if (dgx_tcl_value_bool(call, call->result, &is) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return tell(call, late ? "late" : is ? "yes" : "no");
}

dgx_tcl_status_t otest_tail(dgx_tcl_call_t *call, dgx_tcl_value_t first, dgx_tcl_list_t rest)
{
    char    t[64];
    int32_t n;
    if (dgx_tcl_value_int(call, first, &n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    snprintf(t, sizeof t, "%d and %d", (int)n, (int)dgx_tcl_list_count(rest));
    return tell(call, t);
}

dgx_tcl_status_t otest_role_tell(dgx_tcl_call_t *call, dgx_tcl_value_t who, dgx_tcl_str_t how)
{
    (void)who;
    return dgx_tcl_return_str(call, how.text, how.len);
}

void old_thing_free(old_thing_t *t)
{
    things--;
    free(t);
}

dgx_tcl_status_t otest_gadget(dgx_tcl_call_t *call, dgx_tcl_str_t path, float size, int32_t color, uint32_t given)
{
    old_thing_t *t = malloc(sizeof *t);
    (void)path, (void)given;
    if (!t) return DGX_TCL_ERROR;
    *t = (old_thing_t){color, size};
    things++;
    return dgx_tcl_return_instance(call, t);
}

dgx_tcl_status_t otest_gadget_configure(dgx_tcl_call_t *call, old_thing_t *self, int32_t color, float size, uint32_t given)
{
    if (given & OTEST_GADGET_CONFIGURE_GIVEN_COLOR) self->color = color;
    if (given & OTEST_GADGET_CONFIGURE_GIVEN_SIZE) self->size = size;
    (void)call;
    return DGX_TCL_OK;
}

dgx_tcl_status_t otest_gadget_size(dgx_tcl_call_t *call, old_thing_t *self, float scale)
{
    char t[64];
    snprintf(t, sizeof t, "%.1f color %d", (double)(self->size * scale), self->color);
    return tell(call, t);
}

dgx_tcl_number_t otest_field_get(void *owner, uint32_t field)
{
    (void)owner, (void)field;
    return (dgx_tcl_number_t){0};
}

/* ---- Modules -------------------------------------------------------------- */

static uint8_t *compile(const char *description, const char *text, size_t *size)
{
    static char          desc[8192];
    FILE                *f = fopen(description, "rb");
    size_t               n = f ? fread(desc, 1, sizeof desc, f) : 0;
    dgxt_tcmd_t          cmds;
    dgxt_source_t        src  = {.name = "old.tcl", .text = text, .len = (uint32_t)strlen(text)};
    dgxt_compile_opts_t  opts = {.cmds = &cmds};
    dgxt_compile_error_t err;
    uint8_t             *module = NULL;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    if (!n || !dgxt_tcmd_read(&cmds, description, desc, n, &err) || !dgxt_compile(&cmem, &src, 1, &opts, &module, size, &err))
        fprintf(stderr, "compiling with %s: %u: %s\n", description, (unsigned)err.line, err.text);
    dgxt_tcmd_free(&cmds);
    return module;
}

/* loads and starts a module with the commands as they are now, and runs it for ms milliseconds; the status of the load */
static dgx_tcl_status_t play(dgx_tcl_memory_t *m, const uint8_t *module, size_t size, uint32_t ms)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 200, .output = put_out, .error = put_error};
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    dgx_tcl_status_t       st;
    dgx_tcl_init(&tcl, &config);
    st = dgx_tcl_add_commands(&tcl, &otest_commands, NULL);
    if (st == DGX_TCL_OK) st = dgx_tcl_load(&tcl, module, size, &unit);
    if (st == DGX_TCL_OK && (st = dgx_tcl_start(&tcl, &unit, 0)) == DGX_TCL_OK)
        for (uint32_t t = 0; t < ms && dgx_tcl_step(&tcl, t, 100000) >= 0; t++) {
        }
    dgx_tcl_deinit(&tcl);
    return st;
}

static bool run_for(const char *description, const char *text, uint32_t ms)
{
    size_t   size;
    uint8_t *module = compile(description, text, &size);
    if (!module) return false;
    dgx_tcl_status_t st = play(&memory, module, size, ms);
    dgxt_free(&cmem, module, size);
    return st == DGX_TCL_OK && !memory.used && !things;
}

static bool run(const char *description, const char *text)
{
    return run_for(description, text, 100) && told("");
}

#define NOW   "old/old.tcmd"
#define FIRST "old/1/old.tcmd"
#define LAST  "old/2/old.tcmd"

static void test_words(void)
{
    /* as it is now, for the rest to be told from */
    CHECK(run(NOW, "puts [draw 1]\n") && said("1.0 0 7 tint-10 width-2.5 align-top thin-0 note- gaps-0 side-7\n"));
    /* the defaults are those the module was compiled with, but for the words it does not know */
    CHECK(run(FIRST, "puts [draw 1]\n") && said("1.0 0 7 tint-10 width-1.0 align-left thin-0 note- gaps-2 side-1\n"));
    CHECK(run(LAST, "puts [draw 1]\n") && said("1.0 0 7 tint-10 width-1.5 align-left thin-0 note- gaps-0 side-7\n"));
    /* what a call gives, each word constant and computed */
    CHECK(run(FIRST, "puts [draw -3 4 -align right -width 6 -thin -gaps {5 6 7} -side RIGHT]\n") &&
          said("-3.0 4 7 tint-10 width=6.0 align=right thin=1 note- gaps=3 side=2\n"));
    CHECK(run(FIRST, "set x 9; set a center; set g [list 1 2]\nputs [draw $x $x -align $a -width [expr {$x * 2}] -gaps $g]\n") &&
          said("9.0 9 7 tint-10 width=18.0 align=center thin-0 note- gaps-2 side-1\n"));
    /* without a word given an option of the value of its default is one left out; with one it is told */
    CHECK(run(FIRST, "puts [draw 1 -width 1]\n") && said("1.0 0 7 tint-10 width-1.0 align-left thin-0 note- gaps-2 side-1\n"));
    CHECK(run(LAST, "puts [draw 1 -width 1.5 -thin -align top]\n") && said("1.0 0 7 tint-10 width=1.5 align=top thin=1 note- gaps-0 side-7\n"));
    /* the words after {*}, laid out when the call runs */
    CHECK(run(FIRST, "set l {2 3}\nputs [draw {*}$l -align center]\n") &&
          said("2.0 3 7 tint-10 width-1.0 align=center thin-0 note- gaps-2 side-1\n"));
    /* a word that does not read as the module's description has it is the error of that one */
    CHECK(run(FIRST, "set x 1.5\nputs [catch {draw $x} e]:$e\n") && said("1:expected integer but got \"1.5\"\n"));
    CHECK(run(FIRST, "set a top\nputs [catch {draw 1 -align $a} e]:$e\n") && said("1:bad align \"top\": must be left, center, or right\n"));
    /* an enum in another order and with more words */
    CHECK(run(FIRST, "set s slow\nputs [mode off][mode slow][mode $s]\n") && said("offslowslow\n"));
    CHECK(run(LAST, "puts [mode off][mode slow]\n") && said("offslow\n"));
    /* an option whose default is made at each call, and a loop of them */
    CHECK(run(FIRST, "for {set i 0} {$i < 100} {incr i} {set r [keep $i]}\nputs $r\n") && said("99 of 3\n"));
    /* the rest of the words, an integer that is any text now, a command of three words */
    CHECK(run(FIRST, "puts [tail 5 a b c]; puts [tail 0x10]; puts [talk role tell me]\n") && said("5 and 3\n16 and 0\nplain\n"));
}

static void test_requests(void)
{
    /* called again: the words are laid out anew at each entry */
    CHECK(run(FIRST, "puts [wait 5]; puts [wait 2 -scale 4]\n") && said("3.0 2 5\n4.0 2 2\n"));
    /* the end of a script that waits */
    cancelled = 0;
    CHECK(run_for(FIRST, "wait 1000\n", 3) && told("") && said("") && cancelled == 1);
    /* a body, its variable, break and an error of it; an expression */
    CHECK(run(FIRST, "each i 3 {puts $i}\nputs done$i\n") && said("0\n1\n2\ndone2\n"));
    CHECK(run(FIRST, "proc p {} {each i 5 {if {$i == 2} break; puts $i}; return $i}\nputs [p]\n") && said("0\n1\n2\n"));
    CHECK(run(FIRST, "puts [catch {each i 5 {error no$i}} e]:$e\n") && said("1:no0\n"));
    CHECK(run(FIRST, "set a 4\nputs [when {$a > 3} {}][when {$a > 4} {}]\n") && said("yesno\n"));
}

static void test_class(void)
{
    /* the constructor and the members of a class; a subcommand found by the path when the call runs */
    CHECK(run(FIRST, "gadget .g -size 3\nputs [.g size]\n.g configure -size 4\nputs [.g size]\n") && said("3.0 color 5\n4.0 color 5\n"));
    CHECK(run(FIRST, "gadget .g -size 3\n.g configure -size 1\nputs [.g size]\nset p .g\n$p configure -size 8\nputs [$p size]\n") &&
          said("3.0 color 5\n8.0 color 5\n"));
    CHECK(run(LAST, "gadget .g -size 3\n.g configure -size 1\n") && said(""));
    CHECK(run(NOW, "gadget .g -size 3\n.g configure -size 1\nputs [.g size]\n") && said("1.0 color 5\n"));
}

/* a description that is neither the one now nor an old one of the set */
static void test_refused(void)
{
    static const char name[] = "old_other.tcmd";
    char              path[300];
    const char       *dir = getenv("TMPDIR");
    snprintf(path, sizeof path, "%s/%d-%s", dir ? dir : "/tmp", (int)getpid(), name);
    FILE *f = fopen(path, "w");
    CHECK(f && fputs("command mode {how {enum off slow never}}\n", f) >= 0 && !fclose(f));
    CHECK(!run_for(path, "mode off\n", 1) && memory.used == 0 && nerrors && strstr(errors, "\"mode\""));
    told(errors);
    remove(path);
}

static uint32_t allocs, fail_at;

static void *faulty_alloc(void *arg, size_t size)
{
    if (++allocs == fail_at) return NULL;
    return dgx_tcl_heap_alloc(arg, size);
}

static void faulty_free(void *arg, void *ptr, size_t size)
{
    dgx_tcl_heap_free(arg, ptr, size);
}

/* each allocation in turn fails: an error, and everything is let go */
static void test_no_memory(void)
{
    size_t   size;
    bool     ended  = false;
    uint8_t *module = compile(FIRST,
                              "set l {1 2}\nputs [draw {*}$l -gaps {3 4}][keep a]\ngadget .g -size 2\n.g configure -size 3\nputs [.g size]\n"
                              "each i 2 {wait 1}\n",
                              &size);
    CHECK(module != NULL);
    for (fail_at = 1; module && !ended && fail_at < 5000; fail_at++) {
        dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = NULL, .limit = 0};
        allocs             = 0;
        dgx_tcl_status_t st = play(&m, module, size, 20);
        ended              = allocs < fail_at;
        CHECK(m.used == 0 && things == 0);
        /* the script ends as it does with memory enough, or out of memory stops it */
        CHECK(st != DGX_TCL_OK || strstr(errors, "out of memory") ||
              (!nerrors && !strcmp(out, "1.0 2 7 tint-10 width-1.0 align-left thin-0 note- gaps=2 side-1a of 3\n3.0 color 5\n")));
        nout = nerrors = 0;
        out[0] = errors[0] = 0;
    }
    CHECK(ended);
    if (module) dgxt_free(&cmem, module, size);
}

int main(void)
{
    test_words();
    test_requests();
    test_class();
    test_refused();
    test_no_memory();
    CHECK(cmem.used == 0);
    CHECK_DONE();
}

/*
 * test_tcl_link.c
 *
 *  Variables in the memory of the program and their watches: the structure
 *  of link.tcmd, made by dgx_tclc -H as a program makes its own, linked as
 *  settings, and variables of one value; the table made of the description;
 *  memory the program changes itself; what the program is told of a
 *  change; names refused; watches of every kind of write, written from
 *  their own functions, let go there, and held past the end of the
 *  interpreter; values read outside a command; traces of scripts on
 *  variables the program writes; the lines of descriptions and fields
 *  misspelt at build time; and memory that fails at each allocation and
 *  always comes back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"
#include "link_app.h"
#include "link_tcl.h"

/* the memory of the interpreters, and that of the compiler and the descriptions, apart */
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);

/* ---- Output ------------------------------------------------------------- */

static char out[4096], errors[1024];

static void put_out(void *arg, const char *text, size_t len)
{
    size_t n = strlen(out);
    (void)arg;
    if (n + len < sizeof out) memcpy(out + n, text, len), out[n + len] = 0;
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)file, (void)line, (void)info;
    size_t n = strlen(errors), len = strlen(message);
    if (n + len + 1 < sizeof errors) memcpy(errors + n, message, len), memcpy(errors + n + len, "\n", 2);
}

/* whether the output so far is text, which is then taken */
static bool said(const char *text)
{
    bool same = !strcmp(out, text);
    if (!same) fprintf(stderr, "    output \"%s\", not \"%s\"\n", out, text);
    out[0] = 0;
    return same;
}

/* whether the errors told so far are text, which are then taken */
static bool told(const char *text)
{
    bool same = !strcmp(errors, text);
    if (!same) fprintf(stderr, "    errors \"%s\", not \"%s\"\n", errors, text);
    errors[0] = 0;
    return same;
}

/* ---- The program -------------------------------------------------------- */

static settings_t settings;
static int32_t    knob;
static float      gain;
static bool       led;
static char       title[6];

/* the numbers of the fields the program was told changed, as letters from a */
static char changes[64];

/* the interpreter, which the function of changes tries to run when misuse is set */
static dgx_tcl_t *running;
static bool       misuse;

static void settings_changed(void *ctx, int field)
{
    size_t n = strlen(changes);
    CHECK(ctx == &settings && field >= 0 && field < (int)settings_desc.count);
    if (n + 1 < sizeof changes) changes[n] = (char)('a' + field), changes[n + 1] = 0;
    if (misuse) CHECK(dgx_tcl_step(running, 0, 10) == -1);
}

static bool changed(const char *fields)
{
    bool same = !strcmp(changes, fields);
    if (!same) fprintf(stderr, "    changes \"%s\", not \"%s\"\n", changes, fields);
    changes[0] = 0;
    return same;
}

/* a variable bound by the command bind: kept, watched, and what its watch saw */
typedef struct
{
    dgx_tcl_var_t var;
    bool          kept;
    char          log[512];
    bool          rewrite; /* the watch writes its own variable: what it read, with ! after it */
    bool          release; /* the watch lets its variable go */
    int           other;   /* the watch writes the variable of this one, unless -1 */
    bool          held;    /* the interpreter held a value while the watch ran */
    bool          misuse;  /* the watch tries to run, load, start and end the interpreter */
    bool          mark;    /* the watch writes [watch] to the output, which tells when it ran */
} bound_t;

static bound_t bound[4];
static int     nbound;

/* the modules the interpreter reads in place, freed when it ends, and the last loaded */
static uint8_t       *modules[16];
static size_t         sizes[16], nmodules;
static dgx_tcl_unit_t last_unit;

static void log_put(bound_t *b, const char *text, size_t len)
{
    size_t n = strlen(b->log);
    if (n + len + 1 < sizeof b->log) memcpy(b->log + n, text, len), memcpy(b->log + n + len, " ", 2);
}

/* the watch: the text of the variable, read outside a command, valid until it returns whatever writes it meanwhile */
static void watched(dgx_tcl_t *tcl, dgx_tcl_var_t var, void *ctx)
{
    bound_t      *b = ctx;
    dgx_tcl_str_t s;
    CHECK(tcl->call == NULL && var.keep == b->var.keep);
    if (dgx_tcl_var_str(tcl, var, &s) != DGX_TCL_OK) {
        log_put(b, "-", 1);
        return;
    }
    b->held = b->held || tcl->held.kind != DGXT_NONE;
    if (b->misuse) {
        /* each refused, the interpreter as it was */
        dgx_tcl_unit_t unit;
        CHECK(dgx_tcl_step(tcl, 0, 10) == -1 && dgx_tcl_load(tcl, modules[0], sizes[0], &unit) == DGX_TCL_ERROR && !unit.module &&
              dgx_tcl_start(tcl, &last_unit, 0) == DGX_TCL_ERROR);
        dgx_tcl_deinit(tcl);
        CHECK(tcl->modules && tcl->keeps);
    }
    if (b->rewrite) {
        char text[64];
        snprintf(text, sizeof text, "%.*s!", (int)(s.len < 60 ? s.len : 60), s.text);
        /* not called again for its own write */
        CHECK(dgx_tcl_var_set_str(tcl, var, text, strlen(text)) == DGX_TCL_OK);
    }
    if (b->other >= 0) CHECK(dgx_tcl_var_set_str(tcl, bound[b->other].var, s.text, s.len) == DGX_TCL_OK);
    /* the text read stays while the function runs */
    log_put(b, s.text, s.len);
    if (b->mark) put_out(NULL, "[watch]", 7);
    if (b->release) {
        dgx_tcl_var_release(tcl, &b->var);
        b->kept = false;
    }
}

dgx_tcl_status_t tlink_bind(dgx_tcl_call_t *call, dgx_tcl_var_t name)
{
    if (nbound == 4) return dgx_tcl_error(call, DGX_TCL_LIT("too many bound"));
    bound_t *b = &bound[nbound];
    if (dgx_tcl_var_keep(call, &name) != DGX_TCL_OK) return DGX_TCL_ERROR;
    memset(b, 0, sizeof *b);
    b->var   = name;
    b->kept  = true;
    b->other = -1;
    nbound++;
    if (dgx_tcl_watch(call->tcl, name, watched, b) != DGX_TCL_OK) return dgx_tcl_error(call, DGX_TCL_LIT("not watched"));
    return DGX_TCL_OK;
}

dgx_tcl_status_t tlink_poke(dgx_tcl_call_t *call, dgx_tcl_var_t name, dgx_tcl_value_t value)
{
    if (dgx_tcl_var_set(call->tcl, name, value) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, 0);
}

dgx_tcl_status_t tlink_stamp(dgx_tcl_call_t *call, int64_t at, int32_t n)
{
    stamps_t         stamps = {.n = n, .last = -at, .at = at};
    dgx_tcl_status_t st     = dgx_tcl_return_struct(call, &stamps, &stamps_desc);
    memset(&stamps, 0xff, sizeof stamps); /* the result has values of its own */
    return st;
}

static bool saw(int i, const char *text)
{
    size_t n    = strlen(bound[i].log);
    bool   same = n ? !strncmp(bound[i].log, text, n - 1) && strlen(text) == n - 1 : !*text;
    if (!same) fprintf(stderr, "    watch %d saw \"%s\", not \"%s\"\n", i, bound[i].log, text);
    bound[i].log[0] = 0;
    return same;
}

static void release_bound(dgx_tcl_t *tcl)
{
    for (int i = 0; i < nbound; i++)
        if (bound[i].kept) dgx_tcl_var_release(tcl, &bound[i].var);
    nbound = 0;
}

/* ---- Interpreters ------------------------------------------------------- */

static dgxt_tcmd_t cmds;

static void read_cmds(void)
{
    static char          text[4096];
    FILE                *f = fopen("link.tcmd", "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "link.tcmd", text, n, &err));
}

static void program_reset(void)
{
    memset(&settings, 0, sizeof settings);
    memcpy(settings.name, "lamp", 5);
    settings.volume = 5;
    settings.span   = 1000;
    knob            = 0;
    gain            = 0;
    led             = false;
    memcpy(title, "hi", 3);
    changes[0] = out[0] = errors[0] = 0;
    nbound                          = 0;
}

/* an interpreter with the command bind and the variables of the program */
static bool setup(dgx_tcl_t *tcl, dgx_tcl_memory_t *m)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 200, .output = put_out, .error = put_error};
    dgx_tcl_init(tcl, &config);
    running = tcl;
    return dgx_tcl_add_commands(tcl, &tlink_commands, NULL) == DGX_TCL_OK &&
           dgx_tcl_link_struct(tcl, "settings", &settings, &settings_desc, settings_changed, &settings) == DGX_TCL_OK &&
           dgx_tcl_link_int(tcl, "knob", &knob) == DGX_TCL_OK && dgx_tcl_link_float(tcl, "gain", &gain) == DGX_TCL_OK &&
           dgx_tcl_link_bool(tcl, "led", &led) == DGX_TCL_OK && dgx_tcl_link_str(tcl, "title", title, sizeof title) == DGX_TCL_OK;
}

static uint8_t *compile(const char *text, size_t *size, dgxt_compile_error_t *err)
{
    const dgxt_compile_opts_t opts   = {.cmds = &cmds, .source = true};
    dgxt_source_t             src    = {"a.tcl", text, (uint32_t)strlen(text)};
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, size, err)) return NULL;
    return module;
}

/* runs a script to its end, or its pause, in the interpreter */
static bool run(dgx_tcl_t *tcl, const char *text)
{
    dgxt_compile_error_t err;
    size_t               size;
    uint8_t             *module = compile(text, &size, &err);
    dgx_tcl_unit_t      *unit   = &last_unit;
    if (!module) {
        fprintf(stderr, "    compiling: %u: %s\n", (unsigned)err.line, err.text);
        return false;
    }
    if (nmodules == 16) return false;
    modules[nmodules] = module, sizes[nmodules++] = size;
    if (dgx_tcl_load(tcl, module, size, unit) != DGX_TCL_OK || dgx_tcl_start(tcl, unit, 0) != DGX_TCL_OK) return false;
    dgx_tcl_step(tcl, 0, 1000000);
    return true;
}

static void done(dgx_tcl_t *tcl)
{
    release_bound(tcl);
    dgx_tcl_deinit(tcl);
    for (size_t i = 0; i < nmodules; i++)
        dgxt_free(&cmem, modules[i], sizes[i]);
    nmodules = 0;
}

/* the error a script that does not compile gives, line: text */
static bool compile_error(const char *text, const char *want)
{
    dgxt_compile_error_t err;
    size_t               size;
    uint8_t             *module                           = compile(text, &size, &err);
    char                 got[DGXT_COMPILE_ERROR_MAX + 16] = "";
    if (module) dgxt_free(&cmem, module, size);
    else snprintf(got, sizeof got, "%u: %s", (unsigned)err.line, err.text);
    if (strcmp(got, want)) fprintf(stderr, "    \"%s\" gives \"%s\", not \"%s\"\n", text, got, want);
    return !strcmp(got, want) && (module || err.file == 0);
}

/* ---- The table ---------------------------------------------------------- */

static void test_table(void)
{
    static const struct
    {
        const char *name;
        size_t      offset, size;
        uint8_t     kind;
    } want[] = {
        {"volume",     offsetof(settings_t, volume),     1,  DGX_TCL_FIELD_INT8  },
        {"brightness", offsetof(settings_t, brightness), 1,  DGX_TCL_FIELD_UINT8 },
        {"name",       offsetof(settings_t, name),       16, DGX_TCL_FIELD_STRING},
        {"gain",       offsetof(settings_t, gain),       4,  DGX_TCL_FIELD_FLOAT },
        {"on",         offsetof(settings_t, on),         1,  DGX_TCL_FIELD_BOOL  },
        {"count",      offsetof(settings_t, count),      4,  DGX_TCL_FIELD_UINT32},
        {"level",      offsetof(settings_t, level),      2,  DGX_TCL_FIELD_INT16 },
        {"span",       offsetof(settings_t, span),       2,  DGX_TCL_FIELD_UINT16},
        {"total",      offsetof(settings_t, total),      4,  DGX_TCL_FIELD_INT32 },
    };
    CHECK(!strcmp(settings_desc.name, "settings") && settings_desc.count == 9);
    for (uint32_t i = 0; i < 9 && settings_desc.count == 9; i++) {
        const dgx_tcl_field_t *f = &settings_desc.fields[i];
        CHECK(!strcmp(f->name, want[i].name) && f->offset == want[i].offset && f->size == want[i].size && f->kind == want[i].kind);
    }
    CHECK(SETTINGS_FIELD_VOLUME == 0 && SETTINGS_FIELD_NAME == 2 && SETTINGS_FIELD_TOTAL == 8);
    /* the compiler reads the same line */
    const dgxt_tcmd_struct_t *st = dgxt_tcmd_struct(&cmds, "settings", 8);
    CHECK(st && st->desc.count == 9 && !strcmp(st->ctype, "settings_t") && st->line == 7 && !strcmp(cmds.includes[0], "link_app.h"));
}

/* ---- Reading and writing ------------------------------------------------ */

static void test_read_write(void)
{
    dgx_tcl_t tcl;
    program_reset();
    CHECK(setup(&tcl, &memory));
    /* the memory as the program left it, its changes seen at once */
    settings.gain  = INFINITY;
    settings.on    = 2;
    settings.count = UINT32_MAX;
    settings.level = -300;
    CHECK(run(&tcl, "puts [list $settings(volume) $settings(gain) $settings(on) $settings(count) $settings(level) $settings(span) $settings(name)]"));
    CHECK(said("5 Inf 1 -1 -300 1000 lamp\n"));
    settings.gain = NAN;
    memset(settings.name, 'x', sizeof settings.name);
    CHECK(run(&tcl, "puts [list $settings(gain) [string length $settings(name)]]"));
    CHECK(said("NaN 15\n"));
    /* a string filled with no NUL reads as what a write leaves, so the whole structure is written back */
    CHECK(run(&tcl, "dict set settings volume 4; set settings $settings; puts [string length $settings(name)]") && said("15\n"));
    CHECK(settings.volume == 4 && settings.name[14] == 'x' && !settings.name[15] && changed("ac"));
    memcpy(settings.name, "lamp", 5);
    /* the script writes the memory; the program is told of the fields that changed, by their numbers */
    CHECK(run(&tcl, "set settings(volume) -128; set settings(brightness) 255; set settings(name) 0123456789abcde; set settings(gain) 2.5\n"
                    "set settings(on) no; set settings(count) 0x80000000; incr settings(level) 300; set settings(span) 65535\n"
                    "set settings(total) -2147483648; set settings(volume) -128"));
    CHECK(settings.volume == -128 && settings.brightness == 255 && !strcmp(settings.name, "0123456789abcde") && settings.gain == 2.5f &&
          !settings.on && settings.count == 0x80000000u && settings.level == 0 && settings.span == 65535 && settings.total == INT32_MIN);
    CHECK(changed("abcdefghi") && said("") && told(""));
    /* values that do not fit leave the memory as it was, and tell the program of nothing */
    settings_t before = settings;
    CHECK(run(&tcl, "foreach {f v} {volume 128 volume -129 brightness 256 brightness -1 name 0123456789abcdef level 32768 span -1 count 4294967296 "
                    "gain NaN gain x on maybe total 2147483648 volume 1.5} {lappend r [catch {set settings($f) $v}]}; puts $r"));
    CHECK(said("1 1 1 1 1 1 1 1 1 1 1 1 1\n") && changed("") && !memcmp(&before, &settings, sizeof settings));
    /* what is converted by its text, and messages of values that had none: an integer beyond 32 bits, a number, a list of one */
    CHECK(run(&tcl, "set settings(gain) 4294967296; set settings(count) 4294967295; puts $settings(gain),$settings(count)\n"
                    "set settings(count) [expr {-5}]; set settings(gain) [expr {7}]; set settings(volume) [list 9]; set settings(on) [expr {0.5}]\n"
                    "puts $settings(count),$settings(gain),$settings(volume),$settings(on)\n"
                    "foreach {f v} [list volume [expr {200}] span [expr {1.5}] on [list a b] gain [list a b] count [expr {2.5}]] {catch {set settings($f) $v} e; puts $e}"));
    CHECK(said("4294967300.0,-1\n-5,7.0,9,1\n"
               "can't set \"settings(volume)\": 200 is out of the range of int8, -128 to 127\n"
               "can't set \"settings(span)\": expected integer but got \"1.5\"\n"
               "can't set \"settings(on)\": expected boolean value but got \"a b\"\n"
               "can't set \"settings(gain)\": expected floating-point number but got \"a b\"\n"
               "can't set \"settings(count)\": expected integer but got \"2.5\"\n"));
    CHECK(changed("dffdae"));
    settings = before;
    /* a whole write: all or none, then the fields that changed in their order */
    CHECK(run(&tcl, "set q $settings; set q(span) 7; set q(volume) 3; set settings $q\n"
                    "set q(level) 99999; puts [catch {set settings $q} m]$m; set settings $settings"));
    CHECK(settings.span == 7 && settings.volume == 3 && settings.level == 0 && changed("ah"));
    CHECK(said("1can't set \"settings(level)\": 99999 is out of the range of int16, -32768 to 32767\n"));
    /* variables of one value */
    CHECK(run(&tcl, "set knob -7; set gain 1e-3; set led true; set title abcde; puts [list $knob $gain $led $title]"));
    CHECK(knob == -7 && gain == 1e-3f && led && !strcmp(title, "abcde") && said("-7 0.001 1 abcde\n"));
    done(&tcl);
    CHECK(memory.used == 0 && told(""));
}

/* ---- Names refused ------------------------------------------------------ */

/* integers of 64 bits in the memory of the program: a structure with them, and one alone */
static dgx_tcl_write_t stamps_before(void *ctx, void *owner, int field, const dgx_tcl_field_value_t *value)
{
    (void)ctx, (void)owner;
    CHECK(field != 0 || (value->number.i == 0 && !value->text));
    return field == 0 && value->int64 < 0 ? DGX_TCL_WRITE_REFUSE : DGX_TCL_WRITE_IT;
}

static void test_int64(void)
{
    dgx_tcl_t tcl;
    stamps_t  stamps = {.n = 3, .last = INT64_MIN, .at = 5};
    int64_t   total  = INT64_MAX;
    program_reset();
    CHECK(setup(&tcl, &memory));
    CHECK(dgx_tcl_link_struct(&tcl, "stamps", &stamps, &stamps_desc, NULL, NULL) == DGX_TCL_OK && dgx_tcl_link_int64(&tcl, "total", &total) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts $stamps; puts $total; puts [expr {$stamps(at) + 0x7fffffff}]"));
    CHECK(said("at 5 n 3 last -9223372036854775808\n9223372036854775807\n2147483652\n"));
    CHECK(run(&tcl, "set stamps(at) 86400000000; incr stamps(at); incr stamps(at) [int64_t 5000000000]; set stamps(last) -1; incr total -1"));
    CHECK(stamps.at == 91400000001 && stamps.last == -1 && stamps.n == 3 && total == INT64_MAX - 1 && said("") && told(""));
    CHECK(run(&tcl, "set q $stamps; set q(at) 7; set q(last) [int64_t 1000000000000]; set stamps $q; puts $stamps"));
    CHECK(stamps.at == 7 && stamps.last == 1000000000000 && said("at 7 n 3 last 1000000000000\n"));
    CHECK(run(&tcl, "puts [catch {set stamps(at) 9223372036854775808} e]$e; puts [catch {set stamps(at) 1.5} e]$e\n"
                    "puts [catch {set stamps(n) $stamps(last)} e]$e; set stamps(n) [int64_t 9]; puts [catch {incr total 5} e]$e"));
    CHECK(said("1can't set \"stamps(at)\": 9223372036854775808 is out of the range of int64, -9223372036854775808 to 9223372036854775807\n"
               "1can't set \"stamps(at)\": expected integer but got \"1.5\"\n"
               "1can't set \"stamps(n)\": 1000000000000 is out of the range of int32, -2147483648 to 2147483647\n1integer overflow\n"));
    CHECK(stamps.at == 7 && stamps.n == 9 && total == INT64_MAX - 1);
    /* the function called before a write has the integer of 64 bits */
    CHECK(dgx_tcl_link_before(&tcl, "stamps", stamps_before) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {set stamps(at) -5000000000} e]$e; set stamps(at) 5000000000"));
    CHECK(said("1can't set \"stamps(at)\": the program refuses the value\n") && stamps.at == 5000000000);
    done(&tcl);
}

/* a structure a command returns: a value of the script, from memory that is gone */
static void test_return_struct(void)
{
    dgx_tcl_t tcl;
    program_reset();
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "set a [stamp 5000000000 7]; set b $a; set b(n) text; puts $a; puts $b\n"
                    "puts [dict get $a last],[llength $a]\n"
                    "proc sum {s} {expr {$s(at) + $s(n)}}; puts [sum [stamp 2147483647 1]]; puts [catch {puts $a(none)} e]$e\n"
                    "set l [list $a [stamp 1]]; puts $l(1.last)"));
    CHECK(said("at 5000000000 n 7 last -5000000000\nat 5000000000 n text last -5000000000\n-5000000000,6\n2147483648\n"
               "1can't read \"a(none)\": no such field in struct\n-1\n") &&
          told(""));
    done(&tcl);
    CHECK(memory.used == 0);
}

static void test_link_refused(void)
{
    dgx_tcl_t tcl;
    int32_t   n = 0;
    char      text[4];
    program_reset();
    CHECK(setup(&tcl, &memory));
    /* a name that is a global variable with a value already, linked or not */
    CHECK(run(&tcl, "set x 1"));
    CHECK(dgx_tcl_link_int(&tcl, "x", &n) == DGX_TCL_ERROR && told("can't link \"x\": the variable exists already\n"));
    CHECK(dgx_tcl_link_int(&tcl, "knob", &n) == DGX_TCL_ERROR && told("can't link \"knob\": the variable exists already\n"));
    CHECK(dgx_tcl_link_int(&tcl, "::settings", &n) == DGX_TCL_ERROR && told("can't link \"::settings\": the variable exists already\n"));
    /* names that are no names of a variable */
    CHECK(dgx_tcl_link_int(&tcl, "a(b)", &n) == DGX_TCL_ERROR && told("can't link \"a(b)\": a variable is named with no field and no namespace\n"));
    CHECK(dgx_tcl_link_int(&tcl, "a::b", &n) == DGX_TCL_ERROR && told("can't link \"a::b\": a variable is named with no field and no namespace\n"));
    CHECK(dgx_tcl_link_int(&tcl, "::", &n) == DGX_TCL_ERROR && told("can't link \"::\": a variable is named with no field and no namespace\n"));
    CHECK(dgx_tcl_link_str(&tcl, "t", text, 0) == DGX_TCL_ERROR && told("can't link \"t\": a text takes 1 to 65535 bytes, its NUL among them\n"));
    const dgx_tcl_struct_t empty = {"e", NULL, 0};
    CHECK(dgx_tcl_link_struct(&tcl, "e", &settings, &empty, NULL, NULL) == DGX_TCL_ERROR &&
          told("can't link \"e\": the description has no fields, more than 255, or a field of no kind\n"));
    /* a text of one byte for a string 1; the same description under another name, which its messages give */
    static char       tiny[1];
    static settings_t backup;
    CHECK(dgx_tcl_link_str(&tcl, "tiny", tiny, sizeof tiny) == DGX_TCL_OK &&
          dgx_tcl_link_struct(&tcl, "backup", &backup, &settings_desc, NULL, NULL) == DGX_TCL_OK);
    CHECK(run(&tcl, "puts [catch {set tiny x} m]$m; set d $backup; dict set d colour 1; puts [catch {set backup $d} m]$m\n"
                    "puts [catch {set backup {volume 1}} m]$m; set backup(name) b; set tiny {}; puts [list $backup(name) $tiny]"));
    CHECK(said("1can't set \"tiny\": a text of 1 byte does not fit string 1, which holds at most 0\n"
               "1can't set \"backup\": bad field \"colour\" of backup: must be volume, brightness, name, gain, on, count, level, span, or total\n"
               "1can't set \"backup\": missing field \"brightness\"\nb {}\n"));
    /* a name a module named, with no value yet, is linked: the module finds the memory, ::y as y */
    CHECK(run(&tcl, "proc p {} {global y; incr y}"));
    CHECK(dgx_tcl_link_int(&tcl, "::y", &n) == DGX_TCL_OK && run(&tcl, "[string cat p]; [string cat p]; puts $::y") && n == 2 && said("2\n"));
    /* without memory: told so */
    dgx_tcl_memory_t none = DGX_TCL_MEMORY_HEAP(1);
    dgx_tcl_t        small;
    dgx_tcl_init(&small, &(dgx_tcl_config_t){.memory = &none, .error = put_error});
    CHECK(dgx_tcl_link_int(&small, "z", &n) == DGX_TCL_ERROR && told("out of memory\n"));
    dgx_tcl_deinit(&small);
    CHECK(none.used == 0);
    done(&tcl);
    CHECK(memory.used == 0);
}

/* ---- Watches ------------------------------------------------------------ */

static void test_watch(void)
{
    dgx_tcl_t tcl;
    program_reset();
    CHECK(setup(&tcl, &memory));
    /* a field of the structure of the program: its writes, alone and whole, and no other field's */
    CHECK(run(&tcl, "bind settings(volume)\nset settings(volume) 3; incr settings(volume); set settings(span) 7\n"
                    "set q $settings; set q(volume) 9; set settings $q; dict set settings volume 10\n"
                    "catch {set settings(volume) 999}; catch {set settings {}}"));
    CHECK(saw(0, "3 4 9 10") && settings.volume == 10 && changed("aahaa"));
    /* a variable of the script, through every kind of write */
    CHECK(run(&tcl, "bind level\nset level 1; incr level; append level 0; lappend level x; dict set level y 1; unset level\n"
                    "proc p {} {global level; set level a; upvar #0 level l; set l b}; p\n"
                    "foreach level {c d} {}; lassign {e} level; scan 5 %d level; catch {error f} level; set level [string cat g]"));
    CHECK(saw(1, "1 2 20 20 x 20 x y 1 - a b c d e 5 f g"));
    /* the whole structure, written by a field */
    CHECK(run(&tcl, "bind settings; set settings(name) ab; set settings(gain) 1"));
    CHECK(saw(2, "volume 10 brightness 0 name ab gain 0.0 on 0 count 0 level 0 span 7 total 0 "
                 "volume 10 brightness 0 name ab gain 1.0 on 0 count 0 level 0 span 7 total 0"));
    CHECK(said("") && told("") && changed("cd"));
    /* a watch ended: the variable is written as before, and the program told of its change */
    CHECK(dgx_tcl_watch(&tcl, bound[2].var, NULL, NULL) == DGX_TCL_OK && run(&tcl, "set settings(on) 1") && saw(2, "") && changed("e"));
    /* a watch that writes its own variable is not called for that write; the value it read stays meanwhile */
    bound[1].rewrite = true;
    CHECK(run(&tcl, "set level abc; set level x; puts $level"));
    CHECK(saw(1, "abc x") && said("x!\n") && bound[1].held);
    /* one that writes the variable of another calls that one */
    bound[1].rewrite = false;
    bound[1].other   = 0;
    CHECK(run(&tcl, "set level 42"));
    CHECK(saw(1, "42") && saw(0, "42") && settings.volume == 42 && changed("a"));
    /* a write of the program, outside a command: told to the watch and to the program alike; one that does not fit is refused */
    CHECK(dgx_tcl_var_set_int(&tcl, bound[0].var, 7) == DGX_TCL_OK && settings.volume == 7 && saw(0, "7") && changed("a"));
    CHECK(dgx_tcl_var_set_int(&tcl, bound[0].var, 700) == DGX_TCL_ERROR && settings.volume == 7 && saw(0, "") && changed(""));
    /* reads of the program, outside a command: held until the next step */
    int32_t       v;
    float         f;
    bool          b;
    dgx_tcl_str_t s;
    CHECK(dgx_tcl_var_int(&tcl, bound[0].var, &v) == DGX_TCL_OK && v == 7 && tcl.held.kind == DGXT_NONE);
    CHECK(dgx_tcl_var_float(&tcl, bound[0].var, &f) == DGX_TCL_OK && f == 7.0f && dgx_tcl_var_bool(&tcl, bound[0].var, &b) == DGX_TCL_OK && b);
    CHECK(dgx_tcl_var_str(&tcl, bound[2].var, &s) == DGX_TCL_OK && strstr(s.text, "name ab ") && tcl.held.kind != DGXT_NONE);
    CHECK(dgx_tcl_var_int(&tcl, bound[2].var, &v) == DGX_TCL_ERROR);
    dgx_tcl_step(&tcl, 0, 10);
    CHECK(tcl.held.kind == DGXT_NONE);
    /* a variable let go from the function of its own watch */
    bound[1].other   = -1;
    bound[1].release = true;
    CHECK(run(&tcl, "set level 1; set level 2") && saw(1, "1") && !bound[1].kept && !bound[1].var.keep);
    CHECK(dgx_tcl_watch(&tcl, bound[1].var, watched, &bound[1]) == DGX_TCL_ERROR);
    CHECK(dgx_tcl_var_int(&tcl, bound[1].var, &v) == DGX_TCL_ERROR);
    /* the watches let go, the variables are written by the short ways again */
    release_bound(&tcl);
    const dgxt_var_t *level = dgxt_global_make(&tcl, "level", 5), *whole = dgxt_global_make(&tcl, "settings", 8);
    CHECK(!tcl.keeps && level && level->flags == 0 && whole && whole->flags == DGXT_VAR_CVAR);
    CHECK(run(&tcl, "proc p {} {set ::level 1}; p"));
    done(&tcl);
    CHECK(memory.used == 0 && told(""));
}

/*
 * Traces of a script on variables the program writes: the watch is called
 * at the write, the trace when the command that wrote has ended, a command
 * in C too, and a write of the program outside a script, which a watch
 * makes too, runs its traces at the next step, in a context of its own.
 */
static void test_traces(void)
{
    dgx_tcl_t tcl;
    int32_t   v;
    program_reset();
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "bind level; bind mirror\nproc tr {n1 n2 op} {puts \"$op $n1 [set ::$n1]\"}\n"
                    "trace add variable level write tr; trace add variable mirror write tr; trace add variable knob write tr"));
    bound[0].mark = true;
    /* a write of a script: the watch at once, the trace when the command has ended, before the next */
    CHECK(run(&tcl, "set level 1; puts x") && said("[watch]write level 1\nx\n") && saw(0, "1"));
    /* a command in C that writes a variable it is given, and its result, which the trace leaves as it is */
    CHECK(run(&tcl, "puts [poke level 2]") && said("[watch]write level 2\n0\n") && saw(0, "2"));
    /* a write of the program outside a command: the watch at once, the trace at the next step, with the writes before it */
    CHECK(dgx_tcl_var_set_int(&tcl, bound[0].var, 3) == DGX_TCL_OK && said("[watch]") && saw(0, "3"));
    CHECK(dgx_tcl_var_set_int(&tcl, bound[0].var, 4) == DGX_TCL_OK && said("[watch]") && saw(0, "4"));
    CHECK(tcl.contexts && tcl.contexts->origin == DGXT_ORIGIN_TRACE && !tcl.contexts->next);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(said("write level 4\nwrite level 4\n") && !tcl.contexts && told(""));
    /* the function of a watch writes another variable: the watch of that one at once, its trace in a context of its own, after */
    bound[0].mark  = false;
    bound[0].other = 1;
    CHECK(run(&tcl, "set level 5; puts x") && said("write level 5\nx\nwrite mirror 5\n") && saw(0, "5") && saw(1, "5"));
    bound[0].other = -1;
    /* a variable in the memory of the program: a write of a script runs its trace, the program writing its memory none */
    CHECK(run(&tcl, "set knob 6") && said("write knob 6\n") && knob == 6);
    knob = 7;
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(said("") && dgx_tcl_var_int(&tcl, bound[0].var, &v) == DGX_TCL_OK && v == 5);
    /* a trace of a write of the program that fails: the error of that context, told to the program; the value stays */
    CHECK(run(&tcl, "proc bad args {error oops}; trace add variable level write bad"));
    CHECK(dgx_tcl_var_set_int(&tcl, bound[0].var, 8) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(said("") && told("can't set \"level\": oops\n") && saw(0, "8") && run(&tcl, "puts $level") && said("8\n"));
    /* the interpreter ends before the traces of a write of the program run: all memory comes back */
    CHECK(dgx_tcl_var_set_int(&tcl, bound[1].var, 9) == DGX_TCL_OK && saw(1, "9"));
    done(&tcl);
    CHECK(memory.used == 0 && said("") && told(""));
}

/* a step into the list a variable of the program or a field holds: read, changed, converted and written back; the watches a write of a path calls */
static void test_paths(void)
{
    dgx_tcl_t tcl;
    program_reset();
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "set settings(name) {a b c}\nset settings(name.1) xy\nset settings(name.end+1) d\nappend settings(name.0) z\n"
                    "puts \"$settings(name) $settings(name.end) [info exists settings(name.7)] [info exists settings(volume.0)]\""));
    CHECK(said("az xy c d d 0 1\n") && !strcmp(settings.name, "az xy c d") && changed("cccc"));
    CHECK(run(&tcl, "set title {a b}; set title(1) c; incr knob(0) 4; puts \"$title $title(0) $knob\"") && said("a c a 4\n") && !strcmp(title, "a c"));
    CHECK(run(&tcl, "proc p {} {upvar #0 settings(name) n; set n(0) q; upvar 0 n(end) e; set e r; return $n}; puts [p]") && said("q xy c r\n"));
    CHECK(!strcmp(settings.name, "q xy c r") && changed("cc"));
    /* what does not fit, or is not there, leaves the memory as it was */
    CHECK(run(&tcl, "catch {set settings(name.0) 0123456789} m; puts $m; catch {set settings(name.9) x} m; puts $m; catch {set settings(name.x)} m; puts $m\n"
                    "catch {incr settings(volume.0) 500} m; puts $m; catch {unset settings(name.0)} m; puts $m; catch {lset title(1) 0 abcdef} m; puts $m"));
    CHECK(said("can't set \"settings(name.0)\": a text of 17 bytes does not fit string 16, which holds at most 15\n"
               "can't set \"settings(name.9)\": list index out of range\n"
               "can't read \"settings(name.x)\": variable isn't array\n"
               "can't set \"settings(volume.0)\": 505 is out of the range of int8, -128 to 127\n"
               "can't unset \"settings(name.0)\": list elements can't be unset\n"
               "can't set \"title(1)\": a text of 8 bytes does not fit string 6, which holds at most 5\n"));
    CHECK(!strcmp(settings.name, "q xy c r") && settings.volume == 5 && !strcmp(title, "a c") && changed(""));
    /* a watch sees the writes of what it watches, of what lies in it and of what it lies in, and no other */
    CHECK(run(&tcl, "struct card {x text}\nset cards [list [card 1 a] [card 2 b]]\nbind cards(1.text)\nbind cards(0)\n"
                    "set cards(1.text) c\nset cards(1.x) 3\nset cards(0.x) 4\nset cards(end.text) d\nset cards(1) [card 5 e]\n"
                    "proc p {} {upvar #0 cards(1) c; set c(text) f}\np\nset cards(01.text) g\nset cards [list [card 6 h]]"));
    CHECK(saw(0, "c d e f g -") && saw(1, "x 4 text a x 4 text a x 6 text h"));
    done(&tcl);
    CHECK(memory.used == 0 && told(""));
}

/* a local variable is not kept, nor watched; a handle of nothing is no variable */
static void test_watch_refused(void)
{
    dgx_tcl_t     tcl;
    dgx_tcl_var_t none = {.name = {.kind = DGXT_EMPTY}};
    program_reset();
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "proc p {} {set l 1; bind l}; puts [catch p m]$m"));
    CHECK(said("1can't keep \"l\": only a global variable, or a field of one, can be kept\n"));
    CHECK(dgx_tcl_watch(&tcl, none, watched, NULL) == DGX_TCL_ERROR);
    int32_t v;
    CHECK(dgx_tcl_var_int(&tcl, none, &v) == DGX_TCL_ERROR);
    dgx_tcl_var_release(&tcl, &none);
    done(&tcl);
    CHECK(memory.used == 0);
}

/* the functions of a watch and of a change run inside the interpreter: running, loading, starting and ending it are refused */
static void test_inside(void)
{
    dgx_tcl_t tcl;
    program_reset();
    CHECK(setup(&tcl, &memory) && run(&tcl, "bind g"));
    bound[0].misuse = true;
    CHECK(run(&tcl, "set g 1; puts [list $g [incr g]]") && saw(0, "1 2") && said("1 2\n"));
    const char *refused = " refused: called from the function of a watch, of a change, or of a type\n";
    char        once[512], want[1024];
    snprintf(once, sizeof once, "dgx_tcl_step()%sdgx_tcl_load()%sdgx_tcl_start()%sdgx_tcl_deinit()%s", refused, refused, refused, refused);
    snprintf(want, sizeof want, "%s%s", once, once);
    CHECK(told(want));
    bound[0].misuse = false;
    misuse          = true;
    CHECK(run(&tcl, "set settings(volume) 9") && settings.volume == 9 && changed("a"));
    snprintf(want, sizeof want, "dgx_tcl_step()%s", refused);
    CHECK(told(want));
    misuse = false;
    done(&tcl);
    CHECK(memory.used == 0 && told(""));
}

/* memory that gives a piece freed last first, as an allocator of pieces of fixed sizes does: a new record takes the address of an old one */
typedef struct piece
{
    struct piece *next;
    size_t        size;
} piece_t;

static piece_t *freed;

static void *lifo_alloc(void *arg, size_t size)
{
    (void)arg;
    for (piece_t **at = &freed; *at; at = &(*at)->next)
        if ((*at)->size == size) {
            piece_t *p = *at;
            *at        = p->next;
            return p + 1;
        }
    piece_t *p = malloc(sizeof *p + size);
    if (!p) return NULL;
    p->size = size;
    return p + 1;
}

static void lifo_free(void *arg, void *ptr, size_t size)
{
    piece_t *p = (piece_t *)ptr - 1;
    (void)arg, (void)size;
    p->next = freed;
    freed   = p;
}

/* a variable kept past the end of its interpreter: the interpreter lets it go, and letting it go then does nothing */
static void test_outlives(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t lifo = {.alloc = lifo_alloc, .free = lifo_free};
    program_reset();
    CHECK(setup(&tcl, &lifo));
    CHECK(run(&tcl, "bind {settings(name)}; bind g; set g 1"));
    CHECK(nbound == 2 && saw(1, "1"));
    dgx_tcl_var_t copy = bound[0].var, other = bound[1].var;
    dgx_tcl_deinit(&tcl);
    for (size_t i = 0; i < nmodules; i++)
        dgxt_free(&cmem, modules[i], sizes[i]);
    nmodules = 0;
    CHECK(lifo.used == 0);
    dgx_tcl_var_release(&tcl, &bound[0].var);
    dgx_tcl_var_release(&tcl, &bound[0].var);
    CHECK(!bound[0].var.keep && !bound[0].var.x);
    /* a new interpreter in the same place, its records where the old ones were, does not take an old handle for one of its own */
    program_reset();
    CHECK(setup(&tcl, &lifo) && run(&tcl, "bind {settings(name)}; bind g"));
    CHECK(bound[0].var.keep == copy.keep || bound[0].var.keep == other.keep || bound[1].var.keep == copy.keep || bound[1].var.keep == other.keep);
    dgx_tcl_var_release(&tcl, &copy);
    dgx_tcl_var_release(&tcl, &other);
    CHECK(dgx_tcl_watch(&tcl, other, watched, NULL) == DGX_TCL_ERROR);
    CHECK(run(&tcl, "set g 2; set settings(name) x") && saw(0, "x") && saw(1, "2"));
    done(&tcl);
    CHECK(lifo.used == 0);
    while (freed) {
        piece_t *p = freed;
        freed      = p->next;
        free(p);
    }
}

/* ---- At build time ------------------------------------------------------ */

static bool reads_as(const char *text, const char *error)
{
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    char                 got[DGXT_COMPILE_ERROR_MAX + 16] = "";
    dgxt_tcmd_init(&set, &cmem);
    if (!dgxt_tcmd_read(&set, "a.tcmd", text, strlen(text), &err)) snprintf(got, sizeof got, "%u: %s", (unsigned)err.line, err.text);
    dgxt_tcmd_free(&set);
    if (strcmp(got, error)) fprintf(stderr, "    \"%s\" gives \"%s\", not \"%s\"\n", text, got, error);
    return !strcmp(got, error);
}

static void test_build(void)
{
    const char *fields = "volume, brightness, name, gain, on, count, level, span, or total";
    char        want[256];
    snprintf(want, sizeof want, "1: bad field \"volum\" of settings: must be %s", fields);
    CHECK(compile_error("set settings(volum) 1", want));
    CHECK(compile_error("puts $settings(volum)", want));
    CHECK(compile_error("expr {$::settings(volum) + 1}", want));
    CHECK(compile_error("bind settings(volum)", want));
    CHECK(compile_error("scan 1 %d settings(volum)", want));
    CHECK(compile_error("lassign {1 2} x settings(volum)", want));
    CHECK(compile_error("lset settings(volum) 0 1", want));
    CHECK(compile_error("dict incr settings(volum) a", want));
    CHECK(compile_error("dict un settings(volum) a", want));
    CHECK(compile_error("upvar 0 settings(volum) x", want));
    CHECK(compile_error("upvar #0 settings(volum) x", want));
    snprintf(want, sizeof want, "3: bad field \"volum\" of settings: must be %s", fields);
    CHECK(compile_error("proc p {} {\n    global settings\n    incr settings(volum)\n}", want));
    CHECK(compile_error("proc p {} {\n    global settings\n    bind settings(volum)\n}", want));
    CHECK(compile_error("proc p {} {upvar #0 settings(volum) x}",
                        "1: bad field \"volum\" of settings: must be volume, brightness, name, gain, on, count, level, span, or total"));
    /* a local of the name, a field known only when the script runs, after {*}, of a caller: not checked; info exists gives 0 */
    CHECK(compile_error("proc p {} {set settings(volum) 1}; set f volum; set settings($f) 1; bind [string cat settings(volum)]", ""));
    CHECK(compile_error("scan 1 {*}{%d settings(volum)}; dict size settings(volum); proc q {} {upvar 1 settings(volum) x}", ""));
    CHECK(compile_error("info exists settings(volum); proc p {} {global settings; info exists settings(volum)}", ""));
    /* a path: its first step is the field */
    snprintf(want, sizeof want, "1: bad field \"volum\" of settings: must be %s", fields);
    CHECK(compile_error("puts $settings(volum.0)", want) && compile_error("set settings(volum.1.2) 1", want));
    CHECK(compile_error("puts $settings(name.0); set settings(name.0.1) 1; bind settings(name.0)", ""));
    /* the lines of a description */
    CHECK(reads_as("include app.h\ninclude <stdio.h>\nstruct s t {a int8} {b string 2}\nstruct u {struct u} {c bool}\n", ""));
    CHECK(reads_as("struct s t\n", "1: wrong # args: should be \"struct name type field ?field ...?\""));
    CHECK(reads_as("struct 1s t {a int8}\n", "1: the name of struct \"1s\" is no name in C"));
    CHECK(reads_as("struct s {t  x} {a int8}\n", "1: the type \"t  x\" of struct \"s\" is no type in C"));
    CHECK(reads_as("struct s t {a int9}\n", "1: bad kind \"int9\": must be int8, int16, int32, int64, uint8, uint16, uint32, float, bool, or string"));
    CHECK(reads_as("struct s t {a}\n", "1: a field needs a name and a kind: \"a\""));
    CHECK(reads_as("struct s t {a-b int8}\n", "1: the name of field \"a-b\" is no name in C"));
    CHECK(reads_as("struct s t {a string}\n", "1: a field of the kind string needs its size in bytes: {a string 16}"));
    CHECK(reads_as("struct s t {a string 0}\n", "1: bad size \"0\" of field \"a\": must be an integer from 1 to 65535, the NUL included"));
    CHECK(reads_as("struct s t {a string 65536}\n", "1: bad size \"65536\" of field \"a\": must be an integer from 1 to 65535, the NUL included"));
    CHECK(reads_as("struct s t {a int8 4}\n", "1: too many words in field \"a int8 4\""));
    CHECK(reads_as("struct s t {a int8} {a uint8}\n", "1: two fields are named \"a\""));
    CHECK(reads_as("struct s t {a int8}\n\nstruct s t {b int8}\n", "3: struct \"s\" is described twice"));
    CHECK(reads_as("include\n", "1: wrong # args: should be \"include header\""));
    CHECK(reads_as("include a\\\"b\n", "1: bad header \"a\"b\": a file name, or one in <>"));
    CHECK(reads_as("include <a\n", "1: bad header \"<a\": a file name, or one in <>"));
    CHECK(reads_as("include a>\n", "1: bad header \"a>\": a file name, or one in <>"));
    /* a struct in two files */
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "a.tcmd", "struct s t {a int8}", 19, &err));
    CHECK(!dgxt_tcmd_read(&set, "b.tcmd", "struct s t {a int8}", 19, &err) &&
          !strcmp(err.text, "struct \"s\" is described in both a.tcmd and b.tcmd"));
    dgxt_tcmd_free(&set);
}

/* ---- Memory that fails -------------------------------------------------- */

typedef struct
{
    size_t count, fail_at;
    bool   failed;
} faulty_t;

static void *faulty_alloc(void *arg, size_t size)
{
    faulty_t *f = arg;
    if (++f->count == f->fail_at) {
        f->failed = true;
        return NULL;
    }
    return malloc(size);
}

static void faulty_free(void *arg, void *ptr, size_t size)
{
    (void)arg, (void)size;
    free(ptr);
}

/* links, a watch that reads text, writes of fields and of the whole, with memory failing at each allocation in turn */
static void test_oom(void)
{
    const char          *text = "bind settings(name)\n"
                                "bind settings\n"
                                "set settings(name) abc\n"
                                "append settings(name) def\n"
                                "set q $settings\n"
                                "set q(name) xyz\n"
                                "set settings $q\n"
                                "dict set settings volume 3\n"
                                "catch {set settings {a b}} m\n"
                                "set settings(name.0) xy\n"
                                "append settings(name.0) z\n"
                                "set r [stamp 4611686018427387904 1]\n"
                                "puts \"$settings(name) $settings(volume) [catch {set settings(name) 0123456789abcdef} e] $e $title\"\n";
    dgxt_compile_error_t err;
    size_t               size;
    uint8_t             *module = compile(text, &size, &err);
    CHECK(module != NULL);
    for (size_t n = 1; module; n++) {
        faulty_t         f = {0, n, false};
        dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_t        tcl;
        dgx_tcl_unit_t   unit;
        program_reset();
        if (setup(&tcl, &m) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK)
            dgx_tcl_step(&tcl, 0, 100000);
        release_bound(&tcl);
        dgx_tcl_deinit(&tcl);
        if (m.used) {
            fprintf(stderr, "allocation %zu fails: %zu bytes not given back\n", n, m.used);
            CHECK(m.used == 0);
            break;
        }
        if (!f.failed) {
            CHECK(said("xyz 3 1 can't set \"settings(name)\": a text of 16 bytes does not fit string 16, which holds at most 15 hi\n"));
            CHECK(!strcmp(settings.name, "xyz") && settings.volume == 3 && changed("cccacc"));
            break;
        }
    }
    dgxt_free(&cmem, module, size);
}

int main(void)
{
    read_cmds();
    test_table();
    test_read_write();
    test_int64();
    test_return_struct();
    test_link_refused();
    test_watch();
    test_paths();
    test_watch_refused();
    test_traces();
    test_inside();
    test_outlives();
    test_build();
    test_oom();
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    CHECK_DONE();
}

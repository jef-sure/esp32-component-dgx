/*
 * test_tcl_owner.c
 *
 *  The classes of a module and the owner of the light contexts and the
 *  calls from C, the object whose methods run: the actors of a made-up
 *  game, kids and guards, whose methods read and write the variables of
 *  their classes and read the fields of the actor, as owner.tcmd
 *  describes it. Spikes whose count lies in the actor, a guard that takes
 *  the methods of a kid and defines some again, my called directly and
 *  through the table of the class, the methods C may enter, the variables
 *  of a base and their first values, the constants of the file of a base,
 *  the words of a method, the declarations and dgx_tclc -p, the function of
 *  the owner that writes, a game that rehearses, the errors of the build,
 *  of the loading and of the run, the function before a write of a
 *  variable in the memory of the program, the jumps by every way, the
 *  class of a light context and its check, spoiled modules, and memory
 *  that fails.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"

/* the memory of the interpreters, and that of the compiler, apart */
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);

typedef struct
{
    char  *s;
    size_t n, cap;
} buf_t;

static void bput(buf_t *b, const char *text, size_t len)
{
    if (b->n + len + 1 > b->cap) {
        b->cap = (b->n + len + 1) * 2;
        b->s   = realloc(b->s, b->cap);
    }
    memcpy(b->s + b->n, text, len);
    b->n += len;
    b->s[b->n] = 0;
}

static buf_t errors;
static int   nerrors;

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    char head[64];
    (void)arg, (void)info;
    nerrors++;
    bput(&errors, file, strlen(file));
    snprintf(head, sizeof head, ":%d: ", line);
    bput(&errors, head, strlen(head));
    bput(&errors, message, strlen(message));
    bput(&errors, "\n", 1);
}

static void reset(void)
{
    errors.n = 0;
    bput(&errors, "", 0);
    nerrors = 0;
}

/* whether the errors told so far are one that has text in its message, which are then taken */
static bool told(const char *text)
{
    bool found = nerrors == 1 && strstr(errors.s, text);
    if (!found) fprintf(stderr, "    %d errors told: \"%s\", not one with \"%s\"\n", nerrors, errors.s, text);
    reset();
    return found;
}

/* ---- The game ----------------------------------------------------------- */

#include "owner_tcl.h"

#define ACTORS 3

static actor_t        actors[ACTORS];
static world_t        world;
static dgx_tcl_t      tcl;
static dgx_tcl_unit_t unit;
static dgxt_tcmd_t    cmds;

/* the game only tries the steps of the actors: the writes of their variables are told of to no one */
static bool rehearsing;

dgx_tcl_number_t ow_field_get(void *owner, uint32_t field)
{
    const actor_t *a = owner;
    switch (field) {
    case OW_FIELD_X:
        return dgx_tcl_number_float(a->x);
    case OW_FIELD_VY:
        return dgx_tcl_number_int(a->vy);
    default:
        return dgx_tcl_number_int(a->now);
    }
}

/* the game refuses 666, and is told of every other value unless it rehearses */
dgx_tcl_status_t ow_param_set(void *owner, uint32_t param, int32_t value)
{
    actor_t *a = owner;
    if (value == 666) return DGX_TCL_ERROR;
    a->params[param] = value;
    if (!rehearsing) a->told++;
    return DGX_TCL_OK;
}

dgx_tcl_status_t ow_frame(dgx_tcl_call_t *call, int32_t image, int32_t ms)
{
    actor_t *a = call->owner;
    if (a) a->image = image;
    return dgx_tcl_light_pause(call, ms);
}

dgx_tcl_status_t ow_goto(dgx_tcl_call_t *call, dgx_tcl_proc_t target)
{
    return dgx_tcl_jump(call, target);
}

/* the method the jump of the last call of go led to, which the test may send it to instead */
static dgx_tcl_proc_t gone, sent;

dgx_tcl_status_t ow_go(dgx_tcl_call_t *call, dgx_tcl_proc_t target)
{
    gone = target;
    return dgx_tcl_jump(call, sent.id ? sent : target);
}

dgx_tcl_status_t ow_run(dgx_tcl_call_t *call, dgx_tcl_body_t body)
{
    if (call->entry == 0) return dgx_tcl_run(call, body);
    return call->code;
}

/* the jump of a later entry of a command, once its body has run */
dgx_tcl_status_t ow_then(dgx_tcl_call_t *call, dgx_tcl_proc_t target, dgx_tcl_body_t body)
{
    if (call->entry == 0) return dgx_tcl_run(call, body);
    if (call->entry == DGX_TCL_ENTRY_CANCEL || call->code != DGX_TCL_OK) return call->code;
    return dgx_tcl_jump(call, target);
}

dgx_tcl_status_t ow_then_go(dgx_tcl_call_t *call, dgx_tcl_proc_t target, dgx_tcl_body_t body)
{
    return ow_then(call, target, body);
}

/* the variable bind keeps, which the test writes from C */
static dgx_tcl_var_t kept;

dgx_tcl_status_t ow_bind(dgx_tcl_call_t *call, dgx_tcl_var_t name)
{
    kept = name;
    return dgx_tcl_var_keep(call, &kept);
}

/* the descriptions, read once, for the compiler */
static void read_cmds(void)
{
    static char          text[4096];
    FILE                *f = fopen("owner.tcmd", "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "owner.tcmd", text, n, &err));
}

/* ---- The scripts -------------------------------------------------------- */

/* the file of the guard comes first: a class and its base lie in any files, in any order */
static const char guard_text[] = "oo::class create guard {\n"
                                 "    superclass kid\n"
                                 /* the same names as those of the kid are the same variables; shield is one more, after them */
                                 "    variable mod hp shield\n"
                                 "    constructor {} {set hp 5; set shield [expr {$STEP / 40}]}\n"
                                 /* rest defined again, which run of the kid reaches through the table of the guard; $STEP of the file of the kid */
                                 "    method rest {} {incr shield; frame 5 $STEP; tailcall my run}\n"
                                 "    method where {} {expr {$hp * 1000}}\n"
                                 "    method Peek {} {return $shield}\n"
                                 "}\n"
                                 "oo::define guard unexport bump\n"
                                 "oo::define guard export Peek\n";

/* the kid: its variables, its fields, and its methods, which the guard takes but for those it defines again */
static const char kid_text[] = "const STEP 83\n"
                               "enum event hit fall {land 7}\n"
                               "oo::class create kid {\n"
                               "    variable mod tile hp x vy now\n"
                               "    constructor {} {set mod 0; set hp [expr {$STEP / 20 - 1}]}\n"
                               /* the life of spikes, the count in the actor */
                               "    method spike_tick {} {\n"
                               "        frame 0 $STEP\n"
                               "        if {$mod == 255} {tailcall my spike_tick}\n"
                               "        incr mod\n"
                               "        if {$mod != 9} {tailcall my spike_tick}\n"
                               "        set mod 0\n"
                               "        tailcall my spike_tick\n"
                               "    }\n"
                               "    method run {} {frame 1 80; tailcall my rest}\n"
                               "    method rest {} {frame 0 80; tailcall my run}\n"
                               "    method where {} {expr {$x + $vy}}\n"
                               "    method when {} {set now}\n"
                               "    method bump {d} {incr tile $d}\n"
                               "    method hit {} {incr hp -1; frame $hp 1; return $hp}\n"
                               "    method exists {} {expr {[info exists mod] * 100 + [info exists x] * 10 + [info exists nothing]}}\n"
                               "    method to_mod {v} {set mod $v}\n"
                               "    method to_mod_void {v} {set mod $v; return}\n"
                               "    method add_mod {d} {incr mod $d; return}\n"
                               "    method read_mod {} {return $mod}\n"
                               "    method wide_mod {} {my to_mod 99999999999}\n"
                               "    method Peek {} {return $tile}\n"
                               "    method peek_twice {} {expr {[my Peek] * 2}}\n"
                               "    method where_now {} {list [my where] [my when]}\n"
                               /* values made while the script runs, which own memory, on each way a write of a variable fails */
                               "    method set_list {} {set mod [list a b]}\n"
                               "    method set_list_void {} {set mod [list a b]; return 1}\n"
                               "    method set_dict_void {} {set mod [dict create a 1]; return 1}\n"
                               "    method refused_text {} {set mod [string repeat 6 3]}\n"
                               "    method refused_text_void {} {set mod [string repeat 6 3]; return 1}\n"
                               "    method incr_text {} {incr mod [string repeat 9 4]}\n"
                               "    method incr_list {} {incr mod [list 1 2]}\n"
                               "    method catch_into {} {catch {error [string repeat b 3]} mod}\n"
                               "    method caught_set {} {list [catch {set mod [list a b]} m] $m}\n"
                               "    method each {} {foreach tile {4 5 6} {}; return $tile}\n"
                               "    method global_mod {} {return $::mod}\n"
                               /* the script of after runs at the global level, as in TclOO: mod there is the global variable */
                               "    method later {} {after 1 {set mod 7}; return 1}\n"
                               "    method in_expr {} {expr {$mod * 10 + $tile}}\n"
                               "    method plain_mod {} {plain}\n"
                               /* a variable of the game in the memory of the program, written by an actor */
                               "    method score {v} {set ::world(score) $v; return $::world(score)}\n"
                               "    method whole {} {set ::world {score 8 speed 2.5 name w}; return $::world(score)}\n"
                               /* the same jump by every way: at once, inside catch, from a body, from a later entry of its command */
                               "    method land {} {incr tile 40; frame 7 1; return [expr {$tile + 1}]}\n"
                               "    method land_c {} {incr tile 40; return [expr {$tile + 1}]}\n"
                               "    method jump_plain {} {set tile 1; go land; return never}\n"
                               "    method jump_catch {} {set tile 1; catch {go land}}\n"
                               "    method jump_body {} {set tile 1; run {go land}; return never}\n"
                               "    method jump_later {} {set tile 0; then_go land {incr tile}; return never}\n"
                               "    method cjump_plain {} {set tile 1; go land_c; return never}\n"
                               "    method cjump_catch {} {set tile 1; catch {go land_c}}\n"
                               "    method cjump_body {} {set tile 1; run {go land_c}; return never}\n"
                               "    method cjump_later {} {set tile 0; then_go land_c {incr tile}; return never}\n"
                               /* a jump to rest, which a guard has of its own; and to a procedure that is no method */
                               "    method to_rest {} {go rest}\n"
                               "    method to_plain {} {goto plain}\n"
                               /* a chain of jumps, which never grows the stack */
                               "    method chain {} {incr tile; if {$tile < 50} {go chain}; frame 9 1; return $tile}\n"
                               /* pauses between writes of a variable, in a method with a parameter of a default value and in a loop */
                               "    method stride {{d 2}} {incr tile $d; frame 3 1; set hp [expr {$hp + $d}]; frame $tile 1; return $hp}\n"
                               "    method pace {} {foreach i {1 2} {incr mod $i; frame $mod 1}; if {$mod > 2} {frame $tile 1}; incr tile}\n"
                               "}\n"
                               "group runs run rest\n"
                               "on hit runs land now\n"
                               "on {fall} spike_tick land end\n"
                               "keys where runs land\n"
                               "take land pockets draw 3\n"
                               "pockets 4\n";

/* a file of the same module that has no class: mod is a variable of its own there */
static const char plain_text[] =
    "set ::mod 70\n"
    "proc plain {} {set mod 5; incr mod; return $mod}\n";

static uint8_t *module;
static size_t   module_size;

/* the lines of dgx_tclc -p of the classes, as the compiler tells them: of the module compiled last, and of the module of the game */
static buf_t plines, mlines;

static void class_line(void *arg, const char *line, size_t len)
{
    (void)arg;
    bput(&plines, line, len);
    bput(&plines, "\n", 1);
}

/* a module of the files, compiled with the descriptions, or without when cmds is NULL; its lines of -p in plines */
static uint8_t *compile_files(const dgxt_source_t *src, size_t n, const dgxt_tcmd_t *with, size_t *size, dgxt_compile_error_t *err)
{
    const dgxt_compile_opts_t opts   = {.cmds = with, .source = true, .classes = class_line};
    uint8_t                  *result = NULL;
    plines.n                         = 0;
    bput(&plines, "", 0);
    if (!dgxt_compile(&cmem, src, n, &opts, &result, size, err)) return NULL;
    return result;
}

/* a module of one file */
static uint8_t *compile(const char *text, size_t *size, dgxt_compile_error_t *err)
{
    dgxt_source_t src = {"actor.tcl", text, (uint32_t)strlen(text)};
    return compile_files(&src, 1, &cmds, size, err);
}

/* the error of the build of a file, at its line */
static bool build_fails(const char *text, uint32_t line, const char *want)
{
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m  = compile(text, &size, &err);
    bool                 ok = !m && err.line == line && !strcmp(err.text, want);
    if (!ok) fprintf(stderr, "    \"%s\": %s %u: \"%s\", not %u: \"%s\"\n", text, m ? "built" : "failed", (unsigned)err.line, m ? "" : err.text,
                     (unsigned)line, want);
    if (m) dgxt_free(&cmem, m, size);
    return ok;
}

/* whether a file builds */
static bool builds(const char *text)
{
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m = compile(text, &size, &err);
    if (!m) fprintf(stderr, "    \"%s\": failed %u: \"%s\"\n", text, (unsigned)err.line, err.text);
    if (m) dgxt_free(&cmem, m, size);
    return m != NULL;
}

/* the same of two files, the error in file `file` */
static bool build_fails2(const char *a, const char *b, uint32_t file, uint32_t line, const char *want)
{
    size_t               size;
    dgxt_compile_error_t err;
    const dgxt_source_t  src[2] = {
        {"a.tcl", a, (uint32_t)strlen(a)},
        {"b.tcl", b, (uint32_t)strlen(b)}
    };
    uint8_t *m  = compile_files(src, 2, &cmds, &size, &err);
    bool     ok = !m && err.file == file && err.line == line && !strcmp(err.text, want);
    if (!ok)
        fprintf(stderr, "    %s %u:%u: \"%s\", not %u:%u: \"%s\"\n", m ? "built" : "failed", (unsigned)err.file, (unsigned)err.line,
                m ? "" : err.text, (unsigned)file, (unsigned)line, want);
    if (m) dgxt_free(&cmem, m, size);
    return ok;
}

/* an interpreter with the commands, the world linked, the module of the game loaded and its script run */
static bool setup(dgx_tcl_memory_t *m)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 100, .error = put_error, .light_depth = 2};
    reset();
    rehearsing = false;
    gone = sent = (dgx_tcl_proc_t){0};
    memset(actors, 0, sizeof actors);
    memset(&world, 0, sizeof world);
    for (int i = 0; i < ACTORS; i++)
        dgx_tcl_light_init(&actors[i].steps.light, 8);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK || dgx_tcl_add_commands(&tcl, &ow_commands, NULL) != DGX_TCL_OK ||
        dgx_tcl_link_struct(&tcl, "world", &world, &world_desc, NULL, &world) != DGX_TCL_OK ||
        dgx_tcl_load(&tcl, module, module_size, &unit) != DGX_TCL_OK || dgx_tcl_start(&tcl, &unit, 0) != DGX_TCL_OK)
        return false;
    dgx_tcl_step(&tcl, 0, 100000);
    return nerrors == 0;
}

static void teardown(void)
{
    dgx_tcl_deinit(&tcl);
    unit.module = NULL;
    CHECK(memory.used == 0);
}

/* a text run as a script of its own, which is no light context and no call from C: false when it fails */
static bool run_text(const char *text)
{
    dgx_tcl_unit_t u;
    int            before = nerrors;
    if (dgx_tcl_compile(&tcl, text, strlen(text), "text.tcl", &u) != DGX_TCL_OK || dgx_tcl_start(&tcl, &u, 0) != DGX_TCL_OK) return false;
    dgx_tcl_step(&tcl, 0, 100000);
    return nerrors == before;
}

static dgx_tcl_ooclass_t class_named(const char *name)
{
    return dgx_tcl_class_find(&tcl, &unit, name, strlen(name));
}

/* a line of -p, a list of words with a number last or before last: the number after the words given, -1 for none */
static int32_t p_number(const char *words)
{
    size_t      len = strlen(words);
    const char *at  = mlines.s;
    while (at && (at = strstr(at, words))) {
        if ((at == mlines.s || at[-1] == '\n') && at[len] == ' ') return (int32_t)strtol(at + len + 1, NULL, 10);
        at++;
    }
    return -1;
}

/* the method of a name an object of a class has, by the number dgx_tclc -p tells: "method guard rest 3 1" */
static dgx_tcl_proc_t method(const char *cls, const char *name)
{
    char words[64];
    snprintf(words, sizeof words, "method %s %s", cls, name);
    int32_t n = p_number(words);
    return n < 0 ? (dgx_tcl_proc_t){0} : dgx_tcl_proc_at(&tcl, &unit, (uint32_t)n);
}

static bool enter_as(int i, const char *cls, const char *name)
{
    return dgx_tcl_light_enter(&tcl, &actors[i].steps.light, class_named(cls), method(cls, name)) == DGX_TCL_OK;
}

static bool enter(int i, const char *name)
{
    return enter_as(i, "kid", name);
}

static dgx_tcl_light_status_t resume(int i, int32_t *value)
{
    return dgx_tcl_light_resume(&tcl, &actors[i].steps.light, &actors[i], 1000, value);
}

/* method name of the class called with one word, or none when word is NULL, for owner */
static dgx_tcl_called_t call_as(const char *cls, const char *name, void *owner, const dgx_tcl_number_t *word, dgx_tcl_number_t *r)
{
    return dgx_tcl_method_call(&tcl, class_named(cls), method(cls, name), owner, word, word != NULL, 1000, r);
}

static dgx_tcl_called_t call_with(const char *name, void *owner, const dgx_tcl_number_t *word, dgx_tcl_number_t *r)
{
    return call_as("kid", name, owner, word, r);
}

/* the call ends with the integer want */
static bool gives_int_as(const char *cls, const char *name, void *owner, const dgx_tcl_number_t *word, int32_t want)
{
    dgx_tcl_number_t r  = dgx_tcl_number_float(-1);
    dgx_tcl_called_t st = call_as(cls, name, owner, word, &r);
    bool             ok = st == DGX_TCL_CALLED_NUMBER && !r.is_float && r.i == want;
    if (!ok)
        fprintf(stderr, "    %s %s: status %d, %s %d, not %d; errors told: %s\n", cls, name, st, r.is_float ? "float" : "int",
                r.is_float ? (int)r.f : (int)r.i, (int)want, errors.s);
    return ok;
}

static bool gives_int(const char *name, void *owner, const dgx_tcl_number_t *word, int32_t want)
{
    return gives_int_as("kid", name, owner, word, want);
}

/* ---- Variables and fields ----------------------------------------------- */

/* the spikes of two actors of one class count each in its own variable, which the game is told of */
static void test_spikes(void)
{
    int32_t value;
    CHECK(setup(&memory) && enter(0, "spike_tick") && enter(1, "spike_tick"));
    actors[1].params[0] = 7;
    for (int i = 0; i < 4; i++)
        CHECK(resume(0, &value) == DGX_TCL_LIGHT_PAUSED && value == 83);
    for (int i = 0; i < 3; i++)
        CHECK(resume(1, &value) == DGX_TCL_LIGHT_PAUSED);
    /* three increments of the first after its first step; the second at 7 went to 8, then to 9, which goes back to 0 */
    CHECK(actors[0].params[0] == 3 && actors[0].told == 3);
    CHECK(actors[1].params[0] == 0 && actors[1].told == 3);
    /* 255 is the mark of spikes that stand still */
    actors[0].params[0] = 255;
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_PAUSED && resume(0, &value) == DGX_TCL_LIGHT_PAUSED && actors[0].params[0] == 255);
    /* the global variable of the same name is another one, and so is a variable of a procedure of a file without a class */
    CHECK(gives_int("global_mod", &actors[0], NULL, 70) && gives_int("plain_mod", &actors[0], NULL, 6));
    /* the script of after writes the global variable, not the variable of the class */
    actors[0].params[0] = 3;
    CHECK(gives_int("later", &actors[0], NULL, 1) && actors[0].params[0] == 3);
    dgx_tcl_step(&tcl, 10, 1000);
    CHECK(gives_int("global_mod", &actors[0], NULL, 7) && actors[0].params[0] == 3);
    /* the record keeps the class of its object */
    CHECK(dgx_tcl_light_class(&actors[0].steps.light).id == class_named("kid").id && class_named("kid").id);
    CHECK(nerrors == 0);
    teardown();
}

/* reads and writes of the variables and the fields, from calls from C and from light contexts */
static void test_access(void)
{
    dgx_tcl_number_t r, w;
    int32_t          value;
    CHECK(setup(&memory));
    actor_t *a = &actors[0];
    /* fields: a float and an integer */
    a->x   = 1.5f;
    a->vy  = 2;
    a->now = 1234;
    CHECK(call_with("where", a, NULL, &r) == DGX_TCL_CALLED_NUMBER && r.is_float && r.f == 3.5f);
    CHECK(gives_int("when", a, NULL, 1234));
    /* variables: their values, writes that leave a value and that do not, an increment from the stack */
    a->params[1] = 10;
    w            = dgx_tcl_number_int(5);
    CHECK(gives_int("bump", a, &w, 15) && a->params[1] == 15);
    CHECK(gives_int("to_mod", a, &w, 5) && a->params[0] == 5);
    w = dgx_tcl_number_int(-2);
    CHECK(call_with("to_mod_void", a, &w, &r) == DGX_TCL_CALLED_DONE && a->params[0] == -2);
    CHECK(call_with("add_mod", a, &w, &r) == DGX_TCL_CALLED_DONE && a->params[0] == -4);
    CHECK(gives_int("read_mod", a, NULL, -4) && gives_int("in_expr", a, NULL, -25));
    CHECK(gives_int("each", a, NULL, 6) && a->params[1] == 6);
    CHECK(a->told == 7);
    /* info exists: always for a variable of the class and a field */
    CHECK(gives_int("exists", a, NULL, 110));
    /* a light context: the variable counts down, the steps show it */
    a->params[2] = 3;
    CHECK(enter(0, "hit") && resume(0, &value) == DGX_TCL_LIGHT_PAUSED && a->image == 2 && a->params[2] == 2);
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 2);
    /* the game rehearses: the variables are written, and nobody is told */
    rehearsing     = true;
    int32_t before = a->told;
    CHECK(gives_int("bump", a, &w, 4) && a->params[1] == 4 && a->told == before);
    rehearsing = false;
    CHECK(nerrors == 0);
    teardown();
}

/* the errors of a run: values a variable does not take, the value the owner refuses, overflow, no owner */
static void test_run_errors(void)
{
    dgx_tcl_number_t r, w;
    CHECK(setup(&memory));
    actor_t *a   = &actors[0];
    a->params[0] = 3;
    w            = dgx_tcl_number_float(1.5f);
    CHECK(call_with("to_mod", a, &w, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": expected integer but got \"1.5\""));
    CHECK(a->params[0] == 3 && a->told == 0);
    /* a text out of the range of 32 bits */
    CHECK(call_with("wide_mod", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": "));
    CHECK(a->params[0] == 3);
    w = dgx_tcl_number_int(666);
    CHECK(call_with("to_mod", a, &w, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": the owner refuses the value"));
    CHECK(call_with("to_mod_void", a, &w, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": the owner refuses the value"));
    CHECK(a->params[0] == 3);
    a->params[0] = 2147483647;
    w            = dgx_tcl_number_int(1);
    CHECK(call_with("add_mod", a, &w, &r) == DGX_TCL_CALLED_FAILED && told("integer overflow"));
    CHECK(a->params[0] == 2147483647);
    /* a value that owns memory is let go once, whichever way the write fails */
    a->params[0] = 2147483000;
    CHECK(call_with("set_list", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": expected integer but got \"a b\""));
    CHECK(call_with("set_list_void", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": expected integer but got \"a b\""));
    CHECK(call_with("set_dict_void", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": expected integer but got \"a 1\""));
    CHECK(call_with("refused_text", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": the owner refuses the value"));
    CHECK(call_with("refused_text_void", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": the owner refuses the value"));
    CHECK(call_with("incr_text", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("integer overflow"));
    CHECK(call_with("incr_list", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("expected integer but got \"1 2\""));
    CHECK(call_with("catch_into", a, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": expected integer but got \"bbb\""));
    CHECK(call_with("caught_set", a, NULL, &r) == DGX_TCL_CALLED_DONE && nerrors == 0);
    CHECK(a->params[0] == 2147483000 && a->told == 0);
    /* with no owner the code cannot reach a variable of the class or a field */
    CHECK(call_with("read_mod", NULL, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't read \"mod\": no owner runs the code"));
    CHECK(call_with("to_mod", NULL, &w, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"mod\": no owner runs the code"));
    CHECK(call_with("where", NULL, NULL, &r) == DGX_TCL_CALLED_FAILED && told("can't read \"x\": no owner runs the code"));
    /* a name with a NUL in it is no field, in a class compiled on the chip with the names of the fields of the set */
    CHECK(run_text("oo::class create nul {variable \"now\\0z\"; method nul_name {} {set \"x\\0zz\" 1; info exists \"vy\\0\"}}\nset ::nul 1\n"));
    teardown();
}

/* the function before a write of a variable in the memory of the program: it is told of the owner and the value, and decides */
static dgx_tcl_write_t  verdict;
static void            *seen_owner;
static int              seen_field, seen_calls;
static dgx_tcl_number_t seen_number;
static char             seen_text[16];
static bool             rewrite; /* the function writes the field itself, as a game that clamps a value would */

static dgx_tcl_write_t world_before(void *ctx, void *owner, int field, const dgx_tcl_field_value_t *value)
{
    CHECK(ctx == &world);
    seen_owner  = owner;
    seen_field  = field;
    seen_number = value->number;
    snprintf(seen_text, sizeof seen_text, "%.*s", value->text ? (int)value->len : 0, value->text ? value->text : "");
    seen_calls++;
    if (rewrite) CHECK(dgx_tcl_var_set_int(&tcl, kept, 99) == DGX_TCL_OK);
    return verdict;
}

static void test_before(void)
{
    dgx_tcl_number_t w = dgx_tcl_number_int(12), r;
    CHECK(setup(&memory) && dgx_tcl_link_before(&tcl, "world", world_before) == DGX_TCL_OK);
    verdict = DGX_TCL_WRITE_IT;
    CHECK(gives_int("score", &actors[1], &w, 12) && world.score == 12 && seen_owner == &actors[1] && seen_field == WORLD_FIELD_SCORE);
    CHECK(!seen_number.is_float && seen_number.i == 12 && !seen_text[0]);
    /* the value as the field takes it: a float, a text */
    CHECK(run_text("set world(speed) 3") && world.speed == 3.0f && seen_number.is_float && seen_number.f == 3.0f);
    CHECK(run_text("set world(name) [string repeat ab 2]") && !strcmp(world.name, "abab") && !strcmp(seen_text, "abab"));
    /* the rehearsal of an actor leaves the game as it is, and the script goes on as though it were written */
    verdict = DGX_TCL_WRITE_SKIP;
    w       = dgx_tcl_number_int(13);
    CHECK(call_with("score", &actors[1], &w, &r) == DGX_TCL_CALLED_NUMBER && world.score == 12);
    verdict = DGX_TCL_WRITE_REFUSE;
    CHECK(call_with("score", &actors[1], &w, &r) == DGX_TCL_CALLED_FAILED && told("can't set \"::world(score)\": the program refuses the value"));
    /* a script that is no light context has no owner */
    verdict = DGX_TCL_WRITE_IT;
    CHECK(run_text("set world(score) 14") && world.score == 14 && seen_owner == NULL);
    /* a write the function makes itself is not asked again: the game writes 99 and skips the write of the script */
    CHECK(run_text("bind ::world(score)"));
    rewrite    = true;
    verdict    = DGX_TCL_WRITE_SKIP;
    seen_calls = 0;
    CHECK(run_text("set world(score) 5") && world.score == 99 && seen_calls == 1);
    rewrite = false;
    dgx_tcl_var_release(&tcl, &kept);
    /* the whole structure: each field asked first, none written when one is refused */
    verdict    = DGX_TCL_WRITE_IT;
    seen_calls = 0;
    CHECK(gives_int("whole", &actors[0], NULL, 8) && world.score == 8 && world.speed == 2.5f && seen_calls == 3);
    verdict = DGX_TCL_WRITE_REFUSE;
    CHECK(!run_text("set world {score 1 speed 1.0 name x}") && world.score == 8 && world.speed == 2.5f);
    reset();
    /* a whole write that fails on a later field, or misses one, asks of none: the function sees only writes that may be made */
    verdict    = DGX_TCL_WRITE_IT;
    seen_calls = 0;
    CHECK(!run_text("set world {score 1 speed 1.0 name toolonganame}") && !run_text("set world {score 1 speed 1.0}"));
    CHECK(seen_calls == 0 && world.score == 8 && world.speed == 2.5f);
    reset();
    /* taken away, and refused for a name linked to no memory */
    CHECK(dgx_tcl_link_before(&tcl, "world", NULL) == DGX_TCL_OK && run_text("set world(score) 15"));
    CHECK(world.score == 15);
    CHECK(dgx_tcl_link_before(&tcl, "nothing", world_before) == DGX_TCL_ERROR && told("\"nothing\" is no variable linked"));
    teardown();
}

/* ---- Classes ------------------------------------------------------------ */

/* a guard takes the methods of a kid, but for those it defines again, which my and the words of a method find by the class of the object */
static void test_inheritance(void)
{
    int32_t          value;
    dgx_tcl_number_t r;
    CHECK(setup(&memory));
    /* run is the kid's for both, rest the guard's own: run goes on in the rest of the class of the object */
    CHECK(method("guard", "run").id == method("kid", "run").id && method("guard", "rest").id != method("kid", "rest").id);
    CHECK(enter_as(0, "kid", "run") && enter_as(1, "guard", "run"));
    actors[1].params[3] = 10;
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_PAUSED && value == 80 && actors[0].image == 1);
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_PAUSED && value == 80 && actors[0].image == 0);
    CHECK(resume(1, &value) == DGX_TCL_LIGHT_PAUSED && value == 80 && actors[1].image == 1);
    CHECK(resume(1, &value) == DGX_TCL_LIGHT_PAUSED && value == 83 && actors[1].image == 5 && actors[1].params[3] == 11);
    CHECK(resume(1, &value) == DGX_TCL_LIGHT_PAUSED && actors[1].image == 1);
    CHECK(dgx_tcl_light_proc(&actors[1].steps.light).id == method("kid", "run").id);
    CHECK(dgx_tcl_light_class(&actors[1].steps.light).id == class_named("guard").id);
    /* my of where_now: where is the guard's own, when the kid's */
    actors[1].params[2] = 4;
    actors[1].now       = 77;
    actors[0].x         = 2;
    CHECK(call_as("guard", "where_now", &actors[1], NULL, &r) == DGX_TCL_CALLED_DONE && nerrors == 0);
    CHECK(gives_int_as("guard", "where", &actors[1], NULL, 4000));
    /* Peek, defined again and exported by the guard alone; peek_twice reaches the Peek of the class of the object */
    actors[0].params[1] = 3;
    actors[1].params[3] = 21;
    CHECK(gives_int_as("kid", "peek_twice", &actors[0], NULL, 6) && gives_int_as("guard", "peek_twice", &actors[1], NULL, 42));
    CHECK(gives_int_as("guard", "Peek", &actors[1], NULL, 21));
    /* the word of a method: go rest reaches the rest of the guard */
    CHECK(enter_as(2, "guard", "to_rest") && resume(2, &value) == DGX_TCL_LIGHT_PAUSED && actors[2].image == 5);
    CHECK(dgx_tcl_light_proc(&actors[2].steps.light).id == method("guard", "rest").id && gone.id == method("guard", "rest").id);
    /* a jump of a method to a procedure that is no method, which keeps the class of the object */
    CHECK(enter_as(2, "guard", "to_plain") && resume(2, &value) == DGX_TCL_LIGHT_ENDED && value == 6);
    /* a game that sends an actor to a method its class has not: the error of the jump */
    sent = method("kid", "rest");
    CHECK(enter_as(2, "guard", "to_rest") && resume(2, &value) == DGX_TCL_LIGHT_FAILED &&
          told("cannot jump: the procedure is a method the class of the object has not"));
    sent = (dgx_tcl_proc_t){0};
    CHECK(nerrors == 0);
    teardown();
}

/* C enters only a method the class exports, as TclOO exports it: by its name, then by export and unexport, a base's and its own */
static void test_exports(void)
{
    dgx_tcl_number_t r;
    dgx_tcl_light_t *l = &actors[0].steps.light;
    CHECK(setup(&memory));
    /* bump is exported by the kid and not by the guard; Peek the other way round */
    dgx_tcl_number_t w = dgx_tcl_number_int(1);
    CHECK(call_as("kid", "bump", &actors[0], &w, &r) == DGX_TCL_CALLED_NUMBER);
    CHECK(call_as("guard", "bump", &actors[0], &w, &r) == DGX_TCL_CALLED_FAILED &&
          told("dgx_tcl_method_call() refused: procedure \"bump\" is no method class \"guard\" exports"));
    CHECK(call_as("kid", "Peek", &actors[0], NULL, &r) == DGX_TCL_CALLED_FAILED &&
          told("dgx_tcl_method_call() refused: procedure \"Peek\" is no method class \"kid\" exports"));
    CHECK(dgx_tcl_light_enter(&tcl, l, class_named("guard"), method("kid", "bump")) == DGX_TCL_ERROR &&
          told("dgx_tcl_light_enter() refused: procedure \"bump\" is no method class \"guard\" exports"));
    /* a method of another class than the one given, or no class */
    CHECK(dgx_tcl_method_call(&tcl, class_named("kid"), method("guard", "rest"), &actors[0], NULL, 0, 100, &r) == DGX_TCL_CALLED_FAILED &&
          told("procedure \"rest\" is no method class \"kid\" exports"));
    CHECK(dgx_tcl_method_call(&tcl, (dgx_tcl_ooclass_t){0}, method("kid", "hit"), &actors[0], NULL, 0, 100, &r) == DGX_TCL_CALLED_FAILED &&
          told("dgx_tcl_method_call() refused: no such class"));
    CHECK(dgx_tcl_light_enter(&tcl, l, (dgx_tcl_ooclass_t){0x7fff0000}, method("kid", "hit")) == DGX_TCL_ERROR &&
          told("dgx_tcl_light_enter() refused: no such class"));
    /* a record refused for its class has ended, as one refused for its procedure */
    CHECK(enter(0, "hit") && dgx_tcl_light_proc(l).id);
    CHECK(dgx_tcl_light_enter(&tcl, l, (dgx_tcl_ooclass_t){0}, method("kid", "hit")) == DGX_TCL_ERROR &&
          told("dgx_tcl_light_enter() refused: no such class") && !dgx_tcl_light_proc(l).id);
    CHECK(enter(0, "hit") && dgx_tcl_light_enter(&tcl, l, (dgx_tcl_ooclass_t){0x7fff0000}, method("kid", "hit")) == DGX_TCL_ERROR &&
          told("no such class") && !dgx_tcl_light_proc(l).id);
    /* a method is entered only with its class */
    CHECK(dgx_tcl_proc_call(&tcl, method("kid", "hit"), &actors[0], NULL, 0, 100, &r) == DGX_TCL_CALLED_FAILED &&
          told("dgx_tcl_proc_call() refused: procedure \"hit\" is a method, which dgx_tcl_method_call() enters with the class of its object"));
    CHECK(dgx_tcl_light_enter_proc(&tcl, l, method("kid", "hit")) == DGX_TCL_ERROR &&
          told("dgx_tcl_light_enter_proc() refused: procedure \"hit\" is a method, which dgx_tcl_light_enter() enters with the class of its object"));
    /* a procedure is entered without a class, and found by its name; a method by no name */
    CHECK(dgx_tcl_proc_find(&tcl, &unit, "hit", 3).id == 0 && dgx_tcl_proc_find(&tcl, &unit, "plain", 5).id);
    CHECK(dgx_tcl_proc_call(&tcl, dgx_tcl_proc_find(&tcl, &unit, "plain", 5), NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_NUMBER && r.i == 6);
    CHECK(dgx_tcl_light_enter(&tcl, l, class_named("kid"), dgx_tcl_proc_find(&tcl, &unit, "plain", 5)) == DGX_TCL_ERROR &&
          told("procedure \"plain\" is no method class \"kid\" exports"));
    /* the classes by their numbers, the base first */
    CHECK(dgx_tcl_class_at(&tcl, &unit, 0).id == class_named("kid").id && dgx_tcl_class_at(&tcl, &unit, 1).id == class_named("guard").id);
    CHECK(dgx_tcl_class_at(&tcl, &unit, 2).id == 0 && class_named("nobody").id == 0);
    CHECK(nerrors == 0);
    teardown();
}

/* what dgx_tclc -p tells of the classes and the declarations, and how the calls of methods are compiled */
static void test_lines(void)
{
    /* the first values: the kid's, which the guard begins with, then its own constructor */
    CHECK(strstr(mlines.s, "class kid 0 {}\n") && strstr(mlines.s, "class guard 1 kid\n"));
    CHECK(strstr(mlines.s, "variable kid mod 0 0\nvariable kid tile 1 0\nvariable kid hp 2 3\n"));
    CHECK(strstr(mlines.s, "variable guard mod 0 0\nvariable guard tile 1 0\nvariable guard hp 2 5\nvariable guard shield 3 2\n"));
    CHECK(strstr(mlines.s, "field kid x 0\nfield kid vy 1\nfield kid now 2\n") && !strstr(mlines.s, "field guard"));
    /* every method an object has, exported or not */
    CHECK(p_number("method kid Peek") >= 0 && strstr(mlines.s, "method kid hit ") &&
          p_number("method guard spike_tick") == p_number("method kid spike_tick"));
    char line[64];
    snprintf(line, sizeof line, "method guard bump %d 0\n", (int)p_number("method kid bump"));
    CHECK(strstr(mlines.s, line) != NULL);
    snprintf(line, sizeof line, "method guard Peek %d 1\n", (int)p_number("method guard Peek"));
    CHECK(strstr(mlines.s, line) != NULL);
    /* the declarations: the methods by their procedures, the members of the enum by their numbers */
    int32_t run = p_number("method kid run"), rest = p_number("method kid rest"), land = p_number("method kid land"),
            spike = p_number("method kid spike_tick"), where = p_number("method kid where");
    char want[256];
    snprintf(want, sizeof want,
             "declare kid group runs %d %d\ndeclare kid on 0 runs %d 0\ndeclare kid on 1 %d %d 2\ndeclare kid keys %d runs %d\n"
             "declare kid take 7 pockets draw 3\ndeclare kid pockets 4\n",
             (int)run, (int)rest, (int)land, (int)spike, (int)land, (int)where, (int)land);
    CHECK(strstr(mlines.s, want) != NULL);
    if (!strstr(mlines.s, want)) fprintf(stderr, "    -p:\n%s    not:\n%s", mlines.s, want);
}

/* my and the words of a method: by the number where every class that may run the code takes the name alike, else through the table */
static void test_calls(void)
{
    static const char text[] = "oo::class create a {\n"
                               "    method f {} {my g}\n" /* g is c's own for an object of c: through the table */
                               "    method g {} {my h}\n" /* a's g runs for a and b, and h is b's own for b: through the table */
                               "    method h {} {return a}\n"
                               "    method e {} {my f}\n" /* f is a's alone: by its number */
                               "}\n"
                               "oo::class create b {superclass a; method h {} {return b}}\n"
                               "oo::class create c {superclass a; method g {} {my h}}\n"; /* c's g runs for c alone, whose h is a's: by its number */
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m       = compile(text, &size, &err);
    buf_t                listing = {0};
    dgxt_unit_t          u;
    CHECK(m && dgxt_unit_open(&cmem, &u, m, size, NULL) && dgxt_unit_classes_ok(&u));
    if (m) {
        dgxt_unit_listing(&u, (dgxt_put_t)(void (*)(void))bput, &listing);
        dgxt_free(&cmem, m, size);
    }
    /* f and g of a call through the places of g and h, e calls f by its number, c's g calls h by its number */
    CHECK(listing.s &&
          strstr(listing.s, "proc \"f\", actor.tcl:2, method of class 0, exported, stack 1, text\n    0     2  invoke         place 0 0\n"));
    CHECK(listing.s &&
          strstr(listing.s, "proc \"g\", actor.tcl:3, method of class 0, in places, stack 1, text\n    0     3  invoke         place 1 0\n"));
    CHECK(listing.s &&
          strstr(listing.s, "proc \"e\", actor.tcl:5, method of class 0, exported, stack 1, text\n    0     5  invoke         proc 0 0\n"));
    CHECK(listing.s &&
          strstr(listing.s, "proc \"g\", actor.tcl:8, method of class 2, in places, stack 1, text\n    0     8  invoke         proc 2 0\n"));
    CHECK(listing.s && strstr(listing.s, "class 0 \"a\", places 1x 2x\nclass 1 \"b\", base 0, places 1x 4x\nclass 2 \"c\", base 0, places 5x 2x\n"));
    free(listing.s);
}

/* ---- Jumps and the procedure of a light context -------------------------- */

/* the same jump by every way gives the same: in a light context, the step of the target, then its end */
static void test_jumps(void)
{
    static const char *const ways[] = {"plain", "catch", "body", "later"};
    char                     name[32];
    int32_t                  value;
    CHECK(setup(&memory));
    for (int i = 0; i < 4; i++) {
        snprintf(name, sizeof name, "jump_%s", ways[i]);
        actors[0].params[1] = -1;
        CHECK(enter(0, name) && resume(0, &value) == DGX_TCL_LIGHT_PAUSED && actors[0].image == 7 && actors[0].params[1] == 41);
        CHECK(dgx_tcl_light_proc(&actors[0].steps.light).id == method("kid", "land").id);
        CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 42);
        CHECK(dgx_tcl_light_proc(&actors[0].steps.light).id == 0);
        /* a call from C */
        snprintf(name, sizeof name, "cjump_%s", ways[i]);
        CHECK(gives_int(name, &actors[1], NULL, 42) && actors[1].params[1] == 41);
    }
    /* a chain of jumps in a light context of 8 cells */
    actors[0].params[1] = 0;
    CHECK(enter(0, "chain") && resume(0, &value) == DGX_TCL_LIGHT_PAUSED && actors[0].image == 9);
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 50);
    /* the procedure a light context entered and has not started, and the one it paused in */
    CHECK(enter(2, "spike_tick") && dgx_tcl_light_proc(&actors[2].steps.light).id == method("kid", "spike_tick").id);
    CHECK(resume(2, &value) == DGX_TCL_LIGHT_PAUSED && dgx_tcl_light_proc(&actors[2].steps.light).id == method("kid", "spike_tick").id);
    CHECK(nerrors == 0);
    teardown();
}

/*
 * A record the interpreter paused passes the check at every pause, read back as it is: in the methods of the kid and of
 * the guard, which read and write the variables of their classes, the guard's own ones too, before and after the pause,
 * with a parameter, in a loop, after jumps of every way.
 */
static void test_check_paused(void)
{
    static const char *const classes[] = {"kid", "guard"};
    static const char *const names[]   = {"spike_tick", "run",     "rest",       "hit",        "land",      "chain",     "stride",
                                          "pace",       "to_rest", "jump_plain", "jump_catch", "jump_body", "jump_later"};
    int32_t                  value;
    CHECK(setup(&memory));
    for (size_t c = 0; c < sizeof classes / sizeof *classes; c++)
        for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
            unsigned pauses     = 0;
            actors[0].params[1] = actors[0].params[2] = 0;
            if (!enter_as(0, classes[c], names[i])) {
                fprintf(stderr, "    %s %s: not entered\n", classes[c], names[i]);
                CHECK(false);
                continue;
            }
            CHECK(dgx_tcl_light_check(&tcl, &actors[0].steps.light, 8) == DGX_TCL_OK);
            for (int step = 0; step < 6 && resume(0, &value) == DGX_TCL_LIGHT_PAUSED; step++) {
                __typeof__(actors[0].steps) copy = actors[0].steps;
                pauses++;
                if (dgx_tcl_light_check(&tcl, &copy.light, 8) != DGX_TCL_OK) {
                    fprintf(stderr, "    %s %s, pause %d at %u: %s", classes[c], names[i], step, (unsigned)copy.light.pc, errors.s);
                    CHECK(false);
                    reset();
                }
            }
            CHECK(pauses > 0);
        }
    CHECK(nerrors == 0);
    teardown();
}

/* a record read back is checked with its class: one of no module, and a method its class has not */
static void test_check(void)
{
    int32_t value;
    CHECK(setup(&memory) && enter_as(0, "guard", "run") && resume(0, &value) == DGX_TCL_LIGHT_PAUSED);
    __typeof__(actors[0].steps) copy = actors[0].steps;
    CHECK(dgx_tcl_light_check(&tcl, &copy.light, 8) == DGX_TCL_OK);
    copy.light.cls = 0x7fff0000;
    CHECK(dgx_tcl_light_check(&tcl, &copy.light, 8) == DGX_TCL_ERROR && told("its class is in no module loaded"));
    copy.light.cls = 0;
    CHECK(dgx_tcl_light_check(&tcl, &copy.light, 8) == DGX_TCL_ERROR && told("its procedure is a method its class has not"));
    /* at the start of the rest of the kid, a method a guard has not */
    copy             = actors[0].steps;
    copy.light.pc    = 0;
    copy.light.state = 1;
    copy.light.proc  = (uint16_t)(method("kid", "rest").id & 0xffff);
    CHECK(dgx_tcl_light_check(&tcl, &copy.light, 8) == DGX_TCL_ERROR && told("its procedure is a method its class has not"));
    /* the run refuses a class of no module as spoiled */
    actors[1].steps           = actors[0].steps;
    actors[1].steps.light.cls = 0x7fff0000;
    CHECK(resume(1, &value) == DGX_TCL_LIGHT_FAILED && told("the light context is spoiled"));
    teardown();
}

/* ---- Errors of the build and of the loading ----------------------------- */

static void test_build_errors(void)
{
    static const char cls[] = "oo::class create k {variable mod x vy now}\n";
    char              text[512];
#define IN_CLASS(body) (snprintf(text, sizeof text, "%soo::define k method p {} {%s}\n", cls, body), text)
    CHECK(build_fails("oo::class create k {variable mod; method p {mod} {}}\n", 1, "formal parameter \"mod\" is a variable of the class"));
    CHECK(build_fails("oo::class create k {variable x; method p {x} {}}\n", 1, "formal parameter \"x\" is a field of the owner"));
    CHECK(build_fails(IN_CLASS("global mod"), 2, "\"mod\" is a variable of the class and cannot be global"));
    CHECK(build_fails(IN_CLASS("upvar 1 a vy"), 2, "\"vy\" is a field of the owner and cannot be made a link by upvar"));
    /* what a variable and a field do not take */
    CHECK(build_fails(IN_CLASS("unset mod"), 2, "can't unset \"mod\": a variable of the class is never unset"));
    CHECK(build_fails(IN_CLASS("append mod 1"), 2, "can't set \"mod\": a variable of the class is an integer, which only set and incr change"));
    CHECK(build_fails(IN_CLASS("lappend mod 1"), 2, "can't set \"mod\": a variable of the class is an integer, which only set and incr change"));
    CHECK(build_fails(IN_CLASS("set x 1"), 2, "can't set \"x\": variable is read-only"));
    CHECK(build_fails(IN_CLASS("incr vy"), 2, "can't set \"vy\": variable is read-only"));
    CHECK(build_fails(IN_CLASS("unset now"), 2, "can't unset \"now\": variable is read-only"));
    CHECK(build_fails(IN_CLASS("foreach x {1 2} {}"), 2, "can't set \"x\": variable is read-only"));
    CHECK(build_fails(IN_CLASS("lassign {1 2} a mod"), 2,
                      "\"mod\" is a variable of the class, which a command that finds a variable by its name when it runs cannot take"));
    CHECK(build_fails(IN_CLASS("info default q a mod"), 2,
                      "\"mod\" is a variable of the class, which a command that finds a variable by its name when it runs cannot take"));
    CHECK(build_fails(IN_CLASS("string is integer -strict -failindex now 12a"), 2,
                      "\"now\" is a field of the owner, which a command that finds a variable by its name when it runs cannot take"));
    CHECK(build_fails(IN_CLASS("upvar 1 mod m; set m 5"), 2, "\"mod\" is a variable of the class and cannot be a variable upvar links to"));
    CHECK(build_fails(IN_CLASS("upvar #0 x m"), 2, "\"x\" is a field of the owner and cannot be a variable upvar links to"));
    CHECK(build_fails(IN_CLASS("return $mod(a)"), 2, "\"mod\" is a variable of the class and has no elements"));
    CHECK(build_fails(IN_CLASS("set x(a) 1"), 2, "\"x\" is a field of the owner and has no elements"));
    /* the variables a class declares are its methods' alone: a procedure, the file and another class have their own */
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m = compile("oo::class create k {variable mod x}\noo::class create j {method p {} {set x 1; set mod 2}}\n"
                                                 "proc q {} {set x 1; global now; return $now}\nset mod 1\n",
                                     &size, &err);
    CHECK(m != NULL);
    if (m) dgxt_free(&cmem, m, size);
    /* the definitions of a class */
    CHECK(build_fails("oo::class create k {variable a b c d e}\n", 1, "variable: class \"k\" has more variables than the 4 the owner holds"));
    CHECK(build_fails("oo::class create k {variable a b c}\noo::class create j {superclass k; variable d e}\n", 2,
                      "variable: class \"j\" has more variables than the 4 the owner holds"));
    CHECK(build_fails("oo::class create k {variable a(b)}\n", 1, "variable: \"a(b)\" is no simple name"));
    CHECK(build_fails("set n m\noo::class create k {variable $n}\n", 2, "the name of a variable is written as it is, with no substitution"));
    CHECK(build_fails("oo::class create k {constructor {a} {set a 1}}\n", 1,
                      "constructor: no script makes an object of class \"k\" by new or create, and the constructor of a class of owners takes no "
                      "arguments: constructor {} {...}"));
    CHECK(build_fails("oo::class create k {variable a; constructor {} {set a 1.5}}\n", 1,
                      "constructor: the value \"1.5\" of \"a\" is no integer of 32 bits"));
    CHECK(build_fails("oo::class create k {variable a; constructor {} {set a 99999999999}}\n", 1,
                      "constructor: the value \"99999999999\" of \"a\" is no integer of 32 bits"));
    CHECK(build_fails("oo::class create k {variable a; constructor {} {incr a}}\n", 1,
                      "constructor: its body sets variables of the class to numbers, set name value, each value an integer written as it is, a "
                      "constant, or [expr {...}] of numbers and constants"));
    CHECK(build_fails("oo::class create k {variable a; constructor {} {set b 1}}\n", 1, "constructor: \"b\" is no variable of class \"k\""));
    CHECK(build_fails("oo::class create k {variable x; constructor {} {set x 1}}\n", 1, "can't set \"x\": variable is read-only"));
    CHECK(build_fails("oo::class create k {variable a; constructor {} {set a [expr {$q + 1}]}}\n", 1,
                      "constructor: the value of \"a\": no constant with a number: \"$q\": a constant folds only numbers, constants, the operators "
                      "on numbers and ?:"));
    CHECK(build_fails("oo::class create k {variable a; constructor {} {set a 1}; constructor {} {set a 2}}\n", 1,
                      "constructor: class \"k\" has one constructor, defined once"));
    CHECK(build_fails("oo::class create k {superclass}\n", 1, "superclass: a class has one base: superclass name"));
    CHECK(build_fails("oo::class create j\noo::class create k {superclass j k}\n", 2, "superclass: a class has one base: superclass name"));
    CHECK(build_fails("oo::class create k {superclass j}\n", 1, "superclass: \"j\" is no class of the module"));
    CHECK(
        build_fails("oo::class create j\noo::class create k {superclass j; superclass j}\n", 2, "superclass: the base of class \"k\" is named once"));
    CHECK(build_fails("oo::class create k {superclass k}\n", 1, "superclass: class \"k\" would be a base of itself"));
    CHECK(build_fails("oo::class create k {method m {} {}; method m {} {}}\n", 1, "method: class \"k\" defines \"m\" twice"));
    CHECK(build_fails("oo::class create k {export m}\n", 1, "export: class \"k\" has no method \"m\""));
    CHECK(build_fails("oo::class create k {mixin j}\n", 1,
                      "mixin is not taken: a class of a module is defined by superclass, variable, constructor, destructor, method, export and "
                      "unexport"));
    CHECK(build_fails("oo::class create k {filter f}\n", 1,
                      "filter is not taken: a class of a module is defined by superclass, variable, constructor, destructor, method, export and "
                      "unexport"));
    CHECK(build_fails("oo::class create k {forward f g}\n", 1,
                      "forward is not taken: a class of a module is defined by superclass, variable, constructor, destructor, method, export and "
                      "unexport"));
    CHECK(build_fails("oo::class create k {destructor {puts gone}}\n", 1,
                      "destructor: no script makes an object of class \"k\" by new or create, and the owners the program gives are never "
                      "destroyed"));
    CHECK(build_fails("oo::class create k {eat}\n", 1,
                      "invalid definition \"eat\": a class of a module is defined by superclass, variable, constructor, destructor, method, export "
                      "and unexport"));
    CHECK(build_fails("oo::class create k\noo::class create k\n", 2, "can't create object \"k\": command already exists with that name"));
    CHECK(build_fails("oo::class create frame\n", 1, "can't create object \"frame\": command already exists with that name"));
    CHECK(build_fails("oo::define k method m {} {}\noo::class create k\n", 1, "k does not refer to an object"));
    CHECK(build_fails("oo::class create a::k\n", 1, "namespaces are not supported"));
    CHECK(build_fails("proc p {} {oo::class create k}\n", 1, "oo::class stands only at the top level of a file"));
    CHECK(build_fails("if 1 {oo::define k {}}\n", 1, "oo::define stands only at the top level of a file"));
    CHECK(build_fails("oo::class new\n", 1, "oo::class new is not taken: a class of a module has a name, oo::class create name"));
    CHECK(build_fails("oo::objdefine o method m {} {}\n", 1, "oo::objdefine is not taken: an object has the methods of its class alone"));
    /* a class whose objects a script makes, which no field of the owner is a variable of */
    CHECK(build_fails("oo::class create k {variable a x}\nk new\n", 1,
                      "variable: \"x\" is a field of the owner, and the scripts make the objects of class \"k\""));
    CHECK(build_fails("oo::class create j {variable x}\noo::class create k {superclass j}\nproc p {} {k create o}\n", 1,
                      "variable: \"x\" is a field of the owner, and the scripts make the objects of class \"j\""));
    CHECK(build_fails("oo::class create k\nproc k {} {}\n", 2, "\"k\" is a class and cannot be redefined as a procedure"));
    /*
     * the errors of a family of owners, which one of objects does not give, the objects made by a script before the class
     * or after it: more variables than the owner holds, and a write of a field, which is a field of the owner there
     */
    CHECK(build_fails("oo::class create k {variable a b c d e}\n", 1, "variable: class \"k\" has more variables than the 4 the owner holds"));
    CHECK(builds("proc p {} {k new}\noo::class create k {variable a b c d e}\n"));
    CHECK(builds("oo::class create k {variable a b c d e}\nk new\n"));
    CHECK(build_fails("oo::class create k {variable x; method m {} {set x 1}}\n", 1, "can't set \"x\": variable is read-only"));
    CHECK(build_fails("proc p {} {k new}\noo::class create k {variable x; method m {} {set x 1}}\n", 2,
                      "variable: \"x\" is a field of the owner, and the scripts make the objects of class \"k\""));
    CHECK(build_fails("oo::class create k {variable x; method m {} {set x 1}}\nk new\n", 1,
                      "variable: \"x\" is a field of the owner, and the scripts make the objects of class \"k\""));
    /* my, next, self */
    CHECK(build_fails("proc p {} {my m}\n", 1, "my stands only in a method of a class"));
    CHECK(build_fails("oo::class create k {method m {} {proc q {} {my m}}}\n", 1, "my stands only in a method of a class"));
    CHECK(build_fails("oo::class create k {method m {} {my n}}\n", 1, "my: \"n\" is no method of its class"));
    CHECK(build_fails("oo::class create k {method m {} {my}}\n", 1, "wrong # args: should be \"my method ?arg ...?\""));
    CHECK(build_fails("oo::class create k {method m {} {set n m; my $n}}\n", 1, "my: the name of the method is written as it is"));
    CHECK(build_fails("oo::class create k {method m {} {catch {tailcall my m}}}\n", 1,
                      "tailcall my stands where the method ends: not inside catch or try, nor in a body a command runs"));
    CHECK(build_fails("oo::class create k {method m {} {tailcall my m {*}{a}}}\n", 1,
                      "tailcall my: the words of the method are written one by one, with no {*}"));
    CHECK(build_fails("oo::class create k {method m {} {next}}\n", 1,
                      "next is not taken: a method of a class of a module calls its methods by my, and no method of a base"));
    CHECK(build_fails("oo::class create k {method m {} {self}}\n", 1,
                      "self is not taken: a method of a class of a module calls its methods by my, and no method of a base"));
    /* a base's method seen from a class below; one below it is no method of the base */
    CHECK(build_fails("oo::class create a {method f {} {my g}}\noo::class create b {superclass a; method g {} {}}\n", 1,
                      "my: \"g\" is no method of its class"));
    /* the words of a method */
    CHECK(build_fails("proc p {} {go m}\n", 1, "a word of the kind method stands only in a method of a class"));
    CHECK(build_fails("oo::class create k {method m {} {go n}}\n", 1, "\"n\" is no method of its class"));
    CHECK(build_fails("oo::class create k {method m {} {set n m; go $n}}\n", 1,
                      "word \"target\" of the kind method is the name of a method written as it is"));
    CHECK(build_fails("oo::class create k {method m {} {go {*}{m}}}\n", 1,
                      "a call of a command that takes a method has no {*}: word \"target\" is the name of a method written as it is"));
    /* the declarations */
    CHECK(build_fails("pockets 4\n", 1, "pockets: a declaration is of the class oo::class create makes above it in the file, and there is none"));
    CHECK(build_fails("oo::class create k\nproc p {} {pockets 4}\n", 2, "pockets stands only at the top level of a file"));
    CHECK(build_fails("oo::class create k\npockets\n", 2, "wrong # args: should be \"pockets n\""));
    CHECK(build_fails("oo::class create k\npockets x\n", 2, "expected integer but got \"x\""));
    CHECK(build_fails("oo::class create k {method m {} {}}\ngroup g m n\n", 2, "\"n\" is no method of class \"k\""));
    CHECK(build_fails("oo::class create k {method M {} {}}\ngroup g M\n", 2, "\"M\" is a method class \"k\" does not export"));
    CHECK(build_fails("oo::class create k {method m {} {}}\ngroup g m\ngroup g m\n", 3, "group \"g\" is given twice in the file"));
    CHECK(build_fails("oo::class create k {method m {} {}}\ngroup m\n", 2, "group \"m\" is the name of a method of class \"k\""));
    CHECK(build_fails("enum event hit\noo::class create k {method m {} {}}\non hit q m now\n", 3,
                      "\"q\" is no method of class \"k\" and no group of the file"));
    CHECK(
        build_fails("enum event hit\noo::class create k {method m {} {}}\non hit m m later\n", 3, "bad when \"later\": must be now, branch, or end"));
    CHECK(build_fails("enum event hit\noo::class create k {method m {} {}}\non run m m now\n", 3, "bad event \"run\": must be hit"));
    CHECK(build_fails("oo::class create k {method m {} {}}\nset g m\ngroup g $g\n", 3,
                      "a word of a declaration is written as it is, with no substitution"));
    CHECK(build_fails("proc pockets {n} {return $n}\n", 1, "\"pockets\" is a declaration and cannot be redefined as a procedure"));
    /* constants and enums of the file of a base, which the file of a class below sees and gives not again */
    CHECK(build_fails2("const K 1\noo::class create a {method f {} {return $K}}\n",
                       "const K 2\noo::class create b {superclass a; method g {} {return $K}}\n", 1, 1,
                       "const: \"K\" is a constant of a.tcl, whose class is a base of class \"b\""));
    CHECK(build_fails2("enum event x\noo::class create a\n", "enum event y\noo::class create b {superclass a; method g {} {}}\n", 1, 1,
                       "enum: the members of enum \"event\" are given by a.tcl, whose class is a base of class \"b\""));
    CHECK(build_fails2("const K 1\noo::class create a {variable q}\n", "oo::class create b {superclass a; variable K}\n", 1, 1,
                       "variable: \"K\" is a constant"));
#undef IN_CLASS
}

/* a module whose class does not fit the owner, or reads a field it does not read so, is refused */
static void test_load_errors(void)
{
    dgxt_compile_error_t err;
    dgx_tcl_unit_t       u;
    size_t               size;
    /* compiled knowing no owner */
    static const char big_text[]   = "oo::class create big {variable a b c d e; method p {} {incr e}}\n",
                      reads_text[] = "oo::class create r {variable x; method p {} {return $x}}\n";
    const dgxt_source_t big        = {"big.tcl", big_text, sizeof big_text - 1};
    uint8_t            *m          = compile_files(&big, 1, NULL, &size, &err);
    CHECK(m && setup(&memory));
    CHECK(dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_ERROR &&
          told("module refused: class \"big\" has 5 variables in the owner, and the owner holds 4"));
    teardown();
    dgxt_free(&cmem, m, size);
    /* the fields in another order */
    dgxt_tcmd_t other;
    const char  other_text[] = "prefix ot_\nowner actor_t params 4\nfield vy x now\n";
    dgxt_tcmd_init(&other, &cmem);
    CHECK(dgxt_tcmd_read(&other, "other.tcmd", other_text, strlen(other_text), &err));
    const dgxt_source_t reads = {"reads.tcl", reads_text, sizeof reads_text - 1};
    m                         = compile_files(&reads, 1, &other, &size, &err);
    CHECK(m && setup(&memory));
    CHECK(dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_ERROR &&
          told("module refused: it reads the field \"x\" of the owner, which the owner of the sets added does not read under that number"));
    teardown();
    dgxt_free(&cmem, m, size);
    dgxt_tcmd_free(&other);
    /* a variable of a class past those it has, though another class has as many */
    static const char a_text[] = "oo::class create a {variable x0 x1 x2; method pa {} {incr x2}}\noo::class create b {variable y0 y1 y2}\n";
    const dgxt_source_t one    = {"a.tcl", a_text, sizeof a_text - 1};
    m                          = compile_files(&one, 1, &cmds, &size, &err);
    CHECK(m && setup(&memory));
    if (m) {
        const dgxt_header_t *h = (const dgxt_header_t *)(const void *)m;
        dgxt_class_t        *k = (dgxt_class_t *)(void *)(m + h->classes);
        CHECK(h->nclasses == 2 && k->nparams == 3);
        k->nparams = 2;
        CHECK(dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_ERROR &&
              told("module refused: an instruction names a variable its class has not, or a field of another number"));
    }
    teardown();
    dgxt_free(&cmem, m, size);
    /* an interpreter whose sets have no owner */
    const dgx_tcl_config_t config  = {.memory = &memory, .stack_cells = 100, .error = put_error};
    dgx_tcl_commands_t     ownless = ow_commands;
    ownless.owner                  = NULL;
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK && dgx_tcl_add_commands(&tcl, &ownless, NULL) == DGX_TCL_OK);
    CHECK(dgx_tcl_load(&tcl, module, module_size, &u) == DGX_TCL_ERROR &&
          told("module refused: class \"kid\" has variables in the owner, and no set added has an owner"));
    teardown();
    /* one owner for an interpreter, and a description that is whole */
    static const char *const        names[]    = {"a", "b"};
    static const dgx_tcl_owner_t    unread     = {0, 0, 2, names, NULL, NULL};
    static const dgx_tcl_commands_t unread_set = {.owner = &unread};
    const dgx_tcl_commands_t        owner_only = {.owner = ow_commands.owner};
    CHECK(setup(&memory));
    CHECK(dgx_tcl_add_commands(&tcl, &owner_only, NULL) == DGX_TCL_ERROR && told("another set added has an owner already"));
    teardown();
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK);
    CHECK(dgx_tcl_add_commands(&tcl, &unread_set, NULL) == DGX_TCL_ERROR && told("no function to read them"));
    teardown();
}

/*
 * A method and a constructor of an object at the bottom of a light context
 * of an owner, called in its place by tailcall: they run, and a pause there
 * is the error that says why, as the cells of the light context keep no
 * object.
 */
static void test_object_bottom(void)
{
    static const char text[] = "oo::class create pacer {\n"
                               "    variable v\n"
                               "    method m {} {frame 2 5; my quick}\n"
                               "    method quick {} {set v 3; return $v}\n"
                               "}\n"
                               "oo::class create maker {constructor {} {frame 3 5}}\n"
                               "oo::class create walker {\n"
                               "    method go {} {tailcall [pacer new] m}\n"
                               "    method run {} {tailcall [pacer new] quick}\n"
                               "    method make {} {set k maker; tailcall $k new}\n"
                               "}\n"
                               /* new written as it is makes the family of maker one of objects */
                               "proc spare {} {maker new}\n";
    const dgxt_source_t  src = {"walker.tcl", text, sizeof text - 1};
    dgxt_compile_error_t err;
    dgx_tcl_unit_t       u;
    size_t               size;
    int32_t              value;
    uint8_t             *m = compile_files(&src, 1, &cmds, &size, &err);
    CHECK(m && setup(&memory) && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 100000);
    dgx_tcl_ooclass_t walker   = dgx_tcl_class_find(&tcl, &u, "walker", 6);
    const char       *names[]  = {"go", "run", "make"};
    dgx_tcl_proc_t    procs[3] = {{0}};
    for (int i = 0; i < 3; i++) {
        char words[32];
        snprintf(words, sizeof words, "method walker %s ", names[i]);
        const char *at = strstr(plines.s, words);
        if (at) procs[i] = dgx_tcl_proc_at(&tcl, &u, (uint32_t)strtol(at + strlen(words), NULL, 10));
    }
    dgx_tcl_light_t *l = &actors[0].steps.light;
    CHECK(dgx_tcl_light_enter(&tcl, l, walker, procs[1]) == DGX_TCL_OK && resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 3);
    CHECK(dgx_tcl_light_enter(&tcl, l, walker, procs[0]) == DGX_TCL_OK && resume(0, &value) == DGX_TCL_LIGHT_FAILED &&
          told("cannot pause: a method of an object runs at the bottom of the light context, whose cells keep no object"));
    CHECK(dgx_tcl_light_enter(&tcl, l, walker, procs[2]) == DGX_TCL_OK && resume(0, &value) == DGX_TCL_LIGHT_FAILED &&
          told("cannot pause: a method of an object runs at the bottom of the light context, whose cells keep no object"));
    teardown();
    if (m) dgxt_free(&cmem, m, size);
}

/* ---- Spoiled modules ---------------------------------------------------- */

/*
 * A variable of a class past those of the class, its PARAM spoiled after
 * the build: refused when the module is loaded, its method never called,
 * with an owner that holds it and with none at all; called when it loads,
 * which would read past the owner.
 */
static void test_spoiled_param(void)
{
    static const char    text[] = "oo::class create c {variable v; method m {} {return $v}}\n";
    dgxt_compile_error_t err;
    size_t               size;
    for (int way = 0; way < 2; way++) {
        const dgxt_source_t src = {"c.tcl", text, sizeof text - 1};
        uint8_t            *m   = compile_files(&src, 1, &cmds, &size, &err);
        dgx_tcl_unit_t      u;
        CHECK(m != NULL);
        if (!m) return;
        /* the class holds no variable; the instruction names variable 200, or 0 for an interpreter with no owner */
        dgxt_header_t *h = (dgxt_header_t *)(void *)m;
        dgxt_block_t  *b = (dgxt_block_t *)(void *)(m + h->blocks);
        ((dgxt_class_t *)(void *)(m + h->classes))->nparams = 0;
        for (uint32_t i = 0; i < h->nblocks; i++) {
            dgxt_insn_t in;
            for (uint32_t pc = 0; pc < b[i].size && dgxt_insn_decode(m + b[i].code, b[i].size, pc, &in); pc += in.len)
                if (in.op == DGXT_I_PARAM) m[b[i].code + pc + 1] = way ? 0 : 200;
        }
        const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 60, .error = put_error};
        CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK);
        if (!way) CHECK(dgx_tcl_add_commands(&tcl, &ow_commands, NULL) == DGX_TCL_OK);
        bool loaded = dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK;
        CHECK(!loaded && told("module refused: bad parameter"));
        if (loaded) {
            dgx_tcl_number_t r;
            dgx_tcl_method_call(&tcl, dgx_tcl_class_at(&tcl, &u, 0), dgx_tcl_proc_at(&tcl, &u, 0), &actors[0], NULL, 0, 100, &r);
        }
        dgx_tcl_deinit(&tcl);
        CHECK(memory.used == 0);
        dgxt_free(&cmem, m, size);
    }
    reset();
}

/* the owner of the spoiled modules: three variables, the last at the end of its memory, two fields; a write of 7 refused */
static dgx_tcl_number_t spoil_get(void *owner, uint32_t field)
{
    (void)owner;
    if (field >= 2) abort();
    return field ? dgx_tcl_number_float(2.5f) : dgx_tcl_number_int(3);
}

static dgx_tcl_status_t spoil_set(void *owner, uint32_t param, int32_t value)
{
    if (param >= 3) abort();
    ((int32_t *)owner)[param] = value;
    return value == 7 ? DGX_TCL_ERROR : DGX_TCL_OK;
}

/*
 * Classes spoiled byte by byte, in several ways, loaded and each of their
 * methods called with an owner, for each class, as a procedure too: a
 * module refused or one that runs without harm the sanitizer sees, all
 * memory back. With the function set of the owner, and without it.
 */
static void test_spoiled(void)
{
    static const char *const fields[] = {"x", "vy"};
    static const char        text[]   = "oo::class create s {\n"
                                        "    variable a b x\n"
                                        "    constructor {} {set a 1}\n"
                                        "    method p0 {} {incr a; incr b 300; return [expr {$a + $x}]}\n"
                                        "    method p1 {d} {set a $d; incr b $d; return [my p2]}\n"
                                        "    method p2 {} {foreach b {1 2 3} {incr a}; catch {set b abc} m; set b [list 1 2]}\n"
                                        "    method p3 {} {set q [set b 5]; incr a -1; my p0; return $q}\n"
                                        "}\n"
                                        "oo::class create t {superclass s; variable c vy; method p2 {} {incr c; expr {$vy * 2}}}\n";
    static const uint8_t     flips[]  = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0xff, 0x03};
    dgx_tcl_owner_t          own      = {0, 3, 2, fields, spoil_get, NULL};
    const dgx_tcl_commands_t set      = {.owner = &own};
    dgxt_tcmd_t              desc;
    dgxt_compile_error_t     err;
    const char               desc_text[] = "owner o_t params 3\nfield x vy\n";
    dgxt_tcmd_init(&desc, &cmem);
    CHECK(dgxt_tcmd_read(&desc, "o.tcmd", desc_text, sizeof desc_text - 1, &err));
    const dgxt_source_t src = {"v.tcl", text, sizeof text - 1};
    size_t              size;
    uint8_t            *m      = compile_files(&src, 1, &desc, &size, &err);
    uint8_t            *copy   = malloc(size);
    uint32_t            loaded = 0;
    CHECK(m != NULL);
    for (int with = 0; m && with < 2; with++) {
        own.set = with ? spoil_set : NULL;
        for (size_t pos = 0; pos < size; pos++)
            for (size_t f = 0; f < sizeof flips; f++) {
                const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 60, .error = put_error};
                dgx_tcl_unit_t         u;
                memcpy(copy, m, size);
                copy[pos] ^= flips[f];
                dgx_tcl_init(&tcl, &config);
                dgx_tcl_add_commands(&tcl, &set, NULL);
                if (dgx_tcl_load(&tcl, copy, size, &u) == DGX_TCL_OK) {
                    loaded++;
                    for (uint32_t k = 0; k < 3; k++)
                        for (uint32_t i = 0; i < 6; i++) {
                            int32_t         *o = malloc(3 * sizeof *o);
                            dgx_tcl_number_t w = dgx_tcl_number_int(4), r;
                            dgx_tcl_proc_t   p = dgx_tcl_proc_at(&tcl, &u, i);
                            o[0] = 1, o[1] = 2, o[2] = 3;
                            if (p.id) dgx_tcl_method_call(&tcl, dgx_tcl_class_at(&tcl, &u, k), p, o, &w, i == 1, 200, &r);
                            if (p.id && !k) dgx_tcl_proc_call(&tcl, p, o, &w, i == 1, 200, &r);
                            free(o);
                        }
                }
                dgx_tcl_deinit(&tcl);
                if (memory.used) {
                    fprintf(stderr, "    spoiled at %zu ^ %02x: %zu bytes not given back\n", pos, flips[f], memory.used);
                    CHECK(memory.used == 0);
                    memory.used = 0;
                }
            }
    }
    CHECK(loaded > 0);
    reset();
    free(copy);
    if (m) dgxt_free(&cmem, m, size);
    dgxt_tcmd_free(&desc);
}

/*
 * Members of enums of the descriptions with the names of what the files
 * declare: a constant, a variable of a class and a field of the owner,
 * each read by the methods, and the members by the words of the enum.
 */
static void test_member_names(void)
{
    static const char    desc_text[] = "owner actor_t params 4\nfield x vy now\nenum timer\nenum exit\ncommand arm {t timer}\ncommand leave {e exit}\n"
                                       "enum timer {feather 6} {x 7}\nenum exit {next 8}\n",
                      text[]         = "const feather 40\n"
                                       "oo::class create potion {\n"
                                       "    variable next x\n"
                                       "    constructor {} {set next 2}\n"
                                       "    method sum {} {incr next; expr {$next * 1000 + $x * 10 + $feather}}\n"
                                       "    method words {} {arm feather; arm x; leave next}\n"
                                       "    method member {} {expr {$::next + 1}}\n"
                                       "}\n"
                                       "oo::class create plain {method member {} {expr {$next + $x}}}\n",
                      same_text[]    = "const feather 40\n"
                                       "oo::class create potion {\n"
                                       "    variable other x\n"
                                       "    constructor {} {set other 2}\n"
                                       "    method sum {} {incr other; expr {$other * 1000 + $x * 10 + $feather}}\n"
                                       "    method words {} {arm 6; arm 7; leave 8}\n"
                                       "    method member {} {expr {8 + 1}}\n"
                                       "}\n"
                                       "oo::class create plain {method member {} {expr {8 + 7}}}\n";
    dgxt_tcmd_t          desc;
    dgxt_compile_error_t err;
    dgxt_tcmd_init(&desc, &cmem);
    CHECK(dgxt_tcmd_read(&desc, "names.tcmd", desc_text, sizeof desc_text - 1, &err));
    const dgxt_source_t src = {"potion.tcl", text, sizeof text - 1}, same = {"potion.tcl", same_text, sizeof same_text - 1};
    size_t              size, size2;
    uint8_t            *m = compile_files(&src, 1, &desc, &size, &err);
    if (!m) fprintf(stderr, "    %u: %s\n", (unsigned)err.line, err.text);
    uint8_t *m2 = compile_files(&same, 1, &desc, &size2, &err);
    CHECK(m && m2);
    /* the code of the same scripts with no name in common, and numbers for the members */
    dgxt_unit_t       u, u2;
    dgxt_unit_error_t uerr;
    if (m && m2) {
        CHECK(dgxt_unit_open(&cmem, &u, m, size, &uerr) && dgxt_unit_open(&cmem, &u2, m2, size2, &uerr) && u.head->nblocks == u2.head->nblocks);
        for (uint32_t b = 0; b < u.head->nblocks; b++)
            CHECK(u.blocks[b].size == u2.blocks[b].size && !memcmp(dgxt_unit_code(&u, b), dgxt_unit_code(&u2, b), u.blocks[b].size));
    }
    if (m) dgxt_free(&cmem, m, size);
    if (m2) dgxt_free(&cmem, m2, size2);
    dgxt_tcmd_free(&desc);
}

/* ---- Memory ------------------------------------------------------------- */

/* memory that fails at allocation number fail_at, counting from 1 */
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

/*
 * The variables, the fields, the methods of the classes and the jumps with
 * memory failing at each allocation in turn, a variable written with a
 * list whose text is made to be read too: every byte comes back.
 */
static void test_oom(void)
{
    size_t n = 1;
    for (;; n++) {
        faulty_t         f = {0, n, false};
        dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_number_t r, w = dgx_tcl_number_float(1.5f);
        int32_t          value;
        if (setup(&m)) {
            call_with("where", &actors[0], NULL, &r);
            call_with("to_mod", &actors[0], &w, &r);
            call_with("set_list", &actors[0], NULL, &r);
            call_with("cjump_later", &actors[0], NULL, &r);
            call_as("guard", "peek_twice", &actors[1], NULL, &r);
            if (enter(0, "jump_catch")) resume(0, &value);
            if (enter(1, "spike_tick")) resume(1, &value);
            if (enter_as(2, "guard", "run")) resume(2, &value), resume(2, &value);
        }
        dgx_tcl_deinit(&tcl);
        if (m.used) {
            fprintf(stderr, "allocation %zu fails: %zu bytes not given back\n", n, m.used);
            CHECK(m.used == 0);
            break;
        }
        if (!f.failed) break;
    }
    CHECK(n > 5);
    reset();
}

int main(void)
{
    dgxt_compile_error_t err;
    read_cmds();
    const dgxt_source_t src[3] = {
        {"guard.tcl", guard_text, (uint32_t)strlen(guard_text)},
        {"kid.tcl",   kid_text,   (uint32_t)strlen(kid_text)  },
        {"plain.tcl", plain_text, (uint32_t)strlen(plain_text)}
    };
    uint32_t turns = dgxt_compiles;
    module         = compile_files(src, 3, &cmds, &module_size, &err);
    /* its classes are all of owners, as a first compiling takes them: the files are compiled once */
    CHECK(dgxt_compiles - turns == 1);
    mlines = plines;
    plines = (buf_t){0};
    if (!module) fprintf(stderr, "compiling: %u: %u: %s\n", (unsigned)err.file, (unsigned)err.line, err.text);
    CHECK(module != NULL);
    if (module) {
        test_lines();
        test_spikes();
        test_access();
        test_run_errors();
        test_before();
        test_inheritance();
        test_exports();
        test_calls();
        test_jumps();
        test_check();
        test_check_paused();
        test_build_errors();
        test_load_errors();
        test_object_bottom();
        test_spoiled_param();
        test_spoiled();
        test_member_names();
        test_oom();
        dgxt_free(&cmem, module, module_size);
    }
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    free(errors.s);
    free(plines.s);
    free(mlines.s);
    CHECK_DONE();
}

/*
 * test_tcl_pcall.c
 *
 *  Procedures called from C to their ends: the things of a made-up game,
 *  whose procedures the game calls with numbers for words and takes a
 *  number back. The rules of the keys of an actor that starts a move of
 *  its light context, the mind of a guard, a movement by a formula, things
 *  a light context senses, the condition of a dialog, the expression of a
 *  tile; what a result is taken as, the errors, the steps running out, the
 *  pauses and waits that cannot be, jumps, the depth, a call from a
 *  command cancelled, and memory: none taken by a call, and memory that
 *  fails.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"

/* the memory of the interpreters, which counts its allocations, and that of the compiler, apart */
static size_t allocations;

static void *counting_alloc(void *arg, size_t size)
{
    (void)arg;
    allocations++;
    return malloc(size);
}

static void counting_free(void *arg, void *ptr, size_t size)
{
    (void)arg, (void)size;
    free(ptr);
}

static dgx_tcl_memory_t memory = {.alloc = counting_alloc, .free = counting_free};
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

static buf_t errors, infos;
static int   nerrors;

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    char head[64];
    (void)arg;
    nerrors++;
    bput(&infos, info, strlen(info));
    bput(&infos, "\n", 1);
    bput(&errors, file, strlen(file));
    snprintf(head, sizeof head, ":%d: ", line);
    bput(&errors, head, strlen(head));
    bput(&errors, message, strlen(message));
    bput(&errors, "\n", 1);
}

static void reset(void)
{
    errors.n = infos.n = 0;
    bput(&errors, "", 0);
    bput(&infos, "", 0);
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

#include "pcall_tcl.h"

typedef struct
{
    DGX_TCL_LIGHT_OF(6) steps;
    int32_t image, keys, alert, sex;
} thing_t;

/* 0 a kid, 1 a guard, 2 to 4 things around, 5 a herbivore that senses them */
#define THINGS 6

static thing_t        things[THINGS];
static dgx_tcl_t      tcl;
static dgx_tcl_unit_t unit;
static dgxt_tcmd_t    cmds;

/* the procedure a cancelled run calls, and how that ended with what */
static dgx_tcl_proc_t   cancel_target;
static dgx_tcl_called_t cancel_status;
static dgx_tcl_number_t cancel_result;

/* how the light context a send started ended */
static dgx_tcl_light_status_t sent;

static dgx_tcl_proc_t proc(const char *name)
{
    return dgx_tcl_proc_find(&tcl, &unit, name, strlen(name));
}

dgx_tcl_status_t pc_image(dgx_tcl_call_t *call)
{
    thing_t *t = call->owner;
    return dgx_tcl_return_int(call, t ? t->image : -1);
}

dgx_tcl_status_t pc_key(dgx_tcl_call_t *call, int32_t k)
{
    thing_t *t = call->owner;
    return dgx_tcl_return_int(call, t ? (t->keys >> k) & 1 : 0);
}

dgx_tcl_status_t pc_use(dgx_tcl_call_t *call, int32_t k)
{
    thing_t *t = call->owner;
    if (t) t->keys &= ~(1 << k);
    return DGX_TCL_OK;
}

dgx_tcl_status_t pc_send(dgx_tcl_call_t *call, int32_t what)
{
    thing_t *t = call->owner;
    int32_t  value;
    (void)what;
    sent = dgx_tcl_light_resume(&tcl, &t->steps.light, t, 1000, &value);
    return DGX_TCL_OK;
}

dgx_tcl_status_t pc_alert(dgx_tcl_call_t *call)
{
    thing_t *t = call->owner;
    return dgx_tcl_return_int(call, t ? t->alert : 0);
}

dgx_tcl_status_t pc_its(dgx_tcl_call_t *call, int32_t field)
{
    thing_t *t = call->owner;
    (void)field;
    return dgx_tcl_return_int(call, t ? t->sex : -1);
}

dgx_tcl_status_t pc_sense(dgx_tcl_call_t *call, dgx_tcl_proc_t pick)
{
    int32_t n = 0;
    for (int i = 2; i <= 4; i++) {
        dgx_tcl_number_t r;
        if (dgx_tcl_proc_call(&tcl, pick, &things[i], NULL, 0, 1000, &r) == DGX_TCL_CALLED_NUMBER && !r.is_float && r.i) n++;
    }
    return dgx_tcl_return_int(call, n);
}

dgx_tcl_status_t pc_pcall(dgx_tcl_call_t *call, dgx_tcl_proc_t target, int32_t a)
{
    dgx_tcl_number_t word = dgx_tcl_number_int(a), r;
    dgx_tcl_called_t st   = dgx_tcl_proc_call(&tcl, target, &things[4], &word, 1, 1000, &r);
    return dgx_tcl_return_int(call, st == DGX_TCL_CALLED_NUMBER ? (r.is_float ? (int32_t)r.f : r.i) : st == DGX_TCL_CALLED_DONE ? -1 : -2);
}

dgx_tcl_status_t pc_frame(dgx_tcl_call_t *call, int32_t image, int32_t ms)
{
    thing_t *t = call->owner;
    if (t) t->image = image;
    return dgx_tcl_light_pause(call, ms);
}

dgx_tcl_status_t pc_later(dgx_tcl_call_t *call)
{
    if (call->entry == 0) return dgx_tcl_wait_ms(call, 10);
    return DGX_TCL_OK;
}

dgx_tcl_status_t pc_goto(dgx_tcl_call_t *call, dgx_tcl_proc_t target)
{
    return dgx_tcl_jump(call, target);
}

dgx_tcl_status_t pc_run(dgx_tcl_call_t *call, dgx_tcl_body_t body)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        dgx_tcl_number_t words[2] = {dgx_tcl_number_int(33), dgx_tcl_number_int(1)};
        if (cancel_target.id) cancel_status = dgx_tcl_proc_call(&tcl, cancel_target, NULL, words, 2, 1000, &cancel_result);
        return DGX_TCL_OK;
    }
    if (call->entry == 0) return dgx_tcl_run(call, body);
    return call->code;
}

dgx_tcl_status_t pc_quit(dgx_tcl_call_t *call)
{
    (void)call;
    dgx_tcl_deinit(&tcl);
    return DGX_TCL_OK;
}

/* the record of the working context a command ran in, kept by record */
static const dgx_tcl_light_t *recorded;

dgx_tcl_status_t pc_record(dgx_tcl_call_t *call)
{
    recorded = call->x->light;
    return DGX_TCL_OK;
}

dgx_tcl_status_t pc_who(dgx_tcl_call_t *call)
{
    thing_t *t = call->owner;
    return dgx_tcl_return_int(call, t ? (int32_t)(t - things) : -1);
}

/* the descriptions, read once, for the compiler */
static void read_cmds(void)
{
    static char          text[4096];
    FILE                *f = fopen("pcall.tcmd", "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "pcall.tcmd", text, n, &err));
}

/* ---- The scripts -------------------------------------------------------- */

static const char game_text[] =
    /* the state of the game */
    "set ::kid_stands {1 2 3}\n"
    "set ::sex 1\n"
    "set ::game [dict create board 5 pad 1]\n"
    "set ::BOARD_PAD 4\n"
    /* the rules of the keys of a kid, once a turn: 0 goes on, 1 stops; a jump starts the move of its light context */
    "proc kid_standing {} {\n"
    "    if {[image] ni $::kid_stands} {return 0}\n"
    "    if {[key 1] && [key 2]} {send 1; use 1; use 2; return 1}\n"
    "    return 2\n"
    "}\n"
    "proc kid_jump {} {frame 9 1; frame 10 1}\n"
    /* the mind of a guard: the buttons it presses, from the distance, the image of the enemy and its skill */
    "proc guard_mind {dist enemy skill} {\n"
    "    set m 0\n"
    "    if {$dist < 10} {incr m 1}\n"
    "    if {$enemy == 3} {incr m 2}\n"
    "    if {[alert] > $skill} {incr m 4}\n"
    "    return $m\n"
    "}\n"
    /* a movement by a formula, called at each step of an actor */
    "proc bot_hop_x {t} {expr {40*$t}}\n"
    /* what a herbivore picks of the things it senses, from its light context */
    "proc herb_where {} {expr {[its 0] != $::sex}}\n"
    "proc herb_life {} {set n [sense herb_where]; frame $n 1}\n"
    /* the condition of a dialog, with no owner and no words */
    "proc options_12 {} {expr {([dict get $::game board] & $::BOARD_PAD) && [dict get $::game pad]}}\n"
    /* the expression of a tile, for each part drawn */
    "proc gate_pick {mod variant} {expr {$mod / 4}}\n"
    /* results */
    "proc r_text {} {return abc}\n"
    "proc r_empty {} {}\n"
    "proc r_one {} {return 1}\n"
    "proc r_float {} {return 2.5}\n"
    "proc r_list {} {list 1 2}\n"
    "proc r_one_list {} {list 6}\n"
    "proc r_wide {} {return 99999999999}\n"
    "proc r_int64 {n} {return [expr {int64_t($n) * 1000}]}\n"
    "proc r_defaults {a {b 7} args} {expr {$a + $b + [llength $args]}}\n"
    /* errors, pauses and waits */
    "proc fails {} {\n"
    "    error boom\n"
    "}\n"
    "proc spin {} {while 1 {}}\n"
    "proc pauses {} {frame 1 1; return 5}\n"
    "proc waits {} {after 10; return 5}\n"
    "proc asks {} {later; return 5}\n"
    "proc breaks {} {return -code break}\n"
    /* jumps and tailcalls run another procedure in its place */
    "proc jumper {} {goto gate_seven}\n"
    "proc gate_seven {} {return 7}\n"
    "proc tailer {t} {tailcall bot_hop_x $t}\n"
    /* the owner, and the owner of a call a light context makes */
    "proc owner_in {x} {who}\n"
    "proc who_light {} {\n"
    "    set a [who]; set b [pcall owner_in 0]; set c [who]\n"
    "    frame [expr {$a * 100 + $b * 10 + $c}] 1\n"
    "}\n"
    "proc tile_light {} {frame [pcall bot_hop_x 2] 1}\n"
    /* one inside another, through C */
    "proc nest {a} {pcall nest [expr {$a + 1}]}\n"
    /* a run that never ends, cancelled when the steps run out */
    "proc cancelled {} {run {while 1 {}}}\n"
    "proc quits {} {quit; return 1}\n"
    /* a procedure defined again by a text of eval, which has no number */
    "proc redef {} {return 1}\n"
    "proc by_name {} {set n redef; pcall $n 1}\n"
    /* what a script that is no light context got from a call */
    "proc got {} {return $::got}\n"
    /* pauses that a catch or a try takes, in procedures with no locals, and one that looks at its record */
    "proc catch0 {} {catch {frame 1 1}; return 5}\n"
    "proc try0 {} {try {frame 1 1} on error {} {return 6}; return 7}\n"
    "proc record0 {} {record; frame 1 1}\n"
    /* the values of a caught error, which a call that ends well holds no longer, nor a light context that pauses */
    "proc caught_err {} {catch {error [string repeat x 200] [string repeat i 300] {E C}}; return 1}\n"
    "proc caught_light {} {catch {error [string repeat x 200] [string repeat i 300] {E C}}; frame 1 1; return 1}\n"
    /* a command run in place of the procedure, which ends it with the last step */
    "proc in_place {} {tailcall who}\n"
    /* a run that never ends in a text compiled when it runs, for uplevel */
    "proc up_spin {} {set s {while 1 {}}; uplevel 0 $s}\n";

static uint8_t *module;
static size_t   module_size;

/* a module of the text, which may call the procedures of the module of the game, once that is loaded */
static uint8_t *compile(const char *text, size_t *size, dgxt_compile_error_t *err)
{
    const dgxt_unit_t *const  game   = unit.module ? &unit.module->unit : NULL;
    const dgxt_compile_opts_t opts   = {.cmds = &cmds, .source = true, .units = &game, .nunits = game != NULL};
    dgxt_source_t             src    = {"game.tcl", text, (uint32_t)strlen(text)};
    uint8_t                  *result = NULL;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &result, size, err)) return NULL;
    return result;
}

/* an interpreter with the commands, the module of the game loaded and its script run, the things as each test wants them */
static bool setup(dgx_tcl_memory_t *m, uint8_t depth)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 100, .error = put_error, .light_depth = depth};
    reset();
    memset(things, 0, sizeof things);
    for (int i = 0; i < THINGS; i++)
        dgx_tcl_light_init(&things[i].steps.light, 6);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK || dgx_tcl_add_commands(&tcl, &pc_commands, NULL) != DGX_TCL_OK ||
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

/* procedure name called with the words, its owner, as the game calls it */
static dgx_tcl_called_t call_with(const char *name, void *owner, const dgx_tcl_number_t *words, uint32_t n, dgx_tcl_number_t *r)
{
    return dgx_tcl_proc_call(&tcl, proc(name), owner, words, n, 1000, r);
}

/* the call ends with the integer want */
static bool gives_int(const char *name, void *owner, const dgx_tcl_number_t *words, uint32_t n, int32_t want)
{
    dgx_tcl_number_t r  = dgx_tcl_number_float(-1);
    dgx_tcl_called_t st = call_with(name, owner, words, n, &r);
    bool             ok = st == DGX_TCL_CALLED_NUMBER && !r.is_float && r.i == want;
    if (!ok)
        fprintf(stderr, "    %s: status %d, %s %d, not %d\n", name, st, r.is_float ? "float" : "int", r.is_float ? (int)r.f : (int)r.i, (int)want);
    return ok;
}

/* the line of the game where procedure name is defined, as an error there says it: game.tcl:N: */
static const char *at_proc(const char *name, char *place, size_t size)
{
    char        head[64];
    const char *p;
    snprintf(head, sizeof head, "\nproc %s ", name);
    p        = strstr(game_text, head);
    int line = 2;
    for (const char *q = game_text; p && q < p; q++)
        line += *q == '\n';
    snprintf(place, size, "game.tcl:%d: ", line);
    return place;
}

/* ---- The game's calls --------------------------------------------------- */

static void test_examples(void)
{
    dgx_tcl_number_t r;
    CHECK(setup(&memory, 0));
    /* the kid stands and both keys are fresh: it jumps, the first step of the move running at once inside the call */
    things[0].image = 2;
    things[0].keys  = 6;
    CHECK(dgx_tcl_light_enter_proc(&tcl, &things[0].steps.light, proc("kid_jump")) == DGX_TCL_OK);
    CHECK(gives_int("kid_standing", &things[0], NULL, 0, 1));
    CHECK(sent == DGX_TCL_LIGHT_PAUSED && things[0].image == 9 && things[0].keys == 0);
    CHECK(gives_int("kid_standing", &things[0], NULL, 0, 0));
    things[0].image = 3;
    CHECK(gives_int("kid_standing", &things[0], NULL, 0, 2));
    /* the guard */
    things[1].alert                = 5;
    const dgx_tcl_number_t sees[3] = {dgx_tcl_number_int(3), dgx_tcl_number_int(3), dgx_tcl_number_int(4)};
    const dgx_tcl_number_t far_[3] = {dgx_tcl_number_int(30), dgx_tcl_number_int(1), dgx_tcl_number_int(9)};
    CHECK(gives_int("guard_mind", &things[1], sees, 3, 7) && gives_int("guard_mind", &things[1], far_, 3, 0));
    /* the formula of a movement, a float */
    const dgx_tcl_number_t half = dgx_tcl_number_float(0.5f);
    CHECK(call_with("bot_hop_x", NULL, &half, 1, &r) == DGX_TCL_CALLED_NUMBER && r.is_float && r.f == 20.0f);
    /* the herbivore senses the things around it from its light context: two of the three differ from it */
    things[2].sex = 0, things[3].sex = 1, things[4].sex = 0;
    CHECK(dgx_tcl_light_enter_proc(&tcl, &things[5].steps.light, proc("herb_life")) == DGX_TCL_OK);
    int32_t value;
    CHECK(dgx_tcl_light_resume(&tcl, &things[5].steps.light, &things[5], 1000, &value) == DGX_TCL_LIGHT_PAUSED && things[5].image == 2);
    /* the condition of a dialog */
    CHECK(gives_int("options_12", NULL, NULL, 0, 1));
    /* the expression of a tile; and a formula called from a command of a light context */
    const dgx_tcl_number_t part[2] = {dgx_tcl_number_int(33), dgx_tcl_number_int(1)};
    CHECK(gives_int("gate_pick", NULL, part, 2, 8));
    CHECK(dgx_tcl_light_enter_proc(&tcl, &things[2].steps.light, proc("tile_light")) == DGX_TCL_OK);
    CHECK(dgx_tcl_light_resume(&tcl, &things[2].steps.light, &things[2], 1000, &value) == DGX_TCL_LIGHT_PAUSED && things[2].image == 80);
    CHECK(nerrors == 0 && tcl.lights == 0);
    teardown();
}

/* what a result is taken as: a number, or none */
static void test_results(void)
{
    dgx_tcl_number_t r;
    CHECK(setup(&memory, 0));
    CHECK(call_with("r_text", NULL, NULL, 0, &r) == DGX_TCL_CALLED_DONE && !r.is_float && r.i == 0);
    CHECK(call_with("r_empty", NULL, NULL, 0, &r) == DGX_TCL_CALLED_DONE);
    CHECK(gives_int("r_one", NULL, NULL, 0, 1));
    CHECK(call_with("r_float", NULL, NULL, 0, &r) == DGX_TCL_CALLED_NUMBER && r.is_float && r.f == 2.5f);
    CHECK(call_with("r_list", NULL, NULL, 0, &r) == DGX_TCL_CALLED_DONE);
    CHECK(gives_int("r_one_list", NULL, NULL, 0, 6));
    CHECK(call_with("r_wide", NULL, NULL, 0, &r) == DGX_TCL_CALLED_DONE);
    /* an int64_t is a number when it fits in 32 bits, whether it lay in its cell or in a block */
    dgx_tcl_number_t n = dgx_tcl_number_int(7);
    CHECK(call_with("r_int64", NULL, &n, 1, &r) == DGX_TCL_CALLED_NUMBER && !r.is_float && r.i == 7000);
    n = dgx_tcl_number_int(2000000000);
    CHECK(call_with("r_int64", NULL, &n, 1, &r) == DGX_TCL_CALLED_DONE && r.i == 0);
    CHECK(call_with("r_one", NULL, NULL, 0, NULL) == DGX_TCL_CALLED_NUMBER);
    /* parameters left out take their defaults, and args the words past the others */
    const dgx_tcl_number_t five[5] = {dgx_tcl_number_int(1), dgx_tcl_number_int(2), dgx_tcl_number_int(3), dgx_tcl_number_int(4),
                                      dgx_tcl_number_int(5)};
    CHECK(gives_int("r_defaults", NULL, five, 1, 8) && gives_int("r_defaults", NULL, five, 2, 3) && gives_int("r_defaults", NULL, five, 5, 6));
    /* jumps and tailcalls: the procedure run in place gives the result */
    CHECK(gives_int("jumper", NULL, NULL, 0, 7));
    const dgx_tcl_number_t two = dgx_tcl_number_int(2);
    CHECK(gives_int("tailer", NULL, &two, 1, 80));
    CHECK(nerrors == 0);
    teardown();
}

/* the owner its commands find, and after the call the one of the code that made it */
static void test_owner(void)
{
    const dgx_tcl_number_t zero = dgx_tcl_number_int(0);
    int32_t                value;
    CHECK(setup(&memory, 0));
    CHECK(gives_int("owner_in", &things[3], &zero, 1, 3) && gives_int("owner_in", NULL, &zero, 1, -1));
    CHECK(dgx_tcl_light_enter_proc(&tcl, &things[2].steps.light, proc("who_light")) == DGX_TCL_OK);
    CHECK(dgx_tcl_light_resume(&tcl, &things[2].steps.light, &things[2], 1000, &value) == DGX_TCL_LIGHT_PAUSED && things[2].image == 242);
    /* from a command of a script that is no light context */
    dgx_tcl_unit_t       u;
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m = compile("set ::got [expr {([who] + 2) * 100 + [pcall owner_in 0] * 10 + [who] + 2}]\n", &size, &err);
    CHECK(m && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(gives_int("got", NULL, NULL, 0, 141));
    CHECK(nerrors == 0);
    teardown();
    dgxt_free(&cmem, m, size);
}

/* ---- Errors ------------------------------------------------------------- */

static void test_errors(void)
{
    char             place[64], want[256];
    dgx_tcl_number_t r;
    CHECK(setup(&memory, 0));
    /* words that do not fit the parameters: the error of Tcl, at the procedure */
    const dgx_tcl_number_t part[3] = {dgx_tcl_number_int(33), dgx_tcl_number_int(1), dgx_tcl_number_int(1)};
    snprintf(want, sizeof want, "%swrong # args: should be \"gate_pick mod variant\"", at_proc("gate_pick", place, sizeof place));
    CHECK(call_with("gate_pick", NULL, part, 1, &r) == DGX_TCL_CALLED_FAILED && told(want));
    CHECK(call_with("gate_pick", NULL, part, 3, &r) == DGX_TCL_CALLED_FAILED && told(want));
    /* an error inside, with its place and the chain of calls */
    CHECK(call_with("fails", NULL, NULL, 0, &r) == DGX_TCL_CALLED_FAILED);
    CHECK(strstr(infos.s, "boom\n    while executing\n\"error boom\"\n    (procedure \"fails\" line 2)\n    invoked from within\n\"fails\"") != NULL);
    snprintf(want, sizeof want, "game.tcl:%d: boom", atoi(at_proc("fails", place, sizeof place) + 9) + 1);
    CHECK(told(want));
    snprintf(want, sizeof want, "%sinvoked \"break\" outside of a loop", at_proc("breaks", place, sizeof place));
    CHECK(call_with("breaks", NULL, NULL, 0, &r) == DGX_TCL_CALLED_FAILED && told(want));
    /* the steps running out */
    CHECK(dgx_tcl_proc_call(&tcl, proc("spin"), NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_SPENT);
    CHECK(strstr(infos.s, "(procedure \"spin\" line 1)\n    invoked from within\n\"spin\"") != NULL);
    CHECK(told("the procedure called from C ran out of its 100 steps before it ended"));
    CHECK(dgx_tcl_proc_call(&tcl, proc("gate_seven"), NULL, NULL, 0, 0, &r) == DGX_TCL_CALLED_SPENT && told("ran out of its 0 steps"));
    /* in a text compiled when it runs the message names the text by its command, uplevel */
    CHECK(dgx_tcl_proc_call(&tcl, proc("up_spin"), NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_SPENT);
    CHECK(strstr(infos.s, "\"while 1 {}\"\n    invoked from within\n\"uplevel 0 $s\"\n    (procedure \"up_spin\" line 1)") != NULL);
    CHECK(told("uplevel:1: the procedure called from C ran out of its 100 steps before it ended"));
    /* it neither pauses nor waits */
    CHECK(call_with("pauses", &things[0], NULL, 0, &r) == DGX_TCL_CALLED_FAILED && told("cannot pause: a procedure called from C runs to its end"));
    CHECK(call_with("waits", NULL, NULL, 0, &r) == DGX_TCL_CALLED_FAILED && told("a procedure called from C cannot wait: it runs to its end"));
    CHECK(call_with("asks", NULL, NULL, 0, &r) == DGX_TCL_CALLED_FAILED && told("a procedure called from C cannot wait: it runs to its end"));
    /* refused: none, one of no module, a float that is no number */
    CHECK(dgx_tcl_proc_call(&tcl, (dgx_tcl_proc_t){0}, NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_FAILED &&
          told("dgx_tcl_proc_call() refused: no such procedure"));
    CHECK(dgx_tcl_proc_call(&tcl, (dgx_tcl_proc_t){(uint32_t)99 << 16}, NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_FAILED &&
          told("no such procedure"));
    const dgx_tcl_number_t nan = dgx_tcl_number_float(0.0f / 0.0f);
    CHECK(call_with("bot_hop_x", NULL, &nan, 1, &r) == DGX_TCL_CALLED_FAILED && told("a float word is no number"));
    /* ending the interpreter from a command of the call is refused, and the call goes on */
    CHECK(gives_int("quits", NULL, NULL, 0, 1) && told("dgx_tcl_deinit() refused: called from the function of a command"));
    CHECK(tcl.lights == 0);
    teardown();
}

/*
 * A procedure defined again by another text: the call runs the one its
 * dgx_tcl_proc_t names, of its module, as a light context does; one of a
 * text of eval has no number, and a word that names it is the error.
 */
static void test_defined_again(void)
{
    dgx_tcl_unit_t       u;
    size_t               size;
    dgxt_compile_error_t err;
    CHECK(setup(&memory, 0));
    dgx_tcl_proc_t old = proc("redef");
    uint8_t       *m   = compile("eval {proc redef {} {return 2}}\nset ::t {proc redef {} {return 3}}\neval $::t\n", &size, &err);
    CHECK(m && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(nerrors == 0);
    dgx_tcl_number_t r;
    CHECK(dgx_tcl_proc_call(&tcl, old, NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_NUMBER && r.i == 1);
    CHECK(dgx_tcl_proc_call(&tcl, dgx_tcl_proc_find(&tcl, &u, "redef", 5), NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_NUMBER && r.i == 2);
    CHECK(call_with("by_name", NULL, NULL, 0, &r) == DGX_TCL_CALLED_FAILED);
    CHECK(told("procedure \"redef\" lies in a text compiled for eval or a console, which no word of a procedure names"));
    teardown();
    dgxt_free(&cmem, m, size);
}

/* a pause that a catch takes is an error there, as anywhere in the call; the record of the call is not written */
static void test_caught_pause(void)
{
    dgx_tcl_number_t r;
    CHECK(setup(&memory, 0));
    CHECK(gives_int("catch0", NULL, NULL, 0, 5) && gives_int("try0", NULL, NULL, 0, 6));
    recorded = NULL;
    CHECK(call_with("record0", NULL, NULL, 0, &r) == DGX_TCL_CALLED_FAILED && told("cannot pause: a procedure called from C runs to its end"));
    CHECK(recorded && recorded->state == DGXT_LIGHT_SYNC && !recorded->module && !recorded->proc && !recorded->pc && !recorded->cells);
    teardown();
}

/* whether the working context of level 0 holds none of the values of an exception, of a catch, of the options of a return */
static bool holds_none(void)
{
    const dgxt_ctx_t *x = tcl.works;
    return x && !x->opt_info.kind && !x->opt_edetail.kind && !x->opt_ropts.kind && !x->ropts.kind && !x->einfo.kind && !x->edetail.kind;
}

/*
 * A call that ended well, and a light context that paused, hold no values
 * of an error a catch took; the variables errorInfo and errorCode keep
 * theirs, as in Tcl.
 */
static void test_lingering(void)
{
    int32_t value;
    CHECK(setup(&memory, 0) && gives_int("caught_err", NULL, NULL, 0, 1) && holds_none());
    size_t used = memory.used;
    CHECK(gives_int("caught_err", NULL, NULL, 0, 1) && holds_none() && memory.used == used);
    CHECK(dgx_tcl_light_enter_proc(&tcl, &things[0].steps.light, proc("caught_light")) == DGX_TCL_OK);
    CHECK(dgx_tcl_light_resume(&tcl, &things[0].steps.light, &things[0], 1000, &value) == DGX_TCL_LIGHT_PAUSED && holds_none());
    CHECK(memory.used == used);
    teardown();
}

/* a command run in place of the procedure with the last step has ended the call, and the light context: nothing ran out */
static void test_last_step(void)
{
    dgx_tcl_number_t r;
    int32_t          value;
    CHECK(setup(&memory, 0));
    CHECK(dgx_tcl_proc_call(&tcl, proc("in_place"), &things[2], NULL, 0, 1, &r) == DGX_TCL_CALLED_NUMBER && r.i == 2);
    CHECK(dgx_tcl_light_enter_proc(&tcl, &things[3].steps.light, proc("in_place")) == DGX_TCL_OK);
    CHECK(dgx_tcl_light_resume(&tcl, &things[3].steps.light, &things[3], 1, &value) == DGX_TCL_LIGHT_ENDED && value == 3);
    CHECK(nerrors == 0);
    teardown();
}

/* ---- One inside another ------------------------------------------------- */

/* calls through C one inside another, up to the depth, which light contexts share */
static void test_depth(void)
{
    const dgx_tcl_number_t zero = dgx_tcl_number_int(0);
    dgx_tcl_number_t       r;
    CHECK(setup(&memory, 3));
    /* levels 0, 1 and 2 are calls; the call of level 3 is refused, and each above gives its result on: -2 */
    CHECK(call_with("nest", NULL, &zero, 1, &r) == DGX_TCL_CALLED_NUMBER && r.i == -2);
    CHECK(told("dgx_tcl_proc_call() refused: too many light contexts and calls from C run one inside another"));
    CHECK(tcl.lights == 0);
    teardown();
    /* a light context resumed from a command of a call takes a level too, which the depth may refuse */
    CHECK(setup(&memory, 1));
    things[0].image = 2;
    things[0].keys  = 6;
    CHECK(dgx_tcl_light_enter_proc(&tcl, &things[0].steps.light, proc("kid_jump")) == DGX_TCL_OK);
    CHECK(gives_int("kid_standing", &things[0], NULL, 0, 1) && sent == DGX_TCL_LIGHT_FAILED);
    CHECK(told("dgx_tcl_light_resume() refused: too many light contexts and calls from C run one inside another"));
    teardown();
}

/* the steps run out inside a body, and the function of its command, cancelled, calls a procedure */
static void test_cancel(void)
{
    int32_t value;
    CHECK(setup(&memory, 0) && dgx_tcl_light_enter_proc(&tcl, &things[0].steps.light, proc("cancelled")) == DGX_TCL_OK);
    cancel_target = proc("gate_pick");
    cancel_status = DGX_TCL_CALLED_FAILED;
    CHECK(dgx_tcl_light_resume(&tcl, &things[0].steps.light, &things[0], 100, &value) == DGX_TCL_LIGHT_SPENT);
    cancel_target = (dgx_tcl_proc_t){0};
    CHECK(cancel_status == DGX_TCL_CALLED_NUMBER && cancel_result.i == 8);
    CHECK(told("the light context ran out of its 100 steps"));
    /* and when the call itself is cancelled */
    dgx_tcl_number_t r;
    cancel_target = proc("gate_pick");
    cancel_status = DGX_TCL_CALLED_FAILED;
    CHECK(dgx_tcl_proc_call(&tcl, proc("cancelled"), NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_SPENT);
    cancel_target = (dgx_tcl_proc_t){0};
    CHECK(cancel_status == DGX_TCL_CALLED_NUMBER && cancel_result.i == 8 && told("the procedure called from C ran out of its 100 steps"));
    CHECK(tcl.lights == 0);
    teardown();
}

/* ---- Memory ------------------------------------------------------------- */

/* a call with numbers for words that ends with a number takes no memory of the heap, once its level has its working stack */
static void test_no_heap(void)
{
    const dgx_tcl_number_t part[2] = {dgx_tcl_number_int(33), dgx_tcl_number_int(1)}, half = dgx_tcl_number_float(0.5f);
    const dgx_tcl_number_t sees[3] = {dgx_tcl_number_int(3), dgx_tcl_number_int(3), dgx_tcl_number_int(4)};
    dgx_tcl_number_t       r;
    CHECK(setup(&memory, 0));
    CHECK(gives_int("gate_pick", NULL, part, 2, 8));
    size_t before = allocations, used = memory.used;
    bool   ok = true;
    for (int i = 0; i < 1000 && ok; i++)
        ok = call_with("gate_pick", NULL, part, 2, &r) == DGX_TCL_CALLED_NUMBER &&
             call_with("bot_hop_x", NULL, &half, 1, &r) == DGX_TCL_CALLED_NUMBER &&
             call_with("guard_mind", &things[1], sees, 3, &r) == DGX_TCL_CALLED_NUMBER &&
             call_with("options_12", NULL, NULL, 0, &r) == DGX_TCL_CALLED_NUMBER;
    CHECK(ok && allocations == before && memory.used == used);
    teardown();
}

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

/* the calls with memory failing at each allocation in turn, the working stack among them: nothing breaks, every byte comes back */
static void test_oom(void)
{
    size_t n = 1;
    for (;; n++) {
        faulty_t               f       = {0, n, false};
        dgx_tcl_memory_t       m       = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        const dgx_tcl_number_t part[2] = {dgx_tcl_number_int(33), dgx_tcl_number_int(1)};
        dgx_tcl_number_t       r;
        int32_t                value;
        if (setup(&m, 0)) {
            call_with("gate_pick", NULL, part, 2, &r);
            call_with("r_defaults", NULL, part, 2, &r);
            call_with("fails", NULL, NULL, 0, &r);
            if (dgx_tcl_light_enter_proc(&tcl, &things[5].steps.light, proc("herb_life")) == DGX_TCL_OK)
                dgx_tcl_light_resume(&tcl, &things[5].steps.light, &things[5], 1000, &value);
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
    module = compile(game_text, &module_size, &err);
    if (!module) fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
    CHECK(module != NULL);
    if (module) {
        test_examples();
        test_results();
        test_owner();
        test_errors();
        test_defined_again();
        test_caught_pause();
        test_lingering();
        test_last_step();
        test_depth();
        test_cancel();
        test_no_heap();
        test_oom();
        dgxt_free(&cmem, module, module_size);
    }
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    free(errors.s);
    free(infos.s);
    CHECK_DONE();
}

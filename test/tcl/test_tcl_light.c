/*
 * test_tcl_light.c
 *
 *  Light contexts: actors of a made-up game, each with the record of its
 *  light context in its own memory, run by the commands of light.tcmd
 *  until a step pauses them. Steps of a loop of tailcalls that never grow
 *  the stack or the heap, a loop foreach that pauses in its body, a record
 *  copied and one dropped while it pauses, jumps a command makes and those
 *  the game sends, an actor that runs another one inside its step, the
 *  limit of that, the errors of each rule, traces of the variables it
 *  writes, and memory that fails.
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

static buf_t out, errors, infos;
static int   nerrors;

/* the output function resumes this actor when it is not -1, which is refused there */
static int                    resume_in_output = -1;
static dgx_tcl_light_status_t resumed_in_output;

static void put_out(void *arg, const char *text, size_t len);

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
    out.n = errors.n = infos.n = 0;
    bput(&out, "", 0);
    bput(&errors, "", 0);
    bput(&infos, "", 0);
    nerrors = 0;
}

/* whether the errors told so far are one that has text in its message, which are then taken */
static bool told(const char *text)
{
    bool found = nerrors == 1 && strstr(errors.s, text);
    if (!found) fprintf(stderr, "    %d errors told: \"%s\", not one with \"%s\"\n", nerrors, errors.s, text);
    errors.n = infos.n = 0;
    errors.s[0] = infos.s[0] = 0;
    nerrors                  = 0;
    return found;
}

/* ---- The game ----------------------------------------------------------- */

#include "light_tcl.h"

/* what pauses an actor for good: hold */
#define HOLD (-1)

typedef struct
{
    DGX_TCL_LIGHT_OF(6) steps;
    int32_t        image, y, dys[16];
    uint32_t       ndys;
    int32_t        signals[4];
    uint32_t       nsignals;
    dgx_tcl_proc_t pending; /* a transition the game sent: goto, or signal after it tells the game, takes it */
} actor_t;

#define ACTORS 4

static actor_t        actors[ACTORS];
static dgx_tcl_t      tcl;
static dgx_tcl_unit_t unit;
static dgxt_tcmd_t    cmds;

/*
 * What the game does when an actor tells it something: 1 runs actor 1 at
 * once, 3 sends the actor a transition to struck, 5 copies actor 0 once, 6
 * puts the actor at the start of walk, which is refused while it runs.
 */
static bool             saved; /* actor 0 is copied into actor 3 */
static dgx_tcl_status_t entered;

static void game_say(actor_t *a, int32_t what)
{
    int32_t value;
    if (what == 1) dgx_tcl_light_resume(&tcl, &actors[1].steps.light, &actors[1], 1000, &value);
    if (what == 3) a->pending = dgx_tcl_proc_find(&tcl, &unit, "struck", 6);
    if (what == 5 && !saved) memcpy(&actors[3].steps, &actors[0].steps, sizeof actors[3].steps), saved = true;
    if (what == 6) entered = dgx_tcl_light_enter_proc(&tcl, &a->steps.light, dgx_tcl_proc_find(&tcl, &unit, "walk", 4));
}

dgx_tcl_status_t act_frame(dgx_tcl_call_t *call, int32_t image, int32_t ms)
{
    actor_t *a = call->owner;
    if (a) a->image = image;
    return dgx_tcl_light_pause(call, ms);
}

dgx_tcl_status_t act_dy(dgx_tcl_call_t *call, int32_t d)
{
    actor_t *a = call->owner;
    if (!a) return dgx_tcl_error(call, DGX_TCL_LIT("no actor"));
    a->y += d;
    if (a->ndys < 16) a->dys[a->ndys++] = d;
    return DGX_TCL_OK;
}

dgx_tcl_status_t act_hold(dgx_tcl_call_t *call)
{
    return dgx_tcl_light_pause(call, HOLD);
}

dgx_tcl_status_t act_goto(dgx_tcl_call_t *call, dgx_tcl_proc_t target)
{
    actor_t *a = call->owner;
    if (a && a->pending.id) {
        target     = a->pending;
        a->pending = (dgx_tcl_proc_t){0};
    }
    return dgx_tcl_jump(call, target);
}

dgx_tcl_status_t act_signal(dgx_tcl_call_t *call, int32_t what)
{
    actor_t *a = call->owner;
    if (a && a->nsignals < 4) a->signals[a->nsignals++] = what;
    game_say(a, what);
    if (a && a->pending.id) {
        dgx_tcl_proc_t p = a->pending;
        a->pending       = (dgx_tcl_proc_t){0};
        return dgx_tcl_jump(call, p);
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t act_who(dgx_tcl_call_t *call)
{
    actor_t *a = call->owner;
    return dgx_tcl_return_int(call, a ? (int32_t)(a - actors) : -1);
}

/* the actor a cancelled run resumes, unless -1, and how that ended */
static int                    cancel_resumes = -1;
static dgx_tcl_light_status_t resumed_in_cancel;

dgx_tcl_status_t act_run(dgx_tcl_call_t *call, dgx_tcl_body_t body)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        int32_t value;
        if (cancel_resumes >= 0)
            resumed_in_cancel = dgx_tcl_light_resume(&tcl, &actors[cancel_resumes].steps.light, &actors[cancel_resumes], 1000, &value);
        return DGX_TCL_OK;
    }
    if (call->entry == 0) return dgx_tcl_run(call, body);
    return call->code;
}

/* the cancelled entries of hang, and the procedure the last one was given */
static int            hang_cancels;
static dgx_tcl_proc_t hang_target;

dgx_tcl_status_t act_hang(dgx_tcl_call_t *call, dgx_tcl_proc_t target, dgx_tcl_body_t body)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        hang_cancels++;
        hang_target = target;
        return DGX_TCL_OK;
    }
    if (call->entry == 0) return dgx_tcl_run(call, body);
    return call->code;
}

dgx_tcl_status_t act_poke(dgx_tcl_call_t *call, int32_t who)
{
    int32_t value;
    if (who < 0 || who >= ACTORS) return dgx_tcl_error(call, DGX_TCL_LIT("no such actor"));
    dgx_tcl_light_status_t st = dgx_tcl_light_resume(&tcl, &actors[who].steps.light, &actors[who], 1000, &value);
    if (st != DGX_TCL_LIGHT_PAUSED) return dgx_tcl_errorf(call, "actor %d did not pause: %d", (int)who, (int)st);
    return dgx_tcl_return_int(call, value);
}

dgx_tcl_status_t act_later(dgx_tcl_call_t *call)
{
    if (call->entry == 0) return dgx_tcl_wait_ms(call, 10);
    return DGX_TCL_OK;
}

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    bput(&out, text, len);
    if (resume_in_output >= 0) {
        int32_t value;
        resumed_in_output = dgx_tcl_light_resume(&tcl, &actors[resume_in_output].steps.light, &actors[resume_in_output], 100, &value);
    }
}

/* the descriptions, read once, for the compiler */
static void read_cmds(void)
{
    static char          text[4096];
    FILE                *f = fopen("light.tcmd", "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "light.tcmd", text, n, &err));
}

/* ---- The scripts -------------------------------------------------------- */

static const char game_text[] =
    /* the life of spikes: a step, and a count that goes round, by tailcall */
    "set ::mod 0\n"
    "proc spike_tick {} {\n"
    "    frame 0 83\n"
    "    if {$::mod == 255} {tailcall spike_tick}\n"
    "    incr ::mod\n"
    "    if {$::mod != 9} {tailcall spike_tick}\n"
    "    set ::mod 0\n"
    "    tailcall spike_tick\n"
    "}\n"
    /* the hop of a robot: a loop that pauses in its body */
    "proc bot_hop {} {\n"
    "    foreach d {-6 -5 -4 -3 -2 -1 1 2 3 4 5 6} {frame 7 35; dy $d}\n"
    "}\n"
    /* a run that goes round three procedures for ever */
    "proc runcyc1 {} {dy 1; frame 1 10; tailcall runcyc2}\n"
    "proc runcyc2 {} {dy 2; frame 2 10; tailcall runcyc3}\n"
    "proc runcyc3 {} {dy 3; frame 3 10; tailcall runcyc1}\n"
    /* transitions: goto, a transition the game sends in its place, one an actor gets from its own signal */
    "proc walk {} {frame 10 5; goto stand}\n"
    "proc stand {} {frame 11 5; hold}\n"
    "proc jumper {} {frame 20 5; signal 3; frame 21 5}\n"
    "proc struck {} {frame 30 5; hold}\n"
    /* an actor that runs actor 1 inside its step */
    "proc hitter {} {frame 40 5; signal 1; frame 41 5}\n"
    /* variables of its own in each light context of the same procedure */
    "proc counter {} {set n 0; while 1 {incr n; frame $n 1}}\n"
    /* what keeps in the cells: a literal word, a literal list, a float, the empty string */
    "proc kept {} {set w hello; set l {a b c}; set f 1.5; set e {}; frame 0 1; return [string length $w][llength $l][expr {int($f * 2)}]$e}\n"
    "proc ends {} {frame 0 1; return 42}\n"
    "proc who_am_i {} {frame [who] 1}\n"
    /* one inside another */
    "proc poke1 {} {frame [poke 1] 1}\n"
    "proc poke2 {} {frame [poke 2] 1}\n"
    "proc poke_self {} {frame [poke 0] 1}\n"
    /* what cannot pause or run */
    "proc deep {} {helper; frame 0 1}\n"
    "proc helper {} {frame 0 1}\n"
    "proc in_body {} {run {frame 0 1}}\n"
    "proc in_words {} {list a [frame 0 1]}\n"
    "proc made {} {set s [string repeat a 3]; frame 0 1}\n"
    "proc linked {} {global g; set g 1; frame 0 1}\n"
    "proc tail_in {} {tailcall frame 0 1}\n"
    "proc waits {} {after 10}\n"
    "proc asks {} {later}\n"
    "proc params {x} {frame 0 1}\n"
    "proc defaults {{x 7} args} {frame $x 1; return [llength $args]}\n"
    "proc big {} {set a 1; set b 2; set c 3; set d 4; set e 5; set f 6; set g 7; frame 0 1}\n"
    "proc to_big {} {frame 0 1; tailcall big}\n"
    "proc jump_big {} {frame 0 1; goto big}\n"
    "proc spin {} {while 1 {}}\n"
    "proc fails {} {frame 0 1; error boom}\n"
    /* jumps in a script that is no light context: as tailcall */
    "proc a1 {} {goto b1; return never}\n"
    "proc a2 {} {catch {goto b1}; return 5}\n"
    "proc a3 {} {run {goto b1}; return never}\n"
    "proc b1 {} {return 7}\n"
    "proc owner {} {return [who]}\n"
    /* a parameter changed after a tailcall gave it a list: the copy kept of the list goes at the pause */
    "proc keeper {x} {set x 5; frame $x 1}\n"
    "proc to_keeper {} {frame 0 1; tailcall keeper [list a b]}\n"
    /* a jump inside catch waits for the procedure to end, which a pause cannot keep */
    "proc catcher {} {catch {goto stand}; frame 0 1}\n"
    /* the same, the jump a call whose result is not used */
    "proc catcher2 {} {catch {goto stand; dy 1}; frame 0 1}\n"
    /* puts, whose output function tries to run an actor */
    "proc talker {} {puts hi; frame 0 1}\n"
    /* a word, an element of a list and the list in the cells, which a spoiled record names wrongly */
    "proc keeps {} {set w hello; foreach x {p q r} {frame 1 1}; return $w$x}\n"
    /* the steps run out in a body, whose command, cancelled, runs another actor */
    "proc runs_long {} {set l [list a b]; run {while 1 {}}}\n"
    /* an actor the game copies in the middle of its step */
    "proc copier {} {frame 1 1; signal 5; frame 2 1}\n"
    /* an actor that would be put at the start of another procedure while it runs */
    "proc restarts {} {frame 1 1; signal 6; frame 2 1}\n"
    /* a procedure whose stack is larger than the working stack, and the ways to it */
    "proc wide {} {frame 0 1; list 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40 "
    "41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59 60}\n"
    "proc to_wide {} {frame 0 1; tailcall wide}\n"
    "proc jump_wide {} {frame 0 1; goto wide}\n"
    /* a command cancelled when its word names a procedure of a text of eval, which has no number */
    "set ::redefine {proc hang_to {} {return 1}}\n"
    "proc hang_to {} {}\n"
    "proc hangs {} {hang hang_to {eval $::redefine; while 1 {}}}\n"
    /* a loop an error left, caught after it: its locals keep what it went over, which no pause needs */
    "proc caught_loop {} {catch {foreach x [list 1 2] {error boom}}; frame 5 1; return ok}\n"
    /* dict for over a dictionary written in it, and over one from a variable */
    "proc dict_lit {} {dict for {k v} {a 1 b 2} {frame $v 1; dy $v}}\n"
    "proc dict_var {} {set d {a 1}; dict for {k v} $d {frame 1 1}}\n"
    /* a list read from a variable that holds a word of the script */
    "proc var_list {} {set l {p q r}; foreach x $l {frame 1 1}}\n"
    /* where the stack of the procedure holds nothing under the words of the command, and where it does */
    "proc first_words {} {set x [frame 3 1]; if {[frame 5 1] eq {}} {frame 6 1}; return <$x>}\n"
    "proc in_finally {} {try {dy 1} finally {frame 1 1}}\n"
    "proc in_lmap {} {lmap x {1 2} {frame $x 1}}\n"
    /* a pause in a call whose result the procedure uses, and in calls whose result it lets go */
    "proc uses {} {set r [frame 1 1]; return [expr {[string length $r] + 40}]}\n"
    "proc lets_go {} {frame 1 1; frame 2 1; return 9}\n"
    /* a command that ran a body first, its frame ending: its result is let go when the call does not use it */
    "proc framed_void {} {run {dy 1}; frame 3 1; return 8}\n"
    /* exceptions under the procedure, where nothing called it */
    "proc ret_break {} {frame 0 1; return -code break}\n"
    "proc tail_goto {} {frame 0 1; tailcall goto walk}\n"
    /* procedures of texts of eval: one with a struct, which stays, and one without, which may go */
    "set ::kept_text {struct spot {x y}; proc in_kept {} {frame 8 1}}\n"
    "set ::gone_text {proc in_gone {} {frame 9 1}}\n"
    "proc to_kept {} {frame 0 1; set p in_kept; goto $p}\n"
    "proc to_gone {} {frame 0 1; set p in_gone; goto $p}\n"
    /* uplevel: a pause in its script, written as it is or a list, in a procedure it calls, and in one whose script it runs a level up */
    "proc up_body {} {uplevel 0 {frame 0 1}}\n"
    "proc up_list {} {uplevel 0 [list frame 0 1]}\n"
    "proc up_called {} {uplevel 0 {helper}}\n"
    "proc up_from {} {uplevel 1 {frame 0 1}}\n"
    "proc up_caller {} {up_from; frame 1 1}\n"
    "proc up_global {} {uplevel #0 {frame 0 1}}\n"
    /* what a script of uplevel leaves in the procedure that pauses after it: a local of its block, and one made by its name */
    "proc up_set {} {uplevel 1 {set n 5}}\n"
    "proc up_kept {} {set n 0; up_set; uplevel #0 {set ::upg 3}; frame $n 1; return [expr {$n + $::upg}]}\n"
    "proc up_fresh {} {uplevel 1 {set fresh 1}}\n"
    "proc up_made {} {up_fresh; frame 0 1}\n"
    /* a jump in a script of uplevel ends the script and the procedure, as return does, and the procedure of its level jumps */
    "proc up_goto {} {uplevel 0 {goto stand}; frame 2 1}\n"
    /* the steps running out in a text compiled when it runs, for uplevel and for eval */
    "proc up_spin {} {set s {while 1 {}}; uplevel 0 $s}\n"
    "proc ev_spin {} {set s {while 1 {}}; eval $s}\n"
    /* traces of global variables a light context writes, one of which pauses */
    "proc tr_note {n1 n2 op} {puts \"$op $n1 [set ::$n1]\"}\n"
    "proc tr_frame {args} {frame 0 1}\n"
    "trace add variable ::noted write tr_note\n"
    "trace add variable ::framed write tr_frame\n"
    "proc writes {} {set ::noted 1; frame 0 1; dy [incr ::noted]; frame 0 1; return $::noted}\n"
    "proc writes_framed {} {set ::framed 1; frame 0 1}\n"
    /* the steps run out in a constructor and in a destructor, each with a variable made by a name known when it runs */
    "oo::class create spinner {constructor {} {set v x; set $v 1; while 1 {}}}\n"
    "oo::class create unwinder {destructor {set v x; set $v 1; while 1 {}}}\n"
    "proc spin_new {} {spinner new}\n"
    "proc spin_gone {} {[unwinder new] destroy}\n";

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

/* an interpreter with the commands, the module of the game loaded and its script run, the actors empty */
static bool setup(dgx_tcl_memory_t *m, uint8_t depth)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 100, .output = put_out, .error = put_error, .light_depth = depth};
    reset();
    memset(actors, 0, sizeof actors);
    for (int i = 0; i < ACTORS; i++)
        dgx_tcl_light_init(&actors[i].steps.light, 6);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK || dgx_tcl_add_commands(&tcl, &act_commands, NULL) != DGX_TCL_OK ||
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

static dgx_tcl_proc_t proc(const char *name)
{
    return dgx_tcl_proc_find(&tcl, &unit, name, strlen(name));
}

/* actor i enters the procedure */
static bool enter(int i, const char *name)
{
    return dgx_tcl_light_enter_proc(&tcl, &actors[i].steps.light, proc(name)) == DGX_TCL_OK;
}

static dgx_tcl_light_status_t resume(int i, int32_t *value)
{
    return dgx_tcl_light_resume(&tcl, &actors[i].steps.light, &actors[i], 1000, value);
}

/* the actor pauses with the value */
static bool pauses(int i, int32_t want)
{
    int32_t                value = 0;
    dgx_tcl_light_status_t st    = resume(i, &value);
    if (st != DGX_TCL_LIGHT_PAUSED || value != want)
        fprintf(stderr, "    actor %d: status %d value %d, not a pause with %d\n", i, st, (int)value, (int)want);
    return st == DGX_TCL_LIGHT_PAUSED && value == want;
}

/* the actor runs procedure name of the module now: its module and its number in the record */
static bool runs(int i, const char *name)
{
    const dgx_tcl_light_t *l = &actors[i].steps.light;
    return proc(name).id == (((uint32_t)l->module + 1u) << 16 | l->proc);
}

/* ---- The record --------------------------------------------------------- */

static void test_size(void)
{
    CHECK(dgx_tcl_light_size(0) == sizeof(dgx_tcl_light_t) && sizeof(dgx_tcl_light_t) == 12);
    CHECK(dgx_tcl_light_size(3) == 28 && DGX_TCL_LIGHT_SIZE(3) == 28);
    CHECK(dgx_tcl_light_size(4) == 32 && sizeof(DGX_TCL_LIGHT_OF(4)) == 32);
    CHECK(dgx_tcl_light_size(255) == DGX_TCL_LIGHT_SIZE(255));
    DGX_TCL_LIGHT_OF(1) one;
    CHECK(dgx_tcl_light_init(&one.light, 1) == DGX_TCL_OK && dgx_tcl_light_init(&one.light, 256) == DGX_TCL_ERROR);
    /* a record at an address not divisible by 4 is refused before anything is written there */
    DGX_TCL_LIGHT_OF(2) two[2];
    memset(two, 0x55, sizeof two);
    CHECK(dgx_tcl_light_init((dgx_tcl_light_t *)(void *)((uint8_t *)two + 2), 1) == DGX_TCL_ERROR && ((uint8_t *)two)[2] == 0x55);
}

/* procedures by name and by number; a procedure with no number in none */
static void test_procs(void)
{
    CHECK(setup(&memory, 0));
    dgx_tcl_proc_t p = proc("spike_tick");
    CHECK(p.id && !proc("nosuch").id);
    CHECK(dgx_tcl_proc_at(&tcl, &unit, p.id & 0xffff).id == p.id && !dgx_tcl_proc_at(&tcl, &unit, 10000).id);
    teardown();
}

/* ---- Steps -------------------------------------------------------------- */

/* the spikes go round by tailcall a hundred thousand steps, in a stack and a heap that do not grow */
static void test_spikes(void)
{
    CHECK(setup(&memory, 0) && enter(0, "spike_tick"));
    CHECK(pauses(0, 83));
    size_t used = memory.used;
    bool   ok   = true;
    for (int i = 0; i < 100000 && ok; i++)
        ok = pauses(0, 83) && memory.used == used && runs(0, "spike_tick");
    CHECK(ok);
    CHECK(nerrors == 0);
    teardown();
}

/* the hop pauses twelve times in its loop, each step with the number of its turn */
static void test_hop(void)
{
    static const int32_t want[] = {-6, -5, -4, -3, -2, -1, 1, 2, 3, 4, 5, 6};
    CHECK(setup(&memory, 0) && enter(0, "bot_hop"));
    for (int i = 0; i < 12; i++)
        CHECK(pauses(0, 35) && actors[0].ndys == (uint32_t)i);
    int32_t value = -100;
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 0);
    CHECK(actors[0].ndys == 12 && !memcmp(actors[0].dys, want, sizeof want) && actors[0].y == 0);
    CHECK(nerrors == 0);
    teardown();
}

/*
 * the loop of the actor of dgx_tcl.h, which keeps its time: run past the end of the hop, it leaves the ended one alone,
 * and the error function hears nothing
 */
static void test_hop_advance(void)
{
    uint32_t due = 0;
    int32_t  ms;
    actor_t *a = &actors[0];
    CHECK(setup(&memory, 0) && enter(0, "bot_hop"));
    for (uint32_t now = 0; now <= 1000; now += 35)
        while (dgx_tcl_light_proc(&a->steps.light).id && (int32_t)(now - due) >= 0 &&
               dgx_tcl_light_resume(&tcl, &a->steps.light, a, 256, &ms) == DGX_TCL_LIGHT_PAUSED)
            due += (uint32_t)ms;
    CHECK(a->ndys == 12 && a->y == 0 && due == 420 && nerrors == 0);
    teardown();
}

/* the run goes round three procedures, the record naming each in turn */
static void test_run(void)
{
    static const char *const names[] = {"runcyc1", "runcyc2", "runcyc3"};
    CHECK(setup(&memory, 0) && enter(0, "runcyc1"));
    for (int i = 0; i < 30; i++)
        CHECK(pauses(0, 10) && actors[0].image == i % 3 + 1 && runs(0, names[i % 3]));
    CHECK(actors[0].y == 60 && nerrors == 0);
    teardown();
}

/* a record copied while it pauses goes on as the one it was copied from, apart from it; one dropped holds nothing */
static void test_copy(void)
{
    CHECK(setup(&memory, 0) && enter(0, "bot_hop"));
    for (int i = 0; i < 4; i++)
        CHECK(pauses(0, 35));
    memcpy(&actors[1].steps, &actors[0].steps, sizeof actors[1].steps);
    actors[1].ndys = 0;
    actors[0].ndys = 0;
    CHECK(pauses(1, 35) && pauses(1, 35) && pauses(0, 35));
    CHECK(actors[1].ndys == 2 && actors[1].dys[0] == -3 && actors[1].dys[1] == -2);
    CHECK(actors[0].ndys == 1 && actors[0].dys[0] == -3);
    /* two light contexts of the same procedure, each with its own variable */
    CHECK(enter(2, "counter") && enter(3, "counter"));
    CHECK(pauses(2, 1) && pauses(2, 1) && pauses(2, 1) && pauses(3, 1));
    CHECK(actors[2].image == 3 && actors[3].image == 1);
    /* dropped while they pause: nothing to let go of */
    size_t used = memory.used;
    memset(actors, 0, sizeof actors);
    CHECK(memory.used == used && nerrors == 0);
    teardown();
}

/* what the cells keep: literal words and lists, floats, the empty string; and the result of the procedure */
static void test_kept(void)
{
    int32_t value = 0;
    CHECK(setup(&memory, 0) && enter(0, "kept") && pauses(0, 1));
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 533);
    CHECK(enter(0, "ends") && pauses(0, 1) && resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 42);
    /* an ended one runs again only from its start */
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_FAILED && told("has ended"));
    /* a procedure whose parameters have default values */
    CHECK(enter(0, "defaults") && pauses(0, 1) && actors[0].image == 7 && resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 0);
    /* a parameter a tailcall gave, changed: the list it was given is let go at the pause */
    CHECK(enter(0, "to_keeper") && pauses(0, 1));
    size_t used = memory.used;
    CHECK(pauses(0, 1) && actors[0].image == 5 && memory.used == used);
    CHECK(nerrors == 0);
    teardown();
}

/* the owner, which the commands of a light context find, and those of a script that is none do not */
static void test_owner(void)
{
    CHECK(setup(&memory, 0) && enter(2, "who_am_i") && pauses(2, 1) && actors[2].image == 2);
    dgx_tcl_unit_t       u;
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m = compile("puts [owner]\n", &size, &err);
    CHECK(m && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(!strcmp(out.s, "-1\n") && nerrors == 0);
    teardown();
    dgxt_free(&cmem, m, size);
}

/* ---- Jumps -------------------------------------------------------------- */

static void test_goto(void)
{
    int32_t value;
    CHECK(setup(&memory, 0) && enter(0, "walk"));
    CHECK(pauses(0, 5) && actors[0].image == 10 && pauses(0, 5) && actors[0].image == 11 && runs(0, "stand"));
    CHECK(pauses(0, HOLD));
    /* a transition the game sent: goto goes there instead */
    CHECK(enter(0, "walk") && pauses(0, 5));
    actors[0].pending = proc("struck");
    CHECK(pauses(0, 5) && actors[0].image == 30 && runs(0, "struck") && pauses(0, HOLD));
    /* the actor tells the game of something, which sends it a transition: it goes there once it has told */
    CHECK(enter(0, "jumper") && pauses(0, 5) && actors[0].image == 20);
    CHECK(pauses(0, 5) && actors[0].image == 30 && runs(0, "struck") && actors[0].nsignals == 1);
    CHECK(pauses(0, HOLD) && resume(0, &value) == DGX_TCL_LIGHT_ENDED);
    CHECK(nerrors == 0);
    teardown();
}

/* a jump in a script that is no light context: tailcall, at once, or when the procedure ends after a catch or a body */
static void test_jump_plain(void)
{
    dgx_tcl_unit_t       u;
    size_t               size;
    dgxt_compile_error_t err;
    CHECK(setup(&memory, 0));
    uint8_t *m = compile("puts [a1]\nputs [a2]\nputs [a3]\nproc top {} {}\ngoto b1\n", &size, &err);
    CHECK(m && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(!strcmp(out.s, "7\n7\n7\n"));
    /* at the global level no procedure ends */
    CHECK(told("cannot jump: no procedure runs the command"));
    teardown();
    dgxt_free(&cmem, m, size);
}

/* a word of a procedure that names none stops the build, with the line */
static void test_misspelt(void)
{
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m = compile("proc walk {} {\n    frame 0 1\n    goto stnad\n}\nproc stand {} {}\n", &size, &err);
    CHECK(!m && err.line == 3 && !strcmp(err.text, "\"stnad\" isn't a procedure"));
    /* a name from a substitution is looked for when it runs */
    CHECK(setup(&memory, 0));
    dgx_tcl_unit_t u;
    m = compile("proc go {t} {goto $t}\nputs [go b1]\ngo stnad\n", &size, &err);
    CHECK(m && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(!strcmp(out.s, "7\n") && told("\"stnad\" isn't a procedure"));
    teardown();
    dgxt_free(&cmem, m, size);
}

/* ---- One inside another ------------------------------------------------- */

/* actor 0 runs actor 1 inside its step, from its signal, and goes on after */
static void test_reentry(void)
{
    CHECK(setup(&memory, 0) && enter(0, "hitter") && enter(1, "walk"));
    CHECK(pauses(0, 5) && actors[0].image == 40);
    CHECK(pauses(0, 5) && actors[0].image == 41 && actors[1].image == 10);
    /* and by a command that gives the value actor 1 paused with */
    CHECK(enter(0, "poke1") && pauses(0, 1) && actors[0].image == 5 && actors[1].image == 11);
    /* from a script that is no light context, whose command goes on after */
    dgx_tcl_unit_t       u;
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m = compile("puts [list [poke 2] [who]]\n", &size, &err);
    CHECK(enter(2, "walk") && m && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(!strcmp(out.s, "5 -1\n") && actors[2].image == 10);
    CHECK(nerrors == 0);
    teardown();
    dgxt_free(&cmem, m, size);
}

/* the depth of light contexts one inside another is limited, and one cannot run itself */
static void test_depth(void)
{
    int32_t value;
    CHECK(setup(&memory, 2) && enter(0, "poke1") && enter(1, "poke2") && enter(2, "walk"));
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_FAILED);
    /* actor 2 is refused, actor 1 fails at its poke, then actor 0 */
    CHECK(nerrors == 3 && strstr(errors.s, "too many light contexts and calls from C run one inside another") && strstr(errors.s, "actor 2 did not pause"));
    reset();
    CHECK(actors[2].steps.light.state == DGXT_LIGHT_START);
    CHECK(enter(0, "poke_self") && resume(0, &value) == DGX_TCL_LIGHT_FAILED);
    CHECK(nerrors == 2 && strstr(errors.s, "the light context runs already"));
    teardown();
}

/* ---- Errors ------------------------------------------------------------- */

/* the actor fails, and the error function is told the message and where */
static bool fails_with(int i, const char *proc_name, dgx_tcl_light_status_t want, const char *text)
{
    int32_t value;
    if (!enter(i, proc_name)) return false;
    dgx_tcl_light_status_t st = resume(i, &value);
    if (st == DGX_TCL_LIGHT_PAUSED) st = resume(i, &value);
    bool ok = st == want && actors[i].steps.light.state == DGXT_LIGHT_ENDED;
    if (!ok) fprintf(stderr, "    %s: status %d\n", proc_name, st);
    return told(text) && ok;
}

static void test_errors(void)
{
    CHECK(setup(&memory, 0));
    CHECK(fails_with(0, "deep", DGX_TCL_LIGHT_FAILED, "game.tcl:29: cannot pause in a procedure another one called"));
    CHECK(fails_with(0, "in_body", DGX_TCL_LIGHT_FAILED, "cannot pause inside a body a command runs"));
    CHECK(fails_with(0, "in_words", DGX_TCL_LIGHT_FAILED, "cannot pause after other words of a command"));
    CHECK(fails_with(0, "made", DGX_TCL_LIGHT_FAILED, "cannot pause: variable \"s\" holds a value made while the script runs"));
    CHECK(fails_with(0, "linked", DGX_TCL_LIGHT_FAILED, "cannot pause: variable \"g\" stands for another variable"));
    CHECK(fails_with(0, "tail_in", DGX_TCL_LIGHT_FAILED, "cannot pause in a command called in place of the procedure"));
    CHECK(fails_with(0, "waits", DGX_TCL_LIGHT_FAILED, "a light context cannot wait: its owner runs it"));
    CHECK(fails_with(0, "asks", DGX_TCL_LIGHT_FAILED, "a light context cannot wait: its owner runs it"));
    CHECK(fails_with(0, "to_big", DGX_TCL_LIGHT_FAILED, "procedure \"big\" has 7 local variables, more than the 6 cells of the light context"));
    CHECK(fails_with(0, "jump_big", DGX_TCL_LIGHT_FAILED, "procedure \"big\" has 7 local variables, more than the 6 cells of the light context"));
    CHECK(fails_with(0, "spin", DGX_TCL_LIGHT_SPENT, "the light context ran out of its 1000 steps before it paused"));
    CHECK(fails_with(0, "catcher", DGX_TCL_LIGHT_FAILED, "cannot pause: a tailcall waits for the procedure to end, which no cell keeps"));
    CHECK(fails_with(0, "catcher2", DGX_TCL_LIGHT_FAILED, "cannot pause: a tailcall waits for the procedure to end, which no cell keeps"));
    /* from the output function an actor is not run */
    CHECK(enter(0, "talker") && enter(1, "walk"));
    resume_in_output = 1;
    CHECK(pauses(0, 1));
    resume_in_output = -1;
    CHECK(resumed_in_output == DGX_TCL_LIGHT_FAILED && told("refused: called from the output or the error function"));
    CHECK(actors[1].steps.light.state == DGXT_LIGHT_START);
    CHECK(fails_with(0, "fails", DGX_TCL_LIGHT_FAILED, "game.tcl:43: boom"));
    /* the chain of calls of an error names the procedure, as Tcl names a command it evaluates */
    CHECK(fails_with(0, "fails", DGX_TCL_LIGHT_FAILED, "boom"));
    /* procedures it does not enter: one that needs words, one too large */
    CHECK(dgx_tcl_light_enter_proc(&tcl, &actors[0].steps.light, proc("params")) == DGX_TCL_ERROR && told("has parameters that need words"));
    CHECK(dgx_tcl_light_enter_proc(&tcl, &actors[0].steps.light, proc("big")) == DGX_TCL_ERROR &&
          told("procedure \"big\" has 7 local variables, more than the 6 cells of the light context"));
    CHECK(dgx_tcl_light_enter_proc(&tcl, &actors[0].steps.light, (dgx_tcl_proc_t){0}) == DGX_TCL_ERROR && told("no such procedure"));
    CHECK(actors[0].steps.light.state == DGXT_LIGHT_ENDED);
    /* a pause in a script that is no light context */
    dgx_tcl_unit_t       u;
    size_t               size;
    dgxt_compile_error_t err;
    uint8_t             *m = compile("frame 0 1\n", &size, &err);
    CHECK(m && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(told("cannot pause: no light context runs the command"));
    teardown();
    dgxt_free(&cmem, m, size);
}

/* the chain of calls an error gives, and the one of steps that ran out */
static void test_chains(void)
{
    CHECK(setup(&memory, 0));
    CHECK(enter(0, "fails") && pauses(0, 1));
    int32_t value;
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_FAILED);
    CHECK(strstr(infos.s, "boom\n    while executing\n\"error boom\"\n    (procedure \"fails\" line 1)\n    invoked from within\n\"fails\"\n") !=
          NULL);
    reset();
    CHECK(enter(0, "spin") && resume(0, &value) == DGX_TCL_LIGHT_SPENT);
    CHECK(strstr(infos.s, "(procedure \"spin\" line 1)\n    invoked from within\n\"spin\"") != NULL);
    teardown();
}

/* the steps run out inside a body, and the function of its command, cancelled, resumes another actor: on a level of its own */
static void test_spent_cancel(void)
{
    int32_t value;
    CHECK(setup(&memory, 0) && enter(0, "runs_long") && enter(1, "walk"));
    cancel_resumes = 1;
    CHECK(dgx_tcl_light_resume(&tcl, &actors[0].steps.light, &actors[0], 100, &value) == DGX_TCL_LIGHT_SPENT);
    cancel_resumes = -1;
    CHECK(resumed_in_cancel == DGX_TCL_LIGHT_PAUSED && actors[1].image == 10 && tcl.lights == 0);
    CHECK(strstr(infos.s, "(procedure \"runs_long\" line 1)\n    invoked from within\n\"runs_long\"") != NULL);
    CHECK(told("the light context ran out of its 100 steps before it paused"));
    CHECK(pauses(1, 5) && actors[1].image == 11);
    teardown();
}

/* the steps run out in a constructor and in a destructor: the object goes with the frame, with all its records */
static void test_spent_object(void)
{
    int32_t value;
    CHECK(setup(&memory, 0));
    CHECK(enter(0, "spin_new") && resume(0, &value) == DGX_TCL_LIGHT_SPENT && told("ran out of its 1000 steps"));
    CHECK(enter(0, "spin_gone") && resume(0, &value) == DGX_TCL_LIGHT_SPENT && told("ran out of its 1000 steps"));
    teardown();
}

/* a record copied while it runs is the light context at its last pause, which goes on apart */
static void test_copy_running(void)
{
    saved = false;
    CHECK(setup(&memory, 0) && enter(0, "copier") && pauses(0, 1) && actors[0].image == 1);
    CHECK(pauses(0, 1) && actors[0].image == 2 && saved);
    CHECK(actors[3].steps.light.state == DGXT_LIGHT_PAUSED_VOID && runs(3, "copier"));
    CHECK(pauses(3, 1) && actors[3].image == 2 && actors[3].nsignals == 1);
    CHECK(nerrors == 0);
    teardown();
}

/* a light context that runs is not put at the start of a procedure: the record is left as it was, and goes on */
static void test_enter_running(void)
{
    CHECK(setup(&memory, 0) && enter(0, "restarts") && pauses(0, 1));
    entered = DGX_TCL_OK;
    CHECK(pauses(0, 1) && actors[0].image == 2 && entered == DGX_TCL_ERROR && runs(0, "restarts"));
    CHECK(told("dgx_tcl_light_enter_proc() refused: the light context runs"));
    teardown();
}

/* a procedure whose stack the working stack cannot hold is refused at the start, and is an error at the calls that would run it */
static void test_wide(void)
{
    CHECK(setup(&memory, 0));
    CHECK(dgx_tcl_light_enter_proc(&tcl, &actors[0].steps.light, proc("wide")) == DGX_TCL_ERROR &&
          told("dgx_tcl_light_enter_proc() refused: procedure \"wide\" needs 67 cells of the working stack, more than the 64 light contexts have"));
    CHECK(fails_with(0, "to_wide", DGX_TCL_LIGHT_FAILED,
                     "procedure \"wide\" needs 67 cells of the working stack, more than the 64 light contexts have"));
    CHECK(fails_with(0, "jump_wide", DGX_TCL_LIGHT_FAILED,
                     "procedure \"wide\" needs 67 cells of the working stack, more than the 64 light contexts have"));
    teardown();
}

/* the entry that cancels a command reaches its function, though its word of the kind proc names no procedure with a number by then */
static void test_cancel_proc(void)
{
    int32_t value;
    hang_cancels = 0;
    hang_target  = (dgx_tcl_proc_t){1};
    CHECK(setup(&memory, 0) && enter(0, "hangs"));
    CHECK(dgx_tcl_light_resume(&tcl, &actors[0].steps.light, &actors[0], 200, &value) == DGX_TCL_LIGHT_SPENT && told("ran out of its 200 steps"));
    CHECK(hang_cancels == 1 && !hang_target.id);
    teardown();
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

/* the actor fails with an error at the line of its procedure */
static bool fails_at(int i, const char *proc_name, const char *text)
{
    char place[64], want[256];
    snprintf(want, sizeof want, "%s%s", at_proc(proc_name, place, sizeof place), text);
    return fails_with(i, proc_name, DGX_TCL_LIGHT_FAILED, want);
}

/* loops that pause in a procedure, and those that cannot */
static void test_loops(void)
{
    int32_t value;
    CHECK(setup(&memory, 0));
    CHECK(enter(0, "caught_loop") && pauses(0, 1) && actors[0].image == 5 && resume(0, &value) == DGX_TCL_LIGHT_ENDED);
    CHECK(enter(0, "dict_lit") && pauses(0, 1) && actors[0].image == 1 && pauses(0, 1) && actors[0].image == 2);
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && actors[0].y == 3);
    CHECK(fails_with(0, "dict_var", DGX_TCL_LIGHT_FAILED,
                     "cannot pause: dict for goes over the keys and values of a dictionary, made while the script runs, which no cell keeps"));
    CHECK(fails_with(
        0, "var_list", DGX_TCL_LIGHT_FAILED,
        "cannot pause: variable \"l\" holds a list made while the script runs, which no cell keeps: one read from a variable is made too"));
    CHECK(nerrors == 0);
    teardown();
}

/* a command pauses where the stack holds nothing under its words, in the first word of another command too, which then gets the empty string */
static void test_where(void)
{
    int32_t value;
    CHECK(setup(&memory, 0) && enter(0, "first_words"));
    CHECK(pauses(0, 1) && actors[0].image == 3 && pauses(0, 1) && actors[0].image == 5 && pauses(0, 1) && actors[0].image == 6);
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && nerrors == 0);
    CHECK(fails_with(0, "in_finally", DGX_TCL_LIGHT_FAILED,
                     "cannot pause in try after its body, which keeps the outcome of the body on the stack for finally"));
    CHECK(fails_with(0, "in_lmap", DGX_TCL_LIGHT_FAILED, "cannot pause in the body of lmap, which keeps the list it makes on the stack"));
    CHECK(fails_with(0, "in_words", DGX_TCL_LIGHT_FAILED, "cannot pause after other words of a command, which wait on the stack"));
    /* an exception that leaves the procedure, or a command run in its place, is an error at the procedure */
    CHECK(fails_at(0, "ret_break", "invoked \"break\" outside of a loop"));
    CHECK(fails_at(0, "tail_goto", "cannot jump: no procedure runs the command"));
    teardown();
}

/*
 * A text of eval that defines a struct stays as long as the interpreter, and
 * gets the next number of a module, so its procedures may run in light
 * contexts; one without has no number, nor its procedures.
 */
static void test_numbers(void)
{
    dgx_tcl_unit_t       u, next;
    size_t               size, nsize;
    dgxt_compile_error_t err;
    CHECK(setup(&memory, 0));
    uint8_t *m = compile("eval $::kept_text\neval $::gone_text\n", &size, &err);
    CHECK(m && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u, 0) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(nerrors == 0 && enter(0, "to_kept") && pauses(0, 1) && pauses(0, 1) && actors[0].image == 8);
    CHECK(fails_with(0, "to_gone", DGX_TCL_LIGHT_FAILED, "procedure \"in_gone\" lies in a text compiled for eval or a console"));
    /* the game is module 0, the script 1, the text with the struct 2: the next module loaded is 3 */
    uint8_t *n = compile("proc loaded_next {} {}\n", &nsize, &err);
    CHECK(n && dgx_tcl_load(&tcl, n, nsize, &next) == DGX_TCL_OK && dgx_tcl_proc_find(&tcl, &next, "loaded_next", 11).id >> 16 == 4);
    teardown();
    dgxt_free(&cmem, m, size);
    dgxt_free(&cmem, n, nsize);
}

/* the table of the modules by their numbers grows to the last number, 65534, and gives all its memory back */
static void test_many_numbers(void)
{
    dgx_tcl_memory_t       heap   = DGX_TCL_MEMORY_HEAP(0);
    const dgx_tcl_config_t config = {.memory = &heap, .stack_cells = 100, .error = put_error};
    dgx_tcl_unit_t         u;
    size_t                 size;
    dgxt_compile_error_t   err;
    uint8_t               *m = compile("proc one {} {}\n", &size, &err);
    uint32_t               n = 0;
    CHECK(m && dgx_tcl_init(&tcl, &config) == DGX_TCL_OK);
    while (m && n < 65540 && dgx_tcl_load(&tcl, m, size, &u) == DGX_TCL_OK)
        n++;
    /* past the last number a module loads with none, as a text of eval does */
    CHECK(n == 65540 && dgx_tcl_proc_find(&tcl, &u, "one", 3).id == 0 && tcl.numbered == 65535);
    dgx_tcl_deinit(&tcl);
    CHECK(heap.used == 0);
    if (m) dgxt_free(&cmem, m, size);
}

/* ---- Records spoiled ---------------------------------------------------- */

/* actor 1 gets a copy of actor 0, spoiled by change, and is refused as spoiled, ended, without breaking anything */
static bool refused(void (*change)(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds))
{
    int32_t value;
    memcpy(&actors[1].steps, &actors[0].steps, sizeof actors[1].steps);
    dgx_tcl_light_t *l = &actors[1].steps.light;
    change(l, dgxt_light_cells(l), dgxt_light_kinds(l));
    bool ok = resume(1, &value) == DGX_TCL_LIGHT_FAILED && l->state == DGXT_LIGHT_ENDED;
    return told("the light context is spoiled") && ok;
}

/* the other form of the call the record paused in: one whose result is used, or one that lets it go */
static void form_swapped(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)cells, (void)kinds;
    l->state = l->state == DGXT_LIGHT_PAUSED ? DGXT_LIGHT_PAUSED_VOID : DGXT_LIGHT_PAUSED;
}

/* the cells of procedure keeps: w, the list and the count of its loop, x */
static void start_paused(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)cells, (void)kinds;
    l->state = DGXT_LIGHT_START;
}

static void str_at_header(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)l, (void)kinds;
    cells[0] = 0;
}

static void str_inside(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)l, (void)kinds;
    cells[3] += 4;
}

static void list_at_str(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)l;
    kinds[1] = DGXT_LCELL_ULIST;
    cells[1] = cells[0];
}

static void str_at_list(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)l;
    kinds[0] = DGXT_LCELL_USTR;
    cells[0] = cells[1];
}

static void list_at_header(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)l;
    kinds[1] = DGXT_LCELL_ULIST;
    cells[1] = 0;
}

static void pc_inside(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)cells, (void)kinds;
    l->pc--;
}

static void pc_start(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)cells, (void)kinds;
    l->pc = 0;
}

/*
 * A record whose place to go on at, or whose cell of a string or a list,
 * is one no pause writes: refused as spoiled, never run; the record it was
 * copied from goes on.
 */
static void test_spoiled(void)
{
    int32_t value;
    CHECK(setup(&memory, 0) && enter(0, "keeps") && pauses(0, 1));
    CHECK(actors[0].steps.light.state == DGXT_LIGHT_PAUSED_VOID);
    const uint8_t *kinds = dgxt_light_kinds(&actors[0].steps.light);
    CHECK(kinds[0] == DGXT_LCELL_USTR && kinds[1] == DGXT_LCELL_ULIST && kinds[2] == DGXT_LCELL_INT && kinds[3] == DGXT_LCELL_USTR);
    CHECK(refused(start_paused));
    CHECK(refused(str_at_header));
    CHECK(refused(str_inside));
    CHECK(refused(list_at_str));
    CHECK(refused(str_at_list));
    CHECK(refused(list_at_header));
    CHECK(refused(pc_inside));
    CHECK(refused(pc_start));
    CHECK(pauses(0, 1) && pauses(0, 1) && resume(0, &value) == DGX_TCL_LIGHT_ENDED && nerrors == 0);
    teardown();
}

/* ---- Records read back -------------------------------------------------- */

/* the record of actor i, read back as it is, checked with the cells of its storage */
static dgx_tcl_status_t check_actor(int i)
{
    return dgx_tcl_light_check(&tcl, &actors[i].steps.light, 6);
}

/* actor 1 gets a copy of actor 0, spoiled by change, which the check refuses for why; actor 0 is left as it was */
static bool check_refuses(void (*change)(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds), const char *why)
{
    memcpy(&actors[1].steps, &actors[0].steps, sizeof actors[1].steps);
    dgx_tcl_light_t *l = &actors[1].steps.light;
    change(l, dgxt_light_cells(l), dgxt_light_kinds(l));
    bool ok = check_actor(1) == DGX_TCL_ERROR;
    return told(why) && ok;
}

/* the place right after the n-th call of a command in C in procedure name, counting from 0 */
static uint32_t after_call_number(const char *name, int n)
{
    const dgxt_unit_t  *u    = &unit.module->unit;
    uint32_t            p    = proc(name).id & 0xffffu;
    const dgxt_block_t *b    = dgxt_unit_proc(u, p);
    const uint8_t      *code = dgxt_unit_code(u, u->procs[p]);
    dgxt_insn_t         in;
    for (uint32_t pc = 0; pc < b->size && dgxt_insn_decode(code, b->size, pc, &in); pc += in.len)
        if ((in.op == DGXT_I_INVOKE_C || in.op == DGXT_I_INVOKE_C8 || in.op == DGXT_I_INVOKE_C_K || in.op == DGXT_I_INVOKE_C_K8) && n-- == 0)
            return pc + in.len;
    return 0;
}

/* the record of actor 0 moved to procedure name, paused right after its n-th call of a command in C */
static void paused_at(const char *name, int n)
{
    dgx_tcl_light_t *l = &actors[0].steps.light;
    l->proc            = (uint16_t)(proc(name).id & 0xffffu);
    l->pc              = (uint16_t)after_call_number(name, n);
    l->state           = DGXT_LIGHT_PAUSED;
}

static void cells_five(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)cells, (void)kinds;
    l->cells = 5;
}

static void state_spoiled(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)cells, (void)kinds;
    l->state = 9;
}

static void module_gone(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)cells, (void)kinds;
    l->module = 7;
}

static void kind_spoiled(dgx_tcl_light_t *l, uint32_t *cells, uint8_t *kinds)
{
    (void)l, (void)cells;
    kinds[2] = 77;
}

/*
 * Records a pause wrote pass the check, wherever the pause was: between
 * commands, in the body of a loop, in the first word of a command, in the
 * body of try, at the start of a procedure, ended. Those no pause writes
 * fail it, each told why: the places where words of a command, the outcome
 * of the body of try or the list of lmap lie on the stack under the call,
 * which the cheap checks of a run let through, and the spoils those catch
 * too.
 */
static void test_check(void)
{
    int32_t value;
    CHECK(setup(&memory, 0));
    CHECK(check_actor(0) == DGX_TCL_OK);
    CHECK(enter(0, "first_words") && check_actor(0) == DGX_TCL_OK);
    CHECK(pauses(0, 1) && check_actor(0) == DGX_TCL_OK && pauses(0, 1) && check_actor(0) == DGX_TCL_OK && pauses(0, 1));
    CHECK(check_actor(0) == DGX_TCL_OK && resume(0, &value) == DGX_TCL_LIGHT_ENDED && check_actor(0) == DGX_TCL_OK);
    CHECK(enter(0, "bot_hop") && pauses(0, 35) && check_actor(0) == DGX_TCL_OK && pauses(0, 35) && check_actor(0) == DGX_TCL_OK);
    CHECK(enter(0, "dict_lit") && pauses(0, 1) && check_actor(0) == DGX_TCL_OK);
    CHECK(enter(0, "keeps") && pauses(0, 1) && check_actor(0) == DGX_TCL_OK && nerrors == 0);

    CHECK(check_refuses(cells_five, "its cells are not those of its storage"));
    CHECK(check_refuses(state_spoiled, "it is in no state a light context has"));
    CHECK(check_refuses(module_gone, "its procedure is in no module loaded"));
    CHECK(check_refuses(str_at_header, "a cell holds what no pause writes"));
    CHECK(check_refuses(str_inside, "a cell holds what no pause writes"));
    CHECK(check_refuses(list_at_str, "a cell holds what no pause writes"));
    CHECK(check_refuses(list_at_header, "a cell holds what no pause writes"));
    CHECK(check_refuses(kind_spoiled, "a cell holds what no pause writes"));
    CHECK(check_refuses(start_paused, "at the start of its procedure, it goes on at another place"));
    CHECK(check_refuses(pc_inside, "it goes on at a place no pause leaves"));
    CHECK(check_refuses(pc_start, "it goes on at a place no pause leaves"));
    CHECK(dgx_tcl_light_check(&tcl, &actors[0].steps.light, 5) == DGX_TCL_ERROR && told("its cells are not those of its storage"));

    /* right after a call, which the cheap checks let through, but with something under the words of the call */
    paused_at("in_words", 0);
    CHECK(actors[0].steps.light.pc != 0 && check_actor(0) == DGX_TCL_ERROR && told("it goes on at a place no pause leaves"));
    paused_at("in_finally", 1);
    CHECK(actors[0].steps.light.pc != 0 && check_actor(0) == DGX_TCL_ERROR && told("it goes on at a place no pause leaves"));
    paused_at("in_lmap", 0);
    CHECK(actors[0].steps.light.pc != 0 && check_actor(0) == DGX_TCL_ERROR && told("it goes on at a place no pause leaves"));
    /* in the body of try, where a pause stops */
    paused_at("in_finally", 0);
    CHECK(check_actor(0) == DGX_TCL_OK && nerrors == 0);
    teardown();
}

/*
 * A pause in a call whose result the procedure uses goes on with the empty
 * result on the stack; one in a call that lets its result go, with
 * nothing, so that the next pause finds nothing under the words of its
 * call. A record that tells the other form of the call is spoiled.
 */
static void test_void_pause(void)
{
    int32_t value = 0;
    CHECK(setup(&memory, 0) && enter(0, "uses") && pauses(0, 1) && actors[0].steps.light.state == DGXT_LIGHT_PAUSED);
    CHECK(check_actor(0) == DGX_TCL_OK && resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 40);
    CHECK(enter(0, "lets_go") && pauses(0, 1) && actors[0].steps.light.state == DGXT_LIGHT_PAUSED_VOID && check_actor(0) == DGX_TCL_OK);
    CHECK(pauses(0, 1) && actors[0].steps.light.state == DGXT_LIGHT_PAUSED_VOID && check_actor(0) == DGX_TCL_OK);
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 9 && nerrors == 0);
    /* the frame of a command that ran a body ends without leaving its result under the words of the next call */
    CHECK(enter(0, "framed_void") && pauses(0, 1) && resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 8 && nerrors == 0);
    CHECK(enter(0, "lets_go") && pauses(0, 1));
    CHECK(check_refuses(form_swapped, "it goes on at a place no pause leaves") && refused(form_swapped));
    CHECK(enter(0, "uses") && pauses(0, 1));
    CHECK(check_refuses(form_swapped, "it goes on at a place no pause leaves") && refused(form_swapped));
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 40);
    teardown();
}

/*
 * Every place of every procedure of the game, in a record otherwise one
 * dgx_tcl_light_enter_proc() wrote: a record the check passes runs from that
 * place without breaking anything, and the places where the procedures
 * pause pass it.
 */
static void test_check_places(void)
{
    int32_t  value;
    uint32_t passed = 0;
    CHECK(setup(&memory, 0));
    const dgxt_unit_t *u = &unit.module->unit;
    for (uint32_t p = 0; p < u->head->nprocs; p++) {
        for (uint32_t pc = 1; pc < dgxt_unit_proc(u, p)->size; pc++) {
            dgx_tcl_light_t *l = &actors[0].steps.light;
            if (dgx_tcl_light_enter_proc(&tcl, l, dgx_tcl_proc_at(&tcl, &unit, p)) != DGX_TCL_OK) break;
            for (int form = 0; form < 2; form++) {
                if (dgx_tcl_light_enter_proc(&tcl, l, dgx_tcl_proc_at(&tcl, &unit, p)) != DGX_TCL_OK) break;
                l->pc    = (uint16_t)pc;
                l->state = form ? DGXT_LIGHT_PAUSED_VOID : DGXT_LIGHT_PAUSED;
                if (check_actor(0) == DGX_TCL_OK) {
                    passed += form ? 0x10000u : 1u;
                    dgx_tcl_light_resume(&tcl, l, &actors[0], 200, &value);
                }
                reset();
            }
        }
        reset();
    }
    /* the three pauses of first_words among them, and those of the calls whose result is not used */
    CHECK((passed & 0xffffu) > 3 && passed >> 16 > 3);
    teardown();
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
 * The steps of actors with memory failing at each allocation in turn, the
 * working context among them: whatever fails, nothing breaks, and every
 * byte comes back when the interpreter ends.
 */
static void test_oom(void)
{
    size_t n = 1;
    for (;; n++) {
        faulty_t         f = {0, n, false};
        dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        int32_t          value;
        if (setup(&m, 0) && enter(0, "hitter") && enter(1, "bot_hop")) {
            for (int i = 0; i < 6; i++)
                resume(0, &value), resume(1, &value);
            enter(2, "made");
            resume(2, &value);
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
    /* the working context that finds no memory: the actor is refused, and runs once there is some */
    static uint8_t   room[64 * 1024] __attribute__((aligned(8)));
    dgx_tcl_block_t *b = dgx_tcl_block_init(room, sizeof room);
    dgx_tcl_memory_t m = DGX_TCL_MEMORY_BLOCK(b, 0);
    int32_t          value;
    CHECK(setup(&m, 0) && enter(0, "walk"));
    m.limit = m.used + 64;
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_FAILED && told("out of memory") && actors[0].steps.light.state == DGXT_LIGHT_START);
    m.limit = 0;
    CHECK(pauses(0, 5));
    /* the check of a paused record that finds no memory for its walk of the code: refused, and passes once there is some */
    m.limit                 = m.used + 4;
    dgx_tcl_status_t status = check_actor(0);
    /* with pages, the piece may come from a page taken already, which the limit does not stop */
    CHECK(status == DGX_TCL_ERROR ? told("out of memory") : DGXT_PAGES && nerrors == 0);
    m.limit = 0;
    CHECK(check_actor(0) == DGX_TCL_OK && nerrors == 0);
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/*
 * uplevel in a light context: its script is a body a command runs, so a
 * pause there, or in a procedure it calls, is refused as any pause that is
 * not one of the procedure at the bottom; what it leaves in that procedure
 * is kept or refused at the next pause of the procedure as its own would be.
 */
static void test_uplevel(void)
{
    int32_t value = 0;
    CHECK(setup(&memory, 0));
    CHECK(fails_with(0, "up_body", DGX_TCL_LIGHT_FAILED, "cannot pause inside a body a command runs"));
    CHECK(fails_with(0, "up_list", DGX_TCL_LIGHT_FAILED, "cannot pause inside a body a command runs"));
    CHECK(fails_with(0, "up_called", DGX_TCL_LIGHT_FAILED, "cannot pause in a procedure another one called"));
    CHECK(fails_with(0, "up_caller", DGX_TCL_LIGHT_FAILED, "cannot pause inside a body a command runs"));
    CHECK(fails_with(0, "up_global", DGX_TCL_LIGHT_FAILED, "cannot pause inside a body a command runs"));
    /* the record of one refused is ended, and takes no frame of a script of uplevel with it */
    CHECK(actors[0].steps.light.state == DGXT_LIGHT_ENDED && dgx_tcl_light_check(&tcl, &actors[0].steps.light, 6) == DGX_TCL_OK);
    /* a local the script set by its name is one of the cells; the record it pauses with is one the check passes */
    CHECK(enter(0, "up_kept") && pauses(0, 1) && actors[0].image == 5);
    CHECK(dgx_tcl_light_check(&tcl, &actors[0].steps.light, 6) == DGX_TCL_OK);
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 8);
    CHECK(fails_with(0, "up_made", DGX_TCL_LIGHT_FAILED, "cannot pause: variable \"fresh\" was made while the script runs, which no cell keeps"));
    CHECK(enter(0, "up_goto") && pauses(0, 5) && actors[0].image == 11 && runs(0, "stand"));
    CHECK(nerrors == 0);
    /* the steps run out in a text compiled when it runs: the message names the text by its command, at its line */
    CHECK(fails_with(0, "up_spin", DGX_TCL_LIGHT_SPENT, "uplevel:1: the light context ran out of its 1000 steps before it paused"));
    CHECK(fails_with(0, "ev_spin", DGX_TCL_LIGHT_SPENT, "eval:1: the light context ran out of its 1000 steps before it paused"));
    teardown();
}

/* the traces of a global variable a light context writes run in its working context, after the command; a pause in one is an error */
static void test_traces(void)
{
    int32_t value = 0;
    CHECK(setup(&memory, 0));
    CHECK(enter(0, "writes") && pauses(0, 1) && !strcmp(out.s, "write ::noted 1\n"));
    CHECK(pauses(0, 1) && actors[0].y == 2 && !strcmp(out.s, "write ::noted 1\nwrite ::noted 2\n"));
    CHECK(resume(0, &value) == DGX_TCL_LIGHT_ENDED && value == 2 && nerrors == 0);
    CHECK(fails_with(0, "writes_framed", DGX_TCL_LIGHT_FAILED, "can't set \"::framed\": cannot pause in a procedure another one called"));
    teardown();
}

int main(void)
{
    dgxt_compile_error_t err;
    read_cmds();
    module = compile(game_text, &module_size, &err);
    if (!module) fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
    CHECK(module != NULL);
    if (module) {
        test_size();
        test_procs();
        test_spikes();
        test_hop();
        test_hop_advance();
        test_run();
        test_copy();
        test_kept();
        test_owner();
        test_goto();
        test_jump_plain();
        test_misspelt();
        test_reentry();
        test_depth();
        test_errors();
        test_chains();
        test_spent_cancel();
        test_spent_object();
        test_copy_running();
        test_enter_running();
        test_wide();
        test_cancel_proc();
        test_loops();
        test_where();
        test_numbers();
        test_many_numbers();
        test_spoiled();
        test_check();
        test_void_pause();
        test_check_places();
        test_uplevel();
        test_traces();
        test_oom();
        dgxt_free(&cmem, module, module_size);
    }
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    free(out.s);
    free(errors.s);
    free(infos.s);
    CHECK_DONE();
}

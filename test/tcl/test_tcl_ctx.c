/*
 * test_tcl_ctx.c
 *
 *  Contexts with made-up time: pauses of after and after next, a clock
 *  that passes through 0, scripts of after and their cancelling, steps
 *  shared among scripts, events waited for and handlers of events whose
 *  bursts are kept as one, commands in C called again after what they
 *  asked for and told when their context ends, uptime and the seed of
 *  rand(), the queue of events, and memory that fails at each allocation
 *  and always comes back.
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

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    bput(&out, text, len);
}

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

/* whether the output so far is text, which is then taken */
static bool said(const char *text)
{
    bool same = !strcmp(out.s, text);
    if (!same) fprintf(stderr, "    output \"%s\", not \"%s\"\n", out.s, text);
    out.n    = 0;
    out.s[0] = 0;
    return same;
}

/* ---- The made-up clock -------------------------------------------------- */

static uint32_t now_ms;
static int64_t  clock_base;

static int64_t uptime(void)
{
    return clock_base + (int64_t)now_ms * 1000;
}

/* ---- Commands in C ------------------------------------------------------ */

/* the commands of ctx.tcmd, which the compiler reads too */
#include "ctx_tcl.h"

static dgxt_tcmd_t cmds;

/* waitev event ?timeout?: the value of the event, or "expired" */
dgx_tcl_status_t ctx_waitev(dgx_tcl_call_t *call, int32_t event, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->entry == 0) return dgx_tcl_wait_event(call, (uint32_t)event, timeout);
    if (call->expired) return dgx_tcl_return_str(call, DGX_TCL_LIT("expired"));
    return dgx_tcl_return_int(call, call->value);
}

/* onev event callback: the handler of an event */
dgx_tcl_status_t ctx_onev(dgx_tcl_call_t *call, int32_t event, dgx_tcl_callback_t handler)
{
    return dgx_tcl_on_event(call, (uint32_t)event, handler);
}

/* onvalue event value: the same, the value given as it is, which may be no list */
dgx_tcl_status_t ctx_onvalue(dgx_tcl_call_t *call, int32_t event, dgx_tcl_value_t handler)
{
    return dgx_tcl_on_event(call, (uint32_t)event, dgx_tcl_word_callback(&handler));
}

/*
 * entries: called again at its next turn, then after 10 ms, keeping a piece
 * of memory of the interpreter as its state; gives the entries it saw.
 */
static uint32_t seen[8], nseen;

dgx_tcl_status_t ctx_entries(dgx_tcl_call_t *call, dgx_tcl_list_t args)
{
    dgxt_mem_t *m = call->tcl->config.memory;
    (void)args;
    if (nseen < 8) seen[nseen++] = call->entry;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        if (call->state) dgxt_free(m, (void *)call->state, 16);
        return DGX_TCL_OK;
    }
    if (call->entry == 0) {
        void *p = dgxt_alloc(m, 16);
        if (!p) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
        memset(p, 0x5a, 16);
        call->state = (uintptr_t)p;
        return dgx_tcl_yield(call);
    }
    if (((uint8_t *)call->state)[15] != 0x5a) return dgx_tcl_error(call, DGX_TCL_LIT("state lost"));
    if (call->entry == 1) return dgx_tcl_wait_ms(call, 10);
    dgxt_free(m, (void *)call->state, 16);
    return dgx_tcl_return_int(call, (int32_t)call->entry);
}

/* hold: waits for event 99 for ever, holding memory, which it lets go when its context ends */
static int cancelled;

dgx_tcl_status_t ctx_hold(dgx_tcl_call_t *call)
{
    dgxt_mem_t *m = call->tcl->config.memory;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        cancelled++;
        dgxt_free(m, (void *)call->state, 24);
        return DGX_TCL_OK;
    }
    if (call->entry == 0) {
        void *p = dgxt_alloc(m, 24);
        if (!p) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
        call->state = (uintptr_t)p;
        return dgx_tcl_wait_event(call, 99, -1);
    }
    dgxt_free(m, (void *)call->state, 24);
    return DGX_TCL_OK;
}

/* busy ms: the made-up clock goes on by ms milliseconds, as while a command works so long */
dgx_tcl_status_t ctx_busy(dgx_tcl_call_t *call, int32_t ms)
{
    (void)call;
    now_ms += (uint32_t)ms;
    return DGX_TCL_OK;
}

/* late: an error on its second entry, 5 ms later */
dgx_tcl_status_t ctx_late(dgx_tcl_call_t *call)
{
    if (call->entry == 0) return dgx_tcl_wait_ms(call, 5);
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    return dgx_tcl_error(call, DGX_TCL_LIT("failed late"));
}

/* the descriptions, read once, for the compiler */
static void read_cmds(void)
{
    static char          text[4096];
    FILE                *f = fopen("ctx.tcmd", "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "ctx.tcmd", text, n, &err));
}

/* ---- Interpreters ------------------------------------------------------- */

/* compiling with no descriptions: a script the compiler does not check against them, for the checks of the executor */
static bool plain;

static uint8_t *compile(const char *text, size_t *size)
{
    const dgxt_compile_opts_t opts = {.cmds = plain ? NULL : &cmds, .source = true};
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, size, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return NULL;
    }
    return module;
}

/* an interpreter with the commands in C, from time 0 on */
static bool setup(dgx_tcl_t *tcl, dgx_tcl_memory_t *m, dgx_tcl_queue_t *queue)
{
    const dgx_tcl_config_t config = {.memory = m, .queue = queue, .stack_cells = 100, .uptime_us = uptime, .output = put_out, .error = put_error};
    reset();
    now_ms = 0;
    dgx_tcl_init(tcl, &config);
    return dgx_tcl_add_commands(tcl, &ctx_commands, NULL) == DGX_TCL_OK;
}

/* a module started in the interpreter; its bytes in *module, for the caller to free */
static bool run(dgx_tcl_t *tcl, const char *text, uint8_t **module, size_t *size)
{
    dgx_tcl_unit_t unit;
    *module = compile(text, size);
    return *module && dgx_tcl_load(tcl, *module, *size, &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK;
}

static int32_t step(dgx_tcl_t *tcl, uint32_t at)
{
    now_ms = at;
    return dgx_tcl_step(tcl, at, 100000);
}

/* ---- Pauses ------------------------------------------------------------- */

/* after ms pauses the script from now; the program is told when it is due */
static void test_pause(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "puts a\nafter 100\nputs b\nafter 50\nputs c\n", &module, &size));
    CHECK(step(&tcl, 0) == 100 && said("a\n"));
    CHECK(step(&tcl, 60) == 40 && said(""));
    CHECK(step(&tcl, 100) == 50 && said("b\n"));
    /* late: it goes on as soon as it is run */
    CHECK(step(&tcl, 400) == -1 && said("c\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* after next keeps an even step from the last deadline, a late script catching up; after ms drifts by the lateness */
static void test_after_next(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) &&
          run(&tcl, "set t [uptime]\nfor {set i 0} {$i < 4} {incr i} {after next 100; lappend r [uptime since $t]}\nputs $r\n", &module, &size));
    CHECK(step(&tcl, 0) == 100);
    CHECK(step(&tcl, 130) == 70);
    CHECK(step(&tcl, 260) == 40);
    /* two deadlines passed: it runs twice at once */
    CHECK(step(&tcl, 450) == -1 && said("130 260 450 450\n"));
    dgx_tcl_deinit(&tcl);
    dgxt_free(&cmem, module, size);

    CHECK(setup(&tcl, &memory, NULL) &&
          run(&tcl, "set t [uptime]\nfor {set i 0} {$i < 3} {incr i} {after 100; lappend r [uptime since $t]}\nputs $r\n", &module, &size));
    CHECK(step(&tcl, 0) == 100);
    CHECK(step(&tcl, 130) == 100);
    CHECK(step(&tcl, 260) == 100);
    CHECK(step(&tcl, 360) == -1 && said("130 260 360\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/*
 * after next counts from now after a wait for an event, however long the
 * event took; and when its last deadline lies so far behind that a
 * difference of times would no longer order them.
 */
static void test_after_next_restart(void)
{
    static const uint32_t events_at[] = {100000, 2147483800u};
    dgx_tcl_t             tcl;
    uint8_t              *module;
    size_t                size;
    for (size_t i = 0; i < 2; i++) {
        const uint32_t at = events_at[i];
        CHECK(setup(&tcl, &memory, NULL) &&
              run(&tcl, "after 10\nwaitev 1\nset t [uptime]\nfor {set i 0} {$i < 5} {incr i} {after next 100}\nputs [uptime since $t]\n", &module,
                  &size));
        CHECK(step(&tcl, 0) == 10 && step(&tcl, 10) == -1);
        dgx_tcl_post(&tcl, 1, 0);
        CHECK(step(&tcl, at) == 100);
        for (uint32_t k = 1; k < 5; k++)
            CHECK(step(&tcl, at + 100 * k) == 100);
        CHECK(step(&tcl, at + 500) == -1 && said("500\n"));
        dgx_tcl_deinit(&tcl);
        dgxt_free(&cmem, module, size);
    }
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "after 10\nafter next 100\nputs x\n", &module, &size));
    CHECK(step(&tcl, 0) == 10);
    CHECK(step(&tcl, 15 + (1u << 30)) == 100 && said(""));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* the time of the program passes through 0: pauses and scripts of after are compared by difference */
static void test_wrap(void)
{
    dgx_tcl_t      tcl;
    uint8_t       *module;
    size_t         size;
    const uint32_t t0 = UINT32_MAX - 255;
    CHECK(setup(&tcl, &memory, NULL));
    now_ms = t0;
    CHECK(run(&tcl, "after 300 {puts c}\nafter 100 {puts a}\nafter 200 {puts b}\nafter 1000\nputs done\n", &module, &size));
    CHECK(step(&tcl, t0) == 100);
    CHECK(step(&tcl, t0 + 100) == 100 && said("a\n"));
    CHECK(step(&tcl, t0 + 250) == 50 && said("b\n"));
    CHECK(step(&tcl, t0 + 300) == 700 && said("c\n"));
    CHECK(step(&tcl, t0 + 999) == 1 && said(""));
    CHECK(step(&tcl, t0 + 1000) == -1 && said("done\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* a script of after that is due runs before one made later for 2^31 - 1 ms, though their times lie more than 2^31 apart: the first
 * script of after holds the second back with a loop until 10 ms, then makes the long one */
static void test_after_far(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) &&
          run(&tcl, "set t [uptime]\nafter 0 {while {[uptime since $::t] < 10} {}; set ::id [after 2147483647 {puts long}]}\nafter 0 {puts short}\n", &module, &size));
    CHECK(step(&tcl, 0) == 0 && said(""));
    CHECK(step(&tcl, 10) == INT32_MAX && said("short\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* ---- Scripts of after --------------------------------------------------- */

/* scripts of after, compiled and made at run time, run by their times; cancelled ones do not, and their memory comes back */
static void test_after_scripts(void)
{
    dgx_tcl_t   tcl;
    uint8_t    *module;
    size_t      size;
    const char *text = "set a [after 100 {puts a}]\n"
                       "set b [after 50 [list puts b]]\n"
                       "after 150 {puts c}\n"
                       "after 120 [list puts {d e}]\n"
                       "after cancel $a\n"
                       "after cancel {puts c}\n"
                       "puts [list $a $b]\n";
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, text, &module, &size));
    CHECK(step(&tcl, 0) == 50 && said("after#0 after#1\n"));
    CHECK(step(&tcl, 50) == 70 && said("b\n"));
    CHECK(step(&tcl, 200) == -1 && said("d e\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* after cancel finds a script by its text, compiled or made at run time, from another module as well */
static void test_cancel_text(void)
{
    dgx_tcl_t   tcl;
    uint8_t    *m1, *m2;
    size_t      s1, s2;
    const char *text = "after 100 {puts never}\nset s {puts never}\nafter cancel $s\n"
                       "after 50 puts never\nafter cancel [list puts never]\n"
                       "after 60 {puts } { {a b} }\nset c cancel\nafter $c puts {{a b}}\n";
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "after 100 {puts never}\n", &m1, &s1) && run(&tcl, "after cancel {puts never}\n", &m2, &s2));
    CHECK(step(&tcl, 0) == -1 && step(&tcl, 200) == -1 && said(""));
    dgx_tcl_deinit(&tcl);
    dgxt_free(&cmem, m1, s1);
    dgxt_free(&cmem, m2, s2);
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, text, &m1, &s1));
    CHECK(step(&tcl, 0) == -1 && step(&tcl, 200) == -1 && said(""));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, m1, s1);
}

/*
 * Many scripts of after due at once start one at a time, the next when the
 * one before has ended or paused, in the order they were made: memory for
 * one stack is enough.
 */
static void test_after_many(void)
{
    dgx_tcl_t        tcl;
    dgx_tcl_memory_t lim = DGX_TCL_MEMORY_HEAP(0);
    uint8_t         *module;
    size_t           size;
    CHECK(
        setup(&tcl, &lim, NULL) &&
        run(&tcl,
            "set r {}\nfor {set i 0} {$i < 100} {incr i} {after 10 [list lappend r $i]}\nafter 10 {after 1; puts [llength $r]}\nafter 20 {puts $r}\n",
            &module, &size));
    CHECK(step(&tcl, 0) == 10);
    /* room for the values the scripts make and one stack, not two */
    lim.limit = lim.used + 3 * 1024 + sizeof(dgxt_ctx_t) + 100 * sizeof(dgxt_value_t);
    CHECK(step(&tcl, 10) == 1 && said(""));
    CHECK(step(&tcl, 11) == 9 && said("100\n"));
    CHECK(step(&tcl, 20) == -1 && nerrors == 0);
    CHECK(!strncmp(out.s, "0 1 2 3 ", 8) && strstr(out.s, " 97 98 99\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(lim.used == 0);
    dgxt_free(&cmem, module, size);
}

/* a script that ends with an error at once, and the chain of calls the program is to be told */
static void top_chain(const char *script, const char *chain)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, script, &module, &size));
    CHECK(step(&tcl, 0) == -1 && nerrors == 1);
    if (!strstr(infos.s, chain)) {
        fprintf(stderr, "    the chain of \"%s\" is \"%s\"\n", script, infos.s);
        CHECK(!"the chain tclsh gives");
    }
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
}

/*
 * A command at the top level of a file with a word that is no plain text, which ends the script with an error: the
 * chain is the one tclsh gives when it runs the file, the command of the text quoted, then the command it was given
 * to; words of eval joined, whose lines are counted; and lists of eval in one another.
 */
static void test_top_text(void)
{
    top_chain("set z 0\nif 1 \"set q 1\\nerror E\"\n", "E\n"
                                                       "    while executing\n"
                                                       "\"error E\"\n"
                                                       "    invoked from within\n"
                                                       "\"if 1 \"set q 1\\nerror E\"\"\n"
                                                       "    (file \"a.tcl\" line 2)");
    top_chain("set z 0\nwhile \"1 +\\x20\\[error E\\]\" {set q 1}\n", "E\n"
                                                                      "    while executing\n"
                                                                      "\"error E\"\n"
                                                                      "    invoked from within\n"
                                                                      "\"while \"1 +\\x20\\[error E\\]\" {set q 1}\"\n"
                                                                      "    (file \"a.tcl\" line 2)");
    top_chain("set z 0\nfor \"set i 0\\nerror E\" {$i < 2} {incr i} {set q 1}\n", "E\n"
                                                                                  "    while executing\n"
                                                                                  "\"error E\"\n"
                                                                                  "    (\"for\" initial command)\n"
                                                                                  "    invoked from within\n"
                                                                                  "\"for \"set i 0\\nerror E\" {$i < 2} {incr i} {set q 1}\"\n"
                                                                                  "    (file \"a.tcl\" line 2)");
    top_chain("set z 0\ntry \"set q 1\\nerror E\"\n", "E\n"
                                                      "    while executing\n"
                                                      "\"error E\"\n"
                                                      "    (\"try\" body line 2)\n"
                                                      "    (file \"a.tcl\" line 2)");
    /* try raises the error of its body again with its chain: the line of the file is that of the error in the body, as tclsh gives it */
    top_chain("set z 0\n\ntry {\n    error E\n} finally {}\n", "E\n"
                                                              "    while executing\n"
                                                              "\"error E\"\n"
                                                              "    (\"try\" body line 2)\n"
                                                              "    (file \"a.tcl\" line 2)");
    top_chain("set z 0\ntry {\n    set q 1\n} on ok {} {\n    set r 2\n\n    error E\n}\n", "E\n"
                                                                                    "    while executing\n"
                                                                                    "\"error E\"\n"
                                                                                    "    (\"try ... on\" handler line 4)\n"
                                                                                    "    (file \"a.tcl\" line 4)");
    top_chain("set z 0\nset v [expr \"1 +\\x20\\[error E\\]\"]\n", "E\n"
                                                                   "    while executing\n"
                                                                   "\"error E\"\n"
                                                                   "    invoked from within\n"
                                                                   "\"expr \"1 +\\x20\\[error E\\]\"\"\n"
                                                                   "    invoked from within\n"
                                                                   "\"set v [expr \"1 +\\x20\\[error E\\]\"]\"\n"
                                                                   "    (file \"a.tcl\" line 2)");
    top_chain("set z 0\nif 1 {\n    while 1 \"set q 1\\nerror E\"\n}\n", "E\n"
                                                                         "    while executing\n"
                                                                         "\"error E\"\n"
                                                                         "    (\"while\" body line 2)\n"
                                                                         "    invoked from within\n"
                                                                         "\"while 1 \"set q 1\\nerror E\"\"\n"
                                                                         "    invoked from within\n"
                                                                         "\"if 1 {\n"
                                                                         "    while 1 \"set q 1\\nerror E\"\n"
                                                                         "}\"\n"
                                                                         "    (file \"a.tcl\" line 2)");
    top_chain("set z 0\neval set q 1 \\; {if 1 {\n   error E\n}}\n", "E\n"
                                                                     "    while executing\n"
                                                                     "\"error E\"\n"
                                                                     "    (\"eval\" body line 2)\n"
                                                                     "    invoked from within\n"
                                                                     "\"eval set q 1 \\; {if 1 {\n"
                                                                     "   error E\n"
                                                                     "}}\"\n"
                                                                     "    (file \"a.tcl\" line 2)");
    top_chain("set z 0\neval [list eval [list error E]]\n", "E\n"
                                                            "    while executing\n"
                                                            "\"error E\"\n"
                                                            "    (\"eval\" body line 1)\n"
                                                            "    invoked from within\n"
                                                            "\"eval {error E}\"\n"
                                                            "    (\"eval\" body line 1)\n"
                                                            "    invoked from within\n"
                                                            "\"eval [list eval [list error E]]\"\n"
                                                            "    (file \"a.tcl\" line 2)");
}

/* an error of a script of after, and of a handler, is told with the chain of calls Tcl gives it */
static void test_after_error(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "proc f {} {\n  error boom\n}\nafter 10 f\nafter 20 [list nosuch]\nonev 1 [list f]\n", &module, &size));
    CHECK(step(&tcl, 0) == 10);
    CHECK(step(&tcl, 10) == 10 && nerrors == 1 && strstr(errors.s, "a.tcl:2: boom"));
    CHECK(strstr(infos.s, "(procedure \"f\" line 2)") && strstr(infos.s, "(\"after\" script)"));
    CHECK(step(&tcl, 20) == -1 && nerrors == 2 && strstr(errors.s, ":0: invalid command name \"nosuch\""));
    dgx_tcl_post(&tcl, 1, 5);
    CHECK(step(&tcl, 30) == -1 && nerrors == 3 &&
          strstr(infos.s, "wrong # args: should be \"f\"\n    while executing\n\"f 5\"\n    (command bound to event)"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
    /* a script that is no plain text, and one of words joined: the command of the error is quoted from a text of its own */
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "after 10 \"set q 1\\nerror late\"\nafter 20 set q 1 \\; error joined\n", &module, &size));
    CHECK(step(&tcl, 0) == 10);
    CHECK(step(&tcl, 10) == 10 && nerrors == 1 && strstr(infos.s, "late\n    while executing\n\"error late\"\n    (\"after\" script)"));
    CHECK(step(&tcl, 20) == -1 && nerrors == 2 && strstr(infos.s, "joined\n    while executing\n\"error joined\"\n    (\"after\" script)"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
    /* a list: its command quoted, as Tcl quotes the script it evaluates, after a procedure it called; not after a chain it gave */
    CHECK(setup(&tcl, &memory, NULL) &&
          run(&tcl, "proc f {} {\n  error boom\n}\nafter 10 [list error A4]\nafter 20 [list f]\nafter 30 [list error E I]\n", &module, &size));
    CHECK(step(&tcl, 0) == 10);
    CHECK(step(&tcl, 10) == 10 && nerrors == 1 && !strcmp(infos.s, "A4\n    while executing\n\"error A4\"\n    (\"after\" script)\n"));
    CHECK(step(&tcl, 20) == 10 && nerrors == 2 &&
          strstr(infos.s, "\"error boom\"\n    (procedure \"f\" line 2)\n    invoked from within\n\"f\"\n    (\"after\" script)\n"));
    CHECK(step(&tcl, 30) == -1 && nerrors == 3 && strstr(infos.s, "\nI\n    (\"after\" script)\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
}

/* ---- Steps -------------------------------------------------------------- */

/* the steps are shared among the scripts that are ready: two endless loops both go on, and a third gets its turn */
static void test_shares(void)
{
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    uint8_t       *m1, *m2, *m3;
    size_t         s1, s2, s3;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "set a 0\nset b 0\nwhile 1 {incr a}\n", &m1, &s1) && run(&tcl, "while 1 {incr b}\n", &m2, &s2));
    CHECK(dgx_tcl_step(&tcl, 0, 1000) == 0);
    /* a third script, started now, gets a share at once */
    m3 = compile("puts [expr {$a > 400 && $b > 400}]\n", &s3);
    CHECK(m3 && dgx_tcl_load(&tcl, m3, s3, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    CHECK(dgx_tcl_step(&tcl, 0, 30) == 0 && said("1\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, m1, s1);
    dgxt_free(&cmem, m2, s2);
    dgxt_free(&cmem, m3, s3);
    /* fewer steps at a call than scripts ready: the turns go round, and the second script runs too */
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "while 1 {}\n", &m1, &s1) && run(&tcl, "puts second\n", &m2, &s2));
    for (int i = 0; i < 10; i++)
        dgx_tcl_step(&tcl, 0, 1);
    CHECK(said("second\n"));
    dgx_tcl_deinit(&tcl);
    dgxt_free(&cmem, m1, s1);
    dgxt_free(&cmem, m2, s2);
}

/* ---- Events ------------------------------------------------------------- */

/* a script waits for an event, with a time limit or without; events nobody waits for are dropped */
static void test_events(void)
{
    dgx_tcl_t tcl;
    uint8_t  *m1, *m2;
    size_t    s1, s2;
    CHECK(setup(&tcl, &memory, NULL));
    uint32_t first = dgx_tcl_events(&tcl, 3);
    CHECK(first == 1 && dgx_tcl_events(&tcl, 2) == 4 && dgx_tcl_events(&tcl, UINT32_MAX) == 0 && dgx_tcl_events(&tcl, 0) == 0);
    CHECK(dgx_tcl_events(&tcl, 1) == 6);
    CHECK(run(&tcl, "puts [waitev 1]\nputs [waitev 1 100]\nputs [waitev 2]\n", &m1, &s1) && run(&tcl, "puts w[waitev 1]\n", &m2, &s2));
    CHECK(step(&tcl, 0) == -1 && said(""));
    /* both scripts that wait for it go on */
    CHECK(dgx_tcl_post(&tcl, 1, 42));
    CHECK(step(&tcl, 10) == 100 && said("42\nw42\n"));
    CHECK(step(&tcl, 110) == -1 && said("expired\n"));
    CHECK(!dgx_tcl_post(&tcl, 3, 5) && !dgx_tcl_post(&tcl, 1, 5));
    CHECK(dgx_tcl_post(&tcl, 2, -7) && step(&tcl, 120) == -1 && said("-7\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, m1, s1);
    dgxt_free(&cmem, m2, s2);
}

/*
 * A handler runs at an event nobody waits for, its value the last word;
 * while it runs, the events that come are kept as one, the last; a new
 * handler replaces the old one, and the empty list takes it away; a script
 * that waits for the event takes it before the handler.
 */
static void test_handlers(void)
{
    dgx_tcl_t tcl;
    uint8_t  *m1, *m2, *m3, *m4;
    size_t    s1, s2, s3, s4;
    CHECK(setup(&tcl, &memory, NULL) &&
          run(&tcl, "proc h {tag v} {puts \"start $tag $v\"; after 100; puts \"end $tag $v\"}\nonev 1 {h one}\n", &m1, &s1));
    CHECK(step(&tcl, 0) == -1);
    CHECK(dgx_tcl_post(&tcl, 1, 1));
    CHECK(step(&tcl, 10) == 100 && said("start one 1\n"));
    CHECK(dgx_tcl_post(&tcl, 1, 2) && dgx_tcl_post(&tcl, 1, 3));
    CHECK(step(&tcl, 50) == 60 && said(""));
    CHECK(step(&tcl, 110) == 100 && said("end one 1\nstart one 3\n"));
    CHECK(step(&tcl, 210) == -1 && said("end one 3\n"));
    /* replaced */
    CHECK(run(&tcl, "onev 1 [list h two]\n", &m2, &s2) && step(&tcl, 220) == -1);
    CHECK(dgx_tcl_post(&tcl, 1, 4) && step(&tcl, 230) == 100 && said("start two 4\n"));
    CHECK(step(&tcl, 330) == -1 && said("end two 4\n"));
    /* a script that waits takes the event */
    CHECK(run(&tcl, "puts w[waitev 1]\n", &m3, &s3) && step(&tcl, 340) == -1);
    CHECK(dgx_tcl_post(&tcl, 1, 5) && step(&tcl, 350) == -1 && said("w5\n"));
    /* taken away */
    CHECK(run(&tcl, "onev 1 {}\n", &m4, &s4) && step(&tcl, 360) == -1);
    CHECK(!dgx_tcl_post(&tcl, 1, 6) && step(&tcl, 370) == -1 && said(""));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, m1, s1);
    dgxt_free(&cmem, m2, s2);
    dgxt_free(&cmem, m3, s3);
    dgxt_free(&cmem, m4, s4);
}

/* a handler made again from its own script is the same handler: while that script runs, its event starts no other */
static void test_handler_again(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) &&
          run(&tcl, "proc h {v} {onev 1 {}; onev 1 h; puts \"start $v\"; after 100; puts \"end $v\"}\nonev 1 h\n", &module, &size));
    CHECK(step(&tcl, 0) == -1);
    CHECK(dgx_tcl_post(&tcl, 1, 1) && step(&tcl, 1) == 100 && said("start 1\n"));
    CHECK(dgx_tcl_post(&tcl, 1, 2) && step(&tcl, 2) == 99 && said(""));
    CHECK(step(&tcl, 101) == 100 && said("end 1\nstart 2\n"));
    CHECK(step(&tcl, 201) == -1 && said("end 2\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/*
 * A handler's event that comes while its script has not started yet is
 * kept as one too, and a callback that is no list is refused, read as a
 * word or given by C as it is.
 */
static void test_handler_burst(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) &&
          run(&tcl, "onev 2 {puts}\nset h \"a \\{\"\nputs [catch {onev 3 $h} m]$m\nputs [catch {onvalue 3 $h} m]$m\n", &module, &size));
    CHECK(step(&tcl, 0) == -1 && said("1unmatched open brace in list\n1unmatched open brace in list\n"));
    CHECK(dgx_tcl_post(&tcl, 2, 1) && dgx_tcl_post(&tcl, 2, 2));
    /* the program is told a handler is to run */
    CHECK(step(&tcl, 1) == -1 && said("2\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* events from an interrupt go through the queue of the configuration */
static uint32_t queued_event;
static int32_t  queued_value;

static bool put_queue(void *arg, uint32_t event, int32_t value)
{
    *(int *)arg += 1;
    queued_event = event;
    queued_value = value;
    return true;
}

static void test_queue(void)
{
    dgx_tcl_t       tcl;
    int             puts_count = 0;
    dgx_tcl_queue_t q          = {put_queue, &puts_count};
    CHECK(setup(&tcl, &memory, NULL));
    CHECK(!dgx_tcl_post_from_isr(&tcl, 1, 2));
    dgx_tcl_deinit(&tcl);
    CHECK(setup(&tcl, &memory, &q));
    CHECK(dgx_tcl_post_from_isr(&tcl, 7, -3) && puts_count == 1 && queued_event == 7 && queued_value == -3);
    dgx_tcl_deinit(&tcl);
}

/* ---- Commands in C called again ----------------------------------------- */

/* a command in C called again: its entries counted, its state kept between them, its words in place */
static void test_reentry(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    nseen = 0;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "proc p {x} {return [list $x [entries $x] $x]}\nputs [p 7]\n", &module, &size));
    /* the first entry asks for the next turn, which comes in the same call; the second waits 10 ms */
    CHECK(step(&tcl, 0) == 10 && nseen == 2 && seen[0] == 0 && seen[1] == 1);
    CHECK(step(&tcl, 10) == -1 && said("7 2 7\n") && nseen == 3 && seen[2] == 2);
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* a command in C that ends with an error on a later entry: the error is at its call, and catch takes it */
static void test_reentry_error(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "puts [catch {late} m]$m\n\nlate\n", &module, &size));
    CHECK(step(&tcl, 0) == 5);
    CHECK(step(&tcl, 5) == 5 && said("1failed late\n"));
    CHECK(step(&tcl, 10) == -1 && nerrors == 1 && !strcmp(errors.s, "a.tcl:3: failed late\n"));
    CHECK(strstr(infos.s, "while executing\n\"late\""));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
}

/*
 * While a command in C waits, a procedure or a struct of its name is
 * refused, and so is a set that has it again: the one waiting goes on.
 */
static void test_native_name(void)
{
    dgx_tcl_t tcl;
    uint8_t  *m1, *m2, *m4;
    size_t    s1, s2, s4;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "puts r[waitev 1]\n", &m1, &s1) && step(&tcl, 0) == -1);
    plain = true;
    CHECK(run(&tcl, "puts [catch {proc waitev {args} {return x}} m]$m\n", &m2, &s2) && run(&tcl, "puts [catch {struct waitev {a}} m]$m\n", &m4, &s4));
    plain = false;
    CHECK(step(&tcl, 1) == -1 && said("1\"waitev\" is a command in C and cannot be redefined as a procedure\n"
                                      "1\"waitev\" is a command in C and cannot be redefined as a struct\n"));
    /* a set of waitev alone */
    dgx_tcl_commands_t again = {.commands = NULL, .count = 1};
    for (uint32_t i = 0; i < ctx_commands.count; i++)
        if (!strcmp(ctx_commands.commands[i].name, "waitev")) again.commands = &ctx_commands.commands[i];
    CHECK(again.commands && dgx_tcl_add_commands(&tcl, &again, NULL) == DGX_TCL_ERROR && nerrors == 1 &&
          !strcmp(errors.s, ":0: commands not added: there is already the command \"waitev\"\n"));
    CHECK(dgx_tcl_post(&tcl, 1, 5) && step(&tcl, 2) == -1 && said("r5\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, m1, s1);
    dgxt_free(&cmem, m2, s2);
    dgxt_free(&cmem, m4, s4);
}

/* a command in C that waits in a context that ends is told so, and lets go of its state */
static void test_cancel(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    cancelled = 0;
    nseen     = 0;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "proc p {} {hold}\np\n", &module, &size) && step(&tcl, 0) == -1);
    CHECK(memory.used > 0);
    dgx_tcl_deinit(&tcl);
    CHECK(cancelled == 1 && memory.used == 0);
    dgxt_free(&cmem, module, size);
    /* one that waits for its next turn, and one that waits for a time, as well */
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "entries\n", &module, &size));
    CHECK(dgx_tcl_step(&tcl, 0, 1) == 0 && nseen == 1);
    dgx_tcl_deinit(&tcl);
    CHECK(nseen == 2 && seen[1] == DGX_TCL_ENTRY_CANCEL && memory.used == 0);
    dgxt_free(&cmem, module, size);
}

/* ---- Time --------------------------------------------------------------- */

/* uptime gives the time of the program as a structure; rand() is seeded from it */
static void test_uptime(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    char      first[64], again[64];
    clock_base = 3725120400;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "puts [uptime]\nputs [expr {rand()}]\n", &module, &size));
    CHECK(step(&tcl, 0) == -1);
    CHECK(!strncmp(out.s, "sec 3725 us 120400\n", 19));
    snprintf(first, sizeof first, "%s", out.s + 19);
    dgx_tcl_deinit(&tcl);
    dgxt_free(&cmem, module, size);
    /* another start, another sequence */
    clock_base = 99;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "puts [uptime]\nputs [expr {rand()}]\n", &module, &size));
    CHECK(step(&tcl, 0) == -1);
    snprintf(again, sizeof again, "%s", out.s + 12);
    CHECK(!strncmp(out.s, "sec 0 us 99\n", 12) && strcmp(first, again));
    dgx_tcl_deinit(&tcl);
    clock_base = 0;
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* without a clock of the program, uptime is the time of the last dgx_tcl_step(), and rand() starts from its fixed seed */
static void test_no_clock(void)
{
    dgx_tcl_t              tcl;
    uint8_t               *module;
    size_t                 size;
    const dgx_tcl_config_t config = {.memory = &memory, .output = put_out, .error = put_error};
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(tcl.rand_seed == 123459876u && tcl.config.stack_cells == 256);
    CHECK(run(&tcl, "after 1500\nputs [uptime]\n", &module, &size));
    CHECK(dgx_tcl_step(&tcl, 2000, 1000) == 1500 && dgx_tcl_step(&tcl, 3500, 1000) == -1 && said("sec 3 us 500000\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/*
 * Time passes inside a step: the command busy moves the made-up clock on,
 * which uptime_us reads. A pause counts from the time it is made, and the
 * wait dgx_tcl_step() returns from the end of the step, after which the
 * program sleeps it, as dgx_tcl_step_wait() and dgx_tclsh do: step_after()
 * steps again so, from where the step left the clock.
 */
static int32_t step_after(dgx_tcl_t *tcl, int32_t wait)
{
    return step(tcl, now_ms + (uint32_t)wait);
}

static void test_step_clock(void)
{
    static const struct
    {
        const char *script, *said;
        int32_t     wait; /* what the first step returns */
    } runs[] = {
        /* after next keeps an even step from the first pause, whatever the work before each */
        {"set t [uptime]\nforeach w {13 5 20 0} {busy $w; after next 100; lappend r [uptime since $t]}\nputs $r\n", "113 213 313 413\n", 100},
        /* after ms, another script busy for 30 ms after it in the same step: due at 200, not 30 ms late */
        {"set t [uptime]\nafter 0 {busy 30}\nafter 200\nputs [uptime since $t]\n",                                  "200\n",             170},
        /* after ms made at the end of a step: the whole pause, from the time it is made */
        {"set t [uptime]\nbusy 30\nafter 100\nputs [uptime since $t]\n",                                            "130\n",             100},
        /* a script of after made before the work */
        {"set t [uptime]\nafter 100 {puts [uptime since $t]}\nbusy 30\n",                                           "100\n",             70 },
        /* a wait for an event with a timeout, from a command in C */
        {"set t [uptime]\nafter 0 {busy 30}\nputs [waitev 1 100]\nputs [uptime since $t]\n",                        "expired\n100\n",    70 },
    };
    for (size_t i = 0; i < sizeof runs / sizeof runs[0]; i++) {
        dgx_tcl_t tcl;
        uint8_t  *module;
        size_t    size;
        CHECK(setup(&tcl, &memory, NULL) && run(&tcl, runs[i].script, &module, &size));
        int32_t w = step(&tcl, 0);
        CHECK(w == runs[i].wait);
        for (int k = 0; k < 8 && w >= 0; k++)
            w = step_after(&tcl, w);
        CHECK(w == -1 && said(runs[i].said));
        dgx_tcl_deinit(&tcl);
        CHECK(memory.used == 0 && nerrors == 0);
        dgxt_free(&cmem, module, size);
    }
    /* without uptime_us the time of a step stands still: the pause counts from its now_ms, as does the wait */
    dgx_tcl_t              tcl;
    uint8_t               *module;
    size_t                 size;
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 100, .output = put_out, .error = put_error};
    reset();
    now_ms = 0;
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_add_commands(&tcl, &ctx_commands, NULL) == DGX_TCL_OK);
    CHECK(run(&tcl, "after 0 {busy 30}\nafter 200\nputs done\n", &module, &size));
    CHECK(step(&tcl, 0) == 200 && step(&tcl, 200) == -1 && said("done\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/*
 * A pause is never shorter than asked. uptime_us tells the part of a millisecond now_ms leaves out: a pause made
 * 900 us into one ends 20 ms after that, not 20 ms after the start of that millisecond.
 */
static void test_pause_whole(void)
{
    static const struct
    {
        const char *script, *said;
    } runs[] = {
        {"after 20\nputs on\n",                     "on\n"     },
        {"after 20 {puts on}\n",                    "on\n"     },
        {"after next 20\nputs on\n",                "on\n"     },
        {"puts [waitev 1 20]\n",                    "expired\n"},
    };
    /* the time of the program: that of uptime_us, or another, whose part of a millisecond nobody knows */
    static const uint32_t others[] = {0, 5000, UINT32_MAX - 10};
    for (size_t i = 0; i < sizeof runs / sizeof runs[0]; i++)
        for (size_t k = 0; k < sizeof others / sizeof others[0]; k++) {
            dgx_tcl_t      tcl;
            uint8_t       *module;
            size_t         size;
            const uint32_t from = others[k];
            const int32_t  wait = from ? 21 : 20;
            CHECK(setup(&tcl, &memory, NULL) && run(&tcl, runs[i].script, &module, &size));
            clock_base = 900;
            CHECK(dgx_tcl_step(&tcl, from, 1000) == wait);
            clock_base = 0;
            now_ms     = 20;
            CHECK(dgx_tcl_step(&tcl, from + now_ms, 1000) == 1 && said(""));
            now_ms++;
            CHECK(dgx_tcl_step(&tcl, from + now_ms, 1000) == -1 && said(runs[i].said));
            dgx_tcl_deinit(&tcl);
            CHECK(memory.used == 0 && nerrors == 0);
            dgxt_free(&cmem, module, size);
        }
    /* the deadline is kept to the microsecond, and over_us makes the wait returned exact */
    {
        dgx_tcl_t tcl;
        uint8_t  *module;
        size_t    size;
        CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "after 20\nputs on\n", &module, &size));
        clock_base = 900;
        CHECK(step(&tcl, 0) == 20 && tcl.over_us == 0);
        clock_base = 250;
        CHECK(step(&tcl, 10) == 11 && tcl.over_us == 350);
        clock_base = 899;
        CHECK(step(&tcl, 20) == 1 && tcl.over_us == 999 && said(""));
        clock_base = 900;
        CHECK(step(&tcl, 20) == -1 && said("on\n"));
        clock_base = 0;
        dgx_tcl_deinit(&tcl);
        CHECK(memory.used == 0 && nerrors == 0);
        dgxt_free(&cmem, module, size);
    }
    /* after 0 waits for nothing, and after next keeps its step of whole milliseconds from the first deadline on */
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory, NULL) && run(&tcl, "after 0\nputs a\nafter next 20\nputs b\nafter next 20\nputs c\n", &module, &size));
    clock_base = 900;
    CHECK(step(&tcl, 0) == 20 && said("a\n") && step(&tcl, 20) == 20 && said("b\n") && step(&tcl, 40) == -1 && said("c\n"));
    clock_base = 0;
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* ---- Memory ------------------------------------------------------------- */

/* once every script has ended, the memory held is what it was: contexts, timers and their values all come back */
static void test_memory_back(void)
{
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    uint8_t       *module = NULL;
    size_t         size   = 0;
    const char    *text   = "proc work {} {set l [list a b c]; after 10; after next 10; return [uptime since [uptime]]}\n"
                            "work\nafter 5 [list work]\nafter 7 {work}\nafter cancel [after 9 {work}]\n";
    CHECK(setup(&tcl, &memory, NULL) && (module = compile(text, &size)) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK);
    uint32_t t = 0;
    size_t   used[2];
    for (int round = 0; round < 2; round++) {
        CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
        int32_t w;
        while ((w = step(&tcl, t)) >= 0)
            t += (uint32_t)w;
        used[round] = memory.used;
    }
    CHECK(used[0] == used[1] && nerrors == 0);
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
}

/*
 * an interpreter ended while a constructor or a destructor waits, its frame holding records made after that of its
 * object: a variable made by a name known when it runs, and below the destructor a method of the object that stands for
 * a variable of it by a name; the object goes with its frame, and every byte comes back
 */
static void test_object_pause_end(void)
{
    static const char *const texts[] = {
        "oo::class create k {constructor {} {set v x; set $v 1; after 100; error boom}}\nk new\n",
        "oo::class create k {\n"
        "    variable w\n"
        "    destructor {set v x; set $v 1; after 100}\n"
        "    method m {} {set w 1; set n w; upvar 0 $n q; set q 2; my destroy; set q}\n"
        "}\n"
        "k create o\no m\n",
    };
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        dgx_tcl_t tcl;
        uint8_t  *module;
        size_t    size;
        CHECK(setup(&tcl, &memory, NULL) && run(&tcl, texts[i], &module, &size));
        CHECK(step(&tcl, 0) == 100 && said(""));
        dgx_tcl_deinit(&tcl);
        CHECK(memory.used == 0 && nerrors == 0);
        dgxt_free(&cmem, module, size);
    }
}

/* the module that runs a list is one a check of modules opens */
static void test_runner(void)
{
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    bool              opened = dgxt_unit_open(&memory, &u, dgxt_list_runner.unit.base, dgxt_list_runner.unit.size, &why);
    if (!opened) fprintf(stderr, "    the runner is refused: %s\n", why.what);
    CHECK(opened);
    CHECK(memory.used == 0);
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

/*
 * A run of all the kinds of context, with memory failing at each
 * allocation in turn: whatever fails, nothing breaks, and every byte comes
 * back when the interpreter ends.
 */
static void test_oom(void)
{
    const char *text = "proc h {v} {puts h$v; after 10; entries}\n"
                       "onev 1 {h}\n"
                       "onvalue 3 [string cat h]\n"
                       "set t [uptime]\n"
                       "after 5 [list puts {a b}]\n"
                       "after 6 {puts [uptime since $t]}\n"
                       "after cancel [after 7 {puts never}]\n"
                       "puts [waitev 2 50]\n"
                       "after next 20\n"
                       "puts [entries]\n"
                       "hold\n";
    size_t      size;
    uint8_t    *module = compile(text, &size);
    size_t      n      = 1;
    for (; module; n++) {
        faulty_t         f = {0, n, false};
        dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_t        tcl;
        dgx_tcl_unit_t   unit;
        if (setup(&tcl, &m, NULL) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK) {
            step(&tcl, 0);
            dgx_tcl_post(&tcl, 1, 3);
            dgx_tcl_post(&tcl, 2, 4);
            for (uint32_t t = 1; t < 200; t += 3)
                step(&tcl, t);
            dgx_tcl_post(&tcl, 1, 5);
            step(&tcl, 300);
        }
        dgx_tcl_deinit(&tcl);
        if (m.used) {
            fprintf(stderr, "allocation %zu fails: %zu bytes not given back\n", n, m.used);
            CHECK(m.used == 0);
            break;
        }
        if (!f.failed) {
            /* the whole run, with no failure: what it says */
            CHECK(strstr(out.s, "4\nh3\na b\n7\n"));
            break;
        }
    }
    CHECK(n > 15);
    dgxt_free(&cmem, module, size);
}

int main(void)
{
    read_cmds();
    test_pause();
    test_after_next();
    test_after_next_restart();
    test_wrap();
    test_after_far();
    test_after_scripts();
    test_cancel_text();
    test_after_many();
    test_after_error();
    test_top_text();
    test_shares();
    test_events();
    test_handlers();
    test_handler_again();
    test_handler_burst();
    test_queue();
    test_reentry();
    test_reentry_error();
    test_native_name();
    test_cancel();
    test_uptime();
    test_no_clock();
    test_step_clock();
    test_pause_whole();
    test_memory_back();
    test_object_pause_end();
    test_runner();
    test_oom();
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    free(out.s);
    free(errors.s);
    free(infos.s);
    CHECK_DONE();
}

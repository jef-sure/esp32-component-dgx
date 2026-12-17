/*
 * run_cases.c
 *
 *  Runs the cases of the Tcl interpreter: scripts in files of cases, each
 *  with the result, the error or the output it must give. A case is:
 *
 *    ### name [dgx]: what it shows
 *    the script, any number of lines
 *    >>> the result, one line; more >>> lines continue it after a newline
 *    !!! the message of an error the script ends with, instead of >>>
 *    !!c the message of an error of compiling, instead of >>>
 *    ---
 *    the lines puts writes
 *
 *  A case without >>>, !!! or !!c must give the empty result. [dgx] marks a
 *  case of a difference from Tcl 8.6, which oracle.py does not run in
 *  tclsh. !!c may begin with the line of the error: "3: missing close-brace".
 *  [no compiler] marks a case that runs as in a firmware without the
 *  compiler on the chip, which oracle.py does not run either.
 *
 *  A line === in the script ends a module and begins another: each module
 *  is compiled knowing the procedures and the structs of those before it,
 *  as dgx_tclc -m makes a module that calls a library, and is loaded and
 *  run when those before it have ended. An error of one ends the case; the
 *  result is that of the last. oracle.py runs the modules as one file.
 *
 *  Each case is compiled, keeping its text for the chain of calls of an
 *  error to quote it as Tcl does, its files at most twice when it builds
 *  (dgxt_compiles), and runs in an interpreter of its own, twice: with
 *  memory from malloc, where the sanitizer sees every piece, and in a block
 *  of fixed size with the allocator of the chip. After each run every byte
 *  taken must have come back.
 *
 *    run_cases [-v] [-oom] [-peak] [-nolines] [-only name] [-c commands.tcmd]... file.cases ...
 *
 *  -c gives the descriptions of the commands in C of the tests, cmds.tcmd,
 *  whose set cmds_set.c has: each case is then compiled with them and runs
 *  with the set added, so cases may call them. -c inst.tcmd gives the
 *  instances of inst_set.c in its place, for the cases of cases/inst. A
 *  -c after the first adds descriptions of constants and enums to them,
 *  consts.tcmd, as a module of a program has, or -c obj.tcmd the objects
 *  of a class in C of obj_set.c, whose set is added too.
 *
 *  Each case runs a third time through the calls a program makes,
 *  dgx_tcl_start() and dgx_tcl_step(), which give its error and its output
 *  but not its result. Every run goes through dgx_tcl_step() with a
 *  made-up clock, which uptime reads too: it starts at 0 and jumps to each
 *  time a script waits for, so a case that pauses takes no time, and the
 *  scripts of after run until none is left. An error of one of them is
 *  the outcome of the case.
 *
 *  -oom runs each case again, both ways, with memory that fails at the
 *  first allocation, then at the second, and so on, until a run takes no
 *  more: each run must give the right outcome, or out of memory in its
 *  result, its error or its output, and give all its memory back. A case
 *  whose catch takes an error must therefore show the message it took, so
 *  that out of memory taken there is seen. -v prints each case.
 *
 *  -peak prints for each case the most memory it took, by the counters of
 *  its first run: while it was compiled, and while it ran, without the
 *  module; then the largest and the median of each over all cases.
 *
 *  -nolines compiles the modules without their tables of lines, as a
 *  firmware built for release has them: the chains of calls of errors
 *  give places in the modules, which the tables the compiler gave are to
 *  turn back into what the case wants. A case that tells -errorline, the
 *  place itself there, is left out.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_tcl_priv.h"
#include "asan_cap.h"
#include "cmds_set.h"
#include "inst_set.h"
#include "obj_set.h"

/* the descriptions of the commands in C of the tests, read when -c gives them */
static dgx_tcl_memory_t cmds_memory = DGX_TCL_MEMORY_HEAP(0);
static dgxt_tcmd_t      cmds;
static bool             with_cmds, with_inst; /* the set of cmds.tcmd, or that of inst.tcmd */
static bool             with_obj;             /* and that of obj.tcmd */

/* the stack of a case, in cells, and the most instructions it may take */
#define CASE_CELLS 1000
#define CASE_STEPS 100000000u
#define BLOCK_SIZE (4u << 20)

typedef struct
{
    char  *s;
    size_t n, cap;
} buf_t;

/* the most a case may print: a case that prints without end fails on the text instead of filling the memory */
#define BUF_MAX (4u << 20)

static void bput(buf_t *b, const char *text, size_t len)
{
    if (b->n + len > BUF_MAX) len = b->n < BUF_MAX ? BUF_MAX - b->n : 0;
    if (b->n + len + 1 > b->cap) {
        b->cap = (b->n + len + 1) * 2;
        b->s   = realloc(b->s, b->cap);
        if (!b->s) abort();
    }
    memcpy(b->s + b->n, text, len);
    b->n += len;
    b->s[b->n] = 0;
}

static void bputs(buf_t *b, const char *text)
{
    bput(b, text, strlen(text));
}

typedef enum
{
    WANT_RESULT,
    WANT_ERROR,
    WANT_COMPILE,
} want_t;

/* the most modules of a case */
#define MODULES_MAX 4

typedef struct
{
    const char *file;
    int         line;
    char        name[128];
    bool        dgx;
    bool        bare; /* [no compiler]: the interpreter has no compiler for text that comes while it runs */
    buf_t       script, expect, output;
    want_t      want;
    uint32_t    starts[MODULES_MAX]; /* where the text of each module begins in the script */
    uint32_t    nmodules;
} case_t;

/* what a run gave */
typedef struct
{
    want_t kind; /* WANT_RESULT: it ended normally */
    buf_t  text; /* the result or the message */
    buf_t  output;
    bool   nomem;                  /* out of memory was met: compiling, loading or starting failed for it */
    bool   no_result;              /* the run went through the calls of a program, which do not give the result of a script */
    size_t compile_peak, run_peak; /* the most memory held while compiling, and while running, without the module */
} outcome_t;

static bool verbose;

/* -nolines: the modules without their tables of lines, which are kept, in memory of their own, to turn places into lines */
static bool             nolines;
static dgx_tcl_memory_t lines_memory = DGX_TCL_MEMORY_HEAP(0);
static int              skipped;

/* -peak: the peaks of the cases, for the largest and the median */
static bool    show_peak;
static size_t *peaks[2];
static size_t  npeaks, peaks_room;

/* ---- Memory ------------------------------------------------------------- */

/* memory that fails at allocation number fail_at, counting from 1; 0 never */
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

/* ---- Running ------------------------------------------------------------ */

static void put_output(void *arg, const char *text, size_t len)
{
    bput(&((outcome_t *)arg)->output, text, len);
}

/* an error the program is told of: the kind and the message of the outcome */
static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    outcome_t *o = arg;
    (void)file, (void)line, (void)info;
    o->kind   = WANT_ERROR;
    o->text.n = 0;
    bputs(&o->text, message);
}

/* the made-up time of a case, in milliseconds: it jumps to each time a script waits for */
static uint32_t fake_now;

static int64_t fake_uptime(void)
{
    return (int64_t)fake_now * 1000;
}

/*
 * Runs the scripts until none is ready and none waits for a time, the
 * clock jumping to the nearest time waited for, or until a script that
 * never pauses has run its steps.
 */
static void drive(dgx_tcl_t *tcl)
{
    uint32_t busy = 0, waits = 0;
    for (;;) {
        int32_t wait = dgx_tcl_step(tcl, fake_now, 1u << 20);
        if (wait < 0) break;
        if (!wait && ++busy >= CASE_STEPS >> 20) break;
        if (wait && ++waits >= 1000000) break;
        fake_now += (uint32_t)wait;
    }
}

static void outcome_init(outcome_t *o)
{
    memset(o, 0, sizeof *o);
    bputs(&o->text, "");
    bputs(&o->output, "");
}

static void outcome_free(outcome_t *o)
{
    free(o->text.s);
    free(o->output.s);
}

static void put_table(void *arg, const char *text, size_t len)
{
    bput(arg, text, len);
}

/* the tables of lines of a module compiled without them, read: false when memory ran out */
static bool keep_table(const dgxt_source_t *src, const dgxt_lines_made_t *made, const uint8_t *module, size_t size, dgxt_line_table_t **table)
{
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    buf_t             text = {0};
    char              reason[96];
    if (made->failed || !dgxt_unit_open(&lines_memory, &u, module, size, &why)) return false;
    dgxt_lines_write(&u, made, src, NULL, 1, put_table, &text);
    *table = dgxt_lines_read(&lines_memory, text.s, text.n, reason, sizeof reason);
    free(text.s);
    return *table != NULL;
}

/* the cases that failed, counted by the case and its way to run */
static int failures;

/* compiles module i of a case, knowing the modules before it: false with the error as the outcome; tables: of -nolines */
static bool compile_module(const case_t *c, uint32_t i, dgx_tcl_memory_t *m, const dgxt_unit_t *const *units, uint8_t **module, size_t *size,
                           outcome_t *o, dgxt_line_table_t **tables)
{
    uint32_t                  end  = i + 1 < c->nmodules ? c->starts[i + 1] : (uint32_t)c->script.n;
    dgxt_source_t             src  = {c->name, c->script.s + c->starts[i], end - c->starts[i]};
    dgxt_lines_made_t         made = {.m = &lines_memory};
    const dgxt_compile_opts_t opts = {.source  = true,
                                      .cmds    = with_cmds ? &cmds : NULL,
                                      .units   = units,
                                      .nunits  = i,
                                      .nolines = nolines,
                                      /* a module the later ones of the case may call is their library */
                                      .all_names     = i + 1 < c->nmodules,
                                      .lines         = dgxt_lines_made,
                                      .lines_arg     = &made,
                                      .proc_name     = dgxt_lines_proc_name,
                                      .proc_name_arg = &made};
    dgxt_compile_error_t      err;
    uint32_t                  turns = dgxt_compiles;
    if (dgxt_compile(m, &src, 1, &opts, module, size, &err)) {
        /* a module that builds is compiled once, or again knowing what the first compiling found, never more */
        if (dgxt_compiles - turns > 2) {
            fprintf(stderr, "%s:%d: case %s: compiled %u times\n", c->file, c->line, c->name, (unsigned)(dgxt_compiles - turns));
            failures++;
        }
        bool ok = !nolines || keep_table(&src, &made, *module, *size, &tables[i]);
        dgxt_lines_made_free(&made);
        if (!ok) {
            fprintf(stderr, "run_cases: out of memory for the tables of lines\n");
            exit(2);
        }
        return true;
    }
    dgxt_lines_made_free(&made);
    o->kind   = WANT_COMPILE;
    o->text.n = 0;
    char line[16];
    snprintf(line, sizeof line, "%u: ", (unsigned)err.line);
    bputs(&o->text, line);
    bputs(&o->text, err.text);
    o->nomem = !strcmp(err.text, "out of memory");
    return false;
}

/*
 * The modules of a case before its last, each compiled, loaded and run to
 * its end in turn: false when one of them fails, its error the outcome,
 * and an error ends the case.
 */
static bool run_first(const case_t *c, dgx_tcl_t *tcl, dgx_tcl_memory_t *m, uint8_t **modules, size_t *sizes, const dgxt_unit_t **units, outcome_t *o,
                      dgxt_line_table_t **tables)
{
    for (uint32_t i = 0; i + 1 < c->nmodules; i++) {
        dgx_tcl_unit_t unit;
        if (i && !compile_module(c, i, m, units, &modules[i], &sizes[i], o, tables)) return false;
        if (dgx_tcl_load(tcl, modules[i], sizes[i], &unit) != DGX_TCL_OK || dgx_tcl_start(tcl, &unit, CASE_CELLS) != DGX_TCL_OK) {
            /* refused, told to the error function, or out of memory */
            if (o->kind != WANT_ERROR) {
                o->text.n = 0;
                bputs(&o->text, "out of memory");
            }
            o->nomem = strstr(o->text.s, "out of memory") != NULL;
            o->kind  = WANT_ERROR;
            return false;
        }
        drive(tcl);
        if (o->kind == WANT_ERROR) return false;
        units[i] = &dgxt_module_of(&unit)->unit;
    }
    return c->nmodules == 1 || compile_module(c, c->nmodules - 1, m, units, &modules[c->nmodules - 1], &sizes[c->nmodules - 1], o, tables);
}

/* -nolines: the places in a text turned into lines by the tables of the modules */
static void lines_back(dgxt_line_table_t *const *tables, uint32_t n, buf_t *b)
{
    buf_t back = {0};
    dgxt_lines_resolve(tables, n, b->s, b->n, put_table, &back, NULL, NULL);
    bputs(&back, "");
    free(b->s);
    *b = back;
}

/*
 * Compiles and runs a case with memory m: as a context run here, which
 * gives the result of the script, or with public set through the calls a
 * program makes, dgx_tcl_start(), dgx_tcl_step() and the function of
 * errors, which give no result. The modules before the last run so both
 * ways.
 */
static void run(const case_t *c, dgx_tcl_memory_t *m, bool public, outcome_t *o)
{
    uint8_t           *modules[MODULES_MAX] = {NULL};
    size_t             sizes[MODULES_MAX]   = {0};
    const dgxt_unit_t *units[MODULES_MAX]   = {NULL};
    dgxt_line_table_t *tables[MODULES_MAX]  = {NULL};
    if (!compile_module(c, 0, m, units, &modules[0], &sizes[0], o, tables)) {
        o->compile_peak = m->peak;
        return;
    }
    /* the last module, once it is compiled; it is the first of a case of one */
    uint8_t *const *last      = &modules[c->nmodules - 1];
    const size_t   *last_size = &sizes[c->nmodules - 1];
    /* from here the peak is that of the run, the module held all along */
    size_t with_module = m->used;
    o->compile_peak    = m->peak;
    m->peak            = m->used;
    dgx_tcl_t              tcl;
    const dgx_tcl_config_t config = {
        .memory = m, .stack_cells = CASE_CELLS, .uptime_us = fake_uptime, .output = put_output, .error = put_error, .arg = o};
    dgx_tcl_unit_t unit;
    cmds_state_t   state;
    inst_state_t   inst;
    obj_state_t    obj;
    fake_now = 0;
    dgx_tcl_init(&tcl, &config);
    if (c->bare) tcl.compiler = NULL;
    dgxt_ctx_t *x = NULL;
    if ((with_cmds && (with_inst ? inst_add(&tcl, &inst) : cmds_add(&tcl, &state)) != DGX_TCL_OK) ||
        (with_obj && obj_add(&tcl, &obj) != DGX_TCL_OK)) {
        /* told to the program as an error: out of memory */
        o->nomem = true;
    } else if (!run_first(c, &tcl, m, modules, sizes, units, o, tables)) {
        /* a module before the last failed, or the last did not compile: the outcome is set */
    } else if (public) {
        o->kind      = WANT_RESULT;
        o->no_result = true;
        if (dgx_tcl_load(&tcl, *last, *last_size, &unit) != DGX_TCL_OK || dgx_tcl_start(&tcl, &unit, CASE_CELLS) != DGX_TCL_OK) {
            o->kind   = WANT_ERROR;
            o->nomem  = true;
            o->text.n = 0;
            bputs(&o->text, "out of memory");
        } else drive(&tcl);
    } else if (dgx_tcl_load(&tcl, *last, *last_size, &unit) != DGX_TCL_OK || !(x = dgxt_ctx_new(&tcl, dgxt_module_of(&unit), CASE_CELLS))) {
        o->kind  = WANT_ERROR;
        o->nomem = true;
        bputs(&o->text, "out of memory");
    } else {
        /* the context of the case is its own: the interpreter only takes it out of its list when it ends */
        x->kept = true;
        dgxt_ctx_add(&tcl, x);
        drive(&tcl);
        if (o->kind == WANT_ERROR) {
            /* a script of after or of an event ended with an error, which the program was told of: it is the outcome */
        } else if (x->state != DGXT_CTX_DONE) {
            o->kind = WANT_ERROR;
            bputs(&o->text, "(the script did not end)");
        } else {
            dgxt_text_t t;
            o->kind = x->code == DGX_TCL_OK ? WANT_RESULT : WANT_ERROR;
            if (dgxt_text_of(m, x->result, &t) == DGXT_OK) bput(&o->text, t.bytes, t.len);
            else bputs(&o->text, "out of memory");
        }
        /* one that has not ended is still in the list, and goes with the interpreter */
        if (x->state == DGXT_CTX_DONE) dgxt_ctx_free(x);
    }
    if (with_cmds && !with_inst) cmds_release(&tcl, &state);
    dgx_tcl_deinit(&tcl);
    /* every node made was let go: an instance destroyed or at the end of the interpreter, one without a path by the set */
    if (with_inst) inst_release(&inst);
    if (with_inst && inst.made != inst.freed) {
        o->kind   = WANT_ERROR;
        o->text.n = 0;
        bputs(&o->text, "(a node was not let go)");
    }
    o->run_peak = m->peak - with_module;
    for (uint32_t i = 0; i < c->nmodules; i++)
        if (modules[i]) dgxt_free(m, modules[i], sizes[i]);
    /* the tables in the order of the modules, as many as were compiled */
    uint32_t ntables = 0;
    while (ntables < c->nmodules && tables[ntables])
        ntables++;
    if (ntables) {
        lines_back(tables, ntables, &o->text);
        lines_back(tables, ntables, &o->output);
    }
    for (uint32_t i = 0; i < ntables; i++)
        dgxt_lines_free(tables[i]);
}

static void trim_newlines(buf_t *b)
{
    while (b->n && b->s[b->n - 1] == '\n')
        b->s[--b->n] = 0;
}

/* whether a run gave what the case wants */
static bool matches(const case_t *c, outcome_t *o)
{
    if (o->kind != c->want) return false;
    trim_newlines(&o->output);
    if (strcmp(o->output.s, c->output.s ? c->output.s : "")) return false;
    const char *got = o->text.s, *want = c->expect.s ? c->expect.s : "";
    if (o->no_result && c->want == WANT_RESULT) return true;
    if (c->want == WANT_COMPILE) {
        /* the line is checked when the case gives it */
        if (!(want[0] >= '0' && want[0] <= '9')) got = strstr(got, ": ") + 2;
    }
    return !strcmp(got, want);
}

static const char *const want_names[] = {"result", "error", "compile error"};

static void report(const case_t *c, const char *how, const outcome_t *o)
{
    fprintf(stderr, "%s:%d: case %s (%s): wants %s \"%s\"", c->file, c->line, c->name, how, want_names[c->want], c->expect.s ? c->expect.s : "");
    if (c->output.n) fprintf(stderr, " and output \"%s\"", c->output.s);
    fprintf(stderr, "\n    gives %s \"%s\"", want_names[o->kind], o->text.s);
    if (o->output.n) fprintf(stderr, " and output \"%s\"", o->output.s);
    fprintf(stderr, "\n");
}

static int cases_run;

/* a run with memory that has to come back whole */
static bool run_checked(const case_t *c, dgx_tcl_memory_t *m, bool public, const char *how, dgx_tcl_block_t *block)
{
    outcome_t o;
    outcome_init(&o);
    run(c, m, public, &o);
    bool good = matches(c, &o);
    if (!good) report(c, how, &o);
    if (m->used || m->pages) {
        fprintf(stderr, "%s:%d: case %s (%s): %zu bytes%s not given back\n", c->file, c->line, c->name, how, m->used, m->pages ? " and pages" : "");
        good = false;
    }
    size_t free_bytes, largest;
    if (block && !dgxt_block_check(block, &free_bytes, &largest)) {
        fprintf(stderr, "%s:%d: case %s (%s): the block is spoiled\n", c->file, c->line, c->name, how);
        good = false;
    } else if (block && free_bytes != largest) {
        fprintf(stderr, "%s:%d: case %s (%s): the block has not all its memory back\n", c->file, c->line, c->name, how);
        good = false;
    }
    if (verbose && good) printf("%s: ok (%s)\n", c->name, how);
    if (show_peak && !strcmp(how, "malloc")) {
        printf("%s:%d: case %s: peak %zu compiling, %zu running\n", c->file, c->line, c->name, o.compile_peak, o.run_peak);
        if (npeaks == peaks_room) {
            peaks_room = peaks_room ? peaks_room * 2 : 1024;
            for (int i = 0; i < 2; i++)
                if (!(peaks[i] = realloc(peaks[i], peaks_room * sizeof *peaks[i]))) abort();
        }
        peaks[0][npeaks]   = o.compile_peak;
        peaks[1][npeaks++] = o.run_peak;
    }
    outcome_free(&o);
    return good;
}

/*
 * The case with memory failing at each allocation in turn, run both ways. A
 * run that met the failure must give the right outcome, or out of memory
 * in its result, its error or its output. No run may crash or keep memory.
 */
static bool run_faulty(const case_t *c)
{
    for (size_t n = 1;; n++) {
        bool failed = false;
        for (int public = 0; public < 2; public++) {
            faulty_t         f = {0, n, false};
            dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
            outcome_t        o;
            outcome_init(&o);
            run(c, &m, public, &o);
            bool good = matches(c, &o);
            if (!good && f.failed) good = o.nomem || strstr(o.text.s, "out of memory") || strstr(o.output.s, "out of memory");
            char how[64];
            snprintf(how, sizeof how, "allocation %zu fails%s", n, public ? ", calls of a program" : "");
            if (!good) report(c, how, &o);
            if (m.used || m.pages) {
                fprintf(stderr, "%s:%d: case %s (%s): %zu bytes%s not given back\n", c->file, c->line, c->name, how, m.used,
                        m.pages ? " and pages" : "");
                good = false;
            }
            outcome_free(&o);
            if (!good) return false;
            failed = failed || f.failed;
        }
        if (!failed) {
            if (verbose) printf("%s: ok (memory failing at each of %zu allocations)\n", c->name, n - 1);
            return true;
        }
    }
}

/* -nolines: whether a case tells -errorline, which is a place in the module then */
static bool tells_errorline(const case_t *c)
{
    const buf_t *parts[] = {&c->script, &c->expect, &c->output};
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++)
        if (parts[i]->s && strstr(parts[i]->s, "errorline")) return true;
    return false;
}

static void run_case(const case_t *c, bool oom)
{
    static uint8_t *block_mem;
    if (nolines && tells_errorline(c)) {
        skipped++;
        return;
    }
    /* bounded, so that a case that grows without end ends with "out of memory" */
    dgx_tcl_memory_t heap = DGX_TCL_MEMORY_HEAP(64u << 20);
    cases_run++;
    bool good = run_checked(c, &heap, false, "malloc", NULL);
    good      = run_checked(c, &heap, true, "calls of a program", NULL) && good;
    if (!block_mem) block_mem = malloc(BLOCK_SIZE);
    dgx_tcl_block_t *block = dgx_tcl_block_init(block_mem, BLOCK_SIZE);
    dgx_tcl_memory_t fixed = DGX_TCL_MEMORY_BLOCK(block, 0);
    good                   = run_checked(c, &fixed, false, "block", block) && good;
    if (oom) good = run_faulty(c) && good;
    if (!good) failures++;
}

/* ---- Reading cases ------------------------------------------------------ */

static char *read_file(const char *name)
{
    FILE *f = fopen(name, "rb");
    if (!f) {
        perror(name);
        exit(1);
    }
    buf_t  b = {0};
    char   chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0)
        bput(&b, chunk, n);
    fclose(f);
    if (!b.s) bputs(&b, "");
    return b.s;
}

static void case_clear(case_t *c)
{
    free(c->script.s);
    free(c->expect.s);
    free(c->output.s);
    memset(c, 0, sizeof *c);
}

/* the empty lines at the end of a part of a case are not part of it */
static void trim_part(buf_t *b, bool newline)
{
    trim_newlines(b);
    if (newline && b->n) bputs(b, "\n");
}

static int run_file(const char *file, bool oom, const char *only)
{
    char  *text   = read_file(file);
    case_t c      = {0};
    int    lineno = 0, part = 0; /* part: 0 none, 1 script, 2 expectation, 3 output */
    bool   have = false;
    for (char *line = text, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        lineno++;
        if (!strncmp(line, "### ", 4)) {
            if (have) {
                trim_part(&c.script, true);
                trim_part(&c.output, false);
                if (!only || !strcmp(only, c.name)) run_case(&c, oom);
                case_clear(&c);
            }
            have      = true;
            c.file    = file;
            c.line    = lineno;
            part      = 1;
            char *end = strchr(line + 4, ':');
            if (end) *end = 0;
            char *bare = strstr(line + 4, " [no compiler]");
            if (bare) memmove(bare, bare + 14, strlen(bare + 14) + 1), c.bare = true;
            char *tag = strstr(line + 4, " [dgx]");
            if (tag) *tag = 0, c.dgx = true;
            snprintf(c.name, sizeof c.name, "%s", line + 4);
            bputs(&c.script, "");
            c.nmodules = 1;
            continue;
        }
        if (!have) continue;
        if (part <= 2 && (!strncmp(line, ">>>", 3) || !strncmp(line, "!!!", 3) || !strncmp(line, "!!c", 3))) {
            want_t w = line[0] == '>' ? WANT_RESULT : line[2] == 'c' ? WANT_COMPILE : WANT_ERROR;
            if (part == 2 && w != c.want) {
                fprintf(stderr, "%s:%d: a case wants one outcome\n", file, lineno);
                failures++;
            }
            if (part == 2) bputs(&c.expect, "\n");
            else bputs(&c.expect, "");
            c.want = w;
            part   = 2;
            bputs(&c.expect, line[3] == ' ' ? line + 4 : line + 3);
            continue;
        }
        if (part <= 2 && !strcmp(line, "---")) {
            part = 3;
            bputs(&c.output, "");
            continue;
        }
        if (part == 1 && !strcmp(line, "===")) {
            if (c.nmodules < MODULES_MAX) c.starts[c.nmodules++] = (uint32_t)c.script.n;
            else {
                fprintf(stderr, "%s:%d: a case of more than %d modules\n", file, lineno, MODULES_MAX);
                failures++;
            }
        } else if (part == 1) {
            bputs(&c.script, line);
            bputs(&c.script, "\n");
        } else if (part == 3) {
            if (c.output.n) bputs(&c.output, "\n");
            bputs(&c.output, line);
        } else if (*line) {
            fprintf(stderr, "%s:%d: a line after the expectation of a case\n", file, lineno);
            failures++;
        }
    }
    if (have) {
        trim_part(&c.script, true);
        trim_part(&c.output, false);
        if (!only || !strcmp(only, c.name)) run_case(&c, oom);
    }
    case_clear(&c);
    free(text);
    return 0;
}

static int compare_sizes(const void *a, const void *b)
{
    size_t x = *(const size_t *)a, y = *(const size_t *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv)
{
    bool        oom  = false;
    const char *only = NULL;
    int         i    = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-v")) verbose = true;
        else if (!strcmp(argv[i], "-oom")) oom = true;
        else if (!strcmp(argv[i], "-peak")) show_peak = true;
        else if (!strcmp(argv[i], "-nolines")) nolines = true;
        else if (!strcmp(argv[i], "-only") && i + 1 < argc) only = argv[++i];
        else if (!strcmp(argv[i], "-c") && i + 1 < argc) {
            /* the first gives the set; one after it more descriptions, of constants and enums */
            static char          text[16384];
            FILE                *f = fopen(argv[++i], "rb");
            size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
            dgxt_compile_error_t err;
            if (f) fclose(f);
            if (!with_cmds) dgxt_tcmd_init(&cmds, &cmds_memory);
            if (!n || !dgxt_tcmd_read(&cmds, argv[i], text, n, &err)) {
                fprintf(stderr, "%s:%u: %s\n", argv[i], (unsigned)err.line, n ? err.text : "cannot be read");
                return 2;
            }
            with_inst = with_inst || (!with_cmds && strstr(argv[i], "inst.tcmd") != NULL);
            with_obj  = with_obj || (with_cmds && strstr(argv[i], "obj.tcmd") != NULL);
            with_cmds = true;
        } else {
            fprintf(stderr, "usage: run_cases [-v] [-oom] [-peak] [-nolines] [-only name] [-c commands.tcmd]... file.cases ...\n");
            return 2;
        }
    }
    /* a run of one file names it, as make -j runs each file of cases on its own */
    const char *one = i == argc - 1 ? argv[i] : NULL;
    for (; i < argc; i++)
        run_file(argv[i], oom, only);
    if (with_cmds) dgxt_tcmd_free(&cmds);
    if (npeaks) {
        for (int i = 0; i < 2; i++) {
            qsort(peaks[i], npeaks, sizeof *peaks[i], compare_sizes);
            printf("run_cases: peak %s: the largest %zu, the median %zu\n", i ? "running" : "compiling", peaks[i][npeaks - 1], peaks[i][npeaks / 2]);
            free(peaks[i]);
        }
    }
    if (failures) {
        fprintf(stderr, "run_cases: %d of %d cases failed\n", failures, cases_run);
        return 1;
    }
    if (lines_memory.used) {
        fprintf(stderr, "run_cases: %zu bytes of the tables of lines not given back\n", lines_memory.used);
        return 1;
    }
    printf("run_cases: %s%s%d cases%s%s: ok", one ? one : "", one ? ", " : "", cases_run, oom ? ", memory failing at each allocation" : "",
           nolines ? ", without lines" : "");
    if (skipped) printf(", %d that tell -errorline left out", skipped);
    printf("\n");
    return 0;
}

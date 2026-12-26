/*
 * test_tcl_vm.c
 *
 *  The executor through the calls of a program: modules loaded and
 *  refused, scripts started and stepped, errors told to the program with
 *  their file and line and their chain of calls, with the text of the
 *  scripts and without it, several files of a module, procedures across
 *  modules, the stack of a context, constant texts of the program, and the
 *  memory given back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "check.h"
#include "dgx_tcl_priv.h"
#include "asan_cap.h"

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);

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
    if (out.s) out.s[0] = 0;
    if (errors.s) errors.s[0] = 0;
    if (infos.s) infos.s[0] = 0;
    nerrors = 0;
}

/* the options of the compiler: the text of the scripts kept in the module, or not */
static dgxt_compile_opts_t opts_text;

/* compiles files a.tcl, b.tcl, ... into one module */
static uint8_t *compile(const char *const *texts, size_t n, size_t *size)
{
    static const char *const names[] = {"a.tcl", "b.tcl", "c.tcl"};
    dgxt_source_t            src[3];
    dgxt_compile_error_t     err;
    uint8_t                 *module = NULL;
    for (size_t i = 0; i < n; i++)
        src[i] = (dgxt_source_t){names[i], texts[i], (uint32_t)strlen(texts[i])};
    if (!dgxt_compile(&memory, src, n, &opts_text, &module, size, &err)) {
        fprintf(stderr, "compiling: %s:%u: %s\n", names[err.file], (unsigned)err.line, err.text);
        return NULL;
    }
    return module;
}

static const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 200, .output = put_out, .error = put_error};

/* the files of one module run one after another, and an error is told with its file and line */
static void test_start_step(void)
{
    const char *texts[] = {"set x 1\nputs a$x\n", "puts b$x\nproc f {} {\n  error boom\n}\n", "f\nputs never\n"};
    size_t      size;
    uint8_t    *module = compile(texts, 3, &size);
    CHECK(module);
    if (!module) return;
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    reset();
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK);
    CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    /* a step at a time: the script stops after each call, of puts and of f, and goes on */
    int32_t r, calls = 0;
    while ((r = dgx_tcl_step(&tcl, 0, 1)) == 0)
        calls++;
    CHECK(r == -1 && calls >= 3);
    CHECK(out.s && !strcmp(out.s, "a1\nb1\n"));
    CHECK(nerrors == 1 && errors.s && !strcmp(errors.s, "b.tcl:3: boom\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == size);
    dgxt_free(&memory, module, size);
    CHECK(memory.used == 0);
}

/* a step is a jump back, a call or an exception: a loop stops after a turn, and an endless one gives the program its turn back */
static void test_steps(void)
{
    const char *texts[] = {"set i 0\nwhile {$i < 1000} {incr i}\nputs $i\nwhile 1 {}\n"};
    size_t      size;
    uint8_t    *module = compile(texts, 1, &size);
    if (!module) return;
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    /* the 1000 turns of the loop take 100 runs of 10 steps; the next run gets to puts */
    int32_t calls = 0;
    while (dgx_tcl_step(&tcl, 0, 10) == 0 && !out.n)
        calls++;
    CHECK(calls == 100 && out.s && !strcmp(out.s, "1000\n"));
    for (int i = 0; i < 10; i++)
        CHECK(dgx_tcl_step(&tcl, 0, 1000) == 0);
    dgx_tcl_deinit(&tcl);
    CHECK(nerrors == 0 && memory.used == size);
    dgxt_free(&memory, module, size);
    CHECK(memory.used == 0);
}

/*
 * A width or a precision of 2^31 in format: the field is written until
 * memory fails, which ends the command at once, not after 2^31 bytes not
 * written. The memory of the scripts is 1 MB here, as on a chip.
 */
static void test_long_field(void)
{
    const char *texts[] = {"foreach {f v} {%.2147483000f 1.5 %2147483000d 1 %-2147483000s x %02147483000.3e 1.5 %#.2147483000g 1.5} {\n"
                           "    puts [list [catch {format $f $v} m] $m]\n"
                           "}\n"};
    size_t      size;
    uint8_t    *module = compile(texts, 1, &size);
    if (!module) return;
    dgx_tcl_memory_t       small = DGX_TCL_MEMORY_HEAP(1u << 20);
    const dgx_tcl_config_t cfg   = {.memory = &small, .stack_cells = 200, .output = put_out, .error = put_error};
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    reset();
    dgx_tcl_init(&tcl, &cfg);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    clock_t t0 = clock();
    while (dgx_tcl_step(&tcl, 0, 1000) == 0)
        ;
    double seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (seconds > 1.0) {
        fprintf(stderr, "%s:%d: five fields of 2^31 bytes take %.2f s\n", __FILE__, __LINE__, seconds);
        ++check_failures;
    }
    CHECK(out.s && !strcmp(out.s, "1 {out of memory}\n1 {out of memory}\n1 {out of memory}\n1 {out of memory}\n1 {out of memory}\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(nerrors == 0 && small.used == 0);
    dgxt_free(&memory, module, size);
}

/* a module spoiled is refused, with the reason; one that is not divisible by 4 as well */
static void test_refused(void)
{
    const char *texts[] = {"set x 1\n"};
    size_t      size;
    uint8_t    *module = compile(texts, 1, &size);
    if (!module) return;
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    reset();
    dgx_tcl_init(&tcl, &config);
    char older[200], newer[200], takes[40];
    int  n = snprintf(takes, sizeof takes, "%d", DGXT_VERSION_MIN);
    if (DGXT_VERSION_MIN != DGXT_VERSION) snprintf(takes + n, sizeof takes - (size_t)n, " to %d", DGXT_VERSION);
    snprintf(older, sizeof older,
             "module refused: it is too old, of format %d, and this program takes %s: compile the script again, with the DGX of the program\n",
             DGXT_VERSION_MIN - 1, takes);
    snprintf(newer, sizeof newer,
             "module refused: it is too new, of format %d, and this program takes %s: build the program with the DGX that compiled the script, "
             "or a newer one\n",
             DGXT_VERSION + 1, takes);
    module[4] = DGXT_VERSION + 1;
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR && !unit.module);
    CHECK(nerrors == 1 && strstr(errors.s, newer));
    CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_ERROR);
    module[4] = DGXT_VERSION_MIN - 1;
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR && nerrors == 2 && strstr(errors.s, older));
    module[4] = DGXT_VERSION_MIN;
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK);
    module[4] = DGXT_VERSION;
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK);
    CHECK(dgx_tcl_start(&tcl, &unit, DGX_TCL_STACK_MAX + 1) == DGX_TCL_ERROR);
    dgx_tcl_deinit(&tcl);
    dgxt_free(&memory, module, size);
    CHECK(memory.used == 0);
}

/* the first instruction op of block b of a module, NULL when there is none */
static uint8_t *find_op(uint8_t *module, size_t size, uint32_t b, uint8_t op)
{
    dgxt_unit_t u;
    dgxt_insn_t in;
    if (!dgxt_unit_open(&memory, &u, module, size, NULL)) return NULL;
    uint8_t *code = module + u.blocks[b].code;
    for (uint32_t pc = 0; pc < u.blocks[b].size && dgxt_insn_decode(code, u.blocks[b].size, pc, &in); pc += in.len)
        if (in.op == op) return code + pc;
    return NULL;
}

/* whether a module of a script, with n bytes from at of instruction op of block b made v, is refused with the reason why */
static bool refused_as(const char *script, uint32_t b, uint8_t op, uint32_t at, const uint8_t *v, size_t n, const char *why)
{
    const char    *texts[] = {script};
    size_t         size;
    uint8_t       *module = compile(texts, 1, &size), *p = module ? find_op(module, size, b, op) : NULL;
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    if (!p) {
        if (module) dgxt_free(&memory, module, size);
        return false;
    }
    memcpy(p + at, v, n);
    reset();
    dgx_tcl_init(&tcl, &config);
    bool ok = dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR && nerrors == 1 && strstr(errors.s, why);
    dgx_tcl_deinit(&tcl);
    dgxt_free(&memory, module, size);
    return ok && memory.used == 0;
}

/* the pieces of 512 bytes and more the interpreter takes, which a list of 128 elements is */
static size_t large;

static void *large_alloc(void *arg, size_t size)
{
    (void)arg;
    /* a pair of pages of small pieces is none */
    large += size >= 512 && !(DGXT_PAGES && size == 2 * DGXT_PAGE_SIZE);
    return malloc(size);
}

static void large_free(void *arg, void *ptr, size_t size)
{
    (void)arg, (void)size;
    free(ptr);
}

/* the large pieces a script takes as it runs */
static size_t large_pieces(const char *script)
{
    const char      *texts[] = {script};
    size_t           size;
    uint8_t         *module = compile(texts, 1, &size);
    dgx_tcl_memory_t m      = {.alloc = large_alloc, .free = large_free};
    dgx_tcl_config_t cfg    = config;
    dgx_tcl_t        tcl;
    dgx_tcl_unit_t   unit;
    if (!module) return SIZE_MAX;
    cfg.memory = &m;
    reset();
    large = 0;
    dgx_tcl_init(&tcl, &cfg);
    if (dgx_tcl_load(&tcl, module, size, &unit) != DGX_TCL_OK || dgx_tcl_start(&tcl, &unit, 0) != DGX_TCL_OK) large = SIZE_MAX;
    while (large != SIZE_MAX && dgx_tcl_step(&tcl, 0, 1000) == 0) {
    }
    dgx_tcl_deinit(&tcl);
    dgxt_free(&memory, module, size);
    CHECK(nerrors == 0 && m.used == 0);
    return large;
}

/*
 * A value only its variable holds is changed in place by the commands that write the variable: 1000 writes of a list
 * of 128 elements take no copy of it, but for the list made, a copy of an element that two lists share, or the growth
 * of a list. A value another variable holds too is copied at the first write.
 */
static void test_in_place(void)
{
    CHECK(large_pieces("set s [lrepeat 128 x]\nfor {set i 0} {$i < 1000} {incr i} {lset s [expr {$i % 128}] y}\n") <= 2);
    CHECK(large_pieces("proc p {} {set s [lrepeat 128 x]; for {set i 0} {$i < 1000} {incr i} {lset s [expr {$i % 128}] y}}\np\n") <= 2);
    CHECK(large_pieces("proc p {} {set s [lrepeat 4 [lrepeat 128 x]]; for {set i 0} {$i < 1000} {incr i} {lset s 1 [expr {$i % 128}] y}}\np\n") <= 3);
    CHECK(large_pieces("proc p {} {set s [lrepeat 128 x]; upvar 0 s t; for {set i 0} {$i < 1000} {incr i} {lset t end y}}\np\n") <= 2);
    CHECK(large_pieces("struct pt {a b}\nproc p {} {set q [pt [lrepeat 128 x] 0]; for {set i 0} {$i < 1000} {incr i} {lset q(a) 5 $i}}\np\n") <= 2);
    CHECK(
        large_pieces("struct pt {a b}\nproc p {} {set q [pt [lrepeat 128 x] {}]; for {set i 0} {$i < 1000} {incr i} {dict set q(b) [expr {$i % 64}] "
                     "$i}}\np\n") <= 12);
    CHECK(large_pieces("proc p {} {set d {}; for {set i 0} {$i < 1000} {incr i} {dict set d [expr {$i % 100}] $i}}\np\n") <= 12);
    CHECK(large_pieces("proc p {} {set s {}; for {set i 0} {$i < 1000} {incr i} {lappend s $i}}\np\n") <= 12);
    /* shared: the first write copies, the rest change the copy */
    CHECK(large_pieces("proc p {} {set s [lrepeat 128 x]; set t $s; for {set i 0} {$i < 1000} {incr i} {lset s 7 $i}}\np\n") <= 3);
}

/* the short forms of a pause and of an operator of a float constant, spoiled: flags it does not have, a NaN */
static void test_refused_forms(void)
{
    static const uint8_t flags[] = {4}, nan[] = {0, 0, 0xc0, 0x7f};
    CHECK(refused_as("proc p {} {after 5; return}\n", 1, DGXT_I_PAUSE, 1, flags, 1, "module refused: bad flags (block 1, address 0)"));
    CHECK(refused_as("proc p {f} {expr {$f * 0.5}}\n", 1, DGXT_I_MUL_KF, 1, nan, 4, "module refused: bad float (block 1, address 2)"));
}

/* an output and an error function that try to run, load, start and end the interpreter they are called from */
static dgx_tcl_t     *nested_tcl;
static dgx_tcl_unit_t nested_unit;
static int            nested_tries;

static void try_nested(void)
{
    if (nested_tries++) return;
    CHECK(dgx_tcl_step(nested_tcl, 0, 10) == -1 && dgx_tcl_start(nested_tcl, &nested_unit, 0) == DGX_TCL_ERROR);
    CHECK(dgx_tcl_load(nested_tcl, nested_unit.module->unit.base, nested_unit.module->unit.size, &nested_unit) == DGX_TCL_ERROR);
    dgx_tcl_deinit(nested_tcl);
}

static void nested_out(void *arg, const char *text, size_t len)
{
    put_out(arg, text, len);
    try_nested();
}

static void nested_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    put_error(arg, message, file, line, info);
    try_nested();
}

/*
 * The output and the error functions run inside the interpreter, which they must not run, load, start or end: those
 * calls are refused, the error function told why, and the scripts go on.
 */
static void test_inside_output(void)
{
    const char *texts[] = {"puts a\nputs b\nerror c\n"};
    size_t      size;
    uint8_t    *module = compile(texts, 1, &size);
    if (!module) return;
    for (int which = 0; which < 2; which++) {
        dgx_tcl_config_t cfg = config;
        dgx_tcl_t        tcl;
        if (which) cfg.error = nested_error;
        else cfg.output = nested_out;
        reset();
        nested_tcl   = &tcl;
        nested_tries = 0;
        dgx_tcl_init(&tcl, &cfg);
        CHECK(dgx_tcl_load(&tcl, module, size, &nested_unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &nested_unit, 0) == DGX_TCL_OK);
        CHECK(dgx_tcl_step(&tcl, 0, 1000) == -1 && out.s && !strcmp(out.s, "a\nb\n"));
        CHECK(errors.s && strstr(errors.s, "dgx_tcl_step() refused: called from the output or the error function\n") &&
              strstr(errors.s, "dgx_tcl_start() refused: called from the output or the error function\n") &&
              strstr(errors.s, "dgx_tcl_load() refused: called from the output or the error function\n") &&
              strstr(errors.s, "dgx_tcl_deinit() refused: called from the output or the error function\n") && strstr(errors.s, "a.tcl:3: c\n"));
        dgx_tcl_deinit(&tcl);
        CHECK(memory.used == size);
    }
    dgxt_free(&memory, module, size);
}

/* the procedures an interpreter has, for the compiler of another module */
static bool known(void *arg, const char *name, size_t len)
{
    return dgxt_command_find(arg, name, len) != NULL;
}

/*
 * A procedure of one module is called from another, compiled later and
 * told of it; a procedure defined again keeps its entry, so a call linked
 * before finds the new one.
 */
static void test_modules(void)
{
    const char          *one[] = {"proc g {} {return one}\nproc h {} {g}\nputs [h]\n"};
    const char          *two   = "proc g {} {return two}\nputs [h]\n";
    size_t               s1, s2;
    uint8_t             *m1 = compile(one, 1, &s1), *m2 = NULL;
    dgxt_source_t        src = {"b.tcl", two, (uint32_t)strlen(two)};
    dgxt_compile_error_t err;
    dgx_tcl_t            tcl;
    dgx_tcl_unit_t       u1, u2;
    if (!m1) return;
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_load(&tcl, m1, s1, &u1) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u1, 0) == DGX_TCL_OK);
    CHECK(dgx_tcl_step(&tcl, 0, 1000) == -1);
    CHECK(dgxt_command_find(&tcl, "h", 1) && dgxt_command_find(&tcl, "::g", 3) && !dgxt_command_find(&tcl, "x", 1));
    /* a compiler that is not told of h does not know it */
    CHECK(!dgxt_compile(&memory, &src, 1, NULL, &m2, &s2, &err) && !strcmp(err.text, "invalid command name \"h\""));
    const dgxt_compile_opts_t opts = {.known = known, .arg = &tcl};
    CHECK(dgxt_compile(&memory, &src, 1, &opts, &m2, &s2, &err));
    CHECK(dgx_tcl_load(&tcl, m2, s2, &u2) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u2, 0) == DGX_TCL_OK);
    CHECK(dgx_tcl_step(&tcl, 0, 1000) == -1);
    CHECK(out.s && !strcmp(out.s, "one\ntwo\n") && nerrors == 0);
    dgx_tcl_deinit(&tcl);
    dgxt_free(&memory, m1, s1);
    dgxt_free(&memory, m2, s2);
    CHECK(memory.used == 0);
}

/* ---- Libraries: modules that call the procedures of other modules ------- */

/* a module compiled from one file knowing the procedures and the structs of units, or NULL with the error in *err */
static uint8_t *compile_with(const char *name, const char *text, const dgxt_unit_t *const *units, uint32_t nunits, size_t *size,
                             dgxt_compile_error_t *err)
{
    const dgxt_compile_opts_t opts   = {.units = units, .nunits = nunits};
    dgxt_source_t             src    = {name, text, (uint32_t)strlen(text)};
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&memory, &src, 1, &opts, &module, size, err)) return NULL;
    return module;
}

/* a module loaded and run to its end, its errors told; false when it is refused */
static bool load_run_module(dgx_tcl_t *tcl, const uint8_t *module, size_t size)
{
    dgx_tcl_unit_t unit;
    if (dgx_tcl_load(tcl, module, size, &unit) != DGX_TCL_OK) return false;
    CHECK(dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK);
    while (dgx_tcl_step(tcl, 0, 1000) == 0) {
    }
    return true;
}

static const char lib_text[] = "proc blink {pin {times 3} args} { return \"blink $pin $times [llength $args]\" }\n"
                               "proc twice {x} { expr {$x * 2} }\n"
                               "struct point {x {y 0}}\n"
                               "set shared 5\n";

/*
 * A library of procedures, compiled alone, and modules compiled knowing
 * it, as dgx_tclc -m makes them: they call its procedures and its struct
 * and read its global variables, each module being loaded after it; a
 * procedure one of them defines again replaces the library's for all.
 */
static void test_library(void)
{
    dgxt_compile_error_t err;
    dgxt_unit_t          lib_unit, user_unit;
    size_t               s_lib, s1, s2;
    uint8_t             *lib = compile_with("lib.tcl", lib_text, NULL, 0, &s_lib, &err);
    CHECK(lib && dgxt_unit_open(&memory, &lib_unit, lib, s_lib, NULL));
    if (!lib) return;
    const dgxt_unit_t *units[2] = {&lib_unit};

    /* without the library the calls are unknown commands */
    const char *one = "proc show {} { return [twice 5] }\n"
                      "puts [list [blink 4] [::blink 4 5 6 7] [show] $shared]\n"
                      "set p [point 1]\nputs $p(x)/$p(y)\n";
    CHECK(!compile_with("one.tcl", one, NULL, 0, &s1, &err) && !strcmp(err.text, "invalid command name \"twice\"") && err.line == 1);
    uint8_t *m1 = compile_with("one.tcl", one, units, 1, &s1, &err);
    CHECK(m1 && dgxt_unit_open(&memory, &user_unit, m1, s1, NULL));
    if (!m1) return;

    /* the module keeps the procedures of the library it calls, as written, with their signatures, and nothing of the struct */
    uint32_t procs = 0;
    for (uint32_t n = 0; n < user_unit.head->nnames; n++) {
        const dgxt_ustr_t *name = dgxt_unit_str(&user_unit, user_unit.names[n].name);
        if (user_unit.names[n].kind != DGXT_NAME_PROC) continue;
        procs++;
        if (name->len == 5 && !memcmp(dgxt_ustr_bytes(name), "twice", 5)) CHECK(user_unit.names[n].sig == DGXT_PROC_SIG(1, 1, 0));
        else CHECK(user_unit.names[n].sig == DGXT_PROC_SIG(3, 1, 1));
    }
    CHECK(procs == 3);

    /* a second module knows the first as well, and defines a procedure of the library again */
    units[1]        = &user_unit;
    const char *two = "proc twice {x} { expr {$x * 3} }\nputs [show]\n";
    uint8_t    *m2  = compile_with("two.tcl", two, units, 2, &s2, &err);
    CHECK(m2);
    if (!m2) return;

    dgx_tcl_t tcl;
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(load_run_module(&tcl, lib, s_lib) && load_run_module(&tcl, m1, s1) && load_run_module(&tcl, m2, s2));
    CHECK(out.s && !strcmp(out.s, "{blink 4 3 0} {blink 4 5 2} 10 5\n1/0\n15\n") && nerrors == 0);
    dgx_tcl_deinit(&tcl);

    /* loaded before the library, the module is refused, with the name of the first procedure it misses */
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(!load_run_module(&tcl, m1, s1) && nerrors == 1 &&
          !strcmp(errors.s, ":0: module refused: it calls the procedure \"twice\", which no module loaded before it defines\n"));
    /* a module loaded that defines none of them does not help, the library does */
    CHECK(!load_run_module(&tcl, m2, s2) && nerrors == 2);
    CHECK(load_run_module(&tcl, lib, s_lib) && load_run_module(&tcl, m1, s1) && load_run_module(&tcl, m2, s2) && nerrors == 2);
    dgx_tcl_deinit(&tcl);

    /* the library loaded but not run: the module loads, and its calls find no procedure yet, as in Tcl */
    reset();
    dgx_tcl_init(&tcl, &config);
    dgx_tcl_unit_t unit;
    CHECK(dgx_tcl_load(&tcl, lib, s_lib, &unit) == DGX_TCL_OK && load_run_module(&tcl, m1, s1));
    CHECK(nerrors == 1 && !strcmp(errors.s, "one.tcl:2: invalid command name \"blink\"\n"));
    dgx_tcl_deinit(&tcl);

    dgxt_free(&memory, m2, s2);
    dgxt_free(&memory, m1, s1);
    dgxt_free(&memory, lib, s_lib);
    CHECK(memory.used == 0);
}

/*
 * A module that calls many procedures of a library of many: the loading
 * finds them in time that grows with the procedures and the names, not
 * with their product.
 */
static void test_library_many(void)
{
    const int            N = 20000;
    dgxt_compile_error_t err;
    dgxt_unit_t          lib_unit;
    size_t               s_lib, s_user, cap = (size_t)N * 64;
    char                *lib_text = malloc(cap), *user_text = malloc(cap);
    size_t               nl = 0, nu = 0;
    /* names of one length that differ at their ends, each called in the order it was defined, a thousand calls a procedure */
    for (int i = 0; i < N; i++) {
        nl += (size_t)snprintf(lib_text + nl, cap - nl, "proc a_procedure_of_a_large_library_%06d {} {}\n", i);
        if (i % 1000 == 0) nu += (size_t)snprintf(user_text + nu, cap - nu, "%sproc u%d {} {\n", i ? "}\n" : "", i);
        nu += (size_t)snprintf(user_text + nu, cap - nu, "a_procedure_of_a_large_library_%06d\n", i);
    }
    nu += (size_t)snprintf(user_text + nu, cap - nu, "}\n");
    uint8_t *lib = compile_with("lib.tcl", lib_text, NULL, 0, &s_lib, &err);
    CHECK(lib && dgxt_unit_open(&memory, &lib_unit, lib, s_lib, NULL));
    const dgxt_unit_t *units[] = {&lib_unit};
    uint8_t           *user    = lib ? compile_with("user.tcl", user_text, units, 1, &s_user, &err) : NULL;
    CHECK(user);
    if (lib && user) {
        dgx_tcl_t      tcl;
        dgx_tcl_unit_t lu, uu;
        reset();
        dgx_tcl_init(&tcl, &config);
        CHECK(dgx_tcl_load(&tcl, lib, s_lib, &lu) == DGX_TCL_OK);
        clock_t t0 = clock();
        CHECK(dgx_tcl_load(&tcl, user, s_user, &uu) == DGX_TCL_OK && nerrors == 0);
        double seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
        if (seconds > 0.25) {
            fprintf(stderr, "%s:%d: a module that calls %d procedures of a library of %d loads in %.2f s\n", __FILE__, __LINE__, N, N, seconds);
            ++check_failures;
        }
        dgx_tcl_deinit(&tcl);
    }
    if (user) dgxt_free(&memory, user, s_user);
    if (lib) dgxt_free(&memory, lib, s_lib);
    free(lib_text);
    free(user_text);
    CHECK(memory.used == 0);
}

/*
 * Many objects new makes, each holding the one before: the making of one
 * and the end of the interpreter, which lets them go the last made first,
 * take no longer as more objects live.
 */
static void test_many_objects(void)
{
    const int            N      = 40000;
    static const char    text[] = "oo::class create Node {variable next; constructor {n} {set next $n}}\n"
                                  "set head {}\nfor {set i 0} {$i < 40000} {incr i} {set head [Node new $head]}\nputs $head\n";
    dgxt_compile_error_t err;
    size_t               size;
    uint8_t             *module = compile_with("nodes.tcl", text, NULL, 0, &size, &err);
    CHECK(module);
    if (!module) return;
    dgx_tcl_t tcl;
    reset();
    dgx_tcl_init(&tcl, &config);
    clock_t t0 = clock();
    CHECK(load_run_module(&tcl, module, size) && out.s && !strcmp(out.s, "Node#40000\n") && nerrors == 0);
    dgx_tcl_deinit(&tcl);
    double seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (seconds > 1.0) {
        fprintf(stderr, "%s:%d: %d objects made and let go in %.2f s\n", __FILE__, __LINE__, N, seconds);
        ++check_failures;
    }
    dgxt_free(&memory, module, size);
    CHECK(memory.used == 0);
}

/*
 * A library compiled again with other parameters: a module compiled
 * against the old one is refused, with both signatures; the last module
 * loaded that defines the procedure decides, as its proc is the one that
 * runs last.
 */
static void test_library_changed(void)
{
    static const char    lib2_text[] = "proc twice {x {y 2}} { expr {$x * $y} }\nproc blink {pin} { return $pin }\n";
    dgxt_compile_error_t err;
    dgxt_unit_t          lib_unit;
    size_t               s_lib, s_lib2, s_user;
    uint8_t *lib = compile_with("lib.tcl", lib_text, NULL, 0, &s_lib, &err), *lib2 = compile_with("lib2.tcl", lib2_text, NULL, 0, &s_lib2, &err);
    CHECK(lib && lib2 && dgxt_unit_open(&memory, &lib_unit, lib, s_lib, NULL));
    if (!lib || !lib2) return;
    const dgxt_unit_t *units[] = {&lib_unit};
    uint8_t           *user    = compile_with("user.tcl", "puts [twice 4]\n", units, 1, &s_user, &err);
    CHECK(user);
    if (!user) return;

    dgx_tcl_t tcl;
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(load_run_module(&tcl, lib2, s_lib2) && !load_run_module(&tcl, user, s_user));
    CHECK(nerrors == 1 && !strcmp(errors.s, ":0: module refused: it was compiled against the procedure \"twice\" of 1 parameter, and the one "
                                            "loaded has 2 parameters, 1 optional\n"));
    /* the library loaded after the other: its procedure is the one the module was compiled against */
    CHECK(load_run_module(&tcl, lib, s_lib) && load_run_module(&tcl, user, s_user) && out.s && !strcmp(out.s, "8\n"));
    /* and the other loaded again after both: refused once more */
    CHECK(load_run_module(&tcl, lib2, s_lib2) && !load_run_module(&tcl, user, s_user) && nerrors == 2);
    dgx_tcl_deinit(&tcl);

    /* the texts of the signatures */
    char text[DGXT_SIG_TEXT_MAX];
    dgxt_proc_sig_text(DGXT_PROC_SIG(0, 0, 0), text);
    CHECK(!strcmp(text, "no parameters"));
    dgxt_proc_sig_text(DGXT_PROC_SIG(1, 0, 1), text);
    CHECK(!strcmp(text, "args alone"));
    dgxt_proc_sig_text(DGXT_PROC_SIG(4, 1, 1), text);
    CHECK(!strcmp(text, "3 parameters, 2 optional, and args"));
    dgxt_proc_sig_text(DGXT_PROC_SIG(255, 255, 0), text);
    CHECK(!strcmp(text, "255 parameters"));

    dgxt_free(&memory, user, s_user);
    dgxt_free(&memory, lib2, s_lib2);
    dgxt_free(&memory, lib, s_lib);
    CHECK(memory.used == 0);
}

static dgx_tcl_status_t beep_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    (void)call, (void)w;
    return DGX_TCL_OK;
}

/*
 * What a module may not define over the names of a library, when it is
 * compiled knowing it: a procedure over its struct, a struct over its
 * procedure, as in one module; a procedure of a module defined again by
 * another is allowed. A command of the core, or in C, is never a
 * procedure: the compiler says so, and when the module was compiled
 * without the description of the command in C, its proc fails when it
 * runs.
 */
static void test_library_names(void)
{
    dgxt_compile_error_t err;
    dgxt_unit_t          lib_unit;
    size_t               s_lib, size;
    uint8_t             *lib = compile_with("lib.tcl", lib_text, NULL, 0, &s_lib, &err), *m;
    CHECK(lib && dgxt_unit_open(&memory, &lib_unit, lib, s_lib, NULL));
    if (!lib) return;
    const dgxt_unit_t *units[] = {&lib_unit};
    CHECK(!compile_with("a.tcl", "set x 1\nproc point {} {}\n", units, 1, &size, &err) && err.line == 2 &&
          !strcmp(err.text, "\"point\" is a struct and cannot be redefined as a procedure"));
    CHECK(!compile_with("a.tcl", "struct twice {a}\n", units, 1, &size, &err) &&
          !strcmp(err.text, "\"twice\" is a procedure and cannot be redefined as a struct"));
    CHECK(!compile_with("a.tcl", "proc set {} {}\n", units, 1, &size, &err) &&
          !strcmp(err.text, "\"set\" is a core command and cannot be redefined"));
    /* defined again in the module: its own procedure, which the module does not wait for */
    CHECK((m = compile_with("a.tcl", "proc twice {a b} { list $a $b }\ntwice 1 2\n", units, 1, &size, &err)));
    if (m) {
        dgxt_unit_t u;
        CHECK(dgxt_unit_open(&memory, &u, m, size, NULL));
        for (uint32_t n = 0; n < u.head->nnames; n++)
            CHECK(u.names[n].kind != DGXT_NAME_PROC);
        dgxt_free(&memory, m, size);
    }

    /* a command in C: refused by the compiler that knows its description, and by proc when it runs */
    static const dgx_tcl_command_t beep[] = {
        {.name = "beep", .fn = beep_fn, .sig = 1}
    };
    static const dgx_tcl_commands_t set = {.commands = beep, .count = 1};
    dgxt_tcmd_t                     cmds;
    dgxt_tcmd_init(&cmds, &memory);
    CHECK(dgxt_tcmd_read(&cmds, "beep.tcmd", "command beep\n", 13, &err));
    const dgxt_compile_opts_t opts = {.cmds = &cmds, .units = units, .nunits = 1};
    dgxt_source_t             src  = {"a.tcl", "proc beep {} {}\n", 16};
    CHECK(!dgxt_compile(&memory, &src, 1, &opts, &m, &size, &err) && !strcmp(err.text, "\"beep\" is a command in C and cannot be redefined"));
    dgxt_tcmd_free(&cmds);
    m = compile_with("a.tcl", "proc beep {} {}\n", units, 1, &size, &err);
    CHECK(m);
    if (m) {
        dgx_tcl_t tcl;
        reset();
        dgx_tcl_init(&tcl, &config);
        CHECK(dgx_tcl_add_commands(&tcl, &set, NULL) == DGX_TCL_OK);
        CHECK(load_run_module(&tcl, lib, s_lib) && load_run_module(&tcl, m, size));
        CHECK(nerrors == 1 && !strcmp(errors.s, "a.tcl:1: \"beep\" is a command in C and cannot be redefined as a procedure\n"));
        dgx_tcl_deinit(&tcl);
        dgxt_free(&memory, m, size);
    }
    dgxt_free(&memory, lib, s_lib);
    CHECK(memory.used == 0);
}

/* the stack of a context: recursion runs into it as an error, and a stack too small for the script ends it at once */
static void test_stack(void)
{
    const char *texts[] = {"proc f {n} {f [incr n]}\nf 0\n"};
    size_t      size;
    uint8_t    *module = compile(texts, 1, &size);
    if (!module) return;
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK);
    CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 2) == DGX_TCL_OK);
    while (dgx_tcl_step(&tcl, 0, 1000) == 0) {
    }
    CHECK(nerrors == 2 &&
          !strcmp(errors.s, "a.tcl:1: too many nested evaluations (infinite loop?)\n:0: too many nested evaluations (infinite loop?)\n"));
    dgx_tcl_deinit(&tcl);
    dgxt_free(&memory, module, size);
    CHECK(memory.used == 0);
}

/* runs the scripts of texts, the text kept or not, and gives the output and the chains of the errors told to the program */
static void run_chain(const char *const *texts, size_t n, bool text, size_t *size)
{
    opts_text.source = text;
    uint8_t *module  = compile(texts, n, size);
    opts_text.source = false;
    reset();
    if (!module) return;
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_load(&tcl, module, *size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    while (dgx_tcl_step(&tcl, 0, 1000) == 0) {
    }
    dgx_tcl_deinit(&tcl);
    dgxt_free(&memory, module, *size);
    CHECK(memory.used == 0);
}

#define CHECK_TEXT(got, want)                                                                                        \
    do {                                                                                                             \
        if (!(got) || strcmp((got), (want))) {                                                                       \
            fprintf(stderr, "%s:%d: got\n%s\n--- want\n%s\n", __FILE__, __LINE__, (got) ? (got) : "(none)", (want)); \
            ++check_failures;                                                                                        \
        }                                                                                                            \
    } while (0)

/*
 * The chain of calls of an error the program is told of: with the text
 * kept, the commands quoted as Tcl's errorInfo quotes them; without it, the
 * message and the lines of the procedures and of the file.
 */
static void test_chain(void)
{
    const char *texts[] = {"proc f {} {\n  error boom\n}\nproc g {} {\n  set x [f]\n}\nputs start\ng\n"};
    size_t      with, without;
    run_chain(texts, 1, true, &with);
    CHECK(nerrors == 1 && errors.s && !strcmp(errors.s, "a.tcl:2: boom\n"));
    CHECK_TEXT(infos.s, "boom\n    while executing\n\"error boom\"\n    (procedure \"f\" line 2)\n    invoked from within\n\"f\"\n"
                        "    (procedure \"g\" line 2)\n    invoked from within\n\"g\"\n    (file \"a.tcl\" line 8)\n");
    run_chain(texts, 1, false, &without);
    CHECK(nerrors == 1 && errors.s && !strcmp(errors.s, "a.tcl:2: boom\n"));
    CHECK_TEXT(infos.s, "boom\n    (procedure \"f\" line 2)\n    (procedure \"g\" line 2)\n    (file \"a.tcl\" line 8)\n");
    /* the text is in the module once, and each command is placed in it */
    CHECK(with > without + strlen(texts[0]));

    /* a script caught: -errorinfo without the text, and errorInfo */
    const char *caught[] = {"proc f {} {\n  error boom\n}\ncatch {f} m o\nputs [dict get $o -errorinfo]\nputs $errorInfo\n"};
    run_chain(caught, 1, false, &without);
    CHECK(nerrors == 0);
    CHECK_TEXT(out.s, "boom\n    (procedure \"f\" line 2)\nboom\n    (procedure \"f\" line 2)\n");

    /* an error at the top level of a file: the commands Tcl evaluates directly around it */
    const char *top[] = {"set n 0\nforeach i {1 2} {\n  set y [list [expr {1 / $n}]]\n}\n"};
    run_chain(top, 1, true, &with);
    CHECK_TEXT(infos.s, "divide by zero\n    while executing\n\"expr {1 / $n}\"\n    (\"foreach\" body line 2)\n    invoked from within\n"
                        "\"foreach i {1 2} {\n  set y [list [expr {1 / $n}]]\n}\"\n    (file \"a.tcl\" line 2)\n");
    run_chain(top, 1, false, &without);
    CHECK_TEXT(infos.s, "divide by zero\n    (\"foreach\" body line 2)\n    (file \"a.tcl\" line 2)\n");

    /* a break that reaches the top of a file is an error of the command at the top level alone, as Tcl makes it */
    const char *brk[] = {"if {1} {\n  break\n}\n"};
    run_chain(brk, 1, true, &with);
    CHECK_TEXT(infos.s, "invoked \"break\" outside of a loop\n    while executing\n\"if {1} {\n  break\n}\"\n    (file \"a.tcl\" line 1)\n");
    const char *cont[] = {"set y 1\nset x [list a [continue]]\n"};
    run_chain(cont, 1, true, &with);
    CHECK_TEXT(infos.s, "invoked \"continue\" outside of a loop\n    while executing\n\"set x [list a [continue]]\"\n    (file \"a.tcl\" line 2)\n");
    const char *code[] = {"proc q {} { return -code 6 six }\nset y [q]\n"};
    run_chain(code, 1, true, &with);
    CHECK_TEXT(infos.s, "command returned bad code: 6\n    while executing\n\"set y [q]\"\n    (file \"a.tcl\" line 2)\n");

    /* the file of each script */
    const char *files[] = {"proc f {} {error inner}\n", "set a [f]\n"};
    run_chain(files, 2, true, &with);
    CHECK_TEXT(infos.s, "inner\n    while executing\n\"error inner\"\n    (procedure \"f\" line 1)\n    invoked from within\n\"f\"\n"
                        "    invoked from within\n\"set a [f]\"\n    (file \"b.tcl\" line 1)\n");
}

/*
 * An error that try raises again, no handler taking it or after finally,
 * is told to the program at the place it began, not at the try; an error
 * of a handler or of finally at its own place.
 */
static void test_try_place(void)
{
    static const char *const scripts[][2] = {
        {"try {\n  f\n} on break {} {}\n",                                            "a.tcl:3: boom\n" },
        {"try {\n  f\n} finally {\n  catch {error other}\n}\n",                       "a.tcl:3: boom\n" },
        {"set n 0\ntry {\n  f\n} trap {X} {} {} finally {incr n}\n",                  "a.tcl:3: boom\n" },
        {"try {\n  f\n} on error {} {\n  error again\n} finally {}\n",                "b.tcl:4: again\n"},
        {"try {\n  set x 1\n} finally {\n  f\n}\n",                                   "a.tcl:3: boom\n" },
        {"proc g {} {\n  try {\n    f\n  } on ok {} {}\n}\ntry {g} on break {} {}\n", "a.tcl:3: boom\n" },
    };
    for (size_t i = 0; i < sizeof scripts / sizeof scripts[0]; i++) {
        const char *texts[] = {"proc f {} {\n  set x 1\n  error boom\n}\n", scripts[i][0]};
        size_t      size;
        for (int text = 0; text < 2; text++) {
            run_chain(texts, 2, text, &size);
            CHECK(nerrors == 1);
            CHECK_TEXT(errors.s, scripts[i][1]);
        }
    }
}

/* a constant text of the program: no memory, its text where it lies, its number read each time */
static void test_ctext(void)
{
    static const char text[] = "0x10";
    dgxt_value_t      v = dgxt_value_ctext(text, 4), l = v;
    dgxt_text_t       t;
    dgxt_num_t        num;
    size_t            before = memory.used;
    CHECK(v.kind == DGXT_CTEXT && dgxt_ctext_len(v) == 4);
    CHECK(dgxt_text_peek(v, &t) && t.bytes == text && t.len == 4);
    CHECK(dgxt_num_of(v, &num) == DGXT_NUM_INT && num.i == 16);
    CHECK(dgxt_bool_of(v) == DGXT_BOOL_TRUE);
    dgxt_ref(v);
    dgxt_drop(&memory, v);
    CHECK(memory.used == before);
    /* read as a list, it is kept as the text of the list */
    CHECK(dgxt_list_get(&memory, &l, NULL) == DGXT_OK && dgxt_list_count(l) == 1);
    CHECK(l.kind == DGXT_LIST && l.list->text.kind == DGXT_CTEXT);
    dgxt_drop(&memory, l);
    CHECK(memory.used == before);
    static const char big[] = "a b {c d}";
    v                       = dgxt_value_ctext(big, (uint32_t)strlen(big));
    CHECK(dgxt_list_get(&memory, &v, NULL) == DGXT_OK && dgxt_list_count(v) == 3);
    dgxt_drop(&memory, v);
    CHECK(dgxt_value_ctext("", 0).kind == DGXT_EMPTY);
    /* the length takes 24 bits */
    v = dgxt_value_ctext(text, DGXT_CTEXT_MAX);
    CHECK(dgxt_ctext_len(v) == DGXT_CTEXT_MAX);
}

/* memory that counts the pieces it gives */
static size_t pieces;

static void *count_alloc(void *arg, size_t size)
{
    (void)arg;
    pieces++;
    return malloc(size);
}

static void count_free(void *arg, void *ptr, size_t size)
{
    (void)arg, (void)size;
    free(ptr);
}

/* the pieces of memory a script takes when it runs, compiling and loading apart */
static size_t pieces_of(const char *text)
{
    dgx_tcl_memory_t       m      = {.alloc = count_alloc, .free = count_free};
    const dgx_tcl_config_t c      = {.memory = &m, .stack_cells = 200, .output = put_out, .error = put_error};
    dgxt_source_t          src    = {"a.tcl", text, (uint32_t)strlen(text)};
    uint8_t               *module = NULL;
    size_t                 size, taken;
    dgxt_compile_error_t   err;
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    if (!dgxt_compile(&m, &src, 1, NULL, &module, &size, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return SIZE_MAX;
    }
    dgx_tcl_init(&tcl, &c);
    dgx_tcl_load(&tcl, module, size, &unit);
    dgx_tcl_start(&tcl, &unit, 0);
    pieces = 0;
    dgx_tcl_step(&tcl, 0, 100000);
    taken = pieces;
    dgx_tcl_deinit(&tcl);
    dgxt_free(&m, module, size);
    CHECK(m.used == 0);
    return taken;
}

/*
 * A list held as text in a variable is parsed once, in the variable: reading
 * it as a list in a loop takes no memory after the first time. So is a
 * constant list, and a number written in a loop.
 */
static void test_parsed_once(void)
{
    static const char *const loops[][2] = {
        {"set a x; set l \"$a b c\"; for {set i 0} {$i < 1} {incr i} { lindex $l 1; llength $l; expr {\"b\" in $l} }\n",
         "set a x; set l \"$a b c\"; for {set i 0} {$i < 50} {incr i} { lindex $l 1; llength $l; expr {\"b\" in $l} }\n"},
        {"set a x; set l \"$a b c\"; for {set i 0} {$i < 1} {incr i} { foreach e $l {} }\n",
         "set a x; set l \"$a b c\"; for {set i 0} {$i < 50} {incr i} { foreach e $l {} }\n"                            },
        {"for {set i 0} {$i < 1} {incr i} { foreach e {a b c} {}; lindex {a b c} 1; expr {$i + 0x10} }\n",
         "for {set i 0} {$i < 50} {incr i} { foreach e {a b c} {}; lindex {a b c} 1; expr {$i + 0x10} }\n"              },
    };
    for (size_t i = 0; i < sizeof loops / sizeof loops[0]; i++) {
        size_t once = pieces_of(loops[i][0]), many = pieces_of(loops[i][1]);
        CHECK(once != SIZE_MAX && once == many);
        if (once != many) fprintf(stderr, "loop %zu: %zu pieces once, %zu fifty times\n", i, once, many);
    }
}

/*
 * A module holds each text once (code.h), so eq, ne and the patterns of
 * switch take two of its strings at different places for different texts,
 * without comparing them. A module that holds a text twice, as no compiler
 * writes it, is loaded and runs as safely: only those two strings compare
 * as different, where string equal, which compares texts, finds them equal.
 */
static void test_one_text(void)
{
    const char *texts[] = {"set a tick; set b tock\n"
                           "puts [list [string equal $a $b] [expr {$a eq $b}] [expr {$a ne $b}] [switch $b { tick {list T} default {list D} }]]\n"};
    size_t      size;
    uint8_t    *module = compile(texts, 1, &size);
    if (!module) return;
    /* the string tock made tick: the module holds tick twice */
    uint8_t *at = NULL;
    for (size_t i = 0; i + 5 <= size && !at; i++)
        if (!memcmp(module + i, "tock", 5)) at = module + i;
    CHECK(at);
    if (at) at[1] = 'i';
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    /* the script ends in the run, and nothing waits */
    CHECK(dgx_tcl_step(&tcl, 0, 100) == -1 && nerrors == 0 && out.s && !strcmp(out.s, "1 0 1 D\n"));
    dgx_tcl_deinit(&tcl);
    dgxt_free(&memory, module, size);
    CHECK(memory.used == 0);
}

static void discard_out(void *arg, const char *text, size_t len)
{
    (void)arg, (void)text, (void)len;
}

static void discard_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)message, (void)file, (void)line, (void)info;
}

/* loads a module and runs it, a few steps at a time and no more than a budget; false when it was refused */
static bool load_run(const uint8_t *bytes, size_t size, uint32_t cells)
{
    dgx_tcl_t              tcl;
    const dgx_tcl_config_t c = {.memory = &memory, .stack_cells = cells, .output = discard_out, .error = discard_error};
    dgx_tcl_unit_t         unit;
    bool                   opened;
    dgx_tcl_init(&tcl, &c);
    opened = dgx_tcl_load(&tcl, bytes, size, &unit) == DGX_TCL_OK;
    if (opened && dgx_tcl_start(&tcl, &unit, cells) == DGX_TCL_OK)
        for (int i = 0; i < 100 && dgx_tcl_step(&tcl, 0, 200) == 0; i++) {
        }
    dgx_tcl_deinit(&tcl);
    return opened;
}

/*
 * Runs a script in a context of a stack of cells cells, with memory of its
 * own: its output must be want and it must end with no error, or with the
 * error want when fail. Gives the most memory it held, the module apart.
 */
static size_t run_counted(const char *text, uint32_t cells, const char *want, bool fail)
{
    dgx_tcl_memory_t       m = DGX_TCL_MEMORY_HEAP(0);
    const dgx_tcl_config_t c = {.memory = &m, .stack_cells = cells, .output = put_out, .error = put_error};
    size_t                 size, peak = SIZE_MAX;
    uint8_t               *module = compile(&text, 1, &size);
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    CHECK(module);
    if (!module) return peak;
    reset();
    CHECK(dgx_tcl_init(&tcl, &c) == DGX_TCL_OK);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    while (dgx_tcl_step(&tcl, 0, 1u << 20) == 0) {
    }
    if (fail) CHECK(nerrors == 1 && strstr(errors.s, want));
    else CHECK(!nerrors && out.s && !strcmp(out.s, want));
    peak = m.peak;
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
    dgxt_free(&memory, module, size);
    return peak;
}

/*
 * A chain of tailcalls runs in a stack that does not grow, and holds no
 * more memory the longer it runs: a million tailcalls, each procedure of
 * three, with a parameter and without, calling the next, in a context of
 * 24 cells, in which the same procedures calling one another run out of
 * stack within a few calls. The chain goes the short way, ending each
 * procedure at once; from a catch, each procedure calling the command when
 * it ends; and by a name known only when it runs, which raises return. The
 * most memory each held is that of a short chain.
 */
static void test_tailcall_chain(void)
{
    static const char *const ways[][3] = {
        {"tailcall b",           "tailcall c 1",           "tailcall a"          },
        {"catch {tailcall b}",   "catch {tailcall c 1}",   "catch {tailcall a}"  },
        {"set t tailcall; $t b", "set t tailcall; $t c 1", "set t tailcall; $t a"},
    };
    /* the calls of a: the first, then one after each three tailcalls, 999999 of them in the long chain */
    static const uint32_t ends[] = {100, 333334};
    char                  text[512], want[32];
    for (size_t w = 0; w < sizeof ways / sizeof ways[0]; w++) {
        size_t peak[2];
        for (size_t e = 0; e < 2; e++) {
            snprintf(text, sizeof text,
                     "proc a {} { global n; if {[incr n] >= %u} { return $n }; %s }\n"
                     "proc b {} { %s }\n"
                     "proc c {k} { incr k; %s }\n"
                     "set n 0\nputs [a]\n",
                     (unsigned)ends[e], ways[w][0], ways[w][1], ways[w][2]);
            snprintf(want, sizeof want, "%u\n", (unsigned)ends[e]);
            peak[e] = run_counted(text, 24, want, false);
        }
        CHECK(peak[0] == peak[1]);
    }
    /*
     * A procedure called by tailcall that needs more room than the one that
     * ends: at every size of the stack it runs or gives the error of the
     * call, never past the end of the stack, each way twice, the second
     * time through the link the first one made: the short ways, the long
     * one, from a frame that keeps a record, by its name, from a catch.
     */
    const char *room = "proc y {} { list [info level] [list 1 [list 2 [list 3 [list 4]]]] }\n"
                       "proc y1 {a {b 2}} { list $a $b [list 1 [list 2 [list 3 [list 4]]]] }\n"
                       "proc z {} { tailcall y }\nproc z1 {} { tailcall y1 1 }\nproc z2 {} { set n v; set $n 1; tailcall y }\n"
                       "proc z3 {} { tailcall {*}[list y1 1] }\nproc z4 {} { catch { tailcall y }; return no }\nproc z5 {} { tailcall y1 1 2 }\n"
                       "foreach p {z z1 z2 z3 z4 z5 z z1 z2 z3 z4 z5} { catch {$p} m; lappend r $m }\n";
    size_t      size;
    uint8_t    *module = compile(&room, 1, &size);
    CHECK(module);
    for (uint32_t cells = 0; module && cells < 60; cells++)
        CHECK(load_run(module, size, cells));
    if (module) dgxt_free(&memory, module, size);
    /* the same calls without tailcall */
    run_counted("proc a {} { global n; if {[incr n] >= 100} { return $n }; b }\nproc b {} { c 1 }\nproc c {k} { incr k; a }\n"
                "set n 0\nputs [a]\n",
                24, "too many nested evaluations (infinite loop?)", true);
}

/*
 * A call that pauses the context is a step, made by tailcall in place of a
 * procedure as by the procedure itself: one step at a time, the context
 * that pauses gives the next step to no other context in the same turn.
 */
static void test_tailcall_pause_step(void)
{
    static const char *const ways[] = {"proc p {} { after 5 }\np\n", "proc p {} { tailcall after 5 }\np\n"};
    const char              *other  = "puts c1\nputs c2\nputs c3\n";
    for (size_t w = 0; w < 2; w++) {
        size_t         size1, size2;
        uint8_t       *m1 = compile(&ways[w], 1, &size1), *m2 = compile(&other, 1, &size2);
        dgx_tcl_t      tcl;
        dgx_tcl_unit_t u1, u2;
        CHECK(m1 && m2);
        if (!m1 || !m2) return;
        reset();
        CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK);
        CHECK(dgx_tcl_load(&tcl, m1, size1, &u1) == DGX_TCL_OK && dgx_tcl_load(&tcl, m2, size2, &u2) == DGX_TCL_OK);
        CHECK(dgx_tcl_start(&tcl, &u1, 0) == DGX_TCL_OK && dgx_tcl_start(&tcl, &u2, 0) == DGX_TCL_OK);
        /* the call of p; puts c1; the pause, which leaves puts c2 for the next turn */
        for (int i = 0; i < 3; i++)
            dgx_tcl_step(&tcl, 0, 1);
        CHECK(out.s && !strcmp(out.s, "c1\n"));
        dgx_tcl_deinit(&tcl);
        dgxt_free(&memory, m1, size1);
        dgxt_free(&memory, m2, size2);
    }
    CHECK(memory.used == 0);
}

/*
 * A module spoiled byte by byte either is refused or runs, under the
 * sanitizer, without harm and gives all its memory back; so does a module
 * whole with stacks of every small size.
 */
static void test_spoiled(void)
{
    static const char *const scripts[] = {
        "proc f {a {b 2} args} { global g; set l [list $a $b {*}$args]; lappend g $l; return [llength $l] }\n"
        "set g {}\nset r [catch {f 1 2 3 4} m o]\nforeach {x y} {1 2 3} z {a b} { append s $x$y$z; incr n }\n"
        "while {$n < 9} { incr n; if {$n % 2} continue; if {$n > 7} break }\n"
        "set k [expr {($n << 2) + 0xFF >>> 4 - 1.5 * 2 != 3 && \"a\" in {a b} ? sin(0) : max(1, 2)}]\n"
        "set d $s; unset -nocomplain d; info exists d; lindex {a {b c}} 1 end; $g\n",
        "proc r {n} { if {$n} { r [expr {$n - 1}] } else { error deep } }\ncatch {r 5} m\nset c list\n$c {*}$m [puts -nonewline x]\n"
        "return -code error done\n",
        /* errors, try and the chain of calls, compiled with the text and without it */
        "proc t {x} { try { if {$x} { throw {A B} bad } } trap {A} {m o} { error again } on ok {r} - on break {} { set r b } finally { set z 1 } }\n"
        "catch {t 1} m o; catch {t 0}; foreach i {1} { catch { try { error q } on error {a b c} { list $a } } }\n"
        "proc u {} { return -level 0 -code error -errorinfo I -errorcode {E F} -errorline 3 x }\ncatch u m o; set e $errorInfo\n"
        "set k [dict get $o -errorcode]; for {set i 0} {$i < 1} {incr i} { lmap j {1} { while 0 {} } }\nt 1\n",
        "proc t {x} { try { if {$x} { throw {A B} bad } } trap {A} {m o} { error again } on ok {r} - on break {} { set r b } finally { set z 1 } }\n"
        "catch {t 1} m o; catch {t 0}; foreach i {1} { catch { try { error q } on error {a b c} { list $a } } }\n"
        "proc u {} { return -level 0 -code error -errorinfo I -errorcode {E F} -errorline 3 x }\ncatch u m o; set e $errorInfo\n"
        "set k [dict get $o -errorcode]; for {set i 0} {$i < 1} {incr i} { lmap j {1} { while 0 {} } }\nt 1\n",
        /* the short forms: comparisons that jump, operators with a constant, lindex of a constant index, results not made */
        "proc s {a b l} { global g; set n 0; for {set i 0} {$i < $b} {incr i} { incr n [lindex $l end-1]; incr g }\n"
        "  if {$a > 2 && $n <= 1000 || !($a == $b)} { set f [expr {$a * 3 % 7 + 1.5}] }; lindex $l 1 }\n"
        "set g 0; set l {1 2 3}; s 3 4 $l; incr g 2; set h [lindex $l end]; if {$g < 10.5} { incr g $h }; set g\n",
        /* tailcall: at once, from a catch, by a name known only when it runs, with {*}, and at the global level */
        "proc a {x {y 2}} { if {$x > 0} { tailcall b [expr {$x - 1}] }; list $x $y }\nproc b {x} { catch { tailcall a $x 3 } m; return $m }\n"
        "proc c {args} { set t tailcall; $t a {*}$args }\nproc d {} { tailcall {*}[list c 2] }\nproc e {} { set n nosuch; tailcall $n }\n"
        "set r [list [a 3] [d] [catch {tailcall a 1} m] $m [catch e m] $m]\n",
    };
    size_t used = memory.used, tries = 0, opened = 0;
    for (size_t i = 0; i < sizeof scripts / sizeof scripts[0]; i++) {
        size_t   size;
        opts_text.source = i == 3;
        uint8_t *module  = compile(&scripts[i], 1, &size);
        opts_text.source = false;
        CHECK(module);
        if (!module) continue;
        for (uint32_t cells = 0; cells < 80; cells++)
            CHECK(load_run(module, size, cells));
        static const uint8_t masks[] = {0x01, 0x04, 0x80, 0xff};
        uint8_t             *copy    = malloc((size + 3) & ~(size_t)3);
        for (size_t at = 0; at < size; at++)
            for (size_t k = 0; k < sizeof masks; k++) {
                memcpy(copy, module, size);
                copy[at] ^= masks[k];
                tries++;
                opened += load_run(copy, size, 60);
            }
        free(copy);
        dgxt_free(&memory, module, size);
    }
    if (getenv("DUMP")) printf("spoiled modules: %zu tries, %zu opened\n", tries, opened);
    /* most spoilings are refused, but not all: a changed constant or count still makes a module */
    CHECK(opened > 0 && opened < tries);
    CHECK(memory.used == used);
}

int main(void)
{
    test_start_step();
    test_steps();
    test_long_field();
    test_refused();
    test_refused_forms();
    test_inside_output();
    test_in_place();
    test_modules();
    test_library();
    test_library_changed();
    test_library_many();
    test_many_objects();
    test_library_names();
    test_stack();
    test_ctext();
    test_parsed_once();
    test_one_text();
    test_spoiled();
    test_chain();
    test_try_place();
    test_tailcall_chain();
    test_tailcall_pause_step();
    free(out.s);
    free(errors.s);
    free(infos.s);
    CHECK_DONE();
}

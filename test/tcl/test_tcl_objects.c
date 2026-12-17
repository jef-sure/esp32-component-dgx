/*
 * test_tcl_objects.c
 *
 *  The objects the scripts make, as TclOO makes them: of a class in C,
 *  the meters of obj.tcmd, whose constructor and methods its file
 *  describes, and of the classes of a module. The line constructor and its
 *  errors; what the module holds of them; the constructor, destroy and the
 *  function of the type; a name taken; the calls of the program on the
 *  names, dgx_tcl_ref_remove() and dgx_tcl_ref_destroy(); the end of the
 *  interpreter, which lets every object go and runs no destructor; the
 *  program that enters no method of a class of objects; the compiler on
 *  the chip, which calls objects and classes by their names; spoiled
 *  modules; and memory that fails at each allocation and always comes
 *  back, with every meter let go.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"
#include "obj_set.h"
#include "obj_tcl.h"

/* the memory of the interpreters, and that of the compiler and the descriptions, apart */
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);

static char   out[4096], errors[4096];
static size_t nout, nerrors;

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

/* whether the output, or the errors told, so far are text, which is then taken */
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

/* ---- Descriptions ------------------------------------------------------- */

static dgxt_tcmd_t cmds;

static void read_file(dgxt_tcmd_t *set, const char *name)
{
    static char          text[16384];
    FILE                *f = fopen(name, "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    CHECK(n > 0 && dgxt_tcmd_read(set, name, text, n, &err));
}

/* the error a description gives, as line: text, or "" when it reads */
static bool reads_as(const char *text, const char *error)
{
    char                 msg[DGXT_COMPILE_ERROR_MAX + 32] = "";
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    dgxt_tcmd_init(&set, &cmem);
    if (!dgxt_tcmd_read(&set, "a.tcmd", text, strlen(text), &err)) snprintf(msg, sizeof msg, "%u: %s", (unsigned)err.line, err.text);
    dgxt_tcmd_free(&set);
    if (strcmp(msg, error)) fprintf(stderr, "    \"%s\" gives \"%s\", not \"%s\"\n", text, msg, error);
    return !strcmp(msg, error);
}

/* the line constructor: the class it makes one of objects, its description, its function, and its errors */
static void test_descriptions(void)
{
    const dgxt_tcmd_class_t *k = dgxt_tcmd_class(&cmds, "meter", 5);
    CHECK(k && k->desc.ctor && k->desc.count == 4);
    const dgx_tcl_command_t *c = k->desc.ctor;
    /* named by the class alone, the name of the object its first word, then the words of the line */
    CHECK(!strcmp(c->name, "meter") && !c->sub && c->nwords == 3 && c->words[0].kind == DGX_TCL_NEW && c->words[0].cls == &k->desc);
    CHECK(!strcmp(c->words[1].name, "unit") && (c->words[1].flags & DGX_TCL_WORD_OPTION) && c->words[2].kind == DGX_TCL_INT);
    char usage[200];
    dgxt_cdesc_usage_ctor(c, NULL, 0, false, usage, sizeof usage);
    CHECK(!strcmp(usage, "wrong # args: should be \"meter new ?-unit value? ?-scale value?\""));
    dgxt_cdesc_usage_ctor(c, NULL, 0, true, usage, sizeof usage);
    CHECK(!strcmp(usage, "wrong # args: should be \"meter create name ?-unit value? ?-scale value?\""));
    /* its function: the prefix, the class and _new, among the subcommands of the class in the file */
    bool found = false;
    for (uint32_t i = 0; i < cmds.nisubs; i++)
        found = found || (!cmds.isubs[i].cmd.sub && !strcmp(cmds.isubs[i].fname, "otest_meter_new"));
    CHECK(found);
    /* the methods by their whole names, as TclOO takes them, destroy among them in the message */
    CHECK(dgxt_cdesc_class_method(&k->desc, "read", 4) && !dgxt_cdesc_class_method(&k->desc, "rea", 3));
    dgxt_cdesc_class_method_error(&k->desc, "x", 1, usage, sizeof usage);
    CHECK(!strcmp(usage, "unknown method \"x\": must be add, destroy, read, unit or weigh"));

    CHECK(reads_as("constructor m\n", "1: no class \"m\" is described before in the file"));
    CHECK(reads_as("type t {void *}\nclass m t\nconstructor m\nconstructor m {-a int}\n", "4: class \"m\" has one constructor, described once"));
    CHECK(reads_as("type t {void *}\nclass m t\nconstructor m {n new m}\n",
                   "3: a word of the kind new in a constructor: the name of the object is the first word, which it has"));
    CHECK(reads_as("type t {void *}\nclass m t\nconstructor m\ninstance m destroy\n",
                   "4: class \"m\" has a constructor: destroy is a method every object has, which no line describes"));
    CHECK(reads_as("type t {void *}\nclass m t\nconstructor m\ncommand m\n",
                   "4: \"m\" is a class of objects, which makes them by \"m new\" and \"m create\", and no command"));
    CHECK(reads_as("type t {void *}\nclass m t\ncommand m\nconstructor m\n",
                   "3: \"m\" is a class of objects, which makes them by \"m new\" and \"m create\", and no command"));
    CHECK(reads_as("type t {void *}\nclass m t\ncommand make {p new m}\nconstructor m\n",
                   "3: class \"m\" has a constructor: its objects are named by \"m create\", and no command makes them at paths"));
    CHECK(reads_as("type t {void *}\nclass m t\nconstructor m\ninstance m new\n",
                   "4: two commands would have the function tcl_a_m_new in C: they need sets of their own, with prefixes of their own"));
    CHECK(reads_as("type t {void *}\nclass m t\nconstructor m {-a int} {b any}\ninstance m get {i int}\n", ""));
}

/* ---- Modules ------------------------------------------------------------ */

static uint8_t *compile_named(const char *text, size_t *size, bool nolines, char *error)
{
    const dgxt_compile_opts_t opts = {.cmds = &cmds, .source = true, .nolines = nolines};
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, size, &err)) {
        if (error) snprintf(error, DGXT_COMPILE_ERROR_MAX + 16, "%u: %s", (unsigned)err.line, err.text);
        else fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return NULL;
    }
    return module;
}

static uint8_t *compile(const char *text, size_t *size)
{
    return compile_named(text, size, false, NULL);
}

/* the error the compiling of a text gives, line: text */
static bool fails_as(const char *text, const char *error)
{
    char     msg[DGXT_COMPILE_ERROR_MAX + 16] = "";
    size_t   size;
    uint8_t *module = compile_named(text, &size, false, msg);
    if (module) dgxt_free(&cmem, module, size);
    if (strcmp(msg, error)) fprintf(stderr, "    \"%s\" gives \"%s\", not \"%s\"\n", text, msg, error);
    return !strcmp(msg, error);
}

static const char counter[] = "oo::class create counter {\n"
                              "    variable n log\n"
                              "    constructor {{start 0}} {set n $start; set log {}}\n"
                              "    destructor {puts \"gone $n\"}\n"
                              "    method inc {} {incr n; my Note inc; return $n}\n"
                              "    method Note {w} {lappend log $w}\n"
                              "    method log {} {return $log}\n"
                              "}\n";

/* what a module holds of its objects: the class of objects, its places and their names, the instructions, the names of objects in C */
static void test_module(void)
{
    char        text[1024];
    size_t      size;
    dgxt_unit_t u;
    snprintf(text, sizeof text, "%scounter create c\nset d [counter new 1]\nmeter create m\nc inc\n", counter);
    uint8_t *mod = compile(text, &size);
    CHECK(mod && dgxt_unit_open(&cmem, &u, mod, size, NULL) && dgxt_unit_classes_ok(&u));
    if (!mod) return;
    const dgxt_class_t *k = &u.classes[0];
    CHECK(u.head->nclasses == 1 && k->flags == DGXT_CLASS_OBJECTS && k->nparams == 2 && !k->params);
    CHECK(k->ctor != DGXT_NONE16 && k->dtor != DGXT_NONE16 && dgxt_unit_proc(&u, k->ctor)->nparams == 2);
    /* every name of a method has a place, by which a call names it when it runs; Note is no method a call from outside reaches */
    CHECK(k->nslots == 3);
    const uint16_t *names = (const uint16_t *)(const void *)(u.base + k->names);
    for (uint32_t i = 0; i < k->nslots; i++) {
        const char *name = dgxt_ustr_bytes(dgxt_unit_str(&u, names[i]));
        CHECK(!strcmp(name, "inc") || !strcmp(name, "Note") || !strcmp(name, "log"));
        CHECK(dgxt_class_exports(&u, k, i) == (name[0] != 'N'));
    }
    /* the name of the object in C the module makes, in the table of the paths; the constructor called by the class alone */
    CHECK(u.head->ndecls == 1 && !strcmp(dgxt_ustr_bytes(dgxt_unit_str(&u, u.decls[0].path)), "m"));
    bool ctor = false, objvar = false, made = false;
    for (uint32_t i = 0; i < u.head->nnames; i++)
        ctor = ctor || (u.names[i].kind == DGXT_NAME_METHOD && !strcmp(dgxt_ustr_bytes(dgxt_unit_str(&u, u.names[i].name)), "meter"));
    for (uint32_t bi = 0; bi < u.head->nblocks; bi++) {
        dgxt_insn_t in;
        for (uint32_t pc = 0; pc < u.blocks[bi].size && dgxt_insn_decode(dgxt_unit_code(&u, bi), u.blocks[bi].size, pc, &in); pc += in.len) {
            objvar = objvar || in.op == DGXT_I_OBJVAR;
            made   = made || in.op == DGXT_I_OBJ_NEW || in.op == DGXT_I_OBJ_CREATE;
        }
    }
    CHECK(ctor && objvar && made && dgxt_unit_objects_ok(&u) && dgxt_unit_makes_objects(&u));
    dgxt_free(&cmem, mod, size);

    /* a class of owners is no class of objects: the variables of a module with no creation are the owner's, compiled once */
    uint32_t turns = dgxt_compiles;
    mod            = compile("oo::class create k {variable a; method m {} {incr a}}\n", &size);
    CHECK(mod && dgxt_unit_open(&cmem, &u, mod, size, NULL) && u.classes[0].flags == DGXT_CLASS_OWNER && dgxt_unit_objects_ok(&u) &&
          !dgxt_unit_makes_objects(&u) && dgxt_compiles - turns == 1);
    if (mod) dgxt_free(&cmem, mod, size);
    /* and a module without classes that makes objects of a class in C before it calls them, and gives them to words of their type */
    turns = dgxt_compiles;
    mod   = compile("meter create w -unit g\nw add 2\nset n [meter new]\n$n add 1\nlist [reading w] [reading $n]\n", &size);
    CHECK(mod && dgxt_compiles - turns == 1);
    if (mod) dgxt_free(&cmem, mod, size);

    /* the errors the build gives */
    CHECK(fails_as("oo::class create k {method get {} {}}\nk create o\no put\n", "3: unknown method \"put\": must be destroy or get"));
    CHECK(fails_as("oo::class create k\nk create o\noo::class create j\nproc p {} {j create o}\n", "4: \"o\" is made a j here, and a k at a.tcl:2"));
    CHECK(fails_as("meter create m\nm rea\n", "2: unknown method \"rea\": must be add, destroy, read, unit or weigh"));
    CHECK(fails_as("meter create m -scal 2\n", "1: bad option \"-scal\": must be -unit or -scale"));
    CHECK(fails_as("meter make x\n", "1: unknown method \"make\": must be create or new"));
    CHECK(fails_as("oo::class create k\nk create\n", "2: wrong # args: should be \"k create objectName ?arg ...?\""));
    CHECK(fails_as("oo::class create k\nk new 1\n", "2: wrong # args: should be \"k new\""));
    CHECK(fails_as("oo::class create k {method m {} {my destroy; my nope}}\nk new\n", "1: my: \"nope\" is no method of its class"));
    CHECK(fails_as("oo::class create k {variable v; method m {v} {}}\nk new\n", "1: formal parameter \"v\" is a variable of the class"));
    CHECK(fails_as("oo::class create k {method m {} {uplevel 1 {my m}}}\nk new\n",
                   "1: my stands in a method of a class whose objects a script makes, not in a script of uplevel there"));
}

/* ---- The program -------------------------------------------------------- */

static obj_state_t state;

/* an interpreter with the set added */
static bool setup(dgx_tcl_t *tcl, dgx_tcl_memory_t *m)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 200, .output = put_out, .error = put_error};
    nout = nerrors = 0;
    out[0] = errors[0] = 0;
    dgx_tcl_init(tcl, &config);
    return obj_add(tcl, &state) == DGX_TCL_OK;
}

/* the modules run, freed at the end of each test */
static uint8_t *modules[16];
static size_t   sizes[16];
static uint32_t nmodules;

static void modules_free(void)
{
    while (nmodules) {
        nmodules--;
        dgxt_free(&cmem, modules[nmodules], sizes[nmodules]);
    }
}

static bool load(dgx_tcl_t *tcl, const char *text, dgx_tcl_unit_t *unit)
{
    size_t   size;
    uint8_t *module = compile(text, &size);
    if (!module || nmodules == 16) return false;
    modules[nmodules] = module;
    sizes[nmodules++] = size;
    return dgx_tcl_load(tcl, module, size, unit) == DGX_TCL_OK;
}

static bool run(dgx_tcl_t *tcl, const char *text)
{
    dgx_tcl_unit_t unit;
    bool           ok = load(tcl, text, &unit) && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK;
    for (uint32_t t = 0; ok && t < 100 && dgx_tcl_step(tcl, t, 100000) >= 0; t += 10) {
    }
    return ok;
}

/* a text compiled by the compiler on the chip, which knows the commands of the interpreter, then run */
static bool run_typed(dgx_tcl_t *tcl, const char *text)
{
    dgx_tcl_unit_t unit;
    bool           ok = dgx_tcl_compile(tcl, text, strlen(text), "typed", &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK;
    for (uint32_t t = 0; ok && t < 100 && dgx_tcl_step(tcl, t, 100000) >= 0; t += 10) {
    }
    return ok;
}

/* the constructor, destroy and the function of the type; a name taken; the calls of the program; the end of the interpreter */
static void test_program(void)
{
    dgx_tcl_t tcl;
    char      text[1024];
    CHECK(setup(&tcl, &memory));
    snprintf(text, sizeof text,
             "%s"
             "counter create c 5\n"
             "set d [counter new]\n"
             "puts [list [c inc] [$d inc] [$d inc] [$d log] [string match counter#* $d]]\n"
             "meter create m -unit kg -scale 3\n"
             "set n [meter new]\n"
             "puts [list [m add 2] [$n add 1] [m unit -upper] [meters]]\n"
             "$n destroy\n"
             "puts [meters]\n"
             "puts [list [catch {meter create m} e] $e [catch {counter create c} e] $e]\n"
             "puts [list [catch {anyref m} e] $e [catch {anyref c} e] $e]\n"
             "$d destroy\n",
             counter);
    CHECK(run(&tcl, text));
    CHECK(said("6 1 2 {inc inc} 1\n6 1 KG {2 0}\n2 1\n"
               "1 {can't create object \"m\": command already exists with that name} "
               "1 {can't create object \"c\": command already exists with that name}\n"
               "0 1 1 {expected reference but \"c\" is an object of a class of a module}\n"
               "gone 2\n"));
    CHECK(told(""));
    /* the program takes a name back: the object in C is let go by its type, one of a class of a module goes without its destructor */
    CHECK(dgx_tcl_ref_remove(&tcl, "m") == DGX_TCL_OK && state.freed == 2);
    CHECK(dgx_tcl_ref_remove(&tcl, "c") == DGX_TCL_OK);
    CHECK(run(&tcl, "set a m\nset b c\nputs [list [catch {$a read} e] $e [catch {$b inc} e] $e]\n"));
    CHECK(said("1 {invalid command name \"m\"} 1 {invalid command name \"c\"}\n"));
    /* a name is free again, and a new name a new number */
    CHECK(
        run(&tcl,
            "meter create m\nset k counter\n$k create c\nset q c\nputs [list [m read] [$q inc] [meters]]\nputs [string match counter#3 [$k new]]\n"));
    CHECK(said("0 1 {3 2}\n1\n"));
    /* the program enters no method of a class whose objects a script makes */
    dgx_tcl_unit_t unit;
    snprintf(text, sizeof text, "%sproc spare {} {counter new}\n", counter);
    CHECK(load(&tcl, text, &unit));
    dgx_tcl_ooclass_t k = dgx_tcl_class_find(&tcl, &unit, "counter", 7);
    CHECK(k.id != 0);
    dgx_tcl_number_t r;
    CHECK(dgx_tcl_method_call(&tcl, k, dgx_tcl_proc_at(&tcl, &unit, 0), NULL, NULL, 0, 100, &r) == DGX_TCL_CALLED_FAILED);
    CHECK(told("dgx_tcl_method_call() refused: the scripts make the objects of class \"counter\", which no owner the program gives is\n"));
    /* the end lets every object go, the last made first, and runs no destructor, whose script cannot run then */
    dgx_tcl_deinit(&tcl);
    CHECK(said("") && state.made == state.freed && memory.used == 0);
    modules_free();
}

/* the compiler on the chip: objects and classes of a module loaded, called by their names in a text that comes while the scripts run */
static void test_compiler(void)
{
    dgx_tcl_t tcl;
    char      text[1024];
    CHECK(setup(&tcl, &memory));
    snprintf(text, sizeof text, "%scounter create c\nmeter create m\nproc spare {} {counter new}\n", counter);
    CHECK(run(&tcl, text));
    CHECK(run_typed(&tcl, "c inc\nm add 4\nset x [counter new 7]\nputs [list [c inc] [m read] [$x inc] [meter create q -scale 2]]\n"));
    CHECK(said("2 4 8 q\n"));
    CHECK(run_typed(&tcl, "set s make\nputs [list [catch {c nope} e] $e [catch {m nope} e] $e [catch {meter $s} e] $e]\n"));
    /* one written as it is, which the compiler on the chip sees */
    CHECK(!run_typed(&tcl, "meter make\n") && told("unknown method \"make\": must be create or new\n"));
    CHECK(said("1 {unknown method \"nope\": must be destroy, inc or log} 1 {unknown method \"nope\": must be add, destroy, read, unit or weigh} "
               "1 {unknown method \"make\": must be create or new}\n"));
    /* a class of the module defined in a text compiled on the chip makes objects too */
    CHECK(run_typed(&tcl, "oo::class create pt {variable x; constructor {a} {set x $a}; method x {} {return $x}}\n"
                          "set p [pt new 3]\nputs [$p x]\n$p destroy\n"));
    CHECK(said("3\n"));
    dgx_tcl_deinit(&tcl);
    CHECK(said("") && state.made == state.freed && memory.used == 0);
    modules_free();
}

/* a module whose objects are spoiled by hand: OBJVAR outside a method, a class of owners made, is refused when it is loaded */
static void test_spoiled(void)
{
    char        text[1024];
    size_t      size;
    dgxt_unit_t u;
    dgx_tcl_t   tcl;
    snprintf(text, sizeof text, "%scounter create c\nc inc\n", counter);
    uint8_t *mod = compile(text, &size);
    CHECK(mod && dgxt_unit_open(&cmem, &u, mod, size, NULL));
    if (!mod) return;
    /* the first OBJVAR of the module, and the OBJ_CREATE */
    uint8_t *objvar = NULL, *create = NULL;
    for (uint32_t bi = 0; bi < u.head->nblocks; bi++) {
        dgxt_insn_t in;
        uint8_t    *code = (uint8_t *)(uintptr_t)dgxt_unit_code(&u, bi);
        for (uint32_t pc = 0; pc < u.blocks[bi].size && dgxt_insn_decode(code, u.blocks[bi].size, pc, &in); pc += in.len) {
            if (in.op == DGXT_I_OBJVAR && !objvar) objvar = code + pc;
            if (in.op == DGXT_I_OBJ_CREATE) create = code + pc;
        }
    }
    CHECK(objvar && create);
    if (!objvar || !create) {
        dgxt_free(&cmem, mod, size);
        return;
    }
    /* the variable past those of the class */
    objvar[2] = 9;
    CHECK(setup(&tcl, &memory));
    dgx_tcl_unit_t unit;
    CHECK(dgx_tcl_load(&tcl, mod, size, &unit) == DGX_TCL_ERROR &&
          told("module refused: it makes objects this firmware leaves out, or spoiled ones\n"));
    objvar[2] = 0;
    /* the object in place of the local of a variable */
    objvar[1] = 0;
    CHECK(dgx_tcl_load(&tcl, mod, size, &unit) == DGX_TCL_ERROR &&
          told("module refused: it makes objects this firmware leaves out, or spoiled ones\n"));
    objvar[1] = 1;
    /* a class past those of the module */
    create[1] = 5;
    CHECK(dgx_tcl_load(&tcl, mod, size, &unit) == DGX_TCL_ERROR &&
          told("module refused: it makes objects this firmware leaves out, or spoiled ones\n"));
    create[1] = 0;
    /* the object, local 0 of each method, the constructor and the destructor among them, written in place of a variable */
    uint32_t writes = 0;
    for (uint32_t p = 0; p < u.head->nprocs; p++) {
        if (!dgxt_unit_method(&u, p)) continue;
        uint32_t    bi   = u.procs[p];
        uint8_t    *code = (uint8_t *)(uintptr_t)dgxt_unit_code(&u, bi);
        dgxt_insn_t in;
        for (uint32_t pc = 0; pc < u.blocks[bi].size && dgxt_insn_decode(code, u.blocks[bi].size, pc, &in); pc += in.len) {
            if (in.op != DGXT_I_STORE_L && in.op != DGXT_I_STORE_L_VOID && in.op != DGXT_I_INCR_L_K && in.op != DGXT_I_LAPPEND_L) continue;
            uint8_t slot  = code[pc + 1];
            code[pc + 1]  = 0;
            writes       += dgx_tcl_load(&tcl, mod, size, &unit) == DGX_TCL_ERROR &&
                      told("module refused: it makes objects this firmware leaves out, or spoiled ones\n");
            code[pc + 1]  = slot;
        }
    }
    CHECK(writes == 4);
    /* a name for the object, by which set, unset or upvar would reach it */
    uint16_t *names = (uint16_t *)(uintptr_t)dgxt_block_locals(&u, dgxt_unit_proc(&u, u.classes[0].ctor));
    names[0]        = names[1];
    CHECK(dgx_tcl_load(&tcl, mod, size, &unit) == DGX_TCL_ERROR && told("module refused: bad procedure parameters\n"));
    names[0] = DGXT_NONE16;
    CHECK(dgx_tcl_load(&tcl, mod, size, &unit) == DGX_TCL_OK);
    dgx_tcl_deinit(&tcl);
    dgxt_free(&cmem, mod, size);
    CHECK(memory.used == 0);
}

/* ---- Memory that fails -------------------------------------------------- */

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

/* a script of objects under memory that fails at each allocation in turn: all memory back, every meter let go */
static void test_oom(void)
{
    char text[2048];
    snprintf(text, sizeof text,
             "%s"
             "oo::class create box {superclass counter; variable w; constructor {} {set w [meter new -scale 2]}; method weigh {k} {$w add $k}}\n"
             "counter create c 1\n"
             "set d [counter new]\n"
             "set b [box new]\n"
             "$b weigh 3\n"
             "c inc\n"
             "$d inc\n"
             "meter create m\n"
             "m add 1\n"
             "set k counter\n"
             "set e [$k new 4]\n"
             "catch {$e nope}\n"
             "$e destroy\n"
             "$d destroy\n"
             "after 1 {c inc}\n"
             "after 2\n"
             "puts [list [c log] [m read]]\n",
             counter);
    size_t   size;
    uint8_t *module = compile(text, &size);
    CHECK(module != NULL);
    bool ended = false;
    for (fail_at = 1; module && !ended && fail_at < 20000; fail_at++) {
        dgx_tcl_memory_t       m = {.alloc = faulty_alloc, .free = faulty_free, .arg = NULL, .limit = 0};
        dgx_tcl_t              tcl;
        dgx_tcl_unit_t         unit;
        const dgx_tcl_config_t config = {.memory = &m, .stack_cells = 200, .output = put_out, .error = put_error};
        allocs                        = 0;
        nout = nerrors = 0;
        out[0] = errors[0] = 0;
        dgx_tcl_init(&tcl, &config);
        bool started = obj_add(&tcl, &state) == DGX_TCL_OK && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK &&
                       dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK;
        for (uint32_t t = 0; started && t < 100 && dgx_tcl_step(&tcl, t, 100000) >= 0; t++) {
        }
        ended = allocs < fail_at;
        /* the script ends, or out of memory stops it, or the set or the module is not added */
        CHECK(!started || strstr(out, "{inc inc} 1\n") || strstr(errors, "out of memory"));
        dgx_tcl_deinit(&tcl);
        CHECK(m.used == 0 && state.made == state.freed);
    }
    CHECK(ended);
    if (module) dgxt_free(&cmem, module, size);
}

int main(void)
{
    dgxt_tcmd_init(&cmds, &cmem);
    read_file(&cmds, "obj.tcmd");
    test_descriptions();
    test_module();
    test_program();
    test_compiler();
    test_spoiled();
    test_oom();
    dgxt_tcmd_free(&cmds);
    CHECK(memory.used == 0 && cmem.used == 0);
    CHECK_DONE();
}

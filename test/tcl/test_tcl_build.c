/*
 * test_tcl_build.c
 *
 *  A build that keeps only the commands its scripts call, as a firmware
 *  with dgx_tcl_need() is: the table dgx_tclc -T makes of what build.tcl
 *  and build_objects.tcl call, in place of build_all.c, and the set of
 *  build.tcmd, whose table holds only the commands they call or name in a
 *  callback, added by dgx_tcl_init() through its function. The module of
 *  build.tcl runs; a module that calls a core command left out is refused
 *  with its name, and so is one that calls a command of the set left out;
 *  a name made at run time finds neither. The build keeps the objects the
 *  scripts make, of the class bulb in C too, but no class of a module below
 *  a class in C: a module with one is refused, and one spoiled to pass for
 *  a plain class of objects fails with an error where it calls a method in
 *  C.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "build_tcl.h"
#include "check.h"
#include "dgx_tcl_priv.h"

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);
static char             out[512], error[512];
static int              adds;
static bool             light;

static void put_out(void *arg, const char *text, size_t len)
{
    size_t n = strlen(out);
    (void)arg;
    snprintf(out + n, sizeof out - n, "%.*s", (int)len, text);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)file, (void)line, (void)info;
    snprintf(error, sizeof error, "%s", message);
}

dgx_tcl_status_t light_set(dgx_tcl_call_t *call, bool on)
{
    light = on;
    return DGX_TCL_OK;
}

dgx_tcl_status_t light_get(dgx_tcl_call_t *call)
{
    return dgx_tcl_return_bool(call, light);
}

dgx_tcl_status_t light_blink(dgx_tcl_call_t *call, int32_t times)
{
    if (times & 1) light = !light;
    return DGX_TCL_OK;
}

dgx_tcl_status_t light_off(dgx_tcl_call_t *call)
{
    light = false;
    return DGX_TCL_OK;
}

dgx_tcl_status_t light_every(dgx_tcl_call_t *call, int32_t ms, dgx_tcl_callback_t handler)
{
    return DGX_TCL_OK;
}

dgx_tcl_status_t light_bulb_new(dgx_tcl_call_t *call, int32_t watts)
{
    int32_t *b = malloc(sizeof *b);
    if (!b) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
    *b = watts;
    return dgx_tcl_return_instance(call, b);
}

dgx_tcl_status_t light_bulb_dim(dgx_tcl_call_t *call, int32_t *self, int32_t by, dgx_tcl_str_t to)
{
    return dgx_tcl_return_int(call, by ? *self / by : 0);
}

/* the function of the set, which the table of the build names: dgx_tcl_init() calls it */
dgx_tcl_status_t light_add(dgx_tcl_t *tcl)
{
    adds++;
    return dgx_tcl_add_commands(tcl, &light_commands, NULL);
}

static dgxt_tcmd_t cmds;

/* the descriptions of the set, from its file, for the compiler */
static void read_cmds(void)
{
    static char          text[4096];
    FILE                *f = fopen("build.tcmd", "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "build.tcmd", text, n, &err));
}

/* the modules loaded, whose bytes stay until the interpreter ends */
static uint8_t *modules[16];
static size_t   sizes[16];
static int      nmodules;

/* the PARAM instructions of a module name variable 0, its classes holding none, as a spoiled module may */
static bool spoil_params;

static void spoil(uint8_t *module)
{
    dgxt_header_t *h = (dgxt_header_t *)(void *)module;
    dgxt_block_t  *b = (dgxt_block_t *)(void *)(module + h->blocks);
    for (uint32_t i = 0; i < h->nclasses; i++)
        ((dgxt_class_t *)(void *)(module + h->classes))[i].nparams = 0;
    for (uint32_t i = 0; i < h->nblocks; i++) {
        dgxt_insn_t in;
        for (uint32_t pc = 0; pc < b[i].size && dgxt_insn_decode(module + b[i].code, b[i].size, pc, &in); pc += in.len)
            if (in.op == DGXT_I_PARAM) module[b[i].code + pc + 1] = 0;
    }
}

/*
 * The classes of a module below a class in C made plain classes of objects, as a module spoiled so may have them,
 * the places of the methods in C emptied; and the last word of each call laid out when it runs, the value of an
 * option, made a word in a place, which the description has no place for.
 */
static bool spoil_below;

static void spoil_classes(uint8_t *module, size_t size)
{
    dgxt_unit_t u;
    CHECK(dgxt_unit_open(&cmem, &u, module, (uint32_t)size, NULL));
    dgxt_header_t *h = (dgxt_header_t *)(void *)module;
    dgxt_class_t  *k = (dgxt_class_t *)(void *)(module + h->classes);
    dgxt_block_t  *b = (dgxt_block_t *)(void *)(module + h->blocks);
    for (uint32_t i = 0; i < h->nclasses; i++) {
        uint16_t *slots = (uint16_t *)(void *)(module + k[i].slots);
        if (!(k[i].flags & DGXT_CLASS_BASE_C)) continue;
        k[i].flags = DGXT_CLASS_OBJECTS;
        k[i].base  = DGXT_NONE16;
        for (uint32_t j = 0; j < k[i].nslots; j++)
            if (slots[j] != DGXT_NONE16 && (slots[j] & DGXT_SLOT_C)) slots[j] = DGXT_NONE16;
    }
    for (uint32_t i = 0; i < h->nblocks; i++) {
        dgxt_insn_t in;
        for (uint32_t pc = 0; pc < b[i].size && dgxt_insn_decode(module + b[i].code, b[i].size, pc, &in); pc += in.len) {
            if (in.op != DGXT_I_INVOKE_C_X) continue;
            const dgxt_ustr_t *shape = dgxt_unit_str(&u, (uint32_t)in.imm);
            uint8_t           *last  = module + ((const uint8_t *)dgxt_ustr_bytes(shape) - module) + shape->len - 1;
            if (shape->len && *last >= DGXT_CWORD_OPTION) *last = DGXT_CWORD_POS;
        }
    }
}

/* a script compiled with every description, as dgx_tclc compiles one, then loaded and run; false when it is refused */
static bool run(dgx_tcl_t *tcl, const char *text)
{
    const dgxt_compile_opts_t opts = {.cmds = &cmds};
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    size_t                    size   = 0;
    dgx_tcl_unit_t            unit;
    out[0] = error[0] = 0;
    if (nmodules == 16 || !dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return false;
    }
    modules[nmodules] = module;
    sizes[nmodules++] = size;
    if (spoil_params) spoil(module);
    if (spoil_below) spoil_classes(module, size);
    bool loaded = dgx_tcl_load(tcl, module, size, &unit) == DGX_TCL_OK;
    if (loaded && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK) dgx_tcl_step(tcl, 0, 10000);
    /* the methods of the first class, for no object */
    for (uint32_t i = 0; loaded && i < dgxt_module_of(&unit)->unit.head->nprocs; i++)
        dgx_tcl_method_call(tcl, dgx_tcl_class_at(tcl, &unit, 0), dgx_tcl_proc_at(tcl, &unit, i), NULL, NULL, 0, 100, NULL);
    return loaded;
}

static void free_modules(void)
{
    while (nmodules--)
        dgxt_free(&cmem, modules[nmodules], sizes[nmodules]);
    nmodules = 0;
}

static bool said(const char *text, const char *wanted)
{
    if (!strstr(text, wanted)) fprintf(stderr, "    \"%s\", not \"%s\"\n", text, wanted);
    return strstr(text, wanted) != NULL;
}

int main(void)
{
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 200, .output = put_out, .error = put_error};
    dgx_tcl_t              tcl;
    read_cmds();

    /* the table keeps the core commands build.tcl calls, and dgx_tcl_init() adds the set by its function */
    CHECK(dgxt_core_fns[DGXT_CORE_PUTS] && !dgxt_core_fns[DGXT_CORE_LSORT] && !dgxt_core_fns[DGXT_CORE_FORMAT]);
    CHECK(dgxt_build.count == 1 && dgxt_build.sets[0].init == light_add);
    CHECK(light_commands.count == 4);
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK && adds == 1);

    /* the script of the build runs */
    CHECK(run(&tcl, "light set 1\nputs \"on: [light get]\"\nlight every 100 {light blink}") && said(out, "on: 1"));

    /* a core command left out: a module that calls it is refused, a name made at run time does not find it */
    CHECK(!run(&tcl, "puts [lsort {b a}]") && said(error, "module refused: it calls the command \"lsort\", which this firmware leaves out"));
    CHECK(run(&tcl, "set c lsort\nputs [catch {$c {b a}} m]$m") &&
          said(out, "1invalid command name \"lsort\": the firmware leaves it out, as no script of its build calls it"));
    CHECK(run(&tcl, "set c puts\n$c kept") && said(out, "kept"));

    /* a command of the set left out: a module that calls it is refused, a name made at run time does not find it */
    CHECK(!run(&tcl, "light off") && said(error, "module refused: it calls the command \"light off\", which is not added"));
    CHECK(run(&tcl, "set s off\nputs [catch {light $s} m]$m") && said(out, "1unknown or ambiguous subcommand \"off\""));

    /*
     * no set of the build has an owner, and its class holds no variables: the build keeps the classes and not the fields
     * of an owner. A module whose class holds variables is refused, and so is a spoiled one whose code names one; a class
     * with none runs
     */
    CHECK(!dgxt_build.owner && dgxt_build.classes);
    CHECK(!run(&tcl, "oo::class create k {variable mod; method tick {} {incr mod}}\n") &&
          said(error, "module refused: it uses fields of an owner this firmware leaves out"));
    spoil_params = true;
    CHECK(!run(&tcl, "oo::class create k {variable mod; method tick {} {return $mod}}\n") && said(error, "module refused: bad parameter"));
    spoil_params = false;
    CHECK(run(&tcl, "oo::class create k {method tick {} {puts ticks}}\nputs plain") && said(out, "plain\nticks"));

    /*
     * the build keeps the objects of the scripts, those of the class in C too, but no class of a module below a class in
     * C nor the methods C calls: a module with such a class is refused. One spoiled to pass for a plain class of
     * objects loads, and where its method calls the method in C with words the description cannot lay out, the error
     * names the object, as for any word 0 of a method in C
     */
    CHECK(dgxt_build.objects && !dgxt_build.cbase && !dgxt_build.calls);
    CHECK(run(&tcl, "bulb create b -watts 60\nputs [b dim -by 3 x]") && said(out, "20"));
    CHECK(!run(&tcl, "oo::class create k {superclass bulb}\nk new\n") &&
          said(error, "module refused: it makes objects this firmware leaves out, or spoiled ones"));
    spoil_below = true;
    CHECK(run(&tcl, "oo::class create k {superclass bulb; method m {x} {my dim $x -by 2}}\nset o [k new]\nputs [catch {$o m 5} r]$r") &&
          said(out, "1wrong # args: should be \"k#1 dim ?-by value? to\""));
    spoil_below = false;

    /* a set its function cannot add ends the interpreter, and dgx_tcl_init() says so */
    dgx_tcl_deinit(&tcl);
    free_modules();
    dgx_tcl_memory_t       none  = DGX_TCL_MEMORY_HEAP(1);
    const dgx_tcl_config_t tight = {.memory = &none, .stack_cells = 200, .output = put_out, .error = put_error};
    error[0]                     = 0;
    CHECK(dgx_tcl_init(&tcl, &tight) == DGX_TCL_ERROR && adds == 2 && said(error, "out of memory") && none.used == 0);
    CHECK(memory.used == 0);

    dgxt_tcmd_free(&cmds);
    CHECK_DONE();
}

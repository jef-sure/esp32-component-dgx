/*
 * test_tcl_refs.c
 *
 *  References to objects, and commands bound to the functions of a library.
 *  The objects of references: each let go exactly once, when the last value
 *  goes, when it is destroyed, or when the interpreter ends; the names of
 *  the program and of the scripts; texts that lead nowhere, a forged
 *  address among them, and texts kept after their object went, which lead
 *  to an object made later in the same place. The set of sensor.tcmd,
 *  bound to the made-up library of sensor_lib.c by dgx_tclc -H: what its
 *  functions give, their codes of failure as errors of Tcl. The lines type,
 *  errors and bind of files of descriptions and their errors. And memory
 *  that fails at each allocation and always comes back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "cmds_set.h"
#include "cmds_tcl.h"
#include "dgx_tcl_priv.h"
#include "sensor_lib.h"
#include "sensor_tcl.h"

/* the memory of the interpreters, and that of the compiler and the descriptions, apart */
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
        if (!b->s) abort();
    }
    memcpy(b->s + b->n, text, len);
    b->n += len;
    b->s[b->n] = 0;
}

static buf_t out, errors;

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    bput(&out, text, len);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)file, (void)line, (void)info;
    bput(&errors, message, strlen(message));
    bput(&errors, "\n", 1);
}

static void reset(void)
{
    out.n = errors.n = 0;
    bput(&out, "", 0);
    bput(&errors, "", 0);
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

/* whether the error function was told text, which is then taken */
static bool told(const char *text)
{
    bool same = !strcmp(errors.s, text);
    if (!same) fprintf(stderr, "    told \"%s\", not \"%s\"\n", errors.s, text);
    errors.n    = 0;
    errors.s[0] = 0;
    return same;
}

/* ---- Descriptions ------------------------------------------------------- */

/* cmds.tcmd and sensor.tcmd, for the compiler */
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
static const char *read_error(const char *text)
{
    static char          msg[DGXT_COMPILE_ERROR_MAX + 32];
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    dgxt_tcmd_init(&set, &cmem);
    msg[0] = 0;
    if (!dgxt_tcmd_read(&set, "a.tcmd", text, strlen(text), &err)) snprintf(msg, sizeof msg, "%u: %s", (unsigned)err.line, err.text);
    dgxt_tcmd_free(&set);
    return msg;
}

static bool reads_as(const char *text, const char *error)
{
    const char *got = read_error(text);
    if (strcmp(got, error)) fprintf(stderr, "    \"%s\" gives \"%s\", not \"%s\"\n", text, got, error);
    return !strcmp(got, error);
}

/* the lines type, errors and bind: what they say, and their errors with the line */
static void test_descriptions(void)
{
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    const char          *text = "prefix tcl_x_\n"
                                "type dev {struct dev *} dev_free\n"
                                "type font {const font_t *}\n"
                                "command draw {d dev} {-f font} {g font &big}\n"
                                "errors esp_err\n"
                                "bind dev read dev_read {d dev} {t out float} {n int 1}\n"
                                "errors none\n"
                                "bind dev count dev_count {n return int}\n"
                                "errors my_err my_err_t MY_OK my_err_text\n"
                                "bind dev open dev_open {bus int} {d out dev}\n"
                                "errors esp_err\n"
                                "bind dev id dev_id {d dev} {i return uint8}\n";
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "x.tcmd", text, strlen(text), &err) && set.ntypes == 2 && set.count == 5 && set.nerrors == 1);
    const dgxt_tcmd_type_t *dev = set.types[0], *font = set.types[1];
    CHECK(!strcmp(dev->desc.name, "dev") && !strcmp(dev->ctype, "struct dev *") && !strcmp(dev->release, "dev_free") && dev->line == 2);
    CHECK(!strcmp(font->ctype, "const font_t *") && !font->release);
    const dgxt_tcmd_cmd_t *draw = &set.cmds[0], *read = &set.cmds[1], *count = &set.cmds[2], *open = &set.cmds[3], *id = &set.cmds[4];
    CHECK(draw->cmd.nwords == 3 && draw->cmd.words[0].kind == DGX_TCL_REF && draw->cmd.words[0].type == &dev->desc && !draw->bind);
    CHECK(draw->cmd.words[1].type == &font->desc && (draw->cmd.words[1].flags & DGX_TCL_WORD_OPTION) && !strcmp(draw->cmd.words[2].def, "&big"));
    CHECK(!strcmp(read->bind, "dev_read") && !strcmp(read->errors->name, "esp_err") && read->cmd.nwords == 2 && read->nouts == 1);
    CHECK(!strcmp(read->outs[0].name, "t") && read->outs[0].kind == DGXT_OUT_FLOAT && read->outs[0].at == 1);
    CHECK(!count->errors && count->nouts == 1 && count->outs[0].at == DGXT_OUT_RETURN && count->outs[0].kind == DGXT_OUT_INT);
    CHECK(!strcmp(open->errors->name, "my_err") && !strcmp(open->errors->ok, "MY_OK") && open->outs[0].kind == DGXT_OUT_REF &&
          open->outs[0].type == dev);
    /* a function with a result gives it, and its code is no failure */
    CHECK(!id->errors && id->outs[0].kind == DGXT_OUT_UINT8);
    dgxt_tcmd_free(&set);

    /* the name of the type of a word of a reference is part of its signature, its type in C is not */
    uint32_t          sigs[3];
    const char *const of[3] = {"type a {x *}\ncommand c {v a}\n", "type b {x *}\ncommand c {v b}\n", "type a {y *}\ncommand c {v a}\n"};
    for (int i = 0; i < 3; i++) {
        dgxt_tcmd_init(&set, &cmem);
        CHECK(dgxt_tcmd_read(&set, "p.tcmd", of[i], strlen(of[i]), &err));
        sigs[i] = set.cmds[0].cmd.sig;
        dgxt_tcmd_free(&set);
    }
    CHECK(sigs[0] != sigs[1] && sigs[0] == sigs[2]);

    CHECK(reads_as("type\n", "1: wrong # args: should be \"type name ctype ?release?\""));
    CHECK(reads_as("type 1a {x *}\n", "1: the name of type \"1a\" is no name in C"));
    CHECK(reads_as("type int {x *}\n", "1: \"int\" cannot name a type: the words of the descriptions use it"));
    CHECK(reads_as("type out {x *}\n", "1: \"out\" cannot name a type: the words of the descriptions use it"));
    CHECK(reads_as("type a {x *}\ntype a {y *}\n", "2: type \"a\" is described twice"));
    CHECK(reads_as("type a {*x}\n", "1: the type \"*x\" of type \"a\" is no type in C"));
    CHECK(reads_as("type a {x  *}\n", "1: the type \"x  *\" of type \"a\" is no type in C"));
    CHECK(reads_as("type a x f(\n", "1: the function \"f(\" of type \"a\" is no name in C"));
    CHECK(reads_as("command c {v a}\ntype a {x *}\n",
                   "1: bad kind \"a\": must be any, int, float, bool, uint32, int64, enum, list, var, body, script, expr, value, args, callback, new, "
                   "given, proc, method, bytes, phrase, @ and a group of options, a type described before, or an enum of numbers described before"));
    CHECK(reads_as("type a {x *}\ncommand c {v a hello}\n",
                   "2: bad name \"hello\" of word \"v\": a reference is named & and parts of letters, digits and _ joined by dots"));
    CHECK(reads_as("type a {x *}\ncommand c {v a &d.0x1}\n",
                   "2: bad name \"&d.0x1\" of word \"v\": no part of a name may begin with 0x, which only a reference without a name has"));
    CHECK(reads_as("type a {x *}\ncommand c {v a {}}\n", ""));
    CHECK(reads_as("command &c\n", "1: \"&c\" cannot be a command: a name that begins with & is a reference, which is a value"));
    CHECK(reads_as("errors\n", "1: wrong # args: should be \"errors name ?ctype ok text?\""));
    CHECK(reads_as("errors posix\n",
                   "1: unknown errors \"posix\": must be esp_err, none, or one described with its type, its code of success and the "
                   "function that names a code"));
    CHECK(reads_as("errors esp_err esp_err_t ESP_OK f\n", "1: errors \"esp_err\" is described already"));
    CHECK(reads_as("errors e e_t 010 f\n", "1: the code of success \"010\" of errors \"e\" is neither a name in C nor an integer"));
    CHECK(reads_as("errors e e_t -1 f\nerrors none\nerrors e\n", ""));
    CHECK(reads_as("errors e e_t 0 f(\n", "1: the function \"f(\" of errors \"e\" is no name in C"));
    CHECK(reads_as("bind d\n", "1: wrong # args: should be \"bind name ?subcommand? function ?word ...?\""));
    CHECK(reads_as("bind d {n int}\n", "1: wrong # args: should be \"bind name ?subcommand? function ?word ...?\""));
    CHECK(reads_as("bind d r f n\n", "1: the words of a bound function are written in braces: {n}"));
    CHECK(reads_as("bind d f(\n", "1: the function \"f(\" is no name in C"));
    CHECK(reads_as("bind d f {v list}\n", "1: a bound function cannot take word \"v\" of the kind list: a command with a function of its own can"));
    CHECK(reads_as("bind d f {args}\n", "1: a bound function cannot take word \"args\" of the kind args: a command with a function of its own can"));
    CHECK(reads_as("bind d f {v out}\n", "1: a word out has a name and a kind: {v out float}"));
    CHECK(reads_as("bind d f {v out double}\n",
                   "1: bad kind \"double\" of word \"v\": must be int, int8, int16, int32, int64, uint8, uint16, uint32, float, bool, or a type described "
                   "before"));
    CHECK(reads_as("bind d f {a return int} {b return int}\n", "1: a function has one result, and two words return it"));
    CHECK(reads_as("bind d f {a out int} {a out int}\n", "1: two words are named \"a\""));
    CHECK(reads_as("bind d f {a int} {a out int}\n", "1: two words are named \"a\""));
    CHECK(reads_as("type t {x *}\nbind d f {a out t} {b out int}\n", "2: word \"a\" gives a reference, which a bound function gives alone"));
    CHECK(reads_as("bind set f\n", "1: \"set\" is a core command and cannot be redefined"));
    CHECK(reads_as("bind d f\nbind d f\n", "2: command \"d\" is described twice"));
    CHECK(reads_as("type t {x *}\nbind d f {a t} {b out t}\n", ""));
    CHECK(reads_as("kind a\n",
                   "1: unknown line \"kind\": must be bind, callback, class, command, const, constructor, declare, enum, errors, field, functions, include, "
                   "instance, options, owner, prefix, struct, subcommand, or type"));
    /* a type is of the file that describes it */
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "p.tcmd", "type a {x *}\n", 13, &err));
    CHECK(!dgxt_tcmd_read(&set, "q.tcmd", "command c {v a}\n", 16, &err) && err.file == 1 && strstr(err.text, "bad kind \"a\""));
    dgxt_tcmd_free(&set);
}

/* ---- Interpreters ------------------------------------------------------- */

static uint8_t *compile(const char *text, size_t *size)
{
    const dgxt_compile_opts_t opts = {.cmds = &cmds, .source = true};
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, size, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return NULL;
    }
    return module;
}

static cmds_state_t state;

/* an interpreter with both sets added */
static bool setup(dgx_tcl_t *tcl, dgx_tcl_memory_t *m)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 200, .output = put_out, .error = put_error};
    reset();
    sensors_made = sensors_deleted = 0;
    dgx_tcl_init(tcl, &config);
    return cmds_add(tcl, &state) == DGX_TCL_OK && dgx_tcl_add_commands(tcl, &tsen_commands, NULL) == DGX_TCL_OK;
}

static void done(dgx_tcl_t *tcl)
{
    cmds_release(tcl, &state);
    dgx_tcl_deinit(tcl);
}

/* the modules of the scripts run: a module is read where it lies, so it stays until its interpreter ends */
static uint8_t *modules[64];
static size_t   sizes[64], nmodules;

static void modules_free(void)
{
    for (size_t i = 0; i < nmodules; i++)
        dgxt_free(&cmem, modules[i], sizes[i]);
    nmodules = 0;
}

/* a script run until no script is ready or waits */
static bool run(dgx_tcl_t *tcl, const char *text)
{
    dgx_tcl_unit_t unit;
    size_t         size;
    uint8_t       *module = compile(text, &size);
    if (!module || nmodules == 64) return false;
    modules[nmodules] = module;
    sizes[nmodules++] = size;
    bool ok           = dgx_tcl_load(tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK;
    for (uint32_t t = 0; ok && t < 100 && dgx_tcl_step(tcl, t, 100000) >= 0; t += 10) {
    }
    return ok;
}

/* ---- References --------------------------------------------------------- */

/* objects let go when the last value goes, when destroyed, and when the interpreter ends: each once */
static void test_lifetime(void)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "set a [thing make 1]\n"
                    "thing make 2\n"
                    "thing named &b 3\n"
                    "set ::l [list [thing make 4] &main]\n"
                    "puts [thing counts]\n"));
    CHECK(said("4 1\n") && cmds_things_made == 4 && cmds_things_freed == 1);
    /* the first is held by a global, the third by its name, the fourth by a list in a global */
    CHECK(run(&tcl, "unset a; puts [thing counts]; thing kill &b; puts [thing counts]; set ::l {}; puts [thing counts]\n"));
    CHECK(said("4 2\n4 3\n4 4\n"));
    /* those still held go with the interpreter */
    CHECK(run(&tcl, "set ::c [thing make 5]; thing named &d 6; thing named &e 7; thing kill &d\n"));
    CHECK(cmds_things_made == 7 && cmds_things_freed == 5);
    done(&tcl);
    CHECK(cmds_things_made == 7 && cmds_things_freed == 7 && memory.used == 0 && !errors.n);
    modules_free();
}

/* a reference the program kept past the end of the interpreter: its object goes with the interpreter, its record with the value */
static void test_kept(void)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "stash [list [thing make 1] [thing named &k 2]]\n"));
    CHECK(state.stashed && cmds_things_made == 2 && cmds_things_freed == 0);
    /* no cmds_release(): the value stays the program's */
    dgx_tcl_deinit(&tcl);
    CHECK(cmds_things_freed == 2 && memory.used > 0);
    dgx_tcl_value_release(&tcl, &state.stash);
    state.stashed = false;
    CHECK(cmds_things_freed == 2 && memory.used == 0);
    modules_free();
}

/* the names the program gives: errors told, objects lent and never let go, names taken away */
static void test_program_names(void)
{
    static cmds_thing_t lent = {.n = 7};
    dgx_tcl_t           tcl;
    CHECK(setup(&tcl, &memory));
    CHECK(dgx_tcl_ref_add(&tcl, "screen", &tcmd_thing_type, &lent) == DGX_TCL_ERROR &&
          told("can't add reference \"screen\": a reference is named & and parts of letters, digits and _ joined by dots\n"));
    CHECK(dgx_tcl_ref_add(&tcl, "&lcd.0x1", &tcmd_thing_type, &lent) == DGX_TCL_ERROR &&
          told("can't add reference \"&lcd.0x1\": no part of a name may begin with 0x, which only a reference without a name has\n"));
    CHECK(dgx_tcl_ref_add(&tcl, "&main", &tcmd_thing_type, &lent) == DGX_TCL_ERROR && told("can't add reference \"&main\": the name is taken\n"));
    CHECK(dgx_tcl_ref_add(&tcl, "&x", &tcmd_thing_type, NULL) == DGX_TCL_ERROR &&
          told("can't add reference \"&x\": no object, or a type not named by letters, digits and _\n"));
    CHECK(dgx_tcl_ref_remove(&tcl, "&nope") == DGX_TCL_ERROR && told("can't remove reference \"&nope\": no reference has the name\n"));
    CHECK(dgx_tcl_ref_add(&tcl, "&lent", &tcmd_thing_type, &lent) == DGX_TCL_OK);
    CHECK(run(&tcl, "set ::v &lent; set ::w [thing named &own 3]; puts [thing value $v]\n") && said("7\n"));
    /* taken away, the name leads nowhere; an object a script made is let go */
    CHECK(dgx_tcl_ref_remove(&tcl, "&lent") == DGX_TCL_OK && dgx_tcl_ref_remove(&tcl, "&own") == DGX_TCL_OK && cmds_things_freed == 1);
    CHECK(run(&tcl, "puts [catch {thing value $v} m]$m; puts [catch {thing value $w} m]$m\n"));
    CHECK(said("1can not find thing named \"&lent\"\n1can not find thing named \"&own\"\n"));
    /* a name taken away may be given again */
    CHECK(dgx_tcl_ref_add(&tcl, "&lent", &tcmd_thing_type, &lent) == DGX_TCL_OK && run(&tcl, "puts [thing value $v]\n") && said("7\n"));
    done(&tcl);
    CHECK(memory.used == 0 && cmds_things_freed == cmds_things_made && lent.n == 7);
    modules_free();
}

/* texts that lead to records, checked against the records the interpreter has, a forged address among them */
static void test_find(void)
{
    dgx_tcl_t      tcl;
    dgxt_ctx_t     own;
    dgxt_object_t *a, *b, *found;
    dgxt_value_t   r, text;
    char           t[64];
    CHECK(setup(&tcl, &memory));
    dgxt_ctx_own(&tcl, &own);
    CHECK(dgxt_object_new(&tcl, &tcmd_gadget_type, &state.gadgets[0], NULL, 0, 0, &a) == DGXT_OBJECT_OK);
    CHECK(dgxt_object_new(&tcl, &tcmd_gadget_type, &state.gadgets[1], NULL, 0, 0, &b) == DGXT_OBJECT_OK);
    struct
    {
        uintptr_t      addr;
        const char    *type;
        dgxt_object_t *want;
    } texts[] = {
        {(uintptr_t)a,     "gadget", a   },
        {(uintptr_t)b,     "gadget", b   },
        /* inside a record, past the last, of another type */
        {(uintptr_t)a + 8, "gadget", NULL},
        {(uintptr_t)b + 1, "gadget", NULL},
        {(uintptr_t)&tcl,  "gadget", NULL},
        {(uintptr_t)a,     "thing",  NULL},
    };
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        size_t n = (size_t)snprintf(t, sizeof t, "&%s.%p", texts[i].type, (void *)texts[i].addr);
        CHECK(dgxt_str_new(&memory, t, n, &text) == DGXT_OK);
        found       = NULL;
        int32_t c   = dgxt_object_find(&own, NULL, text, &found, &r);
        bool    hit = !c && found == texts[i].want;
        CHECK(texts[i].want ? hit : c == DGX_TCL_ERROR);
        if (c) dgxt_drop(&memory, r);
        /* the text a record makes is the one found */
        if (texts[i].want) {
            dgxt_text_t made;
            CHECK(dgxt_text_of(&memory, (dgxt_value_t){.kind = DGXT_REF, .ref = texts[i].want}, &made) == DGXT_OK && made.len == n &&
                  !memcmp(made.bytes, t, n));
        }
        dgxt_drop(&memory, text);
    }
    dgxt_drop(&memory, (dgxt_value_t){.kind = DGXT_REF, .ref = a});
    dgxt_drop(&memory, (dgxt_value_t){.kind = DGXT_REF, .ref = b});
    CHECK(tcl.nobjects == 0 && !tcl.objects);
    dgxt_ctx_own_end(&own);
    done(&tcl);
    CHECK(memory.used == 0);
    modules_free();
}

/*
 * Memory that gives the record of a reference to a thing or a gadget, freed last, again to the next piece of its
 * size, as an allocator may. Only those records are kept: other pieces of the same size, of which there are more on
 * 32 bits, where the sizes of records meet, would take their places first.
 */
typedef struct
{
    void  *ptr[64];
    size_t n;
} recycle_t;

static void *recycle_alloc(void *arg, size_t size)
{
    recycle_t *r = arg;
    if (size == sizeof(dgxt_object_t) && r->n) return r->ptr[--r->n];
    return malloc(size);
}

static void recycle_free(void *arg, void *ptr, size_t size)
{
    recycle_t           *r = arg;
    const dgxt_object_t *o = ptr;
    if (size != sizeof *o || (o->type != &tcmd_thing_type && o->type != &tcmd_gadget_type)) {
        free(ptr);
        return;
    }
    if (r->n == 64) {
        free(r->ptr[0]);
        memmove(&r->ptr[0], &r->ptr[1], 63 * sizeof *r->ptr);
        r->n--;
    }
    r->ptr[r->n++] = ptr;
}

/* a text kept after its object went leads to an object of the same type made later in the same place, as file5 does in Tcl */
static void test_stale(void)
{
    recycle_t        r = {0};
    dgx_tcl_memory_t m = {.alloc = recycle_alloc, .free = recycle_free, .arg = &r};
    dgx_tcl_t        tcl;
    CHECK(setup(&tcl, &m));
    CHECK(run(&tcl, "set ::s [string range \"[thing make 1].\" 0 end-1]\n"
                    "set ::t [thing make 2]\n"
                    "puts [expr {$s eq $t}][catch {thing value $s} m][string map [list $s S] $m]\n"
                    /* another type in the same place: the text leads nowhere */
                    "set ::u [string range \"[thing make 3].\" 0 end-1]\n"
                    "set ::g [gadget 0]\n"
                    "puts [expr {[string range $g 7 end] eq [string range $u 6 end]}][catch {thing value $u} m][string map [list $u U] $m]\n"));
    /*
     * The memory gives the place freed again, unless the small pieces are cut from pages, which give their places in
     * an order of their own: then the place may be another one, where the text leads nowhere.
     */
    const char *again = "102\n11can not find thing named \"U\"\n";
    CHECK(!strcmp(out.s, again) || (DGXT_PAGES && (!strcmp(out.s, "01can not find thing named \"S\"\n01can not find thing named \"U\"\n") ||
                                                   !strcmp(out.s, "102\n01can not find thing named \"U\"\n") ||
                                                   !strcmp(out.s, "01can not find thing named \"S\"\n11can not find thing named \"U\"\n"))));
    if (!DGXT_PAGES) CHECK(said(again));
    reset();
    done(&tcl);
    CHECK(m.used == 0);
    while (r.n)
        free(r.ptr[--r.n]);
    modules_free();
}

/* ---- Functions of types ------------------------------------------------- */

static dgx_tcl_t *inside; /* the interpreter the functions of the types below try to run */

/* tries what a function of a type must not do: each is refused */
static void release_trying(void *object)
{
    static cmds_thing_t other;
    (void)object;
    CHECK(dgx_tcl_step(inside, 0, 10) == -1);
    dgx_tcl_deinit(inside);
    CHECK(dgx_tcl_ref_add(inside, "&late", &tcmd_thing_type, &other) == DGX_TCL_ERROR);
    CHECK(dgx_tcl_ref_remove(inside, "&main") == DGX_TCL_ERROR);
}

static const dgx_tcl_type_t trying = {"trying", release_trying, NULL};

/* an owned object of a type, its one value kept by the state as stash */
static void stash_object(dgx_tcl_t *tcl, const dgx_tcl_type_t *type, void *ptr)
{
    dgxt_object_t *o;
    if (state.stashed) dgx_tcl_value_release(tcl, &state.stash);
    CHECK(dgxt_object_new(tcl, type, ptr, NULL, 0, DGXT_OBJECT_OWNED, &o) == DGXT_OBJECT_OK);
    state.stash   = (dgxt_value_t){.kind = DGXT_REF, .ref = o};
    state.stashed = true;
}

/* the function of a type runs inside the interpreter, which refuses to be run or ended, and to take or give names, meanwhile */
static void test_release_inside(void)
{
    static int objects[3];
    dgx_tcl_t  tcl;
    const char refused[] = " refused: called from the function of a watch, of a change, or of a type";
    CHECK(setup(&tcl, &memory));
    inside = &tcl;
    /* destroyed by a command, let go with its last value by the program, and with the interpreter */
    stash_object(&tcl, &trying, &objects[0]);
    CHECK(run(&tcl, "thing kill [unstash] -any\n"));
    stash_object(&tcl, &trying, &objects[1]);
    cmds_release(&tcl, &state);
    stash_object(&tcl, &trying, &objects[2]);
    CHECK(run(&tcl, "set ::keep [unstash]\n"));
    cmds_release(&tcl, &state);
    dgx_tcl_deinit(&tcl);
    size_t n = 0;
    for (const char *p = errors.s; (p = strstr(p, refused)); p++)
        n++;
    CHECK(n == 12 && memory.used == 0);
    reset();
    modules_free();
}

/* lets go of the value of its own object that the program kept, while the object is destroyed */
static void release_letting_go(void *object)
{
    (void)object;
    if (state.stashed) dgx_tcl_value_release(inside, &state.stash);
    state.stashed = false;
    cmds_things_freed++;
}

static const dgx_tcl_type_t letting_go = {"letting", release_letting_go, NULL};

/* a function of a type that lets go of the last value of its own object, which then goes after it */
static void test_release_last(void)
{
    static int object;
    dgx_tcl_t  tcl;
    CHECK(setup(&tcl, &memory));
    inside = &tcl;
    stash_object(&tcl, &letting_go, &object);
    CHECK(run(&tcl, "set s [string range \"[unstash]. \" 0 end-2]\nthing kill $s -any\nputs [catch {thing kill $s -any}]\n"));
    CHECK(said("1\n") && cmds_things_freed == 1 && !state.stashed);
    done(&tcl);
    CHECK(memory.used == 0);
    modules_free();
}

/*
 * A function of a type that reads and writes the variable that held the last
 * value of its object, itself or in a list or a dictionary. The commands that
 * change a dictionary in a variable leave the variable without a value while
 * they change it.
 */
static void release_writing(void *object)
{
    (void)object;
    static const char text[] = "written by the release function";
    dgx_tcl_value_t   now;
    if (state.watching)
        CHECK((dgx_tcl_var_get(inside, state.watched, &now) != DGX_TCL_OK || now.kind != DGXT_REF) &&
              dgx_tcl_var_set_str(inside, state.watched, text, strlen(text)) == DGX_TCL_OK);
    cmds_things_freed++;
}

static const dgx_tcl_type_t writing = {"writing", release_writing, NULL};

static void test_release_writing(void)
{
#define WRITTEN "written by the release function"
    static const struct
    {
        const char *script, *said;
    } scripts[] = {
        {"set g [list [unstash] 2]; watch g; stash 0; set r [lset g 0 5]; puts <$r><$g>\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"proc p {} { global g; set r [lset g 0 5]; puts <$r><$g> }\nset g [list [unstash] 2]; watch g; stash 0; p\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"proc p {n} { upvar 1 $n v; set r [lset v 0 5]; puts <$r><$v> }\nset g [list [unstash] 2]; watch g; stash 0; p g\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"set g [list [unstash] 2]; watch g; stash 0; lset g 0 5; puts <$g><$g>\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"proc w {} { global g; set g 5; return }\nset g 1; w; set g [unstash]; watch g; stash 0; w; puts <$g><$g>\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"proc p {} { global g; set g 5; puts <$g><$g> }\nset g [unstash]; watch g; stash 0; p\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"proc w {} { global g; set r [set g 5] }\nset g 1; w; set g [unstash]; watch g; stash 0; w; puts <$g><$g>\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"set g [unstash]; watch g; stash 0; append g x; puts <$g><$g>\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"set g [unstash]; watch g; stash 0; append g x y; puts <$g><$g>\n", "<" WRITTEN "><" WRITTEN ">\n"},
        {"set g [dict create k [unstash]]; watch g; stash 0; dict set g k 5; puts <$g><$g>\n", "<k 5><k 5>\n"},
        {"proc p {} { global g; set r [dict set g k 5]; puts <$g><$r> }\nset g [dict create k [unstash]]; watch g; stash 0; p\n", "<k 5><k 5>\n"},
        {"set g [dict create k [unstash] j 1]; watch g; stash 0; dict unset g k; puts <$g><$g>\n", "<j 1><j 1>\n"},
        {"set g [dict create a [dict create b [unstash]]]; watch g; stash 0; dict set g a b 5; puts <$g><$g>\n", "<a {b 5}><a {b 5}>\n"},
    };
    static int object;
    for (size_t i = 0; i < sizeof scripts / sizeof *scripts; i++) {
        dgx_tcl_t tcl;
        CHECK(setup(&tcl, &memory));
        inside = &tcl;
        stash_object(&tcl, &writing, &object);
        CHECK(run(&tcl, scripts[i].script));
        CHECK(said(scripts[i].said) && cmds_things_freed == 1);
        done(&tcl);
        CHECK(memory.used == 0 && !errors.n);
        reset();
        modules_free();
    }
}
#undef WRITTEN

/* a reference of one interpreter given to another is read there as its text, which leads to no object of the other */
static void test_two_interpreters(void)
{
    static cmds_state_t    second;
    dgx_tcl_t              one, two;
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 200, .output = put_out, .error = put_error};
    CHECK(setup(&one, &memory));
    CHECK(run(&one, "stash [thing make 9]\n") && state.stashed && one.nobjects == 1);
    dgx_tcl_init(&two, &config);
    CHECK(cmds_add(&two, &second) == DGX_TCL_OK);
    second.stash   = dgx_tcl_value_keep(&two, state.stash);
    second.stashed = true;
    CHECK(run(&two, "puts [catch {thing value [unstash]} m][string match {can not find thing named \"&thing.0x*\"} $m]\n"
                    "puts [catch {thing kill [unstash]}]\n"));
    CHECK(said("11\n1\n") && one.nobjects == 1 && !two.nobjects && cmds_things_freed == 0);
    cmds_release(&two, &second);
    dgx_tcl_deinit(&two);
    cmds_release(&one, &state);
    CHECK(!one.nobjects && cmds_things_freed == 1);
    dgx_tcl_deinit(&one);
    CHECK(memory.used == 0);
    modules_free();
}

/* the objects of the references a type lets go, in order */
static char let_go_order[8];

static void release_logged(void *object)
{
    size_t n = strlen(let_go_order);
    if (n + 1 < sizeof let_go_order) let_go_order[n] = *(const char *)object;
}

static const dgx_tcl_type_t logged = {"logged", release_logged, NULL};

/* the interpreter that ends lets go of its objects, with names and without, the last made first */
static void test_end_order(void)
{
    static const char names[] = "abcd";
    dgx_tcl_t         tcl;
    dgxt_object_t    *o[4];
    CHECK(setup(&tcl, &memory));
    CHECK(dgxt_object_new(&tcl, &logged, (void *)&names[0], "&a", 2, DGXT_OBJECT_OWNED, &o[0]) == DGXT_OBJECT_OK);
    CHECK(dgxt_object_new(&tcl, &logged, (void *)&names[1], NULL, 0, DGXT_OBJECT_OWNED, &o[1]) == DGXT_OBJECT_OK);
    CHECK(dgxt_object_new(&tcl, &logged, (void *)&names[2], DGX_TCL_LIT("&c"), DGXT_OBJECT_OWNED, &o[2]) == DGXT_OBJECT_OK);
    CHECK(dgxt_object_new(&tcl, &logged, (void *)&names[3], NULL, 0, DGXT_OBJECT_OWNED, &o[3]) == DGXT_OBJECT_OK);
    /* the names hold theirs alone; the program holds those without */
    o[0]->refs--;
    o[2]->refs--;
    let_go_order[0] = 0;
    done(&tcl);
    CHECK(!strcmp(let_go_order, "dcba") && memory.used > 0);
    dgxt_drop(&memory, (dgxt_value_t){.kind = DGXT_REF, .ref = o[1]});
    dgxt_drop(&memory, (dgxt_value_t){.kind = DGXT_REF, .ref = o[3]});
    CHECK(!strcmp(let_go_order, "dcba") && memory.used == 0);
    modules_free();
}

/*
 * The same for the objects the scripts hold, wherever their values lie: in global variables, in the locals of a
 * procedure that waits, in lists and dictionaries. The values go before the objects, which go the last made first.
 */
static void test_end_order_scripts(void)
{
    static const char *const scripts[] = {
        "set bus [thing make 1]; thing named &dev 2; set x [thing make 3]; thing named &y 4",
        "proc p {} {set bus [thing make 1]; thing named &dev 2; set x [thing make 3]; thing named &y 4; snooze 100000}; p",
        "set l [list [thing make 1] [thing make 2]]; set d [dict create a [thing make 3] b [thing make 4]]; set z [thing make 5]",
    };
    static const char *const want[] = {"4321", "4321", "54321"};
    for (size_t i = 0; i < sizeof scripts / sizeof *scripts; i++) {
        dgx_tcl_t tcl;
        CHECK(setup(&tcl, &memory) && run(&tcl, scripts[i]));
        done(&tcl);
        if (strcmp(cmds_things_order, want[i])) fprintf(stderr, "    script %u: let go %s, not %s\n", (unsigned)i, cmds_things_order, want[i]);
        CHECK(!strcmp(cmds_things_order, want[i]) && memory.used == 0);
        modules_free();
    }
}

/* types written by hand, names the program gives, and the arrays of records, which give back memory as they empty */
static void test_records(void)
{
    static const dgx_tcl_type_t spaced = {"bad type", NULL, NULL};
    static int                  objects[64];
    dgx_tcl_t                   tcl;
    dgxt_object_t              *o[64];
    CHECK(sizeof(dgx_tcl_word_t) == 4 * sizeof(void *));
    CHECK(setup(&tcl, &memory));
    CHECK(dgxt_object_new(&tcl, &spaced, &objects[0], NULL, 0, 0, &o[0]) == DGXT_OBJECT_BAD_TYPE);
    CHECK(dgx_tcl_ref_add(&tcl, "&x", &spaced, &objects[0]) == DGX_TCL_ERROR &&
          told("can't add reference \"&x\": no object, or a type not named by letters, digits and _\n"));
    CHECK(dgx_tcl_ref_add(&tcl, NULL, &tcmd_gadget_type, &objects[0]) == DGX_TCL_ERROR && told("can't add reference \"\": no name\n"));
    CHECK(dgx_tcl_ref_remove(&tcl, NULL) == DGX_TCL_ERROR && told("can't remove reference \"\": no reference has the name\n"));
    for (int i = 0; i < 64; i++)
        CHECK(dgxt_object_new(&tcl, &tcmd_gadget_type, &objects[i], NULL, 0, 0, &o[i]) == DGXT_OBJECT_OK);
    CHECK(tcl.nobjects == 64 && tcl.objects_cap == 64);
    for (int i = 2; i < 64; i++)
        dgxt_drop(&memory, (dgxt_value_t){.kind = DGXT_REF, .ref = o[i]});
    CHECK(tcl.nobjects == 2 && tcl.objects_cap == 8);
    dgxt_drop(&memory, (dgxt_value_t){.kind = DGXT_REF, .ref = o[0]});
    dgxt_drop(&memory, (dgxt_value_t){.kind = DGXT_REF, .ref = o[1]});
    CHECK(!tcl.nobjects && !tcl.objects_cap && !tcl.objects);
    done(&tcl);
    CHECK(memory.used == 0);
    modules_free();
}

/* ---- Commands bound to a library ---------------------------------------- */

/* what the functions of the library give: values, lists, references, codes of failure */
static void test_bind(void)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "set s [sensor new 1]\n"
                    "puts [string match {&sensor.0x*} $s]\n"
                    "puts [sensor temperature $s]\n"
                    "puts [sensor all $s]\n"
                    "puts [sensor scaled $s][sensor scaled $s 2]\n"
                    "sensor rate $s 0xffffffff; puts [sensor hz $s]\n"
                    "sensor label $s hello; sensor fault $s yes\n"
                    "puts [catch {sensor temperature $s} m o]$m|[dict get $o -errorcode]\n"
                    "puts [catch {sensor rate $s 0} m o]$m|[dict get $o -errorcode]\n"
                    "puts [catch {sensor label $s {far too long a label}} m]$m\n"
                    "puts [catch {sensor new -1} m o]$m|[dict get $o -errorcode]\n"
                    "puts [catch {sensor open -1} m]$m\n"
                    "set d [sensor open 2]; puts [sensor id $d][sensor count]\n"
                    "puts [sensor mode $d fast][sensor busy $d][sensor mode $d n][sensor busy $d]\n"
                    "sensor reset $d; puts [sensor temperature $d]\n"
                    "puts [sensor since 1],[sensor since 1 -to [sensor clock]],[catch {sensor since [sensor clock] -to 5}]\n"
                    "puts [catch {sensor calibrate $d 1 -verbose} m o]$m|[dict get $o -errorcode]\n"
                    "puts \\{[sensor calibrate $d 3]\\}\n"
                    "set t [thing make 1]; puts [catch {sensor temperature $t} m][string map [list $t T] $m]\n"
                    "puts [catch {sensor temperature &main} m]$m\n"
                    "unset s; puts [sensor count]\n"));
    CHECK(said("1\n21.5\n21.5 40.25 -300\n2.54.0\n-1\n"
               "1ESP_ERR_TIMEOUT|ESP_ERR ESP_ERR_TIMEOUT 263\n"
               "1ESP_ERR_INVALID_ARG|ESP_ERR ESP_ERR_INVALID_ARG 258\n"
               "1ESP_ERR_INVALID_ARG\n"
               "1ESP_ERR_INVALID_ARG|ESP_ERR ESP_ERR_INVALID_ARG 258\n"
               "1sensor_open gave no sensor\n"
               "2022\n"
               "0120\n"
               "22.5\n8999999999,7000000000,1\n"
               "1too few points|SENSOR_ERR {too few points} 7\n"
               "{}\n"
               "1expected reference to sensor but \"T\" refers to thing\n"
               "1expected reference to sensor but \"&main\" refers to thing\n"
               "1\n"));
    done(&tcl);
    CHECK(sensors_made == 2 && sensors_deleted == 2 && memory.used == 0);
    modules_free();
}

/* calls of bound commands checked at build time, as those of any command in C */
static void test_bind_compile(void)
{
    size_t   size;
    uint8_t *module;
    struct
    {
        const char *text, *error;
    } bad[] = {
        {"sensor temperature",          "1: wrong # args: should be \"sensor temperature dev\""                },
        {"sensor temperature hello",    "1: expected reference to sensor but got \"hello\""                    },
        {"sensor rate &s x",            "1: expected integer but got \"x\""                                    },
        {"sensor mode &s slow",         "1: bad mode \"slow\": must be idle, normal, or fast"                  },
        {"sensor calibrate &s 3 -loud", "1: bad option \"-loud\": must be -verbose"},
        {"sensor calibrate &s 3 -5 x", "1: wrong # args: should be \"sensor calibrate dev points ?-verbose?\""},
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        const dgxt_compile_opts_t opts = {.cmds = &cmds};
        dgxt_source_t             src  = {"a.tcl", bad[i].text, (uint32_t)strlen(bad[i].text)};
        dgxt_compile_error_t      err;
        char                      got[DGXT_COMPILE_ERROR_MAX + 16] = "";
        if (!dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err)) snprintf(got, sizeof got, "%u: %s", (unsigned)err.line, err.text);
        else dgxt_free(&cmem, module, size);
        if (strcmp(got, bad[i].error)) fprintf(stderr, "    \"%s\" gives \"%s\", not \"%s\"\n", bad[i].text, got, bad[i].error);
        CHECK(!strcmp(got, bad[i].error));
    }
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

/* references and bound commands, with memory failing at each allocation in turn: every object let go once, every byte back */
static void test_oom(void)
{
    const char *text = "set a [thing make 1]\n"
                       "thing named &n 2\n"
                       "set l [list $a &n &main [thing make 3]]\n"
                       "puts [thing total $l]\n"
                       "puts [catch {thing named &n 4} m]$m\n"
                       "puts [catch {thing value &gone} m]$m\n"
                       "dict set d $a x\n"
                       "puts [dict get $d $a][llength \"$l\"]\n"
                       "thing kill &n\n"
                       "set s [sensor new 0]\n"
                       "puts [sensor all $s]\n"
                       "sensor fault $s 1\n"
                       "puts [catch {sensor temperature $s} m o]$m[dict get $o -errorcode]\n"
                       "set ::keep [sensor open 3]\n"
                       "thing named &left 5\n";
    size_t      size;
    uint8_t    *module = compile(text, &size);
    size_t      n      = 1;
    for (; module; n++) {
        faulty_t         f = {0, n, false};
        dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_t        tcl;
        dgx_tcl_unit_t   unit;
        if (setup(&tcl, &m) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK)
            dgx_tcl_step(&tcl, 0, 100000);
        done(&tcl);
        if (m.used || cmds_things_made != cmds_things_freed || sensors_made != sensors_deleted) {
            fprintf(stderr, "allocation %zu fails: %zu bytes not given back, things %d/%d, sensors %d/%d\n", n, m.used, cmds_things_made,
                    cmds_things_freed, sensors_made, sensors_deleted);
            CHECK(false);
            break;
        }
        if (!f.failed) {
            CHECK(said("48\n1reference \"&n\" already exists\n1can not find thing named \"&gone\"\nx4\n20.5 40.25 -300\n"
                       "1ESP_ERR_TIMEOUTESP_ERR ESP_ERR_TIMEOUT 263\n"));
            CHECK(cmds_things_made == 5 && sensors_made == 2);
            break;
        }
    }
    CHECK(n > 20);
    dgxt_free(&cmem, module, size);

    /* the program lends an object while memory fails: the name is there, or the error told and nothing held */
    for (n = 1; n < 40; n++) {
        static cmds_thing_t    lent;
        faulty_t               f      = {0, n, false};
        dgx_tcl_memory_t       m      = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        const dgx_tcl_config_t config = {.memory = &m, .error = put_error};
        dgx_tcl_t              tcl;
        reset();
        dgx_tcl_init(&tcl, &config);
        dgx_tcl_status_t a = dgx_tcl_ref_add(&tcl, "&a", &tcmd_thing_type, &lent);
        dgx_tcl_status_t b = dgx_tcl_ref_add(&tcl, "&b", &tcmd_thing_type, &lent);
        CHECK((a == DGX_TCL_OK && b == DGX_TCL_OK) || (f.failed && strstr(errors.s, "out of memory")));
        CHECK(a != DGX_TCL_OK || dgx_tcl_ref_remove(&tcl, "&a") == DGX_TCL_OK);
        dgx_tcl_deinit(&tcl);
        CHECK(m.used == 0);
        if (!f.failed) break;
    }
}

int main(void)
{
    dgxt_tcmd_init(&cmds, &cmem);
    read_file(&cmds, "cmds.tcmd");
    read_file(&cmds, "sensor.tcmd");
    test_descriptions();
    test_lifetime();
    test_kept();
    test_program_names();
    test_find();
    test_stale();
    test_release_inside();
    test_release_last();
    test_release_writing();
    test_two_interpreters();
    test_end_order();
    test_end_order_scripts();
    test_records();
    test_bind();
    test_bind_compile();
    test_oom();
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    free(out.s);
    free(errors.s);
    CHECK_DONE();
}

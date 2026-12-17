/*
 * test_tcl_calls.c
 *
 *  The methods C calls on the objects of the classes of modules below a
 *  class in C, the links of obj.tcmd and their lines callback: the
 *  description and what the build checks; dgx_tcl_method_start() from the
 *  program, and its refusals; dgx_tcl_method_post() through the ring of
 *  host/tcl/dgx_tcl_host_ring.c, from the thread of the interpreter and
 *  from another, with many messages, a ring that is full, an object
 *  destroyed before its message is taken, a new object at the address of
 *  one destroyed, messages posted before an object in C is attached, the
 *  steps running out as a method ends or waits, and the end of the
 *  interpreter with messages left; the call refused in the function of a
 *  type; and memory that fails at each allocation and always comes back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_host_ring.h"
#include "dgx_tcl_priv.h"
#include "obj_set.h"
#include "obj_tcl.h"

/* the memory of the interpreters, and that of the compiler and the descriptions, apart */
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);

static char   out[65536], errors[4096];
static size_t nout, nerrors;

static void put(char *buf, size_t cap, size_t *n, const char *text, size_t len)
{
    if (*n + len >= cap) len = cap - 1 - *n;
    memcpy(buf + *n, text, len);
    *n += len;
    buf[*n] = 0;
}

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    put(out, sizeof out, &nout, text, len);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)file, (void)line, (void)info;
    put(errors, sizeof errors, &nerrors, message, strlen(message));
    put(errors, sizeof errors, &nerrors, "\n", 1);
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

/* ---- Descriptions and the build ----------------------------------------- */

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

static uint8_t *compile_named(const char *text, size_t *size, char *error)
{
    const dgxt_compile_opts_t opts = {.cmds = &cmds, .source = true};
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
    return compile_named(text, size, NULL);
}

/* the error the compiling of a text gives, line: text */
static bool fails_as(const char *text, const char *error)
{
    char     msg[DGXT_COMPILE_ERROR_MAX + 16] = "";
    size_t   size;
    uint8_t *module = compile_named(text, &size, msg);
    if (module) dgxt_free(&cmem, module, size);
    if (strcmp(msg, error)) fprintf(stderr, "    \"%s\" gives \"%s\", not \"%s\"\n", text, msg, error);
    return !strcmp(msg, error);
}

/* the lines callback in the description of a class, their errors, and the module of a class below a class in C */
static void test_descriptions(void)
{
    const dgxt_tcmd_class_t *k = dgxt_tcmd_class(&cmds, "link", 4);
    CHECK(k && k->desc.ctor && k->desc.ncallbacks == 2);
    if (!k || k->desc.ncallbacks != 2) return;
    const dgx_tcl_callback_line_t *l = &k->desc.callbacks[0];
    CHECK(!strcmp(l->name, "on_message") && l->nwords == 2 && !strcmp(l->words[0], "topic") && !strcmp(l->words[1], "payload"));
    CHECK(!strcmp(k->desc.callbacks[1].name, "on_state") && k->desc.callbacks[1].nwords == 1);
    /* the table dgx_tclc -H makes of them */
    CHECK(otest_link_class.ncallbacks == 2 && !strcmp(otest_link_class.callbacks[0].name, "on_message") &&
          !strcmp(otest_link_class.callbacks[0].words[1], "payload") && !strcmp(otest_link_class.callbacks[1].words[0], "state"));
    CHECK(otest_meter_class.ncallbacks == 0 && !otest_meter_class.callbacks);

    CHECK(reads_as("callback m x\n", "1: no class \"m\" is described before in the file"));
    CHECK(reads_as("type t {void *}\nclass m t\ncallback m\n", "3: wrong # args: should be \"callback class method ?word ...?\""));
    CHECK(
        reads_as("type t {void *}\nclass m t\nconstructor m\ncallback m a-b\n", "4: the name of method \"a-b\" is no name of letters, digits and _"));
    CHECK(reads_as("type t {void *}\nclass m t\nconstructor m\ncallback m a x x\n", "4: two words are named \"x\""));
    CHECK(
        reads_as("type t {void *}\nclass m t\nconstructor m\ncallback m a x-y\n", "4: the name of word \"x-y\" is no name of letters, digits and _"));
    CHECK(reads_as("type t {void *}\nclass m t\nconstructor m\ncallback m a\ncallback m a x\n", "5: method \"a\" of class \"m\" is described twice"));
    CHECK(reads_as("type t {void *}\nclass m t\ncallback m a x\n",
                   "3: class \"m\" calls methods of objects, and has no line constructor that makes them"));
    CHECK(reads_as("type t {void *}\nclass m t\ncallback m a x\nconstructor m {-a int}\n", ""));

    /* the module: the class below the class in C names its constructor for its base, and has the methods in C in its places */
    size_t      size;
    dgxt_unit_t u;
    uint8_t    *mod = compile("oo::class create a {superclass link; method send {t} {my publish t $t}}\n"
                                 "oo::class create b {superclass a; method publish {t x} {next $t $x}; method on_state {s} {}}\n"
                                 "b create o\n",
                              &size);
    CHECK(mod && dgxt_unit_open(&cmem, &u, mod, size, NULL) && dgxt_unit_classes_ok(&u));
    if (mod) {
        const dgxt_class_t *a = &u.classes[0], *b = &u.classes[1];
        CHECK(a->flags == (DGXT_CLASS_OBJECTS | DGXT_CLASS_BASE_C) && b->flags == DGXT_CLASS_OBJECTS && b->base == 0);
        CHECK(u.names[a->base].kind == DGXT_NAME_METHOD && !strcmp(dgxt_ustr_bytes(dgxt_unit_str(&u, u.names[a->base].name)), "link"));
        /* publish: the method in C in the place of a, that of b in the place of b */
        bool c_place = false, own = false, next = false;
        for (uint32_t i = 0; i < a->nslots; i++)
            if (!strcmp(dgxt_ustr_bytes(dgxt_unit_str(&u, dgxt_class_names(&u, a)[i])), "publish")) {
                c_place = (dgxt_class_slots(&u, a)[i] & DGXT_SLOT_C) && dgxt_class_exports(&u, a, i);
                own     = !(dgxt_class_slots(&u, b)[i] & DGXT_SLOT_C) && dgxt_class_slots(&u, b)[i] != DGXT_NONE16;
            }
        for (uint32_t i = 0; i < u.head->nnames; i++)
            next = next || u.names[i].kind == DGXT_NAME_NEXT;
        CHECK(c_place && own && !next);
        dgxt_free(&cmem, mod, size);
    }
    /* what the build checks */
    CHECK(fails_as("oo::class create a {superclass link; method on_message {t} {}}\na new\n",
                   "1: method \"on_message\" cannot take the 2 words class link calls it with: on_message topic payload"));
    CHECK(fails_as("oo::class create a {superclass link; method on_state {} {}}\na new\n",
                   "1: method \"on_state\" cannot take the 1 words class link calls it with: on_state state"));
    CHECK(fails_as("oo::class create a {superclass link; method on_state {s {t 1} args} {}; method on_message {a {b 1} {c 2}} {}}\na new\n", ""));
    CHECK(fails_as("oo::class create a {superclass link; method m {} {my publish x}}\na new\n",
                   "1: wrong # args: should be \"my publish topic text\""));
    CHECK(
        fails_as("oo::class create a {superclass link; constructor {} {next -hots x}}\na new\n", "1: bad option \"-hots\": must be -host or -port"));
    CHECK(fails_as("oo::class create a {superclass link; method m {} {my nope}}\na new\n", "1: my: \"nope\" is no method of its class"));
    CHECK(fails_as("oo::class create a {superclass link; method m {args} {tailcall my publish {*}$args}}\na new\n", ""));
}

/* ---- The program -------------------------------------------------------- */

static obj_state_t state;

/* an interpreter with the set added, and a ring of messages of bytes when it is not 0 */
static dgx_tcl_ring_t ring;

/* the queue of events, which counts the wakes of the task by the messages of the ring, event 0 */
static uint32_t wakes;

static bool count_wake(void *arg, uint32_t event, int32_t value)
{
    (void)arg, (void)value;
    wakes += event == 0;
    return true;
}

static dgx_tcl_queue_t queue = {count_wake, NULL};

static bool setup(dgx_tcl_t *tcl, dgx_tcl_memory_t *m, size_t bytes)
{
    dgx_tcl_config_t config = {.memory = m, .stack_cells = 200, .output = put_out, .error = put_error, .queue = &queue};
    wakes                   = 0;
    if (bytes) {
        CHECK(dgx_tcl_ring_init(&ring, bytes) == DGX_TCL_OK);
        config.ring = &ring;
    }
    nout = nerrors = 0;
    out[0] = errors[0] = 0;
    dgx_tcl_init(tcl, &config);
    return obj_add(tcl, &state) == DGX_TCL_OK;
}

static void end(dgx_tcl_t *tcl)
{
    dgx_tcl_deinit(tcl);
    state.poke = NULL;
    dgx_tcl_ring_deinit(&ring);
    if (state.spare) free(state.spare);
    state.spare = NULL;
    state.reuse = false;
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

static bool run(dgx_tcl_t *tcl, const char *text)
{
    dgx_tcl_unit_t unit;
    size_t         size;
    uint8_t       *module = compile(text, &size);
    if (!module || nmodules == 16) return false;
    modules[nmodules] = module;
    sizes[nmodules++] = size;
    bool ok           = dgx_tcl_load(tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK;
    for (uint32_t t = 0; ok && t < 100 && dgx_tcl_step(tcl, t, 100000) >= 0; t += 10) {
    }
    return ok;
}

/* steps until no script is ready */
static void steps(dgx_tcl_t *tcl)
{
    for (uint32_t t = 0; t < 1000 && dgx_tcl_step(tcl, t, 100000) == 0; t++) {
    }
}

/* the object in C of an object a script made, by its name, read as a program reads one it lent: NULL for none */
static void *object_of(dgx_tcl_t *tcl, const char *name)
{
    dgxt_object_t *o = dgxt_object_named(tcl, name, strlen(name));
    return o ? o->ptr : NULL;
}

static const char sensor[] = "oo::class create sensor_link {\n"
                             "    superclass link\n"
                             "    variable count\n"
                             "    constructor {args} {set count 0; next {*}$args}\n"
                             "    method on_message {topic payload} {incr count; puts \"$topic=$payload\"}\n"
                             "    method on_state {state} {puts \"[self] $state\"}\n"
                             "    method count {} {return $count}\n"
                             "    unexport on_state\n"
                             "}\n"
                             "oo::class create quiet_link {superclass link}\n";

/* dgx_tcl_method_start() from the program, outside a command: the method runs at the next step; its refusals */
static void test_start(void)
{
    dgx_tcl_t tcl;
    char      text[1024];
    CHECK(setup(&tcl, &memory, 0));
    snprintf(text, sizeof text, "%ssensor_link create s\nquiet_link create q\nlink create l\n", sensor);
    CHECK(run(&tcl, text));
    void       *s = object_of(&tcl, "s"), *q = object_of(&tcl, "q"), *l = object_of(&tcl, "l");
    const char *words[] = {"a/b", "one two"}, *state_up[] = {"up"};
    size_t      lens[] = {3, 7};
    CHECK(s && q && l);
    CHECK(dgx_tcl_method_start(&tcl, s, "on_message", words, lens, 2) == DGX_TCL_OK);
    CHECK(dgx_tcl_method_start(&tcl, s, "on_state", state_up, NULL, 1) == DGX_TCL_OK);
    /* skipped: a class that defines no such method, and the class in C itself */
    CHECK(dgx_tcl_method_start(&tcl, q, "on_message", words, lens, 2) == DGX_TCL_OK);
    CHECK(dgx_tcl_method_start(&tcl, l, "on_state", state_up, NULL, 1) == DGX_TCL_OK);
    CHECK(said(""));
    steps(&tcl);
    CHECK(said("a/b=one two\ns up\n") && told(""));
    /* the texts are copied: a buffer of the program changed after the call changes nothing */
    char        buf[8] = "x/y";
    const char *mine[] = {buf, buf + 4};
    strcpy(buf + 4, "zz");
    CHECK(dgx_tcl_method_start(&tcl, s, "on_message", mine, NULL, 2) == DGX_TCL_OK);
    memset(buf, '-', sizeof buf - 1);
    steps(&tcl);
    CHECK(said("x/y=zz\n"));
    /* the refusals, told to the error function */
    static int nothing;
    CHECK(dgx_tcl_method_start(&tcl, &nothing, "on_state", state_up, NULL, 1) == DGX_TCL_ERROR);
    CHECK(told("dgx_tcl_method_start() refused: no object of a class in C has the pointer\n"));
    CHECK(dgx_tcl_method_start(&tcl, NULL, "on_state", state_up, NULL, 1) == DGX_TCL_ERROR);
    CHECK(told("dgx_tcl_method_start() refused: no object of a class in C has the pointer\n"));
    CHECK(dgx_tcl_method_start(&tcl, s, "on_nothing", state_up, NULL, 1) == DGX_TCL_ERROR);
    CHECK(told("dgx_tcl_method_start() refused: class link calls no method \"on_nothing\"\n"));
    CHECK(dgx_tcl_method_start(&tcl, s, "on_state", words, lens, 2) == DGX_TCL_ERROR);
    CHECK(told("dgx_tcl_method_start() refused: method \"on_state\" of class link takes 1 words, not 2\n"));
    CHECK(dgx_tcl_method_start(&tcl, s, NULL, NULL, NULL, 0) == DGX_TCL_ERROR);
    CHECK(told("dgx_tcl_method_start() refused: class link calls no method \"\"\n"));
    /* an object destroyed is none, and its pointer no object's */
    CHECK(run(&tcl, "set n s\n$n destroy\n"));
    CHECK(dgx_tcl_method_start(&tcl, s, "on_state", state_up, NULL, 1) == DGX_TCL_ERROR);
    CHECK(told("dgx_tcl_method_start() refused: no object of a class in C has the pointer\n"));
    /* without a ring, no message is posted */
    CHECK(!dgx_tcl_method_post(&tcl, q, "on_state", state_up, NULL, 1));
    /* an error of the method goes to the error function, its chain through the call from C */
    snprintf(text, sizeof text, "oo::class create bad_link {superclass link; method on_state {s} {error \"no $s\"}}\nbad_link create b\n");
    CHECK(run(&tcl, text));
    CHECK(dgx_tcl_method_start(&tcl, object_of(&tcl, "b"), "on_state", state_up, NULL, 1) == DGX_TCL_OK);
    steps(&tcl);
    CHECK(told("no up\n"));
    end(&tcl);
    modules_free();
    CHECK(memory.used == 0 && state.links_made == state.links_freed);
}

/* messages posted from the thread of the interpreter: taken at the next step, one at a time, a ring that is full, dropped */
static void test_post(void)
{
    dgx_tcl_t tcl;
    char      text[1024];
    /*
     * room for three messages of two words of a byte each: the object and the line of its method, the number of the
     * next reference and the count of words, the length of each word, its text, all rounded up to 4 bytes, as
     * context.c lays a message out, on 32 bits and on 64
     */
    const size_t message = (2 * sizeof(void *) + 2 * sizeof(uint32_t) + 2 * sizeof(uint32_t) + 2 + 3) & ~(size_t)3;
    CHECK(setup(&tcl, &memory, 3 * message));
    snprintf(text, sizeof text, "%ssensor_link create s\nquiet_link create q\nset after_one 0\n", sensor);
    CHECK(run(&tcl, text));
    void       *s = object_of(&tcl, "s"), *q = object_of(&tcl, "q");
    const char *w1[] = {"t", "1"}, *w2[] = {"t", "2"}, *w3[] = {"t", "3"}, *w4[] = {"t", "4"};
    CHECK(dgx_tcl_method_post(&tcl, s, "on_message", w1, NULL, 2) && dgx_tcl_method_post(&tcl, q, "on_message", w2, NULL, 2) &&
          dgx_tcl_method_post(&tcl, s, "on_message", w3, NULL, 2));
    /* the ring is full: the message is lost */
    CHECK(!dgx_tcl_method_post(&tcl, s, "on_message", w4, NULL, 2));
    /* a method no line names, or of other words, is refused by the call itself */
    CHECK(!dgx_tcl_method_post(&tcl, s, "on_nothing", w4, NULL, 2) && !dgx_tcl_method_post(&tcl, s, "on_message", w4, NULL, 1));
    CHECK(said(""));
    steps(&tcl);
    /* that of q skipped, as its class defines no such method */
    CHECK(said("t=1\nt=3\n") && told(""));
    CHECK(dgx_tcl_method_post(&tcl, s, "on_message", w4, NULL, 2));
    steps(&tcl);
    CHECK(said("t=4\n"));
    /* the object destroyed before its message is taken: the message is dropped */
    CHECK(dgx_tcl_method_post(&tcl, q, "on_state", w1, NULL, 1));
    CHECK(dgx_tcl_method_post(&tcl, s, "on_message", w1, NULL, 2));
    CHECK(run(&tcl, "set n s\n$n destroy\n"));
    steps(&tcl);
    CHECK(said("") && told(""));
    end(&tcl);
    modules_free();
    CHECK(memory.used == 0 && state.links_made == state.links_freed);
}

/*
 * a new object at the address of one destroyed takes no message posted before its object in C was attached, those
 * posted while its constructor ran too; the end lets the messages left go
 */
static void test_address(void)
{
    dgx_tcl_t tcl;
    char      text[1024];
    CHECK(setup(&tcl, &memory, 4096));
    state.reuse = true;
    snprintf(text, sizeof text, "%ssensor_link create s\n", sensor);
    CHECK(run(&tcl, text));
    void       *s   = object_of(&tcl, "s");
    const char *w[] = {"old", "x"}, *n[] = {"new", "y"};
    CHECK(dgx_tcl_method_post(&tcl, s, "on_message", w, NULL, 2));
    CHECK(run(&tcl, "set n s\n$n destroy\nset k sensor_link\n$k create t\n"));
    /* the memory of the link of s is that of t */
    CHECK(object_of(&tcl, "t") == s);
    CHECK(dgx_tcl_method_post(&tcl, s, "on_message", n, NULL, 2));
    steps(&tcl);
    CHECK(said("new=y\n") && told(""));
    /* a message posted at the address of a link let go, before the next object is made there, reaches neither */
    CHECK(run(&tcl, "set n t\n$n destroy\nputs [post_spare late x]\nset k sensor_link\n$k create u\n"));
    steps(&tcl);
    CHECK(object_of(&tcl, "u") == s && said("1\n") && told(""));
    /*
     * nor one posted before the object in C of the next is attached, while its constructor runs: an object takes only
     * the messages posted after; the messages posted after reach it
     */
    CHECK(run(&tcl, "oo::class create early_link {\n"
                    "    superclass link\n"
                    "    constructor {} {puts [post_message $::a early x]; $::a destroy; next}\n"
                    "    method on_message {t p} {puts \"[self] $t=$p\"}\n"
                    "}\n"
                    "set a u\n"
                    "early_link create e\n"
                    "puts [post_message e late y]\n"));
    steps(&tcl);
    CHECK(object_of(&tcl, "e") == s && said("1\n1\ne late=y\n") && told(""));
    CHECK(run(&tcl, "set n e\n$n destroy\n"));
    /* the messages left go with the interpreter */
    for (int i = 0; i < 10; i++)
        CHECK(dgx_tcl_method_post(&tcl, s, "on_message", w, NULL, 2));
    end(&tcl);
    modules_free();
    CHECK(memory.used == 0 && state.links_made == state.links_freed);
}

/*
 * The steps run out as a method C called ends, fails or begins to wait: the next message of the ring starts at once,
 * and the step says so, 0, or the ring is empty and the next message posted wakes the task again. For each budget of
 * steps from 1 up, so that one of them runs out at each instruction of the method.
 */
static void test_wake(void)
{
    static const char *const bodies[] = {"incr ::n", "incr ::n; error boom", "incr ::n; after 5"};
    const char              *w[]      = {"x"};
    for (uint32_t b = 0; b < 3; b++)
        for (uint32_t budget = 1; budget <= 12; budget++) {
            dgx_tcl_t tcl;
            char      text[512];
            CHECK(setup(&tcl, &memory, 4096));
            snprintf(text, sizeof text, "set n 0\noo::class create w_link {superclass link; method on_state {s} {%s}}\nw_link create o\n", bodies[b]);
            CHECK(run(&tcl, text));
            void *o = object_of(&tcl, "o");
            wakes   = 0;
            CHECK(dgx_tcl_method_post(&tcl, o, "on_state", w, NULL, 1) && dgx_tcl_method_post(&tcl, o, "on_state", w, NULL, 1) && wakes == 1);
            int32_t wait = dgx_tcl_step(&tcl, 1000, budget);
            if (wait) {
                CHECK(dgx_tcl_method_post(&tcl, o, "on_state", w, NULL, 1));
                if (wakes != 2)
                    fprintf(stderr, "    \"%s\", %u steps: the step waits %d, and the next message wakes no one\n", bodies[b], budget, wait);
                CHECK(wakes == 2);
            }
            /* every message runs its method */
            for (uint32_t t = 1001; t < 1100; t++)
                dgx_tcl_step(&tcl, t, budget);
            CHECK(run(&tcl, "puts $n\n"));
            CHECK(said(wait ? "3\n" : "2\n"));
            nerrors   = 0;
            errors[0] = 0;
            end(&tcl);
            modules_free();
        }
    CHECK(memory.used == 0 && state.links_made == state.links_freed);
}

/*
 * The function of the type that lets a link go calls dgx_tcl_method_start() on another, when a script destroys the
 * link, and at the end of the interpreter, where the objects of the scripts are going: refused, and told why. It may
 * post a message, which the method takes at the next step; at the end, the sets gone, the message is not posted.
 */
static void test_release(void)
{
    dgx_tcl_t tcl;
    char      text[1024];
    CHECK(setup(&tcl, &memory, 4096));
    snprintf(text, sizeof text, "%ssensor_link create a\nsensor_link create b\nsensor_link create c\n", sensor);
    CHECK(run(&tcl, text));
    state.poke = object_of(&tcl, "a");
    CHECK(run(&tcl, "set n b\n$n destroy\n"));
    CHECK(state.poked == DGX_TCL_ERROR && state.posted && said("a freed\n"));
    CHECK(told("dgx_tcl_method_start() refused: called from the function of a watch, of a change, or of a type\n"));
    /* c goes before a, as it was made after it */
    state.poked = DGX_TCL_OK;
    end(&tcl);
    CHECK(state.poked == DGX_TCL_ERROR && !state.posted && said(""));
    CHECK(told("dgx_tcl_method_start() refused: called from the function of a watch, of a change, or of a type\n"));
    modules_free();
    CHECK(memory.used == 0 && state.links_made == state.links_freed);
}

/* messages from another thread, many more than the ring holds: each one the ring took is taken, in its order, the others lost */
typedef struct
{
    dgx_tcl_t *tcl;
    void      *object;
    int        sent, posted, done;
    bool       again; /* each message posted again until the ring takes it */
} poster_t;

static void *poster(void *arg)
{
    poster_t *p = arg;
    for (int i = 0; i < p->sent; i++) {
        char        num[16];
        const char *w[] = {"n", num};
        snprintf(num, sizeof num, "%d", i);
        bool in;
        while (!(in = dgx_tcl_method_post(p->tcl, p->object, "on_message", w, NULL, 2)) && p->again)
            sched_yield();
        p->posted += in;
    }
    __atomic_store_n(&p->done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static void test_thread(void)
{
    dgx_tcl_t tcl;
    char      text[1024];
    CHECK(setup(&tcl, &memory, 512));
    snprintf(text, sizeof text,
             "%s"
             "oo::class create seq_link {superclass link; variable last bad n\n"
             "    constructor {} {set last -1; set bad 0; set n 0; next}\n"
             /* an object made for each message numbers it while the thread reads the number the next one takes */
             "    method on_message {t i} {if {$i <= $last && $i} {incr bad}; set last $i; incr n; [tick new] destroy}\n"
             "    method report {} {list $n $bad}\n"
             "}\n"
             "oo::class create tick\n"
             "seq_link create s\n",
             sensor);
    CHECK(run(&tcl, text));
    char want[64];
    int  all = 0;
    for (int again = 0; again < 2; again++) {
        poster_t  p = {&tcl, object_of(&tcl, "s"), again ? 5000 : 20000, 0, 0, again};
        pthread_t th;
        CHECK(pthread_create(&th, NULL, poster, &p) == 0);
        /* the loop of the interpreter, until the thread has ended and no message is left */
        for (uint32_t t = 0, done = 0; done < 3; t++) {
            dgx_tcl_step(&tcl, t, 100000);
            if (done || __atomic_load_n(&p.done, __ATOMIC_ACQUIRE)) done++;
        }
        pthread_join(th, NULL);
        all += p.posted;
        CHECK(run(&tcl, "set n s\nputs [$n report]\n"));
        snprintf(want, sizeof want, "%d 0\n", all);
        CHECK(p.posted > 0 && said(want) && told(""));
        /* posted again until taken: every one */
        CHECK(!again || p.posted == p.sent);
    }
    end(&tcl);
    modules_free();
    CHECK(memory.used == 0 && state.links_made == state.links_freed);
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

/* classes below a class in C, next, and the methods C calls, under memory that fails at each allocation in turn */
static void test_oom(void)
{
    char text[2048];
    snprintf(text, sizeof text,
             "%s"
             "oo::class create loud_link {superclass sensor_link; method publish {t x} {next $t [string toupper $x]}}\n"
             "sensor_link create s -port 7\n"
             "set l [loud_link new]\n"
             "$l publish a b\n"
             "catch {sensor_link new -host down}\n"
             "set n [sensor_link new]\n"
             "deliver $n t x\n"
             "$n destroy\n"
             "after 5 {puts [list [s count] [$l sent]]}\n",
             sensor);
    size_t   size;
    uint8_t *module = compile(text, &size);
    CHECK(module != NULL);
    bool ended = false;
    for (fail_at = 1; module && !ended && fail_at < 20000; fail_at++) {
        dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = NULL, .limit = 0};
        dgx_tcl_t        tcl;
        dgx_tcl_unit_t   unit;
        dgx_tcl_config_t config = {.memory = &m, .stack_cells = 200, .output = put_out, .error = put_error, .ring = &ring};
        CHECK(dgx_tcl_ring_init(&ring, 1024) == DGX_TCL_OK);
        allocs = 0;
        nout = nerrors = 0;
        out[0] = errors[0] = 0;
        dgx_tcl_init(&tcl, &config);
        bool started = obj_add(&tcl, &state) == DGX_TCL_OK && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK &&
                       dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK;
        for (uint32_t t = 0; started && t < 3; t++) {
            dgx_tcl_step(&tcl, t, 100000);
            void       *s   = object_of(&tcl, "s");
            const char *w[] = {"m", "1"};
            if (s && t == 0) {
                dgx_tcl_method_post(&tcl, s, "on_message", w, NULL, 2);
                dgx_tcl_method_start(&tcl, s, "on_message", w, NULL, 2);
            }
        }
        for (uint32_t t = 3; started && t < 100 && dgx_tcl_step(&tcl, t, 100000) >= 0; t++) {
        }
        ended = allocs < fail_at;
        /* the script ends, or out of memory stops it, or the set or the module is not added */
        CHECK(!started || strstr(out, "2 {a=B;}\n") || strstr(errors, "out of memory"));
        if (started && !strstr(out, "2 {a=B;}\n") && !strstr(errors, "out of memory"))
            fprintf(stderr, "    %u: \"%s\" \"%s\"\n", fail_at, out, errors);
        dgx_tcl_deinit(&tcl);
        dgx_tcl_ring_deinit(&ring);
        CHECK(m.used == 0 && state.links_made == state.links_freed);
    }
    CHECK(ended);
    if (module) dgxt_free(&cmem, module, size);
}

int main(void)
{
    dgxt_tcmd_init(&cmds, &cmem);
    read_file(&cmds, "obj.tcmd");
    test_descriptions();
    test_start();
    test_post();
    test_address();
    test_wake();
    test_release();
    test_thread();
    test_oom();
    dgxt_tcmd_free(&cmds);
    CHECK(memory.used == 0 && cmem.used == 0);
    CHECK_DONE();
}

/*
 * test_tcl_inst.c
 *
 *  Instances of classes at paths, as the widgets of Tk: the lines class,
 *  options and instance of files of descriptions and their errors; the
 *  paths a module makes, known to its calls wherever they lie and to a
 *  module compiled with it as a library; the module that calls a
 *  subcommand of a class refused where the class is not added; the
 *  classes of a table written by hand checked when it is added; what
 *  dgx_tcl_return_instance() refuses; the paths the program takes away and
 *  will not lend; the compiler on the chip, which calls a path its text
 *  does not make by its name; a call of more words than an instruction counts;
 *  bodies inside bodies and the stack each level takes; and memory that
 *  fails at each allocation and always comes back, with every object let
 *  go.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"
#include "inst_set.h"
#include "inst_tcl.h"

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

/* the lines class, options and instance: what they make, and their errors with the line */
static void test_descriptions(void)
{
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    const char          *text = "prefix ui_\n"
                                "type widget {node_t *} node_free\n"
                                "class label widget\n"
                                "options label {-text any} {-align {enum left center right} left} {-wrap}\n"
                                "command label {path new label} @label\n"
                                "instance label configure @label {given given}\n"
                                "instance label cget {option @label}\n"
                                "instance label bind {event any} {-add}\n";
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "ui.tcmd", text, strlen(text), &err));
    const dgxt_tcmd_class_t *cls = dgxt_tcmd_class(&set, "label", 5);
    CHECK(cls && !strcmp(cls->desc.type->name, "widget") && cls->desc.count == 3);
    /* the subcommands of the class in the order of their names, each its object first */
    CHECK(!strcmp(cls->desc.subs[0].sub, "bind") && !strcmp(cls->desc.subs[1].sub, "cget") && !strcmp(cls->desc.subs[2].sub, "configure"));
    const dgxt_tcmd_cmd_t *conf = dgxt_tcmd_isub(&set, "label", 5, "configure", 9);
    CHECK(conf && !strcmp(conf->fname, "ui_label_configure") && conf->cmd.nwords == 5);
    CHECK(conf->cmd.words[0].kind == DGX_TCL_SELF && conf->cmd.words[0].cls == &cls->desc);
    CHECK(conf->cmd.words[4].kind == DGX_TCL_GIVEN && conf->cmd.words[3].flags == (DGX_TCL_WORD_OPTION | DGX_TCL_WORD_FLAG | DGX_TCL_WORD_OPTIONAL));
    /* the command of the class, its path a word in its place */
    const dgxt_tcmd_cmd_t *make = dgxt_tcmd_find(&set, "label", 5, NULL, 0);
    CHECK(make && make->cmd.words[0].kind == DGX_TCL_NEW && make->cmd.words[0].cls == &cls->desc && make->cmd.nwords == 4);
    /* a word of the kind of a group: its options by their names */
    const dgxt_tcmd_cmd_t *cget = dgxt_tcmd_isub(&set, "label", 5, "cget", 4);
    CHECK(cget && cget->cmd.words[1].kind == DGX_TCL_ENUM && cget->cmd.words[1].nvalues == 3);
    CHECK(!memcmp(cget->cmd.words[1].values, "-text\0-align\0-wrap\0", 19));
    /* the usage of a subcommand names no word the call does not write */
    char usage[200];
    dgxt_cdesc_usage_as(&conf->cmd, ".l", 2, usage, sizeof usage);
    CHECK(!strcmp(usage, "wrong # args: should be \".l configure ?-text value? ?-align value? ?-wrap?\""));
    /* a description of a subcommand of a class tells its class apart */
    const dgxt_tcmd_cmd_t *other = dgxt_tcmd_isub(&set, "label", 5, "bind", 4);
    CHECK(other && other->cmd.sig != conf->cmd.sig);
    dgxt_tcmd_free(&set);

    CHECK(reads_as("type w {void *}\nclass label w\nclass label w\n", "3: class \"label\" is described twice"));
    CHECK(reads_as("class label w\n", "1: the type \"w\" of class \"label\" is described before in the file by no line type"));
    CHECK(reads_as("type w {void *}\nclass 2l w\n", "2: the name of class \"2l\" is no name in C"));
    CHECK(reads_as("instance label configure\n", "1: no class \"label\" is described before in the file"));
    CHECK(reads_as("type w {void *}\nclass label w\ninstance label cget\ninstance label cget\n",
                   "4: subcommand \"cget\" of class \"label\" is described twice"));
    CHECK(reads_as("command label {path new label}\n", "1: no class \"label\" is described before in the file"));
    CHECK(reads_as("type w {void *}\nclass label w\ncommand label {-path new label}\n",
                   "3: an option cannot be of the kind new: the path is a word in its place"));
    CHECK(reads_as("type w {void *}\nclass label w\ncommand label {path new}\n",
                   "3: a word of the kind new names its class, {path new label}, and one that may be left out has the empty value, {path {new label} "
                   "{}}"));
    CHECK(reads_as("type w {void *}\nclass label w\ncommand label {path {new label} x}\n",
                   "3: a word of the kind new names its class, {path new label}, and one that may be left out has the empty value, {path {new label} "
                   "{}}"));
    CHECK(reads_as("type w {void *}\nclass label w\ncommand label {-a int} {path {new label} {}}\n",
                   "3: word \"path\", a path that may be left out, is the first word"));
    CHECK(reads_as("type w {void *}\nclass label w\ncommand label {a int} {path {new label} {}}\n",
                   "3: word \"path\", a path that may be left out, is the first word"));
    CHECK(reads_as("command box {body body {}}\n", ""));
    CHECK(reads_as("command box {body body x}\n",
                   "1: word \"body\" of the kind body may have only the empty value, which runs nothing: {body body {}}"));
    CHECK(reads_as("type w {void *}\nclass label w\ncommand label {a new label} {b new label}\n",
                   "3: two words of the kind new: a command makes one instance"));
    CHECK(reads_as("command lamp {a given} {b given}\n", "1: two words of the kind given: one tells all the options"));
    CHECK(reads_as("command lamp {-g given}\n", "1: a word of the kind given is no option and has no value of its own: {g given}"));
    CHECK(reads_as("command lamp {g given 1}\n", "1: a word of the kind given is no option and has no value of its own: {g given}"));
    CHECK(reads_as("command lamp @x\n", "1: no options \"x\" are described before in the file"));
    CHECK(reads_as("command lamp {o @x}\n", "1: no options \"x\" are described before in the file"));
    CHECK(reads_as("options o {-a} {b int}\n", "1: options \"o\" has a word that is no option: \"b int\""));
    CHECK(reads_as("options o {-a} {-a int}\n", "1: two words are named \"a\""));
    CHECK(reads_as("options o {-a}\noptions o {-b}\n", "2: options \"o\" are described twice"));
    CHECK(reads_as("command .x\n", "1: \".x\" cannot be a command: a name that begins with . is the path of an instance"));
    CHECK(reads_as("type w {void *}\nclass a w\nclass a_b w\ninstance a b_c\ninstance a_b c\n",
                   "5: two commands would have the function tcl_a_a_b_c in C: they need sets of their own, with prefixes of their own"));
    CHECK(reads_as("prefix p_\ntype w {void *}\nclass a w\ncommand a_x\ninstance a x\n",
                   "5: two commands would have the function p_a_x in C: they need sets of their own, with prefixes of their own"));
    /* a word given has a bit for each of 32 options at most */
    char many[1024] = "command lamp", given[sizeof many + 32];
    for (int i = 0; i < 32; i++)
        snprintf(many + strlen(many), sizeof many - strlen(many), " {-o%d}", i);
    snprintf(given, sizeof given, "%s {g given}\n", many);
    CHECK(reads_as(given, ""));
    snprintf(given, sizeof given, "%s {-o32} {g given}\n", many);
    CHECK(reads_as(given, "1: too many options for a word of the kind given: it has a bit for each of 32 at most"));
    snprintf(given, sizeof given, "%s {-o32}\n", many);
    CHECK(reads_as(given, ""));
}

/* ---- Modules ------------------------------------------------------------ */

static uint8_t *compile_with(const char *text, size_t *size, const dgxt_unit_t *const *units, uint32_t nunits, char *error)
{
    const dgxt_compile_opts_t opts = {.cmds = &cmds, .source = true, .units = units, .nunits = nunits};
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
    return compile_with(text, size, NULL, 0, NULL);
}

/* the error the compiling of a text gives, line: text */
static bool fails_as(const char *text, const char *error)
{
    char     msg[DGXT_COMPILE_ERROR_MAX + 16] = "";
    size_t   size;
    uint8_t *module = compile_with(text, &size, NULL, 0, msg);
    if (module) dgxt_free(&cmem, module, size);
    if (strcmp(msg, error)) fprintf(stderr, "    \"%s\" gives \"%s\", not \"%s\"\n", text, msg, error);
    return !strcmp(msg, error);
}

static inst_state_t state;

/* an interpreter with the set added */
static bool setup(dgx_tcl_t *tcl, dgx_tcl_memory_t *m)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 200, .output = put_out, .error = put_error};
    nout = nerrors = 0;
    out[0] = errors[0] = 0;
    dgx_tcl_init(tcl, &config);
    return inst_add(tcl, &state) == DGX_TCL_OK;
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

/* the paths the module makes, in its table; a call before the path is made compiles as one after it */
static void test_paths(void)
{
    size_t   a, b;
    uint8_t *before = compile("proc p {} { .l configure -text x }\nlabel .l\n", &a);
    uint8_t *after  = compile("label .l\nproc p {} { .l configure -text x }\n", &b);
    CHECK(before && after);
    dgxt_unit_t       ua, ub;
    dgxt_unit_error_t why;
    CHECK(dgxt_unit_open(&cmem, &ua, before, a, &why) && dgxt_unit_open(&cmem, &ub, after, b, &why));
    CHECK(ua.head->ndecls == 1 && ub.head->ndecls == 1);
    const dgxt_ustr_t *path = dgxt_unit_str(&ua, ua.decls[0].path), *cls = dgxt_unit_str(&ua, ua.decls[0].cls);
    CHECK(!strcmp(dgxt_ustr_bytes(path), ".l") && !strcmp(dgxt_ustr_bytes(cls), "label"));
    /* the call of the subcommand by its own kind of name */
    bool method = false;
    for (uint32_t i = 0; i < ua.head->nnames; i++)
        method =
            method || (ua.names[i].kind == DGXT_NAME_METHOD && !strcmp(dgxt_ustr_bytes(dgxt_unit_str(&ua, ua.names[i].name)), "label configure"));
    CHECK(method);
    dgxt_free(&cmem, before, a);
    dgxt_free(&cmem, after, b);

    /* the module of a library carries its paths to a module compiled with it */
    size_t      lsize, msize;
    char        msg[DGXT_COMPILE_ERROR_MAX + 16] = "";
    uint8_t    *lib                              = compile("proc make {} { button .ok -text lib }\n", &lsize);
    dgxt_unit_t lu;
    CHECK(lib && dgxt_unit_open(&cmem, &lu, lib, lsize, &why));
    const dgxt_unit_t *units[] = {&lu};
    uint8_t           *mod     = compile_with("make\n.ok invoke\n", &msize, units, 1, msg);
    CHECK(mod != NULL);
    if (mod) {
        dgxt_unit_t mu;
        CHECK(dgxt_unit_open(&cmem, &mu, mod, msize, &why) && mu.head->ndecls == 0);
        dgxt_free(&cmem, mod, msize);
    }
    CHECK(!compile_with("make\n.ok invoke\n", &msize, NULL, 0, msg) && !strcmp(msg, "2: invalid command name \".ok\""));
    dgxt_free(&cmem, lib, lsize);

    /* the compiler tells of the subcommands called by their names when the module runs */
    CHECK(fails_as("label .l\nlabel .l\n", ""));
    CHECK(fails_as("label .a\nset x 1\nbutton .a\n", "3: \".a\" is made a button here, and a label at a.tcl:1"));
}

/*
 * Classes written by hand: a label whose configure has another description
 * than that of inst.tcmd, and a pane whose subcommands are out of the
 * order of their names. Each subcommand has its own class first.
 */
static dgx_tcl_status_t      hand_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *w);
static const dgx_tcl_class_t other_label;
static const dgx_tcl_word_t  other_self[] = {
    {"self", NULL, {&other_label}, DGX_TCL_SELF, 0, 0}
};
static const dgx_tcl_command_t other_subs[] = {
    {"label", "configure", other_self, hand_fn, 1, 1}
};
static const dgx_tcl_class_t other_label = {"label", &itest_widget_type, other_subs, 1, NULL, NULL, 0};
static const dgx_tcl_class_t pane;
static const dgx_tcl_word_t  pane_self[] = {
    {"self", NULL, {&pane}, DGX_TCL_SELF, 0, 0}
};
static const dgx_tcl_command_t pane_subs[] = {
    {"pane", "b", pane_self, hand_fn, 1, 1},
    {"pane", "a", pane_self, hand_fn, 1, 1}
};
static const dgx_tcl_class_t pane = {"pane", &itest_widget_type, pane_subs, 2, NULL, NULL, 0};

/*
 * A class whose subcommand makes an instance of a class of no set, which
 * has no type either, and one whose subcommand has a second object.
 */
static const dgx_tcl_class_t maker, stray, twin;
static const dgx_tcl_word_t  maker_words[] = {
    {"self", NULL, {&maker}, DGX_TCL_SELF, 0, 0},
    {"path", NULL, {&stray}, DGX_TCL_NEW,  0, 0}
};
static const dgx_tcl_command_t maker_subs[] = {
    {"maker", "make", maker_words, hand_fn, 7, 2}
};
static const dgx_tcl_class_t maker        = {"maker", &itest_widget_type, maker_subs, 1, NULL, NULL, 0};
static const dgx_tcl_class_t stray        = {"stray", NULL, NULL, 0, NULL, NULL, 0};
static const dgx_tcl_word_t  twin_words[] = {
    {"self",  NULL, {&twin}, DGX_TCL_SELF, 0, 0},
    {"other", NULL, {&twin}, DGX_TCL_SELF, 0, 0}
};
static const dgx_tcl_command_t twin_subs[] = {
    {"twin", "pair", twin_words, hand_fn, 8, 2}
};
static const dgx_tcl_class_t twin = {"twin", &itest_widget_type, twin_subs, 1, NULL, NULL, 0};

/* a module that calls a subcommand of a class is loaded only where the class is added, with the description it was compiled with */
static void test_load(void)
{
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 200, .output = put_out, .error = put_error};
    size_t                 lsize, size;
    dgxt_unit_t            lu;
    dgxt_unit_error_t      why;
    /* a module that only calls a path its library makes */
    uint8_t *lib = compile("proc make {} { label .l }\n", &lsize);
    CHECK(lib && dgxt_unit_open(&cmem, &lu, lib, lsize, &why));
    const dgxt_unit_t *units[] = {&lu};
    uint8_t           *module  = compile_with(".l configure -text x\n", &size, units, 1, NULL);
    CHECK(module != NULL);
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR);
    CHECK(strstr(errors, "module refused: it calls the subcommand of a class \"label configure\", which is not added") != NULL);
    nerrors = 0;
    /* a class label whose configure has another description: the signature tells */
    static const dgx_tcl_class_t   *only[] = {&other_label};
    static const dgx_tcl_commands_t other  = {.commands = NULL, .count = 0, .classes = only, .nclasses = 1};
    CHECK(dgx_tcl_add_commands(&tcl, &other, NULL) == DGX_TCL_OK);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR);
    CHECK(strstr(errors, "module refused: it was compiled against a different description of the subcommand of a class \"label configure\"") != NULL);
    nerrors = 0;
    /* a command that makes an instance of a class of another set */
    static dgx_tcl_command_t  make;
    static dgx_tcl_commands_t foreign;
    for (uint32_t i = 0; i < itest_commands.count; i++)
        if (!strcmp(itest_commands.commands[i].name, "label")) make = itest_commands.commands[i];
    foreign = (dgx_tcl_commands_t){.commands = &make, .count = 1, .classes = NULL, .nclasses = 0};
    CHECK(dgx_tcl_add_commands(&tcl, &foreign, NULL) == DGX_TCL_ERROR);
    CHECK(told("commands not added: the command \"label\" has the object of an instance, or makes one of a class not of the set\n"));
    dgx_tcl_deinit(&tcl);
    inst_release(&state);
    dgxt_free(&cmem, module, size);
    dgxt_free(&cmem, lib, lsize);
}

/* the classes of a table written by hand, checked when it is added; a table with no classes, its members named */
static dgx_tcl_status_t hand_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    (void)w;
    /* no word of the kind new: there is no instance to make */
    if (dgx_tcl_return_instance(call, &state) == DGX_TCL_OK) return dgx_tcl_error(call, DGX_TCL_LIT("made"));
    return DGX_TCL_ERROR;
}

static void test_tables(void)
{
    dgx_tcl_t                      tcl;
    const dgx_tcl_config_t         config = {.memory = &memory, .stack_cells = 200, .output = put_out, .error = put_error};
    static const dgx_tcl_command_t hand[] = {
        {"hand", NULL, NULL, hand_fn, 1, 0}
    };
    static const dgx_tcl_commands_t bare      = {.commands = hand, .count = 1};
    static const dgx_tcl_class_t   *twice[]   = {&itest_label_class, &itest_label_class};
    static const dgx_tcl_commands_t two       = {.commands = NULL, .count = 0, .classes = twice, .nclasses = 2};
    static const dgx_tcl_class_t   *panes[]   = {&pane};
    static const dgx_tcl_commands_t unsorted  = {.commands = NULL, .count = 0, .classes = panes, .nclasses = 1};
    static const dgx_tcl_class_t   *foreign[] = {&other_label};
    static const dgx_tcl_commands_t mixed     = {.commands = NULL, .count = 0, .classes = foreign, .nclasses = 1};
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_add_commands(&tcl, &bare, NULL) == DGX_TCL_OK);
    CHECK(dgx_tcl_add_commands(&tcl, &two, NULL) == DGX_TCL_ERROR);
    CHECK(told("commands not added: the class \"label\": two classes of the set have the name\n"));
    CHECK(dgx_tcl_add_commands(&tcl, &unsorted, NULL) == DGX_TCL_ERROR);
    CHECK(told("commands not added: the class \"pane\": its subcommands are out of the order of their names\n"));
    /* the words of the subcommands of a class are of its set too */
    static const dgx_tcl_class_t   *makers[] = {&maker}, *twins[] = {&twin};
    static const dgx_tcl_commands_t making  = {.commands = NULL, .count = 0, .classes = makers, .nclasses = 1};
    static const dgx_tcl_commands_t pairing = {.commands = NULL, .count = 0, .classes = twins, .nclasses = 1};
    CHECK(dgx_tcl_add_commands(&tcl, &making, NULL) == DGX_TCL_ERROR);
    CHECK(told("commands not added: the class \"maker\": a subcommand has the object of an instance past its first word, or makes one of a "
               "class not of the set\n"));
    CHECK(dgx_tcl_add_commands(&tcl, &pairing, NULL) == DGX_TCL_ERROR);
    CHECK(told("commands not added: the class \"twin\": a subcommand has the object of an instance past its first word, or makes one of a "
               "class not of the set\n"));
    CHECK(inst_add(&tcl, &state) == DGX_TCL_OK);
    /* a class of the name of one there already */
    CHECK(dgx_tcl_add_commands(&tcl, &mixed, NULL) == DGX_TCL_ERROR);
    CHECK(told("commands not added: the class \"label\": a class of the name is there already\n"));
    /* dgx_tcl_return_instance() by a command without a path */
    CHECK(run_typed(&tcl, "catch hand m; puts $m\n"));
    CHECK(said("no instance to make: the command has no word of the kind new\n"));
    dgx_tcl_deinit(&tcl);
    inst_release(&state);
    modules_free();
}

/* the names of the program: a path taken away by it, and never lent nor named by a script with & */
static void test_program(void)
{
    dgx_tcl_t tcl;
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "frame .f; label .f.l -text hi; puts [.f.l cget -text]\n"));
    CHECK(said("hi\n"));
    CHECK(dgx_tcl_ref_remove(&tcl, ".f.l") == DGX_TCL_OK && state.freed == 1);
    CHECK(run_typed(&tcl, "set p .f.l; catch {$p cget -text} m; puts $m\n"));
    CHECK(said("invalid command name \".f.l\"\n"));
    CHECK(dgx_tcl_ref_add(&tcl, ".x", &itest_widget_type, &state) == DGX_TCL_ERROR);
    CHECK(told("can't add reference \".x\": a reference is named & and parts of letters, digits and _ joined by dots\n"));
    /* the name &f and the path .f do not meet */
    static inst_node_t lent;
    lent.state = &state;
    CHECK(dgx_tcl_ref_add(&tcl, "&f", &itest_widget_type, &lent) == DGX_TCL_OK);
    CHECK(run_typed(&tcl, "puts [list [text &f] [.f children]]\n"));
    CHECK(said("{} {}\n"));
    CHECK(dgx_tcl_ref_remove(&tcl, ".nothere") == DGX_TCL_ERROR);
    CHECK(told("can't remove reference \".nothere\": no reference has the name\n"));
    dgx_tcl_deinit(&tcl);
    inst_release(&state);
    CHECK(state.made == state.freed && state.made == 2);
    modules_free();
}

/* the compiler on the chip: a text that calls the path of an instance alive, which it does not make, by its name */
static void test_compiler(void)
{
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    CHECK(setup(&tcl, &memory));
    CHECK(run(&tcl, "label .status -text idle\n"));
    static const char typed[] = ".status configure -text hi; puts [.status cget -text]";
    CHECK(dgx_tcl_compile(&tcl, typed, strlen(typed), "typed", &unit) == DGX_TCL_OK);
    CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    for (uint32_t t = 0; t < 30 && dgx_tcl_step(&tcl, t, 100000) >= 0; t += 10) {
    }
    CHECK(said("hi\n"));
    /* a path no instance has, nor the text, and a subcommand of no class: errors when the calls run, as the instances may change before */
    CHECK(run_typed(&tcl, "catch {.nothere configure} m; puts $m\nproc p {} {.status invoke}\ncatch p m; puts $m\n"));
    CHECK(said("invalid command name \".nothere\"\nunknown or ambiguous subcommand \"invoke\": must be cget, configure, or destroy\n"));
    /* a path the text makes, after a call of it, is laid out by its class */
    static const char made[] = "proc q {} {.status invoke}; button .status";
    CHECK(dgx_tcl_compile(&tcl, made, strlen(made), "typed", &unit) == DGX_TCL_OK);
    static const char bad[] = "proc q {} {.status configure -txt x}; button .status";
    CHECK(dgx_tcl_compile(&tcl, bad, strlen(bad), "typed", &unit) == DGX_TCL_ERROR);
    CHECK(told("bad option \"-txt\": must be -text, -command, or -wide\n"));
    dgx_tcl_deinit(&tcl);
    inst_release(&state);
    modules_free();
}

/* a call of more words than an instruction counts, its path the word alone before the lists of its pairs */
static void test_packed(void)
{
    static char text[4096];
    dgx_tcl_t   tcl;
    strcpy(text, "label .big");
    for (int i = 1; i <= 300; i++)
        snprintf(text + strlen(text), sizeof text - strlen(text), " -text a%d", i);
    strcat(text, "\nputs [.big cget -text]\n");
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 1024, .output = put_out, .error = put_error};
    dgx_tcl_init(&tcl, &config);
    CHECK(inst_add(&tcl, &state) == DGX_TCL_OK);
    CHECK(run(&tcl, text));
    CHECK(said("a300\n"));
    dgx_tcl_deinit(&tcl);
    inst_release(&state);
    modules_free();
}

/* ---- Bodies inside bodies ---------------------------------------------- */

/* whether a script of n rows, each the body of the one before it, ends on a stack of cells, 0 for that of the configuration */
static bool nests(uint32_t n, uint32_t cells)
{
    char text[512] = "";
    for (uint32_t i = 0; i < n; i++)
        strcat(text, "row {\n");
    strcat(text, "set d [depth]\n");
    for (uint32_t i = 0; i < n; i++)
        strcat(text, "}\n");
    strcat(text, "puts $d\n");
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    const dgx_tcl_config_t config = {.memory = &memory, .output = put_out, .error = put_error};
    size_t                 size;
    uint8_t               *module = compile(text, &size);
    char                   want[16];
    snprintf(want, sizeof want, "%u\n", (unsigned)n);
    nout = nerrors = 0;
    out[0] = errors[0] = 0;
    dgx_tcl_init(&tcl, &config);
    bool ok = module && inst_add(&tcl, &state) == DGX_TCL_OK && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK &&
              dgx_tcl_start(&tcl, &unit, cells) == DGX_TCL_OK;
    for (uint32_t t = 0; ok && t < 100 && dgx_tcl_step(&tcl, t, 100000) >= 0; t += 10) {
    }
    ok = ok && !strcmp(out, want) && !nerrors;
    dgx_tcl_deinit(&tcl);
    inst_release(&state);
    if (module) dgxt_free(&cmem, module, size);
    return ok && state.made == state.freed;
}

/* the least stack of a context on which n rows one inside another end */
static uint32_t least_stack(uint32_t n)
{
    uint32_t cells = 8;
    while (cells < 1024 && !nests(n, cells))
        cells++;
    return cells;
}

/* rows inside rows: five on the stack dgx_tcl_start() gives by default, each level the same number of cells more */
static void test_nesting(void)
{
    uint32_t least[6];
    CHECK(nests(5, 0));
    for (uint32_t n = 1; n <= 5; n++)
        least[n] = least_stack(n);
    for (uint32_t n = 3; n <= 5; n++)
        CHECK(least[n] - least[n - 1] == least[2] - least[1]);
    /* deeper than the stack has room for is the error of Tcl, not a fault */
    CHECK(!nests(5, least[5] - 1) && strstr(errors, "too many nested evaluations"));
    /* a level: the four words of row, the frame of the command and that of its body */
    CHECK(least[2] - least[1] == 4 + DGXT_NATIVE_CELLS + DGXT_FRAME_CELLS);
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

/* a script of instances under memory that fails at each allocation in turn: all memory back, every node let go */
static void test_oom(void)
{
    static const char script[] = "frame .f\n"
                                 "label .f.l -text a\n"
                                 "button .f.b -command {.f.l configure -text b}\n"
                                 "set w .f.l\n"
                                 "$w configure -align right\n"
                                 ".f.b invoke\n"
                                 "after 1\n"
                                 "destroy .f\n"
                                 "set p .f\n"
                                 "label $p -text again\n"
                                 "puts [$p cget -text]\n";
    size_t            size;
    uint8_t          *module = compile(script, &size);
    CHECK(module != NULL);
    bool ended = false;
    for (fail_at = 1; !ended && fail_at < 5000; fail_at++) {
        dgx_tcl_memory_t       m = {.alloc = faulty_alloc, .free = faulty_free, .arg = NULL, .limit = 0};
        dgx_tcl_t              tcl;
        dgx_tcl_unit_t         unit;
        const dgx_tcl_config_t config = {.memory = &m, .stack_cells = 200, .output = put_out, .error = put_error};
        allocs                        = 0;
        nout = nerrors = 0;
        dgx_tcl_init(&tcl, &config);
        if (inst_add(&tcl, &state) == DGX_TCL_OK && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK &&
            dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK)
            for (uint32_t t = 0; t < 100 && dgx_tcl_step(&tcl, t, 100000) >= 0; t += 10) {
            }
        ended = allocs < fail_at;
        /* the script ends, or out of memory stops it */
        CHECK(!strcmp(out, "again\n") || strstr(errors, "out of memory"));
        dgx_tcl_deinit(&tcl);
        inst_release(&state);
        CHECK(m.used == 0 && state.made == state.freed);
    }
    CHECK(ended);
    dgxt_free(&cmem, module, size);
}

int main(void)
{
    dgxt_tcmd_init(&cmds, &cmem);
    read_file(&cmds, "inst.tcmd");
    test_descriptions();
    test_paths();
    test_load();
    test_tables();
    test_program();
    test_compiler();
    test_packed();
    test_nesting();
    test_oom();
    dgxt_tcmd_free(&cmds);
    CHECK(memory.used == 0 && cmem.used == 0);
    CHECK_DONE();
}

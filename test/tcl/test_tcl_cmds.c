/*
 * test_tcl_cmds.c
 *
 *  Commands in C by their descriptions: the set of cmds.tcmd, made by
 *  dgx_tclc -H as a program makes its own. Files of descriptions and their
 *  errors; modules refused for a command not added or compiled against a
 *  different description; sets that meet; commands called again and told
 *  when their script ends; values and variables held past a call, and lists
 *  made from text held by the call; values read as booleans, lists, floats
 *  and dictionaries, and the errors of those that do not read so; the
 *  instructions of calls in a listing and in a spoiled module; and memory
 *  that fails at each allocation, or runs out and stays out, while scripts
 *  run and files of descriptions are read, and always comes back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "cmds_set.h"
#include "cmds_tcl.h"
#include "dgx_tcl_priv.h"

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
    }
    memcpy(b->s + b->n, text, len);
    b->n += len;
    b->s[b->n] = 0;
}

static buf_t out, errors;
static int   nerrors;

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    bput(&out, text, len);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    char head[64];
    (void)arg, (void)info;
    nerrors++;
    bput(&errors, file, strlen(file));
    snprintf(head, sizeof head, ":%d: ", line);
    bput(&errors, head, strlen(head));
    bput(&errors, message, strlen(message));
    bput(&errors, "\n", 1);
}

static void reset(void)
{
    out.n = errors.n = 0;
    bput(&out, "", 0);
    bput(&errors, "", 0);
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

/* ---- Descriptions ------------------------------------------------------- */

static dgxt_tcmd_t cmds;
static size_t      cmds_bytes; /* the memory they take */

/* the descriptions of the set, from its file, for the compiler */
static void read_cmds(void)
{
    static char          text[16384];
    FILE                *f = fopen("cmds.tcmd", "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "cmds.tcmd", text, n, &err));
    cmds_bytes = cmem.used;
}

/* the error a description gives, as file:line: text, or "" when it reads */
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

/* the files of descriptions: what they say, and their errors with the line */
static void test_descriptions(void)
{
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    const char          *text = "# a set\n"
                                "prefix tcl_x_\n"
                                "command a sub {n int} {-f} {-o {enum p q} q} {v float 1.5} {args}\n"
                                "command b {m enum x y z} {s} \\\n"
                                "    {c callback}\n";
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "x.tcmd", text, strlen(text), &err) && set.count == 2 && !strcmp(set.prefix, "tcl_x_"));
    const dgx_tcl_command_t *a = &set.cmds[0].cmd, *b = &set.cmds[1].cmd;
    CHECK(!strcmp(a->name, "a") && !strcmp(a->sub, "sub") && a->nwords == 5 && !strcmp(set.cmds[0].fname, "tcl_x_sub") && set.cmds[0].line == 3);
    CHECK(a->words[0].kind == DGX_TCL_INT && !a->words[0].flags);
    CHECK(a->words[1].kind == DGX_TCL_BOOL && a->words[1].flags == (DGX_TCL_WORD_OPTION | DGX_TCL_WORD_FLAG | DGX_TCL_WORD_OPTIONAL));
    CHECK(a->words[2].kind == DGX_TCL_ENUM && a->words[2].nvalues == 2 && !strcmp(a->words[2].def, "q") && (a->words[2].flags & DGX_TCL_WORD_OPTION));
    CHECK(a->words[3].kind == DGX_TCL_FLOAT && !strcmp(a->words[3].def, "1.5") && a->words[4].kind == DGX_TCL_ARGS &&
          a->words[4].flags == DGX_TCL_WORD_OPTIONAL);
    CHECK(!b->sub && b->nwords == 3 && b->words[0].nvalues == 3 && !memcmp(b->words[0].values, "x\0y\0z\0", 6) && b->words[1].kind == DGX_TCL_ANY);
    CHECK(b->words[2].kind == DGX_TCL_CALLBACK && set.cmds[1].line == 4 && !strcmp(set.cmds[1].fname, "tcl_x_b"));
    CHECK(a->sig && b->sig && a->sig != b->sig);
    CHECK(dgxt_tcmd_find(&set, "a", 1, "sub", 3) == &set.cmds[0] && !dgxt_tcmd_find(&set, "a", 1, NULL, 0));
    /* the usage of each, as wrong # args gives it, and its length */
    char   usage[96];
    size_t ulen = dgxt_cdesc_usage(a, usage, sizeof usage);
    CHECK(!strcmp(usage, "wrong # args: should be \"a sub n ?-f? ?-o value? ?v? ?arg ...?\"") && ulen == strlen(usage));
    CHECK(dgxt_cdesc_usage(b, usage, sizeof usage) && !strcmp(usage, "wrong # args: should be \"b m s c\""));

    /* the same command in another file names both */
    CHECK(!dgxt_tcmd_read(&set, "y.tcmd", "\ncommand b {n int}\n", 19, &err) && err.file == 1 && err.line == 2);
    CHECK(!strcmp(err.text, "command \"b\" is described in both x.tcmd and y.tcmd"));
    /* a file without a prefix has one made of its name */
    CHECK(dgxt_tcmd_read(&set, "dir/my-set.tcmd", "command c\n", 10, &err) && !strcmp(set.prefix, "tcl_my_set_") &&
          !strcmp(set.cmds[2].fname, "tcl_my_set_c"));
    dgxt_tcmd_free(&set);

    /* a prefix holds as far as the next one, the first gives the set its name, and the signature knows nothing of them */
    const char *many = "prefix p_\ncommand a\nprefix p_cell_\ncommand cell tell\nsubcommand cell put all\nprefix p_\ncommand b\nprefix q_\n"
                       "type w {void *}\nclass k w\ninstance k set\n",
               *one  = "prefix r_\ncommand cell tell\n";
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "m.tcmd", many, strlen(many), &err) && !strcmp(set.prefix, "p_") && set.count == 4 && set.nisubs == 1);
    CHECK(!strcmp(set.cmds[0].fname, "p_a") && !strcmp(set.cmds[1].fname, "p_cell_tell") && !strcmp(set.cmds[2].fname, "p_cell_put_all") &&
          !strcmp(set.cmds[3].fname, "p_b") && !strcmp(set.isubs[0].fname, "q_k_set"));
    const uint32_t sig = set.cmds[1].cmd.sig;
    /* a file read after it begins anew */
    CHECK(dgxt_tcmd_read(&set, "n.tcmd", "command c\n", 10, &err) && !strcmp(set.prefix, "tcl_n_") && !strcmp(set.cmds[4].fname, "tcl_n_c"));
    dgxt_tcmd_free(&set);
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "o.tcmd", one, strlen(one), &err) && set.cmds[0].cmd.sig == sig);
    dgxt_tcmd_free(&set);

    /* a template names the functions by the words of the command, whatever their number; the signature knows nothing of it */
    const char *plain = "prefix p_\nfunctions %p%c_%s_%ss\ncommand masks\ncommand cell tell\nsubcommand talk role tell\ncommand my-set do-it\n"
                        "type w {void *}\nclass k w\ninstance k set\n",
               *turned = "functions x%{ss}s_%{s}s%c\nprefix q_\nsubcommand talk role tell\ncommand a b\n";
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "f.tcmd", plain, strlen(plain), &err) && !strcmp(set.prefix, "p_") && set.count == 4 && set.nisubs == 1);
    CHECK(!strcmp(set.cmds[0].fname, "p_masks") && !strcmp(set.cmds[1].fname, "p_cell_tell") && !strcmp(set.cmds[2].fname, "p_talk_role_tell") &&
          !strcmp(set.cmds[3].fname, "p_my_set_do_it") && !strcmp(set.isubs[0].fname, "p_k_set"));
    CHECK(set.cmds[1].cmd.sig == sig);
    dgxt_tcmd_free(&set);
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "t.tcmd", turned, strlen(turned), &err) && !strcmp(set.prefix, "q_"));
    CHECK(!strcmp(set.cmds[0].fname, "xtells_rolestalk") && !strcmp(set.cmds[1].fname, "xs_bsa"));
    dgxt_tcmd_free(&set);

    /* the same words give the same signature, any change another */
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "p.tcmd", "command a {n int}\n", 18, &err) && dgxt_tcmd_read(&set, "q.tcmd", "command b {n int}\n", 18, &err));
    CHECK(set.cmds[0].cmd.sig != set.cmds[1].cmd.sig);
    dgxt_tcmd_free(&set);

    CHECK(reads_as("command a\ncommand a\n", "2: command \"a\" is described twice"));
    CHECK(reads_as("command a x\ncommand a {n}\n", "2: \"a\" is described both with subcommands and without, in a.tcmd"));
    CHECK(reads_as("command\n", "1: wrong # args: should be \"command name ?subcommand? ?word ...?\""));
    CHECK(reads_as("owner a_t\nowner a_t\n", "2: the owner is described twice"));
    CHECK(reads_as("owner a_t p\n", "1: wrong # args: should be \"owner ctype ?member count? ?set?\""));
    CHECK(reads_as("owner a_t p 0\n", "1: the count \"0\" of the parameters of the owner is no integer from 1 to 255"));
    CHECK(reads_as("owner a_t set\n", "1: the owner has no parameters for a function set to write: owner ctype member count set"));
    CHECK(reads_as("owner a_t p 256 set\n", "1: the count \"256\" of the parameters of the owner is no integer from 1 to 255"));
    CHECK(reads_as("owner a-b\n", "1: the type \"a-b\" of the owner is no type in C"));
    CHECK(reads_as("owner a_t 1p 4\n", "1: the member \"1p\" of the owner is no name in C"));
    CHECK(reads_as("field x\nfield y x\n", "2: the field \"x\" of the owner is described twice"));
    CHECK(reads_as("field\n", "1: wrong # args: should be \"field name ?name ...?\""));
    CHECK(reads_as("field a-b\n", "1: the field \"a-b\" of the owner is no name in C"));
    /* a command of three words: its group beside subcommands of other words */
    CHECK(reads_as("subcommand a g one {n int}\nsubcommand a g two\ncommand a gg\ncommand a b\n", ""));
    CHECK(reads_as("subcommand a g\n", "1: wrong # args: should be \"subcommand name group subcommand ?word ...?\""));
    CHECK(reads_as("subcommand a g {n int}\n", "1: wrong # args: should be \"subcommand name group subcommand ?word ...?\""));
    CHECK(reads_as("subcommand a g &one\n", "1: \"&one\" cannot be a command: a name that begins with & is a reference, which is a value"));
    CHECK(reads_as("subcommand a g one\nsubcommand a g one\n", "2: command \"a g one\" is described twice"));
    CHECK(reads_as("subcommand a g one\ncommand a g\n", "2: \"a g\" is described both as a subcommand and as a group of them, in a.tcmd"));
    CHECK(reads_as("command a g\nsubcommand a g one\n", "2: \"a g\" is described both as a subcommand and as a group of them, in a.tcmd"));
    CHECK(reads_as("command a\nsubcommand a g one\n", "2: \"a\" is described both with subcommands and without, in a.tcmd"));
    CHECK(reads_as("subcommand a g one\ncommand a g_one\n", "2: two commands would have the function tcl_a_g_one in C: a line functions can name them by all their words"));
    CHECK(reads_as("commands a\n",
                   "1: unknown line \"commands\": must be bind, callback, class, command, const, constructor, declare, enum, errors, field, "
                   "functions, include, instance, options, owner, prefix, struct, subcommand, or type"));
    CHECK(reads_as(
        "command a {n integer}\n",
        "1: bad kind \"integer\": must be any, int, float, bool, uint32, int64, enum, list, var, body, script, expr, value, args, "
        "callback, new, given, proc, method, bytes, phrase, @ and a group of options, a type described before, or an enum of numbers described before"));
    CHECK(reads_as("command a {n int x}\n", "1: expected integer but got \"x\""));
    CHECK(reads_as("command a {n bool maybe}\n", "1: expected boolean value but got \"maybe\""));
    CHECK(reads_as("command a {n {enum p q} r}\n", "1: bad n \"r\": must be p or q"));
    CHECK(reads_as("command a {n enum}\n", "1: enum \"n\" has no words"));
    CHECK(reads_as("command a {n enum p p}\n", "1: enum \"n\" has the word \"p\" twice"));
    CHECK(reads_as("command a {n int 1 2}\n", "1: too many fields in word \"n int 1 2\""));
    /* constants and enums of numbers */
    CHECK(reads_as("const A\n", "1: wrong # args: should be \"const name value\""));
    CHECK(reads_as("const A 1\nconst A 2\n", "2: the constant \"A\" is described twice"));
    CHECK(reads_as("const a-b 1\n", "1: the constant \"a-b\" is no name in C"));
    CHECK(reads_as("const A [expr {$B}]\n",
                   "1: const \"A\": no constant with a number: \"$B\": a constant folds only numbers, constants, the operators on numbers and ?:"));
    CHECK(reads_as("const A [expr {1 / 0}]\n", "1: const \"A\": divide by zero"));
    CHECK(
        reads_as("const A [list 1 2]\n", "1: const \"A\": the value of a constant is written as it is, or as [expr {...}] of numbers and constants"));
    CHECK(reads_as("const A $B\n", "1: const \"A\": the value of a constant is written as it is, or as [expr {...}] of numbers and constants"));
    /* an expression in quotes, which has its text as written only without a backslash */
    CHECK(reads_as("const A [expr \"1 + 2\"]\n", ""));
    CHECK(reads_as("const A [expr \"1 + \\x32\"]\n",
                   "1: const \"A\": the value of a constant is written as it is, or as [expr {...}] of numbers and constants"));
    CHECK(reads_as("enum\n", "1: wrong # args: should be \"enum name ?file? ?{member number} ...?\""));
    CHECK(reads_as("enum int\n", "1: \"int\" cannot name an enum: the words of the descriptions use it"));
    CHECK(reads_as("enum e\nenum e file\n", "2: enum \"e\" is described twice"));
    CHECK(reads_as("enum e file\nenum e {A 1}\n", "2: the members of enum \"e\" are those each file of scripts gives at its top level"));
    CHECK(reads_as("enum e {A 1}\nenum e {B 2}\n", "2: the members of enum \"e\" are described twice"));
    CHECK(reads_as("enum e {A}\n", "1: a member of enum \"e\" is a name and its number: {A 0}"));
    CHECK(reads_as("enum e {A x}\n", "1: the number \"x\" of member \"A\" of enum \"e\" is no integer of 32 bits"));
    /* a member may have the name of a constant or of a member of another enum: the compiler tells $A apart, or refuses it */
    CHECK(reads_as("enum e\nconst A 1\nenum e {A 2}\n", ""));
    CHECK(reads_as("enum e\nenum f\nenum e {A 1}\nenum f {A 2}\n", ""));
    CHECK(reads_as("enum e\nenum e {A 1} {A 2}\n", "2: member \"A\" of enum \"e\" is described twice"));
    CHECK(reads_as("enum e\nenum e {A 1}\nconst A 2\n", ""));
    /* the members of an enum a set gives itself are names for its words only: two sets may each have OFF */
    CHECK(reads_as("enum e {OFF 0} {ON 1}\nenum f {OFF 0} {HIGH 2}\nconst ON 5\n", ""));
    CHECK(reads_as("enum e {OFF 0} {OFF 1}\n", "1: member \"OFF\" of enum \"e\" is described twice"));
    CHECK(reads_as("field vy\nconst vy 1\n", "2: the constant \"vy\" has the name of a field of the owner"));
    CHECK(reads_as("const vy 1\nfield vy\n", "2: the field \"vy\" of the owner has the name of a constant described before"));
    /* a member of an enum may have the name of a field: a method reads the field, which its class declares */
    CHECK(reads_as("field vy\nenum e\nenum e {vy 1}\n", ""));
    CHECK(reads_as("enum e\nenum e {vy 1}\nfield vy\n", ""));
    CHECK(reads_as("enum level\ntype level {x *}\n", "2: \"level\" names an enum of numbers described before"));
    CHECK(reads_as(
        "command a {n e}\nenum e\n",
        "1: bad kind \"e\": must be any, int, float, bool, uint32, int64, enum, list, var, body, script, expr, value, args, "
        "callback, new, given, proc, method, bytes, phrase, @ and a group of options, a type described before, or an enum of numbers described before"));
    CHECK(reads_as("command a {n body x}\n", "1: word \"n\" of the kind body may have only the empty value, which runs nothing: {n body {}}"));
    CHECK(reads_as("command a {n script {}}\n", "1: word \"n\" of the kind script cannot have a value of its own"));
    CHECK(reads_as("command a {-n body}\n", "1: an option cannot be of the kind body"));
    CHECK(reads_as("command a {n} {n}\n", "1: two words are named \"n\""));
    CHECK(reads_as("command a {n int 1} {m}\n", "1: word \"m\" must be given but follows one that may be left out"));
    CHECK(reads_as("command a {args} {m}\n", "1: word \"m\" comes after the words left over, args"));
    /* the words left over as integers, int or an enum of numbers, which C gets as an array */
    CHECK(reads_as("command a {xs args int}\n", ""));
    CHECK(reads_as("enum e {A 1}\ncommand a {xs args e}\n", ""));
    CHECK(reads_as("command a {xs args int} {m}\n", "1: word \"m\" comes after the words left over, args"));
    CHECK(reads_as("command a {xs args float}\n",
                   "1: the words left over, xs, are each an integer, {xs args int}, or a member of an enum of numbers described before, not \"float\""));
    CHECK(reads_as("command a {xs args int 1}\n", "1: too many fields in word \"xs args int 1\""));
    CHECK(reads_as("command a {-xs args int}\n", "1: an option cannot be of the kind args"));
    CHECK(reads_as("command a {1n}\n", "1: the name of word \"1n\" is no name in C"));
    CHECK(reads_as("command a {-options int 1}\n", "1: an option cannot be named -options: the word begins the pairs of options"));
    CHECK(reads_as("command a {v float nan}\n", "1: floating point value is Not a Number"));
    CHECK(reads_as("command a {v int 3000000000}\n", "1: integer overflow"));
    CHECK(reads_as("command a {-c script} {-h callback} {call}\n", ""));
    CHECK(reads_as("command a {-c body}\n", "1: an option cannot be of the kind body"));
    CHECK(reads_as("prefix \"\"\ncommand a\n", "1: the prefix \"\" is no beginning of a name in C"));
    CHECK(reads_as("command set {n}\n", "1: \"set\" is a core command and cannot be redefined"));
    CHECK(reads_as("command a::b\n", "1: namespaces are not supported"));
    CHECK(reads_as("command a $x\n", "1: a description has no substitutions and no {*}"));
    CHECK(reads_as("\n\ncommand a {n\n", "3: missing close-brace"));
    CHECK(reads_as("prefix 1x\n", "1: the prefix \"1x\" is no beginning of a name in C"));
    CHECK(reads_as("prefix p_\ncommand a x\ncommand b x\n",
                   "3: two commands would have the function p_x in C: a line functions can name them by all their words"));
    CHECK(reads_as("prefix p_a_\ncommand a x\nprefix p_b_\ncommand b x\nprefix p_a_\ncommand a y\n", ""));
    CHECK(reads_as("prefix p_a_\ncommand a x\nprefix p_\ncommand a_x\n",
                   "4: two commands would have the function p_a_x in C: a line functions can name them by all their words"));
    CHECK(reads_as("command a x\nprefix p_\n", "2: the first line prefix comes after a command: it goes above them all"));
    CHECK(reads_as("type w {void *}\nclass a w\ninstance a x\nprefix p_\n", "4: the first line prefix comes after a command: it goes above them all"));
    CHECK(reads_as("enum e {a 1}\nprefix p_\ncommand a x\n", ""));
    CHECK(reads_as("functions %p%c_%s\ncommand a x\ncommand b x\n", ""));
    CHECK(reads_as("functions %p%s\ncommand a x\n", ""));
    CHECK(reads_as("functions %p%s\ncommand a\n", "2: the functions \"%p%s\" have no %c for \"a\""));
    CHECK(reads_as("functions %p%c\ncommand a x\n", "2: the functions \"%p%c\" have no %s for \"a x\""));
    CHECK(reads_as("functions %p%c_%s\nsubcommand a x y\n", "2: the functions \"%p%c_%s\" have no %ss for \"a x y\""));
    CHECK(reads_as("functions %p%c_%s\ncommand a x_y\ncommand a_x y\n",
                   "3: two commands would have the function tcl_a_a_x_y in C: a line functions can name them by all their words"));
    CHECK(reads_as("command a\nfunctions %p%c\n", "2: the line functions comes after a command: it goes above them all"));
    CHECK(reads_as("functions %p%c\nfunctions %p%c\n", "2: the functions are named twice"));
    CHECK(reads_as("functions\n", "1: wrong # args: should be \"functions template\""));
    CHECK(reads_as("functions %p%c-%s\n", "1: the functions \"%p%c-%s\" have a character no name in C has"));
    CHECK(reads_as("functions %p%x\n", "1: the functions \"%p%x\" have \"%x\": must be %p, %c, %s, or %ss"));
    CHECK(reads_as("functions %p%sss\n", "1: the functions \"%p%sss\" have \"%sss\": must be %p, %c, %s, or %ss"));
    CHECK(reads_as("functions %p%\n", "1: the functions \"%p%\" have \"%\": must be %p, %c, %s, or %ss"));
    CHECK(reads_as("functions %p%{s\n", "1: the functions \"%p%{s\" have \"%{s\": must be %p, %c, %s, or %ss"));
    CHECK(reads_as("functions 1%c\ncommand a\n", "2: the functions \"1%c\" give \"a\" the name \"1a\", which is none in C"));
    CHECK(reads_as("prefix p_\nprefix p_com\ncommand mands\n",
                   "3: the function p_commands of \"mands\" would have the name of the table of the set"));
    CHECK(reads_as("prefix p_\ncommand commands\n", "2: the function p_commands of \"commands\" would have the name of the table of the set"));
    CHECK(reads_as("command a {n \"x}\n", "1: unmatched open quote in list"));
    CHECK(cmem.used == cmds_bytes);
}

/* ---- Interpreters ------------------------------------------------------- */

static uint8_t *compile_with(const char *text, size_t *size, const dgxt_tcmd_t *set)
{
    const dgxt_compile_opts_t opts = {.cmds = set, .source = true};
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, size, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return NULL;
    }
    return module;
}

/* a line of head and count words, each made by snprintf() of word, which its number is given to twice */
static const char *long_line(const char *head, const char *word, uint32_t count)
{
    static char line[64 * 1024];
    size_t      n = (size_t)snprintf(line, sizeof line, "%s", head);
    for (uint32_t i = 0; i < count; i++)
        n += (size_t)snprintf(line + n, sizeof line - n, word, (unsigned)i, (unsigned)i);
    CHECK(n + 1 < sizeof line);
    snprintf(line + n, sizeof line - n, "\n");
    return line;
}

/* a long line reads, error "", or gives the error; what is not so is told without the line */
static bool long_as(const char *head, const char *word, uint32_t count, const char *error)
{
    const char *got = read_error(long_line(head, word, count));
    if (strcmp(got, error)) fprintf(stderr, "    \"%s\" and %u words give \"%s\", not \"%s\"\n", head, (unsigned)count, got, error);
    return !strcmp(got, error);
}

/* lines of many words: an enum has as many members as the memory holds, and each other line the most it may have */
static void test_long_lines(void)
{
    static const char many[] = "2: too many words: a command describes at most 64";
    CHECK(long_as("enum e\ncommand a", " {w%u int}", 64, "") && long_as("enum e\ncommand a", " {w%u int}", 65, many));
    CHECK(long_as("enum e\ncommand a", " {w%u int}", 300, many));
    CHECK(long_as("enum e\noptions o", " {-w%u int 0}", 64, "") && long_as("enum e\noptions o", " {-w%u int 0}", 65, many));
    CHECK(long_as("type t {void *}\nclass m t\nconstructor m\ncallback m a", " w%u", 64, ""));
    CHECK(long_as("type t {void *}\nclass m t\nconstructor m\ncallback m a", " w%u", 65, "4: too many words: a method C calls takes at most 64"));
    CHECK(long_as("bind a f", " {w%u int}", 64, "") && long_as("bind a f", " {w%u int}", 65, "1: too many words: a bound function takes at most 64"));
    CHECK(long_as("struct s t", " {f%u int8}", 255, "") && long_as("struct s t", " {f%u int8}", 256, "1: too many fields in struct \"s\" (more than 255)"));
    CHECK(long_as("field", " f%u", 255, "") && long_as("field", " f%u", 256, "1: too many fields of the owner (more than 255)"));
    CHECK(long_as("enum e", " {M%u %u}", 2000, ""));

    /* the members of a long enum, each its number: constants of the descriptions of an enum a set declares */
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    const char          *text = long_line("enum e", " {M%u %u}", 2000), *declared = "enum e\ncommand a {n e}\n";
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "s.tcmd", declared, strlen(declared), &err));
    CHECK(dgxt_tcmd_read(&set, "names.tcmd", text, strlen(text), &err));
    const dgxt_tcmd_enum_t *e = dgxt_tcmd_enum(&set, "e", 1);
    CHECK(e && e->count == 2000 && !strcmp(set.consts[e->first].name, "M0") && !strcmp(set.consts[e->first + 1999].name, "M1999"));
    /* the names in a script are the numbers written there: the same module, without the text of the script */
    static const char *const texts[2]  = {"a M1999\na M0\na {M1234}\n", "a 1999\na 0\na {1234}\n"};
    uint8_t                 *module[2] = {NULL, NULL};
    size_t                   size[2]   = {0, 0};
    for (int i = 0; i < 2; i++) {
        const dgxt_compile_opts_t opts = {.cmds = &set};
        const dgxt_source_t       src  = {"a.tcl", texts[i], (uint32_t)strlen(texts[i])};
        CHECK(dgxt_compile(&cmem, &src, 1, &opts, &module[i], &size[i], &err));
    }
    CHECK(module[0] && module[1] && size[0] == size[1] && !memcmp(module[0], module[1], size[0]));
    for (int i = 0; i < 2; i++)
        if (module[i]) dgxt_free(&cmem, module[i], size[i]);
    dgxt_tcmd_free(&set);
    CHECK(cmem.used == cmds_bytes);
}

static uint8_t *compile(const char *text, size_t *size)
{
    return compile_with(text, size, &cmds);
}

static cmds_state_t state;
static uint32_t     now_ms;

/* an interpreter with the set added, from time 0 on */
static bool setup(dgx_tcl_t *tcl, dgx_tcl_memory_t *m)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 200, .output = put_out, .error = put_error};
    reset();
    now_ms = 0;
    dgx_tcl_init(tcl, &config);
    return cmds_add(tcl, &state) == DGX_TCL_OK;
}

static void done(dgx_tcl_t *tcl)
{
    cmds_release(tcl, &state);
    dgx_tcl_deinit(tcl);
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

/* ---- Running ------------------------------------------------------------ */

/* the commands of the set, run as a program runs them: words laid out, waits, events, bodies */
static void test_run(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory) && run(&tcl,
                                      "puts [label hi -pad 2]\n"
                                      "proc h {v} {puts \"edge $v\"}\n"
                                      "pins on 1 rising h\n"
                                      "puts [pins wait 0 any -timeout 100]\n"
                                      "set n 0\n"
                                      "repeat 3 {incr n; after 10}\n"
                                      "puts \"n $n [snooze 5]\"\n",
                                      &module, &size));
    CHECK(step(&tcl, 0) == 100 && said("hi 2 white 0\n"));
    /* the program changes a pin: a script waits for it, so the handler of another pin does not run */
    state.level[0] = 1;
    CHECK(dgx_tcl_post(&tcl, state.events + 3 * 0 + TCMD_EDGE_ANY, 1));
    CHECK(step(&tcl, 40) == 10 && said("1\n"));
    CHECK(step(&tcl, 50) == 10 && step(&tcl, 60) == 10 && step(&tcl, 70) == 5 && step(&tcl, 75) == -1 && said("n 3 done\n"));
    /* no script waits: the handler runs */
    CHECK(dgx_tcl_post(&tcl, state.events + 3 * 1 + TCMD_EDGE_RISING, 1) && step(&tcl, 80) == -1 && said("edge 1\n"));
    done(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* a command that tries to run the scripts, and to end the interpreter, from its function */
static dgx_tcl_status_t adapt_reenter(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    (void)w;
    int32_t wait = dgx_tcl_step(call->tcl, 0, 10);
    dgx_tcl_deinit(call->tcl);
    return dgx_tcl_return_int(call, wait);
}

static bool known_any(void *arg, const char *name, size_t len)
{
    (void)arg, (void)name, (void)len;
    return true;
}

/* a module compiled without descriptions, every command it calls taken for one the program knows */
static uint8_t *compile_known(const char *text, size_t *size)
{
    const dgxt_compile_opts_t opts = {.known = known_any};
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, size, &err)) fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
    return module;
}

/* the function of a command runs no script: dgx_tcl_step() and dgx_tcl_deinit() are refused there, and the script goes on */
static void test_reenter(void)
{
    static const dgx_tcl_command_t reenter[] = {
        {"reenter", NULL, NULL, adapt_reenter, 0, 0}
    };
    static const dgx_tcl_commands_t set = {.commands = reenter, .count = 1};
    dgx_tcl_t                       tcl;
    dgx_tcl_unit_t                  unit;
    uint8_t                        *module;
    size_t                          size;
    CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &set, NULL) == DGX_TCL_OK);
    /* compiled without a description, as a command the program knows */
    CHECK((module = compile_known("puts [reenter]; puts [reenter]\n", &size)) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK &&
          dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    CHECK(step(&tcl, 0) == -1 && said("-1\n-1\n"));
    CHECK(nerrors == 4 && strstr(errors.s, ":0: dgx_tcl_step() refused: called from the function of a command\n") &&
          strstr(errors.s, ":0: dgx_tcl_deinit() refused: called from the function of a command\n"));
    done(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
}

/* a command whose function returns the code it is told to */
static int32_t code_to_return;

static dgx_tcl_status_t adapt_coded(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    (void)w;
    if (dgx_tcl_return_str(call, DGX_TCL_LIT("result")) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return (dgx_tcl_status_t)code_to_return;
}

/*
 * A function that returns a code it may not, none of dgx_tcl_status_t, is an error of its command, whatever the code:
 * one the executor keeps for itself among them. The codes it may return go on as they are.
 */
static void test_bad_codes(void)
{
    static const dgx_tcl_command_t coded[] = {
        {"coded", NULL, NULL, adapt_coded, 0, 0}
    };
    static const dgx_tcl_commands_t set     = {.commands = coded, .count = 1};
    static const int32_t            codes[] = {-4, -3, -2, -1, 5, 1000, DGX_TCL_OK, DGX_TCL_ERROR, DGX_TCL_BREAK};
    static const char *const        want[]  = {"1 {command returned bad code: -4}\n",
                                               "1 {command returned bad code: -3}\n",
                                               "1 {command returned bad code: -2}\n",
                                               "1 {command returned bad code: -1}\n",
                                               "1 {command returned bad code: 5}\n",
                                               "1 {command returned bad code: 1000}\n",
                                               "0 {1 result 2}\n",
                                               "1 result\n",
                                               "3 result\n"};
    for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++) {
        dgx_tcl_t      tcl;
        dgx_tcl_unit_t unit;
        size_t         size;
        uint8_t       *module = compile_known("puts [list [catch {list 1 [coded] 2} m] $m]\n", &size);
        code_to_return        = codes[i];
        CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &set, NULL) == DGX_TCL_OK);
        CHECK(module && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
        CHECK(step(&tcl, 0) == -1 && said(want[i]) && nerrors == 0);
        done(&tcl);
        CHECK(memory.used == 0);
        if (module) dgxt_free(&cmem, module, size);
    }
}

/*
 * A command that fails to change a variable of the program, lset or dict set, leaves its memory as the program wrote
 * it: a bool of a byte other than 0 and 1 is not written again.
 */
static void test_program_var_kept(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module, raw = 2;
    size_t    size;
    CHECK(setup(&tcl, &memory));
    memcpy(&state.dev.b, &raw, 1);
    CHECK(run(&tcl, "changes\nputs [list [catch {lset dev(b) 3 x}] [catch {dict set dev(b) a b c}] [changes]]\n", &module, &size));
    CHECK(step(&tcl, 0) == -1 && said("1 1 {}\n"));
    memcpy(&raw, &state.dev.b, 1);
    CHECK(raw == 2);
    raw = 1;
    memcpy(&state.dev.b, &raw, 1);
    done(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
}

/* a module is refused where a command it calls is not added, or was compiled against a different description of it */
static void test_refused(void)
{
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    size_t                 size;
    uint8_t               *module = compile("pins get 1\nlabel x\n", &size);
    const dgx_tcl_config_t config = {.memory = &memory, .output = put_out, .error = put_error};
    char                   want[64];
    CHECK(module);
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR && nerrors == 1);
    CHECK(strstr(errors.s, "module refused: it calls the command \"pins get\", which is not added (signature "));
    dgx_tcl_deinit(&tcl);

    /* the same set, but with a different description of pins get */
    static dgx_tcl_command_t other[128];
    const uint32_t           count = tcmd_commands.count < 128 ? tcmd_commands.count : 128;
    CHECK(tcmd_commands.count <= 128);
    memcpy(other, tcmd_commands.commands, count * sizeof other[0]);
    uint32_t sig = 0;
    for (uint32_t i = 0; i < count; i++)
        if (other[i].sub && !strcmp(other[i].sub, "get")) sig = other[i].sig, other[i].sig ^= 0x10101;
    const dgx_tcl_commands_t changed = {.commands = other, .count = count};
    reset();
    dgx_tcl_init(&tcl, &config);
    CHECK(dgx_tcl_add_commands(&tcl, &changed, &state) == DGX_TCL_OK && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR);
    snprintf(want, sizeof want, "(signature %08x, the command has %08x)", (unsigned)sig, (unsigned)(sig ^ 0x10101));
    CHECK(strstr(errors.s, "module refused: it was compiled against a different description of the command \"pins get\" ") && strstr(errors.s, want));
    dgx_tcl_deinit(&tcl);
    CHECK(memory.used == 0);
    dgxt_free(&cmem, module, size);
}

/* sets that meet: a group of subcommands grows by another set; a command there already, or a procedure, is refused */
static dgx_tcl_status_t extra_flip(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    (void)w;
    return dgx_tcl_return_str(call, DGX_TCL_LIT("flipped"));
}

static void test_sets(void)
{
    static const dgx_tcl_command_t extra_cmds[] = {
        {.name = "pins", .sub = "flip", .fn = extra_flip, .sig = 77},
        {.name = "pins", .sub = "a",    .fn = extra_flip, .sig = 78},
    };
    static const dgx_tcl_command_t twice[] = {
        {.name = "pins", .sub = "get", .fn = extra_flip, .sig = 79}
    };
    static const dgx_tcl_command_t proc_named[] = {
        {.name = "f", .fn = extra_flip, .sig = 80}
    };
    static const dgx_tcl_command_t dup[] = {
        {.name = "g", .fn = extra_flip, .sig = 81},
        {.name = "g", .fn = extra_flip, .sig = 82}
    };
    const dgx_tcl_commands_t extra = {.commands = extra_cmds, .count = 2}, again = {.commands = twice, .count = 1},
                             named = {.commands = proc_named, .count = 1}, doubled = {.commands = dup, .count = 2};
    dgx_tcl_t            tcl;
    uint8_t             *module;
    size_t               size, s2_size;
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    const char          *text = "command pins flip\n";
    dgxt_tcmd_init(&set, &cmem);
    CHECK(dgxt_tcmd_read(&set, "extra.tcmd", text, strlen(text), &err));
    CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &extra, NULL) == DGX_TCL_OK);
    /* compiled without the description of flip: called by its subcommand when it runs */
    CHECK(run(&tcl, "proc f {} {}\nset s flip\nputs [pins $s][pins get 1]\nset s q\ncatch {pins $s} m\nputs $m\n", &module, &size));
    CHECK(step(&tcl, 0) == -1 && said("flipped0\nunknown or ambiguous subcommand \"q\": must be a, flip, get, mode, on, set, or wait\n"));
    CHECK(dgx_tcl_add_commands(&tcl, &again, NULL) == DGX_TCL_ERROR &&
          strstr(errors.s, "commands not added: there is already the command \"pins get\""));
    CHECK(dgx_tcl_add_commands(&tcl, &named, NULL) == DGX_TCL_ERROR && strstr(errors.s, "there is already the command \"f\""));
    CHECK(dgx_tcl_add_commands(&tcl, &doubled, NULL) == DGX_TCL_ERROR && strstr(errors.s, "the command \"g\" is described twice in the set"));
    static const dgx_tcl_command_t core_named[] = {
        {.name = "set", .fn = extra_flip, .sig = 83}
    };
    static const dgx_tcl_command_t too_long[] = {
        {.name = "long", .fn = extra_flip, .sig = 84, .nwords = DGX_TCL_WORDS_MAX + 1}
    };
    const dgx_tcl_commands_t core_set = {.commands = core_named, .count = 1}, long_set = {.commands = too_long, .count = 1};
    CHECK(dgx_tcl_add_commands(&tcl, &core_set, NULL) == DGX_TCL_ERROR && strstr(errors.s, "\"set\" is a core command and cannot be redefined"));
    CHECK(dgx_tcl_add_commands(&tcl, &long_set, NULL) == DGX_TCL_ERROR && strstr(errors.s, "the command \"long\" has more than 64 words"));
    /* compiled without descriptions, a procedure or a struct of the name of a command with subcommands is refused when it runs */
    dgx_tcl_unit_t unit;
    size_t         s3_size;
    uint8_t       *p2 = compile_with("puts [catch {proc pins {} {}} m]$m\n", &s2_size, NULL),
            *p3       = compile_with("puts [catch {struct pins {a}} m]$m\n", &s3_size, NULL);
    CHECK(p2 && dgx_tcl_load(&tcl, p2, s2_size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    CHECK(p3 && dgx_tcl_load(&tcl, p3, s3_size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK && step(&tcl, 1) == -1);
    CHECK(said(
        "1\"pins\" is a command in C and cannot be redefined as a procedure\n1\"pins\" is a command in C and cannot be redefined as a struct\n"));
    /* a table written out of the order of its names: each found by its name, and listed once, as a name of subcommands is */
    static const dgx_tcl_command_t unsorted[] = {
        {.name = "zz", .fn = extra_flip, .sig = 85},
        {.name = "aa", .fn = extra_flip, .sig = 86},
        {.name = "mm", .fn = extra_flip, .sig = 87},
    };
    const dgx_tcl_commands_t out_of_order = {.commands = unsorted, .count = 3};
    uint8_t                 *p4;
    size_t                   s4_size;
    CHECK(dgx_tcl_add_commands(&tcl, &out_of_order, NULL) == DGX_TCL_OK);
    p4 = compile_known("puts [list [zz] [aa] [::mm] [lsort [info commands {[amz][amz]}]] [info commands pin*] [catch {proc aa {} {}} m] $m]\n",
                       &s4_size);
    CHECK(p4 && dgx_tcl_load(&tcl, p4, s4_size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK && step(&tcl, 2) == -1);
    CHECK(said("flipped flipped flipped {aa mm zz} pins 1 {\"aa\" is a command in C and cannot be redefined as a procedure}\n"));
    done(&tcl);
    CHECK(memory.used == 0 && nerrors == 5);
    dgxt_free(&cmem, module, size);
    dgxt_free(&cmem, p2, s2_size);
    dgxt_free(&cmem, p3, s3_size);
    dgxt_free(&cmem, p4, s4_size);
    dgxt_tcmd_free(&set);
}

/* a command in C that waits in a script that ends is told so, and lets go of its state; a body waiting under it goes too */
static void test_cancel(void)
{
    dgx_tcl_t tcl;
    uint8_t  *m1, *m2;
    size_t    s1, s2;
    CHECK(setup(&tcl, &memory) && run(&tcl, "pins wait 3 any\n", &m1, &s1) && run(&tcl, "proc p {} {repeat 2 {snooze 50}}\np\n", &m2, &s2));
    CHECK(step(&tcl, 0) == 50 && state.cancelled == 0 && memory.used > 0);
    done(&tcl);
    CHECK(state.cancelled == 2 && memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, m1, s1);
    dgxt_free(&cmem, m2, s2);
}

/* values and variables held past a call, let go by the program before the interpreter ends */
static void test_hold(void)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory) &&
          run(&tcl, "set g 1\nwatch g\nproc p {} {set l [list a b]; stash $l; return $l}\np\nputs [bump][unstash]\nunset g\nputs [catch bump m]$m\n",
              &module, &size));
    CHECK(step(&tcl, 0) == -1 && said("2a b\n1can't read \"g\": no such variable\n"));
    CHECK(state.stashed && state.watching && memory.used > 0);
    /* a value let go is no more held: letting it go again does nothing */
    dgx_tcl_value_t again = state.stash;
    dgx_tcl_value_release(&tcl, &state.stash);
    dgx_tcl_value_release(&tcl, &state.stash);
    CHECK(again.kind != state.stash.kind && memory.used > 0);
    state.stashed = false;
    done(&tcl);
    CHECK(memory.used == 0 && nerrors == 0);
    dgxt_free(&cmem, module, size);
}

/* constant text from C is not copied; other text is */
static dgx_tcl_status_t text_const(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    (void)w;
    return dgx_tcl_return_str(call, DGX_TCL_LIT("a constant text"));
}

static dgx_tcl_status_t text_copy(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    char buf[] = "a copied text, made on the stack";
    (void)w;
    return dgx_tcl_return_str(call, buf, sizeof buf - 1);
}

static dgx_tcl_status_t text_unended(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    static const char abc[3] = {'a', 'b', 'c'};
    (void)w;
    /* marked constant with a length short of its text, so no NUL at that length: copied */
    return dgx_tcl_return_str(call, abc, DGX_TCL_CONST(2));
}

/* the modules the interpreters of test_text() read in place, freed when they end */
static uint8_t *kept_modules[8];
static size_t   kept_sizes[8], nkept;

static void free_kept(void)
{
    for (size_t i = 0; i < nkept; i++)
        dgxt_free(&cmem, kept_modules[i], kept_sizes[i]);
    nkept = 0;
}

/* the result of a script run in a context of its own, which it keeps: its kind and its text */
static bool result_of(dgx_tcl_t *tcl, const char *text, uint8_t kind, const char *want)
{
    size_t         size;
    uint8_t       *module = compile(text, &size);
    dgx_tcl_unit_t unit;
    dgxt_ctx_t    *x = NULL;
    dgxt_text_t    t;
    bool ok = module && nkept < 8 && dgx_tcl_load(tcl, module, size, &unit) == DGX_TCL_OK && (x = dgxt_ctx_new(tcl, dgxt_module_of(&unit), 100));
    if (module && nkept < 8) kept_modules[nkept] = module, kept_sizes[nkept++] = size;
    if (ok) {
        x->kept = true;
        dgxt_ctx_add(tcl, x);
        step(tcl, 0);
        ok = x->state == DGXT_CTX_DONE && x->code == DGX_TCL_OK && x->result.kind == kind && dgxt_text_of(&memory, x->result, &t) == DGXT_OK &&
             !strcmp(t.bytes, want);
        if (!ok) fprintf(stderr, "    \"%s\": kind %u, %s\n", text, x->result.kind, dgxt_text_of(&memory, x->result, &t) == DGXT_OK ? t.bytes : "");
        dgxt_ctx_free(x);
    }
    return ok;
}

static void test_text(void)
{
    static const dgx_tcl_command_t cmds_text[] = {
        {.name = "ctext",   .fn = text_const,   .sig = 1},
        {.name = "copied",  .fn = text_copy,    .sig = 2},
        {.name = "unended", .fn = text_unended, .sig = 3},
    };
    const dgx_tcl_commands_t texts = {.commands = cmds_text, .count = 3};
    dgx_tcl_t                tcl;
    CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &texts, NULL) == DGX_TCL_OK);
    /* by names known only when they run, as the compiler has no descriptions of them */
    CHECK(result_of(&tcl, "[string cat c text]", DGXT_CTEXT, "a constant text"));
    CHECK(result_of(&tcl, "[string cat cop ied]", DGXT_STR, "a copied text, made on the stack"));
    CHECK(result_of(&tcl, "[string cat un ended]", DGXT_STR, "ab"));
    /* errorf by its own format; an error with constant text */
    CHECK(result_of(&tcl, "catch {fail 7 x} m; set m", DGXT_STR, "7 7 7 [x] 1.5 \320\226 %"));
    CHECK(result_of(&tcl, "catch {unstash} m; set m", DGXT_CTEXT, "nothing stashed"));
    done(&tcl);
    free_kept();
    CHECK(memory.used == 0 && nerrors == 0);
}

/* ---- Bytes -------------------------------------------------------------- */

/* the memory the interpreter holds after a script has run, and the most it held while it ran, past what it held before */
static void held_by(const char *text, size_t *held, size_t *peak)
{
    dgx_tcl_t tcl;
    uint8_t  *module;
    size_t    size;
    CHECK(setup(&tcl, &memory));
    size_t before = memory.used;
    memory.peak   = before;
    CHECK(run(&tcl, text, &module, &size) && step(&tcl, 0) == -1);
    *held = memory.used - before;
    *peak = memory.peak - before;
    done(&tcl);
    dgxt_free(&cmem, module, size);
    CHECK(memory.used == 0 && nerrors == 0);
}

/*
 * A value of 1000 bytes takes about 1000 bytes: binary format, dgx_tcl_return_bytes() and append make one so, the
 * bytes from 0x80 on as well, and string length, index, range, equal and puts read it without making its text. Each
 * script keeps its value in a global variable, and is measured against one that keeps the empty string there.
 */
static void test_bytes_memory(void)
{
    static const char *const scripts[] = {
        "set ::b [binary format a1000 x]\n",
        "set ::b [binary format H* [string repeat ff 1000]]\n",
        "set ::b [bytes xor [binary format x1000] 255]\n",
        "set ::b {}\nfor {set i 0} {$i < 1000} {incr i} {append ::b [binary format c $i]}\n",
        "set ::b [bytes xor [binary format x1000] 255]\nstring length $::b\nstring index $::b 7\nstring range $::b 2 3\n"
        "string equal $::b $::b\nputs $::b\n",
    };
    size_t none, none_peak;
    held_by("set ::b {}\n", &none, &none_peak);
    for (size_t i = 0; i < sizeof scripts / sizeof scripts[0]; i++) {
        size_t held, peak;
        held_by(scripts[i], &held, &peak);
        /* the bytes and their header; appends leave room to grow, at most as much again, and the loop has a variable */
        size_t most = i == 3 ? 2 * 1000 + 320 : 1000 + 64;
        if (held - none < 1000 || held - none > most) fprintf(stderr, "    bytes %zu: %zu bytes held for 1000\n", i, held - none);
        CHECK(held - none >= 1000 && held - none <= most);
        /* binary format makes its result alone; xor has its word and its result, and the commands on strings make no text */
        if (i == 0) CHECK(peak - none_peak >= 1000 && peak - none_peak <= 1000 + 64);
        if (i == 4) CHECK(peak - none_peak <= 2 * 1000 + 512);
    }
    /* the text is made when the bytes are read as text, two bytes for each from 0x80 on, and kept */
    size_t plain, plain_peak, texted, texted_peak;
    held_by("set ::b [binary format H* [string repeat ff 1000]]\n", &plain, &plain_peak);
    held_by("set ::b [binary format H* [string repeat ff 1000]]\nstring toupper $::b\n", &texted, &texted_peak);
    CHECK(texted - plain >= 2000 && texted - plain <= 2000 + 64);
}

/* a variable a command was given, used by a later command without being kept */
static dgx_tcl_var_t grabbed;

static dgx_tcl_status_t grab_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    grabbed = dgx_tcl_word_var(call, &w[0]);
    return dgx_tcl_var_set_str(call->tcl, grabbed, DGX_TCL_LIT("set"));
}

static dgx_tcl_status_t use_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    dgx_tcl_value_t v;
    (void)w;
    if (dgx_tcl_var_get(call->tcl, grabbed, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_value(call, v);
}

static void test_var_scope(void)
{
    static const dgx_tcl_word_t name[] = {
        {.name = "name", .kind = DGX_TCL_VAR}
    };
    static const dgx_tcl_command_t vars[] = {
        {.name = "grab", .words = name, .fn = grab_fn, .sig = 1, .nwords = 1},
        {.name = "use", .fn = use_fn, .sig = 2},
    };
    const dgx_tcl_commands_t set = {.commands = vars, .count = 2};
    dgx_tcl_t                tcl;
    CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &set, NULL) == DGX_TCL_OK);
    /* the command it was given to writes it; any other command, where it was called or elsewhere, is refused */
    CHECK(result_of(&tcl, "proc q {} {[string cat us e]}; proc p {} {[string cat gr ab] v; list $v [catch {[string cat us e]} m] [catch q m] $m}; p",
                    DGXT_LIST, "set 1 1 {a variable given to another command cannot be used here unless it is kept}"));
    done(&tcl);
    free_kept();
    CHECK(memory.used == 0 && nerrors == 0);
}

/* a list or a dict read from a word: the call holds it only when it was made from the text of the word */
static dgx_tcl_status_t read_twice(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    dgx_tcl_list_t l;
    for (int i = 0; i < 2; i++) {
        if (dgx_tcl_value_list(call, w[0], &l) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (dgx_tcl_list_count(l) != 2 || !dgx_tcl_dict_exists(call, w[1], "k")) return dgx_tcl_error(call, DGX_TCL_LIT("misread"));
    }
    return dgx_tcl_return_int(call, call->held.kind == DGXT_NONE ? 0 : (int32_t)dgx_tcl_list_count((dgx_tcl_list_t){.value = call->held}));
}

static void test_made_held(void)
{
    static const dgx_tcl_word_t words[] = {
        {.name = "l", .kind = DGX_TCL_VALUE},
        {.name = "d", .kind = DGX_TCL_VALUE}
    };
    static const dgx_tcl_command_t reads[] = {
        {.name = "twice", .words = words, .fn = read_twice, .sig = 1, .nwords = 2}
    };
    const dgx_tcl_commands_t set = {.commands = reads, .count = 1};
    dgx_tcl_t                tcl;
    CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &set, NULL) == DGX_TCL_OK);
    CHECK(result_of(&tcl, "set l [list a b]; set d [dict create k 1]; [string cat tw ice] $l $d", DGXT_INT, "0"));
    CHECK(result_of(&tcl, "set l [list a b]; [string cat tw ice] $l [string cat \"k \" 1]", DGXT_INT, "2"));
    CHECK(result_of(&tcl, "set d [dict create k 1]; [string cat tw ice] [string cat \"a \" b] $d", DGXT_INT, "2"));
    done(&tcl);
    free_kept();
    CHECK(memory.used == 0 && nerrors == 0);
}

/* a boolean read from a value */
static dgx_tcl_status_t read_truth(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    bool b;
    if (dgx_tcl_value_bool(call, w[0], &b) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_bool(call, b);
}

/* the first element of a list as a float, the second as a boolean */
static dgx_tcl_status_t read_items(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    dgx_tcl_list_t l;
    float          f;
    bool           b;
    if (dgx_tcl_value_list(call, w[0], &l) != DGX_TCL_OK || dgx_tcl_list_float(call, l, 0, &f) != DGX_TCL_OK ||
        dgx_tcl_list_bool(call, l, 1, &b) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    if (dgx_tcl_append_float(call, f) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, b);
}

/* the integer of key k of a dictionary */
static dgx_tcl_status_t read_key(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    int32_t i;
    if (dgx_tcl_dict_int(call, w[0], "k", &i) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, i);
}

/* whether a value has the key k, asked after a result is set: a value that is no dictionary has none, and leaves the result */
static dgx_tcl_status_t has_key(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    if (dgx_tcl_return_str(call, DGX_TCL_LIT("no k")) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_dict_exists(call, w[0], "k")) return dgx_tcl_return_str(call, DGX_TCL_LIT("k"));
    return DGX_TCL_OK;
}

/* an element appended to a result set as a text that is no list */
static dgx_tcl_status_t append_to_text(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    (void)w;
    if (dgx_tcl_return_str(call, DGX_TCL_LIT("a {b")) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, 1);
}

/* a float written to the variable it is given */
static dgx_tcl_status_t write_float(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    return dgx_tcl_var_set_float(call->tcl, dgx_tcl_word_var(call, &w[0]), 2.5f);
}

/*
 * A command that tries each reader on its word after it has set a result, and builds on that result: a mark for each
 * read that fails, never its message
 */
static dgx_tcl_status_t try_reads(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    int32_t         i, n;
    float           f;
    bool            b;
    dgx_tcl_list_t  l;
    dgx_tcl_value_t k;
    void           *t;
    if (dgx_tcl_return_str(call, DGX_TCL_LIT("got")) != DGX_TCL_OK) return DGX_TCL_ERROR;
    bool ri = dgx_tcl_value_int(call, w[0], &i) == DGX_TCL_OK, rf = dgx_tcl_value_float(call, w[0], &f) == DGX_TCL_OK;
    bool rb = dgx_tcl_value_bool(call, w[0], &b) == DGX_TCL_OK, rl = dgx_tcl_value_list(call, w[0], &l) == DGX_TCL_OK;
    bool rk = dgx_tcl_dict_get(call, w[0], "k", &k) == DGX_TCL_OK, rt = dgx_tcl_value_ref(call, w[0], &tcmd_thing_type, &t) == DGX_TCL_OK;
    bool rv = dgx_tcl_var_int(call->tcl, dgx_tcl_word_var(call, &w[1]), &n) == DGX_TCL_OK;
    if ((ri ? dgx_tcl_append_int(call, i) : dgx_tcl_append_str(call, DGX_TCL_LIT("-"))) != DGX_TCL_OK ||
        (rf ? dgx_tcl_append_float(call, f) : dgx_tcl_append_str(call, DGX_TCL_LIT("-"))) != DGX_TCL_OK ||
        (rb ? dgx_tcl_append_int(call, b) : dgx_tcl_append_str(call, DGX_TCL_LIT("-"))) != DGX_TCL_OK ||
        (rl ? dgx_tcl_append_int(call, (int32_t)dgx_tcl_list_count(l)) : dgx_tcl_append_str(call, DGX_TCL_LIT("-"))) != DGX_TCL_OK ||
        (rk ? dgx_tcl_append_value(call, k) : dgx_tcl_append_str(call, DGX_TCL_LIT("-"))) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, rt ? "ref" : "-", rt ? 3 : 1) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    return dgx_tcl_append_str(call, rv ? "var" : "-", rv ? 3 : 1);
}

/* a read of an integer that fails: what the command does then, by its second word */
static dgx_tcl_status_t after_read(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    int32_t i, how;
    if (dgx_tcl_value_int(call, w[0], &i) == DGX_TCL_OK) return dgx_tcl_return_int(call, i);
    if (dgx_tcl_value_int(call, w[1], &how) != DGX_TCL_OK) return DGX_TCL_ERROR;
    switch (how) {
    case 0: return DGX_TCL_OK;                                         /* goes on with nothing set: the empty result */
    case 1: return DGX_TCL_ERROR;                                      /* gives the error of the read on */
    case 2: return dgx_tcl_error(call, DGX_TCL_LIT("not a number"));  /* an error of its own, with no code */
    case 3: dgx_tcl_return_str(call, DGX_TCL_LIT("x")); return DGX_TCL_ERROR; /* sets a result, then fails: its result */
    default: return dgx_tcl_return_str(call, DGX_TCL_LIT("text"));    /* a result of its own */
    }
}

/* the reads of a value leave the result as it was; the message of one that failed is the command's only when it returns the error */
static void test_reads_leave_result(void)
{
    static const dgx_tcl_word_t value[] = {
        {.name = "v",    .kind = DGX_TCL_VALUE},
        {.name = "name", .kind = DGX_TCL_VAR  }
    };
    static const dgx_tcl_word_t two[] = {
        {.name = "v",   .kind = DGX_TCL_VALUE},
        {.name = "how", .kind = DGX_TCL_VALUE}
    };
    static const dgx_tcl_command_t reads[] = {
        {.name = "readthen", .words = two,   .fn = after_read, .sig = 1, .nwords = 2},
        {.name = "tryall",   .words = value, .fn = try_reads,  .sig = 2, .nwords = 2},
    };
    const dgx_tcl_commands_t set = {.commands = reads, .count = 2};
    dgx_tcl_t                tcl;
    CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &set, NULL) == DGX_TCL_OK);
    CHECK(result_of(&tcl, "set n 3; list [[string cat try all] 5 n] [[string cat try all] 5.5 n] [[string cat try all] {k 2} nothing]", DGXT_LIST,
                    "{got 5 5.0 1 1 - - var} {got - 5.5 1 1 - - var} {got - - - 2 2 - -}"));
    CHECK(result_of(&tcl, "list [[string cat read then] 7 0] [[string cat read then] x 0] [[string cat read then] x 4]", DGXT_LIST, "7 {} text"));
    CHECK(result_of(&tcl,
                    "list [catch {[string cat read then] x 1} m o] $m [dict get $o -errorcode] [catch {[string cat read then] x 2} m o] $m "
                    "[dict get $o -errorcode] [catch {[string cat read then] x 3} m o] $m [dict get $o -errorcode]",
                    DGXT_LIST,
                    "1 {expected integer but got \"x\"} {TCL VALUE INTEGER} 1 {not a number} NONE 1 x NONE"));
    /* a read that failed in a command that went on leaves no code for the next error */
    CHECK(result_of(&tcl, "[string cat read then] x 0; list [catch {[string cat read then] x 2} m o] [dict get $o -errorcode]", DGXT_LIST, "1 NONE"));
    done(&tcl);
    free_kept();
    CHECK(memory.used == 0 && nerrors == 0);
}

/* values read as booleans, lists, floats and dictionaries, and the errors of those that do not read so */
static void test_reads(void)
{
    static const dgx_tcl_word_t value[] = {
        {.name = "v", .kind = DGX_TCL_VALUE}
    };
    static const dgx_tcl_word_t name[] = {
        {.name = "name", .kind = DGX_TCL_VAR}
    };
    static const dgx_tcl_command_t reads[] = {
        {.name = "truth", .words = value, .fn = read_truth, .sig = 1, .nwords = 1},
        {.name = "items", .words = value, .fn = read_items, .sig = 2, .nwords = 1},
        {.name = "keyint", .words = value, .fn = read_key, .sig = 3, .nwords = 1},
        {.name = "haskey", .words = value, .fn = has_key, .sig = 4, .nwords = 1},
        {.name = "totext", .fn = append_to_text, .sig = 5},
        {.name = "setf", .words = name, .fn = write_float, .sig = 6, .nwords = 1},
    };
    const dgx_tcl_commands_t set = {.commands = reads, .count = 6};
    dgx_tcl_t                tcl;
    CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &set, NULL) == DGX_TCL_OK);
    /* by names known only when they run, as the compiler has no descriptions of them */
    CHECK(result_of(&tcl, "list [[string cat tru th] yes] [[string cat tru th] 0] [catch {[string cat tru th] maybe} m] $m", DGXT_LIST,
                    "1 0 1 {expected boolean value but got \"maybe\"}"));
    CHECK(result_of(&tcl,
                    "list [[string cat ite ms] {2.5 no}] [catch {[string cat ite ms] {x no}} m] $m [catch {[string cat ite ms] {1 x}} n] $n "
                    "[catch {[string cat ite ms] \"a \\{\"} o] $o",
                    DGXT_LIST,
                    "{2.5 0} 1 {expected floating-point number but got \"x\"} 1 {expected boolean value but got \"x\"} 1 {unmatched open brace in "
                    "list}"));
    CHECK(result_of(&tcl, "list [[string cat key int] {j 1 k 7}] [catch {[string cat key int] {k x}} m] $m [catch {[string cat key int] {j 1}} n] $n",
                    DGXT_LIST, "7 1 {expected integer but got \"x\"} 1 {key \"k\" not known in dictionary}"));
    CHECK(result_of(&tcl, "list [[string cat has key] {k 1}] [[string cat has key] {a b c}]", DGXT_LIST, "k {no k}"));
    CHECK(result_of(&tcl, "catch {[string cat to text]} m; set m", DGXT_STR, "unmatched open brace in list"));
    CHECK(result_of(&tcl, "[string cat se tf] x; set x", DGXT_FLOAT, "2.5"));
    done(&tcl);
    free_kept();
    CHECK(memory.used == 0 && nerrors == 0);
}

/* a float that is not a number, as C may give one: no word of the kind float takes it, nor dgx_tcl_value_float() */
static dgx_tcl_status_t give_nan(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    (void)w;
    return dgx_tcl_return_float(call, NAN);
}

static dgx_tcl_status_t read_float(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    float f;
    if (dgx_tcl_value_float(call, w[0], &f) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_float(call, f);
}

static void test_nan(void)
{
    static const dgx_tcl_word_t word[] = {
        {.name = "x", .kind = DGX_TCL_VALUE}
    };
    static const dgx_tcl_command_t cmds[] = {
        {.name = "nan", .fn = give_nan, .sig = 1},
        {.name = "readf", .words = word, .fn = read_float, .sig = 2, .nwords = 1}
    };
    const dgx_tcl_commands_t set = {.commands = cmds, .count = 2};
    dgx_tcl_t                tcl;
    CHECK(setup(&tcl, &memory) && dgx_tcl_add_commands(&tcl, &set, NULL) == DGX_TCL_OK);
    CHECK(result_of(&tcl, "catch {[string cat rea df] [[string cat na n]]} m; set m", DGXT_STR, "floating point value is Not a Number"));
    CHECK(result_of(&tcl, "catch {scale [[string cat na n]]} m; set m", DGXT_STR, "floating point value is Not a Number"));
    CHECK(result_of(&tcl, "catch {[string cat sc ale] [[string cat na n]]} m; set m", DGXT_STR, "floating point value is Not a Number"));
    CHECK(result_of(&tcl, "[string cat rea df] 1.5", DGXT_FLOAT, "1.5"));
    done(&tcl);
    free_kept();
    CHECK(memory.used == 0 && nerrors == 0);
}

/* the calls of commands in C in a listing: the words laid out, or told apart when the executor lays them out */
static void put_buf(void *arg, const char *text, size_t len)
{
    bput(arg, text, len);
}

static void test_listing(void)
{
    size_t      size;
    uint8_t    *module = compile("pins get $p\nlabel -bold hi\nset s {-pad 2}\nlabel x -options {*}$s\npins wait 0 any\nscale $x\n", &size);
    dgxt_unit_t u;
    buf_t       text = {0};
    CHECK(module && dgxt_unit_open(&cmem, &u, module, size, NULL));
    dgxt_unit_listing(&u, put_buf, &text);
    /* the calls whose result is not used let it go, but the last, whose result is that of the script */
    CHECK(text.s && strstr(text.s, "invoke.c8.v    \"pins get\" 1\n") && strstr(text.s, "invoke.c.x     \"label\" 2 3 p\n") &&
          strstr(text.s, "invoke.c.x     \"label\" 2 p O\n"));
    /* numbers written as they are, and those left out, that end a call: all of them, and after a word on the stack */
    CHECK(strstr(text.s, "invoke.c.k8.v  \"pins wait\" 0 (0 2 -1)\n") && strstr(text.s, "invoke.c.k8    \"scale\" 1 (2.0)\n"));
    free(text.s);
    dgxt_free(&cmem, module, size);
    /* a name numbered from 256 on is called by the forms with the number in two bytes, which run the same */
    buf_t many = {0};
    for (int i = 0; i < 300; i++) {
        char line[32];
        snprintf(line, sizeof line, "set ::g%d %d\n", i, i);
        bput(&many, line, strlen(line));
    }
    bput(&many, "set n [pins get $::g7]\nscale 2.5\nset n\n", 39);
    module = compile(many.s, &size);
    text   = (buf_t){0};
    CHECK(module && dgxt_unit_open(&cmem, &u, module, size, NULL));
    dgxt_unit_listing(&u, put_buf, &text);
    CHECK(text.s && strstr(text.s, "invoke.c       \"pins get\" 1\n") && strstr(text.s, "invoke.c.k.v   \"scale\" 0 (2.5 2.0)\n"));
    free(text.s);
    dgxt_free(&cmem, module, size);
    /* and they give what the short forms give */
    static const char tail[] = "puts \"[pins get $::g7] [scale 2.5]\"\n";
    dgx_tcl_t         tcl;
    char             *said_short = NULL;
    for (int longer = 0; longer < 2; longer++) {
        buf_t script = {0};
        if (longer) bput(&script, many.s, many.n);
        bput(&script, "set ::g7 7\n", 11);
        bput(&script, tail, strlen(tail));
        CHECK(setup(&tcl, &memory) && run(&tcl, script.s, &module, &size));
        CHECK(step(&tcl, 0) == -1 && out.s && out.n);
        if (!longer) said_short = strdup(out.s);
        else CHECK(said_short && said(said_short));
        out.n = 0;
        if (out.s) out.s[0] = 0;
        done(&tcl);
        dgxt_free(&cmem, module, size);
        free(script.s);
    }
    free(said_short);
    CHECK(memory.used == 0 && nerrors == 0);
    free(many.s);
}

/* the first instruction op of block 0 of a module, NULL when there is none */
static uint8_t *find_insn(uint8_t *module, size_t size, uint8_t op, uint32_t nth)
{
    dgxt_unit_t u;
    dgxt_insn_t in;
    if (!dgxt_unit_open(&cmem, &u, module, size, NULL)) return NULL;
    uint8_t *code = module + u.blocks[0].code;
    for (uint32_t pc = 0; pc < u.blocks[0].size && dgxt_insn_decode(code, u.blocks[0].size, pc, &in); pc += in.len)
        if (in.op == op && !nth--) return code + pc;
    return NULL;
}

/* the first INVOKE_C_K of block 0 of a module, in its form with the name in a byte, which the few names of a test have */
static uint8_t *find_c_k(uint8_t *module, size_t size)
{
    return find_insn(module, size, DGXT_I_INVOKE_C_K8, 0);
}

/* the cells of the first INVOKE_C_K of block 0 of a module, NULL when there is none */
static dgxt_ucell_t *find_cells(uint8_t *module, size_t size, uint32_t *count)
{
    dgxt_unit_t u;
    uint8_t    *at = find_c_k(module, size);
    if (!at || !dgxt_unit_open(&cmem, &u, module, size, NULL)) return NULL;
    uint32_t *cells = (uint32_t *)(void *)(module + DGXT_CONST_OFFSET(u.consts[at[3] | at[4] << 8]));
    *count          = *cells;
    return (dgxt_ucell_t *)(void *)(cells + 1);
}

/* a module spoiled one way, loaded: whether it is refused with the reason given */
static bool refused_as(const char *script, void (*spoil)(uint8_t *module, size_t size), const char *why)
{
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    size_t         size;
    uint8_t       *module = compile(script, &size);
    if (!module) return false;
    spoil(module, size);
    bool ok = setup(&tcl, &memory) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_ERROR && strstr(errors.s, why);
    done(&tcl);
    dgxt_free(&cmem, module, size);
    return ok && memory.used == 0;
}

static void spoil_count(uint8_t *module, size_t size)
{
    uint8_t *at = find_insn(module, size, DGXT_I_INVOKE_C8, 0);
    if (!at) at = find_c_k(module, size);
    if (at) at[2]--;
}

static void spoil_enum(uint8_t *module, size_t size)
{
    uint32_t      n;
    dgxt_ucell_t *c = find_cells(module, size, &n);
    if (c) c[n - 1].bits = 4;
}

static void spoil_bool(uint8_t *module, size_t size)
{
    uint32_t      n;
    dgxt_ucell_t *c = find_cells(module, size, &n);
    if (c) c[n - 1].bits = 2;
}

static void spoil_kind(uint8_t *module, size_t size)
{
    uint32_t      n;
    dgxt_ucell_t *c = find_cells(module, size, &n);
    if (c) c[0].kind = DGXT_CELL_FLOAT;
}

static void spoil_nan(uint8_t *module, size_t size)
{
    uint32_t      n;
    dgxt_ucell_t *c = find_cells(module, size, &n);
    if (c) c[0].bits = 0x7fc00000u;
}

static void spoil_reserved(uint8_t *module, size_t size)
{
    uint32_t      n;
    dgxt_ucell_t *c = find_cells(module, size, &n);
    if (c) c[0].reserved16 = 1;
}

/* the stack of block 0 one value less than its calls need */
static void spoil_stack(uint8_t *module, size_t size)
{
    dgxt_unit_t u;
    if (dgxt_unit_open(&cmem, &u, module, size, NULL)) ((dgxt_block_t *)(void *)(uintptr_t)u.blocks)[0].stack--;
}

/* a constant of cells pushed */
static void spoil_push(uint8_t *module, size_t size)
{
    uint8_t *at = find_c_k(module, size), *push = find_insn(module, size, DGXT_I_PUSH_CONST, 0);
    if (at && push) memcpy(push + 1, at + 3, 2);
}

/*
 * A module spoiled where its check sees it is refused when it is loaded: the count of words of a call and the cells
 * of numbers, against the description; the stack the calls need; a constant of cells pushed. One spoiled where it
 * does not, the number of a word of an enum on the stack, gives an error when it runs.
 */
static void test_spoiled(void)
{
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    size_t         size;
    uint8_t       *module = compile("set p 0\nset t 5\npins wait $p rising -timeout $t\n", &size), *at = NULL;
    CHECK(refused_as("pins set $p $v\n", spoil_count, "module refused: bad count (block 0, address "));
    CHECK(refused_as("pins set 1 0\n", spoil_count, "module refused: bad count (block 0, address 0)"));
    CHECK(refused_as("pins set $p 0\n", spoil_count, "module refused: bad count (block 0, address "));
    CHECK(refused_as("pins mode 1 output\n", spoil_enum, "module refused: bad cells (block 0, address 0)"));
    CHECK(refused_as("pins set 1 1\n", spoil_bool, "module refused: bad cells (block 0, address 0)"));
    CHECK(refused_as("pins set 1 1\n", spoil_kind, "module refused: bad cells (block 0, address 0)"));
    CHECK(refused_as("scale 1.5\n", spoil_nan, "module refused: bad cells"));
    CHECK(refused_as("scale 1.5\n", spoil_reserved, "module refused: bad cells"));
    CHECK(refused_as("pins set $p $v\n", spoil_stack, "module refused: stack deeper than declared (block 0, address "));
    CHECK(refused_as("pins set 1 1\n", spoil_stack, "module refused: stack deeper than declared (block 0, address 0)"));
    CHECK(refused_as("set x {a b}\npins set 1 1\n", spoil_push, "module refused: constant out of range (block 0, address 0)"));
    CHECK(module && (at = find_insn(module, size, DGXT_I_PUSH_INT, 2)) && at[1] == TCMD_EDGE_RISING);
    if (at) at[1] = 9;
    CHECK(setup(&tcl, &memory));
    CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    CHECK(step(&tcl, 0) == -1 && strstr(errors.s, "invoke.c: a word of an enum is spoiled\n"));
    done(&tcl);
    CHECK(memory.used == 0 && nerrors == 1);
    dgxt_free(&cmem, module, size);
}

/*
 * stacks of every small size: a body, an expression and a command run or end with the error of a stack too small;
 * a command of numbers alone that waits keeps them on the stack meanwhile
 */
static void test_small_stacks(void)
{
    size_t   size;
    uint8_t *module = compile("proc p {a} {repeat 2 {set b [dbl {$a + 1}]}; snooze 1; label $b -pad 1}\nputs [p 1]\n", &size);
    CHECK(module);
    bool ran = false;
    for (uint32_t cells = 1; cells < 40; cells++) {
        dgx_tcl_t      tcl;
        dgx_tcl_unit_t unit;
        CHECK(setup(&tcl, &memory) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, cells) == DGX_TCL_OK);
        step(&tcl, 0);
        step(&tcl, 1);
        if (nerrors) CHECK(strstr(errors.s, "too many nested evaluations (infinite loop?)"));
        else ran = ran || said("{2 4.0} 1 white 0\n");
        done(&tcl);
        CHECK(memory.used == 0);
    }
    CHECK(ran);
    dgxt_free(&cmem, module, size);
}

/* a body that has no room on the stack, asked for again on each entry: each entry is a step, and dgx_tcl_step() returns */
static void test_no_room_again(void)
{
    size_t   size;
    uint8_t *module = compile("retry {error x}\n", &size);
    bool     looped = false;
    CHECK(module);
    for (uint32_t cells = 4; cells < 24; cells++) {
        dgx_tcl_t      tcl;
        dgx_tcl_unit_t unit;
        CHECK(setup(&tcl, &memory) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK);
        if (dgx_tcl_start(&tcl, &unit, cells) == DGX_TCL_OK) {
            int32_t wait = dgx_tcl_step(&tcl, 0, 10);
            CHECK(!strstr(errors.s, "gave up"));
            looped = looped || wait == 0;
        }
        done(&tcl);
        CHECK(memory.used == 0);
    }
    CHECK(looped);
    dgxt_free(&cmem, module, size);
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

/* memory that runs out at allocation number fail_at and stays out: every allocation from it on fails */
static void *spent_alloc(void *arg, size_t size)
{
    faulty_t *f = arg;
    if (++f->count >= f->fail_at) {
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

/* a run of the commands of every kind, with memory failing at each allocation in turn: nothing breaks, every byte comes back */
static void test_oom(void)
{
    const char *text = "set g 1\n"
                       "watch g\n"
                       "proc h {v} {puts h$v; bump}\n"
                       "pins on 2 any h\n"
                       "proc p {a} {repeat 2 {set b [dbl {$a + 1}]; snooze 5}; return [label $b -pad 3 -bold]}\n"
                       "puts [p 1]\n"
                       "stash [list a b]\n"
                       "set s {-color red}\n"
                       "puts [label x -options {*}$s]\n"
                       "puts [collect 1 2 {*}[list 3 4]]\n"
                       "puts [catch {set m sid; pins mode 1 $m} e]$e\n"
                       "defer 5 [list pins set 2 1]\n"
                       "puts [pins wait 2 rising -timeout 50]\n"
                       "pins set 2 0\n"
                       "puts [unstash]$g\n"
                       "pins wait 3 any\n";
    size_t      size;
    uint8_t    *module = compile(text, &size);
    size_t      n      = 1;
    for (; module; n++) {
        faulty_t         f = {0, n, false};
        dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_t        tcl;
        dgx_tcl_unit_t   unit;
        if (setup(&tcl, &m) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK)
            for (uint32_t t = 0; t < 200; t += 5)
                step(&tcl, t);
        done(&tcl);
        if (m.used) {
            fprintf(stderr, "allocation %zu fails: %zu bytes not given back\n", n, m.used);
            CHECK(m.used == 0);
            break;
        }
        if (!f.failed) {
            /* the whole run, with no failure: what it says */
            CHECK(said("{2 4.0} 3 white 1\nx 0 red 0\n1 2 3 4\n1bad mode \"sid\": must be input, output, pullup, or opendrain\n1\na b1\nh1\nh0\n"));
            CHECK(state.cancelled == 1);
            break;
        }
    }
    /* with small pieces cut from pages, the program is asked for memory fewer times */
    CHECK(n > (DGXT_PAGES ? 20 : 50));
    dgxt_free(&cmem, module, size);
}

/* a set of commands out of the order of their names, added while memory fails at each allocation in turn: every byte comes back */
static void test_oom_add(void)
{
    static const dgx_tcl_command_t unsorted[] = {
        {.name = "zz", .fn = extra_flip, .sig = 1},
        {.name = "aa", .fn = extra_flip, .sig = 2},
    };
    const dgx_tcl_commands_t set = {.commands = unsorted, .count = 2};
    for (size_t n = 1; n < 8; n++) {
        faulty_t               f      = {0, n, false};
        dgx_tcl_memory_t       m      = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        const dgx_tcl_config_t config = {.memory = &m, .error = put_error};
        dgx_tcl_t              tcl;
        reset();
        dgx_tcl_init(&tcl, &config);
        /* a piece the pages cannot give is taken on its own, so a failure may not stop the set */
        dgx_tcl_status_t st = dgx_tcl_add_commands(&tcl, &set, NULL);
        CHECK(st == DGX_TCL_OK || (f.failed && strstr(errors.s, "commands not added: out of memory")));
        dgx_tcl_deinit(&tcl);
        CHECK(m.used == 0);
        if (!f.failed) break;
    }
}

/*
 * Memory that runs out at each allocation in turn and stays out: a run
 * that meets it ends with out of memory, where a piece taken again in a
 * smaller size, or a message written in place of the chain of an error,
 * finds no memory either. Nothing breaks, every byte comes back.
 */
static void test_oom_stays(void)
{
    const char *text = "set g [string repeat a 2]\n"
                       "puts [label x -pad 2]\n"
                       "puts [peek g]\n"
                       "puts [string map {a b} abc]\n"
                       "puts [catch {try {error a} finally {error b}} m]$m\n"
                       "proc p {} {global g; error [list x [peek g]]}\n"
                       "puts [catch {eval [list p]} m]$m\n";
    size_t      size;
    uint8_t    *module = compile(text, &size);
    size_t      n      = 1;
    for (; module; n++) {
        faulty_t         f = {0, n, false};
        dgx_tcl_memory_t m = {.alloc = spent_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_t        tcl;
        dgx_tcl_unit_t   unit;
        if (setup(&tcl, &m) && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK) step(&tcl, 0);
        done(&tcl);
        if (m.used) {
            fprintf(stderr, "allocation %zu and those after it fail: %zu bytes not given back\n", n, m.used);
            CHECK(m.used == 0);
            break;
        }
        if (!f.failed) {
            CHECK(said("x 2 white 0\naa\nbbc\n1b\n1x aa\n") && nerrors == 0);
            break;
        }
        /* a run that met the failure says so, or ends early */
        if (nerrors && !strstr(errors.s, "out of memory")) {
            fprintf(stderr, "allocation %zu and those after it fail: errors \"%s\"\n", n, errors.s);
            CHECK(strstr(errors.s, "out of memory"));
            break;
        }
    }
    CHECK(n > (DGXT_PAGES ? 10 : 30));
    dgxt_free(&cmem, module, size);
}

/*
 * Files of descriptions read with memory failing at each allocation in
 * turn: the set of the tests, and constants whose words or nodes outgrow
 * the room the reader has at first. Each reads as it does without the
 * failure, or is refused for want of memory; every byte comes back.
 */
static void test_oom_descriptions(void)
{
    static char text[16384];
    FILE       *file = fopen("cmds.tcmd", "rb");
    size_t      len  = file ? fread(text, 1, sizeof text, file) : 0;
    if (file) fclose(file);
    CHECK(len > 0);
    const char *const texts[] = {
        text,
        "const A [expr {1} w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w]\n",
        "const A [expr {1}; string cat w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w w]\n",
        "const A [expr {1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1}]\n",
    };
    for (size_t k = 0; k < sizeof texts / sizeof texts[0]; k++) {
        size_t               n = k ? strlen(texts[k]) : len;
        dgxt_tcmd_t          set;
        dgxt_compile_error_t want, err;
        dgxt_tcmd_init(&set, &cmem);
        bool reads = dgxt_tcmd_read(&set, "a.tcmd", texts[k], n, &want);
        dgxt_tcmd_free(&set);
        for (size_t at = 1;; at++) {
            faulty_t         f = {0, at, false};
            dgx_tcl_memory_t m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
            dgxt_tcmd_init(&set, &m);
            bool read = dgxt_tcmd_read(&set, "a.tcmd", texts[k], n, &err);
            dgxt_tcmd_free(&set);
            CHECK(m.used == 0);
            bool same = read == reads && (read || !strcmp(err.text, want.text));
            if (!f.failed) {
                CHECK(same);
                break;
            }
            if (!same && (read || strcmp(err.text, "out of memory"))) {
                fprintf(stderr, "text %zu, allocation %zu fails: %s\n", k, at, read ? "read" : err.text);
                CHECK(false);
                break;
            }
        }
    }
    CHECK(cmem.used == cmds_bytes);
}

/* an error text cut to fit its room ends with "..." after its last whole word, as on a chip, where the room is short */
static void test_error_cut(void)
{
    static const char *const subs[] = {"arc", "batch", "circle", "clip", "copy", "destroy", "ellipse", "fill", "flush", "get"};
    char                     out[64];
    size_t                   n = dgxt_cdesc_sub_error(subs, 10, 0, "arcs", 4, out, sizeof out);
    CHECK(n > sizeof out - 1);
    size_t len = strlen(out);
    CHECK(len <= sizeof out - 1 && len >= 4 && !strcmp(out + len - 3, "...") && out[len - 4] == ' ');
    CHECK(!strncmp(out, "unknown or ambiguous subcommand \"arcs\": must be arc, ", 52));
    /* a text that fits is whole */
    char big[512];
    CHECK(dgxt_cdesc_sub_error(subs, 10, 0, "arcs", 4, big, sizeof big) == strlen(big) && !strstr(big, "...") && strstr(big, ", or get"));
}

int main(void)
{
    read_cmds();
    test_descriptions();
    test_long_lines();
    test_run();
    test_refused();
    test_sets();
    test_cancel();
    test_hold();
    test_text();
    test_bytes_memory();
    test_var_scope();
    test_made_held();
    test_error_cut();
    test_reads();
    test_reads_leave_result();
    test_nan();
    test_listing();
    test_spoiled();
    test_reenter();
    test_bad_codes();
    test_program_var_kept();
    test_small_stacks();
    test_no_room_again();
    test_oom();
    test_oom_add();
    test_oom_stays();
    test_oom_descriptions();
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    free(out.s);
    free(errors.s);
    CHECK_DONE();
}

/*
 * dgx_tclc.c
 *
 *  The compiler of the Tcl interpreter of DGX on a computer: Tcl files into
 *  one module, .dgxt, and a listing of its code; and the C files of a set
 *  of commands in C from its file of descriptions.
 *
 *    dgx_tclc [-c commands.tcmd]... [-m library.dgxt]... [-o module.dgxt] [-l module.lines] [-L] [-g] [-S] [-u used.txt] [-k name]...
 *             [-p procs.txt] [-P phrases.txt] a.tcl b.tcl ...
 *    dgx_tclc -r [-c commands.tcmd]... [-m library.dgxt]... a.tcl b.tcl ...
 *    dgx_tclc -H commands.tcmd [-O old/commands.tcmd]... [-c commands.tcmd]... [-u used.txt]... [-k name]... [-o name]
 *    dgx_tclc -T build.c [-c commands.tcmd [-i function | -n]]... [-u used.txt]... [-k name]...
 *    dgx_tclc -w module.lines [-w module.lines]... [error.txt]
 *
 *  -o writes the module, -S prints the listing; with neither the files are
 *  only checked. -g keeps the text of the files in the module, for the
 *  chain of calls of an error to quote the commands, as Tcl's errorInfo
 *  does. -l leaves the tables of lines out of the module and writes them
 *  to a file of their own: the module is smaller by them, and an error in
 *  it gives the places of its instructions in the module, (procedure
 *  "mean" at 0x1c4), where one with lines gives lines. Such a module keeps
 *  the name of a procedure only when the module may reach it by its name
 *  when it runs: -k names it, the files name it as a value or look for
 *  commands by names they make, or -L says that the module is a library
 *  of others. The others it calls by their
 *  numbers, and an error names one by its number and its file, (procedure
 *  12 of "a.tcl" at 0x1c4), which the tables turn back into its name. -L
 *  keeps every name: for a library, and for a firmware whose scripts the
 *  compiler on the chip may compile later. -c names a file of descriptions of commands in C, whose calls are
 *  laid out and checked by them; it may be given many times. -m names a
 *  module compiled before, a library whose procedures and structs the files
 *  call: the module made keeps the procedures it calls with their
 *  signatures, and is loaded only after the library. It may be given many
 *  times, in the order the modules are loaded; a procedure of a later one
 *  hides one of the same name of an earlier one. Errors are printed as
 *  file:line: text and the exit code is 1.
 *
 *  A variable a procedure or a method reads and nothing in it gives a value
 *  is told of as a warning, file:line: warning: text, with the name most
 *  like it: warn_unset() says when.
 *
 *  -p writes a line for each procedure of the module, in the order of its
 *  table, which is a list of Tcl of three elements: its name, its number
 *  there and the number of its local variables, those of its loops foreach
 *  among them, as dgx_tcl_proc_at() takes the number and a light context
 *  needs a cell for each local. The name is written as Tcl writes an
 *  element of a list, in braces or with backslashes where it needs them, a
 *  newline in it as \n, so the line of each procedure is one.
 *
 *  -P writes the phrases of the module, the words of the kind phrase that
 *  its calls of commands in C have, a line each, a list of Tcl of five
 *  elements, written as those of -p: the number of the phrase, which the
 *  command gets in place of the text; the class whose method or
 *  constructor has the call, the empty string outside of classes; the
 *  text; and the file and the line of the first call that has it. The same
 *  text in two classes is two phrases. A call has the number, not the text.
 *  Then a line for each call that has a phrase, a list of seven elements:
 *  call; its class; its command, with its subcommand in the same element;
 *  the file and the line; a list of the names of its words of the kind
 *  phrase and their numbers; and a list of the names and the values of its
 *  other words that are written as they are, but for those of code.
 *
 *  -r compiles the files as one module, and runs it on this computer
 *  instead of writing it, after the modules of -m: what puts prints goes
 *  to the standard output, so a build may take a table or a header a
 *  script computes. The run lasts until no script is ready and none waits
 *  for a time. An error that no script intercepts, or of compiling, goes to
 *  the standard error with its place, and the exit code is 1. The commands
 *  in C are not in this program: -c gives the constants and the enums of a
 *  description, and a call of a command of it is an error.
 *
 *  -u writes the commands of the core and in C that the module calls, a
 *  line each: core lsort, command gpio set, and command gpio for any
 *  subcommand of gpio; instance label configure for a subcommand of a
 *  class, and instance label for any of them; constructor meter for the
 *  constructor of a class in C; those a callback names, and those the
 *  module looks for by a name made when it runs, are among them. Lines of
 *  one word tell what runs the classes the module has: owner for variables
 *  of a class in the owner or fields it reads, classes for any class,
 *  objects for objects a script makes, of a class of the module or of a
 *  class in C; and below mqtt_client for a class of the module below the
 *  class in C of that name. A call by such a name
 *  is told of as a warning, file:line: warning: text, unless -k names the
 *  commands the module may call so: a build that keeps only the commands
 *  its modules call would leave out one that no module names. A name of -k
 *  that is no command of the core or in C, nor a class, nor a procedure of
 *  the files or of their libraries, nor ALL, nor CORE, is an error. A name
 *  keeps the command of that name with all its subcommands and the class
 *  of that name with all its subcommands; label configure keeps the
 *  subcommand of a command, or of a class, of those names.
 *
 *  -H makes the header and the C file of a file of descriptions: the
 *  prototypes of the functions of the commands and the enums of their words,
 *  the table of the set and the adapters that call the functions, those of
 *  the commands bound to functions of libraries included; for each
 *  structure of the program, the table of its fields and the enum of their
 *  numbers, with a check of the type of each member as the build compiles it;
 *  for each kind of references, its dgx_tcl_type_t; and each constant as a
 *  macro with the value the scripts see. A file of lines const and enum
 *  only makes the header alone, its constants and the members it gives,
 *  read after the files of -c, which declare its enums.
 *  adc.tcmd gives adc_tcl.h and adc_tcl.c in the current folder; -o name
 *  gives name.h and name.c. The files -c names are the other descriptions
 *  of the build: no command is described twice, and a word of a command may
 *  be of an enum of numbers another file describes. The order of the files
 *  is not that of their names on the command line when one needs another.
 *  With -u, here read, the table holds only the commands the files list
 *  and those -k names, so that the linker leaves the functions of the
 *  others out; -k ALL keeps them all. -k CORE keeps every command of the
 *  core and of no set, as a firmware with the compiler on the chip does.
 *
 *  -O names the file of descriptions as it was in an earlier version, once
 *  for each version whose modules the program is to run: the table then
 *  keeps the old description of each command that has changed, with an
 *  adapter that gives its words to the function as it is now. A change
 *  after which a call written before would not mean the same is an error.
 *
 *  -T makes the C file a build that keeps only the commands its modules
 *  call compiles in place of src/tcl/build_all.c (dgx_tcl_build.h): the
 *  functions of the core commands the files of -u list or -k names, and the
 *  list of the sets of -c that dgx_tcl_init() adds, each that has a command
 *  kept: by the function -i names after it, dgx_tcl_status_t
 *  function(dgx_tcl_t *tcl), which adds the set itself; with no ctx when
 *  none is named; not at all after -n, for a set the program adds.
 *
 *  -w reads the text of an error, from a file or the standard input, and
 *  prints it with each place of a module without lines turned into the
 *  line the module with lines would have given, by the files of tables of
 *  lines -l wrote; then each place as file:line: and the text of that line
 *  when its file is there. With modules of several, each place is looked
 *  for in the table of the module whose procedure or file it names.
 *
 *  A file is written only when what it holds changes, so that a build
 *  makes nothing again when nothing changed. An output that is a file read,
 *  by any name, or a folder, is an error.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "dgx_tcl_priv.h"

static void usage(void)
{
    fprintf(stderr,
            "usage: dgx_tclc [-c commands.tcmd]... [-m library.dgxt]... [-o module.dgxt] [-l module.lines] [-L] [-g] [-S] [-u used.txt] [-k name]... "
            "[-p procs.txt] [-P phrases.txt] file.tcl ...\n"
            "       dgx_tclc -r [-c commands.tcmd]... [-m library.dgxt]... file.tcl ...\n"
            "       dgx_tclc -H commands.tcmd [-O old/commands.tcmd]... [-c commands.tcmd]... [-u used.txt]... [-k name]... [-o name]\n"
            "       dgx_tclc -T build.c [-c commands.tcmd [-i function | -n]]... [-u used.txt]... [-k name]...\n"
            "       dgx_tclc -w module.lines [-w module.lines]... [error.txt]\n");
}

/* the whole of a stream in memory, closed when it is not the standard input; NULL with a message when it cannot be read */
static char *read_stream(FILE *f, const char *name, uint32_t *len)
{
    size_t cap = 4096, n = 0;
    char  *text = malloc(cap);
    while (text) {
        n += fread(text + n, 1, cap - n, f);
        if (n < cap) break;
        char *more = cap <= UINT32_MAX / 2 ? realloc(text, cap * 2) : NULL;
        if (!more) {
            free(text);
            text = NULL;
            break;
        }
        text = more;
        cap *= 2;
    }
    bool failed = ferror(f);
    if (f != stdin) fclose(f);
    if (failed) {
        perror(name);
        free(text);
        return NULL;
    }
    if (!text) fprintf(stderr, "%s: too large to read\n", name);
    *len = (uint32_t)n;
    return text;
}

/*
 * The files read, each by its device and number, for no output to replace one: a file named twice, by other names or
 * through a link, is still one. A system whose stat() gives no number of a file, as that of MinGW, keeps none.
 */
typedef struct
{
    dev_t dev;
    ino_t ino;
} file_id_t;

static file_id_t *inputs;
static uint32_t   ninputs, inputs_cap;

static void input_add(FILE *f)
{
    struct stat st;
    if (fstat(fileno(f), &st) || !st.st_ino) return;
    if (ninputs == inputs_cap) {
        inputs_cap         = inputs_cap ? inputs_cap * 2 : 16;
        file_id_t *larger = realloc(inputs, inputs_cap * sizeof *larger);
        if (!larger) abort();
        inputs = larger;
    }
    inputs[ninputs++] = (file_id_t){st.st_dev, st.st_ino};
}

/* the whole of a file in memory; NULL with a message when it cannot be read */
static char *read_file(const char *name, uint32_t *len)
{
    FILE *f = fopen(name, "rb");
    if (!f) {
        perror(name);
        return NULL;
    }
    input_add(f);
    return read_stream(f, name, len);
}

/* a file of Tcl text, a script or descriptions, with the ends of its lines as tclsh reads them: CR LF and a CR alone are LF */
static char *read_text(const char *name, uint32_t *len)
{
    char *text = read_file(name, len);
    if (text) *len = (uint32_t)dgxt_text_eol(text, *len);
    return text;
}

static void put_stdout(void *arg, const char *text, size_t len)
{
    (void)arg;
    fwrite(text, 1, len, stdout);
}

/* ---- Files written only when they change ------------------------------- */

/* a file being written beside the one it may replace, path.new */
typedef struct
{
    FILE       *f;
    const char *path;
    char       *temp;
} out_t;

static FILE *out_open(out_t *o, const char *path)
{
    struct stat st;
    o->path = path;
    o->f    = NULL;
    /* an output is never a folder, nor a file read, as a C compiler refuses an output that is its input */
    if (!stat(path, &st)) {
        if (S_ISDIR(st.st_mode)) {
            fprintf(stderr, "%s: is a folder, not a file to write\n", path);
            return NULL;
        }
        for (uint32_t i = 0; st.st_ino && i < ninputs; i++)
            if (inputs[i].dev == st.st_dev && inputs[i].ino == st.st_ino) {
                fprintf(stderr, "%s: is a file dgx_tclc reads, which the output would replace\n", path);
                return NULL;
            }
    }
    if (!(o->temp = malloc(strlen(path) + 5))) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        return NULL;
    }
    sprintf(o->temp, "%s.new", path);
    if (!(o->f = fopen(o->temp, "wb"))) {
        perror(o->temp);
        free(o->temp);
    }
    return o->f;
}

/* whether two files hold the same bytes; false when either cannot be read */
static bool same_bytes(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb"), *fb = fa ? fopen(b, "rb") : NULL;
    bool  same = fa && fb;
    while (same) {
        int ca = fgetc(fa), cb = fgetc(fb);
        if (ca != cb) same = false;
        if (ca == EOF) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return same;
}

/* ends the file: it replaces the one at its path unless that holds the same bytes; false with a message when it fails */
static bool out_close(out_t *o)
{
    bool ok = !ferror(o->f);
    if (fclose(o->f)) ok = false;
    if (!ok) perror(o->temp);
    if (ok && same_bytes(o->temp, o->path)) remove(o->temp);
    else if (ok) {
        /* rename() does not replace a file on every system */
        remove(o->path);
        if (rename(o->temp, o->path)) {
            perror(o->path);
            ok = false;
        }
    } else remove(o->temp);
    free(o->temp);
    return ok;
}

/* ends a file that failed: nothing replaces the one at its path */
static void out_drop(out_t *o)
{
    fclose(o->f);
    remove(o->temp);
    free(o->temp);
}

/* texts, each once */
typedef struct
{
    char   **items;
    uint32_t count, cap;
} texts_t;

static bool texts_has(const texts_t *t, const char *text)
{
    for (uint32_t i = 0; i < t->count; i++)
        if (!strcmp(t->items[i], text)) return true;
    return false;
}

static void texts_add(texts_t *t, const char *text)
{
    if (texts_has(t, text)) return;
    if (t->count == t->cap) {
        t->cap        = t->cap ? t->cap * 2 : 32;
        char **larger = realloc(t->items, t->cap * sizeof *larger);
        if (!larger) abort();
        t->items = larger;
    }
    if (!(t->items[t->count++] = strdup(text))) abort();
}

static void texts_free(texts_t *t)
{
    for (uint32_t i = 0; i < t->count; i++)
        free(t->items[i]);
    free(t->items);
    *t = (texts_t){0};
}

static int text_order(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* ---- The commands kept ------------------------------------------------- */

/*
 * The lines of the files -u gives -H and -T, the commands the modules of
 * the build call, and the names -k gives. Without a file of -u every
 * command is kept.
 */
static texts_t used, kept;
static bool    reduced;

/* the lines of a file of -u */
static bool read_used(const char *name)
{
    uint32_t len;
    char    *text = read_file(name, &len);
    if (!text) return false;
    for (uint32_t at = 0; at < len;) {
        uint32_t end = at;
        while (end < len && text[end] != '\n' && text[end] != '\r')
            end++;
        if (end > at) {
            text[end] = 0;
            texts_add(&used, text + at);
        }
        at = end + 1;
    }
    free(text);
    reduced = true;
    return true;
}

/* the length of the command in the name of a command of the core, "dict" of "dict get" */
static size_t core_command(int core)
{
    return strcspn(dgxt_core[core].name, " ");
}

/*
 * What a command the compiler writes runs, "dict get", is kept with the
 * command -k names. A command and those the compiler writes for its
 * subcommands are kept together: a text compiled when the script runs may
 * say "dict size" where the scripts of the build say "dict get", or the
 * other way round.
 */
static bool core_kept(int core)
{
    char   line[64], name[32];
    size_t n = core_command(core);
    snprintf(name, sizeof name, "%.*s", (int)n, dgxt_core[core].name);
    if (!reduced || texts_has(&kept, "ALL") || texts_has(&kept, "CORE") || texts_has(&kept, name)) return true;
    for (int k = 0; k < DGXT_CORE_COUNT; k++) {
        snprintf(line, sizeof line, "core %s", dgxt_core[k].name);
        if (core_command(k) == n && !memcmp(dgxt_core[k].name, name, n) && texts_has(&used, line)) return true;
    }
    return false;
}

static bool command_kept(const dgx_tcl_command_t *d)
{
    char line[300];
    if (!reduced || texts_has(&kept, "ALL") || texts_has(&kept, d->name)) return true;
    snprintf(line, sizeof line, "command %s", d->name);
    if (texts_has(&used, line)) return true;
    if (!d->sub) return false;
    snprintf(line, sizeof line, "command %s %s", d->name, d->sub);
    return texts_has(&used, line) || texts_has(&kept, line + 8);
}

/*
 * A subcommand of a class: kept as a command with subcommands is, the class for the command, and by "class subcommand"
 * of -k. The constructor of a class of objects, a member with no subcommand: kept by a module that makes its objects, or
 * by the class of -k.
 */
static bool instance_kept(const dgx_tcl_command_t *d)
{
    char line[300];
    if (!reduced || texts_has(&kept, "ALL") || texts_has(&kept, d->name)) return true;
    if (!d->sub) {
        snprintf(line, sizeof line, "constructor %s", d->name);
        return texts_has(&used, line);
    }
    snprintf(line, sizeof line, "instance %s", d->name);
    if (texts_has(&used, line)) return true;
    snprintf(line, sizeof line, "instance %s %s", d->name, d->sub);
    return texts_has(&used, line) || texts_has(&kept, line + 9);
}

/*
 * What -O names: a file of descriptions as it was in an earlier version,
 * for the modules compiled with it. Each command it describes in other
 * words than now gets its old words, and an adapter that calls the one of
 * the command now with them.
 */
typedef struct
{
    const char *name;
    dgxt_tcmd_t set;
} old_t;

static old_t   *olds;
static uint32_t nolds;

/* ---- The C files of a set of commands --------------------------------- */

/* a text as a literal of C: each character outside plain ASCII, a quote, a backslash or a ? in three octal digits */
static void put_literal(FILE *f, const char *text)
{
    fputc('"', f);
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p >= 0x20 && *p < 0x7f && *p != '"' && *p != '\\' && *p != '?') fputc(*p, f);
        else fprintf(f, "\\%03o", *p);
    }
    fputc('"', f);
}

static void put_text_or_null(FILE *f, const char *text)
{
    if (text) put_literal(f, text);
    else fputs("NULL", f);
}

// clang-format off
static const char *const kind_names[DGX_TCL_KINDS] = {
    [DGX_TCL_ANY] = "DGX_TCL_ANY",       [DGX_TCL_INT] = "DGX_TCL_INT",     [DGX_TCL_FLOAT] = "DGX_TCL_FLOAT",   [DGX_TCL_BOOL] = "DGX_TCL_BOOL",
    [DGX_TCL_UINT32] = "DGX_TCL_UINT32", [DGX_TCL_ENUM] = "DGX_TCL_ENUM",   [DGX_TCL_LIST] = "DGX_TCL_LIST",     [DGX_TCL_VAR] = "DGX_TCL_VAR",
    [DGX_TCL_BODY] = "DGX_TCL_BODY",     [DGX_TCL_SCRIPT] = "DGX_TCL_SCRIPT", [DGX_TCL_EXPR] = "DGX_TCL_EXPR", [DGX_TCL_VALUE] = "DGX_TCL_VALUE",
    [DGX_TCL_ARGS] = "DGX_TCL_ARGS",     [DGX_TCL_CALLBACK] = "DGX_TCL_CALLBACK", [DGX_TCL_REF] = "DGX_TCL_REF",
    [DGX_TCL_NEW] = "DGX_TCL_NEW",       [DGX_TCL_SELF] = "DGX_TCL_SELF",   [DGX_TCL_GIVEN] = "DGX_TCL_GIVEN",
    [DGX_TCL_PROC] = "DGX_TCL_PROC",     [DGX_TCL_METHOD] = "DGX_TCL_METHOD", [DGX_TCL_BYTES] = "DGX_TCL_BYTES",
    [DGX_TCL_PHRASE] = "DGX_TCL_PHRASE", [DGX_TCL_INT64] = "DGX_TCL_INT64",
};

/* the type in C of a word, and how its adapter reads it, by its kind */
static const char *const c_types[DGX_TCL_KINDS] = {
    [DGX_TCL_ANY] = "dgx_tcl_str_t",        [DGX_TCL_INT] = "int32_t",           [DGX_TCL_FLOAT] = "float",
    [DGX_TCL_BOOL] = "bool",                [DGX_TCL_UINT32] = "uint32_t",       [DGX_TCL_ENUM] = NULL,
    [DGX_TCL_LIST] = "dgx_tcl_list_t",      [DGX_TCL_VAR] = "dgx_tcl_var_t",     [DGX_TCL_BODY] = "dgx_tcl_body_t",
    [DGX_TCL_SCRIPT] = "dgx_tcl_script_t",  [DGX_TCL_EXPR] = "dgx_tcl_expr_t",   [DGX_TCL_VALUE] = "dgx_tcl_value_t",
    [DGX_TCL_ARGS] = "dgx_tcl_list_t",      [DGX_TCL_CALLBACK] = "dgx_tcl_callback_t", [DGX_TCL_REF] = NULL,
    [DGX_TCL_NEW] = "dgx_tcl_str_t",        [DGX_TCL_SELF] = NULL,               [DGX_TCL_GIVEN] = "uint32_t",
    [DGX_TCL_PROC] = "dgx_tcl_proc_t",      [DGX_TCL_METHOD] = "dgx_tcl_proc_t",     [DGX_TCL_BYTES] = "dgx_tcl_bytes_t",
    [DGX_TCL_PHRASE] = "int32_t",           [DGX_TCL_INT64] = "int64_t",
};

static const char *const c_reads[DGX_TCL_KINDS] = {
    [DGX_TCL_ANY] = "dgx_tcl_word_str",        [DGX_TCL_INT] = "dgx_tcl_word_int",       [DGX_TCL_FLOAT] = "dgx_tcl_word_float",
    [DGX_TCL_BOOL] = "dgx_tcl_word_bool",      [DGX_TCL_UINT32] = "dgx_tcl_word_uint32", [DGX_TCL_ENUM] = "dgx_tcl_word_enum",
    [DGX_TCL_LIST] = "dgx_tcl_word_list",      [DGX_TCL_VAR] = "dgx_tcl_word_var",       [DGX_TCL_BODY] = "dgx_tcl_word_body",
    [DGX_TCL_SCRIPT] = "dgx_tcl_word_script",  [DGX_TCL_EXPR] = "dgx_tcl_word_expr",     [DGX_TCL_VALUE] = "dgx_tcl_word_value",
    [DGX_TCL_ARGS] = "dgx_tcl_word_list",      [DGX_TCL_CALLBACK] = "dgx_tcl_word_callback", [DGX_TCL_REF] = "dgx_tcl_word_ref",
    [DGX_TCL_NEW] = "dgx_tcl_word_path",       [DGX_TCL_SELF] = "dgx_tcl_word_ref",          [DGX_TCL_GIVEN] = "dgx_tcl_word_uint32",
    [DGX_TCL_PROC] = "dgx_tcl_word_proc",      [DGX_TCL_METHOD] = "dgx_tcl_word_proc",   [DGX_TCL_BYTES] = "dgx_tcl_word_bytes",
    [DGX_TCL_PHRASE] = "dgx_tcl_word_int",     [DGX_TCL_INT64] = "dgx_tcl_word_int64",
};

/* the keywords of C and C++, which a parameter cannot be named; call is the first parameter of every function */
static const char *const keywords[] = {
    "_Alignas", "_Alignof", "_Atomic", "_Bool", "_Complex", "_Generic", "_Imaginary", "_Noreturn", "_Static_assert", "_Thread_local", "alignas",
    "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "call", "case", "catch", "char", "char16_t", "char32_t",
    "char8_t", "class", "co_await", "co_return", "co_yield", "compl", "concept", "const", "const_cast", "consteval", "constexpr", "constinit",
    "continue", "decltype", "default", "delete", "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false",
    "float", "for", "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq", "nullptr",
    "operator", "or", "or_eq", "private", "protected", "public", "register", "reinterpret_cast", "requires", "restrict", "return", "short",
    "signed", "sizeof", "static", "static_assert", "static_cast", "struct", "switch", "template", "this", "thread_local", "throw", "true",
    "try", "typedef", "typeid", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
};
// clang-format on

/* a name in C being made: up to 255 bytes */
typedef struct
{
    char   s[256];
    size_t n;
} cname_t;

static void name_put(cname_t *c, const char *text, bool upper)
{
    for (const char *p = text; *p && c->n + 1 < sizeof c->s; p++) {
        char ch = *p;
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) ch = '_';
        if (upper && ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        c->s[c->n++] = ch;
    }
    c->s[c->n] = 0;
}

/* the macros of lowercase names the standard headers of C have, which the files made may include, or the program's */
static const char *const std_macros[] = {"assert", "errno", "offsetof", "va_arg", "va_copy", "va_end", "va_list", "va_start"};

/*
 * Whether a name may be a macro or a type of the headers the files made include, which a parameter of that name would
 * break: a keyword of C or C++, a name that begins with an underscore, as C keeps those for itself, one that ends in
 * _t, as the types of stdint.h and of the descriptions do, one without a lowercase letter, as NULL and the constants
 * of the headers are written, and the macros above.
 */
static bool name_taken_by_c(const char *s)
{
    size_t n     = strlen(s);
    bool   lower = false;
    for (size_t i = 0; i < n; i++)
        lower = lower || (s[i] >= 'a' && s[i] <= 'z');
    if (!lower || s[0] == '_' || (n >= 2 && !strcmp(s + n - 2, "_t"))) return true;
    for (size_t i = 0; i < sizeof keywords / sizeof keywords[0]; i++)
        if (!strcmp(keywords[i], s)) return true;
    for (size_t i = 0; i < sizeof std_macros / sizeof std_macros[0]; i++)
        if (!strcmp(std_macros[i], s)) return true;
    return false;
}

/* the name of the parameter of a word: its name, with _ after one that may be a macro or a type of C */
static void param_name(const dgx_tcl_word_t *w, cname_t *c)
{
    c->n = 0;
    name_put(c, w->name, false);
    if (name_taken_by_c(c->s)) name_put(c, "_", false);
}

/* whether two words of enums have the same list */
static bool same_values(const dgx_tcl_word_t *a, const dgx_tcl_word_t *b)
{
    if (a->nvalues != b->nvalues) return false;
    size_t la = 0, lb = 0;
    for (uint32_t i = 0; i < a->nvalues; i++)
        la += strlen(a->values + la) + 1, lb += strlen(b->values + lb) + 1;
    return la == lb && !memcmp(a->values, b->values, la);
}

/* the commands of a set, then the subcommands of its classes: all of them by one number */
static uint32_t all_count(const dgxt_tcmd_t *set)
{
    return set->count + set->nisubs;
}

static const dgxt_tcmd_cmd_t *all_at(const dgxt_tcmd_t *set, uint32_t i)
{
    return i < set->count ? &set->cmds[i] : &set->isubs[i - set->count];
}

/* whether a set describes a class of objects, which is a command by its name */
static bool objects_described(const dgxt_tcmd_t *set)
{
    for (uint32_t i = 0; i < set->nclasses; i++)
        if (set->classes[i]->desc.ctor) return true;
    return false;
}

/* whether a command of the set is the constructor of a class of objects: of the class, its first word the name of the object */
static bool is_ctor(const dgxt_tcmd_cmd_t *d)
{
    return !d->cmd.sub && d->cmd.nwords && d->cmd.words[0].kind == DGX_TCL_NEW && d->cmd.words[0].cls->ctor;
}

/* whether a command of the set is a subcommand of a class, or its constructor */
static bool is_isub(const dgxt_tcmd_cmd_t *d)
{
    return d->cmd.nwords && (d->cmd.words[0].kind == DGX_TCL_SELF || is_ctor(d));
}

/* whether a command or a subcommand of a class is kept */
static bool any_kept(const dgxt_tcmd_cmd_t *d)
{
    return is_isub(d) ? instance_kept(&d->cmd) : command_kept(&d->cmd);
}

/* whether all the words of enums of the name of w have its list: they then share one enum */
static bool enum_shared(const dgxt_tcmd_t *set, const dgx_tcl_word_t *w)
{
    for (uint32_t i = 0; i < all_count(set); i++)
        for (uint32_t j = 0; j < all_at(set, i)->cmd.nwords; j++) {
            const dgx_tcl_word_t *o = &all_at(set, i)->cmd.words[j];
            if (o->kind == DGX_TCL_ENUM && !strcmp(o->name, w->name) && !same_values(o, w)) return false;
        }
    return true;
}

/* whether w declares its enum: it has one of its own, or it is the first of those that share one */
static bool enum_first(const dgxt_tcmd_t *set, const dgx_tcl_word_t *w)
{
    if (!enum_shared(set, w)) return true;
    for (uint32_t i = 0; i < all_count(set); i++)
        for (uint32_t j = 0; j < all_at(set, i)->cmd.nwords; j++) {
            const dgx_tcl_word_t *o = &all_at(set, i)->cmd.words[j];
            if (o == w) return true;
            if (o->kind == DGX_TCL_ENUM && !strcmp(o->name, w->name)) return false;
        }
    return true;
}

/* the stem of the enum of word w of command d: the prefix and the name of the word when it is shared, else the function and the word */
static void enum_stem(const dgxt_tcmd_t *set, const dgxt_tcmd_cmd_t *d, const dgx_tcl_word_t *w, bool upper, cname_t *c)
{
    c->n = 0;
    name_put(c, enum_shared(set, w) ? set->prefix : d->fname, upper);
    if (!enum_shared(set, w)) name_put(c, "_", false);
    name_put(c, w->name, upper);
}

static void enum_type(const dgxt_tcmd_t *set, const dgxt_tcmd_cmd_t *d, const dgx_tcl_word_t *w, cname_t *c)
{
    enum_stem(set, d, w, false, c);
    name_put(c, "_t", false);
}

/* the constant of word k of an enum: its stem and the word, upper case, or the number of the word for one of no letter nor digit */
static void enum_const(const dgxt_tcmd_t *set, const dgxt_tcmd_cmd_t *d, const dgx_tcl_word_t *w, uint32_t k, cname_t *c)
{
    size_t      len;
    const char *v     = dgxt_cdesc_enum_word(w, k, &len);
    bool        named = false;
    enum_stem(set, d, w, true, c);
    name_put(c, "_", false);
    for (const char *p = v; *p; p++)
        named = named || (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9');
    /* the name of an option of a group, -text, without its dash */
    if (named) name_put(c, v + (*v == '-' && dgxt_tcmd_option_names(set, w)), true);
    else {
        char num[12];
        snprintf(num, sizeof num, "%u", (unsigned)k);
        name_put(c, num, false);
    }
}

/* the names made, each once: a second is an error of the file, at the line of the command that makes it */
typedef struct
{
    char   **names;
    uint32_t count, cap;
    bool     failed;
} names_t;

static void name_once(names_t *n, const char *source, uint32_t line, const char *name)
{
    if (n->failed) return;
    for (uint32_t i = 0; i < n->count; i++)
        if (!strcmp(n->names[i], name)) {
            fprintf(stderr, "%s:%u: the name %s in C would be made twice\n", source, (unsigned)line, name);
            n->failed = true;
            return;
        }
    if (n->count == n->cap) {
        n->cap        = n->cap ? n->cap * 2 : 64;
        char **larger = realloc(n->names, n->cap * sizeof *larger);
        if (!larger) abort();
        n->names = larger;
    }
    if (!(n->names[n->count++] = strdup(name))) abort();
}

static void names_free(names_t *n)
{
    for (uint32_t i = 0; i < n->count; i++)
        free(n->names[i]);
    free(n->names);
    *n = (names_t){0};
}

/* a name of a structure: its name in the scripts, then what follows, upper case when upper */
static void struct_name(const dgxt_tcmd_struct_t *st, const char *tail, bool upper, cname_t *c)
{
    c->n = 0;
    name_put(c, st->desc.name, upper);
    name_put(c, tail, upper);
}

/* the constant of field i of a structure in the enum of its fields: SETTINGS_FIELD_VOLUME */
static void field_const(const dgxt_tcmd_struct_t *st, uint32_t i, cname_t *c)
{
    struct_name(st, "_field_", true, c);
    name_put(c, st->desc.fields[i].name, true);
}

/* the name of a field of the owner the scripts read: the prefix, field_ and its name, in capitals */
static void owner_field_const(const dgxt_tcmd_t *set, uint32_t i, cname_t *c)
{
    c->n = 0;
    name_put(c, set->prefix, true);
    name_put(c, "field_", true);
    name_put(c, set->fields[i], true);
}

/* a function of the owner: the prefix and the tail */
static void owner_fn(const dgxt_tcmd_t *set, const char *tail, cname_t *c)
{
    c->n = 0;
    name_put(c, set->prefix, false);
    name_put(c, tail, false);
}

/* the kind of references of a word of one, as the file of descriptions describes it */
static const dgxt_tcmd_type_t *type_of(const dgx_tcl_type_t *t)
{
    return (const dgxt_tcmd_type_t *)(const void *)t;
}

/* the dgx_tcl_type_t of a kind of references: the prefix, its name and _type */
static void type_desc(const dgxt_tcmd_t *set, const dgxt_tcmd_type_t *t, cname_t *c)
{
    c->n = 0;
    name_put(c, set->prefix, false);
    name_put(c, t->desc.name, false);
    name_put(c, "_type", false);
}

/* the class of instances of a word of one, as the file of descriptions describes it */
static const dgxt_tcmd_class_t *class_of(const dgx_tcl_class_t *cls)
{
    return (const dgxt_tcmd_class_t *)(const void *)cls;
}

/* the dgx_tcl_class_t of a class: the prefix, its name and _class */
static void class_desc(const dgxt_tcmd_t *set, const dgx_tcl_class_t *cls, cname_t *c)
{
    c->n = 0;
    name_put(c, set->prefix, false);
    name_put(c, cls->name, false);
    name_put(c, "_class", false);
}

/* the constant of the bit of option o in the word given g of command d: the function, the word and the option, upper case */
static void given_const(const dgxt_tcmd_cmd_t *d, const dgx_tcl_word_t *g, const dgx_tcl_word_t *o, cname_t *c)
{
    c->n = 0;
    name_put(c, d->fname, true);
    name_put(c, "_", false);
    name_put(c, g->name, true);
    name_put(c, "_", false);
    name_put(c, o->name, true);
}

/* the type of an enum of numbers whose members the set gives: the prefix, its name and _t */
static void number_enum_type(const dgxt_tcmd_t *set, const dgxt_tcmd_enum_t *e, cname_t *c)
{
    c->n = 0;
    name_put(c, set->prefix, false);
    name_put(c, e->name, false);
    name_put(c, "_t", false);
}

/* the constant of member k of an enum of numbers the set gives: the prefix, its name and the member, upper case */
static void number_enum_const(const dgxt_tcmd_t *set, const dgxt_tcmd_enum_t *e, uint32_t k, cname_t *c)
{
    c->n = 0;
    name_put(c, set->prefix, true);
    name_put(c, e->name, true);
    name_put(c, "_", false);
    name_put(c, set->consts[e->first + k].name, true);
}

/* the enum of numbers constant i of the set is a member of, or NULL for a constant of a line const */
static const dgxt_tcmd_enum_t *member_of(const dgxt_tcmd_t *set, uint32_t i)
{
    for (uint32_t j = 0; j < set->nenums; j++) {
        const dgxt_tcmd_enum_t *e = &set->enums[j];
        if (e->given && i >= e->first && i - e->first < e->count) return e;
    }
    return NULL;
}

/* the macro of constant i: a member as the constant of an enum is named, a line const by the prefix and its name, upper case */
static void const_macro(const dgxt_tcmd_t *set, uint32_t i, cname_t *c)
{
    const dgxt_tcmd_enum_t *e = member_of(set, i);
    if (e) {
        number_enum_const(set, e, i - e->first, c);
        return;
    }
    c->n = 0;
    name_put(c, set->prefix, true);
    name_put(c, set->consts[i].name, true);
}

/* the value of a constant as C writes it: an int, a float with its f, or a text as a literal */
static void put_const_value(FILE *f, const dgxt_tcmd_const_t *k)
{
    if (k->num.kind == DGXT_NUM_INT) {
        if (k->num.i == INT32_MIN) fputs("(-2147483647 - 1)", f);
        else fprintf(f, k->num.i < 0 ? "(%d)" : "%d", (int)k->num.i);
    } else if (k->num.kind == DGXT_NUM_FLOAT) {
        float v = k->num.f;
        if (isnan(v)) fputs("__builtin_nanf(\"\")", f);
        else if (isinf(v)) fputs(v < 0 ? "(-__builtin_inff())" : "__builtin_inff()", f);
        else {
            char num[32];
            snprintf(num, sizeof num, "%.9g", (double)v);
            /* 2 would be an int in C: a float has a point or an exponent */
            const char *point = strpbrk(num, ".e") ? "" : ".0";
            fprintf(f, num[0] == '-' ? "(%s%sf)" : "%s%sf", num, point);
        }
    } else put_literal(f, k->text);
}

/* whether the members of an enum are those a set gives it in the line that declares it, names of its words only */
static bool own_members(const dgxt_tcmd_t *set, const dgxt_tcmd_enum_t *e)
{
    return e->given && e->count && set->consts[e->first].named;
}

/* the enums of numbers whose members the set gives, of file file or of any for UINT32_MAX: C has them as enums */
static void write_number_enums(FILE *f, const dgxt_tcmd_t *set, uint32_t file)
{
    cname_t c;
    for (uint32_t i = 0; i < set->nenums; i++) {
        const dgxt_tcmd_enum_t *e = &set->enums[i];
        if (!own_members(set, e) || (file != UINT32_MAX && e->file != file)) continue;
        fprintf(f, "/* the members of the enum %s, the numbers its words give in C, which a script writes by their names */\ntypedef enum\n{\n",
                e->name);
        for (uint32_t k = 0; k < e->count; k++) {
            number_enum_const(set, e, k, &c);
            fprintf(f, "    %s = %d,\n", c.s, (int)set->consts[e->first + k].num.i);
        }
        number_enum_type(set, e, &c);
        fprintf(f, "} %s;\n\n", c.s);
    }
}

/*
 * The constants the scripts read as $name, of file file or of any for
 * UINT32_MAX, as macros with the values the scripts see: the lines const,
 * and the members a file gives an enum declared before.
 */
static void write_const_macros(FILE *f, const dgxt_tcmd_t *set, uint32_t file)
{
    cname_t c;
    bool    any = false;
    for (uint32_t i = 0; i < set->nconsts; i++) {
        const dgxt_tcmd_const_t *k = &set->consts[i];
        if (k->named || (file != UINT32_MAX && k->file != file)) continue;
        if (!any) fputs("/* the constants the scripts read as $name, with the values they see */\n", f);
        any = true;
        const_macro(set, i, &c);
        fprintf(f, "#define %s ", c.s);
        put_const_value(f, k);
        fputc('\n', f);
    }
    if (any) fputc('\n', f);
}

/* the names those two make, of file file or of any for UINT32_MAX, each once */
static void const_names(names_t *all, const dgxt_tcmd_t *set, uint32_t file, const char *source)
{
    cname_t c;
    for (uint32_t i = 0; i < set->nenums && !all->failed; i++) {
        const dgxt_tcmd_enum_t *e = &set->enums[i];
        if (!own_members(set, e) || (file != UINT32_MAX && e->file != file)) continue;
        number_enum_type(set, e, &c);
        name_once(all, source, e->line, c.s);
    }
    for (uint32_t i = 0; i < set->nconsts && !all->failed; i++) {
        const dgxt_tcmd_const_t *k = &set->consts[i];
        if (file != UINT32_MAX && k->file != file) continue;
        const_macro(set, i, &c);
        name_once(all, source, k->line, c.s);
    }
}

/* the word of the kind given of a command, or NULL */
static const dgx_tcl_word_t *given_word(const dgxt_tcmd_cmd_t *d)
{
    for (uint32_t j = 0; j < d->cmd.nwords; j++)
        if (d->cmd.words[j].kind == DGX_TCL_GIVEN) return &d->cmd.words[j];
    return NULL;
}

/* the type in C of the parameter of a word */
static void word_ctype(const dgxt_tcmd_t *set, const dgxt_tcmd_cmd_t *d, const dgx_tcl_word_t *w, cname_t *c)
{
    if (w->kind == DGX_TCL_ENUM) enum_type(set, d, w, c);
    else if (w->kind == DGX_TCL_REF) snprintf(c->s, sizeof c->s, "%s", type_of(w->type)->ctype);
    else if (w->kind == DGX_TCL_SELF) snprintf(c->s, sizeof c->s, "%s", class_of(w->cls)->type->ctype);
    else snprintf(c->s, sizeof c->s, "%s", w->flags & DGX_TCL_WORD_INTS ? "dgx_tcl_ints_t" : c_types[w->kind]);
}

/* the call that reads a word of the kinds of c_reads */
static const char *word_reads(const dgx_tcl_word_t *w)
{
    return w->flags & DGX_TCL_WORD_INTS ? "dgx_tcl_word_ints" : c_reads[w->kind];
}

/* every name the C files of a set make, that of each parameter in the function it is of: true when none is made twice */
static bool names_differ(const dgxt_tcmd_t *set, const char *source)
{
    names_t all = {0};
    cname_t c   = {{0}, 0};
    name_put(&c, set->prefix, false);
    name_put(&c, "commands", false);
    name_once(&all, source, 1, c.s);
    name_once(&all, source, 1, "commands");
    if (nolds) name_once(&all, source, 1, "commands_old");
    for (uint32_t i = 0; i < set->ntypes && !all.failed; i++) {
        const dgxt_tcmd_type_t *t = set->types[i];
        type_desc(set, t, &c);
        name_once(&all, source, t->line, c.s);
        snprintf(c.s, sizeof c.s, "%srelease_%s", set->prefix, t->desc.name);
        name_once(&all, source, t->line, c.s);
    }
    for (uint32_t i = 0; i < set->nstructs && !all.failed; i++) {
        const dgxt_tcmd_struct_t *st = &set->structs[i];
        struct_name(st, "_desc", false, &c);
        name_once(&all, source, st->line, c.s);
        struct_name(st, "_field_t", false, &c);
        name_once(&all, source, st->line, c.s);
        snprintf(c.s, sizeof c.s, "fields_%s", st->desc.name);
        name_once(&all, source, st->line, c.s);
        for (uint32_t k = 0; k < st->desc.count; k++) {
            field_const(st, k, &c);
            name_once(&all, source, st->line, c.s);
        }
    }
    if (set->owner_type) {
        /* the owner, with the names of its fields, the type and the constants of their numbers, and its functions */
        name_once(&all, source, set->owner_line, "owner");
        name_once(&all, source, set->owner_line, "owner_fields");
        owner_fn(set, "field_t", &c);
        name_once(&all, source, set->owner_line, c.s);
        owner_fn(set, "field_get", &c);
        name_once(&all, source, set->owner_line, c.s);
        owner_fn(set, "param_set", &c);
        name_once(&all, source, set->owner_line, c.s);
        for (uint32_t k = 0; k < set->nfields && !all.failed; k++) {
            owner_field_const(set, k, &c);
            name_once(&all, source, set->owner_line, c.s);
        }
    }
    const_names(&all, set, UINT32_MAX, source);
    for (uint32_t i = 0; i < set->nclasses && !all.failed; i++) {
        const dgxt_tcmd_class_t *k = set->classes[i];
        class_desc(set, &k->desc, &c);
        name_once(&all, source, k->line, c.s);
        snprintf(c.s, sizeof c.s, "subs_%s", k->desc.name);
        name_once(&all, source, k->line, c.s);
        snprintf(c.s, sizeof c.s, "ctor_%s", k->desc.name);
        name_once(&all, source, k->line, c.s);
        snprintf(c.s, sizeof c.s, "calls_%s", k->desc.name);
        name_once(&all, source, k->line, c.s);
        snprintf(c.s, sizeof c.s, "calls_%s_words", k->desc.name);
        name_once(&all, source, k->line, c.s);
    }
    for (uint32_t i = 0; i < all_count(set) && !all.failed; i++) {
        const dgxt_tcmd_cmd_t *d      = all_at(set, i);
        const dgx_tcl_word_t  *g      = given_word(d);
        names_t                params = {0};
        /* a bound command has no function of its own */
        if (!d->bind) name_once(&all, source, d->line, d->fname);
        snprintf(c.s, sizeof c.s, "adapt_%s", d->fname);
        name_once(&all, source, d->line, c.s);
        snprintf(c.s, sizeof c.s, "words_%s", d->fname);
        name_once(&all, source, d->line, c.s);
        for (uint32_t j = 0; g && j < d->cmd.nwords; j++)
            if (d->cmd.words[j].flags & DGX_TCL_WORD_OPTION) {
                given_const(d, g, &d->cmd.words[j], &c);
                name_once(&all, source, d->line, c.s);
            }
        for (uint32_t j = is_ctor(d); j < d->cmd.nwords && !all.failed && !params.failed; j++) {
            const dgx_tcl_word_t *w = &d->cmd.words[j];
            param_name(w, &c);
            name_once(&params, source, d->line, c.s);
            if (w->kind != DGX_TCL_ENUM || !enum_first(set, w)) continue;
            enum_type(set, d, w, &c);
            name_once(&all, source, d->line, c.s);
            for (uint32_t k = 0; k < w->nvalues; k++) {
                enum_const(set, d, w, k, &c);
                name_once(&all, source, d->line, c.s);
            }
        }
        all.failed = all.failed || params.failed;
        names_free(&params);
    }
    bool ok = !all.failed;
    names_free(&all);
    return ok;
}

/* the usage of a command, as the message wrong # args gives it, without its head; a subcommand of a class after pathName or objectName */
static void put_usage(FILE *f, const dgx_tcl_command_t *c)
{
    char text[512];
    bool path = c->nwords && c->words[0].kind == DGX_TCL_SELF;
    if (!c->sub && c->nwords && c->words[0].kind == DGX_TCL_NEW && c->words[0].cls->ctor) dgxt_cdesc_usage_ctor(c, NULL, 0, false, text, sizeof text);
    else if (path && c->words[0].cls->ctor) dgxt_cdesc_usage_as(c, "objectName", 10, text, sizeof text);
    else dgxt_cdesc_usage_as(c, path ? "pathName" : NULL, 8, text, sizeof text);
    const char *q = strchr(text, '"');
    fprintf(f, "%.*s", q ? (int)(strlen(q + 1) - 1) : 0, q ? q + 1 : "");
}

static bool write_header(const dgxt_tcmd_t *set, const char *source, const char *path)
{
    out_t   o;
    FILE   *f = out_open(&o, path);
    cname_t c;
    if (!f) return false;
    fprintf(
        f,
        "/*\n * Made by dgx_tclc -H from %s: the commands in C, the structures and the references it describes. Edit that file, not this one.\n */\n",
        source);
    fprintf(f, "#pragma once\n#include <stdbool.h>\n#include <stdint.h>\n\n");
    /* the headers that declare the types of C the set uses: of its structures, and of the objects of its references */
    for (uint32_t i = 0; i < set->nincludes; i++)
        fprintf(f, set->includes[i][0] == '<' ? "#include %s\n" : "#include \"%s\"\n", set->includes[i]);
    fprintf(f, "#include \"dgx_tcl.h\"\n\n");
    fprintf(f, "#ifdef __cplusplus\nextern \"C\"\n{\n#endif\n\n");
    for (uint32_t i = 0; i < set->ntypes; i++) {
        const dgxt_tcmd_type_t *t = set->types[i];
        type_desc(set, t, &c);
        fprintf(f, "/* the references &%s, to objects %s, for dgx_tcl_ref_add() */\nextern const dgx_tcl_type_t %s;\n\n", t->desc.name, t->ctype,
                c.s);
    }
    for (uint32_t i = 0; i < set->nclasses; i++) {
        const dgxt_tcmd_class_t *k = set->classes[i];
        class_desc(set, &k->desc, &c);
        if (k->desc.ctor)
            fprintf(f, "/* the objects of the class %s, objects %s, each a command by its name */\nextern const dgx_tcl_class_t %s;\n\n",
                    k->desc.name, k->type->ctype, c.s);
        else
            fprintf(f, "/* the instances of the class %s, objects %s at paths */\nextern const dgx_tcl_class_t %s;\n\n", k->desc.name, k->type->ctype,
                    c.s);
    }
    for (uint32_t i = 0; i < all_count(set); i++) {
        const dgxt_tcmd_cmd_t *d = all_at(set, i);
        const dgx_tcl_word_t  *g = given_word(d);
        for (uint32_t j = 0; j < d->cmd.nwords; j++) {
            const dgx_tcl_word_t *w = &d->cmd.words[j];
            if (w->kind != DGX_TCL_ENUM || !enum_first(set, w)) continue;
            fprintf(f, "typedef enum\n{\n");
            for (uint32_t k = 0; k < w->nvalues; k++) {
                enum_const(set, d, w, k, &c);
                fprintf(f, "    %s,\n", c.s);
            }
            enum_type(set, d, w, &c);
            fprintf(f, "} %s;\n\n", c.s);
        }
        if (!g) continue;
        /* the bits of the word given, one for each option and flag in the order of the description */
        if (is_isub(d)) fprintf(f, "/* the options of pathName %s of a %s given: the bits of %s */\n", d->cmd.sub, d->cmd.name, g->name);
        else
            fprintf(f, "/* the options of %s%s%s given: the bits of %s */\n", d->cmd.name, d->cmd.sub ? " " : "", d->cmd.sub ? d->cmd.sub : "",
                    g->name);
        for (uint32_t j = 0, bit = 0; j < d->cmd.nwords; j++) {
            if (!(d->cmd.words[j].flags & DGX_TCL_WORD_OPTION)) continue;
            given_const(d, g, &d->cmd.words[j], &c);
            fprintf(f, "#define %s (1u << %u)\n", c.s, (unsigned)bit++);
        }
        fputs("\n", f);
    }
    write_number_enums(f, set, UINT32_MAX);
    write_const_macros(f, set, UINT32_MAX);
    for (uint32_t i = 0; i < set->nstructs; i++) {
        const dgxt_tcmd_struct_t *st = &set->structs[i];
        fprintf(f, "/* the fields of %s, the variable %s of the scripts */\ntypedef enum\n{\n", st->ctype, st->desc.name);
        for (uint32_t k = 0; k < st->desc.count; k++) {
            field_const(st, k, &c);
            fprintf(f, "    %s,\n", c.s);
        }
        struct_name(st, "_field_t", false, &c);
        fprintf(f, "} %s;\n\n", c.s);
        struct_name(st, "_desc", false, &c);
        fprintf(f, "/* the description of %s, for dgx_tcl_link_struct() */\nextern const dgx_tcl_struct_t %s;\n\n", st->ctype, c.s);
    }
    if (set->owner_type) {
        if (set->nfields) {
            fprintf(f, "/* the fields of the owner %s the methods of the classes read, by their numbers */\ntypedef enum\n{\n", set->owner_type);
            for (uint32_t k = 0; k < set->nfields; k++) {
                owner_field_const(set, k, &c);
                fprintf(f, "    %s,\n", c.s);
            }
            owner_fn(set, "field_t", &c);
            fprintf(f, "} %s;\n\n", c.s);
            owner_fn(set, "field_get", &c);
            fprintf(f, "/* the value of a field of the owner, which the set gives */\ndgx_tcl_number_t %s(void *owner, uint32_t field);\n\n", c.s);
        }
        if (set->owner_set) {
            owner_fn(set, "param_set", &c);
            fprintf(
                f,
                "/* writes a variable of a class in the owner, which tells the game of it, unless the game rehearses: DGX_TCL_OK, or DGX_TCL_ERROR "
                "*/\ndgx_tcl_status_t %s(void *owner, uint32_t param, int32_t value);\n\n",
                c.s);
        }
    }
    if (set->count || set->owner_type || objects_described(set))
        fprintf(f, "/* the commands, for dgx_tcl_add_commands() */\nextern const dgx_tcl_commands_t %scommands;\n", set->prefix);
    for (uint32_t i = 0; i < all_count(set); i++) {
        const dgxt_tcmd_cmd_t *d = all_at(set, i);
        if (d->bind) continue;
        fputs("\n/* ", f);
        if (is_ctor(d)) fprintf(f, "makes a %s, which it gives to dgx_tcl_return_instance(): ", d->cmd.name);
        else if (is_isub(d)) fprintf(f, "a %s: ", d->cmd.name);
        put_usage(f, &d->cmd);
        fprintf(f, " */\ndgx_tcl_status_t %s(dgx_tcl_call_t *call", d->fname);
        /* the name of the object is the interpreter's */
        for (uint32_t j = is_ctor(d); j < d->cmd.nwords; j++) {
            const dgx_tcl_word_t *w = &d->cmd.words[j];
            word_ctype(set, d, w, &c);
            /* a pointer is written as C writes it, its star by its name */
            size_t k = strlen(c.s);
            fprintf(f, ", %s%s", c.s, k && c.s[k - 1] == '*' ? "" : " ");
            param_name(w, &c);
            fputs(c.s, f);
        }
        fputs(");\n", f);
    }
    fprintf(f, "%s#ifdef __cplusplus\n}\n#endif\n", set->count ? "\n" : "");
    return out_close(&o);
}

/* the types in C of the kinds of fields */
static const char *const member_types[DGX_TCL_FIELD_KINDS] = {
    [DGX_TCL_FIELD_INT8] = "int8_t",   [DGX_TCL_FIELD_INT16] = "int16_t",   [DGX_TCL_FIELD_INT32] = "int32_t",
    [DGX_TCL_FIELD_UINT8] = "uint8_t", [DGX_TCL_FIELD_UINT16] = "uint16_t", [DGX_TCL_FIELD_UINT32] = "uint32_t",
    [DGX_TCL_FIELD_FLOAT] = "float",   [DGX_TCL_FIELD_BOOL] = "bool",       [DGX_TCL_FIELD_STRING] = "char",
    [DGX_TCL_FIELD_INT64] = "int64_t",
};

/*
 * The type in C of a member as the description of its field gives it, as a
 * pointer to it, int8_t * or char (*)[16]; and the message of a member of
 * another type, which tells what an int is on the ESP32.
 */
static void member_type(const dgxt_tcmd_struct_t *st, const dgx_tcl_field_t *fd, const char *source, char ptr[48], char why[512])
{
    bool text = fd->kind == DGX_TCL_FIELD_STRING, word = fd->kind == DGX_TCL_FIELD_INT32 || fd->kind == DGX_TCL_FIELD_UINT32;
    char size[16] = "", kind[24];
    if (text) snprintf(size, sizeof size, "[%u]", (unsigned)fd->size);
    if (text) {
        snprintf(kind, sizeof kind, "string %u", (unsigned)fd->size);
        snprintf(ptr, 48, "char (*)%s", size);
    } else {
        snprintf(kind, sizeof kind, "%s", dgxt_field_kinds[fd->kind]);
        snprintf(ptr, 48, "%s *", member_types[fd->kind]);
    }
    snprintf(why, 512, "%s.%s must be %s%s, as %s in %s says%s", st->ctype, fd->name, member_types[fd->kind], size, kind, source,
             word ? "; on the ESP32 it is a long, not an int" : "");
}

/*
 * The tables of the structures: the fields with their offsets, and a check
 * of each member, which stops the build of the program when the structure
 * in C is not what the description says, in C by _Generic and in C++ by
 * std::is_same.
 */
static void write_structs(FILE *f, const dgxt_tcmd_t *set, const char *source)
{
    cname_t c;
    char    type[48], why[512];
    fputs("\n/* a member of a structure, as a pointer to it, is of the type its field is described with */\n", f);
    fputs("#ifdef __cplusplus\n#include <type_traits>\n", f);
    fputs("#define DGX_TCL_MEMBER_IS(type, member, ptr, why) static_assert(std::is_same<decltype(&((type *)0)->member), ptr>::value, why)\n", f);
    fputs("#else\n#define DGX_TCL_MEMBER_IS(type, member, ptr, why) _Static_assert(_Generic(&((type *)0)->member, ptr: 1, default: 0), why)\n", f);
    fputs("#endif\n", f);
    for (uint32_t i = 0; i < set->nstructs; i++) {
        const dgxt_tcmd_struct_t *st = &set->structs[i];
        fprintf(f, "\n/* %s, described in %s: name, offset, size, kind */\n", st->ctype, source);
        fprintf(f, "static const dgx_tcl_field_t fields_%s[] = {\n", st->desc.name);
        for (uint32_t k = 0; k < st->desc.count; k++) {
            const dgx_tcl_field_t *fd = &st->desc.fields[k];
            fprintf(f, "    {\"%s\", offsetof(%s, %s), %u, DGX_TCL_FIELD_", fd->name, st->ctype, fd->name, (unsigned)fd->size);
            cname_t kind = {{0}, 0};
            name_put(&kind, dgxt_field_kinds[fd->kind], true);
            fprintf(f, "%s},\n", kind.s);
        }
        fputs("};\n", f);
        for (uint32_t k = 0; k < st->desc.count; k++) {
            member_type(st, &st->desc.fields[k], source, type, why);
            fprintf(f, "DGX_TCL_MEMBER_IS(%s, %s, %s,\n                  ", st->ctype, st->desc.fields[k].name, type);
            put_literal(f, why);
            fputs(");\n", f);
        }
        for (uint32_t k = 0; k < st->desc.count; k++)
            if (st->desc.fields[k].kind == DGX_TCL_FIELD_INT64) {
                /* the linker has the integers of 64 bits once a file names a call that lies with them */
                fprintf(f, "/* a field int64 needs the integers of 64 bits in the build */\n"
                           "__attribute__((used)) static dgx_tcl_status_t (*const int64_of_%s)(dgx_tcl_t *, const char *, int64_t *) = dgx_tcl_link_int64;\n",
                        st->desc.name);
                break;
            }
        struct_name(st, "_desc", false, &c);
        fprintf(f, "const dgx_tcl_struct_t %s = {\"%s\", fields_%s, %u};\n", c.s, st->desc.name, st->desc.name, (unsigned)st->desc.count);
    }
}

/*
 * The types of references: a check that their objects are pointers, the
 * function that lets one go, and the dgx_tcl_type_t. The check asks the
 * compiler for the class of the type, so that a number of the size of a
 * pointer, nvs_handle_t on the ESP32, does not pass for one.
 */
static void write_types(FILE *f, const dgxt_tcmd_t *set, const char *source)
{
    cname_t c;
    char    why[512];
    fputs("\n/* the objects of a type of references are pointers */\n", f);
    fputs("#if defined(__GNUC__) || defined(__clang__)\n#define DGX_TCL_IS_POINTER(type) (__builtin_classify_type((type)0) == 5)\n", f);
    fputs("#else\n#define DGX_TCL_IS_POINTER(type) (sizeof(type) == sizeof(void *))\n#endif\n", f);
    fputs("#ifdef __cplusplus\n#define DGX_TCL_POINTER_IS(type, why) static_assert(DGX_TCL_IS_POINTER(type), why)\n", f);
    fputs("#else\n#define DGX_TCL_POINTER_IS(type, why) _Static_assert(DGX_TCL_IS_POINTER(type), why)\n#endif\n", f);
    bool releases = false;
    for (uint32_t i = 0; i < set->ntypes; i++)
        releases = releases || set->types[i]->release;
    if (releases) {
        /* the object as the function that lets it go takes it, a pointer to the type const or not, or to void */
        fputs("\n/* an object for the function that lets it go, which takes a pointer of any type, as C converts void * to one */\n", f);
        fputs("#ifdef __cplusplus\nstruct dgx_tcl_object_ptr\n{\n    void *p;\n", f);
        fputs("    template <typename T> operator T *() const\n    {\n        return static_cast<T *>(p);\n    }\n};\n", f);
        fputs("#define DGX_TCL_OBJECT(p) (dgx_tcl_object_ptr{p})\n#else\n#define DGX_TCL_OBJECT(p) (p)\n#endif\n", f);
    }
    for (uint32_t i = 0; i < set->ntypes; i++) {
        const dgxt_tcmd_type_t *t = set->types[i];
        snprintf(why, sizeof why, "the objects of the references &%s, %s in %s, must be pointers", t->desc.name, t->ctype, source);
        fprintf(f, "\nDGX_TCL_POINTER_IS(%s, ", t->ctype);
        put_literal(f, why);
        fputs(");\n", f);
        if (t->release)
            fprintf(f, "\nstatic void %srelease_%s(void *object)\n{\n    (void)%s(DGX_TCL_OBJECT(object));\n}\n", set->prefix, t->desc.name,
                    t->release);
        type_desc(set, t, &c);
        if (t->elements) fprintf(f, "\nextern const struct dgxt_elements %s;\n", t->elements);
        fprintf(f, "\n/* name, the function that lets an object go, the elements of a vector */\nconst dgx_tcl_type_t %s = {\"%s\", ", c.s, t->desc.name);
        if (t->release) fprintf(f, "%srelease_%s, ", set->prefix, t->desc.name);
        else fputs("NULL, ", f);
        if (t->elements) fprintf(f, "&%s};\n", t->elements);
        else fputs("NULL};\n", f);
    }
}

/* the types of C of what a bound function gives, by dgxt_out_kind_t, but a reference */
static const char *const out_types[DGXT_OUT_KINDS] = {
    [DGXT_OUT_INT] = "int",         [DGXT_OUT_INT8] = "int8_t",   [DGXT_OUT_INT16] = "int16_t",
    [DGXT_OUT_INT32] = "int32_t",   [DGXT_OUT_UINT8] = "uint8_t", [DGXT_OUT_UINT16] = "uint16_t",
    [DGXT_OUT_UINT32] = "uint32_t", [DGXT_OUT_FLOAT] = "float",   [DGXT_OUT_BOOL] = "bool",
    [DGXT_OUT_INT64] = "int64_t",
};

static const char *out_type(const dgxt_tcmd_out_t *o)
{
    return o->kind == DGXT_OUT_REF ? o->type->ctype : out_types[o->kind];
}

/* the call that gives what a bound function gave as the result, or adds it to the result, without a reference */
static void put_result(FILE *f, const dgxt_tcmd_out_t *o, bool append)
{
    const char *how = append ? "append" : "return";
    if (o->kind == DGXT_OUT_FLOAT) fprintf(f, "dgx_tcl_%s_float(call, out_%s)", how, o->name);
    else if (o->kind == DGXT_OUT_INT64) fprintf(f, "dgx_tcl_%s_int64(call, out_%s)", how, o->name);
    else if (o->kind == DGXT_OUT_BOOL && !append) fprintf(f, "dgx_tcl_return_bool(call, out_%s)", o->name);
    else fprintf(f, "dgx_tcl_%s_int(call, (int32_t)out_%s)", how, o->name);
}

/*
 * The words of the kind proc of a command, read before its function is
 * called, as their reading may fail. The entry that cancels the command
 * reaches the function whatever the reading gives, none for a word that
 * names no procedure any more: the function lets go of what it holds.
 */
static void put_procs(FILE *f, const dgx_tcl_command_t *d)
{
    for (uint32_t j = 0; j < d->nwords; j++)
        if (d->words[j].kind == DGX_TCL_PROC || d->words[j].kind == DGX_TCL_METHOD)
            fprintf(f,
                    "    dgx_tcl_proc_t proc_%u;\n"
                    "    if (dgx_tcl_word_proc(call, &w[%u], &proc_%u) != DGX_TCL_OK && call->entry != DGX_TCL_ENTRY_CANCEL) return DGX_TCL_ERROR;\n",
                    j, j, j);
}

/*
 * The adapter of a command bound to a function of a library: the words of
 * the command and the pointers to what the function writes, in the order of
 * the line, then the code of a failure, and what it gives as the result of
 * the command.
 */
static void write_bind(FILE *f, const dgxt_tcmd_t *set, const dgxt_tcmd_cmd_t *d)
{
    const dgxt_tcmd_out_t *ret = NULL;
    cname_t                c;
    uint32_t               nargs = d->cmd.nwords, in = 0;
    fprintf(f, "\nstatic dgx_tcl_status_t adapt_%s(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)\n{\n", d->fname);
    if (!d->cmd.nwords) fputs("    (void)w;\n", f);
    if (!d->nouts && !d->errors) fputs("    (void)call;\n", f);
    put_procs(f, &d->cmd);
    for (uint32_t i = 0; i < d->nouts; i++) {
        const dgxt_tcmd_out_t *o = &d->outs[i];
        if (o->at == DGXT_OUT_RETURN) ret = o;
        else {
            fprintf(f, "    %s out_%s = 0;\n", out_type(o), o->name);
            nargs++;
        }
    }
    fputs("    ", f);
    if (ret) fprintf(f, "%s out_%s = ", out_type(ret), ret->name);
    else if (d->errors) fprintf(f, "%s code = ", d->errors->ctype);
    fprintf(f, "%s(", d->bind);
    for (uint32_t at = 0; at < nargs; at++) {
        const dgxt_tcmd_out_t *o = NULL;
        for (uint32_t i = 0; i < d->nouts; i++)
            if (d->outs[i].at == at) o = &d->outs[i];
        fputs(at ? ",\n        " : "\n        ", f);
        if (o) {
            fprintf(f, "&out_%s", o->name);
            continue;
        }
        const dgx_tcl_word_t *w = &d->cmd.words[in];
        if (w->kind == DGX_TCL_ANY) fprintf(f, "dgx_tcl_word_str(&w[%u]).text", in);
        else if (w->kind == DGX_TCL_PROC || w->kind == DGX_TCL_METHOD) fprintf(f, "proc_%u", in);
        else if (w->kind == DGX_TCL_REF) fprintf(f, "(%s)dgx_tcl_word_ref(&w[%u])", type_of(w->type)->ctype, in);
        else fprintf(f, "%s(&w[%u])", word_reads(w), in);
        in++;
    }
    fputs(");\n", f);
    if (d->errors) {
        /* the -errorcode: the class of the codes, the name of the errors in capitals, what names the code, and its number */
        c.n = 0;
        name_put(&c, d->errors->name, true);
        fprintf(f, "    if (code != %s) return dgx_tcl_error_code(call, %s(code), \"%s\", %s(code), (int32_t)code);\n", d->errors->ok,
                d->errors->text, c.s, d->errors->text);
    }
    if (d->nouts == 1 && d->outs[0].kind == DGXT_OUT_REF) {
        const dgxt_tcmd_out_t *o = &d->outs[0];
        type_desc(set, o->type, &c);
        fprintf(f, "    if (!out_%s) return dgx_tcl_error(call, DGX_TCL_LIT(\"%s gave no %s\"));\n", o->name, d->bind, o->type->desc.name);
        fprintf(f, "    return dgx_tcl_return_ref(call, &%s, (void *)out_%s);\n}\n", c.s, o->name);
        return;
    }
    if (d->nouts == 1) {
        fputs("    return ", f);
        put_result(f, &d->outs[0], false);
        fputs(";\n}\n", f);
        return;
    }
    /* several, as a list */
    for (uint32_t i = 0; i < d->nouts; i++) {
        fputs(i ? " ||\n        " : "    if (", f);
        put_result(f, &d->outs[i], true);
        fputs(" != DGX_TCL_OK", f);
    }
    if (d->nouts) fputs(")\n        return DGX_TCL_ERROR;\n", f);
    fputs("    return DGX_TCL_OK;\n}\n", f);
}

/* the entries of a table of commands */
static void put_commands(FILE *f, const dgxt_tcmd_cmd_t *const *sorted, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        const dgxt_tcmd_cmd_t *d = sorted[i];
        fputs("    {", f);
        put_literal(f, d->cmd.name);
        fputs(", ", f);
        put_text_or_null(f, d->cmd.sub);
        if (d->cmd.nwords) fprintf(f, ", words_%s", d->fname);
        else fputs(", NULL", f);
        fprintf(f, ", adapt_%s, 0x%08xu, %u},\n", d->fname, (unsigned)d->cmd.sig, d->cmd.nwords);
    }
}

/* whether a class is needed: a command kept makes its instances, its constructor or a subcommand of it is kept */
static bool class_needed(const dgxt_tcmd_t *set, const dgxt_tcmd_class_t *k)
{
    for (uint32_t j = 0; j < set->nisubs; j++)
        if (set->isubs[j].cmd.words[0].cls == &k->desc && instance_kept(&set->isubs[j].cmd)) return true;
    for (uint32_t i = 0; i < set->count; i++)
        for (uint32_t j = 0; j < set->cmds[i].cmd.nwords; j++)
            if (set->cmds[i].cmd.words[j].kind == DGX_TCL_NEW && set->cmds[i].cmd.words[j].cls == &k->desc && command_kept(&set->cmds[i].cmd))
                return true;
    return false;
}

/* the order of two commands by their names, then their subcommands, none first, as strcmp() orders them */
static int command_order(const void *a, const void *b)
{
    const dgx_tcl_command_t *x = &(*(const dgxt_tcmd_cmd_t *const *)a)->cmd, *y = &(*(const dgxt_tcmd_cmd_t *const *)b)->cmd;
    int                      c = strcmp(x->name, y->name);
    if (c || !x->sub || !y->sub) return c ? c : (x->sub != NULL) - (y->sub != NULL);
    return strcmp(x->sub, y->sub);
}

/* the kind of references of a set of a name, NULL when it has none */
static const dgxt_tcmd_type_t *type_named(const dgxt_tcmd_t *set, const char *name)
{
    for (uint32_t i = 0; i < set->ntypes; i++)
        if (!strcmp(set->types[i]->desc.name, name)) return set->types[i];
    return NULL;
}

/* the table of the words of a command, now or in an old description, words_ and name; its types and classes are those of the set */
static void put_words(FILE *f, const dgxt_tcmd_t *set, const char *name, const dgx_tcl_command_t *d)
{
    cname_t c;
    fprintf(f, "\n/* name, value of its own, words of an enum, type of a reference or class of an instance, kind, flags, number of words of "
               "an enum */\n");
    fprintf(f, "static const dgx_tcl_word_t words_%s[] = {\n", name);
    for (uint32_t j = 0; j < d->nwords; j++) {
        const dgx_tcl_word_t *w = &d->words[j];
        fputs("    {", f);
        put_literal(f, w->name);
        fputs(", ", f);
        put_text_or_null(f, w->def);
        fputs(", {", f);
        if (w->kind == DGX_TCL_ENUM) {
            size_t at = 0;
            for (uint32_t k = 0; k < w->nvalues; k++) {
                put_literal(f, w->values + at);
                fputs(" \"\\0\" ", f);
                at += strlen(w->values + at) + 1;
            }
        } else if (w->kind == DGX_TCL_REF) {
            type_desc(set, type_named(set, w->type->name), &c);
            fprintf(f, "&%s", c.s);
        } else if (w->kind == DGX_TCL_NEW || w->kind == DGX_TCL_SELF) {
            class_desc(set, &dgxt_tcmd_class(set, w->cls->name, strlen(w->cls->name))->desc, &c);
            fprintf(f, "&%s", c.s);
        } else fputs("NULL", f);
        fprintf(f, "}, %s, %u, %u},\n", kind_names[w->kind], w->flags, w->nvalues);
    }
    fputs("};\n", f);
}

/* ---- The old descriptions of the commands ------------------------------ */

/* the kind of a word as a description names it */
static const char *kind_text(const dgx_tcl_word_t *w, char buf[32])
{
    size_t n = 0;
    if (w->flags & DGX_TCL_WORD_FLAG) return "a flag";
    if (w->kind == DGX_TCL_REF) return w->type->name;
    for (const char *p = kind_names[w->kind] + strlen("DGX_TCL_"); *p && n < 31; p++)
        buf[n++] = (char)(*p >= 'A' && *p <= 'Z' ? *p - 'A' + 'a' : *p);
    buf[n] = 0;
    return buf;
}

/* whether a word of an old description can be given where the word now stands; else the reason in why */
static bool old_word_fits(const dgxt_tcmd_t *set, const dgxt_tcmd_t *old, const dgx_tcl_word_t *was, const dgx_tcl_word_t *w, char *why, size_t cap)
{
    char                    a[32], b[32];
    const dgxt_tcmd_enum_t *e = dgxt_tcmd_word_enum(set, w), *f = dgxt_tcmd_word_enum(old, was);
    bool                    same = was->kind == w->kind;
    if (w->kind == DGX_TCL_VALUE)
        same = was->kind == DGX_TCL_VALUE || was->kind == DGX_TCL_ANY || was->kind == DGX_TCL_INT || was->kind == DGX_TCL_FLOAT ||
               was->kind == DGX_TCL_LIST || was->kind == DGX_TCL_BYTES || was->kind == DGX_TCL_REF;
    if (was->kind == DGX_TCL_INT && w->kind == DGX_TCL_FLOAT) same = true;
    if (same && w->kind == DGX_TCL_REF) same = !strcmp(was->type->name, w->type->name);
    if (same && (w->kind == DGX_TCL_NEW || w->kind == DGX_TCL_SELF)) same = !strcmp(was->cls->name, w->cls->name);
    /* a member of an enum of numbers is written by its name, which another enum or a plain integer has not */
    if (same && (e || f)) same = e && f && !strcmp(e->name, f->name);
    if ((was->flags ^ w->flags) & (DGX_TCL_WORD_FLAG | DGX_TCL_WORD_INTS)) same = false;
    if (!same) {
        snprintf(why, cap, "the word \"%s\" was %s and is %s now", w->name, f ? f->name : kind_text(was, a), e ? e->name : kind_text(w, b));
        return false;
    }
    if (was->kind == DGX_TCL_REF && !type_named(set, was->type->name)) {
        snprintf(why, cap, "the type \"%s\" of the word \"%s\" is gone", was->type->name, w->name);
        return false;
    }
    if ((was->flags & DGX_TCL_WORD_OPTIONAL) && !(w->flags & DGX_TCL_WORD_OPTIONAL)) {
        snprintf(why, cap, "the word \"%s\" could be left out and has to be given now", w->name);
        return false;
    }
    if (w->kind != DGX_TCL_ENUM) return true;
    for (uint32_t i = 0, at = 0; i < was->nvalues; i++) {
        const char *value = was->values + at;
        bool        there = false;
        for (uint32_t j = 0, k = 0; j < w->nvalues; j++) {
            there = there || !strcmp(w->values + k, value);
            k += (uint32_t)strlen(w->values + k) + 1;
        }
        if (!there) {
            snprintf(why, cap, "\"%s\" is no word of the enum \"%s\" any more", value, w->name);
            return false;
        }
        at += (uint32_t)strlen(value) + 1;
    }
    return true;
}

/*
 * Where each word of a command now comes from in its old description,
 * which had to be written for this: the options by their names, the
 * others by their places. false with the reason in why when a call written
 * before would not mean the same.
 */
static bool old_words(const dgxt_tcmd_t *set, const dgxt_tcmd_t *old, const dgx_tcl_command_t *was, const dgx_tcl_command_t *d,
                      uint8_t from[DGX_TCL_WORDS_MAX], char *why, size_t cap)
{
    bool rest = false;
    memset(from, DGX_TCL_WORD_ADDED, DGX_TCL_WORDS_MAX);
    for (uint32_t i = 0, j = 0; i < was->nwords; i++) {
        const dgx_tcl_word_t *w = &was->words[i];
        uint32_t              k;
        if (w->kind == DGX_TCL_GIVEN) continue;
        if (w->flags & DGX_TCL_WORD_OPTION) {
            for (k = 0; k < d->nwords; k++)
                if ((d->words[k].flags & DGX_TCL_WORD_OPTION) && !strcmp(d->words[k].name, w->name)) break;
        } else {
            while (j < d->nwords && ((d->words[j].flags & DGX_TCL_WORD_OPTION) || d->words[j].kind == DGX_TCL_GIVEN))
                j++;
            k    = j++;
            rest = w->kind == DGX_TCL_ARGS;
        }
        if (k >= d->nwords) {
            snprintf(why, cap, "the word \"%s%s\" is gone", w->flags & DGX_TCL_WORD_OPTION ? "-" : "", w->name);
            return false;
        }
        if (!old_word_fits(set, old, w, &d->words[k], why, cap)) return false;
        from[k] = (uint8_t)i;
    }
    for (uint32_t k = 0; k < d->nwords; k++) {
        const dgx_tcl_word_t *w = &d->words[k];
        if (from[k] != DGX_TCL_WORD_ADDED || w->kind == DGX_TCL_GIVEN || (w->flags & DGX_TCL_WORD_OPTION)) continue;
        if (!(w->flags & DGX_TCL_WORD_OPTIONAL)) {
            snprintf(why, cap, "the new word \"%s\" has to be given", w->name);
            return false;
        }
        if (rest) {
            snprintf(why, cap, "the new word \"%s\" takes the place of a word of args", w->name);
            return false;
        }
    }
    return true;
}

/* the command, or the member of a class, now of the name of one of an old description; NULL when it is gone */
static const dgxt_tcmd_cmd_t *old_now(const dgxt_tcmd_t *set, const dgxt_tcmd_cmd_t *was)
{
    for (uint32_t i = 0; i < all_count(set); i++) {
        const dgxt_tcmd_cmd_t *d = all_at(set, i);
        if (is_isub(d) == is_isub(was) && !strcmp(d->cmd.name, was->cmd.name) && !d->cmd.sub == !was->cmd.sub &&
            (!d->cmd.sub || !strcmp(d->cmd.sub, was->cmd.sub)))
            return d;
    }
    return NULL;
}

/* whether modules compiled with the old descriptions run with the set: each thing they may use is there, and means the same */
static bool olds_fit(const dgxt_tcmd_t *set, const char *source)
{
    char    why[400];
    uint8_t from[DGX_TCL_WORDS_MAX];
    bool    ok = true;
    for (uint32_t k = 0; k < nolds; k++) {
        const dgxt_tcmd_t *old  = &olds[k].set;
        const char        *name = olds[k].name;
        for (uint32_t i = 0; i < all_count(old); i++) {
            const dgxt_tcmd_cmd_t *was = all_at(old, i), *d = old_now(set, was);
            const char            *what = is_isub(was) ? "subcommand of a class" : "command";
            const char            *sub = was->cmd.sub ? was->cmd.sub : "", *space = was->cmd.sub ? " " : "";
            if (!d) {
                fprintf(stderr, "%s:%u: the %s \"%s%s%s\" is gone from %s, and modules compiled with this file call it\n", name, (unsigned)was->line,
                        what, was->cmd.name, space, sub, source);
                ok = false;
            } else if (d->cmd.sig != was->cmd.sig && !old_words(set, old, &was->cmd, &d->cmd, from, why, sizeof why)) {
                fprintf(stderr, "%s:%u: the %s \"%s%s%s\" does not take the calls of modules compiled with %s:%u: %s\n", source, (unsigned)d->line,
                        what, was->cmd.name, space, sub, name, (unsigned)was->line, why);
                ok = false;
            }
        }
        /* a module has the numbers of the members of the enums, and of the fields of the owner */
        for (uint32_t i = 0; i < old->nenums; i++) {
            const dgxt_tcmd_enum_t *was = &old->enums[i], *e = dgxt_tcmd_enum(set, was->name, strlen(was->name));
            for (uint32_t m = 0; e && was->given && m < was->count; m++) {
                const dgxt_tcmd_const_t *member = &old->consts[was->first + m];
                bool                     there  = false;
                for (uint32_t j = 0; e->given && j < e->count; j++) {
                    const dgxt_tcmd_const_t *c = &set->consts[e->first + j];
                    there                      = there || (!strcmp(c->name, member->name) && dgxt_tcmd_same_value(&c->num, &member->num));
                }
                if (there) continue;
                fprintf(stderr, "%s:%u: the member \"%s\" of the enum \"%s\" is gone from %s or has another number, and modules compiled with this "
                                "file have the number\n",
                        name, (unsigned)member->line, member->name, was->name, source);
                ok = false;
            }
        }
        for (uint32_t i = 0; i < old->nstructs; i++) {
            const dgx_tcl_struct_t   *was = &old->structs[i].desc;
            const dgxt_tcmd_struct_t *st  = dgxt_tcmd_struct(set, was->name, strlen(was->name));
            for (uint32_t j = 0; j < was->count; j++) {
                bool there = false;
                for (uint32_t m = 0; st && m < st->desc.count; m++)
                    there = there || !strcmp(st->desc.fields[m].name, was->fields[j].name);
                if (there) continue;
                fprintf(stderr, "%s:%u: the field \"%s\" of the structure \"%s\" is gone from %s\n", name, (unsigned)old->structs[i].line,
                        was->fields[j].name, was->name, source);
                ok = false;
            }
        }
        for (uint32_t i = 0; i < old->nfields; i++)
            if (i >= set->nfields || strcmp(old->fields[i], set->fields[i])) {
                fprintf(stderr, "%s: the field \"%s\" of the owner is gone from %s or has another place, by which modules compiled with this file "
                                "read it\n",
                        name, old->fields[i], source);
                ok = false;
            }
        if (old->owner_nparams > set->owner_nparams) {
            fprintf(stderr, "%s:%u: the owner holds fewer variables of the classes in %s\n", name, (unsigned)old->owner_line, source);
            ok = false;
        }
    }
    return ok;
}

/* the entry of a command kept, or of a member of a class, in the tables of write_source() */
static void put_place(FILE *f, const dgxt_tcmd_t *set, const dgxt_tcmd_cmd_t *d)
{
    uint32_t at = 0;
    if (is_ctor(d)) {
        fprintf(f, "ctor_%s", d->cmd.name);
        return;
    }
    for (uint32_t i = 0; i < all_count(set); i++) {
        const dgxt_tcmd_cmd_t *e = all_at(set, i);
        if (is_isub(e) != is_isub(d) || is_ctor(e) || !any_kept(e) || (is_isub(d) && strcmp(e->cmd.name, d->cmd.name))) continue;
        at += command_order(&e, &d) < 0;
    }
    if (is_isub(d)) fprintf(f, "&subs_%s[%u]", d->cmd.name, (unsigned)at);
    else fprintf(f, "&commands[%u]", (unsigned)at);
}

/* the words and the adapters of the old descriptions of the commands kept, then their table; false when there are none */
static bool write_olds(FILE *f, const dgxt_tcmd_t *set)
{
    char     why[400], name[300];
    uint8_t  from[DGX_TCL_WORDS_MAX];
    uint32_t count = 0;
    /* the words and the adapters first, then the entries of the table that name them */
    for (int table = 0; table < 2; table++) {
        for (uint32_t k = 0; k < nolds; k++)
            for (uint32_t i = 0; i < all_count(&olds[k].set); i++) {
                const dgxt_tcmd_cmd_t *was = all_at(&olds[k].set, i), *d = old_now(set, was);
                bool                   made = !d || !any_kept(d) || d->cmd.sig == was->cmd.sig;
                /* the same description in an older file has its entry already */
                for (uint32_t j = 0; j < k && !made; j++)
                    for (uint32_t m = 0; m < all_count(&olds[j].set) && !made; m++) {
                        const dgxt_tcmd_cmd_t *e = all_at(&olds[j].set, m);
                        made                     = e->cmd.sig == was->cmd.sig && old_now(set, e) == d;
                    }
                if (made) continue;
                snprintf(name, sizeof name, "old%u_%s", (unsigned)k + 1, d->fname);
                if (table) {
                    if (!count++)
                        fputs("\n/* the old descriptions: name, subcommand, words, adapter, signature, number of words; a NULL ends them "
                              "*/\nstatic const dgx_tcl_command_t commands_old[] = {\n",
                              f);
                    fputs("    {", f);
                    put_literal(f, was->cmd.name);
                    fputs(", ", f);
                    put_text_or_null(f, was->cmd.sub);
                    if (was->cmd.nwords) fprintf(f, ", words_%s", name);
                    else fputs(", NULL", f);
                    fprintf(f, ", adapt_%s, 0x%08xu, %u},\n", name, (unsigned)was->cmd.sig, was->cmd.nwords);
                    continue;
                }
                old_words(set, &olds[k].set, &was->cmd, &d->cmd, from, why, sizeof why);
                if (was->cmd.nwords) put_words(f, set, name, &was->cmd);
                fprintf(f, "\n/* where each word comes from, %u for one added */\nstatic const uint8_t from_%s[] = {", DGX_TCL_WORD_ADDED, name);
                for (uint32_t j = 0; j < d->cmd.nwords; j++)
                    fprintf(f, "%s%u", j ? ", " : "", from[j]);
                fprintf(f, "};\n\nstatic dgx_tcl_status_t adapt_%s(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)\n{\n", name);
                fprintf(f, "    dgx_tcl_value_t laid[%u];\n    return dgx_tcl_call_old(call, w, ", d->cmd.nwords);
                if (was->cmd.nwords) fprintf(f, "words_%s", name);
                else fputs("NULL", f);
                fprintf(f, ", %u, ", was->cmd.nwords);
                put_place(f, set, d);
                fprintf(f, ", from_%s, laid);\n}\n", name);
            }
    }
    if (count) fputs("    {NULL, NULL, NULL, NULL, 0, 0},\n};\n", f);
    return count != 0;
}

/*
 * The C file: its initializers in order, without names, so that it builds
 * as C++ as well. The table holds the commands kept, command_kept(), and
 * only theirs are the adapters and the words, so that the linker leaves the
 * functions of the others out.
 */
static bool write_source(const dgxt_tcmd_t *set, const char *source, const char *header, const char *path)
{
    out_t    o;
    FILE    *f = out_open(&o, path);
    cname_t  c, c2;
    uint32_t count = 0;
    if (!f) return false;
    for (uint32_t i = 0; i < set->count; i++)
        count += command_kept(&set->cmds[i].cmd);
    fprintf(f, "/*\n * Made by dgx_tclc -H from %s: the tables of what it describes, and the adapters that\n", source);
    fprintf(f, " * call the functions of its commands with the words laid out. Edit that file, not this one.\n");
    if (count < set->count)
        fprintf(f, " * The table holds %u of the %u commands, those the modules of the build call or it keeps.\n", (unsigned)count,
                (unsigned)set->count);
    fprintf(f, " */\n");
    if (set->nstructs || set->owner_type) fputs("#include <stddef.h>\n", f);
    /* the header of each ready-made kind of codes of failure the bound functions return, once */
    for (uint32_t i = 0; i < set->count; i++) {
        const dgxt_tcmd_errors_t *e     = set->cmds[i].errors;
        bool                      first = e && e->header;
        for (uint32_t j = 0; first && j < i; j++)
            first = !set->cmds[j].errors || !set->cmds[j].errors->header || strcmp(set->cmds[j].errors->header, e->header);
        if (first) fprintf(f, "#include \"%s\"\n", e->header);
    }
    fprintf(f, "#include \"%s\"\n", header);
    if (set->nstructs) write_structs(f, set, source);
    if (set->ntypes) write_types(f, set, source);
    for (uint32_t i = 0; i < all_count(set); i++) {
        const dgxt_tcmd_cmd_t *d = all_at(set, i);
        if (!any_kept(d)) continue;
        if (d->cmd.nwords) {
            put_words(f, set, d->fname, &d->cmd);
        }
        if (d->bind) {
            write_bind(f, set, d);
            continue;
        }
        fprintf(f, "\nstatic dgx_tcl_status_t adapt_%s(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)\n{\n", d->fname);
        if (!d->cmd.nwords) fputs("    (void)w;\n", f);
        put_procs(f, &d->cmd);
        fprintf(f, "    return %s(call", d->fname);
        for (uint32_t j = is_ctor(d); j < d->cmd.nwords; j++) {
            const dgx_tcl_word_t *w = &d->cmd.words[j];
            fputs(",\n        ", f);
            if (w->kind == DGX_TCL_ENUM) {
                enum_type(set, d, w, &c);
                fprintf(f, "(%s)dgx_tcl_word_enum(&w[%u])", c.s, j);
            } else if (w->kind == DGX_TCL_VAR) fprintf(f, "dgx_tcl_word_var(call, &w[%u])", j);
            else if (w->kind == DGX_TCL_PROC || w->kind == DGX_TCL_METHOD) fprintf(f, "proc_%u", j);
            else if (w->kind == DGX_TCL_REF) fprintf(f, "(%s)dgx_tcl_word_ref(&w[%u])", type_of(w->type)->ctype, j);
            else if (w->kind == DGX_TCL_SELF) fprintf(f, "(%s)dgx_tcl_word_ref(&w[%u])", class_of(w->cls)->type->ctype, j);
            else fprintf(f, "%s(&w[%u])", word_reads(w), j);
        }
        fputs(");\n}\n", f);
    }
    if (!set->count && !set->nclasses) return out_close(&o);
    /* in the order of the names and subcommands, in which the interpreter finds a command by halving; the subcommands of the classes after */
    const dgxt_tcmd_cmd_t **sorted = malloc((all_count(set) ? all_count(set) : 1) * sizeof *sorted);
    if (!sorted) {
        fprintf(stderr, "out of memory\n");
        out_drop(&o);
        return false;
    }
    for (uint32_t i = 0, n = 0; i < set->count; i++)
        if (command_kept(&set->cmds[i].cmd)) sorted[n++] = &set->cmds[i];
    qsort(sorted, count, sizeof *sorted, command_order);
    if (count) {
        fprintf(f, "\n/* name, subcommand, words, adapter, signature, number of words: in the order of names and subcommands */\n");
        fprintf(f, "static const dgx_tcl_command_t commands[] = {\n");
        put_commands(f, sorted, count);
        fputs("};\n", f);
    } else fputs("\n/* no command of the set is kept */\n", f);
    /* each class, with the subcommands kept; the set lists those that a command or a subcommand kept needs */
    uint32_t needed = 0;
    for (uint32_t i = 0; i < set->nclasses; i++) {
        const dgxt_tcmd_class_t *k = set->classes[i];
        uint32_t                 n = 0;
        const dgxt_tcmd_cmd_t   *ctor = NULL;
        for (uint32_t j = 0; j < set->nisubs; j++) {
            if (set->isubs[j].cmd.words[0].cls != &k->desc || !instance_kept(&set->isubs[j].cmd)) continue;
            if (set->isubs[j].cmd.sub) sorted[n++] = &set->isubs[j];
            else ctor = &set->isubs[j];
        }
        qsort(sorted, n, sizeof *sorted, command_order);
        if (ctor) {
            fprintf(f, "\n/* the constructor of a %s: class, no subcommand, words, adapter, signature, number of words */\n", k->desc.name);
            fprintf(f, "static const dgx_tcl_command_t ctor_%s[] = {\n", k->desc.name);
            put_commands(f, &ctor, 1);
            fputs("};\n", f);
        }
        if (n) {
            fprintf(
                f,
                "\n/* the subcommands of a %s: class, subcommand, words, adapter, signature, number of words: in the order of the subcommands */\n",
                k->desc.name);
            fprintf(f, "static const dgx_tcl_command_t subs_%s[] = {\n", k->desc.name);
            put_commands(f, sorted, n);
            fputs("};\n", f);
        }
        /* the methods C calls on its objects: the names of the words of all of them, then the lines */
        uint32_t nwords = 0;
        for (uint32_t j = 0; j < k->desc.ncallbacks; j++)
            nwords += k->desc.callbacks[j].nwords;
        if (nwords) {
            fprintf(f, "\n/* the words of the methods C calls on a %s */\nstatic const char *const calls_%s_words[] = {", k->desc.name, k->desc.name);
            for (uint32_t j = 0, at = 0; j < k->desc.ncallbacks; j++)
                for (uint32_t w = 0; w < k->desc.callbacks[j].nwords; w++, at++) {
                    fputs(at ? ", " : "", f);
                    put_literal(f, k->desc.callbacks[j].words[w]);
                }
            fputs("};\n", f);
        }
        if (k->desc.ncallbacks) {
            fprintf(f, "\n/* the methods C calls on a %s: name, words, number of words */\nstatic const dgx_tcl_callback_line_t calls_%s[] = {\n",
                    k->desc.name, k->desc.name);
            for (uint32_t j = 0, at = 0; j < k->desc.ncallbacks; j++) {
                fputs("    {", f);
                put_literal(f, k->desc.callbacks[j].name);
                if (k->desc.callbacks[j].nwords)
                    fprintf(f, ", calls_%s_words + %u, %u},\n", k->desc.name, (unsigned)at, (unsigned)k->desc.callbacks[j].nwords);
                else fputs(", NULL, 0},\n", f);
                at += k->desc.callbacks[j].nwords;
            }
            fputs("};\n", f);
        }
        class_desc(set, &k->desc, &c);
        type_desc(set, k->type, &c2);
        fprintf(f,
                "\n/* name, type of the objects, subcommands, number of subcommands, constructor, methods C calls, their number */\n"
                "const dgx_tcl_class_t %s = {",
                c.s);
        put_literal(f, k->desc.name);
        if (n) fprintf(f, ", &%s, subs_%s, %u", c2.s, k->desc.name, (unsigned)n);
        else fprintf(f, ", &%s, NULL, 0", c2.s);
        if (ctor) fprintf(f, ", ctor_%s", k->desc.name);
        else fputs(", NULL", f);
        if (k->desc.ncallbacks) fprintf(f, ", calls_%s, %u};\n", k->desc.name, (unsigned)k->desc.ncallbacks);
        else fputs(", NULL, 0};\n", f);
        needed += class_needed(set, k);
    }
    free(sorted);
    if (needed) {
        fputs("\n/* the classes the commands and the subcommands kept make and have */\nstatic const dgx_tcl_class_t *const classes[] = {\n", f);
        for (uint32_t i = 0; i < set->nclasses; i++)
            if (class_needed(set, set->classes[i])) {
                class_desc(set, &set->classes[i]->desc, &c);
                fprintf(f, "    &%s,\n", c.s);
            }
        fputs("};\n", f);
    }
    if (set->owner_type) {
        /* the owner, with its parameters and the fields its scripts read */
        if (set->nfields) {
            fputs("\n/* the names of the fields of the owner the scripts read, by their numbers */\nstatic const char *const owner_fields[] = {", f);
            for (uint32_t i = 0; i < set->nfields; i++) {
                fputs(i ? ", " : "", f);
                put_literal(f, set->fields[i]);
            }
            fputs("};\n", f);
        }
        fprintf(f, "\n/* where the parameters lie in the owner, how many it holds, its fields, how they are read, how a parameter is written */\n");
        fprintf(f, "static const dgx_tcl_owner_t owner = {");
        if (set->owner_params) fprintf(f, "offsetof(%s, %s), %u, ", set->owner_type, set->owner_params, (unsigned)set->owner_nparams);
        else fputs("SIZE_MAX, 0, ", f);
        fprintf(f, "%u, %s, ", (unsigned)set->nfields, set->nfields ? "owner_fields" : "NULL");
        owner_fn(set, "field_get", &c);
        fprintf(f, "%s, ", set->nfields ? c.s : "NULL");
        owner_fn(set, "param_set", &c);
        fprintf(f, "%s};\n", set->owner_set ? c.s : "NULL");
    }
    bool old = write_olds(f, set);
    fprintf(f, "\nconst dgx_tcl_commands_t %scommands = {%s, %u, %s, %u%s%s};\n", set->prefix, count ? "commands" : "NULL", (unsigned)count,
            needed ? "classes" : "NULL", (unsigned)needed, set->owner_type ? ", &owner" : ", NULL", old ? ", commands_old" : ", NULL");
    return out_close(&o);
}

/* whether file of the set describes what C calls or reads: a command, a structure, references, a class, an owner or its fields */
static bool describes_c(const dgxt_tcmd_t *set, uint32_t file)
{
    for (uint32_t i = 0; i < all_count(set); i++)
        if (all_at(set, i)->file == file) return true;
    for (uint32_t i = 0; i < set->nstructs; i++)
        if (set->structs[i].file == file) return true;
    for (uint32_t i = 0; i < set->ntypes; i++)
        if (set->types[i]->file == file) return true;
    for (uint32_t i = 0; i < set->nclasses; i++)
        if (set->classes[i]->file == file) return true;
    return (set->owner_type && set->owner_file == file) || (set->nfields && set->fields_file == file);
}

/* the header of a file of constants and enums only, file among those of the set: its enums and its constants */
static bool write_const_header(const dgxt_tcmd_t *set, uint32_t file, const char *source, const char *path)
{
    out_t o;
    FILE *f = out_open(&o, path);
    if (!f) return false;
    fprintf(f, "/*\n * Made by dgx_tclc -H from %s: the constants and the enums it describes. Edit that file, not this one.\n */\n", source);
    fprintf(f, "#pragma once\n\n");
    write_number_enums(f, set, file);
    write_const_macros(f, set, file);
    return out_close(&o);
}

/*
 * dgx_tclc -H file [-o name]: all, when -c names other descriptions, the
 * set of them with the file, its number there at, which declares the enums
 * the words of the commands name and the file of constants gives members,
 * and the constants the values name.
 */
static int make_c(const char *source, const char *name, const dgxt_tcmd_t *all, uint32_t at)
{
    dgx_tcl_memory_t     memory = DGX_TCL_MEMORY_HEAP(0);
    dgxt_tcmd_t          set;
    dgxt_compile_error_t err;
    uint32_t             len;
    char                *text = read_text(source, &len);
    if (!text) return 1;
    dgxt_tcmd_init(&set, &memory);
    set.around = all;
    int status = 0;
    /* a file of constants: of the set of all, or read alone without -c; any other is made alone, with the others around it */
    const dgxt_tcmd_t *consts = all && !describes_c(all, at) ? all : NULL;
    uint32_t           file   = consts ? at : 0;
    if (!consts && !dgxt_tcmd_read(&set, source, text, len, &err)) {
        fprintf(stderr, "%s:%u: %s\n", source, (unsigned)err.line, err.text);
        status = 1;
    }
    if (!status && !consts && !describes_c(&set, 0) && (set.nconsts || set.nenums)) consts = &set;
    if (!status && consts) {
        names_t names = {0};
        bool    some  = false;
        for (uint32_t i = 0; i < consts->nconsts; i++)
            some = some || consts->consts[i].file == file;
        if (!some) fprintf(stderr, "%s: nothing described: no commands, no structures, no owner and no constants\n", source);
        else const_names(&names, consts, file, source);
        status = !some || names.failed;
        names_free(&names);
        char *h = status ? NULL : malloc(strlen(name ? name : source) + 7);
        if (!status && !h) {
            fprintf(stderr, "dgx_tclc: out of memory\n");
            status = 1;
        }
        if (h) {
            /* the name of the header: as given, or that of the file with _tcl, in the current folder */
            const char *b = strrchr(source, '/') ? strrchr(source, '/') + 1 : source, *dot = strrchr(b, '.');
            if (name) sprintf(h, "%s.h", name);
            else sprintf(h, "%.*s_tcl.h", dot ? (int)(dot - b) : (int)strlen(b), b);
            if (!write_const_header(consts, file, source, h)) status = 1;
            free(h);
        }
        dgxt_tcmd_free(&set);
        free(text);
        return status;
    }
    if (!status && set.nfields && !set.owner_type) {
        fprintf(stderr, "%s: the lines field describe the fields of an owner, which no line owner describes\n", source);
        status = 1;
    }
    if (!status && !set.count && !set.nstructs && !set.owner_type && !objects_described(&set)) {
        fprintf(stderr, "%s: nothing described: no commands, no structures and no owner\n", source);
        status = 1;
    }
    if (!status && !names_differ(&set, source)) status = 1;
    if (!status && !olds_fit(&set, source)) status = 1;
    /* the name of the files: as given, or that of the file of descriptions with _tcl, in the current folder */
    char *base = NULL;
    if (!status) {
        if (name) base = strdup(name);
        else {
            const char *b = strrchr(source, '/') ? strrchr(source, '/') + 1 : source, *dot = strrchr(b, '.');
            size_t      n = dot ? (size_t)(dot - b) : strlen(b);
            if ((base = malloc(n + 5))) {
                memcpy(base, b, n);
                strcpy(base + n, "_tcl");
            }
        }
    }
    if (!status && !base) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        status = 1;
    }
    if (!status) {
        size_t      n = strlen(base);
        char       *h = malloc(n + 3), *c = malloc(n + 3);
        const char *hname;
        if (!h || !c) {
            fprintf(stderr, "dgx_tclc: out of memory\n");
            status = 1;
        } else {
            sprintf(h, "%s.h", base);
            sprintf(c, "%s.c", base);
            hname = strrchr(h, '/') ? strrchr(h, '/') + 1 : h;
            if (!write_header(&set, source, h) || !write_source(&set, source, hname, c)) status = 1;
        }
        free(h);
        free(c);
    }
    free(base);
    dgxt_tcmd_free(&set);
    free(text);
    return status;
}

/* the libraries -m names: each read whole and opened as a loader opens it, in the order given */
typedef struct
{
    char       *bytes;
    dgxt_unit_t unit;
} library_t;

static library_t          *libraries;
static const dgxt_unit_t **units;
static uint32_t            nlibraries;

static void free_libraries(void)
{
    for (uint32_t i = 0; i < nlibraries; i++)
        free(libraries[i].bytes);
    free(libraries);
    free(units);
}

/* reads and opens a library; false with a message when it is no module */
static bool add_library(dgx_tcl_memory_t *memory, const char *name)
{
    uint32_t            len;
    dgxt_unit_error_t   why;
    library_t          *more = realloc(libraries, (nlibraries + 1) * sizeof *libraries);
    const dgxt_unit_t **all  = more ? realloc(units, (nlibraries + 1) * sizeof *units) : NULL;
    if (more) libraries = more;
    if (all) units = all;
    if (!more || !all) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        return false;
    }
    /* malloc() gives an address divisible by 4, as a module must lie at */
    library_t *l = &libraries[nlibraries];
    if (!(l->bytes = read_file(name, &len))) return false;
    if (!dgxt_unit_open(memory, &l->unit, l->bytes, len, &why)) {
        if (why.format)
            fprintf(stderr, "%s: the module is %s, of format %u, and this compiler makes format %u: compile it again\n", name, why.what,
                    (unsigned)why.format, (unsigned)DGXT_VERSION);
        else
            fprintf(stderr, "%s: not a module this compiler can read: %s\n", name, why.what);
        free(l->bytes);
        return false;
    }
    /* the units point into libraries, which may move as it grows: they are pointed to once all are read */
    nlibraries++;
    return true;
}

/* ---- Variables nothing gives a value ----------------------------------- */

/* the bodies of the procedures, each by its block: the last pass of the compiler over the files tells of the blocks of the module */
typedef struct
{
    uint32_t file, from, to;
    bool     known, finds;
} body_t;

typedef struct
{
    body_t  *items;
    uint32_t cap;
    bool     failed;
} bodies_t;

/* opts.bodies of the compiler */
static void add_body(void *arg, uint32_t block, uint32_t file, uint32_t from, uint32_t to, bool finds)
{
    bodies_t *b = arg;
    if (block >= b->cap) {
        uint32_t cap  = block * 2 + 16;
        body_t  *more = realloc(b->items, cap * sizeof *more);
        if (!more) {
            b->failed = true;
            return;
        }
        memset(more + b->cap, 0, (cap - b->cap) * sizeof *more);
        b->items = more;
        b->cap   = cap;
    }
    b->items[block] = (body_t){file, from, to, true, finds};
}

static bool name_byte(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || (unsigned char)ch >= 0x80;
}

/*
 * The next place from at on, up to end, where text has the name as a whole
 * word, out of comments: read, $name or ${name}, or else. An option of its
 * name, -name, is no place of it, nor is a dollar after a backslash. end
 * when there is none.
 */
static uint32_t name_next(const char *text, uint32_t at, uint32_t end, const char *name, uint32_t len, bool read)
{
    for (uint32_t i = at; len && i + len <= end; i++) {
        if (memcmp(text + i, name, len) || (i && name_byte(text[i - 1])) || (i + len < end && name_byte(text[i + len]))) continue;
        uint32_t dollar = i && text[i - 1] == '{' ? i - 1 : i, line = i;
        bool     is     = dollar && text[dollar - 1] == '$' && !(dollar > 1 && text[dollar - 2] == '\\');
        if (is != read) continue;
        if (!read && i > 1 && text[i - 1] == '-' && (text[i - 2] == ' ' || text[i - 2] == '\t' || text[i - 2] == '\n')) continue;
        while (line && text[line - 1] != '\n')
            line--;
        while (text[line] == ' ' || text[line] == '\t')
            line++;
        if (text[line] != '#') return i;
    }
    return end;
}

/* the changes that make one name of the other: a byte put in, left out or in place of another, or two changed over */
static uint32_t name_distance(const char *a, size_t la, const char *b, size_t lb)
{
    uint32_t d[3][66];
    if (la > 64 || lb > 64) return UINT32_MAX;
    for (size_t j = 0; j <= lb; j++)
        d[0][j] = (uint32_t)j;
    for (size_t i = 1; i <= la; i++) {
        uint32_t *row = d[i % 3], *up = d[(i + 2) % 3], *above = d[(i + 1) % 3];
        row[0] = (uint32_t)i;
        for (size_t j = 1; j <= lb; j++) {
            uint32_t least = up[j - 1] + (a[i - 1] != b[j - 1]);
            if (up[j] + 1 < least) least = up[j] + 1;
            if (row[j - 1] + 1 < least) least = row[j - 1] + 1;
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1] && above[j - 2] + 1 < least) least = above[j - 2] + 1;
            row[j] = least;
        }
    }
    return d[la % 3][lb];
}

/* the name most like one, of those near it */
typedef struct
{
    const char *name;
    size_t      len;
    uint32_t    least; /* one more than the changes allowed at first, then those of near */
    const char *near;
    size_t      nlen;
} like_t;

static void like(like_t *k, const char *name, size_t len)
{
    uint32_t d = name_distance(k->name, k->len, name, len);
    if (!d || d >= k->least) return;
    k->least = d;
    k->near  = name;
    k->nlen  = len;
}

/* the names the lines const and variable of a file give, wherever they lie */
static void like_given(like_t *k, const dgxt_source_t *file)
{
    for (uint32_t i = 0; i < file->len;) {
        uint32_t end = i, at = i, from;
        while (end < file->len && file->text[end] != '\n')
            end++;
        i = end + 1;
        while (at < end && (file->text[at] == ' ' || file->text[at] == '\t'))
            at++;
        bool one = end - at > 6 && !memcmp(file->text + at, "const ", 6), all = end - at > 9 && !memcmp(file->text + at, "variable ", 9);
        if (!one && !all) continue;
        at += one ? 6 : 9;
        do {
            while (at < end && !name_byte(file->text[at]))
                at++;
            for (from = at; at < end && name_byte(file->text[at]);)
                at++;
            if (at > from) like(k, file->text + from, at - from);
        } while (all && at < end);
    }
}

/* whether a block reads or writes local slot as a variable of the object of its method */
static bool slot_of_object(const dgxt_unit_t *u, uint32_t block, uint32_t slot)
{
    const uint8_t *code = dgxt_unit_code(u, block);
    uint32_t       size = u->blocks[block].size;
    dgxt_insn_t    in;
    for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len)
        if (in.op == DGXT_I_OBJVAR && code[pc + 1] == slot) return true;
    return false;
}

/*
 * Whether a body that reaches the variables of its caller names one: with
 * uplevel 1 {set name 1}, upvar 1 name x or tailcall set name 1 it may
 * give a value to that of a procedure that calls it.
 */
static bool caller_named(const bodies_t *bodies, const dgxt_source_t *files, const char *name, uint32_t len)
{
    for (uint32_t i = 0; i < bodies->cap; i++) {
        const body_t *b = &bodies->items[i];
        if (!b->known) continue;
        const char *text = files[b->file].text;
        bool        up   = name_next(text, b->from, b->to, "uplevel", 7, false) != b->to || name_next(text, b->from, b->to, "upvar", 5, false) != b->to ||
                  name_next(text, b->from, b->to, "tailcall", 8, false) != b->to;
        if (up && name_next(text, b->from, b->to, name, len, false) != b->to) return true;
    }
    return false;
}

/*
 * A warning of each variable a procedure or a method reads and nothing in
 * it gives a value or names otherwise: a name written wrong, as a rule. A
 * name that stands in the body without a dollar, as that of set, or of a
 * procedure that links to it by upvar, may have one, and so may one a
 * procedure of the files names in its caller, and any where the body names
 * variables by values known only when it runs.
 */
static void warn_unset(const dgxt_unit_t *u, const bodies_t *bodies, const dgxt_source_t *files, uint32_t nfiles, const dgxt_tcmd_t *cmds)
{
    for (uint32_t bi = 0; bi < u->head->nblocks && bi < bodies->cap; bi++) {
        const body_t       *b     = &bodies->items[bi];
        const dgxt_block_t *blk   = &u->blocks[bi];
        const uint16_t     *names = dgxt_block_locals(u, blk);
        if (!b->known || b->finds || blk->kind != DGXT_BLOCK_PROC) continue;
        for (uint32_t i = blk->nparams; i < blk->nlocals; i++) {
            if (names[i] == DGXT_NONE16) continue;
            const dgxt_ustr_t *s    = dgxt_unit_str(u, names[i]);
            const char        *name = dgxt_ustr_bytes(s), *text = files[b->file].text;
            uint32_t           at   = name_next(text, b->from, b->to, name, s->len, true), line = 1;
            if (at == b->to || name_next(text, b->from, b->to, name, s->len, false) != b->to || slot_of_object(u, bi, i) ||
                caller_named(bodies, files, name, s->len))
                continue;
            for (uint32_t k = 0; k < at; k++)
                line += text[k] == '\n';
            like_t near = {.name = name, .len = s->len, .least = s->len < 3 ? 1 : s->len < 5 ? 2 : 3};
            for (uint32_t k = 0; k < blk->nlocals; k++)
                if (names[k] != DGXT_NONE16) {
                    const dgxt_ustr_t *o     = dgxt_unit_str(u, names[k]);
                    const char        *other = dgxt_ustr_bytes(o);
                    /* not another name nothing gives a value */
                    if (k < blk->nparams || slot_of_object(u, bi, k) || name_next(text, b->from, b->to, other, o->len, false) != b->to)
                        like(&near, other, o->len);
                }
            for (uint32_t k = 0; k < cmds->nconsts; k++)
                like(&near, cmds->consts[k].name, strlen(cmds->consts[k].name));
            for (uint32_t k = 0; k < nfiles; k++)
                like_given(&near, &files[k]);
            fprintf(stderr, "%s:%u: warning: no value is given to the variable \"%.*s\" in this procedure", files[b->file].name, (unsigned)line,
                    (int)s->len, name);
            if (near.near) fprintf(stderr, "; did you mean \"%.*s\"?", (int)near.nlen, near.near);
            fputc('\n', stderr);
        }
    }
}

/* ---- What a module calls, -u ------------------------------------------ */

/* the calls of a module by names known only at run time, file:line each, and the lines of -u */
typedef struct
{
    const dgxt_source_t *files;
    texts_t              named, calls;
} calls_t;

/* opts.by_name of the compiler */
static void by_name(void *arg, const char *name, size_t len, const char *sub, size_t slen, uint32_t file, uint32_t line)
{
    calls_t *k = arg;
    char     text[600];
    if (!name) {
        snprintf(text, sizeof text, "%s:%u", k->files[file].name, (unsigned)line);
        texts_add(&k->named, text);
    } else if (dgxt_core_find(name, len) >= 0) {
        snprintf(text, sizeof text, "core %.*s", (int)len, name);
        texts_add(&k->calls, text);
    } else {
        snprintf(text, sizeof text, "command %.*s%s%.*s", (int)len, name, sub ? " " : "", (int)slen, sub ? sub : "");
        texts_add(&k->calls, text);
    }
}

/* opts.by_instance of the compiler: a subcommand of a class, or any of them */
static void by_instance(void *arg, const char *cls, size_t len, const char *sub, size_t slen, uint32_t file, uint32_t line)
{
    calls_t *k = arg;
    char     text[600];
    (void)file;
    (void)line;
    snprintf(text, sizeof text, "instance %.*s%s%.*s", (int)len, cls, sub ? " " : "", (int)slen, sub ? sub : "");
    texts_add(&k->calls, text);
}

/* the core commands the code of a module calls and the commands in C it names, added to the lines of -u */
static void module_calls(const dgxt_unit_t *u, calls_t *k)
{
    dgxt_insn_t in;
    char        text[600];
    for (uint32_t bi = 0; bi < u->head->nblocks; bi++) {
        const uint8_t *code = dgxt_unit_code(u, bi);
        uint32_t       size = u->blocks[bi].size;
        for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len)
            if (dgxt_op_core(in.op, in.a) != DGXT_CORE_COUNT) {
                snprintf(text, sizeof text, "core %s", dgxt_core[dgxt_op_core(in.op, in.a)].name);
                texts_add(&k->calls, text);
                /* uptime us, or uptime with more than one word after the option, may give an int64_t, which int64_t keeps in the build */
                if (in.a == DGXT_CORE_UPTIME && (in.op == DGXT_I_INVOKE_CORE_X || (in.op == DGXT_I_INVOKE_CORE && in.b && in.b != 2)))
                    texts_add(&k->calls, "core int64_t");
            }
    }
    /* a class with variables in the owner, or a method that reads fields, needs what runs the fields of an owner; a class, what runs classes */
    bool owner = false;
    for (uint32_t i = 0; i < u->head->nnames; i++)
        owner = owner || u->names[i].kind == DGXT_NAME_FIELD;
    for (uint32_t i = 0; i < u->head->nclasses; i++)
        owner = owner || (u->classes[i].nparams && !(u->classes[i].flags & DGXT_CLASS_OBJECTS));
    if (owner) texts_add(&k->calls, "owner");
    if (u->head->nclasses) texts_add(&k->calls, "classes");
    /* objects a script makes, of a class of the module or of a class in C, need what runs the objects */
    for (uint32_t i = 0; i < u->head->nclasses; i++)
        if (u->classes[i].flags & DGXT_CLASS_OBJECTS) texts_add(&k->calls, "objects");
    /* a class below a class in C needs what runs such classes, and the methods that class calls, when it has lines callback */
    for (uint32_t i = 0; i < u->head->nclasses; i++)
        if (u->classes[i].flags & DGXT_CLASS_BASE_C) {
            const dgxt_ustr_t *ctor = dgxt_unit_str(u, u->names[u->classes[i].base].name);
            snprintf(text, sizeof text, "below %.*s", (int)ctor->len, dgxt_ustr_bytes(ctor));
            texts_add(&k->calls, text);
        }
    for (uint32_t i = 0; i < u->head->nnames; i++)
        if ((u->names[i].kind == DGXT_NAME_COMMAND && u->names[i].sig) || u->names[i].kind == DGXT_NAME_METHOD) {
            const dgxt_ustr_t *name = dgxt_unit_str(u, u->names[i].name);
            /* the constructor of a class in C, named by the class alone */
            bool ctor = u->names[i].kind == DGXT_NAME_METHOD && !memchr(dgxt_ustr_bytes(name), ' ', name->len);
            snprintf(text, sizeof text, "%s %.*s",
                     ctor                                   ? "constructor"
                     : u->names[i].kind == DGXT_NAME_METHOD ? "instance"
                                                            : "command",
                     (int)name->len, dgxt_ustr_bytes(name));
            texts_add(&k->calls, text);
            if (ctor) texts_add(&k->calls, "objects");
        }
}

/*
 * Whether a name of -k is one a call can reach: ALL, a command of the core
 * or in C, a command in C with its subcommand, a procedure of the module
 * or of its libraries, or a class of the module. A misspelt name would
 * keep nothing.
 */
static bool kept_known(const char *name, const dgxt_tcmd_t *cmds, const dgxt_unit_t *u)
{
    const char *space = strchr(name, ' ');
    size_t      len   = strlen(name);
    if (!strcmp(name, "ALL") || !strcmp(name, "CORE") || dgxt_core_find(name, len) >= 0 || dgxt_tcmd_named(cmds, name, len, NULL) ||
        dgxt_tcmd_class(cmds, name, len))
        return true;
    if (space && (dgxt_tcmd_find(cmds, name, (size_t)(space - name), space + 1, strlen(space + 1)) ||
                  dgxt_tcmd_isub(cmds, name, (size_t)(space - name), space + 1, strlen(space + 1))))
        return true;
    if (dgxt_unit_proc_find(u, name, len) >= 0) return true;
    /* a class, which KEEP names for the program to find it by its name */
    for (uint32_t i = 0; i < u->head->nclasses; i++)
        if (u->classes[i].name != DGXT_NONE16 && dgxt_unit_str(u, u->classes[i].name)->len == len &&
            !memcmp(dgxt_ustr_bytes(dgxt_unit_str(u, u->classes[i].name)), name, len))
            return true;
    for (uint32_t i = 0; i < nlibraries; i++)
        if (dgxt_unit_proc_find(&libraries[i].unit, name, len) >= 0) return true;
    return false;
}

/* writes the lines of -u, in order; false with a message when it cannot */
static bool write_calls(calls_t *k, const char *path)
{
    out_t o;
    FILE *f = out_open(&o, path);
    if (!f) return false;
    if (k->calls.count) qsort(k->calls.items, k->calls.count, sizeof *k->calls.items, text_order);
    for (uint32_t i = 0; i < k->calls.count; i++)
        fprintf(f, "%s\n", k->calls.items[i]);
    return out_close(&o);
}

/* ---- The table of the build, -T --------------------------------------- */

/* a file of descriptions -c names, with what -i and -n tell of its set */
typedef struct
{
    const char *name;
    const char *init;
    bool        manual;
} described_t;

#define CORE_FUNCTION(core, name, usage, min, max, flags, function) [DGXT_CORE_##core] = {"DGXT_CORE_" #core, #function},
static const struct
{
    const char *index, *function;
} core_functions[DGXT_CORE_COUNT] = {DGXT_CORES(CORE_FUNCTION, DGXT_CORE_NONE)};

/* the C file of -T: the functions of the core commands kept, and the sets dgx_tcl_init() adds; all: the set of all the files */
static int make_table(const char *path, const described_t *files, uint32_t nfiles, const dgxt_tcmd_t *all)
{
    dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
    out_t            o;
    FILE            *f;
    uint32_t         nsets  = 0;
    int              status = 0;
    /* the fields of an owner: for a module with classes with variables, for the compiler on the chip, and in a build that keeps all; the classes so
     */
    bool owner   = !reduced || texts_has(&kept, "ALL") || texts_has(&kept, "CORE") || texts_has(&used, "owner");
    bool classes = !reduced || texts_has(&kept, "ALL") || texts_has(&kept, "CORE") || texts_has(&used, "classes");
    /* the objects a script makes: for a module that makes them, and those the owner of the build keeps all for */
    bool objects = !reduced || texts_has(&kept, "ALL") || texts_has(&kept, "CORE") || texts_has(&used, "objects");
    /* the classes below classes in C, and the methods C calls, for a module that has such classes, as above */
    bool cbase = !reduced || texts_has(&kept, "ALL") || texts_has(&kept, "CORE");
    bool calls = cbase;
    for (uint32_t i = 0; i < used.count && !cbase; i++)
        cbase = !strncmp(used.items[i], "below ", 6);
    if (!(f = out_open(&o, path))) return 1;
    fputs("/*\n * Made by dgx_tclc -T: the core commands the modules of the build call, and the sets of commands in C\n"
          " * that dgx_tcl_init() adds, those whose commands they call. See src/tcl/dgx_tcl_build.h of DGX. Do not edit.\n */\n",
          f);
    fputs("#include \"dgx_tcl_build.h\"\n\nconst dgxt_core_fn_t dgxt_core_fns[DGXT_CORE_COUNT] = {\n", f);
    for (int i = 0; i < DGXT_CORE_COUNT; i++)
        if (core_functions[i].function && core_kept(i)) fprintf(f, "    [%s] = %s,\n", core_functions[i].index, core_functions[i].function);
    fputs("};\n", f);
    /* each set on its own, for its prefix and its commands */
    char **tables = calloc(nfiles ? nfiles : 1, sizeof *tables);
    if (!tables) abort();
    for (uint32_t i = 0; i < nfiles && !status; i++) {
        dgxt_tcmd_t          set;
        dgxt_compile_error_t err;
        uint32_t             len, count = 0;
        char                *text = read_text(files[i].name, &len);
        if (!text) {
            status = 1;
            break;
        }
        dgxt_tcmd_init(&set, &memory);
        set.around = all;
        if (!dgxt_tcmd_read(&set, files[i].name, text, len, &err)) {
            fprintf(stderr, "%s:%u: %s\n", files[i].name, (unsigned)err.line, err.text);
            status = 1;
        }
        for (uint32_t j = 0; !status && j < set.count; j++)
            count += command_kept(&set.cmds[j].cmd);
        for (uint32_t j = 0; !status && j < set.nisubs; j++)
            count += instance_kept(&set.isubs[j].cmd);
        if (!status && count && !files[i].manual) {
            size_t n = strlen(set.prefix) + 9;
            if (!(tables[i] = malloc(n))) abort();
            snprintf(tables[i], n, "%scommands", set.prefix);
            fprintf(f, "\n/* %s */\nextern const dgx_tcl_commands_t %s;\n", files[i].name, tables[i]);
            if (files[i].init) fprintf(f, "dgx_tcl_status_t %s(dgx_tcl_t *tcl);\n", files[i].init);
            nsets++;
        }
        /*
         * a set with an owner keeps what runs the fields of an owner; one whose class of objects KEEP names, what runs the
         * objects and the classes below it, and the methods it calls; a class with lines callback that a class of a
         * module is below, those methods
         */
        owner = owner || set.owner_type;
        for (uint32_t j = 0; !status && j < set.nclasses; j++) {
            const dgx_tcl_class_t *k = &set.classes[j]->desc;
            char                   below[300];
            snprintf(below, sizeof below, "below %s", k->name);
            bool keep = k->ctor && texts_has(&kept, k->name);
            objects   = objects || keep;
            cbase     = cbase || keep;
            calls     = calls || (k->ncallbacks && (keep || texts_has(&used, below)));
        }
        dgxt_tcmd_free(&set);
        free(text);
    }
    const char *kept_owner = owner ? "&dgxt_owner_ops" : "NULL", *kept_classes = classes ? "&dgxt_class_ops" : "NULL";
    const char *kept_objects = objects ? "&dgxt_object_ops" : "NULL", *kept_cbase = cbase ? "&dgxt_cbase_ops" : "NULL";
    const char *kept_calls = calls ? "&dgxt_call_ops" : "NULL";
    if (nsets) {
        fputs("\n/* the table of a set, and the function that adds it; without one it is added with no ctx */\n"
              "static const dgxt_build_set_t sets[] = {\n",
              f);
        for (uint32_t i = 0; i < nfiles; i++)
            if (tables[i]) fprintf(f, "    {&%s, %s},\n", tables[i], files[i].init ? files[i].init : "NULL");
        fprintf(f, "};\n\nconst dgxt_build_t dgxt_build = {sets, %u, %s, %s, %s, %s, %s};\n", (unsigned)nsets, kept_owner, kept_classes, kept_objects,
                kept_cbase, kept_calls);
    } else
        fprintf(f, "\nconst dgxt_build_t dgxt_build = {NULL, 0, %s, %s, %s, %s, %s};\n", kept_owner, kept_classes, kept_objects, kept_cbase,
                kept_calls);
    for (uint32_t i = 0; i < nfiles; i++)
        free(tables[i]);
    free(tables);
    if (status) out_drop(&o);
    else if (!out_close(&o)) status = 1;
    return status;
}

/* reads a file of descriptions into the set; false with its error printed */
static bool read_described(dgxt_tcmd_t *set, const char *name)
{
    uint32_t             len;
    char                *text = read_text(name, &len);
    dgxt_compile_error_t err;
    if (!text) return false;
    bool ok = dgxt_tcmd_read(set, name, text, len, &err);
    /* the file is among those of the set unless memory ran out before it was */
    if (!ok) fprintf(stderr, "%s:%u: %s\n", err.file < set->nfiles ? set->files[err.file] : name, (unsigned)err.line, err.text);
    free(text);
    return ok;
}

/*
 * Reads the files of descriptions of a build into the set, in the order
 * given; a file that names an enum or a constant of a later one is read
 * after it. *last is the number of the last of names among the files of
 * the set, whose prefix the set then has. false with the error of the first
 * that cannot be read.
 */
static bool read_all_described(dgxt_tcmd_t *set, const char *const *names, uint32_t n, uint32_t *last)
{
    struct
    {
        const char *name;
        char       *text;
        uint32_t    len;
        const char *prefix; /* the first of the file, in the memory of the set */
    }                *files  = calloc(n ? n : 1, sizeof *files);
    uint32_t         *order  = calloc(n ? n : 1, sizeof *order);
    dgx_tcl_memory_t *memory = set->m;
    uint32_t          done = 0, failed = 0; /* the files read, and those after them that cannot be read next */
    bool              ok = files && order;
    if (!ok) fprintf(stderr, "dgx_tclc: out of memory\n");
    for (uint32_t i = 0; ok && i < n; i++) {
        files[i].name = names[i];
        order[i]      = i;
        ok            = (files[i].text = read_text(names[i], &files[i].len)) != NULL;
    }
    while (ok && done < n) {
        dgxt_compile_error_t err;
        uint32_t             at = order[done];
        if (dgxt_tcmd_read(set, files[at].name, files[at].text, files[at].len, &err)) {
            files[at].prefix = set->prefix;
            done++;
            failed = 0;
            continue;
        }
        /* each of the rest failed after the same files, and the first of them again */
        if (failed == n - done || done + 1 == n) {
            /* the file is among those of the set unless memory ran out before it was */
            fprintf(stderr, "%s:%u: %s\n", err.file < set->nfiles ? set->files[err.file] : files[at].name, (unsigned)err.line, err.text);
            ok = false;
            break;
        }
        failed++;
        memmove(order + done, order + done + 1, (n - done - 1) * sizeof *order);
        order[n - 1] = at;
        /* the set keeps what it read of the file that failed: those before it are read anew */
        dgxt_tcmd_free(set);
        dgxt_tcmd_init(set, memory);
        for (uint32_t i = 0; ok && i < done; i++) {
            ok                     = dgxt_tcmd_read(set, files[order[i]].name, files[order[i]].text, files[order[i]].len, &err);
            files[order[i]].prefix = set->prefix;
        }
        if (!ok) fprintf(stderr, "dgx_tclc: %s\n", err.text);
    }
    for (uint32_t i = 0; ok && i < n; i++)
        if (order[i] == n - 1) *last = i;
    if (ok && n) set->prefix = files[n - 1].prefix;
    for (uint32_t i = 0; files && i < n; i++)
        free(files[i].text);
    free(files);
    free(order);
    return ok;
}

/* reads a file of -O, one of a build whose other files are around; false with a message */
static bool add_old(dgx_tcl_memory_t *memory, const char *name, const dgxt_tcmd_t *around)
{
    old_t *more = realloc(olds, (nolds + 1) * sizeof *olds);
    if (!more) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        return false;
    }
    olds             = more;
    olds[nolds].name = name;
    dgxt_tcmd_init(&olds[nolds].set, memory);
    olds[nolds].set.around = around;
    return read_described(&olds[nolds++].set, name);
}

static void free_olds(void)
{
    for (uint32_t i = 0; i < nolds; i++)
        dgxt_tcmd_free(&olds[i].set);
    free(olds);
}

/* ---- Places of an error back into lines: -w ---------------------------- */

/* a place turned into a line: the file as the module names it, the path it was read from, the line */
typedef struct
{
    char    *file, *path;
    uint32_t line;
} place_t;

typedef struct
{
    place_t *items;
    uint32_t count, cap;
} places_t;

static char *copy_of(const char *text, size_t len)
{
    char *s = malloc(len + 1);
    if (!s) abort();
    memcpy(s, text, len);
    s[len] = 0;
    return s;
}

static void add_place(void *arg, const char *file, size_t flen, const char *path, size_t plen, uint32_t line)
{
    places_t *ps = arg;
    if (ps->count == ps->cap) {
        ps->cap         = ps->cap ? ps->cap * 2 : 16;
        place_t *larger = realloc(ps->items, ps->cap * sizeof *larger);
        if (!larger) abort();
        ps->items = larger;
    }
    ps->items[ps->count++] = (place_t){copy_of(file, flen), copy_of(path, plen), line};
}

/*
 * prints line n of a file, from 1, its spaces and tabs before it left out, after a space: nothing when it is not there. A
 * line ends as the compiler read it: at LF, CR LF or a CR alone.
 */
static void print_line(const char *path, uint32_t n)
{
    FILE *f = *path ? fopen(path, "rb") : NULL;
    if (!f) return;
    uint32_t at = 1;
    int      c;
    while (at < n && (c = fgetc(f)) != EOF) {
        if (c == '\r') {
            if ((c = fgetc(f)) != '\n' && c != EOF) ungetc(c, f);
            c = '\n';
        }
        at += c == '\n';
    }
    bool begun = false;
    while (at == n && (c = fgetc(f)) != EOF && c != '\n' && c != '\r') {
        if (!begun && (c == ' ' || c == '\t')) continue;
        if (!begun) putchar(' ');
        begun = true;
        putchar(c);
    }
    fclose(f);
}

/*
 * -w: the text of an error, from a file or the standard input, with the
 * places a module without lines gives turned into lines by the tables of
 * lines of the modules, then each place as file:line: and the text of that
 * line when its file is there.
 */
static int where(dgx_tcl_memory_t *memory, const texts_t *names, const char *input)
{
    int                 status  = 0;
    dgxt_line_table_t **tables  = calloc(names->count, sizeof *tables);
    uint32_t            ntables = 0, len;
    if (!tables) abort();
    for (uint32_t i = 0; i < names->count && !status; i++) {
        char  why[96];
        char *text = read_file(names->items[i], &len);
        if (!text) status = 1;
        else if (!(tables[ntables] = dgxt_lines_read(memory, text, len, why, sizeof why))) {
            fprintf(stderr, "%s: %s\n", names->items[i], why);
            status = 1;
        } else ntables++;
        free(text);
    }
    char    *text = NULL;
    places_t ps   = {0};
    if (!status) text = input ? read_file(input, &len) : read_stream(stdin, "the standard input", &len);
    if (!text) status = 1;
    else {
        dgxt_lines_resolve(tables, ntables, text, len, put_stdout, NULL, add_place, &ps);
        if (ps.count && len && text[len - 1] != '\n') putchar('\n');
    }
    for (uint32_t i = 0; i < ps.count; i++) {
        printf("%s:%u:", ps.items[i].file, (unsigned)ps.items[i].line);
        print_line(ps.items[i].path, ps.items[i].line);
        putchar('\n');
        free(ps.items[i].file);
        free(ps.items[i].path);
    }
    free(ps.items);
    free(text);
    for (uint32_t i = 0; i < ntables; i++)
        dgxt_lines_free(tables[i]);
    free(tables);
    return status;
}

/* ---- Tables of lines beside a module: -l ------------------------------- */

static void put_file(void *arg, const char *text, size_t len)
{
    fwrite(text, 1, len, arg);
}

/* the path a file of a script was read from, whole: as given when it is, else after the current folder */
static char *full_path(const char *name)
{
    char   dir[4096];
    size_t n = strlen(name);
    if (name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':') || !getcwd(dir, sizeof dir)) return copy_of(name, n);
    size_t d    = strlen(dir);
    char  *path = malloc(d + n + 2);
    if (!path) abort();
    memcpy(path, dir, d);
    path[d] = '/';
    memcpy(path + d + 1, name, n + 1);
    return path;
}

/* writes the tables of lines of a module compiled without them, its lines gathered in made; false with a message */
static bool write_lines(const char *name, const dgxt_unit_t *u, const dgxt_lines_made_t *made, const dgxt_source_t *files, uint32_t nfiles)
{
    if (made->failed) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        return false;
    }
    char **paths = calloc(nfiles ? nfiles : 1, sizeof *paths);
    if (!paths) abort();
    for (uint32_t i = 0; i < nfiles; i++)
        paths[i] = full_path(files[i].name);
    out_t o;
    FILE *f  = out_open(&o, name);
    bool  ok = f != NULL;
    if (ok) {
        dgxt_lines_write(u, made, files, (const char *const *)paths, nfiles, put_file, f);
        ok = out_close(&o);
    }
    for (uint32_t i = 0; i < nfiles; i++)
        free(paths[i]);
    free(paths);
    return ok;
}

/* a text as an element of a list of Tcl on a line of its own: braces would keep a newline as it is, and the line would break */
static bool put_element(FILE *f, const char *text, size_t len)
{
    bool         lines = memchr(text, '\n', len) || memchr(text, '\r', len);
    dgxt_quote_t quote = lines ? DGXT_QUOTE_ESCAPE : dgxt_quote_scan(text, len, true);
    char        *elem  = malloc(dgxt_quote_write(text, len, quote, true, NULL) + 1);
    if (!elem) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        return false;
    }
    fwrite(elem, 1, dgxt_quote_write(text, len, quote, true, elem), f);
    free(elem);
    return true;
}

/* the members of the enums the files give, which no module keeps, as the compiler tells them: one line of -p each */
typedef struct
{
    const dgxt_source_t *files;
    char                *text; /* the lines, each ending with a newline */
    size_t               len, cap;
    bool                 failed;
} enums_t;

static void add_text(enums_t *e, const char *text, size_t len)
{
    if (e->failed) return;
    if (e->len + len + 1 > e->cap) {
        size_t cap  = (e->len + len + 1) * 2;
        char  *grow = realloc(e->text, cap);
        if (!grow) {
            e->failed = true;
            return;
        }
        e->text = grow;
        e->cap  = cap;
    }
    memcpy(e->text + e->len, text, len);
    e->len += len;
}

/* a text as an element of a list, for the line of a member */
static void add_element(enums_t *e, const char *text, size_t len)
{
    dgxt_quote_t quote = dgxt_quote_scan(text, len, true);
    char        *elem  = malloc(dgxt_quote_write(text, len, quote, true, NULL) + 1);
    if (!elem) {
        e->failed = true;
        return;
    }
    add_text(e, elem, dgxt_quote_write(text, len, quote, true, elem));
    free(elem);
}

static void enum_member(void *arg, uint32_t file, const char *kind, const char *name, int32_t number)
{
    enums_t *e = arg;
    char     num[16];
    add_text(e, "enum ", 5);
    add_element(e, e->files[file].name, strlen(e->files[file].name));
    add_text(e, " ", 1);
    add_element(e, kind, strlen(kind));
    add_text(e, " ", 1);
    add_element(e, name, strlen(name));
    add_text(e, num, (size_t)snprintf(num, sizeof num, " %d\n", (int)number));
}

/* a line of -p of the classes and the declarations, as the compiler tells it */
static void class_line(void *arg, const char *line, size_t len)
{
    enums_t *e = arg;
    add_text(e, line, len);
    add_text(e, "\n", 1);
}

/*
 * -p: the procedures of the module, a line each: its name, its number and
 * the number of its locals; then its classes and the declarations of the
 * files, as the compiler tells them (dgxt_compile_opts_t::classes); then
 * the members of the enums the files give, a line each: enum, the file,
 * the enum, the name and its number.
 */
static bool write_procs(const char *path, const dgxt_unit_t *u, const dgxt_lines_made_t *names, const enums_t *classes, const enums_t *enums)
{
    out_t o;
    FILE *f = out_open(&o, path);
    if (!f) return false;
    /* the names as the compiler told of them: a module without lines may leave some out */
    for (uint32_t i = 0; i < u->head->nprocs && i < names->nprocs; i++) {
        if (!put_element(f, names->names + names->procs[2 * i], names->procs[2 * i + 1])) {
            out_drop(&o);
            return false;
        }
        fprintf(f, " %u %u\n", (unsigned)i, (unsigned)dgxt_unit_proc(u, i)->nlocals);
    }
    if (classes->len && fwrite(classes->text, 1, classes->len, f) != classes->len) {
        out_drop(&o);
        return false;
    }
    if (enums->len && fwrite(enums->text, 1, enums->len, f) != enums->len) {
        out_drop(&o);
        return false;
    }
    return out_close(&o);
}

/* the lines of -P, as the compiler tells the phrases */
typedef struct
{
    const dgxt_source_t *files;
    enums_t              lines;
    uint32_t             count;
} phrases_t;

/* a text as an element of a list on a line of its own, a newline in it with a backslash */
static void add_line_element(enums_t *e, const char *text, size_t len)
{
    bool         lines = memchr(text, '\n', len) || memchr(text, '\r', len);
    dgxt_quote_t quote = lines ? DGXT_QUOTE_ESCAPE : dgxt_quote_scan(text, len, true);
    char        *elem  = malloc(dgxt_quote_write(text, len, quote, true, NULL) + 1);
    if (!elem) {
        e->failed = true;
        return;
    }
    add_text(e, elem, dgxt_quote_write(text, len, quote, true, elem));
    free(elem);
}

static void add_phrase(void *arg, const char *cls, const char *text, size_t len, uint32_t file, uint32_t line)
{
    phrases_t *p = arg;
    char       num[16];
    add_text(&p->lines, num, (size_t)snprintf(num, sizeof num, "%u ", (unsigned)p->count++));
    add_line_element(&p->lines, cls, strlen(cls));
    add_text(&p->lines, " ", 1);
    add_line_element(&p->lines, text, len);
    add_text(&p->lines, " ", 1);
    add_line_element(&p->lines, p->files[file].name, strlen(p->files[file].name));
    add_text(&p->lines, num, (size_t)snprintf(num, sizeof num, " %u\n", (unsigned)line));
}

static void add_phrase_call(void *arg, const char *cls, const dgx_tcl_command_t *d, uint32_t file, uint32_t line, const char *phrases,
                            const char *words)
{
    phrases_t  *p = arg;
    char        num[16];
    enums_t     command = {0};
    const char *all[]   = {cls, NULL, p->files[file].name, num, phrases, words};
    add_text(&command, d->name, strlen(d->name));
    if (d->sub) add_text(&command, " ", 1), add_text(&command, d->sub, strlen(d->sub));
    add_text(&command, "", 1);
    snprintf(num, sizeof num, "%u", (unsigned)line);
    all[1] = command.text;
    if (command.failed) p->lines.failed = true;
    add_text(&p->lines, "call", 4);
    for (int i = 0; i < 6 && !p->lines.failed; i++) {
        add_text(&p->lines, " ", 1);
        add_line_element(&p->lines, all[i], strlen(all[i]));
    }
    add_text(&p->lines, "\n", 1);
    free(command.text);
}

/* -P: a line for each phrase, then one for each call that has any; an empty file for a module without them */
static bool write_phrases(const char *path, const phrases_t *p)
{
    out_t o;
    FILE *f = out_open(&o, path);
    if (!f) return false;
    if (p->lines.len && fwrite(p->lines.text, 1, p->lines.len, f) != p->lines.len) {
        perror(path);
        out_drop(&o);
        return false;
    }
    return out_close(&o);
}

/* ---- -r: a module run on this computer ---- */

static bool run_failed;

static void run_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    size_t n = strlen(message);
    (void)arg;
    fflush(stdout);
    if (*file) fprintf(stderr, "%s:%d: %s\n", file, line, message);
    else fprintf(stderr, "%s\n", message);
    /* the chain of calls, after the message when it begins with it */
    if (!strncmp(info, message, n) && info[n] == '\n') fprintf(stderr, "%s\n", info + n + 1);
    else if (strcmp(info, message)) fprintf(stderr, "%s\n", info);
    run_failed = true;
}

static int64_t run_uptime(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

/* runs a module loaded until no script is ready and none waits for a time; false without memory */
static bool run_unit(dgx_tcl_t *tcl, const uint8_t *module, size_t size)
{
    dgx_tcl_unit_t unit;
    if (dgx_tcl_load(tcl, module, size, &unit) != DGX_TCL_OK) {
        run_failed = true;
        return false;
    }
    if (dgx_tcl_start(tcl, &unit, 0) != DGX_TCL_OK) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        run_failed = true;
        return false;
    }
    for (;;) {
        int32_t wait = dgx_tcl_step(tcl, (uint32_t)(run_uptime() / 1000), 1u << 20);
        if (wait < 0) return !run_failed;
        if (wait > 0) {
            struct timespec ts = {wait / 1000, (long)(wait % 1000) * 1000000L};
            nanosleep(&ts, NULL);
        }
    }
}

/* runs the modules of -m, then the module made; the exit code */
static int run_module(const uint8_t *module, size_t size)
{
    /* bounded, so that a script that grows without end ends with "out of memory" */
    dgx_tcl_memory_t       memory = DGX_TCL_MEMORY_HEAP(256u << 20);
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 10000, .uptime_us = run_uptime, .output = put_stdout, .error = run_error};
    dgx_tcl_t             *tcl    = calloc(1, sizeof *tcl);
    if (!tcl) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        return 1;
    }
    dgx_tcl_init(tcl, &config);
    bool ok = true;
    for (uint32_t i = 0; ok && i < nlibraries; i++)
        ok = run_unit(tcl, (const uint8_t *)libraries[i].bytes, libraries[i].unit.size);
    if (ok) run_unit(tcl, module, size);
    dgx_tcl_deinit(tcl);
    free(tcl);
    if (fflush(stdout) || ferror(stdout)) {
        perror("dgx_tclc: the standard output");
        return 1;
    }
    return run_failed ? 1 : 0;
}

int main(int argc, char **argv)
{
    const char         *output = NULL, *header = NULL, *table = NULL, *calls_out = NULL, *lines_out = NULL, *procs_out = NULL, *phrases_out = NULL;
    bool                listing = false, run = false;
    texts_t             tables  = {0};
    int                 first = 1, status = 0;
    dgxt_compile_opts_t opts   = {0};
    dgx_tcl_memory_t    memory = DGX_TCL_MEMORY_HEAP(0);
    dgxt_tcmd_t         cmds;
    described_t        *described  = calloc((size_t)argc, sizeof *described);
    uint32_t            ndescribed = 0;
    texts_t             calls_in   = {0}, old_files = {0};
    if (!described) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        return 1;
    }
    dgxt_tcmd_init(&cmds, &memory);
    opts.cmds = &cmds;
    for (; first < argc && argv[first][0] == '-' && argv[first][1]; first++) {
        const char *opt = argv[first];
        if (!strcmp(opt, "--")) {
            first++;
            break;
        }
        if (!strcmp(opt, "-S")) listing = true;
        else if (!strcmp(opt, "-g")) opts.source = true;
        else if (!strcmp(opt, "-l") && first + 1 < argc) lines_out = argv[++first];
        else if (!strcmp(opt, "-L")) opts.all_names = true;
        else if (!strcmp(opt, "-p") && first + 1 < argc) procs_out = argv[++first];
        else if (!strcmp(opt, "-P") && first + 1 < argc) phrases_out = argv[++first];
        else if (!strcmp(opt, "-r")) run = true;
        else if (!strcmp(opt, "-w") && first + 1 < argc) texts_add(&tables, argv[++first]);
        else if (!strcmp(opt, "-o") && first + 1 < argc) output = argv[++first];
        else if (!strcmp(opt, "-H") && first + 1 < argc) header = argv[++first];
        else if (!strcmp(opt, "-T") && first + 1 < argc) table = argv[++first];
        else if (!strcmp(opt, "-u") && first + 1 < argc) texts_add(&calls_in, argv[++first]);
        else if (!strcmp(opt, "-k") && first + 1 < argc) texts_add(&kept, argv[++first]);
        else if (!strcmp(opt, "-O") && first + 1 < argc) texts_add(&old_files, argv[++first]);
        else if (!strcmp(opt, "-i") && first + 1 < argc && ndescribed) described[ndescribed - 1].init = argv[++first];
        else if (!strcmp(opt, "-n") && ndescribed) described[ndescribed - 1].manual = true;
        else if (!strcmp(opt, "-c") && first + 1 < argc) described[ndescribed++].name = argv[++first];
        else if (!strcmp(opt, "-m") && first + 1 < argc) {
            if (!add_library(&memory, argv[++first])) {
                status = 1;
                break;
            }
        } else {
            usage();
            status = 1;
            break;
        }
    }
    /* the descriptions of the build, the file of -H the last given: the others tell a command described twice, and declare enums */
    uint32_t header_at = 0;
    if (!status && ndescribed) {
        const char **names = calloc(ndescribed + 1, sizeof *names);
        for (uint32_t i = 0; names && i < ndescribed; i++)
            names[i] = described[i].name;
        if (names && header) names[ndescribed] = header;
        if (!names) fprintf(stderr, "dgx_tclc: out of memory\n");
        status = !names || !read_all_described(&cmds, names, ndescribed + (header != NULL), &header_at);
        free(names);
    }
    for (uint32_t i = 0; i < old_files.count && !status; i++)
        status = !add_old(&memory, old_files.items[i], ndescribed ? &cmds : NULL);
    for (uint32_t i = 0; i < nlibraries; i++)
        units[i] = &libraries[i].unit;
    opts.units  = units;
    opts.nunits = nlibraries;
    /* -u is written by a compiling, read by -H and -T */
    if (!status && (header || table))
        for (uint32_t i = 0; i < calls_in.count && !status; i++)
            if (!read_used(calls_in.items[i])) status = 1;
    if (!status && !header && !table) {
        if (calls_in.count > 1) {
            usage();
            status = 1;
        } else if (calls_in.count) calls_out = calls_in.items[0];
    }
    /* fields of an owner no file describes: as -H tells of it */
    if (!status && !header && !table && cmds.nfields && !cmds.owner_type) {
        fprintf(stderr, "%s: the lines field describe the fields of an owner, which no line owner describes\n", cmds.files[cmds.fields_file]);
        status = 1;
    }
    if (!status && ((header && table) || (old_files.count && !header) || ((header || table) && (procs_out || phrases_out)) ||
                    (tables.count && (header || table || output || lines_out || listing || procs_out || phrases_out || argc - first > 1)) ||
                    (run && (header || table || tables.count || output || lines_out || listing || procs_out || phrases_out || calls_in.count)))) {
        usage();
        status = 1;
    }
    if (!status && tables.count) {
        status = where(&memory, &tables, first < argc ? argv[first] : NULL);
        texts_free(&tables);
        free_libraries();
        dgxt_tcmd_free(&cmds);
        texts_free(&calls_in);
        texts_free(&old_files);
        texts_free(&kept);
        free(described);
        free(inputs);
        return status;
    }
    texts_free(&tables);
    if (header && !status) {
        if (first < argc || nlibraries) {
            usage();
            status = 1;
        } else status = make_c(header, output, ndescribed ? &cmds : NULL, header_at);
    }
    if (table && !status) {
        if (first < argc || nlibraries || output) {
            usage();
            status = 1;
        } else status = make_table(table, described, ndescribed, &cmds);
    }
    if (header || table || status || first >= argc) {
        if (!header && !table && !status) usage();
        free_libraries();
        dgxt_tcmd_free(&cmds);
        texts_free(&calls_in);
        texts_free(&old_files);
        texts_free(&used);
        texts_free(&kept);
        free_olds();
        free(described);
        free(inputs);
        return header || table || status ? status : 1;
    }

    size_t         nfiles = (size_t)(argc - first);
    dgxt_source_t *files  = calloc(nfiles, sizeof *files);
    if (!files) {
        fprintf(stderr, "dgx_tclc: out of memory\n");
        return 1;
    }
    for (size_t i = 0; i < nfiles && !status; i++) {
        files[i].name = argv[first + (int)i];
        files[i].text = read_text(files[i].name, &files[i].len);
        if (!files[i].text) status = 1;
    }
    calls_t calls = {.files = files};
    enums_t enums = {.files = files}, classes = {.files = files};
    if (procs_out) {
        opts.enums       = enum_member;
        opts.enums_arg   = &enums;
        opts.classes     = class_line;
        opts.classes_arg = &classes;
    }
    phrases_t phrases = {.files = files};
    if (phrases_out) {
        opts.phrases      = add_phrase;
        opts.phrases_arg  = &phrases;
        opts.phrase_calls = add_phrase_call;
    }
    /* the text of the files, for an error of a script run to quote its commands */
    opts.source |= run;
    if (calls_out) {
        opts.by_name     = by_name;
        opts.by_instance = by_instance;
        opts.arg         = &calls;
    }
    bodies_t bodies = {0};
    opts.bodies     = add_body;
    opts.bodies_arg = &bodies;
    /* with -l the tables of lines go to a file of their own, with the names of the procedures, which the module may leave out */
    dgxt_lines_made_t made = {.m = &memory};
    if (lines_out) {
        opts.nolines   = true;
        opts.lines     = dgxt_lines_made;
        opts.lines_arg = &made;
    }
    if (lines_out || procs_out) {
        opts.proc_name     = dgxt_lines_proc_name;
        opts.proc_name_arg = &made;
    }
    /* the names KEEP gives may be those of procedures, which keep their names */
    opts.keep  = (const char *const *)kept.items;
    opts.nkeep = kept.count;

    uint8_t             *module = NULL;
    size_t               size   = 0;
    dgxt_compile_error_t err;
    if (!status && !dgxt_compile(&memory, files, nfiles, &opts, &module, &size, &err)) {
        fprintf(stderr, "%s:%u: %s\n", err.file < nfiles ? files[err.file].name : "dgx_tclc", (unsigned)err.line, err.text);
        status = 1;
    }
    if (!status) {
        dgxt_unit_t       unit;
        dgxt_unit_error_t why;
        bool              opened = dgxt_unit_open(&memory, &unit, module, size, &why);
        /* the classes too, which a firmware that keeps them checks when it loads the module */
        if (opened && !dgxt_unit_classes_ok(&unit)) {
            why    = (dgxt_unit_error_t){.what = "bad class", .block = UINT32_MAX};
            opened = false;
        }
        if (!opened) {
            /* a fault of the compiler itself: the module it made does not pass the check a loader makes */
            fprintf(stderr, "dgx_tclc: internal error: the compiled module fails its check: %s (block %u, address %u)\n", why.what,
                    (unsigned)why.block, (unsigned)why.addr);
            status = 1;
        } else {
            if (bodies.failed) {
                fprintf(stderr, "dgx_tclc: out of memory\n");
                status = 1;
            } else warn_unset(&unit, &bodies, files, (uint32_t)nfiles, &cmds);
            if (listing) dgxt_unit_listing(&unit, put_stdout, NULL);
            if (calls_out) module_calls(&unit, &calls);
            if (lines_out && !write_lines(lines_out, &unit, &made, files, (uint32_t)nfiles)) status = 1;
            if (enums.failed || classes.failed || phrases.lines.failed) {
                fprintf(stderr, "dgx_tclc: out of memory\n");
                status = 1;
            } else if (made.failed) {
                fprintf(stderr, "dgx_tclc: out of memory\n");
                status = 1;
            } else if (procs_out && !write_procs(procs_out, &unit, &made, &classes, &enums)) status = 1;
            if (!status && phrases_out && !write_phrases(phrases_out, &phrases)) status = 1;
            for (uint32_t i = 0; i < kept.count && !status; i++)
                if (!kept_known(kept.items[i], &cmds, &unit)) {
                    fprintf(stderr,
                            "dgx_tclc: -k %s, KEEP of dgx_tcl_need(): no command of the core or in C, nor a procedure of the files or of their "
                            "libraries, nor a class of the files, has that name\n",
                            kept.items[i]);
                    status = 1;
                }
        }
    }
    if (!status && calls_out) {
        /* a build that keeps only the commands its modules call cannot know those named so */
        for (uint32_t i = 0; !kept.count && i < calls.named.count; i++)
            fprintf(stderr,
                    "%s: warning: this command is named only when the script runs, and the firmware keeps the commands of the core and in "
                    "C that the scripts of its build call by their names, and those that KEEP of dgx_tcl_need() names (dgx_tclc -k)\n",
                    calls.named.items[i]);
        if (!write_calls(&calls, calls_out)) status = 1;
    }
    if (!status && output) {
        out_t o;
        FILE *f = out_open(&o, output);
        if (!f) status = 1;
        else if (fwrite(module, 1, size, f) != size) {
            perror(output);
            out_drop(&o);
            status = 1;
        } else if (!out_close(&o)) status = 1;
    }
    if (!status && run) status = run_module(module, size);
    if (module) dgxt_free(&memory, module, size);
    dgxt_lines_made_free(&made);
    free(enums.text);
    free(classes.text);
    free(phrases.lines.text);
    for (size_t i = 0; i < nfiles; i++)
        free((void *)files[i].text);
    free(bodies.items);
    free(files);
    free_libraries();
    dgxt_tcmd_free(&cmds);
    texts_free(&calls.named);
    texts_free(&calls.calls);
    texts_free(&calls_in);
    texts_free(&old_files);
    texts_free(&used);
    texts_free(&kept);
    free(described);
    free(inputs);
    return status;
}

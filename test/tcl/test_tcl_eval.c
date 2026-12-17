/*
 * test_tcl_eval.c
 *
 *  The compiler on the chip: dgx_tcl_compile() with the commands in C of
 *  the sets added and the procedures of the modules before, its errors,
 *  the console with commands of several lines, results, errors and Ctrl-C,
 *  the modules of texts compiled while the scripts run, which go once they
 *  are not used, the depth of nesting a text may have, words whose sizes
 *  add up past 4 GB, an interpreter without the compiler, memory that
 *  fails at each allocation, and texts spoiled at random, which must
 *  compile or fail without harm.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"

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
    char head[32];
    (void)arg, (void)info;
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
}

/* whether the output, and the errors, so far are these texts, which are then taken */
static bool said(const char *text, const char *errs)
{
    bool same = !strcmp(out.s, text) && !strcmp(errors.s, errs);
    if (!same) fprintf(stderr, "    output \"%s\", errors \"%s\"; not \"%s\", \"%s\"\n", out.s, errors.s, text, errs);
    reset();
    return same;
}

static void setup(dgx_tcl_t *tcl, dgx_tcl_memory_t *m)
{
    const dgx_tcl_config_t config = {.memory = m, .stack_cells = 500, .output = put_out, .error = put_error};
    dgx_tcl_init(tcl, &config);
}

/* runs the scripts until none is ready, the clock jumping to each time waited for */
static void run(dgx_tcl_t *tcl)
{
    uint32_t now = 0;
    for (int i = 0; i < 1000; i++) {
        int32_t wait = dgx_tcl_step(tcl, now, 100000);
        if (wait < 0) return;
        now += (uint32_t)wait;
    }
}

/* ---- A set of commands in C, written by hand ---- */

static dgx_tcl_status_t twice_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *words)
{
    return dgx_tcl_return_int(call, 2 * dgx_tcl_word_int(&words[0]));
}

static const dgx_tcl_word_t twice_words[] = {
    {.name = "x", .kind = DGX_TCL_INT}
};
static const dgx_tcl_command_t hand_cmds[] = {
    {.name = "twice", .sub = NULL, .words = twice_words, .fn = twice_fn, .sig = 0x7101u, .nwords = 1}
};
static const dgx_tcl_commands_t hand_set = {.commands = hand_cmds, .count = 1};

/* ---- dgx_tcl_compile() ---- */

static bool compile_start(dgx_tcl_t *tcl, const char *text, const char *name)
{
    dgx_tcl_unit_t unit;
    return dgx_tcl_compile(tcl, text, strlen(text), name, &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK;
}

static void test_compile(void)
{
    dgx_tcl_memory_t m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t        tcl;
    setup(&tcl, &m);
    reset();
    CHECK(dgx_tcl_add_commands(&tcl, &hand_set, NULL) == DGX_TCL_OK);
    /* the text given may go at once: the module keeps its own */
    char          *text = strdup("proc lib {a} {return [twice $a]}\nputs [lib 4]\n");
    dgx_tcl_unit_t unit;
    CHECK(dgx_tcl_compile(&tcl, text, strlen(text), "lib.tcl", &unit) == DGX_TCL_OK);
    memset(text, 'x', strlen(text));
    free(text);
    CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
    run(&tcl);
    CHECK(said("8\n", ""));
    /* a procedure of a module before, and one defined later, found when the call runs; an expression from a substitution */
    CHECK(compile_start(&tcl, "set e {$a + 1}\nset a 2\nputs [expr $e]\nputs [lib 5]\nputs [later]\nproc later {} {return L}\n", "b.tcl"));
    run(&tcl);
    CHECK(said("3\n10\n", "b.tcl:5: invalid command name \"later\"\n"));
    /* a text compiled whole defines its classes, which its own lines and later ones use */
    CHECK(compile_start(&tcl, "oo::class create k {method m {} {return km}}\nset ko [k new]\nputs [$ko m]\n", "k.tcl"));
    run(&tcl);
    CHECK(said("km\n", ""));
    /* an error of compiling: its file and line */
    CHECK(!compile_start(&tcl, "set a 1\nset b {\n", "c.tcl"));
    CHECK(said("", "c.tcl:2: missing close-brace\n"));
    /* a command in C called with a wrong word is an error of compiling, as dgx_tclc gives it */
    CHECK(!compile_start(&tcl, "twice 1 2", NULL));
    CHECK(said("", ":1: wrong # args: should be \"twice x\"\n"));
    /* the line of a command is counted in its text */
    CHECK(compile_start(&tcl, "\n\nerror here", "d.tcl"));
    run(&tcl);
    CHECK(said("", "d.tcl:3: here\n"));
#if SIZE_MAX > UINT32_MAX
    /* a text longer than a module can hold is out of memory, refused before a byte of it is read */
    CHECK(dgx_tcl_compile(&tcl, "x", (size_t)UINT32_MAX + 1, "e.tcl", &unit) == DGX_TCL_ERROR && !unit.module);
    CHECK(said("", "e.tcl:0: out of memory\n"));
#endif
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/* a unit ends with its interpreter: set up again in the same storage, or another, it refuses the unit and finds nothing in it */
static void test_unit_life(void)
{
    dgx_tcl_memory_t m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t        tcl, other;
    dgx_tcl_unit_t   unit, never = {0};
    setup(&tcl, &m);
    reset();
    CHECK(dgx_tcl_compile(&tcl, "proc p {} {}\nputs old\n", 21, "old.tcl", &unit) == DGX_TCL_OK);
    CHECK(dgx_tcl_proc_find(&tcl, &unit, "p", 1).id && dgx_tcl_proc_at(&tcl, &unit, 0).id);
    setup(&other, &m);
    CHECK(dgx_tcl_start(&other, &unit, 0) == DGX_TCL_ERROR && !dgx_tcl_proc_find(&other, &unit, "p", 1).id);
    CHECK(said("", ":0: dgx_tcl_start() refused: the unit was loaded by an interpreter that has ended, or by another\n"));
    dgx_tcl_deinit(&other);
    dgx_tcl_deinit(&tcl);
    setup(&tcl, &m);
    CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_ERROR && !dgx_tcl_proc_find(&tcl, &unit, "p", 1).id && !dgx_tcl_proc_at(&tcl, &unit, 0).id);
    CHECK(!dgx_tcl_class_at(&tcl, &unit, 0).id && !dgx_tcl_class_find(&tcl, &unit, "k", 1).id);
    CHECK(said("", ":0: dgx_tcl_start() refused: the unit was loaded by an interpreter that has ended, or by another\n"));
    /* one never loaded is refused as before, saying nothing */
    CHECK(dgx_tcl_start(&tcl, &never, 0) == DGX_TCL_ERROR && said("", ""));
    run(&tcl);
    CHECK(said("", ""));
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/* ---- The console ---- */

static dgx_tcl_console_state_t line(dgx_tcl_console_t *con, const char *text)
{
    CHECK(dgx_tcl_console_line(con, text, strlen(text)) == DGX_TCL_OK);
    run(con->tcl);
    return dgx_tcl_console_poll(con);
}

static void test_console(void)
{
    dgx_tcl_memory_t  m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t         tcl;
    dgx_tcl_console_t con;
    setup(&tcl, &m);
    reset();
    dgx_tcl_console_init(&con, &tcl, 0);
    CHECK(dgx_tcl_console_poll(&con) == DGX_TCL_CONSOLE_READY);
    CHECK(line(&con, "set a 5") == DGX_TCL_CONSOLE_READY);
    CHECK(said("5\n", ""));
    /* the empty result says nothing */
    CHECK(line(&con, "set b {}") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", ""));
    /* a command of several lines */
    CHECK(line(&con, "proc p {x} {") == DGX_TCL_CONSOLE_MORE);
    CHECK(line(&con, "  return [expr {$x * $::a}]") == DGX_TCL_CONSOLE_MORE);
    CHECK(line(&con, "}") == DGX_TCL_CONSOLE_READY);
    CHECK(line(&con, "p 3") == DGX_TCL_CONSOLE_READY);
    CHECK(said("15\n", ""));
    /* a command whose eval compiles many texts: their modules go, that of the command stays while it runs */
    CHECK(line(&con, "for {set i 0} {$i < 20} {incr i} {eval \"set v $i\"}; set v") == DGX_TCL_CONSOLE_READY);
    CHECK(said("19\n", ""));
    /* a substitution where Tcl compiles it when it runs */
    CHECK(line(&con, "set c {$a > 4}; if $c {puts yes}") == DGX_TCL_CONSOLE_READY);
    CHECK(said("yes\n", ""));
    /* errors, of running and of compiling */
    CHECK(line(&con, "nosuch 1") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", "console:1: invalid command name \"nosuch\"\n"));
    CHECK(line(&con, "set x \"a\"b") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", "console:1: extra characters after close-quote\n"));
    /* a whole text with a brace open inside a word: its error, and the lines after it run */
    CHECK(line(&con, "if 1 \"set x \\{\"") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", "console:1: missing close-brace\n"));
    CHECK(line(&con, "puts two") == DGX_TCL_CONSOLE_READY);
    CHECK(said("two\n", ""));
    /* a text not yet whole waits for its end, an error before it or not: then the error, and nothing of it runs */
    CHECK(line(&con, "set x [expr {1 +}]; proc q {} {") == DGX_TCL_CONSOLE_MORE);
    CHECK(line(&con, "  puts inside") == DGX_TCL_CONSOLE_MORE);
    CHECK(line(&con, "}") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", "console:1: missing operand at _@_\nin expression \"1 +_@_\"\n"));
    CHECK(line(&con, "info procs q") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", ""));
    /* a line that ends in a backslash goes on with the next, as in tclsh */
    CHECK(line(&con, "list a\\") == DGX_TCL_CONSOLE_MORE);
    CHECK(line(&con, "  b") == DGX_TCL_CONSOLE_READY);
    CHECK(said("a b\n", ""));
    /* a class is defined in a file compiled whole: a line, which goes once it has run, would keep none */
    CHECK(line(&con, "oo::class create k {method m {} {return 1}}; puts [[k new] m]") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", "console:1: oo::class is not taken in a line: a class is defined in a file, which is compiled whole\n"));
    CHECK(line(&con, "set a 5; ::oo::define k method m {} {}") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", "console:1: ::oo::define is not taken in a line: a class is defined in a file, which is compiled whole\n"));
    /* nor inside a command of the line */
    CHECK(line(&con, "if 1 {oo::class create k}") == DGX_TCL_CONSOLE_READY);
    CHECK(said("", "console:1: oo::class is not taken in a line: a class is defined in a file, which is compiled whole\n"));
    /* a command that waits: busy, another line refused, then dropped */
    CHECK(dgx_tcl_console_line(&con, "after 100000; puts never", strlen("after 100000; puts never")) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 1000);
    CHECK(dgx_tcl_console_poll(&con) == DGX_TCL_CONSOLE_BUSY);
    CHECK(dgx_tcl_console_line(&con, "puts x", strlen("puts x")) == DGX_TCL_ERROR);
    dgx_tcl_console_cancel(&con);
    CHECK(dgx_tcl_console_poll(&con) == DGX_TCL_CONSOLE_READY);
    run(&tcl);
    CHECK(said("", ""));
    /* lines of a command not yet whole, dropped */
    CHECK(line(&con, "list {") == DGX_TCL_CONSOLE_MORE);
    dgx_tcl_console_cancel(&con);
    CHECK(line(&con, "set a") == DGX_TCL_CONSOLE_READY);
    CHECK(said("5\n", ""));
    /* commands that define nothing give their memory back, once the global variable they use is there */
    CHECK(line(&con, "set t 1; unset t") == DGX_TCL_CONSOLE_READY);
    size_t before = m.used;
    for (int i = 0; i < 100; i++) {
        char text[96];
        snprintf(text, sizeof text, "set t [string repeat x %d]; unset t; list %d", i, i);
        CHECK(line(&con, text) == DGX_TCL_CONSOLE_READY);
    }
    CHECK(m.used == before);
    CHECK(strstr(out.s, "\n99\n") != NULL);
    reset();
    /* one that is cancelled while it runs, another that runs at deinit */
    CHECK(dgx_tcl_console_line(&con, "after 50000", strlen("after 50000")) == DGX_TCL_OK);
    dgx_tcl_console_deinit(&con);
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/* a command of the console that calls dgx_tcl_console_cancel(), dgx_tcl_console_deinit() or dgx_tcl_console_line() from inside */
static dgx_tcl_console_t *inside;

static dgx_tcl_status_t inside_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *words)
{
    (void)words;
    dgx_tcl_console_cancel(inside);
    dgx_tcl_console_deinit(inside);
    return dgx_tcl_return_int(call, dgx_tcl_console_line(inside, "set z 1", 7));
}

static const dgx_tcl_command_t inside_cmds[] = {
    {.name = "inside", .sub = NULL, .words = NULL, .fn = inside_fn, .sig = 0x7102u, .nwords = 0}
};
static const dgx_tcl_commands_t inside_set = {.commands = inside_cmds, .count = 1};

static void test_console_ends(void)
{
    dgx_tcl_memory_t  m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t         tcl;
    dgx_tcl_console_t con;
    setup(&tcl, &m);
    reset();
    /* a command whose stack is too small for it to begin: its error is told at once, and it is gone */
    dgx_tcl_console_init(&con, &tcl, 8);
    buf_t text = {0};
    bput(&text, "puts [list", 10);
    for (int i = 0; i < 200; i++) {
        char num[16];
        snprintf(num, sizeof num, " %d", i);
        bput(&text, num, strlen(num));
    }
    bput(&text, "]", 1);
    CHECK(dgx_tcl_console_line(&con, text.s, text.n) == DGX_TCL_OK);
    CHECK(dgx_tcl_console_poll(&con) == DGX_TCL_CONSOLE_READY);
    run(&tcl);
    CHECK(said("", "console:1: too many nested evaluations (infinite loop?)\n"));
    CHECK(dgx_tcl_console_poll(&con) == DGX_TCL_CONSOLE_READY);
    free(text.s);
    dgx_tcl_console_deinit(&con);
    /* the console is not called from a command of its own */
    CHECK(dgx_tcl_add_commands(&tcl, &inside_set, NULL) == DGX_TCL_OK);
    dgx_tcl_console_init(&con, &tcl, 0);
    inside = &con;
    CHECK(line(&con, "inside") == DGX_TCL_CONSOLE_READY);
    CHECK(said("1\n", ":0: dgx_tcl_console_cancel() refused: called from the function of a command\n"
                      ":0: dgx_tcl_console_deinit() refused: called from the function of a command\n"
                      ":0: dgx_tcl_console_line() refused: called from the function of a command\n"));
    CHECK(line(&con, "set z 2") == DGX_TCL_CONSOLE_READY);
    CHECK(said("2\n", ""));
    /* the interpreter ends before its console: the console is let go with it, and its end after is nothing */
    CHECK(dgx_tcl_console_line(&con, "proc q {} {", 11) == DGX_TCL_OK);
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
    dgx_tcl_console_deinit(&con);
    setup(&tcl, &m);
    dgx_tcl_console_init(&con, &tcl, 0);
    CHECK(dgx_tcl_console_line(&con, "after 1000", 10) == DGX_TCL_OK);
    dgx_tcl_step(&tcl, 0, 100);
    CHECK(dgx_tcl_console_poll(&con) == DGX_TCL_CONSOLE_BUSY);
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
    dgx_tcl_console_deinit(&con);
    /* and one whose command ended, its end not yet told */
    setup(&tcl, &m);
    dgx_tcl_console_init(&con, &tcl, 0);
    CHECK(dgx_tcl_console_line(&con, "error late", 10) == DGX_TCL_OK);
    run(&tcl);
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
    dgx_tcl_console_deinit(&con);
    reset();
}

/* memory that fails at a chosen allocation, counted from the start */
typedef struct
{
    size_t count, fail_at;
    bool   failed;
} faulty_t;

/* each piece keeps its size before it, which its free must give again */
static void *faulty_alloc(void *arg, size_t size)
{
    faulty_t *f = arg;
    if (++f->count == f->fail_at) {
        f->failed = true;
        return NULL;
    }
    size_t *p = malloc(size + 16);
    if (!p) return NULL;
    *p = size;
    return (char *)p + 16;
}

static void faulty_free(void *arg, void *ptr, size_t size)
{
    (void)arg;
    size_t *p = (size_t *)(void *)((char *)ptr - 16);
    if (*p != size) {
        fprintf(stderr, "a piece of %zu bytes freed as %zu\n", *p, size);
        abort();
    }
    free(p);
}

/* a line of the console that memory fails for, at each allocation in turn: dgx_tcl_console_line() says so */
static void test_console_nomem(void)
{
    static const char command[] = "set q [list a b c]";
    bool              refused   = false;
    for (size_t n = 1;; n++) {
        faulty_t          f = {0, 0, false};
        dgx_tcl_memory_t  m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_t         tcl;
        dgx_tcl_console_t con;
        reset();
        setup(&tcl, &m);
        dgx_tcl_console_init(&con, &tcl, 0);
        f.fail_at             = f.count + n;
        dgx_tcl_status_t code = dgx_tcl_console_line(&con, command, sizeof command - 1);
        bool             told = strstr(errors.s, "out of memory") != NULL;
        dgx_tcl_console_deinit(&con);
        dgx_tcl_deinit(&tcl);
        if (!f.failed) {
            CHECK(code == DGX_TCL_OK && !told);
            break;
        }
        /* a line memory failed for is refused, and the program told; with pages, one taken on its own may stand for it */
        if ((code == DGX_TCL_ERROR) != told) fprintf(stderr, "allocation %zu of the line fails: %d, errors \"%s\"\n", n, code, errors.s);
        CHECK((code == DGX_TCL_ERROR) == told);
        refused = refused || told;
    }
    CHECK(refused);
    reset();
}

/*
 * The result of a line, a list whose text the console makes when it gives
 * it, with memory failing at each allocation in turn: given whole, or out
 * of memory told in its place.
 */
static void test_console_result_nomem(void)
{
    static const char command[] = "set n 3; list a $n";
    for (size_t n = 1;; n++) {
        faulty_t          f = {0, 0, false};
        dgx_tcl_memory_t  m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_t         tcl;
        dgx_tcl_console_t con;
        reset();
        setup(&tcl, &m);
        dgx_tcl_console_init(&con, &tcl, 0);
        f.fail_at = f.count + n;
        dgx_tcl_console_line(&con, command, sizeof command - 1);
        run(&tcl);
        dgx_tcl_console_poll(&con);
        dgx_tcl_console_deinit(&con);
        dgx_tcl_deinit(&tcl);
        CHECK(m.used == 0);
        if (!f.failed) {
            CHECK(said("a 3\n", ""));
            break;
        }
        bool given = !strcmp(out.s, "a 3\n") && !errors.n, told = !out.n && strstr(errors.s, "out of memory");
        if (!given && !told) fprintf(stderr, "allocation %zu of the line fails: output \"%s\", errors \"%s\"\n", n, out.s, errors.s);
        CHECK(given || told);
    }
    reset();
}

/* ---- Texts compiled while the scripts run ---- */

static size_t count_modules(const dgx_tcl_t *tcl, bool transient)
{
    size_t n = 0;
    for (const dgxt_module_t *md = tcl->modules; md; md = md->next)
        n += md->made && md->transient == transient;
    return n;
}

static void test_transient(void)
{
    dgx_tcl_memory_t m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t        tcl;
    setup(&tcl, &m);
    reset();
    /* texts that differ each time, at the global level and in a procedure: their modules do not pile up */
    CHECK(compile_start(&tcl,
                        "set n 0\n"
                        "for {set i 0} {$i < 400} {incr i} {eval \"incr n $i\"}\n"
                        "proc p {} {set k 0; for {set i 0} {$i < 400} {incr i} {eval \"incr k $i\"}; return $k}\n"
                        "puts \"$n [p]\"\n",
                        "t.tcl"));
    run(&tcl);
    CHECK(said("79800 79800\n", ""));
    CHECK(count_modules(&tcl, true) <= DGXT_MADE_KEEP);
    size_t peak = m.peak, used = m.used;
    /* again: the same memory */
    CHECK(compile_start(&tcl, "for {set i 0} {$i < 400} {incr i} {eval \"incr n $i\"}; puts $n", "u.tcl"));
    run(&tcl);
    CHECK(said("159600\n", ""));
    CHECK(m.peak <= peak + 4096);
    CHECK(count_modules(&tcl, true) <= DGXT_MADE_KEEP);
    /* a value a transient module left lives on after it goes */
    CHECK(compile_start(&tcl,
                        "for {set i 0} {$i < 40} {incr i} {eval \"set v$i {text $i}\"}\n"
                        "set l {}; for {set i 0} {$i < 40} {incr i} {lappend l [set v$i]}\n"
                        "puts [lindex $l 3]\n",
                        "v.tcl"));
    run(&tcl);
    CHECK(said("text 3\n", ""));
    /* a text that defines a procedure stays while the procedure is defined so */
    CHECK(compile_start(&tcl, "set s {proc q {} {return Q}}; eval $s; for {set i 0} {$i < 20} {incr i} {eval \"set w $i\"}; puts [q]", "w.tcl"));
    run(&tcl);
    CHECK(said("Q\n", ""));
    (void)used;
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/*
 * The texts of uplevel, compiled for the frame of a procedure and for the
 * global level: those that differ each time do not pile up either, and a
 * context that ends while it waits inside a script of uplevel, a text, a
 * list or one written as it is, gives back what the script held.
 */
static void test_uplevel(void)
{
    dgx_tcl_memory_t m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t        tcl;
    setup(&tcl, &m);
    reset();
    CHECK(compile_start(&tcl,
                        "proc up {s} {uplevel 1 $s}\n"
                        "proc p {} {set k 0; for {set i 0} {$i < 400} {incr i} {up \"incr k $i\"; uplevel #0 \"incr g $i\"}; return $k}\n"
                        "set g 0\n"
                        "puts \"[p] $g\"\n",
                        "t.tcl"));
    run(&tcl);
    CHECK(said("79800 79800\n", ""));
    CHECK(count_modules(&tcl, true) <= DGXT_MADE_KEEP);
    /* one text for both: a module for each, found again by the text */
    size_t before = count_modules(&tcl, true);
    CHECK(compile_start(&tcl,
                        "proc up {lv s} {uplevel $lv $s}\n"
                        "proc q {} {set v 0; for {set i 0} {$i < 50} {incr i} {up 1 {incr v}; up #0 {incr v}}; return $v}\n"
                        "set v 100\n"
                        "puts \"[q] $v\"\n",
                        "u.tcl"));
    run(&tcl);
    CHECK(said("50 150\n", ""));
    CHECK(count_modules(&tcl, true) <= before + 2 && count_modules(&tcl, true) <= DGXT_MADE_KEEP);
    /* scripts that wait when the interpreter ends */
    CHECK(compile_start(&tcl, "proc w {s} {uplevel 1 $s}\nproc q {} {w {after 100000; set a 1}}\nq\n", "p1.tcl"));
    CHECK(compile_start(&tcl, "proc w {s} {uplevel 1 $s}\nproc q {} {w [list after 100000]}\nq\n", "p2.tcl"));
    CHECK(compile_start(&tcl, "proc w {} {uplevel 1 {after 100000; set a 1}}\nproc q {} {w}\nq\n", "p3.tcl"));
    CHECK(compile_start(&tcl, "proc w {} {uplevel #0 [list uplevel 0 {after 100000}]}\nw\n", "p4.tcl"));
    CHECK(dgx_tcl_step(&tcl, 0, 100000) > 0);
    CHECK(said("", ""));
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/* ---- What holds a module compiled while the scripts run ---- */

/* a command in C that runs a body it is given, and keeps it for a second run when told to */
static dgx_tcl_value_t kept_body;

static dgx_tcl_status_t body_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *words)
{
    if (call->entry) return call->code;
    if (dgx_tcl_word_int(&words[0])) kept_body = dgx_tcl_value_keep(call->tcl, words[1]);
    return dgx_tcl_run(call, dgx_tcl_word_body(&words[1]));
}

static dgx_tcl_status_t again_fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *words)
{
    (void)words;
    if (call->entry) return call->code;
    return dgx_tcl_run(call, dgx_tcl_word_body(&kept_body));
}

static const dgx_tcl_word_t body_words[] = {
    {.name = "keep", .kind = DGX_TCL_INT },
    {.name = "body", .kind = DGX_TCL_BODY},
};
static const dgx_tcl_command_t body_cmds[] = {
    {.name = "again", .sub = NULL, .words = NULL,       .fn = again_fn, .sig = 0x7103u, .nwords = 0},
    {.name = "body",  .sub = NULL, .words = body_words, .fn = body_fn,  .sig = 0x7104u, .nwords = 2},
};
static const dgx_tcl_commands_t body_set = {.commands = body_cmds, .count = 2};

/*
 * The memory a script takes run again and again: a run after the first two
 * must take no more than the one before it left; with pages, the pieces of
 * a run may lie in other pages than those of the run before.
 */
static bool steady(dgx_tcl_t *tcl, dgx_tcl_memory_t *m, const char *script)
{
    dgx_tcl_unit_t unit;
    size_t         before = 0, slack = DGXT_PAGES ? 4 * DGXT_PAGE_SIZE : 0;
    CHECK(dgx_tcl_compile(tcl, script, strlen(script), "s.tcl", &unit) == DGX_TCL_OK);
    for (int i = 0; i < 4; i++) {
        CHECK(dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK);
        run(tcl);
        if (i >= 2 && m->used > before + slack) {
            fprintf(stderr, "    %zu bytes, then %zu: %s\n", before, m->used, script);
            return false;
        }
        before = m->used;
    }
    return true;
}

static void test_holds(void)
{
    dgx_tcl_memory_t m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t        tcl;
    setup(&tcl, &m);
    reset();
    /* scripts of after made each time: each module goes when its script has run */
    CHECK(steady(&tcl, &m,
                 "set i 0\n"
                 "proc tick {} { global i; incr i; if {$i % 300} { after 1 \"set x $i; tick\" } }\n"
                 "tick\n"));
    CHECK(count_modules(&tcl, true) <= DGXT_MADE_KEEP);
    /* a procedure defined again and again: each text goes when its procedure is defined anew */
    CHECK(steady(&tcl, &m, "for {set i 0} {$i < 1000} {incr i} {eval \"proc f {} {return $i}\"}; puts [f]"));
    CHECK(said("999\n999\n999\n999\n", ""));
    CHECK(count_modules(&tcl, true) <= DGXT_MADE_KEEP + 1);
    /* after with its script in a text of eval: the module of the text is held until the script has run */
    CHECK(steady(&tcl, &m, "for {set i 0} {$i < 200} {incr i} {eval \"after 1 {set t $i}\"}"));
    /* those kept to be found again, and the one that defines f */
    CHECK(count_modules(&tcl, true) <= DGXT_MADE_KEEP + 1);
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);

    /* a procedure defined anew while it runs goes on with its own code; values it made outlive its module */
    setup(&tcl, &m);
    CHECK(compile_start(&tcl,
                        "eval {proc p {{a dflt}} {\n"
                        "    set ::g $a; set ::h [info args p]; set ::k [info locals]; info default p a ::d\n"
                        "    eval {proc p {} {return new}}\n"
                        "    for {set i 0} {$i < 20} {incr i} {eval \"set w $i\"}\n"
                        "    catch {error inside} m o\n"
                        "    return old\n"
                        "}}\n"
                        "set r [p]\n"
                        "for {set i 0} {$i < 20} {incr i} {eval \"set w $i\"}\n"
                        "puts \"$r [p] $g $h $k $d\"\n",
                        "p.tcl"));
    run(&tcl);
    CHECK(said("old new dflt a a dflt\n", ""));
    /* an error placed in a procedure that has gone since, raised again */
    CHECK(compile_start(&tcl,
                        "eval {proc e {} {error boom}}\n"
                        "catch {e} m o\n"
                        "eval {proc e {} {}}\n"
                        "for {set i 0} {$i < 20} {incr i} {eval \"set w $i\"}\n"
                        "puts [catch {return -options $o $m} m2]$m2\n",
                        "e.tcl"));
    run(&tcl);
    CHECK(said("1boom\n", ""));
    /* a command of a console that ended with the error, its procedure going while its end is not yet told */
    dgx_tcl_console_t con;
    dgx_tcl_console_init(&con, &tcl, 0);
    CHECK(line(&con, "eval [string trim { proc zz {} {error late} }]") == DGX_TCL_CONSOLE_READY);
    CHECK(dgx_tcl_console_line(&con, "zz", 2) == DGX_TCL_OK);
    CHECK(compile_start(&tcl, "eval {proc zz {} {}}; for {set i 0} {$i < 20} {incr i} {eval \"set w $i\"}", "y.tcl"));
    run(&tcl);
    CHECK(dgx_tcl_console_poll(&con) == DGX_TCL_CONSOLE_READY);
    CHECK(said("", "eval:1: late\n"));
    dgx_tcl_console_deinit(&con);
    /* a struct defined in a text stays, as its structures keep their type in it; so does a body a command in C got */
    CHECK(dgx_tcl_add_commands(&tcl, &body_set, NULL) == DGX_TCL_OK);
    CHECK(compile_start(&tcl,
                        "eval {struct pt {{x 1} {y 2}}}\n"
                        "set v [pt]\n"
                        "eval {body 1 {set kept 1}}\n"
                        "for {set i 0} {$i < 20} {incr i} {eval \"set w $i\"}\n"
                        "set kept 2; again\n"
                        "puts \"$v(y) $kept\"\n",
                        "s.tcl"));
    run(&tcl);
    CHECK(said("2 1\n", ""));
    dgx_tcl_value_release(&tcl, &kept_body);
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/* ---- The depth of nesting ---- */

static void test_depth(void)
{
    dgx_tcl_memory_t m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t        tcl;
    setup(&tcl, &m);
    reset();
    /* a text nested deeper than the compiler takes is an error of compiling, not a stack that overflows */
    buf_t deep = {0};
    bput(&deep, "set s {list ", strlen("set s {list "));
    for (int i = 0; i < 5000; i++)
        bput(&deep, "[list ", strlen("[list "));
    for (int i = 0; i < 5000; i++)
        bput(&deep, "]", 1);
    bput(&deep, "}\nputs [catch {eval $s} m]$m\n", strlen("}\nputs [catch {eval $s} m]$m\n"));
    CHECK(compile_start(&tcl, deep.s, "deep.tcl"));
    run(&tcl);
    CHECK(said("1nesting too deep\n", ""));
    /* and of dgx_tcl_compile() */
    CHECK(!compile_start(&tcl, deep.s + 12, "deeper.tcl"));
    CHECK(strstr(errors.s, "nesting too deep") != NULL);
    reset();
    /* as deep as it takes */
    deep.n = 0;
    bput(&deep, "set s {list ", strlen("set s {list "));
    for (int i = 0; i < DGXT_COMPILER_DEPTH - 2; i++)
        bput(&deep, "[list ", strlen("[list "));
    for (int i = 0; i < DGXT_COMPILER_DEPTH - 2; i++)
        bput(&deep, "]", 1);
    bput(&deep, "}\nputs [catch {eval $s} m]\n", strlen("}\nputs [catch {eval $s} m]\n"));
    CHECK(compile_start(&tcl, deep.s, "ok.tcl"));
    run(&tcl);
    CHECK(said("0\n", ""));
    free(deep.s);
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/*
 * The words of concat, eval, uplevel and after, many of one string or of one list, whose sizes add up past 4 GB: out
 * of memory, though they take little, as the sum is checked before it can wrap around on 32 bits
 */
static void test_sizes(void)
{
    dgx_tcl_memory_t       m      = DGX_TCL_MEMORY_HEAP(0);
    const dgx_tcl_config_t config = {.memory = &m, .stack_cells = 60100, .output = put_out, .error = put_error};
    dgx_tcl_t              tcl;
    dgx_tcl_init(&tcl, &config);
    reset();
    /* 60000 words of 71583 bytes, and their spaces: 2^32 + 72703 bytes; 60000 lists of 71583 elements: 2^32 + 12704 */
    CHECK(compile_start(&tcl,
                        "set l [lrepeat 60000 [string repeat a 71583]]\n"
                        "set ll [lrepeat 60000 [lrepeat 71583 a]]\n"
                        "puts [catch {concat {*}$l} m]$m\n"
                        "puts [catch {eval {*}$l} m]$m\n"
                        "puts [catch {uplevel 0 {*}$l} m]$m\n"
                        "puts [catch {after 0 {*}$l} m]$m\n"
                        "puts [catch {after cancel {*}$l} m]$m\n"
                        "puts [catch {concat {*}$ll} m]$m\n"
                        "puts [catch {eval {*}$ll} m]$m\n",
                        "sizes.tcl"));
    run(&tcl);
    CHECK(said("1out of memory\n1out of memory\n1out of memory\n1out of memory\n1out of memory\n1out of memory\n1out of memory\n", ""));
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/* ---- Without the compiler on the chip ---- */

static void test_no_compiler(void)
{
    dgx_tcl_memory_t m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t        tcl;
    setup(&tcl, &m);
    reset();
    tcl.compiler = NULL;
    CHECK(compile_start(&tcl,
                        "puts [eval [list set a 1]]\n"
                        "puts [catch {eval {set b 2; set c 3}} m]$m\n"
                        "set s {set b 2; set c 3}\n"
                        "puts [catch {eval $s} m]$m\n"
                        "set w while\n"
                        "puts [catch {$w 0 {}} m]$m\n"
                        "puts [catch {after 1 $s} m]$m\n",
                        "n.tcl"));
    run(&tcl);
    CHECK(said("1\n03\n"
               "1cannot run \"set b 2; set c 3\" with eval: a text that is no list needs the compiler on the chip, DGX_TCL_COMPILER\n"
               "1cannot run \"while\" by a name known only at run time without the compiler on the chip, DGX_TCL_COMPILER\n"
               "1cannot run \"set b 2; set c 3\" later: a script made while a script runs must be a list, run as one command\n",
               ""));
    dgx_tcl_deinit(&tcl);
    CHECK(m.used == 0);
}

/* ---- Memory that fails ---- */

/*
 * dgx_tcl_compile(), the console and texts compiled while the scripts run,
 * with memory failing at each allocation in turn: whatever fails, nothing
 * breaks, and every byte comes back when the interpreter ends.
 */
static void test_oom(void)
{
    static const char script[] = "set s {incr n; set l [list a b]}\n"
                                 "set n 0\n"
                                 "foreach i {1 2 3} {eval $s; eval \"incr n $i\"}\n"
                                 "proc p {x} {set b {lappend r $i}; set e {$x + 1}; foreach i {1 2} $b; list [expr $e] $r}\n"
                                 "set c foreach\n"
                                 "$c j {1 2} {incr n}\n"
                                 "after 1 {puts a; puts b}\n"
                                 "puts \"$n [p 4]\"\n";
    for (size_t n = 1;; n++) {
        faulty_t          f = {0, n, false};
        dgx_tcl_memory_t  m = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgx_tcl_t         tcl;
        dgx_tcl_console_t con;
        reset();
        setup(&tcl, &m);
        dgx_tcl_unit_t unit;
        /* the script is compiled when dgx_tcl_compile() runs, a command of the console when it is given */
        if (dgx_tcl_compile(&tcl, script, sizeof script - 1, "oom.tcl", &unit) == DGX_TCL_OK) dgx_tcl_start(&tcl, &unit, 0);
        dgx_tcl_console_init(&con, &tcl, 0);
        static const char command[] = "set q [expr {1 + 2}]; set e {$q * 2}; expr $e";
        dgx_tcl_console_line(&con, command, sizeof command - 1);
        run(&tcl);
        dgx_tcl_console_poll(&con);
        dgx_tcl_console_deinit(&con);
        dgx_tcl_deinit(&tcl);
        if (m.used) {
            fprintf(stderr, "allocation %zu fails: %zu bytes not given back\n", n, m.used);
            CHECK(m.used == 0);
            break;
        }
        if (!f.failed) {
            CHECK(!strcmp(out.s, "11 5 {1 2}\na\nb\n6\n"));
            if (strcmp(out.s, "11 5 {1 2}\na\nb\n6\n")) fprintf(stderr, "    output \"%s\", errors \"%s\"\n", out.s, errors.s);
            break;
        }
        /* a run that met the failure says so, or ends early */
        if (errors.n && !strstr(errors.s, "out of memory")) {
            fprintf(stderr, "allocation %zu fails: errors \"%s\"\n", n, errors.s);
            CHECK(strstr(errors.s, "out of memory"));
            break;
        }
    }
}

/* ---- Texts spoiled at random ---- */

static uint32_t seed = 2026;

static uint32_t rnd(void)
{
    seed = seed * 1103515245u + 12345u;
    return seed >> 8;
}

/* scripts that use what the compiler on the chip compiles, to spoil */
static const char *const bases[] = {
    "set s {incr n}; eval $s; eval \"set x [list a b]\"; puts $x",
    "proc p {a args} {set e {$a * 2}; expr $e}; p 3",
    "set b {lappend r $i}; foreach i {1 2 3} $b; lmap j {4 5} {set j}",
    "set c {$v > 1}; set v 2; if $c {set w yes} else {set w no}; while {$v < 5} {incr v}",
    "set name f; proc $name {x} {return $x}; $name 7; after 0 {puts later}",
    "try {eval {error e}} on error {m o} {dict get $o -errorinfo}; catch {throw {A B} c} m",
    "set l {}; dict for {k v} {a 1 b 2} {lappend l $k}; switch -glob $l {a* {set r 1} default {set r 2}}",
    "global g; upvar 0 g h; set h 1; set c while; $c {$h < 3} {incr h}; string repeat ab 3",
    "struct pt {{x 1} {y 2}}; set p [pt]; set p(x) 5; format %d $p(x)",
    "set s \"puts a; puts b\"; after 1 $s; set t [list eval $s]; eval $t",
};

static const char alphabet[] = "{}[]$\"\\ \n;#()*+-/<>=!&|abcdefgxyz0123456789@.,'?:%\t";

/* a text of a base spoiled: characters removed, put in, changed, or pieces of another base */
static size_t spoil(char *outtext, size_t cap)
{
    const char *base = bases[rnd() % (sizeof bases / sizeof bases[0])];
    size_t      n    = strlen(base);
    if (n >= cap) n = cap - 1;
    memcpy(outtext, base, n);
    int edits = 1 + (int)(rnd() % 4);
    for (int e = 0; e < edits; e++) {
        uint32_t kind = rnd() % 4, at = n ? rnd() % (uint32_t)n : 0;
        if (kind == 0 && n) {
            memmove(outtext + at, outtext + at + 1, n - at - 1);
            n--;
        } else if (kind == 1 && n + 1 < cap) {
            memmove(outtext + at + 1, outtext + at, n - at);
            outtext[at] = alphabet[rnd() % (sizeof alphabet - 1)];
            n++;
        } else if (kind == 2 && n) {
            outtext[at] = alphabet[rnd() % (sizeof alphabet - 1)];
        } else {
            const char *other = bases[rnd() % (sizeof bases / sizeof bases[0])];
            size_t      on = strlen(other), from = rnd() % on, len = 1 + rnd() % 12;
            if (from + len > on) len = on - from;
            if (n + len < cap) {
                memmove(outtext + at + len, outtext + at, n - at);
                memcpy(outtext + at, other + from, len);
                n += len;
            }
        }
    }
    outtext[n] = 0;
    return n;
}

/* the text as a word of Tcl in quotes, each byte written in hex, so that any text is read back as it is */
static void quoted(buf_t *b, const char *text, size_t len)
{
    bput(b, "\"", 1);
    for (size_t i = 0; i < len; i++) {
        char hex[8];
        snprintf(hex, sizeof hex, "\\x%02x", (unsigned char)text[i]);
        bput(b, hex, 4);
    }
    bput(b, "\"", 1);
}

static void test_spoiled(void)
{
    char   text[256];
    buf_t  driver   = {0};
    size_t compiled = 0, ran = 0;
    for (int i = 0; i < 20000; i++) {
        dgx_tcl_memory_t m = DGX_TCL_MEMORY_HEAP(1u << 20);
        dgx_tcl_t        tcl;
        size_t           len = spoil(text, sizeof text);
        setup(&tcl, &m);
        reset();
        /* the text as a module of its own */
        dgx_tcl_unit_t unit;
        if (dgx_tcl_compile(&tcl, text, len, "spoiled.tcl", &unit) == DGX_TCL_OK) {
            compiled++;
            dgx_tcl_start(&tcl, &unit, 0);
        }
        /* and as the text of eval, at the global level and in a procedure */
        driver.n = 0;
        bput(&driver, "set t ", strlen("set t "));
        quoted(&driver, text, len);
        static const char rest[] = "\ncatch {eval $t}\nproc q {t} {set n 0; catch {eval $t}}\ncatch {q $t}\n";
        bput(&driver, rest, sizeof rest - 1);
        if (dgx_tcl_compile(&tcl, driver.s, driver.n, "driver.tcl", &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK) ran++;
        else fprintf(stderr, "spoiled text %d: the driver does not run: %s\n%s", i, text, errors.s);
        for (uint32_t t = 0; t < 4; t++)
            dgx_tcl_step(&tcl, t * 1000, 20000);
        dgx_tcl_deinit(&tcl);
        if (m.used) {
            fprintf(stderr, "spoiled text %d: %zu bytes not given back: %s\n", i, m.used, text);
            CHECK(m.used == 0);
            break;
        }
    }
    CHECK(compiled > 500 && ran == 20000);
    free(driver.s);
}

int main(void)
{
    test_compile();
    test_unit_life();
    test_console();
    test_console_ends();
    test_console_nomem();
    test_console_result_nomem();
    test_transient();
    test_uplevel();
    test_holds();
    test_depth();
    test_sizes();
    test_no_compiler();
    test_oom();
    test_spoiled();
    free(out.s);
    free(errors.s);
    CHECK_DONE();
}

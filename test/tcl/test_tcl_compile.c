/*
 * test_tcl_compile.c
 *
 *  The compiler and the module: listings of compiled scripts, errors of
 *  compiling with their files and lines, the texts of Tcl where Tcl has
 *  the same error, the check of a module when it is opened, modules
 *  spoiled byte by byte, memory that runs out at every allocation in
 *  turn, and the limits of a module.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "check.h"
#include "dgx_tcl_priv.h"
#include "asan_cap.h"

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);

/* DUMP=1 in the environment prints what each case gives */
static bool dump;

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

static void bputs(buf_t *b, const char *text)
{
    bput(b, text, strlen(text));
}

static void bprintf(buf_t *b, const char *fmt, ...)
{
    char    tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    bput(b, tmp, n < 0 ? 0 : (size_t)n);
}

static void put_buf(void *arg, const char *text, size_t len)
{
    bput(arg, text, len);
}

static const char *const names[] = {"a.tcl", "b.tcl", "c.tcl"};

/* the commands the program "has", for opts.known */
static bool known(void *arg, const char *name, size_t len)
{
    (void)arg;
    return len == 4 && !memcmp(name, "beep", 4);
}

static const dgxt_compile_opts_t opts_known = {.known = known};

/*
 * Compiles texts as files a.tcl, b.tcl...: into out the listing, or the
 * error as file:line: text. Every module made must open, and all memory
 * must come back.
 */
static bool compile_n(const char *const *texts, size_t n, const dgxt_compile_opts_t *opts, buf_t *out, uint8_t **keep, size_t *keep_size)
{
    dgxt_source_t files[3];
    for (size_t i = 0; i < n; i++)
        files[i] = (dgxt_source_t){names[i], texts[i], (uint32_t)strlen(texts[i])};
    size_t               used = memory.used;
    uint8_t             *module;
    size_t               size;
    dgxt_compile_error_t err;
    out->n = 0;
    bput(out, "", 0);
    if (!dgxt_compile(&memory, files, n, opts, &module, &size, &err)) {
        CHECK(memory.used == used);
        CHECK(!module && !size);
        bprintf(out, "%s:%u: %s", err.file < n ? names[err.file] : "?", (unsigned)err.line, err.text);
        return false;
    }
    dgxt_unit_t       unit;
    dgxt_unit_error_t why;
    if (!dgxt_unit_open(&memory, &unit, module, size, &why)) {
        bprintf(out, "module does not open: %s, block %u at %u\n", why.what, (unsigned)why.block, (unsigned)why.addr);
        CHECK(!"a compiled module opens");
    } else dgxt_unit_listing(&unit, put_buf, out);
    if (keep) {
        *keep      = module;
        *keep_size = size;
    } else {
        dgxt_free(&memory, module, size);
        CHECK(memory.used == used);
    }
    return true;
}

/* the options compile1(), make() and no_memory() compile with: NULL, or the text kept in the module */
static const dgxt_compile_opts_t *script_opts;
static const dgxt_compile_opts_t  opts_text = {.source = true};

static bool compile1(const char *text, buf_t *out)
{
    return compile_n(&text, 1, script_opts, out, NULL, NULL);
}

static void report(int line, const char *script, const char *got, const char *expected)
{
    fprintf(stderr, "%s:%d: for\n%s\n--- got:\n%s\n--- expected:\n%s\n", __FILE__, line, script, got, expected);
}

#define LISTING(script, expected) check_listing(__LINE__, script, expected)
#define ERROR(script, expected)   check_error(__LINE__, script, expected)

static void check_listing(int line, const char *script, const char *expected)
{
    buf_t out = {0};
    bool  ok  = compile1(script, &out);
    if (dump) printf("==== %d\n%s\n----\n%s", line, script, out.s);
    else if (!ok || strcmp(out.s, expected)) {
        report(line, script, out.s, expected);
        ++check_failures;
    }
    free(out.s);
}

static void check_error(int line, const char *script, const char *expected)
{
    buf_t out = {0};
    bool  ok  = compile1(script, &out);
    if (dump) printf("==== %d\n%s\n----\n%s\n", line, script, out.s);
    else if (ok || strcmp(out.s, expected)) {
        report(line, script, out.s, expected);
        ++check_failures;
    }
    free(out.s);
}

/* ---- Listings ----------------------------------------------------------- */

static void test_listings(void)
{
    /* globals at the global level; a result not used is not made by a command that can do without it, and popped otherwise */
    LISTING("set x 1\nputs $x\nproc p {} {}\n", "proc 0 \"p\": block 1, params\n"
                                                "block 0 script, a.tcl:1, stack 1\n"
                                                "    0     1  push.int       1\n"
                                                "    2        store.g.void   \"x\"\n"
                                                "    5     2  load.g         \"x\"\n"
                                                "    8        invoke.core    puts 1\n"
                                                "   11        pop\n"
                                                "   12     3  proc           0 \"p\"\n"
                                                "   15        push.empty\n"
                                                "   16        done\n"
                                                "block 1 proc \"p\", a.tcl:3, stack 1\n"
                                                "    0     3  push.empty\n"
                                                "    1        done\n");

    /*
     * A procedure: locals by slots, the parameters first; for with the test
     * after the body; continue in a body jumps to next; a comparison of
     * locals, or of a local and a constant, jumps by itself.
     */
    LISTING("proc sum {n {step 1}} {\n"
            "    set s 0\n"
            "    for {set i 0} {$i < $n} {incr i $step} {\n"
            "        if {$i == 5} continue\n"
            "        incr s $i\n"
            "    }\n"
            "    return $s\n"
            "}\n"
            "puts [sum 10]\n",
            "proc 0 \"sum\": block 1, params \"n\" \"step\"=\"1\"\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"sum\"\n"
            "    3     9  push.int       10\n"
            "    5        invoke         \"sum\" 1\n"
            "    9        invoke.core    puts 1\n"
            "   12        done\n"
            "block 1 proc \"sum\", a.tcl:1, locals \"n\" \"step\" \"s\" \"i\", stack 1\n"
            "    0     2  push.int       0\n"
            "    2        store.l.void   2 \"s\"\n"
            "    4     3  push.int       0\n"
            "    6        store.l.void   3 \"i\"\n"
            "    8        jump           31\n"
            "   11     4  jump.cmp.lk    3 \"i\" 5 != 23\n"
            "   20        jump           27\n"
            "   23     5  load.l         3 \"i\"  = incr.ll\n"
            "   25        incr.l.void    2 \"s\"\n"
            "   27     3  load.l         1 \"step\"  = incr.ll\n"
            "   29        incr.l.void    3 \"i\"\n"
            "   31        jump.cmp.ll    3 \"i\" 0 \"n\" < 11\n"
            "   37     7  load.l         2 \"s\"\n"
            "   39        done\n"
            "   40        done\n"
            "      loop 11-27 break 37 continue 27, depth 0\n"
            "      loop 27-31 break 37 continue none, depth 0\n");

    /* catch: the code under the result, at the handler as after the script; result variables of each form */
    LISTING("set r [catch {error oops} msg]\n"
            "catch {set y}\n"
            "catch {incr z} $name\n"
            "catch {} a(1) opts\n",
            "block 0 script, a.tcl:1, stack 4\n"
            "    0     1  push.const     \"oops\"\n"
            "    3        invoke.core    error 1\n"
            "    6        push.int       0\n"
            "    8        swap\n"
            "    9        store.g.void   \"msg\"\n"
            "   12        store.g.void   \"r\"\n"
            "   15     2  load.g         \"y\"\n"
            "   18        push.int       0\n"
            "   20        swap\n"
            "   21        pop\n"
            "   22        pop\n"
            "   23     3  load.g         \"name\"\n"
            "   26        push.int       1\n"
            "   28        incr.g         \"z\"\n"
            "   31        push.int       0\n"
            "   33        swap\n"
            "   34        pick           2\n"
            "   36        swap\n"
            "   37        store.s\n"
            "   38        pop\n"
            "   39        swap\n"
            "   40        pop\n"
            "   41        pop\n"
            "   42     4  push.int       1\n"
            "   44        push.empty\n"
            "   45        push.int       0\n"
            "   47        swap\n"
            "   48        pick           2\n"
            "   50        swap\n"
            "   51        store.ge       \"a\"\n"
            "   54        pop\n"
            "   55        options\n"
            "   56        store.g.void   \"opts\"\n"
            "   59        swap\n"
            "   60        pop\n"
            "   61        done\n"
            "      catch 0-6 to 9, line 1, depth 0\n"
            "      catch 15-18 to 21, line 2, depth 0\n"
            "      catch 26-31 to 34, line 3, depth 1\n"
            "      catch 44-45 to 48, line 4, depth 1\n");

    /* foreach over two lists, constant lists parsed when compiling; a field as a loop variable */
    LISTING("foreach {a b} {1 2 3} c $l {\n    lappend out $a $b $c\n}\nforeach p(x) {1 2} {}\n",
            "block 0 script, a.tcl:1, stack 6\n"
            "    0     1  push.const     list \"1 2 3\"\n"
            "    3        load.list.g    \"l\"\n"
            "    6        foreach.start  2\n"
            "    8        foreach.next   2 40 (2 1)\n"
            "   14        store.g.void   \"a\"\n"
            "   17        store.g.void   \"b\"\n"
            "   20        store.g.void   \"c\"\n"
            "   23     2  load.g         \"a\"\n"
            "   26        load.g         \"b\"\n"
            "   29        load.g         \"c\"\n"
            "   32        lappend.g      \"out\" 3\n"
            "   36        pop\n"
            "   37     1  jump           8\n"
            "   40        popn           3\n"
            "   42     4  push.const     list \"1 2\"\n"
            "   45        foreach.start  1\n"
            "   47        foreach.next   1 63 (1)\n"
            "   52        push.const     \"x\"\n"
            "   55        swap\n"
            "   56        store.ge       \"p\"\n"
            "   59        pop\n"
            "   60        jump           47\n"
            "   63        popn           2\n"
            "   65        push.empty\n"
            "   66        done\n"
            "      loop 23-37 break 40 continue 8, depth 3\n"
            "      info 23-37 foreach, line 1, at 8, depth 3\n");

    /* if, elseif, else and then; an if without else gives the empty string; bodies whose result is not used leave none */
    LISTING("if {$a} then {set r 1} elseif {$b} {set r 2} else {set r 3}\nif {$c} {set r 4}\n", "block 0 script, a.tcl:1, stack 1\n"
                                                                                                "    0     1  load.g         \"a\"\n"
                                                                                                "    3        jump.false     14\n"
                                                                                                "    6        push.int       1\n"
                                                                                                "    8        store.g.void   \"r\"\n"
                                                                                                "   11        jump           33\n"
                                                                                                "   14        load.g         \"b\"\n"
                                                                                                "   17        jump.false     28\n"
                                                                                                "   20        push.int       2\n"
                                                                                                "   22        store.g.void   \"r\"\n"
                                                                                                "   25        jump           33\n"
                                                                                                "   28        push.int       3\n"
                                                                                                "   30        store.g.void   \"r\"\n"
                                                                                                "   33     2  load.g         \"c\"\n"
                                                                                                "   36        jump.false     47\n"
                                                                                                "   39        push.int       4\n"
                                                                                                "   41        store.g        \"r\"\n"
                                                                                                "   44        jump           48\n"
                                                                                                "   47        push.empty\n"
                                                                                                "   48        done\n");

    /* while: break and continue jump; inside a catch they raise */
    LISTING("while {$i < 10} {\n    incr i\n    if {$i == 2} continue\n    if {$i == 7} break\n    catch {break}\n}\n",
            "block 0 script, a.tcl:1, stack 2\n"
            "    0     1  jump           41\n"
            "    3     2  incr.g.k       \"i\" 1\n"
            "    7     3  load.g         \"i\"\n"
            "   10        jump.cmp.k     2 != 21\n"
            "   18        jump           41\n"
            "   21     4  load.g         \"i\"\n"
            "   24        jump.cmp.k     7 != 35\n"
            "   32        jump           52\n"
            "   35     5  break\n"
            "   36        push.int       0\n"
            "   38        swap\n"
            "   39        pop\n"
            "   40        pop\n"
            "   41     1  load.g         \"i\"\n"
            "   44        jump.cmp.k     10 < 3\n"
            "   52        push.empty\n"
            "   53        done\n"
            "      catch 35-36 to 39, line 5, depth 0\n"
            "      loop 3-41 break 52 continue 41, depth 0\n"
            "      info 3-41 while, line 1, at 0, depth 0\n");

    /* for: break in next ends the loop, continue in next is not taken, so it raises */
    LISTING("for {set i 0} {$i < 3} {break} {}\nfor {} {1} {continue} {}\n", "block 0 script, a.tcl:1, stack 1\n"
                                                                             "    0     1  push.int       0\n"
                                                                             "    2        store.g.void   \"i\"\n"
                                                                             "    5        jump           11\n"
                                                                             "    8        jump           22\n"
                                                                             "   11        load.g         \"i\"\n"
                                                                             "   14        jump.cmp.k     3 < 8\n"
                                                                             "   22     2  jump           26\n"
                                                                             "   25        continue\n"
                                                                             "   26        jump           25\n"
                                                                             "   29        push.empty\n"
                                                                             "   30        done\n"
                                                                             "      info 0-5 for start, line 1, at 5, depth 0\n"
                                                                             "      loop 8-11 break 22 continue none, depth 0\n"
                                                                             "      info 8-11 for next, line 1, at 5, depth 0\n"
                                                                             "      loop 25-26 break 29 continue none, depth 0\n"
                                                                             "      info 25-26 for next, line 2, at 22, depth 0\n");

    /*
     * Expressions: && || ?: as jumps, their operands jumping by themselves;
     * literals written as their numbers pushed as numbers, others as
     * written; try.num when the value is an operand; an integer constant
     * taken by its operator.
     */
    LISTING("set a [expr {$a && $b || !$c}]\n"
            "set b [expr {$x ? \"a\" : 0x10}]\n"
            "set c [expr {sin(1.0) + max(1, 2, 3) * -$y ** 2}]\n"
            "set d [expr {$s in {a b c}}]\n"
            "set e [expr {\"0x10\"}]\n"
            "set f [expr {[llength $l] >= 2 && $s ne \"\"}]\n",
            "block 0 script, a.tcl:1, stack 4\n"
            "    0     1  load.g         \"a\"\n"
            "    3        jump.false     12\n"
            "    6        load.g         \"b\"\n"
            "    9        jump.true      23\n"
            "   12        load.g         \"c\"\n"
            "   15        jump.false     23\n"
            "   18        push.int       0\n"
            "   20        jump           25\n"
            "   23        push.int       1\n"
            "   25        store.g.void   \"a\"\n"
            "   28     2  load.g         \"x\"\n"
            "   31        jump.false     40\n"
            "   34        push.const     \"a\"\n"
            "   37        jump           43\n"
            "   40        push.const     \"0x10\"\n"
            "   43        try.num\n"
            "   44        store.g.void   \"b\"\n"
            "   47     3  push.float     1.0\n"
            "   52        call.fn        sin 1\n"
            "   55        push.int       1\n"
            "   57        push.int       2\n"
            "   59        push.int       3\n"
            "   61        call.fn        max 3\n"
            "   64        load.g         \"y\"\n"
            "   67        neg\n"
            "   68        pow.k          2\n"
            "   73        mul\n"
            "   74        add\n"
            "   75        store.g.void   \"c\"\n"
            "   78     4  load.g         \"s\"\n"
            "   81        push.const     list \"a b c\"\n"
            "   84        in\n"
            "   85        store.g.void   \"d\"\n"
            "   88     5  push.const     \"0x10\"\n"
            "   91        try.num\n"
            "   92        store.g.void   \"e\"\n"
            "   95     6  load.list.g    \"l\"\n"
            "   98        llength\n"
            "   99        jump.cmp.k     2 !>= 120\n"
            "  107        load.g         \"s\"\n"
            "  110        push.empty\n"
            "  111        str.ne\n"
            "  112        jump.false     120\n"
            "  115        push.int       1\n"
            "  117        jump           122\n"
            "  120        push.int       0\n"
            "  122        store.g        \"f\"\n"
            "  125        done\n");

    /* variables: fields, names known at run time, unset with options, append, lappend, info exists */
    LISTING("set p(x) 1\n"
            "incr p($k) 2\n"
            "set $n 3\n"
            "set ${q(r s)} 4\n"
            "append a b c\n"
            "append a\n"
            "lappend l\n"
            "lappend l x y\n"
            "unset -nocomplain -- a b($i)\n"
            "unset x y\n"
            "unset $v\n"
            "info exists ::g\n"
            "set ::h [incr ::g]\n"
            "global g\n",
            "block 0 script, a.tcl:1, stack 2\n"
            "    0     1  push.const     \"x\"\n"
            "    3        push.int       1\n"
            "    5        store.ge       \"p\"\n"
            "    8        pop\n"
            "    9     2  load.g         \"k\"\n"
            "   12        push.int       2\n"
            "   14        elem           incr.void \"p\" i\n"
            "   21     3  load.g         \"n\"\n"
            "   24        push.int       3\n"
            "   26        store.s\n"
            "   27        pop\n"
            "   28     4  push.const     \"r s\"\n"
            "   31        load.ge        \"q\"\n"
            "   34        push.int       4\n"
            "   36        store.s\n"
            "   37        pop\n"
            "   38     5  push.const     \"b\"\n"
            "   41        push.const     \"c\"\n"
            "   44        append.g       \"a\" 2\n"
            "   48        pop\n"
            "   49     6  load.g         \"a\"\n"
            "   52        pop\n"
            "   53     7  lappend.g      \"l\" 0\n"
            "   57        pop\n"
            "   58     8  push.const     \"x\"\n"
            "   61        push.const     \"y\"\n"
            "   64        lappend.g      \"l\" 2\n"
            "   68        pop\n"
            "   69     9  load.g         \"i\"\n"
            "   72        unset.g        \"a\" nocomplain\n"
            "   76        pick           0\n"
            "   78        unset.ge       \"b\" nocomplain\n"
            "   82        popn           1\n"
            "   84    10  unset.g        \"x\" complain\n"
            "   88        unset.g        \"y\" complain\n"
            "   92    11  load.g         \"v\"\n"
            "   95        invoke.core    unset 1\n"
            "   98        pop\n"
            "   99    12  exists.g       \"::g\"\n"
            "  102        pop\n"
            "  103    13  push.int       1\n"
            "  105        incr.g         \"::g\"\n"
            "  108        store.g.void   \"::h\"\n"
            "  111    14  push.empty\n"
            "  112        done\n");

    /* in a procedure: locals, global aliases, ::name, a dynamic name, a field of a local */
    LISTING("proc f {a args} {\n"
            "    global g\n"
            "    set ::h $g\n"
            "    set $a 1\n"
            "    set m($a) 2\n"
            "    info exists m(x)\n"
            "}\n",
            "proc 0 \"f\": block 1, params \"a\" \"args\" (args)\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"f\"\n"
            "    3        push.empty\n"
            "    4        done\n"
            "block 1 proc \"f\", a.tcl:1, locals \"a\" \"args\" \"g\" \"m\", stack 2\n"
            "    0     2  global         2 \"g\" \"g\"\n"
            "    4     3  load.l         2 \"g\"\n"
            "    6        store.g.void   \"::h\"\n"
            "    9     4  load.l         0 \"a\"\n"
            "   11        push.int       1\n"
            "   13        store.s\n"
            "   14        pop\n"
            "   15     5  load.l         0 \"a\"  = elem.set.lk\n"
            "   17        push.int       2\n"
            "   19        elem           store.void 3 \"m\" i\n"
            "   26     6  push.const     \"x\"\n"
            "   29        exists.le      3 \"m\"\n"
            "   31        done\n");

    /*
     * an element: the integers of its index on the stack, added up by the instruction, which has a small constant after a
     * sign in it, as it has 0 after ??; a constant index is a field by its name
     */
    LISTING("proc f {v i} {\n    set a [expr {$v($i-1,$i) ?? 7}]\n    set a [expr {$v($i,$i+127) ?? 0}]\n    set a $v($i-128)\n    return "
            "$v($i+$a)\n}\nincr ::k(3,$n)\nputs $p(3)\n",
            "proc 0 \"f\": block 1, params \"v\" \"i\"\n"
            "block 0 script, a.tcl:1, stack 3\n"
            "    0     1  proc           0 \"f\"\n"
            "    3     7  push.int       3\n"
            "    5        load.g         \"n\"\n"
            "    8        push.int       1\n"
            "   10        elem           incr.void \"::k\" i,i\n"
            "   17     8  push.int       3\n"
            "   19        load.ge        \"p\"\n"
            "   22        invoke.core    puts 1\n"
            "   25        done\n"
            "block 1 proc \"f\", a.tcl:1, locals \"v\" \"i\" \"a\", stack 3\n"
            "    0     2  load.l         1 \"i\"  = load.ll\n"
            "    2        load.l         1 \"i\"\n"
            "    4        push.int       7\n"
            "    6        elem           load.else 0 \"v\" i-1,i\n"
            "   13        try.num\n"
            "   14        store.l.void   2 \"a\"\n"
            "   16     3  load.l         1 \"i\"  = elem.lls\n"
            "   18        load.l         1 \"i\"\n"
            "   20        elem           load.zero 0 \"v\" i,i+127\n"
            "   27        try.num\n"
            "   28        store.l.void   2 \"a\"\n"
            "   30     4  load.l         1 \"i\"\n"
            "   32        push.i32       128\n"
            "   37        elem           load 0 \"v\" i-i\n"
            "   44        store.l.void   2 \"a\"\n"
            "   46     5  load.l         1 \"i\"  = load.ll\n"
            "   48        load.l         2 \"a\"\n"
            "   50        elem           load 0 \"v\" i+i\n"
            "   57        done\n"
            "   58        done\n");

    /*
     * a path: its steps on the stack, a small constant in the instruction; a name after a dot, a step in pieces and one field
     * are a text
     */
    LISTING("proc f {c i} {\n    set a $c($i+1.flap.end)\n    set c(2.x) 5\n    foreach v $c($i.x) {}\n    return [expr {$c(end) ?? 0}]\n}\n"
            "incr ::k($n.x)\nset p(1..x) 2\nset p($a$b.x) 2\n",
            "proc 0 \"f\": block 1, params \"c\" \"i\"\n"
            "block 0 script, a.tcl:1, stack 3\n"
            "    0     1  proc           0 \"f\"\n"
            "    3     7  load.g         \"n\"\n"
            "    6        push.const     \"x\"\n"
            "    9        push.int       1\n"
            "   11        path           incr.void \"::k\" s.s\n"
            "   17     8  push.const     \"1..x\"\n"
            "   20        push.int       2\n"
            "   22        store.ge       \"p\"\n"
            "   25        pop\n"
            "   26     9  load.g         \"a\"\n"
            "   29        load.g         \"b\"\n"
            "   32        push.const     \".x\"\n"
            "   35        concat         3\n"
            "   37        push.int       2\n"
            "   39        store.ge       \"p\"\n"
            "   42        done\n"
            "block 1 proc \"f\", a.tcl:1, locals \"c\" \"i\" \"a\" - - \"v\", stack 3\n"
            "    0     2  load.l         1 \"i\"\n"
            "    2        push.const     \"flap\"\n"
            "    5        push.const     \"end\"\n"
            "    8        path           load 0 \"c\" s+1.s.s\n"
            "   14        store.l.void   2 \"a\"\n"
            "   16     3  push.int       2\n"
            "   18        push.const     \"x\"\n"
            "   21        push.int       5\n"
            "   23        path           store.void 0 \"c\" s.s\n"
            "   29     4  load.l         1 \"i\"\n"
            "   31        push.const     \"x\"\n"
            "   34        path           load.list 0 \"c\" s.s\n"
            "   40        foreach.start.l 1 3 -\n"
            "   43        foreach.next.l 1 3 - 54 (1)  = foreach.next.ll\n"
            "   49        store.l.void   5 \"v\"\n"
            "   51        jump           43\n"
            "   54        foreach.end.l  1 3 -\n"
            "   57     5  push.const     \"end\"\n"
            "   60        path           load.zero 0 \"c\" s\n"
            "   66        try.num\n"
            "   67        done\n"
            "   68        done\n");

    /* {*}: words joined into a list for the call; list itself needs no call, nor llength, nor lindex of one constant index */
    LISTING("proc f {args} {}\nlist {*}$a b\nputs {*}$x\nf {*}$args c d\n{*}$cmd\n$cmd a\nlindex {a b c} 1\nllength $l\n",
            "proc 0 \"f\": block 1, params \"args\" (args)\n"
            "block 0 script, a.tcl:1, stack 3\n"
            "    0     1  proc           0 \"f\"\n"
            "    3     2  load.list.g    \"a\"\n"
            "    6        push.const     \"b\"\n"
            "    9        list           1\n"
            "   11        list.concat    2\n"
            "   13        pop\n"
            "   14     3  load.list.g    \"x\"\n"
            "   17        invoke.core.x  puts\n"
            "   19        pop\n"
            "   20     4  load.list.g    \"args\"\n"
            "   23        push.const     \"c\"\n"
            "   26        push.const     \"d\"\n"
            "   29        list           2\n"
            "   31        list.concat    2\n"
            "   33        invoke.x       \"f\"\n"
            "   36        pop\n"
            "   37     5  load.list.g    \"cmd\"\n"
            "   40        invoke.dyn.x\n"
            "   41        pop\n"
            "   42     6  load.g         \"cmd\"\n"
            "   45        push.const     \"a\"\n"
            "   48        invoke.dyn     2\n"
            "   50        pop\n"
            "   51     7  push.const     list \"a b c\"\n"
            "   54        lindex.k       1\n"
            "   59        pop\n"
            "   60     8  load.list.g    \"l\"\n"
            "   63        llength\n"
            "   64        done\n"
            "block 1 proc \"f\", a.tcl:1, locals \"args\", stack 1\n"
            "    0     1  push.empty\n"
            "    1        done\n");

    /* switch: a pattern written as it is, compared as a string, one instruction; -glob and -nocase compare by string */
    LISTING("proc f {at} {\n    switch $at { tick {return 1} tock - again {return 2} default {return 3} }\n}\nswitch -glob -- $x { t* {} }\n",
            "proc 0 \"f\": block 1, params \"at\"\n"
            "block 0 script, a.tcl:1, stack 4\n"
            "    0     1  proc           0 \"f\"\n"
            "    3     4  load.g         \"x\"\n"
            "    6        push.const     \"match\"\n"
            "    9        push.const     \"t*\"\n"
            "   12        pick           2\n"
            "   14        invoke.core    string 3\n"
            "   17        jump.true      25\n"
            "   20        pop\n"
            "   21        push.empty\n"
            "   22        jump           32\n"
            "   25        pop\n"
            "   26        push.const     \"t*\"\n"
            "   29        push.empty\n"
            "   30        swap\n"
            "   31        pop\n"
            "   32        done\n"
            "      info 29-30 switch arm, line 4, at 6, depth 1\n"
            "block 1 proc \"f\", a.tcl:1, locals \"at\", stack 1\n"
            "    0     2  load.l         0 \"at\"\n"
            "    2        case           \"tick\" 20\n"
            "    7        case           \"tock\" 27\n"
            "   12        case           \"again\" 27\n"
            "   17        jump           34\n"
            "   20        pop\n"
            "   21        push.int       1\n"
            "   23        done\n"
            "   24        jump           38\n"
            "   27        pop\n"
            "   28        push.int       2\n"
            "   30        done\n"
            "   31        jump           38\n"
            "   34        pop\n"
            "   35        push.int       3\n"
            "   37        done\n"
            "   38        done\n");

    /* return: done outside a catch, return inside one; with options it runs as a command */
    LISTING("proc f {} {\n    catch {return 5} r\n    return $r\n}\nreturn -code error x\nreturn\n",
            "proc 0 \"f\": block 1, params\n"
            "block 0 script, a.tcl:1, stack 3\n"
            "    0     1  proc           0 \"f\"\n"
            "    3     5  push.const     \"-code\"\n"
            "    6        push.const     \"error\"\n"
            "    9        push.const     \"x\"\n"
            "   12        invoke.core    return 3\n"
            "   15        pop\n"
            "   16     6  push.empty\n"
            "   17        done\n"
            "   18        done\n"
            "block 1 proc \"f\", a.tcl:1, locals \"r\", stack 2\n"
            "    0     2  push.int       5\n"
            "    2        return\n"
            "    3        push.int       0\n"
            "    5        swap\n"
            "    6        store.l.void   0 \"r\"\n"
            "    8        pop\n"
            "    9     3  load.l         0 \"r\"\n"
            "   11        done\n"
            "   12        done\n"
            "      catch 0-3 to 6, line 1, depth 0\n");

    /*
     * Words without substitutions need no braces; with backslash sequences they compile from their value. An if with
     * such a word Tcl runs uncompiled: an error that leaves its body is then at the if, at an instruction of its own.
     * An expression of several words that calls no command needs none.
     */
    LISTING("while 1 {break}\nif \\x31 \"puts \\\"hi\\\"\"\nset v [expr {1} + {2}]\nexpr 1+\\\n  2\n",
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  jump           6\n"
            "    3        jump           9\n"
            "    6        jump           3\n"
            "    9     2  push.empty\n"
            "   10        pop\n"
            "   11        push.const     \"hi\"\n"
            "   14        invoke.core    puts 1\n"
            "   17        pop\n"
            "   18     3  push.int       1\n"
            "   20        add.k          2\n"
            "   25        store.g.void   \"v\"\n"
            "   28     4  push.int       1\n"
            "   30        add.k          2\n"
            "   35        done\n"
            "      loop 3-6 break 9 continue 6, depth 0\n"
            "      info 3-6 while, line 1, at 0, depth 0\n"
            "      info 11-18 late, line 2, at 9, depth 0\n");

    /* one that calls a command is evaluated when expr runs: an error of the command is then at expr */
    LISTING("proc f {} {expr {1 +} {[g]}}\nproc g {} {}\n", "proc 0 \"f\": block 1, params\n"
                                                            "proc 1 \"g\": block 2, params\n"
                                                            "block 0 script, a.tcl:1, stack 1\n"
                                                            "    0     1  proc           0 \"f\"\n"
                                                            "    3     2  proc           1 \"g\"\n"
                                                            "    6        push.empty\n"
                                                            "    7        done\n"
                                                            "block 1 proc \"f\", a.tcl:1, stack 2\n"
                                                            "    0     1  invoke         \"g\" 0\n"
                                                            "    4        add.k          1\n"
                                                            "    9        push.empty\n"
                                                            "   10        pop\n"
                                                            "   11        done\n"
                                                            "      info 0-9 late, line 1, at 9, depth 0\n"
                                                            "block 2 proc \"g\", a.tcl:2, stack 1\n"
                                                            "    0     2  push.empty\n"
                                                            "    1        done\n");

    /* a call of a procedure defined later; a procedure defined inside another */
    LISTING("later 1\nproc outer {} {\n    proc inner {x} {return $x}\n    inner 2\n}\nproc later {x} {outer}\n",
            "proc 0 \"inner\": block 2, params \"x\"\n"
            "proc 1 \"outer\": block 1, params\n"
            "proc 2 \"later\": block 3, params \"x\"\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  push.int       1\n"
            "    2        invoke         \"later\" 1\n"
            "    6        pop\n"
            "    7     2  proc           1 \"outer\"\n"
            "   10     6  proc           2 \"later\"\n"
            "   13        push.empty\n"
            "   14        done\n"
            "block 1 proc \"outer\", a.tcl:2, stack 1\n"
            "    0     3  proc           0 \"inner\"\n"
            "    3     4  push.int       2\n"
            "    5        invoke         \"inner\" 1\n"
            "    9        done\n"
            "block 2 proc \"inner\", a.tcl:3, locals \"x\", stack 1\n"
            "    0     3  load.l         0 \"x\"\n"
            "    2        done\n"
            "    3        done\n"
            "block 3 proc \"later\", a.tcl:6, locals \"x\", stack 1\n"
            "    0     6  invoke         \"outer\" 0\n"
            "    4        done\n");

    /* try at the global level, which Tcl runs uncompiled: ranges of its scripts say so; the outcome raised again at the end */
    LISTING("try {error a} on error {m} {set m} finally {set f 1}\n", "block 0 script, a.tcl:1, stack 5\n"
                                                                      "    0     1  push.const     \"a\"\n"
                                                                      "    3        invoke.core    error 1\n"
                                                                      "    6        push.empty\n"
                                                                      "    7        push.empty\n"
                                                                      "    8        jump           41\n"
                                                                      "   11        swap\n"
                                                                      "   12        try.match      list \"1\" 21\n"
                                                                      "   17        outcome\n"
                                                                      "   18        jump           41\n"
                                                                      "   21        outcome\n"
                                                                      "   22        pick           2\n"
                                                                      "   24        store.g.void   \"m\"\n"
                                                                      "   27        load.g         \"m\"\n"
                                                                      "   30        push.int       0\n"
                                                                      "   32        swap\n"
                                                                      "   33        during\n"
                                                                      "   34        jump           41\n"
                                                                      "   37        during\n"
                                                                      "   38        jump           41\n"
                                                                      "   41        push.int       1\n"
                                                                      "   43        store.g        \"f\"\n"
                                                                      "   46        pop\n"
                                                                      "   47        jump           51\n"
                                                                      "   50        during\n"
                                                                      "   51        raise\n"
                                                                      "   52        done\n"
                                                                      "      info 0-6 try, line 1, depth 0\n"
                                                                      "      catch 0-6 to 11, line 1, depth 0\n"
                                                                      "      info 22-27 try vars, line 1, depth 3\n"
                                                                      "      info 27-30 try on, line 1, depth 3\n"
                                                                      "      catch 22-30 to 37, line 1, depth 3\n"
                                                                      "      info 41-46 try finally, line 1, depth 3\n"
                                                                      "      catch 41-46 to 50, line 1, depth 3\n");

    /* try in a procedure: handlers chosen by try.match, on ok entered from the end of the body, "-" going on to the next script */
    LISTING("proc p {} {try {f} trap {A B} {m o} {set m} on ok {r} - on break {} {set r b}}\nproc f {} {}\n",
            "proc 0 \"p\": block 1, params\n"
            "proc 1 \"f\": block 2, params\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"p\"\n"
            "    3     2  proc           1 \"f\"\n"
            "    6        push.empty\n"
            "    7        done\n"
            "block 1 proc \"p\", a.tcl:1, locals \"m\" \"o\" \"r\", stack 5\n"
            "    0     1  invoke         \"f\" 0\n"
            "    4        push.int       0\n"
            "    6        jump           48\n"
            "    9        swap\n"
            "   10        try.match      list \"1 A B\" 24\n"
            "   15        try.match      list \"3\" 56\n"
            "   20        outcome\n"
            "   21        jump           75\n"
            "   24        outcome\n"
            "   25        pick           2\n"
            "   27        store.l.void   0 \"m\"\n"
            "   29        pick           1\n"
            "   31        store.l.void   1 \"o\"\n"
            "   33        load.l         0 \"m\"\n"
            "   35        push.int       0\n"
            "   37        swap\n"
            "   38        during\n"
            "   39        popn           2\n"
            "   41        jump           76\n"
            "   44        during\n"
            "   45        jump           75\n"
            "   48        outcome\n"
            "   49        pick           2\n"
            "   51        store.l.void   2 \"r\"\n"
            "   53        jump           57\n"
            "   56        outcome\n"
            "   57        push.const     \"b\"\n"
            "   60        store.l        2 \"r\"\n"
            "   62        push.int       0\n"
            "   64        swap\n"
            "   65        during\n"
            "   66        popn           2\n"
            "   68        jump           76\n"
            "   71        during\n"
            "   72        jump           75\n"
            "   75        raise\n"
            "   76        done\n"
            "      catch 0-4 to 9, depth 0\n"
            "      catch 25-35 to 44, depth 3\n"
            "      catch 49-53 to 71, depth 3\n"
            "      catch 57-62 to 71, depth 3\n"
            "block 2 proc \"f\", a.tcl:2, stack 1\n"
            "    0     2  push.empty\n"
            "    1        done\n");

    /*
     * Conditions jump by themselves: a comparison of two locals, of a local
     * and a constant on either side, of values; && || ! as jumps, the
     * operands of ?: as values; a condition known when compiling.
     */
    LISTING("proc p {a b} {\n"
            "    if {$a > 0 && $b > 100} {incr a}\n"
            "    if {!($a < 5) || $b == $a} {set b 1} else {set b 2}\n"
            "    while {1} {if {[incr a -1] < 0} break}\n"
            "    if {$a ? $b > 2 : 0} {set b 0.5}\n"
            "    if {-5 < $a} {puts x}\n"
            "    expr {$a > 1 && $b > 1}\n"
            "}\n",
            "proc 0 \"p\": block 1, params \"a\" \"b\"\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"p\"\n"
            "    3        push.empty\n"
            "    4        done\n"
            "block 1 proc \"p\", a.tcl:1, locals \"a\" \"b\", stack 1\n"
            "    0     2  jump.cmp.lk    0 \"a\" 0 !> 21\n"
            "    9        jump.cmp.lk    1 \"b\" 100 !> 21\n"
            "   18        incr.l.k       0 \"a\" 1  = incr.jump.lk\n"
            "   21     3  jump.cmp.lk    0 \"a\" 5 !< 36\n"
            "   30        jump.cmp.ll    1 \"b\" 0 \"a\" != 43\n"
            "   36        push.int       1\n"
            "   38        store.l.void   1 \"b\"\n"
            "   40        jump           47\n"
            "   43        push.int       2\n"
            "   45        store.l.void   1 \"b\"\n"
            "   47     4  jump           65\n"
            "   50        push.int       -1\n"
            "   52        incr.l         0 \"a\"\n"
            "   54        jump.cmp.k     0 !< 65\n"
            "   62        jump           68\n"
            "   65        jump           50\n"
            "   68     5  load.l         0 \"a\"\n"
            "   70        jump.false     83\n"
            "   73        load.l         1 \"b\"\n"
            "   75        gt.k           2\n"
            "   80        jump           85\n"
            "   83        push.int       0\n"
            "   85        jump.false     95\n"
            "   88        push.float     0.5\n"
            "   93        store.l.void   1 \"b\"\n"
            "   95     6  jump.cmp.lk    0 \"a\" -5 !> 111\n"
            "  104        push.const     \"x\"\n"
            "  107        invoke.core    puts 1\n"
            "  110        pop\n"
            "  111     7  jump.cmp.lk    0 \"a\" 1 !> 134\n"
            "  120        jump.cmp.lk    1 \"b\" 1 !> 134\n"
            "  129        push.int       1\n"
            "  131        jump           136\n"
            "  134        push.int       0\n"
            "  136        done\n"
            "      loop 50-65 break 68 continue 65, depth 0\n");

    /* numbers: a literal written as its number is pushed as the number; an integer or a float constant taken by its operator, on either side where
     * that is the same */
    LISTING("proc p {a} {\n"
            "    set a [expr {($a * 3 + 1) % 1000}]\n"
            "    set b [expr {2 * $a + 1.5 * $a - 100000}]\n"
            "    list 1000 1.0 0x10 08 1e3 -7 [expr {-7}] [expr {$a < 3}]\n"
            "}\n",
            "proc 0 \"p\": block 1, params \"a\"\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"p\"\n"
            "    3        push.empty\n"
            "    4        done\n"
            "block 1 proc \"p\", a.tcl:1, locals \"a\" \"b\", stack 8\n"
            "    0     2  load.l         0 \"a\"  = mul.lks\n"
            "    2        mul.k          3\n"
            "    7        add.k          1\n"
            "   12        mod.k          1000\n"
            "   17        store.l.void   0 \"a\"\n"
            "   19     3  load.l         0 \"a\"  = mul.lks\n"
            "   21        mul.k          2\n"
            "   26        load.l         0 \"a\"  = mul.lfs\n"
            "   28        mul.kf         1.5\n"
            "   33        add\n"
            "   34        sub.k          100000\n"
            "   39        store.l.void   1 \"b\"\n"
            "   41     4  push.i32       1000\n"
            "   46        push.float     1.0\n"
            "   51        push.const     \"0x10\"\n"
            "   54        push.const     \"08\"\n"
            "   57        push.const     \"1e3\"\n"
            "   60        push.int       -7\n"
            "   62        push.int       -7\n"
            "   64        load.l         0 \"a\"\n"
            "   66        lt.k           3\n"
            "   71        list           8\n"
            "   73        done\n");

    /*
     * a float constant taken by +, -, * and /, on either side where that is the same, negated too, but for one that is not written as its number;
     * after ms and after next ms written as they are pause by an instruction, which pushes nothing when the result is not used
     */
    LISTING("proc p {f i} {\n"
            "    set f [expr {$f * 0.5 + 0.25 * $i - -1.5}]\n"
            "    set i [expr {$i / 2.0 - $f / -0.5 + 1e3 * $f}]\n"
            "    expr {0.5 - $f}\n"
            "}\n"
            "proc q {} {\n"
            "    after 5\n"
            "    after next 10\n"
            "    set r [after n 0x10]\n"
            "    after next $r\n"
            "    after 1.5\n"
            "    after 2 {puts x}\n"
            "}\n",
            "proc 0 \"p\": block 1, params \"f\" \"i\"\n"
            "proc 1 \"q\": block 2, params\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"p\"\n"
            "    3     6  proc           1 \"q\"\n"
            "    6        push.empty\n"
            "    7        done\n"
            "block 1 proc \"p\", a.tcl:1, locals \"f\" \"i\", stack 2\n"
            "    0     2  load.l         0 \"f\"  = mul.lfs\n"
            "    2        mul.kf         0.5\n"
            "    7        load.l         1 \"i\"  = mul.lfs\n"
            "    9        mul.kf         0.25\n"
            "   14        add\n"
            "   15        sub.kf         -1.5\n"
            "   20        store.l.void   0 \"f\"\n"
            "   22     3  load.l         1 \"i\"\n"
            "   24        div.kf         2.0\n"
            "   29        load.l         0 \"f\"\n"
            "   31        div.kf         -0.5\n"
            "   36        sub\n"
            "   37        push.const     \"1e3\"\n"
            "   40        mul.l          0 \"f\"\n"
            "   42        add\n"
            "   43        store.l.void   1 \"i\"\n"
            "   45     4  push.float     0.5\n"
            "   50        sub.l          0 \"f\"\n"
            "   52        done\n"
            "block 2 proc \"q\", a.tcl:6, locals \"r\", stack 3\n"
            "    0     7  pause          5 void\n"
            "    6     8  pause          next 10 void\n"
            "   12     9  pause          next 16\n"
            "   18        store.l.void   0 \"r\"\n"
            "   20    10  push.const     \"next\"\n"
            "   23        load.l         0 \"r\"\n"
            "   25        invoke.core    after 2\n"
            "   28        pop\n"
            "   29    11  push.float     1.5\n"
            "   34        invoke.core    after 1\n"
            "   37        pop\n"
            "   38    12  push.int       2\n"
            "   40        push.const     block 3\n"
            "   43        push.const     \"puts x\"\n"
            "   46        invoke.core    after 3\n"
            "   49        done\n"
            "block 3 script, a.tcl:12, stack 1\n"
            "    0    12  push.const     \"x\"\n"
            "    3        invoke.core    puts 1\n"
            "    6        done\n");

    /* < and the others take an integer constant on the right only, their errors naming the operator; lt gt le ge order strings */
    LISTING("proc p {a} {\n"
            "    list [expr {5 < $a}] [expr {$a >= 5}] [expr {$a lt \"b\"}] [expr {$a ge 5}]\n"
            "}\n",
            "proc 0 \"p\": block 1, params \"a\"\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"p\"\n"
            "    3        push.empty\n"
            "    4        done\n"
            "block 1 proc \"p\", a.tcl:1, locals \"a\", stack 4\n"
            "    0     2  push.int       5\n"
            "    2        load.l         0 \"a\"\n"
            "    4        lt\n"
            "    5        load.l         0 \"a\"\n"
            "    7        ge.k           5\n"
            "   12        load.l         0 \"a\"\n"
            "   14        push.const     \"b\"\n"
            "   17        str.lt\n"
            "   18        load.l         0 \"a\"\n"
            "   20        str.ge.k       5\n"
            "   25        list           4\n"
            "   27        done\n");

    /* results not used are not made: set, incr of each kind, if without else, a turn of for in two instructions; globals as well; lindex of a
     * constant index */
    LISTING("proc p {n l} {\n"
            "    set s 0\n"
            "    for {set i 0} {$i < $n} {incr i} {incr s [lindex $l end-1]}\n"
            "    incr s 1000\n"
            "    if {$s} {set s 1}\n"
            "    lindex $l 5\n"
            "}\n"
            "set g 0\n"
            "incr g\n"
            "incr g $g\n"
            "set h [incr g -1]\n",
            "proc 0 \"p\": block 1, params \"n\" \"l\"\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"p\"\n"
            "    3     8  push.int       0\n"
            "    5        store.g.void   \"g\"\n"
            "    8     9  incr.g.k       \"g\" 1\n"
            "   12    10  load.g         \"g\"\n"
            "   15        incr.g.void    \"g\"\n"
            "   18    11  push.int       -1\n"
            "   20        incr.g         \"g\"\n"
            "   23        store.g        \"h\"\n"
            "   26        done\n"
            "block 1 proc \"p\", a.tcl:1, locals \"n\" \"l\" \"s\" \"i\", stack 1\n"
            "    0     2  push.int       0\n"
            "    2        store.l.void   2 \"s\"\n"
            "    4     3  push.int       0\n"
            "    6        store.l.void   3 \"i\"\n"
            "    8        jump           23\n"
            "   11        load.list.l    1 \"l\"\n"
            "   13        lindex.k       -2\n"
            "   18        incr.l.void    2 \"s\"\n"
            "   20        incr.l.k       3 \"i\" 1  = incr.jump.ll\n"
            "   23        jump.cmp.ll    3 \"i\" 0 \"n\" < 11\n"
            "   29     4  push.i32       1000\n"
            "   34        incr.l.void    2 \"s\"\n"
            "   36     5  load.l         2 \"s\"\n"
            "   38        jump.false     45\n"
            "   41        push.int       1\n"
            "   43        store.l.void   2 \"s\"\n"
            "   45     6  load.list.l    1 \"l\"\n"
            "   47        lindex.k       5\n"
            "   52        done\n"
            "      loop 11-20 break 29 continue 20, depth 0\n"
            "      loop 20-23 break 29 continue none, depth 0\n");

    /*
     * uplevel is a call by its name. A script written as it is becomes a
     * body of its own that finds its variables by their names, after the
     * level, 1 when the call gives none; words of a script are joined; a
     * script from a substitution, or a level from one, is left to the call.
     */
    LISTING("proc f {s} {\n"
            "    uplevel 1 {incr a; set b $a}\n"
            "    uplevel set c 1\n"
            "    uplevel #0 $s\n"
            "    uplevel 2 set $s\n"
            "    uplevel $s {incr a}\n"
            "}\n",
            "proc 0 \"f\": block 1, params \"s\"\n"
            "block 0 script, a.tcl:1, stack 1\n"
            "    0     1  proc           0 \"f\"\n"
            "    3        push.empty\n"
            "    4        done\n"
            "block 1 proc \"f\", a.tcl:1, locals \"s\", stack 4\n"
            "    0     2  push.const     \"uplevel\"\n"
            "    3        push.int       1\n"
            "    5        push.const     block 2\n"
            "    8        invoke.dyn     3\n"
            "   10        pop\n"
            "   11     3  push.const     \"uplevel\"\n"
            "   14        push.int       1\n"
            "   16        push.const     block 3\n"
            "   19        invoke.dyn     3\n"
            "   21        pop\n"
            "   22     4  push.const     \"uplevel\"\n"
            "   25        push.const     \"#0\"\n"
            "   28        load.l         0 \"s\"\n"
            "   30        invoke.dyn     3\n"
            "   32        pop\n"
            "   33     5  push.const     \"uplevel\"\n"
            "   36        push.int       2\n"
            "   38        push.const     \"set\"\n"
            "   41        load.l         0 \"s\"\n"
            "   43        invoke.core    concat 2\n"
            "   46        invoke.dyn     3\n"
            "   48        pop\n"
            "   49     6  push.const     \"uplevel\"\n"
            "   52        load.l         0 \"s\"\n"
            "   54        push.const     \"incr a\"\n"
            "   57        invoke.dyn     3\n"
            "   59        done\n"
            "block 2 body, a.tcl:2, variables by name, stack 2\n"
            "    0     2  push.const     \"a\"\n"
            "    3        push.int       1\n"
            "    5        incr.s\n"
            "    6        pop\n"
            "    7        push.const     \"b\"\n"
            "   10        push.const     \"a\"\n"
            "   13        load.s\n"
            "   14        store.s\n"
            "   15        done\n"
            "block 3 body, a.tcl:3, variables by name, stack 2\n"
            "    0     3  push.const     \"c\"\n"
            "    3        push.int       1\n"
            "    5        store.s\n"
            "    6        done\n");
}

/* ---- Errors ------------------------------------------------------------- */

static void test_errors(void)
{
    /* errors of the text, from the parser, at the line of the place */
    ERROR("set x [", "a.tcl:1: missing close-bracket");
    ERROR("set x 1\nputs \"a", "a.tcl:2: missing \"");
    ERROR("set x {a}b", "a.tcl:1: extra characters after close-brace");
    ERROR("if {1 +} {}", "a.tcl:1: missing operand at _@_\nin expression \"1 +_@_\"");
    ERROR("set x 1\nif {1} {\n  set y 2\n  set z [\n}\n", "a.tcl:4: missing close-bracket");
    ERROR("while {1} {\n  expr {$a + }\n}\n", "a.tcl:2: missing operand at _@_\nin expression \"$a + _@_\"");
    ERROR("expr {wide(1)}", "a.tcl:1: invalid command name \"tcl::mathfunc::wide\"");
    ERROR("expr {sin()}", "a.tcl:1: not enough arguments for math function \"sin\"");
    ERROR("expr {2147483648}", "a.tcl:1: integer overflow");

    /* commands that are not known: none of the core, no procedure of the files, not known to the program */
    ERROR("foo 1", "a.tcl:1: invalid command name \"foo\"");
    ERROR("set x 1\nproc f {} {\n    set y 2\n    foo\n}\n", "a.tcl:4: invalid command name \"foo\"");
    ERROR("expr {[unknown2]}", "a.tcl:1: invalid command name \"unknown2\"");
    ERROR("if 1 {} else {x y}", "a.tcl:1: invalid command name \"x\"");

    /* the number of words, with the texts of Tcl */
    ERROR("set", "a.tcl:1: wrong # args: should be \"set varName ?newValue?\"");
    ERROR("set a b c", "a.tcl:1: wrong # args: should be \"set varName ?newValue?\"");
    ERROR("incr", "a.tcl:1: wrong # args: should be \"incr varName ?increment?\"");
    ERROR("incr x 1 2", "a.tcl:1: wrong # args: should be \"incr varName ?increment?\"");
    ERROR("append", "a.tcl:1: wrong # args: should be \"append varName ?value ...?\"");
    ERROR("lappend", "a.tcl:1: wrong # args: should be \"lappend varName ?value ...?\"");
    ERROR("info", "a.tcl:1: wrong # args: should be \"info subcommand ?arg ...?\"");
    ERROR("info exists", "a.tcl:1: wrong # args: should be \"info exists varName\"");
    ERROR("info exists a b", "a.tcl:1: wrong # args: should be \"info exists varName\"");
    ERROR("info body x", "a.tcl:1: info body is not supported");
    ERROR("expr", "a.tcl:1: wrong # args: should be \"expr arg ?arg ...?\"");
    ERROR("while", "a.tcl:1: wrong # args: should be \"while test command\"");
    ERROR("while 1", "a.tcl:1: wrong # args: should be \"while test command\"");
    ERROR("for", "a.tcl:1: wrong # args: should be \"for start test next command\"");
    ERROR("foreach x", "a.tcl:1: wrong # args: should be \"foreach varList list ?varList list ...? command\"");
    ERROR("foreach x {} {} {}", "a.tcl:1: wrong # args: should be \"foreach varList list ?varList list ...? command\"");
    ERROR("break 1", "a.tcl:1: wrong # args: should be \"break\"");
    ERROR("continue 1", "a.tcl:1: wrong # args: should be \"continue\"");
    ERROR("proc a b", "a.tcl:1: wrong # args: should be \"proc name args body\"");
    ERROR("catch", "a.tcl:1: wrong # args: should be \"catch script ?resultVarName? ?optionVarName?\"");
    ERROR("catch {} a b c", "a.tcl:1: wrong # args: should be \"catch script ?resultVarName? ?optionVarName?\"");
    ERROR("error", "a.tcl:1: wrong # args: should be \"error message ?errorInfo? ?errorCode?\"");
    ERROR("lindex", "a.tcl:1: wrong # args: should be \"lindex list ?index ...?\"");
    ERROR("llength a b", "a.tcl:1: wrong # args: should be \"llength list\"");
    ERROR("puts a b c d", "a.tcl:1: wrong # args: should be \"puts ?-nonewline? ?channelId? string\"");

    /* if, with its own texts */
    ERROR("if", "a.tcl:1: wrong # args: no expression after \"if\" argument");
    ERROR("if 1", "a.tcl:1: wrong # args: no script following \"1\" argument");
    ERROR("if {$x > 1}", "a.tcl:1: wrong # args: no script following \"$x > 1\" argument");
    ERROR("if 1 then", "a.tcl:1: wrong # args: no script following \"then\" argument");
    ERROR("if 1 {} else", "a.tcl:1: wrong # args: no script following \"else\" argument");
    ERROR("if 1 {} elseif", "a.tcl:1: wrong # args: no expression after \"elseif\" argument");
    ERROR("if 1 {} elseif 1", "a.tcl:1: wrong # args: no script following \"1\" argument");
    ERROR("if 0 {} a b", "a.tcl:1: wrong # args: extra words after \"else\" clause in \"if\" command");
    ERROR("if 0 {} else {} x", "a.tcl:1: wrong # args: extra words after \"else\" clause in \"if\" command");

    /* conditions and expressions with substitutions must be in braces; bodies must be known */
    ERROR("while $x<10 {}", "a.tcl:1: condition of \"while\" must be in braces or have no substitution");
    ERROR("if [x] {}", "a.tcl:1: condition of \"if\" must be in braces or have no substitution");
    ERROR("for {} \"$i<1\" {} {}", "a.tcl:1: condition of \"for\" must be in braces or have no substitution");
    ERROR("expr $x", "a.tcl:1: expression of \"expr\" must be in braces or have no substitution");
    ERROR("expr {1} + $x", "a.tcl:1: expression of \"expr\" must be in braces or have no substitution");
    ERROR("if {1} $b", "a.tcl:1: body of \"if\" must be in braces or have no substitution");
    ERROR("while 1 [list]", "a.tcl:1: body of \"while\" must be in braces or have no substitution");
    ERROR("for $s {1} {} {}", "a.tcl:1: start of \"for\" must be in braces or have no substitution");
    ERROR("for {} {1} $n {}", "a.tcl:1: next of \"for\" must be in braces or have no substitution");
    ERROR("catch $s", "a.tcl:1: script of \"catch\" must be in braces or have no substitution");
    ERROR("foreach $v {1} {}", "a.tcl:1: varList of \"foreach\" must be in braces or have no substitution");
    ERROR("foreach x {1} $b", "a.tcl:1: body of \"foreach\" must be in braces or have no substitution");
    ERROR("proc $n {} {}", "a.tcl:1: name of \"proc\" must have no substitution");
    ERROR("proc a $b {}", "a.tcl:1: args of \"proc\" must be in braces or have no substitution");
    ERROR("proc a {} $c", "a.tcl:1: body of \"proc\" must be in braces or have no substitution");
    ERROR("if {*}$y", "a.tcl:1: {*} cannot be used with \"if\"");
    ERROR("set x [expr {*}$y]", "a.tcl:1: {*} cannot be used with \"expr\"");

    /* numbers outside int32_t where a constant word is read as an integer */
    ERROR("incr x 3000000000", "a.tcl:1: integer overflow");
    ERROR("incr x -0x80000001", "a.tcl:1: integer overflow");

    /* no namespaces */
    ERROR("a::b 1", "a.tcl:1: namespaces are not supported");
    ERROR("set a::b 1", "a.tcl:1: namespaces are not supported");
    ERROR("set x $a::b", "a.tcl:1: namespaces are not supported");
    ERROR("set x ${::a::b}", "a.tcl:1: namespaces are not supported");
    ERROR("proc a::b {} {}", "a.tcl:1: namespaces are not supported");
    ERROR("global a::x", "a.tcl:1: namespaces are not supported");

    /* procedures */
    ERROR("proc set {} {}", "a.tcl:1: \"set\" is a core command and cannot be redefined");
    ERROR("proc ::while {} {}", "a.tcl:1: \"while\" is a core command and cannot be redefined");
    ERROR("proc a {{}} {}", "a.tcl:1: argument with no name");
    ERROR("proc a {{x 1 2}} {}", "a.tcl:1: too many fields in argument specifier \"x 1 2\"");
    ERROR("proc a {a::b} {}", "a.tcl:1: formal parameter \"a::b\" is not a simple name");
    ERROR("proc a {{a::b 1}} {}", "a.tcl:1: formal parameter \"a::b\" is not a simple name");
    ERROR("proc a {a(b)} {}", "a.tcl:1: formal parameter \"a(b)\" is an array element");
    ERROR("proc a {\"x} {}", "a.tcl:1: unmatched open quote in list");
    ERROR("proc a {} {global x(a)}", "a.tcl:1: bad variable name \"x(a)\": can't create a scalar variable that looks like an array element");

    /* foreach */
    ERROR("foreach {} {1} {}", "a.tcl:1: foreach varlist is empty");
    ERROR("foreach {a {b} {1} {}", "a.tcl:1: missing close-brace");
    ERROR("foreach \"a {b\" {1} {}", "a.tcl:1: unmatched open brace in list");
}

/* errors in the second file, and procedures one file defines for another */
static void test_files(void)
{
    buf_t       out   = {0};
    const char *ab[2] = {"proc f {} {g}\n", "proc g {} {return 1}\nf\n"};
    CHECK(compile_n(ab, 2, NULL, &out, NULL, NULL));
    CHECK(strstr(out.s, "block 0 script, a.tcl:1") && strstr(out.s, "block 1 script, b.tcl:1") && strstr(out.s, "proc \"g\", b.tcl:1"));
    const char *bad[2] = {"set x 1\n", "set y 2\n\nset\n"};
    CHECK(!compile_n(bad, 2, NULL, &out, NULL, NULL));
    CHECK(!strcmp(out.s, "b.tcl:3: wrong # args: should be \"set varName ?newValue?\""));
    const char *call[2] = {"set x 1\nh 1\n", "set y 2\n"};
    CHECK(!compile_n(call, 2, NULL, &out, NULL, NULL));
    CHECK(!strcmp(out.s, "a.tcl:2: invalid command name \"h\""));

    /* a command the program knows: called by its name */
    const char *beep = "beep 100\n::beep 200\n";
    CHECK(compile_n(&beep, 1, &opts_known, &out, NULL, NULL));
    CHECK(strstr(out.s, "invoke         \"beep\" 1"));
    CHECK(!compile_n(&beep, 1, NULL, &out, NULL, NULL));
    free(out.s);
}

/* ---- The module -------------------------------------------------------- */

static const char sum_script[] = "proc sum {n {step 1}} {\n"
                                 "    set s 0\n"
                                 "    for {set i 0} {$i < $n} {incr i $step} {\n"
                                 "        if {$i == 5} continue\n"
                                 "        incr s $i\n"
                                 "    }\n"
                                 "    return $s\n"
                                 "}\n"
                                 "puts [sum 10]\n"
                                 "foreach x {1 2.5 {3 4}} {set f \"1.50\"}\n";

/* a module in memory of the heap, at an address divisible by 4 */
static uint8_t *make(const char *script, size_t *size)
{
    buf_t    out = {0};
    uint8_t *module;
    CHECK(compile_n(&script, 1, script_opts, &out, &module, size));
    free(out.s);
    return module;
}

static const dgxt_ustr_t *find_str(const dgxt_unit_t *u, const char *text)
{
    for (uint32_t k = 0; k < u->head->nconsts; k++)
        if (dgxt_unit_const_kind(u, k) == DGXT_CONST_STR) {
            const dgxt_ustr_t *s = dgxt_unit_str(u, k);
            if (s->len == strlen(text) && !memcmp(dgxt_ustr_bytes(s), text, s->len)) return s;
        }
    return NULL;
}

static void test_module(void)
{
    size_t            size;
    uint8_t          *module = make(sum_script, &size);
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    CHECK(dgxt_unit_open(&memory, &u, module, size, &why));
    CHECK(u.head->nscripts == 1 && u.head->nblocks == 2 && u.head->nprocs == 1 && u.head->size == size);
    CHECK(!memcmp(u.head->magic, "DGXT", 4) && u.head->version == DGXT_VERSION);

    /* the procedure, its parameters and defaults */
    const dgxt_block_t *p = dgxt_unit_proc(&u, 0);
    CHECK(u.procs[0] == 1 && p->nparams == 2 && !p->flags && u.blocks[1].nlocals == 4 && u.blocks[1].kind == DGXT_BLOCK_PROC);
    const uint16_t *defaults = dgxt_block_defaults(&u, p);
    CHECK(defaults[0] == DGXT_NONE16 && defaults[1] < u.head->nconsts);
    const dgxt_ustr_t *one = dgxt_unit_str(&u, defaults[1]);
    CHECK(one->len == 1 && one->num == 1 + DGXT_NUM_INT && one->i == 1);

    /* strings carry the number they read as; one text is one constant; a number written as its text is no string */
    const dgxt_ustr_t *f = find_str(&u, "1.50"), *sum = find_str(&u, "sum");
    CHECK(f && f->num == 1 + DGXT_NUM_FLOAT && f->f == 1.5f);
    CHECK(!find_str(&u, "10"));
    CHECK(sum && sum->num == 1 + DGXT_NUM_NONE);
    uint32_t sums = 0;
    for (uint32_t k = 0; k < u.head->nconsts; k++)
        sums += dgxt_unit_const_kind(&u, k) == DGXT_CONST_STR && dgxt_unit_str(&u, k) == sum;
    CHECK(sums == 1);

    /* the constant list of foreach, parsed: its text and elements are module strings */
    const dgxt_ulist_t *list = NULL;
    for (uint32_t k = 0; k < u.head->nconsts; k++)
        if (dgxt_unit_const_kind(&u, k) == DGXT_CONST_LIST) list = dgxt_unit_list(&u, k);
    CHECK(list && list->count == 3);
    if (list && list->count == 3) {
        const dgxt_ustr_t *t = dgxt_ulist_text(list), *e2 = dgxt_ulist_item(list, 1), *e3 = dgxt_ulist_item(list, 2);
        CHECK(t->len == 11 && !memcmp(dgxt_ustr_bytes(t), "1 2.5 {3 4}", 11));
        CHECK(e2->num == 1 + DGXT_NUM_FLOAT && e2->f == 2.5f);
        CHECK(e3->len == 3 && !memcmp(dgxt_ustr_bytes(e3), "3 4", 3) && e3->num == 1 + DGXT_NUM_NONE);
        dgxt_value_t v = dgxt_value_ulist(list);
        CHECK(dgxt_list_count(v) == 3 && dgxt_list_item(v, 0).kind == DGXT_INT && dgxt_list_item(v, 0).i == 1);
        CHECK(dgxt_list_item(v, 1).kind == DGXT_FLOAT && dgxt_list_item(v, 1).f == 2.5f && dgxt_list_item(v, 2).kind == DGXT_USTR);
    }

    /* names: the procedure as a command, the globals as variables */
    bool cmd = false, var = false;
    for (uint32_t n = 0; n < u.head->nnames; n++) {
        const dgxt_ustr_t *name = dgxt_unit_str(&u, u.names[n].name);
        cmd |= u.names[n].kind == DGXT_NAME_COMMAND && name == sum && !u.names[n].sig;
        var |= u.names[n].kind == DGXT_NAME_VARIABLE && name == find_str(&u, "x");
    }
    CHECK(cmd && var);

    /* lines of the code of the procedure, as the listing shows them */
    CHECK(dgxt_unit_line(&u, 1, 0) == 2 && dgxt_unit_line(&u, 1, 2) == 2 && dgxt_unit_line(&u, 1, 4) == 3);
    CHECK(dgxt_unit_line(&u, 1, 11) == 4 && dgxt_unit_line(&u, 1, 25) == 5 && dgxt_unit_line(&u, 1, 37) == 7);
    CHECK(dgxt_unit_line(&u, 0, 0) == 1 && dgxt_unit_line(&u, 0, 3) == 9);

    /* links: one per name, empty, and emptied again for commands */
    size_t used = memory.used;
    CHECK(dgxt_unit_links(&memory, &u) == DGXT_OK);
    for (uint32_t n = 0; n < u.head->nnames; n++) {
        CHECK(!u.links[n]);
        u.links[n] = &u;
    }
    dgxt_unit_links_reset(&u);
    for (uint32_t n = 0; n < u.head->nnames; n++)
        CHECK((u.links[n] == NULL) == (u.names[n].kind == DGXT_NAME_COMMAND));
    dgxt_unit_links_free(&memory, &u);
    CHECK(memory.used == used && !u.links);

    /* the core commands by name */
    CHECK(dgxt_core_find("set", 3) == DGXT_CORE_SET && dgxt_core_find("::puts", 6) == DGXT_CORE_PUTS && dgxt_core_find("sets", 4) < 0);
    CHECK(dgxt_core_find("", 0) < 0 && dgxt_core_find("s", 1) < 0 && dgxt_core_find("zz", 2) < 0 && dgxt_core_find("&C.0x1", 6) < 0 &&
          dgxt_core_find("dict for pairs", 14) < 0 && dgxt_core_find("set\0", 4) < 0);
    /* the table of their order by names, written by hand: each command once, in the order of strcmp(), each found by its name */
    bool listed[DGXT_CORE_COUNT] = {false};
    for (uint32_t i = 0; i < DGXT_CORE_COUNT; i++) {
        uint8_t k = dgxt_core_by_name[i];
        CHECK(k < DGXT_CORE_COUNT && !listed[k]);
        if (k >= DGXT_CORE_COUNT) continue;
        listed[k] = true;
        CHECK(!i || strcmp(dgxt_core[dgxt_core_by_name[i - 1]].name, dgxt_core[k].name) < 0);
        CHECK(dgxt_core_find(dgxt_core[k].name, strlen(dgxt_core[k].name)) == ((dgxt_core[k].flags & DGXT_CORE_INNER) ? -1 : (int)k));
    }
    char usage[DGXT_USAGE_MAX];
    dgxt_core_usage(DGXT_CORE_BREAK, usage);
    CHECK(!strcmp(usage, "wrong # args: should be \"break\""));
    dgxt_free(&memory, module, size);
}

/* ---- Spoiled modules ---------------------------------------------------- */

/* opens a copy of a module with one change: the reason it does not open, or NULL */
static const char *open_changed(const uint8_t *module, size_t size, void (*change)(uint8_t *, dgxt_unit_t *))
{
    uint8_t          *copy = malloc(size);
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    memcpy(copy, module, size);
    CHECK(dgxt_unit_open(&memory, &u, copy, size, &why));
    change(copy, &u);
    size_t used = memory.used;
    bool   ok   = dgxt_unit_open(&memory, &u, copy, size, &why);
    CHECK(memory.used == used);
    free(copy);
    return ok ? NULL : why.what;
}

static uint8_t *code_of(uint8_t *m, dgxt_unit_t *u, uint32_t block)
{
    return m + u->blocks[block].code;
}

/* the first instruction of op in a block, or NULL */
static uint8_t *find_insn(uint8_t *m, dgxt_unit_t *u, uint32_t block, uint8_t op)
{
    dgxt_insn_t in;
    uint8_t    *code = code_of(m, u, block);
    for (uint32_t pc = 0; pc < u->blocks[block].size && dgxt_insn_decode(code, u->blocks[block].size, pc, &in); pc += in.len)
        if (in.op == op) return code + pc;
    return NULL;
}

static void bad_magic(uint8_t *m, dgxt_unit_t *u)
{
    m[0] = 'X';
}

static void bad_version(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_header_t *)(void *)m)->version = DGXT_VERSION + 1;
}

static void old_version(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_header_t *)(void *)m)->version = DGXT_VERSION_MIN - 1;
}

static void bad_size(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_header_t *)(void *)m)->size -= 4;
}

static void bad_table(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_header_t *)(void *)m)->nconsts = 100000;
}

static void jump_inside(uint8_t *m, dgxt_unit_t *u)
{
    uint8_t *j = find_insn(m, u, 1, DGXT_I_JUMP);
    j[1]       = 1; /* inside the first instruction, push.int 0 */
    j[2]       = 0;
}

static void jump_out(uint8_t *m, dgxt_unit_t *u)
{
    uint8_t *j = find_insn(m, u, 1, DGXT_I_JUMP);
    j[1] = j[2] = 0xff;
}

static void shallow_stack(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_block_t *)(void *)(m + u->head->blocks))[1].stack = 0;
}

static void const_out(uint8_t *m, dgxt_unit_t *u)
{
    uint8_t *k = find_insn(m, u, 0, DGXT_I_PUSH_CONST);
    k[1] = k[2] = 0xfe;
}

static void off_the_end(uint8_t *m, dgxt_unit_t *u)
{
    code_of(m, u, 0)[u->blocks[0].size - 1] = DGXT_I_POP;
}

static void underflow(uint8_t *m, dgxt_unit_t *u)
{
    code_of(m, u, 1)[0] = DGXT_I_POP;
    code_of(m, u, 1)[1] = DGXT_I_POP;
}

static void bad_opcode(uint8_t *m, dgxt_unit_t *u)
{
    code_of(m, u, 1)[0] = DGXT_I_COUNT;
}

static void local_out(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 1, DGXT_I_STORE_L_VOID)[1] = 4;
}

static void local_in_script(uint8_t *m, dgxt_unit_t *u)
{
    uint8_t *store = find_insn(m, u, 0, DGXT_I_STORE_G_VOID);
    store[0]       = DGXT_I_STORE_L_VOID;
    store[1]       = 0;
    store[2]       = DGXT_I_POP; /* the third byte of store.g.void becomes an instruction of its own */
}

static void cmp_local_out(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 1, DGXT_I_JUMP_CMP_LL)[2] = 4;
}

static void cmp_outcomes(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 1, DGXT_I_JUMP_CMP_LK)[6] = (DGXT_CMP_GE | DGXT_CMP_ALL) + 1;
}

static void cmp_target(uint8_t *m, dgxt_unit_t *u)
{
    uint8_t *j = find_insn(m, u, 1, DGXT_I_JUMP_CMP_LL);
    j[4]       = 1; /* inside the first instruction */
    j[5]       = 0;
}

/* where a record of the module opened lies in its copy m */
#define IN_COPY(m, u, p) ((void *)((m) + ((const uint8_t *)(p) - (u)->base)))

static void ranges_swapped(uint8_t *m, dgxt_unit_t *u)
{
    dgxt_range_t *r   = IN_COPY(m, u, dgxt_block_ranges(u, &u->blocks[0]));
    dgxt_range_t  tmp = r[0];
    r[0]              = r[1];
    r[1]              = tmp;
}

static void range_depth(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_range_t *)IN_COPY(m, u, dgxt_block_ranges(u, &u->blocks[0])))[0].depth = 1;
}

static void lines_order(uint8_t *m, dgxt_unit_t *u)
{
    dgxt_line_t *l = (dgxt_line_t *)(void *)(m + dgxt_block_debug(u, 1)->lines);
    l[1].addr      = l[0].addr;
}

static void proc_block(uint8_t *m, dgxt_unit_t *u)
{
    ((uint16_t *)(void *)(m + u->head->procs))[0] = 0;
}

static void proc_params(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_block_t *)IN_COPY(m, u, dgxt_unit_proc(u, 0)))->nparams = 5;
}

/* a parameter without a name, which only a local the code keeps has */
static void param_unnamed(uint8_t *m, dgxt_unit_t *u)
{
    ((uint16_t *)IN_COPY(m, u, dgxt_block_locals(u, dgxt_unit_proc(u, 0))))[0] = DGXT_NONE16;
}

/* the last two constants swapped, which lie in the order of their numbers */
static void consts_swapped(uint8_t *m, dgxt_unit_t *u)
{
    uint32_t *consts = (uint32_t *)(void *)(m + u->head->consts), n = u->head->nconsts, t = consts[n - 1];
    consts[n - 1] = consts[n - 2];
    consts[n - 2] = t;
}

static void name_kind(uint8_t *m, dgxt_unit_t *u)
{
    for (uint32_t n = 0; n < u->head->nnames; n++)
        if (u->names[n].kind == DGXT_NAME_COMMAND) ((dgxt_name_t *)(void *)(m + u->head->names))[n].kind = DGXT_NAME_VARIABLE;
}

static void str_unterminated(uint8_t *m, dgxt_unit_t *u)
{
    const dgxt_ustr_t *s                               = dgxt_unit_str(u, 0);
    ((uint8_t *)(uintptr_t)dgxt_ustr_bytes(s))[s->len] = 'x';
}

static void fn_count(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_CALL_FN)[2] = 2;
}

/* the script of uplevel, block 2 of its module, a body that finds its variables by their names: given a parent, a flag unknown, a local */
static void named_parent(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_block_t *)(void *)(m + u->head->blocks))[2].parent = 1;
}

static void named_flag(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_block_t *)(void *)(m + u->head->blocks))[2].flags = 2;
}

static void named_script(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_block_t *)(void *)(m + u->head->blocks))[0].flags = DGXT_BLOCK_NAMED;
}

static void named_local(uint8_t *m, dgxt_unit_t *u)
{
    uint8_t *k = find_insn(m, u, 2, DGXT_I_PUSH_INT);
    k[0]       = DGXT_I_LOAD_L;
    k[1]       = 0;
}

/* a call of uplevel by its number, which only a call by its name makes */
static void core_uplevel(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_INVOKE_CORE)[1] = DGXT_CORE_UPLEVEL;
}

#define SPOILED(module, size, change, reason)                                                               \
    do {                                                                                                    \
        const char *why_ = open_changed(module, size, change);                                              \
        if (!why_ || strcmp(why_, reason)) {                                                                \
            fprintf(stderr, "%s:%d: %s gives %s\n", __FILE__, __LINE__, #change, why_ ? why_ : "no error"); \
            ++check_failures;                                                                               \
        }                                                                                                   \
    } while (0)

/* every joined instruction, each once at least */
static const char joined_script[] = "proc f {a b l} {\n"
                                    "  set r [expr {$a + $b}]; set r [expr {$a * $b}]; set r [expr {$a * $b + $a}]\n"
                                    "  set s [expr {($a + $b) * ($a - $b) - ($a * $b)}]\n"
                                    "  set s [expr {($a + 5) * ($a - 6) * ($a * 7) * ($a + 0.5) * ($a * 1.5)}]\n"
                                    "  set s [expr {($a + 1) % $b}]; set s $r; incr s $a; lset l $a 5\n"
                                    "  foreach e $l { set s [list $a $b [lindex $l $a] [expr {$a + [lindex $l $b]}]] }\n"
                                    "  if {$a * 2 < 1.5} { return 1 }; if {$a * 2 < $b} { return 2 }\n"
                                    "  set s $l($a); set s $l($a,$b); list $l($a) $l($a,$b); set s [expr {$a + $l($b) + $l($a,$b)}]\n"
                                    "  set l($a) 5; set l($a) $b; set l($a,$b) 5; incr l($a) 5; set l($a,$b) $r\n"
                                    "  while {$a < 5} { incr a }; while {$a < $b} { incr a 2 }; list\n"
                                    "}\n"
                                    "puts [f 1 2 [list 1 2 3]]\n";

/* the first instruction of a block joined as op, or NULL */
static uint8_t *find_joined(uint8_t *m, dgxt_unit_t *u, uint32_t block, uint8_t op)
{
    dgxt_insn_t in;
    uint8_t    *code = code_of(m, u, block);
    for (uint32_t pc = 0; pc < u->blocks[block].size && dgxt_insn_decode(code, u->blocks[block].size, pc, &in); pc += in.len)
        if (in.joined == op) return code + pc;
    return NULL;
}

static void joined_other(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_ADD_LLL)[2] = DGXT_I_SUB_L;
}

static void joined_not_last(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_ADD_LLL)[4] = DGXT_I_LOAD_L;
}

static void joined_within(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_ADD_LLL)[2] = DGXT_I_ADD_SLL;
}

static void joined_local_out(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_ADD_LLL)[5] = 200;
}

static void joined_wide(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_ADD_LKS)[4] = 1; /* add.k of 261 */
}

static void joined_words(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_LINDEX_LLS)[6] = 1; /* lindex of the list alone */
}

static void joined_core(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_LINDEX_LLS)[5] = DGXT_CORE_LINDEX + 1;
}

static void joined_stored(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_ELEM_SET_LK)[5] = DGXT_ELEM_INCR_VOID << DGXT_ELEM_SHIFT; /* what of elem */
}

static void joined_rows(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_ELEM_LL)[4] = DGXT_ELEM_ADD << 1; /* the shape: a second integer that is not there */
}

static void joined_added(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_ELEM_LL)[7] = 1; /* a constant the shape tells nothing of */
}

static void joined_counter(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_INCR_JUMP_LK)[4]++; /* the jump compares another local than the one counted */
}

static void joined_counters(uint8_t *m, dgxt_unit_t *u)
{
    find_joined(m, u, 1, DGXT_I_INCR_JUMP_LL)[4]++;
}

static void path_steps(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_PATH)[2] = DGXT_PATH_MAX + 1;
}

static void path_no_steps(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_PATH)[2] = 0;
}

static void path_bent(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_PATH)[2] |= 2 << 4;
}

static void path_unbent(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_PATH)[5] = 0;
}

static void path_what(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_PATH)[1] = DGXT_ELEM_WHATS << DGXT_ELEM_SHIFT | DGXT_ELEM_GLOBAL;
}

static void path_list(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_PATH)[1] |= DGXT_PATH_LIST | DGXT_ELEM_STORE << DGXT_ELEM_SHIFT;
}

static void path_local(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_PATH)[1] &= (uint8_t)~DGXT_ELEM_FORM;
}

static void path_name(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_PATH)[4] = 0x7f;
}

static void test_path_spoiled(void)
{
    size_t   size;
    uint8_t *module = make("puts $c(0.$i+1)\n", &size);
    SPOILED(module, size, path_steps, "bad shape");
    SPOILED(module, size, path_no_steps, "bad shape");
    SPOILED(module, size, path_bent, "bad shape");
    SPOILED(module, size, path_unbent, "bad shape");
    SPOILED(module, size, path_what, "bad flags");
    SPOILED(module, size, path_list, "bad flags");
    SPOILED(module, size, path_local, "local out of range");
    SPOILED(module, size, path_name, "bad variable name");
    dgxt_free(&memory, module, size);
}

/* a joined instruction is refused unless those it stands for follow it, and every one of them is made by the compiler */
static void test_joined(void)
{
    size_t            size;
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    uint8_t          *module = make(joined_script, &size);
    CHECK(dgxt_unit_open(&memory, &u, module, size, &why));
    for (uint32_t op = DGXT_I_JOINED; op < DGXT_I_COUNT; op++) {
        if (!dgxt_insn_joined((uint8_t)op)) continue;
        uint8_t *at = find_joined(module, &u, 1, (uint8_t)op);
        /* the calls of the commands vector get and vector set, which this program has not: test_tcl_vector.c */
        if (op == DGXT_I_ELEM_GET || op == DGXT_I_ELEM_PUT_K || op == DGXT_I_ELEM_PUT_L) continue;
        if (!at) {
            fprintf(stderr, "%s:%d: no joined instruction %u\n", __FILE__, __LINE__, (unsigned)op);
            ++check_failures;
            continue;
        }
        /* cut anywhere, it is none */
        uint32_t len = dgxt_joined_len(at, 64, 0, (uint8_t)op);
        CHECK(len > 0);
        for (uint32_t n = 0; n < len; n++)
            CHECK(!dgxt_joined_len(at, n, 0, (uint8_t)op));
    }
    SPOILED(module, size, joined_other, "bad joined instruction");
    SPOILED(module, size, joined_not_last, "bad joined instruction");
    SPOILED(module, size, joined_within, "bad joined instruction");
    SPOILED(module, size, joined_local_out, "local out of range");
    SPOILED(module, size, joined_wide, "bad joined instruction");
    SPOILED(module, size, joined_words, "bad joined instruction");
    SPOILED(module, size, joined_core, "bad joined instruction");
    SPOILED(module, size, joined_stored, "bad joined instruction");
    SPOILED(module, size, joined_rows, "bad shape");
    SPOILED(module, size, joined_added, "bad shape");
    SPOILED(module, size, joined_counter, "bad joined instruction");
    SPOILED(module, size, joined_counters, "bad joined instruction");
    dgxt_free(&memory, module, size);
}

static void test_spoiled(void)
{
    size_t   size, size2;
    uint8_t *module = make(sum_script, &size);
    SPOILED(module, size, bad_magic, "not a module");
    SPOILED(module, size, bad_version, "too new");
    SPOILED(module, size, old_version, "too old");
    SPOILED(module, size, bad_size, "wrong size");
    SPOILED(module, size, bad_table, "table out of bounds");
    SPOILED(module, size, jump_inside, "bad jump");
    SPOILED(module, size, jump_out, "bad jump");
    SPOILED(module, size, shallow_stack, "stack deeper than declared");
    SPOILED(module, size, const_out, "constant out of range");
    SPOILED(module, size, off_the_end, "code runs off the end");
    SPOILED(module, size, underflow, "stack underflow");
    SPOILED(module, size, bad_opcode, "bad instruction");
    SPOILED(module, size, local_out, "local out of range");
    SPOILED(module, size, local_in_script, "local out of range");
    SPOILED(module, size, cmp_local_out, "local out of range");
    SPOILED(module, size, cmp_outcomes, "bad comparison");
    SPOILED(module, size, cmp_target, "bad jump");
    SPOILED(module, size, lines_order, "bad line table");
    SPOILED(module, size, proc_block, "bad procedure block");
    SPOILED(module, size, proc_params, "bad procedure parameters");
    SPOILED(module, size, param_unnamed, "bad procedure parameters");
    SPOILED(module, size, consts_swapped, "constants out of order");
    SPOILED(module, size, name_kind, "bad command name");
    SPOILED(module, size, str_unterminated, "bad string constant");

    uint8_t *nested = make("while 1 {catch {break}}\nexpr {sin(1)}\n", &size2);
    SPOILED(nested, size2, ranges_swapped, "ranges out of order");
    SPOILED(nested, size2, range_depth, "stack deeper than declared");
    SPOILED(nested, size2, fn_count, "bad count");

    size_t   size3, size4;
    uint8_t *level = make("proc f {} {uplevel 1 {incr a}}\n", &size3), *call = make("puts x\n", &size4);
    SPOILED(level, size3, named_parent, "bad block flags");
    SPOILED(level, size3, named_flag, "bad block flags");
    SPOILED(level, size3, named_script, "bad procedure parameters");
    SPOILED(level, size3, named_local, "local out of range");
    SPOILED(call, size4, core_uplevel, "bad core command");

    /* not at an address divisible by 4 */
    uint8_t          *odd = malloc(size + 1);
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    memcpy(odd + 1, module, size);
    CHECK(!dgxt_unit_open(&memory, &u, odd + 1, size, &why) && !strcmp(why.what, "not a module"));
    CHECK(!dgxt_unit_open(&memory, &u, module, 8, &why));
    free(odd);
    dgxt_free(&memory, module, size);
    dgxt_free(&memory, nested, size2);
    dgxt_free(&memory, level, size3);
    dgxt_free(&memory, call, size4);
}

/* ---- Modules built by hand ---------------------------------------------- */

/*
 * A module made byte by byte, to give the check what a compiler never
 * makes. Offsets of records are kept from the start of the records, after
 * the tables, and moved when the module is built. A block keeps each of
 * its tables where it was put, and a procedure its own name and default
 * values: the module built lays them out as the format has them, after
 * the code of the block, in a record of the lines and the text of each
 * block, and the name of a procedure on its block.
 */
typedef struct
{
    uint32_t code, lines, ranges, locals, cmds, line;
    uint16_t size, nlines, nranges, ncmds, stack, file, source, name, parent;
    uint8_t  kind, nlocals;
} mb_block_t;

typedef struct
{
    uint16_t name, block;
    uint32_t defaults;
    uint8_t  nparams, flags;
    uint16_t reserved;
} mb_proc_t;

typedef struct
{
    uint8_t     data[8192];
    uint32_t    len;
    uint32_t    consts[16];
    uint32_t    nconsts;
    dgxt_name_t names[4];
    uint32_t    nnames;
    mb_block_t  blocks[4];
    uint32_t    nblocks;
    mb_proc_t   procs[2];
    uint32_t    nprocs;
} mb_t;

static uint32_t mb_rec(mb_t *m, const void *bytes, uint32_t n, uint32_t align)
{
    while (m->len % align)
        m->data[m->len++] = 0;
    uint32_t at = m->len;
    memcpy(m->data + at, bytes, n);
    m->len += n;
    return at;
}

/* a string constant, its number as the compiler gives it, unless num is set */
static uint32_t mb_str(mb_t *m, const char *text, int num)
{
    dgxt_ustr_t s = {.len = (uint32_t)strlen(text)};
    dgxt_num_t   n;
    dgxt_value_t v;
    dgxt_num_parse(text, s.len, &n);
    if (dgxt_exact_number(text, s.len, &v)) s.exact = v.kind;
    s.num = num >= 0 ? (uint8_t)num : (uint8_t)(n.kind + 1);
    if (n.kind == DGXT_NUM_INT) s.i = n.i;
    else if (n.kind == DGXT_NUM_FLOAT) s.f = n.f;
    uint32_t at = mb_rec(m, &s, sizeof s, 4);
    mb_rec(m, text, s.len + 1, 1);
    m->consts[m->nconsts] = at | DGXT_CONST_STR;
    return m->nconsts++;
}

/* a list constant of the strings given, NULL ended, its text the first */
static uint32_t mb_list(mb_t *m, const char *text, ...)
{
    uint32_t    strs[8], n = 0;
    const char *item;
    va_list     ap;
    uint32_t    t = mb_str(m, text, -1);
    va_start(ap, text);
    while ((item = va_arg(ap, const char *)))
        strs[n++] = mb_str(m, item, -1);
    va_end(ap);
    dgxt_ulist_t l  = {n, 0};
    uint32_t     at = mb_rec(m, &l, sizeof l, 4);
    for (uint32_t i = 0; i < n; i++) {
        int32_t off = (int32_t)(m->consts[strs[i]] & ~3u) - (int32_t)at;
        mb_rec(m, &off, 4, 4);
    }
    int32_t toff = (int32_t)(m->consts[t] & ~3u) - (int32_t)at;
    memcpy(m->data + at + 4, &toff, 4);
    m->consts[m->nconsts] = at | DGXT_CONST_LIST;
    return m->nconsts++;
}

static uint32_t mb_code(mb_t *m, uint32_t block)
{
    m->consts[m->nconsts] = mb_rec(m, &block, 4, 4) | DGXT_CONST_CODE;
    return m->nconsts++;
}

static uint32_t mb_block(mb_t *m, uint8_t kind, const uint8_t *code, uint32_t size, uint16_t stack, const dgxt_range_t *ranges, uint32_t nranges)
{
    mb_block_t *b = &m->blocks[m->nblocks];
    memset(b, 0, sizeof *b);
    b->kind    = kind;
    b->code    = mb_rec(m, code, size, 1);
    b->size    = (uint16_t)size;
    b->stack   = stack;
    b->ranges  = nranges ? mb_rec(m, ranges, nranges * (uint32_t)sizeof *ranges, 4) : 0;
    b->nranges = (uint16_t)nranges;
    b->name    = DGXT_NONE16;
    b->parent  = DGXT_NONE16;
    b->source  = DGXT_NONE16;
    b->file    = 0; /* the first constant is the name of the file */
    b->line    = 1;
    return m->nblocks++;
}

/* the procedure whose block is block, or NULL */
static const mb_proc_t *mb_proc_of(const mb_t *m, uint32_t block)
{
    for (uint32_t i = 0; i < m->nprocs; i++)
        if (m->procs[i].block == block) return &m->procs[i];
    return NULL;
}

/* the bytes a block takes after the records: its code, then its default values, the names of its locals, its ranges */
static uint32_t mb_code_bytes(const mb_t *m, uint32_t i)
{
    const mb_block_t *b = &m->blocks[i];
    const mb_proc_t  *p = mb_proc_of(m, i);
    return ((b->size + 3u) & ~3u) + b->nranges * (uint32_t)sizeof(dgxt_range_t) + 2u * (b->nlocals + (p ? p->nparams : 0u)) + 4u;
}

/* the module, in memory of the heap, at an address divisible by 4 */
static uint8_t *mb_build(const mb_t *m, size_t *size)
{
    uint32_t at_c = sizeof(dgxt_header_t), at_n = at_c + 4 * m->nconsts, at_b = at_n + 8 * m->nnames,
             at_g = at_b + (uint32_t)sizeof(dgxt_block_t) * m->nblocks, at_p = at_g + (uint32_t)sizeof(dgxt_bdebug_t) * m->nblocks;
    uint32_t at_x = (at_p + 2 * m->nprocs + 3) & ~3u, code = 0;
    for (uint32_t i = 0; i < m->nblocks; i++)
        code += mb_code_bytes(m, i);
    uint32_t      at_d = at_x + code, total = (at_d + m->len + 3) & ~3u;
    uint8_t      *mod = calloc(1, total);
    dgxt_header_t h   = {.version  = DGXT_VERSION,
                         .nscripts = 1,
                         .size     = total,
                         .consts   = at_c,
                         .nconsts  = m->nconsts,
                         .names    = at_n,
                         .nnames   = m->nnames,
                         .blocks   = at_b,
                         .nblocks  = m->nblocks,
                         .debug    = at_g,
                         .procs    = at_p,
                         .nprocs   = m->nprocs};
    memcpy(h.magic, DGXT_MAGIC, 4);
    memcpy(mod, &h, sizeof h);
    for (uint32_t i = 0; i < m->nconsts; i++) {
        uint32_t e = m->consts[i] + at_d;
        memcpy(mod + at_c + 4 * i, &e, 4);
    }
    memcpy(mod + at_n, m->names, 8 * m->nnames);
    for (uint32_t i = 0, at = at_x; i < m->nblocks; i++) {
        const mb_block_t *b = &m->blocks[i];
        const mb_proc_t  *p = mb_proc_of(m, i);
        dgxt_block_t      r = {.code    = at,
                               .size    = b->size,
                               .stack   = b->stack,
                               .nranges = b->nranges,
                               .parent  = b->parent,
                               .name    = p && b->name == DGXT_NONE16 ? p->name : b->name,
                               .file    = b->file,
                               .kind    = b->kind,
                               .nlocals = b->nlocals,
                               .nparams = p ? p->nparams : 0,
                               .flags   = p ? p->flags : 0};
        memcpy(mod + at_b + sizeof r * i, &r, sizeof r);
        memcpy(mod + at, m->data + b->code, b->size);
        uint32_t d = at + ((b->size + 3u) & ~3u);
        if (p) memcpy(mod + d, m->data + p->defaults, 2u * p->nparams);
        d += p ? 2u * p->nparams : 0u;
        memcpy(mod + d, m->data + b->locals, 2u * b->nlocals);
        d += 2u * b->nlocals;
        memcpy(mod + d, m->data + b->ranges, b->nranges * sizeof(dgxt_range_t));
        at += mb_code_bytes(m, i);
        dgxt_bdebug_t g = {
            .lines = b->lines + at_d, .cmds = b->cmds + at_d, .line = b->line, .nlines = b->nlines, .ncmds = b->ncmds, .source = b->source};
        memcpy(mod + at_g + sizeof g * i, &g, sizeof g);
    }
    for (uint32_t i = 0; i < m->nprocs; i++)
        memcpy(mod + at_p + 2 * i, &m->procs[i].block, 2);
    memcpy(mod + at_d, m->data, m->len);
    *size = total;
    return mod;
}

/* what the check says of a module built by hand: NULL when it opens */
static const char *mb_open(const mb_t *m)
{
    size_t            size;
    uint8_t          *mod = mb_build(m, &size);
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    size_t            used = memory.used;
    bool              ok   = dgxt_unit_open(&memory, &u, mod, size, &why);
    CHECK(memory.used == used);
    free(mod);
    return ok ? NULL : why.what;
}

static void mb_init(mb_t *m)
{
    memset(m, 0, sizeof *m);
    mb_str(m, "a.tcl", -1);
}

#define MB_EXPECT(m, reason)                                                                                                          \
    do {                                                                                                                              \
        const char *why_ = mb_open(m);                                                                                                \
        if (reason ? !why_ || strcmp(why_, reason) : why_ != NULL) {                                                                  \
            fprintf(stderr, "%s:%d: gives %s, not %s\n", __FILE__, __LINE__, why_ ? why_ : "a module", reason ? reason : "a module"); \
            ++check_failures;                                                                                                         \
        }                                                                                                                             \
    } while (0)

static void test_built(void)
{
    mb_t m;

    /* a module built by hand opens when it is right */
    mb_init(&m);
    static const uint8_t done[] = {DGXT_I_PUSH_EMPTY, DGXT_I_DONE};
    mb_block(&m, DGXT_BLOCK_SCRIPT, done, sizeof done, 1, NULL, 0);
    MB_EXPECT(&m, NULL);

    /* the handler of a catch is entered with two values more than the range: never above the stack of the block */
    mb_init(&m);
    static const uint8_t a[]  = {DGXT_I_PUSH_EMPTY, DGXT_I_NOT, DGXT_I_DONE, DGXT_I_POP, DGXT_I_DONE};
    dgxt_range_t         ra[] = {
        {1, 2, 3, DGXT_NONE16, 0, DGXT_RANGE_CATCH, 0}
    };
    mb_block(&m, DGXT_BLOCK_SCRIPT, a, sizeof a, 1, ra, 1);
    MB_EXPECT(&m, "stack deeper than declared");
    m.blocks[0].stack = 2;
    MB_EXPECT(&m, NULL);

    /* FOREACH_NEXT reads its count and its lists under it */
    mb_init(&m);
    static const uint8_t b[] = {DGXT_I_FOREACH_NEXT, 1, 6, 0, 1, DGXT_I_DONE, DGXT_I_PUSH_EMPTY, DGXT_I_DONE};
    mb_block(&m, DGXT_BLOCK_SCRIPT, b, sizeof b, 1, NULL, 0);
    MB_EXPECT(&m, "stack underflow");

    /* PICK copies what is there */
    mb_init(&m);
    static const uint8_t pick[] = {DGXT_I_PUSH_EMPTY, DGXT_I_PICK, 1, DGXT_I_DONE};
    mb_block(&m, DGXT_BLOCK_SCRIPT, pick, sizeof pick, 2, NULL, 0);
    MB_EXPECT(&m, "stack underflow");
    m.data[m.blocks[0].code + 2] = 0;
    MB_EXPECT(&m, NULL);

    /* inside a range the stack never goes below its depth, even as an instruction takes its values */
    mb_init(&m);
    m.names[m.nnames++]       = (dgxt_name_t){(uint16_t)mb_str(&m, "f", -1), DGXT_NAME_COMMAND, 0, 0};
    static const uint8_t c[]  = {DGXT_I_PUSH_EMPTY, DGXT_I_INVOKE, 0, 0, 1, DGXT_I_DONE, DGXT_I_POP, DGXT_I_POP, DGXT_I_DONE};
    dgxt_range_t         rc[] = {
        {1, 5, 6, DGXT_NONE16, 1, DGXT_RANGE_CATCH, 0}
    };
    mb_block(&m, DGXT_BLOCK_SCRIPT, c, sizeof c, 3, rc, 1);
    MB_EXPECT(&m, "stack below a range");

    /* an inner range is at least as deep as the one around it; ranges in the order of their ends, the inner first */
    static const uint8_t n[] = {DGXT_I_PUSH_EMPTY, DGXT_I_PUSH_EMPTY, DGXT_I_POP, DGXT_I_DONE, DGXT_I_POP, DGXT_I_DONE, DGXT_I_POPN, 2, DGXT_I_DONE};
    mb_init(&m);
    dgxt_range_t rn[] = {
        {2, 3, 4, DGXT_NONE16, 0, DGXT_RANGE_CATCH, 0},
        {1, 3, 6, DGXT_NONE16, 1, DGXT_RANGE_CATCH, 0}
    };
    mb_block(&m, DGXT_BLOCK_SCRIPT, n, sizeof n, 4, rn, 2);
    MB_EXPECT(&m, "range deeper than a range in it");
    mb_init(&m);
    dgxt_range_t ro[] = {
        {1, 3, 6, DGXT_NONE16, 1, DGXT_RANGE_CATCH, 0},
        {2, 3, 6, DGXT_NONE16, 1, DGXT_RANGE_CATCH, 0}
    };
    mb_block(&m, DGXT_BLOCK_SCRIPT, n, sizeof n, 4, ro, 2);
    MB_EXPECT(&m, "ranges out of order");
    mb_init(&m);
    dgxt_range_t rp[] = {
        {2, 3, 6, DGXT_NONE16, 1, DGXT_RANGE_CATCH, 0},
        {1, 3, 6, DGXT_NONE16, 1, DGXT_RANGE_CATCH, 1}
    };
    mb_block(&m, DGXT_BLOCK_SCRIPT, n, sizeof n, 4, rp, 2);
    MB_EXPECT(&m, "bad range");
    m.data[m.blocks[0].ranges + 12 + 11] = 0;
    MB_EXPECT(&m, NULL);

    /* a block constant: never the body of a procedure, which runs only by a call */
    mb_init(&m);
    m.names[m.nnames++] = (dgxt_name_t){(uint16_t)mb_str(&m, "run", -1), DGXT_NAME_COMMAND, 0, 0};
    uint32_t      k     = mb_code(&m, 1);
    const uint8_t d[]   = {DGXT_I_PUSH_CONST, (uint8_t)k, 0, DGXT_I_INVOKE, 0, 0, 1, DGXT_I_DONE};
    mb_block(&m, DGXT_BLOCK_SCRIPT, d, sizeof d, 1, NULL, 0);
    mb_block(&m, DGXT_BLOCK_PROC, done, sizeof done, 1, NULL, 0);
    MB_EXPECT(&m, "bad code constant");
    m.blocks[1].kind = DGXT_BLOCK_BODY;
    MB_EXPECT(&m, NULL);

    /* a default value is a string: a block constant read as one would run out of the module */
    mb_init(&m);
    uint32_t       kd      = mb_code(&m, 0);
    const uint16_t defs[2] = {(uint16_t)kd, 0};
    mb_block(&m, DGXT_BLOCK_SCRIPT, done, sizeof done, 1, NULL, 0);
    uint32_t pb          = mb_block(&m, DGXT_BLOCK_PROC, done, sizeof done, 1, NULL, 0);
    uint16_t local       = (uint16_t)mb_str(&m, "a", -1);
    m.blocks[pb].locals  = mb_rec(&m, &local, 2, 2);
    m.blocks[pb].nlocals = 1;
    m.procs[m.nprocs++]  = (mb_proc_t){local, (uint16_t)pb, mb_rec(&m, defs, 2, 2), 1, 0, 0};
    MB_EXPECT(&m, "bad default value");
    m.data[m.procs[0].defaults] = (uint8_t)local;
    MB_EXPECT(&m, NULL);
    m.procs[0].flags = DGXT_PROC_ARGS;
    MB_EXPECT(&m, "bad default value");

    /* a core command that takes scripts is never invoked by number */
    mb_init(&m);
    static const uint8_t h[] = {DGXT_I_PUSH_EMPTY, DGXT_I_PUSH_EMPTY, DGXT_I_INVOKE_CORE, DGXT_CORE_WHILE, 2, DGXT_I_DONE};
    mb_block(&m, DGXT_BLOCK_SCRIPT, h, sizeof h, 2, NULL, 0);
    MB_EXPECT(&m, "bad core command");
    m.data[m.blocks[0].code + 3] = DGXT_CORE_LIST;
    MB_EXPECT(&m, NULL);

    /* strings carry the number their text reads as and whether it is written so, and nothing in their reserved bytes */
    mb_init(&m);
    static const uint8_t s[] = {DGXT_I_PUSH_CONST, 1, 0, DGXT_I_DONE};
    mb_str(&m, "12", 0);
    mb_block(&m, DGXT_BLOCK_SCRIPT, s, sizeof s, 1, NULL, 0);
    MB_EXPECT(&m, "bad string constant");
    mb_init(&m);
    mb_str(&m, "12", 1 + DGXT_NUM_NONE);
    mb_block(&m, DGXT_BLOCK_SCRIPT, s, sizeof s, 1, NULL, 0);
    MB_EXPECT(&m, "bad string constant");
    mb_init(&m);
    uint32_t twelve = mb_str(&m, "12", -1);
    mb_block(&m, DGXT_BLOCK_SCRIPT, s, sizeof s, 1, NULL, 0);
    MB_EXPECT(&m, NULL);
    m.data[(m.consts[twelve] & ~3u) + 8] = 13;
    MB_EXPECT(&m, "bad string constant");
    m.data[(m.consts[twelve] & ~3u) + 8] = 12;
    m.data[(m.consts[twelve] & ~3u) + 6] = 1;
    MB_EXPECT(&m, "bad string constant");
    m.data[(m.consts[twelve] & ~3u) + 6] = 0;
    MB_EXPECT(&m, NULL);
    m.data[(m.consts[twelve] & ~3u) + 5] = 0;
    MB_EXPECT(&m, "bad string constant");
    m.data[(m.consts[twelve] & ~3u) + 5] = DGXT_FLOAT;
    MB_EXPECT(&m, "bad string constant");

    /* reserved fields of names, ranges and procedures are 0 */
    mb_init(&m);
    m.names[m.nnames++] = (dgxt_name_t){(uint16_t)mb_str(&m, "f", -1), DGXT_NAME_COMMAND, 1, 0};
    mb_block(&m, DGXT_BLOCK_SCRIPT, done, sizeof done, 1, NULL, 0);
    MB_EXPECT(&m, "bad name");
    m.names[0].reserved = 0;
    MB_EXPECT(&m, NULL);

    /* FOREACH_NEXT of 255 lists is 259 bytes long: what follows it is the instruction after */
    mb_init(&m);
    static uint8_t f[1 + 255 + 4 + 255 + 1 + 1];
    uint32_t       at = 0;
    for (int i = 0; i < 256; i++)
        f[at++] = DGXT_I_PUSH_EMPTY;
    f[at++] = DGXT_I_FOREACH_NEXT;
    f[at++] = 255;
    f[at++] = 516 & 255; /* past the instruction and the DONE after it */
    f[at++] = 516 >> 8;
    memset(f + at, 1, 255);
    at += 255;
    f[at++] = DGXT_I_DONE;
    f[at++] = DGXT_I_DONE;
    mb_block(&m, DGXT_BLOCK_SCRIPT, f, at, 600, NULL, 0);
    MB_EXPECT(&m, NULL);
    dgxt_insn_t in;
    CHECK(dgxt_insn_decode(f, at, 256, &in) && in.len == 259 && in.a == 255 && in.need == 256 && in.push == 255 && in.target == 516);

    /* TRY_MATCH: a list of a code, and of the words of a pattern only for an error; its target an instruction */
    mb_init(&m);
    uint32_t             trap  = mb_list(&m, "1 A", "1", "A", NULL);
    static const uint8_t tm[]  = {DGXT_I_PUSH_INT, 1, DGXT_I_TRY_MATCH, 0, 0, 8, 0, DGXT_I_DONE, DGXT_I_DONE};
    uint32_t             blk   = mb_block(&m, DGXT_BLOCK_SCRIPT, tm, sizeof tm, 1, NULL, 0);
    uint8_t             *match = &m.data[m.blocks[blk].code + 3];
    match[0]                   = (uint8_t)trap;
    MB_EXPECT(&m, NULL);
    match[2] = 6;
    MB_EXPECT(&m, "bad jump");
    match[2] = 8;
    match[0] = (uint8_t)mb_list(&m, "2 A", "2", "A", NULL);
    MB_EXPECT(&m, "bad handler");
    match[0] = (uint8_t)mb_list(&m, "x", "x", NULL);
    MB_EXPECT(&m, "bad handler");
    match[0] = (uint8_t)mb_str(&m, "1", -1);
    MB_EXPECT(&m, "bad handler");
    match[0] = (uint8_t)mb_list(&m, "", NULL);
    MB_EXPECT(&m, "bad handler");

    /* CASE: a string constant, the string it compares under it, left there, its target an instruction */
    mb_init(&m);
    uint32_t             pat  = mb_str(&m, "tick", -1);
    static const uint8_t cs[] = {DGXT_I_PUSH_EMPTY, DGXT_I_CASE, 0, 0, 7, 0, DGXT_I_DONE, DGXT_I_DONE};
    blk                       = mb_block(&m, DGXT_BLOCK_SCRIPT, cs, sizeof cs, 1, NULL, 0);
    uint8_t *cas              = &m.data[m.blocks[blk].code + 2];
    cas[0]                    = (uint8_t)pat;
    MB_EXPECT(&m, NULL);
    CHECK(dgxt_insn_decode(cs, sizeof cs, 1, &in) && in.len == 5 && in.need == 1 && !in.pop && !in.push && in.target == 7);
    cas[2] = 5;
    MB_EXPECT(&m, "bad jump");
    cas[2] = 7;
    cas[0] = (uint8_t)mb_list(&m, "tick", "tick", NULL);
    MB_EXPECT(&m, "bad pattern");
    cas[0] = 200;
    MB_EXPECT(&m, "bad pattern");
    mb_init(&m);
    static const uint8_t cs0[] = {DGXT_I_CASE, 1, 0, 5, 0, DGXT_I_PUSH_EMPTY, DGXT_I_DONE};
    mb_str(&m, "tick", -1);
    mb_block(&m, DGXT_BLOCK_SCRIPT, cs0, sizeof cs0, 1, NULL, 0);
    MB_EXPECT(&m, "stack underflow");

    /* LLENGTH: a value in place of a value */
    mb_init(&m);
    static const uint8_t ll[] = {DGXT_I_PUSH_EMPTY, DGXT_I_LLENGTH, DGXT_I_DONE};
    mb_block(&m, DGXT_BLOCK_SCRIPT, ll, sizeof ll, 1, NULL, 0);
    MB_EXPECT(&m, NULL);
    mb_init(&m);
    mb_block(&m, DGXT_BLOCK_SCRIPT, ll + 1, sizeof ll - 1, 1, NULL, 0);
    MB_EXPECT(&m, "stack underflow");

    /* the short forms: the values they take, the names they read, the outcomes a comparison jumps for, its target, their lengths */
    mb_init(&m);
    m.names[m.nnames++]       = (dgxt_name_t){(uint16_t)mb_str(&m, "v", -1), DGXT_NAME_VARIABLE, 0, 0};
    m.names[m.nnames++]       = (dgxt_name_t){(uint16_t)mb_str(&m, "f", -1), DGXT_NAME_COMMAND, 0, 0};
    static const uint8_t sf[] = {
        DGXT_I_PUSH_INT,
        1, /*  0 */
        DGXT_I_PUSH_I32,
        0,
        1,
        0,
        0, /*  2 */
        DGXT_I_JUMP_CMP,
        DGXT_CMP_BELOW,
        23,
        0, /*  7 */
        DGXT_I_PUSH_FLOAT,
        0,
        0,
        0xc0,
        0x7f, /* 11: NaN, which a list may hold as well */
        DGXT_I_STORE_G_VOID,
        0,
        0, /* 16 */
        DGXT_I_INCR_G_K,
        0,
        0,
        0xff,              /* 19 */
        DGXT_I_PUSH_EMPTY, /* 23 */
        DGXT_I_LINDEX_K,
        0xff,
        0xff,
        0xff,
        0xff, /* 24 */
        DGXT_I_ADD_K,
        3,
        0,
        0,
        0, /* 29 */
        DGXT_I_JUMP_CMP_K,
        5,
        0,
        0,
        0,
        DGXT_CMP_EQUAL,
        42,
        0,                 /* 34 */
        DGXT_I_PUSH_EMPTY, /* 42 */
        DGXT_I_DONE,
    };
    mb_block(&m, DGXT_BLOCK_SCRIPT, sf, sizeof sf, 2, NULL, 0);
    MB_EXPECT(&m, NULL);
    CHECK(dgxt_insn_decode(sf, sizeof sf, 34, &in) && in.len == 8 && in.imm == 5 && in.cmp == DGXT_CMP_EQUAL && in.target == 42 && in.pop == 1);
    CHECK(dgxt_insn_decode(sf, sizeof sf, 19, &in) && in.len == 4 && in.a == 0 && in.imm == -1 && !in.pop && !in.push);
    CHECK(dgxt_insn_decode(sf, sizeof sf, 24, &in) && in.len == 5 && in.imm == -1 && in.pop == 1 && in.push == 1);
    uint8_t *sc = &m.data[m.blocks[0].code];
    sc[2]       = DGXT_I_LINDEX_K; /* one value under the comparison */
    MB_EXPECT(&m, "stack underflow");
    sc[2] = DGXT_I_PUSH_I32;
    sc[8] = (DGXT_CMP_GE | DGXT_CMP_ALL) + 1;
    MB_EXPECT(&m, "bad comparison");
    sc[8] = DGXT_CMP_GE | DGXT_CMP_ALL;
    MB_EXPECT(&m, NULL);
    sc[8] = DGXT_CMP_BELOW;
    sc[9] = 3;
    MB_EXPECT(&m, "bad jump");
    sc[9]  = 23;
    sc[17] = 1;
    MB_EXPECT(&m, "bad variable name");
    sc[17] = 0;
    sc[20] = 1;
    MB_EXPECT(&m, "bad variable name");
    sc[20] = 0;
    sc[19] = DGXT_I_INCR_L_K; /* a local of a script, which has none */
    MB_EXPECT(&m, "local out of range");
    sc[19]           = DGXT_I_INCR_G_K;
    m.blocks[0].size = 26; /* lindex.k runs past the end */
    MB_EXPECT(&m, "bad instruction");

    /* the short forms of locals: each local within those of the frame */
    mb_init(&m);
    mb_block(&m, DGXT_BLOCK_SCRIPT, done, sizeof done, 1, NULL, 0);
    static const uint8_t sl[] = {
        DGXT_I_JUMP_CMP_LL,  0, 1,    DGXT_CMP_BELOW, 28,   0,               /*  0 */
        DGXT_I_JUMP_CMP_LK,  0, 0xfb, 0xff,           0xff, 0xff, 13, 28, 0, /*  6: a against -5 */
        DGXT_I_INCR_L_K,     1, 0xff,                                        /* 15 */
        DGXT_I_PUSH_INT,     2,                                              /* 18 */
        DGXT_I_INCR_L_VOID,  0,                                              /* 20 */
        DGXT_I_PUSH_INT,     7,                                              /* 22 */
        DGXT_I_MUL_L,        0,                                              /* 24 */
        DGXT_I_STORE_L_VOID, 1,                                              /* 26 */
        DGXT_I_PUSH_EMPTY,                                                   /* 28 */
        DGXT_I_DONE,
    };
    uint32_t       pl        = mb_block(&m, DGXT_BLOCK_PROC, sl, sizeof sl, 1, NULL, 0);
    const uint16_t lnames[2] = {(uint16_t)mb_str(&m, "a", -1), (uint16_t)mb_str(&m, "b", -1)};
    m.blocks[pl].locals      = mb_rec(&m, lnames, sizeof lnames, 2);
    m.blocks[pl].nlocals     = 2;
    MB_EXPECT(&m, NULL);
    static const uint8_t slots[] = {1, 2, 7, 16, 21, 25, 27};
    for (size_t i = 0; i < sizeof slots; i++) {
        uint8_t *at = &m.data[m.blocks[pl].code + slots[i]], was = *at;
        *at = 2;
        MB_EXPECT(&m, "local out of range");
        *at = was;
    }
    m.data[m.blocks[pl].code + 12] = (DGXT_CMP_GE | DGXT_CMP_ALL) + 1;
    MB_EXPECT(&m, "bad comparison");

    /* DURING takes four values, RAISE two */
    mb_init(&m);
    static const uint8_t du[] = {DGXT_I_PUSH_EMPTY, DGXT_I_PUSH_EMPTY, DGXT_I_PUSH_EMPTY, DGXT_I_DURING, DGXT_I_RAISE, DGXT_I_DONE};
    mb_block(&m, DGXT_BLOCK_SCRIPT, du, sizeof du, 3, NULL, 0);
    MB_EXPECT(&m, "stack underflow");
    m.data[m.blocks[0].code] = DGXT_I_DURING;
    MB_EXPECT(&m, "stack underflow");

    /* a range of a script: a known script, no reserved field set, the place it names an instruction */
    mb_init(&m);
    static const uint8_t ir[] = {DGXT_I_PUSH_EMPTY, DGXT_I_PUSH_INT, 1, DGXT_I_POP, DGXT_I_DONE};
    dgxt_range_t         ri[] = {
        {1, 3, 0, 0, 1, DGXT_RANGE_INFO, DGXT_INFO_FOREACH}
    };
    mb_block(&m, DGXT_BLOCK_SCRIPT, ir, sizeof ir, 2, ri, 1);
    MB_EXPECT(&m, NULL);
    dgxt_range_t *rr = (dgxt_range_t *)(void *)&m.data[m.blocks[0].ranges];
    rr->target       = DGXT_NONE16;
    MB_EXPECT(&m, NULL);
    rr->target = 2;
    MB_EXPECT(&m, "bad range");
    rr->target = 0;
    rr->what   = DGXT_INFO_COUNT;
    MB_EXPECT(&m, "bad range");
    rr->what = DGXT_INFO_TRY;
    rr->kind = DGXT_RANGE_LOOP;
    MB_EXPECT(&m, "bad range");
    rr->kind = DGXT_RANGE_INFO + 1;
    rr->what = 0;
    MB_EXPECT(&m, "bad range");

    /*
     * The place a range of a script names is outside it, held by just the
     * ranges that hold that range: not in a catch that does not hold it,
     * not in itself, not in another range of a script.
     */
    static const uint8_t it[] = {DGXT_I_PUSH_EMPTY, DGXT_I_PUSH_INT, 1,          DGXT_I_POP, DGXT_I_PUSH_INT, 2,
                                 DGXT_I_POP,        DGXT_I_DONE,     DGXT_I_POP, DGXT_I_POP, DGXT_I_DONE};
    static const struct
    {
        uint16_t    info_start, info_end, target;
        const char *why;
    } targets[] = {
        {1, 3, 0, NULL       },
        {1, 3, 3, NULL       },
        {1, 3, 7, NULL       },
        {1, 3, 4, "bad range"},
        {1, 3, 1, "bad range"},
        {4, 6, 6, NULL       },
        {4, 6, 3, "bad range"},
        {4, 6, 0, "bad range"},
        {4, 6, 4, "bad range"},
    };
    for (size_t t = 0; t < sizeof targets / sizeof targets[0]; t++) {
        mb_init(&m);
        dgxt_range_t rt[] = {
            {targets[t].info_start, targets[t].info_end, targets[t].target, 0, 1, DGXT_RANGE_INFO,  DGXT_INFO_FOREACH},
            {4,                     7,                   8,                 0, 1, DGXT_RANGE_CATCH, 0                },
        };
        mb_block(&m, DGXT_BLOCK_SCRIPT, it, sizeof it, 3, rt, 2);
        MB_EXPECT(&m, targets[t].why);
    }
    /* two ranges of scripts, each naming a place in the other */
    mb_init(&m);
    dgxt_range_t rx[] = {
        {1, 3, 4, 0, 1, DGXT_RANGE_INFO, DGXT_INFO_FOREACH},
        {4, 6, 1, 0, 1, DGXT_RANGE_INFO, DGXT_INFO_FOREACH},
    };
    mb_block(&m, DGXT_BLOCK_SCRIPT, it, sizeof it, 3, rx, 2);
    MB_EXPECT(&m, "bad range");
    rx[1].target = 7;
    rx[0].target = 0;
    mb_init(&m);
    mb_block(&m, DGXT_BLOCK_SCRIPT, it, sizeof it, 3, rx, 2);
    MB_EXPECT(&m, NULL);

    /* commands placed in the text of the file: in the code, in the text, which the block has when it has any */
    mb_init(&m);
    uint32_t      text = mb_str(&m, "set x 1", -1);
    dgxt_cmdmap_t cm   = {0, 1, 4, 3, DGXT_CMD_DIRECT, 0};
    uint32_t      at_c = mb_rec(&m, &cm, sizeof cm, 4);
    mb_block(&m, DGXT_BLOCK_SCRIPT, done, sizeof done, 1, NULL, 0);
    m.blocks[0].cmds  = at_c;
    m.blocks[0].ncmds = 1;
    MB_EXPECT(&m, "bad commands");
    m.blocks[0].source = (uint16_t)text;
    MB_EXPECT(&m, NULL);
    dgxt_cmdmap_t *cp = (dgxt_cmdmap_t *)(void *)&m.data[at_c];
    cp->len           = 4;
    MB_EXPECT(&m, "bad commands");
    cp->len = 3;
    cp->end = 3;
    MB_EXPECT(&m, "bad commands");
    cp->end   = 2;
    cp->start = 2;
    MB_EXPECT(&m, NULL);
    /* one with a text of its own: a string constant, the command no longer than it, and no other flag with it */
    cp->flags = DGXT_CMD_TEXT;
    MB_EXPECT(&m, "bad commands");
    cp->text = text;
    cp->len  = 7;
    MB_EXPECT(&m, NULL);
    cp->len = 8;
    MB_EXPECT(&m, "bad commands");
    cp->len   = 7;
    cp->flags = DGXT_CMD_TEXT | DGXT_CMD_DIRECT;
    MB_EXPECT(&m, "bad commands");
    cp->flags = DGXT_CMD_TEXT;
    cp->text  = mb_list(&m, "a b", "a", "b", NULL);
    cp        = (dgxt_cmdmap_t *)(void *)&m.data[at_c];
    cp->len   = 1;
    MB_EXPECT(&m, "bad commands");
    cp->text     = 4;
    cp->len      = 3;
    cp->flags    = 0;
    cp->reserved = 1;
    MB_EXPECT(&m, "bad commands");
    cp->reserved      = 0;
    m.blocks[0].ncmds = 2000;
    MB_EXPECT(&m, "block out of bounds");
    m.blocks[0].ncmds  = 0;
    m.blocks[0].source = (uint16_t)mb_list(&m, "a b", "a", "b", NULL);
    MB_EXPECT(&m, "bad commands");
}

/* a chain of jumps backwards, each reached only after the next: the check follows each place once */
static void test_check_time(void)
{
    mb_t    *m = malloc(sizeof *m);
    uint32_t n = 2000, at = 0;
    mb_init(m);
    uint8_t *code = malloc(3 * n + 3);
    code[at++]    = DGXT_I_JUMP;
    code[at++]    = (uint8_t)(3 + 3 * (n - 1));
    code[at++]    = (uint8_t)((3 + 3 * (n - 1)) >> 8);
    for (uint32_t i = 0; i < n; i++) {
        if (!i) {
            code[at++] = DGXT_I_PUSH_EMPTY;
            code[at++] = DGXT_I_DONE;
            code[at++] = DGXT_I_PUSH_EMPTY;
            continue;
        }
        code[at++] = DGXT_I_JUMP;
        code[at++] = (uint8_t)(3 + 3 * (i - 1));
        code[at++] = (uint8_t)((3 + 3 * (i - 1)) >> 8);
    }
    mb_block(m, DGXT_BLOCK_SCRIPT, code, at, 1, NULL, 0);
    size_t            size;
    uint8_t          *mod = mb_build(m, &size);
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    clock_t           t0 = clock();
    for (int i = 0; i < 20; i++)
        CHECK(dgxt_unit_open(&memory, &u, mod, size, &why));
    double seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (seconds > 0.5) {
        fprintf(stderr, "%s:%d: 20 checks of %u jumps back take %.2f s\n", __FILE__, __LINE__, (unsigned)n, seconds);
        ++check_failures;
    }
    free(mod);
    free(code);
    free(m);
}

/* ---- Records shared ----------------------------------------------------- */

/*
 * The module of a script with nk constants more, which all name one list of
 * n elements, each a string of the script: the list and the table of
 * constants lie after the rest. In the heap; its size in *out.
 */
static uint8_t *shared_list(const uint8_t *module, size_t size, uint32_t nk, uint32_t n, size_t *out)
{
    dgxt_header_t   h      = *(const dgxt_header_t *)(const void *)module;
    const uint32_t *consts = (const uint32_t *)(const void *)(module + h.consts);
    uint32_t        str    = 0;
    for (uint32_t k = 0; k < h.nconsts && !str; k++)
        if (DGXT_CONST_KIND(consts[k]) == DGXT_CONST_STR) str = DGXT_CONST_OFFSET(consts[k]);
    uint32_t list = (uint32_t)((size + 3) & ~(size_t)3), table = list + 8u + 4u * n, total = table + 4u * (h.nconsts + nk);
    uint8_t *m = calloc(1, total);
    memcpy(m, module, size);
    dgxt_ulist_t l = {n, (int32_t)str - (int32_t)list};
    memcpy(m + list, &l, sizeof l);
    for (uint32_t i = 0; i < n; i++)
        memcpy(m + list + 8 + 4 * i, &l.text, 4);
    memcpy(m + table, consts, 4u * h.nconsts);
    uint32_t e = list | DGXT_CONST_LIST;
    for (uint32_t i = 0; i < nk; i++)
        memcpy(m + table + 4u * (h.nconsts + i), &e, 4);
    h.consts = table;
    h.nconsts += nk;
    h.size = total;
    memcpy(m, &h, sizeof h);
    *out = total;
    return m;
}

/* the number of the string constant of a module whose text is text */
static uint16_t str_index(const uint8_t *module, const char *text)
{
    const dgxt_header_t *h      = (const dgxt_header_t *)(const void *)module;
    const uint32_t      *consts = (const uint32_t *)(const void *)(module + h->consts);
    for (uint32_t k = 0; k < h->nconsts; k++) {
        if (DGXT_CONST_KIND(consts[k]) != DGXT_CONST_STR) continue;
        const dgxt_ustr_t *s = (const dgxt_ustr_t *)(const void *)(module + DGXT_CONST_OFFSET(consts[k]));
        if (s->len == strlen(text) && !memcmp(dgxt_ustr_bytes(s), text, s->len)) return (uint16_t)k;
    }
    return DGXT_NONE16;
}

/* a copy of a module with a table of n paths after it, each the string path and the class cls */
static uint8_t *shared_decls(const uint8_t *module, size_t size, const char *path, const char *cls, uint32_t n, size_t *out)
{
    dgxt_header_t h     = *(const dgxt_header_t *)(const void *)module;
    uint32_t      table = (uint32_t)((size + 3) & ~(size_t)3), total = table + 4u * n;
    uint8_t      *m = calloc(1, total);
    dgxt_decl_t   d = {str_index(module, path), str_index(module, cls)};
    memcpy(m, module, size);
    for (uint32_t i = 0; i < n; i++)
        memcpy(m + table + 4u * i, &d, sizeof d);
    h.decls  = table;
    h.ndecls = n;
    h.size   = total;
    memcpy(m, &h, sizeof h);
    *out = total;
    return m;
}

/* block 1 with the code of block 0 */
static void code_shared(uint8_t *m, dgxt_unit_t *u)
{
    dgxt_block_t *b = (dgxt_block_t *)(void *)(m + u->head->blocks);
    b[1].code       = b[0].code;
    b[1].size       = b[0].size;
}

/* block 0, the script, with the table of lines of block 1, the procedure, whose code is shorter */
static void lines_shared(uint8_t *m, dgxt_unit_t *u)
{
    dgxt_bdebug_t *d = (dgxt_bdebug_t *)(void *)(m + u->head->debug);
    d[0].lines       = d[1].lines;
    d[0].nlines      = d[1].nlines;
}

/* the place of the method of a name in the table of class k */
static uint16_t *place_of(uint8_t *m, dgxt_unit_t *u, uint32_t k, const char *name)
{
    const dgxt_class_t *c     = &u->classes[k];
    const uint16_t     *names = (const uint16_t *)(const void *)(u->base + c->names);
    for (uint32_t j = 0; j < c->nslots; j++)
        if (!strcmp(dgxt_ustr_bytes(dgxt_unit_str(u, names[j])), name)) return (uint16_t *)(void *)(m + c->slots) + j;
    CHECK(false);
    return NULL;
}

/* class 2, below class 1, takes f of class 0, the base of class 1, which class 1 defines again */
static void place_far(uint8_t *m, dgxt_unit_t *u)
{
    *place_of(m, u, 2, "f") = *place_of(m, u, 0, "f");
}

/* class 1 with the table of the places of class 0, its base */
static void places_shared(uint8_t *m, dgxt_unit_t *u)
{
    ((dgxt_class_t *)(void *)(m + u->head->classes))[1].slots = u->classes[0].slots;
}

/* whether the classes of a copy of a module with one change are whole */
static bool classes_changed(const uint8_t *module, size_t size, void (*change)(uint8_t *, dgxt_unit_t *))
{
    uint8_t    *copy = malloc(size);
    dgxt_unit_t u;
    memcpy(copy, module, size);
    CHECK(dgxt_unit_open(&memory, &u, copy, size, NULL) && dgxt_unit_classes_ok(&u));
    change(copy, &u);
    bool ok = dgxt_unit_open(&memory, &u, copy, size, NULL) && dgxt_unit_classes_ok(&u);
    free(copy);
    return ok;
}

/*
 * A record several entries of the tables name is checked once, in time that
 * does not grow with the entries: constants that name one list. Records
 * the compiler lays out apart are refused when they overlap: a string in
 * the text of another, blocks that share their code or a table of lines,
 * classes that share their tables; and a place of a class holds what the
 * place of its base holds, or a method of the class itself.
 */
static void test_shared(void)
{
    size_t            size, big;
    uint8_t          *module = make("puts hello\n", &size);
    uint8_t          *m      = shared_list(module, size, 30000, 30000, &big);
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    clock_t           t0 = clock();
    CHECK(dgxt_unit_open(&memory, &u, m, big, &why));
    double seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (seconds > 0.5) {
        fprintf(stderr, "%s:%d: the check of %u constants of one list of %u elements takes %.2f s\n", __FILE__, __LINE__, 30000u, 30000u, seconds);
        ++check_failures;
    }
    free(m);
    dgxt_free(&memory, module, size);

    /* paths that share a long name and a class: each string read once */
    const uint32_t NAME = 60000, PATHS = 60000;
    char          *text = malloc(NAME + 32);
    memcpy(text, "set a ", 6);
    memset(text + 6, 'n', NAME);
    memcpy(text + 6 + NAME, "\nset b Cls\nset c {a b}\n", 24);
    module         = make(text, &size);
    text[6 + NAME] = 0;
    m              = shared_decls(module, size, text + 6, "Cls", PATHS, &big);
    t0             = clock();
    CHECK(dgxt_unit_open(&memory, &u, m, big, &why) && u.head->ndecls == PATHS);
    seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (seconds > 0.5) {
        fprintf(stderr, "%s:%d: the check of %u paths of one name of %u bytes takes %.2f s\n", __FILE__, __LINE__, PATHS, NAME, seconds);
        ++check_failures;
    }
    free(m);
    /* a string read once as a good path, then as the class of another path, which it cannot be */
    m = shared_decls(module, size, "Cls", "Cls", 2, &big);
    CHECK(dgxt_unit_open(&memory, &u, m, big, &why));
    free(m);
    m = shared_decls(module, size, "Cls", "a b", 2, &big);
    CHECK(!dgxt_unit_open(&memory, &u, m, big, &why) && !strcmp(why.what, "bad path"));
    free(m);
    free(text);
    dgxt_free(&memory, module, size);

    /* a string whose text holds another, which ends where it ends: each opens alone, not both */
    mb_t m2;
    mb_init(&m2);
    static const uint8_t done[] = {DGXT_I_PUSH_EMPTY, DGXT_I_DONE};
    mb_block(&m2, DGXT_BLOCK_SCRIPT, done, sizeof done, 1, NULL, 0);
    uint8_t     rec[2 * sizeof(dgxt_ustr_t) + 3] = {0};
    dgxt_ustr_t outer = {.len = sizeof(dgxt_ustr_t) + 2}, inner = {.len = 2};
    dgxt_num_t  num;
    memcpy(rec + sizeof outer + sizeof inner, "ab", 2);
    dgxt_num_parse((const char *)rec + sizeof outer + sizeof inner, inner.len, &num);
    inner.num = (uint8_t)(num.kind + 1);
    memcpy(rec + sizeof outer, &inner, sizeof inner);
    dgxt_num_parse((const char *)rec + sizeof outer, outer.len, &num);
    outer.num = (uint8_t)(num.kind + 1);
    memcpy(rec, &outer, sizeof outer);
    uint32_t at             = mb_rec(&m2, rec, sizeof rec, 4);
    m2.consts[m2.nconsts++] = at | DGXT_CONST_STR;
    MB_EXPECT(&m2, NULL);
    m2.consts[m2.nconsts - 1] = (at + (uint32_t)sizeof outer) | DGXT_CONST_STR;
    MB_EXPECT(&m2, NULL);
    m2.consts[m2.nconsts - 1] = at | DGXT_CONST_STR;
    m2.consts[m2.nconsts++]   = (at + (uint32_t)sizeof outer) | DGXT_CONST_STR;
    MB_EXPECT(&m2, "bad string constant");

    /* two blocks of one code */
    mb_init(&m2);
    mb_block(&m2, DGXT_BLOCK_SCRIPT, done, sizeof done, 1, NULL, 0);
    mb_block(&m2, DGXT_BLOCK_BODY, done, sizeof done, 1, NULL, 0);
    MB_EXPECT(&m2, NULL);
    uint8_t *built = mb_build(&m2, &size);
    SPOILED(built, size, code_shared, "blocks share their tables");
    free(built);

    /* two blocks of one table of lines */
    module = make("set a 1\nproc f {} {\n    set b 2\n}\nf\nset c [list $a [f]]\n", &size);
    SPOILED(module, size, lines_shared, "blocks share their tables");
    dgxt_free(&memory, module, size);

    /* classes of objects: a place that holds a method of a class two above, and two classes of one table of places */
    module = make("oo::class create a {method f {} {return a}; method g {} {return g}}\n"
                  "oo::class create b {superclass a; method f {} {return b}}\n"
                  "oo::class create c {superclass b; method g {} {return c}}\n"
                  "set o [c new]\n",
                  &size);
    CHECK(!classes_changed(module, size, place_far));
    CHECK(!classes_changed(module, size, places_shared));
    dgxt_free(&memory, module, size);
}

static void discard(void *arg, const char *text, size_t len)
{
    (void)arg, (void)text, (void)len;
}

/* every byte of a module changed in turn: it opens, or it does not, and nothing reads out of bounds */
static void flip_bytes(const char *script)
{
    static const uint8_t masks[] = {0x01, 0x02, 0x10, 0x80, 0xff};
    size_t               size, opened = 0, tries = 0;
    uint8_t             *module = make(script, &size);
    uint8_t             *copy   = malloc(size);
    for (size_t i = 0; i < size; i++)
        for (size_t k = 0; k < sizeof masks; k++) {
            memcpy(copy, module, size);
            copy[i] ^= masks[k];
            dgxt_unit_t       u;
            dgxt_unit_error_t why;
            size_t            used = memory.used;
            tries++;
            if (dgxt_unit_open(&memory, &u, copy, size, &why)) {
                opened++;
                dgxt_unit_listing(&u, discard, NULL);
                for (uint32_t b = 0; b < u.head->nblocks; b++)
                    dgxt_unit_line(&u, b, u.blocks[b].size);
            }
            CHECK(memory.used == used);
        }
    CHECK(opened < tries);
    free(copy);
    dgxt_free(&memory, module, size);
}

/* scripts of try and of errors, with procedures, loops of the global level and a catch */
static const char try_script[] = "proc f {x} {\n    if {$x} {throw {A B} bad}\n    return $x\n}\n"
                                 "proc p {} {try {f 1} trap {A B} {m o} {set m} on ok {r} - on break {} {set r b} finally {set z 1}}\n"
                                 "try {p} on error {m} {error again $m {C}}\n"
                                 "foreach i {1 2} {catch {return -code error -errorinfo x -level 0 y} m o}\n"
                                 "set s [list a [f 0]]; dict for {k v} {a 1} {lmap j {1} {while 0 {}}}\n"
                                 "for {set i 0} {$i < 1} {incr i} {try {error q} on error {a b c} - on break {} {}; try {} trap {} {} {}}\n";

static void test_flips(void)
{
    flip_bytes(try_script);
    script_opts = &opts_text;
    flip_bytes(try_script);
    flip_bytes(sum_script);
    script_opts = NULL;
    flip_bytes(sum_script);
    flip_bytes(joined_script);
    flip_bytes("set r [catch {error oops} msg]\nforeach {a b} {1 2 3} c $l {lappend out $a $b $c}\nwhile 1 {catch {break}; continue}\n");
    flip_bytes("set c [expr {sin(1.0) + max(1, 2, 3) * -$y ** 2 && $s in {a b} ? 1 : 0}]\nunset -nocomplain a b($i)\nproc f {a args} {global g; "
               "set $a 1; {*}$args}\n");
}

/* every character of a script replaced in turn: a module that opens, or an error of the script, never one of the compiler */
static void spoil_script(const char *script)
{
    static const char marks[] = "{}[]$\"\\ \n;()x0:*";
    size_t            len     = strlen(script);
    char             *copy    = malloc(len + 1);
    buf_t             out     = {0};
    for (size_t i = 0; i < len; i++)
        for (size_t k = 0; k < sizeof marks - 1; k++) {
            memcpy(copy, script, len + 1);
            copy[i] = marks[k];
            if (!compile1(copy, &out) && strstr(out.s, "internal error")) {
                fprintf(stderr, "%s\n--- gives %s\n", copy, out.s);
                ++check_failures;
            }
        }
    free(copy);
    free(out.s);
}

static void test_spoiled_scripts(void)
{
    spoil_script(try_script);
    spoil_script(sum_script);
    spoil_script("set r [catch {error oops} msg]\nforeach {a b} {1 2 3} c $l {lappend out $a $b $c}\nwhile 1 {catch {break}; continue}\n");
    spoil_script("set c [expr {sin(1.0) + max(1, 2) * -$y ** 2 && $s in {a b} ? 1 : 0}]\nunset -nocomplain a b($i)\nproc f {a args} {global g; "
                 "set $a(1) 1; {*}$args}\n");
    spoil_script("for {set i 0} {$i < 3} {incr i} {if {$i} then {return} elseif 1 {break} else {list {*}$x}}\nset p($k) [info exists q]\n");
}

/* ---- Running out of memory ---------------------------------------------- */

typedef struct
{
    size_t count, fail_at;
} failing_t;

static void *failing_alloc(void *arg, size_t size)
{
    failing_t *f = arg;
    if (++f->count == f->fail_at) return NULL;
    return malloc(size);
}

static void failing_free(void *arg, void *ptr, size_t size)
{
    (void)arg, (void)size;
    free(ptr);
}

/* compiles with the n-th allocation failing, for every n: out of memory, or what plenty of memory gives */
static void no_memory(const char *script)
{
    buf_t whole = {0}, out = {0};
    bool  ok = compile1(script, &whole);
    for (size_t n = 1;; n++) {
        failing_t            f    = {0, n};
        dgx_tcl_memory_t     m    = {failing_alloc, failing_free, &f, 0, 0, 0, NULL};
        dgxt_source_t        file = {"a.tcl", script, (uint32_t)strlen(script)};
        uint8_t             *module;
        size_t               size;
        dgxt_compile_error_t err;
        bool                 done = dgxt_compile(&m, &file, 1, script_opts, &module, &size, &err);
        out.n                     = 0;
        bput(&out, "", 0);
        if (done) {
            dgxt_unit_t       u;
            dgxt_unit_error_t why;
            if (dgxt_unit_open(&m, &u, module, size, &why)) dgxt_unit_listing(&u, put_buf, &out);
            else CHECK(!strcmp(why.what, "out of memory"));
            dgxt_free(&m, module, size);
        } else bprintf(&out, "a.tcl:%u: %s", (unsigned)err.line, err.text);
        if (!done && strcmp(err.text, "out of memory")) {
            /* not for want of memory: what plenty of memory gives */
            if (ok || strcmp(out.s, whole.s)) {
                fprintf(stderr, "%s: allocation %zu failing gives %s\n", script, n, out.s);
                ++check_failures;
            }
        } else if (done && (!ok || (out.n && strcmp(out.s, whole.s)))) {
            fprintf(stderr, "%s: allocation %zu failing gives another module\n", script, n);
            ++check_failures;
        }
        CHECK(m.used == 0);
        if (f.count < n) break; /* no allocation failed: every one has been tried */
    }
    free(whole.s);
    free(out.s);
}

static void test_no_memory(void)
{
    no_memory(try_script);
    script_opts = &opts_text;
    no_memory(try_script);
    no_memory("set x 1\nproc f {} {\n    set y 2\n    foo\n}\n");
    script_opts = NULL;
    no_memory(sum_script);
    no_memory("set r [catch {error oops} msg]\nforeach {a b} {1 2 3} c $l {lappend out $a $b $c}\nwhile 1 {catch {break}; continue}\n");
    no_memory("set c [expr {sin(1.0) + max(1, 2, 3) * -$y ** 2 && $s in {a b} ? 1 : 0}]\nunset -nocomplain a b($i)\nproc f {a args} {global "
              "g; set $a 1; {*}$args}\n");
    no_memory("later 1\nproc outer {} {\n    proc inner {x} {return $x}\n    inner [list {*}$a b]\n}\nproc later {x} {outer}\nif \\x31 "
              "\"puts \\\"hi\\\"\"\nexpr 1 + {2}\n");
    no_memory("set x 1\nproc f {} {\n    set y 2\n    foo\n}\n");
    no_memory("proc a {{x 1 2}} {}");
    no_memory("set x [expr {1 +}]");
}

/* ---- Limits ------------------------------------------------------------- */

static void check_text(int line, bool ok, const buf_t *out, const char *expected)
{
    if (ok || !strstr(out->s, expected)) {
        fprintf(stderr, "%s:%d: got %s\n", __FILE__, line, ok ? "a module" : out->s);
        ++check_failures;
    }
}

static void test_limits(void)
{
    buf_t script = {0}, out = {0};

    /* words of a command: an instruction counts 255; more go as a list, as with {*} */
    bput(&script, "list", 4);
    for (int i = 0; i < 255; i++)
        bput(&script, " a", 2);
    CHECK(compile1(script.s, &out) && strstr(out.s, "list           255\n"));
    bput(&script, " a", 2);
    CHECK(compile1(script.s, &out) && strstr(out.s, "list           255\n") && strstr(out.s, "list           1\n") &&
          strstr(out.s, "list.concat    2\n"));
    script.n = 0;
    bput(&script, "$x", 2);
    for (int i = 0; i < 254; i++)
        bput(&script, " a", 2);
    CHECK(compile1(script.s, &out) && strstr(out.s, "invoke.dyn     255\n"));
    bput(&script, " a", 2);
    CHECK(compile1(script.s, &out) && strstr(out.s, "invoke.dyn.x\n"));

    /* locals of a procedure */
    script.n = 0;
    bput(&script, "proc f {} {\n", 12);
    for (int i = 0; i < 255; i++)
        bprintf(&script, "set v%d 1\n", i);
    bput(&script, "}\n", 2);
    CHECK(compile1(script.s, &out));
    script.n -= 2;
    bprintf(&script, "set w 1\n}\n");
    check_text(__LINE__, compile1(script.s, &out), &out, "a.tcl:257: too many local variables in a procedure (more than 255)");

    /* classes of a module: 16383, the one after is too many */
    script.n = 0;
    for (int i = 0; i < 16383; i++)
        bprintf(&script, "oo::class create c%d {}\n", i);
    CHECK(compile1(script.s, &out));
    bprintf(&script, "oo::class create last {}\n");
    check_text(__LINE__, compile1(script.s, &out), &out, "a.tcl:16384: too many classes in a module (more than 16383)");

    /* code of a block */
    script.n = 0;
    for (int i = 0; i < 10000; i++)
        bput(&script, "set x 1000\n", 11);
    check_text(__LINE__, compile1(script.s, &out), &out, ": code of a block is longer than 65535 bytes");

    /* constants of a module, in procedures of their own so that no block is too long */
    script.n = 0;
    for (int k = 0; k < 260; k++) {
        bprintf(&script, "proc p%d {} {list", k);
        for (int i = 0; i < 255; i++)
            bprintf(&script, " c%d_%d", k, i);
        bput(&script, "}\n", 2);
    }
    check_text(__LINE__, compile1(script.s, &out), &out, ": too many constants in a module (more than 65535)");

    /* lines of a block */
    script.n = 0;
    for (int i = 0; i < 70000; i++)
        bput(&script, "\n", 1);
    bput(&script, "set x 1\n", 8);
    check_text(__LINE__, compile1(script.s, &out), &out, "a.tcl:70001: a block spans more than 65535 lines");

    /* nesting, as the parser bounds it */
    script.n = 0;
    for (int i = 0; i < 40; i++)
        bput(&script, "if 1 {", 6);
    for (int i = 0; i < 40; i++)
        bput(&script, "}", 1);
    check_text(__LINE__, compile1(script.s, &out), &out, "nesting too deep");
    dgxt_compile_opts_t shallow = {.depth_max = 4};
    const char         *three = "if 1 {if 1 {if 1 {set x}}}", *five = "if 1 {if 1 {if 1 {if 1 {if 1 {set x}}}}}";
    CHECK(compile_n(&three, 1, &shallow, &out, NULL, NULL));
    check_text(__LINE__, compile_n(&five, 1, &shallow, &out, NULL, NULL), &out, "nesting too deep");

    /* words of more pieces, and commands of more words after {*}, than one instruction joins */
    script.n = 0;
    bput(&script, "set x \"", 7);
    for (int i = 0; i < 300; i++)
        bput(&script, "-$a", 3);
    bput(&script, "\"", 1);
    CHECK(compile1(script.s, &out) && strstr(out.s, "concat         255\n") && strstr(out.s, "concat         92\n"));
    script.n = 0;
    bput(&script, "list", 4);
    for (int i = 0; i < 300; i++)
        bput(&script, " {*}$a b", 8);
    CHECK(compile1(script.s, &out) && strstr(out.s, "list.concat    255\n") && strstr(out.s, "list.concat    347\n") == NULL);
    script.n = 0;
    bput(&script, "puts {*}$a", 10);
    for (int i = 0; i < 600; i++)
        bput(&script, " b", 2);
    CHECK(compile1(script.s, &out) && strstr(out.s, "list           255\n") && strstr(out.s, "list           90\n"));

    /* a long chain of an operator: a deep tree, compiled without recursion, each constant taken by its add.k of 5 bytes: a stack of one */
    script.n = 0;
    bput(&script, "expr {1", 7);
    for (int i = 0; i < 13000; i++)
        bput(&script, "+1", 2);
    bput(&script, "}", 1);
    CHECK(compile1(script.s, &out) && strstr(out.s, "stack 1\n") && strstr(out.s, "add.k          1\n"));
    free(script.s);
    free(out.s);
}

/* ---- The meaning of the code against Tcl 8.6 ------------------------------ */

/* the place of a text in a listing, for the order of instructions */
static const char *at(const buf_t *out, const char *text)
{
    const char *p = strstr(out->s, text);
    return p ? p : out->s + out->n;
}

static void test_meaning(void)
{
    buf_t out = {0}, script = {0};

    /* all the words of a command are evaluated before it runs: the variables of catch before its script */
    CHECK(compile1("set v first\ncatch {set v second} $v\n", &out));
    CHECK(at(&out, "load.g         \"v\"") < at(&out, "push.const     \"second\""));
    CHECK(strstr(out.s, "catch 9-15 to 18, line 2, depth 1\n") && strstr(out.s, "pick           2\n"));
    CHECK(compile1("catch {set v second} r(1) $o\n", &out));
    CHECK(at(&out, "load.g         \"o\"") < at(&out, "push.const     \"second\"") && strstr(out.s, "pick           3\n"));

    /* the names of unset before any variable is unset */
    CHECK(compile1("set 0 zero\nset 1 one\nset a 1\nunset a [info exists a]\n", &out));
    CHECK(at(&out, "exists.g       \"a\"") < at(&out, "unset.g        \"a\"") && strstr(out.s, "unset.s"));

    /*
     * break and continue under more than 255 values of commands around, which the loop leaves: raised, as the range
     * of the loop takes them with the stack cut to its depth, not jumps after the values popped; a jump where the stack
     * holds nothing above the loop
     */
    script.n = 0;
    bputs(&script, "proc g {args} {}\nwhile 1 {\n    g");
    for (int i = 0; i < 200; i++)
        bputs(&script, " a");
    bputs(&script, " [g");
    for (int i = 0; i < 200; i++)
        bputs(&script, " b");
    bputs(&script, " [break] [continue]]\n}\n");
    CHECK(compile1(script.s, &out) && strstr(out.s, "    break\n") && strstr(out.s, "    continue\n") && !strstr(out.s, "popn"));
    CHECK(compile1("proc f {} {foreach x {1 2} {if {$x} break; if {!$x} continue}}\n", &out) && !strstr(out.s, "    break\n") &&
          !strstr(out.s, "    continue\n"));

    /* args takes no default value, as in Tcl: proc f {{args 5}} {}; f gives an empty args */
    CHECK(compile1("proc f {a {args 5}} {}\n", &out) && strstr(out.s, "params \"a\" \"args\" (args)\n"));

    /* global may run again on the same local, in a loop */
    CHECK(compile1("proc p {} {\n    foreach i {1 2} {\n        global n\n        incr n\n    }\n}\n", &out));

    /* the limit of nesting holds through indexes of $name(index), which the parser counts */
    script.n = 0;
    for (int unit = 0; unit < 3; unit++) {
        bputs(&script, "set y ");
        for (int i = 0; i < 10; i++)
            bputs(&script, "$a(");
        bputs(&script, "[if 1 {");
    }
    for (int unit = 0; unit < 3; unit++) {
        bputs(&script, "}]");
        for (int i = 0; i < 10; i++)
            bputs(&script, ")");
    }
    check_text(__LINE__, compile1(script.s, &out), &out, "nesting too deep");
    dgxt_compile_opts_t deep = {.depth_max = 64};
    const char         *text = script.s;
    CHECK(compile_n(&text, 1, &deep, &out, NULL, NULL));

    /* the count an instruction holds is the only limit of words: if, foreach, calls of more */
    script.n = 0;
    bputs(&script, "if {$a} {}");
    for (int i = 0; i < 130; i++)
        bputs(&script, " elseif {$a} {}");
    bputs(&script, " else {}\n");
    CHECK(compile1(script.s, &out));
    script.n = 0;
    bputs(&script, "foreach");
    for (int i = 0; i < 255; i++)
        bprintf(&script, " v%d {1 2}", i);
    bputs(&script, " {}\n");
    CHECK(compile1(script.s, &out) && strstr(out.s, "foreach.next   255 "));
    script.n -= 4;
    bputs(&script, " w {1} {}\n");
    check_text(__LINE__, compile1(script.s, &out), &out, "too many lists in foreach (more than 255)");
    script.n = 0;
    bputs(&script, "proc f {args} {}\nf");
    for (int i = 0; i < 300; i++)
        bputs(&script, " a");
    bputs(&script, "\nappend x");
    for (int i = 0; i < 300; i++)
        bputs(&script, " a");
    bputs(&script, "\nlappend x");
    for (int i = 0; i < 300; i++)
        bputs(&script, " a");
    bputs(&script, "\nlindex");
    for (int i = 0; i < 300; i++)
        bputs(&script, " a");
    CHECK(compile1(script.s, &out) && strstr(out.s, "invoke.x       \"f\"\n") && strstr(out.s, "invoke.core.x  append\n") &&
          strstr(out.s, "invoke.core.x  lappend\n") && strstr(out.s, "invoke.core.x  lindex\n"));

    /* a subcommand of dict or string with a number of its own is called by it; shortened, of a wrong count or from {*}, by the command */
    CHECK(compile1("dict get $d a\nstring index $s 0", &out) && strstr(out.s, "invoke.core    dict get 2\n") &&
          strstr(out.s, "invoke.core    string index 2\n") && !strstr(out.s, "\"get\"") && !strstr(out.s, "\"index\""));
    CHECK(compile1("dict ge $d a\nstring index $s\ndict {*}{get {a b} a}", &out) && !strstr(out.s, "dict get") &&
          !strstr(out.s, "string index") && strstr(out.s, "invoke.core    dict 3\n") && strstr(out.s, "invoke.core    string 2\n") &&
          strstr(out.s, "invoke.core.x  dict\n"));

    /* the words of each core command fit the message of wrong # args */
    for (int core = 0; core < DGXT_CORE_COUNT; core++) {
        char   usage[DGXT_USAGE_MAX];
        size_t n = dgxt_core_usage((dgxt_core_t)core, usage);
        CHECK(n + 1 < DGXT_USAGE_MAX && usage[n - 1] == '"' && n == strlen(usage));
    }

    /* lines are counted from the last place, also going back after a body: many short commands compile fast */
    script.n = 0;
    for (int k = 0; k < 10; k++) {
        bprintf(&script, "proc p%d {} {\n", k);
        for (int i = 0; i < 2000; i++)
            bputs(&script, "if 1 {set x 1}\n");
        bputs(&script, "}\n");
    }
    clock_t t0 = clock();
    CHECK(compile1(script.s, &out));
    double seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (seconds > 1.0) {
        fprintf(stderr, "%s:%d: 20000 lines take %.2f s to compile\n", __FILE__, __LINE__, seconds);
        ++check_failures;
    }
    free(script.s);
    free(out.s);
}

/*
 * The text kept in a module: each file a string, each command of a block
 * placed in it, those Tcl evaluates directly as it reads the file marked;
 * without it, the same code and no text.
 */
static void test_text(void)
{
    buf_t       with = {0}, without = {0};
    const char *script = "set x [list a [f]]; puts $x\nproc f {} {\n    return 1\n}\nif {1} {puts [f]}\n";
    CHECK(compile_n(&script, 1, &opts_text, &with, NULL, NULL));
    CHECK(compile1(script, &without));
    CHECK(strstr(with.s, "block 0 script, a.tcl:1, stack 2, text\n") && strstr(with.s, "block 1 proc \"f\", a.tcl:2, stack 1, text\n"));
    CHECK(strstr(with.s, "command 0-12 direct \"set x [list a [f]]\"\n      command 0-9 direct \"list a [f]\"\n      command 3-7 direct \"f\"\n"));
    CHECK(strstr(with.s, "command 19-22 direct \"proc f {} {\\n    return 1\\n}\"\n") && strstr(with.s, "command 0-3 \"return 1\"\n"));
    /* a command in a body of a command Tcl reads directly is compiled, not evaluated directly */
    CHECK(strstr(with.s, "command 22-33 direct \"if {1} {puts [f]}\"\n      command 22-29 \"puts [f]\"\n      command 22-26 \"f\"\n"));
    CHECK(!strstr(without.s, "command") && !strstr(without.s, ", text"));
    /* the commands of words joined, of eval and of uplevel, are no part of the file: each has its text as a string of its own */
    buf_t       joined = {0};
    const char *words  = "proc g {} {\n    eval set a 1 \\; incr a\n    uplevel 1 set b 2 \\; incr b\n}\n";
    CHECK(compile_n(&words, 1, &opts_text, &joined, NULL, NULL));
    CHECK(strstr(joined.s, "command 0-9 \"eval set a 1 \\\\; incr a\"\n      command 0-4 text \"set a 1 \"\n      command 4-8 text \"incr a\"\n"));
    CHECK(strstr(joined.s, "command 9-19 \"uplevel 1 set b 2 \\\\; incr b\"\n"));
    CHECK(strstr(joined.s, "command 0-7 text \"set b 2 \"\n      command 7-13 text \"incr b\"\n"));
    free(joined.s);
    /* the code is the same: only the text is added */
    for (char *p = with.s, *q; (q = strstr(p, ", text\n"));)
        memmove(q, q + 6, strlen(q + 6) + 1);
    char *cmd;
    while ((cmd = strstr(with.s, "      command ")))
        memmove(cmd, strchr(cmd, '\n') + 1, strlen(strchr(cmd, '\n') + 1) + 1);
    CHECK(!strcmp(with.s, without.s));
    free(with.s);
    free(without.s);
}

/* try with many handlers compiles in time linear in them, uncompiled at the global level and compiled in a procedure */
static void test_try_many(void)
{
    buf_t   script = {0}, out = {0};
    clock_t t0 = clock();
    for (int form = 0; form < 2; form++) {
        script.n = 0;
        bput(&script, form ? "proc p {} { try { error x }" : "try { error x }", form ? 27 : 15);
        for (int i = 0; i < (form ? 3000 : 10000); i++)
            bprintf(&script, " on %d {a b} -", 10 + i);
        bput(&script, form ? " on error {a b} {set a} }\n" : " on error {a b} {set a}\n", form ? 26 : 24);
        CHECK(compile1(script.s, &out));
    }
    double seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (seconds > 1.0) {
        fprintf(stderr, "%s:%d: try of 13000 handlers takes %.2f s to compile\n", __FILE__, __LINE__, seconds);
        ++check_failures;
    }
    free(script.s);
    free(out.s);
}

/* ---- Procedures of other modules ---------------------------------------- */

/* the names of a module that a library's module compiled with it makes */
static uint8_t *library, *user;
static size_t   library_size, user_size;

static void proc_sig_spare(uint8_t *m, dgxt_unit_t *u)
{
    for (uint32_t n = 0; n < u->head->nnames; n++)
        if (u->names[n].kind == DGXT_NAME_PROC) ((dgxt_name_t *)(void *)(m + u->head->names))[n].sig |= 1u << 20;
}

static void proc_sig_required(uint8_t *m, dgxt_unit_t *u)
{
    for (uint32_t n = 0; n < u->head->nnames; n++)
        if (u->names[n].kind == DGXT_NAME_PROC) ((dgxt_name_t *)(void *)(m + u->head->names))[n].sig = DGXT_PROC_SIG(1, 2, 0);
}

static void proc_args_alone(uint8_t *m, dgxt_unit_t *u)
{
    for (uint32_t n = 0; n < u->head->nnames; n++)
        if (u->names[n].kind == DGXT_NAME_PROC) ((dgxt_name_t *)(void *)(m + u->head->names))[n].sig = DGXT_PROC_SIG(0, 0, 1);
}

static void name_kind_past(uint8_t *m, dgxt_unit_t *u)
{
    for (uint32_t n = 0; n < u->head->nnames; n++)
        if (u->names[n].kind == DGXT_NAME_PROC) ((dgxt_name_t *)(void *)(m + u->head->names))[n].kind = DGXT_NAME_METHOD + 1;
}

/* a procedure of another module called by INVOKE_C, which calls commands in C only */
static void proc_called_in_c(uint8_t *m, dgxt_unit_t *u)
{
    find_insn(m, u, 0, DGXT_I_INVOKE)[0] = DGXT_I_INVOKE_C;
}

/*
 * A module compiled knowing a library: the procedures of the library it
 * calls are names of their own kind, with signatures, which the check of
 * the module looks at; a callback that names one is checked as for a
 * procedure of the files, and has such a name. The listing shows them.
 */
static void test_library_names(void)
{
    dgxt_unit_t u;
    library = make("proc twice {x} { expr {$x * 2} }\nproc log {msg args} {}\n", &library_size);
    CHECK(dgxt_unit_open(&memory, &u, library, library_size, NULL));
    const dgxt_unit_t        *units[] = {&u};
    dgxt_tcmd_t               cmds;
    dgxt_compile_error_t      err;
    const dgxt_compile_opts_t opts = {.cmds = &cmds, .units = units, .nunits = 1};
    dgxt_tcmd_init(&cmds, &memory);
    CHECK(dgxt_tcmd_read(&cmds, "on.tcmd", "command on {handler callback}\n", 30, &err));

    const char *script = "on {log x}\ntwice 3\n";
    buf_t       out    = {0};
    CHECK(compile_n(&script, 1, &opts, &out, &user, &user_size));
    static const char head[] = "calls proc \"twice\": 1 parameter\ncalls proc \"log\": 1 parameter, and args\nblock 0";
    CHECK(out.s && !strncmp(out.s, head, sizeof head - 1));
    SPOILED(user, user_size, proc_sig_spare, "bad name");
    SPOILED(user, user_size, proc_sig_required, "bad name");
    SPOILED(user, user_size, proc_args_alone, "bad name");
    SPOILED(user, user_size, name_kind_past, "bad name");
    SPOILED(user, user_size, proc_called_in_c, "bad command name");
    script = "on {twice 1}\n";
    CHECK(!compile_n(&script, 1, &opts, &out, NULL, NULL) && !strcmp(out.s, "a.tcl:1: wrong # args: should be \"twice x\""));
    script = "on {log}\n";
    CHECK(compile_n(&script, 1, &opts, &out, NULL, NULL));
    free(out.s);
    dgxt_tcmd_free(&cmds);
    dgxt_free(&memory, user, user_size);
    dgxt_free(&memory, library, library_size);
}

int main(void)
{
    dump = getenv("DUMP") != NULL;
    test_listings();
    test_errors();
    test_files();
    test_module();
    test_spoiled();
    test_joined();
    test_path_spoiled();
    test_built();
    test_check_time();
    test_shared();
    test_meaning();
    test_flips();
    test_spoiled_scripts();
    test_no_memory();
    test_limits();
    test_text();
    test_try_many();
    test_library_names();
    CHECK(memory.used == 0);
    CHECK_DONE();
}

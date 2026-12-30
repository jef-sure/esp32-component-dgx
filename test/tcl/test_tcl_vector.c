/*
 * test_tcl_vector.c
 *
 *  The commands vector of src/tcl/vector: the elements of every type set, read, filled and copied from type to type
 *  with the conversions of C, the smooth and the random fills, parts, which are the same numbers, and their bounds; how
 *  long a vector lives, by its values, its name, its parts and its holders in C; the vectors of the program, those of
 *  constants among them; the reader of a vector for commands in C; the kinds of memory, and memory that fails; the
 *  steps of vector for and vector reduce kept from call to call, and what makes them be made anew. No
 *  byte of a vector stays when the interpreter ends.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_lut.h"
#include "dgx_tcl_priv.h"
#include "dgx_tcl_vector.h"
#include "dgx_vector_tcl.h"
#include "take_tcl.h"
#include "vector/vector_steps.h"

/* ---- The heap ----------------------------------------------------------- */

/* a request of at least this many bytes is refused; 0 for none */
static size_t refuse;

void *__real_malloc(size_t size);
void *__real_aligned_alloc(size_t alignment, size_t size);
void *__wrap_malloc(size_t size);
void *__wrap_aligned_alloc(size_t alignment, size_t size);

void *__wrap_malloc(size_t size)
{
    return refuse && size >= refuse ? NULL : __real_malloc(size);
}

void *__wrap_aligned_alloc(size_t alignment, size_t size)
{
    return refuse && size >= refuse ? NULL : __real_aligned_alloc(alignment, size);
}

/* ---- Interpreters ------------------------------------------------------- */

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);
static char             out[8192], error[1024];

static void put_out(void *arg, const char *text, size_t len)
{
    size_t n = strlen(out);
    (void)arg;
    snprintf(out + n, sizeof out - n, "%.*s", (int)len, text);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    size_t n = strlen(error);
    (void)arg, (void)file, (void)line, (void)info;
    snprintf(error + n, sizeof error - n, "%s\n", message);
}

static dgxt_tcmd_t cmds;
static uint8_t    *modules[32];
static size_t      sizes[32];
static int         nmodules;

static void read_cmds(const char *path, const char *name)
{
    static char          text[4096];
    FILE                *f = fopen(path, "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, name, text, n, &err));
}

/* two interpreters, and the one the scripts run in */
static dgx_tcl_t tcls[2], *tcl = tcls;

static void setup(void)
{
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 200, .output = put_out, .error = put_error};
    out[0] = error[0] = 0;
    CHECK(dgx_tcl_init(tcl, &config) == DGX_TCL_OK && dgx_tcl_add_commands(tcl, &dgx_tcl_vector_commands, NULL) == DGX_TCL_OK);
}

static bool run(const char *text)
{
    const dgxt_compile_opts_t opts = {.cmds = &cmds};
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    size_t                    size   = 0;
    dgx_tcl_unit_t            unit;
    if (nmodules == 32 || !dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return false;
    }
    modules[nmodules] = module;
    sizes[nmodules++] = size;
    return dgx_tcl_load(tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK && dgx_tcl_step(tcl, 0, 20000000) == -1;
}

static void done(void)
{
    dgx_tcl_deinit(tcl);
    while (nmodules)
        nmodules--, dgxt_free(&cmem, modules[nmodules], sizes[nmodules]);
    CHECK(memory.used == 0);
}

/* what a script puts, without an error out of it */
static void puts_as(int line, const char *script, const char *expected)
{
    out[0] = error[0] = 0;
    if (run(script) && !error[0] && !strcmp(out, expected)) return;
    fprintf(stderr, "%s:%d: put \"%s\", not \"%s\"; %s\n", __FILE__, line, out, expected, error);
    ++check_failures;
}

/* a script in an interpreter of its own */
static void alone(int line, const char *script, const char *expected)
{
    setup();
    puts_as(line, script, expected);
    done();
}

#define PUTS(script, expected)  puts_as(__LINE__, script, expected)
#define ALONE(script, expected) alone(__LINE__, script, expected)
/* the message of an error of a command, v a vector uint8 of 5 elements */
#define FAILS(command, expected) ALONE("set v [vector new uint8 5]\ncatch {" command "} m\nputs $m\n", expected "\n")

/* ---- Elements ----------------------------------------------------------- */

static void test_types(void)
{
    ALONE("set v [vector new uint8 3]\nputs [vector size $v]\nputs [vector get $v]\n", "3\n0 0 0\n");
    /* each type holds its own numbers, and takes others as C converts them */
    ALONE("proc keep {type values} { set v [vector new $type [llength $values]]; vector set $v 0 $values; return [vector get $v] }\n"
          "puts [keep int8 {-128 127 128 255 256}]\n"
          "puts [keep uint8 {0 255 256 -1 300}]\n"
          "puts [keep int16 {-32768 32767 32768 65535 65536}]\n"
          "puts [keep uint16 {0 65535 65536 -1 32768}]\nputs [keep uint1 {1 0 2 3 -1 0 1 1 1}]\nputs [keep uint4 {15 16 -1 7 100}]\n"
          "puts [keep int32 {-2147483648 2147483647 0}]\n"
          "puts [keep float {0.5 -1.25 3 1e10}]\n"
          "puts [keep rgb888 {0xff8001 0 0xffffff}]\n"
          "puts [keep rgb565 {0xff0000 0x00ff00 0x0000ff 0xffffff 0x808080}]\n",
          "-128 127 -128 -1 0\n0 255 0 255 44\n-32768 32767 -32768 -1 0\n0 65535 0 65535 32768\n1 0 0 1 1 0 1 1 1\n15 0 15 7 4\n-2147483648 "
          "2147483647 0\n0.5 -1.25 3.0 10000000000.0\n"
          "16744449 0 16777215\n16711680 65280 255 16777215 8684164\n");
}

static void test_get_set(void)
{
    ALONE("set v [vector new int16 6]\nvector set $v 2 7\nvector set $v 3 {8 9}\nputs [vector get $v]\n"
          "puts \"[vector get $v 4] [vector get $v 0]\"\nputs [vector get $v 1 3]\nputs [vector get $v 5 1]\n"
          /* a number as a text, and one an expression gave */
          "vector set $v 0 [string range x-5 1 end]\nvector set $v 1 [expr {2 + 3}]\nputs [vector get $v 0 2]\n",
          "0 0 7 8 9 0\n9 0\n0 7 8\n0\n-5 5\n");
    FAILS("vector get $v 5", "bad index 5: must be from 0 to 4");
    FAILS("vector get $v -1", "bad index -1: must be from 0 to 4");
    /* an index known only when the script runs; one written as it is, the compiler refuses */
    FAILS("vector get $v [string range xy 0 0]", "expected integer but got \"x\"");
    FAILS("vector get $v 3 3", "3 elements from the index 3 on do not fit a vector of 5");
    FAILS("vector get $v 0 -1", "bad count -1: must be at least 1");
    FAILS("vector get $v 0 0", "bad count 0: must be at least 1");
    FAILS("vector set $v 5 1", "bad index 5: must be from 0 to 4");
    FAILS("vector set $v 3 {1 2 3}", "3 elements from the index 3 on do not fit a vector of 5");
    FAILS("vector set $v 0 {}", "no elements to set");
    FAILS("vector set $v 0 1.5", "expected integer but got \"1.5\"");
    FAILS("vector set $v 0 {1 2 \\{}", "expected integer but got \"{\"");
    /* a long list of whole numbers, of fractions and of both, and of texts, from an index on, into every type and into rows apart */
    ALONE("proc put {type at l} {\nset v [vector part [vector new $type {9 12}] {1 1} {7 11}]\nvector set $v $at $l\nset i 0\n"
          "foreach g [vector get $v] {\nset n [expr {$i >= $at && $i < $at + [llength $l] ? [lindex $l [expr {$i - $at}]] : 0}]\n"
          "set e [vector new $type 1]\nset e(0) $n\nif {$g != $e(0)} {puts \"$type $at $i: $g, not $e(0)\"}\nincr i\n}\n}\n"
          "set l {}\nset f {}\nfor {set i 0} {$i < 70} {incr i} {lappend l [expr {$i * 7919 % 65536}]; lappend f [expr {$i / 4.0 - 3}]}\n"
          "foreach t {int8 uint8 int16 uint16 int32 uint1 uint4 rgb565 rgb888 float} {foreach a {0 5} {put $t $a $l; put $t $a [lrange $l 3 60]}}\n"
          "put float 2 $f\nput float 3 [lreplace $f 40 41 5 6]\nput int16 1 [lreplace $l 33 33 [string range x-5 1 end]]\n"
          "set v [vector new int16 70]\ncatch {vector set $v 0 [lreplace $l 69 69 1.5]} m\nputs $m\nputs [vector reduce $v {n i} 0 {$n + $v($i)}]\n"
          "set v [vector new rgb888 70]\ncatch {vector set $v 0 [lreplace $l 69 69 -1]} m\nputs $m\nputs [vector reduce $v {n i} 0 {$n + $v($i)}]\n",
          "expected integer but got \"1.5\"\n0\nbad color -1: must be 0xRRGGBB, from 0 to 0xffffff\n0\n");
    /* a list with a word that is no number changes nothing */
    FAILS("vector set $v 0 {1 2 x}; vector get $v", "expected integer but got \"x\"");
    ALONE("set v [vector new uint8 3]\ncatch {vector set $v 0 {1 2 x}}\nputs [vector get $v]\n", "0 0 0\n");
    ALONE("set v [vector new rgb888 3]\ncatch {vector set $v 0 0x1000000} m\nputs $m\ncatch {vector fill $v -1} m\nputs $m\n",
          "bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff\nbad color -1: must be 0xRRGGBB, from 0 to 0xffffff\n");
}

/* ---- Fills -------------------------------------------------------------- */

static void test_fill(void)
{
    ALONE("proc full {type count args} { set v [vector new $type $count]; vector fill $v {*}$args; return [vector get $v] }\n"
          "puts [full uint8 4 7]\nputs [full uint8 2 -1]\nputs [full int32 3 -100000]\nputs [full float 2 0.5]\nputs [full rgb888 2 0x010203]\n",
          "7 7 7 7\n255 255\n-100000 -100000 -100000\n0.5 0.5\n66051 66051\n");
    /* the ends exact, those between rounded to the nearest */
    ALONE("set v [vector new uint8 5]\nvector fill $v 0 -to 10\nputs [vector get $v]\nvector fill $v 10 -to 0\nputs [vector get $v]\n"
          "set w [vector new int16 5]\nvector fill $w -10 -to 0\nputs [vector get $w]\nvector fill $w -3 -to 3\nputs [vector get $w]\n"
          "set l [vector new int32 3]\nvector fill $l -2147483648 -to 2147483647\nputs [vector get $l]\n"
          "set f [vector new float 5]\nvector fill $f 0 -to 1\nputs [vector get $f]\nset o [vector new uint8 1]\nvector fill $o 3 -to 9\nputs "
          "[vector get $o]\n",
          "0 3 5 8 10\n10 8 5 3 0\n-10 -7 -5 -2 0\n-3 -1 0 2 3\n-2147483648 0 2147483647\n0.0 0.25 0.5 0.75 1.0\n3\n");
    ALONE("set v [vector new uint8 4]\ncatch {vector fill $v 0 -to 3 -random 4} m\nputs $m\ncatch {vector fill $v 0 -to x} m\nputs $m\n",
          "-to and -random exclude each other\nexpected integer but got \"x\"\n");
}

/* the smooth fill of colors is dgx_lut_gradient() */
static void test_gradient(void)
{
    static uint16_t         lut[256], pixels[256];
    static dgx_tcl_vector_t v = DGX_TCL_VECTOR(DGX_TCL_VECTOR_RGB565, pixels, 256);
    setup();
    CHECK(dgx_tcl_ref_add(tcl, "&lut", &dgx_tcl_vector_vector_type, &v) == DGX_TCL_OK);
    PUTS("vector fill &lut 0x102030 -to 0xf0a005\n", "");
    dgx_lut_gradient(lut, 0, 256, 0x102030, 0xf0a005);
    CHECK(!memcmp(lut, pixels, sizeof lut));
    PUTS("set head [vector part &lut 0 128]\nvector fill $head 0 -to 0xff0000\nvector fill [vector part &lut 128 128] 0xff0000 -to 0xffff00\n", "");
    dgx_lut_gradient(lut, 0, 128, 0x000000, 0xff0000);
    dgx_lut_gradient(lut, 128, 128, 0xff0000, 0xffff00);
    CHECK(!memcmp(lut, pixels, sizeof lut));
    done();
}

/* random numbers stay in their bounds, reach both, and are not all the same */
static void test_random(void)
{
    ALONE("set v [vector new uint8 1000]\nvector fill $v 3 -random 6\nforeach x [vector get $v] { dict incr n $x }\nputs [lsort [dict keys $n]]\n"
          "vector fill $v 6 -random 3\nset n {}\nforeach x [vector get $v] { dict incr n $x }\nputs [lsort [dict keys $n]]\n",
          "3 4 5 6\n3 4 5 6\n");
    ALONE("set v [vector new int32 100]\nvector fill $v -2147483648 -random 2147483647\nset neg 0\nforeach x [vector get $v] { if {$x < 0} { incr "
          "neg } }\n"
          "puts [expr {$neg > 20 && $neg < 80}]\nset f [vector new float 100]\nvector fill $f -1 -random 1\nset bad 0\nset neg 0\n"
          "foreach x [vector get $f] { if {$x < -1 || $x > 1} { incr bad }; if {$x < 0} { incr neg } }\nputs \"$bad [expr {$neg > 20 && $neg < "
          "80}]\"\n",
          "1\n0 1\n");
    /* a channel at a time: red alone here */
    ALONE("set c [vector new rgb888 50]\nvector fill $c 0x100000 -random 0x200000\nset bad 0\n"
          "foreach x [vector get $c] { if {$x < 0x100000 || $x > 0x200000 || $x & 0xffff} { incr bad } }\nputs $bad\n",
          "0\n");
}

/* ---- Copies ------------------------------------------------------------- */

static void test_copy(void)
{
    /* every pair of the types of numbers, as C converts them */
    ALONE("set types {int8 uint8 int16 int32 float}\nforeach a $types { set s [vector new $a 4]; vector set $s 0 {0 100 200 -3}\n"
          "    set r {}\n    foreach b $types { set d [vector new $b 4]; vector copy $s $d; lappend r [join [vector get $d] ,] }\n    puts $r }\n",
          "0,100,-56,-3 0,100,200,253 0,100,-56,-3 0,100,-56,-3 0.0,100.0,-56.0,-3.0\n"
          "0,100,-56,-3 0,100,200,253 0,100,200,253 0,100,200,253 0.0,100.0,200.0,253.0\n"
          "0,100,-56,-3 0,100,200,253 0,100,200,-3 0,100,200,-3 0.0,100.0,200.0,-3.0\n"
          "0,100,-56,-3 0,100,200,253 0,100,200,-3 0,100,200,-3 0.0,100.0,200.0,-3.0\n"
          "0,100,-56,-3 0,100,200,253 0,100,200,-3 0,100,200,-3 0.0,100.0,200.0,-3.0\n");
    ALONE("set f [vector new float 4]\nvector set $f 0 {1.9 -1.9 0.5 2.5}\nset i [vector new int16 4]\nvector copy $f $i\nputs [vector get $i]\n",
          "1 -1 0 2\n");
    ALONE("set a [vector new rgb888 3]\nvector set $a 0 {0xffffff 0x808080 0x123456}\nset b [vector new rgb565 3]\nvector copy $a $b\nputs [vector "
          "get $b]\n"
          "vector copy $b $a\nputs [vector get $a]\n",
          "16777215 8684164 1061970\n16777215 8684164 1061970\n");
    ALONE("set a [vector new uint8 3]\nset b [vector new uint8 4]\ncatch {vector copy $a $b} m\nputs $m\nset c [vector new rgb565 3]\ncatch {vector "
          "copy $a $c} m\nputs $m\n"
          "catch {vector copy $c $a} m\nputs $m\n",
          "cannot copy 3 elements to a vector of 4\ncannot copy numbers of uint8 to colors of rgb565\ncannot copy colors of rgb565 to numbers of "
          "uint8\n");
    /* a vector over itself: as through a copy apart */
    ALONE("set v [vector new uint8 6]\nvector set $v 0 {1 2 3 4 5 6}\nvector copy [vector part $v 0 5] [vector part $v 1 5]\nputs [vector get $v]\n"
          "vector copy [vector part $v 1 5] [vector part $v 0 5]\nputs [vector get $v]\n",
          "1 1 2 3 4 5\n1 2 3 4 5 5\n");
}

/*
 * Elements that share a byte, and uint16: every way to read and to write a part, beginning at any of the elements of a byte
 * and ending at any, beside the same done with a list; the elements around it stay.
 */
static void test_shared(void)
{
    static const char script[] =
        "proc check {what} {\n    global w want type from n\n"
        "    if {[vector get $w] ne $want} {puts \"$type $from $n $what: [vector get $w], not $want\"; set want [vector get $w]}\n}\n"
        /* the elements of the part are to be the numbers of values, cut to the bits of the type */
        "proc wanted {values} {\n    global want from mask\n    set i $from\n"
        "    foreach x $values {lset want $i [expr {$x & $mask}]; incr i}\n}\n"
        "proc go {} {\n    global w want type from n mask\n"
        "    foreach {type mask} {uint1 1 uint4 15 uint16 65535} {foreach from {0 1 2 5 7 8 11} {foreach n {1 2 3 7 8 9 64 65 131} {\n"
        "        set w [vector new $type 150]\n        vector fill $w 0 -random 65535\n        set want [vector get $w]\n"
        "        set p [vector part $w $from $n]\n        set last [expr {$n - 1}]\n"
        "        set k [vector new int32 $n]\n        set f [vector new float $n]\n"
        "        set r {}\n        for {set i 0} {$i < $n} {incr i} {lappend r [expr {$i * 7 + 3}]}\n"
        "        vector for $p i {$i * 7 + 3}\n        wanted $r\n        check for\n"
        "        vector fill $p 21845\n        wanted [lrepeat $n 21845]\n        check fill\n"
        "        vector fill $p 3\n        wanted [lrepeat $n 3]\n        check fill\n"
        "        vector set $p 0 $r\n        wanted $r\n        check set\n"
        "        vector fill $p 0 -to 15\n        vector fill $k 0 -to 15\n        wanted [vector get $k]\n        check to\n"
        "        vector fill $k 0 -random 65535\n        set r [vector get $k]\n        vector copy $k $p\n        wanted $r\n        check copied\n"
        "        vector copy $p $k\n        if {[vector get $k] ne [vector get $p]} {puts \"$type $from $n copy: [vector get $k]\"}\n"
        "        vector copy $p $f\n        vector fill $p 0\n        vector copy $f $p\n        check floats\n"
        /* read by an expression: in order, from the end, past the ends, added, all of them */
        "        vector for $k i {$p($i)}\n        if {[vector get $k] ne [vector get $p]} {puts \"$type $from $n read: [vector get $k]\"}\n"
        "        vector for $k i {$p($($last - $i))}\n"
        "        if {[vector get $k] ne [lreverse [vector get $p]]} {puts \"$type $from $n back: [vector get $k]\"}\n"
        "        vector for $k i {$i * 2 + ($p($i-3) ?? 0) + ($p($i+2) ?? 0)}\n"
        "        for {set i 0} {$i < $n} {incr i} {\n"
        "            if {$k($i) != $i * 2 + ($p($i-3) ?? 0) + ($p($i+2) ?? 0)} {puts \"$type $from $n past $i: $k($i)\"}\n        }\n"
        "        vector for $k i {$p($(-$i)) ?? -9}\n        if {$k(0) != $p(0) || $k($last) != ($last ? -9 : $p(0))} {puts \"$type $from $n "
        "none\"}\n"
        "        set sum 0\n        foreach x [vector get $p] {incr sum $x}\n"
        "        if {[vector reduce $p {s i} 0 {$s + $p($i)}] != $sum} {puts \"$type $from $n sum\"}\n"
        /* one at a time */
        "        set r {}\n        for {set i 0} {$i < $n} {incr i} {set p($i) [expr {$i * 5}]; incr p($i) 3; lappend r [expr {(($i * 5) & $mask) + "
        "3}]}\n"
        "        wanted $r\n        check one\n        vector for $p i {$p($i) + 1}\n        set q {}\n"
        "        foreach x $r {lappend q [expr {$x + 1}]}\n        wanted $q\n        check itself\n"
        /* from another place of a byte, and over itself both ways */
        "        set o [vector new $type 160]\n        vector fill $o 0 -random 65535\n        set o [vector part $o 3 $n]\n"
        "        vector copy $o $p\n        wanted [vector get $o]\n        check other\n"
        "        set r [vector get $w 4 $n]\n        vector copy [vector part $w 4 $n] $p\n        wanted $r\n        check over\n"
        "    }}}\n}\ngo\nputs done\n";
    ALONE(script, "done\n");
    /* rectangles of rows that begin anywhere in a byte, beside each other too */
    ALONE("foreach type {uint1 uint4} {\n    set v [vector new $type {13 5}]\n    set l [vector part $v {1 1} {4 3}]\n    set r [vector part $v {5 "
          "0} {6 4}]\n"
          "    vector for $l {x y} {($x + $y) % 2}\n    vector fill $r 1\n    vector for $r {x y} {$l($x-1,$y) ?? $x}\n"
          "    puts [vector get $v]\n    set c [vector new uint8 {4 3}]\n    vector copy $l $c\n    puts [vector get $c]\n"
          "    catch {vector for $l {x y} {$v($x,$y)}} m\n    puts $m\n}\n",
          "0 0 0 0 0 0 0 1 0 1 1 0 0 0 0 1 0 1 0 1 0 1 0 1 0 0 0 1 0 1 0 0 0 1 0 1 1 0 0 0 0 1 0 1 0 1 0 1 0 1 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"
          "0 1 0 1 1 0 1 0 0 1 0 1\nthe vector written is read at another element: write to another vector\n"
          "0 0 0 0 0 0 0 1 0 1 5 0 0 0 0 1 0 1 0 1 0 1 0 5 0 0 0 1 0 1 0 0 0 1 0 1 5 0 0 0 0 1 0 1 0 1 2 3 4 5 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"
          "0 1 0 1 1 0 1 0 0 1 0 1\nthe vector written is read at another element: write to another vector\n");
    /* the steps kept from call to call know which element of the byte is the first */
    ALONE("set v [vector new uint1 24]\nproc on {p} {vector for $p i {1}}\nforeach at {0 3 9 9 17 17} {set p [vector part $v $at 2]; on $p}\nputs "
          "[vector get $v]\n",
          "1 1 0 1 1 0 0 0 0 1 1 0 0 0 0 0 0 1 1 0 0 0 0 0\n");
    /* the first element is in the high bits, as the pixels of a screen in memory lie */
    static uint8_t          bytes[4];
    static dgx_tcl_vector_t ones = DGX_TCL_VECTOR(DGX_TCL_VECTOR_UINT1, bytes, 16), fours = DGX_TCL_VECTOR(DGX_TCL_VECTOR_UINT4, bytes + 2, 4);
    setup();
    CHECK(dgx_tcl_ref_add(tcl, "&ones", &dgx_tcl_vector_vector_type, &ones) == DGX_TCL_OK &&
          dgx_tcl_ref_add(tcl, "&fours", &dgx_tcl_vector_vector_type, &fours) == DGX_TCL_OK);
    PUTS("vector set &ones 0 {1 0 0 0 0 0 1 0 0 1}\nvector set &fours 0 {1 2 3 4}\n", "");
    CHECK(bytes[0] == 0x82 && bytes[1] == 0x40 && bytes[2] == 0x12 && bytes[3] == 0x34);
    done();
    FAILS("vector new uint1 2147483647 -memory dma; error no", "no");
}

/* ---- Parts and lives ---------------------------------------------------- */

static void test_parts(void)
{
    ALONE("set v [vector new int16 6]\nset p [vector part $v 2 3]\nvector fill $p 9\nputs \"[vector size $p] [vector get $v]\"\n"
          "set q [vector part $p 1 1]\nvector set $q 0 5\nputs [vector get $v]\n",
          "3 0 0 9 9 9 0\n0 0 9 5 9 0\n");
    /* the numbers live as long as a part does, under a name too */
    ALONE("set v [vector new uint8 4]\nvector set $v 0 {1 2 3 4}\nset p [vector part $v 1 2]\nset q [vector part &tail $p 1 1]\nunset v p\nputs "
          "\"[vector get $q] [vector get &tail]\"\n"
          "vector destroy &tail\n",
          "3 3\n");
    ALONE("vector new &a uint8 4\nset p [vector part &a 0 2]\nvector destroy &a\nvector set $p 0 7\nputs [vector get $p]\ncatch {vector get &a} "
          "m\nputs $m\n",
          "7 0\ncan not find vector named \"&a\"\n");
    /* a part of a part again and again holds the first vector, not the parts between */
    ALONE("set v [vector new uint8 4]\nvector set $v 0 {1 2 3 4}\nfor {set i 0} {$i < 100000} {incr i} { set v [vector part $v 0 4] }\nputs [vector "
          "get $v]\n",
          "1 2 3 4\n");
    FAILS("vector part $v 3 3", "3 elements from the index 3 on do not fit a vector of 5");
    FAILS("vector part $v 1 0", "bad count 0: must be at least 1");
    FAILS("vector part $v -1 2", "bad index -1: must be from 0 to 4");
    FAILS("vector part $v 1 2147483647", "2147483647 elements from the index 1 on do not fit a vector of 5");
    FAILS("vector part $v 1", "wrong # args: should be \"vector part ?name? vector from size\"");
    FAILS("vector part x 1 1", "expected reference to vector but got \"x\"");
}

static void test_new(void)
{
    FAILS("vector new", "wrong # args: should be \"vector new ?name? type size ?-memory memory?\"");
    FAILS("vector new uint8", "wrong # args: should be \"vector new ?name? type size ?-memory memory?\"");
    FAILS("vector new uint9 4", "bad type \"uint9\": must be int8, uint8, int16, uint16, int32, float, uint1, uint4, rgb565, or rgb888");
    FAILS("vector new uint8 0", "bad count 0: must be at least 1");
    FAILS("vector new uint8 -4", "bad count -4: must be at least 1");
    FAILS("vector new plain uint8 4", "bad name \"plain\": a reference is named & and parts of letters, digits and _ joined by dots");
    ALONE("vector new &a uint8 4\ncatch {vector new &a int16 2} m\nputs $m\nputs [vector size &a]\n", "reference \"&a\" already exists\n4\n");
    ALONE("foreach m {heap internal dma psram} { set v [vector new int32 100 -memory $m]; vector fill $v 5; puts [vector get $v 99] }\n",
          "5\n5\n5\n5\n");
}

/* the elements begin at an address divisible by 16 and the bytes up to the next one behind them are the vector's */
static void test_room(void)
{
    static const uint32_t caps[] = {0, 1u << 3};
    for (int m = 0; m < 2; m++)
        for (uint32_t n = 1; n < 40; n++) {
            dgx_tcl_vector_t *v = dgx_tcl_vector_new_in(DGX_TCL_VECTOR_UINT8, n, 0, caps[m]);
            CHECK(v && (uintptr_t)v->data % 16 == 0 && v->count == n && v->kind == DGX_TCL_VECTOR_UINT8 && !v->constant);
            if (!v) continue;
            memset(v->data, 0xaa, (n + 15) / 16 * 16);
            dgx_tcl_vector_release(v);
        }
    CHECK(!dgx_tcl_vector_new_in(DGX_TCL_VECTOR_UINT8, 0, 0, 0));
    CHECK(!dgx_tcl_vector_new_in(DGX_TCL_VECTOR_UINT8, 0x10000u, 0x10000u, 0));
    CHECK(sizeof(size_t) > 4 || !dgx_tcl_vector_new_in(DGX_TCL_VECTOR_INT32, 0x40000000u, 0, 0));
    CHECK(dgx_tcl_vector_element(DGX_TCL_VECTOR_INT8) == 1 && dgx_tcl_vector_element(DGX_TCL_VECTOR_INT16) == 2 &&
          dgx_tcl_vector_element(DGX_TCL_VECTOR_FLOAT) == 4 && dgx_tcl_vector_element(DGX_TCL_VECTOR_RGB565) == 2 &&
          dgx_tcl_vector_element(DGX_TCL_VECTOR_RGB888) == 3 && dgx_tcl_vector_element(DGX_TCL_VECTOR_UINT16) == 2 &&
          dgx_tcl_vector_element(DGX_TCL_VECTOR_UINT1) == 0 && dgx_tcl_vector_element(DGX_TCL_VECTOR_UINT4) == 0);
    CHECK(dgx_tcl_vector_bytes(DGX_TCL_VECTOR_UINT1, 8) == 1 && dgx_tcl_vector_bytes(DGX_TCL_VECTOR_UINT1, 9) == 2 &&
          dgx_tcl_vector_bytes(DGX_TCL_VECTOR_UINT4, 3) == 2 && dgx_tcl_vector_bytes(DGX_TCL_VECTOR_RGB888, 3) == 9 &&
          dgx_tcl_vector_bytes(DGX_TCL_VECTOR_UINT1, 0) == 0);
}

/* memory that is not there: the vector is an error, and what was taken goes back */
static void test_no_memory(void)
{
    static const char script[] = "foreach m {heap dma} { catch {vector new int16 5000 -memory $m} e; puts $e }\n";
    setup();
    refuse = 10000;
    PUTS(script, "no memory for a vector of 10000 bytes\nno memory in dma for a vector of 10000 bytes\n");
    PUTS("set v [vector new int16 {50 2}]\n", "");
    refuse = 15000; /* a register for each constant */
    PUTS("catch {vector for $v {x y} {$x ^ 1000 ^ 1001 ^ 1002 ^ 1003 ^ 1004 ^ 1005 ^ 1006 ^ 1007 ^ 1008 ^ 1009 ^ 1010 ^ 1011 ^ 1012 ^ 1013 ^ 1014 ^ "
         "1015 ^ 1016 ^ 1017 ^ 1018 ^ 1019 ^ 1020 ^ 1021 ^ 1022 ^ 1023 ^ 1024 ^ 1025 ^ 1026 ^ 1027 ^ 1028 ^ 1029 ^ 1030 ^ 1031 ^ 1032 ^ 1033 ^ 1034 "
         "^ 1035 ^ 1036 ^ 1037 ^ 1038 ^ 1039 ^ 1040 ^ 1041 ^ 1042 ^ 1043 ^ 1044 ^ 1045 ^ 1046 ^ 1047 ^ 1048 ^ 1049 ^ 1050 ^ 1051 ^ 1052 ^ 1053 ^ "
         "1054 ^ 1055 ^ 1056 ^ 1057 ^ 1058 ^ 1059}} e; puts $e\n",
         "no memory for vector for\n");
    PUTS("catch {vector reduce $v {n x y} 1 {$n * 3 % 7 ^ $x ^ 1000 ^ 1001 ^ 1002 ^ 1003 ^ 1004 ^ 1005 ^ 1006 "
         "^ 1007 ^ 1008 ^ 1009 ^ 1010 ^ 1011 ^ 1012 ^ 1013 ^ 1014 ^ 1015 ^ 1016 ^ 1017 ^ 1018 ^ 1019 ^ 1020 ^ "
         "1021 ^ 1022 ^ 1023 ^ 1024 ^ 1025 ^ 1026 ^ 1027 ^ 1028 ^ 1029 ^ 1030 ^ 1031 ^ 1032 ^ 1033 ^ 1034 ^ 10"
         "35 ^ 1036 ^ 1037 ^ 1038 ^ 1039 ^ 1040 ^ 1041 ^ 1042 ^ 1043 ^ 1044 ^ 1045 ^ 1046 ^ 1047 ^ 1048 ^ 1049"
         " ^ 1050 ^ 1051 ^ 1052 ^ 1053 ^ 1054 ^ 1055 ^ 1056 ^ 1057 ^ 1058 ^ 1059}} e; puts $e"
         "\n",
         "no memory for vector reduce\n");
    refuse = 0;
    PUTS("puts [vector size [vector new int16 5000]]\n", "5000\n");
    done();
}

/* ---- Rows --------------------------------------------------------------- */

static void test_rows(void)
{
    /* the elements lie row by row, and the commands go over them in that order */
    ALONE("set v [vector new uint8 {4 3}]\nputs [vector size $v]\nputs [llength [vector get $v]]\nvector fill $v 0 -to 11\nputs [vector get $v]\n"
          "puts [vector get $v 5]\nputs [vector size [vector new uint8 {5 1}]]\nputs [vector size [vector new uint8 {5}]]\n",
          "4 3\n12\n0 1 2 3 4 5 6 7 8 9 10 11\n5\n5 1\n5\n");
    /* a rectangle of it: the same numbers, with gaps between the rows */
    ALONE("set v [vector new uint8 {4 3}]\nset r [vector part $v {1 1} {2 2}]\nputs [vector size $r]\nvector fill $r 7\nputs [vector get $v]\n"
          "vector fill $r 1 -to 4\nputs [vector get $v]\nvector set $r 1 {8 9}\nputs [vector get $v]\nputs \"[vector get $r] [vector get $r 2] "
          "[vector get $r 1 2]\"\nvector fill $r 5 -random 5\nputs [vector get $v]\n",
          "2 2\n0 0 0 0 0 7 7 0 0 7 7 0\n0 0 0 0 0 1 2 0 0 3 4 0\n0 0 0 0 0 1 8 0 0 9 4 0\n1 8 9 4 9 8 9\n0 0 0 0 0 5 5 0 0 5 5 0\n");
    /* a rectangle of a rectangle, and a row and a column of it */
    ALONE("set v [vector new int16 {5 4}]\nvector fill $v 0 -to 19\nset r [vector part $v {1 1} {4 3}]\nputs [vector get [vector part $r {1 1} {2 "
          "2}]]\n"
          "puts [vector get [vector part $r 4 4]]\nputs [vector get [vector part $r {0 2} 3]]\nputs [vector get [vector part $r {3 0} {1 3}]]\n",
          "12 13 17 18\n11 12 13 14\n16 17 18\n9 14 19\n");
    /* rows seen in a vector that has none, and the other way */
    ALONE("set v [vector new uint8 12]\nset r [vector part $v 2 {5 2}]\nputs [vector size $r]\nvector fill [vector part $r {0 1} {5 1}] 3\n"
          "puts [vector get $v]\nputs [vector size [vector part $r 0 10]]\n",
          "5 2\n0 0 0 0 0 0 0 3 3 3 3 3\n10\n");
    /* copies between rectangles, and to a vector without rows, from type to type too */
    ALONE("set v [vector new uint8 {4 3}]\nvector fill $v 0 -to 11\nset a [vector part $v {0 0} {2 2}]\nset b [vector part $v {2 1} {2 2}]\n"
          "vector copy $a $b\nputs [vector get $v]\nset f [vector new int16 4]\nvector copy $b $f\nputs [vector get $f]\nvector fill $f 200\n"
          "vector copy $f $a\nputs [vector get $v]\nset c [vector new rgb888 {4 2}]\nset d [vector new rgb565 {2 2}]\nvector fill $d 0xff0000\n"
          "vector copy $d [vector part $c {1 0} {2 2}]\nputs [vector get $c]\n",
          "0 1 2 3 4 5 0 1 8 9 4 5\n0 1 4 5\n200 200 2 3 200 200 0 1 8 9 4 5\n0 16711680 16711680 0 0 16711680 16711680 0\n");
    /* over itself, down, up, and between a rectangle and a run of the same numbers */
    ALONE("proc fresh {} { set v [vector new uint8 {3 4}]; vector fill $v 0 -to 11; return $v }\n"
          "set v [fresh]\nvector copy [vector part $v {0 0} {2 3}] [vector part $v {1 1} {2 3}]\nputs [vector get $v]\n"
          "set v [fresh]\nvector copy [vector part $v {1 1} {2 3}] [vector part $v {0 0} {2 3}]\nputs [vector get $v]\n"
          "set v [fresh]\nvector copy [vector part $v {0 0} {2 3}] [vector part $v 1 6]\nputs [vector get $v]\n"
          "set v [fresh]\nvector copy [vector part $v 1 6] [vector part $v {0 0} {2 3}]\nputs [vector get $v]\n",
          "0 1 2 3 0 1 6 3 4 9 6 7\n4 5 2 7 8 5 10 11 8 9 10 11\n0 0 1 3 4 6 7 7 8 9 10 11\n1 2 2 3 4 5 5 6 8 9 10 11\n");
    FAILS("vector copy [vector new uint8 {2 3}] [vector new uint8 {3 2}]", "cannot copy {2 3} elements to a vector of {3 2}");
    FAILS("vector copy [vector new uint8 {2 3}] $v", "cannot copy {2 3} elements to a vector of 5");
    FAILS("vector new uint8 {4 3 2}", "bad size \"4 3 2\": must be a count or {width height}");
    FAILS("vector new uint8 {}", "bad size \"\": must be a count or {width height}");
    FAILS("vector new uint8 {4 0}", "bad count 0: must be at least 1");
    FAILS("vector new uint8 {4 x}", "expected integer but got \"x\"");
    FAILS("vector new uint8 {65536 65536}", "no memory for a vector of 4294967296 bytes");
    FAILS("vector part $v {0 0} 2", "bad place \"0 0\": the vector has no rows");
    FAILS("vector part [vector new uint8 {4 3}] {4 0} {1 1}", "bad place {4 0}: must be from {0 0} to {3 2}");
    FAILS("vector part [vector new uint8 {4 3}] {0 -1} {1 1}", "bad place {0 -1}: must be from {0 0} to {3 2}");
    FAILS("vector part [vector new uint8 {4 3}] {0 1 2} 1", "bad place \"0 1 2\": must be an index or {x y}");
    FAILS("vector part [vector new uint8 {4 3}] {2 1} {3 1}", "{3 1} elements from {2 1} on do not fit a vector of {4 3}");
    FAILS("vector part [vector new uint8 {4 3}] {2 1} {2 3}", "{2 3} elements from {2 1} on do not fit a vector of {4 3}");
    FAILS("vector part $v 1 {5 1}", "5 elements from the index 1 on do not fit a vector of 5");
    /* a run that crosses the gap between two rows is no vector */
    FAILS("vector part [vector part [vector new uint8 {4 3}] {0 0} {2 2}] 1 2", "2 elements from the index 1 on do not lie together");
}

/* ---- C ------------------------------------------------------------------ */

static void test_lent(void)
{
    static const uint8_t    fixed[3] = {10, 20, 30};
    static int16_t          mine[4]  = {1, 2, 3, 4};
    static dgx_tcl_vector_t field = DGX_TCL_VECTOR(DGX_TCL_VECTOR_INT16, mine, 4), table = DGX_TCL_VECTOR_CONST(DGX_TCL_VECTOR_UINT8, fixed, 3);
    setup();
    CHECK(dgx_tcl_ref_add(tcl, "&field", &dgx_tcl_vector_vector_type, &field) == DGX_TCL_OK);
    CHECK(dgx_tcl_ref_add(tcl, "&table", &dgx_tcl_vector_vector_type, &table) == DGX_TCL_OK);
    PUTS("vector set &field 1 -7\nputs [vector get &field]\nset p [vector part &field 2 2]\nvector fill $p 8\nputs [vector get &table 1 2]\n",
         "1 -7 3 4\n20 30\n");
    CHECK(mine[0] == 1 && mine[1] == -7 && mine[2] == 8 && mine[3] == 8);
    PUTS("unset p\nputs [vector get &field]\n", "1 -7 8 8\n");
    /* what C put there and no word of Tcl gives */
    static float            odd[2]  = {NAN, INFINITY};
    static dgx_tcl_vector_t strange = DGX_TCL_VECTOR(DGX_TCL_VECTOR_FLOAT, odd, 2);
    CHECK(dgx_tcl_ref_add(tcl, "&odd", &dgx_tcl_vector_vector_type, &strange) == DGX_TCL_OK);
    PUTS("puts [vector get &odd]\nputs [vector get &odd 0]\n", "NaN Inf\nNaN\n");
    /* constants are read and not written, their parts too */
    PUTS("set w [vector new uint8 3]\n"
         "catch {vector set &table 0 1} m; puts $m\ncatch {vector fill &table 1} m; puts $m\ncatch {vector copy $w &table} m; puts $m\n"
         "catch {vector set [vector part &table 0 1] 0 1} m; puts $m\nvector copy &table $w\nputs [vector get $w]\n",
         "the vector is constant\nthe vector is constant\nthe vector is constant\nthe vector is constant\n10 20 30\n");
    /* an array of rows */
    static uint8_t          cells[3][4];
    static dgx_tcl_vector_t grid = DGX_TCL_VECTOR_ROWS(DGX_TCL_VECTOR_UINT8, cells, 4, 3);
    CHECK(dgx_tcl_ref_add(tcl, "&grid", &dgx_tcl_vector_vector_type, &grid) == DGX_TCL_OK);
    PUTS("puts [vector size &grid]\nvector fill [vector part &grid {1 2} {2 1}] 6\n", "4 3\n");
    CHECK(cells[2][1] == 6 && cells[2][2] == 6 && !cells[2][0] && !cells[2][3] && !cells[1][1]);
    PUTS("catch {vector destroy &table} m; puts $m\n", "\"&table\" is the program's and cannot be destroyed\n");
    done();
    CHECK(fixed[0] == 10 && field.holds == 0);
}

/* the reader of the commands of other sets, here called by hand from one of the program */
static dgx_tcl_vector_t *held;

dgx_tcl_status_t tcl_take_take(dgx_tcl_call_t *call, dgx_tcl_value_t word, bool write)
{
    dgx_tcl_vector_t *v;
    if (!dgx_tcl_vector_of(call, word, DGX_TCL_VECTOR_INT16, write, &v)) return DGX_TCL_ERROR;
    dgx_tcl_vector_hold(v);
    held = v;
    return dgx_tcl_return_int(call, ((int16_t *)v->data)[0]);
}

/* vector for with count codes made at random, most of them of instructions that are there: each runs or is refused; the number that ran */
dgx_tcl_status_t tcl_take_spoil(dgx_tcl_call_t *call, dgx_tcl_value_t word, dgx_tcl_value_t given, int32_t count)
{
    static uint32_t   seed = 1;
    dgx_tcl_vector_t *v;
    int32_t           ran = 0;
    void             *o;
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_vector_vector_type, &o) != DGX_TCL_OK) return DGX_TCL_ERROR;
    v = o;
#define RANDOM(n) ((seed = seed * 1664525u + 1013904223u) >> 16) % (n)
    for (int32_t i = 0; i < count; i++) {
        /* no padding behind the code: a read past its end is seen */
        const uint32_t room = 2 + RANDOM(60);
        uint8_t        code[64];
        uint32_t       n = 2;
        code[0]          = DGXT_FOR_CODE;
        code[1]          = (uint8_t)(RANDOM(20) ? 1 + RANDOM(2) : RANDOM(256));
        while (n < room) {
            const uint32_t op = RANDOM(40) ? RANDOM(DGXT_FOR_OPS + 1) : RANDOM(256);
            code[n++]         = (uint8_t)op;
            for (uint32_t k = op == DGXT_FOR_INT || op == DGXT_FOR_FLOAT                             ? 4
                            : op == DGXT_FOR_ELEM || op == DGXT_FOR_ELEM_ELSE || op == DGXT_FOR_CALL ? 2
                            : op < DGXT_FOR_THEN                                                     ? 1
                                                                                                     : 0;
                 k && n < room; k--)
                code[n++] = (uint8_t)(RANDOM(20) ? RANDOM(op == DGXT_FOR_CALL && k == 2 ? DGXT_FN_COUNT
                                                          : op == DGXT_FOR_BINARY       ? 26
                                                                                        : 5)
                                                 : RANDOM(256));
        }
        char *exact = malloc(n);
        memcpy(exact, code, n);
        ran += dgx_tcl_vector_for(call, v, given, dgxt_value_ctext(exact, n)) == DGX_TCL_OK;
        free(exact);
    }
    return dgx_tcl_return_int(call, ran);
}

static void test_c(void)
{
    static const int16_t    fixed[2] = {5, 6};
    static dgx_tcl_vector_t table    = DGX_TCL_VECTOR_CONST(DGX_TCL_VECTOR_INT16, fixed, 2);
    setup();
    CHECK(dgx_tcl_add_commands(tcl, &tcl_take_commands, NULL) == DGX_TCL_OK &&
          dgx_tcl_ref_add(tcl, "&table", &dgx_tcl_vector_vector_type, &table) == DGX_TCL_OK);
    PUTS("set v [vector new int16 5000]\nvector set $v 0 {42 43}\nputs [take $v 1]\nvector destroy $v\n", "42\n");
    /* destroyed by the script, and still held in C */
    CHECK(held && held->count == 5000 && ((int16_t *)held->data)[1] == 43);
    dgx_tcl_vector_release(held);
    PUTS("set v [vector new uint8 {70 3}]\nset f [vector new float 90]\nset n [vector new int16 {70 3}]\n"
         "set ran [spoil $n [list $v 3 -2.5 $f $n] 300000]\nputs [expr {$ran > 1000}]\n",
         "1\n");
    PUTS("puts [take &table 0]\ncatch {take &table 1} m; puts $m\ncatch {take [vector new uint8 3] 0} m; puts $m\ncatch {take x 0} m; puts $m\n",
         "5\nthe vector is constant\nexpected a vector of int16 but got one of uint8\nexpected reference to vector but got \"x\"\n");
    /* C takes the elements one after another: rows that touch, and no others */
    dgx_tcl_vector_release(held);
    PUTS("set r [vector new int16 {4 3}]\nvector set $r 4 9\nputs [take [vector part $r {0 1} {4 2}] 1]\n", "9\n");
    CHECK(held->count == 8 && held->width == 4 && held->height == 2 && held->stride == 4);
    dgx_tcl_vector_release(held);
    PUTS("catch {take [vector part $r {0 0} {2 2}] 0} m; puts $m\nputs [take [vector part $r {0 1} {2 1}] 0]\n",
         "the rows of the vector do not lie together\n9\n");
    dgx_tcl_vector_release(held);
    done();
}

/* $v(index), set v(index) and incr v(index), v a vector: with one index, with {x y} as x,y, and with ?? past the edge */
static void test_elements(void)
{
    /* cells of 4 by 3, each 10 y + x */
#define CELLS "set c [vector new uint8 {4 3}]\nvector set $c 0 {0 1 2 3 10 11 12 13 20 21 22 23}\n"
    ALONE(CELLS "set x 2\nset y 1\nputs \"$c($x,$y) $c($x-1,$y) $c($x+1,$y+1) $c(3,2) $c($x,0) $c(6) $c($x) $c($x+4)\"\n", "12 11 23 23 2 12 2 12\n");
    /* in a procedure, by a local, by a global one, by one linked, and by upvar */
    ALONE(CELLS
          "proc at {v x y} {global c; upvar 1 c u; return \"$v($x,$y) $c($x,$y) $u($x,$y) $::c($x,$y) [expr {$v($x,$y) * 2}]\"}\nputs [at $c 1 2]\n",
          "21 21 21 21 42\n");
    /* the offset may be a variable, an index an expression, another element or a command */
    ALONE(CELLS "set x 1\nset d 2\nset i [vector new int16 3]\nvector set $i 0 {5 6 7}\n"
                "puts \"$c($x+$d,$x) $c($d-$x,$x) $c($($x*2),$d) $c($i($x)) $c([expr {$x + 2}],0) $c($x, $d)\"\n",
          "13 11 22 12 3 21\n");
    /* written: the value is the element as it is kept, and the vector is changed for all who hold it */
    ALONE(CELLS
          "proc put {v x y n} {set v($x,$y) $n}\nputs [put $c 1 1 300]\nputs [put $c 0 0 7]\nset c(3,2) 9\nset x 2\nset c($x-1,$x) 8\nset c(4) 6\n"
          "puts [vector get $c]\n",
          "44\n7\n7 1 2 3 6 44 12 13 20 8 22 9\n");
    ALONE(CELLS "set x 1\nincr c($x,$x)\nputs [incr c($x,$x) 5]\nputs [incr c(0) -1]\nputs \"$c(1,1) $c(0)\"\n", "17\n255\n17 255\n");
    ALONE("set f [vector new float 2]\nset f(1) 1.5\nset k 0\nputs [set f($k) 2]\nputs $f(1)\n", "2.0\n1.5\n");
    ALONE("set p [vector new rgb565 2]\nputs [set p(1) 0xff8000]\nputs [format %06x $p(1)]\n", "16744960\nff8200\n");
    /* the name of a variable known only when it runs */
    ALONE(CELLS
          "set n c(1,2)\nputs [set $n]\nset $n 5\nputs $c(1,2)\nputs [info exists c(1,2)][info exists c(4,2)][info exists c(-1)][info exists c(a)]\n",
          "21\n5\n1000\n");
    ALONE(CELLS "proc p {} {uplevel 1 {set x 2; puts \"$c($x,1) $c(1,1) [expr {$c($x,5) ?? 77}]\"; set c($x,1) 3}}\np\nputs $c(2,1)\n",
          "12 11 77\n3\n");
    /* a part of wider rows */
    ALONE(CELLS "set r [vector part $c {1 1} {2 2}]\nset r(1,1) 99\nputs \"$r(0,0) $r(1,0) $r(0,1) $r(3) $c(2,2)\"\n", "11 12 21 99 99\n");
    /* past the edge */
#define REFUSED(command, expected) ALONE(CELLS "set x 3\nset y 1\ncatch {" command "} m\nputs $m\n", expected "\n")
    REFUSED("set c($x+1,$y)", "can't read \"c(4,1)\": outside the vector of {4 3}");
    REFUSED("expr {$c($x+1,$y)}", "can't read \"c(4,1)\": outside the vector of {4 3}");
    REFUSED("expr {$c($x,-1)}", "can't read \"c(3,-1)\": outside the vector of {4 3}");
    REFUSED("set c(12) 1", "can't set \"c(12)\": outside the vector of {4 3}");
    REFUSED("incr c($x,$x)", "can't read \"c(3,3)\": outside the vector of {4 3}");
    REFUSED("set c(a) 1", "can't set \"c(a)\": bad index: must be integer?[+-]integer?, or two of them with a comma between");
    REFUSED("set x a; expr {$c($x)}", "can't read \"c(a)\": bad index: must be integer?[+-]integer?, or two of them with a comma between");
    REFUSED("set x a; expr {$c($x,1)}", "expected integer but got \"a\"");
    REFUSED("set c($x,$y) a", "expected integer but got \"a\"");
    REFUSED("set c($x,$y) 0.5", "expected integer but got \"0.5\"");
    REFUSED("append c($x,$y) a", "can't set \"c(3,1)\": an element of a vector is a number");
    REFUSED("unset c($x,$y)", "can't unset \"c(3,1)\": an element of a vector stays");
    ALONE(CELLS "vector destroy $c\ncatch {expr {$c(1,1)}} m\nputs [string range $m 0 21]\nputs [info exists c(1,1)]\n",
          "can not find vector na\n0\n");
    FAILS("expr {$v(1,1)}", "can't read \"v(1,1)\": the vector has no rows");
    /* a value past the edge given */
    ALONE(CELLS "set x 3\nset y 1\nputs [expr {$c($x+1,$y) ?? 255}]$($c($x,$y) ?? 255)$($c(-1) ?? $x + 1)$(-$c($x,9) ?? 4)$(1 + $c(9,9) ?? -1)\n",
          "255134-40\n");
    ALONE(CELLS "proc p {v x} {expr {($v($x) ?? 0) + ($v($x-20) ?? 1) + ($v(5) ?? 100)}}\nputs [p $c 6]\n", "24\n");
    REFUSED("expr {$nothing(1) ?? 2}", "can't read \"nothing(1)\": no such variable");
    /* a structure and a dictionary by names as before, commas and signs in them too */
    ALONE("struct s {{a 1} {3,4 5} {x-1 6} {{1, 2} 7}}\nset v [s]\nset i 3\nset j 4\nset x x\nset k 1\n"
          "puts \"$v(a) $v($i,$j) $v(3,4) $v($x-1) $v($x-$k) $v($k, 2)\"\nset v($i,$j) 8\nincr v(3,4)\nputs \"$v(3,4) $v($i,4)\"\n"
          "catch {set v($i,5)} m; puts $m\nputs [expr {$v($i,$j) ?? 1}]\n",
          "1 5 5 6 6 7\n9 9\ncan't read \"v(3,5)\": no such field in struct\n9\n");
    /* a parameter whose field is written that way is told by info level as it was given */
    ALONE("struct s {{1,1 5}}\nproc p {v i} {set v($i,$i) 6; return \"[info level 0] $v(1,1)\"}\nputs [p [s] 1]\n", "p {1,1 5} 1 6\n");
}

/* the message of the compiler about a command, v and the others variables no one made */
static const char *refused(const char *command)
{
    static dgxt_compile_error_t err;
    const dgxt_compile_opts_t   opts   = {.cmds = &cmds};
    dgxt_source_t               src    = {"a.tcl", command, (uint32_t)strlen(command)};
    uint8_t                    *module = NULL;
    size_t                      size   = 0;
    err.text[0]                        = 0;
    if (dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err)) dgxt_free(&cmem, module, size);
    return err.text;
}

/* vector for: an expression of every element of a vector */
/* an element by an index in a local, which the executor reads in one step: every type, a variable of another level, a part, and what does not fit */
static void test_joined(void)
{
    ALONE("proc go {} {\n  global g\n  set y 1\n"
          "  foreach type {int8 uint8 int16 int32 float rgb565 rgb888} {\n    set v [vector new $type {2 2}]\n    set g $v\n"
          "    vector set $v 0 {1 200 3 0x808080}\n    set r {}\n    for {set i 0} {$i < 4} {incr i} { lappend r $v($i) $g($i) }\n"
          "    for {set i 0} {$i < 2} {incr i} { lappend r $v($i,$y) $g($i,$y) }\n    puts $r\n  }\n}\ngo\n",
          "1 1 -56 -56 3 3 -128 -128 3 3 -128 -128\n1 1 200 200 3 3 128 128 3 3 128 128\n1 1 200 200 3 3 -32640 -32640 3 3 -32640 -32640\n"
          "1 1 200 200 3 3 8421504 8421504 3 3 8421504 8421504\n1.0 1.0 200.0 200.0 3.0 3.0 8421504.0 8421504.0 3.0 3.0 8421504.0 8421504.0\n"
          "0 0 206 206 0 0 8684164 8684164 0 0 8684164 8684164\n1 1 200 200 3 3 8421504 8421504 3 3 8421504 8421504\n");
    ALONE("proc go {} {\n  set v [vector new uint8 {4 2}]\n  vector fill $v 0 -to 7\n  set p [vector part $v {1 0} {2 2}]\n  set k 2\n  set j 1\n"
          "  puts \"$p($k) $p($j) $p($j,$j)\"\n  set line [vector part $v 1 3]\n  puts $line($k)\n"
          "  foreach i {8 -1 1.5 x {} { 3} 1+1} {\n    catch {set a $v($i)} a\n    catch {set b $v($i,$j)} b\n    puts \"$a; $b\"\n  }\n"
          "  catch {set a $line($k,$j)} a\n  puts $a\n  vector destroy $v\n  catch {set a $v($k)} a\n  puts [string range $a 0 14]\n  set v 5\n"
          "  catch {set a $v($k)} a\n  puts $a\n  unset v\n  catch {set a $v($k,$j)} a\n  puts $a\n}\ngo\n",
          "5 2 6\n"
          "3\n"
          "can't read \"v(8)\": outside the vector of {4 2}; can't read \"v(8,1)\": outside the vector of {4 2}\n"
          "can't read \"v(-1)\": outside the vector of {4 2}; can't read \"v(-1,1)\": outside the vector of {4 2}\n"
          "can't read \"v(1.5)\": bad index: must be integer?[+-]integer?, or two of them with a comma between; expected integer but got \"1.5\"\n"
          "can't read \"v(x)\": bad index: must be integer?[+-]integer?, or two of them with a comma between; expected integer but got \"x\"\n"
          "can't read \"v()\": bad index: must be integer?[+-]integer?, or two of them with a comma between; expected integer but got \"\"\n"
          "3; 7\n"
          "2; expected integer but got \"1+1\"\n"
          "can't read \"line(2,1)\": the vector has no rows\n"
          "can not find ve\n"
          "can't read \"v(2)\": list index out of range\n"
          "can't read \"v(2,1)\": no such variable\n");
    /* written: the value a number that is an integer, a float, a text */
    ALONE("proc go {} {\n  set v [vector new uint8 3]\n  set f [vector new float 3]\n  set i 1\n  foreach x {7 300 -1 2.5 0x10 a} {\n"
          "    catch {set v($i) $x} m\n    catch {set f($i) $x} n\n    puts \"$v($i) $f($i) $m $n\"\n  }\n  set v(2) 9\n  puts [vector get "
          "$v]\n}\ngo\n",
          "7 7.0 7 7.0\n"
          "44 300.0 44 300.0\n"
          "255 -1.0 255 -1.0\n"
          "255 2.5 expected integer but got \"2.5\" 2.5\n"
          "16 16.0 16 16.0\n"
          "16 16.0 expected integer but got \"a\" expected floating-point number but got \"a\"\n"
          "0 16 9\n");
}

/* every way of the executor to an element beside the same by a list, in a procedure and with global variables */
/* a value kept in C, which another interpreter is given */
static dgx_tcl_value_t passed;

dgx_tcl_status_t tcl_take_pass(dgx_tcl_call_t *call, dgx_tcl_value_t word)
{
    dgx_tcl_value_release(call->tcl, &passed);
    passed = dgx_tcl_value_keep(call->tcl, word);
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcl_take_passed(dgx_tcl_call_t *call)
{
    return dgx_tcl_return_value(call, passed);
}

/*
 * A variable is marked at the first element read in it: what the marks may not change. The variable takes another vector
 * and other values, the vector is destroyed, and the name of a vector leads in each interpreter to its own.
 */
static void test_marked(void)
{
    ALONE("proc f {} {\n"
          "    set a [vector new uint8 3]; set b [vector new float 3]; vector set $a 0 {1 2 3}; vector set $b 0 {0.5 1.5 2.5}\n"
          "    set v $a; set r {}\n"
          "    for {set i 0} {$i < 3} {incr i} { lappend r $v($i); set v $b; lappend r $v($i); set v $a }\n"
          "    set c $v; lappend r $c(1) $v(1); set v {7 8 9}; lappend r $v(1); set v x; lappend r [catch {set v(1)} m]\n"
          "    set l [list $c $b]; foreach w $l { set i 2; lappend r $w($i) }\n"
          "    return $r\n"
          "}\nputs [f]\n",
          "1 0.5 2 1.5 3 2.5 2 2 8 1 3 2.5\n");
    /* destroyed within a loop, by the procedure and by one it calls: the errors are those of a variable never read before */
    ALONE("proc gone {v} { vector destroy $v }\n"
          "proc f {how} {\n"
          "    set v [vector new uint8 9]; set s 0\n"
          "    for {set i 0} {$i < 9} {incr i} { if {$i == 4} { if {$how} { gone $v } else { vector destroy $v } }; incr s $v($i); incr v($i) }\n"
          "}\n"
          "proc g {} { set v [vector new uint8 9]; set w $v; vector destroy $w; set i 4; incr s $v($i) }\n"
          "foreach p {0 1 2} { puts [catch { if {$p < 2} { f $p } else { g } } m]; puts [string match {can not find vector named \"&vector.0x*\"} "
          "$m] }\n",
          "1\n1\n1\n1\n1\n1\n");
    /* one variable by two names, and a global one */
    ALONE(
        "set g [vector new int32 4]\n"
        "proc add {name} { upvar 1 $name v; for {set i 0} {$i < 4} {incr i} { incr v($i) $i; set v($i) [expr {$v($i) * 2}] } }\n"
        "proc f {} { global g; set l $g; add g; add l; set i 3; set r \"$g($i) $l($i)\"; set g [vector new int32 4]; append r \" $g($i) $l($i)\" }\n"
        "puts [f]\nputs [vector get $g]\n",
        "18 18 0 18\n0 0 0 0\n");

    /* a vector read as a list, of one element, stays a vector in its variable */
    ALONE("set g [vector new int32 4]\n"
          "proc f {} {\n"
          "    global g; set v [vector new int32 4]; set i 2; set v($i) 7; set g($i) 8; set r {}\n"
          "    lappend r [llength $v] [llength $g] $v($i) $g($i)\n"
          "    foreach e $v { set same [string equal $e $v] }; lappend r $same $v($i)\n"
          "    lindex $v 0; lrange $g 0 end; list {*}$v; lassign $v w; lappend r $v($i) $g($i) $w($i) [expr {$v in $v}]\n"
          "    incr v($i); lappend r $v($i) [vector size $v]\n"
          "}\nputs [f]\nputs [llength $g]\nputs [vector get $g]\n",
          "1 1 7 8 1 7 7 8 7 1 8 4\n1\n0 0 8 0\n");

    /* a value of one interpreter in another one is its text there, which names the vector that one has */
    setup();
    CHECK(dgx_tcl_add_commands(tcl, &tcl_take_commands, NULL) == DGX_TCL_OK);
    PUTS("proc f {} { set v [vector new &same uint8 3]; vector set $v 0 {1 2 3}; set i 0; pass $v; puts $v($i); pass $v }\nf\n", "1\n");
    tcl = tcls + 1;
    setup();
    CHECK(dgx_tcl_add_commands(tcl, &tcl_take_commands, NULL) == DGX_TCL_OK);
    PUTS("vector set [vector new &same uint8 3] 0 {4 5 6}\n"
         "proc f {} { set v [passed]; set i 1; set r $v($i); incr v($i); lappend r $v($i) }\nputs [f]\n",
         "5 6\n");
    dgx_tcl_deinit(tcl);
    tcl = tcls;
    PUTS("puts [vector get &same]\n", "1 2 3\n");
    dgx_tcl_value_release(tcl, &passed);
    done();
}

static void test_ways(void)
{
    static const char tools[] = "proc at {v n} { lindex [vector get $v] $n }\n"
                                "proc same {what got want} {\n    global bad\n"
                                "    if {$got ne $want && [incr bad] < 6} { puts \"$what: $got, not $want\" }\n}\n"
                                "set bad 0\nset runs 0\n";
    static char       body[16384], script[sizeof body + 1024];
    FILE             *f = fopen("vector_ways.tcl", "r");
    CHECK(f);
    if (!f) return;
    body[fread(body, 1, sizeof body - 1, f)] = 0;
    CHECK(feof(f));
    fclose(f);
    snprintf(script, sizeof script, "%sproc go {} {\nglobal bad runs\n%s}\ngo\nputs \"$runs $bad\"\n", tools, body);
    ALONE(script, "329 0\n");
    snprintf(script, sizeof script, "%s%sputs \"$runs $bad\"\n", tools, body);
    ALONE(script, "329 0\n");
}

static void test_for(void)
{
#define FIELD "set c [vector new uint8 {5 4}]\nvector set $c 0 {9 8 7 6 5 0 40 80 120 160 200 3 2 1 0 255 254 33 34 35}\n"
    ALONE(FIELD "set t [vector new int16 {3 2}]\nvector for $t {x y} {$x + 10 * $y}\nputs [vector get $t]\n"
                "vector for $t {x y} {$c($x,$y)}\nputs [vector get $t]\nvector for $t {x y} {7}\nputs [vector get $t]\n"
                "vector for $t i {$i * $i}\nputs [vector get $t]\n",
          "0 1 2 10 11 12\n9 8 7 0 40 80\n7 7 7 7 7 7\n0 1 4 9 16 25\n");
    /* the fire: neighbors past the edge are 0, or what ?? says */
    ALONE(
        FIELD
        "set n [vector new uint8 {5 4}]\nset cool 2\n"
        "vector for $n {x y} {max(($c($x-1,$y) + $c($x+1,$y) + $c($x,$y) + $c($x,$y+1)) / 4 - $cool, 0)}\nputs [vector get $n]\n"
        "vector for $n {x y} {$c($x-1,$y) ?? 255}\nputs [vector get $n 0 10]\nvector for $n {x y} {$c($x,$y-3) ?? $x}\nputs [vector get $n 10 10]\n",
        "2 14 23 32 40 58 28 58 88 68 112 112 7 7 7 125 133 78 23 15\n255 9 8 7 6 255 0 40 80 120\n0 1 2 3 4 9 8 7 6 5\n");
    /* the values outside the expression are read once, before it; a table; an index of any expression; rows and columns changed */
    ALONE(FIELD "set p [vector new rgb565 256]\nvector fill $p 0 -to 0xffffff\nset s [vector new rgb565 {5 4}]\nvector for $s {x y} {$p($c($x,$y))}\n"
                "set k {}\nfor {set i 0} {$i < 20} {incr i} {lappend k [expr {$p($c($i)) == $s($i)}]}\nputs $k\n"
                "set t [vector new int32 {4 5}]\nvector for $t {x y} {$c($y,$x)}\nputs [vector get $t]\n"
                "vector for $t {x y} {$c($($x * 2),$($y - 1)) ?? -1}\nputs [vector get $t]\n",
          "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n9 0 200 255 8 40 3 254 7 80 2 33 6 120 1 34 5 160 0 35\n"
          "-1 -1 -1 -1 9 7 5 -1 0 80 160 -1 200 2 0 -1 255 33 35 -1\n");
    /* the types: a float anywhere makes a float, which loses its fraction in a vector of whole numbers */
    ALONE(
        "set f [vector new float 4]\nset i [vector new int8 4]\nvector for $f k {$k / 2.0 - 1}\nputs [vector get $f]\nvector for $i k {$f($k) * 3}\n"
        "puts [vector get $i]\nvector for $f k {$k / 2}\nputs [vector get $f]\nvector for $f k {$f($k) + $k}\nputs [vector get $f]\n"
        "vector for $i k {$k * 100}\nputs [vector get $i]\n",
        "-1.0 -0.5 0.0 0.5\n-3 -1 0 1\n0.0 0.0 1.0 1.0\n0.0 1.0 3.0 4.0\n0 100 -56 44\n");
    /* the same expression by elements gives the same: all operators and functions, on rows longer than a portion */
    ALONE("proc same {type size expr} {\n    global a b f n g row p16 p24\n    set t [vector new $type $size]\n    set u [vector new $type $size]\n"
          "    set n 3\n    set g 0.75\n    set w [lindex $size 0]\n    set h [lindex $size 1]\n"
          "    switch -- $expr {\n"
#define SAME(e)                                                                                       \
    "        {" e "} {\n            vector for $t {x y} {" e "}\n"                                    \
    "            for {set y 0} {$y < $h} {incr y} {for {set x 0} {$x < $w} {incr x} {set z [expr {" e \
    "}]; if {$type eq {int32}} {set z [expr {int($z)}]}; set u($x,$y) $z}}\n        }\n"
    /* clang-format off */
#define EACH_SAME(M) \
    M("$x * $y - $n") \
    M("$a($x,$y) / $n + $a($x,$y) % $n") \
    M("$a($x,$y) / 8 - $a($x,$y) % 8") \
    M("($a($x,$y) - 100) / ($x - 250)") \
    M("$a($x,$y) % ($y + 1) + $b($x,$y) % ($n - 10)") \
    M("$x ? $a($x,$y) / $x : -1") \
    M("$x && $a($x,$y) / $x > 1") \
    M("!$x || $a($x,$y) % $x == 0") \
    M("$x > 70 ? ($y > 1 ? 5 : 6 / ($y - 2)) : $x < 3 ? 7 / ($x - 4) : 8") \
    M("($b($x,$y) << 2) ^ ($b($x,$y) >> 1) | $x & ~$y") \
    M("($b($x,$y) >>> $y) + ($b($x,$y) <<< $n)") \
    M("($x < $y) + 2 * ($x > $y) + 4 * ($x <= $n) + 8 * ($n >= $x) + 16 * ($x == $y) + 32 * ($x != $n)") \
    M("min($x, $a($x,$y), 50) + max($y, $b($x,$y)) - abs($b($x,$y))") \
    M("-$b($x,$y) + +$x - !$y") \
    M("$a($x-1,$y) ?? 9") \
    M("($a($x+1,$y-1) ?? -5) + ($a($x-2,$y+1) ?? $x)") \
    M("$b($a($x,$y),1) ?? -7") \
    M("$n * 2 + $g") \
    M("$f($x,$y) * $g + $x") \
    M("$f($x,$y) / 3 - $f($x,$y) * 2") \
    M("($f($x,$y) < 0) + 2 * ($f($x,$y) >= $g) + 4 * ($f($x,$y) == 0) + 8 * ($f($x,$y) != $x)") \
    M("$f($x,$y) > 0 ? $x : $f($x,$y)") \
    M("round($f($x,$y) * 5) + int($f($x,$y) * 7)") \
    M("floor($f($x,$y)) + ceil($f($x,$y) * 2)") \
    M("sqrt(abs($f($x,$y))) + sin($x) * cos($y) + atan2($y, $x + 1)") \
    M("min($f($x,$y), $x, 1.5) + max($f($x,$y), $g)") \
    M("double($x) / ($y + 1)") \
    M("hypot($x, $y) + pow($g, $y) + fmod($x, 7)") \
    M("bool($f($x,$y)) + bits($a($x,$y))") \
    M("smoothstep($x / 180.0)") \
    M("exp(-$y) + log($x + 1)") \
    M("$x ** 2 - $y ** $n") \
    M("$f($x-3,$y) ?? $g") \
    M("($x & 1) && $f($x,$y) || $y > 1") \
    M("tan($g * $y) + asin($g) + acos($g) + atan($x) + log10($x + 1)") \
    M("($b($x,$y) << 3) - ($x << $n) + $b($x,$y) * 16 - 32 * $x") \
    M("($b($x,$y) >> 3) | 5 | $x << 20") \
    M("($x << 16 | $y * 25 << 8 | 128) + (6 | $b($x,$y))") \
    /* an element that is the same for a whole row */ \
    M("$row($y) + $x") \
    M("$a($x,$y) - $row($y)") \
    M("$f(7,$y) * $g + ($f($y,9) ?? $g) + $f(5)") \
    M("($f($x,$y) + $f(1,$y)) * $f(2,$y) - ($f($n,$y-1) ?? $x)") \
    M("$row($y) ? $row($y+1) ?? $x : $b($y,$y)") \
    M("$p16($y) - $p24($($y + 4)) + $a(3)") \
    M("($row($row($y)) ?? 1) + ($row($($y * $n)) ?? 2) + ($row($a($x,$y)) ?? 3)")
          /* clang-format on */
          EACH_SAME(SAME) "        default {return \"no $expr\"}\n    }\n    foreach p [vector get $t] q [vector get $u] {if {abs($p - $q) > 1e-6 * "
                          "abs($p)} {return \"$expr: $p not $q\"}}\n"
                          "    return {}\n}\n"
                          "set a [vector new uint8 {200 4}]\nset b [vector new int32 {200 4}]\nset f [vector new float {200 4}]\n"
                          "vector fill $a 0 -random 255\nvector fill $b -1000 -random 1000\nvector for $f {x y} {($x - 90) / 16.0 + $y}\n"
                          "set row [vector new int32 4]\nvector set $row 0 {3 0 -100000 70000}\nset p16 [vector new rgb565 4]\n"
                          "vector fill $p16 0x102030 -to 0xf0e0d0\nset p24 [vector new rgb888 8]\nvector fill $p24 0x102030 -to 0xf0e0d0\n"
#define RUN_SAME(e) "foreach t {int32 float} {foreach s {{200 4} {1 1} {65 3}} {set r [same $t $s {" e "}]; if {$r ne {}} {puts $r; break}}}\n"
          EACH_SAME(RUN_SAME) "puts done\n",
          "done\n");
    /* small numbers, whose steps may go by lanes of 16 bits: at the ends of what fits there and past them, into every type */
    ALONE(
        "proc same {type size expr} {\n    global a c s m u16 u4 u1 r8 r16\n    set t [vector new $type $size]\n    set u [vector new $type $size]\n"
        "    set n 3\n    set w [lindex $size 0]\n    set h [lindex $size 1]\n"
        "    switch -- $expr {\n"
#define SAME_SMALL(e)                                              \
    "        {" e "} {\n            vector for $t {x y} {" e "}\n" \
    "            for {set y 0} {$y < $h} {incr y} {for {set x 0} {$x < $w} {incr x} {set u($x,$y) [expr {" e "}]}}\n        }\n"
    /* clang-format off */
#define EACH_SMALL(M) \
    M("max((($a($x-1,$y+1) ?? 0) + ($a($x,$y+1) ?? 0) + ($a($x+1,$y+1) ?? 0) + ($a($x,$y+2) ?? 0)) / 4 - 2, 0)") \
    M("$c($x,$y) + $a($x,$y)") \
    M("$c($x,$y) - $a($x,$y) * 128") \
    M("$c($x,$y) - $a($x,$y) * 129") \
    M("$s($x,$y) + $c($x,$y)") \
    M("$s($x,$y) - $s($x+1,$y)") \
    M("$a($x,$y) * 200 >> 8") \
    M("$a($x,$y) * $a($x+1,$y) >> 8") \
    M("$a($x,$y) * $a($x,$y) >> 1") \
    M("$c($x,$y) * $a($x,$y) >> 7") \
    M("$s($x,$y) * 181 >> 15") \
    M("$s($x,$y) * $s($x,$y) >> 15") \
    M("$s($x,$y) * $s($x,$y) >> 16") \
    M("$s($x,$y) * $c($x,$y)") \
    M("$c($x,$y) * $c($x,$y)") \
    M("($a($x,$y) * 77 + $a($x+1,$y) * 150 + $a($x+2,$y) * 29) >> 8") \
    M("($a($x,$y) * 100 + $c($x,$y) * 155) >> 8") \
    M("$a($x,$y) / 3") \
    M("$a($x,$y) * 100 / 255") \
    M("($a($x,$y) + $a($x+1,$y) + $a($x+2,$y)) / 3") \
    M("$c($x,$y) / 3 + $s($x,$y) / 7") \
    M("$c($x,$y) / 4 + $s($x,$y) / 256") \
    M("$a($x,$y) % 10 + $c($x,$y) % 8 - $s($x,$y) % 10") \
    M("abs($c($x,$y)) + abs($s($x,$y))") \
    M("-$s($x,$y)") \
    M("-$c($x,$y) - 1") \
    M("~$s($x,$y)") \
    M("!$m($x,$y) + !!$c($x,$y)") \
    M("($s($x,$y) >> 3) + ($c($x,$y) << 7)") \
    M("($s($x,$y) << 1) + ($a($x,$y) << 8)") \
    M("($s($x,$y) >>> 4) + ($a($x,$y) >>> 4)") \
    M("($s($x,$y) & 0xf0) | ($a($x,$y) ^ 0x55)") \
    M("($s($x,$y) & 0x1ffff) ^ ($c($x,$y) | 0x10000)") \
    M("$m($x,$y) > 0 ? $a($x,$y) : $c($x,$y)") \
    M("$m($x,$y) ? $s($x,$y) : 40000") \
    M("$m($x,$y) == $c($x,$y) || $a($x,$y) >= 200") \
    M("$m($x,$y) < 0 && $a($x,$y) != 7") \
    M("$a($x,$y) == 3 && !($m($x,$y-1) ?? 1) || $a($x,$y) == 2") \
    M("max($s($x,$y), $a($x,$y)) - min($c($x,$y), $m($x,$y), 5)") \
    M("min($s($x,$y), 32767) + max($c($x,$y), -32768)") \
    M("max(min($s($x,$y) + $c($x,$y), 32767), -32768)") \
    M("($c($x-70,$y) ?? 9) + ($a($x+130,$y) ?? $x)") \
    M("($s($x-3,$y-1) ?? $c($x,$y)) + ($s($x+5,$y+1) ?? 40000)") \
    M("($a($x-1,$y) ?? -300) + ($m($x,$y+3) ?? $y)") \
    M("$x + $y * 5 - 130") \
    M("$a($x,$y) + $x * 300") \
    M("($a($x,$y) >> 3 << 11) | ($a($x+1,$y) >> 2 << 5) | ($a($x+2,$y) >> 3)") \
    M("$n * $c($x,$y) + $n") \
    M("$c($m($x,$y),$y) ?? $a($x,$y)") \
    M("$u16($x,$y) - $s($x,$y)") \
    M("$u16($x,$y) >> 8 | ($u16($x,$y) & 255) << 8") \
    M("$u4($x,$y) * 16 + ($u4($x+1,$y) ?? 7)") \
    M("$u1($x,$y) ? $a($x,$y) : $u4($x,$y)") \
    M("($u1($x-1,$y) ?? 0) + ($u1($x+1,$y) ?? 0) + ($u1($x,$y-1) ?? 0) + ($u1($x,$y+1) ?? 0) == 3 || $u1($x,$y)") \
    /* an element that is the same for a whole row */ \
    M("$c($x,$y) + $r8($y)") \
    M("$r8($y) + $c($x,$y)") \
    M("$r8($y) * $a($x,$y) >> 8") \
    M("$s(1,$y) - $a($x,$y)") \
    M("($r8($y+2) ?? 9) - ($r8($y-1) ?? $x) + $c($x,$y)") \
    M("($r8($y+2) ?? $s($x,$y)) - ($r8($y-1) ?? -40000)") \
    M("($r8($y+3) ?? 0) + ($r8($y-4) ?? 1) + $a($x,$y) + 1") \
    M("$r8($y) + $r8($y) * ($r8($y+1) ?? 3) + $r8(2)") \
    M("$r16($y) - ($r16($y+1) ?? $x)") \
    M("$a($y,2) + $a($y,$y) - $a(0,0) + ($c($y,$x) ?? 5)") \
    M("$u4(2,$y) + $u1($y,1) * 40 + $u4($y) * $u1(204)") \
    M("$c(204) + $c($y) - $u16(3,$y) + $u16(5)") \
    M("$m($x,$y) > 0 ? $r8($y) : $r16($y)") \
    M("$r8($($r8($y) & 3)) + $r8($($x & 3)) - $x")
        /* clang-format on */
        EACH_SMALL(SAME_SMALL) "        default {return \"no $expr\"}\n    }\n    foreach p [vector get $t] q [vector get $u] {if {$p != $q} "
                               "{return \"$type $size $expr: $p not $q\"}}\n    return {}\n}\n"
                               "set a [vector new uint8 {203 6}]\nset c [vector part [vector new int8 {205 7}] {1 1} {203 6}]\n"
                               "set s [vector new int16 {203 6}]\nset m [vector new int16 {203 6}]\nset u16 [vector new uint16 {203 6}]\n"
                               "set u4 [vector part [vector new uint4 {205 7}] {1 1} {203 6}]\nset u1 [vector part [vector new uint1 {205 7}] {1 "
                               "1} {203 6}]\n"
                               "vector fill $u16 0 -random 65535\nvector fill $u4 0 -random 15\nvector fill $u1 0 -random 1\n"
                               "vector fill $a 0 -random 255\nvector fill $c -128 -random 127\nvector fill $s -32768 -random 32767\n"
                               "vector fill $m -3 -random 3\nset a(1,0) 255\nset a(2,0) 255\nset a(3,0) 0\nset c(1,0) -128\nset c(2,0) 127\n"
                               "set s(1,0) -32768\nset s(2,0) 32767\nset s(3,0) -32768\n"
                               "set r8 [vector new uint8 4]\nvector set $r8 0 {255 0 128 7}\nset r16 [vector new int16 4]\n"
                               "vector set $r16 0 {-32768 32767 -1 300}\n"
#define RUN_SMALL(e)                                                                                                        \
    "foreach t {uint8 int8 int16 uint16 int32 uint4 uint1} {foreach z {{200 4} {64 1} {65 3} {7 2}} {set r [same $t $z {" e \
    "}]; if {$r ne {}} {puts $r; break}}}\n"
        EACH_SMALL(RUN_SMALL) "puts done\n",
        "done\n");
    /* rows of a part, whose elements do not lie together, read and written */
    ALONE(FIELD "set q [vector part $c {1 1} {3 2}]\nvector for $q {x y} {$q($x,$y) + 1}\nputs [vector get $c]\nvector for $q i {$i}\nputs [vector "
                "get $c 5 10]\n"
                "set t [vector new int16 6]\nvector for $t i {$q($i)}\nputs [vector get $t]\nvector for $t i {$q($i+3)}\nputs [vector get $t]\n",
          "9 8 7 6 5 0 41 81 121 160 200 4 3 2 0 255 254 33 34 35\n0 0 1 2 160 200 3 4 5 0\n0 1 2 3 4 5\n3 4 5 0 0 0\n");
    /* a structure and the variables around are read as in any expression */
    ALONE("struct s {{k 5} {l 2}}\nproc p {t} {set v [s]; set d 1; vector for $t i {$v(k) * $i + $d + [string length abc]}; return [vector get $t]}\n"
          "puts [p [vector new int16 4]]\n",
          "4 9 14 19\n");
    /* parts beside each other are apart; the element itself may be read, another one of the same vector may not */
    ALONE(FIELD
          "set l [vector part $c {0 0} {2 4}]\nset r [vector part $c {2 0} {2 4}]\nvector for $r {x y} {$l($x+1,$y)}\nputs [vector get $c 0 5]\n"
          "foreach e {1 2 3} {catch {switch $e {1 {vector for $c {x y} {$c($x-1,$y)}} 2 {vector for $c i {$c($c($i))}} 3 {vector for $l {x y} "
          "{$c($x,$y+1)}}}} m; puts $m}\n",
          "9 8 8 0 5\n"
          "the vector written is read at another element: write to another vector\nthe vector written is read at another element: write to another "
          "vector\n"
          "the vector written is read at another element: write to another vector\n");
#define WRONG(e, expected)                                                                                                                     \
    ALONE(FIELD "set z 0\nset t [vector new int16 {3 2}]\nset l [vector new int16 6]\nset f [vector new float 6]\ncatch {" e "} m\nputs $m\n", \
          expected "\n")
    WRONG("vector for $t {x y} {1 / $x}", "divide by zero");
    WRONG("vector for $t {x y} {1 % $z + $x}", "divide by zero");
    WRONG("vector for $l {x y} {1}", "two variables need a vector of rows, {width height}");
    WRONG("vector for $t {x y} {$l($x,$y)}", "the vector has no rows, and its element two indices");
    WRONG("vector for $t {x y} {$f($x) % 2}", "can't use floating-point value as operand of \"%\"");
    WRONG("vector for $t {x y} {~$f($x)}", "can't use floating-point value as operand of \"~\"");
    WRONG("vector for $t {x y} {$c($f($x),0)}", "can't use a floating-point value as an index: take int() of it");
    WRONG("vector for $t {x y} {$c($x) ?? 0.5}", "can't use a floating-point value after \"??\" of whole numbers");
    WRONG("vector for $t {x y} {$z($x)}", "expected reference to vector but got \"0\"");
    WRONG("vector for $t {x y} {$x + $m}", "can't read \"m\": no such variable");
    WRONG("set m a; vector for $t {x y} {$x + $m}", "expected a number but got \"a\"");
    WRONG("vector for 5 {x y} {$x}", "expected reference to vector but got \"5\"");
    /* an int64_t from outside is an integer of 32 bits there, when it fits in them */
    WRONG("set m [int64_t 5000000000]; vector for $t {x y} {$x + $m}", "expected a number but got \"5000000000\"");
    /* refused where they are compiled */
#define NOT_COMPILED(e, expected)                                                                   \
    do {                                                                                            \
        const char *said = refused(e);                                                              \
        if (strcmp(said, expected)) fprintf(stderr, "%s: \"%s\", not \"%s\"\n", e, said, expected); \
        CHECK(!strcmp(said, expected));                                                             \
    } while (0)
    NOT_COMPILED("vector for $t {x y} {int64_t($x)}", "int64_t() does not work on the elements of a vector");
    NOT_COMPILED("vector for $t {x y}", "wrong # args: should be \"vector for vector names expression\"");
    NOT_COMPILED("vector for $t $n {1}", "names of \"vector for\" must be written there: one, or two for a vector of rows");
    NOT_COMPILED("vector for $t {x y z} {1}", "names of \"vector for\" must be written there: one, or two for a vector of rows");
    NOT_COMPILED("vector for $t {x x} {1}", "names of \"vector for\" must be written there: one, or two for a vector of rows");
    NOT_COMPILED("vector for $t {a(1) x} {1}", "names of \"vector for\" must be written there: one, or two for a vector of rows");
    NOT_COMPILED("vector for $t i $e", "expression of \"vector for\" must be in braces or have no substitution");
    NOT_COMPILED("vector for $t i {[foo $i]}", "\"i\" of \"vector for\" is known only to its expression, not to a command or a string in it");
    NOT_COMPILED("vector for $t i {\"a$i\"}", "\"i\" of \"vector for\" is known only to its expression, not to a command or a string in it");
    NOT_COMPILED("vector for $t i {$i eq 5}", "operator \"eq\" does not work with \"i\" of \"vector for\": it takes strings");
    NOT_COMPILED("vector for $t i {$c($i*2)}",
                 "bad index of \"c\": must be integer?[+-]integer?, or two of them with a comma between; $(...) takes any expression");
    NOT_COMPILED("vector for $t i {$i(2)}", "\"i\" of \"vector for\" is a number, not a vector");
    NOT_COMPILED("vector for $t i {muldiv($i, 3, 2)}", "muldiv() does not work on the elements of a vector");
    NOT_COMPILED("vector for $t i {rand() * $i}", "rand() has no value of its own for each element: use vector fill -random");
}

/* rows of every length: the loops go four elements a turn, and what is past the end of a row stays as it was */
static void test_lengths(void)
{
    static const char *const calls[][2] = {
        {"int32", "($a($i) + $b($i)) * ($a($i) - $b($i))"                     },
        {"int32", "(($a($i) & $b($i)) | ($b($i) ^ $i)) + 5"                   },
        {"int32", "min($a($i), $b($i)) * 3 + max($a($i), $b($i))"             },
        {"int32", "($a($i) << 2 | 1) + ($b($i) >> 1 & 14)"                    },
        {"int32", "min($a($i), 20) + max($b($i), -3)"                         },
        {"int32", "$a($i) > $b($i) ? $a($i) : $i"                             },
        {"int32", "$a($i) / $c($i) + $b($i) % $c($i)"                         },
        {"int32", "$c($i) > 3 && 100 / ($c($i) - 3) > 9 ? $a($i) * $b($i) : 7"},
        {"uint8", "$a($i) * $b($i) & 127"                                     },
        {"float", "($f($i) + $g($i)) * ($f($i) - $g($i))"                     },
        {"float", "$f($i) * 0.5 + 2.25 + $a($i)"                              },
        {"float", "$f($i) > $g($i) ? $f($i) : $g($i) * $a($i)"                },
    };
    for (size_t k = 0; k < sizeof calls / sizeof *calls; k++) {
        static char script[2000];
        snprintf(script, sizeof script,
                 "proc go {} {\nset a [vector new int32 80]\nset b [vector new int32 80]\nset c [vector new int32 80]\n"
                 "set f [vector new float 80]\nset g [vector new float 80]\n"
                 "vector for $a i {$i * 37 %% 101 - 50}\nvector for $b i {$i * 53 %% 89 - 40}\nvector for $c i {$i %% 7 + 1}\n"
                 "vector for $f i {$a($i) * 0.5}\nvector for $g i {$b($i) * 0.25}\n"
                 "set want {}\nfor {set i 0} {$i < 80} {incr i} {lappend want [expr {%s}]}\n"
                 "set w [vector new %s 80]\nfor {set n 1} {$n < 71} {incr n} {\n"
                 "vector fill $w 99\nvector for [vector part $w 0 $n] i {%s}\n"
                 "for {set i 0} {$i < 80} {incr i} {\nif {$w($i) != ($i < $n ? [lindex $want $i] : 99)} {puts \"$n $i: $w($i)\"}\n}\n"
                 "set sum 0\nfor {set i 0} {$i < $n} {incr i} {set sum [expr {$sum + $w($i)}]}\n"
                 "if {[vector reduce [vector part $w 0 $n] {s i} 0 {$s + (%s)}] != $sum} {puts \"$n sum\"}\n"
                 "}\n}\ngo\nputs done\n",
                 calls[k][1], calls[k][0], calls[k][1], calls[k][1]);
        setup();
        CHECK(run(script));
        if (strcmp(out, "done\n")) {
            fprintf(stderr, "%s:%d: %s: %.300s\n", __FILE__, __LINE__, calls[k][1], out);
            ++check_failures;
        }
        done();
    }
}

static void test_reduce(void)
{
    /* sums, products, extremes, bits; the start, and what is not of the accumulator */
    ALONE(FIELD "puts [vector reduce $c {n i} 0 {$n + $c($i)}]\nputs [vector reduce $c {n x y} 5 {$n + $c($x,$y)}]\n"
                "puts [vector reduce $c {m i} $c(0) {max($m, $c($i))}]\nputs [vector reduce $c {m i} 1000 {min($m, $c($i))}]\n"
                "puts [vector reduce $c {n i} 0 {$n + ($c($i) > 100)}]\nputs [vector reduce $c {b i} 0 {$b ^ $c($i)}]\n"
                "puts [vector reduce $c {m i} 0 {$c($i) > $c($m) ? $i : $m}]\nputs [vector reduce $c {n i} 0 {$n + 1}]\n"
                "puts [vector reduce $c {n i} 7 {$n}]\nputs [vector reduce $c {n i} 7 {$c($i)}]\nputs [vector reduce $c {n i} 0 {$n - $c($i)}]\n"
                "set k 3\nputs [vector reduce $c {n i} $k {$n * 1 + $k * $c($i) - $k}]\n",
          "1252\n1257\n255\n0\n5\n76\n15\n20\n7\n35\n-1252\n3699\n");
    /* the type: a float in the start or in the expression makes the accumulator one from the first element on */
    ALONE("set v [vector new uint8 4]\nvector set $v 0 {1 2 3 4}\nset f [vector new float 4]\nvector set $f 0 {0.5 0.25 1 2}\n"
          "puts [vector reduce $v {s i} 0.0 {$s + $v($i)}]\nputs [vector reduce $f {s i} 0 {$s + $f($i)}]\n"
          "puts [vector reduce $v {s i} 0 {$s + $v($i) * $f($i)}]\nputs [vector reduce $v {s i} 1 {$s * $v($i) * 0.5}]\n"
          "puts [vector reduce $f {m i} 0 {max($m, $f($i))}]\nputs [vector reduce $v {s i} 8 {$s * 0.5 + $v($i)}]\n"
          "puts [vector reduce $v {s i} 0.5 {$v($i)}]\nputs [vector reduce $v {s i} 5 {$s / 2 + 0.5}]\nputs [vector reduce $v {s i} 0.5 {$s}]\n"
          "puts [vector reduce $v {h i} 0 {$h * 31 + $v($i)}]\nputs [vector reduce $v {n i} 2147483647 {$n + $v($i)}]\n",
          "10.0\n3.75\n12.0\n1.5\n2.0\n6.625\n4.0\n1.25\n0.5\n31810\n-2147483639\n");
    /* the same by elements, on portions, parts of rows and one element */
    ALONE("proc same {v start expr} {\n    global a b f\n    lassign [vector size $v] w h\n    set n 3\n    set g 0.75\n    set s $start\n"
          "    switch -- $expr {\n"
#define SAME_REDUCED(e)                                                                \
    "        {" e "} {\n            set r [vector reduce $v {s x y} $start {" e "}]\n" \
    "            for {set y 0} {$y < $h} {incr y} {for {set x 0} {$x < $w} {incr x} {set s [expr {" e "}]}}\n        }\n"
    /* clang-format off */
#define EACH_REDUCED(M) \
    M("$s + $v($x,$y)") \
    M("$v($x,$y) + $s") \
    M("$s - $v($x,$y)") \
    M("$v($x,$y) - $s") \
    M("$s + $v($x,$y) + $a($x,$y)") \
    M("$s + $v($x,$y) - $a($x,$y) + $n") \
    M("$s - $v($x,$y) + $a($x,$y)") \
    M("$s - $v($x,$y) - $a($x,$y) - $x") \
    M("$x + ($s - $v($x,$y))") \
    M("$x + ($s + $v($x,$y))") \
    M("$x - ($s + $v($x,$y))") \
    M("$s + ($v($x,$y) + $a($x,$y))") \
    M("$s + ($v($x-1,$y) ?? 0) + ($v($x+1,$y) ?? 0) + ($v($x,$y-1) ?? 5)") \
    M("$s + $a($v($x,$y),$y)") \
    M("$s + ($a($v($x,$y),0) ?? $x)") \
    M("$s + ($v($x,$y) > 60 ? $x : $y)") \
    M("$s + ($x ? 100 / $x : 0)") \
    M("$s + $x") \
    M("$s + 1 + $n") \
    M("$s + $n - 5") \
    M("$x + $y") \
    M("$s") \
    M("+$s + $v($x,$y)") \
    M("-$s + $v($x,$y)") \
    M("($s + $v($x,$y)) % 1009") \
    M("($s * 31 + $v($x,$y)) % 10007") \
    M("$s * ($x % 2 + 1) % 101") \
    M("$s & $v($x,$y) & $n") \
    M("$s | $v($x,$y) | $x") \
    M("$s ^ $v($x,$y) ^ $a($x,$y)") \
    M("$v($x,$y) ^ $s") \
    M("($s & 255) + $v($x,$y)") \
    M("max($s, $v($x,$y))") \
    M("min($v($x,$y), $s, $a($x,$y))") \
    M("max($v($x,$y), $a($x,$y), $s)") \
    M("max($s, $v($x,$y), $a($x,$y), 7)") \
    M("max($s + 1, $v($x,$y))") \
    M("max(max($s, 5), $v($x,$y))") \
    M("max($s) + $v($x,$y)") \
    M("$s + max($v($x,$y), $a($x,$y))") \
    M("$v($x,$y) > $s ? $v($x,$y) : $s") \
    M("$v($x,$y) > 60 ? $s + 1 : $s") \
    M("$s || $v($x,$y) > 199") \
    M("$s && $v($x,$y) / ($x + 1) >= 0") \
    M("$v($x,$y) ? $s / 2 + 1 : $s % 7") \
    M("$s && 1000 / $s > 3 ? $s + 1 : 5") \
    M("$s + $s % 3 + 1 & 65535") \
    M("!$s") \
    M("abs($s - $v($x,$y))") \
    M("int($s * 0.5) + $v($x,$y)") \
    M("$a($($s % 5),0) + $x") \
    M("($a($s,$y) ?? $s) % 77 + 1") \
    M("($a($v($x,$y),0) ?? $s % 5) + $x") \
    M("($v($x,$s) ?? 1) % 3") \
    M("$v($x+100,$y) ?? $s") \
    M("$s + ($v($x-1,$y) ?? $s)") \
    M("($a($v($x,$y),$y) ?? $s % 9) + ($a($($x * 2),$y) ?? 3) * ($v($x,$y) - $a($x,$y))") \
    M("($v($x-3,$y) ?? $s % 5) + ($v($x+3,$y) ?? $s % 3)") \
    M("$s % 9 * ($v($x,$y) + 1) + $a($x,$y) * $a($x,$y) - $s % ($v($x,$y) * 2 + 1)") \
    M("($x * $y + $v($x,$y)) * ($s % 3) + ($a($x,$y) * 3 + $x) * ($s % 5) + ($v($x,$y) - $x * 2)") \
    M("$x > 3 ? ($s % 4 ? $v($x,$y) / ($s % 4) : $a($x,$y) * 5) : ($v($x,$y) ? $a($x,$y) / $v($x,$y) + $s % 6 : 8)") \
    M("$s + $v($x,$y) * $a(3,$y)") \
    M("$s + $a($y)") \
    M("max($s, $a(5), $v($y,$y))") \
    M("($s + $a(2,$y) * $v($x,$y)) % 1009") \
    M("$s % 7 + $a(2,$y) + ($b($y,9) ?? $s % 3) - ($b($y,1) ?? $s)") \
    M("($a($x,$y) ? 100 / $a($x,$y) : 2) + ($s % 2 ? $v($x,$y) % ($s % 2 + $x + 1) : ($x ? $v($x,$y) / $x : 3))")
#define EACH_FLOATED(M) \
    M("$s + $f($x,$y)") \
    M("$s - $f($x,$y)") \
    M("$s + $v($x,$y) + $f($x,$y)") \
    M("$s + $v($x,$y) * $a($x,$y)") \
    M("$s + $f($x,$y) + $x + $n") \
    M("$x + ($s - $f($x,$y))") \
    M("$s * 0.875 + $v($x,$y) * 0.125") \
    M("$s * ($f($x,$y) * 0.001 + 1)") \
    M("$s * 1.001 * 0.999") \
    M("min($s, $f($x,$y))") \
    M("$s + $f(4,$y) * $v($x,$y)") \
    M("$s * 0.5 + $f($y,$y) + ($f($x,9) ?? $f(1))") \
    M("max($f($x,$y), $s, $x)") \
    M("$s + sqrt($v($x,$y))") \
    M("sqrt($s * $s + $v($x,$y))") \
    M("$f($x,$y) > $s ? $f($x,$y) : $s") \
    M("$s + round($f($x,$y)) + $g") \
    M("double($s) / 2 + $f($x,$y)") \
    M("$s + $v($x,$y) / 2.0") \
    M("($s + $f($x,$y)) * 0.5 + ($v($x,$y) * 2 - $f($x,$y) * $f($x,$y)) * 0.01 + abs($s) * 0.25") \
    M("$s * 0.5 + ($f($x,$y) > 1 ? $f($x,$y) * 2 : $v($x,$y)) - max($s, $f($x,$y)) * 0.1")
          /* clang-format on */
          EACH_REDUCED(SAME_REDUCED)
              EACH_FLOATED(SAME_REDUCED) "        default {return \"no $expr\"}\n    }\n"
                                         "    if {[string first . $r] < 0 ? $r ne $s : abs($r - $s) > 1e-4 * (abs($s) + 1)} {return \"$expr: $r not "
                                         "$s\"}\n    return {}\n}\n"
                                         "set a [vector new uint8 {130 4}]\nset b [vector new int16 {130 4}]\nset f [vector new float {130 4}]\n"
                                         "vector fill $a 0 -random 200\nvector fill $b 0 -random 100\nvector for $f {x y} {($x - 40) / 16.0 + $y}\n"
#define RUN_REDUCED(e) \
    "foreach v [list $b [vector part $b {1 1} {64 2}] [vector part $b {3 0} {1 1}]] {set r [same $v 1 {" e "}]; if {$r ne {}} {puts $r; break}}\n"
#define RUN_FLOATED(e) \
    "foreach v [list $b [vector part $b {1 1} {64 2}]] {foreach z {0.0 1.5} {set r [same $v $z {" e "}]; if {$r ne {}} {puts $r; break}}}\n"
          EACH_REDUCED(RUN_REDUCED) EACH_FLOATED(RUN_FLOATED) "puts done\n",
          "done\n");
    /* the reference */
    ALONE("set level [vector new int16 100]\nvector for $level i {($i * 37) % 101 - 20}\nset l [vector get $level]\nset all 0\nset top -99\nforeach "
          "x $l {incr all $x; set top [expr {max($top, $x)}]}\n"
          "puts [expr {[vector reduce $level {s i} 0 {$s + $level($i)}] == $all}]\n"
          "puts [expr {[vector reduce $level {m i} $level(0) {max($m, $level($i))}] == $top}]\n"
          "set n 0\nforeach x $l {incr n [expr {$x > 50}]}\nputs [expr {[vector reduce $level {n i} 0 {$n + ($level($i) > 50)}] == $n}]\n"
          "puts [expr {[vector reduce $level {m i} 0 {$level($i) > $level($m) ? $i : $m}] == [lsearch $l $top]}]\n"
          "set s 0.0\nforeach x $l {set s [expr {$s * 0.9 + $x * 0.1}]}\n"
          "puts [expr {abs([vector reduce $level {s i} 0.0 {$s * 0.9 + $level($i) * 0.1}] - $s) < 0.001}]\n"
          "set field [vector new uint8 {64 32}]\nset field(3,4) 1\nset field(63,31) 9\n"
          "puts [vector reduce $field {n x y} 0 {$n + ($field($x,$y) != 0)}]\n",
          "1\n1\n1\n1\n1\n2\n");
    /* a vector is read whole, also that of the program or one of its parts, by any index; a structure and commands around */
    ALONE(FIELD
          "set q [vector part $c {1 1} {3 2}]\nputs [vector reduce $q {n i} 0 {$n + $q($i)}]\nputs [vector reduce $q {n x y} 0 {$n + $c($y,$x)}]\n"
          "proc p {v} {set n 9; return \"[vector reduce $v {n i} [string length abc] {$n + $v($i) * [llength {a b}]}] $n\"}\nputs [p $q]\n"
          "vector reduce $c {n i} 0 {$n + $c($i)}\nputs [expr {[vector reduce $c {n i} 0 {$n + $c($i)}] / 2}]\n",
          "246\n260\n495 9\n626\n");
    WRONG("vector reduce $t {n x y} 0 {$n + 1 / $x}", "divide by zero");
    WRONG("vector reduce $t {n x y} 0 {1 / $n}", "divide by zero");
    WRONG("vector reduce $l {n x y} 0 {$n}", "two indices need a vector of rows, {width height}");
    WRONG("vector reduce $l {n i} a {$n}", "expected a number but got \"a\"");
    WRONG("vector reduce $l {n i} 0 {$n & $f($i)}", "can't use floating-point value as operand of \"&\"");
    WRONG("vector reduce $l {n i} 0.5 {$n ^ $i}", "can't use floating-point value as operand of \"^\"");
    WRONG("vector reduce $l {n i} 0.5 {$n % 5}", "can't use floating-point value as operand of \"%\"");
    WRONG("vector reduce $l {n i} 0 {($n + 0.5) % 5}", "can't use floating-point value as operand of \"%\"");
    WRONG("vector reduce $l {n i} 0.5 {$l($n)}", "can't use a floating-point value as an index: take int() of it");
    WRONG("vector reduce 5 {n i} 0 {$n}", "expected reference to vector but got \"5\"");
    NOT_COMPILED("vector reduce $t {n i} {$n}", "wrong # args: should be \"vector reduce vector names start expression\"");
#define REDUCE_NAMES "names of \"vector reduce\" must be written there: the accumulator and an index, or two for a vector of rows"
    NOT_COMPILED("vector reduce $t n 0 {$n}", REDUCE_NAMES);
    NOT_COMPILED("vector reduce $t {} 0 {$n}", REDUCE_NAMES);
    NOT_COMPILED("vector reduce $t {n x y z} 0 {$n}", REDUCE_NAMES);
    NOT_COMPILED("vector reduce $t {n n} 0 {$n}", REDUCE_NAMES);
    NOT_COMPILED("vector reduce $t $n 0 {$n}", REDUCE_NAMES);
    NOT_COMPILED("vector reduce $t {n i} 0 $e", "expression of \"vector reduce\" must be in braces or have no substitution");
    NOT_COMPILED("vector reduce $t {n i} 0 {[foo $n]}",
                 "\"n\" of \"vector reduce\" is known only to its expression, not to a command or a string in it");
    NOT_COMPILED("vector reduce $t {n i} 0 {$n + [foo $i]}",
                 "\"i\" of \"vector reduce\" is known only to its expression, not to a command or a string in it");
    NOT_COMPILED("vector reduce $t {n i} 0 {$n(2)}", "\"n\" of \"vector reduce\" is a number, not a vector");
    NOT_COMPILED("vector reduce $t {n i} 0 {$t($i) eq 5}", "operator \"eq\" does not work with \"i\" of \"vector reduce\": it takes strings");
    NOT_COMPILED("vector reduce $t {n i} 0 {rand() + $n}", "rand() has no value of its own for each element: use vector fill -random");
}

/* the scripts of the reference, docs/tcl-reference-en.md */
static void test_reference(void)
{
    ALONE("set cells [vector new uint8 1000]\nvector fill $cells 0 -random 255\nvector set $cells 0 {10 20 30}\nputs [vector get $cells 1]\n"
          "puts [vector get $cells 0 3]\nset head [vector part $cells 0 3]\nvector fill $head 7\nputs [vector get $cells 0 3]\n",
          "20\n10 20 30\n7 7 7\n");
    ALONE("set field [vector new uint8 {64 32}]\nset bottom [vector part $field {0 31} {64 1}]\nvector fill $bottom 255\n"
          "set middle [vector part $field {16 8} {32 16}]\nvector fill $middle 100\n"
          "puts \"[vector get $field 1983 2] [vector get $field 2047] [vector get $field 527 2] [vector get $field 1519 2]\"\n",
          "0 255 255 0 100 100 0\n");
    ALONE("set history [vector new int16 100]\nvector fill $history 1 -to 100\nset now 7\n"
          "vector copy [vector part $history 1 99] [vector part $history 0 99]\nvector set $history 99 $now\nputs [vector get $history 96 4]\n",
          "98 99 100 7\n");
    ALONE("proc go {} {\n"
          "set field [vector new uint8 {64 32}]\n"
          "set x 10\n"
          "set y 5\n"
          "set field($x,$y) 200\n"
          "incr field($x,$y) 5\n"
          "puts $field($x,$y)                      ;# 205\n"
          "puts $field(330)                        ;# 205: 5 * 64 + 10\n"
          "puts [expr {$field($x-1,$y) + $field($x+1,$y)}]    ;# 0\n"
          "puts [expr {$field($x,$y-9) ?? 255}]    ;# 255: there is no such row\n"
          "set next [vector new uint8 {64 32}]\n"
          "vector for $next {x y} {max(($field($x-1,$y) + $field($x+1,$y) + $field($x,$y) + $field($x,$y+1)) / 4 - 2, 0)}\n"
          "\n"
          "set flame [vector new rgb565 256]\n"
          "set picture [vector new rgb565 {64 32}]\n"
          "vector for $picture {x y} {$flame($next($x,$y))}\n"
          "\n"
          "set wave [vector new int16 200]\n"
          "vector for $wave i {round(sin($i * 0.0628) * 1000)}\n"
          "puts \"[vector get $next 330] [vector get $next 266] [vector get $next 331] [vector get $wave 25] [vector get $wave 75]\"\n"
          "catch {set field($x,-4)} m\nputs $m\n}\ngo\n",
          "205\n205\n0\n255\n49 49 49 1000 -1000\ncan't read \"field(10,-4)\": outside the vector of {64 32}\n");
}

#if DGXT_SIMD

/* ---- The steps that have vector instructions ---------------------------- */

static int plans, plans_16, steps_32, steps_32_vec;

int __real_dgxt_simd_plan(dgxt_simd_t *p);

int __wrap_dgxt_simd_plan(dgxt_simd_t *p)
{
    const int bits = __real_dgxt_simd_plan(p);
    plans++;
    if (bits == 16) {
        plans_16++;
    } else {
        for (int i = 0; i < p->nsteps; i++) {
            steps_32++;
            steps_32_vec += p->steps[i].vec != NULL;
        }
    }
    return bits;
}

/* the instructions are used: lanes of 16 bits where the numbers fit in them, of 32 where they do not, none for floats */
static void test_instructions(void)
{
    static const struct
    {
        const char *expr;
        int         plans, of_16;
        bool        all; /* every step of 32 bits by an instruction */
    } each[] = {
        {"max(($u($x-1) + $u($x) + $u($x+1) + $u($x+2)) / 4 - 2, 0)", 1, 1, false},
        {"$u($x) * 200 >> 8",                                         1, 1, false},
        {"$u($x) > 100 ? $s($x) : $u($x+1)",                          1, 1, false},
        {"($u($x) * 77 + $u($x+1) * 150 + $u($x+2) * 28) / 256",      1, 0, true },
        {"$s($x) - $s($x+1)",                                         1, 0, true },
        {"$s($x) + $u($x) * 300",                                     1, 0, true },
        {"max($i($x), $s($x)) & 4095",                                1, 0, true },
        {"$u($x) * 0.5",                                              0, 0, false},
        {"$u($x) + $u($y)",                                           1, 1, false},
        {"$u($y+1) * $u($x) >> 8",                                    1, 1, false},
        {"max($s($x), $i($y)) & 4095",                                1, 0, true },
        {"$s($x) + $c($y)",                                           1, 0, true },
    };
    for (size_t i = 0; i < sizeof each / sizeof *each; i++) {
        char text[400];
        snprintf(text, sizeof text,
                 "set u [vector new uint8 1000]\nset s [vector new int16 1000]\nset i [vector new int32 1000]\nset c [vector new rgb565 9]\n"
                 "proc run {} {\n    global u s i c\n    set t [vector new int32 {500 2}]\n    vector for $t %s {%s}\n    return [vector size "
                 "$t]\n}\nputs [run]\n",
                 strstr(each[i].expr, "$y") ? "{x y}" : "x", each[i].expr);
        plans = plans_16 = steps_32 = steps_32_vec = 0;
        ALONE(text, "500 2\n");
        if (plans != each[i].plans || plans_16 != each[i].of_16 || (each[i].all && (!steps_32 || steps_32 != steps_32_vec)))
            printf("%s: %d plans, %d of 16 bits, %d of %d steps of 32\n", each[i].expr, plans, plans_16, steps_32_vec, steps_32);
        CHECK(plans == each[i].plans && plans_16 == each[i].of_16);
        CHECK(!each[i].all || (steps_32 && steps_32 == steps_32_vec));
    }
}

#endif

/* ---- Steps kept from call to call --------------------------------------- */

/* the calls of vector for and vector reduce, and those of them that found their steps ready */
static int  asked, ready;
static bool keep_none, keep_no_steps;

dgxt_kept_t *__real_dgxt_kept_find(dgx_tcl_call_t *call, const dgx_tcl_vector_t *to, const dgx_tcl_str_t *code, dgx_tcl_list_t given, bool flt);
dgxt_kept_t *__wrap_dgxt_kept_find(dgx_tcl_call_t *call, const dgx_tcl_vector_t *to, const dgx_tcl_str_t *code, dgx_tcl_list_t given, bool flt);
void        *__real_realloc(void *p, size_t size);
void        *__wrap_realloc(void *p, size_t size);

dgxt_kept_t *__wrap_dgxt_kept_find(dgx_tcl_call_t *call, const dgx_tcl_vector_t *to, const dgx_tcl_str_t *code, dgx_tcl_list_t given, bool flt)
{
    dgxt_kept_t *k = keep_none ? NULL : __real_dgxt_kept_find(call, to, code, given, flt);
    asked++;
    ready += k && k->steps;
    CHECK(!call->tcl->kept || call->tcl->kept->size <= DGXT_KEPT_MOST);
    return k;
}

void *__wrap_realloc(void *p, size_t size)
{
    return keep_no_steps ? NULL : __real_realloc(p, size);
}

/* a script whose calls number so many, of which so many found their steps ready */
static void keeps(int line, const char *script, const char *expected, int calls, int found)
{
    asked = ready = 0;
    alone(line, script, expected);
    if (asked == calls && ready == found) return;
    fprintf(stderr, "%s:%d: %d calls, %d with the steps ready; not %d, %d\n", __FILE__, line, asked, ready, calls, found);
    ++check_failures;
}

/* where the vector instructions are always used, the steps are made again when a number leaves the range it had */
#if DGXT_SIMD && !DGXT_SIMD_FROM
#define SIMD_ALWAYS true
#else
#define SIMD_ALWAYS false
#endif

#define KEEPS(script, expected, calls, found) keeps(__LINE__, script, expected, calls, found)

static void test_kept(void)
{
    /* kept at the first call, ready from the second on; the elements are read anew */
    KEEPS("set a [vector new int16 100]\nset b [vector new int32 100]\nproc go {} {\nglobal a b\nfor {set f 0} {$f < 6} {incr f} {\nset a(3) $f\n"
          "vector for $b i {$a($i) * 3 + 1}\nputs -nonewline \"$b(3) \"\n}\n}\ngo\n",
          "1 4 7 10 13 16 ", 6, 5);
    KEEPS("set a [vector new int16 100]\nproc go {} {\nglobal a\nfor {set f 0} {$f < 5} {incr f} {\nset a(3) $f\n"
          "puts -nonewline \"[vector reduce $a {n i} 0 {$n + $a($i) * 2}] [vector reduce $a {n i} 0 {max($n, $a($i))}] \"\n}\n}\ngo\n",
          "0 0 2 1 4 2 6 3 8 4 ", 10, 8);
    /* the accumulator worked out for one element at a time */
    KEEPS("set a [vector new int16 70]\nvector fill $a 1 -to 70\nproc go {} {\nglobal a\nfor {set f 0} {$f < 4} {incr f} {\n"
          "puts -nonewline \"[vector reduce $a {n i} 1 {($n * 3 + $a($i)) % 1009}] \"\n}\n}\ngo\n",
          "1001 1001 1001 1001 ", 4, 3);
    /* a number that changes: from the third call on it is put into the steps kept; a float where a whole number was has them made anew */
    KEEPS("set b [vector new int32 100]\nproc go {} {\nglobal b\nforeach k {1 2 2 2 2 5 5 5 1.5 1.5 1.5} {\n"
          "vector for $b i {$i * $k}\nputs -nonewline \"$b(10) \"\n}\n}\ngo\n",
          "10 20 20 20 20 50 50 50 15 15 15 ", 11, SIMD_ALWAYS ? 6 : 7);
    /*
     * A number that no more changes, by which is shifted: after 16 calls the steps are made for it as it is where there are
     * vector instructions. Those are chosen again for 2 and for 4, too, which are out of what the number was before.
     */
    KEEPS("set a [vector new uint8 2000]\nvector fill $a 0 -to 255\nset b [vector new uint8 2000]\nproc go {} {\nglobal a b\n"
          "for {set f 0} {$f < 32} {incr f} {\nset k [expr {$f < 3 ? $f : $f < 30 ? 4 : $f - 25}]\nvector for $b i {$a($i) * 3 >> $k}\n"
          "if {$b(1999) != ((765 >> $k) & 255)} {puts -nonewline \"$f \"}\n}\n}\ngo\n",
          "", 32, DGXT_SIMD ? 26 : 30);
    /* a call that ends in an error has not used its numbers */
    KEEPS("set b [vector new int32 8]\nproc frame {t k} {\nglobal b\ncatch {vector for $b i {$i * $t + $k}}\nputs -nonewline \"$b(7) \"\n}\n"
          "proc go {} {\nforeach {t k} {1 0 1 0 1 0 4 abc 4 0 5 0 6 0 7 abc 7 0} {frame $t $k}\n}\ngo\n",
          "7 7 7 7 28 35 42 42 49 ", 9, 3);
    /* the start of vector reduce: another number is no other call, a float is */
    KEEPS("set a [vector new int16 100]\nvector fill $a 1\nproc go {} {\nglobal a\nforeach k {1 2 3 0.5 0.5 1.5 4} {\n"
          "puts -nonewline \"[vector reduce $a {n i} $k {$n + $a($i)}] \"\n}\n}\ngo\n",
          "101 102 103 100.5 100.5 101.5 104 ", 7, 5);
    /* two vectors of one shape that take turns: the steps are copied for the other one */
    KEEPS("set a [vector new int32 100]\nset b [vector new int32 100]\nproc go {} {\nglobal a b\nfor {set f 0} {$f < 8} {incr f} {\n"
          "vector for $b i {$a($i) + $i}\nlassign [list $b $a] a b\n}\nputs $a(10)\n}\ngo\n",
          "80\n", 8, 7);
    /* a source that is another vector, of another type: the steps are kept once it comes a second time */
    KEEPS(
        "set u [vector new uint8 100]\nset f [vector new float 100]\nvector fill $u 200\nvector fill $f 1.5\nset b [vector new int32 100]\n"
        "proc go {} {\nglobal u f b\nforeach v [list $u $u $u $f $f $f $u] {\nvector for $b i {$v($i) * 2}\nputs -nonewline \"$b(10) \"\n}\n}\ngo\n",
        "400 400 400 3 3 3 400 ", 7, 3);
    /* a source that is another vector of the same shape every time */
    KEEPS("set a [vector new int32 100]\nset u [vector new int32 100]\nset w [vector new int32 100]\nvector fill $u 1\nvector fill $w 2\n"
          "proc go {} {\nglobal a u w\nforeach v [list $u $w $u $w $u] {\nvector for $a i {$v($i) + 1}\nputs -nonewline \"$a(9) \"\n}\n}\ngo\n",
          "2 3 2 3 2 ", 5, 4);
    /* a division by zero says so every time */
    KEEPS("set a [vector new int32 100]\nproc go {} {\nglobal a\nfor {set f 0} {$f < 4} {incr f} {\ncatch {vector for $a i {10 / ($i - 5)}} m\nputs "
          "$m\n}\n}\ngo\n",
          "divide by zero\ndivide by zero\ndivide by zero\ndivide by zero\n", 4, 3);
}

/*
 * Expressions with numbers that change from call to call, over k and j: the same with the steps kept as without. found is
 * how many of the 14 calls have their steps ready; the first time a number changes they are made to follow it.
 */
static void test_kept_numbers(void)
{
    static const struct
    {
        const char *call;
        int         found;
    } calls[] = {
        {"vector for $b {x y} {$a($x,$y) * $k + $j}",                                         11},
        {"vector for $b {x y} {round(sin($x * 0.1 + $k * 0.5) * 100)}",                       12},
        {"vector for $f {x y} {$x + $k}",                                                     12},
        {"vector for $f {x y} {$x * 0.5 + $k}",                                               12},
        {"vector for $b {x y} {$k}",                                                          12},
        {"vector for $f {x y} {$k}",                                                          12},
        {"vector for $b {x y} {-($x * $k) + abs($j - $x)}",                                   11},
        {"vector for $b {x y} {$x - $k + 5 - $j}",                                            11},
        {"vector for $b {x y} {$k - $x}",                                                     12},
        {"vector for $b {x y} {$k * $a($x,$y) & $j}",                                         11},
        {"vector for $b {x y} {($a($x,$y) << ($k & 7)) | ($a($x,$y) >> $j)}",                 11},
        {"vector for $b {x y} {max($a($x,$y), $k, $j) - min($k, $x)}",                        11},
        {"vector for $b {x y} {$a($x,$y) > $k ? $j : $k}",                                    11},
        {"vector for $b {x y} {$k ? $a($x,$y) / $k : $j}",                                    11},
        {"vector for $b {x y} {$k && $x > $j}",                                               11},
        {"vector for $b {x y} {$a($x+1,$y) ?? $k}",                                           12},
        {"vector for $b {x y} {$t($(($x + $k) & 63))}",                                       12},
        /* a division by 0 at the calls where k is 0 */
        {"vector for $b {x y} {$a($x,$y) / $k}",                                              12},
        {"vector for $b {x y} {$a($x,$y) % $k}",                                              12},
        /* a row at the number, or elements that far on */
        {"vector for $b {x y} {$a($x+$k,$y)}",                                                12},
        {"vector for $b {x y} {$a($x,$k)}",                                                   12},
        {"vector for $b {x y} {$a($x-1,$y+$k) ?? 3}",                                         12},
        {"vector for $b {x y} {$a($($k - $x),$($y - $j)) ?? $k}",                             11},
        {"vector for $b {x y} {$a($x+$k,$($j + 1)) - $a($($x - $j + 2),$y) * $k}",            11},
        {"vector for $b {x y} {$a($($x + $k - $j),$y) ?? 1}",                                 6 },
        {"puts -nonewline [vector reduce $a {n x y} 0 {($n + $a($x+$k,$y)) % 1009}]",         12},
        /* an element at the number for all, or for a whole row */
        {"vector for $b {x y} {$t($k) + $x}",                                                 12},
        {"vector for $b {x y} {$a($k,$y) * $a($x,$y)}",                                       12},
        {"vector for $b {x y} {($a($j,$y+$k) ?? $k) - $x}",                                   11},
        {"vector for $b {x y} {($t($y+$k) ?? $x) + $k}",                                      12},
        {"puts -nonewline [vector reduce $a {n x y} 1 {($n * 31 + $a($k,$y)) % 1009}]",       12},
        /* the vector written, at the same place when k is 0 */
        {"vector for $b {x y} {$b($x+$k,$y) + 1}",                                            0 },
        {"puts -nonewline [vector reduce $a {n x y} 0 {$n + $a($x,$y) * $k}]",                12},
        {"puts -nonewline [vector reduce $a {n x y} $j {$n + $k}]",                           12},
        {"puts -nonewline [vector reduce $a {n x y} 0 {$n + $k + $a($x,$y)}]",                12},
        {"puts -nonewline [vector reduce $a {n x y} 0 {$n + ($a($x,$y) > $k)}]",              12},
        {"puts -nonewline [vector reduce $a {n x y} 0 {max($n, $k)}]",                        12},
        {"puts -nonewline [vector reduce $a {n x y} 0 {$k}]",                                 12},
        {"puts -nonewline [vector reduce $a {n x y} 1 {($n * 31 + $a($x,$y) * $k) % 65521}]", 12},
        {"puts -nonewline [vector reduce $a {n x y} 1 {$n * 0.5 + $a($x,$y) * $k}]",          12},
        {"puts -nonewline [vector reduce $a {n x y} 0.0 {$n + $k}]",                          12},
    };
    static const char *const numbers[] = {
        "{1 5} {2 5} {4 5} {4 5} {3 5} {-1 5} {0 5} {7 5} {8 6} {-2147483648 7} {2147483647 8} {0 0} {1 1} {2 2}",
        "{1.5 5} {0.25 5} {4.0 5} {4.0 5} {3.75 5} {-1.0 5} {0.0 5} {7.5 5} {8.0 6} {-1e9 7} {1e9 8} {0.0 0} {1.0 1} {2.5 2}",
    };
    static char script[2000], plain[sizeof out];
    for (size_t i = 0; i < sizeof calls / sizeof *calls; i++) {
        for (int n = 0; n < 2; n++) {
            snprintf(script, sizeof script,
                     "set a [vector new int16 {70 3}]\nvector for $a i {$i * 37 %% 101 - 20}\nset b [vector new int32 {70 3}]\n"
                     "set f [vector new float {70 3}]\nset t [vector new uint8 64]\nvector for $t i {$i * 3}\nproc go {} {\nglobal a b f t\n"
                     "foreach p {%s} {\nlassign $p k j\nvector fill $b 1\nif {[catch {%s} e]} {puts $e}\n"
                     "puts [vector reduce $b {n i} 7 {$n * 31 + $b($i)}],[vector reduce $f {n i} 0.0 {$n + $f($i)}],$b(69),$f(69)\n}\n}\ngo\n",
                     numbers[n], calls[i].call);
            setup();
            keep_none = true;
            CHECK(run(script));
            snprintf(plain, sizeof plain, "%s", out);
            keep_none = false;
            done();
            setup();
            asked = ready = 0;
            CHECK(run(script));
            /* the two that go through b and f have their steps from the second call on */
            const int found = ready - 2 * 13;
            if (strcmp(plain, out) || ((SIMD_ALWAYS ? found > calls[i].found : found != calls[i].found) && !strstr(out, "can't"))) {
                fprintf(stderr, "%s:%d: %s: %d calls with the steps ready, not %d\n%s\nand without what is kept\n%s\n", __FILE__, __LINE__,
                        calls[i].call, found, calls[i].found, out, plain);
                ++check_failures;
            }
            done();
        }
    }
}

#if DGXT_SIMD
/*
 * A number that changes in every call, and the vector instructions: chosen for all the numbers it has been so far, and
 * again only when it leaves them. bits is of the lanes in the end, made how often the steps may be made on the way.
 */
static void follows_in_range(int line, const char *number, const char *call, int bits, int made)
{
    static char script[1000], plain[sizeof out];
    snprintf(
        script, sizeof script,
        "set a [vector new uint8 2000]\nvector for $a i {$i * 7}\nset b [vector new int16 2000]\nset s 0\nproc go {} {\nglobal a b s\n"
        "for {set f 0} {$f < 600} {incr f} {\nset t [expr {%s}]\nset r 0\n%s\nset s [expr {($s * 31 + $r + $b($(($f * 7) %% 2000))) & 0xffffff}]\n}\n"
        "}\ngo\nputs $s\n",
        number, call);
    setup();
    keep_none = true;
    CHECK(run(script));
    snprintf(plain, sizeof plain, "%s", out);
    keep_none = false;
    done();
    setup();
    asked = ready = 0;
    CHECK(run(script));
    const dgxt_kept_t *const k = tcl->kept ? tcl->kept->first : NULL;
    if (strcmp(plain, out) || !k || !k->steps || k->ready.bits != bits || asked - ready > made) {
        fprintf(stderr, "%s:%d: %s with %s: steps made %d times, not %d at most, for lanes of %d bits; %s, not %s", __FILE__, line, call, number,
                asked - ready, made, k && k->steps ? k->ready.bits : -1, out, plain);
        ++check_failures;
    }
    done();
}

static void test_kept_ranges(void)
{
    /* up to 255: the ranges 0-1, 0-3 and so on, and the two makings at the start */
    follows_in_range(__LINE__, "$f & 255", "vector for $b i {$a($i) * $t >> 8}", 16, 11);
    follows_in_range(__LINE__, "255 - ($f & 255)", "vector for $b i {$a($i) * $t >> 8}", 16, 4);
    follows_in_range(__LINE__, "($f & 127) - 64", "vector for $b i {max($a($i) - $t, $t)}", 16, 11);
    follows_in_range(__LINE__, "$f", "vector for $b i {5 - $t + $a($i)}", 16, 14);
    follows_in_range(__LINE__, "$f & 255", "set r [vector reduce $a {n i} 0 {$n + $a($i) * $t}]", 16, 11);
    follows_in_range(__LINE__, "$f & 255", "set r [vector reduce $a {n i} 0 {$n + ($a($i) < $t)}]", 16, 11);
    /* whole numbers after a float, which begin their range anew: twice made at 20 and at 30 */
    follows_in_range(__LINE__, "$f < 10 ? $f : $f < 20 ? 0.5 : $f < 30 ? 65536 : 65536 + ($f & 1)", "vector for $b i {min($a($i), $t)}", 32, 12);
    /* out of 16 bits, and out of 32 */
    follows_in_range(__LINE__, "$f * 100", "vector for $b i {$a($i) + $t & 1023}", 32, 19);
    follows_in_range(__LINE__, "$f * 3579139", "vector for $b i {$a($i) + $t & 1023}", 32, 34);
}
#endif

/* the steps of one vector used for another one of the same shape, which may not be the vector written where that one was not */
static void test_kept_others(void)
{
    /* vectors made anew in every frame, the numbers going on from call to call */
    KEEPS("proc frame {k} {\nset a [vector new uint8 {40 5}]\nset b [vector new int16 {40 5}]\nvector for $a {x y} {$x + $y}\n"
          "vector for $b {x y} {$a($x,$y) * 2 + ($a($x+1,$y) ?? 7) + $k}\nputs -nonewline \"$b(39,4) [vector reduce $b {n i} 0 {$n + $b($i)}] \"\n}\n"
          "frame 1\nframe 1\nframe 1\nframe 3\nframe 4\nframe 5\n",
          "94 13125 94 13125 94 13125 96 13525 97 13725 98 13925 ", 18, SIMD_ALWAYS ? 13 : 14);
    /* the same with a hole in the memory every time, so that the vectors lie elsewhere */
    KEEPS("set holes {}\nproc frame {k} {\nglobal holes\nlappend holes [vector new uint8 [expr {$k * 24 + 8}]]\nset a [vector new int16 200]\n"
          "vector for $a i {$i + 1}\nset b [vector new int32 200]\nvector for $b i {$a($i) * $a($i) - $a($i)}\nputs -nonewline \"$b(199) \"\n}\n"
          "frame 1\nframe 2\nframe 3\nframe 4\n",
          "39800 39800 39800 39800 ", 8, 6);
    /* the vector written is read: at the same element that may be, at another one only from another vector */
    KEEPS("set a [vector new int32 100]\nset b [vector new int32 100]\nset c [vector new int32 100]\nproc add {to from} {\n"
          "if {[catch {vector for $to i {$from($i) + 1}} e]} {puts -nonewline $e}\nputs -nonewline \"$to(99) \"\n}\n"
          "add $a $a\nadd $b $b\nadd $c $b\nadd $a $c\nadd $a $a\nadd $a $a\n",
          "1 1 2 3 4 5 ", 6, 5);
    KEEPS("set a [vector new int32 100]\nset b [vector new int32 100]\nvector for $a i {$i}\nproc move {to from} {\n"
          "if {[catch {vector for $to i {$from($i+1) ?? 5}} e]} {puts -nonewline \"no \"} else {puts -nonewline \"$to(99),$to(0) \"}\n}\n"
          "move $b $a\nmove $b $a\nmove $a $b\nmove $a $a\nmove $b $a\nmove $b $b\n",
          "5,1 5,1 5,2 no 5,3 no ", 7, 3);
    /* parts of one vector, side by side and one over the other */
    KEEPS("set a [vector new int16 {64 40}]\nvector for $a {x y} {$y}\nproc copy {to from} {\nglobal a\nset t [vector part $a $to {64 10}]\n"
          "set f [vector part $a $from {64 10}]\nif {[catch {vector for $t {x y} {$f($x,$y) + 100}} e]} {puts -nonewline \"no \"} else {puts "
          "-nonewline "
          "\"$t(63,9) \"}\n}\ncopy {0 0} {0 10}\ncopy {0 20} {0 10}\ncopy {0 20} {0 15}\ncopy {0 30} {0 20}\n",
          "119 119 no 219 ", 5, 1);
    /* one vector under two names, and then two of them */
    KEEPS("set a [vector new int32 100]\nset b [vector new int32 100]\nset c [vector new int32 100]\nvector fill $a 1\nvector fill $b 10\n"
          "proc sum {x y} {\nglobal c\nvector for $c i {$x($i) * 3 + $y($i)}\nputs -nonewline \"$c(5) \"\n}\n"
          "sum $a $a\nsum $a $b\nsum $b $a\nsum $a $b\nsum $b $b\n",
          "4 13 31 13 40 ", 5, 2);
    /* two vectors read that change places */
    KEEPS("set a [vector new int32 100]\nset b [vector new int32 100]\nset c [vector new int32 100]\nvector fill $a 1\nvector fill $b 10\n"
          "proc sum {x y} {\nglobal c\nvector for $c i {$x($i) * 3 + $y($i)}\nputs -nonewline \"$c(5) \"\n}\n"
          "sum $a $b\nsum $b $a\nsum $a $b\nsum $b $b\n",
          "13 31 13 40 ", 4, 3);
    /* the shape is another one every time */
    KEEPS("proc go {n} {\nset a [vector new int32 $n]\nvector for $a i {$i * 2}\nputs -nonewline \"$a($n-1) \"\n}\n"
          "go 100\ngo 101\ngo 102\ngo 102\n",
          "198 200 202 202 ", 4, 1);
    /* two vectors made in every frame, both there at once */
    KEEPS("proc set2 {v k} {vector for $v i {$i * $k}}\nproc frame {} {\nset a [vector new int32 100]\nset b [vector new int32 100]\nset2 $a 3\n"
          "set2 $b 3\nset2 $a 3\nputs -nonewline \"$a(9) $b(99) \"\n}\nframe\nframe\nframe\n",
          "27 297 27 297 27 297 ", 9, 8);
    /* two shapes that take turns, of vectors that stay */
    KEEPS("set a [vector new int32 100]\nset b [vector new int16 80]\nproc go {v} {\nvector for $v i {$i * 2}\nputs -nonewline \"$v(70) \"\n}\n"
          "go $a\ngo $b\ngo $a\ngo $b\n",
          "140 140 140 140 ", 4, 2);
}

/*
 * The same expressions over vectors that change from call to call: several shapes and kinds, parts of one another, made and
 * destroyed on the way. What they write is what they write without anything kept.
 */
static void test_kept_mixed(void)
{
    static const char *const calls[] = {
        "vector for $p {x y} {$q($x,$y) + $r($x,$y) * 3 + $k}",
        "vector for $p {x y} {$p($x,$y) + ($q($x+1,$y) ?? 5)}",
        "vector for $p i {$q($i) - $k}",
        "vector for $p {x y} {($q($x,$y-1) ?? $r($x,$y)) + 1}",
        "vector for $p i {$q($(($i * 7) & 31)) + $r($i)}",
        "vector reduce $p {n i} $k {$n + $q($i) * $r($i)}",
        "vector reduce $p {n x y} 0 {max($n, $p($x,$y) - $q($x,$y))}",
    };
    static char script[16000], plain[sizeof out];
    int         most = 0;
    srand(1);
    for (int round = 0; round < 40; round++) {
        size_t n = (size_t)snprintf(script, sizeof script,
                                    "set big [vector new int16 {64 24}]\nvector for $big i {$i %% 91}\nset v {}\n"
                                    "foreach at {{0 0} {0 6} {0 3} {16 0} {32 12} {40 0}} {lappend v [vector part $big $at {16 6}]}\n"
                                    "foreach t {int16 int16 uint8 uint8 float uint4} {lappend v [vector new $t {16 6}]}\n"
                                    "proc call {c p q r k} {\nif {[catch {\nswitch $c {\n");
        for (size_t i = 0; i < sizeof calls / sizeof *calls; i++)
            n += (size_t)snprintf(script + n, sizeof script - n, "%zu {set s [%s]}\n", i, calls[i]);
        n += (size_t)snprintf(script + n, sizeof script - n,
                              "}\n} e]} {set s no}\nputs -nonewline \"$s,[vector reduce $p {n i} 7 {($n * 31 + int($p($i))) %% 65521}] \"\n}\n");
        /* a few expressions a round, so that each comes again */
        const int first = rand() % 7, second = rand() % 7, from = rand() % 2 ? 6 : 0;
        for (int i = 0; i < 60; i++) {
            if (rand() % 8 == 0) n += (size_t)snprintf(script + n, sizeof script - n, "lset v %d [vector new int16 {16 6}]\n", 6 + rand() % 2);
            n += (size_t)snprintf(script + n, sizeof script - n, "call %d [lindex $v %d] [lindex $v %d] [lindex $v %d] %d\n",
                                  rand() % 2 ? first : second, from + rand() % 6, rand() % 3 ? from + rand() % 2 : rand() % 12,
                                  rand() % 3 ? from + rand() % 2 : rand() % 12, rand() % 4 ? 3 : rand() % 300);
        }
        CHECK(n < sizeof script);
        setup();
        keep_none = true;
        CHECK(run(script));
        snprintf(plain, sizeof plain, "%s", out);
        keep_none = false;
        done();
        setup();
        asked = ready = 0;
        CHECK(run(script));
        if (strcmp(plain, out)) {
            fprintf(stderr, "%s:%d: round %d\n%s\nand without what is kept\n%s\n", __FILE__, __LINE__, round, out, plain);
            ++check_failures;
        }
        if (ready > most) most = ready;
        done();
    }
    printf("up to %d of 121 calls over other vectors with the steps ready\n", most);
    CHECK(most > 60);
}

/* a vector made where one was before, with other elements */
static void test_kept_gone(void)
{
    static const char script[] =
        "proc go {} {\nset b [vector new int32 40]\nforeach {kind n} {uint8 40 uint8 40 uint8 40 float 10 int8 40 rgb565 20 uint8 20 uint8 40} {\n"
        "set a [vector new $kind $n]\nvector fill $a 100\nfor {set f 0} {$f < 3} {incr f} {\nvector for $b i {$a($i) + 1}\n}\n"
        "puts -nonewline \"$b(5) $b(30) \"\nunset a\n}\n}\ngo\n";
    setup();
    PUTS(script, "101 101 101 101 101 101 101 1 101 101 100 1 101 1 101 101 ");
    /* the vectors have gone: of an expression the steps stay for the next ones of the last shape */
    CHECK(tcl->kept && tcl->kept->first && !tcl->kept->first->next && tcl->kept->first->gone);
    PUTS("set b [vector new int32 40]\nproc one {} {\nglobal b\nvector for $b i {$i}\n}\none\none\none\n", "");
    CHECK(tcl->kept && tcl->kept->first && tcl->kept->first->steps && tcl->kept->size);
    CHECK(!tcl->kept->first->gone);
    PUTS("vector destroy $b\n", "");
    CHECK(tcl->kept->first && tcl->kept->first->gone);
    done();
}

/* starts the script that ran last once more: its code lies where it did */
static void again(int line, const char *expected)
{
    dgx_tcl_unit_t unit;
    out[0] = error[0] = 0;
    CHECK(dgx_tcl_load(tcl, modules[nmodules - 1], sizes[nmodules - 1], &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK &&
          dgx_tcl_step(tcl, 0, 20000000) == -1);
    if (!error[0] && !strcmp(out, expected)) return;
    fprintf(stderr, "%s:%d: put \"%s\", not \"%s\"; %s\n", __FILE__, line, out, expected, error);
    ++check_failures;
}

#define AGAIN(expected) again(__LINE__, expected)

/* a vector of the program whose elements move, and are fewer */
static void test_kept_moved(void)
{
    static int16_t   one[50], two[50];
    dgx_tcl_vector_t v = {.data = one, .count = 50, .kind = DGX_TCL_VECTOR_INT16};
    for (int i = 0; i < 50; i++)
        one[i] = 1, two[i] = 2;
    setup();
    CHECK(dgx_tcl_ref_add(tcl, "&v", &dgx_tcl_vector_vector_type, &v) == DGX_TCL_OK);
    PUTS("if {![info exists b]} {set b [vector new int32 50]}\nset v &v\nproc go {} {\nglobal b v\nvector for $b i {$v($i)}\nreturn $b(40)\n}\n"
         "puts \"[go] [go] [go]\"\n",
         "1 1 1\n");
    asked = ready = 0;
    v.data        = two;
    AGAIN("2 2 2\n");
    v.count = 20;
    AGAIN("0 0 0\n");
    v.count = 50, v.data = one;
    AGAIN("1 1 1\n");
    /* the elements that lie elsewhere have the steps as they were, others in number do not */
    CHECK(asked == 9 && ready == 5);
    AGAIN("1 1 1\n");
    CHECK(asked == 12 && ready == 8);
    /* another expression where that one lay */
    PUTS("if {![info exists c]} {set c [vector new int32 50]}\nproc more {} {\nglobal c\nvector for $c i {$i + 7}\nreturn $c(40)\n}\n"
         "puts \"[more] [more] [more]\"\n",
         "47 47 47\n");
    char *seven = NULL;
    for (uint32_t i = 0; i < tcl->kept->first->length; i++)
        if (tcl->kept->first->text[i] == 7) seven = (char *)(uintptr_t)&tcl->kept->first->text[i];
    CHECK(seven);
    if (seven) *seven = 9;
    asked = ready = 0;
    AGAIN("49 49 49\n");
    CHECK(asked == 3 && ready == 2);
    done();
}

/* more calls in a frame than there is room for: some of them keep their steps, and others take over when these are called no more */
static void test_kept_many(void)
{
    static char script[16000];
    static char sums[2][16];
    size_t      n =
        (size_t)snprintf(script, sizeof script,
                         "if {![info exists a]} {\nset frame 0\nset a [vector new int32 100]\nset b [vector new int32 100]\nvector fill $a 1\n}\n");
    for (int page = 0; page < 2; page++) {
        int sum = 0;
        n += (size_t)snprintf(script + n, sizeof script - n, "proc page%d {} {\nglobal a b\nset sum 0\n", page);
        for (int i = 0; i < 40; i++) {
            n += (size_t)snprintf(script + n, sizeof script - n, "vector for $b i {($a($i) + %d) * 3 - $i}\nincr sum $b(%d)\n", i + page * 40, i);
            sum += (1 + i + page * 40) * 3 - i;
        }
        n += (size_t)snprintf(script + n, sizeof script - n, "return $sum\n}\n");
        snprintf(sums[page], sizeof sums[page], "%d", sum);
    }
    snprintf(script + n, sizeof script - n, "if {[incr frame] <= 6} {puts -nonewline [page0]} else {puts -nonewline [page1]}\n");
    setup();
    PUTS(script, sums[0]);
    AGAIN(sums[0]);
    AGAIN(sums[0]);
    asked = ready = 0;
    AGAIN(sums[0]);
    const int kept = ready;
    CHECK(asked == 40 && kept >= 2);
    AGAIN(sums[0]);
    AGAIN(sums[0]);
    CHECK(asked == 120 && ready == 3 * kept);
    for (int i = 0; i < 6; i++)
        AGAIN(sums[1]);
    asked = ready = 0;
    AGAIN(sums[1]);
    AGAIN(sums[1]);
    CHECK(asked == 80 && ready >= 2 * kept - 2);
    printf("kept %d of 40 calls, of the other page %d\n", kept, ready / 2);
    done();
}

/* without memory for what is kept, or for the steps, every call makes them */
static void test_kept_none(void)
{
    static const char script[] = "set a [vector new int32 100]\nproc go {} {\nglobal a\nfor {set f 0} {$f < 5} {incr f} {\nvector for $a i {$i * 2}\n"
                                 "puts -nonewline \"[vector reduce $a {n i} 0 {$n + $a($i)}] \"\n}\n}\ngo\n";
    static const char sums[]   = "9900 9900 9900 9900 9900 ";
    KEEPS(script, sums, 10, 8);
    keep_none = true;
    KEEPS(script, sums, 10, 0);
    keep_none     = false;
    keep_no_steps = true;
    KEEPS(script, sums, 10, 0);
    keep_no_steps = false;
}

int main(void)
{
    dgxt_tcmd_init(&cmds, &cmem);
    read_cmds("../../src/tcl/vector/dgx_vector.tcmd", "dgx_vector.tcmd");
    read_cmds("take.tcmd", "take.tcmd");
    test_types();
    test_get_set();
    test_fill();
    test_gradient();
    test_random();
    test_copy();
    test_shared();
    test_parts();
    test_new();
    test_rows();
    test_elements();
    test_joined();
    test_marked();
    test_ways();
    test_for();
    test_lengths();
    test_reduce();
#if DGXT_SIMD
    test_instructions();
#endif
    test_kept();
    test_kept_others();
    test_kept_mixed();
    test_kept_numbers();
#if DGXT_SIMD
    test_kept_ranges();
#endif
    test_kept_gone();
    test_kept_moved();
    test_kept_many();
    test_kept_none();
    test_room();
    test_no_memory();
    test_lent();
    test_c();
    test_reference();
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    CHECK_DONE();
}

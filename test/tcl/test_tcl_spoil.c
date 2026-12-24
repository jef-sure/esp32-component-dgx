/*
 * test_tcl_spoil.c
 *
 *  Modules spoiled byte by byte. A few modules, compiled from scripts that
 *  between them use every part of a module and nearly every instruction:
 *  procedures with default values and args, try, catch, switch, foreach,
 *  dict, struct, after and the pauses, commands in C with every kind of
 *  word and the cells of their constant words, references, the variables
 *  and the structures of the program, classes with the variables and the
 *  fields of the owner, the objects a script makes, the scripts of uplevel, with the text of the files kept and without it, with the tables of lines
 * and without them. Each byte of each module is changed in turn in several ways, then a few bytes at once at random, the same each time. A spoiled
 * module is refused by dgx_tcl_load(), or it runs, on a small stack and for a few steps, without harm the sanitizer sees, and when its interpreter
 * ends all memory has come back and every object of the program has been let go.
 *
 *  Before them, a few modules with instructions put by hand in place of
 *  others, as only a module spoiled on purpose has them.
 *
 *    test_tcl_spoil [-v] [-all] [-random n] [-crafted] [module]
 *
 *  -v prints, for each module, the tries and how many were loaded; a number
 *  runs that module alone. -all sets each byte to every other value in
 *  turn, and -random gives the count of the random spoilings of each
 *  module, for a longer search than a run of the tests makes. -crafted
 *  runs the modules changed by hand alone.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "asan_cap.h"
#include "check.h"
#include "cmds_set.h"
#include "cmds_tcl.h"
#include "dgx_tcl_priv.h"
#include "inst_set.h"
#include "obj_set.h"
#include "sensor_lib.h"
#include "sensor_tcl.h"

#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/common_interface_defs.h>
#endif

/* the memory of the compiler and of the descriptions; that of the interpreters, bounded, so a spoiled count fails soon */
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(4u << 20);

static dgxt_tcmd_t  cmds, icmds;
static cmds_state_t state;
static inst_state_t istate;
static obj_state_t  ostate;
static bool         verbose;

/*
 * The scripts. Each ends by printing done, which its module whole must
 * reach without an error. A script may have a library: a module of
 * procedures compiled first, which the module of the script is compiled
 * knowing, as dgx_tclc -m does, and which is loaded and run before it;
 * then the script is spoiled with its library whole, and the library with
 * the script whole after it.
 */
typedef struct
{
    const char *name;
    const char *text;
    bool        source;  /* the module keeps the text of its file */
    const char *library; /* the text of its library, or NULL */
    bool        nolines; /* the module leaves out its tables of lines */
    bool        inst;    /* the module makes instances: compiled with inst.tcmd, and run with its set alone */
} script_t;

static const script_t scripts[] = {
    {"core.tcl",
     "proc f {a {b 2} args} {\n"
     "    global g\n"
     "    set l [list $a $b {*}$args]\n"
     "    lappend g $l\n"
     "    return [llength $l]\n"
     "}\n"
     "proc r {n} { if {$n} { return [r [expr {$n - 1}]] }; error deep }\n"
     "set g {}\n"
     "set n 0\n"
     "catch {f 1 2 3 4} m o\n"
     "f 0\n"
     "foreach {x y} {1 2 3} z {a b} { append s $x$y$z; incr n }\n"
     "while {$n < 9} { incr n; if {$n % 2} continue; if {$n > 7} break }\n"
     "for {set i 0} {$i < 3} {incr i} { lappend q [expr {$i * 1.5}] }\n"
     "set k [expr {($n << 2) + (0xFF >>> 4) - 1.5 * 2 != 3 && \"a\" in {a b} ? sin(0) : max(1, 2)}]\n"
     "catch {r 3} m\n"
     "switch -glob -- $m { d* { set w 1 } default { set w 0 } }\n"
     "switch $n { 9 - 10 { incr w } 11 {} default { set w x } }\n"
     "set d [dict create a 1 b 2]\n"
     "dict set d c 3\n"
     "dict for {kk vv} $d { append t $kk$vv }\n"
     "dict incr d a\n"
     "struct point {x {y 0}}\n"
     "set p [point 3 4]\n"
     "set p(x) 5\n"
     "incr p(y)\n"
     "upvar 0 p alias\n"
     "set sq [lmap e {1 2 3} { expr {$e * $e} }]\n"
     "set u [string map {a b} [string toupper abc]][string range hello 1 3]\n"
     "set fm [format \"%5.2f %x %s\" 3.14159 255 $u]\n"
     "scan \"12 ab\" \"%d %s\" num word\n"
     "set so [lsort -integer -decreasing {3 1 2}][lsearch -exact {a b c} b]\n"
     "try { throw {A B} bad } trap {A} {msg opts} { set z [dict get $opts -errorcode] } finally { incr n }\n"
     "proc t {x} { try { if {$x} { throw {A B} bad } } trap {A} {m o} { error again } on ok {r} {} finally { set ::z 1 } }\n"
     "catch {t 1} m o\n"
     "catch {t 0}\n"
     "proc v {} { return -level 0 -code error -errorinfo I -errorcode {E F} -errorline 3 x }\n"
     "catch v m o\n"
     "set e $errorInfo\n"
     "set c list\n"
     "$c {*}$sq [info exists d] [info level] [lindex {a {b c}} 1 end]\n"
     "set h [list $g $n $k $w $t [dict get $d a] $p(x) $alias(y) $num $word $fm $so $z]\n"
     "puts done\n", true,  NULL,                                                    false, false},
    {"short.tcl",
     /* the short forms: comparisons that jump, operators with a constant, lindex of a constant index, llength, results not made */
     /* and the patterns of switch, eq and ne of the strings of the module */
     "proc s {a b l} { global g; set n 0; for {set i 0} {$i < $b} {incr i} { incr n [lindex $l end-1]; incr g }\n"
     "  if {$a > 2 && $n <= 1000 || !($a == $b)} { set f [expr {$a * 3 % 7 + 1.5}] }; lindex $l 1 }\n"
     "set g 0; set l {1 2 3}; s 3 4 $l; incr g 2; set h [lindex $l end]; if {$g < 10.5} { incr g $h }\n"
     "set x 2.5; set y [expr {$x * 2.0 + $x / 4.0 - 1.0}]; while {$y > 0.5} { set y [expr {$y - 1.25}] }\n"
     "if {\"abc\" lt \"abd\" && $g != 0} { append r yes }\n"
     "proc lb {at l} { switch $at { tick {set r 1} tock - again {set r 2} default {set r 3} }\n"
     "  list $r [expr {$at eq \"tock\"}] [expr {$at ne \"tick\"}] [llength $l] [llength $::gl] }\n"
     "set gl {a b c}; set lr [lb tock {1 2}][lb [string cat ti ck] $gl][llength $gl]\n"
     /* tailcall: at once through a link, by its name with {*}, and from a catch, called when the procedure ends */
     "proc ta {x {y 2}} { if {$x > 0} { tailcall tb [expr {$x - 1}] }; list $x $y }\n"
     "proc tb {x} { catch { tailcall ta $x 3 } m; return $m }\nproc tc {args} { tailcall {*}[list ta] {*}$args }\n"
     "set tr [list [ta 3] [tc 2] [catch {tailcall ta 1} m] $m]\n"
     /* a jump of a command in C to a procedure named by a word of the kind proc, and to one named when it runs */
     "proc ja {t} { if {$t eq {}} { jump jb }; catch { jump $t }; return ja }\nproc jb {} { return jb }\n"
     "set jr [list [ja {}] [ja jb] [catch {ja nosuch} m] $m]\n"
     "puts done\n", false, NULL,                                                    false, false},
    {"joined.tcl",
     /* the instructions run as one: integers, floats, elements of lists, locals that lead to other variables */
     "proc f {a b l} {\n"
     "  set r [expr {$a + $b}]; set r [expr {$a * $b}]; set r [expr {$a * $b + $a}]\n"
     "  set s [expr {($a + $b) * ($a - $b) - ($a * $b)}]\n"
     "  set s [expr {($a + 5) * ($a - 6) * ($a * 7) * ($a + 0.5) * ($a * 1.5)}]\n"
     "  set n 1; set s [expr {($n + 1) % $n}]; set s $r; incr n $n; set n 1; lset l $n 5\n"
     "  foreach e $l { set s [list $a $b [lindex $l $n] [expr {$a + [lindex $l $n]}]] }\n"
     "  if {$a * 2 < 1.5} { set s [string repeat ab 9] }; if {$a * 2 < $b} { set s $l }\n"
     "  return $s\n"
     "}\n"
     "proc u {x y} { upvar 1 $x a $y b; set a [expr {$a + $b}]; set b $a; set a [expr {$a * $b + $a}]; incr a $b }\n"
     "set k 2; f 1 $k [list 1 2 3]; f 2.5 1.5 [list 1 [string repeat x 9] 3 4]\n"
     "set v 3; set w 4; u v w; u k k\n"
     "puts done\n",
     false, NULL, false, false},
    {"locals.tcl",
     /* lset of a variable, lassign to locals, upvar by its instruction, operators with a local on the right, subcommands with numbers of their own */
     "proc f {l d {n 7}} {\n"
     "  lassign $l a b c; lassign {} a; lset l 0 $n; set r [lset l end [expr {(1 + 2) / $n - $n}]]\n"
     "  set x [expr {($n - 1) / $n}]; set y [expr {($n + 1) * $n}]; foreach e $l { lassign $e u v; append r $u$v }\n"
     "  dict incr d k; dict set d j $n; if {[dict exists $d j]} { append r [dict get $d j] }\n"
     "  list $r $x $y [string length $r] [string index $r 0] [string range $r 1 end]\n"
     "}\n"
     "proc g {name} { upvar 1 $name v; lset v 1 x; lassign $v v; return $v }\n"
     "set w {5 6 7}; lset w 1 y; set q [f {1 2 3} {k 1}]; g w\n"
     "puts done\n",
     false, NULL, false, false},
    {"time.tcl",
     /* after, the pauses, events, and commands in C of every kind of word */
     "proc tick {n args} { global ticks; incr ticks $n }\n"
     "set ticks 0\n"
     "after 5 { tick 1 }\n"
     "set id [after 10 { tick 100 }]\n"
     "after cancel $id\n"
     "after 0\n"
     "after next 3\n"
     "set w [after 2]\n"
     "snooze 2\n"
     "spin 2\n"
     "pins mode 3 output\n"
     "pins set 3 1\n"
     "pins on 4 rising {tick 1}\n"
     "pins set 4 1\n"
     "pins wait 3 any -timeout 5\n"
     "repeat 3 { incr ticks; if {$ticks > 50} break }\n"
     "set e [dbl {$ticks + 1}]\n"
     "set lb [label hi -pad 2 -color red -bold]\n"
     "set co [collect 1 2 3]\n"
     "poke v 7\n"
     "set pk [peek v]\n"
     "defer 3 { tick 10 }\n"
     "set mk [mask 0xff][mask $ticks]\n"
     "set sc [scale 1.5][scale 2 3.5][scale $ticks]\n"
     "set st [stats {1 2 5}]\n"
     "set di [dist {x 0 y 0} {x 3 y 4}]\n"
     "set pi [pick gamma][pick][pick alpha]\n"
     "catch {fail 3 boom} m\n"
     "stash [list a b]\n"
     "set un [unstash]\n"
     "watch ticks\n"
     "bump\n"
     "set tries 0\n"
     "retry { if {[incr tries] < 3} { error again } }\n"
     "pass { incr ticks } tagged\n"
     "button go -command { tick 1000 } -on {tick 2}\n"
     "lone only\n"
     "solo it\n"
     "proc later {} { after 1; snooze 1; return [pins get 3] }\n"
     "set lt [later]\n"
     "after 20\n"
     "set r [list $ticks $m $e $lb $co $pk $mk $sc $st $di $pi $un $lt]\n"
     "puts done\n", false, NULL,                                                    false, false},
    {"objects.tcl",
     /* references, the library of sensors, the variables and the structure of the program */
     "set a [thing make 1]\n"
     "thing named &n 2\n"
     "set l [list $a &n &main [thing make 3]]\n"
     "set tt [thing total $l]\n"
     "catch {thing named &n 4} m\n"
     "catch {thing value &gone} m\n"
     "set ei [thing either][thing main]\n"
     "thing during $a { set in [thing value $a] }\n"
     "dict set d $a x\n"
     "thing kill &n\n"
     "set s [sensor new 0]\n"
     "set sa [sensor all $s]\n"
     "sensor rate $s 10\n"
     "set md [sensor mode $s fast]\n"
     "sensor calibrate $s 3 -verbose\n"
     "sensor label $s hot\n"
     "sensor fault $s 1\n"
     "catch {sensor temperature $s} m o\n"
     "set ::keep [sensor open 3]\n"
     "set gd [gadgetof [gadget 2]]\n"
     "set dev(i8) -5\n"
     "incr dev(u16)\n"
     "set dev(s) abc\n"
     "set dev(f) 1.25\n"
     "set knob 7\n"
     "set gain 0.5\n"
     "set led 1\n"
     "set title ok\n"
     "set ch [changes]\n"
     "observe dev(i32)\n"
     "set dev(i32) 9\n"
     "set se [seen]\n"
     "unobserve\n"
     "upvar #0 dev(u8) u\n"
     "set u 3\n"
     "proc pd {} { global dev; return $dev(i16) }\n"
     "set r [list $tt $m $ei $in $sa $md $gd $ch $se [pd] $dev(s) $knob]\n"
     "puts done\n", true,  NULL,                                                    true,  false},
    {"names.tcl",
     /* variables by names known when it runs, fields, every operator, words from {*}, and the commands of strings, lists and dictionaries */
     "struct pt {x {y 0}}\n"
     "proc names {nm a b args} {\n"
     "    set $nm 1; incr $nm; append $nm x; lappend $nm y; set e [info exists $nm]; set k [lindex [set $nm] 0]\n"
     "    foreach w [set $nm] { append k $w }; unset $nm\n"
     "    set p [pt 1 2]; set p(x) 3; incr p(y); append p(x) z; lappend p(y) q; set q [info exists p(x)][llength $p(y)]\n"
     "    catch { unset p(x) }; set r [set loc 5]; append loc 6; lappend loc 7; set f [info exists loc]; unset loc\n"
     "    set v [expr {-$a + ~$b + !$a + +$b - $a ** 2 + $b / 3 + $b % 5 + ($a << 2) + ($b >> 1) + ($a <<< 3) + ($b >>> 1)}]\n"
     "    set v [expr {$v + ($a & $b) + ($a | $b) + ($a ^ $b) + ($a & 6) + ($a | 8) + ($a ^ 3) + ($a ** 3) + $a / 2 + $a % 3}]\n"
     "    set c [list [expr {$a == $b}] [expr {$a != $b}] [expr {$a < $b}] [expr {$a > $b}] [expr {$a <= $b}] [expr {$a >= $b}]]\n"
     "    lappend c [expr {$a == 4}] [expr {$a != 4}] [expr {$a < 4}] [expr {$a > 4}] [expr {$a <= 4}] [expr {$a >= 4}]\n"
     "    lappend c [expr {$nm eq $a}] [expr {$nm ne $a}] [expr {$nm lt $a}] [expr {$nm gt $a}] [expr {$nm le $a}] [expr {$nm ge $a}]\n"
     "    lappend c [expr {$nm eq \"z\"}] [expr {$nm ne \"z\"}] [expr {$nm lt \"z\"}] [expr {$nm gt \"z\"}] [expr {$nm le \"z\"}] [expr {$nm ge "
     "\"z\"}]\n"
     "    lappend c [expr {$a in $args}] [expr {$a ni $args}] [expr {$a in {1 2 3}}] [expr {$a ni {1 2 3}}] [expr {$a ** $b}]\n"
     "    lappend c [expr {$b % $a}] [expr {$a in 3}] [expr {$a ni 3}] [expr {$nm eq 4}] [expr {$nm ne 4}] [expr {$nm lt 4}]\n"
     "    lappend c [expr {$nm gt 4}] [expr {$nm le 4}] [expr {$nm ge 4}]\n"
     "    lappend c [expr {$a << $b}] [expr {$a >> $b}] [expr {$a <<< $b}] [expr {$a >>> $b}] [expr {double($a) / $b}] [expr {abs(-$a) + "
     "round(2.5)}]\n"
     "    return [list $e $k $q $r $f $v $c [llength $args]]\n"
     "}\n"
     "set g [pt 5]\n"
     "set g(x) 6; incr g(y); append g(x) 1; lappend g(y) 2; set ge [info exists g(x)][llength $g(y)][lindex $g(y) end]\n"
     "set nm gv; set $nm 1; incr $nm; append $nm x; lappend $nm y; set gx [info exists $nm][llength [set $nm]]; unset -nocomplain -- $nm\n"
     "catch {unset g(x)}\n"
     "set h 1; unset h; set ex [info exists h]\n"
     "proc up {n} { upvar 1 $n v; incr v }\n"
     "proc rr {} { set k 1; up k; catch { return 5 } m; foreach i {1 2 3} { catch { continue } }; return $m }\n"
     "set l {4 9 1 2}\n"
     "set out [list [names z {*}$l] [names q 3 5] [rr] [lindex {*}[list $l 1]] [scale {*}{1.5 2}] [collect {*}$l]]\n"
     "set c list; set dy [$c a b c]\n"
     "set s [string length abc][string index abc 1][string range abcdef 1 end-1][string first b abc][string last c abcc]\n"
     "append s [string match a* abc][string toupper ab][string tolower AB][string trim { a }][string repeat ab 2][string reverse abc]\n"
     "append s [string is integer 12][string compare a b][string equal a a][string replace abc 1 1 x][string cat a b]\n"
     "set li [linsert {a b} 1 x][lreplace {a b c} 1 1 y][lrange {a b c d} 1 2][lreverse {a b}][lrepeat 2 x][join {a b} -][split a,b ,]\n"
     "append li [concat {a b} c][lassign {1 2 3} la lb][lsearch -all {a b a} a][lsort -unique {b a b}]\n"
     "set l2 {1 2}; lset l2 0 x; lappend li $l2\n"
     "set d [dict create a 1 b {2 3}]\n"
     "set dd [dict get $d b][dict exists $d a][dict keys $d][dict values $d][dict size $d][dict merge $d {c 4}][dict replace $d a 5][dict remove $d "
     "a]\n"
     "dict append d a x; dict lappend d b 4; dict incr d c; dict unset d a\n"
     "set fs [format {%d %5s %-4x %c %e %g %%} 42 ab 255 65 1.5 0.25][scan {7 x} {%d %s} sa sb]\n"
     "upvar 0 d dalias; set da [dict size $dalias]\n"
     "set inf [info procs n*][info args names][info default names nm dv][info commands pt][info globals nm][info vars g*]\n"
     "set r [list $out $dy $s $li $dd $d $fs $sa $sb $da $inf $ge $gx $ex]\n"
     "puts done\n", false, NULL,                                                    true,  false},
    {"own.tcl",
     /* without lines and without the text: procedures no name reaches, called by their numbers, by tailcall too */
     "proc a {x {y 2}} { b [expr {$x + $y}] }\n"
     "proc b {z} { tailcall c $z 3 }\n"
     "proc c {p q} { return [expr {$p * $q}] }\n"
     "proc d {args} { return [llength $args] }\n"
     "proc t {} { return 42 }\n"
     "proc tw {w} { return $w }\n"
     "proc j {} { jump t; return no }\n"
     "proc jw {} { jump ::tw; return no }\n"
     "set r [list [a 1] [a 1 5] [d 1 2 3] [b 4] [d] [::c 2 3] [j] [catch jw m] $m]\n"
     "puts done\n", false, NULL,                                                    true,  false},
    {"user.tcl",
     /* the procedures, the struct and the global variables of a library, a callback that names one, one defined again */
     "set r [list [blink 4] [::blink 4 2 x y] [twice 21] $shared]\n"
     "set p [point 1]\n"
     "incr p(y)\n"
     "pins on 5 rising {tick 3}\n"
     "pins set 5 1\n"
     "after 1 { tick 2 }\n"
     "after 2\n"
     "proc twice {x} { expr {$x * 3} }\n"
     "lappend r [twice 2] [again 2] $ticks $p(y)\n"
     "puts done\n", true,
     "proc blink {pin {times 3} args} {\n"
     "    set r {}\n"
     "    for {set i 0} {$i < $times} {incr i} { lappend r [expr {$pin + $i}] }\n"
     "    return [list $r {*}$args]\n"
     "}\n"
     "proc twice {x} { expr {$x * 2} }\n"
     "proc again {x} { twice $x }\n"
     "proc tick {n args} { global ticks; incr ticks $n }\n"
     "struct point {x {y 0}}\n"
     "set shared 5\n"
     "set ticks 0\n",                                                               false, false},
    {"inst.tcl",
     /* instances: paths called before they are made and made by a library, subcommands laid out by the compiler and when they run, */
     /* by a path from a variable, by a callback and by a script of a button; paths left out and made in bodies inside bodies; an instance */
     /* destroyed with those under it, and by itself */
     "proc started {} { .status configure -text go -align right }\n"
     "label .status -text idle\n"
     "button .ok -text run -command started -wide\n"
     ".ok configure -text stop\n"
     ".ok invoke\n"
     "after 1\n"
     "make\n"
     "set w .lib.l\n"
     "$w configure -text by-name\n"
     "set r [list [.status cget -text] [.ok cget -wide] [text $w] [.lib children] [given]]\n"
     ".status configure -align left -text x\n"
     "notify 3 {.status configure -text}\n"
     "after 1\n"
     "row -pad 1 { label -text x; column .col -gap 2 { label .in; button } ; row }\n"
     ".in configure -text y\n"
     "lappend r [.col cget -gap] [depth]\n"
     "destroy .lib\n"
     ".status destroy\n"
     "puts done\n", true,  "proc make {} { frame .lib; label .lib.l -text lib }\n", false, true },
    {"class.tcl",
     /* classes: variables of the owner read and written, fields read, methods called by their numbers and through their tables */
     "oo::class create k {\n"
     "    variable mod tile x vy\n"
     "    constructor {} {set mod 3}\n"
     "    method tick {d} {incr mod; incr mod $d; set tile [expr {$mod + $x}]; set tile; return [info exists vy]}\n"
     "    method run {} {my tick 1; tailcall my rest}\n"
     "    method rest {} {my Hide}\n"
     "    method Hide {} {return $mod}\n"
     "}\n"
     "oo::class create j {superclass k; variable mod q; method rest {} {incr q; my run}}\n"
     "oo::define j export Hide\n"
     "set mod 1\n"
     "puts done\n", true,  NULL,                                                    false, false},
    {"oo.tcl",
     /* objects a script makes: of classes of the module with variables of any value, a constructor and a destructor, methods called */
     /* by the name of the object, by its reference and by my, through the table of the class, a base and a class below it, and of a */
     /* class in C, one held by an object of the module; destroyed, by name and by my, and a class named when the script runs */
     "oo::class create shape {\n"
     "    variable n log\n"
     "    constructor {{start 0}} {set n $start; set log {}}\n"
     "    destructor {lappend ::gone [my kind]}\n"
     "    method kind {} {return shape}\n"
     "    method step {{by 1}} {incr n $by; lappend log [my kind]; return $n}\n"
     "    method Peek {} {return $n}\n"
     "    method show {} {list [my Peek] $log}\n"
     "    method drop {} {set r $n; my destroy; return $r}\n"
     "}\n"
     "oo::class create box {\n"
     "    superclass shape\n"
     "    variable n w\n"
     "    constructor {} {set n 5; set w [meter new -scale 2]}\n"
     "    method kind {} {return box}\n"
     "    method weigh {k} {$w add $k}\n"
     "    method twice {} {my step; tailcall my step 2}\n"
     "}\n"
     "set gone {}\n"
     "set a [shape new 3]\n"
     "$a step\n"
     "shape create s1\n"
     "s1 step 4\n"
     "set b [box new]\n"
     "box create b2\n"
     "b2 weigh 3\n"
     "set r [list [$a show] [s1 show] [$b twice] [b2 kind] [catch {$a bogus} m] $m [catch {$b Peek} m] $m]\n"
     "meter create mm -unit x\n"
     "mm add 2\n"
     "set c shape\n"
     "set d [$c new 1]\n"
     "lappend r [$d step] [mm read] [s1 drop] [catch {s1 step} m] $m [reading mm]\n"
     "$a destroy\n"
     "$b destroy\n"
     "mm destroy\n"
     "lappend r $gone\n"
     "puts done\n", true,  NULL,                                                    false, false},
    {"below.tcl",
     /* classes below a class in C: the object in C made by next and at once, methods in C by my, next, the name and the places */
     /* of the table, words of {*} laid out when they run, self, next of methods, constructors and destructors of the module, and */
     /* the methods C calls; a constructor in C that fails and one that makes nothing */
     "oo::class create base_link {\n"
     "    superclass link\n"
     "    variable n seen\n"
     "    constructor {args} {set n 0; set seen {}; next {*}$args}\n"
     "    destructor {lappend ::gone [self]}\n"
     "    method send {t x} {incr n; my publish $t $x}\n"
     "    method sendall {args} {my publish {*}$args}\n"
     "    method on_message {topic payload} {lappend seen $topic}\n"
     "    method seen {} {list $n $seen}\n"
     "}\n"
     "oo::class create loud_link {\n"
     "    superclass base_link\n"
     "    constructor {} {next -port 2}\n"
     "    destructor {lappend ::gone loud; next}\n"
     "    method publish {t x} {next $t [string toupper $x]}\n"
     "    method on_message {topic payload} {next $topic $payload; lappend ::got $payload}\n"
     "}\n"
     "oo::class create plain_link {superclass link; method on_state {s} {lappend ::got $s}}\n"
     "oo::class create none_link {superclass link; constructor {} {set made no}}\n"
     "set gone {}\n"
     "set got {}\n"
     "set a [base_link new -host h]\n"
     "loud_link create b\n"
     "set c [plain_link new]\n"
     "$a send x 1\n"
     "b send y 2\n"
     "$a sendall z 3\n"
     "deliver $a t1 p1\n"
     "deliver b t2 p2\n"
     "call_link $c on_state up\n"
     "set r [list [$a sent] [b sent] [$c host] [catch {$a bogus} m] $m [catch {plain_link new -host down} m] $m]\n"
     "lappend r [catch {none_link new} m] $m [catch {$a sendall q} m] $m\n"
     "after 1 {lappend r [$a seen] [b seen] $got; $a destroy; b destroy; $c destroy; lappend r $gone [links]}\n"
     "puts done\n", true,  NULL,                                                    false, false},
    {"level.tcl",
     /* uplevel: scripts written as they are, bodies that find their variables by their names, with a command in C that runs a body */
     /* and an expression in one; a list, words joined, the levels in their forms, what a script ends with, and uplevel by its name */
     "proc up {} { uplevel 1 { set a 1; repeat 2 { incr a }; set e [dbl {$a + 1}] }; uplevel #0 set g 5; uplevel 1 [list incr a] }\n"
     "proc lv {} { set a 0; up; list $a $e [uplevel 0 {info level}] [uplevel 1 info level] }\n"
     "proc codes {} { list [catch {uplevel 1 {return r}} m] $m [catch {uplevel 0 break} m] [catch {uplevel #0 {error e}} m] $m }\n"
     "proc deep {} { uplevel 1 { uplevel 1 { set far 1 } } }\n"
     "proc mid {} { deep }\n"
     "set u uplevel\n"
     "set r [list [lv] [codes] [mid] $far $g [$u 0 [list set k 1]] [catch {uplevel 1 {set a}} m] $m [catch {uplevel #x {}} m] $m]\n"
     "puts done\n", true,  NULL,                                                    false, false},
    {"levels.tcl",
     /* the same without lines and without the text, its procedures called by their numbers */
     "proc up {} { uplevel 1 { set a 1; repeat 2 { incr a } }; uplevel #0 set g 5; uplevel 1 [list incr a] }\n"
     "proc lv {} { set a 0; up; list $a [uplevel 0 {info exists a}] [uplevel 1 info exists a] }\n"
     "proc deep {} { uplevel 1 { uplevel 1 { set far [one] } } }\n"
     "proc mid {} { deep }\n"
     "proc one {} { return 1 }\n"
     "set r [list [lv] [mid] $far $g [catch {uplevel 1 {set a}} m] $m]\n"
     "puts done\n", false, NULL,                                                    true,  false},
    {"late.tcl",
     /* words that are no plain text: commands Tcl runs uncompiled, scripts and expressions it evaluates when the command runs, */
     /* their errors caught, the commands of their texts quoted; lists of eval in one another, and eval called by tailcall */
     "proc lw {n} { set r {}; if \"\\$n > 0\\x20\" \"lappend r pos\\n\" else \"lappend r neg\\n\"; while 1 \"lappend r w\\nbreak\"\n"
     "    for \"set i 0\\n\" {$i < 2} \"incr i\\n\" \"lappend r \\$i\\n\"; foreach j {1 2} \"lappend r \\$j\\n\"\n"
     "    lappend r [catch \"set q 1\\nerror c\" m] $m [try \"set q 1\\nincr q\" finally {set f 1}] [expr {1 +} {[llength $r]}]; return $r }\n"
     "proc le {} { if 1 \"set q 1\\nerror e\" }\n"
     "proc lt {} { set c eval; tailcall $c [list le] }\n"
     "set r [list [lw 1] [lw -1] [catch {le} m o] [dict get $o -errorinfo] [catch {lt} m o] [dict get $o -errorinfo]]\n"
     "lappend r [eval [list eval [list eval [list set v 3]]]] [catch {eval [list eval [list le]]} m o] [dict get $o -errorinfo]\n"
     "puts done\n", true,  NULL,                                                    false, false},
};

#define NSCRIPTS (sizeof scripts / sizeof scripts[0])

/* the owner of class.tcl, which the descriptions of cmds and the interpreter both know */
static const char owner_text[] = "owner spoil_t params 3\nfield x vy\n";

static dgx_tcl_number_t spoil_get(void *owner, uint32_t field)
{
    (void)owner;
    return dgx_tcl_number_int((int32_t)field);
}

static const char *const      owner_fields[] = {"x", "vy"};
static const dgx_tcl_owner_t    spoil_owner    = {0, 3, 2, owner_fields, spoil_get, NULL};
static const dgx_tcl_commands_t owner_set    = {.owner = &spoil_owner};

/* ---- Running a module --------------------------------------------------- */

/* the output and the errors told: counted, and printed with -v for a module whole */
static unsigned told;
static bool     done_printed, loud;

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    if (len >= 4 && !memcmp(text, "done", 4)) done_printed = true;
    if (loud) fwrite(text, 1, len, stdout);
}

/* the last error told */
static char last_told[256];

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)info;
    told++;
    snprintf(last_told, sizeof last_told, "%s", message);
    if (loud) fprintf(stderr, "    %s:%d: %s\n", file, line, message);
}

static uint32_t fake_now;

static int64_t fake_uptime(void)
{
    return (int64_t)fake_now * 1000;
}

/* the stack of the scripts of after and of events: small, as on a chip */
#define AFTER_CELLS 48
/* steps for each call of dgx_tcl_step(), and the calls: a spoiled module that loops ends by them */
#define STEPS 400
#define CALLS 60

/*
 * What a try is, for a message when the sanitizer stops the program, or
 * the alarm does: AddressSanitizer calls the function of its death,
 * UndefinedBehaviorSanitizer is made to stop by abort().
 */
static char trying[160];

const char *__ubsan_default_options(void);
const char *__ubsan_default_options(void)
{
    return "print_stacktrace=1:abort_on_error=1";
}

static void tell(const char *head)
{
    if (write(2, head, strlen(head)) < 0 || write(2, trying, strlen(trying)) < 0 || write(2, "\n", 1) < 0) {
    }
}

static void tell_trying(void)
{
    tell("test_tcl_spoil: stopped while running ");
}

static void on_abort(int sig)
{
    tell("test_tcl_spoil: stopped while running ");
    signal(sig, SIG_DFL);
    raise(sig);
}

static void on_alarm(int sig)
{
    (void)sig;
    tell("test_tcl_spoil: no end in sight while running ");
    signal(SIGABRT, SIG_DFL);
    abort();
}

/* a module of a try */
typedef struct
{
    const uint8_t *bytes;
    size_t         size;
} piece_t;

/*
 * Loads the n modules in turn into an interpreter with both sets of
 * commands in C, each started with a stack of cells and stepped before the
 * next is loaded, then ends the interpreter: true when it gave all memory
 * back and let every object go. *loaded tells whether module spoiled was
 * loaded.
 */
static bool try_modules(const piece_t *mods, size_t n, size_t spoiled, uint32_t cells, bool inst, bool *loaded)
{
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = AFTER_CELLS, .uptime_us = fake_uptime, .output = put_out, .error = put_error};
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    fake_now     = 0;
    sensors_made = sensors_deleted = 0;
    dgx_tcl_init(&tcl, &config);
    bool ok = inst ? inst_add(&tcl, &istate) == DGX_TCL_OK
                   : cmds_add(&tcl, &state) == DGX_TCL_OK && dgx_tcl_add_commands(&tcl, &tsen_commands, NULL) == DGX_TCL_OK &&
                         dgx_tcl_add_commands(&tcl, &owner_set, NULL) == DGX_TCL_OK && obj_add(&tcl, &ostate) == DGX_TCL_OK;
    CHECK(ok);
    for (size_t m = 0; ok && m < n; m++) {
        bool in = dgx_tcl_load(&tcl, mods[m].bytes, mods[m].size, &unit) == DGX_TCL_OK;
        if (m == spoiled) *loaded = in;
        if (in && dgx_tcl_start(&tcl, &unit, cells) == DGX_TCL_OK)
            for (int i = 0; i < CALLS; i++) {
                int32_t wait = dgx_tcl_step(&tcl, fake_now, STEPS);
                if (wait < 0) break;
                fake_now += wait ? (uint32_t)wait : 1u;
            }
    }
    if (!inst) cmds_release(&tcl, &state);
    dgx_tcl_deinit(&tcl);
    if (inst) inst_release(&istate);
    bool clean = !memory.used && !memory.pages && cmds_things_made == cmds_things_freed && sensors_made == sensors_deleted &&
                 (!inst || istate.made == istate.freed) && (inst || (ostate.made == ostate.freed && ostate.links_made == ostate.links_freed));
    if (!clean)
        fprintf(stderr, "test_tcl_spoil: %s: %zu bytes%s not given back, things %d of %d let go, sensors %d of %d, nodes %d of %d\n", trying,
                memory.used, memory.pages ? " and pages" : "", cmds_things_freed, cmds_things_made, sensors_deleted, sensors_made, istate.freed,
                istate.made);
    memory.used  = 0;
    memory.pages = NULL;
    return clean;
}

/* ---- Spoiling ----------------------------------------------------------- */

/* the numbers of the random spoilings: the same each time */
static uint32_t seed = 0x2545f491u;

static uint32_t next_random(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

/* the ways a byte is changed: added to, flipped, or set */
typedef enum
{
    ADD,
    XOR,
    SET,
} way_t;

static const struct
{
    way_t   way;
    uint8_t v;
} changes[] = {
    {ADD, 1   },
    {ADD, 0xff},
    {XOR, 0x80},
    {XOR, 0x10},
    {XOR, 0x02},
    {SET, 0x00},
    {SET, 0xff}
};

#define CHANGES (sizeof changes / sizeof changes[0])

/* random spoilings of each module, of 1 to 3 bytes each */
#define RANDOM_TRIES 3000
static bool   every_value;
static size_t random_tries = RANDOM_TRIES;

/* the stacks the spoiled modules run on, in turn: many small, as a spoiled module meets the end of its stack sooner */
static const uint32_t stacks[] = {64, 24, 96, 40, 8};

typedef struct
{
    size_t tries, loaded, failed;
} tally_t;

/* the script being spoiled makes instances */
static bool spoiling_inst;

static void spoil_one(piece_t *mods, size_t n, size_t spoiled, tally_t *t)
{
    bool     loaded = false;
    uint32_t cells  = stacks[t->tries % (sizeof stacks / sizeof stacks[0])];
    t->tries++;
    alarm(20);
    if (!try_modules(mods, n, spoiled, cells, spoiling_inst, &loaded) && ++t->failed <= 5) CHECK(false);
    alarm(0);
    t->loaded += loaded;
}

/* a module of a text, compiled with the commands in C and the units given; NULL with the error told */
static uint8_t *compile(const char *name, const char *text, bool source, bool nolines, const dgxt_unit_t *const *units, uint32_t nunits, bool inst,
                        size_t *size)
{
    const dgxt_compile_opts_t opts = {.cmds = inst ? &icmds : &cmds, .source = source, .units = units, .nunits = nunits, .nolines = nolines};
    dgxt_source_t             src  = {name, text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, size, &err)) {
        fprintf(stderr, "%s:%u: %s\n", name, (unsigned)err.line, err.text);
        CHECK(false);
        return NULL;
    }
    return module;
}

/* module spoiled of the n spoiled in every way, byte by byte and a few bytes at once, the others whole */
static void spoil_bytes(const char *name, piece_t *mods, size_t n, size_t spoiled)
{
    const uint8_t *module = mods[spoiled].bytes;
    size_t         size   = mods[spoiled].size;
    /* a copy for each try, at an address divisible by 4 as a module must be */
    uint8_t *copy       = aligned_alloc(16, (size + 15) & ~(size_t)15);
    tally_t  t          = {0};
    mods[spoiled].bytes = copy;

    /* each byte changed in each way */
    for (size_t at = 0; at < size; at++)
        for (size_t w = 0; w < (every_value ? 256 : CHANGES); w++) {
            uint8_t v = every_value           ? (uint8_t)w
                      : changes[w].way == ADD ? (uint8_t)(module[at] + changes[w].v)
                      : changes[w].way == XOR ? (uint8_t)(module[at] ^ changes[w].v)
                                              : changes[w].v;
            if (v == module[at]) continue;
            memcpy(copy, module, size);
            copy[at] = v;
            snprintf(trying, sizeof trying, "%s with byte %zu changed from %u to %u", name, at, module[at], v);
            spoil_one(mods, n, spoiled, &t);
        }

    /* a few bytes at once */
    for (size_t r = 0; r < random_tries; r++) {
        memcpy(copy, module, size);
        int count = 1 + (int)(next_random() % 3);
        int len   = snprintf(trying, sizeof trying, "%s with random spoiling %zu:", name, r);
        for (int j = 0; j < count; j++) {
            size_t  at = next_random() % size;
            uint8_t v  = (uint8_t)next_random();
            copy[at]   = v;
            if (len > 0 && (size_t)len < sizeof trying) len += snprintf(trying + len, sizeof trying - (size_t)len, " byte %zu to %u", at, v);
        }
        spoil_one(mods, n, spoiled, &t);
    }
    if (verbose) printf("%s: %zu bytes, %zu tries, %zu loaded, %zu failed\n", name, size, t.tries, t.loaded, t.failed);
    /* most spoilings are refused, but not all: a changed constant or count still makes a module */
    CHECK(t.loaded > 0 && t.loaded < t.tries);
    mods[spoiled].bytes = module;
    free(copy);
}

static void spoil(size_t index)
{
    const script_t *sc = &scripts[index];
    piece_t         mods[2];
    size_t          n = 0;
    dgxt_unit_t     lib;
    bool            loaded;
    if (sc->library) {
        if (!(mods[n].bytes = compile("lib.tcl", sc->library, false, false, NULL, 0, sc->inst, &mods[n].size))) return;
        CHECK(dgxt_unit_open(&cmem, &lib, mods[n].bytes, mods[n].size, NULL));
        n++;
    }
    const dgxt_unit_t *units[] = {&lib};
    spoiling_inst              = sc->inst;
    if (!(mods[n].bytes = compile(sc->name, sc->text, sc->source, sc->nolines, units, sc->library ? 1 : 0, sc->inst, &mods[n].size))) {
        if (n) dgxt_free(&cmem, (void *)(uintptr_t)mods[0].bytes, mods[0].size);
        return;
    }
    n++;

    /* whole, it runs to its end without an error, and on every smaller stack it ends too, giving all back */
    snprintf(trying, sizeof trying, "%s whole", sc->name);
    told         = 0;
    done_printed = false;
    loud         = verbose;
    CHECK(try_modules(mods, n, n - 1, 300, sc->inst, &loaded) && loaded);
    loud = false;
    if (told || !done_printed) {
        fprintf(stderr, "test_tcl_spoil: %s whole: %u errors%s\n", sc->name, told, done_printed ? "" : ", and it did not end");
        CHECK(false);
    }
    for (uint32_t cells = 1; cells < 300; cells += cells < 64 ? 1 : 16) {
        snprintf(trying, sizeof trying, "%s whole on a stack of %u cells", sc->name, (unsigned)cells);
        CHECK(try_modules(mods, n, n - 1, cells, sc->inst, &loaded) && loaded);
    }

    spoil_bytes(sc->name, mods, n, n - 1);
    if (sc->library) spoil_bytes("lib.tcl", mods, n, 0);
    for (size_t m = 0; m < n; m++)
        dgxt_free(&cmem, (void *)(uintptr_t)mods[m].bytes, mods[m].size);
}

/* ---- Modules changed by hand -------------------------------------------- */

/*
 * A compiled module with an instruction or two put in place of others, as
 * only a module spoiled on purpose has them, the code of each block keeping
 * its size: what the check of the module refuses, or what the run tells.
 */

/* instruction nth, from 0, of op in block bi of module u, with its operand a when a is not UINT32_MAX: its address, or -1 */
static int32_t insn_nth(const dgxt_unit_t *u, uint32_t bi, uint8_t op, uint32_t a, int nth)
{
    const uint8_t *code = dgxt_unit_code(u, bi);
    dgxt_insn_t    in;
    for (uint32_t pc = 0; pc < u->blocks[bi].size && dgxt_insn_decode(code, u->blocks[bi].size, pc, &in); pc += in.len)
        if (in.op == op && (a == UINT32_MAX || in.a == a) && !nth--) return (int32_t)pc;
    return -1;
}

static int32_t insn_at(const dgxt_unit_t *u, uint32_t bi, uint8_t op, uint32_t a)
{
    return insn_nth(u, bi, op, a, 0);
}

/* the first operand of the instruction at pc of block bi */
static uint32_t insn_a(const dgxt_unit_t *u, uint32_t bi, int32_t pc)
{
    dgxt_insn_t in;
    CHECK(pc >= 0 && dgxt_insn_decode(dgxt_unit_code(u, bi), u->blocks[bi].size, (uint32_t)pc, &in));
    return in.a;
}

/* the module of a text whole, in memory of the heap at an address divisible by 4, opened in u */
static uint8_t *crafted_copy(const char *text, dgxt_unit_t *u, size_t *size)
{
    uint8_t *module = compile("crafted.tcl", text, true, false, NULL, 0, false, size);
    if (!module) return NULL;
    uint8_t *copy = aligned_alloc(16, (*size + 15) & ~(size_t)15);
    memcpy(copy, module, *size);
    dgxt_free(&cmem, module, *size);
    CHECK(dgxt_unit_open(&cmem, u, copy, *size, NULL));
    return copy;
}

/* runs a module changed by hand: whether it was loaded, the errors it told, and whether it printed done */
static bool run_crafted(const char *what, const uint8_t *module, size_t size, bool *loaded)
{
    piece_t piece = {module, size};
    snprintf(trying, sizeof trying, "%s", what);
    told         = 0;
    done_printed = false;
    last_told[0] = 0;
    bool clean   = try_modules(&piece, 1, 0, 300, false, loaded);
    CHECK(clean);
    return clean;
}

/* the error told was this one */
static bool told_was(const char *what, const char *want)
{
    if (told == 1 && strstr(last_told, want)) return true;
    fprintf(stderr, "test_tcl_spoil: %s: %u errors told, the last \"%s\", not \"%s\"\n", what, told, last_told, want);
    return false;
}

/*
 * my or next of a method in C, the subcommand of a class in C called for the object of a method, with the words of a
 * list: INVOKE_X of its name, as the compiler writes it. INVOKE of the name would read its link, a command in C, as a
 * procedure: the check refuses it.
 */
static void crafted_invoke_method(void)
{
    static const char text[] = "oo::class create plain {\n"
                               "    superclass link\n"
                               "    constructor {} {next -port 2}\n"
                               "    method pubo {args} {my publish -options {*}$args}\n"
                               "}\n"
                               "set a [plain new]\n"
                               "catch {$a pubo} m\n"
                               "$a destroy\n"
                               "puts done\n";
    dgxt_unit_t       u;
    size_t            size;
    bool              loaded;
    uint8_t          *copy = crafted_copy(text, &u, &size);
    if (!copy) return;
    /* the block of pubo, which calls the subcommand publish of the class in C so */
    uint32_t bi = 0, name = UINT32_MAX;
    for (; bi < u.head->nblocks && name == UINT32_MAX; bi++) {
        int32_t at = insn_at(&u, bi, DGXT_I_INVOKE_X, UINT32_MAX);
        if (at >= 0) name = insn_a(&u, bi, at);
    }
    bi--;
    CHECK(name != UINT32_MAX && u.names[name].kind == DGXT_NAME_METHOD && u.blocks[bi].size >= 8);
    if (name == UINT32_MAX) {
        free(copy);
        return;
    }
    uint8_t *code = copy + u.blocks[bi].code;
    /* the call as the compiler writes it, of the object alone, the rest of the code what nothing reaches */
    const uint8_t as_list[] = {DGXT_I_LOAD_L, 0, DGXT_I_LIST, 1, DGXT_I_INVOKE_X, (uint8_t)name, (uint8_t)(name >> 8), DGXT_I_DONE};
    memset(code, DGXT_I_PUSH_EMPTY, u.blocks[bi].size);
    memcpy(code, as_list, sizeof as_list);
    if (run_crafted("pubo of invoke.x", copy, size, &loaded)) CHECK(loaded && done_printed);
    /* INVOKE of the name, the object its word */
    const uint8_t plain[] = {DGXT_I_LOAD_L, 0, DGXT_I_INVOKE, (uint8_t)name, (uint8_t)(name >> 8), 1, DGXT_I_DONE};
    memset(code, DGXT_I_PUSH_EMPTY, u.blocks[bi].size);
    memcpy(code, plain, sizeof plain);
    if (run_crafted("pubo of invoke", copy, size, &loaded)) CHECK(!loaded && told_was("pubo of invoke", "bad command name"));
    free(copy);
}

/*
 * A method called by its number with another value first, as only a spoiled module calls it: my, next and self that
 * the code of the method names when it runs, as a text compiled then does, find no object of the class of the method
 * there, a reference of C or an object of another class, and say so.
 */
static void crafted_method_object(void)
{
    static const char        text[]    = "oo::class create b {method n {} {return b}}\n"
                                         "oo::class create c {\n"
                                         "    superclass b\n"
                                         "    method m {} {set cmd my; $cmd hello}\n"
                                         "    method n {} {set cmd next; $cmd}\n"
                                         "    method s {} {set cmd self; $cmd class}\n"
                                         "    method hello {} {return hi}\n"
                                         "    method call {} {list [my m] [my n] [my s]}\n"
                                         "}\n"
                                         "oo::class create d {method hello {} {return no}}\n"
                                         "set t [thing make 1]\n"
                                         "set e [d new]\n"
                                         "set o [c new]\n"
                                         "set r [list [$o m]]\n"
                                         "lappend r [$o n] [$o s]\n"
                                         "puts done\n";
    static const char *const methods[] = {"m", "n", "s"}, *const what[] = {"my", "next", "self"};
    dgxt_unit_t u;
    size_t      size;
    bool        loaded;
    uint8_t    *copy = crafted_copy(text, &u, &size);
    if (!copy) return;
    uint8_t *whole = malloc(size);
    memcpy(whole, copy, size);
    /* the variables t, e and o, which the script sets in that order; and m, n and s by their numbers, as call calls them */
    uint32_t vars[3], own[3] = {0}, call = UINT32_MAX;
    for (int i = 0; i < 3; i++)
        vars[i] = insn_a(&u, 0, insn_nth(&u, 0, DGXT_I_STORE_G_VOID, UINT32_MAX, i));
    for (uint32_t bi = 0; bi < u.head->nblocks; bi++)
        if (u.blocks[bi].kind == DGXT_BLOCK_PROC && insn_at(&u, bi, DGXT_I_LIST, 3) >= 0) call = bi;
    CHECK(call != UINT32_MAX);
    for (int i = 0; call != UINT32_MAX && i < 3; i++) {
        own[i] = insn_a(&u, call, insn_nth(&u, call, DGXT_I_INVOKE, UINT32_MAX, i));
        CHECK(u.names[own[i]].kind == DGXT_NAME_OWN);
    }
    /* each call of the script, load.g "o"; push.const "m"; invoke.dyn 2: the variable, then the method by its number */
    for (int i = 0; call != UINT32_MAX && i < 3; i++)
        for (int v = 0; v < 3; v++) {
            char name[64];
            memcpy(copy, whole, size);
            int32_t  pc   = insn_nth(&u, 0, DGXT_I_INVOKE_DYN, 2, i);
            uint8_t *code = copy + u.blocks[0].code;
            CHECK(pc >= 6 && code[pc - 6] == DGXT_I_LOAD_G && code[pc - 3] == DGXT_I_PUSH_CONST);
            if (pc < 6) continue;
            const uint8_t by_number[] = {
                DGXT_I_LOAD_G, (uint8_t)vars[v], (uint8_t)(vars[v] >> 8), DGXT_I_INVOKE, (uint8_t)own[i], (uint8_t)(own[i] >> 8), 1, DGXT_I_TRY_NUM};
            memcpy(code + pc - 6, by_number, sizeof by_number);
            snprintf(name, sizeof name, "%s of %s", methods[i], v == 0 ? "a thing" : v == 1 ? "an object of d" : "its object");
            if (!run_crafted(name, copy, size, &loaded)) continue;
            CHECK(loaded);
            if (v == 2) CHECK(!told && done_printed);
            else {
                char want[64];
                snprintf(want, sizeof want, "%s: %s", what[i], v == 0 ? "no object runs the method" : "the object is of no class of the method");
                CHECK(told_was(name, want));
            }
        }
    free(whole);
    free(copy);
}

static void read_descriptions(dgxt_tcmd_t *set, const char *name)
{
    static char          text[16384];
    FILE                *f = fopen(name, "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    if (!n || !dgxt_tcmd_read(set, name, text, n, &err)) {
        fprintf(stderr, "%s:%u: %s\n", name, (unsigned)err.line, n ? err.text : "cannot be read");
        exit(EXIT_FAILURE);
    }
}

int main(int argc, char **argv)
{
    long only    = -1;
    bool crafted = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v")) verbose = true;
        else if (!strcmp(argv[i], "-all")) every_value = true;
        else if (!strcmp(argv[i], "-crafted")) crafted = true;
        else if (!strcmp(argv[i], "-random") && i + 1 < argc) random_tries = strtoul(argv[++i], NULL, 10);
        else only = strtol(argv[i], NULL, 10);
    }
#if defined(__SANITIZE_ADDRESS__)
    __sanitizer_set_death_callback(tell_trying);
#endif
    signal(SIGALRM, on_alarm);
    signal(SIGABRT, on_abort);
    dgxt_tcmd_init(&cmds, &cmem);
    read_descriptions(&cmds, "cmds.tcmd");
    read_descriptions(&cmds, "sensor.tcmd");
    read_descriptions(&cmds, "obj.tcmd");
    dgxt_compile_error_t err;
    CHECK(dgxt_tcmd_read(&cmds, "owner", owner_text, sizeof owner_text - 1, &err));
    dgxt_tcmd_init(&icmds, &cmem);
    read_descriptions(&icmds, "inst.tcmd");
    if (only < 0 || crafted) {
        crafted_invoke_method();
        crafted_method_object();
    }
    for (size_t i = 0; i < NSCRIPTS && !crafted; i++)
        if (only < 0 || (size_t)only == i) spoil(i);
    dgxt_tcmd_free(&cmds);
    dgxt_tcmd_free(&icmds);
    CHECK(cmem.used == 0);
    (void)tell_trying;
    CHECK_DONE();
}

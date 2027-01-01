#!/bin/sh
# The options of dgx_tclc that a build of ESP-IDF gives, dgx_tcl_need() and
# dgx_tcl_commands() of project_include.cmake: what a module calls (-u), the
# warning of a command named only at run time and -k that answers it, the
# tables of -H and -T kept to the commands called, two descriptions of one
# command, the procedures of a module for a tool that packs it (-p), the
# warning of a variable nothing gives a value, files written only when what
# they hold changes, and an output refused when it is a file read or a
# folder.
#
#   check_build.sh dgx_tclc build-folder
set -e
TCLC=$1
OUT=$2/build-options
mkdir -p "$OUT"

fail() {
    echo "check_build.sh: $*" >&2
    exit 1
}

cat >"$OUT/named.tcl" <<'EOF2'
set c lsort
puts [$c {b a}]
light $c
EOF2
cat >"$OUT/other.tcmd" <<'EOF2'
prefix other_
command light set {on bool}
EOF2

# a name made at run time is warned of, at its line, unless -k names the commands it may call
"$TCLC" -c build.tcmd -u "$OUT/named.used" "$OUT/named.tcl" 2>"$OUT/named.err" || fail "named.tcl: $(cat "$OUT/named.err")"
grep -qF "named.tcl:2: warning: this command is named only when the script runs" "$OUT/named.err" || fail "no warning of \$c: $(cat "$OUT/named.err")"
"$TCLC" -c build.tcmd -u "$OUT/named.used" -k lsort "$OUT/named.tcl" 2>"$OUT/named.err" || fail "named.tcl with -k: $(cat "$OUT/named.err")"
[ ! -s "$OUT/named.err" ] || fail "a warning with -k: $(cat "$OUT/named.err")"
# a pause whose time is made at run time runs no script, and is no name made at run time
cat >"$OUT/pause.tcl" <<'EOF2'
set ms 5
after next $ms
after $ms
EOF2
"$TCLC" -c build.tcmd -u "$OUT/pause.used" "$OUT/pause.tcl" 2>"$OUT/pause.err" || fail "pause.tcl: $(cat "$OUT/pause.err")"
[ ! -s "$OUT/pause.err" ] || fail "a warning for a pause: $(cat "$OUT/pause.err")"
# -k names a command or a procedure: a name that is neither keeps nothing, and stops the build
cat >"$OUT/proc.tcl" <<'EOF2'
proc pressed {v} { puts $v }
set c pressed
$c 1
EOF2
"$TCLC" -c build.tcmd -u "$OUT/proc.used" -k pressed "$OUT/proc.tcl" 2>"$OUT/proc.err" || fail "proc.tcl with -k pressed: $(cat "$OUT/proc.err")"
[ ! -s "$OUT/proc.err" ] || fail "a warning with -k pressed: $(cat "$OUT/proc.err")"
"$TCLC" -c build.tcmd -u "$OUT/proc.used" -k "light set" "$OUT/proc.tcl" 2>"$OUT/proc.err" || fail "-k with a subcommand: $(cat "$OUT/proc.err")"
if "$TCLC" -c build.tcmd -u "$OUT/proc.used" -k lsrot "$OUT/proc.tcl" 2>"$OUT/proc.err"; then fail "-k took a name of nothing"; fi
grep -qF "dgx_tclc: -k lsrot, KEEP of dgx_tcl_need(): no command of the core or in C" "$OUT/proc.err" || fail "-k lsrot: $(cat "$OUT/proc.err")"

# a variable a procedure reads and nothing in it gives a value is warned of, once, with the name most like it
cat >"$OUT/unset.tcl" <<'EOF2'
const NEAR 90
proc near {x} {
    if {$x > $NEARR} {return 1}
    return $NEAR$NEARR
}
proc wide {width} { return [expr {$widht + 1}] }
proc none {} {
    # set total 1
    puts -total
    return ${total}
}
oo::class create Car {
    variable speed
    constructor {} { set speed 1 }
    method run {} { return $sped }
    method stop {} { set speed 0 }
}
puts $top
EOF2
"$TCLC" "$OUT/unset.tcl" 2>"$OUT/unset.err" || fail "unset.tcl: $(cat "$OUT/unset.err")"
sed "s|^$OUT/||" "$OUT/unset.err" >"$OUT/unset.txt"
cat >"$OUT/unset.want" <<'EOF2'
unset.tcl:3: warning: no value is given to the variable "NEARR" in this procedure; did you mean "NEAR"?
unset.tcl:6: warning: no value is given to the variable "widht" in this procedure; did you mean "width"?
unset.tcl:10: warning: no value is given to the variable "total" in this procedure
unset.tcl:15: warning: no value is given to the variable "sped" in this procedure; did you mean "speed"?
EOF2
sort -t: -k2n "$OUT/unset.txt" | cmp -s - "$OUT/unset.want" || fail "unset.tcl: $(cat "$OUT/unset.txt")"
# none of a variable that has a value, or may have one
cat >"$OUT/given.tcl" <<'EOF2'
proc fill {name} { upvar 1 $name a; set a 5 }
proc callee {} { fill x; return $x }
proc caller {} { uplevel 1 {set above 1} }
proc above {} { caller; return $above }
proc link {} { upvar 1 linked v; set v 1 }
proc linked {} { link; return $linked }
proc tail {} { tailcall set tailed 1 }
proc tailed {} { tail; return $tailed }
proc named {n} { set $n 1; return $gone }
proc text {s} { eval $s; return $gone }
proc scanned {n} { scan 1 %d $n; return $gone }
proc linkto {n} { upvar 1 v $n; return $gone }
proc globals {n} { global $n; return $gone }
proc lists {l} { foreach {a b} $l { puts $a$b }; lassign $l c d; return $c$d }
proc caught {} { catch { expr 1 } e o; try { expr 1 } on ok {r} { puts $r }; return $e$o }
proc dicts {d} { dict for {k v} $d { puts $k$v }; dict set all a 1; return $all }
proc others {} { global g; scan "1 2" "%d %d" p q; append t a; incr i; lappend l 1; return $g$p$q$t$i$l }
proc later {} { if {[info exists late]} { return $late }; if {0} { puts $low }; set low 1 }
proc escaped {} { puts \$cost }
oo::class create Lamp {
    variable on
    constructor {} { set on 1 }
    method get {} { return $on }
}
EOF2
"$TCLC" "$OUT/given.tcl" 2>"$OUT/given.err" || fail "given.tcl: $(cat "$OUT/given.err")"
[ ! -s "$OUT/given.err" ] || fail "a warning of a variable that may have a value: $(cat "$OUT/given.err")"

# a subcommand made at run time keeps every subcommand of the command
printf 'command light\ncore puts\n' | cmp -s - "$OUT/named.used" || fail "named.used: $(cat "$OUT/named.used")"

# eval of a text made at run time: warned of, eval kept for it, and concat to join several words
printf 'set s {puts a}\neval $s\neval puts $s\n' >"$OUT/eval.tcl"
"$TCLC" -u "$OUT/eval.used" "$OUT/eval.tcl" 2>"$OUT/eval.err" || fail "eval.tcl: $(cat "$OUT/eval.err")"
grep -q '^.*eval.tcl:2: warning: this command is named only when the script runs' "$OUT/eval.err" || fail "eval of a text made at run time is not warned of: $(cat "$OUT/eval.err")"
printf 'core concat\ncore eval\n' | cmp -s - "$OUT/eval.used" || fail "eval.used: $(cat "$OUT/eval.used")"

# uplevel: kept whenever a script calls it, with no warning for a script written as it is; one made at run time is
# warned of, and concat kept to join several words
printf 'proc p {} {uplevel 1 {set a 1}}\np\n' >"$OUT/level.tcl"
"$TCLC" -u "$OUT/level.used" "$OUT/level.tcl" 2>"$OUT/level.err" || fail "level.tcl: $(cat "$OUT/level.err")"
[ ! -s "$OUT/level.err" ] || fail "a warning for uplevel of a script written as it is: $(cat "$OUT/level.err")"
printf 'core uplevel\n' | cmp -s - "$OUT/level.used" || fail "level.used: $(cat "$OUT/level.used")"
printf 'set s {puts a}\nuplevel #0 $s\nuplevel #0 puts $s\n' >"$OUT/levels.tcl"
"$TCLC" -u "$OUT/levels.used" "$OUT/levels.tcl" 2>"$OUT/levels.err" || fail "levels.tcl: $(cat "$OUT/levels.err")"
grep -q '^.*levels.tcl:2: warning: this command is named only when the script runs' "$OUT/levels.err" ||
    fail "uplevel of a text made at run time is not warned of: $(cat "$OUT/levels.err")"
printf 'core concat\ncore uplevel\n' | cmp -s - "$OUT/levels.used" || fail "levels.used: $(cat "$OUT/levels.used")"
printf 'set s {puts a}\nuplevel $s $s\n' >"$OUT/levelx.tcl"
"$TCLC" -u "$OUT/levelx.used" "$OUT/levelx.tcl" 2>/dev/null || fail "levelx.tcl"
printf 'core concat\ncore uplevel\n' | cmp -s - "$OUT/levelx.used" || fail "levelx.used: $(cat "$OUT/levelx.used")"
# one word after {*} may be a level and several words of a script: concat is kept for them
printf 'proc f {args} { uplevel {*}$args }\nproc g {} { f 1 set a 5; set a }\ng\n' >"$OUT/levele.tcl"
"$TCLC" -u "$OUT/levele.used" "$OUT/levele.tcl" 2>/dev/null || fail "levele.tcl"
printf 'core concat\ncore uplevel\n' | cmp -s - "$OUT/levele.used" || fail "levele.used: $(cat "$OUT/levele.used")"
"$TCLC" -T "$OUT/leveled.c" -u "$OUT/level.used"
grep -qF "[DGXT_CORE_UPLEVEL] = dgxt_core_uplevel," "$OUT/leveled.c" || fail "uplevel is not kept: $(cat "$OUT/leveled.c")"

# rename: kept when a script calls it, as any command of the core
printf 'proc a {} {}\nrename a b\nb\n' >"$OUT/rename.tcl"
"$TCLC" -u "$OUT/rename.used" "$OUT/rename.tcl" 2>"$OUT/rename.err" || fail "rename.tcl: $(cat "$OUT/rename.err")"
printf 'core rename\n' | cmp -s - "$OUT/rename.used" || fail "rename.used: $(cat "$OUT/rename.used")"

# trace: kept when a script calls it, as any command of the core
printf 'proc t {args} {}\ntrace add variable x write t\nset x 1\n' >"$OUT/trace.tcl"
"$TCLC" -u "$OUT/trace.used" "$OUT/trace.tcl" 2>"$OUT/trace.err" || fail "trace.tcl: $(cat "$OUT/trace.err")"
printf 'core trace\n' | cmp -s - "$OUT/trace.used" || fail "trace.used: $(cat "$OUT/trace.used")"

# a command and the subcommands the compiler writes calls of are kept together, whichever the scripts call; lassign and
# lset compiled in place are kept for the scripts compiled at run time
printf 'puts [dict get {a 1} a]\nputs [string toupper a]\nproc p {l} {lassign $l a b; lset l 0 $b; return $l$a}\nputs [p {1 2}]\n' >"$OUT/sub.tcl"
"$TCLC" -u "$OUT/sub.used" "$OUT/sub.tcl" 2>"$OUT/sub.err" || fail "sub.tcl: $(cat "$OUT/sub.err")"
"$TCLC" -T "$OUT/subd.c" -u "$OUT/sub.used"
for fn in "DICT] = dgxt_cmd_dict" "DICT_GET] = dgxt_cmd_dict_get" "STRING] = dgxt_cmd_string" "STRING_LENGTH] = dgxt_cmd_string_length" \
    "LASSIGN] = dgxt_cmd_lassign" "LSET] = dgxt_cmd_lset"; do
    grep -qF "[DGXT_CORE_$fn," "$OUT/subd.c" || fail "$fn is not kept: $(cat "$OUT/subd.c")"
done

# binary: kept when a script calls it, as any command of the core
printf 'binary scan [binary format c 1] c x\n' >"$OUT/binary.tcl"
"$TCLC" -u "$OUT/binary.used" "$OUT/binary.tcl" 2>"$OUT/binary.err" || fail "binary.tcl: $(cat "$OUT/binary.err")"
printf 'core binary\n' | cmp -s - "$OUT/binary.used" || fail "binary.used: $(cat "$OUT/binary.used")"

# int64_t: kept when a script calls the command, or the function of expr, and by no other expression
printf 'puts [int64_t 5]\n' >"$OUT/wide1.tcl"
printf 'set n 5\nset n [expr {int64_t($n) + 1}]\n' >"$OUT/wide2.tcl"
printf 'set n 5\nset n [expr {int($n) + 1}]\n' >"$OUT/wide3.tcl"
for i in 1 2 3; do "$TCLC" -u "$OUT/wide$i.used" "$OUT/wide$i.tcl" || fail "wide$i.tcl"; done
grep -qx "core int64_t" "$OUT/wide1.used" && grep -qx "core int64_t" "$OUT/wide2.used" || fail "int64_t is not kept: $(cat "$OUT/wide2.used")"
grep -q "int64_t" "$OUT/wide3.used" && fail "int64_t is kept for a script that does not call it: $(cat "$OUT/wide3.used")"

# and when a script calls uptime with a unit, which may give one
printf 'set t [uptime]\nputs [uptime diff us [uptime] $t]\n' >"$OUT/wide4.tcl"
printf 'set l {since us}\nputs [uptime {*}$l [uptime]]\n' >"$OUT/wide5.tcl"
printf 'set t [uptime]\nputs [uptime since $t]\n' >"$OUT/wide6.tcl"
printf 'puts [uptime us]\n' >"$OUT/wide7.tcl"
for i in 4 5 6 7; do "$TCLC" -u "$OUT/wide$i.used" "$OUT/wide$i.tcl" || fail "wide$i.tcl"; done
grep -qx "core int64_t" "$OUT/wide4.used" && grep -qx "core int64_t" "$OUT/wide5.used" || fail "int64_t is not kept for uptime with a unit: $(cat "$OUT/wide4.used" "$OUT/wide5.used")"
grep -qx "core int64_t" "$OUT/wide7.used" || fail "int64_t is not kept for uptime us: $(cat "$OUT/wide7.used")"
grep -q "int64_t" "$OUT/wide6.used" && fail "int64_t is kept for uptime without a unit: $(cat "$OUT/wide6.used")"

# the table of -H holds the commands -u lists, every one with -k ALL, every one without -u
"$TCLC" -c build.tcmd -u "$OUT/one.used" build.tcl
"$TCLC" -H build.tcmd -u "$OUT/one.used" -o "$OUT/one_tcl"
grep -qF "const dgx_tcl_commands_t light_commands = {commands, 4, NULL, 0, NULL, NULL};" "$OUT/one_tcl.c" || fail "the table of one.used: $(grep commands "$OUT/one_tcl.c")"
grep -q "adapt_light_off" "$OUT/one_tcl.c" && fail "light off, which build.tcl does not call, has its adapter"
grep -q "dgx_tcl_status_t light_off(" "$OUT/one_tcl.h" || fail "the header lacks the function of light off"
"$TCLC" -H build.tcmd -u "$OUT/named.used" -o "$OUT/named_tcl"
grep -qF "light_commands = {commands, 5, NULL, 0, NULL, NULL};" "$OUT/named_tcl.c" || fail "light \$c does not keep every subcommand"
"$TCLC" -H build.tcmd -u "$OUT/one.used" -k ALL -o "$OUT/all_tcl"
grep -qF "light_commands = {commands, 5, classes, 1, NULL, NULL};" "$OUT/all_tcl.c" || fail "-k ALL does not keep every command and class"
"$TCLC" -H build.tcmd -u "$OUT/one.used" -k CORE -o "$OUT/core_tcl"
grep -qF "light_commands = {commands, 4, NULL, 0, NULL, NULL};" "$OUT/core_tcl.c" || fail "-k CORE keeps a command in C"
printf 'core puts\n' >"$OUT/none.used"
"$TCLC" -H build.tcmd -u "$OUT/none.used" -o "$OUT/none_tcl"
grep -qF "const dgx_tcl_commands_t light_commands = {NULL, 0, NULL, 0, NULL, NULL};" "$OUT/none_tcl.c" || fail "a set none of whose commands is called"

# -T: the core commands kept, and the set by its function, with no ctx, or left to the program
"$TCLC" -T "$OUT/table.c" -c build.tcmd -i light_add -u "$OUT/one.used"
grep -qF "[DGXT_CORE_PUTS] = dgxt_core_puts," "$OUT/table.c" || fail "puts is not kept: $(cat "$OUT/table.c")"
grep -q "DGXT_CORE_LSORT" "$OUT/table.c" && fail "lsort is kept: $(cat "$OUT/table.c")"
grep -q "DGXT_CORE_UPLEVEL" "$OUT/table.c" && fail "uplevel is kept in a build that does not call it: $(cat "$OUT/table.c")"
grep -q "DGXT_CORE_RENAME" "$OUT/table.c" && fail "rename is kept in a build that does not call it: $(cat "$OUT/table.c")"
grep -q "DGXT_CORE_TRACE" "$OUT/table.c" && fail "trace is kept in a build that does not call it: $(cat "$OUT/table.c")"
grep -q "DGXT_CORE_BINARY" "$OUT/table.c" && fail "binary is kept in a build that does not call it: $(cat "$OUT/table.c")"
grep -qF "{&light_commands, light_add}," "$OUT/table.c" || fail "the set by its function: $(cat "$OUT/table.c")"
"$TCLC" -T "$OUT/plain.c" -c build.tcmd -u "$OUT/one.used"
grep -qF "{&light_commands, NULL}," "$OUT/plain.c" || fail "the set with no ctx: $(cat "$OUT/plain.c")"
"$TCLC" -T "$OUT/manual.c" -c build.tcmd -n -u "$OUT/one.used"
grep -qF "const dgxt_build_t dgxt_build = {NULL, 0, NULL, &dgxt_class_ops, NULL, NULL, NULL};" "$OUT/manual.c" || fail "the set the program adds: $(cat "$OUT/manual.c")"
"$TCLC" -T "$OUT/unused.c" -c build.tcmd -u "$OUT/none.used"
grep -qF "const dgxt_build_t dgxt_build = {NULL, 0, NULL, NULL, NULL, NULL, NULL};" "$OUT/unused.c" || fail "a set none of whose commands is called is added"
"$TCLC" -T "$OUT/every.c" -c build.tcmd -u "$OUT/one.used" -k ALL
grep -qF "[DGXT_CORE_LSORT] = dgxt_cmd_lsort," "$OUT/every.c" || fail "-k ALL does not keep lsort"
# what runs the fields of an owner: kept for a set with an owner, a module with a class with variables, and the core whole; else
# left out; and what runs the classes: kept for a module with classes and the core whole
grep -qF "const dgxt_build_t dgxt_build = {sets, 1, NULL, &dgxt_class_ops, NULL, NULL, NULL};" "$OUT/table.c" ||
    fail "a build with no owner keeps the fields of one, or one with a class leaves the classes out: $(grep dgxt_build "$OUT/table.c")"
printf 'prefix own_\nowner o_t params 2\nfield x\ncommand frame\n' >"$OUT/own.tcmd"
"$TCLC" -T "$OUT/own.c" -c build.tcmd -c "$OUT/own.tcmd" -u "$OUT/one.used"
grep -qF "&dgxt_owner_ops, &dgxt_class_ops, NULL, NULL, NULL};" "$OUT/own.c" || fail "a set with an owner leaves its fields out: $(grep dgxt_build "$OUT/own.c")"
printf 'oo::class create k {variable a; method p {} {incr a}}\n' >"$OUT/class_used.tcl"
"$TCLC" -u "$OUT/class.used" "$OUT/class_used.tcl" || fail "class_used.tcl"
[ "$(cat "$OUT/class.used")" = "$(printf 'classes\nowner')" ] || fail "class.used: $(cat "$OUT/class.used")"
"$TCLC" -T "$OUT/classed.c" -c build.tcmd -u "$OUT/class.used"
grep -qF "const dgxt_build_t dgxt_build = {NULL, 0, &dgxt_owner_ops, &dgxt_class_ops, NULL, NULL, NULL};" "$OUT/classed.c" ||
    fail "a class leaves the fields or the classes out: $(grep dgxt_build "$OUT/classed.c")"
printf 'oo::class create k {method p {} {}}\n' >"$OUT/bare_used.tcl"
"$TCLC" -u "$OUT/bare.used" "$OUT/bare_used.tcl" || fail "bare_used.tcl"
[ "$(cat "$OUT/bare.used")" = "classes" ] || fail "bare.used: $(cat "$OUT/bare.used")"
"$TCLC" -T "$OUT/corefields.c" -c build.tcmd -u "$OUT/none.used" -k CORE
grep -qF "const dgxt_build_t dgxt_build = {NULL, 0, &dgxt_owner_ops, &dgxt_class_ops, &dgxt_object_ops, &dgxt_cbase_ops, &dgxt_call_ops};" "$OUT/corefields.c" ||
    fail "the core whole leaves the fields or the classes out: $(grep dgxt_build "$OUT/corefields.c")"

# the core whole, as a firmware with the compiler on the chip keeps it, and the set as the modules call it
"$TCLC" -T "$OUT/core.c" -c build.tcmd -i light_add -u "$OUT/one.used" -k CORE
grep -qF "[DGXT_CORE_LSORT] = dgxt_cmd_lsort," "$OUT/core.c" || fail "-k CORE does not keep lsort"
grep -qF "{&light_commands, light_add}," "$OUT/core.c" || fail "-k CORE drops the set: $(cat "$OUT/core.c")"

# one command in two files of descriptions: an error that names both
if "$TCLC" -H build.tcmd -c "$OUT/other.tcmd" -o "$OUT/twice" 2>"$OUT/twice.err"; then fail "-H took a command described twice"; fi
grep -qF "command \"light set\" is described in both" "$OUT/twice.err" || fail "a command described twice: $(cat "$OUT/twice.err")"
grep -qF "other.tcmd" "$OUT/twice.err" && grep -qF "build.tcmd" "$OUT/twice.err" || fail "the files of a command described twice: $(cat "$OUT/twice.err")"
if "$TCLC" -T "$OUT/twice.c" -c build.tcmd -c "$OUT/other.tcmd" 2>/dev/null; then fail "-T took a command described twice"; fi

# an enum of numbers and a constant of another file of descriptions, in either order of the files: for the module, for
# the header and the C file of each, for the table of -T, and for the file as it was in an earlier version
cat >"$OUT/engine.tcmd" <<'EOF2'
prefix tcl_eng_
const BASE 7
enum event file
enum talk {HI 1} {BYE 2}
command send {e event}
EOF2
cat >"$OUT/game.tcmd" <<'EOF2'
prefix game_
const NEXT [expr {$BASE + 1}]
command strike {who enum kid guard} {e event} {-t talk 1}
command tell {t talk} {args args event}
declare note {t talk}
EOF2
grep -v -e tell -e NEXT "$OUT/game.tcmd" | sed 's/ {-t talk 1}//' >"$OUT/game_old.tcmd"
printf 'enum event run hit\nproc a {} {strike kid hit -t BYE; tell BYE run hit; send hit; tell $NEXT}\n' >"$OUT/shared.tcl"
E="-c $OUT/engine.tcmd" G="-c $OUT/game.tcmd"
"$TCLC" $E $G -u "$OUT/shared.used" -o "$OUT/shared1.dgxt" "$OUT/shared.tcl" || fail "an enum of a file before"
"$TCLC" $G $E -o "$OUT/shared2.dgxt" "$OUT/shared.tcl" || fail "an enum of a file after"
cmp -s "$OUT/shared1.dgxt" "$OUT/shared2.dgxt" || fail "the order of the descriptions changes the module"
"$TCLC" -T "$OUT/shared.c" $G $E -u "$OUT/shared.used" || fail "-T with an enum of another file"
grep -qF "{&game_commands, NULL}," "$OUT/shared.c" || fail "-T leaves the set out: $(cat "$OUT/shared.c")"
"$TCLC" -H "$OUT/game.tcmd" $E -O "$OUT/game_old.tcmd" -o "$OUT/game_tcl" || fail "-H with an enum of another file"
grep -qF "game_strike(dgx_tcl_call_t *call, game_who_t who, int32_t e, int32_t t);" "$OUT/game_tcl.h" &&
    grep -qF "#define GAME_NEXT 8" "$OUT/game_tcl.h" || fail "game_tcl.h: $(cat "$OUT/game_tcl.h")"
if grep -qi "bye\|base\|event" "$OUT/game_tcl.h"; then fail "game_tcl.h has what the other file describes"; fi
"$TCLC" -H "$OUT/engine.tcmd" -o "$OUT/engine_tcl"
cp "$OUT/engine_tcl.h" "$OUT/engine_alone.h"
"$TCLC" -H "$OUT/engine.tcmd" $G -o "$OUT/engine_tcl" || fail "-H of the file whose enum another uses"
cmp -s "$OUT/engine_tcl.h" "$OUT/engine_alone.h" || fail "the header of a file changes with the others"
printf 'prefix level_\nconst TOP [expr {$BASE * 2}]\n' >"$OUT/level.tcmd"
"$TCLC" -H "$OUT/level.tcmd" $G $E -o "$OUT/level_tcl" || fail "-H of constants with an enum of a file after"
[ "$(grep -c '^#define' "$OUT/level_tcl.h")" = 1 ] && grep -qF "#define LEVEL_TOP 14" "$OUT/level_tcl.h" || fail "level_tcl.h: $(cat "$OUT/level_tcl.h")"
printf 'enum event {A 1}\n' >"$OUT/again.tcmd"
if "$TCLC" -H "$OUT/again.tcmd" $E -o "$OUT/again" 2>/dev/null; then fail "members for an enum of files"; fi
printf 'command z {e nosuch}\n' >"$OUT/nosuch.tcmd"
if "$TCLC" -H "$OUT/game.tcmd" -c "$OUT/nosuch.tcmd" $E -o "$OUT/no" 2>"$OUT/nosuch.err"; then fail "a word of no enum taken"; fi
[ "$(grep -c . "$OUT/nosuch.err")" = 1 ] && grep -qF 'nosuch.tcmd:1: bad kind "nosuch"' "$OUT/nosuch.err" || fail "nosuch.err: $(cat "$OUT/nosuch.err")"

# the subcommands of a class: -u writes those a module calls as instance lines, and the table of -H keeps them alone
cat >"$OUT/ui.tcmd" <<'EOF2'
prefix ui_
type widget {void *}
class label widget
options label {-text any}
command label {path new label} @label
instance label configure @label {given given}
instance label cget {option @label}
EOF2
printf 'label .l -text a\n.l configure -text b\n' >"$OUT/ui.tcl"
"$TCLC" -c "$OUT/ui.tcmd" -u "$OUT/ui.used" "$OUT/ui.tcl" 2>"$OUT/ui.err" || fail "ui.tcl: $(cat "$OUT/ui.err")"
printf 'command label\ninstance label configure\n' | cmp -s - "$OUT/ui.used" || fail "ui.used: $(cat "$OUT/ui.used")"
"$TCLC" -H "$OUT/ui.tcmd" -u "$OUT/ui.used" -o "$OUT/ui_tcl"
grep -qF "adapt_ui_label_configure" "$OUT/ui_tcl.c" || fail "label configure, which ui.tcl calls, has no adapter"
grep -q "adapt_ui_label_cget" "$OUT/ui_tcl.c" && fail "label cget, which ui.tcl does not call, has its adapter"
grep -qF "const dgx_tcl_class_t ui_label_class = {\"label\", &ui_widget_type, subs_label, 1, NULL, NULL, 0};" "$OUT/ui_tcl.c" || fail "the class: $(grep _class "$OUT/ui_tcl.c")"
grep -q "dgx_tcl_status_t ui_label_cget(" "$OUT/ui_tcl.h" || fail "the header lacks the function of label cget"
# a subcommand made at run time keeps every subcommand of the class; -k keeps one, or the class whole
printf 'label .l\nset s cget\n.l $s -text\n' >"$OUT/uiany.tcl"
"$TCLC" -c "$OUT/ui.tcmd" -u "$OUT/uiany.used" "$OUT/uiany.tcl" 2>"$OUT/uiany.err" || fail "uiany.tcl: $(cat "$OUT/uiany.err")"
printf 'command label\ninstance label\n' | cmp -s - "$OUT/uiany.used" || fail "uiany.used: $(cat "$OUT/uiany.used")"
"$TCLC" -H "$OUT/ui.tcmd" -u "$OUT/uiany.used" -o "$OUT/uiany_tcl"
grep -qF "subs_label, 2, NULL, NULL, 0};" "$OUT/uiany_tcl.c" || fail "a subcommand made at run time does not keep every subcommand"
"$TCLC" -H "$OUT/ui.tcmd" -u "$OUT/ui.used" -k "label cget" -o "$OUT/uikeep_tcl"
grep -qF "subs_label, 2, NULL, NULL, 0};" "$OUT/uikeep_tcl.c" || fail "-k \"label cget\" does not keep it"
printf 'core puts\n' >"$OUT/uinone.used"
"$TCLC" -H "$OUT/ui.tcmd" -u "$OUT/uinone.used" -k label -o "$OUT/uiclass_tcl"
grep -qF "subs_label, 2, NULL, NULL, 0};" "$OUT/uiclass_tcl.c" && grep -qF "ui_commands = {commands, 1, classes, 1, NULL, NULL};" "$OUT/uiclass_tcl.c" ||
    fail "-k label does not keep the command and the class whole: $(grep -e _class -e _commands "$OUT/uiclass_tcl.c")"
"$TCLC" -H "$OUT/ui.tcmd" -u "$OUT/uinone.used" -o "$OUT/uinone_tcl"
grep -qF "ui_commands = {NULL, 0, NULL, 0, NULL, NULL};" "$OUT/uinone_tcl.c" || fail "a class nothing of which is called is in the set"
"$TCLC" -c "$OUT/ui.tcmd" -u "$OUT/ui.used" -k "label cget" -k label "$OUT/ui.tcl" 2>"$OUT/ui.err" || fail "-k of a class: $(cat "$OUT/ui.err")"

# a class of objects in C: -u writes its constructor a module calls, and what runs the objects; -H keeps the constructor and the methods
# called, and -T what runs the objects; a module of a class of objects of its own needs that too, and one with no objects leaves it out
cat >"$OUT/meter.tcmd" <<'EOF2'
prefix me_
type meter {void *}
class meter meter
constructor meter {-scale int 1}
instance meter add {n int}
instance meter read
EOF2
printf 'meter create m -scale 2\nm add 1\n' >"$OUT/meter.tcl"
"$TCLC" -c "$OUT/meter.tcmd" -u "$OUT/meter.used" "$OUT/meter.tcl" 2>"$OUT/meter.err" || fail "meter.tcl: $(cat "$OUT/meter.err")"
printf 'constructor meter\ninstance meter add\nobjects\n' | cmp -s - "$OUT/meter.used" || fail "meter.used: $(cat "$OUT/meter.used")"
"$TCLC" -H "$OUT/meter.tcmd" -u "$OUT/meter.used" -o "$OUT/meter_tcl"
grep -qF "const dgx_tcl_class_t me_meter_class = {\"meter\", &me_meter_type, subs_meter, 1, ctor_meter, NULL, 0};" "$OUT/meter_tcl.c" ||
    fail "the class of objects: $(grep _class "$OUT/meter_tcl.c")"
grep -q "dgx_tcl_status_t me_meter_new(dgx_tcl_call_t \*call, int32_t scale);" "$OUT/meter_tcl.h" || fail "the header lacks the constructor"
"$TCLC" -H "$OUT/meter.tcmd" -u "$OUT/uinone.used" -o "$OUT/meternone_tcl"
grep -qF "me_commands = {NULL, 0, NULL, 0, NULL, NULL};" "$OUT/meternone_tcl.c" || fail "a class of objects none of which is made is in the set"
"$TCLC" -T "$OUT/meter.c" -c "$OUT/meter.tcmd" -u "$OUT/meter.used"
grep -qF "const dgxt_build_t dgxt_build = {sets, 1, NULL, NULL, &dgxt_object_ops, NULL, NULL};" "$OUT/meter.c" ||
    fail "a module that makes objects of a class in C leaves them out: $(grep dgxt_build "$OUT/meter.c")"
"$TCLC" -T "$OUT/meterkeep.c" -c "$OUT/meter.tcmd" -u "$OUT/uinone.used" -k meter
grep -qF "&dgxt_object_ops, &dgxt_cbase_ops, NULL};" "$OUT/meterkeep.c" || fail "-k of a class of objects leaves them out: $(grep dgxt_build "$OUT/meterkeep.c")"
printf 'oo::class create k {variable a; method p {} {incr a}}\nk new\n' >"$OUT/oo_used.tcl"
"$TCLC" -u "$OUT/oo.used" "$OUT/oo_used.tcl" || fail "oo_used.tcl"
[ "$(cat "$OUT/oo.used")" = "$(printf 'classes\nobjects')" ] || fail "oo.used: $(cat "$OUT/oo.used")"
# the listing gives the object a method takes first, which has no name, as a local without one
"$TCLC" -S "$OUT/oo_used.tcl" >"$OUT/oo.S" 2>&1 || fail "-S of oo_used.tcl: $(tail -3 "$OUT/oo.S")"
grep -q '^proc 0 "p": block [0-9]*, params -$' "$OUT/oo.S" || fail "-S of a method: $(grep '^proc' "$OUT/oo.S")"
"$TCLC" -T "$OUT/oo.c" -c build.tcmd -u "$OUT/oo.used"
grep -qF "const dgxt_build_t dgxt_build = {NULL, 0, NULL, &dgxt_class_ops, &dgxt_object_ops, NULL, NULL};" "$OUT/oo.c" ||
    fail "a module of objects of its classes leaves the classes or the objects out, or keeps the fields: $(grep dgxt_build "$OUT/oo.c")"

# a class of a module below a class in C: -u writes the class it is below, -T keeps what runs such classes, and the methods C
# calls when that class has lines callback; -H writes the lines in the table of the class
cat >"$OUT/link.tcmd" <<'EOF2'
prefix li_
type link {void *}
class link link
constructor link {-host any}
instance link publish {topic any} {text any}
callback link on_message topic payload
EOF2
printf 'oo::class create s {superclass link; method on_message {t p} {my publish $t $p}}\ns new\n' >"$OUT/link.tcl"
"$TCLC" -c "$OUT/link.tcmd" -u "$OUT/link.used" "$OUT/link.tcl" 2>"$OUT/link.err" || fail "link.tcl: $(cat "$OUT/link.err")"
printf 'below link\nclasses\nconstructor link\ninstance link publish\nobjects\n' | cmp -s - "$OUT/link.used" || fail "link.used: $(cat "$OUT/link.used")"
"$TCLC" -T "$OUT/link.c" -c "$OUT/link.tcmd" -u "$OUT/link.used"
grep -qF "const dgxt_build_t dgxt_build = {sets, 1, NULL, &dgxt_class_ops, &dgxt_object_ops, &dgxt_cbase_ops, &dgxt_call_ops};" "$OUT/link.c" ||
    fail "a class below a class in C with lines callback leaves them out: $(grep dgxt_build "$OUT/link.c")"
"$TCLC" -T "$OUT/meterbelow.c" -c "$OUT/meter.tcmd" -u "$OUT/meter.used"
grep -qF "&dgxt_object_ops, NULL, NULL};" "$OUT/meterbelow.c" || fail "objects of a class in C keep the classes below it: $(grep dgxt_build "$OUT/meterbelow.c")"
"$TCLC" -H "$OUT/link.tcmd" -u "$OUT/link.used" -o "$OUT/link_tcl"
grep -qF "static const char *const calls_link_words[] = {\"topic\", \"payload\"};" "$OUT/link_tcl.c" &&
    grep -qF "{\"on_message\", calls_link_words + 0, 2}," "$OUT/link_tcl.c" && grep -qF "ctor_link, calls_link, 1};" "$OUT/link_tcl.c" ||
    fail "the lines callback in the table of the class: $(grep -e calls_ -e _class "$OUT/link_tcl.c")"

# the procedures of a module for a tool that packs it: a list of Tcl a line each, the name, its number and its locals, a loop foreach
# taking two; a name quoted as an element of a list is, one with a newline by backslashes, so it stays on its line
cat >"$OUT/procs.tcl" <<'EOF2'
proc a {} {}
proc {b c} {x} { foreach y {1 2} {} }
proc "d\ne" {} {}
proc #f {} {}
EOF2
"$TCLC" -p "$OUT/procs.txt" "$OUT/procs.tcl" || fail "procs.tcl"
[ "$(cat "$OUT/procs.txt")" = "$(printf '%s\n' 'a 0 0' '{b c} 1 4' 'd\ne 2 0' '{#f} 3 0')" ] || fail "procs.txt: $(cat "$OUT/procs.txt")"
# the classes follow the procedures: a line for each class, its methods, its variables in the owner and its fields; a module
# without lines keeps neither the names of the methods nor that of the class, which -p gives all the same
cat >"$OUT/class.tcl" <<'EOF2'
proc tick {} {}
oo::class create {k j} {
    variable mod tile {hp max}
    constructor {} {set mod 3; set {hp max} -2}
    method run {} {my Rest}
    method Rest {} {}
}
oo::class create sub {superclass {k j}; variable mod q; method Rest {} {}}
EOF2
"$TCLC" -l "$OUT/class.lines" -p "$OUT/class.txt" "$OUT/procs.tcl" "$OUT/class.tcl" || fail "class.tcl"
[ "$(cat "$OUT/class.txt")" = "$(printf '%s\n' 'a 0 0' '{b c} 1 4' 'd\ne 2 0' '{#f} 3 0' 'tick 4 0' 'run 5 0' 'Rest 6 0' 'Rest 7 0' \
    'class {k j} 0 {}' 'method {k j} run 5 1' 'method {k j} Rest 6 0' 'variable {k j} mod 0 3' 'variable {k j} tile 1 0' \
    'variable {k j} {hp max} 2 -2' 'class sub 1 {k j}' 'method sub run 5 1' 'method sub Rest 7 0' 'variable sub mod 0 3' \
    'variable sub tile 1 0' 'variable sub {hp max} 2 -2' 'variable sub q 3 0')" ] || fail "class.txt: $(cat "$OUT/class.txt")"

# fields of an owner that no file describes stop a compiling, as they stop -H
printf 'field x\n' >"$OUT/fields.tcmd"
if "$TCLC" -c "$OUT/fields.tcmd" "$OUT/class.tcl" 2>"$OUT/fields.err"; then fail "fields with no owner compiled"; fi
grep -qF "$OUT/fields.tcmd: the lines field describe the fields of an owner, which no line owner describes" "$OUT/fields.err" ||
    fail "fields with no owner: $(cat "$OUT/fields.err")"
"$TCLC" -H "$OUT/fields.tcmd" -o "$OUT/fields_tcl" 2>"$OUT/fields.err" && fail "fields with no owner made"
grep -qF "$OUT/fields.tcmd: the lines field describe the fields of an owner, which no line owner describes" "$OUT/fields.err" ||
    fail "fields with no owner, -H: $(cat "$OUT/fields.err")"

# a file that would hold what it holds is not written again: a build sees nothing changed
"$TCLC" -c build.tcmd -o "$OUT/module.dgxt" build.tcl
for f in one.used one_tcl.c one_tcl.h table.c module.dgxt; do
    touch -t 200001010000 "$OUT/$f"
done
"$TCLC" -c build.tcmd -u "$OUT/one.used" -o "$OUT/module.dgxt" build.tcl
"$TCLC" -H build.tcmd -u "$OUT/one.used" -o "$OUT/one_tcl"
"$TCLC" -T "$OUT/table.c" -c build.tcmd -i light_add -u "$OUT/one.used"
for f in one.used one_tcl.c one_tcl.h table.c module.dgxt; do
    [ -z "$(find "$OUT/$f" -newermt 2001-01-01)" ] || fail "$f was written again with the same bytes"
done
ls "$OUT"/*.new >/dev/null 2>&1 && fail "files .new left behind"

# an output that is a file read, by its name or another, or a folder, is refused, and stays as it was
IN=$OUT/inputs
rm -rf "$IN"
mkdir -p "$IN/folder"
cp build.tcl build.tcmd "$IN/"
IN=$(cd "$IN" && pwd)
TCLC_PATH=$(cd "$(dirname "$TCLC")" && pwd)/$(basename "$TCLC")
refused() {
    what=$1
    shift
    if (cd "$IN" && "$TCLC_PATH" "$@") 2>"$IN/err"; then fail "$what: written over"; fi
    grep -qF "$what: is a" "$IN/err" || fail "$what: $(cat "$IN/err")"
}
ln -s build.tcl "$IN/link.tcl"
ln -s build.tcmd "$IN/hdr.h"
printf 'puts 1\n' >"$IN/two.tcl"
(cd "$IN" && "$TCLC_PATH" -c build.tcmd -u one.used -o lib.dgxt build.tcl)
refused build.tcl -c build.tcmd -o build.tcl build.tcl
refused link.tcl -c build.tcmd -o link.tcl build.tcl
refused build.tcmd -c build.tcmd -o build.tcmd build.tcl
refused build.tcl -c build.tcmd -l build.tcl build.tcl
refused build.tcl -c build.tcmd -p build.tcl build.tcl
refused build.tcl -c build.tcmd -u build.tcl build.tcl
refused folder -c build.tcmd -o folder build.tcl
refused build.tcmd -T build.tcmd -c build.tcmd -i light_add
refused one.used -T one.used -c build.tcmd -i light_add -u one.used
refused hdr.h -H build.tcmd -o hdr
refused lib.dgxt -c build.tcmd -m lib.dgxt -o lib.dgxt two.tcl
cmp -s build.tcl "$IN/build.tcl" && cmp -s build.tcmd "$IN/build.tcmd" || fail "an input changed"
[ -d "$IN/folder" ] || fail "the folder was replaced"
ls "$IN"/*.new >/dev/null 2>&1 && fail "files .new left behind"
echo "check_build.sh: ok"

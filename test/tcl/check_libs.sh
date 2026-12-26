#!/bin/sh
# Modules that call the procedures of other modules, through the tools: a
# module dgx_tclc compiles with a library given by -m, the errors of -m; and
# the lines of dgx_tclsh, each a module that calls what the lines before it
# defined, and the scripts of after that run while it waits for a line; and
# files and lines whose ends are CR LF or a CR alone.
#
#   check_libs.sh dgx_tclc dgx_tclsh build-folder
set -e
TCLC=$1
TCLSH=$2
OUT=$3/libs
mkdir -p "$OUT"

fail() {
    echo "check_libs.sh: $*" >&2
    exit 1
}

cat >"$OUT/lib.tcl" <<'EOF'
proc blink {pin {times 3} args} { return "blink $pin $times [llength $args]" }
proc twice {x} { expr {$x * 2} }
struct point {x {y 0}}
EOF
cat >"$OUT/user.tcl" <<'EOF'
puts [blink 4]
set p [point 1]
puts [twice $p(x)]
EOF
"$TCLC" -o "$OUT/lib.dgxt" "$OUT/lib.tcl"

# without the library its procedures are unknown commands
if "$TCLC" "$OUT/user.tcl" 2>"$OUT/user.err"; then fail "user.tcl compiled without its library"; fi
grep -qF "user.tcl:1: invalid command name \"blink\"" "$OUT/user.err" || fail "user.tcl without its library: $(cat "$OUT/user.err")"

# with it, the module made says which procedures it calls
"$TCLC" -m "$OUT/lib.dgxt" -S -o "$OUT/user.dgxt" "$OUT/user.tcl" >"$OUT/user.lst"
grep -qxF 'calls proc "blink": 2 parameters, 1 optional, and args' "$OUT/user.lst" || fail "the listing of user.tcl: $(cat "$OUT/user.lst")"
grep -qxF 'calls proc "twice": 1 parameter' "$OUT/user.lst" || fail "the listing of user.tcl: $(cat "$OUT/user.lst")"

# a file that is no module, and a module of the library's own errors
if "$TCLC" -m "$OUT/lib.tcl" "$OUT/user.tcl" 2>"$OUT/notmodule.err"; then fail "-m took a text"; fi
grep -qF "lib.tcl: not a module this compiler can read: not a module" "$OUT/notmodule.err" || fail "-m of a text: $(cat "$OUT/notmodule.err")"
# a library of another format: 1 is older than any a compiler reads
cp "$OUT/lib.dgxt" "$OUT/old.dgxt"
printf '\001\000' | dd of="$OUT/old.dgxt" bs=1 seek=4 conv=notrunc 2>/dev/null
if "$TCLC" -m "$OUT/old.dgxt" "$OUT/user.tcl" 2>"$OUT/old.err"; then fail "-m took a module of format 1"; fi
grep -qF "old.dgxt: the module is too old, of format 1, and this compiler makes format " "$OUT/old.err" || fail "-m of an old module: $(cat "$OUT/old.err")"
if "$TCLC" -m "$OUT/missing.dgxt" "$OUT/user.tcl" 2>/dev/null; then fail "-m took a file that is not there"; fi
if "$TCLC" -H cmds.tcmd -m "$OUT/lib.dgxt" 2>/dev/null; then fail "-H took -m"; fi

# the lines of dgx_tclsh: a procedure and a struct of a line before, a procedure defined again with other parameters
printf '%s\n' 'proc f {a {b 2}} { expr {$a + $b} }' 'puts [f 1]' 'struct pt {x {y 7}}' 'set p [pt 3]' 'puts $p(y)' \
    'proc f {a b c} { return three }' 'puts [f 1 2 3]' 'puts [catch {f 1} m]$m' 'proc g {} { return g }' 'puts [g]' |
    "$TCLSH" >"$OUT/lines.out" 2>"$OUT/lines.err" || fail "the lines of dgx_tclsh: $(cat "$OUT/lines.err")"
printf '3\n7\nthree\n1wrong # args: should be "f a b c"\ng\n' | cmp -s - "$OUT/lines.out" || fail "the lines of dgx_tclsh give: $(cat "$OUT/lines.out")"

# the scripts of after that a line starts run while dgx_tclsh waits for the next line, on time, and those still waiting
# when the input ends run then, as at the end of a file
(echo 'after 300 {puts later}; after 1500 {puts last}'; sleep 1; echo 'puts now') | "$TCLSH" >"$OUT/after.out" 2>"$OUT/after.err" ||
    fail "after at the prompt of dgx_tclsh: $(cat "$OUT/after.err")"
printf '%s\n' later now last | cmp -s - "$OUT/after.out" || fail "after at the prompt of dgx_tclsh gives: $(cat "$OUT/after.out")"
# a line that calls a procedure no line before has defined is an error when the call runs, and the next lines go on
if printf '%s\n' 'puts [h]' 'puts after' | "$TCLSH" >"$OUT/unknown.out" 2>"$OUT/unknown.err"; then fail "dgx_tclsh took an unknown command"; fi
grep -qxF 'invalid command name "h"' "$OUT/unknown.err" || fail "an unknown command in dgx_tclsh: $(cat "$OUT/unknown.err")"
grep -qxF 'after' "$OUT/unknown.out" || fail "the line after an unknown command in dgx_tclsh: $(cat "$OUT/unknown.out")"
# a class is defined in a file compiled whole, there by a file given to dgx_tclsh; a line, which goes once it has run, would keep
# none: oo::class create and oo::define there are errors of compiling, and the next lines go on
printf '%s\n' 'oo::class create k {method m {} {return km}}' 'puts [[k new] m]' >"$OUT/class.tcl"
"$TCLSH" "$OUT/class.tcl" >"$OUT/class.out" 2>"$OUT/class.err" || fail "a class in a file of dgx_tclsh: $(cat "$OUT/class.err")"
grep -qxF 'km' "$OUT/class.out" || fail "a class in a file of dgx_tclsh gives: $(cat "$OUT/class.out")"
if printf '%s\n' 'oo::class create k {method m {} {return km}}' 'oo::define k method n {} {}' 'puts after' |
    "$TCLSH" >"$OUT/classline.out" 2>"$OUT/classline.err"; then fail "dgx_tclsh took a class in a line"; fi
printf '%s\n' 'oo::class is not taken in a line: a class is defined in a file, which is compiled whole' \
    'oo::define is not taken in a line: a class is defined in a file, which is compiled whole' |
    cmp -s - "$OUT/classline.err" || fail "a class in a line of dgx_tclsh: $(cat "$OUT/classline.err")"
grep -qxF 'after' "$OUT/classline.out" || fail "the line after a class in dgx_tclsh: $(cat "$OUT/classline.out")"
# lines are a command once their text is whole, as tclsh reads them: a brace open inside a word of a whole text is its error,
# and the next lines run; a brace open in the text waits for its end, an error before it or not, and nothing of it runs
if printf '%s\n' 'puts one' 'if 1 "set x \{"' 'puts two' 'set x [expr {1 +}]; proc p {} {' '  puts inside' '}' 'puts three' |
    "$TCLSH" >"$OUT/whole.out" 2>"$OUT/whole.err"; then fail "dgx_tclsh took lines with errors"; fi
printf '%s\n' one two three | cmp -s - "$OUT/whole.out" || fail "the lines of whole texts in dgx_tclsh give: $(cat "$OUT/whole.out")"
printf '%s\n' 'missing close-brace' 'missing operand at _@_' 'in expression "1 +_@_"' |
    cmp -s - "$OUT/whole.err" || fail "the errors of whole texts in dgx_tclsh: $(cat "$OUT/whole.err")"
# a file written with CR LF at the ends of its lines, as an editor of Windows or git with autocrlf leaves it, and one with a
# CR alone: read as tclsh reads a file, the ends are LF, so a backslash before one goes on with the line, a word that goes
# over lines has no CR in it, and a comment that ends in a backslash takes the next line. The same lines typed to dgx_tclsh.
printf '%s\r\n' 'set l [list a \' '   b]' 'puts [llength $l]' 'set b "x' 'y"' 'puts [string length $b]' 'set c {p' 'q}' \
    'puts [string length $c]' '# a comment \' 'puts continued' 'puts end' >"$OUT/crlf.tcl"
printf '%s\n' 2 3 3 end >"$OUT/crlf.want"
"$TCLSH" "$OUT/crlf.tcl" >"$OUT/crlf.out" 2>&1 || fail "a file with CR LF in dgx_tclsh: $(cat "$OUT/crlf.out")"
cmp -s "$OUT/crlf.want" "$OUT/crlf.out" || fail "a file with CR LF in dgx_tclsh gives: $(cat "$OUT/crlf.out")"
"$TCLSH" <"$OUT/crlf.tcl" >"$OUT/crlf.out" 2>&1 || fail "lines with CR LF in dgx_tclsh: $(cat "$OUT/crlf.out")"
cmp -s "$OUT/crlf.want" "$OUT/crlf.out" || fail "lines with CR LF in dgx_tclsh give: $(cat "$OUT/crlf.out")"
"$TCLC" -o "$OUT/crlf.dgxt" "$OUT/crlf.tcl" 2>"$OUT/crlf.err" || fail "dgx_tclc of a file with CR LF: $(cat "$OUT/crlf.err")"
printf 'puts [llength [list a \\\rb]]\rputs two\r' >"$OUT/cr.tcl"
"$TCLSH" "$OUT/cr.tcl" >"$OUT/cr.out" 2>&1 || fail "a file with CR in dgx_tclsh: $(cat "$OUT/cr.out")"
printf '%s\n' 2 two | cmp -s - "$OUT/cr.out" || fail "a file with CR in dgx_tclsh gives: $(cat "$OUT/cr.out")"
echo "check_libs.sh: ok"

#!/bin/sh
# dgx_tclc -l and -w: a module without its tables of lines, smaller than the
# one with them, the file of its tables, and the error the module gives, as
# test_tcl_lines writes it, turned back into the chain of the module with
# lines, each place then as file:line: with the text of its line; a file
# that is no table of lines, and -w with options of compiling.
#
#   check_lines.sh dgx_tclc test_tcl_lines build-folder
set -e
TCLC=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
TEST=$2
OUT=$3/lines
mkdir -p "$OUT"

fail() {
    echo "check_lines.sh: $*" >&2
    exit 1
}

"$TEST" "$OUT" >/dev/null || fail "test_tcl_lines $OUT failed"
# compiled where the script lies, so that the module names it as the test does
(cd "$OUT" && "$TCLC" -o main.dgxt -l main.lines main.tcl && "$TCLC" -o lines.dgxt main.tcl) || fail "main.tcl does not compile"
cmp -s "$OUT/main.dgxt" "$OUT/chip.dgxt" || fail "dgx_tclc -l makes another module than the one the test ran"
[ "$(wc -c <"$OUT/main.dgxt")" -lt "$(wc -c <"$OUT/lines.dgxt")" ] || fail "the module without lines is not smaller"
head -n 1 "$OUT/main.lines" | grep -q "^dgxt-lines 1 $(wc -c <"$OUT/main.dgxt")\$" || fail "main.lines: $(head -n 1 "$OUT/main.lines")"
# mean, which no name reaches when the module runs, has none in the module
"$TCLC" -S -l "$OUT/listed.lines" "$OUT/main.tcl" | grep -q 'proc, .*main.tcl, code at 0x' || fail "the listing names no offset of the code"
grep -q '^block 0x[0-9a-f]* [0-9]* proc [0-9]* [0-9]* - 4:mean$' "$OUT/listed.lines" || fail "the table names no procedure mean: $(grep proc "$OUT/listed.lines")"

# -p names the procedures the module leaves the names out of
(cd "$OUT" && "$TCLC" -l p.lines -p procs.txt main.tcl) || fail "-p with -l failed"
grep -q '^mean 0 ' "$OUT/procs.txt" || fail "-p: $(cat "$OUT/procs.txt")"

# the error turned back: the chain with lines, then each place in the file with its text
{
    cat "$OUT/debug.txt"
    printf '%s\n' 'main.tcl:3: return [expr {$sum / [llength $values]}]' 'main.tcl:5: puts [mean {}]'
} >"$OUT/want.txt"
"$TCLC" -w "$OUT/main.lines" "$OUT/chip.txt" >"$OUT/where.txt" || fail "-w failed"
cmp -s "$OUT/want.txt" "$OUT/where.txt" || fail "-w gives: $(cat "$OUT/where.txt")"
"$TCLC" -w "$OUT/main.lines" <"$OUT/chip.txt" >"$OUT/where.txt" || fail "-w from the standard input failed"
cmp -s "$OUT/want.txt" "$OUT/where.txt" || fail "-w from the standard input gives: $(cat "$OUT/where.txt")"
# a table given twice is read once; a text without places is copied as it is
"$TCLC" -w "$OUT/main.lines" -w "$OUT/main.lines" "$OUT/debug.txt" >"$OUT/where.txt" || fail "-w of a text with lines failed"
cmp -s "$OUT/debug.txt" "$OUT/where.txt" || fail "-w changes a text with lines: $(cat "$OUT/where.txt")"

# a file that is no table of lines is refused, with the line it fails at
printf 'dgxt-lines 1 288\nblock nonsense\n' >"$OUT/bad.lines"
if "$TCLC" -w "$OUT/bad.lines" "$OUT/chip.txt" 2>"$OUT/bad.err" >/dev/null; then fail "-w took a file that is no table of lines"; fi
grep -qF "bad.lines: no table of lines of dgx_tclc: line 2" "$OUT/bad.err" || fail "bad.lines: $(cat "$OUT/bad.err")"
if "$TCLC" -w "$OUT/main.lines" -o "$OUT/x.dgxt" "$OUT/chip.txt" 2>/dev/null; then fail "-w took -o"; fi
exit 0

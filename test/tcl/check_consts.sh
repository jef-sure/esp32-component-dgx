#!/bin/sh
# Constants and enums across the files of a module: each file its own
# constant of a name and its own members of an enum, as dgx_tclc -p tells
# them; the constants of the descriptions in every file; and no command
# const or enum among those a module calls.
#
#   check_consts.sh dgx_tclc build-folder
set -e
TCLC=$1
OUT=$2/consts
mkdir -p "$OUT"
"$TCLC" -c cmds.tcmd -c consts.tcmd -u "$OUT/used.txt" -p "$OUT/procs.txt" -S -o "$OUT/m.dgxt" consts/guard.tcl consts/prince.tcl >"$OUT/listing.txt"
if ! cmp -s consts/procs.txt "$OUT/procs.txt"; then
    echo "check_consts.sh: dgx_tclc -p gives" >&2
    cat "$OUT/procs.txt" >&2
    exit 1
fi
# the value of tick in each procedure is that of its own file: a push of 1 in guard, of 2 in prince
for p in "guard 1" "prince 2"; do
    set -- $p
    if ! sed -n "/^block .* proc \"$1\"/,/^block /p" "$OUT/listing.txt" | grep -qE "push\.int +$2\$"; then
        echo "check_consts.sh: tick in $1 is not $2:" >&2
        cat "$OUT/listing.txt" >&2
        exit 1
    fi
done
# the members, numbers written in the calls when compiling: lamp HIGH -mood alert is lamp 1 4, lamp LOW -mood jump lamp 0 1
for want in '"lamp" 0 (1 4)' '"lamp" 0 (0 1)'; do
    if ! grep -qF "$want" "$OUT/listing.txt"; then
        echo "check_consts.sh: no call $want:" >&2
        cat "$OUT/listing.txt" >&2
        exit 1
    fi
done
# const and enum leave nothing a module calls
if grep -qwE 'const|enum' "$OUT/used.txt"; then
    echo "check_consts.sh: the module calls $(cat "$OUT/used.txt")" >&2
    exit 1
fi
# without descriptions: a command that finds a variable by its name when it runs takes no constant, and enum names no
# enum of files there is none of
fails() {
    printf '%s\n' "$1" >"$OUT/e.tcl"
    if "$TCLC" -o "$OUT/e.dgxt" "$OUT/e.tcl" 2>"$OUT/e.err"; then
        echo "check_consts.sh: \"$1\" was taken" >&2
        exit 1
    fi
    if ! grep -qF "$2" "$OUT/e.err"; then
        echo "check_consts.sh: \"$1\" gives \"$(cat "$OUT/e.err")\", not \"$2\"" >&2
        exit 1
    fi
}
fails 'const a 1; proc p {} { scan 12 %d a }' '"a" is a constant, which a command that finds a variable by its name when it runs cannot take'
fails 'const a 1; lassign {7 8} a' '"a" is a constant, which a command that finds a variable by its name when it runs cannot take'
fails 'const a 1; proc p {} { dict set a k v }' '"a" is a constant, which a command that finds a variable by its name when it runs cannot take'
fails 'enum mood a b' 'enum: no enum "mood" is described whose members a file gives: enum mood file'
echo "check_consts.sh: ok"

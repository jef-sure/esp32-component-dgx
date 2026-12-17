#!/bin/sh
# examples/tcl_host, a program in C that runs a script, built by its own
# Makefile with the flags of the tests, and what it prints. The memory it
# held, its last line, depends on how the interpreter lays its memory out,
# so only that the line is there is checked.
#
#   check_example.sh build-folder
set -e
OUT=$(cd "$1" && pwd)/example
EXAMPLE=../../examples/tcl_host
${MAKE:-make} -C $EXAMPLE BUILD="$OUT"
"$OUT/thermostat" "$OUT/thermostat.dgxt" >"$OUT/thermostat.out"
grep -q '^the scripts held [0-9]* bytes at most$' "$OUT/thermostat.out" || {
    echo "check_example.sh: no memory at the end: $(cat "$OUT/thermostat.out")" >&2
    exit 1
}
grep -v '^the scripts held ' "$OUT/thermostat.out" >"$OUT/thermostat.got"
cat >"$OUT/thermostat.want" <<'END'
 0.000 hall: keep 21 degrees
 0.000 18.2 degrees: heater on
       the program: target 23
 2.200 knob 2: keep 23 degrees
 5.500 23.7 degrees: heater off
 6.000 six seconds since the start
 7.000 22.2 degrees: heater on
       the program: target 22
 7.700 knob -1: keep 22 degrees
 8.000 23.2 degrees: heater off
10.000 done in 10000 ms
10.000 can't set "settings(target)": 200 is out of the range of int8, -128 to 127
error in thermostat.tcl, line 45:
can not find room named "&cellar"
    while executing
"room heat &cellar on"
    (file "thermostat.tcl" line 45)
END
if ! cmp -s "$OUT/thermostat.want" "$OUT/thermostat.got"; then
    echo "check_example.sh: examples/tcl_host prints otherwise:" >&2
    diff "$OUT/thermostat.want" "$OUT/thermostat.got" >&2 || true
    exit 1
fi
echo "check_example.sh: ok"

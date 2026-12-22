#!/bin/sh
# tools/dgx_tclc_build.py, which a build of ESP-IDF runs to make dgx_tclc, and
# the Makefile of examples/tcl_host, on a PATH that leads first to a linker
# and an assembler that build nothing for this computer, as a shell with
# ESP-IDF activated does wherever ESP-IDF is installed. The folder of those
# tools has no telling name: the script leaves it out of PATH because its
# tools fail, builds, and builds with the compiler of the computer when CC
# names one of a chip; the Makefile stops and says why. With no compiler of
# the computer at all the script says that. With --static it links the program
# without the libraries of the computer, or as before where that fails.
#
#   check_tclc_build.sh build-folder
set -e
OUT=$(cd "$1" && pwd)/tclc_build
BUILDER=$(cd ../../tools && pwd)/dgx_tclc_build.py
PYTHON=$(command -v python3)
rm -rf "$OUT"
mkdir -p "$OUT/tools/bin" "$OUT/dgx/tools" "$OUT/dgx/src/tcl" "$OUT/dgx/include" "$OUT/empty"
for tool in ld as cc-chip; do
    printf '#!/bin/sh\necho "%s: unrecognised emulation mode: elf_x86_64" >&2\nexit 1\n' "$tool" >"$OUT/tools/bin/$tool"
    chmod +x "$OUT/tools/bin/$tool"
done
# a DGX of two small sources, which the script builds as it builds dgx_tclc
printf 'int main(void) { return 0; }\n' >"$OUT/dgx/tools/dgx_tclc.c"
printf 'int dgx_tcl_nothing;\n' >"$OUT/dgx/src/tcl/nothing.c"

fail() {
    echo "check_tclc_build.sh: $*" >&2
    exit 1
}

env -u CC PATH="$OUT/tools/bin:$PATH" "$PYTHON" "$BUILDER" "$OUT/dgx" "$OUT/first" || fail "the script did not build past a foreign linker first on PATH"
"$OUT/first" || fail "what the script built past a foreign linker does not run"

CC="$OUT/tools/bin/cc-chip" PATH="$OUT/tools/bin:$PATH" "$PYTHON" "$BUILDER" "$OUT/dgx" "$OUT/second" ||
    fail "the script did not build with CC naming a compiler of a chip"
"$OUT/second" || fail "what the script built with CC naming a compiler of a chip does not run"

if env -u CC PATH="$OUT/empty" "$PYTHON" "$BUILDER" "$OUT/dgx" "$OUT/third" 2>"$OUT/third.err"; then
    fail "the script built with no compiler on PATH"
fi
grep -q '^dgx_tclc_build: no C compiler of the computer that builds a program that runs here (no cc on PATH)' "$OUT/third.err" ||
    fail "no compiler: $(cat "$OUT/third.err")"

env -u CC "$PYTHON" "$BUILDER" "$OUT/dgx" "$OUT/static" --static >"$OUT/static.out" 2>&1 || fail "--static: $(cat "$OUT/static.out")"
"$OUT/static" || fail "what the script built with --static does not run"
# an ELF program that needs no library of the computer names no loader
if command -v readelf >/dev/null 2>&1 && printf 'int main(void) { return 0; }\n' >"$OUT/probe.c" && cc -static "$OUT/probe.c" -o "$OUT/probe" 2>/dev/null; then
    ! readelf -lW "$OUT/static" | grep -q INTERP || fail "--static: the program needs the C library of the computer"
fi
printf '#!/bin/sh\nfor a in "$@"; do [ "$a" != -static ] || { echo "no static libraries" >&2; exit 1; }; done\nexec cc "$@"\n' >"$OUT/cc-shared"
chmod +x "$OUT/cc-shared"
CC="$OUT/cc-shared" "$PYTHON" "$BUILDER" "$OUT/dgx" "$OUT/shared" --static >"$OUT/shared.out" 2>&1 ||
    fail "--static with a compiler that cannot link so: $(cat "$OUT/shared.out")"
"$OUT/shared" || fail "what the script built with such a compiler does not run"
grep -q '^dgx_tclc_build: linked with the C library of this computer: the program runs only where that library is as new' "$OUT/shared.out" ||
    fail "--static that did not work is not told: $(cat "$OUT/shared.out")"
if "$PYTHON" "$BUILDER" "$OUT/dgx" "$OUT/wrong" --fast >/dev/null 2>&1; then
    fail "an unknown option is taken"
fi

if PATH="$OUT/tools/bin:$PATH" ${MAKE:-make} -C ../../examples/tcl_host BUILD="$OUT/host" >"$OUT/host.out" 2>&1; then
    fail "examples/tcl_host built with a foreign linker first on PATH"
fi
grep -q 'builds no program that runs on this computer: .*unrecognised emulation mode.*Build in a shell without ESP-IDF activated' "$OUT/host.out" ||
    fail "examples/tcl_host with a foreign linker: $(cat "$OUT/host.out")"
echo "check_tclc_build.sh: ok"

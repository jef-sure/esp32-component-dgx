#!/bin/sh
# Builds this program for the linux target of ESP-IDF and runs its cases, three times each at once, in about ten
# seconds. Run by hand in a shell where an ESP-IDF environment is active; needs SDL2 on the computer:
#
#     ./check.sh [build-directory]
set -u

if [ -z "${IDF_PATH:-}" ]; then
    echo "check.sh: no ESP-IDF environment: IDF_PATH is not set" >&2
    exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
build=${1:-$here/build}
mkdir -p "$build" || exit 2
build=$(cd "$build" && pwd)
# without the ld of the toolchains of the chips, which some environments put first
PATH=$(printf %s "$PATH" | tr : '\n' | grep -v -- '-elf/[^/]*-elf/bin$' | paste -sd:)
if ! python "$IDF_PATH/tools/idf.py" --preview -C "$here" -B "$build" -D IDF_TARGET=linux \
    -D SDKCONFIG="$build/sdkconfig" build >"$build/log" 2>&1; then
    tail -30 "$build/log" >&2
    echo "check.sh: the build failed, see $build/log" >&2
    exit 1
fi
# the cases tell nothing of DGX when the linker has left its malloc() out
if ! /usr/bin/nm "$build/linux_heap.elf" | grep -q ' T malloc$'; then
    echo "check.sh: malloc() of host/window/host_heap.c is not in the program" >&2
    exit 1
fi
runs=
for name in prio libc equal; do
    for run in 1 2 3; do
        (
            CASE=$name timeout -s KILL 25 "$build/linux_heap.elf" >"$build/$name-$run.out" 2>&1
            status=$?
            grep -a "^$name:" "$build/$name-$run.out" || echo "$name: the program has stopped"
            exit $status
        ) &
        runs="$runs $!"
    done
done
failed=0
for run in $runs; do wait "$run" || failed=1; done
exit $failed

#!/bin/sh
# dgx_romfs_create_partition_image() of project_include.cmake, checked by builds of test/romfs/project. Run by hand in
# a shell where an ESP-IDF environment is active:
#
#     ./check_cmake.sh [work-directory]
#
# A copy of the project is built in the work directory, build/check_cmake beside this script if none is given. The
# build for the linux target of ESP-IDF, whose program is run, needs SDL2 on the computer and is skipped without it.
# Nothing is flashed.
set -u

if [ -z "${IDF_PATH:-}" ]; then
    echo "check_cmake.sh: no ESP-IDF environment: IDF_PATH is not set" >&2
    exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
dgx=$(cd "$here/../.." && pwd)
work=${1:-$here/build/check_cmake}
mkdir -p "$work" || exit 2
work=$(cd "$work" && pwd)
proj=$work/project
build=$work/build
log=$work/log
image=$build/dgx_romfs/res.romfs
packer=$dgx/tools/dgx_romfs.py
failed=0

rm -rf "$proj" "$build" "$work/build-linux" "$work/build-encrypted"
cp -r "$here/project" "$proj" || exit 2

idf() {
    python "$IDF_PATH/tools/idf.py" -C "$proj" -B "$build" -D DGX_DIR="$dgx" -D IDF_TARGET=esp32 "$@" >"$log" 2>&1
}

fail() {
    echo "FAILED: $1" >&2
    echo "--- the end of $log:" >&2
    tail -n 30 "$log" >&2
    failed=1
}

# the log as one line, for messages CMake and the tools break into several
logged() {
    tr -s ' \n' '  ' <"$log" | grep -qF -- "$1"
}

# main/CMakeLists.txt with the given lines after the registration
declare_pack() {
    { echo 'idf_component_register(SRCS "main.c")'; printf '%s\n' "$@"; } >"$proj/main/CMakeLists.txt"
}

listed() {
    python "$packer" list "$image" 2>>"$log" | awk '{print $NF}' | tr '\n' ' '
}

# the volume, version and alignment of the image
fields() {
    python -c 'import sys; sys.path.insert(0, sys.argv[1]); import dgx_romfs
i = dgx_romfs.read(open(sys.argv[2], "rb").read(), strict=True); print(i.volume, i.version, i.align)' \
        "$dgx/tools" "$image" 2>>"$log"
}

# whether making the target runs the packer
packs() {
    ninja -C "$build" -t commands "$1" 2>>"$log" | grep -qF dgx_romfs.py
}

# ---- the build of the project as it is ----
if ! idf build; then
    fail "expected the project to build"
    exit 1
fi
[ -f "$image" ] || fail "expected $image"
python "$packer" check "$image" >>"$log" 2>&1 || fail "expected dgx_romfs.py check to pass on $image"
[ "$(listed)" = "hello.txt " ] || fail "expected hello.txt alone in the pack, not: $(listed)"
[ "$(fields)" = "res None 16" ] || fail "expected volume res, no version, alignment 16, not: $(fields)"
offset=$(python "$IDF_PATH/components/partition_table/parttool.py" -q --partition-table-file "$proj/partitions.csv" \
    get_partition_info --partition-name res --info offset)
[ -n "$offset" ] || fail "expected the offset of res in partitions.csv"
for args in flash_project_args res-flash_args; do
    grep -qxF "$offset dgx_romfs/res.romfs" "$build/$args" || fail "expected '$offset dgx_romfs/res.romfs' in $args"
done
grep -qF "\"$offset\" : \"dgx_romfs/res.romfs\"" "$build/flasher_args.json" ||
    fail "expected the image at $offset in flasher_args.json"
packs res-flash || fail "expected res-flash to make the pack"
packs flash || fail "expected flash to make the pack"

# ---- the directory changes: packed again by a plain build, without a configure ----
stamp=$(stat -c %y "$image")
idf build || fail "expected a second build to succeed"
[ "$(stat -c %y "$image")" = "$stamp" ] || fail "expected a build with nothing changed to leave the image alone"
cache=$(stat -c %y "$build/CMakeCache.txt")
echo more >"$proj/res/more.txt"
idf build || fail "expected the build with a new file to succeed"
[ "$(listed)" = "hello.txt more.txt " ] || fail "expected hello.txt and more.txt in the pack, not: $(listed)"
[ "$(stat -c %y "$build/CMakeCache.txt")" = "$cache" ] || fail "expected no configure for a new file"
logged "Configuring done" && fail "expected no configure for a new file"

# ---- a pack larger than the partition ----
head -c 71680 /dev/zero >"$proj/res/big.bin"
if idf build; then
    fail "expected the build of a pack of 70 KB for a partition of 64 KB to fail"
else
    { logged "the partition 65536" && grep -qE "[0-9]+ bytes missing" "$log"; } ||
        fail "expected the sizes and the count of the missing bytes"
fi
rm "$proj/res/big.bin" "$proj/res/more.txt"

# ---- the options ----
declare_pack 'dgx_romfs_create_partition_image(res ../res VOLUME things VERSION "1.4" ALIGN 64)'
if idf build; then
    [ "$(fields)" = "things 1.4 64" ] || fail "expected volume things, version 1.4, alignment 64, not: $(fields)"
    grep -qF res.romfs "$build/flash_project_args" && fail "expected no image in flash without FLASH_IN_PROJECT"
    packs flash && fail "expected flash not to make the pack without FLASH_IN_PROJECT"
    packs res-flash || fail "expected res-flash to make the pack without FLASH_IN_PROJECT"
else
    fail "expected a pack with VOLUME, VERSION and ALIGN to build"
fi

# a value equal to a keyword is a value
declare_pack 'dgx_romfs_create_partition_image(res ../res VERSION ALIGN)'
if idf build; then
    [ "$(fields)" = "res ALIGN 16" ] || fail "expected the version ALIGN, not: $(fields)"
else
    fail "expected VERSION ALIGN to build"
fi

declare_pack 'dgx_romfs_create_partition_image(res FLASH_IN_PROJECT)'
if idf build; then
    [ -z "$(listed)" ] || fail "expected an empty pack without a directory, not: $(listed)"
    python "$packer" check "$image" >>"$log" 2>&1 || fail "expected the empty pack to pass the check"
else
    fail "expected a pack without a directory to build"
fi

# ";" and "[" are characters of a name as any other
declare_pack 'dgx_romfs_create_partition_image(res ../res VOLUME "a;b" VERSION "1;[2")'
if idf build; then
    [ "$(fields)" = "a;b 1;[2 16" ] || fail "expected volume a;b and version 1;[2, not: $(fields)"
else
    fail "expected a volume and a version with ; and [ to build"
fi

# ---- mistakes in the arguments, which stop the configure ----
mistake() {
    what=$1
    said=$2
    shift 2
    declare_pack "$@"
    if idf reconfigure; then
        fail "$what: expected the configure to fail"
    elif ! logged "$said"; then
        fail "$what: expected '$said'"
    fi
}
p='dgx_romfs_create_partition_image(res)'
mistake "an unknown word" "$p: unknown words FLASH" 'dgx_romfs_create_partition_image(res ../res FLASH)'
mistake "a second directory" "$p: unknown words ../res" 'dgx_romfs_create_partition_image(res ../res ../res)'
mistake "a keyword without a value" "$p: VERSION without a value" 'dgx_romfs_create_partition_image(res ../res VERSION)'
mistake "a keyword given twice" "$p: ALIGN given twice" 'dgx_romfs_create_partition_image(res ALIGN 16 ALIGN 32)'
mistake "an empty version" "$p: VERSION is empty" 'dgx_romfs_create_partition_image(res ../res VERSION "${unset}")'
mistake "an empty volume" "$p: VOLUME is empty" 'dgx_romfs_create_partition_image(res ../res VOLUME "")'
mistake "no such directory" "$p: no directory" 'dgx_romfs_create_partition_image(res ../nothing)'
mistake "an empty directory name" "$p: no directory" 'dgx_romfs_create_partition_image(res "")'
for align in 8 24 8192 sixteen; do
    mistake "ALIGN $align" "$p: ALIGN $align: a power of two from 16 to 4096" \
        "dgx_romfs_create_partition_image(res ALIGN $align)"
done
mistake "a partition declared twice" "$p: declared twice" \
    'dgx_romfs_create_partition_image(res ../res)' 'dgx_romfs_create_partition_image(res)'

# ---- a partition the table lacks: the configure goes on, for menuconfig to open, and the build stops ----
declare_pack 'dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)'
grep -v '^res,' "$proj/partitions.csv" >"$proj/nores.csv"
table() {
    sed -i "s/^CONFIG_PARTITION_TABLE_CUSTOM_FILENAME=.*/CONFIG_PARTITION_TABLE_CUSTOM_FILENAME=\"$1\"/" "$proj/sdkconfig"
}
refused() {
    { logged "nores.csv has no partition res" && logged "res, data, undefined, , 1M" && logged "menuconfig"; } ||
        fail "$1: expected the label, the table, the line to add and where the table is chosen"
}
table nores.csv
idf reconfigure || fail "expected the configure to pass without the partition"
if idf build; then
    fail "expected the build to fail without the partition"
else
    refused build
fi
# a port that is not there, so that nothing could be written
if idf -p /dev/dgx-no-port res-flash; then
    fail "expected res-flash to fail without the partition"
else
    refused res-flash
fi
ninja -C "$build" -t commands flash 2>>"$log" | grep -qF fail.cmake || fail "expected flash to fail without the partition"
table partitions.csv
idf build || fail "expected the build to pass with the partition back in the table"
[ "$(listed)" = "hello.txt " ] || fail "expected hello.txt in the pack of the mended table, not: $(listed)"
packs res-flash || fail "expected res-flash to make the pack with the mended table"

# with flash encryption in development mode idf.py encrypted-flash writes the program too: not without the pack either
cat >"$proj/encrypted.defaults" <<'END'
CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="nores.csv"
CONFIG_PARTITION_TABLE_OFFSET=0x10000
CONFIG_SECURE_FLASH_ENC_ENABLED=y
CONFIG_SECURE_FLASH_ENCRYPTION_MODE_DEVELOPMENT=y
END
declare_pack 'dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)'
build=$work/build-encrypted
if idf -D SDKCONFIG="$build/sdkconfig" -D SDKCONFIG_DEFAULTS="$proj/sdkconfig.defaults;$proj/encrypted.defaults" \
    reconfigure; then
    ninja -C "$build" -t commands encrypted-flash 2>>"$log" | grep -qF fail.cmake ||
        fail "expected encrypted-flash to fail without the partition"
else
    fail "expected the configure with flash encryption to pass without the partition"
fi
build=$work/build

# ---- a partition that is not of type data is not written over: the build stops ----
declare_pack 'dgx_romfs_create_partition_image(factory ../res FLASH_IN_PROJECT)'
if idf build; then
    fail "expected the build to fail for a pack in the partition of the program"
else
    { logged "partitions.csv has a partition factory that is not of type data" &&
        logged "res, data, undefined, , 1M"; } || fail "expected the label, its type and the line to add"
fi
grep -qF factory.romfs "$build/flash_project_args" && fail "expected no pack in flash for the partition factory"
ninja -C "$build" -t commands factory-flash 2>>"$log" | grep -qF run_serial_tool &&
    fail "expected no rule that writes the partition factory"
ninja -C "$build" -t commands flash 2>>"$log" | grep -qF fail.cmake || fail "expected flash to fail for factory"

# ---- the linux target: the same pack, found by the program in DGX_ROMFS_DIR ----
if pkg-config --exists sdl2 2>/dev/null; then
    declare_pack 'dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)'
    rm -f "$proj/sdkconfig"
    build=$work/build-linux
    # the toolchains of the chips in PATH hold an ld of their own, which the compiler of the computer would take
    pc_path=$(printf '%s' "$PATH" | tr ':' '\n' | grep -v -e -elf | tr '\n' ':')
    if PATH=$pc_path python "$IDF_PATH/tools/idf.py" -C "$proj" -B "$build" -D DGX_DIR="$dgx" -D IDF_TARGET=linux \
        --preview build >"$log" 2>&1; then
        said=$(DGX_ROMFS_DIR="$build/dgx_romfs" timeout 30 "$build/dgx_romfs_check.elf" 2>&1)
        printf '%s\n' "$said" >>"$log"
        printf '%s\n' "$said" | grep -qF "res/hello.txt: hello from the pack" ||
            fail "expected the program on the computer to print hello.txt"
    else
        fail "expected the build for linux to succeed"
    fi
else
    echo "check_cmake.sh: no SDL2 on the computer: the linux target is skipped"
fi

[ "$failed" = 0 ] && echo "check_cmake.sh: ok"
exit "$failed"

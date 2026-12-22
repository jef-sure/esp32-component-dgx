#!/bin/sh
# dgx_romfs_create_partition_image(), its KIT and the ROMFS of the needs of project_include.cmake, checked by builds of
# test/romfs/project. Run by hand in a shell where an ESP-IDF environment is active:
#
#     ./check_cmake.sh [work-directory]
#
# A copy of the project is built in the work directory, build/check_cmake beside this script if none is given, by
# Ninja, and at the end once by Unix Makefiles with make -j8, which run at once what nothing orders. The
# build for the linux target of ESP-IDF, whose program is run, needs SDL2 on the computer and is skipped without it.
# The font need of the project needs a C compiler of the computer, cc, and is skipped without it; a font made from a
# file also needs FreeType and fontconfig. Nothing is flashed.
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
assets=$build/dgx_assets/dgx_assets.h
packer=$dgx/tools/dgx_romfs.py
failed=0

rm -rf "$proj" "$build" "$work/unpacked" "$work/build-linux" "$work/build-encrypted" "$work/build-make"
cp -r "$here/project" "$proj" || exit 2
# the font of DGX the project needs is written as a file by a program compiled on the computer
if command -v cc >/dev/null 2>&1; then
    font=1
else
    font=
    echo "check_cmake.sh: no C compiler of the computer: the font need is skipped"
fi
# a font rendered from a file is made by font2c, built with FreeType, and the file read by fontconfig
freetype=
if [ -n "$font" ] && pkg-config --exists freetype2 2>/dev/null && command -v fc-scan >/dev/null 2>&1; then
    freetype=1
else
    echo "check_cmake.sh: no FreeType or fontconfig: the repacking of a changed font is skipped"
fi
# main/CMakeLists.txt as the project has it, without the font when it is skipped
restore_project() {
    if [ -n "$font" ]; then
        cp "$here/project/main/CMakeLists.txt" "$proj/main/CMakeLists.txt"
    else
        grep -v '^dgx_font_need' "$here/project/main/CMakeLists.txt" >"$proj/main/CMakeLists.txt"
    fi
}
restore_project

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

# a script with a class, and after main/CMakeLists.txt as it is a rule of the program that makes C of the lists of its
# methods, build/dgx_tcl/script.procs: a constant for each, its name of the class and the method, its value the number
declare_methods() {
    printf '%s\n' 'proc plain {} {puts plain}' 'oo::class create kid {' '    method run {} {puts run}' '}' >"$proj/script.tcl"
    cat >"$proj/main/methods.py" <<'END'
import sys
with open(sys.argv[1], encoding="utf-8") as f:
    lines = [line.split() for line in f]
with open(sys.argv[2], "w", encoding="utf-8") as f:
    f.writelines(f"const int {w[1]}_{w[2]} = {w[3]};\n" for w in lines if w[0] == "method")
END
    cat >>"$proj/main/CMakeLists.txt" <<'END'
idf_build_get_property(build_dir BUILD_DIR)
idf_build_get_property(python PYTHON)
set(methods "${CMAKE_CURRENT_BINARY_DIR}/methods.c")
add_custom_command(OUTPUT "${methods}"
    COMMAND ${python} "${CMAKE_CURRENT_LIST_DIR}/methods.py" "${build_dir}/dgx_tcl/script.procs" "${methods}"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/methods.py" "${build_dir}/dgx_tcl/script.procs" dgx_tcl_modules_made
    VERBATIM)
target_sources(${COMPONENT_LIB} PRIVATE "${methods}")
END
}

# the constants of that rule in the library of main, a name and a space for each
methods() {
    "$(sed -n 's/^CMAKE_NM:FILEPATH=//p' "$build/CMakeCache.txt")" "$build/esp-idf/main/libmain.a" 2>>"$log" |
        awk '$3 ~ /^kid_/ {print $3}' | sort | tr '\n' ' '
}

# the volume, version and alignment of the image
fields() {
    python -c 'import sys; sys.path.insert(0, sys.argv[1]); import dgx_romfs
i = dgx_romfs.read(open(sys.argv[2], "rb").read(), strict=True); print(i.volume, i.version, i.align)' \
        "$dgx/tools" "$image" 2>>"$log"
}

# the program the image is made for
program() {
    python -c 'import sys; sys.path.insert(0, sys.argv[1]); import dgx_romfs
print(dgx_romfs.read(open(sys.argv[2], "rb").read(), strict=True).program)' "$dgx/tools" "$image" 2>>"$log"
}

# the files of the needs of the project in the pack, as listed() tells them: the font before hello.txt and more.txt,
# the rest after them
fonts=${font:+'fonts/ fonts/hand.dgxf '}
needed='pictures/ pictures/icon.dgxi tcl/ tcl/script.dgxt '

# the file of the pack named $1 is byte for byte the file $2
same_in_pack() {
    rm -rf "$work/extracted"
    python "$packer" extract "$image" "$work/extracted" >>"$log" 2>&1 && cmp -s "$work/extracted/$1" "$2"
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
[ "$(listed)" = "${fonts}hello.txt $needed" ] || fail "expected hello.txt and the files of the needs, not: $(listed)"
[ "$(fields)" = "res None 16" ] || fail "expected volume res, no version, alignment 16, not: $(fields)"
[ "$(program)" = None ] || fail "expected a pack made for no program, not: $(program)"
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
[ "$(listed)" = "${fonts}hello.txt more.txt $needed" ] || fail "expected more.txt in the pack too, not: $(listed)"
[ "$(stat -c %y "$build/CMakeCache.txt")" = "$cache" ] || fail "expected no configure for a new file"
logged "Configuring done" && fail "expected no configure for a new file"

# ---- a pack larger than the partition ----
head -c 71680 /dev/zero >"$proj/res/big.bin"
if idf build; then
    fail "expected the build of a pack of 70 KB for a partition of 64 KB to fail"
else
    { logged "$image: the image and its block are" && logged "the partition 65536" &&
        grep -qE "[0-9]+ bytes missing" "$log"; } ||
        fail "expected the path of the pack, the sizes and the count of the missing bytes"
fi
rm "$proj/res/big.bin" "$proj/res/more.txt"

# ---- the options ----
declare_pack 'dgx_romfs_create_partition_image(res ../res VOLUME things PROGRAM panel43 2 VERSION "1.4" ALIGN 64)'
if idf build; then
    [ "$(program)" = "('panel43', 2)" ] || fail "expected the program panel43 2, not: $(program)"
    [ "$(fields)" = "things 1.4 64" ] || fail "expected volume things, version 1.4, alignment 64, not: $(fields)"
    grep -qF res.romfs "$build/flash_project_args" && fail "expected no image in flash without FLASH_IN_PROJECT"
    packs flash && fail "expected flash not to make the pack without FLASH_IN_PROJECT"
    packs res-flash || fail "expected res-flash to make the pack without FLASH_IN_PROJECT"
else
    fail "expected a pack with VOLUME, PROGRAM, VERSION and ALIGN to build"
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

# ---- needs with ROMFS: their files go into the pack, not into the firmware ----
restore_project
idf build || fail "expected the build with the needs of the project to pass"
[ "$(listed)" = "${fonts}hello.txt $needed" ] || fail "expected the files of the needs back in the pack, not: $(listed)"
same_in_pack pictures/icon.dgxi "$build/dgx_images/icon.dgxi" || fail "expected pictures/icon.dgxi as it was made"
same_in_pack tcl/script.dgxt "$build/dgx_tcl/script.dgxt" || fail "expected tcl/script.dgxt as it was made"
nm=$(sed -n 's/^CMAKE_NM:FILEPATH=//p' "$build/CMakeCache.txt")
symbols=$("$nm" "$build/dgx_romfs_check.elf" 2>>"$log") || fail "expected the symbols of the program"
printf '%s\n' "$symbols" | grep -qE 'dgx_asset_(icon|script)' && fail "expected no asset of a packed need in the program"
grep -q 'dgx_asset_' "$assets" && fail "expected no dgx_asset_ of a packed need in dgx_assets.h"
grep -qxF '#define DGX_ROMFS_icon "pictures/icon.dgxi"' "$assets" || fail "expected DGX_ROMFS_icon in dgx_assets.h"
grep -qxF '#define DGX_ROMFS_script "tcl/script.dgxt"' "$assets" || fail "expected DGX_ROMFS_script in dgx_assets.h"
if [ -n "$font" ]; then
    same_in_pack fonts/hand.dgxf "$build/dgx_fonts/pack/hand.dgxf" || fail "expected fonts/hand.dgxf as it was made"
    grep -qxF '#define DGX_ROMFS_hand "fonts/hand.dgxf"' "$assets" || fail "expected DGX_ROMFS_hand in dgx_assets.h"
    printf '%s\n' "$symbols" | grep -qwE 'font0ss|dgx_asset_hand' && fail "expected the packed font not in the program"
    grep -qE 'dgx_font_hand|font0ss\.h' "$build/dgx_fonts/dgx_fonts.h" && fail "expected no dgx_font_hand in dgx_fonts.h"
fi
stamp=$(stat -c %y "$image")
idf build || fail "expected a second build with needs to succeed"
[ "$(stat -c %y "$image")" = "$stamp" ] || fail "expected a build with nothing changed to leave the image alone"

# a changed picture and a changed script are in the pack after one build
cp "$proj/icon.png" "$work/icon.png"
python -c 'import sys, struct, zlib
def chunk(k, b): return struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b))
open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 3, 1, 8, 0, 0, 0, 0))
    + chunk(b"IDAT", zlib.compress(b"\0\xff\x80\xff")) + chunk(b"IEND", b""))' "$proj/icon.png"
echo 'puts "changed"' >>"$proj/script.tcl"
cp "$build/dgx_images/icon.dgxi" "$work/icon.old"
cp "$build/dgx_tcl/script.dgxt" "$work/script.old"
idf build || fail "expected the build with a new picture and script to pass"
cmp -s "$work/icon.old" "$build/dgx_images/icon.dgxi" && fail "expected the picture made again"
cmp -s "$work/script.old" "$build/dgx_tcl/script.dgxt" && fail "expected the module made again"
same_in_pack pictures/icon.dgxi "$build/dgx_images/icon.dgxi" || fail "expected the new picture in the pack"
same_in_pack tcl/script.dgxt "$build/dgx_tcl/script.dgxt" || fail "expected the new module in the pack"
cp "$work/icon.png" "$proj/icon.png"

# a need taken back into the firmware, and a need removed, leave the pack at the next build
pack_line='dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)'
icon='dgx_image_need(icon PNG ../icon.png BITS 4 MASK'
declare_pack "$icon)" 'dgx_tcl_need(../script.tcl ROMFS res)' "$pack_line"
idf build || fail "expected the build with the picture embedded to pass"
[ "$(listed)" = "hello.txt tcl/ tcl/script.dgxt " ] || fail "expected the picture out of the pack, not: $(listed)"
{ grep -q 'dgx_asset_icon\[\]' "$assets" && ! grep -q DGX_ROMFS_icon "$assets"; } ||
    fail "expected dgx_asset_icon in place of DGX_ROMFS_icon"
declare_pack "$icon)" 'dgx_tcl_need(../script.tcl)' "$pack_line"
idf build || fail "expected the build with the module embedded to pass"
[ "$(listed)" = "hello.txt " ] || fail "expected the module out of the pack, not: $(listed)"
{ grep -q 'dgx_asset_script\[\]' "$assets" && ! grep -q DGX_ROMFS_script "$assets"; } ||
    fail "expected dgx_asset_script in place of DGX_ROMFS_script"
declare_pack 'dgx_tcl_need(../script.tcl ROMFS res)' "$pack_line"
idf build || fail "expected the build with the module in the pack again to pass"
[ "$(listed)" = "hello.txt tcl/ tcl/script.dgxt " ] || fail "expected the module in the pack again, not: $(listed)"
{ grep -q DGX_ROMFS_script "$assets" && ! grep -q 'dgx_asset_script' "$assets"; } ||
    fail "expected DGX_ROMFS_script in place of dgx_asset_script"
declare_pack "$pack_line"
idf build || fail "expected the build without needs to pass"
[ "$(listed)" = "hello.txt " ] || fail "expected the files of removed needs out of the pack, not: $(listed)"

# the list of the procedures and the classes of a packed module, made with it, for a rule of the program
declare_pack 'dgx_tcl_need(../script.tcl ROMFS res)' "$pack_line"
declare_methods
procs=$build/dgx_tcl/script.procs
if idf build; then
    [ "$(methods)" = "kid_run " ] || fail "expected the method of the script in C, not: $(methods)"
    { grep -qxE 'plain [0-9]+ 0' "$procs" && grep -qxE 'method kid run [0-9]+ 1' "$procs"; } ||
        fail "expected the procedure and the method in script.procs, not: $(cat "$procs")"
    stamp=$(stat -c %y "$build/esp-idf/main/methods.c")
    idf build || fail "expected a second build with a rule of script.procs to succeed"
    [ "$(stat -c %y "$build/esp-idf/main/methods.c")" = "$stamp" ] || fail "expected a build with nothing changed not to run the rule"
    echo 'oo::define kid {method rest {} {puts rest}}' >>"$proj/script.tcl"
    idf build || fail "expected the build with a new method to pass"
    [ "$(methods)" = "kid_rest kid_run " ] || fail "expected the new method in C after one build, not: $(methods)"
else
    fail "expected a rule of the program that reads script.procs to build"
fi
cp "$here/project/script.tcl" "$proj/script.tcl"

# needs and no directory
declare_pack "$icon ROMFS res)" 'dgx_romfs_create_partition_image(res)'
idf build || fail "expected a pack of needs only to build"
[ "$(listed)" = "pictures/ pictures/icon.dgxi " ] || fail "expected the picture alone, not: $(listed)"

# a file of needs, and a picture embedded beside a module of its name in the pack
echo 'script PNG ../icon.png ROMFS res' >"$proj/main/images.txt"
echo 'menu PNG ../icon.png' >>"$proj/main/images.txt"
echo 'puts menu' >"$proj/menu.tcl"
declare_pack 'dgx_image_needs_file(images.txt)' 'dgx_tcl_need(../menu.tcl ROMFS res)' "$pack_line"
idf build || fail "expected a file of needs with ROMFS to build"
[ "$(listed)" = "hello.txt pictures/ pictures/script.dgxi tcl/ tcl/menu.dgxt " ] ||
    fail "expected the picture of the file of needs and the module, not: $(listed)"
{ grep -q 'dgx_asset_menu\[\]' "$assets" && grep -q DGX_ROMFS_menu "$assets"; } ||
    fail "expected a picture menu embedded and a module menu in the pack"

# a library in the pack and its user in the firmware, and the other way round
echo 'proc twice {x} {expr {$x * 2}}' >"$proj/lib.tcl"
echo 'puts [twice 21]' >"$proj/user.tcl"
declare_pack 'dgx_tcl_need(../lib.tcl ROMFS res)' 'dgx_tcl_need(../user.tcl LIBRARIES lib)' "$pack_line"
idf build || fail "expected a packed library of an embedded module to build"
[ "$(listed)" = "hello.txt tcl/ tcl/lib.dgxt " ] || fail "expected the library alone in the pack, not: $(listed)"
declare_pack 'dgx_tcl_need(../lib.tcl)' 'dgx_tcl_need(../user.tcl LIBRARIES lib ROMFS res)' "$pack_line"
idf build || fail "expected an embedded library of a packed module to build"
[ "$(listed)" = "hello.txt tcl/ tcl/user.dgxt " ] || fail "expected the user alone in the pack, not: $(listed)"

# two packed needs of one name, and a need whose path the directory has
declare_pack "dgx_image_need(menu PNG ../icon.png ROMFS res)" 'dgx_tcl_need(../menu.tcl ROMFS res)' "$pack_line"
if idf build; then
    fail "expected two packed needs named menu to stop the build"
else
    { logged "DGX_ROMFS_menu is the name of two files" && logged "pictures/menu.dgxi" && logged "tcl/menu.dgxt"; } ||
        fail "expected both needs named menu"
fi
mkdir "$proj/res/pictures"
echo mine >"$proj/res/pictures/icon.dgxi"
declare_pack "$icon ROMFS res)" "$pack_line"
if idf build; then
    fail "expected a need whose path the directory has to stop the build"
else
    { logged "pictures/icon.dgxi of the need icon is in the directory too" && logged "res/pictures/icon.dgxi"; } ||
        fail "expected the path, the need and the file of the directory"
fi
rm -r "$proj/res/pictures"

# ---- a font need with ROMFS, taken back into the firmware and removed ----
pack_line='dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)'
if [ -n "$font" ]; then
    hand='dgx_font_need(hand DGX font0ss LETTERS "0123456789"'
    fonts_h=$build/dgx_fonts/dgx_fonts.h
    packed=$build/dgx_fonts/pack/hand.dgxf
    declare_pack "$hand ROMFS res)" "$pack_line"
    idf build || fail "expected the build with a packed font alone to pass"
    [ "$(listed)" = "fonts/ fonts/hand.dgxf hello.txt " ] || fail "expected the font in the pack, not: $(listed)"
    declare_pack "$hand)" "$pack_line"
    idf build || fail "expected the build with the font back in the firmware to pass"
    [ "$(listed)" = "hello.txt " ] || fail "expected the font out of the pack, not: $(listed)"
    [ ! -e "$packed" ] || fail "expected no file of the pack left of the font taken back"
    grep -qxF '#define dgx_font_hand font0ss' "$fonts_h" || fail "expected dgx_font_hand in dgx_fonts.h again"
    declare_pack 'dgx_fonts_files()' "$hand ROMFS res)" "$pack_line"
    idf build || fail "expected the build with a packed font and dgx_fonts_files() to pass"
    [ "$(listed)" = "fonts/ fonts/hand.dgxf hello.txt " ] || fail "expected the font in the pack with files, not: $(listed)"
    { grep -qF DGX_ROMFS_hand "$assets" && ! grep -q 'dgx_asset_dgx_font_hand\|dgx_asset_hand' "$assets"; } ||
        fail "expected DGX_ROMFS_hand and no second copy of it embedded"
    declare_pack "$pack_line"
    idf build || fail "expected the build without the font need to pass"
    [ "$(listed)" = "hello.txt " ] || fail "expected the font of a removed need out of the pack, not: $(listed)"
    [ ! -e "$packed" ] || fail "expected no file of the pack left of the need removed"
    # the need back as it was last built into the pack: the same file of needs, and the file of the pack made again
    declare_pack "$hand ROMFS res)" "$pack_line"
    idf build || fail "expected the build with the packed font again to pass"
    declare_pack "$pack_line"
    idf build || fail "expected the build without it to pass"
    declare_pack "$hand ROMFS res)" "$pack_line"
    idf build || fail "expected the build with the need returned as it was to pass"
    [ "$(listed)" = "fonts/ fonts/hand.dgxf hello.txt " ] || fail "expected the font of the returned need, not: $(listed)"

    # a file of needs
    printf 'need digits\ndgx font0ss\nletters 0123456789\nromfs res\n' >"$proj/main/fonts.needs"
    declare_pack 'dgx_font_needs_file(fonts.needs)' "$pack_line"
    idf build || fail "expected a file of font needs with romfs to build"
    [ "$(listed)" = "fonts/ fonts/digits.dgxf hello.txt " ] || fail "expected the font of the file of needs, not: $(listed)"

    declare_pack "$hand)" "$hand ROMFS res)" "$pack_line"
    if idf build; then
        fail "expected a font need of two places to stop the build"
    else
        { logged "the need hand is declared twice with different places" && logged "in the firmware in" &&
            logged "in the pack of the partition res in"; } || fail "expected both places of the need hand"
    fi
fi

# ---- the letters of a packed font change: one build makes the font again and packs it ----
if [ -n "$freetype" ]; then
    # a font of three letters, a, b and c, each a block of 8 by 8
    {
        printf '%s\n' 'STARTFONT 2.1' 'FONT -dgx-tiny-medium-r-normal--8-80-75-75-c-80-iso10646-1' 'SIZE 8 75 75' \
            'FONTBOUNDINGBOX 8 8 0 0' 'STARTPROPERTIES 4' 'FONT_ASCENT 8' 'FONT_DESCENT 0' \
            'CHARSET_REGISTRY "ISO10646"' 'CHARSET_ENCODING "1"' 'ENDPROPERTIES' 'CHARS 3'
        for code in 97 98 99; do
            printf '%s\n' "STARTCHAR u$code" "ENCODING $code" 'SWIDTH 1000 0' 'DWIDTH 8 0' 'BBX 8 8 0 0' 'BITMAP' \
                FF 81 81 81 81 81 81 FF ENDCHAR
        done
        echo ENDFONT
    } >"$proj/tiny.bdf"
    printf a >"$proj/letters.txt"
    declare_pack 'dgx_font_need(tiny SOURCE ../tiny.bdf SIZE 8px TEXTS ../letters.txt ROMFS res)' "$pack_line"
    # the number of glyphs of the font in the pack: at byte 24 of a .dgxf, 4 bytes, the least first
    glyphs() {
        rm -rf "$work/extracted"
        python "$packer" extract "$image" "$work/extracted" >>"$log" 2>&1 &&
            python -c 'import sys; print(int.from_bytes(open(sys.argv[1], "rb").read()[24:28], "little"))' \
                "$work/extracted/fonts/tiny.dgxf" 2>>"$log"
    }
    if idf build; then
        [ "$(glyphs)" = 1 ] || fail "expected one glyph in the packed font"
        printf abc >"$proj/letters.txt"
        idf build || fail "expected the build with new letters to pass"
        [ "$(glyphs)" = 3 ] || fail "expected the three letters in the packed font after one build"
        same_in_pack fonts/tiny.dgxf "$build/dgx_fonts/pack/tiny.dgxf" || fail "expected the new font in the pack"
    else
        fail "expected a packed font made from a file to build"
    fi
fi

# ---- NAME of a module, and KIT: idf.py res-kit makes the kit, and the pack of the kit is that of the build ----
mkdir -p "$proj/pack/files" "$proj/other" "$work/shared"
echo 'puts [greet [double $gap]]' >"$proj/pack/main.tcl"
echo 'proc double {x} {expr {$x * 2}}' >"$proj/pack/words.tcl"
# a library outside the project, whose module names its script by the whole path
echo 'proc greet {x} {return "hello $x"}' >"$work/shared/lib.tcl"
echo 'const gap 7' >"$proj/sizes.tcmd"
printf 'source system\nsource dir %s\ndeny "Nothing*"\n' "$work" >"$proj/kit.rules"
echo 'hello from the pack' >"$proj/pack/files/hello.txt"
cp "$proj/icon.png" "$proj/pack/icon.png"
cp "$proj/pack/main.tcl" "$proj/other/main.tcl"
echo 'icon PNG icon.png BITS 4 MASK ROMFS res' >"$proj/pack/images.needs"
printf 'need hand\ndgx font0ss\nletters 0123456789\nromfs res\n' >"$proj/pack/fonts.needs"
kit_images='dgx_image_needs_file(../pack/images.needs)'
kit_fonts='dgx_font_needs_file(../pack/fonts.needs)'
kit_lib='dgx_tcl_need(../../shared/lib.tcl)'
kit_main='dgx_tcl_need(../pack/words.tcl ../pack/main.tcl NAME main LIBRARIES lib CONSTANTS ../sizes.tcmd KEEP ALL ROMFS res)'
kit_pack='dgx_romfs_create_partition_image(res ../pack/files PROGRAM panel43 2 KIT ../pack)'
if [ -n "$font" ]; then
    zip=$build/dgx_romfs/panel43-2-kit.zip
    rm -f "$zip"
    declare_pack 'dgx_fonts_board(PIXELS 480 272 MM 95 54)' 'dgx_fonts_scale(FIT 240 136)' 'dgx_fonts_rules(../kit.rules)' \
        "$kit_images" "$kit_fonts" "$kit_lib" "$kit_main" "$kit_pack"
    idf build || fail "expected a pack with KIT to build"
    [ "$(listed)" = "fonts/ fonts/hand.dgxf hello.txt pictures/ pictures/icon.dgxi tcl/ tcl/main.dgxt " ] ||
        fail "expected the module main of two scripts in the pack, not: $(listed)"
    grep -qxF '#define DGX_ROMFS_main "tcl/main.dgxt"' "$assets" || fail "expected DGX_ROMFS_main in dgx_assets.h"
    [ ! -e "$zip" ] || fail "expected no kit of a plain build"
    if idf res-kit && [ -f "$zip" ]; then
        rm -rf "$work/unpacked"
        python -m zipfile -e "$zip" "$work/unpacked"
        kit=$work/unpacked/panel43-2-kit
        (cd "$kit" && env -i PATH=/usr/bin:/bin "$(command -v python)" dgx_pack.py pack) >"$log" 2>&1 ||
            fail "expected the kit to make a pack"
        cmp "$kit/res.rom" "$image" >>"$log" 2>&1 || fail "expected the pack of the kit to be that of the build"
        grep -qxF 'deny "Nothing*"' "$kit/fonts.rules" || fail "expected the rules of the program in the kit"
        # nothing of the computer it was made on, but in the list of the fonts just written
        rm -f "$kit/fonts-used.txt"
        said=$(grep -rlaF "$work" "$kit"; grep -rlaF "$dgx" "$kit")
        [ -z "$said" ] || fail "expected no path of this computer in the kit, not in: $said"
        python -c 'import json, sys
k = json.load(open(sys.argv[1]))
print(hex(k["offset"]), k["size"], k["chip"], k["encrypted"], k["scale"], *k["pixels"], *k["mm"])' "$kit/kit.json" >"$work/said" 2>>"$log"
        [ "$(cat "$work/said")" = "$offset 65536 esp32 False fit 240 136 480 272 95 54" ] ||
            fail "expected the place of res, the chip and the display in kit.json, not: $(cat "$work/said")"
    else
        fail "expected idf.py res-kit to make $zip"
    fi
    # a pack the kit cannot make: a file of it is from elsewhere
    declare_pack "$kit_images" "$kit_fonts" "$kit_lib" "$kit_main" \
        'dgx_romfs_create_partition_image(res ../res PROGRAM panel43 3 KIT ../pack)'
    echo more >"$proj/res/more.txt"
    if idf res-kit; then
        fail "expected no kit of a pack with a file the kit does not have"
    else
        { logged "only the pack of the program has more.txt" && [ ! -e "$build/dgx_romfs/panel43-3-kit.zip" ]; } ||
            fail "expected more.txt in the message, and no zip"
    fi
    rm "$proj/res/more.txt"
    # a picture the program needs in another way than the folder says
    declare_pack 'dgx_image_need(icon PNG ../pack/icon.png BITS 8 MASK ROMFS res)' "$kit_fonts" "$kit_lib" "$kit_main" "$kit_pack"
    if idf res-kit; then
        fail "expected no kit whose picture differs from that of the program"
    else
        logged "pictures/icon.dgxi is not the same in both" || fail "expected the picture that differs in the message"
    fi
    # a folder whose name file(GLOB) would take for a pattern
    cp -r "$proj/pack" "$proj/pack[1]"
    declare_pack "$kit_lib" 'dgx_tcl_need("../pack[1]/words.tcl" "../pack[1]/main.tcl" NAME main LIBRARIES lib CONSTANTS ../sizes.tcmd KEEP ALL ROMFS res)' \
        'dgx_romfs_create_partition_image(res PROGRAM panel43 2 KIT "../pack[1]")'
    idf reconfigure || fail "expected KIT of a folder with brackets in its name to pass the configure"
    rm -r "$proj/pack[1]"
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
mistake "a program without a value" "$p: PROGRAM without a name and a number" 'dgx_romfs_create_partition_image(res PROGRAM)'
mistake "a program without a number" "$p: PROGRAM without a name and a number" 'dgx_romfs_create_partition_image(res PROGRAM panel43)'
mistake "an empty program" "$p: PROGRAM is empty" 'dgx_romfs_create_partition_image(res PROGRAM "${unset}" 2)'
mistake "a program of an empty number" "$p: PROGRAM is empty" 'dgx_romfs_create_partition_image(res PROGRAM panel43 "")'
mistake "a program of other letters" "$p: PROGRAM pa nel: a name of letters, digits and _ . + - only" \
    'dgx_romfs_create_partition_image(res PROGRAM "pa nel" 2)'
mistake "a program of a number that is none" "$p: PROGRAM panel43 two: a number from 0 to 4294967295" \
    'dgx_romfs_create_partition_image(res PROGRAM panel43 two)'
mistake "a program of a number too large" "$p: PROGRAM panel43 4294967296: a number from 0 to 4294967295" \
    'dgx_romfs_create_partition_image(res PROGRAM panel43 4294967296)'
mistake "a program given twice" "$p: PROGRAM given twice" 'dgx_romfs_create_partition_image(res PROGRAM a 1 PROGRAM a 1)'
mistake "a kit without a directory" "$p: KIT without a value" 'dgx_romfs_create_partition_image(res PROGRAM a 1 KIT)'
mistake "a kit of no such directory" "$p: KIT: no directory" \
    'dgx_romfs_create_partition_image(res PROGRAM a 1 KIT ../nothing)'
mistake "a kit of an empty directory name" "$p: KIT: no directory" \
    'dgx_romfs_create_partition_image(res PROGRAM a 1 KIT "${unset}")'
mistake "a kit for no program" "$p: KIT without PROGRAM" "$kit_main" 'dgx_romfs_create_partition_image(res KIT ../pack)'
kitted='dgx_romfs_create_partition_image(res PROGRAM a 1 KIT ../pack)'
mistake "a kit of a program without KEEP ALL" "$p: KIT: no dgx_tcl_need() has KEEP ALL" \
    'dgx_tcl_need(../pack/words.tcl ../pack/main.tcl NAME main ROMFS res)' "$kitted"
mistake "a kit of no module" "$p: KIT: the pack has no Tcl module" 'dgx_tcl_need(../script.tcl KEEP ALL)' "$kitted"
mistake "a kit of two modules" "$p: KIT: the pack has the Tcl modules main script" \
    'dgx_tcl_need(../pack/words.tcl ../pack/main.tcl NAME main KEEP ALL ROMFS res)' \
    'dgx_tcl_need(../script.tcl ROMFS res)' "$kitted"
mistake "a kit of a module of another name" "$p: KIT: the Tcl module of the pack is words" \
    'dgx_tcl_need(../pack/words.tcl ../pack/main.tcl KEEP ALL ROMFS res)' "$kitted"
mistake "a kit with the scripts in another order" "$p: KIT: a kit makes the module main of words.tcl main.tcl" \
    'dgx_tcl_need(../pack/main.tcl ../pack/words.tcl KEEP ALL ROMFS res)' "$kitted"
mistake "a kit with a script left out" "$p: KIT: a kit makes the module main of words.tcl main.tcl" \
    'dgx_tcl_need(../pack/main.tcl KEEP ALL ROMFS res)' "$kitted"
mistake "a kit of a script from elsewhere" "$p: KIT: a kit makes the module main of words.tcl main.tcl" \
    'dgx_tcl_need(../pack/words.tcl ../other/main.tcl NAME main KEEP ALL ROMFS res)' "$kitted"
mistake "a kit of a folder without main.tcl" "$p: KIT: no main.tcl in" \
    'dgx_tcl_need(../script.tcl NAME main KEEP ALL ROMFS res)' \
    'dgx_romfs_create_partition_image(res PROGRAM a 1 KIT ../res)'
mistake "a module without its name" "dgx_tcl_need(../script.tcl): NAME takes one name" 'dgx_tcl_need(../script.tcl NAME)'
mistake "a module of two names" "dgx_tcl_need(../script.tcl): NAME takes one name" 'dgx_tcl_need(../script.tcl NAME a b)'
mistake "a module of a name that is none in C" "dgx_tcl_need(../script.tcl): NAME 7up: dgx_asset_7up is no name in C" \
    'dgx_tcl_need(../script.tcl NAME 7up)'
mistake "no such directory" "$p: no directory" 'dgx_romfs_create_partition_image(res ../nothing)'
mistake "an empty directory name" "$p: no directory" 'dgx_romfs_create_partition_image(res "")'
for align in 8 24 8192 sixteen; do
    mistake "ALIGN $align" "$p: ALIGN $align: a power of two from 16 to 4096" \
        "dgx_romfs_create_partition_image(res ALIGN $align)"
done
mistake "a partition declared twice" "$p: declared twice" \
    'dgx_romfs_create_partition_image(res ../res)' 'dgx_romfs_create_partition_image(res)'

# a partition that has no pack, told with where the need was given; the need may come before the pack
none='no dgx_romfs_create_partition_image(nope) declares'
mistake "a picture of no pack" "main/CMakeLists.txt: dgx_image_need(icon): ROMFS nope: $none" "$icon ROMFS nope)" "$p"
mistake "a module of no pack" "main/CMakeLists.txt: dgx_tcl_need(script): ROMFS nope: $none" \
    'dgx_tcl_need(../script.tcl ROMFS nope)' "$p"
echo '# a picture' >"$proj/main/images.txt"
echo 'icon PNG ../icon.png ROMFS nope' >>"$proj/main/images.txt"
mistake "a file of needs of no pack" "main/images.txt:2: icon: ROMFS nope: $none" 'dgx_image_needs_file(images.txt)' "$p"
mistake "a font of no pack" "main/CMakeLists.txt: dgx_font_need(hand): ROMFS nope: $none" \
    'dgx_font_need(hand DGX font0ss ROMFS nope)' "$p"
printf 'need digits\ndgx font0ss\nromfs nope\n' >"$proj/main/fonts.needs"
mistake "a file of font needs of no pack" "main/fonts.needs:3: digits: ROMFS nope: $none" 'dgx_font_needs_file(fonts.needs)' "$p"
mistake "a font with ROMFS without a label" "dgx_font_need(hand): ROMFS without a label" 'dgx_font_need(hand DGX font0ss ROMFS)' "$p"
mistake "a picture with ROMFS without a label" "main/CMakeLists.txt: dgx_image_need(icon): ROMFS without a label" "$icon ROMFS)" "$p"
mistake "a module with ROMFS without a label" "dgx_tcl_need(../script.tcl): ROMFS without a label" \
    'dgx_tcl_need(../script.tcl ROMFS)' "$p"
mistake "a module of two packs" "dgx_tcl_need(../script.tcl): ROMFS takes one label" \
    'dgx_tcl_need(../script.tcl ROMFS res other)' "$p"
mistake "a module with ROMFS twice" "dgx_tcl_need(../script.tcl): ROMFS given twice" \
    'dgx_tcl_need(../script.tcl ROMFS res ROMFS res)' "$p"
mistake "a label that is none" "dgx_tcl_need(../script.tcl): ROMFS 'a:b': a label" \
    'dgx_tcl_need(../script.tcl ROMFS a:b)' "$p"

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
        logged "<label>, data, undefined, , 1M"; } || fail "expected the label, its type and the line to add"
fi
grep -qF factory.romfs "$build/flash_project_args" && fail "expected no pack in flash for the partition factory"
ninja -C "$build" -t commands factory-flash 2>>"$log" | grep -qF run_serial_tool &&
    fail "expected no rule that writes the partition factory"
ninja -C "$build" -t commands flash 2>>"$log" | grep -qF fail.cmake || fail "expected flash to fail for factory"
declare_pack 'dgx_tcl_need(../pack/words.tcl ../pack/main.tcl NAME main KEEP ALL ROMFS factory)' \
    'dgx_romfs_create_partition_image(factory PROGRAM a 1 KIT ../pack)'
idf reconfigure || fail "expected the configure with KIT to pass for the partition factory"
ninja -C "$build" -t commands factory-kit 2>>"$log" | grep -qF fail.cmake || fail "expected factory-kit to fail"

# ---- Unix Makefiles and make -j8, from nothing: no rule runs twice at once, a rule of the program finds the list of the
# methods made, and a second build changes nothing ----
restore_project
declare_methods
rm -f "$proj/sdkconfig"
build=$work/build-make
image=$build/dgx_romfs/res.romfs
if idf -G "Unix Makefiles" -D SDKCONFIG="$build/sdkconfig" reconfigure; then
    if make -C "$build" -j8 >"$log" 2>&1; then
        [ "$(listed)" = "${fonts}hello.txt $needed" ] || fail "expected the files of the needs in the pack of make, not: $(listed)"
        [ "$(methods)" = "kid_run " ] || fail "expected the method of the script in C by make, not: $(methods)"
        stamp=$(stat -c %y "$image")
        make -C "$build" -j8 >"$log" 2>&1 || fail "expected a second build by make to succeed"
        [ "$(stat -c %y "$image")" = "$stamp" ] || fail "expected a second build by make to leave the image alone"
    else
        fail "expected make -j8 to build the project"
    fi
else
    fail "expected the configure for Unix Makefiles to pass"
fi
build=$work/build
image=$build/dgx_romfs/res.romfs

# ---- the linux target: the same pack, found by the program in DGX_ROMFS_DIR ----
if pkg-config --exists sdl2 2>/dev/null; then
    restore_project
    cp "$here/project/script.tcl" "$proj/script.tcl"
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
        for path in ${font:+fonts/hand.dgxf} pictures/icon.dgxi tcl/script.dgxt; do
            printf '%s\n' "$said" | grep -q "res/$path: [1-9][0-9]* bytes" ||
                fail "expected the program on the computer to find $path"
        done
    else
        fail "expected the build for linux to succeed"
    fi
else
    echo "check_cmake.sh: no SDL2 on the computer: the linux target is skipped"
fi

[ "$failed" = 0 ] && echo "check_cmake.sh: ok"
exit "$failed"

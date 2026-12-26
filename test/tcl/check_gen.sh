#!/bin/sh
# The C files dgx_tclc -H makes of a file of descriptions build without a
# warning, as C and as C++; and names that would be made twice are errors
# of the file, with its line.
#
#   check_gen.sh dgx_tclc build-folder
set -e
TCLC=$1
OUT=$2/gen
INC=../../include
mkdir -p "$OUT"
for f in keywords macros signs structs binds classes dashes owner bare_owner numbers prefixes functions; do
    "$TCLC" -H gen/$f.tcmd -o "$OUT/$f"
    ${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -I$INC -I"$OUT" -Igen -Istubs -c "$OUT/$f.c" -o "$OUT/$f.o"
    ${CXX:-g++} -std=c++11 -pedantic -Wall -Wextra -Werror -Wno-unused-parameter -I$INC -I"$OUT" -Igen -Istubs -x c++ -c "$OUT/$f.c" -o "$OUT/$f-cxx.o"
done
# a word of an enum that begins with a dash keeps it, as GD_DIR__1, but the name of an option of a group loses it
for want in GD_DIR__1 GD_DIR_1 GD_WHICH_TEXT GD_WHICH_TINT; do
    if ! grep -qw "$want" "$OUT/dashes.h"; then
        echo "check_gen.sh: gen/dashes.tcmd makes no $want: $(grep GD_ "$OUT/dashes.h")" >&2
        exit 1
    fi
done
# a line prefix names the functions below it, and the first one all the rest
for want in "gx_commands;" "gx_lamp_type;" "} gx_side_t;" "} gx_cell_tell_way_t;" "} gx_role_tell_way_t;" "gx_look(" "gx_cell_tell(" "gx_role_tell(" "gx_stop("; do
    if ! grep -qF "$want" "$OUT/prefixes.h"; then
        echo "check_gen.sh: gen/prefixes.tcmd makes no $want: $(grep gx_ "$OUT/prefixes.h")" >&2
        exit 1
    fi
done
# a template names the functions, and the prefix all the rest
for want in "gf_commands;" "gf_lamp_type;" "} gf_side_t;" "} gf_cell_tell_way_t;" "} gf_role_tell_way_t;" "gf_look(" "gf_cell_tell(" "gf_role_tell(" "gf_talk_role_tell("; do
    if ! grep -qF "$want" "$OUT/functions.h"; then
        echo "check_gen.sh: gen/functions.tcmd makes no $want: $(grep gf_ "$OUT/functions.h")" >&2
        exit 1
    fi
done
# the members of an enum of numbers the set gives are constants of a C enum, by their numbers: 010 is ten, as in the scripts
for want in "GN_DIR_UP = 1," "GN_DIR_DOWN = -1," "GN_DIR_FAR = 10," "} gn_dir_t;"; do
    if ! grep -qF "$want" "$OUT/numbers.h"; then
        echo "check_gen.sh: gen/numbers.tcmd makes no $want: $(grep -i gn_dir "$OUT/numbers.h")" >&2
        exit 1
    fi
done
# the constants are macros of the values the scripts see: 0x10 is sixteen, a float has its f, a text is as written
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -I$INC -I"$OUT" -Igen gen/numbers_check.c -o "$OUT/numbers_check"
if ! "$OUT/numbers_check"; then
    echo "check_gen.sh: the constants of gen/numbers.tcmd are not in C what the scripts see: $(grep '#define' "$OUT/numbers.h")" >&2
    exit 1
fi
# a file of constants only, read after the description that declares its enum: a header alone, the members of the enum
# macros by the name of the enum, as the members a set gives are
rm -f "$OUT/consts.h" "$OUT/consts.c"
"$TCLC" -H consts.tcmd -c cmds.tcmd -o "$OUT/consts"
if [ -e "$OUT/consts.c" ]; then
    echo "check_gen.sh: a file of constants gave a C file" >&2
    exit 1
fi
for want in "#define TCL_CONSTS_TICK_MS 12" "#define TCL_CONSTS_HZ 83.3333359f" '#define TCL_CONSTS_LABEL "a b"' \
    "#define TCL_CONSTS_LEVEL_OFF (-1)"; do
    if ! grep -qxF "$want" "$OUT/consts.h"; then
        echo "check_gen.sh: consts.tcmd makes no $want: $(grep '#define' "$OUT/consts.h")" >&2
        exit 1
    fi
done
printf '#include "consts.h"\nstatic const char *label = TCL_CONSTS_LABEL;\nfloat hz(void) { return label[0] ? TCL_CONSTS_HZ : TCL_CONSTS_LEVEL_HIGH; }\n' >"$OUT/consts_use.c"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -I"$OUT" -c "$OUT/consts_use.c" -o "$OUT/consts_use.o"
${CXX:-g++} -std=c++11 -pedantic -Wall -Wextra -Werror -I"$OUT" -x c++ -c "$OUT/consts_use.c" -o "$OUT/consts_use-cxx.o"
# a structure in C that is not as its description says does not build, as C or as C++, and the error says which member
"$TCLC" -H gen/mistyped.tcmd -o "$OUT/mistyped"
for lang in c c++; do
    if ${CC:-gcc} -x $lang -I$INC -I"$OUT" -Igen -c "$OUT/mistyped.c" -o "$OUT/mistyped.o" 2>"$OUT/mistyped.err"; then
        echo "check_gen.sh: gen/mistyped.tcmd built as $lang" >&2
        exit 1
    fi
    for want in "gen_bad_t.n must be int16_t, as int16 in gen/mistyped.tcmd says" \
        "gen_bad_t.s must be char[5], as string 5 in gen/mistyped.tcmd says" \
        "gen_bad_t.w must be int32_t, as int32 in gen/mistyped.tcmd says; on the ESP32 it is a long, not an int"; do
        if ! grep -qF "$want" "$OUT/mistyped.err"; then
            echo "check_gen.sh: gen/mistyped.tcmd as $lang does not say \"$want\": $(cat "$OUT/mistyped.err")" >&2
            exit 1
        fi
    done
done
# a type of references whose objects are no pointers does not build, as C or as C++, and the error says which
"$TCLC" -H gen/notpointer.tcmd -o "$OUT/notpointer"
for lang in c c++; do
    if ${CC:-gcc} -x $lang -I$INC -I"$OUT" -Igen -c "$OUT/notpointer.c" -o "$OUT/notpointer.o" 2>"$OUT/notpointer.err"; then
        echo "check_gen.sh: gen/notpointer.tcmd built as $lang" >&2
        exit 1
    fi
    if ! grep -qF "the objects of the references &h, uint64_t in gen/notpointer.tcmd, must be pointers" "$OUT/notpointer.err"; then
        echo "check_gen.sh: gen/notpointer.tcmd as $lang does not say why: $(cat "$OUT/notpointer.err")" >&2
        exit 1
    fi
done
fails() {
    if "$TCLC" -H gen/$1.tcmd -o "$OUT/$1" 2>"$OUT/$1.err"; then
        echo "check_gen.sh: gen/$1.tcmd was taken" >&2
        exit 1
    fi
    if ! grep -qF "$2" "$OUT/$1.err"; then
        echo "check_gen.sh: gen/$1.tcmd gives \"$(cat "$OUT/$1.err")\", not \"$2\"" >&2
        exit 1
    fi
}
fails twice-enum "gen/twice-enum.tcmd:2: the name TW_COLOR_RED in C would be made twice"
fails twice-type "gen/twice-type.tcmd:3: the name ty_mode_t in C would be made twice"
fails twice-const "gen/twice-const.tcmd:3: the name TC_M_B_C in C would be made twice"
fails twice-param "gen/twice-param.tcmd:2: the name new_ in C would be made twice"
fails twice-desc "gen/twice-desc.tcmd:3: the name set_desc in C would be made twice"
fails twice-ref "gen/twice-ref.tcmd:3: the name tr_x_type in C would be made twice"
fails twice-release "gen/twice-release.tcmd:3: the name tr_release_x in C would be made twice"
fails twice-class "gen/twice-class.tcmd:4: the name tc_pane_class in C would be made twice"
fails twice-given "gen/twice-given.tcmd:3: the name TG_LAMP_G_ON in C would be made twice"
fails twice-field "gen/twice-field.tcmd:3: the name ow_field_t in C would be made twice"
fails twice-macro "gen/twice-macro.tcmd:5: the name TM_DIR_UP in C would be made twice"
# the old descriptions of the commands, -O: the tables build as C and as C++, an entry for each description that differs,
# one of two versions told once, and only for the commands kept
"$TCLC" -H old/old.tcmd -O old/1/old.tcmd -O old/2/old.tcmd -o "$OUT/old"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -I$INC -I"$OUT" -Iold -c "$OUT/old.c" -o "$OUT/old.o"
${CXX:-g++} -std=c++11 -pedantic -Wall -Wextra -Werror -Wno-unused-parameter -I$INC -I"$OUT" -Iold -x c++ -c "$OUT/old.c" -o "$OUT/old-cxx.o"
entries() {
    sed -n '/commands_old\[\] = {/,/^};/p' "$OUT/old.c" | grep -c "adapt_old$1_" || true
}
if [ "$(entries 1)" != 11 ] || [ "$(entries 2)" != 3 ]; then
    echo "check_gen.sh: old/old.tcmd keeps $(entries 1) descriptions of old/1 and $(entries 2) of old/2, not 11 and 3" >&2
    exit 1
fi
: >"$OUT/none.used"
"$TCLC" -H old/old.tcmd -O old/1/old.tcmd -u "$OUT/none.used" -k mode -o "$OUT/old"
if [ "$(entries 1)" != 1 ]; then
    echo "check_gen.sh: old/old.tcmd with mode alone kept has $(entries 1) old descriptions" >&2
    exit 1
fi
"$TCLC" -H old/old.tcmd -O old/old.tcmd -o "$OUT/old"
if grep -q "commands_old" "$OUT/old.c"; then
    echo "check_gen.sh: old/old.tcmd beside itself makes a table of old descriptions" >&2
    exit 1
fi
# changes after which a module compiled before would not run, or would mean something else
breaks() {
    printf '%s\n' "$1" >"$OUT/was.tcmd"
    printf '%s\n' "$2" >"$OUT/is.tcmd"
    if "$TCLC" -H "$OUT/is.tcmd" -O "$OUT/was.tcmd" -o "$OUT/is" 2>"$OUT/is.err"; then
        echo "check_gen.sh: \"$2\" was taken after \"$1\"" >&2
        exit 1
    fi
    if ! grep -qF "$3" "$OUT/is.err"; then
        echo "check_gen.sh: \"$2\" after \"$1\" gives \"$(cat "$OUT/is.err")\", not \"$3\"" >&2
        exit 1
    fi
}
breaks "command a b" "command a c" "the command \"a b\" is gone"
breaks "command a {n int}" "command a" "the word \"n\" is gone"
breaks "command a {-n int}" "command a {-m int}" "the word \"-n\" is gone"
breaks "command a {n int}" "command a {n int} {m int}" "the new word \"m\" has to be given"
breaks "command a {n int 1}" "command a {n int}" "the word \"n\" could be left out and has to be given now"
breaks "command a {n int} {r args}" "command a {n int} {m int 1} {r args}" "the word \"m\" was args and is int now"
breaks "command a {n float}" "command a {n int}" "the word \"n\" was float and is int now"
breaks "command a {n int} {t any}" "command a {t any} {n int}" "the word \"t\" was int and is any now"
breaks "command a {-n}" "command a {-n bool}" "the word \"n\" was a flag and is bool now"
breaks "command a {n {enum x y}}" "command a {n {enum x z}}" "\"y\" is no word of the enum \"n\" any more"
breaks "enum e {A 1}
command a {n e}" "enum e {A 2}
command a {n e}" "the member \"A\" of the enum \"e\" is gone"
breaks "owner o_t
field x y
command a" "owner o_t
field y x
command a" "the field \"x\" of the owner is gone"
echo "check_gen.sh: ok"

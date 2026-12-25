#!/bin/sh
# Words of the kind phrase and the list of them, dgx_tclc -P; and modules
# run on the computer, dgx_tclc -r.
#
#   check_phrases.sh dgx_tclc build-folder
set -e
TCLC=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
OUT=$2/phrases
rm -rf "$OUT"
mkdir -p "$OUT"
cd "$OUT"
fail() {
    echo "check_phrases.sh: $1" >&2
    exit 1
}

cat >say.tcmd <<'EOF'
prefix tcl_say_
command say {text phrase}
command ask {text phrase} {-hint phrase} {yes phrase {}}
command later {code script}
enum role {guard 1} {prince 2}
command talk {who role} {text phrase} {plural phrase {}} {-mood enum calm loud} {-times int 1} {-now} {-then script} {rest args}
command on {what callback}
type actor {actor_t *}
class actor actor
constructor actor {label any}
instance actor tell {text phrase} {-loud}
EOF

# the numbers: one for each text of a class, the scripts in a method among them; the class of the method that has the call
cat >guard.tcl <<'EOF'
say "Halt!"
oo::class create guard {
    superclass actor
    constructor {} { next bob; say "I am here" }
    method run {} {
        say "Halt!"
        ask {Who goes
there?} -hint "a \"name\"" ""
        later {say "Halt!"}
        later {say "Bye"}
        my tell "Halt!" -loud
        if {1} { say "two  spaces" }
    }
}
EOF
cat >prince.tcl <<'EOF'
oo::class create prince {
    superclass actor
    method run {} { say "Halt!"; later {say "Bye"} }
}
proc other {} { say "Halt!"; say Привет }
set g [guard new]
$g run
EOF
cat >want.txt <<'EOF'
0 {} Halt! guard.tcl 1
1 guard {I am here} guard.tcl 4
2 guard Halt! guard.tcl 6
3 guard Who\ goes\nthere? guard.tcl 7
4 guard {a "name"} guard.tcl 8
5 guard Bye guard.tcl 10
6 guard {two  spaces} guard.tcl 12
7 prince Halt! prince.tcl 3
8 prince Bye prince.tcl 3
9 {} Привет prince.tcl 5
EOF
"$TCLC" -c say.tcmd -P phrases.txt -o m.dgxt guard.tcl prince.tcl
grep -v "^call " phrases.txt | cmp -s want.txt - || fail "dgx_tclc -P gives
$(cat phrases.txt)"
# a call has the number, not the text; the text of a script for later is kept, with the phrases in it
for text in 'I am here' 'there?' 'two  spaces' 'Привет'; do
    if grep -qaF "$text" m.dgxt; then fail "the module holds the phrase \"$text\""; fi
done
# the calls: the numbers of their phrases, and the other words written as they are
cat >talk.tcl <<'EOF'
oo::class create g {
    superclass actor
    method run {n} {
        talk guard One Many
        talk guard One
        talk prince Two One -mood loud -now a "b c"
        talk $n One Many -times 3 a $n
        talk guard "" "" -times 2
        talk guard One ""
        later {talk prince {two
lines} -then {puts hi} -times $n}
        my tell One -loud
    }
}
g create x; x run 1; x tell Many
if {1} { say Many }
EOF
cat >want.txt <<'EOF'
0 g One talk.tcl 4
1 g Many talk.tcl 4
2 g Two talk.tcl 6
3 g two\nlines talk.tcl 10
4 {} Many talk.tcl 15
call g talk talk.tcl 4 {text 0 plural 1} {who 1}
call g talk talk.tcl 5 {text 0} {who 1}
call g talk talk.tcl 6 {text 2 plural 0} {who 2 mood loud now 1 rest {a {b c}}}
call g talk talk.tcl 7 {text 0 plural 1} {times 3}
call g talk talk.tcl 9 {text 0 plural -1} {who 1}
call g talk talk.tcl 10 {text 3} {who 2}
call g {actor tell} talk.tcl 12 {text 0} {loud 1}
call {} {actor tell} talk.tcl 15 {text 4} {}
call {} say talk.tcl 16 {text 4} {}
EOF
"$TCLC" -c say.tcmd -P phrases.txt -o m.dgxt talk.tcl
cmp -s want.txt phrases.txt || fail "dgx_tclc -P of the calls gives
$(cat phrases.txt)"
# the list changes nothing in the module
"$TCLC" -c say.tcmd -o plain.dgxt talk.tcl
cmp -s m.dgxt plain.dgxt || fail "the module made with -P differs from that made without it"
# a module without phrases has an empty list
echo 'puts 1' >none.tcl
"$TCLC" -P none.txt none.tcl
if [ ! -f none.txt ] || [ -s none.txt ]; then fail "the list of a module without phrases is not an empty file"; fi

# what is no text written in the call is an error of the build
stops() {
    printf '%s\n' "$1" >e.tcl
    if "$TCLC" -c say.tcmd e.tcl 2>e.err; then fail "\"$1\" was taken"; fi
    grep -qF "$2" e.err || fail "\"$1\" gives \"$(cat e.err)\", not \"$2\""
}
IS='is a phrase, a text written in the call as it is and numbered when the call is compiled into a module'
stops 'set a 1; say $a' "e.tcl:1: word \"text\" $IS"
stops 'set a 1; say "n $a"' "word \"text\" $IS"
stops 'say [string cat a b]' "word \"text\" $IS"
stops 'set a 1; ask hi -hint $a' "word \"hint\" $IS"
stops 'say {*}hi' 'a call of a command that takes a phrase has no {*}: word "text"'
stops 'ask hi -options -hint a' 'a call of a command that takes a phrase has no -options: word "text"'
stops 'on {ask hi}' 'a callback cannot give a command its phrase, which only a call written in a script has'
stops 'proc p {} { tailcall say hi }' 'a phrase'
stops 'oo::class create g { superclass actor; method m {} { set a 1; my tell $a } }
g create x; x m' "word \"text\" $IS"
stops 'oo::class create g { superclass actor; method m {} { set a {}; my tell {*}$a } }
g create x; x m' 'has no {*}'
stops 'set a {}; actor create x bob; x tell {*}$a' 'has no {*}'
stops 'actor create x bob; x tell hi -options -loud 1' 'has no -options'

# descriptions
describes() {
    printf '%s\n' "$1" >e.tcmd
    if "$TCLC" -H e.tcmd -o e 2>e.err; then fail "\"$1\" was taken"; fi
    grep -qF "$2" e.err || fail "\"$1\" gives \"$(cat e.err)\", not \"$2\""
}
describes 'command a {t phrase hello}' 'a word of the kind phrase that may be left out has the empty value, which is none: {t phrase {}}'
describes 'bind a f {t phrase}' 'a bound function cannot take word "t" of the kind phrase'

# -r: what the files print, one module of them all, after the modules of -m
cat >lib.tcl <<'EOF'
proc form {n} { expr {$n % 10 == 1 && $n % 100 != 11 ? 0 : 1} }
EOF
"$TCLC" -L -o lib.dgxt lib.tcl
cat >table.tcl <<'EOF'
for {set n 0} {$n < 12} {incr n} { lappend t [form $n] }
puts "static const char forms\[\] = {[join $t ,]};"
after 1 { puts later }
EOF
"$TCLC" -r -m lib.dgxt table.tcl >table.out
printf 'static const char forms[] = {1,0,1,1,1,1,1,1,1,1,1,1};\nlater\n' | cmp -s - table.out || fail "-r prints
$(cat table.out)"
"$TCLC" -r lib.tcl table.tcl | cmp -s - table.out || fail "-r of two files differs from that of a file and a library"

# the constants and the enums of a description
printf 'const LIMIT 7\nenum mood\nenum mood {calm 1} {alert 4}\n' >consts.tcmd
echo 'puts [list $LIMIT $alert]' >consts.tcl
[ "$("$TCLC" -r -c consts.tcmd consts.tcl)" = '7 4' ] || fail "-r with the constants of a description prints $("$TCLC" -r -c consts.tcmd consts.tcl)"

# an error of the script, and of compiling: the place, and the exit code 1
runs_bad() {
    printf '%b\n' "$1" >e.tcl
    code=0
    "$TCLC" -r -c say.tcmd e.tcl >e.out 2>e.err || code=$?
    [ $code = 1 ] || fail "-r of \"$1\" ends with the exit code $code"
    grep -qF "$2" e.err || fail "-r of \"$1\" gives \"$(cat e.err)\", not \"$2\""
}
runs_bad 'puts 1\nputs [expr {1 / 0}]' 'e.tcl:2: divide by zero'
[ "$(cat e.out)" = 1 ] || fail "-r loses what was printed before an error"
runs_bad 'puts "' 'e.tcl:1: missing "'
runs_bad 'say hi' 'say'
runs_bad 'set l x; while 1 { append l $l }' 'out of memory'
for opts in '-o x.dgxt' '-S' '-P x.txt' '-p x.txt' '-u x.txt' '-H say.tcmd'; do
    if "$TCLC" -r $opts none.tcl >/dev/null 2>&1; then fail "-r was taken with $opts"; fi
done
echo "check_phrases.sh: ok"

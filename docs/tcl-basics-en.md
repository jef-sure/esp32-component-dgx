# Tcl basics

[Русская версия](tcl-basics-ru.md)

*For: a programmer who knows C and has not written Tcl, or knows Tcl from
`tclsh` and wants to see where DGX differs. Lessons in the order Tcl
tutorials follow, each with examples that run on the computer.*

The examples run in `dgx_tclsh`, the Tcl of DGX on the computer;
[Getting started](tcl-start-en.md) shows how to build it. Save an example
to a file and run it:

```sh
examples/tcl_host/build-host/dgx_tclsh lesson.tcl
```

or type its lines at the prompt of `dgx_tclsh` started without a file.
Each example is followed by what it prints. The same file prints the same
in `tclsh` 8.6, unless the lesson says otherwise.

A file is compiled whole before it runs, as the firmware build compiles a
script. Some mistakes that `tclsh` finds only when it reaches them, such as
an unknown command, stop a file in `dgx_tclsh` before its first line runs,
and the message starts with the file and the line:
`lesson.tcl:6: invalid command name "aera"`. At the prompt each line is
compiled on its own, and such an error comes when the line runs, as in
`tclsh`. An error found while the file runs is printed with the same
`file:line:` in front, then the chain of calls, as `tclsh` prints it.

1. [Commands and output](#1-commands-and-output)
2. [Variables](#2-variables)
3. [Substitution and grouping](#3-substitution-and-grouping)
4. [Expressions and numbers](#4-expressions-and-numbers)
5. [Conditions](#5-conditions)
6. [Loops](#6-loops)
7. [Procedures](#7-procedures)
8. [Variable scope](#8-variable-scope)
9. [Lists](#9-lists)
10. [Strings](#10-strings)
11. [Dictionaries](#11-dictionaries)
12. [Structures](#12-structures)
13. [Constants and enums](#13-constants-and-enums)
14. [Errors](#14-errors)
15. [Time and pauses](#15-time-and-pauses)
16. [Classes and objects](#16-classes-and-objects)
17. [What DGX does differently](#17-what-dgx-does-differently)

## 1. Commands and output

A Tcl script is a sequence of commands. A command is a line of words
separated by spaces: the first word names the command, the others are its
arguments. A semicolon also ends a command, so two commands can share a
line.

```tcl
puts "Hello, world"
puts -nonewline "one, "
puts "two"
puts three; puts four    ;# two commands on one line
# a comment runs to the end of the line
puts stdout "to the standard output"
```

```
Hello, world
one, two
three
four
to the standard output
```

- `puts` prints its argument and a newline; `-nonewline` leaves the
  newline out.
- `#` starts a comment only where a command could start. After a command
  on the same line, the comment needs a semicolon first: `;#`.
- `puts stdout text` and `puts stderr text` name a channel. In a firmware
  both go to the output function the program gives the interpreter,
  usually the serial port. There are no files.

**Try:** print two lines with one `puts`, putting `\n` between them.

## 2. Variables

`set name value` creates or changes a variable, and `$name` is replaced by
its value. A variable needs no declaration and has no type: every value is
a string, and the command that uses it decides how to read it.

```tcl
set name Anna
set count 3
puts "$name has $count apples"
incr count
incr count 10
append name " Smith"
puts "$name: $count"
puts [set count]
puts "${count}th apple"
unset count
puts [info exists count]
```

```
Anna has 3 apples
Anna Smith: 14
14
14th apple
0
```

- `set name` without a value returns the value.
- `incr` adds an integer, 1 when none is given; `append` adds text to the
  end.
- `${count}` marks where the name ends: `$countth` would look for a
  variable `countth`.
- `unset` removes a variable; `info exists` tells whether one exists.
  Reading a variable that does not exist is an error:
  `can't read "y": no such variable`.

Inside the interpreter a value keeps the form it was last used in. A number
that a loop counts with stays a number and is not turned into text and
back.

**Try:** count to 3 with `incr` and print the count after each step.

## 3. Substitution and grouping

Before a command runs, four kinds of substitution are made in its words:

- `$name` is replaced by the value of the variable;
- `[script]` is replaced by the result of the script;
- `$(expression)` is replaced by the value of the expression; `tclsh` has
  no such form;
- a backslash sequence is replaced by the character it stands for: `\n`,
  `\t`, `\$`, `\[`, `\u0416`.

Double quotes group text with spaces into one word, and the substitutions
are made inside it. Braces group a word with no substitution at all.

```tcl
set x 5
puts "x is $x, the next is $($x + 1)"
puts {x is $x, the next is $($x + 1)}
puts "a tab:\tand a dollar: \$x"
set s "two words"
puts [string length $s]
set items {b c}
puts [list a $items d]
puts [list a {*}$items d]
```

```
x is 5, the next is 6
x is $x, the next is $($x + 1)
a tab:	and a dollar: $x
9
a {b c} d
a b c d
```

- A substitution is made once, and its result is not scanned again.
- A substitution never splits a word: `$s` holds a space and is still one
  argument of `string length`.
- `{*}` before a word makes each element of its value, a list, a separate
  word.
- Braces are how code is passed to a command: the bodies of `if`, `while`
  and `proc` are written in braces, and the compiler compiles them where
  they stand.

The whole syntax is twelve rules, on the
[Tcl(n)](https://www.tcl-lang.org/man/tcl8.6/TclCmd/Tcl.htm) manual page,
and DGX follows them, with `$(expression)` added.

**Try:** print `$(2 + 2)` once in double quotes and once in braces.

## 4. Expressions and numbers

`expr` evaluates an expression. The operators are those of C, with `**`
for a power, `eq` and `ne` to compare strings, and `in` and `ni` to look
for an element in a list.

```tcl
set x 7
puts [expr {$x * 2 + 1}]
puts [expr {$x / 2}]
puts [expr {$x / 2.0}]
puts [expr {-$x / 2}]
puts [expr {-$x % 2}]
puts [expr {2 ** 10}]
puts [expr {0x10 + 0b101}]
puts [expr {max(3, $x, 4)}]
puts [expr {$x > 3 && $x < 10}]
puts [expr {$x == 7 ? "seven" : "other"}]
puts [expr {"b" in {a b c}}]
```

```
15
3
3.5
-4
1
1024
21
7
1
seven
1
```

- Integer division rounds down, and the remainder takes the sign of the
  divisor: `-7 / 2` is -4 and `-7 % 2` is 1, where C gives -3 and -1.
  This is Tcl's rule, not C's.
- An integer and a float give a float: `7 / 2.0` is 3.5.
- The functions are `abs`, `int`, `round`, `double`, `floor`, `ceil`,
  `sqrt`, `exp`, `log`, `log10`, `sin`, `cos`, `tan`, `asin`, `acos`,
  `atan`, `atan2`, `pow`, `fmod`, `hypot`, `min`, `max`, `bool`, `rand`,
  `srand`, and five of DGX's own: `float`, the same as
  `double`, `bits`, `smoothstep`, `muldiv` and `int64_t`.

**The short form.** `$($x * 2 + 1)` is `[expr {$x * 2 + 1}]`, and works
the same way and as fast. `tclsh` does not know it, so a script that is to
run there too is written with `expr`.

```tcl
set x 7
set y $($x * 2 + 1)
puts "$y $($y / 2)"
```

```
15 7
```

**Braces.** The expression goes in braces: `expr {$x + 1}`. Without them
Tcl substitutes the text twice and evaluates it more slowly. In a file for
DGX an expression with a substitution and no braces does not compile:

```tcl
set a 2
puts [expr $a + 1]
```

```
lesson.tcl:2: expression of "expr" must be in braces or have no substitution
```

The conditions of `if`, `while` and `for` follow the same rule. At the
prompt of `dgx_tclsh`, and in the console of a firmware, such an
expression works as in `tclsh`.

**Numbers.** This is where DGX differs most from `tclsh`, because the
ESP32 chips compute in 32 bits and most of them have no hardware for
`double`:

- An integer has 32 bits, from -2147483648 to 2147483647. A result that
  does not fit is the error `integer overflow` and never wraps around.
  `tclsh` 8.6 has integers of any size and prints 0 and 2147483648 here.
  For larger numbers, such as a time in microseconds, there are
  [integers of 64 bits](tcl-reference-en.md#integers-of-64-bits),
  `[int64_t $n]`:

  ```tcl
  set big 2147483647
  puts [catch {expr {$big + 1}} msg]
  puts $msg
  ```

  ```
  1
  integer overflow
  ```

- A float is a C `float` of 32 bits, about 7 significant digits. Its text
  is the shortest one that reads back as the same `float`. `tclsh` uses
  `double` and prints 33.333333333333336, 1.4142135623730951,
  0.30000000000000004 and 123456789.0:

  ```tcl
  puts [expr {100.0 / 3}]
  puts [expr {sqrt(2)}]
  puts [expr {0.1 * 3}]
  puts [expr {123456789.0}]
  ```

  ```
  33.333332
  1.4142135
  0.3
  123456790.0
  ```

- A leading zero does not make a number octal: `010` is 10, as in Tcl 9.
  `expr {010 + 1}` gives 11 in DGX and 9 in `tclsh` 8.6.

**Comparisons.** `==` and `!=` compare numbers as numbers and anything else
as strings. `<`, `>`, `<=` and `>=` take numbers only, and a string that is
not a number is an error:

```tcl
set a apple
set b banana
puts [expr {$a < $b}]
```

```
lesson.tcl:3: can't use non-numeric string as operand of "<"
    while executing
"expr {$a < $b}"
    invoked from within
"puts [expr {$a < $b}]"
    (file "lesson.tcl" line 3)
```

`tclsh` 8.6 prints 1, comparing the two strings. To order strings, DGX
has `lt`, `gt`, `le` and `ge`, as Tcl 9 does; `tclsh` 8.6 does not know
them. `eq` and `ne` always compare strings:

```tcl
puts [expr {"10" == "10.0"}]
puts [expr {"10" eq "10.0"}]
puts [expr {"apple" lt "banana"}]
puts [expr {"10" lt "9"}]
```

```
1
0
1
1
```

**Bits.** `&`, `|`, `^`, `~`, `<<` and `>>` work on signed numbers, as in
Tcl. For registers and masks DGX adds `<<<` and `>>>`, which shift all 32
bits as an unsigned number; `tclsh` has no such operators:

```tcl
set mask [expr {1 <<< 31}]
puts $mask
puts [format %x $mask]
puts [expr {-1 >>> 28}]
```

```
-2147483648
80000000
15
```

**Try:** evaluate `2 ** 31`, then `2.0 ** 31`.

## 5. Conditions

`if` takes a condition, an expression in braces, and a body to run when it
is true; `elseif` and `else` add more branches.

```tcl
foreach t {12 21 30} {
    if {$t < 18} {
        puts "$t: cold"
    } elseif {$t > 25} {
        puts "$t: hot"
    } else {
        puts "$t: fine"
    }
}
```

```
12: cold
21: fine
30: hot
```

A number is true unless it is zero. The words `true`, `yes` and `on` are
true, `false`, `no` and `off` are false, in any case:

```tcl
foreach v {1 0 yes no on off true false 5} {
    puts -nonewline "$v:[expr {$v ? "T" : "F"}] "
}
puts ""
```

```
1:T 0:F yes:T no:F on:T off:F true:T false:F 5:T 
```

`switch` compares a string with patterns and runs the body of the first
that matches. A body of `-` falls through to the next one, and `default`
matches anything. `-glob` takes patterns with `*` and `?`, and `--` ends
the options, so a value that begins with a minus is not taken for one:

```tcl
foreach cmd {start stop status reboot} {
    switch $cmd {
        start -
        stop    { puts "$cmd: the motor" }
        status  { puts "$cmd: all is well" }
        default { puts "$cmd: unknown command" }
    }
}
foreach file {main.c util.h notes.txt} {
    switch -glob -- $file {
        *.c     { puts "$file: C source" }
        *.h     { puts "$file: header" }
        default { puts "$file: something else" }
    }
}
```

```
start: the motor
stop: the motor
status: all is well
reboot: unknown command
main.c: C source
util.h: header
notes.txt: something else
```

DGX has no regular expressions, so `switch -regexp` does not compile:
`switch -regexp is not supported`.

**Try:** a `switch` that turns `mon` … `sun` into 1 … 7.

## 6. Loops

`while` repeats its body while the condition is true; `for` adds a start
and a step; `foreach` takes the elements of a list, one or several at a
time, or of several lists side by side.

```tcl
set i 0
while {$i < 3} {
    puts "while $i"
    incr i
}
for {set i 10} {$i > 0} {incr i -4} {
    puts "for $i"
}
foreach {name pin} {red 4 green 16 blue 17} {
    puts "$name on GPIO $pin"
}
foreach a {1 2 3} b {x y z} {
    puts -nonewline "$a$b "
}
puts ""
```

```
while 0
while 1
while 2
for 10
for 6
for 2
red on GPIO 4
green on GPIO 16
blue on GPIO 17
1x 2y 3z 
```

`continue` goes to the next turn, `break` leaves the loop. `lmap` is
`foreach` that collects the results of its body into a list; a turn ended
by `continue` adds nothing:

```tcl
foreach n {1 2 3 4 5 6 7 8 9} {
    if {$n % 2} continue
    if {$n > 6} break
    puts -nonewline "$n "
}
puts ""
puts [lmap n {1 2 3 4} {expr {$n * $n}}]
puts [lmap n {1 2 3 4 5 6} {if {$n % 2} continue; set n}]
```

```
2 4 6 
1 4 9 16
2 4 6
```

**Try:** a multiplication table from 1 to 5 with two nested `for` loops.

## 7. Procedures

`proc` defines a procedure: its name, its parameters and its body. The
result of a procedure is that of `return`, or of the last command of the
body.

```tcl
proc area {w h} {
    expr {$w * $h}
}
puts [area 3 4]

proc greet {name {greeting Hello}} {
    return "$greeting, $name!"
}
puts [greet Anna]
puts [greet Anna Hi]

proc total {args} {
    set sum 0
    foreach v $args {incr sum $v}
    return $sum
}
puts [total]
puts [total 1 2 3 4]

proc fact {n} {
    if {$n <= 1} {return 1}
    expr {$n * [fact [expr {$n - 1}]]}
}
puts [fact 10]
puts [info args greet]
```

```
12
Hello, Anna!
Hi, Anna!
0
10
3628800
name greeting
```

- A parameter written as `{name value}` has a default value.
- `args` as the last parameter takes all the remaining arguments as a
  list.
- A call with the wrong number of arguments is an error when it runs, as
  in Tcl: `wrong # args: should be "area w h"`.

The built-in commands cannot be redefined in DGX. In `tclsh` a script may
define `proc set`; here it does not compile:

```
lesson.tcl:1: "set" is a core command and cannot be redefined
```

That is what lets the compiler build the built-in commands right into the
bytecode.

`tailcall` ends the procedure and calls a command in its place. The call
takes the place of the procedure on the stack, so a chain of such calls,
states that hand over to each other, runs in a stack that does not grow:

```tcl
proc countdown {n} {
    puts -nonewline "$n "
    if {$n == 0} {return done}
    tailcall countdown [expr {$n - 1}]
}
puts [countdown 5]
```

```
5 4 3 2 1 0 done
```

**Try:** a procedure `clamp {x lo hi}` that keeps `x` between `lo` and
`hi`.

## 8. Variable scope

Variables at the top level of a script are global. Variables of a
procedure are local and disappear when it returns. `global name` makes a name in
a procedure the global variable, and `$::name` reaches a global variable
without that:

```tcl
set count 0
proc local {} {
    set count 100
    return $count
}
puts "[local] $count"

proc add {n} {
    global count
    incr count $n
}
add 5
add 7
puts $count

proc show {} {
    return "count is $::count"
}
puts [show]
```

```
100 0
12
count is 12
```

`upvar` gives a local name to a variable of the caller, which is how a
procedure changes a variable passed by its name. `uplevel` runs a script
in the variables of a caller; `#0` is the global level:

```tcl
proc swap {aName bName} {
    upvar 1 $aName a $bName b
    set t $a
    set a $b
    set b $t
}
set x 1
set y 2
swap x y
puts "$x $y"

proc job {} {
    uplevel #0 {incr jobs}
}
set jobs 0
job
job
puts $jobs
```

```
2 1
2
```

DGX has no namespaces: a name with `::` inside it, such as `app::count`,
does not compile (`namespaces are not supported`), and `::name` is simply
the global name. The commands of a library are told apart by their first
word instead: `gpio set`, `dgx line`.

**Try:** a procedure `calls` that counts its own calls in a global
variable and returns the count.

## 9. Lists

A list is a string whose words are its elements. An element with spaces is
written in braces, an empty one as `{}`.

```tcl
set pins {4 16 17}
puts [llength $pins]
puts [lindex $pins 0]
puts [lindex $pins end]
puts [lrange $pins 1 end]
lappend pins 21
puts $pins
puts [linsert $pins 1 2]
puts [lreplace $pins 1 2 X]
puts [lsearch $pins 17]
```

```
3
4
17
16 17
4 16 17 21
4 2 16 17 21
4 X 21
2
```

`list` builds a list from its arguments and adds the braces where they are
needed. Lists nest; `lindex` and `lset` take an index for each level:

```tcl
set l [list a {b c} "d e" {}]
puts $l
puts [llength $l]
puts [lindex $l 1]
set m {{1 2} {3 4}}
puts [lindex $m 1 0]
lset m 1 0 30
puts $m
```

```
a {b c} {d e} {}
4
b c
3
{1 2} {30 4}
```

Sorting, joining, splitting:

```tcl
puts [lsort {pear apple fig}]
puts [lsort {5 30 100 8}]
puts [lsort -integer {5 30 100 8}]
puts [lsort -integer -decreasing -unique {5 30 5 8}]
puts [join {192 168 1 10} .]
puts [split "a,b,,c" ,]
lassign {10 20 30} first second
puts "$first $second"
puts [lreverse {1 2 3}]
puts [lrepeat 3 x]
puts [concat {a b} {c d} e]
```

```
apple fig pear
100 30 5 8
5 8 30 100
30 8 5
192.168.1.10
a b {} c
10 20
3 2 1
x x x
a b c d e
```

`lsort` compares strings unless `-integer` or `-real` says otherwise, so
`100` comes before `30`. DGX has no `lsort -command` and no
`lsearch -regexp`.

**Try:** take the readings `21.5 19 23.25 20` and print the lowest and the
highest with `lsort -real` and `lindex`.

## 10. Strings

The `string` command has a subcommand for each operation:

```tcl
set s "Hello, World"
puts [string length $s]
puts [string index $s 0]
puts [string range $s 7 end]
puts [string toupper $s]
puts [string first o $s]
puts [string last o $s]
puts [string map {World Tcl} $s]
puts "<[string trim "  padded  "]>"
puts [string repeat - 10]
puts [string equal abc abc]
puts [string compare apple banana]
puts [string match {*.tcl} main.tcl]
puts [string is integer 42]
puts [string is integer 4.2]
```

```
12
H
World
HELLO, WORLD
4
8
Hello, Tcl
<padded>
----------
1
-1
1
1
0
```

Strings are UTF-8, and `string length`, `index` and `range` count
characters, not bytes:

```tcl
puts [string length "Привет"]
puts [string index "Привет" 1]
puts [string toupper "привет"]
```

```
6
р
ПРИВЕТ
```

A character above U+FFFF, such as an emoji, is one character in DGX, as in
Tcl 9: `string length "a😀b"` is 3, where `tclsh` 8.6 counts 4.

`format` builds text from values by `%` conversions, as `printf` in C
does; `scan` reads values from text:

```tcl
puts [format "%5d|%-5s|%x" 42 ab 255]
puts [format "%s is %d years old" Anna 30]
puts [format "%.2f" 3.14159]
puts [format "%05.1f" 3.14159]
scan "12:34:56" "%d:%d:%d" h m s
puts "$h h $m min $s s"
puts [scan "temp 21.5" "temp %f"]
puts [scan "0x1F" %x]
```

```
   42|ab   |ff
Anna is 30 years old
3.14
003.1
12 h 34 min 56 s
21.5
31
```

Two differences from `tclsh` 8.6 follow from the 32-bit numbers:
`format %x -1` writes 32 bits, `ffffffff`, where `tclsh` writes 64,
`ffffffffffffffff`; and `format %.10f 0.1` shows the precision of a
`float`, `0.1000000015`, where `tclsh` gives `0.1000000000`.

`string is` knows the classes `integer`, `double`, `boolean`, `digit`,
`alpha`, `alnum`, `space`, `upper` and `lower`. The empty string passes
every class, as in Tcl; `-strict` makes it fail: `string is integer ""`
is 1, `string is integer -strict ""` is 0. There are no regular
expressions, `regexp` and `regsub`: `string match`, `string map`, `split`
and `scan` do the usual work.

**Try:** turn the time `5:7:3` into `05:07:03` with `scan` and `format`.

## 11. Dictionaries

A dictionary is a list of keys and values: `red 4 green 16`. The `dict`
command reads and changes it:

```tcl
set led [dict create red 4 green 16 blue 17]
puts [dict get $led green]
puts [dict exists $led white]
dict set led white 21
puts [dict keys $led]
puts [dict size $led]
dict unset led white
dict for {color pin} $led {
    puts "$color -> $pin"
}
set counts {}
foreach word {a b a c a b} {
    dict incr counts $word
}
puts $counts
```

```
16
0
red green blue white
4
red -> 4
green -> 16
blue -> 17
a 3 b 2 c 1
```

`dict set`, `dict unset`, `dict incr`, `dict append` and `dict lappend`
change a dictionary held in a variable, and take a key for each level of
nesting:

```tcl
set cfg {wifi {ssid home pass secret} mqtt {host 10.0.0.2}}
puts [dict get $cfg wifi ssid]
dict set cfg mqtt port 1883
puts [dict get $cfg mqtt]
dict lappend log errors "no sensor"
dict lappend log errors timeout
puts $log
puts [dict merge {a 1 b 2} {b 3 c 4}]
puts [catch {dict get $cfg http} msg]
puts $msg
```

```
home
host 10.0.0.2 port 1883
errors {{no sensor} timeout}
a 1 b 3 c 4
1
key "http" not known in dictionary
```

DGX has no arrays. `array set colors {red 4}` does not compile, as there
is no command `array`, and `set colors(red) 4` is the error
`can't set "colors(red)": no such variable (DGX has no arrays, use a dict or a list)`.
A dictionary does the work of an array and is a value that can be passed to
a procedure and returned, which an array is not; a structure, the next
lesson, takes the place of an array with fixed elements, and
[a vector](tcl-reference-en.md#the-vector-commands) that of a long row of
numbers. `dict with`,
`dict update`, `dict filter`, `dict map` and `dict info` are not in DGX.

**Try:** count the words of a sentence with `split` and `dict incr`.

## 12. Structures

`struct` is a command of DGX; `tclsh` has none. It declares a structure
with named fields, and the name of the structure becomes a command that
makes a value of it. A field is read and written as `$p(x)` and
`set p(x) …`:

```tcl
struct point {x {y 0}}
set p [point 3]
puts $p(x)
puts $p
set p(y) 10
incr p(x)
puts $p
set q $p
set q(x) 0
puts "$p(x) $q(x)"
puts [dict get $p y]

proc moved {pt dx dy} {
    incr pt(x) $dx
    incr pt(y) $dy
    return $pt
}
set r [moved $p 1 1]
puts "$r(x),$r(y)"
```

```
3
x 3 y 0
x 4 y 10
4 0
10
5,11
```

- The command of a structure takes the values of its fields in order. A
  field not given gets its default, the empty string unless the
  declaration names another, as `{y 0}` does.
- A structure is a value: `set q $p` makes a copy, a procedure takes one
  and returns one, a list holds them.
- Its text is a dictionary, `x 4 y 10`, so `dict get` and `dict for` read
  it.
- `incr`, `append` and `lappend` take a field as they take a variable:
  `incr p(x)`.

```tcl
struct reading {sensor value {unit C}}
set all {}
lappend all [reading kitchen 21.5] [reading hall 19.0]
foreach r $all {
    puts "$r(sensor): $r(value) $r(unit)"
}
```

```
kitchen: 21.5 C
hall: 19.0 C
```

A structure in a list is changed in its place by a path: the index of the
element, a dot and the field.

```tcl
struct lamp {name {on 0}}
set room [list [lamp desk] [lamp shelf]]
set i 1
set room($i.on) 1
puts "$room($i.name) $room($i.on)"
puts $room
```

```
shelf 1
{name desk on 0} {name shelf on 1}
```

A path may go on, `$cards(0.flaps.end.rush)`, through lists and structures
at any depth. See [Paths](tcl-reference-en.md#paths) in the reference.

A field the structure does not have is an error, and so are more values
than fields:

```
can't read "p(z)": no such field in struct
too many values for struct "point": it has 2 fields, x and y
```

A C program can show the scripts a structure of its own, and they see it
as a variable of this kind; a misspelt field of such a structure is found
at build time. See the [C API](tcl-c-api-en.md).

**Try:** a structure `rect {x y w h}` and a procedure that returns its
area.

## 13. Constants and enums

`const` and `enum` are commands of DGX.

**Constants.** `const name value` at the top level of a file declares a
constant. The compiler puts its value in place of `$name` wherever the
file reads it, in its procedures too, without `global`. A constant takes
no memory while the script runs.

```tcl
const TICK_MS 20
const HZ [expr {1000.0 / $TICK_MS}]
const LED_PINS {4 16 17}
const DEBUG 0

proc ticks {seconds} {
    expr {$seconds * $HZ}
}
puts [ticks 3]
puts "a tick is $TICK_MS ms, [llength $LED_PINS] LEDs"
if {$DEBUG} {puts "debug output"}
```

```
150.0
a tick is 20 ms, 3 LEDs
```

- The value is written as it is, or as `$(...)` of numbers and the
  constants declared before it. The compiler computes it, and an error in
  it stops the build: `const "BIG": integer overflow`.
- `if {$DEBUG}` with `const DEBUG 0` is decided when the file is compiled.
- A constant cannot be changed: `set TICK_MS 30` does not compile,
  `can't set "TICK_MS": variable is a constant`.
- `const` stands only at the top level of a file. In a procedure it is the
  build error `const stands only at the top level of a file`.

Tcl 9 has a command `const` too, which makes a variable read-only in its
own scope; Tcl 8.6 has none.

**Enums.** An enum gives names to the numbers that a command written in C
takes. The description file of the command declares the enum, and the
members come from the description or from the script. For a lamp,
`lamp.tcmd`:

```tcl
prefix lamp_
enum level {OFF 0} {DIM 30} {FULL 100}
enum scene file
command lamp level {l level}
command lamp scene {s scene}
```

Each line of a description file is a Tcl command. `prefix` begins the
names of the C functions of the commands: `lamp level` calls
`lamp_level()`. `command lamp level {l level}` describes the command
`lamp level` with one word, `l`, of the kind `level`, the enum declared
above it. The whole format is in
[C API: The description file](tcl-c-api-en.md#the-description-file).

The members of `level` are in the description. Those of `scene` are given
by each script file, numbered from 0, or from a number written with a
member:

```tcl
enum scene night reading {party 10} movie
lamp level DIM          ;# the C function gets 30
lamp scene reading      ;# 1
lamp scene movie        ;# 11
set l 55
lamp level $l           ;# a number from a variable is passed as it is: 55
```

The compiler turns a name into its number. A name that is no member stops
the build; with `lamp level HALF` in the second line:

```
scene.tcl:2: bad level "HALF": must be OFF, DIM, or FULL
```

`dgx_tclsh` has no commands written in C, so such a file is checked with
the compiler: `examples/tcl_host/build-host/dgx_tclc -c lamp.tcmd
scene.tcl`. How the C side reads the numbers is in the
[C API](tcl-c-api-en.md).

**Try:** add `const STEP 5` to a file and use it in two procedures
without `global`.

## 14. Errors

`error` raises an error with a message. `catch` runs a script and returns
0 when it succeeds and 1 on an error, with the result or the message in
the variable it is given:

```tcl
if {[catch {expr {1 / 0}} msg]} {
    puts "caught: $msg"
}
puts [catch {set x 5} result]
puts $result
```

```
caught: divide by zero
0
5
```

`throw` raises an error with an error code, a list that a handler can
match. `try` runs a body, handles errors by their code with `trap` or by
their kind with `on error`, and runs `finally` in any case:

```tcl
proc check {v} {
    if {![string is integer -strict $v]} {
        error "not a number: $v"
    }
    if {$v < 0} {
        throw {APP RANGE} "negative: $v"
    }
    return $v
}
foreach v {5 -5 abc} {
    try {
        puts "ok: [check $v]"
    } trap {APP RANGE} {msg} {
        puts "range: $msg"
    } on error {msg} {
        puts "other: $msg"
    } finally {
        puts "checked $v"
    }
}
catch {check -1} msg opts
puts [dict get $opts -errorcode]
```

```
ok: 5
checked 5
range: negative: -5
checked -5
other: not a number: abc
checked abc
APP RANGE
```

After an error, `::errorInfo` holds the chain of calls and `::errorCode`
the code:

```tcl
proc mean {values} {
    set sum 0
    foreach v $values {incr sum $v}
    expr {$sum / [llength $values]}
}
catch {mean {}} msg
puts $::errorInfo
puts $::errorCode
```

```
divide by zero
    while executing
"expr {$sum / [llength $values]}"
    (procedure "mean" line 4)
    invoked from within
"mean {}"
ARITH DIVZERO {divide by zero}
```

- `return -code error "text"` makes a procedure end with an error, as
  `error` does.
- The options `catch` stores in its third variable are `-code`, `-level`,
  `-errorinfo`, `-errorcode` and `-errorline`, as in Tcl 8.6; DGX has no
  `-errorstack`.
- An error that nothing catches ends the script it happened in. In a
  firmware the program gets the message, the file, the line and the chain
  of calls, and the other scripts go on.
- `out of memory` comes when the memory the program gave the scripts runs
  out; `catch` takes it, and the interpreter stays usable.
  `too many nested evaluations (infinite loop?)` comes when the stack of a
  script is full, usually from recursion too deep.

Some errors DGX finds when it compiles. This file prints nothing:

```tcl
puts "start"
gpio_set 4 1
```

```
lesson.tcl:2: invalid command name "gpio_set"
```

`tclsh` prints `start` and fails at the second line. On a board such an
error stops the build of the firmware, with the file and the line, before
anything is flashed.

**Try:** catch `expr {1 / 0}` with `try` and `trap {ARITH DIVZERO}`.

## 15. Time and pauses

Here DGX differs from `tclsh` in the way a program is organized. In
`tclsh`, `after 500` stops the whole program for half a second. In DGX it
pauses only the script that called it; the other scripts and the task of
the program go on.

```tcl
puts "before"
after 500
puts "half a second later"
after 200 {puts "a script run 200 ms later"}
set id [after 300 {puts "never printed"}]
after cancel $id
puts "the main script ends"
```

```
before
half a second later
the main script ends
a script run 200 ms later
```

- `after ms script` runs the script once, `ms` milliseconds later, as a
  script of its own at the global level. It returns an id, `after#0`, and
  `after cancel` with the id cancels the script.
- In `tclsh` such scripts run only from the event loop, `vwait`, so it
  ends this file without running them and prints only the first three
  lines. DGX has no event loop to enter:
  `dgx_tclsh` runs a file until no script is ready and none waits for a
  time, and a firmware runs the scripts as long as the program calls the
  interpreter.

Two scripts that pause take turns:

```tcl
proc ticker {name ms times} {
    for {set i 1} {$i <= $times} {incr i} {
        after $ms
        puts "$name $i"
    }
}
after 0 {ticker fast 100 5}
after 0 {ticker slow 230 2}
puts "both started"
```

```
both started
fast 1
fast 2
slow 1
fast 3
fast 4
slow 2
fast 5
```

`uptime`, a command of DGX, gives the time since the start: a structure of
whole seconds `sec` and microseconds `us`. `uptime since $t` gives the
milliseconds since `$t`; `uptime diff ms $b $a` gives those between two
times, `uptime add $t 250ms` a time later than `$t`, and `uptime min` and
`uptime max` the earliest and the latest of several times.
It measures intervals; it is not the time of day. DGX has no `clock`: the
time of day, from SNTP or a real-time clock, comes from a command the
program adds.

```tcl
set start [uptime]
after 250
puts "[uptime since $start] ms"
set t [uptime]
puts [dict keys $t]
```

```
250 ms
sec us
```

`after next ms` is a pause of DGX's own: it counts from the previous
deadline of the script, not from now, so a loop keeps an even pace however
long its work takes. Ten turns of 100 ms, each with a few milliseconds of
work:

```tcl
# a few milliseconds of work on a computer
proc work {} {
    for {set k 0} {$k < 2000000} {incr k} {}
}
proc turns {how} {
    set start [uptime]
    for {set i 0} {$i < 10} {incr i} {
        if {$how eq "next"} {after next 100} else {after 100}
        work
    }
    puts "$how: 10 turns in [uptime since $start] ms"
}
turns next
turns plain
```

```
next: 10 turns in 1009 ms
plain: 10 turns in 1086 ms
```

With `after next` the ten turns take 1000 ms and the work of the last one;
with `after` every turn adds its work. The numbers vary from run to run
and with the speed of the computer.

`after idle` and `after info` are not there, nor `vwait` and coroutines: a
script that waits pauses where it is.

**Events.** On a board a command written in C can pause a script until an
event, or run a command each time the event comes. The `gpio` set of DGX
does both for the pins:

```tcl
gpio mode 0 pullup
proc pressed {level} {
    after 20
    if {[gpio get 0]} return  ;# up again: a bounce of the release, or noise
    puts "pressed"
}
gpio on 0 falling pressed
```

`gpio on 0 falling pressed` runs `pressed` at each falling edge of GPIO 0,
as a script of its own, with the level added as its last argument.
`gpio wait 0 falling -timeout 5000` pauses the script that calls it until
the edge comes, for at most 5 s. A handler may pause like any script: here
it waits 20 ms for the contacts of the button to settle. While it runs, its
event does not start it again; the edges that come meanwhile are kept as
one, which starts it once more when it ends.

**Try:** two "LEDs" printed as text, one blinking every 300 ms, the other
every 500 ms, each in a loop of its own started by `after 0`.

## 16. Classes and objects

DGX has the classes and objects of TclOO, the object system built into
Tcl 8.6, without some of its parts. A class is defined with
`oo::class create`; `new` makes an object and gives it a name, `create`
makes one with the name given. The object is a command, and its methods
are its subcommands:

```tcl
oo::class create counter {
    variable n
    constructor {{start 0}} {
        set n $start
    }
    method inc {{by 1}} {
        incr n $by
    }
    method value {} {
        return $n
    }
    destructor {
        puts "counter at $n destroyed"
    }
}

set c [counter new]
$c inc
$c inc 5
puts [$c value]
counter create total 100
total inc
puts [total value]
$c destroy
puts [catch {$c value} msg]
puts $msg
```

```
6
101
counter at 6 destroyed
1
invalid command name "counter#1"
```

- `variable` declares the variables of each object, which every method of
  the class sees.
- The constructor takes the arguments of `new` or `create`; `destroy` runs
  the destructor, and the object is gone.
- `new` names an object by its class, `#` and a number: `counter#1`, where
  `tclsh` gives a name such as `::oo::Obj12`. `create` takes a name of
  letters, digits and `_`.
- An object lives until it is destroyed: a variable that holds its name
  does not hold the object.

A method whose name starts with a lowercase letter can be called from
outside; any other is called only from the methods of the object, with
`my`. `superclass` makes a class a subclass of another: it takes the
methods of its base class and may define some of them again; `next` calls
the method of the same name in the base class:

```tcl
oo::class create sensor {
    variable name readings
    constructor {n} {
        set name $n
        set readings {}
    }
    method add {v} {
        lappend readings $v
        my Check $v
        return [llength $readings]
    }
    method Check {v} {
        if {$v > 50} {puts "$name: $v is too high"}
    }
    method mean {} {
        set sum 0.0
        foreach v $readings {set sum [expr {$sum + $v}]}
        expr {$sum / [llength $readings]}
    }
    method describe {} {
        return "$name, [llength $readings] readings"
    }
}

oo::class create thermometer {
    superclass sensor
    variable unit
    constructor {n u} {
        next $n
        set unit $u
    }
    method describe {} {
        return "[next] in $unit"
    }
}

set t [thermometer new kitchen C]
$t add 21
$t add 23
$t add 55
puts [$t describe]
puts [$t mean]
puts [catch {$t Check 1} msg]
puts $msg
```

```
kitchen: 55 is too high
kitchen, 3 readings in C
33.0
1
unknown method "Check": must be add, describe, destroy or mean
```

`self` gives the name of the object, for a script that calls the object
later:

```tcl
oo::class create timer {
    variable name
    constructor {n} {set name $n}
    method start {ms} {
        after $ms [list [self] fire]
        return "[self] fires in $ms ms"
    }
    method fire {} {
        puts "$name fired"
        my destroy
    }
}
set t [timer new kettle]
puts $t
puts [$t start 100]
```

```
timer#1
timer#1 fires in 100 ms
kettle fired
```

In `tclsh` the object is named like `::oo::Obj12`, and the script of
`after` runs only from `vwait`, as lesson 15 tells.

Classes are made when the file is compiled, so a class is defined in a
file, at its top level, and the examples of this lesson run as files. The
compiler knows every class of the file: a call of a method the class does
not have, written as it is, stops the build:

```tcl
oo::class create counter {
    variable n
    constructor {} {set n 0}
    method inc {} {incr n}
}
counter create total
total bogus
```

```
lesson.tcl:7: unknown method "bogus": must be destroy or inc
```

`tclsh` gives the same message when it reaches that line. What DGX leaves
out of TclOO: `oo::objdefine`, `mixin`, `filter`, `forward`, a second base
class, and classes made or changed while the scripts run.

**Try:** a class `stack` with methods `push`, `pop` and `size`, keeping its
elements in a list.

## 17. What DGX does differently

In short, with the details in the [reference](tcl-reference-en.md):

- Scripts are compiled before they run, and many mistakes are found then:
  an unknown command, a wrong number of words of a command written in C,
  an expression with a substitution and no braces, a name with `::`.
- Integers have 32 bits, 64 where a script asks for them by `int64_t`, and
  overflow is an error; floats are 32-bit
  `float`; a leading zero does not make a number octal.
- `<`, `>`, `<=` and `>=` compare numbers only; `lt`, `gt`, `le` and `ge`
  compare strings, as in Tcl 9; `<<<` and `>>>` shift 32 bits without a
  sign.
- The built-in commands cannot be redefined, and `rename` renames only
  procedures.
- No namespaces, arrays, regular expressions, `clock`, files, sockets,
  `exec`, `subst`, `apply`, coroutines, `vwait`, `package` or `source`.
- `after ms` pauses only the script that calls it; `after next` keeps an
  even pace; the scripts of `after` run without an event loop.
- `struct`, `const` and `enum` are commands of DGX, and `$(expression)` is
  the value of an expression.
- A character above U+FFFF is one character; `format %x` of a negative
  number writes 32 bits.
- Classes are a subset of TclOO, made when the file is compiled; `new`
  names objects `counter#1`.
- A name that begins with `&` is a reference to an object of the program,
  and one that begins with a dot is the path of an instance, as Tk names a
  widget; neither can name a procedure. Both are values the program gives
  the scripts, described in the [C API](tcl-c-api-en.md).

# Tcl reference

[Русская версия](tcl-reference-ru.md)

*For: looking up a command or a rule of the Tcl that DGX runs. New to it:
start with [Getting started](tcl-start-en.md) and [Tcl basics](tcl-basics-en.md).
The C side, the interpreter and commands written in C, is in the
[C API](tcl-c-api-en.md).*

DGX runs a dialect of Tcl 8.6. Scripts are compiled to bytecode when the
firmware is built, so many mistakes stop the build instead of the running
script; the [errors found at build time](#errors-found-at-build-time) are
listed at the end. A script that runs without an error gives the same
result in `tclsh` 8.6, except for the cases in
[Differences from Tcl 8.6](#differences-from-tcl-86), and an error that Tcl
also gives has the same message and the same code, `-errorcode`.

Each command is described as on a page of the Tcl manual: the synopsis,
what the command does, an example with its output, and where DGX differs
from Tcl 8.6. In a synopsis a word in `?…?` may be left out, `...` after a
word means it may be repeated, and the other words name the arguments.

## Contents

- [Syntax](#syntax)
- [Values](#values)
- [Variables](#variables)
- [Expressions](#expressions)
- [Control flow](#control-flow)
- [Procedures](#procedures)
- [Evaluating text](#evaluating-text)
- [Errors](#errors)
- [Time and events](#time-and-events)
- [Lists](#lists)
- [Strings](#strings)
- [Bytes](#bytes)
- [Dictionaries](#dictionaries)
- [Structures](#structures)
- [Constants and enums](#constants-and-enums)
- [Classes and objects](#classes-and-objects)
- [The gpio commands](#the-gpio-commands)
- [The dgx commands](#the-dgx-commands)
- [The romfs commands](#the-romfs-commands)
- [The vector commands](#the-vector-commands)
- [The esp_log commands](#the-esp_log-commands)
- [What is left out](#what-is-left-out)
- [Differences from Tcl 8.6](#differences-from-tcl-86)
- [Errors found at build time](#errors-found-at-build-time)

## Commands from A to Z

- **a** [`after`](#after), [`append`](#append)
- **b** [`binary`](#binary), [`break`](#break)
- **c** [`catch`](#catch), [`oo::class`](#ooclass), [`concat`](#concat), [`const`](#const), [`constructor`](#constructor), [`continue`](#continue), [`create`](#create)
- **d** [`oo::define`](#oodefine), [`destroy`](#destroy), [`destructor`](#destructor), [`dgx arc`](#dgx-arc), [`dgx batch`](#dgx-batch), [`dgx bezier`](#dgx-bezier), [`dgx chart at`](#dgx-chart-at), [`dgx chart axis`](#dgx-chart-axis), [`dgx chart axissize`](#dgx-chart-axissize), [`dgx chart draw`](#dgx-chart-draw), [`dgx chart hide`](#dgx-chart-hide), [`dgx chart new`](#dgx-chart-new), [`dgx chart pie`](#dgx-chart-pie), [`dgx chart place`](#dgx-chart-place), [`dgx chart push`](#dgx-chart-push), [`dgx chart redraw`](#dgx-chart-redraw), [`dgx chart scale`](#dgx-chart-scale), [`dgx chart series`](#dgx-chart-series), [`dgx chart values`](#dgx-chart-values), [`dgx circle`](#dgx-circle), [`dgx clip`](#dgx-clip), [`dgx display`](#dgx-display), [`dgx ellipse`](#dgx-ellipse), [`dgx fill`](#dgx-fill), [`dgx flush`](#dgx-flush), [`dgx glow`](#dgx-glow), [`dgx image count`](#dgx-image-count), [`dgx image delay`](#dgx-image-delay), [`dgx image draw`](#dgx-image-draw), [`dgx image frame`](#dgx-image-frame), [`dgx image lut`](#dgx-image-lut), [`dgx image size`](#dgx-image-size), [`dgx jpeg`](#dgx-jpeg), [`dgx line`](#dgx-line), [`dgx lut destroy`](#dgx-lut-destroy), [`dgx lut fill`](#dgx-lut-fill), [`dgx lut get`](#dgx-lut-get), [`dgx lut mix`](#dgx-lut-mix), [`dgx lut new`](#dgx-lut-new), [`dgx lut set`](#dgx-lut-set), [`dgx morph`](#dgx-morph), [`dgx overlay`](#dgx-overlay), [`dgx pixel get`](#dgx-pixel-get), [`dgx pixel set`](#dgx-pixel-set), [`dgx polygon`](#dgx-polygon), [`dgx polyline`](#dgx-polyline), [`dgx qr`](#dgx-qr), [`dgx quad`](#dgx-quad), [`dgx rect`](#dgx-rect), [`dgx ring`](#dgx-ring), [`dgx scroll`](#dgx-scroll), [`dgx sector`](#dgx-sector), [`dgx size`](#dgx-size), [`dgx snapshot`](#dgx-snapshot), [`dgx stroke`](#dgx-stroke), [`dgx text draw`](#dgx-text-draw), [`dgx text size`](#dgx-text-size), [`dgx texture`](#dgx-texture), [`dgx triangle`](#dgx-triangle), [`dgx unclip`](#dgx-unclip), [`dgx vscreen copy`](#dgx-vscreen-copy), [`dgx vscreen destroy`](#dgx-vscreen-destroy), [`dgx vscreen new`](#dgx-vscreen-new), [`dgx vscreen pixels`](#dgx-vscreen-pixels), [`dgx vscreen update`](#dgx-vscreen-update), [`dgx wedge`](#dgx-wedge), [`dgx writing`](#dgx-writing), [`dict`](#dict)
- **e** [`enum`](#enum), [`error`](#error), [`esp_log debug`](#esp_log-info), [`esp_log error`](#esp_log-info), [`esp_log info`](#esp_log-info), [`esp_log level`](#esp_log-level), [`esp_log verbose`](#esp_log-info), [`esp_log warn`](#esp_log-info), [`eval`](#eval), [`export`](#export), [`expr`](#expr)
- **f** [`for`](#for), [`foreach`](#foreach), [`format`](#format)
- **g** [`global`](#global), [`gpio get`](#gpio-get), [`gpio mode`](#gpio-mode), [`gpio on`](#gpio-on), [`gpio set`](#gpio-set), [`gpio wait`](#gpio-wait)
- **i** [`if`](#if), [`incr`](#incr), [`info`](#info), [`info exists`](#info-exists), [`int64_t`](#integers-of-64-bits)
- **j** [`join`](#join)
- **l** [`lappend`](#lappend), [`lassign`](#lassign), [`lindex`](#lindex), [`linsert`](#linsert), [`list`](#list), [`llength`](#llength), [`lmap`](#lmap), [`lrange`](#lrange), [`lrepeat`](#lrepeat), [`lreplace`](#lreplace), [`lreverse`](#lreverse), [`lsearch`](#lsearch), [`lset`](#lset), [`lsort`](#lsort)
- **m** [`method`](#method), [`my`](#my)
- **n** [`new`](#new), [`next`](#next)
- **p** [`proc`](#proc), [`puts`](#puts)
- **r** [`rename`](#rename), [`return`](#return), [`romfs exists`](#romfs-exists), [`romfs font`](#romfs-font), [`romfs jpeg`](#romfs-jpeg), [`romfs list`](#romfs-list), [`romfs picture`](#romfs-picture), [`romfs read`](#romfs-read), [`romfs size`](#romfs-size)
- **s** [`scan`](#scan), [`self`](#self), [`set`](#set), [`split`](#split), [`string`](#string), [`struct`](#struct), [`superclass`](#superclass), [`switch`](#switch)
- **t** [`tailcall`](#tailcall), [`throw`](#throw), [`trace`](#trace), [`try`](#try)
- **u** [`unexport`](#unexport), [`unset`](#unset), [`uplevel`](#uplevel), [`uptime`](#uptime), [`upvar`](#upvar)
- **v** [`variable`](#variable), [`vector copy`](#vector-copy), [`vector destroy`](#vector-destroy), [`vector fill`](#vector-fill), [`vector for`](#vector-for), [`vector get`](#vector-get), [`vector new`](#vector-new), [`vector part`](#vector-part), [`vector reduce`](#vector-reduce), [`vector set`](#vector-set), [`vector size`](#vector-size)
- **w** [`while`](#while)

## Syntax

A script follows the twelve rules of the
[Tcl(n)](https://www.tcl-lang.org/man/tcl8.6/TclCmd/Tcl.htm) manual page:

1. A script is a sequence of commands separated by newlines and
   semicolons.
2. A command is a sequence of words. The first word names the command, the
   others are its arguments.
3. Words are separated by spaces and tabs.
4. A word in double quotes may hold spaces and semicolons. Command,
   variable and backslash substitution are made inside it.
5. `{*}` before a word makes each element of its value, a list, a word of
   its own.
6. A word in braces is taken as written, with no substitution, except that
   a backslash-newline becomes a space. Braces nest.
7. `[script]` is replaced by the result of the script.
8. `$name` and `${name}` are replaced by the value of a variable, and
   `$name(field)` by the value of a field of a structure.
   `$(expression)` is replaced by the value of an expression.
9. Backslash sequences: `\a \b \f \n \r \t \v`, up to three octal digits,
   `\xhh`, `\uhhhh` and `\Uhhhhhhhh`. A backslash-newline and the spaces and
   tabs after it become one space. A backslash before any other character
   stands for that character.
10. `#` where a command could begin starts a comment that runs to the end
    of the line.
11. Substitutions are made from left to right, each once: the result of a
    substitution is not scanned again.
12. A substitution does not split a word: a value with spaces in it stays
    one word.

Rule 8 differs from Tcl, where `$name(key)` is an element of an array. DGX
has no arrays, and the parentheses name a field of a structure, an element
of a list or a vector, or a path to one, see [Paths](#paths). With no name before them they hold an
expression: `$($x + 1)` is `[expr {$x + 1}]`, see [expr](#expr).

```tcl
set name world
puts "hello, $name"
puts {hello, $name}
set items {a b}
puts [list x {*}$items y]
puts "tab:\t|octal \101|hex \x41|\u0416|\U0001F600|"
puts "one\
      two"
set s "a b; c"
puts [string length $s]
```

```
hello, world
hello, $name
x a b y
tab:	|octal A|hex A|Ж|😀|
one two
6
```

`tclsh` 8.6 prints the same, except that it turns `\U0001F600` into
U+FFFD; a character above U+FFFF is one character here, as in Tcl 9 (see
[Strings and characters](#strings-and-characters)).

### Comments

`#` starts a comment only where a command could start. After a command on
the same line, the command needs a semicolon first: `;#`. A backslash at
the end of a comment line carries the comment on to the next line.

```tcl
# a comment at the start of a line
puts one ;# a comment after a command
# this comment goes on \
puts "this line is part of the comment"
puts two
```

```
one
two
```

A comment inside a body in braces is part of the text of the body, so its
braces count when the end of the body is looked for, as in Tcl. A brace
left open in a comment is an error:

```tcl
proc f {} {
    # a comment with a { brace
    return ok
}
```

```
comment.tcl:1: missing close-brace: possible unbalanced brace in comment
```

### Names with ::

A name that begins with `::` is the global name: `$::count` and
`set ::count 0` in a procedure are the global variable `count`, and
`::puts` is the command `puts`. There are no namespaces, so a name with
`::` inside it, such as `app::count`, is a build error:

```tcl
set app::count 1
```

```
names.tcl:1: namespaces are not supported
```

### Errors in the text

A file is compiled whole before any of it runs. A brace, a bracket or a
quote left open, and characters after a closing brace, stop the build with
the file and the line where the word begins, in the form `file:line:
message` that an editor can jump to:

```tcl
puts "start"
puts {a}x
```

```
text.tcl:2: extra characters after close-brace
```

Nothing runs, not even the first line; `tclsh` prints `start` and then
stops at the second. A built-in command called with the wrong number of
words stops the build in the same way, with the message Tcl gives when the
call runs, `wrong # args: should be "set varName ?newValue?"`. Everything
the build checks is listed in
[Errors found at build time](#errors-found-at-build-time).

## Values

Every value is a string, and any command may read it as one. Inside the
interpreter a value is kept in the form it was last used in: an integer, a
float, a string, a list, a dictionary or a structure. A number that a loop
counts with stays a number and is not converted to text and back. A
constant list in a script, such as the `{a b c}` of `foreach x {a b c}`, is
parsed by the compiler and read from flash.

### Integers

An integer is an `int32_t`, from -2147483648 to 2147483647. It is written
in decimal or with the prefix `0x`, `0b` or `0o`. A leading zero does not
make a number octal: `010` is 10 and `08` is 8, as in Tcl 9. In Tcl 8.6
`010` is 8 and `08` is an error.

```tcl
puts [expr {0x1F + 0b101 + 0o17}]
puts [expr {010 + 1}]
puts [expr {08 + 1}]
```

```
51
11
9
```

A result that does not fit is the error `integer overflow`; it never wraps
around. This holds for `+ - * / ** <<`, unary minus, `abs()` and `int()`,
`incr`, and a number outside the range read from a string. Each such error,
whatever the command, has the error code
`ARITH IOVERFLOW {integer overflow}`. Where 32 bits are too few, a script
takes [integers of 64 bits](#integers-of-64-bits). `tclsh` 8.6 has integers
of any size, and there the three expressions below give 2147483648,
4294967296 and 100000000000:

```tcl
set big 2147483647
puts [catch {expr {$big + 1}} msg]
puts $msg
puts $::errorCode
puts [catch {expr {$big * 2}} msg]
puts [catch {expr {"99999999999" + 1}} msg]
puts [expr {-1 << 31}]
```

```
1
integer overflow
ARITH IOVERFLOW {integer overflow}
1
1
-2147483648
```

A number outside the range written in the script, such as
`expr {3000000000}` or `incr n 3000000000`, is a build error,
`integer overflow`.

With its own error code, an overflow can be caught alone, while a misspelt
name or a bad value still stops the script. A counter that stops at the
edge:

```tcl
set amount 100
set hp 2147483600
try {incr hp $amount} trap {ARITH IOVERFLOW} {} {
    set hp [expr {$amount > 0 ? 2147483647 : -2147483648}]
}
puts $hp
```

```
2147483647
```

`tclsh` prints 2147483700.

Integer division rounds down, and the remainder takes the sign of the
divisor, as in Tcl and unlike C:

```tcl
puts [expr {7 / 2}]
puts [expr {-7 / 2}]
puts [expr {-7 % 2}]
puts [expr {7 % -2}]
```

```
3
-4
1
-1
```

### Integers of 64 bits

```
int64_t number
```

Returns the number as an integer of 64 bits, from -9223372036854775808 to
9223372036854775807: a time in microseconds, a counter of bytes. A float is
rounded toward zero. `int64_t(x)` in an expression does the same. A command
of the program returns such an integer too, see
[Kinds of words](tcl-c-api-en.md#kinds-of-words). Any other integer has 32
bits, and one becomes an integer of 64 bits only so.

```tcl
set us [int64_t 86400000000]
puts [expr {$us * 365}]
puts [expr {$us + 1}]
puts [expr {int($us / 1000000)}]
puts [expr {int64_t(3000000) * 1000 / 4096}]
puts [catch {expr {[int64_t 9223372036854775807] + 1}} msg]
puts $msg
```

```
31536000000000
86400000001
86400
732421
1
integer overflow
```

- An operation of `expr` with an `int64_t` and an integer gives an
  `int64_t`, even when the result would fit in 32 bits; with a float it
  gives a float. A result outside 64 bits is the error `integer overflow`.
- `<<`, `>>`, `<<<` and `>>>` shift the bits of their left operand: 64 of an
  `int64_t`, 32 of any other integer.
- `abs`, `round`, `min`, `max` and `muldiv` of an `int64_t` give an
  `int64_t`, and `bits` counts the ones of its 64 bits. `int(x)` gives an
  integer of 32 bits, or `integer overflow`.
- `incr` and `dict incr` add 64 bits when the value or the increment is an
  `int64_t`. `format` writes all its bits, and `lsort -integer` and
  `lsearch -integer` compare them.
- A command that needs an integer, such as `after` or `string repeat`, takes
  an `int64_t` that fits in 32 bits; a larger one is `integer overflow`, and
  as an index, in `lindex` for one, `bad index`.
- A number written in an expression, or as the amount of `incr`, has 32 bits:
  a larger one is written `[int64_t 5000000000]`, or `int64_t(5000000000)`
  in an expression.
- The value is a number, and its text is only digits: once an `int64_t` has
  become a part of a text, `int64_t` makes a number of it again. An
  operation with another `int64_t` reads such a text by itself.
- Up to 56 bits the number lies in the variable itself, as an integer does;
  a larger one takes a small block of the heap.
- An operation takes about ten times as long as with an integer: 1.7 to 2.7 µs
  on an ESP32-S3-Zero at 240 MHz and 1.1 to 1.5 µs on an ESP32-P4-WIFI6-DB at
  400 MHz for `+`, `*`, `<` and `incr`, against 0.1 to 0.3 µs. A number in a
  block adds up to 0.9 µs.

`tclsh` 8.6 has no such command, as its integers are of any size. A script
for both uses the command, not the function, and in `tclsh` is read after a
file with `proc int64_t {n} {expr {entier($n)}}`.

### Floats

A number with a point or an exponent is a float: a C `float` of 32 bits,
with about 7 significant digits. `Inf`, `-Inf` and `NaN` are floats too.
An operation on a float and an integer gives a float. There is no `double`:
the function `double()` exists and gives a `float`, and `float()` is the
same function.

The text of a float is the shortest decimal that reads back as the same
`float`. A whole value keeps `.0`, and a value below 0.0001 or from 10^17
up is written with an exponent, as Tcl writes a double:

```tcl
puts [expr {100.0 / 3}]
puts [expr {0.1 * 3}]
puts [expr {16777217.0}]
puts [expr {sqrt(2)}]
puts [expr {2.0 * 3}]
puts [expr {0.00009}]
puts [expr {1e17}]
puts [expr {1 / 0.0}]
puts [format %.10f 0.1]
```

```
33.333332
0.3
16777216.0
1.4142135
6.0
9e-5
1e+17
Inf
0.1000000015
```

`tclsh` computes in `double` and prints 33.333333333333336,
0.30000000000000004, 16777217.0, 1.4142135623730951 and 0.1000000000 for
the first four lines and the last. A `float` holds integers exactly only up
to 2^24, hence 16777216.0.

### Booleans

Where a truth value is expected (`if`, `while`, `!`, `&&`,
`string is boolean`), the words `true`, `false`, `yes`, `no`, `on` and
`off` are taken in any case, and so is an unambiguous beginning of one of
them: `t` and `of`, but not `o`. A number is true unless it is zero.
Comparisons and logical operators give 1 or 0.

```tcl
foreach v {true FALSE Yes no On off t of 1 0 5 -1 0.0} {
    puts -nonewline "$v:[expr {$v ? 1 : 0}] "
}
puts ""
puts [catch {expr {"o" ? 1 : 0}} msg]
puts $msg
```

```
true:1 FALSE:0 Yes:1 no:0 On:1 off:0 t:1 of:0 1:1 0:0 5:1 -1:1 0.0:0 
1
expected boolean value but got "o"
```

### Strings and characters

Strings are UTF-8. `string length`, `string index`, `string range` and the
other commands count characters, not bytes. A character above U+FFFF, such
as an emoji, is one character, as in Tcl 9; Tcl 8.6 counts it as two. A
byte that does not begin a well-formed UTF-8 sequence is not an error: it
counts as one character.

```tcl
puts [string length "Привет"]
puts [string index "Привет" 1]
puts [string length "😀"]
```

```
6
р
1
```

`tclsh` 8.6 prints 2 for the last line.

### Lists and dictionaries

A list is a string whose words are its elements. An element with spaces or
special characters is written in braces or with backslashes, exactly as Tcl
writes it. A dictionary is a list of keys and values, `a 1 b 2`.

```tcl
puts [list a {b c} "d e" {}]
puts [dict get {a 1 b 2} b]
```

```
a {b c} {d e} {}
2
```

The commands are described in [Lists](#lists) and
[Dictionaries](#dictionaries).

### Byte strings

A string whose characters all lie from U+0000 to U+00FF may be kept as
bytes, one byte for each character, as a byte array of Tcl 8.6.
`binary format` and `binary decode` make such strings, and so do commands
written in C for buses, radios and files of data; `binary scan` and the
commands in C read them, see [Bytes](#bytes). They are strings like any
other: `string length` counts their bytes, and `puts` writes each byte as
the character of its value, in UTF-8.

A string of N bytes takes about N bytes of memory. Its text, one byte of
UTF-8 for each byte below `0x80` and two for each from `0x80` on, is made
only when a command reads the string as text, `string toupper` or
`split`, and is kept then. `string length`, `string index`,
`string range`, `string equal`, `string compare`, `puts` and `append` of
bytes to bytes read the bytes themselves and make no text; `index` and
`range` give bytes.

`\xff` in a script is the character U+00FF, which `binary format a*` or a
command in C takes as the byte `0xff`. A character above U+00FF is no
byte: `binary format a* x\u0100` is the error
`expected byte sequence but character 1 was 'Ā' (U+000100)`, where Tcl
8.6 keeps the low byte of the character.

```tcl
set b [binary format H* 41ff00]
puts [string length $b]
puts [binary encode hex [string index $b 1]]
puts [string equal $b "A\xff\x00"]
```

```
3
ff
1
```

### References

An object of a library or of the program, such as a screen in memory, a
sensor or a bus, comes to the scripts as a reference: a value whose text
is `&` and a name. A command that makes an object returns a reference
without a name, whose text is the type of the object and the address of
its record in the memory of the interpreter, in hex as a pointer prints.
Here `lamp` is a command written in C, as the
[C API](tcl-c-api-en.md#references-to-objects) describes it:

```tcl
set hall [lamp new 5]          ;# &lamp.0x3ffb2a10
lamp level $hall 80
lamp new 6 -name &porch        ;# a reference with a name
lamp level &porch 80
lamp destroy &porch
```

The interpreter holds an object while any value refers to it. When the
last value goes, because the variable is unset or set to something else,
the object is let go: the lamp is switched off and freed, the memory of a
screen given back. A name given by a script, `&porch`, or by the program,
`&screen`, holds its object until a command destroys it or the program
takes the name back.

- A name is `&` and parts of letters, digits and `_` joined by dots:
  `&back`, `&lcd.1`, `&font.dead`, `&2nd`. No part begins with `0x`, which
  only the text of a reference without a name has, so `&lcd.0x1` is not a
  name. All the references of an interpreter share one set of names,
  whatever their types, and a name already taken is the error
  `reference "&back" already exists`.
- A reference is a value, passed to the commands that work on it:
  `lamp level $hall 80`, never `$hall level 80`. A reference called as a
  command, `&porch level 80`, is a build error:
  `invalid command name "&porch": a reference is a value, not a command`.
  A procedure or a structure cannot have a name that begins with `&`.
- Its text is a string like any other: it can be printed, put in a list or
  a dictionary and compared with `eq`, and the text leads to the object as
  the reference does. A command checks a word that should be a reference
  before it runs, and a text that leads to no object of the right type is
  a Tcl error, never a read of whatever memory the address points to:

  ```
  expected reference to lamp but got "hello"
  can not find lamp named "&back"
  expected reference to lamp but "&chip" refers to tsens
  ```

  The second has the error code `TCL LOOKUP REFERENCE &back`, the others
  `TCL VALUE REFERENCE`. A literal word that is no reference text,
  `lamp level hello 80`, is the first error at build time.
- A reference held as a value keeps the record of its object, so while it
  is held no other object takes that place, and once the object is
  destroyed it leads nowhere. Read as a list, a reference is a list of
  itself, so `lindex`, `lrange`, `lappend`, `foreach` and `lassign` keep
  it. A copy of its text made by `append`, `string range` or `format` does
  not hold the record: after the object has gone, it may lead to an object
  of the same type made later in the same place, as `file5` in Tcl names
  the next file opened after `close`. Keep the reference, not a copy of
  its text. A reference with a name leads, as its name does, to the object
  that has that name now.
- The text of a reference without a name differs from one run to the
  next: compare references with each other, not with a text written in
  the script.

### Paths of instances

A command of a set may make an object at a path, as Tk makes a widget: a
dot and parts of letters, digits and `_` joined by dots, `.status`,
`.f.ok`. The path is then a command of its own, whose subcommands work on
the object:

```tcl
label .status -text idle
.status configure -text busy
```

- An instance is a reference whose name is its path. Paths and the names
  with `&` share one set of names without meeting.
- The path is also a value: the command that made the instance returns it,
  and a path held in a variable is called by its name when the script
  runs, `$w configure -text hi`.
- A path written as it is is checked at build time: a path that no call of
  the module makes, `.stauts configure`, is the build error
  `invalid command name ".stauts"`, and so are an option or a subcommand
  that its class does not have.
- When the script runs, a call of a path that has no instance is
  `invalid command name ".status"`, as in Tk. When the path has been made
  again by a command of another class, a subcommand of the first class is
  the error `".status" is an instance of button, not of label`.
- A procedure or a structure cannot have a name that begins with a dot:
  `".f" cannot be a procedure or a struct: a name that begins with . is the
  path of an instance`.

How a set describes classes of instances is in
[C API: Instances](tcl-c-api-en.md#instances).

### Comparisons

Numbers compare as numbers. When either operand is not a number, `==` and
`!=` test the two strings for equality: a number and something that is not
one are never equal, and `$x == ""` is an honest test for an empty value,
since a number is never empty.

`<`, `>`, `<=` and `>=` take numbers only. An operand that is not a number
is an error, as it is with `+`. An operand written as a literal that is not
a number is a build error, as in `expr {"9a" < "10a"}`. To order strings,
use `lt`, `gt`, `le` and `ge`, as in Tcl 9. They compare characters, as
`string compare` does, and take a number by its text, so `"10" lt "9"` is
true.

```tcl
set a apple
set e ""
set n NaN
catch {expr {$a < 1}} msg; puts $msg
catch {expr {$e < 1}} msg; puts $msg
catch {expr {$n < 1}} msg; puts $msg
puts [expr {$a lt "banana"}]
```

```
can't use non-numeric string as operand of "<"
can't use empty string as operand of "<"
can't use non-numeric floating-point value as operand of "<"
1
```

`tclsh` 8.6 orders the strings instead and prints 0, 1 and 0 for the first
three; it has no `lt`, `gt`, `le` and `ge`.

One case can still surprise: two strings that both read as numbers but are
written differently compare as numbers, so `"1e3" == "1000"` and
`"0x10" == "16"` are true. To compare strings as strings, use `eq` and
`ne`. `eq`, `ne`, `lt`, `gt`, `le`, `ge`, `in` and `ni` always compare
strings.

```tcl
puts [expr {"10" == "10.0"}]
puts [expr {"10" eq "10.0"}]
puts [expr {"" == 0}]
puts [expr {"9" < "10"}]
puts [expr {"10" lt "9"}]
puts [expr {"1e3" == "1000"}]
puts [expr {"b" in {a b c}}]
```

```
1
0
0
1
1
1
1
```

## Variables

At the top level of a script, and in a script that `after` or an event
runs later, variables are global. In a procedure they are local and
disappear when it returns; `global`, `upvar` and a name that begins with
`::` reach the others. A variable needs no declaration. Reading one that
does not exist is the error `can't read "y": no such variable`. The
compiler warns of a variable that a procedure reads and never gives a
value, see [dgx_tclc](tcl-c-api-en.md#dgx_tclc). A name
computed while the script runs, as in `set $name 1`, works as in Tcl.

`$p(x)` and `set p(x) 5` read and write a field of a structure held in the
variable `p`, see [Structures](#structures). Tcl's
arrays, variables with elements of any key, and the command `array` are
left out. A dictionary takes their place, and a structure takes the place
of an array with fixed elements; many numbers of one type go into a
[vector](#the-vector-commands), whose elements are `$v(5)`. `set b(x) 2` where `b` does not exist is
the error
`can't set "b(x)": no such variable (DGX has no arrays, use a dict or a list)`; Tcl
makes an array there.

### set

```
set varName ?newValue?
```

Returns the value of the variable `varName`. With `newValue`, sets the
variable first, creating it if needed, and returns the new value. The name
may name a field of a structure, `p(x)`.

```tcl
puts [set x 5]
puts [set x]
set name x
puts [set $name]
set $name 6
puts $x
catch {set nosuch} msg
puts $msg
```

```
5
5
5
6
can't read "nosuch": no such variable
```

### unset

```
unset ?-nocomplain? ?--? ?name name ...?
```

Removes the variables. A variable that does not exist is the error
`can't unset "a": no such variable`, unless `-nocomplain` is given. `--`
ends the options, for a name that begins with a minus. `unset` with no
names does nothing. A field of a structure cannot be removed:
`can't unset "p(x)": struct fields can't be unset`. Nor can a variable that
the program links to its own memory, see
[C API: Linked variables](tcl-c-api-en.md#linked-variables).

```tcl
set a 1; set b 2; set c 3
unset a b
puts [info exists a][info exists b][info exists c]
catch {unset a} msg
puts $msg
unset -nocomplain a c
puts [info exists c]
```

```
001
can't unset "a": no such variable
0
```

`unset` of a variable with traces runs its `unset` traces, see
[trace](#trace).

### incr

```
incr varName ?increment?
```

Adds `increment`, 1 when it is not given, to the integer in the variable
and returns the result. A variable that does not exist starts from 0. Both
the value and the increment must be integers: `expected integer but got
"2.5"`. A result outside 32 bits is the error `integer overflow`, and an
increment written in the script outside 32 bits is a build error.

```tcl
puts [incr n]
puts [incr n 10]
puts [incr n -3]
set s 0x10
puts [incr s]
set f 2.5
catch {incr f} msg
puts $msg
```

```
1
11
8
17
expected integer but got "2.5"
```

### append

```
append varName ?value ...?
```

Appends each value to the text of the variable, creating it if needed, and
returns the new text. With no values it returns the text as it is, and a
variable that does not exist is then an error.

```tcl
puts [append s abc]
puts [append s " def" " " ghi]
puts [append s]
```

```
abc
abc def ghi
abc def ghi
```

### global

```
global ?varName ...?
```

In a procedure, makes each name stand for the global variable of that
name, which need not exist yet. At the top level it does nothing.

```tcl
set total 0
proc add {n} {
    global total
    incr total $n
}
add 5
add 7
puts $total
proc make {} {
    global fresh
    set fresh 1
}
make
puts $fresh
```

```
12
1
```

`$::total` reaches the global variable without `global`.

### upvar

```
upvar ?level? otherVar localVar ?otherVar localVar ...?
```

Makes `localVar` stand for the variable `otherVar` of a caller, which is
how a procedure changes a variable passed by its name. The level is a
number of levels up, 1 when it is left out, or `#n` for level n, `#0`
being the global level. `upvar 0` gives a second name to a variable of the
same level. `otherVar` may name a field of a structure, `p(x)`, or any
place a [path](#paths) leads to, `cards(1)`.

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
proc setg {} {
    upvar #0 g local
    set local 42
}
setg
puts $g
```

```
2 1
42
```

A level above the global one is the error `bad level "5"`. `upvar -1`,
which `tclsh` 8.6 takes, is the error `bad level "-1"`: the level is a
number from 0 up or `#n`, as the Tcl manual page says.

A variable that stands for an element of a list or for a field has fields
and elements of its own, and a write goes to the list it is in:

```tcl
struct card {{x 0} {text ""}}
set cards [list [card 10] [card 90]]
proc show {i text} {
    upvar #0 cards($i) c
    set c(text) $text
    puts "$c(text) at $c(x)"
}
show 1 58
puts [lindex $cards 1]
```

```
58 at 90
x 90 text 58
```

Such a variable keeps the path, not the element: when the list gets
another element at that place, the variable stands for the new one, and
when there is none, reading it is the error `list index out of range`.

### info exists

```
info exists varName
```

Returns 1 when the variable exists and has a value, 0 otherwise. The name
may name a field of a structure, `p(x)`, or a [path](#paths),
`cards(1.text)`; a field the structure does not have, or an index out of
the list, gives 0, including a misspelt field of a structure the program
declares in C, which elsewhere is a build error.

```tcl
set a 1
puts [info exists a]
puts [info exists nosuch]
struct point {x y}
set p [point 1 2]
puts [info exists p(x)]
puts [info exists p(z)]
```

```
1
0
1
0
```

The other subcommands of `info` are described under [info](#info).

### trace

```
trace add variable name ops command
trace remove variable name ops command
trace info variable name
```

`trace add variable` makes `command` run after each write of the global
variable `name`, or when it is unset. `ops` is a list of operations,
`write` and `unset`. `trace remove variable` takes away a trace with the
same operations and command, and `trace info variable` returns the list of
the traces of the variable, each a list of its operations and its command.

The command is a list. Three words are added to it: the name of the
variable as the command that wrote it named it, the field written or the
empty string, and the operation. It runs as one command in the variables
of the code that wrote, one level above it, so `upvar 1 $name1 v` reaches
the variable.

```tcl
proc show {name1 name2 op} {
    upvar 1 $name1 v
    if {$op eq "write"} {
        puts "$name1 = $v"
    } else {
        puts "$name1 $op"
    }
}
set level 0
trace add variable level {write unset} show
set level 5
incr level
proc bump {} {
    global level
    incr level 10
}
bump
puts [trace info variable level]
unset level
```

```
level = 5
level = 6
level = 16
{{write unset} show}
level unset
```

- Traces are for global variables. In a procedure that is `::name`, and a
  local that `global` or `upvar` makes stand for a global variable, whose
  trace is that of the global variable. Any other local is the error
  `can't trace "loc": traces of local variables are not supported`, and a
  field, `p(x)`, the error `can't trace "p(x)": traces of fields are not
  supported`. A write of a field of a traced structure runs its traces with
  the name of the field.
- A trace of a variable that does not exist creates it, with no value.
- `array` is taken among the operations and never comes, as there is no
  command `array`. `read` is the error `read traces are not supported`.
- The traces of a variable run the newest first, and none of them runs
  again for a write made while they run. An `unset` of the variable made
  while they run still runs its traces of `unset`, as in Tcl.
- An error in a trace of a write is the error of the command that wrote,
  `can't set "w": negative`, and the value written stays. An error in a
  trace of `unset` is lost. `unset` takes all the traces of the variable
  away before its `unset` traces run.
- Traces of commands and of their execution are the error `traces of
  commands are not supported`, and the old forms `trace variable`,
  `trace vdelete` and `trace vinfo` the error `trace variable is not
  supported: trace add variable is`.

```tcl
proc check {name1 name2 op} {
    upvar 1 $name1 x
    if {$x < 0} { error "negative" }
}
trace add variable w write check
catch {set w -1} msg
puts $msg
puts $w
```

```
can't set "w": negative
-1
```

**Differences from Tcl 8.6.** A trace runs when the instruction or the
command that wrote the variable or unset it has ended, not in the middle
of it, where Tcl runs each trace as the write is made. A command that
writes several variables, as `lassign` and `scan` do, has written them all
when the first trace runs. Only `lassign` to the local variables of a
procedure, its result not used, is compiled to instructions that write the
variables one by one, and the traces run between them, as in Tcl:

```tcl
proc t {name1 name2 op} {
    puts "a is written, b is [expr {[info exists ::b] ? $::b : {unset}}]"
}
trace add variable a write t
lassign {1 2} a b
```

```
a is written, b is 2
```

`tclsh` prints `b is unset`. A command that ends with an error runs no
traces, not even those of the writes it made before the error. `unset` of
a variable that has traces and no value is such an error: it takes the
traces away and runs none of them. This is difference 19 in
[Differences from Tcl 8.6](#differences-from-tcl-86).
A command written in C that writes a variable it was given runs the traces
when it ends, and a write the program makes outside a command runs them at
the next step, see
[C API: Watching a variable](tcl-c-api-en.md#watching-a-variable).

## Expressions

### expr

```
expr arg ?arg ...?
```

Evaluates an expression and returns its value. Several words are joined
with spaces, as `concat` joins them.

The expression goes in braces: `expr {$a + 1}`. The conditions of `if`,
`while` and `for` follow the same rule. Without braces Tcl substitutes the
text twice and evaluates it more slowly, and `while $x<10 {incr x}` never
ends, since its condition is substituted once, before `while` sees it. In
a module such a word is a build error:

```tcl
set a 2
puts [expr $a + 1]
```

```
expr.tcl:2: expression of "expr" must be in braces or have no substitution
```

A word with nothing to substitute may go without braces: `expr 1 + 2`,
`while 1 {...}`, `if 0 {...}`. Text compiled while the scripts run, a line
of the console or the text of `eval`, takes an expression with
substitutions as Tcl does, see
[Scripts from substitution](#scripts-from-substitution).

#### $(expression)

```
$(expression)
```

The value of an expression in a word: `$($x + 1)` gives what
`[expr {$x + 1}]` gives, and compiles to the same instructions. It stands
wherever `$name` may: alone, inside a word, in quotes, in the index of a
command or the name of a field, and in another expression. In braces it is
text, and `\$(` is the text `$(`.

```tcl
set w 320
set items {a b c d}
puts "half is $($w / 2), a third $($w / 3.0)"
puts [lindex $items $(1 + 2)]
set x $(max($w, 100) - (4 + 6) * 2)
puts $x
```

```
half is 160, a third 106.666664
d
300
```

The expression ends at the `)` that closes the first `(`; parentheses in
quotes, in braces and in a `[script]` do not count. Spaces and line breaks
in it do not end the word. Tcl 8.6 has no such form: there `$(x)` reads an
element of an array whose name is empty.

#### Operators

From the one that binds tightest:

| Operators | What they do |
| --- | --- |
| `-  +  !  ~` | unary minus and plus, logical not, bitwise not |
| `**` | power; groups from the right: `2**3**2` is 512 |
| `*  /  %` | multiply, divide, remainder |
| `+  -` | add, subtract |
| `<<  >>` | shift left, right: multiply and divide by a power of two |
| `<<<  >>>` | shift the 32 bits left, right, as an unsigned number |
| `<  >  <=  >=` | compare numbers |
| `lt  gt  le  ge` | compare strings: less, greater, less or equal, greater or equal |
| `==  !=` | equal, not equal |
| `eq  ne` | strings equal, not equal |
| `in  ni` | an element of a list, not an element |
| `&` | bitwise and |
| `^` | bitwise exclusive or |
| `\|` | bitwise or |
| `&&` | logical and: the right operand is evaluated only when the left one is true |
| `\|\|` | logical or: the right operand is evaluated only when the left one is false |
| `? :` | `a ? b : c`; groups from the right |

- `/` and `%` on integers round down, and the remainder takes the sign of
  the divisor, see [Integers](#integers). Division by zero is the error
  `divide by zero`.
- `%`, the shifts and the bitwise operators take integers only:
  `can't use floating-point value as operand of "%"`.
- The comparisons are described in [Comparisons](#comparisons).
- `&&`, `||` and `? :` evaluate only the operand they need, so a command
  in the other one does not run:

```tcl
proc said {v} { puts "said $v"; return $v }
puts [expr {1 || [said 2]}]
puts [expr {0 && [said 3]}]
puts [expr {1 ? "a" : [said 4]}]
puts [expr {2**3**2}]
puts [expr {5 & 3}][expr {5 | 3}][expr {5 ^ 3}][expr {~5}]
```

```
1
0
a
512
176-6
```

`<<` and `>>` work on numbers, as in Tcl. `>>` keeps the sign and rounds
down: `-7 >> 1` is -4. A result of `<<` that does not fit in 32 bits is an
`integer overflow`: `1 << 31` is an error, `-1 << 31` is -2147483648.

`<<<` and `>>>` work on bits, as registers and masks need; Tcl has no such
operators. The operator decides the type of its operands: 32 bits without a
sign, so they take any integer from -2147483648 to 4294967295, and
`0xFFFFFFFF >>> 4` is 268435455. `<<<` drops the bits shifted out without
an error, `>>>` shifts zeros in, and a shift by 32 or more gives 0. The
count is 32 bits without a sign too, so a count of -1 is 4294967295 and
gives 0. The result is kept as a 32-bit integer, so a result with bit 31
set prints as a negative number; `format %x` and `format %u` print the 32
bits without a sign:

```tcl
puts [expr {0xFFFFFFFF >>> 4}]
set mask [expr {1 <<< 31}]
puts $mask
puts [format %x $mask]
puts [format %u $mask]
puts [expr {-1 >>> 28}]
set reg [expr {(1 <<< 31) | 5}]
puts [format %x [expr {$reg & (1 <<< 31)}]]
puts [expr {1 <<< 32}]
```

```
268435455
-2147483648
80000000
2147483648
15
80000000
0
```

`&`, `|` and `^` keep the sign, as in Tcl, so the literal in
`$reg & 0x80000000` is outside 32 bits and a build error,
`integer overflow`. A mask with bit 31 is written `(1 <<< 31)`.

#### Numbers in expressions

An operand is a number written in the expression, a variable, a command in
brackets, a string in double quotes or braces, or a function. A string
that reads as a number is a number: `"0x10" + 1` is 17. Integers and
floats are written as [Integers](#integers) and [Floats](#floats) say, and
a literal outside 32 bits is a build error. A string that reads as no
number is an operand only of `==`, `!=` and the string operators, and, when
it is a truth value as [Booleans](#booleans) says, of the logical ones:
`"yes" && 1` is 1.

#### Functions

| Function | Result |
| --- | --- |
| `abs(x)` | the absolute value, an integer for an integer |
| `int(x)` | an integer, rounded toward zero; `integer overflow` outside 32 bits |
| `round(x)` | the nearest integer, a half rounded away from zero |
| `double(x)`, `float(x)` | a float; the two are one function |
| `floor(x)`, `ceil(x)` | a float rounded down, up |
| `sqrt(x)`, `exp(x)`, `log(x)`, `log10(x)` | a float |
| `sin(x)`, `cos(x)`, `tan(x)`, `asin(x)`, `acos(x)`, `atan(x)` | a float, angles in radians |
| `atan2(y, x)`, `pow(x, y)`, `fmod(x, y)`, `hypot(x, y)` | a float |
| `min(x, ...)`, `max(x, ...)` | the least, the greatest of one or more numbers |
| `bool(x)` | 1 or 0 |
| `rand()` | a pseudo-random float, 0 or more and less than 1 |
| `srand(n)` | seeds `rand()` with an integer and returns its first number |
| `bits(n)` | the number of ones in the 32 bits of an integer, a negative one in two's complement |
| `smoothstep(s)` | a float: 0 for `s` below 0, 1 above 1, and `3s² - 2s³` between them, a curve flat at both ends |
| `muldiv(a, b, c)` | the integer `a * b / c` of three integers, rounded down as `/` does; the product may be beyond 32 bits, the result may not |
| `int64_t(x)` | an integer of 64 bits, see [Integers of 64 bits](#integers-of-64-bits) |

```tcl
puts [expr {abs(-3)}]
puts [expr {int(-3.7)}]
puts [expr {round(2.5)}]
puts [expr {round(-2.5)}]
puts [expr {floor(2.7)}]
puts [expr {atan2(1, 1)}]
puts [expr {hypot(3, 4)}]
puts [expr {min(3, 1.5, 2)}]
puts [expr {srand(1) == srand(1)}]
puts [expr {bits(-1)}]
puts [expr {smoothstep(0.25)}]
puts [expr {muldiv(3000000, 1000, 4096)}]
```

```
3
-3
3
-3
2.0
0.7853982
5.0
1.5
1
32
0.15625
732421
```

`tclsh` prints 0.7853981633974483 for `atan2(1, 1)`, as it computes in
`double`.

`float`, `bits`, `smoothstep`, `muldiv` and `int64_t` are functions of DGX; Tcl 8.6 has
none of them, and a script for both writes `double`.
`bits` of a float is an error, `expected integer but got "1.5"`, as for
`srand`. `smoothstep(t / 0.5) * 80` moves a point 80 pixels in half a
second without a jerk at the start or at the end.

`3000000 * 1000 / 4096` is an `integer overflow`, as the product does not fit
in 32 bits, though the result does. `muldiv(3000000, 1000, 4096)` multiplies
in 64 bits and gives 732421. A result outside 32 bits is still an
`integer overflow`, a `c` of 0 is `divide by zero`, and a float is an error, as
for `bits`.

The other functions of Tcl 8.6, `cosh`, `entier`, `isqrt`, `sinh`, `tanh`
and `wide`, are build errors with the message Tcl gives for an unknown
function, `invalid command name "tcl::mathfunc::wide"`. So is a function
with a wrong number of arguments, `too many arguments for math function
"sin"`.

## Control flow

The conditions and the bodies of these commands are compiled where they
are written. In a module each must be a word in braces, or a word with
nothing to substitute; one from a substitution is a build error that names
the word, `body of "while" must be in braces or have no substitution`,
`condition of "if" ...`, `start of "for" ...`, `varList of "foreach" ...`.
Text compiled while the scripts run takes them as Tcl does, see
[Scripts from substitution](#scripts-from-substitution).

### if

```
if expr1 ?then? body1 elseif expr2 ?then? body2 elseif ... ?else? ?bodyN?
```

Evaluates `expr1` as an expression, as `expr` does. When it is true, runs
`body1`; otherwise tries each `elseif` in turn, and runs `bodyN` when no
condition is true. The words `then` and `else` may be left out. Returns the
result of the body that ran, or the empty string when none did. A
condition that is not a truth value is the error
`expected boolean value but got "maybe"`.

```tcl
foreach t {12 21 30} {
    if {$t < 18} then {
        puts "$t: cold"
    } elseif {$t > 25} {
        puts "$t: hot"
    } else {
        puts "$t: fine"
    }
}
set x 5
puts [if {$x > 3} {expr {$x * 2}}]
puts "<[if {0} {set r yes}]>"
if {0} {puts a} {puts "no else"}
```

```
12: cold
21: fine
30: hot
10
<>
no else
```

### while

```
while test command
```

Evaluates `test` as an expression and runs `command` while it is true.
`break` in the body leaves the loop, `continue` goes to the next test.
Returns the empty string.

```tcl
set i 0
while {$i < 3} {
    puts "while $i"
    incr i
}
```

```
while 0
while 1
while 2
```

The condition goes in braces, so that it is evaluated anew at each turn;
see [expr](#expr).

### for

```
for start test next command
```

Runs `start`, then, while the expression `test` is true, runs `command`
and then `next`. `continue` in the body goes on to `next`, `break` leaves
the loop. Returns the empty string.

```tcl
for {set i 10} {$i > 0} {incr i -4} {
    puts "for $i"
}
for {set i 0} {1} {incr i} {
    if {$i == 2} continue
    if {$i == 4} break
    puts "turn $i"
}
puts "i after: $i"
```

```
for 10
for 6
for 2
turn 0
turn 1
turn 3
i after: 4
```

### foreach

```
foreach varList list ?varList list ...? command
```

Runs `command` for the elements of the lists. Each `varList` is a list of
names, which take the next elements of its list at each turn, one or
several at a time. With several lists, the loop goes on as long as the
longest one, and the names of a list that has run out get the empty string.
Returns the empty string.

```tcl
foreach {name pin} {red 4 green 16 blue 17} {
    puts "$name on GPIO $pin"
}
foreach a {1 2 3} b {x y} {
    puts "<$a$b>"
}
foreach {a b} {1 2 3} {
    puts "<$a|$b>"
}
```

```
red on GPIO 4
green on GPIO 16
blue on GPIO 17
<1x>
<2y>
<3>
<1|2>
<3|>
```

### lmap

```
lmap varList list ?varList list ...? command
```

Works as `foreach` and returns the list of the results of `command`, one
for each turn. A turn ended by `continue` adds nothing, and `break` ends
the loop with the list collected so far.

```tcl
puts [lmap n {1 2 3 4} {expr {$n * $n}}]
puts [lmap n {1 2 3 4 5 6} {if {$n % 2} continue; set n}]
puts [lmap n {1 2 3 4 5 6} {if {$n > 3} break; set n}]
puts [lmap {a b} {1 2 3 4} {expr {$a + $b}}]
puts [lmap a {1 2} b {x y} {list $a $b}]
```

```
1 4 9 16
2 4 6
1 2 3
3 7
{1 x} {2 y}
```

### break

```
break
```

Leaves the innermost loop: `while`, `for`, `foreach`, `lmap`, `dict for`,
or a body that a command written in C runs as a loop and ends on `break`,
as `for` does. Outside a loop it is the error
`invoked "break" outside of a loop`. A procedure that runs `break` passes
it to its caller as that error.

```tcl
foreach a {1 2} {
    foreach b {x y z} {
        if {$b eq "y"} break
        puts $a$b
    }
}
```

```
1x
2x
```

### continue

```
continue
```

Ends the current turn of the innermost loop and goes on to the next one.
Outside a loop it is the error `invoked "continue" outside of a loop`.

```tcl
foreach i {1 2 3} {
    if {$i == 2} continue
    puts $i
}
```

```
1
3
```

### switch

```
switch ?-option ...? string pattern body ?pattern body ...?
switch ?-option ...? string {pattern body ?pattern body ...?}
```

Compares `string` with each pattern in turn and runs the body of the first
that matches; returns its result, or the empty string when none matches.
The patterns and bodies are either separate words or the elements of one
list. The options:

| Option | What it does |
| --- | --- |
| `-exact` | the string must equal the pattern; the default |
| `-glob` | the pattern is a glob pattern, as for `string match`: `*`, `?`, `[chars]`, `\x` |
| `-nocase` | compares without regard to case |
| `--` | ends the options |

- A body `-` falls through to the body of the next pattern. The last body
  cannot be `-`: `no body specified for pattern "a"`.
- The pattern `default` in the last place matches any string; elsewhere it
  is an ordinary pattern.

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
switch -nocase ON {
    on {puts "on, in any case"}
}
puts [switch abc a {set r 1} abc {set r 2}]
```

```
start: the motor
stop: the motor
status: all is well
reboot: unknown command
main.c: C source
util.h: header
notes.txt: something else
on, in any case
2
```

**A string that begins with a minus.** Tcl reads a word before the
patterns as an option while it begins with `-`, even when the word comes
from a substitution: with `x` set to `-exact`, `switch $x a {puts A}
default {puts D}` takes the value of `x` for the option and fails with
`extra switch pattern with no body`. Write `--` before a string that may
begin with a minus, as Tcl code does. DGX reads such a word as Tcl does and
gives the error Tcl's reading leads to. Where the outcome in Tcl would
depend on the text of a body, it gives an error of its own instead:

```tcl
set v -nocase
catch {switch $v a {puts a} b {puts b}} msg; puts "1: $msg"
catch {switch $v x {puts a}} msg; puts "2: $msg"
switch -- $v -nocase {puts "3: the string"}
```

```
1: extra switch pattern with no body
2: switch reads "-nocase" as an option: write -- before a string that may begin with -
3: the string
```

`tclsh` prints the same first and third lines, and an empty message in the
second.

In a module the compiler takes a word from a substitution in that place for
the string, and checks the words after it as patterns and bodies:
`switch $v A a {puts a} b {puts b}` is the build error
`extra switch pattern with no body`, though `tclsh`, with `-nocase` in `v`,
runs it. Options are written as they are. The patterns and bodies, as one
word, are in braces or have nothing to substitute; `switch $s $arms` is the
build error `the patterns and bodies of "switch" must be in braces or have
no substitution`.

There are no regular expressions: `switch -regexp` is the build error
`switch -regexp is not supported`. `-matchvar` and `-indexvar` need
`-regexp`, so they are the error Tcl gives without it, `-matchvar option
requires -regexp option`.

## Procedures

The built-in commands cannot be redefined or renamed: `proc set …`,
`proc if …` and `rename set s` are build errors, so the compiler may build
any of them right into the bytecode.

```tcl
proc set {a b} {}
```

```
proc.tcl:1: "set" is a core command and cannot be redefined
```

### proc

```
proc name args body
```

Defines a procedure `name`, a command that runs `body` with its arguments
in the local variables named by `args`. `args` is a list of parameters:

- a name, a parameter that must be given;
- `{name value}`, a parameter with a default value;
- `args` in the last place, which takes the remaining arguments as a list.

The result of a procedure is the value given to `return`, or the result of
the last command of the body. `proc` returns the empty string. A
procedure defined again replaces the previous one.

```tcl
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
puts [total 1 2 3 4]
proc mid {a {b 2} args} { list $a $b $args }
puts [mid 1]
puts [mid 1 5 6 7]
catch {greet} msg
puts $msg
catch {mid} msg
puts $msg
```

```
Hello, Anna!
Hi, Anna!
10
1 2 {}
1 5 {6 7}
wrong # args: should be "greet name ?greeting?"
wrong # args: should be "mid a ?b? ?arg ...?"
```

The procedures of all the files of a module, and of the libraries it is
compiled with, are known when it is built, so a call may come before the
`proc` in the text. It runs only once `proc` has run; before that, the call
is the error `invalid command name "later"`, as in Tcl.

In a module the name is written as it is: `proc $name ...` is the build
error `name of "proc" must have no substitution`. Text compiled while the
scripts run may define a procedure of any name, see
[Scripts from substitution](#scripts-from-substitution). These names are
build errors:

- the name of a built-in command;
- a name with `::` inside it, `namespaces are not supported`; `::f`
  defines the procedure `f`;
- a name that begins with `&`, which is a reference:
  `"&f" cannot be a command: a name that begins with & is a reference,
  which is a value`;
- a name that begins with a dot, which is the path of an instance:
  `".f" cannot be a procedure or a struct: a name that begins with . is
  the path of an instance`;
- the name of a structure of the files or of a library.

### return

```
return ?-option value ...? ?result?
```

Ends the procedure and makes `result` its result, the empty string when it
is left out. At the top level of a script it ends the script. The options:

- `-code` sets how the procedure ends for its caller: `ok`, `error`,
  `return`, `break`, `continue` or a number. `return -code error "text"`
  ends the procedure with an error, as `error` does; `-code break` and
  `-code continue` act on a loop around the call. Any other word is the
  error `bad completion code "bogus": must be ok, error, return, break,
  continue, or an integer`.
- `-level` is how many levels the return goes up, 1 by default;
  `return -level 0 value` returns the value in place.
- `-errorcode` and `-errorinfo` set the error code and the start of the
  chain of calls of an error.
- `-options` takes these options from a dictionary, as `catch` stores
  them. Other options are kept in the dictionary of options, as in Tcl.

A procedure that ends normally by `return` with options gives them to the
`catch` or `try` around its call, as `return -level 0` with options gives
them in place: `catch {p} m o` after `proc p {} {return -errorcode {X Y} v}`
sets `o` to `-errorcode {X Y} -code 0 -level 0`. They stay until a `catch`
or `try` takes them, or an error is raised; a `catch` without a variable of
options leaves them to the next that ends normally, where Tcl clears them
as a `catch` begins.

```tcl
proc check {v} {
    if {$v < 0} {
        return -code error -errorcode {APP RANGE} "negative: $v"
    }
    return $v
}
catch {check -1} msg opts
puts "$msg | [dict get $opts -errorcode]"
proc stop {} { return -code break }
foreach i {1 2 3} { puts $i; stop }
proc up2 {} { return -level 2 up }
proc mid {} { up2; return mid }
puts [mid]
```

```
negative: -1 | APP RANGE
1
up
```

### tailcall

```
tailcall ?command? ?arg ...?
```

Ends the procedure and runs `command` with its arguments in its place: the
command runs as though the caller of the procedure had called it, at the
same level, and its result is the result of the procedure. A procedure
called so takes the place of the one that ended on the stack of the
script, so a chain of tailcalls of any length runs in a stack that does
not grow:

```tcl
proc countdown {n} {
    puts -nonewline "$n "
    if {$n == 0} {return done}
    tailcall countdown [expr {$n - 1}]
}
puts [countdown 5]
proc deep {n} {
    if {$n == 0} {return [info level]}
    tailcall deep [expr {$n - 1}]
}
puts "level after 100000 tailcalls: [deep 100000]"
```

```
5 4 3 2 1 0 done
level after 100000 tailcalls: 1
```

States that hand over to each other in a ring run for ever:

```tcl
proc red    {} { puts red;    after 2000; tailcall green }
proc green  {} { puts green;  after 3000; tailcall yellow }
proc yellow {} { puts yellow; after 500;  tailcall red }
red
```

- A call in the last place of a procedure without `tailcall` stays an
  ordinary call, as in Tcl: it is a level deeper for `info level`, it adds
  its lines to the chain of calls of an error, and it takes room on the
  stack until it returns.
- In a `catch` or a `try`, `tailcall` acts as `return`, which the catch
  takes. The command is then called when the procedure ends normally, and
  dropped when it ends with an error or another exception.
- `tailcall` with no words ends the procedure with the empty string; in a
  `catch` it takes away the command an earlier `tailcall` left.
- A command written in C called by `tailcall` gets its words as when it is
  called by a name known only at run time: its options after `-options`,
  see [C API: Commands in C](tcl-c-api-en.md#commands-in-c).

The words of a command called by `tailcall` are laid out when it runs, so
code among them would be compiled only then, and a firmware that keeps
only the commands its scripts call would not know the commands that code
calls. So `tailcall` of a command that may take code stops the build of a
module:

- a built-in command that runs only compiled: `if`, `while`, `for`,
  `foreach`, `lmap`, `switch`, `catch`, `try`, `expr`, `proc`, `struct`,
  `eval`, and `uplevel`, whose words are a script too:
  `"if" runs only compiled and cannot be called by tailcall`;
- `after`, except its forms with no script, `after ms`, `after next ms`
  and `after cancel …` with the word `next` or `cancel` written as it is:
  `"after" takes a script and cannot be called by tailcall`;
- `dict for`, `dict map`, `dict update` and `dict with`, and `dict` with
  its subcommand known only at run time;
- a command written in C, or a subcommand of a class, with a word of the
  kind `body`, `expr`, `script` or `callback`, options included; with its
  subcommand known only at run time, a command any subcommand of which has
  one.

Text compiled on the chip may call the built-in commands of this list with
`tailcall`, since its code is compiled when it runs.

### uplevel

```
uplevel ?level? command ?arg ...?
```

Joins its words as `concat` does and runs them as a script in the
variables of a caller, where `upvar` gives only one of them a local name.
The level is written as for `upvar`: a number of levels up, 1 when it is
left out, or `#n` for level n, `#0` being the global level.

```tcl
proc default {name value} {
    if {![uplevel 1 [list info exists $name]]} {
        uplevel 1 [list set $name $value]
    }
}
proc job {} {
    default speed 3
    uplevel #0 {incr jobs}
    return $speed
}
set jobs 0
puts "[job] $jobs"
```

```
3 1
```

- Inside the script, `info level`, `upvar` and another `uplevel` count from
  the level it runs at, and a procedure the script calls is one level
  above it.
- `return`, `break` and `continue` in the script are the outcome of
  `uplevel` itself, as with `eval`: `uplevel 1 {return 7}` ends the
  procedure in which `uplevel` is written, and `uplevel 1 break` ends a
  loop around that `uplevel`, not a loop of the caller.
- An error in the script adds `("uplevel" body line N)` to the chain of
  calls, then the `uplevel` command itself, as in Tcl.

```tcl
proc ret7 {} { uplevel 1 {return 7}; return never }
proc wrap {} { set r [ret7]; return "wrap got $r" }
puts [wrap]
proc brk {} {
    foreach i {1 2 3} {
        puts "turn $i"
        uplevel 1 break
    }
    return "the loop of brk ended"
}
puts [brk]
```

```
wrap got 7
turn 1
the loop of brk ended
```

How the script is compiled, and what it may be in a firmware without the
compiler on the chip:

- Words with no substitution, `uplevel 1 {incr count}`, are compiled with
  the module, as a body of their own that finds its variables by their
  names in whatever procedure the level turns out to be, or at the global
  level. The first word is read as the level where it is written, so the
  level is written as it is too: with `uplevel $n {incr count}` the script
  is text compiled when it runs.
- A list made by `list` runs as one command: `uplevel 1 [list set $name
  $value]`, and `uplevel #0 $callback` with `callback` a list, compile
  nothing. One word that is such a list of several elements is never read
  as a level, as in Tcl.
- Any other text is compiled when `uplevel` runs, once for the frame of a
  procedure and once for the global level, and found again by its text.
  Without the compiler on the chip, a text that reads as a list of words
  runs as one command, and any other is the error
  `cannot run "…" with uplevel: a text that is no list needs the compiler
  on the chip, DGX_TCL_COMPILER`.

See [Evaluating text](#evaluating-text) for the rest of what this text may
be.

### rename

```
rename oldName newName
```

Gives a procedure another name, or deletes it when `newName` is the empty
string. Only procedures are renamed.

```tcl
proc a {} { return "a runs" }
rename a b
puts [b]
catch {a} msg
puts $msg
puts [info procs]
rename b ""
catch {b} msg
puts $msg
proc self {} { rename self ""; return "still runs" }
puts [self]
```

```
a runs
invalid command name "a"
b
invalid command name "b"
still runs
```

- A procedure that runs goes on to its end, renamed or deleted.
- A new name written as it is becomes a command of the module, which a call
  may name before the `rename` in the text. A name made while the script
  runs does not, and a call of it written as it is stops the build as an
  unknown command. Nor is a name that a library gives with `rename` known
  to the modules compiled against it.
- `rename` of a built-in command, a command written in C, a struct, a
  class or the path of an instance is the error `can't rename "set": only
  procedures can be renamed`, at build time when the name is written as it
  is. A new name with `::` inside it, or one that begins with `&` or a dot,
  is the error a procedure of that name would be.
- The errors Tcl gives stay: `can't rename "nosuch": command doesn't
  exist`, `can't rename to "q": command already exists`. The second one
  is given for any command of the new name: a procedure, a built-in
  command, a command in C, a struct, a class of a module or in C, and an
  object.

### info

```
info subcommand ?arg ...?
```

Returns information about the interpreter. A subcommand may be shortened
to any beginning that only it has.

| Subcommand | Returns |
| --- | --- |
| `info args procname` | the names of the parameters of a procedure |
| `info commands ?pattern?` | the names of the commands: built-in, procedures, structures, commands written in C, objects and the classes that make them |
| `info default procname arg varName` | 1 and sets `varName` to the default value of the parameter `arg`, or 0 and the empty string when it has none |
| `info exists varName` | 1 when the variable exists and has a value, see [info exists](#info-exists) |
| `info globals ?pattern?` | the names of the global variables that have values |
| `info level` | the level of the call: 0 at the global level, 1 in a procedure called from there |
| `info level n` | the words of the call at level n; 0 is the current level, and a negative number counts back from it: -1 is the caller |
| `info locals ?pattern?` | the names of the local variables of the procedure, without those `global` and `upvar` made |
| `info procs ?pattern?` | the names of the procedures |
| `info vars ?pattern?` | the names of the variables visible here: in a procedure its locals and those `global` and `upvar` made, at the global level the global variables |

A pattern is a glob pattern, as for `string match`; a pattern that begins
with `::` matches global names and returns them with `::`.

```tcl
set gx 1
set gy 2
proc greet {name {greeting Hello} args} {
    global gx
    set loc 1
    puts "locals: [lsort [info locals]]"
    puts "vars: [lsort [info vars]]"
    puts "level: [info level], call: [info level 0]"
}
greet Anna
puts [info args greet]
puts [info default greet greeting v]
puts $v
puts [info procs g*]
puts [lsort [info globals g?]]
puts [info commands ::pu*]
proc outer {} { inner }
proc inner {} { puts "[info level] [info level -1] [info level 1]" }
outer
catch {info args nosuch} msg
puts $msg
```

```
locals: args greeting loc name
vars: args greeting gx loc name
level: 1, call: greet Anna
name greeting args
1
Hello
greet
gx gy
::puts
2 outer outer
"nosuch" isn't a procedure
```

`info procs` lists only the procedures of the scripts, where `tclsh` also
lists procedures of its own library, such as `auto_load`.

An object is a command, as in TclOO, and so is a class whose objects
scripts make, of a module or written in C: `info commands` lists them by
their names, until `destroy`, so
`if {[llength [info commands $obj]]} {...}` tells whether an object is
still there. Names are flat: an object `new` made is listed as
`counter#1` at the global level, where TclOO lists `::oo::Obj12` only
for a pattern of that namespace. A class of owners, which no script
calls, is not listed.

The other subcommands of Tcl 8.6 are left out: `info body`, `info frame`,
`info script`, `info patchlevel` and the rest are errors such as
`info body is not supported`, at build time when the subcommand is written
as it is. There is no `info body`, because a procedure is kept as bytecode
and the text of its body is not always kept with it. A word that names no
subcommand of Tcl 8.6 is the error Tcl gives, `unknown or ambiguous
subcommand "bogus": must be args, body, class, …`.

## Evaluating text

### eval

```
eval arg ?arg ...?
```

Joins its words as `concat` does and runs them as a script in the
variables of its caller: in a procedure its local variables, at the global
level the global ones. Returns the result of the script. `return`, `break`
and `continue` in the script act on the procedure and the loop around
`eval`, as in Tcl.

```tcl
eval {set a 1; incr a}
puts $a
set name "my var"
eval [list set $name 5]
puts [set "my var"]
set n 3
set text "set c $n; incr c"
eval $text
puts $c
proc p {} {
    set loc 10
    eval {incr loc}
    eval "incr loc 5"
    return $loc
}
puts [p]
proc q {} {
    foreach i {1 2 3} {
        eval {if {$i == 2} break}
        puts "q $i"
    }
    eval {return "returned from eval"}
    return never
}
puts [q]
```

```
2
5
4
16
q 1
returned from eval
```

`eval` runs its words in one of three ways:

- Words with no substitution, `eval {set a 1; incr a}`, are compiled with
  the module and need no compiler on the chip. The rules of a module hold
  in them: an expression or a body from a substitution is a build error
  there too. Tcl compiles them when `eval` runs, so a syntax error in them,
  which here stops the build, or fails a line of the console before it
  runs, is in Tcl an error of `eval` when it runs:

  ```tcl
  puts start
  proc never {} { eval {puts "abc} }
  puts end
  ```

  ```
  eval.tcl:2: missing "
  ```

  `tclsh` prints `start` and `end`, as it never compiles the body of
  `never`.
- A list made by `list`, whose text has not been made, runs as one command,
  its first element the name, as Tcl runs such a list: `eval [list set
  name $value]` compiles nothing. A list whose first word is `eval` runs
  the same way again, each such list from a frame of its own on the stack
  of the script.
- Any other text, the text of a list too, is compiled when `eval` runs, see
  below. An error in it is an error of `eval`, with
  `("eval" body line N)` in the chain of calls.

Several words written as they are, `eval set a 1 \; incr a`, and a word
with backslash sequences, `eval "set a 1\nincr a"`, make a script that is
no part of the file as written. The same holds for `uplevel`. The module
keeps the text of each command of such a script for the chain of calls to
quote, and N counts the lines of the script, as in Tcl.

A word with backslash sequences may be a script, a condition or an
expression of any other command too, `if 1 "set a 1\nincr a"`. It is
compiled with the module. Tcl evaluates such a word when the command runs,
and the chain of calls of an error in it is the one Tcl gives then: the
command of the script, then the command the word was given to. Most
commands that take scripts Tcl then runs uncompiled, and they add their
own lines before that, `("while" body line N)`:

```tcl
catch {while 1 "set a 1\nerror {from while}"} msg
puts $::errorInfo
```

```
from while
    while executing
"error {from while}"
    ("while" body line 2)
    invoked from within
"while 1 "set a 1\nerror {from while}""
```

### Text compiled while the scripts run

Text made while a script runs is compiled then, by the compiler on the
chip, the same code as `dgx_tclc`: the text of `eval` and `uplevel`, a
script or an expression from a substitution, a script of `after` that is
no list. `dgx_tclsh` and the tests on the computer always have the
compiler; a firmware has it with the option `DGX_TCL_COMPILER`, see
[C API: The compiler on the chip](tcl-c-api-en.md#the-compiler-on-the-chip).
Such text runs in the variables of its caller, which its code finds by
their names.

- Each text is compiled once and then found again by its text. A loop that
  evaluates the same text compiles it at its first turn, and the body of a
  loop from a substitution is found at once at each turn.
- The module of a text lives as long as something holds it: each procedure
  it defines, until the procedure is defined anew; each script of `after`
  it gave, until the script has run or is cancelled; the scripts that run
  its code. Then it goes, and the four used last are kept for the next
  time. Each value its code makes is a string of the interpreter, so no
  value points into a module that has gone.
- A procedure defined anew in a loop, `eval "proc f {} {return $i}"`,
  keeps one module, and scripts of `after` made anew,
  `after 100 "set n $i; tick"`, keep those that wait. Procedures of names
  made anew, `eval "proc f$i {} {...}"`, keep a module each. A text that
  defines a struct, whose structures keep their type in it, and a text
  whose body or script a command written in C got, which may keep it, stay
  until the interpreter ends.
- A text made anew each time, `eval "incr n $i"`, is compiled each time;
  `eval [list incr n $i]`, and `incr n $i` itself, compile nothing.
- In a method, a constructor or a destructor of a class whose objects a
  script makes, such text runs as a part of the method, as in TclOO: `my`,
  `next` and `self` in it are those of the method, found when they run,
  `eval "next $x"` or `if $cond $body` with `my` in the body; see
  [Classes and objects](#classes-and-objects).

Such text is compiled whole before any of it runs, so an error in it,
even in a part that would not run, comes first. It is an error of the
command that compiled the text, with the message of the compiler, which
`catch` takes, and the chain of calls Tcl gives when it meets it: the
command quoted up to where it does not parse, then the line of `eval`. An
expression that does not parse adds `(parsing expression "1 +")` and the
error code `TCL PARSE EXPR MISSING`, as in Tcl:

```tcl
proc run {t} { eval $t }
catch {run "set a \{"} msg
puts $::errorInfo
catch {run "expr {1 +}"} msg opts
puts [dict get $opts -errorcode]
```

```
missing close-brace
    while executing
"set a {"
    ("eval" body line 1)
    invoked from within
"eval $t "
    (procedure "run" line 1)
    invoked from within
"run "set a \{""
TCL PARSE EXPR MISSING
```

A text that nests deeper than the compiler takes is the error
`nesting too deep`. On a chip the limit is `DGX_TCL_COMPILER_DEPTH`, 8
levels by default; the memory and the stack that compiling takes are given
in [C API: The compiler on the chip](tcl-c-api-en.md#the-compiler-on-the-chip).

### Scripts from substitution

In text compiled while the scripts run, by `eval`, by the console or by
`dgx_tcl_compile()`, a script or an expression of a command from a
substitution is taken as Tcl takes it. The words of the command are
substituted once; then the command is compiled from the text of its
words, written as a list, which is the script of that one command, and
runs in the variables of its caller. `expr $e`, `if $cond $body`,
`while $test $body`, `for`, `catch $script`, `proc $name $args $body`,
`switch $s $arms`, `try $body ...`, `dict for {k v} $d $body`, and `lmap`
or `dict for` with variables from a substitution go so, and
`while "$x < 3" {...}` loops as long as in Tcl, as its condition was
substituted once.

```tcl
set code {
    set cond {$x < 3}
    set body {puts "x is $x"; incr x}
    set x 0
    while $cond $body
    set e {2 * 21}
    puts [expr $e]
    proc [string cat s q] {v} {expr {$v * $v}}
    puts [sq 7]
    set arms {a {puts "arm a"} default {puts other}}
    switch a $arms
}
eval $code
```

```
x is 0
x is 1
x is 2
42
49
arm a
```

- A word from a substitution where `switch` reads its options is an option
  when the count of the words after it says it cannot be the string.
- In `foreach` and `lmap` only the body may come from a substitution. It is
  substituted once, before the loop, then run as `eval` runs it, turn by
  turn, compiled once.
- A built-in command that takes scripts, called by a name known only when
  the script runs, `$cmd 1 {puts x}` with `cmd` set to `if`, or with its
  words from `{*}`, `$cmd {*}$words`, is compiled so too, in any module.
  `if {*}$words`, with the name written as it is, is the build error
  `{*} cannot be used with "if"`.
- `after` with a script made at run time that is no list, and a word of the
  kind `script` of a command written in C, compile it as a script for
  later, at the global level.
- The chain of calls of an error is the one Tcl gives: such a command runs
  its scripts as Tcl runs them uncompiled, `("while" body line N)` for the
  body of `while`, and the command is quoted as it was written,
  `while 1 $body`.

```tcl
set cmd if
$cmd 1 {puts "if by a name from a variable"}
set w {1 {puts "if with words from {*}"}}
$cmd {*}$w
```

```
if by a name from a variable
if with words from {*}
```

### Without the compiler on the chip

A firmware without `DGX_TCL_COMPILER` holds only the bytecode made at
build time. There `eval` and `uplevel` run lists and words written as they
are, and the rest is an error:

```
cannot run "set b 2; set c 3" with eval: a text that is no list needs the compiler on the chip, DGX_TCL_COMPILER
cannot run "while" by a name known only at run time without the compiler on the chip, DGX_TCL_COMPILER
cannot run "set n 0; blink" later: a script made while a script runs must be a list, run as one command
```

`uplevel` runs a text that reads as a list of words as one command, and
any other text is the error `cannot run "…" with uplevel: a text that is no
list needs the compiler on the chip, DGX_TCL_COMPILER`. A long text is
quoted up to a limit and followed by `...`. So a script for
such a firmware builds the commands it runs later with `list`:
`eval [list set $name $value]`, `uplevel 1 [list incr $var]`,
`after 500 [list blink $pin]`.

## Errors

`error` and `throw` raise an error; `catch` and `try` catch it:

```tcl
puts [catch {expr {1 / 0}} msg]
puts $msg
proc check {v} {
    if {$v < 0} { throw {APP RANGE} "negative: $v" }
    return $v
}
try {
    check -5
} trap {APP RANGE} {msg} {
    puts "range: $msg"
} on error {msg} {
    puts "other: $msg"
} finally {
    puts done
}
```

```
1
divide by zero
range: negative: -5
done
```

An error carries a message, an error code and the chain of calls. Where an
error is the same as in Tcl, so are its message and its code, `-errorcode`,
but for the variables item 20 of
[Differences from Tcl 8.6](#differences-from-tcl-86) tells of. A procedure
also ends with an error by `return -code error`, see [return](#return).

### error

```
error message ?info? ?code?
```

Raises an error with the message `message`. `info` starts the chain of
calls in place of the message, and `code` is the error code, `NONE` when
it is left out. After the error `::errorCode` holds the code.

```tcl
catch {error "plain"} msg opts
puts "$msg | [dict get $opts -errorcode]"
catch {error "with a code" "" {APP BAD 7}} msg opts
puts "$msg | $::errorCode"
catch {error "with info" "my own info"} msg opts
puts [dict get $opts -errorinfo]
```

```
plain | NONE
with a code | APP BAD 7
my own info
```

### throw

```
throw type message
```

Raises an error with the message `message` and the error code `type`, a
list that a `trap` of `try` matches by its first elements. An empty type is
the error `type must be non-empty list`.

```tcl
catch {throw {APP RANGE} "negative: -5"} msg opts
puts "$msg | [dict get $opts -errorcode]"
```

```
negative: -5 | APP RANGE
```

### catch

```
catch script ?resultVarName? ?optionsVarName?
```

Runs `script` and returns how it ended: 0 ok, 1 error, 2 `return`, 3
`break`, 4 `continue`, or the number given to `return -code`. The result or
the message goes to `resultVarName`, and the dictionary of options to
`optionsVarName`. The dictionary has `-code`, `-level`, `-errorinfo`,
`-errorcode` and `-errorline`, as in Tcl 8.6, but no `-errorstack`: the
inner part of the stack that Tcl keeps there names Tcl's own instructions,
which this bytecode does not have.

```tcl
puts [catch {set x 5} r]
puts $r
puts [catch {break}][catch {continue}][catch {return 1}]
catch {expr {1 / 0}} msg opts
puts [lsort [dict keys $opts]]
puts "code [dict get $opts -code], [dict get $opts -errorcode]"
```

```
0
5
342
-code -errorcode -errorinfo -errorline -level
code 1, ARITH DIVZERO {divide by zero}
```

`tclsh` lists `-errorstack` too. In a module the script is a word in braces
or one with nothing to substitute; `catch $script` is the build error
`script of "catch" must be in braces or have no substitution`.

### try

```
try body ?handler ...? ?finally script?
```

Runs `body`, then the first handler that matches how it ended, then the
`finally` script in any case. The handlers:

- `on code variableList script` matches the way the body ended: `ok`,
  `error`, `return`, `break`, `continue` or a number;
- `trap pattern variableList script` matches an error whose error code
  begins with the elements of `pattern`.

`variableList` names up to two variables, which get the result or the
message and the dictionary of options. The result of `try` is that of the
handler that ran, or of the body when none did; the result of `finally` is
dropped, but an error in it replaces the result. An error raised in a
handler or in `finally` keeps the options of the error it replaced under
`-during`, as in Tcl.

```tcl
proc check {v} {
    if {![string is integer -strict $v]} { error "not a number: $v" }
    if {$v < 0} { throw {APP RANGE} "negative: $v" }
    return $v
}
foreach v {5 -1 abc} {
    try {
        puts "ok: [check $v]"
    } trap {APP} {msg opts} {
        puts "app error [dict get $opts -errorcode]: $msg"
    } on error {msg} {
        puts "other: $msg"
    } finally {
        puts "checked $v"
    }
}
puts [try {expr {2 + 2}} on ok {r} {set r "ok: $r"}]
catch {
    try { error first } on error {m} { error second }
} msg opts
puts "$msg, during [dict get $opts -during -errorinfo]"
```

```
ok: 5
checked 5
app error APP RANGE: negative: -1
checked -1
other: not a number: abc
checked abc
ok: 4
second, during first
    while executing
"error first "
    ("try" body line 1)
```

### The chain of calls

After an error, `::errorInfo` holds the chain of calls, in the form Tcl
gives it, and `::errorCode` the error code:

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

An error that nothing catches ends the script it happened in; the other
scripts go on. The program gets the message, the file, the line and the
chain of calls. `dgx_tclsh` prints them, `file:line:` first:

```tcl
proc mean {values} {
    set sum 0
    foreach v $values {incr sum $v}
    expr {$sum / [llength $values]}
}

set readings {}
puts "mean [mean $readings]"
```

```
mean.tcl:4: divide by zero
    while executing
"expr {$sum / [llength $values]}"
    (procedure "mean" line 4)
    invoked from within
"mean $readings"
    invoked from within
"puts "mean [mean $readings]""
    (file "mean.tcl" line 8)
```

The quoted commands are there when the module keeps the text of its
scripts, as `dgx_tclsh` and `dgx_tclc -g` keep it. The modules a firmware
build makes do not, and their chain names the procedures and the lines. A
firmware built for release names places in the module instead of lines,
which `dgx_tclc` turns back into lines on the computer, see
[C API: Modules](tcl-c-api-en.md#modules).

### Errors of the interpreter

Two errors come from the interpreter itself:

- `out of memory`: the memory has run out, or the limit the program set is
  reached. `catch` takes it, and the interpreter stays usable.
- `too many nested evaluations (infinite loop?)`: the stack of the script
  is full, usually from recursion too deep.

```tcl
proc down {n} { down [expr {$n + 1}] }
catch {down 0} msg
puts $msg
```

```
too many nested evaluations (infinite loop?)
```

## Time and events

The interpreter runs in a task of the program, which calls it in its
loop. Each script that runs has its own stack and its own place in the
code; the C API calls it a context. The top-level script of a module that
the program starts is one; every `after` with a script and every event
handler starts another. They share the global variables. Each call of the
program runs the scripts that are ready until each of them pauses or ends,
or until the number of steps the program allowed runs out, see
[C API: Running scripts](tcl-c-api-en.md#running-scripts).

A script that waits pauses only itself. In `tclsh` `after 500` stops the
whole program for half a second; here the task that runs the script draws,
reads its queues and runs other scripts in the meantime.

### after

```
after ms
after next ms
after ms script ?script ...?
after cancel id
after cancel script ?script ...?
```

| Form | What it does |
| --- | --- |
| `after ms` | pauses this script for `ms` milliseconds; the other scripts and the program go on |
| `after next ms` | pauses this script until `ms` milliseconds after its last deadline, rather than after now |
| `after ms script` | runs the script once, `ms` milliseconds later, as a script of its own at the global level; returns an id, `after#0` |
| `after cancel id` | cancels such a script, named by its id or by the script itself |

```tcl
puts "before"
after 500
puts "half a second later"
after 200 {puts "a script run 200 ms later"}
set id [after 300 {puts "never printed"}]
puts $id
after cancel $id
after 50 [list puts "a list run 50 ms later"]
puts "the main script ends"
```

```
before
half a second later
after#1
the main script ends
a list run 50 ms later
a script run 200 ms later
```

- A negative `ms` is 0. Several words of a script are joined as `concat`
  joins them. `after cancel` of an id or a script that is not waiting
  does nothing.
- A pause is never shorter than `ms`, as in Tcl. On an ESP32-S3 at 240 MHz
  `after 1` takes 1.05 ms and `after 20` 20.05 ms, whatever the tick of
  FreeRTOS is, when the program waits in `dgx_tcl_step_wait()`; other tasks
  and other scripts at work may make a pause longer.
- A wait of microseconds, as the controller of a character display needs
  after a command, is a loop. It keeps the processor busy, so it is for
  short waits only:
  `set t [uptime us]; while {[uptime us] - $t < 40} {}`.
- `after next ms` keeps a loop at an even step, and a script that is late
  catches up. The first time, and after a wait for an event, it counts from
  now. Tcl has no such form. An example with numbers is in
  [Tcl basics: Time and pauses](tcl-basics-en.md#15-time-and-pauses).
- The scripts of `after`, and the event handlers, keep running after the
  top-level script ends, for as long as the program runs the interpreter.
  `dgx_tclsh` runs a file until no script is ready and none waits for a
  time. `tclsh` runs such scripts only from its event loop, `vwait`, so it
  ends the file above after `the main script ends`.
- `after idle` and `after info` are the errors `after idle is not
  supported` and `after info is not supported`. The interpreter has no
  idle time of its own to wait for: the program runs the scripts when it
  calls the interpreter.

The script of `after` is compiled with the rest of the module when it is a
literal word, `after 500 {blink}` or `after 500 blink`. A list made by
`list`, as in `after 500 [list blink $pin]`, runs as one command: its first
element names the command, and the rest are its words, which is how Tcl
runs such a list too. Any other text made at run time,
`after 500 "set n 0; blink"`, is compiled then by the compiler on the chip;
without it, it is the error `cannot run "set n 0; blink" later: a script
made while a script runs must be a list, run as one command`.

### uptime

```
uptime
uptime us
uptime since ?unit? mark
uptime diff unit mark earlier
uptime add mark count unit
uptime max mark ?mark ...?
uptime min mark ?mark ...?
```

`uptime` is a command of DGX; Tcl has none. It returns the time since the
start, as the program gives it: on a
chip `esp_timer_get_time()`. It measures intervals; it is not the time of
day. The value is a structure of two fields: `sec`, whole seconds, and
`us`, the microseconds of the second. The seconds last 68 years, and the
microseconds stay below a second, so neither overflows. The text of the
structure is a dictionary, `sec 3725 us 120400`.

`uptime us` returns the same time as one number, the **microseconds** since
the start, an `int64_t`. Times taken so are subtracted and compared as any
numbers: `expr {[uptime us] - $start}`.

`uptime since mark`, without a unit, returns the **milliseconds** that have
passed since `mark`, a value of `uptime`, as an integer, which a script
compares without taking the fields apart. An interval longer than 24.8 days
does not fit in 32 bits and is an `integer overflow`. Microseconds are
`uptime since us mark`. `mark` is the structure `uptime` gives: the number
of `uptime us` is no mark, and is an error here.

With a unit the result is in that unit, and a long interval fits too. 250
milliseconds after `mark`, `uptime since mark` gives `250`, and with a unit:

| Unit | Result | After 250 ms |
| --- | --- | --- |
| `us` | microseconds, an `int64_t`, exact for any interval | `250000` |
| `ms` | milliseconds with a fraction, a float | `250.0` |
| `s` | seconds with a fraction, a float | `0.25` |

A float holds about seven digits: for exact figures of a long interval
take `us`.

- `uptime since unit mark` is the time from `mark` to now.
- `uptime diff unit mark earlier` is the time from `earlier` to `mark`,
  `mark` less `earlier`, below 0 when `mark` is the earlier one.
- `uptime add mark count unit` returns a new mark, later than `mark` by
  the interval, or earlier when `count` is below 0. `count` is an integer
  or a float. The number and the unit may be one word too: `250ms`,
  `1.5s`, `40us`.
- `uptime max mark ?mark ...?` returns the latest of the marks, and
  `uptime min mark ?mark ...?` the earliest.

```tcl
set mark {sec 10 us 900000}
set later [uptime add $mark 250ms]
puts $later
puts "[uptime diff ms $later $mark] ms, [uptime diff us $later $mark] us"
puts [uptime diff s $mark [uptime add $mark 1.5 s]]
```

```
sec 11 us 150000
250.0 ms, 250000 us
-1.5
```

With `min` a script that has several deadlines finds the nearest one:

```tcl
set start {sec 10 us 0}
set blink [uptime add $start 250ms]
set sleep [uptime add $start 30s]
set next [uptime min $blink $sleep]
puts "$next, in [uptime diff ms $next $start] ms"
puts [uptime max $start $blink $sleep]
```

```
sec 10 us 250000, in 250.0 ms
sec 40 us 0
```

```tcl
set start [uptime]
after 250
puts "[uptime since $start] ms"
puts [dict keys $start]
puts [expr {$start(us) < 1000000}]
catch {uptime since bogus} msg
puts $msg
```

```
250 ms
sec us
1
expected a time uptime gave but got "bogus"
```

That error has the error code `TCL VALUE UPTIME`, as Tcl codes a value of
the wrong kind; that of an interval in one word that is none, `250` or
`5min`, is `TCL VALUE INTERVAL`. Another unit is the error
`bad unit "min": must be us, ms, or s`, and another word after `uptime`
`bad option "bogus": must be add, diff, max, min, since, or us`, with the code
`TCL LOOKUP INDEX option bogus`, as in Tcl.

The interpreter has no calendar and no `clock`. The time of day, from SNTP
or a real-time clock, comes from a command the program adds, or from the
[`clock`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README.md#system-clock) of DGX Tcl Extra, with `seconds`,
`format` and `timezone`, and its `sntp` class, which sets the system clock.

### Events of command sets

A command written in C can pause a script until a time or an event:
`gpio wait 0 falling -timeout 5000` waits for a falling edge on GPIO 0, for
at most 5 seconds. It can also register a handler: a command, with words
of its own if it has any, that runs as a script of its own each time its
event comes and no script is waiting for it. The value of the event is
added as its last word, as Tcl passes values to its callbacks:

```tcl
proc pressed {level} {
    puts "button down, level $level"
}
proc show {what pin level} {
    puts "$what $pin: $level"
}
gpio on 0 falling pressed               ;# at a falling edge: pressed 0
gpio on 4 rising {show button 4}        ;# at a rising edge: show button 4 1
```

The compiler checks a handler as it checks any call: the command must
exist and take one more word. `gpio on 0 falling {gpio set 2 1}` is a build
error, `wrong # args: should be "gpio set pin level"`, as `gpio set 2 1 0`
has a word too many.

- A script may pause anywhere: in its own code, in the procedures it calls,
  and inside a body that a command written in C runs, such as the body of a
  loop written in C.
- While a handler runs, its event does not start it a second time. Events
  that come meanwhile are kept as one, the last, which starts the handler
  again when it ends. A button that bounces gives a burst of edges, and the
  burst costs one more run of the handler, not one per edge.
- A handler written as a literal word is compiled with the module. A list
  made by `list`, `gpio on 0 falling [list show button $pin]`, runs as one
  command.

The commands of `gpio` are described in
[The gpio commands](#the-gpio-commands); how a set of
the program posts its events, in
[C API: Events of a set](tcl-c-api-en.md#events-of-a-set).

### puts

```
puts ?-nonewline? ?channelId? string
```

Writes `string` and a newline to the output function the program gives the
interpreter, usually the serial port; `-nonewline` leaves the newline out.
The channel, `stdout` or `stderr`, may be named, and both go to the same
function. There are no files, and any other channel is the error
`can not find channel named "file9"`.

```tcl
puts -nonewline "one, "
puts "two"
puts stdout "to stdout"
puts stderr "to stderr"
catch {puts file9 "x"} msg
puts $msg
```

```
one, two
to stdout
to stderr
can not find channel named "file9"
```

## Lists

A list is a string whose words are its elements, written as Tcl writes
them: an element with spaces or special characters is in braces or has
backslashes, and an empty element is `{}`. Inside the interpreter a value
used as a list is kept as a list, so reading its elements again does not
parse the text again; see [Values](#values).

An index is read as in Tcl 8.6: an integer from 0, `end` for the last
element, `end-N` and `end+N`, or `M+N` and `M-N` of two integers. Commands
that only read take an index outside the list without an error: `lindex`
gives the empty string, `lrange` keeps the part that is inside.

A wrong number of words of a list command is found when the file is
compiled: `lrange $l 1` stops the build with
`wrong # args: should be "lrange list first last"`. The other errors come
when the command runs. A text that is not a well-formed list and an index
that is not one give:

```
unmatched open brace in list
list element in braces followed by "c" instead of space
bad index "x": must be integer?[+-]integer? or end?[+-]integer?
```

### list

```
list ?arg ...?
```

Returns a list whose elements are the arguments, in order. `list` adds the
braces and backslashes an element needs, so the result reads back as the
same elements. With no arguments it returns the empty string.

```tcl
puts [list a {b c} "d e" {} \{]
set name "living room"
set l [list lamp $name 4]
puts $l
puts [llength $l]
```

```
a {b c} {d e} {} \{
lamp {living room} 4
3
```

### lindex

```
lindex list ?index ...?
```

Returns the element of `list` at `index`. Each further index goes one
level down into a nested list, and a single argument that is a list of
indexes does the same. Without an index, `lindex` returns the list. An
index outside the list gives the empty string.

```tcl
set l {a b c d e}
puts [lindex $l 0]
puts [lindex $l end-1]
puts [lindex $l 1+2]
puts <[lindex $l 10]>
set m {{1 2 3} {4 5 6}}
puts [lindex $m 1 2]
puts [lindex $m {1 2}]
```

```
a
d
d
<>
6
6
```

### llength

```
llength list
```

Returns the number of elements of `list`.

```tcl
puts [llength {a b c}]
puts [llength {}]
puts [llength {a {b c} d}]
puts [llength "one two  three"]
```

```
3
0
3
3
```

### lappend

```
lappend varName ?value ...?
```

Appends each `value` to the list held in the variable `varName`, as one
element, and returns the new list. A variable that does not exist is
created. `varName` may be a field of a structure, `lappend it(tags) x`.

```tcl
set pins {4 16}
lappend pins 17 21
puts $pins
lappend log "no sensor"
puts $log
puts [llength $log]
```

```
4 16 17 21
{no sensor}
1
```

### lrange

```
lrange list first last
```

Returns the elements from index `first` to index `last`, both included.
A `first` below 0 counts as 0 and a `last` past the end as the end; when
`first` comes after `last` the result is empty.

```tcl
set l {a b c d e}
puts [lrange $l 1 3]
puts [lrange $l 2 end]
puts <[lrange $l 3 1]>
```

```
b c d
c d e
<>
```

### linsert

```
linsert list index ?element ...?
```

Returns a new list with the elements inserted before `index`. With `end`
they go after the last element, and so they do with an index past the
end.

```tcl
set l {a b c}
puts [linsert $l 0 X]
puts [linsert $l end Y Z]
puts [linsert $l 1 {p q}]
```

```
X a b c
a b c Y Z
a {p q} b c
```

### lreplace

```
lreplace list first last ?element ...?
```

Returns a new list in which the elements from `first` to `last` are
replaced by the elements given, or removed when none are given. When
`first` comes after `last`, nothing is removed and the elements are
inserted before `first`; a `first` past the end appends them.

```tcl
set l {a b c d e}
puts [lreplace $l 1 2 X]
puts [lreplace $l 1 1]
puts [lreplace $l end end Y Z]
puts [lreplace $l 2 1 NEW]
```

```
a X d e
a c d e
a b c d Y Z
a b NEW c d e
```

### lset

```
lset varName ?index ...? newValue
```

Sets the element at `index` of the list in the variable `varName` to
`newValue` and returns the new list. Several indexes, or one list of
indexes, go down into nested lists, as for `lindex`. An index one past the
end, `end+1`, appends an element. Without an index, or with the empty
list of indexes, `newValue` replaces the whole value.

```tcl
set l {a b c}
lset l 1 B
lset l end+1 d
puts $l
set m {{1 2} {3 4}}
lset m 1 0 30
lset m {0 1} 20
puts $m
```

```
a B c d
{1 20} {30 4}
```

An index further out is the error `list index out of range`, and a
variable that does not exist is `can't read "nope": no such variable`.

### lsort

```
lsort ?option ...? list
```

Returns the elements of `list` sorted. By default the elements are
compared as strings, by the codes of their characters, in increasing
order. The options:

| Option | What it does |
| --- | --- |
| `-ascii` | compares as strings, by the codes of the characters; the default |
| `-dictionary` | compares as strings, with case only breaking ties and runs of digits compared as numbers: `x2` before `x10` |
| `-integer` | compares as integers |
| `-real` | compares as numbers, integers or floats |
| `-increasing`, `-decreasing` | the order; increasing by default |
| `-nocase` | with `-ascii`, ignores case |
| `-unique` | of elements that compare equal, keeps only the last |
| `-index indexList` | compares the element at `indexList` inside each element, as `lindex` takes it |
| `-stride n` | sorts groups of `n` elements, compared by their first element, or by the one `-index` names |
| `-indices` | returns the indexes of the elements in sorted order, not the elements |

```tcl
puts [lsort {pear Apple fig apple}]
puts [lsort {5 30 100 8}]
puts [lsort -integer {5 30 100 8}]
puts [lsort -real {2.5 -1 10 0.75}]
puts [lsort -dictionary {x10 x9 X1 x2}]
puts [lsort -integer -decreasing -unique {5 30 5 8}]
puts [lsort -index 1 -integer {{hall 19} {kitchen 22} {bath 21}}]
puts [lsort -stride 2 -index 1 -integer {hall 19 kitchen 22 bath 21}]
puts [lsort -indices {c a b}]
```

```
Apple apple fig pear
100 30 5 8
5 8 30 100
-1 0.75 2.5 10
X1 x2 x9 x10
30 8 5
{hall 19} {bath 21} {kitchen 22}
hall 19 bath 21 kitchen 22
1 2 0
```

Without `-integer` or `-real`, `100` comes before `30`.

Differences from Tcl 8.6: there is no `-command`; it is the error
`lsort -command is not supported`.

Errors: `expected integer but got "x"` and
`expected floating-point number but got "x"` for an element that is not a
number of the kind asked for, `list size must be a multiple of the stride
length`, `element 1 missing from sublist "b"` for an `-index` an element
does not have.

### lsearch

```
lsearch ?option ...? list pattern
```

Returns the index of the first element of `list` that matches `pattern`,
or -1 when none does. By default `pattern` is a glob pattern, as
`string match` takes it. The options:

| Option | What it does |
| --- | --- |
| `-glob` | `pattern` is a glob pattern; the default |
| `-exact` | the element must equal `pattern` |
| `-sorted` | the list is sorted, and a binary search finds the element; compares as `-exact` does |
| `-all` | returns a list of all the indexes that match |
| `-inline` | returns the elements that match instead of their indexes |
| `-not` | the elements that do not match |
| `-start index` | starts at `index` |
| `-ascii`, `-dictionary`, `-integer`, `-real` | how `-exact` and `-sorted` compare, as for `lsort` |
| `-nocase` | ignores case |
| `-increasing`, `-decreasing` | the order of a sorted list |
| `-bisect` | with a sorted list, the index of the last element that is less than or equal to `pattern`; not with `-all` or `-not` |
| `-index indexList` | matches the element at `indexList` inside each element |
| `-subindices` | with `-index`, returns the whole path of indexes to the part that matched |

```tcl
set l {lamp fan heater lamp2}
puts [lsearch $l fan]
puts [lsearch -all $l lamp*]
puts [lsearch -exact $l lamp*]
puts [lsearch -inline $l h*]
puts [lsearch -all -inline -not $l lamp*]
puts [lsearch -start 1 $l lamp*]
puts [lsearch -nocase $l FAN]
puts [lsearch -exact -integer {5 10 15} 0x0a]
puts [lsearch -sorted -integer {1 4 9 16 25} 16]
puts [lsearch -bisect -integer {1 4 9 16 25} 12]
puts [lsearch -index 0 {{hall 19} {kitchen 22}} kitchen]
puts [lsearch -index 0 -subindices {{hall 19} {kitchen 22}} kitchen]
puts [lsearch -index 1 -inline -integer {{hall 19} {kitchen 22}} 22]
```

```
1
0 3
-1
heater
fan heater
3
1
1
3
2
1
1 0
kitchen 22
```

Differences from Tcl 8.6: there is no `-regexp`, as there are no regular
expressions; it is the error `lsearch -regexp is not supported`.

Errors: `-bisect is not compatible with -all or -not`,
`-subindices cannot be used without -index option`.

### lreverse

```
lreverse list
```

Returns the elements of `list` in reverse order.

```tcl
puts [lreverse {1 2 {3 4}}]
```

```
{3 4} 2 1
```

### lrepeat

```
lrepeat count ?element ...?
```

Returns a list of the elements repeated `count` times. A `count` of 0, or
no elements, gives the empty list; a negative one is the error
`bad count "-1": must be integer >= 0`. A `count` beyond 32 bits is
`integer overflow`, as any integer beyond them; Tcl 8.6 reads
2147483648 as a negative count.

```tcl
puts [lrepeat 3 x]
puts [lrepeat 2 a {b c}]
```

```
x x x
a {b c} a {b c}
```

### lassign

```
lassign list ?varName ...?
```

Sets the variables to the elements of `list`, one each, in order, and
returns the elements left over. A variable with no element left gets the
empty string.

```tcl
set rest [lassign {10 20 30 40} a b]
puts "$a $b / $rest"
lassign {1} x y
puts "x=$x y=<$y>"
```

```
10 20 / 30 40
x=1 y=<>
```

### concat

```
concat ?arg ...?
```

Joins its arguments into one list: each argument is trimmed of white space
at its ends, empty ones are dropped, and the rest are joined with single
spaces. Lists among the arguments become one flat list, one level deep.

```tcl
puts [concat {a b} {c d} e]
puts [concat " a b " {} " c"]
puts [concat {a {b c}} {{d}}]
```

```
a b c d e
a b c
a {b c} {d}
```

### join

```
join list ?joinString?
```

Returns the elements of `list` joined by `joinString`, a space by default.

```tcl
puts [join {192 168 1 10} .]
puts [join {{a b} c} ,]
```

```
192.168.1.10
a b,c
```

### split

```
split string ?splitChars?
```

Splits `string` at each character of `splitChars`, by default the white
space characters, and returns the parts as a list. Two separators in a row
give an empty element. With `splitChars` empty, each character of the
string is an element.

```tcl
puts [split "a,b,,c" ,]
puts [split "12:34:56" :]
puts [split "k=v;x=y" "=;"]
puts [split "abc" ""]
```

```
a b {} c
12 34 56
k v x y
a b c
```

## Strings

Strings are UTF-8, and the commands of this section count characters, not
bytes. A character above U+FFFF, such as an emoji, is one character, as in
Tcl 9, and a byte that does not begin a well-formed UTF-8 sequence counts
as one character; see [Values](#values). Case and the
character classes of `string is` cover every alphabet of Unicode.

There are no regular expressions, no `regexp` and `regsub`: `string match`,
`string map`, `split` and `scan` do the usual work.

### string

```
string subcommand ?arg ...?
```

Works on strings, one subcommand for each operation. A subcommand, and an
option of it, may be written as any beginning that names it alone, as in
Tcl: `string len` is `string length`. The subcommand is read when the
command runs, so a misspelt one, `string lenght abc`, is an error then:

```
unknown or ambiguous subcommand "lenght": must be bytelength, cat, compare, equal, first, index, is, last, length, map, match, range, repeat, replace, reverse, tolower, totitle, toupper, trim, trimleft, trimright, wordend, or wordstart
```

`string wordend` and `string wordstart` are listed, as Tcl lists them, but
not in DGX: each is the error `this string subcommand is not available`.

An index of a character is read as an index of a list is, see
[Lists](#lists).

#### string bytelength

```
string bytelength string
```

Returns the number of bytes of `string` in UTF-8. Tcl 8.6 counts the bytes
of its own internal form instead, where the character U+0000 takes 2
bytes; here it takes 1.

```tcl
puts [string bytelength "Привет"]
```

```
12
```

#### string cat

```
string cat ?string ...?
```

Returns the strings joined with nothing between them; with none, the empty
string.

```tcl
puts [string cat "ab" 12 "cd"]
```

```
ab12cd
```

#### string compare

```
string compare ?-nocase? ?-length length? string1 string2
```

Compares two strings character by character and returns -1, 0 or 1 as
`string1` comes before, equals or comes after `string2`. `-nocase` ignores
case, and `-length` compares only the first `length` characters. Numbers
are compared as text: `10` comes before `9`.

```tcl
puts [string compare apple banana]
puts [string compare abc abc]
puts [string compare -nocase ABC abc]
puts [string compare -length 2 abc abd]
puts [string compare 10 9]
```

```
-1
0
0
0
-1
```

#### string equal

```
string equal ?-nocase? ?-length length? string1 string2
```

Returns 1 when the two strings are the same, 0 otherwise. `-nocase` and
`-length` are as for `string compare`.

```tcl
puts [string equal abc ABC]
puts [string equal -nocase abc ABC]
puts [string equal -length 3 abcdef abcxyz]
```

```
0
1
1
```

#### string first

```
string first needleString haystackString ?startIndex?
```

Returns the index of the first character of the first occurrence of
`needleString` in `haystackString`, searching from `startIndex`, or -1.

```tcl
puts [string first o "Hello, World"]
puts [string first o "Hello, World" 5]
puts [string first xyz "Hello"]
```

```
4
8
-1
```

#### string index

```
string index string charIndex
```

Returns the character at `charIndex`, or the empty string for an index
outside the string.

```tcl
puts [string index "Hello" 1]
puts [string index "Hello" end]
puts [string index "Привет" 1]
```

```
e
o
р
```

#### string is

```
string is class ?-strict? ?-failindex varName? string
```

Returns 1 when `string` belongs to the class, 0 otherwise. The empty
string belongs to every class unless `-strict` is given. When the result
is 0, `-failindex` sets `varName` to the index of the first character that
does not fit. The classes:

| Class | What fits |
| --- | --- |
| `integer` | an integer whose magnitude fits in 32 bits, from -4294967295 to 4294967295, as in Tcl 8.6, in any form an integer is written in; white space around it is allowed |
| `double` | any number, an integer too large for 32 bits included |
| `boolean` | `true`, `false`, `yes`, `no`, `on`, `off` in any case, or an unambiguous beginning of one, and `0` and `1` |
| `digit` | Unicode digits |
| `alpha` | Unicode letters |
| `alnum` | letters and digits |
| `space` | white space |
| `upper` | upper case letters |
| `lower` | lower case letters |

```tcl
puts [string is integer 42]
puts [string is integer 4.2]
puts [string is integer 0x1F]
puts [string is double 1e5]
puts [string is boolean Off]
puts [string is boolean 2]
puts [string is alpha Привет]
puts [string is integer ""]
puts [string is integer -strict ""]
puts [string is alpha -failindex i abc1def]
puts $i
```

```
1
0
1
1
1
0
1
1
0
0
3
```

Differences from Tcl 8.6: these nine classes alone. The other classes of
Tcl, `ascii`, `control`, `entier`, `false`, `graph`, `list`, `print`,
`punct`, `true`, `wideinteger`, `wordchar` and `xdigit`, are the error
`bad class "ascii": must be alnum, alpha, boolean, digit, double, integer,
lower, space, or upper`. A class Tcl does not know either gets Tcl's own
message, which lists all of Tcl's classes.

#### string last

```
string last needleString haystackString ?lastIndex?
```

Returns the index of the first character of the last occurrence of
`needleString` in `haystackString` that starts at or before `lastIndex`,
or -1.

```tcl
puts [string last o "Hello, World"]
puts [string last o "Hello, World" 7]
```

```
8
4
```

#### string length

```
string length string
```

Returns the number of characters of `string`.

```tcl
puts [string length "Hello"]
puts [string length "Привет"]
```

```
5
6
```

#### string map

```
string map ?-nocase? mapping string
```

Replaces substrings of `string`. `mapping` is a list of pairs, a key and
its replacement. The string is read from the start: at each position the
first key in the list that matches there is replaced, and the reading goes
on after it, so a replacement is never replaced again. `-nocase` matches
the keys ignoring case. A list with an odd number of elements is the error
`char map list unbalanced`.

```tcl
puts [string map {World Tcl} "Hello, World"]
puts [string map {a 1 ab 2 b 3} "abba"]
puts [string map -nocase {HELLO Bye} "hello, hello"]
```

```
Hello, Tcl
1331
Bye, Bye
```

#### string match

```
string match ?-nocase? pattern string
```

Returns 1 when `string` matches the glob pattern, 0 otherwise. In the
pattern, `*` matches any run of characters, the empty one too, `?` any one
character, `[chars]` one of the characters, with ranges such as `a-z`,
and `\x` the character `x` itself. In a set a backslash is itself, and the
set ends at the first `]`. A pattern that ends in a backslash with nothing
after it matches nothing.

```tcl
puts [string match {*.tcl} main.tcl]
puts [string match {a?c} abc]
puts [string match {[a-c]*} beta]
puts [string match {\*} *]
puts [string match -nocase {HELLO*} hello]
```

```
1
1
1
1
1
```

#### string range

```
string range string first last
```

Returns the characters from `first` to `last`, both included, with the
index rules of `lrange`.

```tcl
puts [string range "Hello, World" 7 end]
puts [string range "Hello" 1 end-1]
```

```
World
ell
```

#### string repeat

```
string repeat string count
```

Returns `string` repeated `count` times; 0 or less gives the empty string.

```tcl
puts [string repeat - 10]
```

```
----------
```

#### string replace

```
string replace string first last ?newString?
```

Returns `string` with the characters from `first` to `last` removed, and
`newString` put in their place when it is given. When `first` comes after
`last`, or is past the end, the string is returned as it is.

```tcl
puts [string replace "Hello, World" 0 4 Bye]
puts [string replace "Hello" 1 3]
```

```
Bye, World
Ho
```

#### string reverse

```
string reverse string
```

Returns the characters of `string` in reverse order.

```tcl
puts [string reverse "Привет"]
```

```
тевирП
```

#### string tolower, string toupper, string totitle

```
string tolower string ?first? ?last?
string toupper string ?first? ?last?
string totitle string ?first? ?last?
```

Return `string` in lower case, in upper case, or with its first character
in title case and the rest in lower case. With `first`, and `last`, only
those characters change. Every alphabet of Unicode is covered.

```tcl
puts [string toupper "Hello world" 0 4]
puts [string totitle "hELLO wORLD"]
puts [string toupper "привет, ёжик"]
```

```
HELLO world
Hello world
ПРИВЕТ, ЁЖИК
```

#### string trim, string trimleft, string trimright

```
string trim string ?chars?
string trimleft string ?chars?
string trimright string ?chars?
```

Remove the characters of `chars`, white space by default, from both ends
of `string`, from its start, or from its end.

```tcl
puts "<[string trim "  padded  "]>"
puts "<[string trimleft "  padded  "]>"
puts [string trim "xxhixx" x]
puts [string trimright "12.500" 0]
```

```
<padded>
<padded  >
hi
12.5
```

### format

```
format formatString ?arg ...?
```

Returns a string built from `formatString`, where each conversion that
begins with `%` is replaced by the next argument, as `printf` in C does.
The conversions:

| Conversion | The argument written as |
| --- | --- |
| `%d`, `%i` | a signed integer in decimal |
| `%u` | an unsigned integer in decimal |
| `%x`, `%X` | an unsigned integer in hex, lower or upper case |
| `%o` | an unsigned integer in octal |
| `%b` | an unsigned integer in binary |
| `%c` | the character of the code point |
| `%s` | the string |
| `%f` | a float with a fixed point |
| `%e`, `%E` | a float with an exponent |
| `%g`, `%G` | `%f` or `%e`, whichever is shorter |
| `%%` | the character `%` |

Between `%` and the conversion may come, in this order:

- `n$` to take argument `n`, counted from 1, instead of the next one; a
  format uses either this form for all its conversions or for none;
- the flags `-` (align left), `+` (always a sign), a space (a space where a
  plus sign would be), `0` (pad with zeros) and `#` (`0x` before hex, `0`
  before octal);
- a width, the least number of characters, or `*` to take it from an
  argument;
- a precision, `.` and a number or `*`: the digits after the point for
  `%f` and `%e`, the significant digits for `%g`, the most characters of a
  string for `%s`;
- `h`, which keeps only the low 16 bits of an integer, or `l` or `ll`,
  which change nothing: an integer is written with the bits it has.

```tcl
puts [format "%5d|%-5s|%x" 42 ab 255]
puts [format "%s is %d years old" Anna 30]
puts [format "%.2f" 3.14159]
puts [format "%05.1f" 3.14159]
puts [format "%+d %+d" 5 -5]
puts [format "%#x %#o %X" 255 8 255]
puts [format "%08b" 5]
puts [format "%c%c" 72 105]
puts [format "%e" 12345.678]
puts [format "%*d|%-*d|" 6 42 4 7]
puts [format "%.3s" abcdef]
puts [format {%2$s %1$s} world hello]
puts [format "%5.1f%%" 99.44]
```

```
   42|ab   |ff
Anna is 30 years old
3.14
003.1
+5 -5
0xff 010 FF
00000101
Hi
1.234568e+04
    42|7   |
abc
hello world
 99.4%
```

Differences from Tcl 8.6 follow from the 32-bit numbers. A negative
integer in `%u`, `%x`, `%X`, `%o` and `%b` is written with 32 bits:
`format %x -1` is `ffffffff`, where Tcl 8.6 writes 64,
`ffffffffffffffff`. These conversions take an integer from -2147483648 to
4294967295, so `format %x 4294967295` is `ffffffff`. An
[int64_t](#integers-of-64-bits) is written with 64 bits. A float has the
precision of a C `float`: `format %.10f 0.1` is `0.1000000015`, where Tcl
8.6 gives `0.1000000000`.

Errors: `not enough arguments for all format specifiers`,
`bad field specifier "y"` for an unknown conversion, `cannot mix "%" and
"%n$" conversion specifiers`, `"%n$" argument index out of range`,
`expected integer but got "1.5"`, `expected floating-point number but got
"abc"`, `integer overflow` for an integer beyond 32 bits, and
`max size for a Tcl value exceeded` for a width or a precision written
beyond 32 bits, or a precision of a float that leaves its field no room
in 32 bits, as Tcl counts it.

### scan

```
scan string format ?varName ...?
```

Reads values from `string` by the conversions of `format`, as `sscanf` in
C does. With variables, it sets them to the values read, in order, and
returns how many were read, or -1 when the string ends before the first
conversion. Without variables, it returns the values as a list, with an
empty element for each conversion that was not read, or the empty string
when the string ends before the first conversion. A conversion with `*`
counts as one made. The string ends inside a number too, as in Tcl, when
the number has only its beginning, a sign, a point or the first letters of
`inf` or `nan`, up to the end of the string or of the width: `scan "-" %d v`
gives -1, `scan "-x" %d v` gives 0.

The conversions are those of `format` with these meanings: `%d` a decimal
integer, `%i` an integer in the form C writes it, `0x1F` or `017`, `%x`,
`%o` and `%b` an integer in hex, octal and binary, `%u` an unsigned one,
`%f`, `%e` and `%g` a float, `%s` a word up to white space, `%c` one
character, read as its code point, and `%[chars]` the longest run of the
characters in the brackets, `%[^chars]` of those not in them. `%n` gives
the number of characters read so far. `*` after `%` reads a value and
drops it; a width limits how many characters a conversion reads; `n$`
takes the place of variable `n`. White space in the format matches any
run of white space in the string.

```tcl
puts [scan "12:34:56" "%d:%d:%d" h m s]
puts "$h $m $s"
puts [scan "temp 21.5" "temp %f"]
puts [scan "0x1F" %x]
puts [scan "key=value" {%[a-z]=%s}]
puts [scan "12345" "%2d%3d"]
puts [scan "x 5" "%*s %d"]
puts [scan "7 8" {%2$d %1$d}]
puts [scan "hello" "%s%n" w n]
puts "$w $n"
puts [scan "" %d x]
```

```
3
12 34 56
21.5
31
key value
12 345
5
8 7
2
hello 5
-1
```

Differences from Tcl 8.6 follow from the 32-bit integers. `%d` and `%i`
of a number beyond 32 bits are the error `integer overflow`. `%x`, `%o`,
`%b` and `%u` read up to 32 bits without a sign and give the integer of
those bits: `scan ffffffff %x` gives -1 and `scan -12 %u` gives -12, where
Tcl 8.6 gives 4294967295 and 18446744073709551604.

Errors: `bad scan conversion character "y"`, `different numbers of
variable names and field specifiers`, `cannot mix "%" and "%n$" conversion
specifiers`.

## Bytes

Byte strings, see [Values](#byte-strings), are laid out and read back by
`binary`, field by field, as a packet of a bus or a radio is: integers of
8 to 64 bits in either byte order, floats, text and bits. A command in C
takes them in a word of the kind `bytes` and gives them back with
`dgx_tcl_return_bytes()`, see
[C API: Bytes from C](tcl-c-api-en.md#bytes-from-c).

### binary

```
binary format formatString ?arg ...?
binary scan value formatString ?varName ...?
binary encode format ?-option value ...? data
binary decode format ?-option value ...? data
```

A subcommand may be written as any beginning that names it alone, as in
Tcl: `binary f` is `binary format`. The formats of `encode` and `decode`,
`hex`, `base64` and `uuencode`, are written whole.

A format string is a run of fields, a letter and a count each, spaces
between them allowed. The count is a number, `*`, or none:

| Field | What it lays out |
| --- | --- |
| `a`, `A` | the bytes of a string: `count` bytes, cut, or padded with NULs (`a`) or spaces (`A`); `*` all of them; one with no count. `binary scan` of `A` drops the NULs and spaces at its end |
| `b`, `B` | a string of binary digits, `count` bits: the lowest bit of each byte first (`b`) or the highest (`B`) |
| `h`, `H` | a string of hex digits, `count` digits: the low half of each byte first (`h`) or the high (`H`) |
| `c` | integers of 8 bits |
| `s`, `S`, `t` | integers of 16 bits: little-endian, big-endian, and in the order of the chip, which is little-endian on every ESP32 |
| `i`, `I`, `n` | integers of 32 bits, in the same three orders |
| `w`, `W`, `m` | integers of 64 bits, in the same three orders |
| `f`, `r`, `R` | floats of 4 bytes: in the order of the chip, little-endian, big-endian |
| `d`, `q`, `Q` | doubles of 8 bytes, in the same three orders |
| `x` | `count` NUL bytes; `binary scan` skips them |
| `X` | `count` bytes back, at most to the start; `*` to the start |
| `@` | to byte `count`; `*` to the end of what is laid out, or of the data |

For a number with a count the argument is a list, of which `count`
elements are taken, all of them with `*`; with no count it is one number.
`binary scan` gives a list of `count` numbers to a field with a count and
one number to a field without. `u` after a letter of an integer reads it
without a sign: `cu` of the byte `0xff` is 255, `c` of it -1.

#### binary format

Returns the bytes the fields lay out, a byte string; bytes no field
writes are NULs. An integer may be from -2147483648 to 4294967295, of
which the low bits are written; a field of 64 bits writes one from 2^31
on as a positive integer. A float is written as a float; a double is the
float the argument reads as, made a double. A float beyond the range of
floats, an infinity too, is written as the largest float, as Tcl writes
it. Arguments left over are not read.

```tcl
set d [binary format a4SIc* DGX 258 -1 {1 2 3}]
puts [string length $d]
puts [binary encode hex $d]
```

```
13
444758000102ffffffff010203
```

Errors: `not enough arguments for all format specifiers`,
`number of elements in list does not match count`,
`bad field specifier "z"`, `expected integer but got "x"`,
`expected floating-point number but got "x"`,
`expected binary string but got "12" instead`,
`expected hexadecimal string but got "xy" instead`,
`cannot use "*" in format string with "x"`,
`missing count for "@" field specifier`.

#### binary scan

Reads the fields of `value` into the variables, one variable for each
field but `x`, `X` and `@`, and returns how many it set. A field that
needs more bytes than are left ends the scan, and it and the fields after
it set nothing. `a` and `A` give byte strings, `b`, `B`, `h` and `H`
strings of digits, the others numbers.

```tcl
puts [binary scan $d a3xSIcu* name n m rest]
puts "$name $n $m $rest"
puts [binary scan $d @6c3 x]
puts $x
```

```
4
DGX 258 -1 1 2 3
1
-1 -1 -1
```

An integer is that of DGX, from -2147483648 to 2147483647: a field that
holds one beyond them is the error `integer overflow`, `iu` of the bytes
`ff ff ff ff` too, where Tcl gives 4294967295. A float is given as it is;
a double is given as a float, the nearest to it, and one beyond the
floats is infinite.

Errors: `not enough arguments for all format specifiers`,
`bad field specifier "z"`, `missing count for "@" field specifier`.

#### binary encode

```
binary encode hex data
binary encode base64 ?-maxlen length? ?-wrapchar text? data
binary encode uuencode ?-maxlen length? ?-wrapchar text? data
```

Returns the bytes of `data` as text: two hex digits for each byte, base64,
or the lines of uuencode, each with its length first. `-maxlen` breaks
base64 into lines of that many characters, none at 0, the default;
uuencode is in lines of 61 characters, and `-maxlen` from 5 to 85 sets
them, taken down to one more than a multiple of 4. `-wrapchar` is what
ends a line, a newline by default; for uuencode it is `\t`, `\v`, `\f`
and `\r`, then a newline.

```tcl
puts [binary encode base64 "DGX on a chip"]
puts [binary encode base64 -maxlen 8 "DGX on a chip"]
puts [binary encode hex \r\n]
```

```
REdYIG9uIGEgY2hpcA==
REdYIG9u
IGEgY2hp
cA==
0d0a
```

Errors: `line length out of range`,
`invalid wrapchar; will defeat decoding`,
`bad option "-x": must be -maxlen or -wrapchar`.

#### binary decode

```
binary decode hex ?-strict? data
binary decode base64 ?-strict? data
binary decode uuencode ?-strict? data
```

Returns the bytes the text stands for, a byte string. hex and uuencode
skip white space, which `-strict` makes an error, and any other character
that is not theirs is an error; base64 skips every character that is not
its own, and `-strict` makes each an error. A last hex digit with no pair
is dropped. base64 may leave out the `=` at its end, and a single
character left at its end is dropped, an error with `-strict`.

```tcl
puts [binary decode base64 REdYIG9uIGEgY2hpcA==]
puts [binary encode hex [binary decode hex "0d 0a"]]
```

```
DGX on a chip
0d0a
```

Errors: `invalid hexadecimal digit "z" at position 2`,
`invalid base64 character "*" at position 0`,
`invalid uuencode character "a" at position 4`, `short uuencode data`,
`bad option "-x": must be -strict`.

## Dictionaries

A dictionary is a list of keys and values: `red 4 green 16`. Each key is
there once, and the keys keep the order in which they were first set; a
text with a key twice reads as the last value of the key. The structures
of [Structures](#structures) are dictionaries too, for every command that
reads one.

DGX has no arrays, `a(key)` with any keys and the command `array`. A
dictionary does their work and is a value that can be passed to a
procedure and returned, which an array is not; a structure takes the place
of an array with fixed elements.

### dict

```
dict subcommand ?arg ...?
```

Reads and changes dictionaries. A subcommand may be written as any
beginning that names it alone. The subcommands that take `dictVarName`
change the dictionary held in that variable, create the variable when
there is none, and return the new dictionary; those that take
`dictionary` take the value.

`dict for` is compiled into the bytecode, as a loop is. The other
subcommands run as calls, so a misspelt subcommand, and a wrong number of
its words, is an error when the command runs. A text that is not a
dictionary, a list with an odd number of elements, is the error
`missing value to go with key`.

`dict filter`, `dict info`, `dict map`, `dict update` and `dict with` are
not in DGX. Written as they are, each stops the build:
`dict with is not supported`. `dict with` and `dict update` would make
variables named after keys that are known only when the script runs,
while the compiler gives every local variable its place at build time.

#### dict append

```
dict append dictVarName key ?string ...?
```

Appends the strings to the value of `key`, as `append` appends to a
variable; a key that is not there starts from the empty string.

```tcl
dict append msg greeting "Hello"
dict append msg greeting ", " World
puts $msg
```

```
greeting {Hello, World}
```

#### dict create

```
dict create ?key value ...?
```

Returns a new dictionary of the keys and values. A key given twice keeps
its last value. An odd number of words is the error
`wrong # args: should be "dict create ?key value ...?"`.

```tcl
puts [dict create red 4 green 16 blue 17]
puts [dict create a 1 b 2 a 3]
```

```
red 4 green 16 blue 17
a 3 b 2
```

#### dict exists

```
dict exists dictionary key ?key ...?
```

Returns 1 when the dictionary has the key, 0 otherwise. Several keys go
down into nested dictionaries; a level that is missing, or is not a
dictionary, gives 0.

```tcl
set cfg {wifi {ssid home pass secret} mqtt {host 10.0.0.2}}
puts [dict exists $cfg wifi ssid]
puts [dict exists $cfg nope ssid]
```

```
1
0
```

#### dict for

```
dict for {keyVarName valueVarName} dictionary body
```

Runs `body` for each pair of the dictionary, in its order, with the key in
`keyVarName` and the value in `valueVarName`. `break` and `continue` work
as in any loop. The loop goes over the dictionary as it was when the loop
started, so the body may change the variable that holds it. The result is
the empty string. Names other than two are a build error,
`must have exactly two variable names`.

```tcl
set d {a 1 b 2 c 3}
dict for {k v} $d {
    dict set d $k [expr {$v * 10}]
    if {$k eq "b"} break
}
puts $d
```

```
a 10 b 20 c 3
```

#### dict get

```
dict get dictionary ?key ...?
```

Returns the value of the key. Several keys go down into nested
dictionaries. Without a key it returns the dictionary. A key that is not
there is the error `key "http" not known in dictionary`.

```tcl
set cfg {wifi {ssid home pass secret} mqtt {host 10.0.0.2}}
puts [dict get $cfg wifi ssid]
puts [dict get $cfg mqtt]
```

```
home
host 10.0.0.2
```

#### dict incr

```
dict incr dictVarName key ?increment?
```

Adds `increment`, 1 by default, to the integer value of `key`; a key that
is not there starts from 0. The value and the sum are integers of 32
bits, as for `incr`, and a sum beyond them is the error
`integer overflow`.

```tcl
foreach word {a b a c a b} {
    dict incr counts $word
}
puts $counts
```

```
a 3 b 2 c 1
```

#### dict keys

```
dict keys dictionary ?globPattern?
```

Returns the keys, in order; with a pattern, only those that match it, as
`string match` matches.

```tcl
set led {red 4 green 16 blue 17}
puts [dict keys $led]
puts [dict keys $led g*]
```

```
red green blue
green
```

#### dict lappend

```
dict lappend dictVarName key ?value ...?
```

Appends the values to the list that is the value of `key`, as `lappend`
does.

```tcl
dict lappend log errors "no sensor"
dict lappend log errors timeout
puts $log
```

```
errors {{no sensor} timeout}
```

#### dict merge

```
dict merge ?dictionary ...?
```

Returns one dictionary with the keys of all; a key in several takes its
value from the last.

```tcl
puts [dict merge {a 1 b 2} {b 3 c 4} {d 5}]
```

```
a 1 b 3 c 4 d 5
```

#### dict remove

```
dict remove dictionary ?key ...?
```

Returns the dictionary without the keys given; a key that is not there is
no error.

```tcl
puts [dict remove {red 4 green 16 blue 17} red blue nosuch]
```

```
green 16
```

#### dict replace

```
dict replace dictionary ?key value ...?
```

Returns the dictionary with the keys set to the values given: a key that
is there keeps its place, a new one goes at the end.

```tcl
puts [dict replace {red 4 green 16} red 5 white 21]
```

```
red 5 green 16 white 21
```

#### dict set

```
dict set dictVarName key ?key ...? value
```

Sets the value of the key. Several keys go down into nested dictionaries,
and a level that is not there is made.

```tcl
dict set cfg wifi ssid home
dict set cfg wifi pass secret
dict set cfg mqtt port 1883
puts $cfg
```

```
wifi {ssid home pass secret} mqtt {port 1883}
```

#### dict size

```
dict size dictionary
```

Returns the number of keys.

```tcl
puts [dict size {red 4 green 16 blue 17}]
```

```
3
```

#### dict unset

```
dict unset dictVarName key ?key ...?
```

Removes the key; several keys go down into nested dictionaries. A key that
is not there is no error.

```tcl
set cfg {wifi {ssid home pass secret}}
dict unset cfg wifi pass
puts $cfg
```

```
wifi {ssid home}
```

#### dict values

```
dict values dictionary ?globPattern?
```

Returns the values, in the order of their keys; with a pattern, only those
that match it.

```tcl
puts [dict values {red 4 green 16 blue 17}]
puts [dict values {red 4 green 16 blue 17} 1*]
```

```
4 16 17
16 17
```

## Structures

### struct

```
struct name fields
```

Declares a structure: a value with named fields. `struct` is a command of
DGX; Tcl has none. `fields` is a list, and each field in it is a name, or
a name and a default value. `name` becomes a command that makes a value
of the structure:

```
name ?value ...?
```

It takes the values of the fields in order. A field not given gets its
default, the empty string unless the declaration names another. More
values than fields is the error
`too many values for struct "point": it has 2 fields, x and y`, which
names each field: `struct s {a 0}` declares two fields, `a` and `0`, and
`struct s {{a 0}}` one, `a`, with the default 0.

A field of a structure held in a variable is read and written as an
element of an array is in Tcl: `$p(x)`, `set p(x) 10`.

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

struct item {name {tags {}}}
set it [item lamp]
lappend it(tags) kitchen
append it(name) 2
puts $it
```

```
3
x 3 y 0
x 4 y 10
4 0
10
name lamp2 tags kitchen
```

- A structure is a value: a procedure takes one and returns one, a list
  holds them. `set q $p` copies it; nothing is copied until one of the two
  changes.
- Its text is a dictionary, `x 4 y 10`, so `dict get` and `dict for` read
  it. A command that changes the value as a dictionary or a list,
  `dict set p y 1` or `lappend p 5`, makes it the dictionary or the list
  Tcl would make of its text, and `$p(x)` is then Tcl's error
  `can't read "p(x)": variable isn't array`. `set p(y) 1` changes the
  field and keeps the structure.
- A field is a variable name, and the commands that take a name take it:
  `incr p(x)`, `append p(name) …`, `lappend p(items) …`, and a word of the
  kind `var` of a command written in C.
- A field the structure does not have is an error,
  `can't read "p(z)": no such field in struct` and
  `can't set "p(z)": no such field in struct`. Fields are not removed:
  `unset p(x)` is the error
  `can't unset "p(x)": struct fields can't be unset`. `info exists p(x)` is
  1 for a field and 0 for any other name.
- A struct declared again describes the values made after it; those made
  before keep their fields.
- A C program can give the scripts a structure of its own, which they see
  as a variable of this kind. A misspelt field of such a structure is
  found at build time, a misspelt field of a structure of the script when
  the line runs. See [C API: Structures in C](tcl-c-api-en.md#structures-in-c).

Build errors: `struct "point" has no fields`,
`duplicate field "x" in struct "point"`,
`too many fields in struct "big" (more than 255)`, and
`name of "struct" must have no substitution` for a name that is not
written as it is. A structure and a procedure cannot share a name, in the
files of a module or in a library:
`"f" is a procedure and cannot be redefined as a struct` and
`"f" is a struct and cannot be redefined as a procedure`. A name that
begins with `&` or a dot cannot name a structure, see
[Differences from Tcl 8.6](#differences-from-tcl-86).

### Paths

The name in the parentheses may be a path, its steps separated by dots,
each going into the value the one before found. It is read and written in
place, however deep it lies:

```tcl
struct flap {start {rush 0}}
struct card {{x 0} {text ""} {flaps {}}}
set cards [list [card 10] [card 90]]
set i 1
set cards($i.text) 58
incr cards($i.x) 5
lappend cards($i.flaps) [flap 100] [flap 200]
set cards($i.flaps.end.rush) 1
puts $cards($i.flaps.end)
puts $cards($i)

set colors {red green}
set colors(2) blue
puts "$colors(0) $colors(end) $colors($i+1)"
```

```
start 200 rush 1
x 95 text 58 flaps {{start 100 rush 0} {start 200 rush 1}}
red blue blue
```

| The value | A step into it |
| --- | --- |
| a structure | the name of a field |
| a [vector](#the-elements-of-a-vector) | the index of an element, the last step |
| any other | the index of an element of a list, as `lindex` takes one: `0`, `end`, `end-1`, `$i+1`, with no space in it |

- The first step may be an index too: `$colors(0)`, `set colors(2) blue`.
- `set` at the place after the last element appends one, as `lset` does.
  Any other index out of the list is the error `list index out of range`.
  In an expression `??` gives a value for it: `$colors($i) ?? "none"`,
  `$cards($i.x) ?? 0`. Before `??` a path may have at most eight steps and
  one sum, as in `$i+1`, and no name with a dot in it.
- Every command that takes the name of a variable takes a path: `incr`,
  `append`, `lappend`, `lset`, `lassign`, `foreach`, `info exists`,
  [`upvar`](#upvar), and a word of the kind `var` of a command written in C.
  `unset` of a field or an element is an error; `lreplace` takes an element out.
- Copies stay as they were: after `set old $cards` a write to `cards` leaves
  `old` alone.
- A dictionary is read as a list of its keys and values. An element by its
  key is what [`dict get`](#dict) and `dict set` are for.
- A step that is neither is the error
  `can't read "c(1.x)": a step is no field of a structure and no index of a list`.
  When it is the first step, the error is that of Tcl, `variable isn't array`.

A name that begins with a dot is one name, dots and all, as the path of a
widget is: `$state(.main.ok)`, or `$state($w)` with the path in `w`. The
name of a field with a dot elsewhere is written after two dots: `$s(..a.b)`
is the field `a.b`. The same holds after a step: `$cards(1..main.ok)`,
`$cards(1...a.b)`. Such a name is always the last step.

## Constants and enums

### const

```
const name value
```

Declares a constant at the top level of a file. The compiler puts its
value in place of `$name` wherever the file reads it: at the top level and
in every procedure of the file, those defined before the line too, with no
`global`. Nothing of a constant is left when the code runs: it takes no
memory of the interpreter, and a pause has nothing of it to keep. The
result of `const` is the empty string.

```tcl
proc early {} {return $TICK_MS}
const TICK_MS 12
const tick [expr {1000.0 / $TICK_MS}]
const gravity [expr {3 * $tick * $tick}]
const KEY_LEFT 1
const strike {61 100 61 61 61 40 100 220 0 48 32 48}
const unit ms
const label "<$TICK_MS $unit>"
const DEBUG 0

proc fall {vy} {
    expr {$vy + $gravity}            ;# 20833.334 is added, as a literal would be
}
proc hit {s} {
    lindex $strike $s                ;# a list constant of the module
}
proc left {key} {
    expr {($key & $KEY_LEFT) != 0}   ;# & with the integer 1
}
puts [early]
puts [fall 0]
puts [hit 2]
puts [left 3]
puts $label
if {$DEBUG} {puts debug}
puts [info exists tick]
set n tick
puts [info exists $n]
```

```
12
20833.334
61
1
<12 ms>
1
0
```

- The value is written as it is, with the constants declared before it in
  place of their names, `const b $a`, `const c "<$b>"`, or as `$(...)` or
  `[expr {...}]` of numbers, those constants, the operators on numbers and
  `?:`. The compiler computes it as the interpreter would when the code
  runs: integers of 32 bits, floats of 32 bits, `&&`, `||` and `?:`
  reading an operand only when it decides the result. An error of the
  operation is a build error, `const "BIG": integer overflow`,
  `const "a": divide by zero`. So is anything else:
  `const "a": math function "sin" does not fold: a constant folds only
  numbers, constants, the operators on numbers and ?:`, and
  `const "a": the value of a constant is written as it is, or as
  [expr {...}] of numbers and constants` for a command or a variable.
- In a word, `$name` is the value as text, in `a$name` and `"$name ms"`
  too. In an expression an integer or a float constant reads as the
  literal of its value would: `$k == $KEY_LEFT` compares with the integer
  1, and `if {$DEBUG} {...}` after `const DEBUG 0` takes its branch when
  the file is compiled. `$::name` names the constant as well.
- A constant is never written. Writing it is a build error:
  `set`, `incr`, `append`, `lappend` or `unset` of it, a loop variable of
  `foreach`, `lmap` or `dict for` or a variable of `catch` or `try` with
  its name, give `can't set "tick": variable is a constant` (`can't unset`
  for `unset`); a parameter of its name,
  `formal parameter "tick" is a constant`; `global` of it,
  `"tick" is a constant and cannot be global`; `upvar` with its name,
  `"tick" is a constant and cannot be made a link by upvar` as the local
  name and `"tick" is a constant and cannot be a variable upvar links to`
  as the other one; and its name given to `scan`, `lassign`, `lset`, the
  commands of `dict` that write, `info default` or `string is -failindex`,
  `"tick" is a constant, which a command that finds a variable by its name
  when it runs cannot take`.
- A constant has no elements, `"tick" is a constant and has no elements`
  for `$tick(x)`, and `info exists tick` is 1. It is no variable when the
  code runs: a name built then does not find it,
  `set n tick; info exists $n` is 0.
- A name is declared once in a file,
  `const: "tick" is declared twice in the file`, and not as a line `const`
  of the description files. The name of a member of an enum there may be
  declared, see [enum](#enum). A class whose methods see the constant declares
  no variable of its name, `variable: "STEP" is a constant`. Another file
  of the module may have a constant of the same name and another value:
  the file of the prince and that of the guard may each say
  `const tick ...`.
- `const` is allowed only at the top level of a file, with its name
  written as it is. In a procedure, in a body or in brackets it is the build error
  `const stands only at the top level of a file`, and with a name from a
  substitution `const: the name of a constant is written as it is, with no
  substitution`.
- Text compiled on the chip is a file of its own: a constant it declares
  is seen in it alone, and a line of the console is such a text, whose
  constants the next line does not see. The constants of the description
  files are not known there. See
  [Evaluating text](#evaluating-text).

Tcl 9 has a command `const` too, which makes a variable of its own scope
read-only; Tcl 8.6 has none. In DGX `const` is a built-in command.

#### Constants in description files

A description file, `.tcmd`, declares constants with the same line, and
every file of a module compiled with it sees them as its own:

```tcl
const TICK_MS 12
const HZ [expr {1000.0 / $TICK_MS}]
const KEYS_CAREFUL 5
```

A description file that holds only such lines, and the members of enums
described under [enum](#enum), goes to one module through `CONSTANTS` in
`dgx_tcl_need()`. It is read after the descriptions of the command sets:

```cmake
dgx_tcl_need(guard.tcl prince.tcl CONSTANTS level1.tcmd)
```

The C side of the program often needs the same numbers: the bits of the
keys a script reads, the length of a step. So each constant is also a
macro in the header made from its file, named by the prefix of the file
and the name of the constant in capitals, with the value the scripts see.
From a `CONSTANTS` file the build makes that header alone,
`build/dgx_tcl/constants/level1_tcl.h`, for the component that declares
the need; `dgx_tclc -H` makes it by hand, with `-c` naming the
descriptions of the sets to read before it:

```c
/* level1_tcl.h, made from level1.tcmd */
#define TCL_LEVEL1_TICK_MS 12
#define TCL_LEVEL1_HZ 83.3333359f
#define TCL_LEVEL1_KEYS_CAREFUL 5
```

An integer is written by its value, as the scripts read it: `0x10` as 16
and `010` as 10. A float has its `f`; a string, a list too, is a C string
literal.

### enum

```
enum name ?member ...?
```

Gives the names of the numbers of an enum at the top level of a script
file. Tcl has no such command.

An enum gives names to the numbers a command written in C takes. The C
function gets an `int32_t`, and a script writes the name of a member,
which the compiler turns into its number. The description file of the
command declares the enum, and the members come from one of three places:

- The description of the command set itself:
  `enum color {RED 1} {GREEN 2} {BLUE 4}`. `dgx_tclc -H` makes a C enum of
  it, `TCL_X_COLOR_RED = 1` for the prefix `tcl_x_`. These members are
  names for the words of this enum only, so two sets may each have a
  member `OFF`.
- The description files of the module: the set declares `enum image`, and
  a `CONSTANTS` file gives the members,
  `enum image {KID_415 415} {DAGGERS_1 900} {none -1}`: numbers a tool of
  the program chose, not places in a list. One line gives all the members
  of an enum, thousands of them when a tool writes it; the names take no
  room in the module.
- Each script file: the set declares `enum game file`, and a file says at
  its top level `enum game dead still calm {distance 10} sword`. The
  members are numbered from 0, or on from a number written with a member;
  another file gives members of its own.

The command `enum` is the third place. A set `anim.tcmd` and a file of
scripts:

```tcl
prefix tcl_anim_
enum image
enum game file
command frame {img image} {ms int}
command sense {what game}
```

```tcl
enum game dead still calm {distance 10} sword
proc think {} {
    frame KID_415 83
    frame [expr {$DAGGERS_1 + 2}] 1000
    if {[sense distance] < 40} { frame none 100 }
}
```

Here `dead` is 0, `calm` 2, `distance` 10 and `sword` 11. `dgx_tclsh` has
no commands written in C, so such a file is checked by the compiler, with
the description files before it:
`dgx_tclc -c anim.tcmd -c level1.tcmd think.tcl`.

- A name written as it is becomes its number when the file is compiled,
  as any number written there would. A name that is no member is a build
  error, which lists the members when they are few:
  `bad image "KID_99": must be KID_415, DAGGERS_1, or none`.
- An integer written as it is, or a word from a substitution of a variable
  or a command, is an integer, any one, a member's or not. A text that is
  no integer when the command runs is the error
  `expected integer but got "HIGH"`. A constant acts as its value
  written there would: after `const H HIGH`, `$H` is the member `HIGH`.
- A word of an enum that may be left out has an integer as its default,
  `{img image 415}`, since the members are known only to the module.
- A member that the description files of a module give is also a constant
  of the descriptions, `$KID_415`, and a macro in the header of its file,
  named after the enum, `TCL_LEVEL1_IMAGE_KID_415`. The members a set
  gives itself and those a file gives are names for the words of the enum
  only, not variables.
- Members of two enums may have one name, and so may a member and a line
  `const`: a picture and a mask of a hero, `enum image {HERO 4}` and
  `enum mask {HERO 9}`. A word of an enum looks only among its own
  members, so `frame HERO 80` takes the picture. `$HERO` is a constant
  only while the name has one value; with two it stops the build where it
  is read:
  `"HERO" is a member of image (4) and a member of mask (9): write the number, or the name as a word of its kind`.
  The macros of the header differ by the name of the enum,
  `TCL_LEVEL1_IMAGE_HERO` and `TCL_LEVEL1_MASK_HERO`.
- A file may give the name of a member of the module's descriptions to a
  constant of its own, to a variable of a class, `variable`, or to a
  parameter of a procedure or a method. `$name` is then what the file
  declares, and a word of the enum is still the member: with a member
  `HERO` and `const HERO 33`, `$HERO` is 33 and `frame HERO 80` takes the
  picture. The constant holds in its file and in the methods of classes
  below a class of that file, the variable in the methods of its class,
  the parameter in its procedure. Where a variable or a parameter has the
  name, `$::HERO` reads the member. A variable that nothing declares cannot
  have the name of a member: `set HERO 5` is the error
  `can't set "HERO": variable is a constant`.
- `dgx_tclc -p` writes the members each file gives, a line each, see
  [C API: Tools on the computer](tcl-c-api-en.md#tools-on-the-computer).
- A member's name written in a callback becomes its number at build
  time, as in a call: the callback `{frame KID_415}`, whose `ms` is the
  value of the event, is kept as `frame 415`.
  Text compiled on the chip knows no names of members: there a name in a
  call or in a callback is the error `expected integer but got "KID_415"`
  when the call runs.

The errors of `enum` itself, all at build time:

| Error | Cause |
| --- | --- |
| `enum stands only at the top level of a file` | `enum` in a procedure or a body |
| `enum: the members of enum "color" are those of the descriptions` | members given to an enum whose members the description of the set or the module gives |
| `enum: no enum "nosuch" is described whose members a file gives: enum nosuch file` | an enum no description declares with `file` |
| `enum game: the member "a" is given twice` | a member twice |
| `enum game: the number "x" of member "b" is no integer of 32 bits` | a number that is not an integer |
| `the members of enum "game" are those the file gives at its top level, and it gives none: enum name member ...` | a member's name written for a word of an enum of files, in a file that gives no members |
| `"enum" is a core command and cannot be redefined` | a procedure named `enum` |

## Classes and objects

DGX has the classes and objects of TclOO, the object system of Tcl 8.6,
without some of its parts. Classes are made when the module is compiled:
a class is defined at the top level of a file, and nothing of the
definition runs when the module starts. The compiler knows every class of
the module, its methods and its variables, so a call of a method the class
does not have, written as it is, stops the build, as do the other errors
listed in [Errors found at build time](#errors-found-at-build-time).

A class is of one of two kinds, the same for the class, its base and every
class below them:

- **A class of objects.** A script makes its objects with `new` or
  `create`, and each object keeps the variables its class declares, any
  values of Tcl. Most of this section is about such classes.
- **A class of owners.** The objects are those the program gives: the
  owners of the light contexts and of the calls from C that run the
  methods. The variables of the class are fields of the owner, a structure
  in C. See [Classes of owners](#classes-of-owners).

A class is of objects when a call `name new` or `name create`, of it or of
a class of its family, is written as it is anywhere in the code the module
is built from: a script, a procedure, a method, or a body or an expression
the build compiles, in braces or in quotes, `eval "counter new"` and the
script of `after` among them, or a command in brackets in any word. A word
in braces that is data, `set help {counter new}`, holds no call. A class
whose objects are made only through a name the script builds, `$k new`,
needs such a call somewhere, even one that never runs; without it,
`$k new` is the error
`plain is a class whose objects are the owners the program gives, which no
script makes`.

```tcl
oo::class create counter {
    variable n log
    constructor {{start 0}} {set n $start; set log {}}
    destructor {puts "counted $n"}
    method inc {{by 1}} {incr n $by; my Note inc; return $n}
    method Note {what} {lappend log $what}
    method log {} {return $log}
}

set c [counter new]
puts $c
puts [$c inc]
puts [$c inc 5]
puts [$c log]
counter create total 100
puts [total inc]
$c destroy
```

```
counter#1
1
6
inc inc
101
counted 6
```

[Tcl basics: Classes and objects](tcl-basics-en.md#16-classes-and-objects)
introduces them step by step.

### oo::class

```
oo::class create className ?definition?
```

Defines a class. `definition` is a script of the words of a definition:
[superclass](#superclass), [variable](#variable),
[constructor](#constructor), [destructor](#destructor),
[method](#method), [export](#export) and [unexport](#unexport). Only
`create` is taken:
`oo::class new is not taken: a class of a module has a name, oo::class
create name`.

- `oo::class create` must be at the top level of a file, written as it
  is.
  In a procedure, in a body or in brackets it is the build error
  `oo::class stands only at the top level of a file`.
- A class is defined in a file compiled whole: a module, the text given to
  `dgx_tcl_compile()`, a file `dgx_tclsh` runs. A line of the console or
  of `dgx_tclsh` goes once it has run, and a class it made would go with
  it: `oo::class create` and `oo::define` there are the error
  `oo::class is not taken in a line: a class is defined in a file, which is
  compiled whole`. Other text compiled while the scripts run is compiled
  alone and goes too: the text of `eval` and `uplevel`, a script of
  `after` made at run time that is no list, a word of the kind `script` of
  a command written in C made so, a body of a command named at run time.
  There, at its top level or inside, they are the error
  `oo::class is not taken in text compiled while the scripts run: a class
  is defined in a file, which is compiled whole`.
- The class is made when the module is compiled. `oo::class create` does
  nothing when the module starts, and a class cannot be made or changed
  while the scripts run.
- A class and its base lie in one module, in any of its files and in any
  order: a class may name as its base a class defined further down. TclOO
  needs the base to exist when `superclass` names it.
- A second class of the same name, or a class named as a command, is the
  error `can't create object "kid": command already exists with that name`.
- The class is a command, which takes `new` and `create`; see
  [new](#new) and [create](#create). A class is no object: it has no
  `destroy`, and another word is the error
  `unknown method "make": must be create or new`, where TclOO lists
  `destroy` too.
- A class whose objects a script makes is found by its name when the
  script runs, `set k counter; $k new`, in the module loaded last that has
  a class of that name.

### oo::define

```
oo::define className definition
oo::define className word ?arg ...?
```

Adds to the definition of a class that an `oo::class create` above it in
the module makes. The first form takes a script of definition words, the
second one word with its arguments:

```tcl
oo::class create heater {
    variable on
    method state {} {return [expr {$on ? "on" : "off"}]}
}
oo::define heater constructor {} {set on 0}
oo::define heater method toggle {} {set on [expr {!$on}]; my state}
set h [heater new]
puts [$h toggle]
puts [$h toggle]
```

```
on
off
```

`oo::define` must be at the top level of a file, as `oo::class` must. A
class no `oo::class create` above makes is the error
`kid does not refer to an object`.

### superclass

```
superclass className
```

In a definition, makes `className` the base of the class. The class
takes the methods of its base, and may define some of them again; it has
the variables of its base and its own. A class has one base, named once.

Errors at build time: `superclass: "kid" is no class of the module`,
`superclass: class "kid" would be a base of itself` for a cycle,
`superclass: a class has one base: superclass name` for two names, and
`superclass: the base of class "d" is named once` for a second
`superclass`.

The base may also be a class written in C, see
[A class written in C as a base](#a-class-written-in-c-as-a-base).

### variable

```
variable name ?name ...?
```

In a definition, declares the variables of the class. A method sees those
its class declares, as in TclOO, and not those of its base unless it
declares them too; a name the class does not declare is a local variable
of the method. A class below has the variables of its base under the same
names, and its own after them.

In a class of objects each object keeps its own variables, any values of
Tcl, which every command reads and writes: `lappend`, `dict set`,
`unset`, `info exists`, `upvar` from a procedure the method calls:

```tcl
proc bump {name} {
    upvar 1 $name v
    incr v 10
}
oo::class create buffer {
    variable items count
    constructor {} {set items {}; set count 0}
    method put {x} {
        lappend items $x
        bump count
        return [llength $items]
    }
    method state {} {return "$items / $count"}
}
oo::class create ring {
    superclass buffer
    variable items size
    constructor {n} {next; set size $n}
    method put {x} {
        next $x
        if {[llength $items] > $size} {set items [lrange $items 1 end]}
        return $items
    }
}
set r [ring new 2]
$r put a
$r put b
puts [$r put c]
puts [$r state]
```

```
b c
b c / 30
```

In a class of owners the variables are integers in the owner; see
[Classes of owners](#classes-of-owners). A parameter of a method named as
a variable of its class is the build error
`formal parameter "hp" is a variable of the class`, and a variable named
as a constant the methods see is `variable: "STEP" is a constant`.

### constructor

```
constructor argList body
```

In a definition, gives the body that `new` and `create` run with their
arguments after the object is made. `argList` is as for `proc`. A
constructor of a class below runs that of its base only by `next`, as in
TclOO. A class with no constructor of its own takes that of its nearest
base; when no class has one, `new` and `create` take no arguments, and
`wrong # args: should be "plain new"` is the error for some, where TclOO
lets them go. An empty body, `constructor {x} {}`, defines no constructor,
as in TclOO, which deletes one so: the class takes that of its base, and
`new` and `create` take the arguments of that one.

When the constructor ends with an error, the object is gone, its name is
free, and the error is that of `new` or `create`. The destructor does not
run then, where TclOO runs it. `my destroy` in the constructor destroys
the object, and `new` or `create` then ends with the error
`object deleted in constructor`, as in TclOO. A constructor that ends
with `break`, `continue` or any other code than ok and error, by
`return -code` or `return -level`, fails the same way, its value the
message of the error, as in TclOO: a loop around `new` does not end
quietly.

A constructor is a body as a method is and may pause where a script may.
`tailcall` is not allowed in it: written as it is, it is the build error
`tailcall stands in no constructor and no destructor`, and called by a
name the script makes, an error when it runs.

### destructor

```
destructor body
```

In a definition, gives the body that `destroy` runs before the object
goes. A class with no destructor of its own takes that of its nearest
base. A destructor runs that of its base only by `next`. What it may do is
as for the constructor; `tailcall` is allowed in neither. An empty body,
`destructor {}`, defines no destructor, as in TclOO: the class takes that
of its base.

### method

```
method name argList body
```

In a definition, defines a method: a procedure of the module that runs
for an object of the class, with the variables of the class. A name in
its body is that of a command, as in TclOO, and the method calls the
other methods of the object by [my](#my).

A method whose name begins with a lower case letter can be called from
outside, by the name of the object; any other only by `my`. `export` and
`unexport` change that. `destroy` is a method every object has, and no
class defines it:
`method: destroy is the method every object a script makes has, which no
class defines`.

### export

```
export name ?name ...?
```

In a definition, lets the named methods be called from outside, by the
name of the object, whatever their names begin with.

### unexport

```
unexport name ?name ...?
```

In a definition, keeps the named methods from being called from outside;
`my` still calls them. Both `export` and `unexport` take a method of a
base too, as in TclOO: the last word of the nearest class that says
anything about a name decides.

```tcl
oo::class create device {
    variable name
    constructor {n} {set name $n}
    method describe {} {return "$name: [my State]"}
    method State {} {return idle}
    method reset {} {return "$name reset"}
}
oo::class create heater {
    superclass device
    method State {} {return heating}
    unexport reset
}
oo::define heater export State
oo::define heater method off {} {return "[my reset], off"}
set h [heater new boiler]
puts [$h describe]
puts [$h State]
puts [$h off]
puts [catch {$h reset} msg]
puts $msg
```

```
boiler: heating
heating
boiler reset, off
1
unknown method "reset": must be State, describe, destroy or off
```

`describe` of `device` calls `State` of `heater`: `my` calls the method of
the class of the object.

A program enters only an exported method, by `dgx_tcl_light_enter()` and
`dgx_tcl_method_call()`; `my` and a word of the kind `method` of a command
written in C reach any.

### new

```
className new ?arg ...?
```

Makes an object of the class, runs the constructor with the arguments and
returns the name of the object: the class, `#` and a number, `counter#1`.
`create` cannot give such a name. A number whose name a command or a
procedure already has is passed over. In TclOO the name is like
`::oo::Obj12`.

The object is a command by its name, and its methods are the subcommands:

```
objectName methodName ?arg ...?
```

A name from a value, `$c inc`, finds the object and the method by their
names when the call runs, as TclOO does: the whole name of the method, not
a beginning of it. A method the class does not have or does not export is
the error `unknown method "put": must be destroy, inc or log`, and wrong
arguments are `wrong # args: should be "total inc ?by?"`, named by the
object and the method.

### create

```
className create objectName ?arg ...?
```

Makes an object named `objectName`, as `new` does. TclOO names it
`::total`; here it is `total`, as written. The name is letters, digits and
`_`, and is not the name of a command, a procedure, a class or another
object:

```
can't create object "set": command already exists with that name
can't create object "a.b": an object is named by letters, digits and _
wrong # args: should be "counter create objectName ?arg ...?"
```

A name written as it is, `total inc`, that a `create` of the module writes
as it is, is a command of the whole module, wherever the `create` lies, as
the paths of instances are. Its methods are checked when the module is
built: a method its class does not have or does not export is a build
error, `unknown method "bogus": must be destroy or inc`, and so is one
name made an object of two classes,
`"total" is made a meter here, and a counter at main.tcl:4`. A procedure
cannot take the name of an object,
`"total" is an object and cannot be redefined as a procedure`, and
`rename` does not take an object.

### destroy

```
objectName destroy
```

Runs the destructor of the class of the object, its own or its nearest
base's, then the object goes, however the destructor ends: `destroy`
gives what the destructor gives, and an error of the destructor is the
error of `destroy`. A call of the name after that is the error
`invalid command name "total"`.

`destroy` of an object whose destructor runs, from that destructor or
from another one it leads to, gives the empty string and destroys the
object once: from then on the object is no command, and `my` and `next`
in its destructor are errors, but its variables stay until the destructor
ends, as in TclOO. So two objects that destroy each other in their
destructors both run their destructors to the end.

After `my destroy` a method goes on to its end, but `my` and `next` there
are errors, as in TclOO: `invalid command name "my"`, and
`no next method implementation`, or that of a constructor or a
destructor.

An object lives until it is destroyed, as in TclOO: a variable that holds
its name does not hold the object. Its variables go with it, also when a
method of it is still running after `my destroy`: in that method their
names are then those of local variables, which go when the method ends.
TclOO keeps them until the method ends.

```tcl
oo::class create gone {
    variable v
    constructor {} {set v 1}
    method m {} {my destroy; return [info exists v]}
}
puts [[gone new] m]
```

```
0
```

When the interpreter ends, it releases every object left, the last made
first, as it does with references. No destructor runs then, since no
script can, and an object of a class written in C is freed by the
function of its type. The program takes a name back with
`dgx_tcl_ref_remove()`, which destroys the object the same way.

### my

```
my methodName ?arg ...?
```

In a method, calls a method of the same object, exported or not: the one
the class of the object has for the name. A method of a base therefore
runs the method a class below defines again when the object is of that
class. `my destroy` destroys the object. `tailcall my methodName ?arg
...?` ends the method and calls the other in its place.

The compiler knows all the classes of the module. Where every class whose
object may run the code takes the name to the same method, `my` calls it
by its number, as a procedure is called; otherwise it goes through a table
of the class of the object, 2 bytes a place, with places only for the
names the classes of a family take to different methods.

`my` is checked at build time: `my stands only in a method of a class`
outside a method, `my: "jump" is no method of its class` for a method the
class and its bases do not have, `my: the name of the method is written as
it is` for a name from a substitution. `tailcall my` must be where the
method ends, `tailcall my stands where the method ends: not inside catch
or try, nor in a body a command runs`, and takes the words of the method
one by one, `tailcall my: the words of the method are written one by one,
with no {*}`.

### next

```
next ?arg ...?
```

In a method, calls the method of the same name of the nearest class above
the class that defines the running method, with the same object and the
arguments given, and returns its result, as in TclOO. In a constructor it
calls the constructor of the nearest class above that has one, and in a
destructor the destructor.

```tcl
oo::class create a {
    variable v
    constructor {x} {set v $x}
    destructor {puts "a destructor"}
    method m {y} {return "a.m $v $y"}
}
oo::class create b {
    superclass a
    variable w
    constructor {x z} {next $x; set w $z}
    destructor {puts "b destructor"; next}
    method m {y} {return "b.m $w ([next $y])"}
}
set o [b new 1 2]
puts [$o m 3]
$o destroy
```

```
b.m 2 (a.m 1 3)
b destructor
a destructor
```

A class has one base and no mixin, so what `next` calls is known when the
module is built. A method that no class above defines is TclOO's error,
found at build time here: `no next method implementation`, and likewise
`no next constructor implementation` and
`no next destructor implementation`. `info level 0` in the method `next`
called gives `next` and its words, and words the method above does not
take are the error `wrong # args: should be "next x"`, as in TclOO.
The method `next` calls runs at the level of the method that called
`next`, as in TclOO: `info level` gives the same number in both, and
`upvar 1` and `uplevel 1` in it reach the caller of the object, not the
method below. So a method of a base that takes a script or the name of a
variable of its caller still works when a class below overrides it and
calls `next`.
`tailcall next` is the build error TclOO gives when it runs,
`next may only be called from inside a method`.

### self

```
self ?subcommand?
```

In a method, a constructor or a destructor, gives information about the
call. Without a word, and with `object`, it gives the name of the object
as `new` or `create` gave it, so `[self] inc` calls a method of the object
by its name, and a script for later can hold it:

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
puts [$t start 100]
```

```
timer#1 fires in 100 ms
kettle fired
```

The other words, as in TclOO:

| Word | What `self` gives |
| --- | --- |
| `class` | the class that defines the running method, constructor or destructor, with `::` before it: `::b` |
| `method` | the name of the method, or `<constructor>` or `<destructor>` |
| `next` | what `next` would call there, a list of the class and the method, `::a m`, `::b <constructor>`, or the empty string when it calls nothing |

All but the object are known when the module is built and go into it as
constants. The other words of TclOO, `call`, `caller`, `filter`, `namespace`
and `target`, tell of filters, chains of calls and namespaces, which a
module does not have; they are build errors, as is a word from a
substitution:

```
self caller is not taken: a class of a module has no filters, no namespaces and no chains of calls to tell of; self takes object, class, method and next
bad subcommand "clas": must be call, caller, class, filter, method, namespace, next, object, or target
wrong # args: should be "self subcommand"
self: its word is written as it is
```

`tailcall self` is the build error `next may only be called from inside a
method`.

### Where my, next and self work

`my`, `next` and `self` work in the methods, the constructor and the
destructor of a class, and in the bodies these run, such as that of a
loop. They do not work:

- in a script of `uplevel` there, where TclOO runs them as those of the
  method: `next stands in a method of a class whose objects a script
  makes, not in a script of uplevel there`, and the same for `my` and
  `self`;
- in the script of `after` written in a method, or in a script or a
  callback a command written in C runs later: these run at the global
  level, as in TclOO, where `my` is no command, and `after 10 {my fire}`
  in a method is the build error `my stands only in a method of a class`;
- in a class of owners: `next` and `self` there are build errors.

In text the compiler on the chip compiles while a method runs, the text of
`eval $script`, of `if $cond $body` and of the other commands that take a
script or an expression from a substitution (see
[Evaluating text](#evaluating-text)), `my`, `next` and
`self` are those of the running method, found when they run: what the
method is and what `next` calls there come from the tables of its class,
as when the module is built, and their errors are the same, as TclOO gives
them then. So is a list `eval` runs as one command, `eval [list next $x]`.
A procedure such a text defines runs in no method, where they are no
commands, and neither are they at the global level: there they are the
error `invalid command name "next"`. A firmware without the compiler on
the chip has none of this, and there `eval [list next $x]` is the error
`invalid command name "next"`.

### Classes of owners

A class no script makes objects of is a class of owners. Its objects are
the owners the program gives: a game runs each actor's steps in a light
context, and the record of the actor is the owner. The class gives the
steps, its methods, and the state they read and write, its variables,
which lie in the owner. A guard runs, falls and climbs as the kid does,
and only rests otherwise:

```tcl
const STEP 83

oo::class create kid {
    variable mod hp x y vy
    constructor {} {set hp 3}
    method run {} {frame 1 $STEP; tailcall my rest}
    method rest {} {frame 0 $STEP; tailcall my run}
    method spike_tick {} {
        frame 0 $STEP
        if {$mod == 255} {tailcall my spike_tick}
        incr mod
        if {$mod != 9} {tailcall my spike_tick}
        set mod 0
        tailcall my spike_tick
    }
    method fall {} {expr {$y + $vy}}
}

oo::class create guard {
    superclass kid
    variable hp shield
    constructor {} {set hp 5; set shield 2}
    method rest {} {incr shield; frame 5 $STEP; tailcall my run}
}
```

A guard that runs `run` of the kid goes on in its own `rest`: `my` calls
the method of the class of the object. The description file of the
program's command set names the owner, how many integers it holds for the
variables, and the fields the methods may read:

```tcl
prefix act_
include actor.h
owner actor_t params 8 set
field x y vx vy now image
command frame {img int} {ms int}
```

How the program describes the owner, finds a class and enters a method is
in [C API: Classes and objects from C](tcl-c-api-en.md#classes-and-objects-from-c).
What the scripts see:

- The variables a class declares are fields of the owner, seen by the
  methods of the class alone, as in TclOO. A name of a line `field` is
  read-only and is the integer or float the program gives for it. Any
  other is an `int32_t` of the owner, a parameter. A class below has the
  variables of its base under the same numbers, a name it declares again
  is the same variable, and its new names come after them: `hp` of the
  guard is parameter 1, as of the kid, and `shield` is parameter 2, after
  `mod` and `hp` of the kid.
- In a method, `$hp`, `set hp 0`, `incr hp`, `$hp` in an expression and
  `info exists hp`, which is always 1, read and write the `int32_t` where
  it lies in the owner, with no search: a variable of the class is not a
  local variable and takes no cell of a light context. `$::hp` is the
  global variable.
- A value written to a variable is an integer of 32 bits, as for a linked
  `int32_t`, or the error `can't set "hp": expected integer but got "1.5"`,
  which leaves the variable as it was. The program may refuse a value:
  `can't set "hp": the owner refuses the value`.
- `constructor {} {body}` gives the variables their first values. Its body
  holds only `set name value`, the value an integer written as it is, a
  constant, or `$(...)` or `[expr {...}]` of numbers and constants, which the compiler
  folds. The constructor leaves no code: the values are for the tool that packs the
  modules of a game and gives a new owner its first values, and
  `dgx_tclc -p` writes them out. A class below begins with the values of
  its base. At run time a variable holds what the program put there.
- The constants and enums of the file of a base are seen by the methods
  of the classes below it, and its enum is theirs; a file of such a method
  that gives them again does not build.
- A call from C given no owner reaches no variable and no field:
  `can't read "hp": no owner runs the code`.
- A class, its variables and its methods are known when the module is
  compiled. A name built while the script runs, `set $n 1`, a text of
  `eval` or `uplevel` from a substitution, a command that finds a variable
  by its name when it runs, finds a variable of the procedure, never one
  of the class. So these stop the build: a parameter of a method named as
  a variable of the class, `global` or `upvar` of such a name at any
  level, `unset`, `append` and `lappend` of it, its name given to
  `lassign`, `scan`, `lset`, the commands of `dict` that write,
  `info default` or `string is -failindex`, and a word of the kind `var`
  given such a name.
- `next`, `self`, a destructor, and a constructor with arguments belong to
  classes of objects alone, and are build errors here.
- A field of the owner cannot be a variable of a class of objects:
  `variable: "x" is a field of the owner, and the scripts make the objects
  of class "kid"`.

### A class written in C as a base

A library may give a class written in C whose objects a script makes, a
client of a message broker, say. A class of the module may name it as its
base, `superclass mqtt_client`, and add methods of its own, which C calls
when something arrives:

```tcl
oo::class create sensor_link {
    superclass mqtt_client
    variable count
    constructor {args} {set count 0; next {*}$args}
    method on_message {topic payload} {incr count; puts "$topic: $payload"}
    method publish {topic text} {next $topic "[self]: $text"}
}
set c [sensor_link new -host broker.local]
$c connect
$c subscribe sensors/#
```

The methods of the class in C are methods of the object, called by its
name, by `my` and by `next`, and a method of the module of the same name
takes the place of the one in C. The rules and the errors are in
[C API: Classes in C](tcl-c-api-en.md#classes-in-c).

## The gpio commands

The `gpio` set reads and drives the pins of the chip. It works on a chip
only: a build on the computer has none, and `dgx_tclsh` does not know
`gpio`. A firmware gets the set when its scripts call one of its commands,
and holds nothing of it otherwise; how a program adds it is in
[C API: The gpio, dgx, romfs and vector sets](tcl-c-api-en.md#the-gpio-dgx-romfs-and-vector-sets).

The commands are checked against their descriptions when the script is
compiled, so a misspelt subcommand, a wrong number of words, a bad edge
or an option the command does not have stops the build:

```
main/blink.tcl:9: unknown or ambiguous subcommand "sett": must be get, mode, on, set, or wait
main/blink.tcl:9: wrong # args: should be "gpio set pin level"
main/blink.tcl:12: bad edge "up": must be rising, falling, or any
main/blink.tcl:14: bad option "-time": must be -timeout
```

A pin is its GPIO number. A pin the chip does not have is the error
`no such pin 20`.

`gpio wait` and `gpio on` take the edges of a pin from its interrupt,
which needs two things of the program:

- the service of GPIO interrupts, which the program installs, as it is a
  choice for the whole chip: `gpio_install_isr_service(0)`. Without it
  both commands are the error `pin 0 has no interrupt: the program has not
  called gpio_install_isr_service()`;
- a queue of events in the configuration of the interpreter. Without one
  they are the error `pin 0 has no interrupt: the configuration of the
  interpreter has no queue of events`.

The interrupt of a pin is on for the edges the scripts wait for or
handle, falling edges alone, rising edges alone or both, and off when
none is left. The event of an edge carries the level after it: 0 at a
falling edge, 1 at a rising one, and for `any` the level read from the
pin. The pins serve one interpreter, the last that added the set; for any
other, `gpio wait` and `gpio on` are the error
`the pins serve another interpreter`.

### gpio mode

```
gpio mode pin mode
```

Sets the mode of the pin: `input`, `output`, `pullup` (an input pulled
up) or `opendrain`. `output` and `opendrain` keep the input of the pin
on, so `gpio get` reads the level of the line. A pin that can only be an
input, as GPIO 34 to 39 of an ESP32, is the error
`pin 34 cannot be an output`.

### gpio set

```
gpio set pin level
```

Sets the level of an output: 0 or 1, or a boolean word such as `on`.
`gpio set` before `gpio mode pin output` sets the level the pin starts at,
so an LED lit by a low level stays dark when the pin becomes an output:

```tcl
set led 4
gpio set $led 1          ;# high first
gpio mode $led output
gpio set $led 0          ;# the LED lights
```

### gpio get

```
gpio get pin
```

Returns the level of the pin, 0 or 1. An output reads back its own level.

### gpio wait

```
gpio wait pin edge ?-timeout ms?
```

Pauses the script until the edge, `rising`, `falling` or `any`, and
returns the level after it. With `-timeout`, it returns the empty string
when `ms` milliseconds pass with no edge. Only the script that waits
pauses; the task of the program and the other scripts go on.

```tcl
gpio mode 0 pullup
set level [gpio wait 0 falling -timeout 5000]
if {$level eq ""} {
    puts "no press in 5 s"
} else {
    puts "pressed"
}
```

### gpio on

```
gpio on pin edge command
```

Runs `command` at each edge, `rising`, `falling` or `any`, that no script
waits for, with the level after the edge appended as its last word. The
command runs as a script of its own, at the global level, and may pause
as any script may.

A pin has a handler for each edge: `gpio on 0 falling` and
`gpio on 0 rising` are two handlers, and `gpio on 0 any` is a third,
which every edge runs as well. A handler given again replaces the one the
edge had, and the empty command, `gpio on 0 falling {}`, removes it. A
script that waits for the edge with `gpio wait` takes it, and the handler
of that edge does not run.

A button bounces, and one press gives a burst of edges. Its handler
pauses until the contacts settle and reads the pin then, while the edges
of the burst wait as one:

```tcl
gpio mode 0 pullup
proc pressed {level} {
    after 20
    if {[gpio get 0]} return  ;# up again: a bounce of the release, or noise
    puts "pressed"
}
gpio on 0 falling pressed
```

The command is checked when the script is compiled, as a callback is: an
unknown command is a build error, `invalid command name "nosuch"`.
[tcl_hello](../examples/tcl_hello) runs such a handler on the CYD.

## The dgx commands

The `dgx` set draws on screens: a display the program lends, or a screen
in memory a script makes. A firmware gets the set when its scripts call
one of its commands, and keeps only the commands they call, so it holds
only the functions of DGX those call: a script that draws lines brings in
no fonts, no JPEG decoder and no curves. How a program adds the set and
lends its screens and fonts is in
[C API: The gpio, dgx, romfs and vector sets](tcl-c-api-en.md#the-gpio-dgx-romfs-and-vector-sets).

The first word after `dgx` is either what to draw on a screen,
`dgx circle &screen ...`, or the kind of thing the command works with,
followed by what to do with it:

| Group | Commands |
| --- | --- |
| `dgx pixel` | [`set`](#dgx-pixel-set), [`get`](#dgx-pixel-get) |
| `dgx text` | [`draw`](#dgx-text-draw), [`size`](#dgx-text-size) |
| `dgx image` | [`draw`](#dgx-image-draw), [`size`](#dgx-image-size), [`lut`](#dgx-image-lut), [`count`](#dgx-image-count), [`delay`](#dgx-image-delay), [`frame`](#dgx-image-frame) |
| `dgx chart` | [`new`](#dgx-chart-new), [`series`](#dgx-chart-series), [`hide`](#dgx-chart-hide), [`values`](#dgx-chart-values), [`draw`](#dgx-chart-draw), [`push`](#dgx-chart-push), [`redraw`](#dgx-chart-redraw), [`axis`](#dgx-chart-axis), [`axissize`](#dgx-chart-axissize), [`scale`](#dgx-chart-scale), [`place`](#dgx-chart-place), [`at`](#dgx-chart-at), [`pie`](#dgx-chart-pie) |
| `dgx vscreen` | [`new`](#dgx-vscreen-new), [`copy`](#dgx-vscreen-copy), [`pixels`](#dgx-vscreen-pixels), [`update`](#dgx-vscreen-update), [`destroy`](#dgx-vscreen-destroy) |
| `dgx lut` | [`new`](#dgx-lut-new), [`fill`](#dgx-lut-fill), [`get`](#dgx-lut-get), [`set`](#dgx-lut-set), [`mix`](#dgx-lut-mix), [`destroy`](#dgx-lut-destroy) |
| `dgx jpeg` | [`size`, `draw`](#dgx-jpeg) |
| `dgx qr` | [`draw`, `new`, `size`, `module`](#dgx-qr) |
| `dgx overlay` | [`new`, `move`, `opacity`, `dirty`, `destroy`](#dgx-overlay) |
| `dgx writing` | [`draw`, `size`, `new`, `step`](#dgx-writing) |
| `dgx stroke` | [`new`, `step`, `length`](#dgx-stroke) |
| `dgx glow` | [`new`, `show`, `clear`](#dgx-glow) |
| `dgx morph` | [`new`, `picture`, `draw`, `size`](#dgx-morph) |
| `dgx display` | [`backlight`, `brightness`, `contrast`, `on`, `off`, `turn`, `refresh`, `busy`](#dgx-display) |

The words the commands take:

- **A screen** is a reference, see [Values](#values):
  the same kind for a display and for a screen in memory, and every
  command that draws takes either. The program lends a display, or any
  screen of its own, under a name such as `&screen`; a program with two
  displays lends two names. The interpreter never lets such a screen go,
  and a script cannot destroy it.
- **A font** is a reference too: one of the fonts the program asks for in
  its CMakeLists with `dgx_font_need()` and lends under a name, such as
  `&title`. There is no table of all the fonts of DGX by name, and a font
  the program does not lend is not in the firmware. A script may also take a
  font from a pack of files, by [romfs font](#romfs-font). `dgx text draw`
  takes the font named `&font` unless `-font` names another.
- **A picture** is a reference too: a file of pictures, which the program
  makes from PNG, SVG or GIF files with `dgx_image_need()`, opens with
  `dgx_image_file_open()` and lends under a name, such as `&icon`, or one a
  script takes from a pack of files, by [romfs picture](#romfs-picture). A
  file holds one picture, a set of them, such as the icons of the weather,
  or the frames of an animation with their delays.
- **A chart** is a reference too: one a script makes by `dgx chart new`, its
  record and values in the drawing memory the program gives by
  `dgx_tcl_draw_memory()`, or the program's own `dgx_chart_t`, lent under a
  name such as `&weather`. A chart is drawn on the screen a command names,
  and its colors become colors of that screen.
- **A color** is an integer `0xRRGGBB`, which becomes a color of the
  screen it is drawn on: RGB565 on a display of 16 bits, a brightness on
  a screen of 1, 4 or 8 bits. Any other integer is the error
  `bad color 16777216: must be 0xRRGGBB, from 0 to 0xffffff`.
- Coordinates and sizes are integers, in pixels, from the top left corner
  of the screen, but for the shapes whose edges may lie between pixels:
  `rect -fill`, `ellipse -fill`, `ring`, `wedge`, `polygon` and
  `polyline`. Their words are numbers that may have a fraction, placed to
  a sixteenth of a pixel, so a needle or a ball moves by less than a pixel
  a frame. An integer there means what it means elsewhere: `x` is the
  middle of pixel `x`.
- **A list of points** is a flat list of numbers, `{x0 y0 x1 y1 ...}`.
- **Paint** is a set of options of `line`, `rect`, `circle`, `ellipse`,
  `ring`, `wedge`, `polygon` and `polyline`:

  | Option | What it does |
  | --- | --- |
  | `-soft` | soft edges: a pixel on the edge of the shape is mixed with what lies under it by the share of it the shape covers |
  | `-opacity n` | translucent paint, from 0, nothing, to 255, opaque |
  | `-paper color` | soft edges and translucent paint are mixed with this color instead of with what lies on the screen |
  | `-linear {x0 y0 x1 y1 color}` | a gradient along the line from `x0 y0`, in the color of the shape, to `x1 y1`, in `color` |
  | `-radial {x0 y0 x1 y1 color}` | a gradient out from `x0 y0`, in the color of the shape, to the circle through `x1 y1`, in `color` |
  | `-dither` | the colors of the gradient dithered on a screen of 16 bits, so that a slow one shows no bands; nothing without a gradient. See [Dithering](api-en.md#dithering) |

  A shape with paint is drawn by the shapes of DGX, see
  [Shapes between pixels](api-en.md#shapes-between-pixels); one without
  paint by the call of whole pixels, as before. Paint is mixed on a
  screen whose pixels can be read: a screen in memory, a DSI display, a
  display drawn in memory first. A display behind a bus, as the ILI9341
  of the CYD, cannot be read: there a pixel of a soft edge is drawn whole
  from half on, unless `-paper` gives the color under it.

The commands are checked against their descriptions when the script is
compiled: `dgx line &screen 0 0 1 1 red` stops the build with
`expected integer but got "red"`, `dgx circle &screen 0 0 10 0xff -fil`
with `bad option "-fil": must be -fill, -soft, -opacity, -paper, -linear, -radial, or -dither`.
An option is a word written as it is, so a misspelt one stops the build.

The options are read when the command runs, so a firmware keeps the code
of every way a command it calls can draw. `dgx line` keeps the strokes of
a pen and the shapes of DGX for `-width` and paint, about 19 KB of flash
on an ESP32, even when no script gives them, and `dgx quad` about 12 KB
for its options.

A ball that flies across the screen, each frame drawn in a piece of memory
that covers its old place and its new one, and put on the display whole:

```tcl
set paper 0x0a1430
dgx fill &screen $paper
dgx text draw &screen 10 30 "Hello" -font &title -color 0xffc828 -bg $paper
lassign [dgx size &screen] width height
set piece [dgx vscreen new 40 40]
for {set x 0} {$x <= $width - 40} {incr x 2} {
    after next 40
    dgx fill $piece $paper
    dgx circle $piece 20 20 15 0xff7828 -fill
    dgx vscreen copy $piece &screen $x 100
}
```

[tcl_draw](../examples/tcl_draw) draws with the set on the CYD.

### dgx fill

```
dgx fill screen color
```

Fills the whole screen with the color, by `dgx_fill_rectangle()`.

### dgx pixel set

```
dgx pixel set screen x y color
```

Sets one pixel, by `dgx_set_pixel()`.

### dgx pixel get

```
dgx pixel get screen x y
```

Returns the color of a pixel as `0xRRGGBB`, as the screen keeps it: on a
screen of 16 bits, `0x123456` reads back as `0x103452`. It reads a screen
that keeps its pixels: a screen in memory, a DSI display, a display drawn
into memory first. A display behind a bus, as the ILI9341 of the CYD, is
the error
`the screen does not give its pixels back: a display behind a bus keeps them in the panel`,
and a pixel outside the screen is
`pixel 64,0 is off the screen of 64x48`. The command needs
`DGX_ENABLE_VSCREEN`.

### dgx line

```
dgx line screen x0 y0 x1 y1 color ?-width w? ?-round? ?paint?
dgx line screen x0 y0 x1 y1 color -dash mask -bits n -bg color
```

`paint` stands for any of `-soft`, `-opacity n`, `-paper color` and one
gradient, `-linear {x0 y0 x1 y1 color}` or `-radial {x0 y0 x1 y1 color}`,
with `-dither` or without:
see "Paint" in [The dgx commands](#the-dgx-commands).

Draws a line from `x0 y0` to `x1 y1`: one pixel wide by
`dgx_draw_line()`, or as wide as `-width` says, from 1 to 1436, by
`dgx_draw_thick_segment()`, its ends cut straight across unless `-round`
puts a disc on each. With [paint](#the-dgx-commands) the line is drawn by
`dgx_draw_polyline_with()`, always with round ends, and its points must
lie within 2047 pixels.

`-dash` draws a dashed line by `dgx_draw_line_mask()`. The pattern is
`mask`, the lowest `-bits` bits of it, from 1 to 32: a bit is a pixel, the
lowest one the first, 1 in the color of the line and 0 in that of `-bg`, and
the pattern repeats to the end of the line. The gaps are drawn too, so what
lies under them is lost. A dashed line is one pixel wide, with no paint. The
three options go together.

The command returns the mask turned by the pixels drawn: given to the next
line it goes on with the pattern where this one stopped. The mask is an
integer of 32 bits, so with `-bits 32` it may come back negative; `-dash`
takes it as it is.

```tcl
set dash 0b001111
foreach {x0 y0 x1 y1} {20 40 120 40  121 40 121 90  120 90 20 90} {
    set dash [dgx line &screen $x0 $y0 $x1 $y1 0x6080a0 -dash $dash -bits 6 -bg 0x0a1430]
}
```

```
bad width 0: must be from 1 to 1436
a dashed line takes -dash, -bits and -bg together
a dashed line is one pixel wide, without -round and paint
bad length 33 of the pattern: must be from 1 to 32 bits
```

### dgx rect

```
dgx rect screen x y width height color ?-fill? ?-radius r? ?paint?
```

`paint` stands for any of `-soft`, `-opacity n`, `-paper color` and one
gradient, `-linear {x0 y0 x1 y1 color}` or `-radial {x0 y0 x1 y1 color}`,
with `-dither` or without:
see "Paint" in [The dgx commands](#the-dgx-commands).

Draws the outline of a rectangle with its top left corner at `x y`, by
`dgx_draw_rectangle()`, or with `-fill` the rectangle filled, by
`dgx_fill_rectangle()`. `-radius` rounds the corners, by
`dgx_draw_round_rectangle()` and `dgx_fill_round_rectangle()`.

Here a whole `x` is the left edge of pixel `x`, as for
`dgx_fill_rectangle()`. A filled rectangle with paint, or with a fraction
in any of its words, is drawn by `dgx_fill_round_rectangle_with()`, its
edges between pixels. An outline is of whole pixels: a fraction is
rounded, and paint is the error
`paint is for the inside of a rectangle: add -fill`.

### dgx circle

```
dgx circle screen x y radius color ?-fill? ?paint?
```

`paint` stands for any of `-soft`, `-opacity n`, `-paper color` and one
gradient, `-linear {x0 y0 x1 y1 color}` or `-radial {x0 y0 x1 y1 color}`,
with `-dither` or without:
see "Paint" in [The dgx commands](#the-dgx-commands).

Draws the outline of a circle with its center at `x y`, by
`dgx_draw_circle()`, or with `-fill` the circle filled, by
`dgx_fill_circle()`. The radius is from 0 to 32767:
`bad radius -1: must be from 0 to 32767`.

With paint, the filled circle is drawn by `dgx_fill_ellipse_with()`, and
the outline is a ring a pixel wide over the pixels `radius` away, by
`dgx_fill_ring_with()`. A disc of a shape and that of `dgx_fill_circle()`
may differ by a few pixels of the edge.

### dgx ellipse

```
dgx ellipse screen x y rx ry color ?-fill? ?paint?
```

`paint` stands for any of `-soft`, `-opacity n`, `-paper color` and one
gradient, `-linear {x0 y0 x1 y1 color}` or `-radial {x0 y0 x1 y1 color}`,
with `-dither` or without:
see "Paint" in [The dgx commands](#the-dgx-commands).

Draws the outline of an ellipse with its center at `x y` and its axes
along the rows and the columns, by `dgx_draw_ellipse()`, or with `-fill`
the ellipse filled, by `dgx_fill_ellipse()`. A filled ellipse with paint,
or with a fraction in any of its words, is drawn by
`dgx_fill_ellipse_with()`. An outline is of whole pixels, and paint is the
error `paint is for the inside of an ellipse: add -fill`.

### dgx arc

```
dgx arc screen x y rx ry from to color ?-width w?
```

Draws the part of the outline of an ellipse between two angles, by
`dgx_draw_arc()`, as wide as `-width` says, with round ends. The angles
are in degrees, counter-clockwise from the ray that goes right, 90 up. A
soft arc of a circle is `dgx ring` with `-from`, `-to`, `-round` and
`-soft`.

### dgx sector

```
dgx sector screen x y rx ry from to color
```

Fills the part of an ellipse between two rays, by `dgx_fill_sector()`;
the angles are those of `dgx arc`.

### dgx ring

```
dgx ring screen x y inner outer color ?-from a? ?-to b? ?-round? ?paint?
```

`paint` stands for any of `-soft`, `-opacity n`, `-paper color` and one
gradient, `-linear {x0 y0 x1 y1 color}` or `-radial {x0 y0 x1 y1 color}`,
with `-dither` or without:
see "Paint" in [The dgx commands](#the-dgx-commands).

Fills the pixels from `inner` to `outer` away from the middle of pixel
`x y`, by `dgx_fill_ring_with()`. A ring of 0 and `r` is the disc of
`dgx ellipse x y r r -fill` with paint. `-from` and `-to` leave the part
between two rays, the angles of `dgx arc`, the whole ring by default;
`-round` closes its ends with half a disc as wide as the ring. The arc of
a gauge of 270 degrees, gray, and over it the part a value from 0 to 100
takes:

```tcl
dgx ring &screen 120 120 70 80 0x303030 -from 225 -to -45 -round -soft
dgx ring &screen 120 120 70 80 0x40c0ff -from 225 -to [expr {225 - 2.7 * $value}] -round -soft
```

```
bad radii 5.0 4.0: from 0 to 32767, the inner one not past the outer one
```

### dgx wedge

```
dgx wedge screen x0 y0 x1 y1 width0 width1 color ?-round? ?paint?
```

`paint` stands for any of `-soft`, `-opacity n`, `-paper color` and one
gradient, `-linear {x0 y0 x1 y1 color}` or `-radial {x0 y0 x1 y1 color}`,
with `-dither` or without:
see "Paint" in [The dgx commands](#the-dgx-commands).

Draws a straight line whose width changes evenly from `width0` at
`x0 y0` to `width1` at `x1 y1`, by `dgx_draw_wedge_with()`: the needle
of a dial. Its ends are cut straight across, or with `-round` are discs
as wide as the line there. The needle of the gauge above, moving by less
than a pixel at a time:

```tcl
set a [expr {(225 - 2.7 * $value) * 3.14159265 / 180}]
dgx wedge &screen 120 120 [expr {120 + 60 * cos($a)}] [expr {120 - 60 * sin($a)}] 6 1.5 0xff4040 -round -soft
```

### dgx triangle

```
dgx triangle screen x0 y0 x1 y1 x2 y2 color ?-fill?
```

Draws the outline of a triangle, by `dgx_draw_triangle()`, or with
`-fill` the triangle filled, by `dgx_fill_triangle()`.

### dgx polygon

```
dgx polygon screen points color ?-fill? ?paint?
```

`paint` stands for any of `-soft`, `-opacity n`, `-paper color` and one
gradient, `-linear {x0 y0 x1 y1 color}` or `-radial {x0 y0 x1 y1 color}`,
with `-dither` or without:
see "Paint" in [The dgx commands](#the-dgx-commands).

Draws the outline of a polygon of three corners or more, its last corner
joined to its first, one pixel wide, by `dgx_draw_polyline()`, or with
paint by `dgx_draw_polyline_with()`. With `-fill` the polygon is filled
by `dgx_fill_polygon_with()`: convex or not, its sides crossing or not.
A polygon filled or with paint lies within 2047 pixels.

```
bad points: a list of pairs x y, not of 5 numbers
bad points: must be at least 3, not 2
bad point 3000.0 0.0: a shape with paint or an edge between pixels must lie within 2047 pixels
```

### dgx polyline

```
dgx polyline screen points color ?-width w? ?-closed? ?-round? ?-smooth? ?-monotone? ?paint?
```

`paint` stands for any of `-soft`, `-opacity n`, `-paper color` and one
gradient, `-linear {x0 y0 x1 y1 color}` or `-radial {x0 y0 x1 y1 color}`,
with `-dither` or without:
see "Paint" in [The dgx commands](#the-dgx-commands).

Draws a line through the points, by `dgx_draw_polyline()`: straight from
one to the next, as wide as `-width` says, 1 by default, with round
joints. Its ends are cut straight across unless `-round` puts a disc on
each; `-closed` joins the last point to the first.

With a fraction in a point or in the width, with `-smooth` or
`-monotone`, or with paint, the line is drawn by
`dgx_draw_polyline_with()`: from a width of a sixteenth of a pixel,
always with round ends, within 2047 pixels. `-smooth` draws a curve
through the points; `-monotone` draws one for the values of a chart,
whose `x` grows from point to point, and which shows no peak the values
do not have. A chart of a list of values:

```tcl
set points {}
set x 10
foreach v $values {
    lappend points $x [expr {200 - $v}]
    incr x 20
}
dgx polyline &screen $points 0x40c0ff -width 2.5 -monotone -soft
```

```
a curve is -smooth or -monotone, not both
a curve of -monotone goes right and cannot be -closed
the x of the points of a curve of -monotone must grow
```

### dgx bezier

```
dgx bezier screen points color ?-width w? ?-pieces n? ?-soft?
```

Draws a Bezier curve of three points, by `dgx_draw_bezier3()`, or of
four, by `dgx_draw_bezier4()`, as wide as `-width` says, with round ends.
The curve is drawn as `-pieces` straight pieces, from 0 to 1000; 0, the
default, takes as many as keep it within half a pixel of the curve. `-soft` gives the line a soft edge, on a
screen in memory of 8 bits. [`dgx stroke`](#dgx-stroke) draws the same
curve part by part.

### dgx text draw

```
dgx text draw screen x y text ?-font font? ?-color color? ?-bg color? ?-paper color? ?-mono? ?-hard? ?-scale n? ?-field width? ?-align left|center|right?
```

Draws `text` from the start of its base line at `x y`, by
`dgx_font_draw()`, in the font named `&font` unless `-font` names
another, white unless `-color` says otherwise. Returns how far the text
goes along the line, in pixels.

`-bg` fills the cell of the text with the color and draws the characters
over it, as `DGX_FONT_FILL` does: a number drawn again in its place, a
counter, leaves nothing of the one before. A font of 2 or 4 bits a pixel
has soft edges, which a display behind a bus gives only with `-bg` or
`-paper`: its pixels cannot be read back, so without them the edges have
no color to be mixed with, and the text is drawn with hard edges.

`-paper` gives the color under the text without filling its cell, as
`DGX_FONT_BG` does: the soft edges are mixed with it, and what lies
around the letters stays as it is. This is soft text over a background of
one color on a display behind a bus. `-bg` and `-paper` together are the
error
`-bg fills the cell of the text and -paper is only mixed into its edges: give one of them`.
`-mono` draws a font of 2 or 4 bits as one of one bit, `-hard` draws
every pixel a letter touches in the full color, to take soft text off
again without a halo.

`-scale` draws every pixel of the font as a square of `n` by `n`, from 1
to 255. `-field` sets the text in a field as wide as it says, in pixels,
by `-align`: the whole field takes the color of `-bg` where the letters
are not, so a counter or a clock drawn again in its place leaves nothing
of what was there, however long it was. The command then returns the
width of the field.

A word of a font that is not one is the error
`expected reference to font but "&screen" refers to screen`.

### dgx text size

```
dgx text size text ?-font font? ?-scale n?
```

Returns the size of the text as `dgx text draw` draws it, by
`dgx_font_bounds()`, as a list: how far it goes along its line, the top
of its highest letter from the base line, negative above it, and the
height from there to the bottom of its lowest letter. A text in the
middle of a screen of 320x240:

```tcl
lassign [dgx text size $s -font &title] width top height
dgx text draw &screen [expr {(320 - $width) / 2}] [expr {(240 - $height) / 2 - $top}] $s -font &title
```

### dgx size

```
dgx size screen
```

Returns the width and the height of a screen in pixels as a list, of a
display as of a screen in memory. The size of a picture is
[`dgx image size`](#dgx-image-size), that of a text
[`dgx text size`](#dgx-text-size).

### dgx scroll

```
dgx scroll screen x y width height dx dy ?-fill color?
```

Moves the picture in a rectangle of the screen by `dx` to the right and
`dy` down, negative the other way, by `dgx_scroll()`, and fills the strip
it leaves with the color of `-fill`; without it, by
`dgx_scroll_no_fill()`, the strip is left for the script to draw. A
screen that can be read moves any picture. A display behind a bus moves
only what its panel moves itself, as an ILI9341 does along the long side
of its panel; any other move is the error
`the screen can neither be read nor move this picture itself`.

### dgx clip

```
dgx clip screen ?x y width height?
```

Sets the clip of the screen, by `dgx_screen_clip()`: from then on
everything drawn on the screen, by any script and by the program, falls
inside the rectangle only. Without the rectangle it returns the clip as
a list, `0 0 320 240` for none. `dgx unclip` takes the clip away.

### dgx unclip

```
dgx unclip screen
```

Takes the clip of the screen away, by `dgx_screen_unclip()`.

### dgx batch

```
dgx batch screen body
```

Runs the body with a batch of the screen open, by
`dgx_screen_batch_begin()` and `dgx_screen_batch_end()`: what the body
draws reaches the display as one update when the body ends, and a frame
of many shapes does not flicker. Batches nest. The batch is closed when
the body ends in any way, with an error too, and when the script ends
while the body waits. A body that waits, `after` in it, keeps the display
from being updated until it ends.

### dgx flush

```
dgx flush screen
```

Sends what was drawn on the screen and not sent yet, by
`dgx_screen_flush()`: inside a batch, to show a part of the frame.

### dgx display

```
dgx display backlight screen on
dgx display brightness screen level
dgx display contrast screen level
dgx display on screen
dgx display off screen
dgx display turn screen degrees
dgx display refresh screen
dgx display busy screen
```

Tells a display what is not its picture:

| Command | What it does |
| --- | --- |
| `backlight` | the backlight on or off, by the line the program gave the display |
| `brightness` | how bright the display is, from 0, the dimmest it has, to 255; for a display whose pixels give the light, as an OLED |
| `contrast` | how strongly the pixels of a monochrome liquid crystal, as that of an ST7565R, are driven, from 0 to 255. With too little the pixels that are on are hardly seen, with too much those that are off show as well |
| `on`, `off` | the picture shown or not. The display keeps its picture and takes drawing meanwhile. The backlight stays as it is |
| `turn` | the picture turned clockwise by 0, 90, 180 or 270 degrees from how the program set the display up |
| `refresh` | puts what is drawn on e-paper, which shows nothing by itself |
| `busy` | true while e-paper is changing its picture after `refresh`, false for any other display |

```tcl
dgx display off &screen
dgx display backlight &screen off
```

- What a display can do depends on its driver, see
  [Controlling a display](api-en.md#controlling-a-display). What it cannot
  is an error the script may intercept. The backlight is only switched: a
  program that dims it drives the line itself, by PWM, and gives the scripts
  a command of its own.
- `turn 90` twice is still 90 degrees, and `turn 0` brings back what the
  program set up. When the program calls `dgx_screen_orientation()` again,
  the degrees are counted from there.
- After a turn by 90 or 270 degrees the width and the height of
  [`dgx size`](#dgx-size) change places. A color display is not drawn again
  by itself, so draw the whole screen after a turn.
- A touch panel is not turned with the display: the program turns the places
  of the touches, by `dir_x`, `dir_y` and `swap_xy` of the screen.

- E-paper changes for a long time, an SSD1680 of 2.9" about 20 s, flashing
  several times. `refresh` returns as soon as the picture is sent, and the
  script may draw the next one meanwhile. A second `refresh` before the
  first one has ended is an error: wait while `busy` is true.
- A color on e-paper is the nearest of its inks, black, white or red. Inks do
  not mix, so draw text with `-mono` and shapes without `-soft`.

```tcl
proc show {} {
    while {[dgx display busy &screen]} {after 200}
    dgx display refresh &screen
}
dgx fill &screen 0xffffff
dgx text draw &screen 10 40 "21.5 C" -font &title -color 0xff0000 -mono
show
```

```
the screen has no backlight line of its own
the screen has no brightness to set
the screen has no contrast to set
the screen shows what is drawn by itself: only e-paper is refreshed
the panel is still changing its picture: dgx display busy tells when it is done
the screen cannot be turned on and off
the screen cannot be turned
bad brightness 300: must be from 0 to 255
bad turn 45: must be 0, 90, 180, or 270
```

### dgx texture

```
dgx texture screen x y width height texture ?tx ty tw th?
```

Lays a part of a texture, a screen in memory of the depth of the screen,
onto a rectangle, larger or smaller, by `dgx_draw_texture_rect()`. The
part is the whole texture unless `tx ty tw th` say otherwise; a size of
0 goes to the edge of the texture.

### dgx quad

```
dgx quad screen points texture ?tx ty tw th? ?-lut lut? ?-transparent? ?-soft? ?-bilinear? ?-paper color? ?-opacity n? ?-opacities list? ?-alpha map? ?-dither?
```

Lays a part of a texture onto a convex quadrangle of four points, by
`dgx_draw_texture_quad()`, with no correction of perspective. The points
are where the corners of the part go: its top left, top right, bottom
right and bottom left one.

With any of the options the quadrangle is drawn by
`dgx_draw_texture_quad_with()`: its corners may lie between pixels, to a
sixteenth of one, and the texture lies on it as a plane seen in
perspective. A whole `x` is the left edge of pixel `x`, as in `dgx rect`.
Without them the corners are rounded to whole pixels, so motion slower
than a pixel a frame wants `-soft`.

| Option | What it does |
| --- | --- |
| `-lut lut` | puts a texture of 8 bits on a screen of 16, each value as its color in the table of [`dgx lut new`](#dgx-lut-new) |
| `-transparent` | leaves out the pixels of value 0 |
| `-soft` | soft edges: a pixel on the edge is mixed with what lies under it by how much of it the quadrangle covers |
| `-bilinear` | takes the four nearest pixels of the texture, mixed by distance, instead of the nearest one |
| `-paper color` | soft edges are mixed with this color instead of with what lies on the screen, for a display behind a bus |
| `-opacity n` | the whole texture translucent, from 0, unseen, to 255; for a texture of 8 bits |
| `-opacities list` | the opacity of single values of a texture of 8 bits, `{value opacity ?value opacity ...?}`, on top of `-opacity` |
| `-alpha map` | the opacity of every pixel of the texture: a screen in memory of 8 bits at least as large as the texture, whose pixels are the opacities |
| `-dither` | the colors of `-lut`, a table of `dgx lut new -rgb888`, dithered: a slow shade shows no bands. The grain stands still on the screen while the quadrangle moves, and is that of `dgx vscreen copy -dither` |

The options take a texture of 16 bits on a screen of 16, one of 8 on one
of 8, or one of 8 on one of 16 with `-lut`. On a screen of 8 bits `-soft`
and `-bilinear` mix the values as brightness.

A flap of a flip clock on its way down: the card is a screen of 8 bits,
and a table with a darker last color puts it in shadow.

```tcl
set card [dgx vscreen new 60 50 -bits 8]
dgx rect $card 0 0 60 50 0xc0c0c0 -fill -radius 6 -soft
set frame [dgx vscreen new 80 60]
set shade [dgx lut new {0 0x000005 255 0x909090}]
dgx quad $frame {6.5 12.25 73.5 12.25 70 30 10 30} $card 0 0 60 25 -lut $shade -transparent -soft -bilinear
dgx vscreen copy $frame &screen 100 100
```

```
bad texture: of another depth than the screen, a part outside it, or a quad that is not convex
the texture cannot be read, or the screen takes no windows
a texture of 8 bits on a screen of 16: these options take 16 on 16, 8 on 8, or 8 on 16 with -lut
-lut puts a texture of 8 bits on a screen of 16, not one of 16 bits on one of 16
-dither takes a table of exact colors by -lut, one of dgx lut new -rgb888
-opacity and -opacities are for a texture of 8 bits: one of 16 takes -alpha
-alpha is a screen in memory of 8 bits at least as large as the texture
bad opacity 256: must be from 0 to 255
```

### dgx image draw

```
dgx image draw screen x y picture ?-index n? ?-scale n? ?-turn way? ?-color color? ?-bg color? ?-paper color? ?-soft? ?-silhouette? ?-lut lut?
```

Draws a picture of a file with its origin at `x y`, by
`dgx_image_blit()`: the first picture of the file unless `-index` names
another. A picture of 1, 4 or 8 bits takes the colors and the opacities
of the palette of its file, the colors made colors of the screen; a value
the palette has no entry for, 0 of a palette that is not full, is
transparent. A
mask, a file of how much of one color covers each pixel, is drawn in the
color `-color` gives, and so is any picture of 1, 4 or 8 bits with
`-silhouette`. A picture of 16 bits has colors of its own and a plane of
opacity.

`-bg` writes the box of the picture whole, its transparent pixels in that
color, as `DGX_IMAGE_OPAQUE` does: a picture drawn again over itself on a
display behind a bus does not blink, and the frames of an animation go in
place one after another. `-soft` mixes the edges with what lies on the
screen by their opacity; `-paper` mixes them with that color instead and
leaves the pixels around the picture as they are, as `-paper` of
`dgx text draw` does.

`-scale` draws every pixel as a square of `n` by `n`, from 1 to 255.
`-turn` turns the picture around its origin: `none`, `90`, `180` and
`270` degrees clockwise, `mirrorx`, `mirrory`, `transpose` and
`transverse`.

`-lut` draws a picture of 1, 4 or 8 bits in the colors of a table instead of
those of its file, each value in its color; the opacities are still those of
the file. The table is one of [`dgx image lut`](#dgx-image-lut) or of
[`dgx lut new`](#dgx-lut-new), or one the program lends.

```
no picture 3: the file holds 3, from 0
a mask is drawn in one color: give -color
a silhouette is drawn in one color: give -color
-color is the color of a mask or of a silhouette
-silhouette is for a picture of 1, 4 or 8 bits, which holds values, not colors
-bg and -paper exclude each other
-lut gives the colors of a picture with a palette, not of a mask, a silhouette or a picture of colors
bad scale 0: must be from 1 to 255
no memory for a row of the picture on its way to the display
the picture can not be drawn on this screen
```

The last two are refusals of `dgx_image_blit()`, with the `-errorcode`
of its code, such as `ESP_ERR ESP_ERR_NO_MEM 257`.

### dgx image size

```
dgx image size picture ?-index n?
```

Returns the width and the height of a picture of a file in pixels as a
list: of the first picture of the file unless `-index` names another. An
index past the last is `no picture 9: the file holds 3, from 0`.

### dgx image lut

```
dgx image lut picture ?-rgb888?
```

Returns the palette of a picture of 1, 4 or 8 bits as a new table of
colors, like one of [`dgx lut new`](#dgx-lut-new). All the pictures of a
file have one palette. A script changes colors of the table and draws the
picture with it, and the file stays as it is:

```tcl
set night [dgx image lut &map]
dgx lut set $night 3 0x202840
dgx image draw &screen 0 0 &map -lut $night
```

With `-rgb888` it is a table of exact colors, the ones of the file, as that
of [`dgx lut new -rgb888`](#dgx-lut-new).

- The place in the table is the value of the pixel. In a palette that is not
  full, the value 0 has no entry and is transparent, and the colors begin
  at 1. A value without an entry is black in the table.
- A table keeps colors alone, as RGB565. The opacities stay in the file.
- The command needs `DGX_ENABLE_VSCREEN` and takes the memory of the table,
  about 520 bytes, from the drawing memory.

A mask has no palette, nor has a picture that keeps a color in each pixel:
`the file has no palette: a mask takes one color, and a picture of colors has its own`.

### dgx image count

```
dgx image count picture
```

Returns how many pictures the file holds: 1 for one picture, more for a
set or an animation.

### dgx image delay

```
dgx image delay picture index
```

Returns how many milliseconds picture `index` of an animation is shown,
by `dgx_image_file_delay()`; 0 for a file that is not an animation. The
time of a whole round is the sum of the delays.

### dgx image frame

```
dgx image frame picture ms
```

Returns the picture of an animation to show `ms` milliseconds after it
began, by `dgx_image_file_frame()`: each picture for its delay, as many
rounds as the GIF asks for, and then the last picture for good; 0 for a
file that is not an animation. An animation of three pictures of 100,
200 and 50 ms, played twice:

```tcl
foreach t {0 100 300 350 699 5000} {lappend f [dgx image frame &spinner $t]}
puts $f
```

```
0 1 2 0 2 2
```

A GIF that plays without end, each frame drawn only when its time comes
and its box written whole, so that it does not blink. The count starts
again every round, the sum of the delays, so that the milliseconds never
grow past the 24.8 days `uptime since` holds:

```tcl
set round 0
for {set i 0} {$i < [dgx image count &spinner]} {incr i} {
    incr round [dgx image delay &spinner $i]
}
set start [uptime]
set shown -1
while {1} {
    set t [uptime since $start]
    if {$t >= $round} {
        set start [uptime]
        set t 0
    }
    set f [dgx image frame &spinner $t]
    if {$f != $shown} {
        dgx image draw &screen 100 80 &spinner -index $f -bg 0x0a1430
        set shown $f
    }
    after next 20
}
```

### dgx chart new

```
dgx chart new x y width height count ?-paper color? ?-grid color? ?-gridx n? ?-min v -max v? ?-rmin v -rmax v? ?-step px? ?-sweep?
```

Makes a chart of `count` places across a field of `width` by `height`
pixels at `x y`, and returns a reference to it, as `dgx vscreen new` does. The
chart has no series yet; `dgx chart series` adds them. `-paper` is the color of
the field, black unless given. `-grid` draws lines across the field at the
steps of the scale, and `-gridx` a line down it at every `n`-th place.
`-min` and `-max` give the left scale, `-rmin` and `-rmax` the right one;
equal, as they are by default, the scale is found from the values, with a
step of about `-step` pixels, 40 unless given.

New values come in at the right and move the others to the left. With
`-sweep` they take the place of the oldest instead, from left to right and
round again, and the place after the newest stays empty.

The record of the chart and the values of its series come from the drawing
memory the program gives by `dgx_tcl_draw_memory()`, see
[C API: The dgx set](tcl-c-api-en.md#the-dgx-set): a series takes 4 bytes
a place. They go back with the last reference to the chart.

```
bad field 0x4: each side must be from 1 to 32767
bad field at 2040 0 of 10x10: a chart must lie within 2047 pixels
bad count 0: a chart has at least one place
40 values do not fit 2 pixels: at most 16 a pixel
no memory for charts: the program gives it by dgx_tcl_draw_memory()
```

### dgx chart series

```
dgx chart series chart line|curve|bars color ?-width w? ?-area color? ?-right? ?-hidden? ?-soft? ?-opacity n? ?-paper color?
```

Adds a series to a chart a script made and returns its number, from 0; a
chart has at most 8. A `line` goes straight from value to value, a `curve`
goes smoothly through them and shows no peak they do not have, and `bars`
stand from zero. `-width` is the width of a line or of a bar, in pixels
with a fraction; 0, the default, is one pixel for a line and three
quarters of a place for a bar. `-area` paints the area between a line or a
curve and zero. `-right` puts the series on the right scale. `-soft`,
`-opacity` and `-paper` are those of the paint of the shapes. A new series
has no values: every place is a gap.

```
a chart has at most 8 series
the program set up this chart: its series are its own
```

### dgx chart hide

```
dgx chart hide chart series on
```

Hides a series, `on` true, or shows it again, false. A hidden series is
not drawn, nor counted in a scale found from the values. The chart shows
the change when it is drawn next.

### dgx chart values

```
dgx chart values chart series values
```

Sets the values of a series place by place from the left: a list with a value
for every place, `{}` for a gap. The values are integers: a temperature kept
in tenths of a degree reads in degrees on an axis with `-decimals 1`.
Nothing is drawn; `dgx chart draw` or `dgx chart redraw` draws the chart.

The values may also be a [vector](#the-vector-commands) of numbers with an
element for every place. They are copied, so the chart does not change with the
vector. A `float` loses its fraction. A gap is the least value of an `int32`,
-2147483648:

```tcl
set wave [dgx chart new 10 10 200 80 100 -min -100 -max 100]
dgx chart series $wave line 0x40c0ff
set v [vector new int16 100]
vector for $v i {round(90 * sin($i * 0.2))}
dgx chart values $wave 0 $v
dgx chart draw &screen $wave
```

```
3 values to a chart of 8 places
no series 2: the chart has 2, from 0
the chart has no series
the values of a chart are numbers, not colors
```

### dgx chart draw

```
dgx chart draw screen chart
```

Draws the chart whole by `dgx_chart_draw()`: the paper, the grid and every
series that is not hidden, and then the axes the chart remembers.

### dgx chart push

```
dgx chart push screen chart value ?value ...?
```

Puts a value into every series, in their order, `{}` for a gap, and draws
what it changes by `dgx_chart_push()`. Returns 1 when the chart was drawn
whole for its first drawing or for a scale found from the values that has
changed, and the axes have to be drawn again; 0 otherwise. The chart draws its axes
again itself: all of them when it was drawn whole, and the bottom one
after every push that moves the values, as its marks move with them.

```
1 values to a chart of 2 series
dgx chart push takes at most 8 values: the chart has 10 series
```

The last one is of a chart the program lends with more than 8 series.

### dgx chart redraw

```
dgx chart redraw screen chart from n
```

Draws again `n` places from `from`, counted from 0 at the left, after
`dgx chart values` has changed them, by `dgx_chart_redraw()`. Returns as
`dgx chart push` does.

```
bad places from 6, 5 of them: the chart has 8, from 0
```

### dgx chart axis

```
dgx chart axis screen chart left|right|bottom ?-font font? ?-color color? ?-line? ?-paper color? ?-tick n? ?-gap n? ?-decimals n? ?-unit text? ?-every n? ?-labels list?
```

Draws an axis outside an edge of the field by `dgx_chart_axis_draw()`, and
the chart remembers it, one for each side, to draw it again itself. The
labels are in the font named `&font` unless `-font` names another, `{}`
for none. `-color` is the color of the line, the ticks and the labels,
white unless given. `-line` draws a line along the edge, `-tick` sets how
long a tick is, 4 pixels unless given, and `-gap` the pixels between a
tick and its label, 2.

The labels of a left or a right axis are the steps of its scale, written
with `-decimals` digits after the point and `-unit`, of at most 15 bytes,
after every number. A bottom axis has a mark at every `-every`-th place,
numbered by the place counted with the values, or labelled from
`-labels`, by that place, round the list, each label of at most 47 bytes:
`-labels {Mon Tue Wed Thu Fri Sat Sun}` with a value a day.

`-paper` fills the band of the axis first, so that labels drawn again
leave nothing of the old ones. Give it when the scale may change, and to
the bottom axis of a chart whose values move, which is drawn again after
every push. An axis of a chart the program lends is drawn, but not
remembered, and takes no drawing memory.

```
bad decimals 10: must be from 0 to 9
-labels are of a bottom axis
-every is of a bottom axis
a unit of 16 bytes: at most 15
a label of 50 bytes: at most 47
```

### dgx chart axissize

```
dgx chart axissize chart left|right|bottom ?-font font? ?-line? ?-tick n? ?-gap n? ?-decimals n? ?-unit text?
```

Returns how far the axis reaches out of the field, in pixels, by
`dgx_chart_axis_size()`: the width of a left or a right axis, the height
of a bottom one. The labels of a side axis also stand half their height
above and below the field: leave room for that.

### dgx chart scale

```
dgx chart scale chart left|right
```

Returns the scale of a side as a list: the value at the bottom of the
field, the one at its top, and the step of the grid and the marks, by
`dgx_chart_scale()`.

### dgx chart place

```
dgx chart place chart x
```

Returns the place nearest column `x` of the screen, from 0 at the left, by
`dgx_chart_place_at()`: the value under a finger or a cursor.

### dgx chart at

```
dgx chart at chart place ?left|right value?
```

Returns where a place is across the screen, the middle of its value; with
a side and a value, the list of that x and the y of the value on that
scale. They are pixels with a fraction, by `dgx_chart_x_of()` and
`dgx_chart_y_of()`, and a whole number is the middle of a pixel, as in the
words of the shapes: a dot on the newest value is
`dgx circle &screen {*}[dgx chart at $c 59 left $t] 3 0xffffff -fill`.

### dgx chart pie

```
dgx chart pie screen x y inner outer values colors ?-turn degrees? ?-gap px? ?-soft? ?-opacity n? ?-paper color?
```

Draws a pie, or a ring of one with an inner radius above 0, by
`dgx_chart_pie_draw()`: a slice for every value above 0, by its share of
their sum, in the color of the same place of `colors`; at most 16. The
slices go clockwise from `-turn` degrees clockwise from the top, with
`-gap` pixels between them at the outer edge. The centre and the radii are
those of `dgx ring`. A pie needs no chart and keeps nothing.

```
2 values and 1 colors: a color for every value
```

A chart that takes a value every minute, with its axes; `humidity` and
`temperature`, in tenths of a degree, are commands of the program. The
series are drawn in their order, each over the ones before, so the bars
come first:

```tcl
set c [dgx chart new 40 10 260 150 60 -paper 0x0a1430 -grid 0x303848 -gridx 10]
dgx chart series $c bars 0x4080ff -right
dgx chart series $c curve 0xff8040 -width 2 -soft
dgx chart axis &screen $c left -decimals 1 -unit ° -paper 0
dgx chart axis &screen $c right -unit " %" -paper 0
dgx chart axis &screen $c bottom -every 10 -paper 0
while {1} {
    dgx chart push &screen $c [humidity] [temperature]
    after 60000
}
```

### dgx qr

```
dgx qr draw screen x y width height text
dgx qr draw screen x y width height code
dgx qr new text ?-ecc low|medium|quartile|high?
dgx qr size code
dgx qr module code x y
```

`dgx qr draw` draws a QR code in the middle of a rectangle, black on white, by
`dgx_qr_draw()`. Its modules, the small squares, are as large as fits together
with the light margin of four modules that readers need. Only the code and its
margin are painted. A script that puts another text in the same place clears
the rectangle first, as the new code may be smaller:

```tcl
dgx rect &screen 0 40 240 240 0x000000 -fill
dgx qr draw &screen 0 40 240 240 "http://$ip/"
```

Making a code takes much longer than drawing it, and with a text
`dgx qr draw` makes it anew every time. `dgx qr new` makes a code once and
returns its reference:

```tcl
set code [dgx qr new "http://$ip/"]
dgx qr draw &screen 0 40 240 240 $code
```

- A word that begins with `&` is the reference to a code, as the name of
  every reference does, and any other is a text. `dgx qr new` takes every
  word as a text, so a text that begins with `&`, or one that comes from
  outside and may begin with anything, is drawn through it:
  `dgx qr draw &screen 0 40 240 240 [dgx qr new $text]`.
- `-ecc` is how much of the code may be spoiled and still be read: about 7% at
  `low`, 15% at `medium`, 25% at `quartile` and 30% at `high`. Without it, and
  in `dgx qr draw` of a text, it is `low`, which gives the largest modules. The
  level is raised where that does not make the code larger.
- `dgx qr size` returns the number of modules along a side, without the light
  margin, from 21 to 177. `dgx qr module` returns 1 for a dark module and 0 for
  a light one, the first at the top left being `0 0`; outside the code it
  returns 0. With them a script draws a code in its own way or prints it.
- A code of `dgx qr new` is kept in the drawing memory the program gives, a
  bit a module, and goes with the last reference to it: when the procedure
  whose variable holds it returns, or by [`unset`](#unset).
- A firmware whose scripts call `dgx qr` is about 9 KB larger on an ESP32.

```
the QR code does not fit in 28x48 pixels
a text of 2954 bytes is too long for a QR code
a character of code 0 in the text of a QR code
no memory for the QR code
no memory for a QR code: the program gives it by dgx_tcl_draw_memory()
expected reference to qr but "&font" refers to font
bad rectangle: 40000 must be from -32767 to 32767
```

### dgx snapshot

```
dgx snapshot screen name ?x y width height?
```

Prints a snapshot of a rectangle of the screen, the whole screen by
default, to the console, by `dgx_screen_snapshot_print()`: the lines
`tools/dgx_snapshot.py` reads and turns into a `.dgxi` file. The name is
of letters, digits, `-`, `_` and `.`, and the screen is one whose pixels
can be read. The lines go to the console of the chip, not to the output
of `puts`.

### dgx vscreen new

```
dgx vscreen new ?name? width height ?-bits bits?
```

Makes a screen in memory and returns its reference. The screen has 16 bits a
pixel unless `-bits` gives 1, 4, 8, 12, 16, 18, 24 or 32, and all its pixels
are 0. The screens in memory need `DGX_ENABLE_VSCREEN`; see
[dgx vscreen destroy](#dgx-vscreen-destroy) for what a firmware without it
says.

- Without a name, `dgx vscreen new 28 28`, the reference has none,
  `&screen.0x3ffb2a10`, and the screen lives while a value refers to it.
  With a name, `dgx vscreen new &back 320 240`, it lives until
  `dgx vscreen destroy &back`.
- A screen put on a display has the depth of the display: 16 bits on the
  CYD, `-bits 24` for a DSI display of 24 bits.
- Since a name may come before the size, the words of `dgx vscreen new` are
  read when the command runs, and a wrong number of them is an error then,
  not at build time.

The pixels come from the drawing memory the program gives by
`dgx_tcl_draw_memory()`, not from the memory of the interpreter. Its limit
bounds the pixels of all the screens the scripts make and the values of
their charts, and its counters `used` and `peak` count them. The pixels go
back when the screen goes: with its last reference, by
`dgx vscreen destroy`, or when the interpreter ends. What DGX keeps of a
screen besides its pixels, about 150 bytes, comes from the common heap.

Errors when the command runs:

```
bad size 0x5: each side must be from 1 to 32767
bad depth 7: must be 1, 4, 8, 12, 16, 18, 24, or 32 bits
bad name "back": a reference is named & and parts of letters, digits and _ joined by dots
no memory for a screen of 320x240 at 16 bits, 153600 bytes: the drawing memory holds 1568 of the 8192 bytes it may
no memory for screens: the program gives it by dgx_tcl_draw_memory()
```

### dgx vscreen copy

```
dgx vscreen copy source to ?x y? ?-from {x y width height}? ?-scale n? ?-smooth how? ?-turn way? ?-transparent?
                 ?-opacity n? ?-lut lut? ?-mask color? ?-paper color? ?-dither?
```

Puts the screen in memory `source` on the screen `to`, a display or another
screen in memory, with its top left corner at `x y`, 0 0 by default, by
`dgx_vscreen_to_screen()`. The whole screen goes at once, so a frame drawn
in memory first does not flicker on the display.

| Option | What it does |
| --- | --- |
| `-from {x y width height}` | copies this part of the source alone; `x y` of the command is where the corner of the part goes. What of the part lies past the source is left out |
| `-scale n` | makes each pixel a square of `n` by `n`, a whole number from 1 to 255, or with 1.5 makes every 2x2 pixels 3x3, their colors mixed |
| `-smooth how` | fills in the steps of slanted edges, for `-scale` 1.5, 2, 3 and 4: `plain` by Scale2x and Scale3x, `sfx` by Scale2xSFX and Scale3xSFX, slower, which keeps thin lines thin. `none` is the default |
| `-turn way` | turns the picture as [`dgx image draw`](#dgx-image-draw) does: `none`, `90`, `180` and `270` degrees clockwise, `mirrorx`, `mirrory`, `transpose` and `transverse`. The top left corner of the turned picture goes to `x y` |
| `-transparent` | leaves out the pixels of value 0 |
| `-opacity n` | mixes the picture over what lies there, from 0, nothing of it, to 255, the picture alone |
| `-lut lut` | puts a screen of 8 bits on one of 16, each value as its color in the table of [`dgx lut new`](#dgx-lut-new), by `dgx_vscreen8_to_screen16()` |
| `-mask color` | puts a screen of 8 bits on one of 16 as a shape of one color: a value is how much of the color goes over what lies there, 0 none, 255 all |
| `-paper color` | with `-mask`, the color goes over this one instead of over what lies there |
| `-dither` | the colors of `-lut`, a table of `dgx lut new -rgb888`, dithered: a slow shade shows no bands. Not with `-scale 1.5` |

- With `-lut` the picture takes a byte a pixel, and shows in other colors
  with another table, without being drawn again.
- A display behind a bus, as the ILI9341 of the CYD, does not give its
  pixels back. There `-opacity` mixes the picture over black, and `-mask`
  needs `-paper`.
- `-paper` fills the whole rectangle of the picture, the pixels of value 0
  with the paper; with `-transparent` they are left out.

A sprite of 8 bits flashes white by a mask, and a frame comes out of the
dark:

```tcl
set sprite [dgx vscreen new 24 24 -bits 8]
dgx circle $sprite 12 12 10 0xffffff -fill -soft
set frame [dgx vscreen new 160 100]
dgx fill $frame 0x204060
dgx vscreen copy $sprite $frame 40 30 -mask 0xffffff -opacity 160 -scale 2 -smooth sfx
for {set n 0} {$n <= 255} {incr n 15} {
    after next 40
    dgx vscreen copy $frame &screen 0 0 -scale 1.5 -opacity $n
}
```

```
the screens differ in depth: 16 bits and 24 bits
the screen copied from is not one in memory
bad scale 2.5: must be 1.5 or a whole number from 1 to 255
-smooth is for -scale 1.5, 2, 3 or 4, not 1.0
-lut puts a screen of 8 bits on one of 16, not one of 8 bits on one of 8
-dither takes a table of exact colors by -lut, one of dgx lut new -rgb888
-dither is for a whole -scale, not 1.5
the display does not give its pixels back: give the color under the mask by -paper
-paper is the color under a -mask
bad part: must be {x y width height}
```

### dgx vscreen pixels

```
dgx vscreen pixels screen
```

Returns the pixels of a screen in memory as a [vector](#the-vector-commands) of
rows: the same memory, not a copy. The commands `vector` work on the picture
at once, and the commands `dgx` go on drawing on it:

```tcl
set s [dgx vscreen new 64 48 -bits 8]
set p [dgx vscreen pixels $s]
vector for $p {x y} {($x ^ $y) * 4}
puts [vector reduce $p {n x y} 0 {$n + ($p($x,$y) > 128)}]    ;# how many are brighter than the half
dgx vscreen copy $s &screen 0 0 -lut [dgx lut new {0 0x000040 255 0xffff80}]
```

| Bits of the screen | Type of the vector | An element |
| --- | --- | --- |
| 1 | `uint1` | 0 or 1 |
| 4 | `uint4` | from 0 to 15 |
| 8 | `uint8` | from 0 to 255: the gray `dgx` made of a color, or an index for `-lut` |
| 16 | `uint16` | RGB565 with its two bytes changed over, see below |
| 24 | `rgb888` | a color `0xRRGGBB` |

- A pixel of 16 bits lies in memory as it goes to the display, the high byte
  first, and the vector gives it as a plain number: red, `0xf800`, is
  `0x00f8`. A script that writes such pixels makes a table of them once and
  takes them from there:

  ```tcl
  set s [dgx vscreen new 64 48]
  set p [dgx vscreen pixels $s]
  set flame [vector new uint16 256]
  # red grows with i: rrrrr000 is the low byte of the number
  vector for $flame i {$i & 0xf8}
  set heat [vector new uint8 {64 48}]
  vector fill $heat 0 -random 255
  vector for $p {x y} {$flame($heat($x,$y))}
  ```

- The vector keeps the pixels: they stay after the screen is destroyed, and
  their bytes go back to the drawing memory with the last vector of them, a
  `vector part` too. The pixels of a screen the program lends stay the
  program's, and it must keep the screen while a script may have a vector of
  it.
- The clip of the screen is for the commands `dgx`; the vector takes any pixel.
- Nothing tells the screen that a vector was written. A screen that is copied
  whole does not need to know; for the others there is
  [dgx vscreen update](#dgx-vscreen-update).

Errors:

```
no vector has pixels of 12 bits: the screen must have 1, 4, 8, 16, or 24
the screen does not keep its pixels in memory row by row
no memory for a vector of pixels
```

The second one is said of a display behind a bus, and of a screen of 1 bit
whose bytes hold columns, as an SSD1306 takes them.

### dgx vscreen update

```
dgx vscreen update screen ?{x y width height}?
```

Marks a part of a screen as changed, or all of it, as a drawing command marks
what it draws. It is for pixels written by a vector of
[dgx vscreen pixels](#dgx-vscreen-pixels), where somebody watches the changes:

- the layer of [dgx overlay](#dgx-overlay), whose changes `dgx overlay dirty`
  tells;
- a screen of the program that sends what has changed to a display;
- a screen drawn on in a [dgx batch](#dgx-batch): the parts marked and what is
  drawn gather into one.

```tcl
set layer [dgx vscreen new 64 16 -bits 8]
set o [dgx overlay new &screen $layer 10 10 [dgx lut new {0 0 255 0xffffff}]]
dgx overlay dirty $o
vector fill [vector part [dgx vscreen pixels $layer] {0 8} {32 4}] 200
dgx vscreen update $layer {0 8 32 4}
puts [dgx overlay dirty $o]    ;# 10 18 32 4
```

What lies off the screen is left out, and a part of no pixels does nothing.
Another list than of four integers is an error,
`bad area: must be {x y width height}`.

### dgx vscreen destroy

```
dgx vscreen destroy screen
```

Destroys a screen a script made, and its memory goes back; its pixels do so
later when a vector of [dgx vscreen pixels](#dgx-vscreen-pixels) has them.

Without `DGX_ENABLE_VSCREEN` the commands `dgx vscreen` and `dgx lut` are
not in the set, and a script that calls one does not build:
`unknown or ambiguous subcommand "vscreen": must be arc, batch, bezier, chart, circle, clip, ellipse, fill, flush, image, line, pixel, polygon, polyline, quad, rect, ring, scroll, sector, size, snapshot, text, texture, triangle, unclip, or wedge`.

### dgx lut new

```
dgx lut new ?name? {place color ?place color ...?} ?-rgb888?
```

Makes a table of 256 colors for screens of 8 bits and returns its
reference, for the option `-lut` of [`dgx vscreen copy`](#dgx-vscreen-copy),
[`dgx quad`](#dgx-quad), [`dgx image draw`](#dgx-image-draw) and
[`dgx glow new`](#dgx-glow). The list gives the colors, `0xRRGGBB`, of some
of the values from 0 to 255, in growing order; between two of them the
colors go evenly from one to the other, by `dgx_lut_gradient()`. The
values before the first place have its color, those after the last one
the last.

```tcl
set gray [dgx lut new {0 0x000000 255 0xffffff}]
dgx lut new &heat {0 0x000000 128 0xff0000 255 0xffff00}
set map [dgx vscreen new 32 24 -bits 8]
dgx rect $map 8 6 16 12 0x808080 -fill
dgx vscreen copy $map &screen 0 0 -lut &heat -scale 4
```

- A gray of the script, `0x808080`, is the value 128 of a screen of 8
  bits, so what is drawn there in grays takes the colors of the table.
- Without a name the table lives while a value refers to it, with one
  until `dgx lut destroy &heat`, as a screen of
  [`dgx vscreen new`](#dgx-vscreen-new) does.
- With `-rgb888` the table keeps its colors exact, three bytes each, about 830
  bytes in all: for `-dither` of [`dgx vscreen copy`](#dgx-vscreen-copy) and
  [`dgx quad`](#dgx-quad). Without `-dither`, and in every other command, it
  shows the colors a table without `-rgb888` does.
- A table is a [vector](#the-vector-commands) of 256 elements of `rgb565`, so
  `$heat(5)` is a color of it, and the commands `vector` read and change it.
  Any other such vector is a table too: `-lut` and the commands `dgx lut` take
  one of `vector new rgb565 256` or a `vector part` of 256 elements, and
  vectors of `rgb888` as tables of exact colors.
- A table of `dgx lut new` takes about 570 bytes of the
  drawing memory, which the program gives by `dgx_tcl_draw_memory()`.
- The program may lend a table of its own under a name, as it lends
  fonts. A script uses it in `-lut` and reads it by `dgx lut get`, but
  cannot change it, unless the program lends it as a vector.

A dark card whose shade goes slowly from one side to the other, without bands:

```tcl
set card [dgx vscreen new 120 80 -bits 8]
dgx rect $card 0 0 120 80 0xff -fill -linear {0 0 0 80 0x808080}
set shade [dgx lut new {0 0x000005 255 0x505050} -rgb888]
dgx vscreen copy $card &screen 0 0 -lut $shade -dither
```

[`vector for`](#vector-for) gives each color by an expression, for a table whose
colors do not go evenly between a few places:

```tcl
set squares [dgx lut new {0 0}]
vector for $squares i {($i * $i / 255) << 16 | $i << 8}
```

The words of `dgx lut new` are read when it runs, so a wrong number of them
is an error then, not in the build. The errors of the colors, here and in
`dgx lut fill` and `dgx lut set`:

```
bad colors: must be {place color ?place color ...?}
bad place 256: must be from 0 to 255
bad place 9 after 9: the places must grow
a table of colors is a vector of rgb565 or rgb888 of 256 elements, one after another
no memory for tables of colors: the program gives it by dgx_tcl_draw_memory()
```

### dgx lut fill

```
dgx lut fill lut {place color ?place color ...?}
```

Gives a table a script made other colors, by a list as that of
[`dgx lut new`](#dgx-lut-new), and takes no memory: for a shade or a fade that
changes with every frame. What is already on the screen stays as it is;
the next `dgx vscreen copy` or `dgx quad` uses the new colors. A list with an
error leaves the table as it was.

A table the program lends is the error
`the table is the program's: dgx lut fill changes one of dgx lut new`, and a
constant vector the error `the vector is constant`.

### dgx lut get

```
dgx lut get lut place
```

Returns the color of one value of a table, from 0 to 255, as `0xRRGGBB`
the way the table keeps it: `0x123456` reads back as `0x103452`, and as it was
from a table made with `-rgb888`. A color
read and put back does not change. A table the program lends is read too.

### dgx lut set

```
dgx lut set lut place color ?place color ...?
```

Changes a table a script made, in place, and takes no memory. One pair
changes one color. Several give the colors from the first place to the
last, with even ramps between them. The colors before the first place and
after the last stay as they were, while [`dgx lut fill`](#dgx-lut-fill)
fills the whole table. The next `dgx vscreen copy` or `dgx quad` uses the
new colors.

```tcl
dgx lut set &heat 5 0xffffff
dgx lut set &heat 64 0x0000ff 127 0x00ffff
puts [format 0x%06x [dgx lut get &heat 5]]
```

```
0xffffff
```

An error leaves the table as it was. A table the program lends is the
error `the table is the program's: dgx lut set changes one of dgx lut new`.

### dgx lut mix

```
dgx lut mix lut a b t
```

Makes a table a script made the mix of two: `a` at `t` 0, `b` at 1, and in
between each color on its way from the one to the other. `b` may be a color
instead of a table: a fade to black or a flash to white. It takes no memory,
and `lut` may be `a` or `b` itself. A `t` below 0 is 0 and one above 1 is 1.
Tables with `-rgb888` and without mix with each other; for a `lut` of exact
colors `a` and `b` should have them too.

```tcl
set day   [dgx lut new {0 0x000005 255 0xffffff}]
set night [dgx lut new {0 0 255 0xff4000}]
set now   [dgx lut new {0 0}]
dgx lut mix $now $day $night 0.5
puts [format 0x%06x [dgx lut get $now 255]]
dgx lut mix $now $day 0x000000 1
puts [format 0x%06x [dgx lut get $now 255]]
```

```
0xffa27b
0x000000
```

For a change of colors over many frames keep both tables and mix a third one
from them each time, as here: a table mixed again and again into itself
gathers the errors of rounding.


### dgx lut destroy

```
dgx lut destroy lut
```

Destroys a table of colors a script made, and its memory goes back, as
[`vector destroy`](#vector-destroy) does.

### dgx jpeg

```
dgx jpeg size picture ?-reduce 1|2|4|8?
dgx jpeg draw screen x y picture ?-reduce 1|2|4|8? ?-scale n? ?-turn way? ?-opacity n?
```

`dgx jpeg draw` decodes a JPEG picture and draws it, its top left corner at
`x y`, by `dgx_jpeg_draw()`. `dgx jpeg size` returns `{width height}` from
its header, with the same `-reduce`.

`picture` is the bytes of the file, received over the network or read from a
card, or a reference: one of [`romfs jpeg`](#romfs-jpeg), or one the program
lends, `&photo`. A picture of a mapped pack or of the program is read where
it lies, with no copy in RAM.

```tcl
set photo [romfs jpeg &res photos/lake.jpg]
lassign [dgx jpeg size $photo -reduce 2] width height
dgx jpeg draw &screen [expr {(320 - $width) / 2}] [expr {(240 - $height) / 2}] $photo -reduce 2
```

| Option | What it does |
| --- | --- |
| `-reduce n` | makes the picture 2, 4 or 8 times smaller as it is decoded, which is also faster |
| `-scale n` | every pixel n by n, a whole number from 1 to 255 |
| `-turn way` | turns or mirrors it, the ways as in [`dgx vscreen copy`](#dgx-vscreen-copy) |
| `-opacity n` | mixes it with what is on the screen, from 0 to 255 |

- Baseline pictures of any size, in color or gray, are drawn, not
  progressive ones: save a photo without the "progressive" option.
- The memory is taken from the common heap for the time of the call: 8 to
  10 KB, and 7 to 16 KB more of internal RAM on a chip with two processors
  when both decode. An ESP32-P4 decodes by its own hardware and takes the
  whole picture, 2 or 3 bytes a pixel.
- The script waits until the picture is drawn, and so do the other scripts
  of the interpreter. A photo shown again and again is better drawn once on a
  screen in memory and copied from there.
- On the CYD (ESP32 at 240 MHz, ILI9341 on SPI at 40 MHz) a photo of 320x240
  is drawn in 39 ms, as fast as from C, and half as large in 29 ms. The call
  takes 25.6 KB of the heap, as both processors decode.
- A cut or spoiled picture is an error, but what has been decoded of it stays
  on the screen. The code of an error is `ESP_ERR` with the name and number
  of the error of ESP-IDF.

```
not a JPEG picture
a JPEG DGX does not decode: a progressive one, or of more than 8 bits a color
the picture is cut or spoiled: what has been decoded of it is drawn
no memory to decode the picture
bad reduce 3: must be 1, 2, 4, or 8
```

The commands need `DGX_ENABLE_VSCREEN`.

### dgx overlay

```
dgx overlay new screen layer x y lut ?-opacity n? ?-opacities {index opacity ?index opacity ...?}?
dgx overlay move overlay x y
dgx overlay opacity overlay n
dgx overlay dirty overlay
dgx overlay destroy overlay
```

A layer over a part of a screen: buttons or a menu through which the
picture is seen. It shows only over what is copied from a screen in memory
by [`dgx vscreen copy`](#dgx-vscreen-copy); a line or a text drawn straight
on the display covers it.

`screen` is the display or another screen of 16 bits, `layer` a screen in
memory of 8 bits, whose corner lies at `x y`, a part of it outside the
screen if need be. The value 0 of the layer is empty, and the table `lut`
of [`dgx lut new`](#dgx-lut-new) gives the colors of the others. A script
draws into the layer by the same commands as anywhere; the gray `0x020202`
is the value 2.

```tcl
set back [dgx vscreen new 320 240]
set layer [dgx vscreen new 120 40 -bits 8]
dgx rect $layer 0 0 120 40 0x010101 -fill
dgx text draw $layer 20 28 "Menu" -color 0x020202 -scale 2
set colors [dgx lut new {0 0 1 0x203040 2 0xffffff}]
set menu [dgx overlay new &screen $layer 100 190 $colors -opacities {1 140}]

proc refresh {back menu} {
    lassign [dgx overlay dirty $menu] x y width height
    if {$x ne ""} {dgx vscreen copy $back &screen $x $y -from [list $x $y $width $height]}
}
refresh $back $menu
```

- `-opacity`, from 0 to 255, is how much of the layer covers the picture;
  255, the default, all of it. `dgx overlay opacity` changes it, and a loop
  of it fades a menu in and out.
- `-opacities` gives some of the values an opacity of their own, on top of
  that of the layer: above, the ground of the menu is half seen and its
  text is solid.
- A display does not draw again by itself what lies under the layer.
  `dgx overlay dirty` returns `{x y width height}`, the part of the screen
  changed by drawing into the layer, moving it or its opacity since the last
  call, or `{}`. The script copies the picture there again, as `refresh`
  does.
- `dgx overlay destroy` takes the layer away and returns the place it leaves,
  as `dgx overlay dirty` does. The layer goes with the last value that refers
  to it too, but then nothing tells the place.
- A screen has one layer. The layer holds both screens; when one of them is
  destroyed, it is gone. The colors are taken from the table once.
- A layer takes about 2.2 KB from the common heap, besides the pixels of its
  screen, a byte each.

```
a layer lies over a screen of 16 bits, and this one is of 24
a layer is a screen in memory of 8 bits
the screen has a layer already
the layer lies over a screen already
bad index 0: must be from 1 to 255, 0 is empty
the layer is gone: its screen, or the one under it, was destroyed, or the program took it away
no memory for a layer
```

### dgx writing

```
dgx writing draw screen x y text ?-font font? ?-scale n? ?-width n? ?-color color? ?-soft? ?-joined?
dgx writing size text ?-font font? ?-scale n? ?-width n? ?-joined?
dgx writing new screen x y text ?-font font? ?-scale n? ?-width n? ?-color color? ?-soft? ?-joined?
dgx writing step writing t
```

Text of a [handwritten font](api-en.md#handwritten-fonts), whose characters
are strokes of a pen. `dgx writing draw` writes it at once, by
`dgx_hw_draw()`. `dgx writing new` returns the reference of a text to be
written as a hand does, and `dgx writing step` writes it on up to the share
`t` of the work, from 0 to 1, and returns 1 when it is finished, 0 before.

`x y` is the start of the first line on its base line, and a line feed in the
text starts the next line. The font is the one named `&font` unless `-font`
names another.

| Option | What it does |
| --- | --- |
| `-scale n` | pixels in a cell of the grid the font is drawn on, 256 by 256, as a rule a fraction such as `0.2`; up to 255, 1 by default |
| `-width n` | the thickness of the pen in pixels, from 1, the default, to 1436; it does not grow with `-scale` |
| `-color color` | the color, white by default |
| `-soft` | a pen with a soft edge, on a screen in memory of 8 bits |
| `-joined` | joins the letters the font has connections for |

```tcl
set text "Hello"
lassign [dgx writing size $text -font &pen -scale 0.3 -width 3] left top width height
set line [dgx writing new &screen [expr {10 - $left}] [expr {10 - $top}] $text -font &pen -scale 0.3 -width 3 -color 0xffc040]
set start [clock milliseconds]
while {![dgx writing step $line [expr {([clock milliseconds] - $start) / 2000.0}]]} {
    after 20
}
```

- `dgx writing size` returns `{left top width height}` of the rectangle
  `dgx writing draw` paints with the same options, counted from `x y`. `top`
  is negative for what stands above the base line, and `left` may be other
  than 0. A text that paints nothing gives `0 0 0 0`.
- `dgx writing step` draws only what is new, so what lies around the strokes
  stays as it is. It never takes anything back: a `t` below the last one
  draws nothing. The pen slows down where a stroke bends.
- `-soft` writes amounts of ink into a screen of 8 bits.
  [`dgx vscreen copy`](#dgx-vscreen-copy) puts it on another screen, over what
  lies there with `-mask`, or in the colors of a table with `-lut`.
- A writing holds its screen, its font and a copy of its text until the last
  value that refers to it goes. It takes its memory from the common heap.

```
the font is not a handwritten one: dgx text draw draws with it
a handwritten font is written by dgx writing draw
-soft writes on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut
bad scale 0.0: must be above 0 and up to 255
bad width 0: must be from 1 to 1436
can not find screen named "&piece"
the screen the text was written on is gone
no memory for a writing
```

### dgx stroke

```
dgx stroke new screen points color ?-width w? ?-pieces n? ?-soft?
dgx stroke step stroke t
dgx stroke length stroke
```

A line or a curve drawn as a pen goes. `points` are two of a straight line,
or the three or four of a curve of [`dgx bezier`](#dgx-bezier), whose options
these are; they are rounded to whole pixels, and the ends are round.
`dgx stroke new` draws nothing and returns a reference. `dgx stroke step`
draws the line on until the part `t` of its length is there, from 0 to 1, and
returns 1 when it is finished, 0 before.

```tcl
set s [dgx stroke new &screen {20 100 60 10 140 190 180 100} 0xffc040 -width 5]
set ms [expr {[dgx stroke length $s] * 4}]    ;# 4 ms a pixel
set start [clock milliseconds]
while {![dgx stroke step $s [expr {([clock milliseconds] - $start) / $ms}]]} {
    after 20
}
```

- The pen goes evenly however the curve bends. `dgx stroke length` gives its
  way in pixels, so lines of one speed take their time by it.
- A step draws only what is new, so what lies around the line stays as it is.
  It takes nothing back: a `t` below the last one draws nothing. To draw the
  line again, make a new one.
- A finished curve is the same picture as that of `dgx bezier`.
- `-soft` draws amounts of ink into a screen of 8 bits.
  [`dgx vscreen copy`](#dgx-vscreen-copy) puts it on another screen, with
  `-mask` or `-lut`.
- A stroke holds its screen until the last value that refers to it goes. It
  takes its memory from the common heap.

```
bad points: must be 2 to 4, not 1
bad width 0: must be from 1 to 1436
-soft draws on a screen in memory of 8 bits: dgx vscreen copy puts it on another with -mask or -lut
the screen the stroke was begun on is gone
no memory for a stroke
```


### dgx glow

```
dgx glow new width height cell ?-lut lut? ?-blur n? ?-bits 16|18|24?
dgx glow show glow screen x y ?t?
dgx glow clear glow
```

Dots that shine. [`dgx morph draw`](#dgx-morph) takes a glow in place of a
screen: every dot adds its light to what is there already, so dots that meet
are brighter. `dgx glow show` puts the frame on a screen and starts the next
one from black, so a glow needs no `dgx fill`. The commands need
`DGX_ENABLE_MORPH`.

```tcl
set colors [dgx lut new {0 0x000000 96 0x802000 200 0xffc040 255 0xffffff}]
set time [dgx morph new 12:59 13:00]
lassign [dgx morph size $time -scale 5 -dot 8] left top width height
set light [dgx glow new $width $height 5 -lut $colors]
set start [clock milliseconds]
while 1 {
    set t [expr {([clock milliseconds] - $start) / 700.0}]
    dgx morph draw $light [expr {-$left}] [expr {-$top}] $time $t -scale 5
    dgx glow show $light &screen 20 60 $t
    if {$t >= 1} break
    after 20
}
```

- `cell` is the size of a dot in pixels, from 1 to 255, as a rule the
  `-scale` of the morph. The light goes to three quarters of a cell from the
  middle of the dot, 2 pixels at least, so the example asks for the size of
  the morph with a larger `-dot`.
- The last word of `dgx glow show`, from 0 to 1, tells how much of the new
  frame is shown: 1, the default, is the new frame alone, and below it the
  frames before shine through, as on a tube that goes out slowly. Given the
  time of the morph, as above, it makes the old digit fade into the new one.
- `-lut` is a table of [`dgx lut new`](#dgx-lut-new) with a color for every
  brightness from 0 to 255. Without it the light is white on black.
- `-blur` blurs every frame on its way to the screen, up to 16 times over,
  which smooths the steps of a font of pixels. Once takes four rows of
  memory, more takes a byte a pixel.
- The frame covers its whole rectangle, the black included. It goes to a
  display or to a screen in memory of the depth in `-bits`, 16 by default.
- A glow has the size of its dots and its colors, so `dgx morph draw` takes
  no `-dot` and no `-color` with it, and no strokes.
- A glow takes two bytes a pixel of its size from the common heap, until the
  last value that refers to it goes. `dgx glow clear` forgets the frames.
- On the CYD (ESP32 at 240 MHz, ILI9341 on SPI at 40 MHz) a frame of the
  example, 154x64 pixels, takes 5.1 ms, 4.6 ms of them `dgx glow show`; the
  same frame drawn from C takes 4.7 ms. The glow takes 22 KB and the morph
  0.9 KB.

```
no memory for a glow of 300x200
the glow is of 16 bits and the screen of 24: -bits of dgx glow new sets them
a glow takes a morph of dots: strokes are drawn on a screen
a glow has the size of its dots and the colors of its -lut: no -dot and no -color
bad size 0x5: a glow is from 1x1 to 4096x4096
```

### dgx morph

```
dgx morph new from to ?-font font? ?-by order|cells|strokes|life? ?-joined? ?-radius n? ?-merge? ?-mergeradius n?
dgx morph picture from to ?-by cells|life? ?-radius n? ?-merge? ?-mergeradius n?
dgx morph draw screen x y morph t ?-scale n? ?-color color? ?-dot n? ?-width n? ?-stagger n? ?-soft?
dgx morph size morph ?-scale n? ?-dot n? ?-width n?
```

One text turning into another, letter by letter and frame by frame. `dgx morph new` plans
the morph and returns its reference; `dgx morph draw` draws the frame at
the time `t`, from 0, the text `from`, to 1, the text `to`. The script gives
the time, so it chooses how long a morph lasts and how it speeds up and
slows down. The commands need `DGX_ENABLE_MORPH`.

```tcl
set time [dgx morph new 12:59 13:00]
lassign [dgx morph size $time -scale 5] left top width height
set frame [dgx vscreen new $width $height]
set start [clock milliseconds]
while 1 {
    set t [expr {([clock milliseconds] - $start) / 700.0}]
    dgx fill $frame 0
    dgx morph draw $frame [expr {-$left}] [expr {-$top}] $time $t -scale 5 -color 0xffc040 -stagger 0.3
    dgx vscreen copy $frame &screen 20 60
    if {$t >= 1} break
    after 20
}
```

The first character of `from` turns into the first of `to`, the second into
the second, and so on; on its way each moves from its place in the one text
to its place in the other. A space or a character past the end of the
shorter text is nothing: the other one appears out of it, or goes into it.
Either text may be `{}`. The font is the one
named `&font` unless `-font` names another. `-by` tells what goes into
what:

| `-by` | How the character changes |
| --- | --- |
| `order` | dot by dot in the order the font lists them, so a font made for it, as CasusDotView, turns stroke into stroke; for a font of dots or pixels, and what it takes without `-by` |
| `cells` | dots both characters have stay where they are; each new dot flies in from the nearest one that is free, and those left over fade |
| `life` | as in the Game of Life: each new dot comes out of all its neighbors among the old ones; for a font of dots or pixels |
| `strokes` | the strokes of a handwritten font bend into those of the other character; the only way for such a font |

Two options tell more of the dots of `cells` and `life`:

- `-radius n` keeps the dots of `cells` from flying far: a new dot with no
  free one within `n` cells comes from the middle. 0, the default, is any
  distance.
- `-merge` makes the dots left over fly into the nearest dot of the new
  picture and go out there, instead of fading where they are; with
  `-mergeradius n` only into one within `n` cells.

`dgx morph picture` makes the same of pictures: `from` and `to` are screens
that give their pixels back, as those of [`dgx vscreen new`](#dgx-vscreen-new),
and every pixel that is not black is a dot. Either may be `{}`, for nothing.
The screens may be of different sizes and are not needed once the morph is
made. `x y` of `dgx morph draw` is then the top left corner of the picture,
and `-scale` the pixels in a pixel of it. Small pictures are meant, such as
icons of 16x16 or 32x32: the time to plan grows quickly with the number of
dots. Without `-by` it is `cells`.

```tcl
set play  [dgx vscreen new 16 16 -bits 8]
dgx triangle $play 3 1 3 14 14 7 0xffffff -fill
set pause [dgx vscreen new 16 16 -bits 8]
dgx rect $pause 2 1 4 14 0xffffff -fill
dgx rect $pause 10 1 4 14 0xffffff -fill
set m [dgx morph picture $play $pause -merge]
```

`-joined` joins the letters of a handwritten font that has connections for
them, as in [`dgx writing`](#dgx-writing).

`x y` is where the text starts on its base line, as in
[`dgx text draw`](#dgx-text-draw), so at `t` 0 and 1 it stands where
`dgx text draw`, or `dgx writing draw`, puts it. The options of
`dgx morph draw`:

| Option | What it does |
| --- | --- |
| `-scale n` | pixels in a dot of the font, a whole number from 1 to 255; for a handwritten font, pixels in a cell of its grid, as a rule a fraction such as `0.4`. 1 by default |
| `-color color` | the color, white by default |
| `-dot n` | the diameter of the round dots in pixels, up to 255; as wide as `-scale` by default |
| `-width n` | the thickness of the pen of a handwritten font, 1 pixel by default |
| `-stagger n` | how much later each next letter starts, in parts of the time one letter takes, from 0 to 100; 0, all at once, by default |
| `-soft` | the pen of a handwritten font with a soft edge, on a screen in memory of 8 bits, as in [`dgx writing`](#dgx-writing) |

- With `-stagger` the letters change one after another, and the last one ends
  at `t` 1. Those that stay as they are take no turn: in `12:59` into
  `13:00` with `-stagger 0.5` three digits change, and the whole takes twice
  the time of one. With 1 each letter waits for the one before it.
- `dgx morph size` gives `{left top width height}` of the rectangle no frame
  leaves, counted from `x y`, with the same `-scale`, `-dot` and `-width`:
  the size of a screen for the frames. Two texts of nothing give `0 0 0 0`.
- A frame erases nothing: clear its place first, as above, on a screen in
  memory, so that the display does not flicker.
- The round dots are drawn on a screen in memory of 8, 16, 18 or 24 bits, or
  into a glow of [`dgx glow`](#dgx-glow).
  Their edges go to black, so they look right on a black ground. On a screen
  of 8 bits a dot is its brightness, and `-lut` of
  [`dgx vscreen copy`](#dgx-vscreen-copy) gives it any colors. Strokes are
  drawn on any screen.
- A `t` below 0 is 0 and one above 1 is 1. The morph moves evenly;
  `smoothstep($t)` of [expr](#expr) makes it start and stop gently.
- A morph may be drawn many times and in several places. It is let go with
  the last value that refers to it, takes its memory from the common heap,
  and does not need the font once it is made. `12:59` into `13:00` takes
  0.8 to 1.1 KB, a date of ten characters 1.4 to 2.1 KB; for a handwritten
  font `dgx morph new` needs twice as much while it works.

Errors when the command runs:

```
a handwritten font has no dots: its characters morph -by strokes
the font has no strokes: its characters morph -by order, -by cells, or -by life
pictures morph -by cells or -by life
-radius is for a morph -by cells
-merge is for a morph -by cells or -by life
-mergeradius goes with -merge
bad scale 2.5: must be a whole number from 1 to 255 for a morph of dots
-width is for a morph of strokes: the size of the dots is -dot
-joined is for a handwritten font
bad stagger -1.0: must be from 0 to 100
a morph of dots is drawn on a screen in memory of 8, 16, 18, or 24 bits
no memory for a morph
```

Without `DGX_ENABLE_MORPH` a script that calls `dgx morph` does not build.

## The romfs commands

The `romfs` set reads the files of a pack: a directory the build packs into
one file and writes to a partition of the flash, see
[A pack of files in a partition](romfs-en.md). From it a script takes
pictures and fonts for the commands `dgx`, texts and bytes. A firmware gets
the set when its scripts call one of its commands, and holds nothing of it
otherwise; how a program adds it and lends a pack is in
[C API: The romfs set](tcl-c-api-en.md#the-romfs-set).

- **A pack** is a reference, see [Values](#values), which the program lends
  under a name such as `&res`. The commands only read it.
- **A path** is names divided by `/`, from the root of the pack:
  `texts/help.txt`. It is case-sensitive. The files the build makes lie in
  `pictures/`, `fonts/` and `tcl/`, under the names of their needs:
  `dgx_image_need(sun ... ROMFS res)` is `pictures/sun.dgxi`.

```tcl
set title [romfs font &res fonts/title.dgxf]
set sun   [romfs picture &res pictures/sun.dgxi]
dgx fill &screen 0x0a1430
dgx image draw &screen 10 10 $sun
dgx text draw &screen 60 40 [string trim [romfs read &res texts/hello.txt]] -font $title -color 0xffc828 -bg 0x0a1430
```

Two errors are common to all six commands:

```
bad path "texts/../hello.txt"
can't read "texts/help.txt": ESP_ERR_INVALID_CRC
```

`bad path` is a path with `.`, `..` or an empty name in it, one longer than
255 bytes or one with a zero byte. `can't read` is a damaged pack, one whose
bytes cannot be read, or one the program has not opened, and names the cause:
for the last it is `the pack is not open`. The others depend on the command:

```
"texts/helo.txt" is not in the pack
"texts" is a directory
"settings.txt" is not a directory
```

- If nothing is at the path, every command gives the first of them, except
  `romfs exists`, which returns 0.
- `romfs picture`, `romfs font`, `romfs jpeg`, `romfs read` and `romfs size` need a file, and
  give the second if a directory is there.
- `romfs list` needs a directory, and gives the third if a file is there.

The `-errorcode` of each is the name and the number of the error in ESP-IDF,
`ESP_ERR ESP_ERR_NOT_FOUND 261` if nothing is at the path.

[romfs_demo](../examples/romfs_demo) is a whole script of this kind, on the CYD.

### romfs picture

```
romfs picture pack path
```

Returns the file of pictures at the path, a `.dgxi` file, as a reference for
`dgx image draw` and the other commands `dgx image`. The picture is let go
with the last value that refers to it, so a script that draws one again and
again keeps it in a variable.

Its pixels stay in the flash, and only a small record is taken from the
drawing memory; without that memory it is the error
`no memory for the picture "pictures/sun.dgxi": the program gives it by dgx_tcl_draw_memory()`.
From a pack that is not mapped into the address space, a file of an SD card
for example, the whole file is read into the drawing memory. A file of
another kind is `"texts/hello.txt" is not a file of pictures DGX reads`.

### romfs font

```
romfs font pack path
```

Returns the font at the path, a `.dgxf` file, as a reference for `-font` of
`dgx text draw`, `dgx text size` and `dgx chart axis`. Its memory is that of
[romfs picture](#romfs-picture), and it is let go in the same way; a font that
a chart draws its axis with stays as long as the chart has it. A file of
another kind is `"texts/hello.txt" is not a font file DGX reads`.

The font has the letters its need asked for. A script that shows texts of the
pack needs a font made with them: the need names those files after `TEXTS`.

### romfs jpeg

```
romfs jpeg pack path
```

Returns the JPEG picture at the path as a reference for
[`dgx jpeg`](#dgx-jpeg). Its memory is that of
[romfs picture](#romfs-picture), and it is let go in the same way. A file of
another kind is `"texts/hello.txt" is not a JPEG picture`.

### romfs read

```
romfs read pack path ?-bytes?
```

Returns the whole file as a string, as it is, with the newline at its end if it
has one. The text must be UTF-8. With `-bytes` it returns the bytes of any
file as a [byte string](#byte-strings).

```tcl
foreach line [split [string trimright [romfs read &res settings.txt]] \n] {
    lassign [split $line =] name value
    dict set settings $name $value
}
```

The value takes its room in the memory of the interpreter. Bytes that are not
text, without `-bytes`, are the error
`"pictures/sun.dgxi" is not UTF-8 text: -bytes gives its bytes`.

### romfs list

```
romfs list pack ?path?
```

Returns the names in a directory of the pack, in the root without a path, as a
list. The name of a directory ends in `/`. The names of a pack made by the build
come sorted by their bytes, capitals before small letters.

```tcl
puts [romfs list &res]          ;# fonts/ pictures/ settings.txt tcl/ texts/
foreach name [romfs list &res texts] {
    puts "$name: [romfs size &res texts/$name] bytes"
}
```

The path of a file is the error `"settings.txt" is not a directory`.

### romfs exists

```
romfs exists pack path
```

Returns 1 if the pack has a file or a directory at the path, else 0. A bad path
is an error here too.

### romfs size

```
romfs size pack path
```

Returns the size of a file in bytes. A directory is the error
`"texts" is a directory`.

## The vector commands

A vector is an array of numbers or colors of one type and a fixed length: the
cells of a picture, the samples of a sound, the colors of a strip of LEDs. A
list takes 8 bytes an element, a vector of `uint8` one, and a command works on
all its elements at once. A firmware gets the set when its scripts call one of
its commands, and holds nothing of it otherwise; how a program lends an array
of its own and takes a vector in a command in C is in
[C API: The vector set](tcl-c-api-en.md#the-vector-set). When a vector is the
right choice, and how to write fast expressions for it, is told in
[Vectors in Tcl](tcl-vectors-en.md).

```tcl
set cells [vector new uint8 1000]
vector fill $cells 0 -random 255
vector set $cells 0 {10 20 30}
puts [vector get $cells 1]          ;# 20
puts [vector get $cells 0 3]        ;# 10 20 30
set head [vector part $cells 0 3]   ;# the same three numbers, not a copy
vector fill $head 7
puts [vector get $cells 0 3]        ;# 7 7 7
```

A vector is a reference, see [Values](#values): two variables with the same
reference lead to one vector, and the memory is given back with the last value
that refers to it. Like a screen, it can have a name, `&cells`, and then it
stays until `vector destroy`.

| Type | Bytes | An element |
| --- | --- | --- |
| `int8` | 1 | an integer from -128 to 127 |
| `uint8` | 1 | an integer from 0 to 255 |
| `int16` | 2 | an integer from -32768 to 32767 |
| `uint16` | 2 | an integer from 0 to 65535 |
| `int32` | 4 | an integer from -2147483648 to 2147483647 |
| `float` | 4 | a number with a fraction |
| `uint1` | 1/8 | 0 or 1, eight in a byte, the first one in its high bit |
| `uint4` | 1/2 | an integer from 0 to 15, two in a byte, the first one in its high half |
| `rgb565` | 2 | a color `0xRRGGBB`, kept as RGB565: 5 bits of red, 6 of green, 5 of blue |
| `rgb888` | 3 | a color `0xRRGGBB` |

- A number that does not fit the type is not an error: the low bits of it are
  kept, as C does it. 256 in a vector of `uint8` is 0, and -1 is 255; in one
  of `uint1` every even number is 0, so write `$n != 0` where that is meant.
- A color must be from 0 to `0xffffff`. One of `rgb565` is read back with the
  bits it has kept, the high ones repeated below: `0x808080` as `0x848284`.
- The places are checked, once a command. An index is counted from 0:
  `bad index 5: must be from 0 to 4`,
  `3 elements from the index 3 on do not fit a vector of 5`.
- A vector the program lends may be constant. A command that would change it is
  the error `the vector is constant`.

### The elements of a vector

`$v(5)` is an element of the vector in the variable `v`, `$v($x,$y)` one of a
vector of rows, and `set` and `incr` write one:

```tcl
set field [vector new uint8 {64 32}]
set x 10
set y 5
set field($x,$y) 200
incr field($x,$y) 5
puts $field($x,$y)                      ;# 205
puts $field(330)                        ;# 205: 5 * 64 + 10
puts [expr {$field($x-1,$y) + $field($x+1,$y)}]    ;# 0
puts [expr {$field($x,$y-9) ?? 255}]    ;# 255: there is no such row
```

- An index is an integer or a variable, with one more added or subtracted, as
  in `$v($i)`, `$v(end)` not among them: `$i`, `$i+1`, `$i-$n`, `3-$i`.
  `$(...)` takes any expression, `$v($($i * 2 + 1))`. Two indices, with a comma
  between, are the place in the row and the row.
- A place outside the vector is an error,
  `can't read "field(10,-4)": outside the vector of {64 32}`. In an expression
  `??` after an element gives a value for such a place. It binds tighter than
  every operator: `$v($i) ?? 1 + 2` is `($v($i) ?? 1) + 2`.
- The variable keeps the reference, so writing an element changes the vector
  for everyone who has it, and runs no `trace` of the variable.
- `append`, `lappend` and `unset` do not work on an element.

In a procedure, on an ESP32 at 240 MHz, `$v($i)`, `set v($i) 5` and `incr v($i)`
take 0.3 µs each, as `[lindex $l $i]` does, and `$v($x-1,$y) ?? 0` 0.5 µs; a
color takes 0.2 to 0.3 µs more. The commands on
a whole vector do without this cost: a thousand elements of `uint8` are copied
to a vector of `int16` in 22 µs, [`vector for`](#vector-for) computes them,
and [`vector reduce`](#vector-reduce) adds them up.

### vector new

```
vector new ?name? type size ?-memory memory?
```

Returns a new vector, all its elements zero. The size is their count, or
`{width height}` for a vector of rows, a field of cells or a picture. The
elements of one lie row by row, and an index goes over them in that order: the
one at x, y has the index `y * width + x`.

| `-memory` | Where the elements lie |
| --- | --- |
| `heap` | the common heap, as `malloc()` takes it; the default |
| `internal` | the internal RAM |
| `dma` | RAM the DMA of the chip reads and writes |
| `psram` | the external RAM |

The elements never lie elsewhere than asked: if there is no such memory, or not
enough of it, it is an error, `no memory in psram for a vector of 1000 bytes`.
They are not taken from the memory of the interpreter.

### vector part

```
vector part ?name? vector from size
```

Returns a piece of a vector as a vector of its own: the same numbers, not a copy, so what is written through one is read through the
other. The commands below that work on a whole vector work on a piece of it in
this way. The elements stay while a part of them does, also after
`vector destroy` of the vector.

| `from` | `size` | The piece |
| --- | --- | --- |
| an index | a count | as many elements from the index on |
| `{x y}` | `{width height}` | a rectangle of a vector of rows |
| `{x y}` | a count | elements from the place on, row after row |
| an index | `{width height}` | the elements from the index on, seen as rows |

```tcl
set field [vector new uint8 {64 32}]
set bottom [vector part $field {0 31} {64 1}]   ;# the last row
vector fill $bottom 255
set middle [vector part $field {16 8} {32 16}]
vector fill $middle 100
```

The rows of a rectangle narrower than its vector do not touch, and the commands
skip what lies between them. A piece that would run over such a gap is the error
`2 elements from the index 1 on do not lie together`. A command in C that takes
the elements as one array refuses such a rectangle:
`the rows of the vector do not lie together`.

Making a part takes longer than using it, 0.1 ms on an ESP32 at 240 MHz: a
script that needs the same one again and again keeps it in a variable.

### vector size

```
vector size vector
```

Returns the number of the elements, or `{width height}` of a vector of rows.

### vector get

```
vector get vector ?index? ?count?
```

Returns the element at the index; with a count, a list of as many elements from
the index on; without an index, a list of all.

### vector set

```
vector set vector index values
```

Writes a number at the index, or the numbers of a list from the index on. If a
word of the list is not a number, the vector stays as it was.

```tcl
vector set $v 5 [expr {$a + $b}]
vector set $v 0 {1 2 3}
```

### vector fill

```
vector fill vector value ?-to value? ?-random value?
```

Writes the value to every element.

- With `-to` the elements go evenly from the first value to the second, both
  ends exact and those between rounded to the nearest. A color goes channel by
  channel, so the palette of a flame, black to red to yellow, is two fills:

  ```tcl
  set flame [vector new rgb565 256]
  vector fill [vector part $flame 0 128] 0x000000 -to 0xff0000
  vector fill [vector part $flame 128 128] 0xff0000 -to 0xffff00
  ```
- With `-random` each element is a random number from the one value to the
  other, both included; of a color, each channel by itself. The numbers are
  for pictures and noise, not for keys and passwords.

### vector for

```
vector for vector names expression
```

Computes the expression for every element of the vector and writes the result
there. The names are the variables of the expression that tell the element: one
name is its index, two are its place in the row and its row, in a vector of
rows. Here a flame rises over a field, gets its colors from a palette, and a
sine fills a wave:

```tcl
set next [vector new uint8 {64 32}]
vector for $next {x y} {max(($field($x-1,$y) + $field($x+1,$y) + $field($x,$y) + $field($x,$y+1)) / 4 - 2, 0)}

set flame [vector new rgb565 256]
set picture [vector new rgb565 {64 32}]
vector for $picture {x y} {$flame($next($x,$y))}

set wave [vector new int16 200]
vector for $wave i {round(sin($i * 0.0628) * 1000)}
```

- An element past the edge of its vector is 0; `$field($x-1,$y) ?? 255` gives
  another value. Otherwise elements are written as in
  [The elements of a vector](#the-elements-of-a-vector), and an index may be an
  element itself, which looks a value up in a table.
- The operators, `? :` and the functions are those of `expr`, without the ones
  on strings, `rand()`, `srand()`, `muldiv()` and `int64_t()`. Integers have 32 bits, and a
  result that does not fit keeps its low bits, where `expr` gives the error
  `integer overflow`. A division by 0 is an error only in an element that needs
  its result.
- The result is converted to the type of the vector as `vector copy` converts
  it: a fraction is dropped, so use `round()` where the nearest number is
  wanted.
- What does not depend on the names, `$cool` or `[llength $list]`, is worked
  out once, before the first element. The names are not variables of the
  script: a command in the expression cannot read them, and the error is
  `"x" of "vector for" is known only to its expression, not to a command or a string in it`.
- An element is written before later ones are read, so the expression may read
  the vector it writes only at the same place, `$next($x,$y)`. A neighbor is the
  error `the vector written is read at another element: write to another vector`.
- The names and the expression are written in the call itself, in braces, and
  compiled with the script.

On an ESP32 at 240 MHz the line of the flame above takes 1.1 ms for a field of
362 x 10 cells. The same by two loops of `for`, element by element, takes 13 ms.

An ESP32-S3, an ESP32-P4 and an ESP32-S31 have vector instructions, which work
on 4 or 8 elements at once. `vector for` and `vector reduce` use them by
themselves where that is faster: from about 1000 elements on, in rows of 32 or
longer. The script stays the same, and so does the result, to the last bit.
Eight elements are done at once when every number on the way fits in 16 bits, as
in the line of the flame with its `uint8` cells, and four when it does not.
Floats, `%`, a value looked up in a table, a sum of `int32` elements that might
not fit in 32 bits, and a division other than that of small numbers by a
constant are worked out one element at a time, as on the other chips. The line
of the flame takes 0.27 ms instead of 0.91 ms on an ESP32-S3 at 240 MHz, 0.16 ms
instead of 0.46 ms on an ESP32-P4 at 400 MHz, and 0.24 ms instead of 0.64 ms on
an ESP32-S31 at 320 MHz.

Before the first element an expression has to be prepared, which for a short
vector takes longer than the elements do. A script that draws frames calls the
same lines again and again, so from the second call on `vector for` and
`vector reduce` use what they prepared before: 100 elements then take 0.05 ms
instead of 0.2 ms on an ESP32-S3, and 0.09 ms instead of 0.2 ms on an ESP32.
The vectors may be others than before, as those a procedure makes for itself in
every frame, as long as each has the size and the type of the one in its place:
that takes 0.07 ms and 0.11 ms. This takes 0.2 to 0.9 KB of RAM for an
expression and 4 KB at most in an interpreter. The memory stays in use when the
vectors are destroyed, for others to come, until another expression needs it or
the interpreter ends. A number that is another one at every call, as `$t` in
`sin($x * 0.1 + $t)`, is only written into what is there. The expression is
still prepared anew when such a number goes from a whole one to a fraction or
back. The vector instructions above are chosen by how great the whole numbers
get, so with them it is also prepared anew when a number leaves the range it
has had so far: for one that counts from 0 to 1000 that is ten times in all.

### vector reduce

```
vector reduce vector names start expression
```

Goes over the elements of the vector and gives one value: a sum, the largest
element, a count, a checksum. The first name is the accumulator. It begins as
the start, and after each element it is the value of the expression; the last
one is the result. The names after it tell the element as in
[`vector for`](#vector-for): one is its index, two are its place in the row and
its row.

```tcl
set level [vector new int16 100]
vector for $level i {($i * 37) % 101 - 20}

set sum     [vector reduce $level {s i} 0 {$s + $level($i)}]
set highest [vector reduce $level {m i} $level(0) {max($m, $level($i))}]
set above   [vector reduce $level {n i} 0 {$n + ($level($i) > 50)}]
set where   [vector reduce $level {m i} 0 {$level($i) > $level($m) ? $i : $m}]
set smooth  [vector reduce $level {s i} 0.0 {$s * 0.9 + $level($i) * 0.1}]

set field [vector new uint8 {64 32}]
set lit   [vector reduce $field {n x y} 0 {$n + ($field($x,$y) != 0)}]
```

- The expression is that of `vector for`, with the same rules for elements past
  the edge, for integers and for the names. It may read any vectors, the one
  gone over at any element.
- The accumulator is a float from the first element on when the start or the
  value of the expression is one, and an integer of 32 bits otherwise. A float
  has some seven digits: a long sum of small numbers is more exact in integers.
- The elements come row by row, from the first to the last.

An expression that adds one thing to the accumulator, subtracts it, multiplies
by it, or takes `&`, `|`, `^`, `min()` or `max()` of both is the quickest: a
sum of 1000 elements takes 0.12 ms on an ESP32 at 240 MHz, and a loop of `for`
0.9 ms. Any other one is worked out element by element: the line with `smooth`
takes 0.77 ms for 1000 elements, its loop 1.3 ms. The line with `where` takes 1.4
ms, and its loop is faster, 1.15 ms. A call takes some 0.05 ms besides, so for a
few elements a loop does as well.

### vector copy

```
vector copy source to
```

Copies the elements to another vector with as many of them; if both have rows,
the rows must be as long, `cannot copy {2 3} elements to a vector of {3 2}`. A
rectangle is so taken out of a picture and put into another. The types may
differ, and the numbers are then converted as C converts them: a fraction is
dropped, and of a number too large for the type the low bits are kept. Colors
are copied to colors of either type, but not to numbers.

A vector may be copied over itself, by two parts that overlap: the result is
that of a copy through a memory apart. So a history moves by one place:

```tcl
vector copy [vector part $history 1 99] [vector part $history 0 99]
vector set $history 99 $now
```

### vector destroy

```
vector destroy vector
```

Destroys the vector: its name is free, and the other values with the reference
lead nowhere. The memory is given back at once, or with the last part of the
vector, or when a transfer that uses it ends. A vector the program lends cannot
be destroyed.

## The esp_log commands

The `esp_log` set writes to the log of ESP-IDF, the one `ESP_LOGI()` of a
program in C writes to: with the time, the letter of the level and the
tag, in color where the build has it, and under the same levels. A
firmware gets the set when its scripts call one of its commands, and holds
nothing of it otherwise; see
[C API: The esp_log set](tcl-c-api-en.md#the-esp_log-set). `dgx_tclsh` has
it too, and prints the same lines without color.

### esp_log info

```
esp_log error tag format ?arg ...?
esp_log warn tag format ?arg ...?
esp_log info tag format ?arg ...?
esp_log debug tag format ?arg ...?
esp_log verbose tag format ?arg ...?
```

Writes a line to the log at the level the command is named by. The text is
made of `format` and the words after it as [`format`](#format) makes it, so
a percent sign is written `%%`. The result is the empty string.

```tcl
set frames 7
set draw_time 123456
esp_log info clock "flip: %d frames, %.1f ms each" $frames [expr {$draw_time / 1000.0 / $frames}]
esp_log debug clock "time %d" $draw_time
```

```
I (1234) clock: flip: 7 frames, 17.6 ms each
```

- The second line is not written: the level of a tag is `info` until it is
  set, or what the build says, `CONFIG_LOG_DEFAULT_LEVEL`.
- When the level of the tag keeps the line out, its text is not made, and
  an error in `format` is not found. The words of the command are worked
  out all the same, unlike the arguments of `ESP_LOGD()`. Where that takes
  long, put the call under a constant,
  `if {$DEBUG} {esp_log debug clock [report]}`: after
  [`const DEBUG 0`](#const) the compiler leaves it out.
- Levels above `CONFIG_LOG_MAXIMUM_LEVEL` are never written, as in C.
- Each new tag takes the bytes of its name, and some more, for good. A tag
  names a part of the program; put numbers into the text.

### esp_log level

```
esp_log level tag level
```

Sets the level of a tag: `none`, `error`, `warn`, `info`, `debug` or
`verbose`. Lines above it are not written. The tag `*` stands for all of
them and takes away the levels set before. It is `esp_log_level_set()`, so
it works on the lines a program in C writes under that tag too.

```tcl
esp_log level * warn
esp_log level clock debug
esp_log info wifi "not written"
esp_log debug clock "written"
```

```
D (1234) clock: written
```

Lines of `debug` and `verbose` need `CONFIG_LOG_MAXIMUM_LEVEL` of the
firmware to be that high; it is `info` unless the program raises it.

## What is left out

The parts of Tcl 8.6 that DGX does not have, and why. A script that uses
one gets an error, at build time or when it runs, never another result.

| Left out | Why |
| --- | --- |
| namespaces, `namespace`, `variable` | their rules for finding a name are a common trap: a name can resolve in another namespace than the author of the script meant. Commands of a library differ by their first word instead: `gpio set`, `adc read` |
| of TclOO: `oo::objdefine`, `mixin`, `filter`, `forward`, a second base, a class made or changed while the scripts run, `self` with `call`, `caller`, `filter`, `namespace` and `target` | the classes of a module are known when it is built, which lets the build check every call of a method and the firmware keep only what runs them; see [Classes and objects](#classes-and-objects) |
| `regexp`, `regsub`, `lsearch -regexp`, `switch -regexp` | a regular expression engine is large; `string match`, `string map`, `split` and `scan` do the usual work |
| files, sockets and channels: `open`, `close`, `gets`, `read`, `seek`, `tell`, `eof`, `flush`, `chan`, `fconfigure`, `fcopy`, `fileevent`, `fblocked`, `socket`, `file`, `glob`, `cd`, `pwd`; `exec`, `pid` | storage and the network belong to the program, which offers them as commands of its own; the files of a pack in the flash are read by [`romfs read`](#romfs-read); [DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra) has TCP and UDP sockets and clients of HTTP, MQTT and WebSocket as classes, not as channels; a microcontroller has no processes to `exec` and no process id. `puts` writes to the output function the program gives, see [puts](#puts) |
| `trace` of commands and of their execution, of reads, of local variables and of fields; `trace variable`, `trace vdelete`, `trace vinfo` | not in this version; traces of writes and of `unset` of global variables are there, see [Variables](#variables), and a C program that watches a global variable with `dgx_tcl_watch()` hears of every write at once |
| arrays with any keys, `array` | a dictionary does their work and is a value that can be passed and returned, which an array is not; a structure takes the place of an array with fixed elements. `set b(x) 2` is the error `can't set "b(x)": no such variable (DGX has no arrays, use a dict or a list)`, where Tcl makes an array |
| `subst`, `apply` | not in this version |
| without the compiler on the chip: `eval` or `uplevel` of a text that is not a list, `expr` without braces, a body or a condition from a variable | they compile text made while the script runs, and such a firmware holds only the bytecode made at build time; `eval` and `uplevel` of a list run it as one command. See [Evaluating text](#evaluating-text) |
| in the code of a module: a procedure or a structure named by a substitution, `{*}` in a command compiled into the bytecode, the patterns and bodies of `switch` from a substitution, an option of `switch` from a substitution | the compiler lays these commands out when the module is built. Text compiled on the chip takes all but the last, as Tcl does. The string of `switch` from a substitution is always the string: when it begins with `-` and Tcl would read it as an option, it is an error when it runs, Tcl's own or `switch reads "-nocase" as an option: write -- before a string that may begin with -`. `--` before the string avoids it |
| `dict with`, `dict update` | they make variables named after keys known only when the script runs, while the compiler gives every local variable its place at build time |
| `dict filter`, `dict map`, `dict info` | not in this version |
| `coroutine`, `yield`, `yieldto` | pauses and light contexts do the work: a script waits with `after` or with a command of the program |
| `after idle`, `after info`, `vwait`, `update` | the interpreter has no idle time of its own to wait for: the program runs the scripts when it calls `dgx_tcl_step()`; `after info` is not in this version |
| `lsort -command`, `string wordstart`, `string wordend`, the classes of `string is` beyond the nine of [string is](#string-is), the subcommands of `info` beyond those of [Procedures](#procedures) | not in this version |
| `interp` | a program that wants a second interpreter makes one in C |
| `load`, `unload` | a microcontroller loads no libraries while it runs: commands written in C are linked into the firmware, and their file of descriptions tells the build of them |
| `unknown` | a call of a command that does not exist stops the build, or the compilation of text on the chip. A name that comes only while the script runs, as in `eval` of a list, is the error `invalid command name "nosuch"`; a procedure named `unknown` is not called |
| `exit` | the interpreter runs in a task of the program and does not end it: a script ends with its body, and the program ends the interpreter with `dgx_tcl_deinit()` |
| `time`, `history`, `zlib` | not in this version |
| `package`, `source` | the scripts of a module are compiled together; a procedure of another file of the module, or of a library, is known at build time |
| `encoding` | strings are UTF-8 only; data in bytes are byte strings, see [Byte strings](#byte-strings) and [binary](#binary) |
| `clock` | the interpreter knows only the time since the start, and a `clock seconds` that gave it instead of the time since 1970 would mislead code written for Tcl. The time of day comes from an extension that knows it, such as the [`clock`](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README.md#system-clock) of DGX Tcl Extra, set by SNTP |
| integers wider than 64 bits, `double` | integers have 32 bits, and 64 where the script asks for them, see [Integers of 64 bits](#integers-of-64-bits); a `double` is done in software on most of them; `double()`, or `float()`, gives a `float` |

## Differences from Tcl 8.6

These twenty-four, and no others. What this reference leaves out is an error
in DGX, never another result: a script that runs in DGX without an error
gives the same result in `tclsh` 8.6.

1. Integers have 32 bits, and overflow is an error. Floats are C `float`,
   which sets their precision and their text. A negative integer in
   `format %u %x %X %o %b` is written with 32 bits: `format %x -1` is
   `ffffffff`, where Tcl 8.6 writes 64, `ffffffffffffffff`. `scan %x %o
   %b %u` reads up to 32 bits without a sign and gives the integer of
   those bits: `scan ffffffff %x` is -1, where Tcl 8.6 gives 4294967295.
   See [Values](#values), [format](#format) and
   [scan](#scan).
2. Leading zeros do not make a number octal: `010` is 10 and `08` is 8.
   In Tcl 8.6 `010` is 8 and `08` is an error.
3. There are no namespaces; `::name` is the global name.
4. Built-in commands cannot be redefined or renamed, and `rename` renames
   only procedures: a command written in C, a structure, a class, an
   object or the path of an instance is the error
   `can't rename "x": only procedures can be renamed`. See
   [Procedures](#procedures).
5. `$p(x)` reads a field of a structure held as a value in a variable,
   see [struct](#struct). In Tcl it is the error
   `can't read "p(x)": variable isn't array`. In the same way `$v(5)` and
   `$v($x,$y)` read an element of a vector, `$l(0)` one of a list,
   `$l(0.x)` a field of that element, see [Paths](#paths), and `??` after one in an
   expression gives a value past the edge, see
   [The elements of a vector](#the-elements-of-a-vector).
6. Some errors that Tcl finds when the script runs are found at build time
   here, see [Errors found at build time](#errors-found-at-build-time), and
   in text compiled on the chip when it is compiled, before any of it
   runs. An error in the text of `eval` is an error of `eval`, even in a
   part that would not run. Tcl compiles the words of `eval` when `eval`
   runs, braced words too: a syntax error in `eval {...}` stops the build
   of the module here, and a line of the console before it runs, where in
   Tcl it is an error of `eval` when it runs. The script of `uplevel` goes
   the same way. When Tcl gives such an error too, its `-errorcode` is
   Tcl's. See [Evaluating text](#evaluating-text).
7. `after ms` and the other waits pause the script, not the whole
   program. See [Time and events](#time-and-events).
8. A character above U+FFFF is one character, as in Tcl 9; in Tcl 8.6 it
   is two. `\U0001F600` gives the character itself, where Tcl 8.6 gives
   U+FFFD, and so does a pair of surrogates written as two `\u`
   sequences, `\uD83D\uDE00`, which stays two characters in Tcl 8.6.
   `string bytelength` counts the bytes of UTF-8, where Tcl 8.6
   counts those of its own form, two for U+0000.
9. The bit shifts `<<<` and `>>>`, whose operands are 32 bits without a
   sign. Tcl has no such operators. See
   [Expressions](#expressions).
10. `after next ms`, a pause counted from the last deadline of the
    script. Tcl has no such form. See
    [Time and events](#time-and-events).
11. `<`, `>`, `<=` and `>=` compare numbers only, and an operand that is
    not a number is an error. In Tcl 8.6 they order two strings when
    either is not a number. See [Values](#values).
12. `lt`, `gt`, `le` and `ge` compare strings by their order, as in Tcl 9.
    Tcl 8.6 has no such operators.
13. A name that begins with `&` is a reference, a value: `proc &f` and
    `struct &f` are build errors. Tcl takes any name for a procedure. See
    [Values](#values).
14. A name that begins with a dot is the path of an instance, as Tk names
    a widget: `proc .x` and `struct .x` are build errors. Tcl takes any
    name for a procedure. See
    [C API: Instances](tcl-c-api-en.md#instances).
15. The classes of TclOO are made with the module, see
    [Classes and objects](#classes-and-objects). The objects of a class no
    script makes are the owners of light contexts and of calls from C,
    which the program gives. The variables such a class declares are
    fields of the owner, integers of 32 bits or read-only fields, not
    variables of Tcl the object keeps; its constructor gives their first
    values for the program and runs no code; a class below begins with the
    values of its base. The chain of calls of an error names a method of
    such a class as a procedure, `(procedure "rest" line 3)`, where TclOO
    writes `(class "::guard" method "rest" line 3)`. `next` and `self` in
    such a class, `oo::objdefine`, `mixin`, `filter`, `forward` and a
    second base are build errors.
16. The objects a script makes are named without `::`: `new` gives
    `counter#1`, where TclOO gives `::oo::Obj12`, `create` gives the name
    as written, `total`, where TclOO gives `::total`, and the chain of
    calls names the class so, `(class "counter" method "inc" line 1)`.
    `create` takes a name of letters, digits and `_` alone. A class is not
    an object: it has `new` and `create` and no `destroy`. A class with no
    constructor takes no arguments, where TclOO lets them go. `rename`
    takes no object, and a procedure takes no object's name. The variables
    of an object go when it is destroyed, also while a method of it runs,
    where TclOO keeps them until the method ends; and an object whose
    constructor fails goes without its destructor, which TclOO runs. A
    call of a method the object does not have, written as it is,
    `total bogus`, is a build error, as are `next` where no class above
    has what it calls and `tailcall next`, which TclOO finds when they
    run. A base may be defined after the class below it, which TclOO does
    not allow. `self` gives the name as `new` or `create` gave it, and
    takes the words `object`, `class`, `method` and `next` alone;
    `self class` and `self next` name a class as TclOO does, `::counter`.
    `my`, `next` and `self` in a script of `uplevel` whose level is a
    method are errors, where TclOO runs them as those of the method, and
    in text compiled while the scripts run they are commands only with
    the compiler on the chip.
17. `const name value` at the top level of a file declares a constant the
    compiler puts in place of its name, which every procedure of the file
    sees with no `global`, see [const](#const). In Tcl 9 `const` makes a
    variable of its own scope read-only; Tcl 8.6 has no such command. In
    DGX it is a built-in command.
18. `enum name member ...` at the top level of a file names the numbers of
    an enum of a command set written in C, see [enum](#enum). Tcl has no
    such command; in DGX it is a built-in command, and a procedure `enum`
    does not build.
19. The traces of a variable run when the instruction or the command that
    wrote or unset it has ended, not in the middle of it, where Tcl runs
    each as the write is made: a command that writes several variables,
    as `lassign` and `scan` do, has written them all when the first trace
    runs (`lassign` to the local variables of a procedure, its result not
    used, runs each after its write, as Tcl does), and a command that ends with an error runs none, not even those
    of the writes it made before the error. `unset` of a variable with
    traces and no value is such an error: it removes the traces and runs
    none of them. See [Variables](#variables).
20. The `-errorcode` of reading or unsetting a variable with no value in a
    procedure tells, as in Tcl 8.6, whether the variable is a local the
    procedure compiles, `TCL READ VARNAME`, or one found by its name when
    the command runs, `TCL LOOKUP VARNAME name`. The two compilers differ
    in two cases. DGX compiles the words of `eval` written as they are,
    `eval {set x}` or `eval set x`, with the procedure, so the variables
    they name are locals of the procedure, where Tcl finds them by their
    names; and Tcl compiles the variable `lset` names, written as it is,
    which DGX finds by its name unless one index is given. Reading such a variable with no value
    gives the other code. So it is with `lappend` of one value to a
    variable whose value is no list: in a procedure its code is
    `TCL WRITE VARNAME`, the message that of the list, as in Tcl 8.6,
    where Tcl gives the code of the list, `TCL VALUE LIST BRACE`, to
    `eval {lappend x v}` and to `lappend x {*}$l` of one element; at the
    global level it is the code of the list in both.
21. A procedure that ends normally by `return` with options gives them to
    the `catch` or `try` around its call, as in Tcl, and they stay until a
    `catch` or `try` takes them or an error is raised: a `catch` without a
    variable of options leaves them to the next `catch` that ends
    normally, where Tcl clears them as a `catch` begins. See
    [return](#return).
22. A byte string holds characters from U+0000 to U+00FF: a character
    above is the error
    `expected byte sequence but character 1 was 'Ā' (U+000100)`, with the
    `-errorcode` `TCL VALUE BYTES`, in `binary format`, `binary scan`,
    `binary encode` and a word of the kind `bytes` of a command in C,
    where Tcl 8.6 keeps the low byte of the character. The integers of
    `binary` are those of DGX: `binary format` takes one from -2147483648
    to 4294967295, where Tcl takes any and keeps its low bits, and
    `binary scan` gives one from -2147483648 to 2147483647, a field beyond
    them being the error `integer overflow`, where Tcl gives the number. A
    double holds a float: `binary format d 0.1` writes the double of the
    float 0.1, and `binary scan` gives a float of a double, where Tcl
    gives the double; it gives the float of `f` as it is, 0.1, where Tcl
    gives 0.10000000149011612. See [Bytes](#bytes).
23. `$(expression)` is the value of an expression, see
    [$(expression)](#expression). In Tcl it reads an element of an array
    whose name is empty: `$(1 + 2)` is the error
    `can't read "(1 + 2)": no such variable`.
24. The command and the function `int64_t` make an integer of 64 bits, see
    [Integers of 64 bits](#integers-of-64-bits). Tcl has integers of any
    size and needs neither.

## Errors found at build time

The compiler knows the built-in commands, the procedures of the files it
compiles and of the libraries it is given, and the commands of the program
written in C from their descriptions. So these errors stop the build,
with the file and the line, in the form an editor can jump to:

- an error in the text: a brace, a bracket or a quote left open,
  characters after a closing brace or quote (the line is that of the
  opening one);
- an unknown command;
- a wrong number of words of a built-in command, and of a command that has
  a description; for `string` and `dict`, whose subcommands are read when
  they run, a wrong number of the words of the subcommand is an error
  then, as is a misspelt subcommand. When the words of a command written
  in C do not fit and one of them is written as an option is, `-styl`, but
  is no option of the command and no number, the error is
  `bad option "-styl": must be -text or -align`;
- an expression, or a condition of `if`, `while` or `for`, that is not in
  braces and has a substitution in it;
- a body or a script that is not written as it is, and the patterns and
  bodies of `switch` from a substitution, `the patterns and bodies of
  "switch" must be in braces or have no substitution`;
- a name of `proc` or `struct` from a substitution,
  `name of "proc" must have no substitution`;
- `{*}` in a command compiled into the bytecode, such as `if`, `while`,
  `foreach`, `switch`, `expr`, `catch` and `proc`:
  `{*} cannot be used with "if"`. Other commands take it, a command
  called by a name too: `$cmd {*}$words`;
- words of `switch` that do not pair up: the string of `switch` from a
  substitution is the string, never an option, so
  `switch $v A a {puts a} b {puts b}` is the build error
  `extra switch pattern with no body`, where Tcl reads `$v` as an option
  when it begins with `-`;
- a subcommand of `info` that DGX does not have, written as it is:
  `info body is not supported`, and likewise for `info frame`; a word
  that is no subcommand of Tcl's `info` either is an error when the
  command runs, with Tcl's message;
- a number outside 32 bits in an expression, as the amount of `incr`, or
  as a word of the kind `int` of a command written in C;
- a word written as it is of the wrong kind, or not in its list, for a
  command written in C, a word of a reference that is no text of a
  reference among them;
- a subcommand that is not described, an option written without its
  value;
- a callback whose command is unknown, takes no more words, or would get
  a body or an expression;
- an unknown field of a structure of the C program, written as it is:
  `$settings(volum)`, `set settings(volum) 1`, a name given to `scan`,
  `lassign`, `lset`, the commands of `dict` or `upvar`, a word of the
  kind `var`; `info exists settings(volum)` gives 0, as for a structure of
  the script;
- an unknown math function, or one with a wrong number of arguments;
- an operand of `<`, `>`, `<=` or `>=` written as a literal that is not a
  number;
- a command that may take code called by `tailcall`, as listed in
  [Procedures](#procedures);
- a name with `::` inside it; a procedure named as a built-in command, or
  with `&`, as a reference, or with a dot, as a path; a reference called
  as a command, `&back line`; `rename` of a built-in command, a command
  written in C, a structure or the path of an instance, or to a name with
  `&` or a dot (a class or an object given to `rename` is the same error
  when the command runs);
- a path of an instance called as it is that no call of the module or of
  its libraries makes, a subcommand or an option its class does not have,
  and a path the module makes of two classes, see
  [C API: Instances](tcl-c-api-en.md#instances);
- a procedure named as a structure, or a structure named as a procedure,
  of the files or of a library;
- a command described in two description files;
- a constant written, declared twice, or whose value does not fold, and a
  name that is no member of an enum written for a word of its kind, see
  [Constants and enums](#constants-and-enums);
- a class defined otherwise than [Classes and objects](#classes-and-objects)
  allows, `my` of a method its class does not have, a word of the kind
  `method` that names none, a write of a field, and a declaration whose
  words its line `declare` does not take.

```
main.tcl:4: invalid command name "gpio_set"
main.tcl:9: wrong # args: should be "gpio set pin level"
main.tcl:12: bad edge "up": must be rising, falling, or any
main.tcl:15: expected integer but got "two"
main.tcl:20: missing close-brace
main.tcl:31: integer overflow
main.tcl:35: invalid command name "tcl::mathfunc::wide"
main.tcl:40: namespaces are not supported
main.tcl:44: can't use non-numeric string as operand of "<"
main.tcl:48: bad field "volum" of settings: must be volume, brightness, or name
```

A script in braces given to `eval` or `uplevel`, `eval {...}`, is
compiled with the module, and these errors in it stop the build too:
`eval {while $c $b}` is the build error
`body of "while" must be in braces or have no substitution`. Text
compiled on the chip differs in some of them, as Tcl runs it: an unknown
command is an error when the call runs; an expression, a condition, a body
or a script from a substitution is compiled then; and a name of `proc` or
`struct` from a substitution, `{*}` with `if` and the other compiled
commands, and the patterns and bodies of `switch` from a substitution work
there. See [Evaluating text](#evaluating-text). Its
other errors are found when it is compiled, before any of it runs, and are
errors of the command that compiles it.

### Limits

What one module, and one command of a description file, may hold. Past
each limit the build stops with the error shown, with the file and the
line.

| What | At most | Error |
| --- | --- | --- |
| words of a command in a description file, options and flags among them, see [C API: The description file](tcl-c-api-en.md#the-description-file) | 64 | `too many words: a command describes at most 64` |
| words of a method C calls, a line `callback` of a description file | 64 | `too many words: a method C calls takes at most 64` |
| local variables of a [procedure](#proc), its parameters among them | 255 | `too many local variables in a procedure (more than 255)` |
| fields of a [structure](#struct) | 255 | `too many fields in struct "big" (more than 255)` |
| [variables of a class](#variable) | 255 | `variable: too many variables of a class (more than 255)` |
| classes of a module | 16383 | `too many classes in a module (more than 16383)` |
| procedures of a module | 65535 | `too many procedures in a module (more than 65535)` |
| constants declared with [const](#const), and those the description files give: their lines `const` and the members a `CONSTANTS` file gives an [enum](#enum) | 65535 | `too many constants (more than 65535)` |
| constants of a module: the values its code holds | 65535 | `too many constants in a module (more than 65535)` |
| names of a module: the commands and global variables it names | 65535 | `too many names in a module (more than 65535)` |
| blocks of code of a module: the script of each file, the body of each procedure, and each body, script or expression it gives a command written in C | 65535 | `too many blocks in a module (more than 65535)` |
| bytes of code of one block | 65535 | `code of a block is longer than 65535 bytes` |
| commands of one block | 65535 | `too many commands in a block (more than 65535)` |

### Errors of classes

The errors of the definitions of classes and of the classes of owners.
All but the last three are found at build time.

| Error | Cause |
| --- | --- |
| `oo::class stands only at the top level of a file` | `oo::class create` or `oo::define` in a procedure, a body or brackets |
| `oo::class is not taken in a line: a class is defined in a file, which is compiled whole` | `oo::class create` in a line of the console or of `dgx_tclsh`; `oo::define is not taken in a line: …` likewise |
| `oo::class is not taken in text compiled while the scripts run: a class is defined in a file, which is compiled whole` | `oo::class create` in other text compiled while the scripts run: of `eval`, of `uplevel`, a script of `after` made at run time; `oo::define` likewise |
| `oo::class new is not taken: a class of a module has a name, oo::class create name` | `oo::class new` |
| `can't create object "kid": command already exists with that name` | a second class of the name, or a command of the name |
| `kid does not refer to an object` | `oo::define` of a class no `oo::class create` above makes |
| `superclass: "kid" is no class of the module` | a base that is no class |
| `superclass: class "kid" would be a base of itself` | a cycle of bases |
| `superclass: a class has one base: superclass name` | two names after `superclass` |
| `mixin is not taken: a class of a module is defined by superclass, variable, constructor, destructor, method, export and unexport` | `mixin`, `filter`, `forward` and the other definitions of TclOO |
| `oo::objdefine is not taken: an object has the methods of its class alone` | `oo::objdefine` |
| `method: destroy is the method every object a script makes has, which no class defines` | `method destroy` |
| `my stands only in a method of a class` | `my` in a procedure, at the global level, or in a script of `after` |
| `my: "jump" is no method of its class` | `my` of a method the class and its bases do not have |
| `my: the name of the method is written as it is` | `my` with a name from a substitution |
| `tailcall my stands where the method ends: not inside catch or try, nor in a body a command runs` | `tailcall my` there, and in text compiled while the scripts run, which a command runs |
| `tailcall my: the words of the method are written one by one, with no {*}` | `tailcall my` of a method of the module with `{*}` |
| `formal parameter "hp" is a variable of the class` | a parameter of a method |
| `variable: "STEP" is a constant` | a variable named as a constant the methods see |
| `destructor: no script makes an object of class "kid" by new or create, and the owners the program gives are never destroyed` | a destructor of a class of owners |
| `constructor: no script makes an object of class "kid" by new or create, and the constructor of a class of owners takes no arguments: constructor {} {...}` | a constructor with arguments of a class of owners |
| `constructor: its body sets variables of the class to numbers, set name value, each value an integer written as it is, a constant, or [expr {...}] of numbers and constants` | other commands in the constructor of a class of owners |
| `constructor: the value "1.5" of "hp" is no integer of 32 bits` | a value of that constructor |
| `next is not taken: a method of a class of a module calls its methods by my, and no method of a base` | `next` in a method of a class of owners; `self is not taken: …` likewise |
| `variable: "x" is a field of the owner, and the scripts make the objects of class "kid"` | a field of the owner among the variables of a class of objects |
| `variable: class "guard" has more variables than the 8 the owner holds` | more variables than the owner holds |
| `can't set "y": variable is read-only` | a write of a field of the owner |
| `can't unset "hp": a variable of the class is never unset` | `unset` of a variable of a class of owners |
| `can't set "hp": a variable of the class is an integer, which only set and incr change` | `append`, `lappend` |
| `"hp" is a variable of the class and cannot be global` | `global` of such a name; `upvar` gives `… cannot be made a link by upvar` |
| `"hp" is a variable of the class, which a command that finds a variable by its name when it runs cannot take` | its name given to `lassign`, `scan`, `lset`, the commands of `dict` that write, `info default` or `string is -failindex` |
| `can't set "hp": expected integer but got "1.5"` | a value that is no integer of 32 bits, when the script runs |
| `can't set "hp": the owner refuses the value` | the program refused the value, when the script runs |
| `can't read "hp": no owner runs the code` | a call from C given no owner, when the script runs |

### Errors of objects

The errors of the objects a script makes. Those of a name written as it
is are found at build time; those of a name in a value, `$c put`, when the
call runs.

| Error | Cause |
| --- | --- |
| `unknown method "put": must be destroy, inc or log` | a method the class does not have or does not export |
| `wrong # args: should be "total inc ?by?"` | the arguments of a method, named by the object and the method |
| `wrong # args: should be "counter new ?start?"` | the arguments of the constructor |
| `wrong # args: should be "counter create objectName ?arg ...?"` | `create` without a name |
| `unknown method "make": must be create or new` | a call of a class other than `new` and `create` |
| `can't create object "set": command already exists with that name` | a name taken |
| `can't create object "a.b": an object is named by letters, digits and _` | a name `create` does not take |
| `plain is a class whose objects are the owners the program gives, which no script makes` | `$k new` of a class with no `new` or `create` written as it is in the module |
| `"total" is made a meter here, and a counter at main.tcl:4` | one name made an object of two classes in a module |
| `"total" is an object and cannot be redefined as a procedure` | a procedure of the name of an object |
| `tailcall stands in no constructor and no destructor` | `tailcall` there, at build time when written as it is, those `next` calls too |
| `cannot jump: a jump stands in no constructor and no destructor` | a command written in C that jumps, there, those `next` calls too; the constructor or destructor ends with the error, and its object goes |
| `no next method implementation` | `next` in a method that no class above defines, at build time; `no next constructor implementation` and `no next destructor implementation` likewise |
| `wrong # args: should be "next x"` | arguments of `next` the method above does not take |
| `next stands in a method of a class whose objects a script makes, not in a script of uplevel there` | `uplevel 1 {next}` in such a method, and a text of `uplevel` compiled when it runs whose level is such a method; `my` and `self` likewise |
| `next may only be called from inside a method` | `tailcall next`, `tailcall self` |
| `bad subcommand "clas": must be call, caller, class, filter, method, namespace, next, object, or target` | a word `self` does not have in TclOO |
| `self caller is not taken: a class of a module has no filters, no namespaces and no chains of calls to tell of; self takes object, class, method and next` | `self call`, `self caller`, `self filter`, `self namespace`, `self target` |
| `wrong # args: should be "self subcommand"` | `self` with two words or more |
| `self: its word is written as it is` | the word of `self` from a substitution |
| `invalid command name "next"` | `my`, `next` or `self` in text compiled while the scripts run that runs in no method, or that `tailcall` calls there, which ends the method first; and any call of them by a name in a firmware without the compiler on the chip |
| `object deleted in constructor` | `my destroy` in the constructor, the error of `new` or `create` |
| `invalid command name "total"` | a call of an object after `destroy` |

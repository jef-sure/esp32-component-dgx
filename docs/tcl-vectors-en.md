# Vectors in Tcl: what they are for and how to use them

[Русская версия](tcl-vectors-ru.md)

A vector is an array of numbers or colors of one type and a fixed length. One
command computes all of its elements, without the interpreter going through
them one by one. This page tells when a vector is the right choice and how to
write its expressions so that they run fast. Every command and its errors are
in the reference, in [The vector commands](tcl-reference-en.md#the-vector-commands).

- [What vectors are for](#what-vectors-are-for)
- [A vector or a list](#a-vector-or-a-list)
- [A moving picture](#a-moving-picture)
- [Fast expressions](#fast-expressions)
- [What to watch for](#what-to-watch-for)

The times on this page are in microseconds. They were measured on an ESP32 and
an ESP32-S3 at 240 MHz and an ESP32-P4 at 400 MHz, with ESP-IDF 5.5.4, `-O2` and
the flash QIO at 80 MHz. They are those of a line that has run before, as in a
script that draws frame after frame.

## What vectors are for

- **A picture computed for every frame**: a flame, a plasma, waves, a heat map,
  the cells of a game. The numbers go through a table of colors to the screen.
- **A row of samples**: sound, the readings of a sensor. `vector reduce` finds
  their sum, mean, peak or the number of crossings of a level in one line.
- **The values of a chart**: `dgx chart values` takes a vector as it is.
- **A table**: a sine, a curve of brightness, 256 colors. A table of
  [`dgx lut new`](tcl-reference-en.md#dgx-lut-new) is a vector too.
- **The pixels of a screen in memory**, which
  [`dgx vscreen pixels`](tcl-reference-en.md#dgx-vscreen-pixels) gives as a
  vector.
- **Data shared with C**: a command in C fills or reads the same array without
  making a value of every number, see
  [The vector set](tcl-c-api-en.md#the-vector-set).

A vector also saves RAM. A thousand numbers from 0 to 255 take 1000 bytes in a
vector of `uint8` and 8000 bytes in a list.

## A vector or a list

Take a list when the values are of different kinds, when there are strings
among them, or when their number changes: a vector keeps its length. Take a
list, or a plain loop, for a few numbers too: a call of `vector for` has a cost
of its own, whatever the length.

The table shows a new value, `$a * 3 / 4 + 1`, computed for every one of `n`
integers: by `lmap` over a list, by a loop of `for` over the elements of a
vector of `int16`, and by `vector for`.

| n | ESP32, `lmap` | ESP32, loop | ESP32, `vector for` | S3, `lmap` | S3, loop | S3, `vector for` | P4, `lmap` | P4, loop | P4, `vector for` |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | 14 | 9 | 56 | 13 | 8 | 31 | 6 | 4 | 13 |
| 16 | 57 | 30 | 58 | 48 | 24 | 32 | 27 | 13 | 14 |
| 32 | 100 | 58 | 59 | 82 | 47 | 34 | 47 | 26 | 15 |
| 64 | 176 | 113 | 62 | 144 | 93 | 37 | 82 | 52 | 16 |
| 256 | 603 | 451 | 111 | 503 | 370 | 104 | 292 | 211 | 33 |
| 1000 | 2159 | 1743 | 222 | 1817 | 1430 | 109 | 1061 | 799 | 31 |

So `vector for` pays from about 16 to 32 elements on, and at 1000 it is 8 to 26
times as fast as the loop. With 1000 elements the ESP32-S3 and the ESP32-P4 use
their vector instructions, so there the ESP32-S3 takes hardly longer than for 256.

A sum pays later, because `foreach` over a list is quick: `vector reduce` is
faster from about 128 elements on an ESP32 and from about 64 on the other two.
A thousand numbers take 129, 120 and 44 µs against 504, 397 and 253 µs.

One element read or written on its own, `$v($i)`, costs about as much as in a
list. A program that goes over its data in no regular order, as a sort does,
gains memory from a vector and no speed.

Values that are in a list already go into a vector by one command, and back by
another. `vector set $v 0 $list` writes 100 numbers in 46, 40 and 20 µs on the
ESP32, the ESP32-S3 and the ESP32-P4, a loop over the list 116, 94 and 49.
`vector get $v` makes a list of them in 65, 53 and 21 µs.

## A moving picture

A plasma: two waves, one along the columns and one along the rows, and colors
that move round. The screen in memory has 8 bits a pixel, its numbers become
colors by a table, and the picture is put on the display twice as large.

```tcl
set columns [vector new uint8 64]
set rows    [vector new uint8 32]
set picture [dgx vscreen new 64 32 -bits 8]
set field   [dgx vscreen pixels $picture]
set colors  [dgx lut new {0 0x000040 85 0xff0080 170 0xffc040 255 0x000040}]

proc frame {t} {
    global columns rows picture field colors
    vector for $columns x {sin($x * 0.1 + $t * 0.15) * 60 + 64}
    vector for $rows y {sin($y * 0.15 - $t * 0.1) * 60 + 64}
    vector for $field {x y} {$columns($x) + $rows($y) + $t * 4}
    dgx vscreen copy $picture &screen 0 0 -lut $colors -scale 2
}

for {set t 0} {$t < 200} {incr t} {
    frame $t
    after 20
}
```

- The vectors are made once, before the first frame, and the same lines run for
  every frame. What `vector for` prepared for a line stays for the next call,
  and a number like `$t`, which is another one every time, is written into it.
- A sine is needed for 64 columns and 32 rows, not for 2048 points: the waves
  are computed first, and the field only adds them.
- The sum grows past 255, and an element of `uint8` keeps its low 8 bits. The
  colors go round by themselves, as the table ends with the color it begins
  with.

Without the drawing a frame takes about 0.9 ms on the ESP32, 0.8 ms on the
ESP32-S3 and 0.2 ms on the ESP32-P4. The same in Lua takes 3.6 to 7.6 times as
long, see `plasma` in [Tcl beside Lua](benchmarks-en.md#tcl-beside-lua).

Where a cell is computed from its neighbors, as in a flame or in Conway's Life,
two fields change places: one holds the last frame, the other takes the new one.

```tcl
set now  [vector new uint8 {64 32}]
set next [vector new uint8 {64 32}]
set embers [list [vector part $now {0 31} {64 1}] [vector part $next {0 31} {64 1}]]

proc burn {} {
    global now next embers
    vector fill [lindex $embers 0] 0 -random 255
    vector for $next {x y} {max(($now($x-1,$y) + $now($x+1,$y) + $now($x,$y) + $now($x,$y+1)) / 4 - 2, 0)}
    lassign [list $next $now] now next
    set embers [lreverse $embers]
}
```

`embers` are the bottom rows of the two fields. These parts are made once as
well: every call of `vector part` takes 0.1 ms on an ESP32.

## Fast expressions

**One call instead of several.** Every call goes over the vector anew.
`$v($i) * 3 / 4 + 1` for 100 elements takes 73, 52 and 20 µs on the ESP32, the
ESP32-S3 and the ESP32-P4 in one expression, and 150, 102 and 49 µs in three
calls that multiply, divide and add.

**Integers where they will do.** `$v($i) * 3 / 4 + 1` for 1000 elements of
`int16` takes 211, 89 and 31 µs, and `$v($i) * 0.75 + 1` 304, 280 and 150 µs:
there are no vector instructions for floats. Of the integers the small types
are the better ones, `uint8` and `int16`: they take less RAM, and the vector
instructions work on eight numbers of 16 bits at once, but on four of 32.

**A table instead of a function.** 256 elements of `sin($i * 0.0245 + $j) * 1000`
take 415, 362 and 172 µs, and 112, 124 and 40 µs from a table with one turn of
the sine:

```tcl
set sine [vector new int16 256]
vector for $sine i {round(sin($i * 0.0245437) * 1000)}

set wave [vector new int16 256]
set j 10
vector for $wave i {$sine($(($i + $j) & 255))}
```

**What does not depend on the element costs nothing.** `sin($t * 0.1)` in an
expression for a thousand elements is worked out once, so there is no need for
a variable of its own.

**An index that is just a name.** Where an index is the name in its own place,
with a number added or subtracted, `$v($x-1,$y)`, whole rows are read at once.
An index without the first name, as in `$rows($y)` or `$v(0,$y)`, is the same
for a whole row and costs little too: in a field of 64x32
`$columns($x) + $rows($y)` takes 289, 151 and 60 µs, and `$columns($x) + 1`
236, 115 and 48. Any other index is looked up for every element: `$v($i * 2)`,
`$table($v($i))`.

**The same vectors again.** A vector made anew for every call takes longer than
one kept in a variable, 124 µs against 68 for 100 elements on the ESP32 and 107
against 44 on the ESP32-S3. A procedure that needs a vector for its own work
may take it from a global variable or from a field of its object.

**A number that keeps its kind.** A number that changes from call to call costs
little: `$v($i) * $b / 256` for 100 elements takes 80 µs on the ESP32 against 68
with a constant, and 61 against 44 on the ESP32-S3. But when it goes from
a whole one to a fraction and back, the line is prepared anew each time, which
takes 114 and 117 µs. A brightness that goes from 0.0 to 1.0 should therefore
begin with `0.0`, not with `0`.

## What to watch for

- The expression cannot read a neighbor from the vector it writes, because
  that one may have changed already. It is the error
  `the vector written is read at another element: write to another vector`. Two
  vectors that change places, as in the flame above, are the way out.
- An element past the edge is 0. Where it should be something else, say so:
  `$v($x-1,$y) ?? 255`.
- A fraction is dropped when the result goes into a vector of integers. For the
  nearest number write `round()`.
- A number too large for its type is not an error, its low bits are kept: 256
  is 0 in a vector of `uint8`. That is handy for colors that go round and wrong
  for a brightness, which needs `min(..., 255)`.
- `set b $a` does not copy a vector: both variables lead to the same one.
  `vector copy` makes the copy.
- The names after the vector, `x` and `y`, are known only to the expression. A
  command in brackets cannot read them.
- The `vector` commands take 25 to 41 KB of flash, by the options of the build,
  and only in a firmware whose scripts call them.

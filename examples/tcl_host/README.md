# A Tcl script in a program in C, on the computer

A program in C runs a script in the Tcl of DGX: a thermostat that keeps a
room warm. The program gives the script what a program on a board would:

- commands of its own, `room temperature`, `room heat` and `knob on`,
  described in `thermostat.tcmd` and written as plain C functions;
- its settings, a structure in C that the script reads and writes as the
  variable `settings`, and a function told of each field the script changes;
- its room, an object of the program, which the script names `&room`;
- the turns of a knob, events that run a procedure of the script with the
  clicks of each turn;
- the time, which `after`, `after next` and `uptime` read.

The script, `thermostat.tcl`, is compiled to a module of bytecode before the
program runs, against the same descriptions, so a misspelt command or field
stops the build. The time is made up: the program moves its clock on to the
moment the next script is due or the knob turns, so the ten seconds of the
script pass at once and the output is the same each time.

```sh
make run
```

It needs a C compiler and make, and a shell without ESP-IDF activated. The
Makefile builds the compiler `dgx_tclc` from the sources of DGX, makes
`thermostat_tcl.h` and `thermostat_tcl.c` of `thermostat.tcmd` with
`dgx_tclc -H`, compiles the script with `dgx_tclc -c thermostat.tcmd -g`,
and builds the program; all of it lands in `build-host/`, with the shell
`dgx_tclsh`, which runs a file of Tcl or the lines typed at its prompt. The
program prints:

```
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
the scripts held 4464 bytes at most
```

The lines with a time are the script's `puts`; "the program" lines come from
the function of the program that a change of `settings(target)` calls. The
loop of the script, the script of `after` and the handler of the knob are
three scripts that take turns. The last command names a room the program
never lent: the error ends the script, and the program gets the message and
the chain of calls. A value of the interpreter takes 16 bytes on a computer
and 8 on a chip, and a pointer 8 bytes and 4, so the same script holds less
on a board than the last line says.

The language, the calls of the program and the files of descriptions are in
[Tcl scripts](../../docs/tcl-en.md).

# Getting started with Tcl on ESP32

[Русская версия](tcl-start-ru.md)

*For: an ESP32 programmer who has not written Tcl, or knows it from
`tclsh`. A ready project first, then Tcl on the computer, a console on the
CYD, a firmware of your own, what its C part does, and a command of your
own written in C.*

DGX includes an interpreter for a dialect of Tcl 8.6. It is not `tclsh`
moved to a microcontroller, and four things work differently:

- Scripts are compiled to bytecode when the firmware is built. The
  compiled module is embedded in the firmware and runs from flash; RAM
  holds only the values the scripts create. A misspelt command or a wrong
  number of arguments stops the build with the file and the line.
- The interpreter has no task of its own. It runs in a task of your
  program, which calls it in its loop. `after 500` pauses only the script
  that called it: meanwhile the task draws, reads its queues and runs other
  scripts.
- The program decides what the scripts can reach: the built-in commands,
  the command sets of DGX, `gpio` for the pins, `dgx` for drawing and
  `romfs` for the files of a pack, and the commands written in C that the
  program adds.
- Numbers have 32 bits, as the chip counts. An integer runs from
  -2147483648 to 2147483647, and a result that does not fit is the error
  `integer overflow`. A floating-point number is a `float` of C, about 7
  significant digits: `expr {100.0 / 3}` gives 33.333332, where `tclsh`
  gives 33.333333333333336.

Apart from these, a script that runs in DGX without an error gives the
same result in `tclsh` 8.6. The other differences are listed in the
[reference](tcl-reference-en.md); for one, a leading zero does not make a
number octal.

- [Quick start](#quick-start)
- [Tcl on the computer](#tcl-on-the-computer)
- [The console on the board](#the-console-on-the-board)
- [Your first firmware](#your-first-firmware)
- [What main.c does](#what-mainc-does)
- [Your own command in C](#your-own-command-in-c)
- [Where next](#where-next)

## Quick start

With ESP-IDF activated, these commands make a project from the example
[tcl_hello](../examples/tcl_hello), build it and flash it to a CYD
(ESP32-2432S028R):

```sh
idf.py create-project-from-example "jef-sure/dgx:tcl_hello"
cd tcl_hello
idf.py set-target esp32
idf.py flash monitor
```

The first command takes the example from the ESP Component Registry, and
the build takes DGX itself from there. The LED of the board blinks, and
each press of the BOOT button takes the next colour.

The script is `main/hello.tcl`: change it and run `idf.py flash monitor`
again. For another board, put the pins of its LED and button in the script
and its chip in `set-target`, `esp32s3` for example.

The build needs a C compiler on the computer, for the compiler of the
scripts. Linux and macOS usually have one; on Windows install MinGW-w64,
as MSYS2 has it, and put its `gcc` on PATH.

To type Tcl on the board instead, make the project from
`jef-sure/dgx:tcl_console`; see
[The console on the board](#the-console-on-the-board).

## Tcl on the computer

The language can be tried before there is a board. In a checkout of DGX,
`git clone https://github.com/jef-sure/esp32-component-dgx`, in a shell
where ESP-IDF is not activated (its linker does not link programs for the
computer):

```sh
make -C examples/tcl_host
```

This needs a C compiler and `make`. It builds three programs in
`examples/tcl_host/build-host/`: the compiler `dgx_tclc`, the shell
`dgx_tclsh` and the example `thermostat`.

`dgx_tclsh` is the Tcl of DGX with a prompt. Like `tclsh`, it runs each
line typed and prints the result:

```
$ examples/tcl_host/build-host/dgx_tclsh
% set l [lsort -integer {5 3 8 1}]
1 3 5 8
% proc sq {x} {
>     expr {$x * $x}
> }
% lmap v $l {sq $v}
1 9 25 64
% expr {1 / 0}
divide by zero
% after 300 {puts later}
after#0
%
later
% puts now
now
```

`after 300 {puts later}` schedules a script and returns at once. The
script runs while the prompt waits for the next line: 300 ms later,
`later` is printed on a line of its own, and the prompt is shown again
below it. Text typed before that is kept and becomes part of the line,
though it is no longer on the screen; Ctrl-R shows it again. At the end of
the input, Ctrl-D, `dgx_tclsh` first runs the scripts that still wait for
their time, as it does at the end of a file, and then exits. Built with
MinGW on Windows, it has no `poll()` for the standard input, and such a
script runs only when the next line comes.

Given a file, `dgx_tclsh` compiles the whole file first, as the firmware
build does, and runs it only when it compiles. `area.tcl` has a typo on
its last line:

```tcl
puts "start"
proc area {w h} {
    expr {$w * $h}
}
puts [area 3 4]
puts [aera 3 4]
```

```
$ examples/tcl_host/build-host/dgx_tclsh area.tcl
area.tcl:6: invalid command name "aera"
```

Nothing is printed, not even `start`: the error stops the file before its
first line runs. `tclsh` prints `start` and `12`, then stops at the last
line. At the prompt `dgx_tclsh` compiles each line on its own, so there an
unknown command is an error only when the line runs, as in `tclsh`.

`dgx_tclsh` knows only the built-in commands. `gpio` and other commands
written in C need a program that adds them, and
`make -C examples/tcl_host run` runs one: a thermostat written in Tcl, run
by a C program that gives it commands, a structure, an object and events
of its own. Its clock is made up, so the ten seconds of the script pass at
once. The run ends with an error:

```
10.000 done in 10000 ms
10.000 can't set "settings(target)": 200 is out of the range of int8, -128 to 127
error in thermostat.tcl, line 45:
can not find room named "&cellar"
    while executing
"room heat &cellar on"
    (file "thermostat.tcl" line 45)
the scripts held 4464 bytes at most
```

The last line of the script is wrong on purpose, to show how a program
learns that a script failed: it names a room the program never lent, the
script ends there, and the error function of the program gets the
message, the file, the line and the chain of calls. The
[README of the example](../examples/tcl_host/README.md) explains the rest
of the output.

## The console on the board

[tcl_console](../examples/tcl_console) is a firmware for the CYD
(ESP32-2432S028R) that takes Tcl typed on its serial port. It is flashed
as it is, without a line of your own. In a shell with ESP-IDF activated:

```sh
idf.py create-project-from-example "jef-sure/dgx:tcl_console"
cd tcl_console
idf.py set-target esp32
idf.py flash monitor
```

After the log of the start comes the prompt, and in `idf.py monitor`:

```
% led green
% after 0 {blink blue 5}
after#0
% gpio get 0
1
% set e {3 * 4}; expr $e
12
% nosuch
console:1: invalid command name "nosuch"
```

`led` and `blink` are procedures the program compiled from a string at
the start. `after 0 {blink blue 5}` starts a script in the background: it
blinks the LED five times while the console takes the next commands. Ctrl-C
drops the command that runs. A line is compiled as `dgx_tclsh` compiles a
line at its prompt: an unknown command is an error when the line runs, and
`expr $e` without braces works, as in `tclsh`. The
[README of the example](../examples/tcl_console/README.md) has a longer
session.

The firmware can do this because it has the compiler on the chip:
`CONFIG_DGX_TCL_COMPILER=y`, "Compile Tcl on the chip: console, scripts
loaded at run time" under `DGX_ENABLE_TCL` in the DGX menu, puts into the
firmware the same code as `dgx_tclc`. The firmware then also compiles text
that arrives while it runs:

- a script the program holds as a string, read from a file or the
  network: `dgx_tcl_compile()` compiles and loads it, `dgx_tcl_start()`
  runs it;
- lines typed on the serial port, through the console;
- the text of `eval` and of other commands that take code built while the
  script runs, as `tclsh` takes it.

In `main/main.c` of the example the console takes three lines of C, and
its loop runs the scripts too:

```c
static dgx_tcl_console_t console;
dgx_tcl_console_init(&console, &tcl, 0);
for (;;) dgx_tcl_console_step(&console, 1000, -1);
```

The example also installs the driver of the console UART, whose buffer
keeps what is typed while the scripts run.

The compiler costs 110 KB of flash on an ESP32 (ESP-IDF 6.1, `-Os`), and
the firmware keeps every built-in command, since a line typed later may
call any of them. Compiling uses the stack of the task that runs the
scripts: `eval` of a text with `if` or `try` nested eight levels deep takes
up to 11 KB of the whole task with `-O2`; the example gives its task 12 KB.
The stack other texts need is in [C API: Stack](tcl-c-api-en.md#stack).

## Your first firmware

A firmware of your own starts as a copy of
[tcl_hello](../examples/tcl_hello). Its script, `main/hello.tcl`, does the
work, and `main/main.c` only sets up the interpreter and runs it, so a new
firmware is a new `hello.tcl`. Flashed as it is, the example blinks the LED
of the CYD and takes the next colour at each press of the BOOT button; its
README tells what it prints.

```sh
idf.py create-project-from-example --path ~/blink "jef-sure/dgx:tcl_hello"
cd ~/blink
```

DGX comes from the ESP Component Registry. To build with a checkout of
DGX, add its path to the entry `jef-sure/dgx` of `main/idf_component.yml`,
as `override_path: "/path/to/esp32-component-dgx"`. The project:

```
blink/
    CMakeLists.txt
    sdkconfig.defaults
    main/
        CMakeLists.txt
        idf_component.yml
        main.c
        hello.tcl
```

`CMakeLists.txt` is that of any ESP-IDF project; the name in `project()`,
`dgx_tcl_hello`, is the name of the firmware file and may be changed.

`sdkconfig.defaults`, without its comments:

```
CONFIG_DGX_ENABLE_TCL=y
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240=y
CONFIG_FREERTOS_HZ=1000
CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192
```

- The interpreter is off by default. `DGX_ENABLE_TCL` is "Enable the Tcl
  interpreter" in the DGX menu of `menuconfig`.
- The flash and the clock of the CYD: 4 MB, 240 MHz.
- A FreeRTOS tick of 1 ms. With the default 100 Hz what waits by ticks,
  `vTaskDelay()` in C among it, waits in steps of 10 ms. The pauses of
  scripts do not depend on the tick.
- 8 KB of stack for `app_main`, which runs the scripts, as every DGX
  example gives the task that works with DGX.

`main/CMakeLists.txt` registers the component and asks for the script:

```cmake
idf_component_register(SRCS "main.c")
dgx_tcl_need(hello.tcl)
```

`dgx_tcl_need()` comes after `idf_component_register()`. The build
compiles `hello.tcl` to a module of bytecode and embeds it in the firmware
as `dgx_asset_hello`, with its length in `dgx_asset_hello_size`; both are
declared in `dgx_assets.h`. A module is named after its first file.

The build compiles the script on the computer with `dgx_tclc`, which it
first builds from the sources of DGX with the C compiler of the computer:
`cc`, or the one `CC` names, and `gcc` on Windows. Every firmware with
`DGX_ENABLE_TCL` needs that compiler, even one with no `dgx_tcl_need()`,
as DGX describes its `gpio` and `dgx` commands in files that `dgx_tclc`
reads. Linux and macOS usually have one, gcc or clang. A plain
installation of ESP-IDF on Windows has none: MinGW-w64, as MSYS2 installs
it, gives `gcc`, which must be on PATH.

Now the script. Replace `main/hello.tcl` with one that blinks the red LED
and prints to the serial port:

```tcl
# the red LED of the CYD, on GPIO 4, lights while the pin is low
set led 4
gpio set $led 1          ;# high first: the LED stays dark when the pin becomes an output
gpio mode $led output

puts "hello from Tcl"
set blinks 0
while {1} {
    gpio set $led 0      ;# on for 0.1 s
    after 100
    gpio set $led 1      ;# off for 0.9 s
    after 900
    incr blinks
    if {$blinks % 10 == 0} {
        puts "$blinks blinks"
    }
}
```

`main.c` stays as it is. Build and flash from the project folder:

```sh
idf.py set-target esp32
idf.py flash monitor
```

The red LED lights for 0.1 s once a second. After the log of the start,
the port shows the greeting, then a line every ten seconds:

```
hello from Tcl
10 blinks
20 blinks
```

The build checks the script against the descriptions of the commands it
calls. With `gpio sett` in line 9 it stops:

```
main/hello.tcl:9: unknown or ambiguous subcommand "sett": must be get, mode, on, set, or wait
```

The firmware keeps only the commands its scripts call, and
`dgx_tcl_init()` adds the `gpio` set because `hello.tcl` calls it.

## What main.c does

`main/main.c` of the example, without its first comment:

```c
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024); /* at most 16 KB of the common heap */
    static dgx_tcl_queue_t  events;
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   hello;

    ESP_LOGI("tcl_hello", "%u bytes of heap free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    /* the interrupts of the pins, which gpio wait and gpio on turn on: the service is the program's choice for the whole chip */
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    /* where the interrupts put the events of the pins for the scripts */
    if (dgx_tcl_queue_init(&events, 16) != DGX_TCL_OK) return;
    /* the clock of esp_timer, puts on the serial port, errors in the log */
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    config.queue            = &events;
    config.stack_cells      = 128; /* the stack of each script, 1 KB; 256 cells without this line */
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    if (dgx_tcl_load(&tcl, dgx_asset_hello, dgx_asset_hello_size, &hello) != DGX_TCL_OK) return;
    if (dgx_tcl_start(&tcl, &hello, 0) != DGX_TCL_OK) return;
    /* the scripts run while the task waits for their time or for an event */
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}
```

- Memory. The scripts take their memory from the common heap, at most
  16 KB of it; past that a script gets the error `out of memory`. The
  record is static: the interpreter uses it as long as it lives.
- The clock, the output and the errors come from
  `dgx_tcl_config_default()` of `dgx_tcl_freertos.h`, the ready-made
  configuration of a chip. Its clock is `esp_timer_get_time()`, which
  `uptime` and the pauses read. The text of `puts` goes to the standard
  output, the serial port that `idf.py monitor` opens. Every error that no
  script caught goes to the log with `ESP_LOGE()` and the tag `tcl`: the
  file and the line, the message and the chain of calls in the form of
  Tcl's `errorInfo`. The configuration is a plain structure returned by
  value, and the program changes in it what it wants otherwise.
- Events. `gpio on` and `gpio wait` of the original `hello.tcl` are woken
  by interrupts of the pins, which put their events in a queue: the
  program makes it with `dgx_tcl_queue_init()`, room for 16 events, and
  gives it in `config.queue`. It also installs the GPIO interrupt service
  with `gpio_install_isr_service(0)`, as that serves the whole chip. The
  ready-made configuration does neither: how many events may wait and
  which flags the service gets are decisions of the program. The blinking
  script needs no events, and the two lines do no harm there.
- `stack_cells` is the stack of each script, in cells of 8 bytes.
- `dgx_tcl_load()` checks the whole module before any of it runs.
  `dgx_tcl_start()` starts its top-level script; the 0 takes the stack size
  of the configuration.
- The loop. `dgx_tcl_step_wait()` runs the scripts until each one pauses
  or ends, then sleeps until the next one is due or an event comes. The
  1000 limits a call to 1000 steps of the scripts, so a task with other
  work in its loop gets its turn even when a script never pauses; the -1
  sets no limit on the sleep.

The loop is in the program, not in DGX, because the task is the
program's: its stack, its priority, its core, and what else it does
between the steps. A task that also draws gives the time of its frame and
draws after each call:

```c
for (;;) {
    dgx_tcl_step_wait(&tcl, 1000, 20);
    draw_frame();
}
```

[tcl_draw](../examples/tcl_draw) sets up the display of the CYD, lends it
to its script, and runs the same loop.

## Your own command in C

A command written in C has two parts: a line in a description file,
`.tcmd`, and a C function. The build generates the rest from the
description: parsing the words, checking numbers and options, the
`wrong # args` messages and the checks of the scripts at build time.

Here is a command `heap` that returns the free heap in bytes, and with
`-largest` the largest free block. `main/board.tcmd`:

```tcl
# the commands of the board; board.c has their functions
command heap {-largest}
```

`{-largest}` is a flag, an option without a value, which C gets as a
`bool`. `main/board.c`:

```c
#include "esp_heap_caps.h"
#include "board_tcl.h" /* made by the build from board.tcmd */

/* heap: the free bytes of the heap; heap -largest: the largest free block */
dgx_tcl_status_t tcl_board_heap(dgx_tcl_call_t *call, bool largest)
{
    const size_t bytes = largest ? heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) : heap_caps_get_free_size(MALLOC_CAP_8BIT);
    return dgx_tcl_return_int(call, (int32_t)bytes);
}
```

A function is named `tcl_`, the name of the file, `_` and the name of the
command, unless a line `prefix` in the file gives another beginning. The
build makes `board_tcl.h` with its prototype:

```c
/* heap ?-largest? */
dgx_tcl_status_t tcl_board_heap(dgx_tcl_call_t *call, bool largest);
```

`main/CMakeLists.txt` adds the C file and declares the description file:

```cmake
idf_component_register(SRCS "main.c" "board.c")
dgx_tcl_commands(board.tcmd)
dgx_tcl_need(hello.tcl)
```

The script calls `heap` like any other command, here in line 6 of
`hello.tcl`:

```tcl
puts "hello from Tcl, [heap] bytes of heap free"
```

`main.c` stays as it was: `dgx_tcl_init()` adds the new set because the
script calls one of its commands. The build checks every call against the
description: `heap 1` stops it with `wrong # args: should be
"heap ?-largest?"`, and `heap -biggest` with
`bad option "-biggest": must be -largest`.

Words of other kinds (integers, floats, lists, enums, callbacks,
references to C objects), results and errors, pauses and events are
described in the [C API](tcl-c-api-en.md).

## Where next

- [Tcl basics](tcl-basics-en.md): the language lesson by lesson, every
  example run in `dgx_tclsh`.
- [Tcl reference](tcl-reference-en.md): every command, the differences
  from Tcl 8.6, the errors found at build time.
- [C API](tcl-c-api-en.md): the interpreter, modules, memory, events,
  commands and classes written in C, the compiler on the chip.
- The examples:
  - [tcl_hello](../examples/tcl_hello): the LED and the BOOT button of the
    CYD, with `gpio`, `after next`, a pin handler and `uptime`;
  - [tcl_draw](../examples/tcl_draw): a script that draws on the display
    of the CYD with the commands `dgx`;
  - [tcl_flip_clock](../examples/tcl_flip_clock): a whole device in a
    script, a flip clock with Wi-Fi and a settings page, on the CYD;
  - [tcl_console](../examples/tcl_console): the compiler on the chip and a
    console on the serial port of the CYD;
  - [tcl_host](../examples/tcl_host): on the computer, a C program that
    runs a script with commands, a structure, an object and events of its
    own.

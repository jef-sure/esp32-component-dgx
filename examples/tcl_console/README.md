# DGX Tcl Console

Tcl typed on the serial port of a CYD (ESP32-2432S028R), compiled on the chip and run by the [Tcl interpreter of DGX](../../docs/tcl-en.md), while the scripts it started go on. The firmware has [the compiler on the chip](../../docs/tcl-c-api-en.md#the-compiler-on-the-chip), `CONFIG_DGX_TCL_COMPILER=y` in `sdkconfig.defaults`, and uses it twice:

1. `dgx_tcl_compile()` compiles a script the program holds as a string, `led_script` in `main/main.c`: it sets up the pins of the LED of the board and defines the procedures `led` and `blink`. A script read from a file or from a network is compiled the same way.
2. The [console](../../docs/tcl-c-api-en.md#the-console) reads the lines typed in `idf.py monitor`, and compiles and runs each command, printing its result or its error, as `tclsh` does. `dgx_tcl_console_step()` is the whole loop of the task: it runs the scripts, and every 20 ms at most reads what is typed.

The program installs the driver of the UART of the console, whose 2 KB buffer keeps what comes while the scripts run, a pasted script too; the console keeps up to 1 KB typed while a command runs and takes it when the command ends. The firmware keeps every command of the core, as a command typed later may call any of them, and the program adds the commands `gpio` itself, as no script is compiled with the firmware. It installs the service of GPIO interrupts, which `gpio wait` and `gpio on` need, as that is its choice for the whole chip. The scripts, and the compiling of what is typed, get at most 48 KB of the common heap; the task of the program gets 12 KB of stack: a line typed with `if` or `try` nested 8 levels deep, `eval` of one too, takes up to 11 KB of it with `-O2`. A program that adds commands in C that take a script, and nests them, needs more; see "Stack" in docs/tcl-c-api-en.md.

CYD pins:

- LED: red GPIO 4, green GPIO 16, blue GPIO 17, each color lit while its pin is low
- BOOT button: GPIO 0, low while it is held

On another board, the pins are the first line of `led_script`. The display is not used.

Build and flash from this directory:

```sh
idf.py set-target esp32
idf.py flash monitor
```

After the log of the start, the port shows the build and the heap, the line the script prints, and the prompt. What is typed after it, with what it prints:

```
I (…) tcl_console: build …, … bytes of heap free
try: led green, after 0 {blink blue 5}, gpio get 0, uptime
% led green
% after 0 {blink blue 5}
after#0
% gpio get 0
1
% set n 0; foreach pin {4 16 17} {incr n $pin}; set n
37
% proc twice {x} {
>     expr {$x * 2}
> }
% twice [gpio get 0]
2
% set e {3 * 4}; expr $e
12
% nosuch
console:1: invalid command name "nosuch"
% after 100000
^C
% 
```

`after 0 {blink blue 5}` starts a script of its own, which blinks the LED while the console takes the next commands. A command that leaves a brace open goes on at the next line, after the prompt `>`. Backspace rubs out a character, and Ctrl-C drops the command that runs, as `after 100000` above, or the lines of one not yet whole. `expr $e` is compiled when it runs, as Tcl does it; a module compiled with the firmware would stop its build at it.

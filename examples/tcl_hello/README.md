# DGX Tcl Hello

A Tcl script on a CYD (ESP32-2432S028R): the LED of the board blinks, the BOOT button takes the next color, and the serial port tells what happens. The program in C only sets up the [Tcl interpreter of DGX](../../docs/tcl-en.md) and runs it; the work is done by the script, `main/hello.tcl`:

1. `gpio set` and `gpio mode` make the three pins of the LED outputs, dark at first, and the pin of the button an input pulled up.
2. A loop with `after next 125` keeps an even tick of 125 ms and turns the LED over every 4, 2 or 1 ticks, by its color: red blinks once a second, green twice, blue four times.
3. `gpio on 0 falling pressed` runs the procedure `pressed` at each press of the button, as a script of its own. It waits 20 ms for the contacts to stop bouncing, takes the next color, and `gpio wait 0 rising -timeout 10000` waits for the button to be let go, to tell how long it was held.
4. `after 10000 report` starts a third script, which prints the time from `uptime`, the color and the counts every ten seconds, and starts itself again.

The three scripts take turns in the task of the program, and each pause pauses only its own script: the LED keeps its pace while the button is held.

The script is compiled with the firmware. `dgx_tcl_need(hello.tcl)` in `main/CMakeLists.txt` makes it a module of bytecode, `dgx_asset_hello`, which runs where it lies in flash; a misspelt command or a wrong number of words in the script stops the build with its file and line. The firmware keeps only the commands the script calls, and `dgx_tcl_init()` adds the commands `gpio` because it calls them. The program installs the service of GPIO interrupts, which `gpio wait` and `gpio on` need, as that is its choice for the whole chip; the scripts get at most 16 KB of the common heap. The rest is the ready-made configuration of `dgx_tcl_freertos.h`, `dgx_tcl_config_default()`: the clock of esp_timer, `puts` on the serial port and the errors in the log.

CYD pins:

- LED: red GPIO 4, green GPIO 16, blue GPIO 17, each color lit while its pin is low
- BOOT button: GPIO 0, low while it is held

On another board, the pins are the first lines of `hello.tcl`. The display is not used.

Build and flash from this directory:

```sh
idf.py set-target esp32
idf.py flash monitor
```

After the log of the start, the port shows the build and the heap, then what the script prints. With a press after one second, held for 180 ms, and another at twelve seconds:

```
I (…) tcl_hello: build 1340, … bytes of heap free
hello from Tcl: the LED blinks red, and BOOT takes the next color
press 1: green, 2 blinks a second
held for 180 ms
up 10 s: green, blinks 19, presses 1
press 2: blue, 4 blinks a second
held for 75 ms
up 20 s: blue, blinks 55, presses 2
```

A press is counted 20 ms after the button falls, so the time it was held leaves those 20 ms out. An error in the script that nothing catches ends the script it happened in, and the program logs it with the file, the line and the chain of calls.

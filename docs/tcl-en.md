# Tcl scripts on ESP32

[Русская версия](tcl-ru.md)

DGX includes an interpreter for a dialect of Tcl 8.6, enabled by the option
`DGX_ENABLE_TCL`: procedures, lists, dictionaries, strings, byte strings,
classes and objects. Scripts are compiled to bytecode when the firmware is
built and run from flash. The interpreter works in a task of the program,
and a script that pauses pauses only itself. The dialect adds structures,
constants and enums. Everything it leaves out of Tcl 8.6 is listed with the
reasons in the reference, in [What is left out](tcl-reference-en.md#what-is-left-out),
and every other difference in
[Differences from Tcl 8.6](tcl-reference-en.md#differences-from-tcl-86).

A ready project, which blinks the LED of a CYD (ESP32-2432S028R) from Tcl,
is made and flashed with ESP-IDF activated:

```sh
idf.py create-project-from-example "jef-sure/dgx:tcl_hello"
cd tcl_hello
idf.py set-target esp32
idf.py flash monitor
```

The script is `main/hello.tcl`. For another board, put its pins there and
its chip in `set-target`; [Quick start](tcl-start-en.md#quick-start) says
what else is needed.

- [Getting started](tcl-start-en.md): Tcl on the computer, a console on
  the board, a first firmware and what its C part does, a command of your
  own written in C.
- [Tcl basics](tcl-basics-en.md): the language lesson by lesson.
- [Vectors in Tcl](tcl-vectors-en.md): what arrays of numbers are for and how to
  use them so that they run fast.
- [Tcl reference](tcl-reference-en.md): every command and rule of the
  language, the differences from Tcl 8.6, the errors found at build time.
- [C API](tcl-c-api-en.md): the interpreter, modules, running scripts,
  light contexts, commands and classes written in C, the tools on the
  computer.

The examples: [tcl_host](../examples/tcl_host) on the computer;
[tcl_hello](../examples/tcl_hello), [tcl_draw](../examples/tcl_draw),
[tcl_chart](../examples/tcl_chart),
[tcl_flip_clock](../examples/tcl_flip_clock),
[tcl_console](../examples/tcl_console),
[romfs_demo](../examples/romfs_demo), whose script lies in a partition of its
own, and [tcl_panel](../examples/tcl_panel), which takes new scripts from an SD
card and whose build gives a [kit](romfs-en.md#a-kit-for-making-packs) for
writing them without ESP-IDF, on the CYD.

DGX-UI writes pages of widgets in this Tcl with Tk-style commands, `column`,
`row`, `label`, `button`, `scale`, `checkbutton` and the rest:
[Pages in Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/en/tk.md).

Peripherals and the network come to scripts from the component
[DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra), as commands and TclOO classes: ADC, PWM, I²C, SPI,
UART, Modbus, addressable LEDs, sound, Wi-Fi, HTTP, MQTT, sockets, the time
from SNTP and BLE. A command that waits for a bus or for the network pauses
only its script. What each set gives is in its
[README](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/README.md).

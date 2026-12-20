# Tcl scripts on ESP32

[Русская версия](tcl-ru.md)

DGX includes an interpreter for a dialect of Tcl 8.6, enabled by the option
`DGX_ENABLE_TCL`: procedures, lists, dictionaries, strings, byte strings,
classes and objects. Scripts are compiled to bytecode when the firmware is
built and run from flash. The interpreter works in a task of the program,
and a script that pauses pauses only itself. The dialect leaves out some of
Tcl 8.6, among them namespaces, regular expressions, files and `exec`, and
adds structures, constants and enums. The reference lists
[what is left out](tcl-reference-en.md#what-is-left-out) and
[every difference from Tcl 8.6](tcl-reference-en.md#differences-from-tcl-86).

- [Getting started](tcl-start-en.md): Tcl on the computer, a console on
  the board, a first firmware and what its C part does, a command of your
  own written in C.
- [Tcl basics](tcl-basics-en.md): the language lesson by lesson.
- [Tcl reference](tcl-reference-en.md): every command and rule of the
  language, the differences from Tcl 8.6, the errors found at build time.
- [C API](tcl-c-api-en.md): the interpreter, modules, running scripts,
  light contexts, commands and classes written in C, the tools on the
  computer.

The examples: [tcl_host](../examples/tcl_host) on the computer;
[tcl_hello](../examples/tcl_hello), [tcl_draw](../examples/tcl_draw),
[tcl_chart](../examples/tcl_chart) and
[tcl_console](../examples/tcl_console) on the CYD.

dgx-ui writes pages of widgets in this Tcl with Tk-style commands, `column`,
`row`, `label`, `button`, `scale`, `checkbutton` and the rest:
[Pages in Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/en/tk.md).

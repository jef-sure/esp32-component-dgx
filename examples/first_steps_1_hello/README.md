# First steps, 1: a screen and a greeting

The first of the five programs of
[First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md):
the display of the board in one color, a greeting in the middle, the name of
the board at the bottom.

![The greeting in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-1.png)

The program never names a pin or a driver: the component
[jef-sure/boards](https://components.espressif.com/components/jef-sure/boards)
sets the display of the board up and hands it to DGX. The project comes
with two boards chosen: the CYD (ESP32-2432S028R) and the computer, which
shows the display of the CYD in a window.

In a terminal of ESP-IDF 6:

```sh
compote project create-from-example -p hello jef-sure/dgx:first_steps_1_hello
cd hello
idf.py build && build/host_cyd_s028r/first_steps_1_hello.elf    # in a window on the computer, Linux or macOS
idf.py --preset cyd_s028r build flash monitor                    # on the CYD, on USB
```

On Windows only the second: ESP-IDF builds the program for the computer on
Linux and macOS.

Another board: `python3 managed_components/jef-sure__boards/tools/board_select.py <board> .`
with its name from [the boards](https://github.com/jef-sure/esp32-component-boards#the-boards),
then `idf.py --preset <board> build flash monitor`. The program stays the
same.

Make it yours: in `main/main.c`, put your name into `NAME` and your colors
into `PAPER` and `INK`, then build again.

Softer letters and a name in any language: take the `#` off the line in
`main/CMakeLists.txt`; the build then makes the font of the greeting and
needs FreeType, fontconfig and the DejaVu fonts for it, see
[First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md#step-1-a-screen-and-a-greeting).

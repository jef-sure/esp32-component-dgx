# First steps, 2: text that changes

The second of the five programs of [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md#step-2-text-that-changes):
two values that change in place, the time since the start and the number
of taps on the display. On the computer the mouse is the finger.

![The time and the taps in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-2.png)

A value is written over the one before in a font whose digits are all as
wide, with `DGX_FONT_FILL`: the cell of the text is filled first, and the
old value goes with it.

In a terminal of ESP-IDF 6:

```sh
compote project create-from-example -p text jef-sure/dgx:first_steps_2_text
cd text
idf.py build && build/host_cyd_s028r/first_steps_2_text.elf    # in a window on the computer, Linux or macOS
idf.py --preset cyd_s028r build flash monitor  # on the CYD, on USB
```

On Windows only the second, or both in Linux under WSL2. Another board:
`python3 managed_components/jef-sure__boards/tools/board_select.py <board> .`,
then `idf.py --preset <board> build flash monitor`.

Make it yours: in `main/main.c`, change the words in `TIME_LABEL` and
`TAPS_LABEL` and the colors in `PAPER` and `INK`.

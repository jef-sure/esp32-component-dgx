# First steps, 3: shapes and colors

The third of the five programs of [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md#step-3-shapes-and-colors):
a picture made of rectangles, circles, triangles, lines and an arc, every size
counted from the size of the screen.

![A house, a tree, the sun and a flag in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-3.png)

The colors are named as in CSS, `DGX_GOLD`, `DGX_SKYBLUE`, and made for
the screen they go on by the macro `RGB` of `main/main.c`.

In a terminal of ESP-IDF 6:

```sh
compote project create-from-example -p shapes jef-sure/dgx:first_steps_3_shapes
cd shapes
idf.py build && build/host_cyd_s028r/first_steps_3_shapes.elf    # in a window on the computer, Linux or macOS
idf.py --preset cyd_s028r build flash monitor  # on the CYD, on USB
```

On Windows only the second, or both in Linux under WSL2. Another board:
`python3 managed_components/jef-sure__boards/tools/board_select.py <board> .`,
then `idf.py --preset <board> build flash monitor`.

Make it yours: the flag in `flag()` of `main/main.c` is that of the Soviet
Union, its sickle an arc and its hammer two thick lines; draw the flag of
your country there, or anything else of your own in the picture.

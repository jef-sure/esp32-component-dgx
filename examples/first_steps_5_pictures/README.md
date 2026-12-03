# First steps, 5: a photo and an icon

The last of the five programs of [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md#step-5-a-photo-and-an-icon):
a JPEG photo made as many times smaller as the screen needs, and over its
bottom a band with an icon of a PNG and a few words.

![The photo, the icon and the words in the window on the computer](https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/first-steps-5.png)

The photo, `main/photo.jpg`, is embedded as it is and decoded on the board;
the icon, `main/icon.png`, is made at build time into a mask of 4 bits, drawn
in a color of the program's choice with soft edges. JPEG pictures need
virtual screens, which `sdkconfig.defaults` turns on.

In a terminal of ESP-IDF 6:

```sh
compote project create-from-example -p pictures jef-sure/dgx:first_steps_5_pictures
cd pictures
idf.py build && build/host_cyd_s028r/first_steps_5_pictures.elf    # in a window on the computer, Linux or macOS
idf.py --preset cyd_s028r build flash monitor  # on the CYD, on USB
```

On Windows only the second, or both in Linux under WSL2. Another board:
`python3 managed_components/jef-sure__boards/tools/board_select.py <board> .`,
then `idf.py --preset <board> build flash monitor`.

Make it yours: put your photo into `main/photo.jpg` and your icon, a PNG
with transparency, into `main/icon.png`; change `WORDS` and the colors in
`main/main.c`.

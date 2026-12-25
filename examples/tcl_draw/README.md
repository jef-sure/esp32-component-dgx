# DGX Tcl Draw

A Tcl script draws on the display of a CYD (ESP32-2432S028R, a 320x240 ILI9341 on SPI). The program in C sets up the display and the [Tcl interpreter of DGX](../../docs/tcl-en.md), lends the script what it draws on and with, and runs it; the picture is drawn by the script, `main/draw.tcl`, with [the commands `dgx`](../../docs/tcl-reference-en.md#the-dgx-commands).

What the program gives the script:

- the display, as the reference `&screen`: `dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen)`;
- two fonts made at build time by `dgx_font_need()` in `main/CMakeLists.txt`, DejaVu Sans Bold of 22 px as `&title` and DejaVu Sans of 14 px as `&font`, the font `dgx text draw` takes unless `-font` names another;
- an icon made at build time from `main/icon.png` by `dgx_image_need()`, a mask of 4 bits a pixel, as `&icon`: `dgx_tcl_ref_add(&tcl, "&icon", &dgx_tcl_image_picture_type, &icon)`, with the file opened by `dgx_image_file_open()`;
- the free heap at its start, in KB, in the variable `heap_kb`, linked to a variable of the program by `dgx_tcl_link_int()`;
- memory for the screens the script makes, apart from its own: at most 8 KB of the common heap, by `dgx_tcl_draw_memory()`; the piece of the ball and that of the gauge take 7.7 KB of it.

What the screen shows:

1. A dark blue screen in a blue frame. At the top, in yellow, the title "Tcl draws on DGX", and under it, in grey, how much heap was free at the start, "… kb of heap free", and beside it a yellow icon, drawn by `dgx image draw` with `-paper`, so that its soft edges are mixed with the paper. In the top right corner, a gauge of 270 degrees: a grey ring, its blue part and a red needle, all with soft edges, showing how far across its box the ball is.
2. A row of four shapes, each with its name under it: a red rectangle in a white frame, a green circle in a white ring, a fan of nine lines from red to blue, and a square of 40x40 pixels drawn one by one, red growing to the right and green down.
3. Below them a box in a blue frame, where an orange ball flies and bounces off the sides, 25 frames a second. Each frame is drawn in a piece of memory of 28x28 pixels that `dgx vscreen new` made, the old place of the ball and the new one, and `dgx vscreen copy` sends the piece to the display whole: the ball does not blink.

The letters have soft edges, and `-bg` gives each text the color of the paper under it: a display behind a bus cannot be read back, so without it the edges would be hard. The gauge is drawn by `dgx ring` and `dgx wedge` with `-soft` in a piece of memory of 56x56 pixels, where the soft edges are mixed with the paper, and `dgx vscreen copy` sends it whole five times a second; the needle moves by less than a pixel at a time, as the commands take coordinates with a fraction.

The script is compiled with the firmware. `dgx_tcl_need(draw.tcl)` in `main/CMakeLists.txt` makes it a module of bytecode, `dgx_asset_draw`; a misspelt command, a wrong number of words or a color that is not an integer stops the build with its file and line. The firmware keeps only the commands the script calls, and `dgx_tcl_init()` adds the commands `dgx` because it calls them.

CYD pins of the display: SPI2, MOSI 13, MISO 12, SCLK 14, CS 15, DC 2, backlight 21, no reset line.

Build and flash from this directory:

```sh
idf.py set-target esp32
idf.py flash monitor
```

After the log of the start, the port shows the heap, the time the script took to draw the picture, and every 250 frames how long they took, 10000 ms while the script keeps its pace:

```
I (…) tcl_draw: … bytes of heap free
tcl_draw: the picture drawn in … ms
tcl_draw: 250 frames in 10000 ms
tcl_draw: 250 frames in 10000 ms
```

An error in the script that nothing catches ends it, and the program logs it with the file, the line and the chain of calls.

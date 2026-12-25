# DGX Tcl Chart

A Tcl script draws a chart on the display of a CYD (ESP32-2432S028R, a 320x240 ILI9341 on SPI). The program in C sets up the display and the [Tcl interpreter of DGX](../../docs/tcl-en.md), lends the script what it draws on and with, and runs it; the chart is made and drawn by the script, `main/chart.tcl`, with [the commands `dgx` of charts](../../docs/tcl-reference-en.md#dgx-chart-new).

What the program gives the script:

- the display, as the reference `&screen`: `dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen)`;
- a font made at build time by `dgx_font_need()` in `main/CMakeLists.txt`, DejaVu Sans of 12 px, as `&font`, which the title and the labels of the axes take;
- the drawing memory of its chart, apart from its own memory: at most 4 KB of the common heap, by `dgx_tcl_draw_memory()`.

What the screen shows:

1. A dark blue screen with the title "Temperature and humidity" in yellow, and in the top right corner a ring whose blue part is the humidity now.
2. A chart of the last 60 seconds: the humidity as translucent blue bars on the scale on the right, in %, and over them the temperature as a soft orange curve on the scale on the left, in degrees with one decimal. A grid crosses the field at the steps of the left scale and at every tenth second, and the seconds are written under it.
3. Every second a new value of each comes in at the right and the others move to the left. When the values leave the range of a scale, the scale changes, the chart is drawn whole and its axes with it.

The values are made up by the script from sines; a program with a sensor gives them as commands of its own, as `[temperature]` in the [reference](../../docs/tcl-reference-en.md#dgx-chart-pie) does.

The chart keeps the values in tenths of a degree, as integers, and the left axis writes them with `-decimals 1`. The series are drawn in the order the script adds them, each over the ones before, so the bars come first. A display behind a bus cannot be read back: `-paper` gives the soft edges of the curve and the translucent bars the color they are mixed with, and the axes take it too, so that their labels drawn again when a scale changes leave nothing of the old ones.

The script is compiled with the firmware. `dgx_tcl_need(chart.tcl)` in `main/CMakeLists.txt` makes it a module of bytecode, `dgx_asset_chart`; a misspelt command, a wrong number of words or a color that is not an integer stops the build with its file and line. The firmware keeps only the commands the script calls.

CYD pins of the display: SPI2, MOSI 13, MISO 12, SCLK 14, CS 15, DC 2, backlight 21, no reset line.

Build and flash from this directory:

```sh
idf.py set-target esp32
idf.py flash monitor
```

After the log of the start, the port shows the heap, and every 60 values how long they took, 60000 ms while the script keeps its pace:

```
I (…) tcl_chart: … bytes of heap free
tcl_chart: 60 values in 60000 ms
```

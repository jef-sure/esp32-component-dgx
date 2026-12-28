# DGX

[Русская версия](https://github.com/jef-sure/esp32-component-dgx/blob/main/README-ru.md)

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/banner-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/banner-light.png" width="800" alt="DGX: display graphics for microcontrollers, drawn by DGX itself">
</picture>

DGX is a graphics toolkit for microcontrollers. I started writing it years
ago, back when most people reached for Adafruit GFX or TFT_eSPI, and I wanted
something shaped to my own taste: a clean split between bus, screen and
drawing code, no hidden global state, and several equal screens at once.

Today it is an ESP-IDF component with drivers for most common panel
controllers, from small OLEDs on I2C to MIPI-DSI panels on the ESP32-P4.
Every panel is driven the same way, whatever its bus: SPI, QSPI, I2C, an
8-bit parallel bus, parallel RGB or MIPI-DSI; a virtual screen in memory is
one more display like the others. [DGX-UI](https://components.espressif.com/components/jef-sure/dgx-ui) (widgets),
[DGX-DI](https://components.espressif.com/components/jef-sure/dgx-di) (touch input),
[DGX-GE](https://components.espressif.com/components/jef-sure/dgx-ge) (a game engine) and
[DGX-LVGL](https://components.espressif.com/components/jef-sure/dgx-lvgl) (LVGL on DGX) build on it.

Part of a program can be written in Tcl. DGX carries a dialect of Tcl 8.6:
scripts are compiled to bytecode when the firmware is built, so a misspelt
command stops the build, and run from flash beside the C code of the
program. They draw with the commands `dgx`, drive GPIO, call commands the
program writes in C, and pause without stopping the task that runs them; a
console on the serial port runs Tcl typed on the chip. A display is not
needed:
[tcl_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_hello)
only blinks the LED of the board and answers its button. Peripherals and
the network, from I²C and sound to Wi-Fi, HTTP, MQTT and BLE, come to scripts
from [DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra). With DGX-UI a whole
page of widgets is a Tcl script with Tk-style commands: `column`, `row`,
`label`, `button`, `scale`, `checkbutton`. See
[Scripts in Tcl](#scripts-in-tcl).

Besides the usual drawing primitives:

- text with anti-aliased edges;
- dots that morph one glyph into another, and handwritten text written stroke
  by stroke;
- shapes placed between pixels, in sixteenths of a pixel, so that slow motion
  moves smoothly: rings, arcs, needles, ellipses, rounded rectangles, polygons
  and lines through points, painted with a color or a gradient, with hard or
  soft edges;
- textures on any convex quad, its corners between pixels too: turned,
  stretched, skewed or in perspective, the texels mixed bilinearly, with an
  opacity for each texel;
- palettes, crossfades and a translucent overlay layer, even on displays that
  cannot be read back;
- fonts from TTF and OTF files and pictures from PNG, JPEG, GIF and SVG files,
  declared in CMake and made for the board at build time, sized in points or
  millimetres for its display;
- pictures, fonts, texts and scripts in a pack of files (romfs), a partition
  of the flash read in place and written without the program;
- a JPEG decoder of its own for pictures kept as JPEG: it runs on both
  processors where the chip has two, and on an ESP32-S3 uses the vector
  instructions too, drawing a 320x240 photo in 10.2 ms where esp_new_jpeg
  takes 17.3; an ESP32-P4 decodes by its hardware;
- charts of values with axes: lines, smooth curves and bars on scales of
  round steps found from the values, charts that take new values and draw
  only what they change, pies and rings;
- QR codes of a text, as large as a rectangle takes;
- MIPI-DSI panels of an ESP32-P4 without tearing, and a picture drawn small
  shown scaled and smoothed on a large display;
- a window on a PC that stands for the display and counts the time its bus
  would take.

DGX draws a moving picture in memory and sends it whole, so nothing flickers.
Drawing straight on an SPI display is not tuned the way LovyanGFX tunes it, so
that the same code serves every bus and every chip. On QSPI and MIPI-DSI
displays DGX is faster than LovyanGFX, twice as fast on QSPI, measured with
the PDQ graphics test on the same boards: see [How fast](#how-fast).

Every picture in this README was drawn by DGX's own code, run on a PC.

## Contents

- [Getting started](#getting-started)
- [A minimal example](#a-minimal-example)
- [Recipes](#recipes)
  - [Animation without flicker](#animation-without-flicker)
  - [Text in your own font](#text-in-your-own-font)
  - [A dial with a needle](#a-dial-with-a-needle)
  - [Scripts in Tcl](#scripts-in-tcl)
  - [More recipes](#more-recipes)
- [Examples](#examples)
- [Components that work with DGX](#components-that-work-with-dgx)
- [Projects built with DGX](#projects-built-with-dgx)
- [How fast](#how-fast)
  - [Tcl beside Lua](#tcl-beside-lua)
  - [Tcl beside MicroPython](#tcl-beside-micropython)
- [What's in the box](#whats-in-the-box)
- [Chips](#chips)
- [Documentation](#documentation)
- [License](#license)

## Getting started

New to ESP32 and ESP-IDF? [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md)
goes from nothing to programs of your own in five small steps, each one
first in a window on the computer, then on a board.

DGX is an ESP-IDF component, published in the
[ESP Component Registry](https://components.espressif.com/components/jef-sure/dgx)
as `jef-sure/dgx`. It has run on boards with the ESP32, ESP32-C3, ESP32-S3
and ESP32-P4, and is written to work on every ESP32 chip of ESP-IDF; a
transport appears in `menuconfig` only on a chip that has it. Which chip has
which: [Chips](#chips).
Add it to a project:

```sh
idf.py add-dependency "jef-sure/dgx^0.13.4"
```

or put it into `main/idf_component.yml` yourself:

```yaml
dependencies:
  jef-sure/dgx: "^0.13.4"
```

Then enable the drivers you need in `menuconfig`, under the **DGX** menu. A
driver is offered only once a transport it works on is enabled, so enable both;
in `sdkconfig.defaults` a driver option without its transport is silently
dropped, and the link fails later. Virtual screens, which most recipes below
draw into, need `CONFIG_DGX_ENABLE_VSCREEN`. To work on DGX itself, check the
repository out under `components/` instead; a git submodule at
`components/dgx` works well.

To start from a program that already runs, make a new project of one of the
[examples](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples):

```sh
compote project create-from-example -p my_project jef-sure/dgx:hw_morph_demo
```

The project takes DGX from the registry and has its DGX options in
`sdkconfig.defaults` already. The README of each example names the board it
was written for, the CYD (ESP32-2432S028R) most often, and its pins.

## A minimal example

Here's a complete setup for an ST7789 panel over SPI:

```c
#include "bus/dgx_spi_esp32.h"
#include "drivers/st7789.h"
#include "dgx_bits.h"
#include "dgx_colors.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "fonts/LiberationSansRegular12.h"

// 1. create a bus
dgx_bus_protocols_t *bus =
  dgx_spi_init(SPI3_HOST, SPI_DMA_CH_AUTO,
               GPIO_NUM_23, GPIO_NUM_19,
               GPIO_NUM_18, GPIO_NUM_5,
               GPIO_NUM_27, 40 * 1000 * 1000);

// 2. create a screen on top of that bus
dgx_screen_t *scr = dgx_st7789_init(bus, GPIO_NUM_33, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_ST7789_240X320);

// 3. draw something
dgx_fill_rectangle(scr, 0, 0, scr->width, scr->height,
                   DGX_BLACK(dgx_rgb_to_16));
const dgx_font_context_t text = {.scr = scr, .font = &LiberationSansRegular12,
                                 .color = DGX_WHITE(dgx_rgb_to_16)};
dgx_font_draw(&text, 10, 18, "Hello world");
```

[examples/screen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/screen_demo) is the same program in full,
for an ILI9341 on the usual pins of an ESP32.

## Recipes

Short answers to the things people look for first: four of them here, the rest
[by topic](#more-recipes). Most recipes name a complete example to run and
read; the functions are listed in the [API
reference](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#api-reference).

### Animation without flicker

Draw each frame into a virtual screen in RAM, then send the finished frame
to the panel in one go.

```c
#include "dgx_vscreen.h"

dgx_screen_t *frame = dgx_vscreen_init(scr->width, scr->height, 16, DgxScreenRGB);

for (int x = 0; x < scr->width; ++x) {
    dgx_fill_rectangle(frame, 0, 0, frame->width, frame->height, DGX_BLACK(dgx_rgb_to_16));
    dgx_fill_circle(frame, x, frame->height / 2, 12, DGX_CYAN(dgx_rgb_to_16));
    dgx_vscreen_to_screen(scr, 0, 0, frame, 0);
}
```

To send only what has changed, keep a batch open on the virtual screen and
ask it for the changed rectangle. Open the batch once, before anything is
drawn, and leave it open. Any batch that closes at depth 0, including one a
drawing function opens for itself, passes the changes to the virtual
screen's `update_screen()`, which does nothing, and they are lost.

```c
dgx_screen_batch_begin(frame);          // once, before anything is drawn, and left open

draw_something(frame);
int left, top, width, height;
if (dgx_screen_take_dirty(frame, &left, &top, &width, &height)) {
    dgx_vscreen_region_to_screen(scr, left, top, frame, left, top, width, height, 0);
}
```

Example: [examples/hw_soft_pen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_soft_pen_demo). More calls:
[Virtual screens](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#virtual-screens-api).

### Text in your own font

DGX comes with a few fonts, in `src/fonts/`:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/fonts-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/fonts-light.png" width="700" alt="The fourteen bundled fonts, each shown in itself beside its name: bitmap fonts, dot fonts glowing, the weather symbols, the handwritten font">
</picture>

When they are not enough, `font2c` converts a TTF or BDF font into a C
source/header pair. Give it the pixel size and the Unicode ranges you need:

```sh
cc font2c/font2c.c -o font2c/font2c $(pkg-config --cflags --libs freetype2)
./font2c/font2c path/to/YourFont.ttf 16 0x20 0x7e 0x410 0x44f
```

Move the `.c` file into `src/fonts/` and the `.h` file into
`include/fonts/`, and use the font like a bundled one; the next build picks
the new file up by itself:

```c
#include "fonts/YourFontRegular16.h"

const dgx_font_context_t text = {.scr = scr, .font = &YourFontRegular16, .color = color};
dgx_font_draw(&text, 10, 30, "Привет");
```

Details: [font2c/README.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/font2c/README.md).

A glyph that comes out wrong on the panel is fixed by hand in the font
editor, [font-editor/index.html](https://github.com/jef-sure/esp32-component-dgx/blob/main/font-editor/README.md): open the `.c`,
redraw the glyph and save the patch, `YourFontRegular16.patch.json`. Then
make the font again with it, `./font2c/font2c -p YourFontRegular16.patch.json
path/to/YourFont.ttf 16 ...`; a font made at build time finds its patch by
itself, see "Glyphs fixed by hand" in [docs/fonts-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md).

### A dial with a needle

A ring with round ends and a gradient for the value, ticks and a needle as
wedges, lines whose width changes from end to end. Places and sizes are in
sixteenths of a pixel, so the needle moves by less than a pixel a frame
without jumping.

```c
#define S(v) ((int)lroundf((v) * DGX_SUBPIXEL))
const float x = cx + 0.5f, y = cy + 0.5f;                 // the centre of the pixel (cx, cy)
const float at = 225.0f - 270.0f * value / 100;           // degrees, counter-clockwise, 90 up

dgx_ring_t ring = {.x = S(x), .y = S(y), .r_inner = S(81), .r_outer = S(95), .from = -45, .to = 225, .round = true,
                   .paint = {.color = dim, .flags = DGX_PAINT_SOFT}};
dgx_fill_ring_with(scr, &ring);                            // the track
ring.from  = at;                                           // the value, green to red from left to right
ring.paint = (dgx_paint_t){.color = green, .color2 = red, .gx = {S(x - 95), S(x + 95)}, .gy = {S(y), S(y)},
                           .flags = DGX_PAINT_SOFT | DGX_PAINT_LINEAR};
dgx_fill_ring_with(scr, &ring);

const float a = at * (float)M_PI / 180;
dgx_wedge_t needle = {.x = {S(x), S(x + 74 * cosf(a))}, .y = {S(y), S(y - 74 * sinf(a))},
                      .width = {S(9), S(1.6f)}, .round = true, .paint = {.color = red, .flags = DGX_PAINT_SOFT}};
dgx_draw_wedge_with(scr, &needle);
dgx_ellipse_t hub = {.x = S(x), .y = S(y), .rx = S(7.5f), .ry = S(7.5f), .paint = {.color = white, .flags = DGX_PAINT_SOFT}};
dgx_fill_ellipse_with(scr, &hub);
```

The soft edges are mixed with what the screen has, so draw the dial into a
screen that can be read: a virtual screen, or a display kept in memory such
as the CO5300 and a DSI one. On a display behind a bus give
`DGX_PAINT_PAPER` with the color under the dial in `paper`. The rules:
[Shapes between pixels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#shapes-between-pixels).
Example: [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo), the scene DIAL, beside the same
dial drawn by the calls in whole pixels.

### Scripts in Tcl

DGX includes an interpreter for a dialect of Tcl 8.6, enabled by
`CONFIG_DGX_ENABLE_TCL=y`. A script is compiled to bytecode when the
firmware is built: a misspelt command or a wrong number of arguments stops
the build with the file and the line, and the module runs from flash. The
interpreter has no task of its own. It runs in the loop of the program, and
`after 900` pauses only the script that called it, while the task goes on
drawing.

```cmake
idf_component_register(SRCS "main.c")
dgx_tcl_need(blink.tcl)
```

```tcl
# the red LED of the CYD lights while GPIO 4 is low
gpio set 4 1
gpio mode 4 output
while {1} {
    gpio set 4 0; after 100
    gpio set 4 1; after 900
}
```

The C part is a dozen lines in `app_main()`: the memory of the interpreter,
the module, the loop. See [What main.c does](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-start-en.md#what-mainc-does).

A script draws on the screens the program lends it. The program names the
display and the fonts with `dgx_tcl_ref_add()` before it starts the script, see
[The dgx set](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-en.md#the-dgx-set).
It draws with the commands `dgx`:

```tcl
dgx fill &screen 0x0a1430
dgx text draw &screen 10 30 "Tcl draws on DGX" -font &title -color 0xffc828 -bg 0x0a1430
dgx circle &screen 122 90 20 0x48c060 -fill

# a gauge drawn in memory of its own and sent whole, so that its soft edges mix with the paper
set gauge [dgx vscreen new 56 56]
proc gauge {value} {
    global gauge
    set to [expr {225 - 2.7 * $value}]
    dgx fill $gauge 0x0a1430
    dgx ring $gauge 28 28 21 25 0x303848 -from 225 -to -45 -round -soft
    dgx ring $gauge 28 28 21 25 0x40c0ff -from 225 -to $to -round -soft
    dgx vscreen copy $gauge &screen 256 8
}
gauge 60
```

Example: [examples/tcl_draw](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_draw).

DGX-UI builds pages of widgets on this Tcl with Tk-style commands. A row of a
thermostat: a label, and a switch bound to the variable `heat`:

```tcl
set heat 1
row -gap 4 -height 40 {
    label .state -style text -text Heating -rest -stretch
    label -text Heat -width 44 -stretch
    checkbutton -variable heat -width 72 -height 40
}
```

The script runs in the loop of DGX-UI, which draws the page and takes the
touch; the C part of such a program is one call. See
[Pages in Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/en/tk.md) and the example
[tcl_hello](https://github.com/jef-sure/esp32-component-dgx-ui/tree/main/examples/tcl_hello) of DGX-UI.

Commands of the program written in C come from a file of descriptions, and
the build checks every call of a script against it. The firmware keeps only
the commands its scripts call: on an ESP32 Tcl adds 129 KB of flash to a
firmware that runs a script (ESP-IDF 6.1, `-Os`), and the sizes on other
chips and with every command are in
[Size](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-en.md#size). With `CONFIG_DGX_TCL_COMPILER=y` the chip
compiles text too, so that a console on the serial port runs what is typed.
Getting started, the basics lesson by lesson, the reference and the C API are
in [Tcl scripts](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md).
Everything the dialect leaves out of Tcl 8.6 is listed with the reasons in
[What is left out](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-reference-en.md#what-is-left-out),
and every other difference in
[Differences from Tcl 8.6](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-reference-en.md#differences-from-tcl-86).

Peripherals and network protocols come to scripts from the component
[DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra) ([source](https://github.com/jef-sure/esp32-component-dgx-tcl-extra)),
as commands and TclOO classes. A command that waits for a bus or for the
network pauses only the script that called it: the waiting runs in tasks of
the component, and the task of the interpreter goes on with the screen and
the other scripts.

```tcl
i2c_bus create bus0 -sda 21 -scl 22
i2c_device create sensor -bus bus0 -address 0x44
sensor write [binary format H* 2400]
set bytes [sensor read 6]
```

What it gives scripts:

- the chip and memory: `esp info`, settings in NVS, buffers in internal RAM
  or PSRAM;
- peripherals: ADC, PWM and a servo, I²C, SPI, UART, RS-485 and Modbus RTU,
  addressable LEDs, touch pins, a pulse counter, RMT, MCPWM, TWAI (CAN),
  sound out through I²S or PWM and in through I²S, a USB HID keyboard;
- the network: a Wi-Fi station, an HTTP server with WebSocket, mDNS, the
  `clock` command with SNTP, an HTTP and HTTPS client, MQTT, TCP and UDP
  sockets, a WebSocket client, Modbus TCP;
- Bluetooth LE: a GATT server and a GATT client.

Chip information, NVS, buffers, ADC, PWM, I²C, SPI and UART are always
built; every other set is turned on in `menuconfig`, and of the sets built
`dgx_tcl_init()` adds only those the scripts call. Lessons for the ESP32-S3
go from the RGB LED to a web page, an NTP clock and BLE:
[examples/s3_tutorial](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/README.md).

### More recipes

**[Text and fonts](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-light.png" width="500" alt="DejaVu Sans at 16 px in one bit and in 4 bits a pixel, as large as on a display and four times as large">
</picture>

- <a id="fonts-made-at-build-time"></a>[Fonts made at build time](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-en.md#fonts-made-at-build-time): TTF and OTF files declared in CMake, rendered at the size and with the characters the program needs.
- <a id="text-with-soft-edges"></a>[Text with soft edges](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-en.md#text-with-soft-edges): anti-aliased fonts of 2 and 4 bits a pixel, and numbers that change without blinking.
- <a id="scrolling-text"></a>[Scrolling text](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-en.md#scrolling-text): a terminal, a ticker, the hardware scroll of an ILI9341.

**[Gauges, charts and shapes](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-light.png" width="700" alt="A chart of a day: the temperature as a smooth curve over a shaded area, the rain as bars of a scale of their own, three axes; a ring of slices">
</picture>

- <a id="a-gauge"></a>[A gauge](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-gauge): a ring that fills with the value and redraws only what has changed.
- <a id="a-pie-chart-arcs-a-wi-fi-icon"></a>[A pie chart, arcs, a Wi-Fi icon](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-pie-chart-arcs-a-wi-fi-icon): sectors and arcs by their angles.
- <a id="a-graph"></a>[A graph](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-graph): a line of any width through a list of readings, straight or smooth.
- <a id="a-chart-with-axes"></a>[A chart with axes](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-chart-with-axes): lines, curves, bars and pies of your own arrays, with a grid, axes and labels, also as the values come.
- <a id="a-qr-code"></a>[A QR code](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-qr-code): an address or a Wi-Fi network for the camera of a phone.
- <a id="a-circle-with-a-soft-edge"></a>[A circle with a soft edge](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-circle-with-a-soft-edge): a filled circle with the soft edge of the pen.
- <a id="shapes-with-gradients-translucent-between-pixels"></a>[Shapes with gradients, translucent, between pixels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#shapes-with-gradients-translucent-between-pixels): rings, wedges, ellipses, rounded rectangles, polygons and lines in sixteenths of a pixel.

**[Pictures and sprites](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-light.png" width="640" alt="A small picture three times as large: by squares, by Scale3x and by Scale3xSFX">
</picture>

- <a id="a-picture-at-any-size-and-angle"></a>[A picture at any size and angle](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#a-picture-at-any-size-and-angle): a picture scaled, turned, mirrored or in perspective, onto any four corners.
- <a id="pixel-art-made-larger"></a>[Pixel art made larger](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#pixel-art-made-larger): 1.5, 2, 3 or 4 times, by squares or smoothed by Scale2x and Scale3x.
- <a id="a-sprite-or-an-icon-from-flash"></a>[A sprite or an icon from flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#a-sprite-or-an-icon-from-flash): pictures of 1, 4 and 8 bits, transparent, mirrored, in other colors.
- <a id="an-icon-or-a-logo-straight-on-the-display"></a>[An icon or a logo straight on the display](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#an-icon-or-a-logo-straight-on-the-display): a picture of one color or in RGB565, with no virtual screen.
- <a id="pictures-from-png-files"></a>[Pictures from PNG files](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#pictures-from-png-files): PNG and SVG files made into pictures for the display when the program is built.
- <a id="a-jpeg-picture"></a>[A JPEG picture](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#a-jpeg-picture): a photo decoded straight onto the screen, larger than the memory of the chip too.
- <a id="files-in-a-partition-of-their-own-romfs"></a>[Files in a partition of their own (romfs)](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#files-in-a-partition-of-their-own-romfs): pictures, fonts, texts and scripts flashed apart from the program and read in place.

**[Palettes, fades and translucency](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-light.png" width="516" alt="Three buttons with a faint shadow over a picture of tiles and rings: the layer solid, and the whole layer at 150 of 255">
</picture>

- <a id="a-palette-a-fade-and-a-flash"></a>[A palette, a fade and a flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md#a-palette-a-fade-and-a-flash): a table of 256 colors changed for a whole frame, without redrawing a pixel.
- <a id="crossfade-between-two-pictures"></a>[Crossfade between two pictures](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md#crossfade-between-two-pictures): one picture turned into another by steps of alpha.
- <a id="a-soft-shape-stamped-anywhere"></a>[A soft shape stamped anywhere](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md#a-soft-shape-stamped-anywhere): a shape drawn once and put over any picture in any color, size and opacity.
- <a id="translucent-buttons-over-a-picture"></a>[Translucent buttons over a picture](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md#translucent-buttons-over-a-picture): one translucent layer over everything that goes to the display.

**[Handwriting and morphing](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-light.png" width="560" alt="A handwritten line, finished and half written">
</picture>

- <a id="handwritten-text"></a>[Handwritten text](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-en.md#handwritten-text): a text written by strokes, at once or at the pace of a pen.
- <a id="morph-handwritten-text"></a>[Morph handwritten text](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-en.md#morph-handwritten-text): one written word turning into another.
- <a id="morph-one-glyph-into-another"></a>[Morph one glyph into another](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-en.md#morph-one-glyph-into-another): the dots of one symbol flying to the places of another.

**[Displays](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md)**

- <a id="a-monochrome-oled"></a>[A monochrome OLED](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#a-monochrome-oled): SSD1306, SSD1309, SH1106, ST7565R and ST7920, drawn with the same calls.
- <a id="an-e-paper-panel-of-black-white-and-red"></a>[An e-paper panel of black, white and red](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#an-e-paper-panel-of-black-white-and-red): an SSD1680 panel: draw, refresh, keep the picture with no power.
- <a id="a-mipi-dsi-display-without-tearing"></a>[A MIPI-DSI display without tearing](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#a-mipi-dsi-display-without-tearing): two frame buffers on an ESP32-P4, a whole picture in one batch.
- <a id="rotate-the-screen"></a>[Rotate the screen](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#rotate-the-screen): landscape, upside down, mirrored, by one call.
- <a id="draw-from-several-tasks"></a>[Draw from several tasks](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#draw-from-several-tasks): one task owns the display, or a mutex guards each batch.
- <a id="lvgl-on-top-of-dgx"></a>[LVGL on top of DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#lvgl-on-top-of-dgx): a DGX screen as an LVGL display.

**Arduino and the computer**

- <a id="an-arduino-sketch"></a>[An Arduino sketch](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-en.md#an-arduino-sketch): Arduino and ESP-IDF calls in one sketch, built by ESP-IDF or PlatformIO.
- <a id="an-effect-on-the-computer"></a>[An effect on the computer](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-en.md#an-effect-on-the-computer): the effect in a window on a PC, before it goes to a board.

## Examples

Each example is an ESP-IDF project with its own README. Each names
`jef-sure/dgx` in `main/idf_component.yml` with an `override_path` to the
repository it sits in, so built from a checkout it takes that DGX; ESP-IDF 6
warns that the name differs unless the checkout is a directory called
`dgx`. A copy of an example elsewhere, without the `override_path` line,
takes DGX from the ESP Component Registry. From a checkout:

```sh
cd examples/screen_demo
idf.py set-target esp32
idf.py flash monitor
```

| Example | Board | What it shows |
| --- | --- | --- |
| [first_steps_1_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_1_hello) | CYD, or any board of boards | a greeting in the middle of the screen, your name and colors; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [first_steps_2_text](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_2_text) | CYD, or any board of boards | the time since the start and the taps on the display, changing in place; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [first_steps_3_shapes](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_3_shapes) | CYD, or any board of boards | a picture of rectangles, circles, triangles and lines, colors by name; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [first_steps_4_motion](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_4_motion) | CYD, or any board of boards | a ball that bounces and goes where you tap, drawn without flicker; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [first_steps_5_pictures](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_5_pictures) | CYD, or any board of boards | a JPEG photo made to fit the screen, an icon of a PNG with soft edges; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [screen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/screen_demo) | ESP32 with an ILI9341 | a graphics test: fills, text, lines, rectangles, circles, triangles |
| [arduino_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/arduino_demo) | CYD | DGX in an Arduino sketch: `setup()`, `loop()` and Arduino as an ESP-IDF component |
| [fonts_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/fonts_demo) | CYD | fonts made at build time: a title in millimeters, a paragraph in a face picked by rules, a clock in a bundled font |
| [soft_text_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_text_demo) | CYD | fonts of 4 bits a pixel beside fonts of one bit on light and dark paper, a counter drawn over itself, text over a picture; the times of drawing a line |
| [dsi_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/dsi_demo) | JC1060P470, JC8012P4A1C or VIEWE UEP4S070 (ESP32-P4, 7-inch or 10.1-inch MIPI-DSI) | the same kind of test for a DSI display, update modes, an even frame rate, the board measured and the numbers kept |
| [figures_scroll_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/figures_scroll_demo) | CYD or JC1060P470 | a pie chart, arcs, a Wi-Fi icon, a scrolling terminal and chart; prints timings |
| [chart_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/chart_demo) | CYD | a day of weather with three axes, a chart whose values move left, a sweep drawn straight onto the display, a pie and a ring; each timed |
| [graphicstest](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/graphicstest) | CYD, JC4827W543 or JC1060P470 | the PDQ graphics test of Adafruit_GFX, TFT_eSPI and LovyanGFX made with DGX, its table in the log and on the screen; see [How fast](#how-fast) |
| [texture_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/texture_demo) | CYD | a textured card scaled, rotated and wobbled |
| [soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo) | Waveshare ESP32-S3-Touch-AMOLED-1.32 (CO5300, round 466x466) | a dial, shapes, a chart, a textured card and a gauge, each drawn in whole pixels with hard edges beside the same placed between pixels with soft edges; gradients, translucent paint, an alpha map; each timed |
| [sprite_palette_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/sprite_palette_demo) | CYD | sprites of 1, 4 and 8 bits in maps of colors, mirrored, turned and clipped; day, night, lightning and a fade by the color table alone |
| [gif_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/gif_demo) | CYD | three GIF animations made into files of pictures at build time, each frame drawn when its time comes: a spinner, a bouncing ball, a bar played three times; also on the computer, by `make run` |
| [jpeg_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/jpeg_demo) | CYD | JPEG pictures from flash and read piece by piece, a large one made smaller, moving under the screen with only its seen part decoded, made larger and turned; each timed; also on the computer, by `make run` |
| [pixel_scale_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/pixel_scale_demo) | CYD, JC1060P470 or JC8012P4A1C | a small picture two, three and four times as large by squares, Scale2x and Scale3x, Scale2xSFX and Scale3xSFX, each timed |
| [alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo) | CYD, JC1060P470 or JC8012P4A1C | two pictures fading into each other, a soft shape put by a mask many times over a picture, a translucent layer of buttons with a faint shadow over a picture that scrolls; each timed |
| [flip_clock_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/flip_clock_demo) | CYD | a flip clock with network time through board-setup; the cards flip as textured quads |
| [morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo) | CYD | words morphing letter by letter; also on the computer, by `make run` or for the linux target of ESP-IDF ([An effect on the computer](#an-effect-on-the-computer)) |
| [glyph_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/glyph_morph_demo) | CYD | one large symbol morphing into the next |
| [weather_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/weather_morph_demo) | CYD | the weather symbols of a clock morphing in the order weather takes |
| [life_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/life_morph_demo) | CYD | Conway's Game of Life with morphing generations |
| [hw_font_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_font_demo) | CYD | a text written by hand, stroke by stroke |
| [hw_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_morph_demo) | CYD | handwritten words morphing one into another |
| [hw_soft_pen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_soft_pen_demo) | CYD or JC1060P470 | handwriting with a soft pen, lines that move to make room |
| [tcl_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_hello) | CYD | a Tcl script blinks the LED of the board and answers its button |
| [tcl_draw](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_draw) | CYD | a Tcl script draws on the display with the commands `dgx` |
| [tcl_console](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_console) | CYD | Tcl typed on the serial port, compiled on the chip, while scripts it started go on |
| [tcl_chart](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_chart) | CYD | a Tcl script makes a chart of a temperature and a humidity, pushes a value a second and draws its axes and a ring |
| [romfs_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/romfs_demo) | CYD | an icon, a font, a text and a Tcl script in a pack of a partition of their own, updated by `idf.py res-flash` without the program |
| [tcl_panel](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_panel) | CYD | a firmware of two parts: a program with every command of Tcl, flashed once, and a pack with the script and all it shows, replaced from an SD card or by cable; it also gives a kit that makes such packs without ESP-IDF |
| [st7796s_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/st7796s_demo) | ESP32 with a 320x480 ST7796S module on SPI | a check of a module: named colors and ramps at 16 and 18 bits a pixel, the eight ways the screen can lie on the panel, the time of a fill |
| [nv3007_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/nv3007_demo) | ESP32-C3 with a 2.79" 142x428 NV3007 bar module on SPI | a check of a module: named colors and ramps, the eight ways the screen can lie on the panel, the time of a fill, lines one pixel wide |
| [ssd1322_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/ssd1322_demo) | ESP32 with a 3.12" SSD1322 OLED on the 8-bit parallel bus | 16 grays, text in two fonts, lines and circles, a gray ramp |
| [ssd1680_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/ssd1680_demo) | ESP32 with the WeAct Studio 2.9" e-paper module of black, white and red | text, the three colors and figures in landscape, the eight ways the screen can lie on the panel; the time of a refresh in the log |

A CYD (Cheap Yellow Display) is an ESP32-2432S028R: an ESP32 with a
320x240 ILI9341 on SPI.

## Components that work with DGX

Each of these is in the ESP Component Registry and adds to DGX what a
program around a display needs:

- [jef-sure/dgx-ui](https://components.espressif.com/components/jef-sure/dgx-ui) ([source](https://github.com/jef-sure/esp32-component-dgx-ui)): a widget
  toolkit: buttons, sliders, lists, fields, pictures, popups and pages in rows
  and columns, worked by a finger, keys or a knob; values that come as
  messages from other tasks, animation only while a widget asks for time.
  A page can be written in Tcl with Tk-style commands, compiled when the firmware
  is built like any script of DGX:
  [Pages in Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/en/tk.md).
- [jef-sure/dgx-di](https://components.espressif.com/components/jef-sure/dgx-di) ([source](https://github.com/jef-sure/esp32-component-dgx-di)): touch input. The
  fingers of a touch panel become fingers of the display, turned with the
  screen; a calibration measured on the board, gestures in millimetres,
  buttons the program draws, a translucent game pad and a keyboard on the
  display. A GSL3680 driver, and any panel of `esp_lcd_touch`.
- [jef-sure/dgx-ge](https://components.espressif.com/components/jef-sure/dgx-ge) ([source](https://github.com/jef-sure/esp32-component-dgx-ge)): a small engine of 2D
  and 2.5D games: an indexed frame sent by its changes and scaled, pictures
  from a pack in flash, actors living by animation scripts, tiles, masks,
  dialogs, a sound mixer.
- [jef-sure/boards](https://components.espressif.com/components/jef-sure/boards) ([source](https://github.com/jef-sure/esp32-component-boards)): a program written once,
  its board chosen when it is built. The component sets up the display,
  touch, sound, radio, buttons and buses of a board of its catalog or of your
  own, or a window on the computer that shows the display of the chosen
  board; the program asks for parts by kind, never by the board's name.
- [jef-sure/dgx-lvgl](https://components.espressif.com/components/jef-sure/dgx-lvgl) ([source](https://github.com/jef-sure/esp32-component-dgx-lvgl)): LVGL on the
  displays of DGX, see [LVGL on top of DGX](#lvgl-on-top-of-dgx).
- [jef-sure/board-setup](https://components.espressif.com/components/jef-sure/board-setup) ([source](https://github.com/jef-sure/esp32-component-board-setup)): Wi-Fi from
  a phone, the time from the network and a page of settings. A device with no
  network shows a QR code on its display, and the application ESP BLE
  Provisioning gives it a network over BLE; the page of settings is made at
  build time from an HTML form of the program. Example:
  [examples/flip_clock_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/flip_clock_demo).
- [jef-sure/dgx-tcl-extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra) ([source](https://github.com/jef-sure/esp32-component-dgx-tcl-extra)): peripherals and the
  network for Tcl scripts of DGX, as commands and TclOO classes: ADC, PWM,
  I²C, SPI, UART, Modbus, addressable LEDs, sound, Wi-Fi, HTTP, MQTT,
  sockets, the time from SNTP and BLE. A command that waits pauses only its
  script. See [Scripts in Tcl](#scripts-in-tcl).

## Projects built with DGX

- [handwritten-clock](https://github.com/jef-sure/handwritten-clock): a
  weather clock in a handwritten font of Bézier curves. The digits of the
  time flow into one another, the temperature and the name of the city are
  written stroke by stroke, and the weather symbol is made of dots that flow
  into the next symbol. It runs on a CYD and on the Guition JC1060P470 and
  JC8012P4A1C, an ESP32-P4 with a 7-inch or a 10.1-inch MIPI-DSI display.
- [esp32-co2-station](https://github.com/jef-sure/esp32-co2-station): a CO2
  meter on an ESP32-C3 with an SCD41 sensor and a round 1.28-inch GC9A01
  display: a gauge and animated digits of a dot font, the readings sent to
  Home Assistant over MQTT.
- [tcl_aircon](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/examples/tcl_aircon/README.md):
  a wall panel for a TCL air conditioner, written in Tcl, an example of
  DGX-UI. It takes the place of the Wi-Fi module of the unit and speaks to it
  by a UART, without a cloud: a dial sets the temperature, tiles choose the
  mode, the fan and the louvres. With no air conditioner connected it plays
  one, so a CYD alone is enough to try it.
- [dotview-clock](https://github.com/jef-sure/dotview-clock): a clock on two
  1.5-inch 128x128 SSD1351 OLEDs driven by an ESP32, the hours on one and the
  minutes on the other, its dot-matrix digits morphing into each other, with
  the weather and its forecast. It carries an early version of DGX in
  `components/dgx`.

## How fast

The PDQ graphics test that Adafruit_GFX, TFT_eSPI and LovyanGFX ship, run by
DGX as [examples/graphicstest](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/graphicstest) and by the others as their own sketch, on
the same boards. A time ends when the display has the last pixel. In
"display" every call draws straight on the display; in "memory" each test
draws into an 8-bit screen in memory, sent to the display once.

PDQ graphics test, the totals, microseconds:

| Board | Display, bus | Run | DGX | LovyanGFX | TFT_eSPI 2.5.43 |
| --- | --- | --- | ---: | ---: | ---: |
| CYD, ESP32 | ILI9341, SPI at 40 MHz | display | 2 856 245 | 1 890 211 | 1 940 743 |
| | | memory | 550 236 | | 923 460 |
| Guition JC4827W543, ESP32-S3 | NV3041A, QSPI at 32 MHz | display | 3 527 290 | 7 257 479 | |
| | | memory | 419 567 | 410 279 | |
| Guition JC8012P4A1C, ESP32-P4 | 10-inch JD9365, MIPI-DSI | display | 2 067 096 | 3 446 098 | |
| | | memory | 1 783 020 | 3 111 056 | |

LovyanGFX is 1.2.7 on the CYD, built with the Arduino core as TFT_eSPI, and
1.3.1 on the other two, built with ESP-IDF 5.5.4 as DGX.

The sketches of the other libraries set the pixels of the test "Pixels" and
send each pass of the logo between `startWrite()` and `endWrite()`, the bus
held through them; DGX draws them in a batch each the same way.

On QSPI, LovyanGFX 1.3.1 did not draw right on either board it was tried on.
With its own board file for the JC4827W543 the colors come out inverted,
windows land in wrong places and single pixels are lost; three changes to
the file cure most of it, but now and then the edge of a window is still
wrong, and a sprite of the whole screen does not come out, so its time in
memory above is not of a right picture. LovyanGFX 1.3.2
[fixes these faults](https://github.com/lovyan03/LovyanGFX/issues/1037); the
times of this board above are of 1.3.1. On a CO5300 AMOLED, the Waveshare
ESP32-S3-Touch-AMOLED-1.32, 1.3.1 drew nothing at all. DGX draws on both.

Fills and pictures take as long as the wire takes in every library. On the
SPI bus of the CYD small figures are slower in DGX: every drawing goes
through the functions of a screen and a bus, the same code for a virtual
screen and for SPI, QSPI and MIPI-DSI displays, and on SPI each small window
pays for that. On QSPI DGX draws them twice as fast as LovyanGFX; on DSI it
fills by the PPA and is faster in total, as fast in single pixels and slower
in lines.

No speed removes flicker anyway: what is drawn on the panel piece by piece
is seen piece by piece, however fast the bus. A picture without flicker is
prepared first and sent whole, which is why a DGX program draws in memory,
see [Animation without flicker](#animation-without-flicker).

Every test, the other boards, how it was measured, the numbers published for
the other libraries and what LovyanGFX draws wrong:
[docs/benchmarks-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md).

### Tcl beside Lua

[Scripts in Tcl](#scripts-in-tcl) take 61 to 72% of the time of Lua 5.5.1 and
34% of its RAM. Thirteen small programs were written in both languages and
compiled on the computer, and both interpreters ran from flash on an ESP32, a
Waveshare ESP32-S3-Zero and an ESP32-P4.

The time of a program in milliseconds, less is better, and the most RAM it
took on the ESP32 in KB, its interpreter included. The times on the ESP32 and
the ESP32-S3 are means of five builds with the code laid out differently in
flash, which changes the speed:

| Task | ESP32, Tcl | ESP32, Lua | S3, Tcl | S3, Lua | P4, Tcl | P4, Lua | RAM, Tcl | RAM, Lua |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 9.5 | 7.2 | 5.9 | 5.4 | 2.7 | 2.6 | 5.1 | 12.1 |
| `circles` | 2.7 | 3.2 | 2.3 | 2.7 | 1.1 | 1.5 | 3.2 | 9.9 |
| `fire` | 49.2 | 227.2 | 32.8 | 185.2 | 15.1 | 109.0 | 16.0 | 65.8 |
| `heapsort` | 12.7 | 9.0 | 9.9 | 7.5 | 5.4 | 4.0 | 5.0 | 14.0 |
| `levenshtein` | 15.8 | 37.6 | 10.3 | 19.0 | 5.4 | 10.9 | 5.5 | 24.4 |
| `life` | 7.8 | 28.9 | 6.9 | 19.7 | 2.3 | 11.2 | 9.7 | 28.9 |
| `mandelbrot` | 13.9 | 15.5 | 10.7 | 12.6 | 6.4 | 6.5 | 3.2 | 10.0 |
| `maze` | 15.4 | 11.4 | 9.6 | 6.5 | 4.3 | 3.4 | 15.0 | 20.5 |
| `nmea` | 22.7 | 25.2 | 27.3 | 29.7 | 3.9 | 6.9 | 5.8 | 27.6 |
| `queens` | 9.0 | 8.1 | 6.6 | 6.7 | 3.8 | 3.7 | 3.9 | 10.8 |
| `sieve` | 4.8 | 5.0 | 3.8 | 4.3 | 2.0 | 2.1 | 5.4 | 25.3 |
| `sound` | 7.5 | 22.1 | 6.0 | 17.7 | 1.7 | 10.5 | 9.3 | 18.0 |
| `words` | 11.8 | 12.8 | 11.2 | 10.4 | 3.6 | 3.6 | 8.2 | 19.0 |

By the geometric mean of the thirteen, a Tcl program takes 72% of the time of
the Lua one on the ESP32 and on the ESP32-S3, and 61% on the ESP32-P4. Tcl is
ahead most in `fire`, `life` and `sound`: one command, `vector for` or
`vector reduce`, computes an expression over all the numbers of an array, on
the ESP32-S3 and the ESP32-P4 by the vector instructions of the chip. Lua is
ahead in `heapsort` and `maze` on all three, where Tcl takes 1.3 to 1.5 times
as long, and in `balls` on the ESP32.

Lua takes less flash: 141 KB on the ESP32 with its compiler and four
libraries, against about 285 KB of Tcl with the commands of these programs,
both built with `-O2`. Of that 44 KB are the `vector` commands, which a
firmware without vectors does not hold. On a chip with 4 MB of flash and some 300 KB of free
RAM, a kilobyte of flash usually matters less than a kilobyte of RAM.

What each program does and how it was measured:
[Tcl beside Lua](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md#tcl-beside-lua).

### Tcl beside MicroPython

The same programs in Python, on MicroPython 1.29.0, take 3.7 times as long as
in Tcl on the ESP32, 3.8 times on the ESP32-S3 and 4.8 times on the ESP32-P4,
by the geometric mean of the thirteen. The time is in milliseconds. The RAM is
the most in use on the ESP32 in KB, for MicroPython with the garbage not yet
collected:

| Task | ESP32, Tcl | ESP32, MicroPython | S3, Tcl | S3, MicroPython | P4, Tcl | P4, MicroPython | RAM, Tcl | RAM, MicroPython |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 9.5 | 16.3 | 5.9 | 13.4 | 2.7 | 7.3 | 5.1 | 26.2 |
| `circles` | 2.7 | 6.3 | 2.3 | 5.2 | 1.1 | 2.9 | 3.2 | 0.7 |
| `fire` | 49.2 | 772.7 | 32.8 | 633.5 | 15.1 | 350.6 | 16.0 | 31.1 |
| `heapsort` | 12.7 | 35.1 | 9.9 | 28.7 | 5.4 | 15.3 | 5.0 | 2.8 |
| `levenshtein` | 15.8 | 46.0 | 10.3 | 34.2 | 5.4 | 19.9 | 5.5 | 42.8 |
| `life` | 7.8 | 42.9 | 6.9 | 34.9 | 2.3 | 19.8 | 9.7 | 13.3 |
| `mandelbrot` | 13.9 | 132.9 | 10.7 | 111.8 | 6.4 | 55.8 | 3.2 | 54.7 |
| `maze` | 15.4 | 42.9 | 9.6 | 34.5 | 4.3 | 20.9 | 15.0 | 10.3 |
| `nmea` | 22.7 | 22.4 | 27.3 | 21.3 | 3.9 | 6.2 | 5.8 | 19.2 |
| `queens` | 9.0 | 32.1 | 6.6 | 23.7 | 3.8 | 12.6 | 3.9 | 1.3 |
| `sieve` | 4.8 | 18.7 | 3.8 | 15.2 | 2.0 | 8.5 | 5.4 | 13.3 |
| `sound` | 7.5 | 78.1 | 6.0 | 64.3 | 1.7 | 34.4 | 9.3 | 5.2 |
| `words` | 11.8 | 29.8 | 11.2 | 18.8 | 3.6 | 8.4 | 8.2 | 26.9 |

MicroPython is ahead in `nmea` on the ESP32-S3. It keeps the core of its
interpreter in IRAM, while all the code of Tcl ran from flash.

MicroPython takes a heap of 64 KB when it starts, whatever the program needs.
Its firmware can be built with a smaller one, and then most of these programs
run in less RAM than Tcl takes.

How it was measured, and the least heap of each program:
[Tcl beside MicroPython](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md#tcl-beside-micropython).

## What's in the box

- Panel drivers for ST7735, ST7789, ST7796S, ILI9341, NV3041A, NV3007, ST77916, GC9A01, GC9B72, SSD1351, SSD1306,
  SSD1309, SH1106, ST7565R, ST7920, SSD1322, JD9165, JD9365, ST7701S and AXS15231B,
  CO5300 for AMOLED, and SSD1680 for e-paper of black, white and red; panels on parallel RGB
  described by their timing.
- SPI, QSPI, I2C, 8-bit parallel (I80), parallel RGB and MIPI-DSI
  transports, each on the chips that have it: see [Chips](#chips).
- A color RAM-backed virtual screen and a 1-bit monochrome virtual screen.
  They are useful on their own, as staging buffers for animation, or as shadow
  buffers behind monochrome controllers. A virtual screen goes to a display or
  to another screen as it is, or larger by squares or smoothed (Scale2x,
  Scale3x and their SFX variants), turned or mirrored, with transparent
  pixels; an 8-bit one through a table of colors.
- A picture drawn and sent by bands, on any color display: the program draws
  what has changed piece by piece in small buffers of internal memory. A
  CO5300 AMOLED then needs no copy of its screen, a DSI or RGB display no second
  frame buffer, and the frames are timed to the scan so that they do not tear.
- One translucent overlay layer per screen, mixed into everything that comes
  from a virtual screen: buttons over a game.
- Sprites and icons of 1, 4 or 8 bits a pixel kept in flash, drawn into an
  8-bit virtual screen with a map of colors, clipped, mirrored and rotated;
  an icon in one color drawn straight on any display; a picture in the
  colors of the display shown from flash with no copy in RAM.
- Pictures made of PNG, JPEG and SVG files when the program is built, an SVG
  at a size in points, millimetres or a share of the display, at any depth of a
  virtual screen, with their colors reduced and dithered if asked, embedded
  aligned and read in place, or read from a file system or the network;
  icons and pictures drawn with soft edges; animations of GIF files.
- A pack of files: a directory made into a romfs image at build time, with a
  version and a checksum, and read in place in a partition of the flash or in
  memory, or read in pieces from an SD card; the pictures, fonts and Tcl
  scripts of the build go into it by one word in CMake.
- JPEG pictures drawn on any screen by DGX's own decoder, by blocks with no
  picture in memory, on two processors where the chip has them and by the
  vector instructions of an ESP32-S3; on an ESP32-P4 by its hardware.
- Snapshots of a screen taken off the device over its console, made into
  `.dgxi` files and PNG pictures on the computer by `tools/dgx_snapshot.py`.
- Color tables for 8-bit virtual screens: from a palette, a ramp between two
  colors, fades and flashes, without redrawing the frame.
- A two-head compositor (`vscreen_2h`) that exposes two child screens as one
  logical screen.
- Drawing primitives — pixels, lines, lines through a list of points by a
  pen, rectangles with square or round corners, circles, ellipses, their arcs
  and sectors, triangles, filled and textured quads, a rectangle scrolled any
  way — and an arc gauge helper, its edges hard or soft. A textured quad may
  have its corners between pixels, its texels mixed and its edges soft, in
  perspective, from a texture of 8 bits with parts one sees through or with
  an opacity for each texel.
- Shapes whose places lie between pixels: rings, arcs and sectors with round
  or straight ends, wedges for needles, ellipses, rectangles with round
  corners, polygons and lines through points, straight or smooth; painted with
  a color or a linear or radial gradient, opaque or translucent, with hard or
  soft edges, on any screen.
- The same calls for every display to turn it, switch its backlight, turn
  its picture off and on, and set the brightness of an OLED.
- UTF-8 text rendering with 8-way orientation, glyph lookup, layout and bounds
  queries, fonts of 2 or 4 bits a pixel with soft (anti-aliased) edges, plus
  a small "morph" helper for animating between glyphs.
- Handwritten fonts: symbols kept as pen paths of Bezier curves, written at
  any size with a pen of any thickness, letters joined, at once or stroke by
  stroke at the pace of a pen.
- `font2c`, an offline tool that turns TTF/BDF-style fonts and handwritten
  fonts of the hw-fonts editor into C source/header pairs, and a set of
  pre-converted fonts in `src/fonts/`; a font editor that fixes glyphs of
  those fonts by hand and keeps the fixes as patches `font2c` applies.
- Fonts made at build time from needs declared in CMake by a program and
  its components: a face picked by rules or named exactly, a size in
  points, millimeters or pixels, only the characters the texts use, one
  font per face and size.

## Chips

DGX is written for every ESP32 chip that ESP-IDF supports. It reaches the
hardware through ESP-IDF: its drivers, and on SPI the `spi_ll_*` functions of
its low-level layer, which every chip has. What differs between chips, such
as the longest SPI transfer or whether DMA can read PSRAM, comes from
ESP-IDF's description of the chip. A transport is offered in `menuconfig`
only on a chip that has its peripheral; the panel drivers and everything
that draws are the same on every chip.

The transports on each chip, and the chips DGX has run on:

| Chip | SPI, QSPI, I2C | 8-bit parallel (I80) | Parallel RGB | MIPI-DSI | Run on boards |
| --- | --- | --- | --- | --- | --- |
| ESP32 | yes | yes | — | — | yes |
| ESP32-S2 | yes | yes | — | — | — |
| ESP32-S3 | yes | yes | yes | — | yes |
| ESP32-C3 | yes | — | — | — | yes |
| ESP32-C2, ESP32-C5, ESP32-C6, ESP32-C61, ESP32-H2 | yes | — | — | — | — |
| ESP32-P4 | yes | yes | yes | yes | yes |
| ESP32-S31 | yes | yes | yes | — | yes |

Among the boards: the CYD with an ESP32 and an ILI9341 on SPI; an ESP32-C3
with a GC9A01 on SPI; the Guition JC4827W543 with an ESP32-S3 and an NV3041A
on QSPI, the Waveshare ESP32-S3-Touch-AMOLED-1.32 with a CO5300 on QSPI, and
the Guition JC3248W535 with an AXS15231B on QSPI; the Guition JC1060P470,
JC8012P4A1C and JC4880P443C with an ESP32-P4 and MIPI-DSI displays; the
Guition JC1060F570C with an ESP32-S31 and a parallel RGB display. For the
other chips, a program with every driver and every header of DGX builds with
ESP-IDF 5.5.4 and 6.1, without a warning from DGX. It builds too for the
ESP32-H21 and ESP32-H4, which ESP-IDF 6.1 has as preview targets, as it has
the ESP32-S31.

On the C and H chips `SPI2_HOST` is the only SPI host for displays, and the
ESP32-C2, C3, C6 and H2 have no PSRAM: a screen kept in memory, such as that
of the CO5300 driver, 434 KB at 466x466, does not fit there. A CO5300 or
AXS15231B screen made with `no_copy` keeps none, see
[Supported panels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-en.md).

## Documentation

Beyond the recipes:

| Document | What is in it |
| --- | --- |
| [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md)) | from nothing to programs of your own: ESP-IDF, a board, five small programs |
| [API reference](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md)) | every call by header, the flags, colors and tables, buses, batches, several tasks, orientation, Kconfig options, known gaps |
| [Cookbook](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-ru.md)) | recipes by topic, listed in [More recipes](#more-recipes), and the small tasks of every program: text set right or centered, a value that changes in place, text wrapped to a width, the degree sign, a button, a progress bar, a battery icon, the backlight dimmed, a clip, two displays, a picture that looks wrong |
| [Supported panels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-ru.md)) | the controllers, their constructors and options, a panel of your own module |
| [Fonts made at build time](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md)) | needs, sizes, characters, rules, licenses, soft edges, patches |
| [Pictures from PNG files](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-ru.md)) | needs of pictures, the three kinds, colors, the files the build makes and embeds, the format |
| [A pack of files in a partition](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-ru.md)) | pictures, fonts, texts and scripts apart from the firmware: the partition, the call in CMake, reading the files, versions, an SD card, the romfs format |
| [font2c](https://github.com/jef-sure/esp32-component-dgx/blob/main/font2c/README.md), [the font editor](https://github.com/jef-sure/esp32-component-dgx/blob/main/font-editor/README.md) | converting fonts by hand, fixing glyphs |
| [Handwriting](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-ru.md)), [the pen](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pen-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pen-ru.md)) | handwritten fonts, writing at the pace of a pen, the soft pen and what it costs |
| [Morphing](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-ru.md)) | the dot morphs and their renderers |
| [A MIPI-DSI display](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-ru.md)), [how it is built](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-display-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-display-ru.md)) | using the DSI displays of an ESP32-P4, and the measurements behind it |
| [A parallel RGB display](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/rgb-display-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/rgb-display-ru.md)) | the RGB displays of an ESP32-S3 and an ESP32-S31: how the bus sends the frame, the Sunton ESP32-8048S070 and the Guition JC1060F570C, what it costs the processor |
| [The window on the computer](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-ru.md)) | several windows, mouse and keyboard, the figures of the title, scripts, the linux target of ESP-IDF |
| [An Arduino sketch](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-ru.md)) | Arduino libraries sharing a bus with a display, PlatformIO |
| [Benchmarks](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-ru.md)) | the numbers behind [How fast](#how-fast) |
| [18-bit color](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/18-bit-pixels-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/18-bit-pixels-ru.md)), [a shorter first piece](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-piece-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-piece-ru.md)), [the NV3041A of a JC4827W543](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/nv3041a-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/nv3041a-ru.md)) | RGB666 on SPI and parallel panels, how a picture starts on the wire sooner, a hard QSPI panel and how it was tamed |
| [How DGX is built and tested](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/development-en.md) | how the parts fit together, the host tests, the layout of the repository |
| [Tcl scripts](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-ru.md)) | getting started, Tcl basics, the full reference and the C API of the interpreter |
| [The API of DGX 1.0](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/changes-1.0-en.md) | what 1.0 promises to keep, and how a program moves to it from 0.12 and earlier |

## License

Copyright (c) 2021-2026 Anton Petrusevich. See [LICENSE](https://github.com/jef-sure/esp32-component-dgx/blob/main/LICENSE).

The fonts in `src/fonts/` are under the licenses of the fonts they were made
from: [src/fonts/README.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/src/fonts/README.md) names each, and
[src/fonts/licenses](https://github.com/jef-sure/esp32-component-dgx/tree/main/src/fonts/licenses) holds their texts.

`src/jpeg/tjpgd.c` and `src/jpeg/tjpgd.h` are TJpgDec R0.03, Copyright (C)
2021 ChaN, changed for DGX, under the terms written at the top of each.

`src/draw/qrcodegen_priv.h` is the QR Code generator library 1.8.0, Copyright
(c) Project Nayuki, MIT License, changed for DGX, under the terms written at
its top.

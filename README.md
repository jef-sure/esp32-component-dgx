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

Today it is an ESP-IDF component with drivers for most common display
controllers, from small I2C OLEDs to MIPI-DSI panels on the ESP32-P4. The
drawing API is the same whatever the bus: SPI, QSPI, I2C, 8-bit parallel,
parallel RGB or MIPI-DSI. A virtual screen in memory is just another display.
[DGX-UI](https://components.espressif.com/components/jef-sure/dgx-ui) (widgets),
[DGX-DI](https://components.espressif.com/components/jef-sure/dgx-di) (touch input),
[DGX-GE](https://components.espressif.com/components/jef-sure/dgx-ge) (a game engine) and
[DGX-LVGL](https://components.espressif.com/components/jef-sure/dgx-lvgl) (LVGL on DGX) are built on top of it.

You can also write parts of a program in Tcl. DGX includes an interpreter for
a dialect of Tcl 8.6. Scripts are compiled to bytecode when the firmware is
built, so a misspelled command stops the build, and the bytecode runs from
flash. Scripts can draw with the `dgx` command, drive GPIO, call commands you
write in C, and wait without blocking the task they run in. A console on the
serial port can run Tcl typed on the device. You don't need a display:
[tcl_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_hello)
just blinks the on-board LED and responds to the button.
[DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra) adds
peripherals and networking, from I²C and sound to Wi-Fi, HTTP, MQTT and BLE.
With DGX-UI, a whole page of widgets can be a Tcl script with Tk-style
commands: `column`, `row`, `label`, `button`, `scale`, `checkbutton`. See
[Scripts in Tcl](#scripts-in-tcl).

Besides the usual drawing primitives, DGX has:

- anti-aliased text;
- glyphs that morph into one another dot by dot, and handwritten text drawn
  stroke by stroke;
- shapes positioned with subpixel precision (1/16 of a pixel), so slow
  motion looks smooth: rings, arcs, needles, ellipses, rounded rectangles,
  polygons and polylines, filled with a solid color or a gradient, with hard
  or anti-aliased edges;
- textures mapped onto any convex quad, also with subpixel precision:
  rotated, stretched, skewed or in perspective, with bilinear filtering and
  per-texel opacity;
- palettes, crossfades and a translucent overlay layer, even on displays that
  can't be read back;
- fonts from TTF and OTF files and images from PNG, JPEG, GIF and SVG files,
  declared in CMake, converted at build time and sized in points or
  millimeters for the target display;
- resource packs (romfs): images, fonts, texts and scripts in their own flash
  partition, read in place and flashed separately from the firmware;
- a built-in JPEG decoder that uses both cores where the chip has two, and
  the vector instructions of the ESP32-S3, where it draws a 320x240 photo in
  10.2 ms, against 17.3 ms for esp_new_jpeg; the ESP32-P4 decodes in
  hardware;
- charts with axes: lines, smooth curves and bars, with round scale steps
  chosen automatically; live charts that redraw only what has changed; pie
  and ring charts;
- QR codes, drawn as large as the given rectangle allows;
- tear-free output to MIPI-DSI panels on the ESP32-P4, and small images
  scaled up and smoothed for a large display;
- a PC window that stands in for the display and estimates how long the bus
  transfers would take.

DGX renders animation in memory and sends finished frames, so nothing
flickers. Direct drawing on SPI displays isn't tuned the way it is in
LovyanGFX, because the same code serves every bus and every chip. On QSPI and
MIPI-DSI displays DGX is faster than LovyanGFX, twice as fast on QSPI, in the
PDQ graphics test on the same boards: see [How fast](#how-fast).

Every image in this README was rendered by DGX itself, running on a PC.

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

New to the ESP32 and ESP-IDF? [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md)
takes you from an empty computer to your own programs in five small steps.
Each step runs in a window on the computer first, then on a board.

DGX is an ESP-IDF component, published in the
[ESP Component Registry](https://components.espressif.com/components/jef-sure/dgx)
as `jef-sure/dgx`. It has been run on the ESP32, ESP32-C3, ESP32-S3,
ESP32-S31 and ESP32-P4 and is written to work on every ESP32 chip that ESP-IDF
supports. `menuconfig` offers only the buses that your chip has; see
[Chips](#chips) for the full list.

Add DGX to a project:

```sh
idf.py add-dependency "jef-sure/dgx^0.13.9"
```

or add it to `main/idf_component.yml` by hand:

```yaml
dependencies:
  jef-sure/dgx: "^0.13.9"
```

Then enable the drivers you need in `menuconfig`, under the **DGX** menu. A
driver appears only after its bus is enabled, so enable both. Be careful with
`sdkconfig.defaults`: a driver option without its bus is silently dropped, and
you find out only when linking fails. Most of the recipes below draw into
virtual screens, which need `CONFIG_DGX_ENABLE_VSCREEN`. To work on DGX
itself, check out the repository under `components/` instead; a git submodule
at `components/dgx` works well.

To start from a working program, create a project from one of the
[examples](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples):

```sh
compote project create-from-example -p my_project jef-sure/dgx:hw_morph_demo
```

The new project gets DGX from the registry, and its `sdkconfig.defaults`
already has the DGX options it needs. The README of each example names the
board it was written for, usually the CYD (ESP32-2432S028R), and the pins.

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

[examples/screen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/screen_demo) is a complete program of this kind
for an ILI9341 on the usual ESP32 pins.

## Recipes

Short answers to the most common questions. Four recipes are here, and the
rest are [grouped by topic](#more-recipes). Most of them link to a complete
example you can run; the functions are described in the [API
reference](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#api-reference).

### Animation without flicker

Draw each frame into a virtual screen in RAM, then send the finished frame
to the display in one go.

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
ask it for the dirty rectangle. Open the batch once, before drawing anything,
and never close it. When a batch closes at depth 0, including the ones that
drawing functions open internally, the pending changes go to the virtual
screen's `update_screen()`, which does nothing, and they are lost.

```c
dgx_screen_batch_begin(frame);          // once, before anything is drawn, and left open

draw_something(frame);
int left, top, width, height;
if (dgx_screen_take_dirty(frame, &left, &top, &width, &height)) {
    dgx_vscreen_region_to_screen(scr, left, top, frame, left, top, width, height, 0);
}
```

Example: [examples/hw_soft_pen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_soft_pen_demo). More functions:
[Virtual screens](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#virtual-screens-api).

### Text in your own font

DGX comes with a few fonts, in `src/fonts/`:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/fonts-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/fonts-light.png" width="700" alt="The fourteen bundled fonts, each with its name set in the font: bitmap fonts, glowing dot fonts, weather symbols, the handwritten font">
</picture>

If you need another font, `font2c` converts TTF or BDF files into a C
source/header pair. Give it the pixel size and the Unicode ranges you need:

```sh
cc font2c/font2c.c -o font2c/font2c $(pkg-config --cflags --libs freetype2)
./font2c/font2c path/to/YourFont.ttf 16 0x20 0x7e 0x410 0x44f
```

Move the `.c` file to `src/fonts/` and the `.h` file to `include/fonts/`, and
use the font like a bundled one. The next build picks up the new file
automatically:

```c
#include "fonts/YourFontRegular16.h"

const dgx_font_context_t text = {.scr = scr, .font = &YourFontRegular16, .color = color};
dgx_font_draw(&text, 10, 30, "Привет");
```

Details: [font2c/README.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/font2c/README.md).

If a glyph doesn't look right on the display, you can fix it by hand in the
font editor, [font-editor/index.html](https://github.com/jef-sure/esp32-component-dgx/blob/main/font-editor/README.md): open
the `.c` file, redraw the glyph and save the patch,
`YourFontRegular16.patch.json`. Then regenerate the font with the patch:
`./font2c/font2c -p YourFontRegular16.patch.json path/to/YourFont.ttf 16 ...`.
Fonts generated at build time find their patches automatically, see "Glyphs
fixed by hand" in [docs/fonts-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md).

### A dial with a needle

The dial is a ring with rounded ends and a gradient that shows the value. The
needle is a wedge, a line that gets narrower from one end to the other, and
so are the ticks. Positions and sizes are in sixteenths of a pixel, so the
needle can move by less than a pixel per frame without jumping.

```c
#define S(v) ((int)lroundf((v) * DGX_SUBPIXEL))
const float x = cx + 0.5f, y = cy + 0.5f;                 // the center of the pixel (cx, cy)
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

Anti-aliased edges are blended with what is already on the screen, so draw the
dial on a screen that can be read back: a virtual screen, or a display whose
image is kept in memory, such as a CO5300 or a DSI panel. For a display that
can only be written to, set `DGX_PAINT_PAPER` and put the background color in
`paper`. The details are in
[Shapes between pixels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#shapes-between-pixels).
Example: the DIAL scene of [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo), next to the same
dial drawn with whole-pixel functions.

### Scripts in Tcl

DGX includes an interpreter for a dialect of Tcl 8.6, enabled with
`CONFIG_DGX_ENABLE_TCL=y`. Scripts are compiled to bytecode when the firmware
is built. A misspelled command or a wrong number of arguments stops the build
and reports the file and line. The compiled module runs from flash. The
interpreter doesn't create a task of its own: it runs in your program's loop,
and `after 900` pauses only the script that called it, while the task keeps
drawing.

```cmake
idf_component_register(SRCS "main.c")
dgx_tcl_need(blink.tcl)
```

```tcl
# the red LED of the CYD is on while GPIO 4 is low
gpio set 4 1
gpio mode 4 output
while {1} {
    gpio set 4 0; after 100
    gpio set 4 1; after 900
}
```

The C side is a dozen lines in `app_main()`: memory for the interpreter, the
module and the loop. See [What main.c does](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-start-en.md#what-mainc-does).

A script draws on the screens that the program shares with it. Before
starting the script, the program registers the display and the fonts by name
with `dgx_tcl_ref_add()`, see
[The dgx set](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-en.md#the-dgx-set).
The script then draws with the `dgx` command:

```tcl
dgx fill &screen 0x0a1430
dgx text draw &screen 10 30 "Tcl draws on DGX" -font &title -color 0xffc828 -bg 0x0a1430
dgx circle &screen 122 90 20 0x48c060 -fill

# draw the gauge off-screen and send it whole, so its soft edges blend with the background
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

DGX-UI adds Tk-style commands for building pages of widgets. Here is a row
from a thermostat page: a label and a switch bound to the variable `heat`:

```tcl
set heat 1
row -gap 4 -height 40 {
    label .state -style text -text Heating -rest -stretch
    label -text Heat -width 44 -stretch
    checkbutton -variable heat -width 72 -height 40
}
```

The script runs in the DGX-UI loop, which draws the page and handles touch;
the C side of such a program is a single call. See
[Pages in Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/en/tk.md) and the
[tcl_hello](https://github.com/jef-sure/esp32-component-dgx-ui/tree/main/examples/tcl_hello) example in DGX-UI.

Commands that you write in C are listed in a description file, and the build
checks every call to them in the scripts. The firmware includes only the
commands that the scripts actually use. On an ESP32, Tcl adds 129 KB of flash
to a firmware that runs a script (ESP-IDF 6.1, `-Os`); for other chips and
for the full set of commands see
[Size](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-c-api-en.md#size). With `CONFIG_DGX_TCL_COMPILER=y` the
compiler is included in the firmware too, and a serial console can run what
you type. A getting-started guide, step-by-step lessons, the reference and the
C API are in [Tcl scripts](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md).
[What is left out](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-reference-en.md#what-is-left-out)
lists the parts of Tcl 8.6 that the dialect doesn't have, with the reasons,
and [Differences from Tcl 8.6](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-reference-en.md#differences-from-tcl-86)
covers everything else.

[DGX Tcl Extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra) ([source](https://github.com/jef-sure/esp32-component-dgx-tcl-extra))
gives scripts access to peripherals and network protocols through commands and
TclOO classes. A command that has to wait for a bus or the network pauses only
the script that called it. The waiting is done in the component's own tasks,
so the interpreter task keeps updating the screen and running other scripts.

```tcl
i2c_bus create bus0 -sda 21 -scl 22
i2c_device create sensor -bus bus0 -address 0x44
sensor write [binary format H* 2400]
set bytes [sensor read 6]
```

It covers:

- the chip and its memory: `esp info`, settings in NVS, buffers in internal
  RAM or PSRAM;
- peripherals: ADC, PWM and servos, I²C, SPI, UART, RS-485 and Modbus RTU,
  addressable LEDs, touch pins, a pulse counter, RMT, MCPWM, TWAI (CAN),
  audio output over I2S or PWM and input over I2S, a USB HID keyboard;
- networking: Wi-Fi station, an HTTP server with WebSocket, mDNS, the `clock`
  command with SNTP, an HTTP/HTTPS client, MQTT, TCP and UDP sockets, a
  WebSocket client, Modbus TCP;
- Bluetooth LE: a GATT server and a GATT client.

Chip information, NVS, buffers, ADC, PWM, I²C, SPI and UART are always built
in. The other sets are enabled in `menuconfig`, and `dgx_tcl_init()` registers
only the ones your scripts use. A series of lessons for the ESP32-S3 goes from
the RGB LED to a web page, an NTP clock and BLE:
[examples/s3_tutorial](https://github.com/jef-sure/esp32-component-dgx-tcl-extra/blob/main/examples/s3_tutorial/README.md).

### More recipes

**[Text and fonts](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-light.png" width="500" alt="DejaVu Sans at 16 px with 1 and 4 bits per pixel, at display size and enlarged four times">
</picture>

- <a id="fonts-made-at-build-time"></a>[Fonts made at build time](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-en.md#fonts-made-at-build-time): TTF and OTF files declared in CMake and rendered at the size you need, with only the characters the program uses.
- <a id="text-with-soft-edges"></a>[Text with soft edges](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-en.md#text-with-soft-edges): anti-aliased fonts with 2 or 4 bits per pixel, and numbers that change without flicker.
- <a id="scrolling-text"></a>[Scrolling text](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-text-en.md#scrolling-text): a terminal, a ticker, and hardware scrolling on an ILI9341.

**[Gauges, charts and shapes](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-light.png" width="700" alt="A chart of one day: temperature as a smooth curve over a shaded area, rain as bars with their own scale, three axes; a ring chart">
</picture>

- <a id="a-gauge"></a>[A gauge](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-gauge): a ring that fills up with the value and redraws only what has changed.
- <a id="a-pie-chart-arcs-a-wi-fi-icon"></a>[A pie chart, arcs, a Wi-Fi icon](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-pie-chart-arcs-a-wi-fi-icon): sectors and arcs given by their angles.
- <a id="a-graph"></a>[A graph](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-graph): a line of any width through a series of readings, straight or smoothed.
- <a id="a-chart-with-axes"></a>[A chart with axes](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-chart-with-axes): lines, curves, bars and pies from your own arrays, with a grid, axes and labels, for stored or live data.
- <a id="a-qr-code"></a>[A QR code](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-qr-code): a web address or a Wi-Fi network to scan with a phone.
- <a id="a-circle-with-a-soft-edge"></a>[A circle with a soft edge](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#a-circle-with-a-soft-edge): a filled circle with an anti-aliased edge.
- <a id="shapes-with-gradients-translucent-between-pixels"></a>[Shapes with gradients, translucent, between pixels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-figures-en.md#shapes-with-gradients-translucent-between-pixels): rings, wedges, ellipses, rounded rectangles, polygons and lines positioned to 1/16 of a pixel.

**[Pictures and sprites](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-light.png" width="640" alt="A small image enlarged three times: as plain squares, with Scale3x and with Scale3xSFX">
</picture>

- <a id="a-picture-at-any-size-and-angle"></a>[A picture at any size and angle](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#a-picture-at-any-size-and-angle): an image scaled, rotated, mirrored or in perspective, mapped onto any four corners.
- <a id="pixel-art-made-larger"></a>[Pixel art made larger](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#pixel-art-made-larger): 1.5x, 2x, 3x or 4x, as plain squares or smoothed with Scale2x and Scale3x.
- <a id="a-sprite-or-an-icon-from-flash"></a>[A sprite or an icon from flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#a-sprite-or-an-icon-from-flash): 1, 4 and 8-bit images with transparency, mirrored or recolored.
- <a id="an-icon-or-a-logo-straight-on-the-display"></a>[An icon or a logo straight on the display](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#an-icon-or-a-logo-straight-on-the-display): a one-color or RGB565 image, without a virtual screen.
- <a id="pictures-from-png-files"></a>[Pictures from PNG files](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#pictures-from-png-files): PNG and SVG files converted for the display when the program is built.
- <a id="a-jpeg-picture"></a>[A JPEG picture](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#a-jpeg-picture): a photo decoded directly to the screen, even one that doesn't fit in the chip's memory.
- <a id="files-in-a-partition-of-their-own-romfs"></a>[Files in a partition of their own (romfs)](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-pictures-en.md#files-in-a-partition-of-their-own-romfs): images, fonts, texts and scripts flashed separately from the program and read in place.

**[Palettes, fades and translucency](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-light.png" width="516" alt="Three buttons with a faint shadow over an image of tiles and rings: the layer opaque, and the whole layer at 150 of 255">
</picture>

- <a id="a-palette-a-fade-and-a-flash"></a>[A palette, a fade and a flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md#a-palette-a-fade-and-a-flash): changing a table of 256 colors for the whole frame without redrawing a pixel.
- <a id="crossfade-between-two-pictures"></a>[Crossfade between two pictures](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md#crossfade-between-two-pictures): one image fades into another in steps of alpha.
- <a id="a-soft-shape-stamped-anywhere"></a>[A soft shape stamped anywhere](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md#a-soft-shape-stamped-anywhere): a shape drawn once and placed over any image in any color, size and opacity.
- <a id="translucent-buttons-over-a-picture"></a>[Translucent buttons over a picture](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-effects-en.md#translucent-buttons-over-a-picture): one translucent layer over everything sent to the display.

**[Handwriting and morphing](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-en.md)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-light.png" width="560" alt="A handwritten line, finished and half finished">
</picture>

- <a id="handwritten-text"></a>[Handwritten text](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-en.md#handwritten-text): text drawn stroke by stroke, all at once or at the speed of a pen.
- <a id="morph-handwritten-text"></a>[Morph handwritten text](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-en.md#morph-handwritten-text): one handwritten word turns into another.
- <a id="morph-one-glyph-into-another"></a>[Morph one glyph into another](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-handwriting-en.md#morph-one-glyph-into-another): the dots of one symbol fly into place to form another.

**[Displays](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md)**

- <a id="a-monochrome-oled"></a>[A monochrome OLED](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#a-monochrome-oled): SSD1306, SSD1309, SH1106, ST7565R and ST7920, drawn with the same functions.
- <a id="an-e-paper-panel-of-black-white-and-red"></a>[An e-paper panel of black, white and red](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#an-e-paper-panel-of-black-white-and-red): an SSD1680 panel: draw, refresh, and keep the image with the power off.
- <a id="an-e-paper-panel-of-16-grays"></a>[An e-paper panel of 16 grays](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#an-e-paper-panel-of-16-grays): the panel of an M5Paper behind an IT8951: pictures in 16 grays, fast changes in black and white.
- <a id="a-mipi-dsi-display-without-tearing"></a>[A MIPI-DSI display without tearing](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#a-mipi-dsi-display-without-tearing): two frame buffers on an ESP32-P4, a whole frame in one batch.
- <a id="rotate-the-screen"></a>[Rotate the screen](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#rotate-the-screen): landscape, upside down or mirrored, with one call.
- <a id="draw-from-several-tasks"></a>[Draw from several tasks](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#draw-from-several-tasks): one task owns the display, or a mutex protects each batch.
- <a id="lvgl-on-top-of-dgx"></a>[LVGL on top of DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-displays-en.md#lvgl-on-top-of-dgx): a DGX screen as an LVGL display.

**Arduino and the computer**

- <a id="an-arduino-sketch"></a>[An Arduino sketch](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-en.md#an-arduino-sketch): Arduino and ESP-IDF calls in one sketch, built with ESP-IDF or PlatformIO.
- <a id="an-effect-on-the-computer"></a>[An effect on the computer](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-en.md#an-effect-on-the-computer): try an effect in a window on a PC before flashing it to a board.

## Examples

Each example is an ESP-IDF project with its own README. In
`main/idf_component.yml` it depends on `jef-sure/dgx` with an `override_path`
that points to the repository it is in, so an example built from a checkout
uses the DGX from that checkout. ESP-IDF 6 prints a warning about the name
unless the checkout directory is called `dgx`. If you copy an example
elsewhere, remove the `override_path` line, and it will get DGX from the ESP
Component Registry. To build from a checkout:

```sh
cd examples/screen_demo
idf.py set-target esp32
idf.py flash monitor
```

| Example | Board | What it shows |
| --- | --- | --- |
| [first_steps_1_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_1_hello) | CYD, or any board that [boards](https://components.espressif.com/components/jef-sure/boards) supports | a greeting in the middle of the screen, with your name and colors; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [first_steps_2_text](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_2_text) | CYD, or any board that [boards](https://components.espressif.com/components/jef-sure/boards) supports | the time since start and the number of taps, updated in place; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [first_steps_3_shapes](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_3_shapes) | CYD, or any board that [boards](https://components.espressif.com/components/jef-sure/boards) supports | a drawing made of rectangles, circles, triangles and lines, with named colors; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [first_steps_4_motion](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_4_motion) | CYD, or any board that [boards](https://components.espressif.com/components/jef-sure/boards) supports | a ball that bounces and goes where you tap, without flicker; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [first_steps_5_pictures](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/first_steps_5_pictures) | CYD, or any board that [boards](https://components.espressif.com/components/jef-sure/boards) supports | a JPEG photo scaled to fit the screen and a PNG icon with soft edges; [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) |
| [screen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/screen_demo) | ESP32 with an ILI9341 | a graphics test: fills, text, lines, rectangles, circles, triangles |
| [arduino_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/arduino_demo) | CYD | DGX in an Arduino sketch: `setup()`, `loop()` and Arduino as an ESP-IDF component |
| [fonts_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/fonts_demo) | CYD | fonts generated at build time: a title sized in millimeters, a paragraph in a typeface chosen by rules, a clock in a bundled font |
| [soft_text_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_text_demo) | CYD | 4-bit fonts next to 1-bit fonts on light and dark backgrounds, a counter redrawn in place, text over an image; with timings for drawing a line |
| [dsi_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/dsi_demo) | JC1060P470, JC8012P4A1C or VIEWE UEP4S070 (ESP32-P4 with a 7-inch or 10.1-inch MIPI-DSI display) | a similar test for a DSI display: update modes, a steady frame rate, and measuring the board and saving the results |
| [figures_scroll_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/figures_scroll_demo) | CYD or JC1060P470 | a pie chart, arcs, a Wi-Fi icon, a scrolling terminal and chart; prints timings |
| [chart_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/chart_demo) | CYD | one day of weather with three axes, a chart that scrolls left as new values arrive, a sweep drawn directly to the display, a pie and a ring; with timings |
| [graphicstest](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/graphicstest) | CYD, JC4827W543 or JC1060P470 | the PDQ graphics test from Adafruit_GFX, TFT_eSPI and LovyanGFX ported to DGX, with the results in the log and on the screen; see [How fast](#how-fast) |
| [texture_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/texture_demo) | CYD | a textured card scaled, rotated and wobbled |
| [soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo) | Waveshare ESP32-S3-Touch-AMOLED-1.32 (CO5300, round 466x466) | a dial, shapes, a chart, a textured card and a gauge, each drawn both ways: whole-pixel with hard edges and subpixel with soft edges; gradients, translucency, an alpha map; with timings |
| [sprite_palette_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/sprite_palette_demo) | CYD | 1, 4 and 8-bit sprites with color maps, mirrored, rotated and clipped; day, night, lightning and a fade done with the color table alone |
| [gif_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/gif_demo) | CYD | three GIF animations converted to image files at build time, with each frame drawn on time: a spinner, a bouncing ball and a bar that plays three times; also runs on a PC with `make run` |
| [jpeg_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/jpeg_demo) | CYD | JPEG images from flash and read in chunks: a large one scaled down, one that moves under the screen with only the visible part decoded, one enlarged and rotated; with timings; also runs on a PC with `make run` |
| [pixel_scale_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/pixel_scale_demo) | CYD, JC1060P470 or JC8012P4A1C | a small image enlarged 2x, 3x and 4x as plain squares and with Scale2x, Scale3x, Scale2xSFX and Scale3xSFX; with timings |
| [alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo) | CYD, JC1060P470 or JC8012P4A1C | two images that fade into each other, a soft shape stamped many times over an image through a mask, a translucent layer of buttons with a faint shadow over a scrolling image; with timings |
| [flip_clock_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/flip_clock_demo) | CYD | a flip clock that gets the time from the network through board-setup; the cards flip as textured quads |
| [morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo) | CYD | words that morph letter by letter; also runs on a PC with `make run`, or built for the ESP-IDF linux target ([An effect on the computer](#an-effect-on-the-computer)) |
| [glyph_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/glyph_morph_demo) | CYD | one large symbol morphs into the next |
| [weather_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/weather_morph_demo) | CYD | the weather symbols of a clock morph into one another in the order the weather usually changes |
| [life_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/life_morph_demo) | CYD | Conway's Game of Life where each generation morphs into the next |
| [hw_font_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_font_demo) | CYD | handwritten text drawn stroke by stroke |
| [hw_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_morph_demo) | CYD | handwritten words that morph into one another |
| [hw_soft_pen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_soft_pen_demo) | CYD or JC1060P470 | handwriting with a soft pen, and lines that move to make room |
| [tcl_hello](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_hello) | CYD | a Tcl script blinks the on-board LED and responds to the button |
| [tcl_draw](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_draw) | CYD | a Tcl script draws on the display with the `dgx` command |
| [tcl_console](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_console) | CYD | Tcl typed on the serial port and compiled on the chip, while the scripts it started keep running |
| [tcl_chart](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_chart) | CYD | a Tcl script that creates a temperature and humidity chart, adds a value every second and draws the axes and a ring |
| [tcl_flip_clock](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_flip_clock) | CYD | the flip clock written in Tcl: the cards, the falling flaps, the date and the button are in the script; Wi-Fi is set up from a phone's browser |
| [romfs_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/romfs_demo) | CYD | an icon, a font, a text and a Tcl script packed into their own partition, which `idf.py res-flash` updates without touching the program |
| [tcl_panel](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_panel) | CYD | firmware in two parts: a program with all the Tcl commands, flashed once, and a pack with the script and its resources, replaced from an SD card or over the cable; also builds a kit for making such packs without ESP-IDF |
| [st7796s_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/st7796s_demo) | ESP32 with a 320x480 ST7796S module on SPI | a check of a display module: named colors and gradients at 16 and 18 bits per pixel, all eight orientations, fill time |
| [nv3007_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/nv3007_demo) | ESP32-C3 with a 2.79" 142x428 NV3007 bar module on SPI | a check of a display module: named colors and gradients, all eight orientations, fill time, lines one pixel wide |
| [ssd1322_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/ssd1322_demo) | ESP32 with a 3.12" SSD1322 OLED on the 8-bit parallel bus | 16 shades of gray, text in two fonts, lines and circles, a gray gradient |
| [ssd1680_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/ssd1680_demo) | ESP32 with the WeAct Studio 2.9" black, white and red e-paper module | text, three colors and shapes in landscape, all eight orientations; the refresh time in the log |
| [it8951_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/it8951_demo) | M5Paper: an ESP32 with a 960x540 e-paper panel of 16 grays | the grays, soft edges, the five refresh modes, a fast counter, all eight orientations; the refresh times in the log |

The CYD (Cheap Yellow Display) is the ESP32-2432S028R board: an ESP32 with a
320x240 ILI9341 on SPI.

## Components that work with DGX

These components are in the ESP Component Registry and cover what a program
with a display usually needs besides graphics:

- [jef-sure/dgx-ui](https://components.espressif.com/components/jef-sure/dgx-ui) ([source](https://github.com/jef-sure/esp32-component-dgx-ui)): a widget
  toolkit with buttons, sliders, lists, input fields, images, popups and
  pages, laid out in rows and columns and operated by touch, buttons or a
  rotary knob. Other tasks send new values as messages, and animation runs
  only when a widget asks for it. Pages can also be written in Tcl with
  Tk-style commands and are compiled with the firmware like any other DGX
  script: [Pages in Tcl](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/docs/en/tk.md).
- [jef-sure/dgx-di](https://components.espressif.com/components/jef-sure/dgx-di) ([source](https://github.com/jef-sure/esp32-component-dgx-di)): touch input. It
  reports touches in screen coordinates that follow the rotation of the
  screen, and has on-device calibration, gestures measured in millimeters,
  buttons drawn by your program, a translucent game pad and an on-screen
  keyboard. It includes a GSL3680 driver and works with any `esp_lcd_touch`
  panel.
- [jef-sure/dgx-ge](https://components.espressif.com/components/jef-sure/dgx-ge) ([source](https://github.com/jef-sure/esp32-component-dgx-ge)): a small engine for
  2D and 2.5D games: an indexed frame that is scaled and sent as changes
  only, images from a pack in flash, actors driven by animation scripts,
  tiles, masks, dialogs and a sound mixer.
- [jef-sure/boards](https://components.espressif.com/components/jef-sure/boards) ([source](https://github.com/jef-sure/esp32-component-boards)): write a program once
  and choose the board when you build it. The component sets up the display,
  touch, sound, radio, buttons and buses of a board from its catalog, of your
  own board, or of a window on the computer that shows the display of the
  chosen board. The program asks for parts by kind, never by board name.
- [jef-sure/dgx-lvgl](https://components.espressif.com/components/jef-sure/dgx-lvgl) ([source](https://github.com/jef-sure/esp32-component-dgx-lvgl)): LVGL on
  DGX displays, see [LVGL on top of DGX](#lvgl-on-top-of-dgx).
- [jef-sure/board-setup](https://components.espressif.com/components/jef-sure/board-setup) ([source](https://github.com/jef-sure/esp32-component-board-setup)): Wi-Fi
  setup from a phone, network time and a settings page. A device without a
  network shows a QR code on its display, and the ESP BLE Provisioning app
  sends it the Wi-Fi credentials over BLE. The settings page is generated at
  build time from an HTML form you write. Example:
  [examples/flip_clock_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/flip_clock_demo).
- [jef-sure/dgx-tcl-extra](https://components.espressif.com/components/jef-sure/dgx-tcl-extra) ([source](https://github.com/jef-sure/esp32-component-dgx-tcl-extra)): peripherals and
  networking for DGX Tcl scripts, as commands and TclOO classes: ADC, PWM,
  I²C, SPI, UART, Modbus, addressable LEDs, sound, Wi-Fi, HTTP, MQTT,
  sockets, SNTP time and BLE. A command that waits pauses only its own
  script. See [Scripts in Tcl](#scripts-in-tcl).

## Projects built with DGX

- [handwritten-clock](https://github.com/jef-sure/handwritten-clock): a
  weather clock in a handwritten font made of Bézier curves. The digits of the
  time morph into one another, the temperature and the city name are written
  stroke by stroke, and the weather symbol is made of dots that rearrange
  themselves into the next symbol. It runs on a CYD and on two ESP32-P4
  boards with MIPI-DSI displays, the 7-inch Guition JC1060P470 and the
  10.1-inch JC8012P4A1C.
- [esp32-co2-station](https://github.com/jef-sure/esp32-co2-station): a CO2
  meter on an ESP32-C3 with an SCD41 sensor and a round 1.28-inch GC9A01
  display. It shows a gauge and animated digits in a dot-matrix font, and
  sends the readings to Home Assistant over MQTT.
- [tcl_aircon](https://github.com/jef-sure/esp32-component-dgx-ui/blob/main/examples/tcl_aircon/README.md):
  a wall panel for a TCL air conditioner, written in Tcl; one of the DGX-UI
  examples. It replaces the Wi-Fi module of the air conditioner and talks to
  it over UART, without a cloud. A dial sets the temperature, and tiles select
  the mode, the fan speed and the louver position. With no air conditioner
  connected it simulates one, so a CYD is all you need to try it.
- [dotview-clock](https://github.com/jef-sure/dotview-clock): an ESP32 clock
  with two 1.5-inch 128x128 SSD1351 OLEDs, one for the hours and one for the
  minutes. Its dot-matrix digits morph into one another, and it also shows the
  weather and the forecast.

## How fast

This is the PDQ graphics test that ships with Adafruit_GFX, TFT_eSPI and
LovyanGFX. DGX runs it as [examples/graphicstest](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/graphicstest),
the other libraries as their own sketch, all on the same boards. Each timing
ends when the display has received the last pixel. In the "display" runs every
call draws directly to the display. In the "memory" runs each test draws into
an 8-bit screen in memory, which is sent to the display once.

PDQ graphics test, total time in microseconds:

| Board | Display, bus | Run | DGX | LovyanGFX | TFT_eSPI 2.5.43 |
| --- | --- | --- | ---: | ---: | ---: |
| CYD, ESP32 | ILI9341, SPI at 40 MHz | display | 2 856 245 | 1 890 211 | 1 940 743 |
| | | memory | 550 236 | | 923 460 |
| Guition JC4827W543, ESP32-S3 | NV3041A, QSPI at 32 MHz | display | 3 527 290 | 7 257 479 | |
| | | memory | 419 567 | 410 279 | |
| Guition JC8012P4A1C, ESP32-P4 | 10-inch JD9365, MIPI-DSI | display | 2 067 096 | 3 446 098 | |
| | | memory | 1 783 020 | 3 111 056 | |

LovyanGFX is version 1.2.7 on the CYD, built with the Arduino core like
TFT_eSPI, and version 1.3.1 on the other two boards, built with ESP-IDF 5.5.4
like DGX.

In the sketches of the other libraries, the "Pixels" test and each pass of the
logo are wrapped in `startWrite()` and `endWrite()`, which keeps the bus
acquired; DGX wraps each of them in a batch in the same way.

On QSPI, LovyanGFX 1.3.1 did not render correctly on either of the boards I
tried. With its own board file for the JC4827W543, colors are inverted,
windows end up in the wrong place and single pixels are lost. Three changes to
that file fix most of it, but the edge of a window is still wrong now and
then, and a full-screen sprite is not drawn correctly, so its "memory" time
above does not correspond to a correct image. LovyanGFX 1.3.2
[fixes these bugs](https://github.com/lovyan03/LovyanGFX/issues/1037); the
times for this board above were measured with 1.3.1. On a CO5300 AMOLED, the
Waveshare ESP32-S3-Touch-AMOLED-1.32, version 1.3.1 drew nothing at all. DGX
draws correctly on both.

For fills and images the bus is the bottleneck in every library. Small shapes
on the CYD's SPI bus are slower in DGX: every drawing call goes through the
common screen and bus functions, which are the same for virtual screens and
for SPI, QSPI and MIPI-DSI displays, and on SPI every small window pays for
that. On QSPI, DGX draws small shapes twice as fast as LovyanGFX. On DSI it
fills with the PPA and is faster overall, equally fast with single pixels and
slower with lines.

Speed alone does not remove flicker, though: whatever is drawn on the panel
piece by piece is seen piece by piece, no matter how fast the bus is. To avoid
flicker, an image has to be prepared first and sent whole, which is why DGX
programs draw in memory, see
[Animation without flicker](#animation-without-flicker).

For the individual tests, the other boards, the method, the figures published
for the other libraries and the rendering errors of LovyanGFX, see
[docs/benchmarks-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md).

### Tcl beside Lua

[Scripts in Tcl](#scripts-in-tcl) take 54 to 66% of the time that Lua 5.5.1
needs, and 34% of its RAM. I wrote fourteen small programs in both languages.
The scripts were compiled on the computer, and both interpreters ran from
flash on an ESP32, a Waveshare ESP32-S3-Zero and an ESP32-P4.

The table shows the run time in milliseconds (less is better) and the peak RAM
use on the ESP32 in KB, including the interpreter. The ESP32 and ESP32-S3
times are averages over at least five builds with different code placement in flash,
because placement affects the speed:

| Task | ESP32, Tcl | ESP32, Lua | S3, Tcl | S3, Lua | P4, Tcl | P4, Lua | RAM, Tcl | RAM, Lua |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 8.0 | 7.2 | 6.0 | 5.4 | 2.7 | 2.6 | 5.1 | 12.1 |
| `circles` | 2.7 | 3.2 | 2.3 | 2.7 | 1.1 | 1.5 | 3.2 | 9.9 |
| `fire` | 48.0 | 227.2 | 30.6 | 185.2 | 14.0 | 109.0 | 15.4 | 65.8 |
| `heapsort` | 13.0 | 9.0 | 9.7 | 7.5 | 5.1 | 4.0 | 5.0 | 14.0 |
| `levenshtein` | 13.8 | 37.6 | 9.7 | 19.0 | 5.5 | 10.9 | 5.5 | 24.4 |
| `life` | 7.7 | 28.9 | 6.9 | 19.7 | 2.3 | 11.2 | 9.4 | 28.9 |
| `mandelbrot` | 13.5 | 15.5 | 10.2 | 12.6 | 6.2 | 6.5 | 3.2 | 10.0 |
| `maze` | 13.2 | 11.4 | 9.8 | 6.5 | 4.3 | 3.4 | 15.0 | 20.5 |
| `nmea` | 21.6 | 25.2 | 27.5 | 29.7 | 3.9 | 6.9 | 5.8 | 27.6 |
| `plasma` | 18.2 | 71.8 | 15.9 | 56.6 | 4.3 | 32.7 | 10.0 | 23.6 |
| `queens` | 9.8 | 8.1 | 6.6 | 6.7 | 3.6 | 3.7 | 3.9 | 10.8 |
| `sieve` | 4.3 | 5.0 | 3.4 | 4.3 | 1.8 | 2.1 | 5.4 | 25.3 |
| `sound` | 7.2 | 22.1 | 5.6 | 17.7 | 1.7 | 10.5 | 9.2 | 18.0 |
| `words` | 12.0 | 12.8 | 11.3 | 10.4 | 3.7 | 3.6 | 8.2 | 19.0 |

By the geometric mean of the fourteen programs, Tcl takes 64% of the time of
Lua on the ESP32, 66% on the ESP32-S3 and 54% on the ESP32-P4. The biggest wins
are `fire`, `life`, `plasma` and `sound`, where a single command, `vector for` or
`vector reduce`, evaluates an expression over a whole array of numbers, using
the vector instructions of the chip on the ESP32-S3 and ESP32-P4. Lua is
faster in `heapsort` and `maze` on all three chips, where Tcl takes 1.2 to 1.5
times as long, in `queens` on the ESP32, 1.2 times, and in `balls`, by 5 to 13%.

Lua uses less flash: 141 KB on the ESP32 with its compiler and four libraries,
compared with about 300 KB for Tcl with the commands these programs use, both
built with `-O2`. The `vector` commands account for 41 KB of that, and firmware
that doesn't use vectors doesn't include them. On a chip with 4 MB of flash
and some 300 KB of free RAM, a kilobyte of flash usually matters less than a
kilobyte of RAM.

What each program does and how it was measured:
[Tcl beside Lua](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md#tcl-beside-lua).

### Tcl beside MicroPython

The same programs in Python on MicroPython 1.29.0 take 4.3 times as long as in
Tcl on the ESP32, 4.2 times on the ESP32-S3 and 5.4 times on the ESP32-P4, by
the geometric mean of the fourteen. Times are in milliseconds. RAM is the peak
use on the ESP32 in KB; for MicroPython it includes garbage that has not been
collected yet:

| Task | ESP32, Tcl | ESP32, MicroPython | S3, Tcl | S3, MicroPython | P4, Tcl | P4, MicroPython | RAM, Tcl | RAM, MicroPython |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 8.0 | 16.3 | 6.0 | 13.4 | 2.7 | 7.3 | 5.1 | 26.2 |
| `circles` | 2.7 | 6.3 | 2.3 | 5.2 | 1.1 | 2.9 | 3.2 | 0.7 |
| `fire` | 48.0 | 772.7 | 30.6 | 633.5 | 14.0 | 350.6 | 15.4 | 31.1 |
| `heapsort` | 13.0 | 35.1 | 9.7 | 28.7 | 5.1 | 15.3 | 5.0 | 2.8 |
| `levenshtein` | 13.8 | 46.0 | 9.7 | 34.2 | 5.5 | 19.9 | 5.5 | 42.8 |
| `life` | 7.7 | 42.9 | 6.9 | 34.9 | 2.3 | 19.8 | 9.4 | 13.3 |
| `mandelbrot` | 13.5 | 132.9 | 10.2 | 111.8 | 6.2 | 55.8 | 3.2 | 54.7 |
| `maze` | 13.2 | 42.9 | 9.8 | 34.5 | 4.3 | 20.9 | 15.0 | 10.3 |
| `nmea` | 21.6 | 22.4 | 27.5 | 21.3 | 3.9 | 6.2 | 5.8 | 19.2 |
| `plasma` | 18.2 | 250.2 | 15.9 | 174.2 | 4.3 | 97.7 | 10.0 | 54.7 |
| `queens` | 9.8 | 32.1 | 6.6 | 23.7 | 3.6 | 12.6 | 3.9 | 1.3 |
| `sieve` | 4.3 | 18.7 | 3.4 | 15.2 | 1.8 | 8.5 | 5.4 | 13.3 |
| `sound` | 7.2 | 78.1 | 5.6 | 64.3 | 1.7 | 34.4 | 9.2 | 5.2 |
| `words` | 12.0 | 29.8 | 11.3 | 18.8 | 3.7 | 8.4 | 8.2 | 26.9 |

MicroPython is faster in `nmea` on the ESP32-S3. It keeps the core of its
interpreter in IRAM, while all of the Tcl code ran from flash.

MicroPython reserves a 64 KB heap at startup, whatever the program needs. The
firmware can be built with a smaller heap, and then most of these programs use
less RAM than Tcl does.

How it was measured, and the smallest heap each program runs with:
[Tcl beside MicroPython](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md#tcl-beside-micropython).

## What's in the box

- Panel drivers for ST7735, ST7789, ST7796S, ILI9341, ILI9342, NV3041A, NV3007,
  ST77916, GC9A01, GC9107, GC9B72, SSD1351, SSD1306, SSD1309, SH1106, ST7565R, ST7920, SSD1322,
  JD9165, JD9365, ST7701S and AXS15231B, CO5300 for AMOLED displays, and
  SSD1680 for black, white and red e-paper and IT8951 for e-paper of 16 grays.
  Parallel RGB panels are configured by their timing.
- SPI, QSPI, I2C, 8-bit parallel (I80), parallel RGB and MIPI-DSI buses, each
  on the chips that support it: see [Chips](#chips).
- Color and 1-bit monochrome virtual screens in RAM. They can be used on their
  own, as off-screen buffers for animation, or as shadow buffers for monochrome
  controllers. A virtual screen can be copied to a display or to another
  screen as is, enlarged as plain squares or smoothed (Scale2x, Scale3x and
  their SFX variants), rotated or mirrored, with transparent pixels; an 8-bit
  one goes through a color table.
- Output in bands on any color display: the program draws only what has
  changed, piece by piece, in small buffers in internal memory. A CO5300 AMOLED
  then doesn't need a copy of the screen in RAM, and a DSI or RGB display
  doesn't need a second frame buffer. Frames are synchronized with the display
  scan so that they don't tear.
- One translucent overlay layer per screen, blended into everything that comes
  from a virtual screen, for example buttons over a game.
- 1, 4 and 8-bit sprites and icons stored in flash and drawn into an 8-bit
  virtual screen through a color map, clipped, mirrored and rotated.
  One-color icons can be drawn directly to any display, and images in the
  display's own pixel format are shown from flash without a copy in RAM.
- Images generated from PNG, JPEG and SVG files at build time, for any color
  depth of a virtual screen, with optional color reduction and dithering. SVG
  files are rendered at a size given in points, millimeters or a fraction of
  the display. The images are embedded in the firmware and read in place, or
  loaded from a file system or the network. Icons and images can have soft
  edges, and GIF files become animations.
- Resource packs: a directory turned into a romfs image at build time, with a
  version and a checksum. A pack is read in place from a flash partition or
  from memory, or in chunks from an SD card. One keyword in CMake puts the
  images, fonts and Tcl scripts of the build into it.
- A JPEG decoder that draws to any screen block by block, without holding the
  whole image in memory. It uses both cores where the chip has two and the
  vector instructions of the ESP32-S3; the ESP32-P4 decodes in hardware.
- Screenshots taken from a running device over its console and converted to
  `.dgxi` and PNG files on the computer by `tools/dgx_snapshot.py`.
- Color tables for 8-bit virtual screens: palettes, gradients between two
  colors, fades and flashes, all without redrawing the frame.
- Dithering on 16-bit screens, so that slow gradients, faded images and
  textures show no color bands.
- A two-head compositor (`vscreen_2h`) that presents two screens as one
  logical screen.
- Drawing primitives: pixels, lines, polylines drawn with a pen, rectangles
  with square or rounded corners, circles, ellipses, arcs and sectors,
  triangles, filled and textured quads, scrolling of a rectangle in any
  direction, and an arc gauge helper with hard or soft edges. Textured quads
  support perspective, subpixel corners, filtering, soft edges, and 8-bit
  textures with transparent areas or per-texel opacity.
- Shapes with subpixel positioning: rings, arcs and sectors with rounded or
  straight ends, wedges for needles, ellipses, rounded rectangles, polygons
  and polylines, straight or smoothed. They can be filled with a color or a
  linear or radial gradient, opaque or translucent, with hard or soft edges,
  on any screen.
- The same functions on every display for rotating the screen, switching the
  backlight, turning the display off and on, and setting the brightness of an
  OLED.
- UTF-8 text with eight orientations, glyph lookup, layout and measuring
  functions, 2 and 4-bit anti-aliased fonts, and a small "morph" helper for
  animating between glyphs.
- Handwritten fonts: symbols stored as the path of a pen in Bézier curves,
  drawn at any size with a pen of any width and with joined letters, either
  all at once or stroke by stroke at the speed of a pen.
- `font2c`, an offline tool that converts TTF and BDF fonts, and handwritten
  fonts from the hw-fonts editor, into C source/header pairs; a set of
  converted fonts in `src/fonts/`; and a font editor for fixing glyphs by hand,
  which saves the fixes as patches that `font2c` applies.
- Fonts generated at build time from what the program and its components
  request in CMake: a typeface chosen by rules or named exactly, a size in
  points, millimeters or pixels, and only the characters that are used.
  Requests for the same typeface and size share one font.

## Chips

DGX is written for every ESP32 chip that ESP-IDF supports. It accesses the
hardware through ESP-IDF: through its drivers and, for SPI, through the
`spi_ll_*` functions of the low-level layer, which every chip has. The
differences between chips, such as the longest SPI transfer or whether DMA can
read PSRAM, come from the chip definitions in ESP-IDF. `menuconfig` offers a
bus only if the chip has the peripheral for it. The panel drivers and all of
the drawing code are the same on every chip.

Buses available on each chip, and the chips DGX has been run on:

| Chip | SPI, QSPI, I2C | 8-bit parallel (I80) | Parallel RGB | MIPI-DSI | Run on boards |
| --- | --- | --- | --- | --- | --- |
| ESP32 | yes | yes | — | — | yes |
| ESP32-S2 | yes | yes | — | — | — |
| ESP32-S3 | yes | yes | yes | — | yes |
| ESP32-C3 | yes | — | — | — | yes |
| ESP32-C2, ESP32-C5, ESP32-C6, ESP32-C61, ESP32-H2 | yes | — | — | — | — |
| ESP32-P4 | yes | yes | yes | yes | yes |
| ESP32-S31 | yes | yes | yes | — | yes |

The boards include:

- ESP32: the CYD with an ILI9341 on SPI;
- ESP32-C3: a board with a GC9A01 on SPI;
- ESP32-S3: the Guition JC4827W543 with an NV3041A, the Waveshare
  ESP32-S3-Touch-AMOLED-1.32 with a CO5300 and the Guition JC3248W535 with an
  AXS15231B, all on QSPI;
- ESP32-P4: the Guition JC1060P470, JC8012P4A1C and JC4880P443C with MIPI-DSI
  displays;
- ESP32-S31: the Guition JC1060F570C with a parallel RGB display.

For the other chips, a program that includes every DGX driver and header
builds with ESP-IDF 5.5.4 and 6.1 without warnings from DGX. It also builds
for the ESP32-H21 and ESP32-H4, which are preview targets in ESP-IDF 6.1, as
is the ESP32-S31.

On the C and H chips, `SPI2_HOST` is the only SPI host available for displays.
The ESP32-C2, C3, C6 and H2 have no PSRAM, so drivers that keep the whole
screen in memory don't fit there: the CO5300 driver, for example, needs 434 KB
at 466x466. With the `no_copy` option the CO5300 and AXS15231B drivers don't
keep a copy, see
[Supported panels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-en.md).

## Documentation

Besides the recipes, there is:

| Document | What is in it |
| --- | --- |
| [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md)) | from an empty computer to your own programs: ESP-IDF, a board and five small programs |
| [API reference](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md)) | all functions by header, flags, colors and color tables, buses, batches, multitasking, orientation, Kconfig options, known gaps |
| [Cookbook](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-ru.md)) | the recipes by topic listed in [More recipes](#more-recipes), and small everyday tasks: right-aligned and centered text, updating a value in place, word wrap, the degree sign, a button, a progress bar, a battery icon, dimming the backlight, clipping, two displays, and what to check when the picture looks wrong |
| [Supported panels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-ru.md)) | the controllers, their constructors and options, and how to add your own module |
| [Fonts made at build time](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md)) | requesting fonts, sizes, characters, rules, licenses, soft edges, patches |
| [Pictures from PNG files](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-ru.md)) | requesting images, the three kinds of images, colors, the files the build generates and embeds, the format |
| [A pack of files in a partition](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-ru.md)) | keeping images, fonts, texts and scripts separate from the firmware: the partition, the CMake call, reading files, versions, SD cards, the romfs format |
| [font2c](https://github.com/jef-sure/esp32-component-dgx/blob/main/font2c/README.md), [the font editor](https://github.com/jef-sure/esp32-component-dgx/blob/main/font-editor/README.md) | converting fonts by hand, fixing glyphs |
| [Handwriting](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-ru.md)), [the pen](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pen-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pen-ru.md)) | handwritten fonts, drawing at the speed of a pen, the soft pen and what it costs |
| [Morphing](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-ru.md)) | dot morphing and its renderers |
| [A MIPI-DSI display](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-ru.md)), [how it is built](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-display-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-display-ru.md)) | using DSI displays on the ESP32-P4, and the measurements behind the design |
| [A parallel RGB display](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/rgb-display-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/rgb-display-ru.md)) | RGB displays on the ESP32-S3 and ESP32-S31: how the bus sends a frame, the Sunton ESP32-8048S070 and the Guition JC1060F570C, the CPU load |
| [The window on the computer](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-ru.md)) | several windows, mouse and keyboard, the numbers in the title bar, scripting, the ESP-IDF linux target |
| [An Arduino sketch](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-ru.md)) | sharing a bus between Arduino libraries and a display, PlatformIO |
| [Benchmarks](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-ru.md)) | the numbers behind [How fast](#how-fast) |
| [CO5300 AMOLED panels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/co5300-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/co5300-ru.md)) | Waveshare and LilyGO boards with a round or rectangular AMOLED on QSPI: pins, a complete program, even windows, tearing, speed with Wi-Fi |
| [18-bit color](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/18-bit-pixels-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/18-bit-pixels-ru.md)), [a shorter first piece](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-piece-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-piece-ru.md)), [the NV3041A of a JC4827W543](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/nv3041a-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/nv3041a-ru.md)) | RGB666 on SPI and parallel panels, starting an image transfer sooner, and getting a difficult QSPI panel to work |
| [How DGX is built and tested](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/development-en.md) | the architecture, the host tests and the repository layout |
| [Tcl scripts](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-ru.md)) | getting started, Tcl basics, the full reference and the interpreter's C API |
| [The API of DGX 1.0](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/changes-1.0-en.md) | what stays stable in 1.0, and how to migrate from 0.12 and earlier |

## License

Copyright (c) 2021-2026 Anton Petrusevich. See [LICENSE](https://github.com/jef-sure/esp32-component-dgx/blob/main/LICENSE).

The fonts in `src/fonts/` keep the licenses of the fonts they were made from.
[src/fonts/README.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/src/fonts/README.md) lists them, and the full texts are in
[src/fonts/licenses](https://github.com/jef-sure/esp32-component-dgx/tree/main/src/fonts/licenses).

`src/jpeg/tjpgd.c` and `src/jpeg/tjpgd.h` are TJpgDec R0.03, Copyright (C)
2021 ChaN, modified for DGX and licensed under the terms at the top of each
file.

`src/draw/qrcodegen_priv.h` is the QR Code generator library 1.8.0, Copyright
(c) Project Nayuki, MIT License, modified for DGX; the terms are at the top of
the file.

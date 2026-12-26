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
  - [A monochrome OLED](#a-monochrome-oled)
  - [An e-paper panel of black, white and red](#an-e-paper-panel-of-black-white-and-red)
  - [Text in your own font](#text-in-your-own-font)
  - [Fonts made at build time](#fonts-made-at-build-time)
  - [Text with soft edges](#text-with-soft-edges)
  - [A gauge](#a-gauge)
  - [A dial with a needle](#a-dial-with-a-needle)
  - [A pie chart, arcs, a Wi-Fi icon](#a-pie-chart-arcs-a-wi-fi-icon)
  - [A graph](#a-graph)
  - [A chart with axes](#a-chart-with-axes)
  - [A circle with a soft edge](#a-circle-with-a-soft-edge)
  - [Shapes with gradients, translucent, between pixels](#shapes-with-gradients-translucent-between-pixels)
  - [Scrolling text](#scrolling-text)
  - [A picture at any size and angle](#a-picture-at-any-size-and-angle)
  - [Pixel art made larger](#pixel-art-made-larger)
  - [A sprite or an icon from flash](#a-sprite-or-an-icon-from-flash)
  - [An icon or a logo straight on the display](#an-icon-or-a-logo-straight-on-the-display)
  - [Pictures from PNG files](#pictures-from-png-files)
  - [A JPEG picture](#a-jpeg-picture)
  - [Files in a partition of their own (romfs)](#files-in-a-partition-of-their-own-romfs)
  - [A palette, a fade and a flash](#a-palette-a-fade-and-a-flash)
  - [Crossfade between two pictures](#crossfade-between-two-pictures)
  - [A soft shape stamped anywhere](#a-soft-shape-stamped-anywhere)
  - [Translucent buttons over a picture](#translucent-buttons-over-a-picture)
  - [Morph one glyph into another](#morph-one-glyph-into-another)
  - [Handwritten text](#handwritten-text)
  - [Morph handwritten text](#morph-handwritten-text)
  - [A MIPI-DSI display without tearing](#a-mipi-dsi-display-without-tearing)
  - [Rotate the screen](#rotate-the-screen)
  - [Draw from several tasks](#draw-from-several-tasks)
  - [An Arduino sketch](#an-arduino-sketch)
  - [LVGL on top of DGX](#lvgl-on-top-of-dgx)
  - [An effect on the computer](#an-effect-on-the-computer)
  - [Scripts in Tcl](#scripts-in-tcl)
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
idf.py add-dependency "jef-sure/dgx^0.13.2"
```

or put it into `main/idf_component.yml` yourself:

```yaml
dependencies:
  jef-sure/dgx: "^0.13.2"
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

Short answers to the things people look for first. Most recipes name a
complete example to run and read; the functions are listed in the
[API reference](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#api-reference).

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

### A monochrome OLED

The same drawing calls work. A color is on (non-zero) or off (zero), and the
driver sends its RAM buffer to the panel for you.

```c
#include "bus/dgx_i2c_esp32.h"
#include "drivers/ssd1306.h"
#include "fonts/TerminusTTFMedium12.h"

dgx_bus_protocols_t *bus = dgx_i2c_init(I2C_NUM_0, 0x3C, GPIO_NUM_21, GPIO_NUM_22, 400000);
dgx_screen_t *oled = dgx_ssd1306_init(bus, GPIO_NUM_NC, DGX_SSD1306_128X64, false);

dgx_fill_rectangle(oled, 0, 0, oled->width, oled->height, 0);
const dgx_font_context_t text = {.scr = oled, .font = &TerminusTTFMedium12, .color = 1};
dgx_font_draw(&text, 0, 12, "Hello OLED");
```

Every monochrome panel here is drawn into a virtual screen in RAM, and the
driver sends the panel what has changed: SSD1306, SSD1309, SH1106 and ST7565R
keep a page screen laid out as the controller wants its bytes, ST7920 an
ordinary virtual screen at 1 bit a pixel.
Outside a batch the changed rectangle goes to the panel after every
primitive, so a frame drawn in several calls can be seen half done.
Wrap the frame in a batch and it reaches the panel in one transfer, with no
flicker and no second screen of your own:

```c
dgx_screen_batch_begin(oled);
draw_frame(oled);               // clear, text, figures: nothing is sent yet
dgx_screen_batch_end(oled); // the changed rectangle goes to the panel once
```

### An e-paper panel of black, white and red

Drawing changes the picture in RAM only, kept as the controller takes it:
two planes of a bit a pixel, 9.5 KB for the 2.9" module. The panel shows it
when you call `dgx_ssd1680_refresh()`: the whole panel changes in about 20 s,
flashing several times meanwhile, and keeps the picture with no power. A
color is one of the three inks, `DGX_BWR_BLACK`, `DGX_BWR_WHITE` and
`DGX_BWR_RED`; `dgx_rgb_to_bwr` turns any other into the nearest of them, as
in `DGX_ORANGE(dgx_rgb_to_bwr)`. A new screen is white.

```c
#include "bus/dgx_spi_esp32.h"
#include "dgx_bits.h"
#include "drivers/ssd1680.h"
#include "fonts/DejaVuSansBook32.h"

dgx_bus_protocols_t *bus = dgx_spi_init(SPI3_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_23, GPIO_NUM_NC, GPIO_NUM_18,
                                        GPIO_NUM_5, GPIO_NUM_17, 10 * 1000 * 1000); // MOSI, MISO, SCK, CS, D/C
dgx_screen_t *paper = dgx_ssd1680_init(bus, GPIO_NUM_16, GPIO_NUM_4, DGX_SSD1680_128X296_BWR); // RES, BUSY
// 296x128, the module lying with its pins on the right
dgx_screen_orientation(paper, DgxScreenLeftRight, DgxScreenBottomTop, true);

dgx_font_context_t text = {.scr = paper, .font = &DejaVuSansBook32, .color = DGX_BWR_BLACK};
dgx_font_draw(&text, 8, 34, "Hello");
dgx_fill_rectangle(paper, 8, 44, 280, 6, DGX_BWR_RED);
dgx_ssd1680_refresh(paper); // returns once the picture is sent
while (dgx_ssd1680_busy(paper)) vTaskDelay(pdMS_TO_TICKS(100));
```

A program may draw the next picture while the panel changes; the next call
of the driver waits for the end. The colors are not levels that mix: a font
of soft edges is drawn with `DGX_FONT_MONO`.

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

### Fonts made at build time

A program, and the components it uses, declare the fonts they need in
their CMakeLists files: the characters, the size and the face of each one.
DGX renders all of them while the program is built, one font per face and
size, and gives every need a font of its own, the constant
`dgx_font_<need>`. Nothing is run by hand.

```cmake
# main/CMakeLists.txt, after idf_component_register()
dgx_fonts_board(PIXELS 320 240 MM 57.6 43.2)             # the display, for sizes in millimeters
dgx_fonts_rules(../fonts.rules)                          # which faces may be used at which sizes
dgx_font_need(body SIZE 3mm MONO TEXTS strings.txt)      # a monospaced face picked by the rules, with the characters of the strings
dgx_font_need(title SIZE 5mm POSTSCRIPT DejaVuSans-Bold TEXTS strings.txt)  # an exact face, 5 mm high
dgx_font_need(clock DGX DejaVuSansBook32 LETTERS "0123456789:")             # one of DGX's fonts, used as is; its characters are checked
```

```c
#include "dgx_fonts.h"

const dgx_font_context_t body = {.scr = scr, .font = &dgx_font_body, .color = ink};
dgx_font_draw(&body, 10, 40, "Привет");
```

A font is rendered by `font2c` on the build machine from a TTF or OTF, or
from any font file a need names, a BDF at a size it has, with the
characters of the need's texts and no others; an existing font must
already have them, or the build stops. The build machine needs a C compiler
with FreeType, and fontconfig; a project without needs requires nothing
extra. Needs, sizes, characters, the rules, needs from a component and what
the build produces: [docs/fonts-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md)
([Russian](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-ru.md)). The example: [fonts_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/fonts_demo).

DGX does not check font licenses; you do. Each build lists every font the
program uses, with what its file says about its license, in
`build/dgx_fonts/fonts-used.txt`. A `deny` line in the rules keeps a font
out, even when a component asks for it by name; the rule `strict` admits
only the fonts the rules allow. See
[Fonts and their licenses](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md#fonts-and-their-licenses).

A font may also be a file of bytes, `.dgxf`, which a program reads while it
runs, from a file system, from the network or embedded in its image, with
`dgx_font_file_load()`: `dgx_fonts_files()` in CMake writes every font of
the program so, and `font2c -bin` a font made by hand. See
[Fonts as files of bytes](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md#fonts-as-files-of-bytes).

### Text with soft edges

A font of 4 bits a pixel is anti-aliased: it keeps how much of each pixel a
letter covers, and the edges of its letters are mixed with what lies under
them instead of standing in steps. Ask for one with `BITS 4` (`BITS 2` makes a smaller font
with coarser edges), or with `font2c -b 4`:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-text-light.png" width="500" alt="DejaVu Sans at 16 px in one bit and in 4 bits a pixel, as large as on a display and four times as large">
</picture>

```cmake
dgx_font_need(label SIZE 16px POSTSCRIPT DejaVuSans BITS 4 TEXTS strings.txt)
```

Draw it with a context: the screen, the font, the colors and the flags a
program keeps for one kind of text, given to `dgx_font_draw()` with the
place and the text. Fill it by the names of its members; whatever is left
out is zero, which is upright, at the size of the font, with no flags.

```c
#include "dgx_fonts.h"

const dgx_font_context_t label = {.scr = lcd, .font = &dgx_font_label, .color = ink, .bg = paper, .flags = DGX_FONT_BG};
int x = 10;
x += dgx_font_draw(&label, x, 40, "Привет, ");       // returns how far the text goes along its line
dgx_font_draw(&label, x, 40, "мир");
```

Where the colors under an edge come from:

- A virtual screen of 12, 16, 18 or 24 bits and a DSI display hold their
  pixels, and the edges are mixed with them: text over a picture needs no
  flag. On an 8-bit virtual screen a pixel is an amount of ink, and the
  amounts are mixed; on a 4-bit one, as the SSD1322 keeps, a gray level. On a
  screen of 4 or 8 bits whose pixels are indices into a table of colors the
  mixed edges come out in wrong colors: draw there with `DGX_FONT_MONO`.
- A display behind a bus (an ILI9341, an ST7789, ...) cannot be read, so the
  program names the paper: `DGX_FONT_BG` mixes the edges with `bg`, and
  `DGX_FONT_FILL` also fills the cell of the text with it, as high as the
  font: a number drawn again over itself replaces the one before without an
  erase. A field, `.field` and `.align` of the context, is such a cell of a
  width the program gives, the text set at its start, middle or end: a
  shorter number leaves nothing of a longer one, and a line of a table is
  one call. On a display of 16 bits a pixel the cell goes in one pass, every
  pixel of it written once, so the number does not blink; on one of 18 or 24
  bits the cell is filled first and the letters drawn after, and a number
  that must not blink there is drawn into a virtual screen and sent whole.
  Without either flag, such a display and a screen of one bit draw the font
  cut to one bit, as `DGX_FONT_MONO` asks for anywhere. Cut so, a small font
  comes out heavier and its stems uneven, one a pixel wider than the next,
  as each lies on the pixels: name the paper, or take a font of one bit.
- `DGX_FONT_HARD` draws every pixel a letter touches in full: it erases soft
  text, which drawn again in the color of the paper would leave a halo.

Which of the three to take, what each writes and leaves, and how much the
cell of `DGX_FONT_FILL` takes:
[The paper of a text](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#the-paper-of-a-text-no-flag-dgx_font_bg-or-dgx_font_fill)
in the API reference.

Fonts of one bit draw as before with a context too, and the old calls draw a
soft font as a context without flags does. The example:
[soft_text_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_text_demo); the depth, its cost in flash and
its limits: [Soft edges](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md#soft-edges) in docs/fonts-en.md.

### A gauge

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/gauge-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/gauge-light.png" width="480" alt="A gauge at three values">
</picture>

```c
#include "dgx_gauge.h"

static uint32_t gauge_color(void *user_data, int value) {
    return value < 70 ? DGX_GREEN(dgx_rgb_to_16) : DGX_RED(dgx_rgb_to_16);
}

dgx_gauge_t gauge;
const dgx_gauge_options_t ring = {
    .center_x         = scr->width / 2,
    .center_y         = scr->height / 2,
    .inner_radius     = 40,
    .width            = 12,                          // ring width
    .start_angle      = 135.0f,                      // degrees
    .sweep_degrees    = 270,                         // clockwise
    .min_value        = 0,
    .max_value        = 100,
    .background_color = DGX_DARKGREY(dgx_rgb_to_16), // color of the inactive steps
    .color            = gauge_color,
};
dgx_gauge_setup(&gauge, scr, &ring);            // draws the empty ring

dgx_gauge_set_value(&gauge, 42);                // redraws only the steps that changed
```

With `.soft = true` and `.around_color`, the color around the ring, the ring
has soft edges, mixed with that color.
Example: [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo), the scene GAUGE.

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

### A pie chart, arcs, a Wi-Fi icon

Angles are in degrees, counter-clockwise, and 0 points to the right. With
equal radii an ellipse is a circle.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/figures-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/figures-light.png" width="700" alt="A pie chart, sectors, arcs drawn with pens of several widths and a Wi-Fi icon">
</picture>

```c
// a pie chart
dgx_fill_sector(scr, cx, cy, r, r, 0, 100, red);
dgx_fill_sector(scr, cx, cy, r, r, 100, 190, green);
dgx_fill_sector(scr, cx, cy, r, r, 190, 360, blue);
dgx_draw_ellipse(scr, cx, cy, r, r, white);     // the outline

// a Wi-Fi icon: a dot and three quarter-turn arcs, pen 3 pixels wide
dgx_fill_circle(scr, cx, cy, 2, white);
for (int i = 1; i <= 3; ++i) dgx_draw_arc(scr, cx, cy, i * 9, i * 9, 45, 135, 3, white);
```

Example: [examples/figures_scroll_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/figures_scroll_demo).

### A graph

A line through a list of points, drawn by a pen of a width. Every joint is
round, so the line has no notches where it turns.

```c
// 48 readings, 6 pixels apart, by a pen 3 pixels wide
static dgx_point_2d_t graph[48];
for (int i = 0; i < 48; ++i) graph[i] = (dgx_point_2d_t){.x = 10 + i * 6, .y = 200 - reading[i]};
dgx_draw_polyline(scr, graph, 48, 3, ink);
```

`DGX_PEN_SOFT | 3` gives the line a soft edge, as it does to a curve, see
[Handwritten text](#handwritten-text). A closed outline is a list whose last
point repeats the first.

On a screen of colors a soft line, a smooth one, or a translucent one is
`dgx_draw_polyline_with()`, its points in sixteenths of a pixel. For the
values of a chart, `DGX_POLYLINE_MONOTONE` goes smoothly through them and
shows no peak they do not have:

```c
static dgx_point_2d_t graph[48];
for (int i = 0; i < 48; ++i) graph[i] = (dgx_point_2d_t){.x = (10 + i * 6) * DGX_SUBPIXEL, .y = (200 - reading[i]) * DGX_SUBPIXEL};
dgx_polyline_t line = {.points = graph, .count = 48, .width = 5 * DGX_SUBPIXEL / 2, .way = DGX_POLYLINE_MONOTONE,
                       .paint = {.color = ink, .flags = DGX_PAINT_SOFT}};
dgx_draw_polyline_with(scr, &line);
```

Example: [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo), the scene CHART.

### A chart with axes

A chart draws the program's own arrays of values in a field: lines, smooth
curves or bars, a grid, axes with labels. Its scales are found from the
values, at round steps, and the lines of the grid and the ticks of the axes
stand on the same steps. A temperature kept in tenths of a degree is written
in degrees by `decimals`.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-light.png" width="700" alt="A chart of a day: the temperature as a smooth curve over a shaded area, the rain as bars of a scale of their own, three axes; a ring of slices">
</picture>

```c
// 48 half hours: the temperature and the rain in tenths, the rain on a scale of its own
static int32_t temperature[48], rain[48];
dgx_chart_series_t series[] = {{.values = rain, .kind = DGX_CHART_BARS, .flags = DGX_CHART_RIGHT, .paint = {.color = blue}},
                               {.values = temperature, .kind = DGX_CHART_CURVE, .width = 2 * DGX_SUBPIXEL, .flags = DGX_CHART_AREA,
                                .paint = {.color = orange, .flags = DGX_PAINT_SOFT},
                                .area = {.color = orange, .opacity = 80, .flags = DGX_PAINT_OPACITY}}};
dgx_chart_t chart = {.x = 40, .y = 10, .w = 240, .h = 140, .series = series, .series_count = 2, .count = 48,
                     .paper = paper, .grid = gray, .flags = DGX_CHART_GRID, .grid_x = 6};
dgx_chart_draw(scr, &chart);

const dgx_font_context_t small = {.scr = scr, .font = &LiberationSansRegular12, .color = gray};
dgx_chart_axis_t left = {.side = DGX_CHART_AXIS_LEFT, .color = gray, .tick = 3, .gap = 2, .text = &small, .decimals = 1, .unit = "°"};
dgx_chart_axis_draw(scr, &chart, &left);
```

A chart that goes on takes a value for every series at a time and draws only
what it changes: with `DGX_CHART_SHIFT` the values move left, with
`DGX_CHART_SWEEP` a new one takes the place of the oldest and nothing moves,
which suits a display behind a bus that cannot be read.

```c
chart.mode = DGX_CHART_SWEEP;
int32_t now[] = {rain_now, temperature_now};
dgx_chart_push(scr, &chart, now, NULL);
```

`dgx_chart_pie_draw()` draws a pie or a ring of slices by the shares of
values. Soft lines mix with what is under them where the screen can be read:
on a display behind a bus, draw the chart on a virtual screen as large as it,
as the example does.

Example: [examples/chart_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/chart_demo). Details: [API reference, Charts](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#charts).

### A circle with a soft edge

A filled circle takes the soft edge of the pen: add `DGX_PEN_SOFT` to its
radius. The edge is mixed with what lies under it by how much of each pixel
the circle covers, so a pixel has to be an amount of ink: draw on an 8-bit
virtual screen and send it to the display through a table of colors from the
paper to the ink.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-circle-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-circle-light.png" width="575" alt="Hard circles over soft ones, soft circles covering each other on a gray paper, and a hard and a soft circle four times as large">
</picture>

```c
dgx_screen_t   *band = dgx_vscreen_init(320, 60, 8, DgxScreenRGB);
static uint16_t lut[256];
dgx_lut_gradient(lut, 0, 256, 0x102040, 0xffc800);           // from the paper to the ink, as 0xRRGGBB

dgx_fill_rectangle(band, 0, 0, band->width, band->height, 0);  // paper
dgx_fill_circle(band, 30, 30, DGX_PEN_SOFT | 20, 255);        // a circle of ink
dgx_fill_circle(band, 50, 30, DGX_PEN_SOFT | 12, 0);          // ink 0: a circle of paper over it
dgx_vscreen8_to_screen16(lcd, 0, 100, band, lut, 0);
```

The circle covers what is under it, as the hard one does.
`DGX_PEN_SOFT | DGX_PEN_MAX | r` keeps the larger ink instead, as the pen
does, and is then the dot of the pen byte for byte. On any other screen the
circle is the hard one. Details: [A soft circle](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pen-en.md#a-soft-circle)
in docs/pen-en.md; the call: [Drawing primitives](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#drawing-primitives).
On a screen of colors a circle with a soft edge is `dgx_fill_ellipse_with()`,
see the next recipe.

### Shapes with gradients, translucent, between pixels

Rings, wedges, ellipses, rectangles with round corners, polygons and lines
through points take their places in sixteenths of a pixel and a paint: one
color or a gradient, opaque or translucent, with hard or soft edges. They
draw on any screen.

```c
// a card: a rectangle with round corners, darker to the bottom, a little translucent
dgx_round_rectangle_t card = {.x = 20 * DGX_SUBPIXEL, .y = 40 * DGX_SUBPIXEL, .w = 200 * DGX_SUBPIXEL, .h = 80 * DGX_SUBPIXEL,
                              .r = 12 * DGX_SUBPIXEL,
                              .paint = {.color = light, .color2 = dark, .gx = {0, 0}, .gy = {40 * DGX_SUBPIXEL, 120 * DGX_SUBPIXEL},
                                        .opacity = 200, .flags = DGX_PAINT_SOFT | DGX_PAINT_LINEAR | DGX_PAINT_OPACITY}};
dgx_fill_round_rectangle_with(scr, &card);

// a dot that moves by a tenth of a pixel a frame
dgx_ellipse_t dot = {.x = lroundf(px * DGX_SUBPIXEL), .y = lroundf(py * DGX_SUBPIXEL), .rx = 3 * DGX_SUBPIXEL, .ry = 3 * DGX_SUBPIXEL,
                     .paint = {.color = white, .flags = DGX_PAINT_SOFT}};
dgx_fill_ellipse_with(scr, &dot);

// a star of five points in one stroke, its middle filled too
static const dgx_point_2d_t star[5] = {{1600, 320}, {2240, 2300}, {560, 1080}, {2640, 1080}, {960, 2300}};
dgx_polygon_t p = {.points = star, .count = 5, .paint = {.color = gold, .flags = DGX_PAINT_SOFT}};
dgx_fill_polygon_with(scr, &p);
```

Soft edges and translucent paint are mixed with what the screen has where
it can be read; on a display behind a bus, give `DGX_PAINT_PAPER` and the
color under the shape in `paper`. An opaque gradient needs nothing under it.
A shape moved by whole pixels has the same pixels, so it can be drawn into
strips of rows. The rules and the speed:
[Shapes between pixels](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#shapes-between-pixels).
Example: [examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo) draws each shape with hard edges
and with soft ones side by side on a round AMOLED.

### Scrolling text

`dgx_scroll()` moves the contents of a rectangle and fills the freed strip.
The usual way is to scroll a virtual screen and send it to the display:

```c
// a terminal: everything moves up by one line, the new line is drawn at the bottom
dgx_scroll(page, 0, 0, page->width, page->height, 0, -line_height, paper);
const dgx_font_context_t line = {.scr = page, .font = font, .color = ink};
dgx_font_draw(&line, 4, page->height - 4, text);
dgx_vscreen_to_screen(lcd, 0, 0, page, 0);
```

Some displays can be scrolled directly, without a virtual screen: an ILI9341
scrolls by its own hardware along the long side of the panel, an ST77916 along
the y axis of the screen when it is upright, and a MIPI-DSI display is scrolled in its frame buffer. The call is the same; it returns
`ESP_OK`, or `ESP_ERR_NOT_SUPPORTED` when the display cannot do that scroll:

```c
// an ILI9341 in portrait: the rows below a 24-row header move up, the header stays
dgx_scroll(lcd, 0, 24, lcd->width, lcd->height - 24, 0, -line_height, paper);
```

On such a panel a move costs its commands and the fill of the strip that
leaves. When the new line or column is drawn right after the
move anyway, use `dgx_scroll_no_fill()`: the same move without the fill, and
on the panel it is the commands alone.

Where the display cannot scroll, a virtual screen always works: scroll the virtual screen as
above and send it to the display. It can be sent in any
orientation, so the text scrolls the way you need whatever way the panel is
mounted:

```c
dgx_vscreen_to_screen(lcd, 0, 0, page, DGX_VSCREEN_ORIENTED(DgxOutputRotate90CW));
```

Example: [examples/figures_scroll_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/figures_scroll_demo), a
terminal and a chart on both kinds of display. The rules are under
[Drawing primitives](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#drawing-primitives).

### A picture at any size and angle

Draw the picture once into a virtual screen, then put it on the display at
any size and onto any four corners.

```c
// the texture: the same color depth as the screen it goes to
dgx_screen_t *tex = dgx_vscreen_init(64, 24, 16, DgxScreenRGB);
dgx_fill_rectangle(tex, 0, 0, tex->width, tex->height, DGX_NAVY(dgx_rgb_to_16));
const dgx_font_context_t label = {.scr = tex, .font = &LiberationSansRegular12, .color = DGX_WHITE(dgx_rgb_to_16)};
dgx_font_draw(&label, 6, 17, "DGX");

// three times larger
dgx_draw_texture_rect(scr, 10, 10, 192, 72, tex, 0, 0, tex->width, tex->height);

// onto four corners: top-left, top-right, bottom-right, bottom-left
const dgx_point_2d_t card[4] = {{40, 110}, {200, 100}, {220, 170}, {20, 180}};
dgx_draw_texture_quad(scr, card, tex, 0, 0, tex->width, tex->height);

// mirrored: swap the left and the right corners
const dgx_point_2d_t mirrored[4] = {{237, 10}, {174, 10}, {174, 33}, {237, 33}};
dgx_draw_texture_quad(scr, mirrored, tex, 0, 0, tex->width, tex->height);
```

To rotate or animate the picture, compute the four corners again for every
frame. The quad must be convex, or the call refuses it with
`ESP_ERR_INVALID_ARG`; the mapping is affine, without perspective.
For a whole number of times larger, a quarter turn or a mirror image, the
flags of a transfer do the same pixel for pixel, faster and with smoothing:
see [Pixel art made larger](#pixel-art-made-larger).

For motion slower than a pixel a frame, `dgx_draw_texture_quad_with()` takes
the corners in sixteenths of a pixel, mixes the four texels around each
point and makes the edges soft; a quad that is not a parallelogram it maps
in perspective:

```c
// x[], y[]: the corners as floats, top-left, top-right, bottom-right, bottom-left
dgx_texture_quad_t q = {.texture = tex, .tw = tex->width, .th = tex->height,
                        .flags = DGX_TEXTURE_BILINEAR | DGX_TEXTURE_SOFT};
for (int i = 0; i < 4; ++i) q.x[i] = lroundf(x[i] * DGX_SUBPIXEL), q.y[i] = lroundf(y[i] * DGX_SUBPIXEL);
dgx_draw_texture_quad_with(scr, &q);
```

Its texture may also be of 8 bits, indices into `lut` with an opacity for
each in `alpha`: a sprite with parts one sees through. `alpha_map`, an 8-bit
virtual screen as large as the texture, gives each texel an opacity of its
own, for a texture of either depth: a picture that fades out to its edges.
Soft edges and those
parts are mixed with what the screen has; on a display behind a bus, which
cannot be read, give `DGX_TEXTURE_PAPER` and the color under the picture in
`paper`. The rules and the speed:
[Drawing primitives](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#drawing-primitives).
Examples: [examples/texture_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/texture_demo) scales, rotates and
wobbles a card (`card_corners()`),
[examples/flip_clock_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/flip_clock_demo) flips the cards of a
clock, shading them through a LUT, and
[examples/soft_shapes_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/soft_shapes_demo) turns a card by
`dgx_draw_texture_quad()` beside `dgx_draw_texture_quad_with()`, fades a card
by an alpha map and moves lenses of an 8-bit texture with translucent parts.

### Pixel art made larger

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/pixel-scale-light.png" width="640" alt="A small picture three times as large: by squares, by Scale3x and by Scale3xSFX">
</picture>

A virtual screen can be put on a screen larger than it is: every pixel a
square of 2, 3 or more pixels, or smoothed at 2, 3 and 4, where the steps
of a slanted edge are filled in. The same flags turn the picture by a
quarter or mirror it and leave its pixels of value 0 out, on every
transfer:

```c
// a 160x120 frame of 8-bit indices on a 320x240 display, smoothed
dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_SMOOTH);

// a 16-bit sprite into the 16-bit virtual screen of a scene:
// three times larger, mirrored, its pixels of value 0 left out
dgx_vscreen_to_screen(scene, x, y, sprite,
                      DGX_VSCREEN_SCALE(3) | DGX_VSCREEN_SMOOTH_SFX |
                      DGX_VSCREEN_ORIENTED(DgxOutputMirrorX) | DGX_VSCREEN_TRANSPARENT);
```

`DGX_VSCREEN_SMOOTH` is Scale2x at 2, Scale3x at 3 and Scale2x twice at 4:
a corner where two equal neighbours meet takes their pixel. Pixels are equal
when their values are, the indices and not their colors through a table.
`DGX_VSCREEN_SMOOTH_SFX` is Scale2xSFX and Scale3xSFX: a thin diagonal line
stays thin where Scale2x gives it lumps, and edges at 45 degrees come out
even at 3; it looks at more neighbours and does more work per pixel. A region
is smoothed as the whole picture is, so a frame may be sent by its changed
parts.

The scale may also be 1.5, the only fraction taken: 320x200 becomes 480x300
for a display of 480x320. The picture is made three times as large, then
every 2x2 pixels are mixed into one. Lines of one pixel stay equally thick,
and with `DGX_VSCREEN_SMOOTH` slanted edges come out even and soft:

```c
// BOARD_SCALE is given by the build, 1.5 for this board and 4 for one of 1280x800
dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, DGX_VSCREEN_SCALE(BOARD_SCALE) | DGX_VSCREEN_SMOOTH);
```

Put a sprite with transparent pixels into the scene in RAM rather than
straight on a display behind a bus, which takes a transparent picture as runs
of pixels, a window each. Any other size or angle is a textured quad, see
[A picture at any size and angle](#a-picture-at-any-size-and-angle).
Example: [examples/pixel_scale_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/pixel_scale_demo) shows every
way in turn, with the time each takes.

### A sprite or an icon from flash

Keep small pictures in flash as indexed pixels of 1, 4 or 8 bits and draw
them into an 8-bit virtual screen, then show it through a LUT. Pixel value 0
is transparent. A 4-bit picture gets its colors from a map of 15 indices, so
the same data in other colors only needs another map.

```c
#include "dgx_image.h"

// a gem of 4 x 3 pixels of 4 bits, two pixels a byte, the left one in the high half
static const uint8_t gem_data[] = {0x01, 0x10, 0x12, 0x21, 0x01, 0x10};
static const dgx_image_t gem = {
    .width = 4, .height = 3,
    .origin_x = 0, .origin_y = 1, // the pixel put at (x, y)
    .format = DGX_IMAGE_4BPP, .data = gem_data,
};

static const uint8_t red[15] = {10, 11};   // value 1 -> index 10, value 2 -> 11
dgx_image_blit(frame, 100, 50, &gem, &(dgx_image_blit_t){.map = red});

// mirrored around its origin, and only inside a rectangle of the frame
dgx_image_blit(frame, 100, 80, &gem, &(dgx_image_blit_t){
    .map = red, .orientation = DgxOutputMirrorX,
    .flags = DGX_IMAGE_CLIP, .clip_x = 0, .clip_y = 0, .clip_w = 120, .clip_h = 240,
});

// every visible pixel in one color: a shadow or a flash
dgx_image_blit(frame, 102, 52, &gem, &(dgx_image_blit_t){.flags = DGX_IMAGE_SILHOUETTE, .color = 1});

dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, 0);
```

The picture is mirrored and rotated around its origin, so a sprite that
turns round stays where it stands. A 1-bit picture is drawn in `color`; an
8-bit one uses its values as indices, or a map of 255. A map is read whole,
however few colors the picture has, so its array must be 15 or 255 bytes
long. Unlike `dgx_vscreen_to_screen()`, the source is constant data rather
than a screen, it is clipped, and it can be recolored; mirrored or not, it
costs the same.
Example: [examples/sprite_palette_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/sprite_palette_demo).

### An icon or a logo straight on the display

A picture in one color needs no virtual screen. `dgx_image_blit()` puts a
1-bit picture, or the silhouette of any other, on any screen in a color of
that screen; its zero bits leave the screen as it was, or take a color of
their own with `DGX_IMAGE_OPAQUE`, and the icon then goes whole, every pixel
once: an icon drawn again in its place does not blink.

```c
#include "dgx_image.h"

// 16 rows of 2 bytes, the left pixel in the high bit
static const uint8_t bell_bits[32] = { /* ... */ };
static const dgx_image_t bell = {.width = 16, .height = 16, .format = DGX_IMAGE_1BPP, .data = bell_bits};
dgx_image_blit(lcd, 100, 20, &bell, &(dgx_image_blit_t){.color = DGX_GOLD(dgx_rgb_to_16)});
// on a box of its own: the zero bits black
dgx_image_blit(lcd, 120, 20, &bell, &(dgx_image_blit_t){.flags = DGX_IMAGE_OPAQUE, .color = DGX_GOLD(dgx_rgb_to_16), .bg = 0});
```

A picture in the colors of the display stays in flash too: make a virtual
screen over its bytes and put it on the display as any other, with any flags
of the transfer.

```c
#include "dgx_vscreen.h"

// RGB565, two bytes a pixel, the high byte first
static const uint8_t logo[120 * 40 * 2] = { /* ... */ };
dgx_screen_t *picture = dgx_vscreen_from_array((void *)logo, 120, 40, 16, DgxScreenRGB);
dgx_vscreen_to_screen(lcd, 10, 10, picture, 0);
```

Such a screen is only read: never draw on it. Details:
[A picture from flash](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#a-picture-from-flash).

### Pictures from PNG files

The arrays of the two recipes above need not be written by hand. A need in
`CMakeLists.txt` makes a set of PNG files into one file of bytes, `.dgxi`,
when the program is built, at any depth of a virtual screen, and embeds it
at an address divisible by 4; the program reads its pictures in place.

```cmake
dgx_image_need(wifi PNG art/wifi0.png art/wifi1.png art/wifi2.png BITS 4 MASK)  # three states of a soft icon
dgx_image_need(logo PNG art/logo.png BITS 16)                                   # RGB565 and its transparency
dgx_image_need(bell SVG art/bell.svg SIZE 6mm 0 BITS 8 MASK)                    # an SVG 6 mm wide, soft edges
```

```c
#include "dgx_assets.h"
#include "dgx_image_file.h"

dgx_image_file_t wifi, file;
dgx_image_t      icon, logo;
dgx_image_file_open(dgx_asset_wifi, dgx_asset_wifi_size, &wifi);
dgx_image_file_image(&wifi, state, &icon);
/* soft edges mixed with the paper: the icon is written whole and does not blink */
dgx_image_blit(lcd, 10, 10, &icon, &(dgx_image_blit_t){
    .flags = DGX_IMAGE_SILHOUETTE | DGX_IMAGE_SOFT | DGX_IMAGE_OPAQUE, .color = DGX_WHITE(dgx_rgb_to_16), .bg = 0});

dgx_image_file_open(dgx_asset_logo, dgx_asset_logo_size, &file);
dgx_image_file_image(&file, 0, &logo);
dgx_image_blit(lcd, 40, 10, &logo, &(dgx_image_blit_t){.flags = DGX_IMAGE_SOFT | DGX_IMAGE_OPAQUE, .bg = 0});
```

A mask keeps how much of one color covers each pixel, for an icon with soft
edges in any color; an indexed picture of 1, 4 or 8 bits keeps the colors of
its PNG in a palette; a picture of pixels keeps the transparent places of its
PNG in a plane of opacity. Soft edges are mixed with what lies under them
where the screen can be read, and with a paper on a display behind a bus. An
SVG is drawn by resvg at the size the need asks, reckoned as the size of a
font: in points of the frame, millimetres or a share of the display. Colors,
needs kept in a file, fonts embedded the same way, a file from a file system:
[Pictures from PNG files](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-en.md).

### A JPEG picture

A JPEG is drawn as it is, from memory or read piece by piece, decoded by
blocks straight onto the screen: a photo larger than the memory of the chip
goes on the display, made smaller as it is decoded. Only the part of the
picture the screen shows is decoded. The calls need
`CONFIG_DGX_ENABLE_VSCREEN`.

```c
#include "dgx_jpeg.h"

/* embedded by EMBED_FILES photo.jpg in main/CMakeLists.txt */
extern const uint8_t photo[] asm("_binary_photo_jpg_start"), photo_end[] asm("_binary_photo_jpg_end");
dgx_jpeg_draw(lcd, 0, 0, &(dgx_jpeg_t){.data = photo, .size = (size_t)(photo_end - photo)}, 0);

/* a photo of 1280x960 on a card, a quarter as large: never whole in memory */
static size_t read_file(void *file, void *to, size_t len)
{
    if (to) return fread(to, 1, len, file);
    return fseek(file, (long)len, SEEK_CUR) == 0 ? len : 0; /* what is skipped */
}
FILE *f = fopen("/sd/photo.jpg", "rb");
dgx_jpeg_draw(lcd, 0, 0, &(dgx_jpeg_t){.read = read_file, .user_data = f, .reduce = 4}, 0);
fclose(f);

/* half as large and shown twice as large, or turned, as any virtual screen */
dgx_jpeg_draw(lcd, 0, 0, &(dgx_jpeg_t){.data = photo, .size = (size_t)(photo_end - photo), .reduce = 2}, DGX_VSCREEN_SCALE(2));
```

An ESP32-P4 decodes a picture by its hardware, a chip of two processors on
both. The decoders, the memory they take, the times:
[JPEG pictures](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#jpeg-pictures).
[examples/jpeg_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/jpeg_demo)
draws them on a CYD.

### Files in a partition of their own (romfs)

Pictures, fonts, texts and Tcl scripts can stay out of the firmware, in a
pack: one file, a romfs image, which the build makes of a directory and
writes into a partition of the flash. A new picture or a corrected text is
then flashed without the program, and the program still reads it in place,
with no copy in RAM.

```
# partitions.csv
res,      data, undefined, ,       1M
```

```cmake
dgx_image_need(wifi PNG art/wifi.png BITS 1 ROMFS res)          # into the pack, not into the firmware
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)   # the files of res/ and that picture
```

```c
#include "dgx_assets.h"
#include "dgx_image_file.h"
#include "dgx_romfs.h"

static dgx_romfs_t      res;
static dgx_image_file_t wifi;
dgx_romfs_file_t        file;
ESP_ERROR_CHECK(dgx_romfs_open_partition("res", &res));
if (dgx_romfs_find(&res, DGX_ROMFS_wifi, &file) == ESP_OK)
    dgx_image_file_open(dgx_romfs_data(&res, &file), file.size, &wifi);
if (dgx_romfs_find(&res, "texts/help.txt", &file) == ESP_OK)
    show_help(dgx_romfs_data(&res, &file), file.size);   /* a function of the program; no zero ends the text */
```

```sh
idf.py flash        # the program and the pack
idf.py res-flash    # the pack alone
```

The pack has a checksum and, if you give it one, a version.
The pack is whole only if `dgx_romfs_verify()` returns `ESP_OK`; the version,
`dgx_romfs_version()`, tells a pack made for another version of the program.
The same calls open a pack on an SD card and, in a program built for the
computer, from a file. `dgx_romfs_install()` writes a pack from a card into the
partition, so the program updates it by itself:
[A pack of files in a partition](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-en.md).
Examples, both for a CYD: [examples/romfs_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/romfs_demo),
a Tcl script with its font, icon and text in a pack, and
[examples/tcl_panel](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/tcl_panel),
which takes such packs from an SD card. `idf.py res-kit` makes a zip with which
others make packs for the program and need no ESP-IDF:
[A kit for making packs](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/romfs-en.md#a-kit-for-making-packs).

### A palette, a fade and a flash

An 8-bit virtual screen holds indices; its table of 256 RGB565 colors is
used only when the frame goes to the display. Change the table and the whole
frame changes color, without redrawing a pixel. `dgx_lut.h` fills the table:

```c
#include "dgx_bits.h"   // dgx_rgb_to_24()
#include "dgx_colors.h" // DGX_SKYBLUE()
#include "dgx_lut.h"

static uint16_t lut[256];
// the palette kept as RGB888, here in flash: entry k goes to lut[16 + k]
static const uint8_t level[3][3] = {{20, 20, 40}, {90, 60, 30}, {200, 180, 120}};

dgx_lut_gradient(lut, 0, 16, 0x000000, DGX_SKYBLUE(dgx_rgb_to_24)); // a ramp in 0..15
dgx_lut_from_rgb(lut, 16, 3, level);                               // the palette in 16..18
dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, 0);

// fade the palette to black in 16 steps: each step is mixed from RGB888 again
for (int step = 1; step <= 16; ++step) {
    dgx_lut_mix_color(lut, 16, 3, level, 0x000000, (uint8_t)(step * 255 / 16));
    dgx_vscreen8_to_screen16(lcd, 0, 0, frame, lut, 0);
}

// a flash: halfway to white for one frame, then back
dgx_lut_mix_color(lut, 16, 3, level, 0xffffff, 128);
```

`dgx_lut_mix()` mixes two palettes the same way, to change one into another.
The colors are mixed from the RGB888 palette every time, so a fade in many
steps does not gather rounding errors. A color given as one number is
`0xRRGGBB`, as `dgx_rgb_to_24()` and `DGX_*(dgx_rgb_to_24)` make it. The
table of a soft pen from the paper to the ink is
`dgx_lut_gradient(lut, 0, 256, paper, ink)`.
Example: [examples/sprite_palette_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/sprite_palette_demo).

### Crossfade between two pictures

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/crossfade-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/crossfade-light.png" width="632" alt="A landscape and a picture of tiles mixed by five values of alpha, from the landscape alone to the tiles alone">
</picture>

`DGX_VSCREEN_ALPHA(a)` in the flags of a transfer mixes the picture with
what lies under it: 255 is the picture alone, as without the flag, 128 half
and half, 0 nothing of it. Steps of `a` from one frame to the next fade one
picture into another:

```c
// a DSI display reads its frame buffer: the night straight over the day, both in one frame
for (int step = 0; step <= 32; ++step) {
    dgx_screen_batch_begin(lcd);
    dgx_vscreen8_to_screen16(lcd, 0, 0, day, day_lut, DGX_VSCREEN_SCALE(4));
    dgx_vscreen8_to_screen16(lcd, 0, 0, night, night_lut, DGX_VSCREEN_SCALE(4) | DGX_VSCREEN_ALPHA(step * 255 / 32));
    dgx_screen_batch_end(lcd);
}
```

Under the picture is what the destination holds where it can be read: the
memory of a virtual screen, the frame buffer of a DSI display;
`dgx_screen_is_readable()` tells which. A display behind SPI, QSPI or a
parallel bus is not read, and black lies under a picture there: the same
flag fades a picture to black and from it straight on such a display. For a
crossfade there, make the second picture the
[overlay layer](#translucent-buttons-over-a-picture) at the alpha of the
frame and put the first under it. The layer is mixed into the picture on
the way, and a frame takes as long as the bus takes to send it:

```c
// a display behind SPI: the night as the overlay layer, as large as the place it covers; the day put under it
dgx_overlay_set(lcd, night, 0, 0, night_lut, a);
dgx_vscreen8_to_screen16(lcd, 0, 0, day, day_lut, DGX_VSCREEN_SCALE(2));

// a fade to black: nothing to read
dgx_vscreen8_to_screen16(lcd, 0, 0, day, day_lut, DGX_VSCREEN_SCALE(2) | DGX_VSCREEN_ALPHA(a));
```

A layer is not made larger, and its index 0 is empty: draw the second
picture as large as the place it covers, with no pixel of index 0. Where
that takes too much memory, mix the two in a 16-bit virtual screen and send
it:

```c
dgx_vscreen8_to_screen16(mix, 0, 0, day, day_lut, 0);
dgx_vscreen8_to_screen16(mix, 0, 0, night, night_lut, DGX_VSCREEN_ALPHA(a));
dgx_vscreen_to_screen(lcd, 0, 0, mix, DGX_VSCREEN_SCALE(2));
```

Each channel is mixed in 32 steps, as the overlay layer mixes. The flag
goes with all the others: the picture is mixed as it is put, scaled,
smoothed, turned, with its pixels of value 0 left out. On a DSI display the
accelerator of the chip mixes, now and then ±1 off in red, green or blue,
which the eye rarely sees; `DGX_VSCREEN_EXACT` has the processor mix to the
last bit.
Example: [examples/alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo).

### A soft shape stamped anywhere

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/mask-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/mask-light.png" width="492" alt="A disc with a soft edge and the word DGX, drawn once as amounts of ink, then put seven times over a landscape in four colors, turned, larger and fainter">
</picture>

Draw a shape once into an 8-bit virtual screen as amounts of ink, 0 for
none and 255 for all, its edges soft by the soft pen or a font of 4 bits.
`DGX_VSCREEN_MASK` then puts it over any picture in the color of
`lut[255]`, at any place, larger, turned and fainter:

```c
// the shape: a disc with a soft edge and a word in a font of 4 bits, as in "Text with soft edges"
dgx_screen_t *badge = dgx_vscreen_init(72, 36, 8, DgxScreenRGB);
dgx_fill_rectangle(badge, 0, 0, 72, 36, 0);
dgx_fill_circle(badge, 17, 18, DGX_PEN_SOFT | 15, 255);
const dgx_font_context_t word = {.scr = badge, .font = &dgx_font_label, .color = 255};
dgx_font_draw(&word, 37, 24, "DGX");

// its color: only lut[255] counts
static uint16_t gold[256];
gold[255] = DGX_GOLD(dgx_rgb_to_16);

dgx_vscreen8_to_screen16(scene, 8, 8, badge, gold, DGX_VSCREEN_MASK);
// twice as large, a quarter turned, at 110 of 255
dgx_vscreen8_to_screen16(scene, 66, 64, badge, gold,
                         DGX_VSCREEN_MASK | DGX_VSCREEN_SCALE(2) |
                         DGX_VSCREEN_ORIENTED(DgxOutputRotate90CW) | DGX_VSCREEN_ALPHA(110));
```

A pixel of the shape is how much of the color goes over what lies under it,
in 32 steps, times the alpha of `DGX_VSCREEN_ALPHA`. Under it is what the
destination holds, of 16 bits: a virtual screen, as `scene` here, or a DSI
display; one of 24 bits gets an error in the log and no picture. On
a display behind a bus, which cannot be read, the flag changes nothing: the
amounts go through the table as colors. Give it a table from the paper to
the ink there, `dgx_lut_gradient(lut, 0, 256, paper, ink)`, with
`DGX_VSCREEN_TRANSPARENT` to leave out the pixels without ink; over a
picture, put the shape into the virtual screen of the scene and send that.
Example: [examples/alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo).

### Translucent buttons over a picture

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/overlay-light.png" width="516" alt="Three buttons with a faint shadow over a picture of tiles and rings: the layer solid, and the whole layer at 150 of 255">
</picture>

A screen can have one overlay layer: an 8-bit virtual screen that lies over
a part of it, with its own colors and one transparency for all of them,
which each color may take a share of. Index 0 is empty. Whatever goes to
the screen from a virtual screen is mixed with the layer on the way, so the
picture shows through the buttons.

```c
dgx_screen_t *buttons = dgx_vscreen_init(1280, 800, 8, DgxScreenRGB);
dgx_fill_circle(buttons, 120, 680, 60, 1);                  // index 1
dgx_overlay_set(display, buttons, 0, 0, button_lut, 160);    // 160 of 255: mostly the button
static uint8_t shares[256];
memset(shares, 255, sizeof(shares));
shares[2] = 96;                                              // index 2, the shadow of a button, fainter
dgx_overlay_set_alphas(display, shares);

// every frame: the places the layer changed are put again from the picture, a 320x200 frame shown x4 at (0, 0)
int x, y, w, h;
if (dgx_overlay_take_dirty(display, &x, &y, &w, &h)) {
    const int sx = x / 4, sy = y / 4;   // the pixels of the frame that cover the place
    dgx_vscreen8_region_to_screen16(display, 4 * sx, 4 * sy, frame, sx, sy, (x + w + 3) / 4 - sx, (y + h + 3) / 4 - sy, lut,
                                    DGX_VSCREEN_SCALE(4) | DGX_VSCREEN_SMOOTH);
}
```

The screen cannot redraw what lies under a button by itself, so drawing
into the layer, moving it or taking it away only marks the place; whoever
owns the picture puts that place again. Lines, texts and fills drawn
straight on the screen are not mixed. The drawing into the layer and the
output to the screen belong to one task.

The layer shows only where a picture is put, so a picture smaller than the
screen would cut off a gamepad beside it. Put the free space from the layer
itself through a table of one color: that color goes to the screen, and the
layer is mixed over it as over any picture. Do it at the start and when
`dgx_overlay_take_dirty()` reports a change there:

```c
// a 960x600 picture at (32, 0) on a 1024x600 display, the layer as large as the display at (0, 0)
static uint16_t paper[256];   // every index black
dgx_vscreen8_region_to_screen16(display, 0, 0, buttons, 0, 0, 32, 600, paper, 0);
dgx_vscreen8_region_to_screen16(display, 992, 0, buttons, 992, 0, 32, 600, paper, 0);
```

Example: [examples/alpha_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/alpha_demo) fades a layer of
buttons in and out over a picture that scrolls.

### Morph one glyph into another

A glyph becomes a matrix of dots, and the dots of one glyph fly to the
places of the other. Build with `CONFIG_DGX_ENABLE_MORPH`.

```c
#include "dgx_morph.h"
#include "dgx_morph_render.h"
#include "dgx_morph_sources.h"

const int cell = 8, margin = cell;      // a dot is 8 pixels; its glow needs a margin around the glyph

// both glyphs as dot matrices on the same grid
dgx_bit_matrix_t *from = dgx_morph_glyph_matrix(font, '1');
dgx_bit_matrix_t *to = dgx_morph_glyph_matrix(font, '8');

// the plan: which dot flies where
dgx_morph_t *morph = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);

// a renderer that draws glowing dots into a buffer of its own
const int width = from->width * cell + 2 * margin, height = from->height * cell + 2 * margin;
dgx_morph_glow_t *glow = dgx_morph_glow_create(width, height, cell, scr->color_bits);

// the frames: half a second from the first glyph to the second
const int64_t start = esp_timer_get_time();
float         t;
do {
    t = dgx_ease_progress(start, esp_timer_get_time(), 500000);
    dgx_morph_draw(morph, t, margin, margin, cell, true, dgx_morph_glow_dot, glow);
    dgx_morph_glow_present(glow, t, scr, x, y);
    vTaskDelay(1);
} while (t < 1.0f);

dgx_morph_glow_destroy(&glow);
dgx_morph_destroy(&morph);
dgx_matrix_destroy(&from);
dgx_matrix_destroy(&to);
```

In a dot font whose dots are listed in an order meant for morphing, such as
`CasusDotView`, a glyph can also morph dot by dot: dot i of one glyph flies
to dot i of the other, and the dots one glyph has more than the other go into
its last dot or come out of it. Such a morph is placed and sized when it is
drawn, by the same renderers:

```c
dgx_morph_glyph_t *digit = dgx_morph_glyph_create(&CasusDotView, '0', '2');

// the glyph at (x, y) of the glow's frame, a dot of cell x cell pixels
dgx_morph_glyph_draw(digit, dgx_ease(DGX_EASE_SMOOTHSTEP, t), x, y, cell, dgx_morph_glow_dot, glow);
dgx_morph_glow_present(glow, t, scr, left, top);

dgx_morph_glyph_destroy(&digit);
```

Examples: [examples/glyph_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/glyph_morph_demo) (one large
symbol, sized to the screen), [examples/morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo)
(words, letter by letter),
[examples/weather_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/weather_morph_demo) and
[examples/life_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/life_morph_demo). How the plan is made,
the other renderers and your own patterns in place of glyphs are in
[docs/morphing-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-en.md)
([Russian](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/morphing-ru.md)).

### Handwritten text

A handwritten font stores every symbol as pen strokes on a grid. How a text
is written, its size, its pen and its ink, is kept in a context,
`dgx_hw_context_t`, filled by the names of its members. `scale_x` is the
number of pixels per grid cell: a line of `font0ss` is 202 cells high, so
0.25 gives a line of about 50 pixels. The pen width is in pixels.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-light.png" width="560" alt="A handwritten line, finished and half written">
</picture>

```c
#include "dgx_hw_font.h"
#include "fonts/font0ss.h"

// a pen 3 pixels wide, letters joined
dgx_hw_context_t hw = {.scr = scr, .font = &font0ss, .scale_x = 0.25f, .width = 3, .color = color, .joined = true};

// x is the left end of the line, y its base line
dgx_hw_draw(&hw, 10, 80, "Hello, World");
```

To fit a text to the screen, ask for its box in grid cells and choose the
size by it; then ask for the pixels the text paints at that size, the pen
counted, and put them where they belong. Both boxes count from the start of
the line on its base line, so `top` is negative:

```c
// the largest size that fits the width: the pen adds half its width on each side
int left, top, right, bottom;
dgx_hw_text_box(hw.font, text, &left, &top, &right, &bottom);
hw.scale_x = (scr->width - 2 * margin - hw.width) / (float)(right - left + 1);

// the text in the middle of the screen
int x = 0, y = 0, width, height;
if (dgx_hw_bounds(&hw, text, &left, &top, &width, &height)) {
    x = (scr->width - width) / 2 - left;
    y = (scr->height - height) / 2 - top;
}
dgx_hw_draw(&hw, x, y, text);
```

To write it stroke by stroke, begin a writing and draw it on as time goes.
Effort is the distance the pen has travelled, in grid cells:

```c
hw.pace = dgx_hw_pace(hw.font, 6);                  // the pen slows down in bends; left out, an even speed
dgx_hw_writing_t writing;
dgx_hw_writing_begin_with(&writing, &hw, x, y, text);

const float   tempo = 1500;                         // grid cells per second
const int64_t start = esp_timer_get_time();
while (!dgx_hw_writing_draw_to(&writing, tempo * (esp_timer_get_time() - start) * 1e-6f)) {
    vTaskDelay(1);
}
```

For a soft (anti-aliased) pen edge give `.width = DGX_PEN_SOFT | 3` and draw into
an 8-bit virtual screen, where `color` is an amount of ink up to 255; send
it to the display through a color table that runs from the paper color to
the ink color.

Examples: [examples/hw_font_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_font_demo),
[examples/hw_soft_pen_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_soft_pen_demo). Details:
[docs/handwriting-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-en.md)
([Russian](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/handwriting-ru.md)).

### Morph handwritten text

Every stroke is a Bezier curve, so one text can turn into another. Each frame
is a new picture: draw it into a virtual screen and send that to the display.

```c
// the band holds amounts of ink, 0 to 255; lut[] holds the screen colors for them,
// from the paper at 0 to the ink at 255, given as 0xRRGGBB
static uint16_t lut[256];
dgx_lut_gradient(lut, 0, 256, 0xffffff, 0x182478);
dgx_screen_t *band = dgx_vscreen_init(scr->width, 100, 8, DgxScreenRGB);
dgx_hw_morph_t *morph = dgx_hw_morph_create(&font0ss, "hello", "world", true);
const dgx_hw_context_t hw = {.scr = band, .scale_x = 0.4f, .width = 4, .color = 255};

const int64_t start = esp_timer_get_time();
float         t;
do {
    t = dgx_ease_progress(start, esp_timer_get_time(), 1500000);   // 0 .. 1 in 1.5 s
    dgx_fill_rectangle(band, 0, 0, band->width, band->height, 0);
    dgx_hw_morph_draw_with(&hw, 10, 70, morph, dgx_ease(DGX_EASE_SMOOTHSTEP, t));
    dgx_vscreen8_to_screen16(scr, 0, 70, band, lut, 0);
    vTaskDelay(1);
} while (t < 1);

dgx_hw_morph_destroy(&morph);
```

`dgx_hw_morph_text_create()` morphs letter by letter instead, each letter
with a progress of its own, so the letters that stay the same do not move:
a clock, for one. Example: [examples/hw_morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/hw_morph_demo).

### A MIPI-DSI display without tearing

Ask for two frame buffers and put everything that belongs to one picture
into one batch. The batch is shown as a whole on the next frame.

```c
#include "bus/dgx_dsi_esp32.h"
#include "drivers/jd9165.h"

dgx_bus_protocols_t *bus = dgx_dsi_init(0, 2, 750, 3, 2500);
dgx_screen_t *lcd = dgx_jd9165_init(bus, GPIO_NUM_0, GPIO_NUM_23, 16, DgxScreenRGB, DgxDsiTwoFrames);

dgx_screen_batch_begin(lcd);
draw_picture(lcd);
dgx_screen_batch_end(lcd);
```

Example: [examples/dsi_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/dsi_demo). The other update modes, an
even frame rate and board settings:
[docs/dsi-usage-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-en.md)
([Russian](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/dsi-usage-ru.md)).

### Rotate the screen

One call turns any display, whatever its driver: the direction of x, the
direction of y, and whether the axes are swapped, with the width and height
of the screen. It returns `ESP_ERR_NOT_SUPPORTED` for a screen that is not
turned, a virtual one.

```c
dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true);   // landscape on a CYD
```

The backlight, the picture and the brightness of an OLED go the same way:
`dgx_screen_backlight(scr, on)`, `dgx_screen_display(scr, on)` and
`dgx_screen_brightness(scr, 0..255)`, see
[Controlling a display](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#controlling-a-display).

A virtual screen is not turned; it is put on the display turned, with
`DGX_VSCREEN_ORIENTED(o)` among the flags of the transfer, see
[Scrolling text](#scrolling-text).

See [Coordinates and orientation](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#coordinates-and-orientation).

### Draw from several tasks

A screen takes one task at a time. Let one task own the display and draw,
and let the others send it messages or finished virtual screens; or guard
each batch with a mutex of your own. Both ways are in
[Drawing from several tasks](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#drawing-from-several-tasks).

### An Arduino sketch

DGX is an ESP-IDF component, and the Arduino-ESP32 core is itself a layer
on top of ESP-IDF, so a sketch can call both APIs in one file. The sketch
stays an ordinary one — `setup()`, `loop()`, `millis()`, `delay()`,
`Serial` — while the project around it is an ESP-IDF project with Arduino
as a component, and DGX keeps its `menuconfig` configuration. What cannot
build it is the Arduino IDE, and PlatformIO with `framework = arduino`
alone: those use a precompiled ESP-IDF with a fixed configuration and never
run the CMake and Kconfig DGX brings. Two tools do:

- the **ESP-IDF tools**: `idf.py` on the command line, or the ESP-IDF
  extension of VS Code — the steps below;
- **PlatformIO** with `framework = espidf, arduino`: the same CMake build
  behind a `platformio.ini` — see the end of this section.

With the ESP-IDF tools, add both libraries to `main/idf_component.yml`:

```yaml
dependencies:
  espressif/arduino-esp32: "^3.3.0"
  jef-sure/dgx: "*"
```

Arduino wants a 1 ms tick, and calls `setup()` and `loop()` from its own
`app_main()` when autostart is enabled. Put both into `sdkconfig.defaults`
with the DGX drivers you need:

```
CONFIG_FREERTOS_HZ=1000
CONFIG_AUTOSTART_ARDUINO=y
CONFIG_DGX_ENABLE_SPI=y
CONFIG_DGX_ENABLE_SPI_ILI_9341=y
```

The sketch is `main/main.cpp`, listed in `main/CMakeLists.txt` as
`idf_component_register(SRCS "main.cpp")`. The DGX headers are C++-ready
and are included as they are. C++ does not convert an `int` to an enum
implicitly, so pins are given as `GPIO_NUM_13`, not `13`. The display of a
CYD is on `SPI2_HOST`; Arduino's `SPI` keeps `SPI3_HOST`, where the CYD has
its SD card:

```cpp
#include <Arduino.h>
#include "bus/dgx_spi_esp32.h"
#include "drivers/ili9341.h"
#include "dgx_bits.h"
#include "dgx_colors.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "fonts/DejaVuSansBook32.h"

static dgx_screen_t      *screen;
static dgx_font_context_t text; // zeros: upright, at the size of the font, no flags

void setup()
{
    dgx_bus_protocols_t *bus = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_13, GPIO_NUM_12,
                                            GPIO_NUM_14, GPIO_NUM_15, GPIO_NUM_2, 40 * 1000 * 1000);
    screen = dgx_ili9341_init(bus, GPIO_NUM_NC, GPIO_NUM_21, 16, DgxScreenRGB);
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, DGX_BLACK(dgx_rgb_to_16));
    text.scr   = screen;
    text.font  = &DejaVuSansBook32;
    text.color = DGX_WHITE(dgx_rgb_to_16);
}

void loop()
{
    char line[16];
    snprintf(line, sizeof line, "%lu s", (unsigned long)(millis() / 1000));
    dgx_fill_rectangle(screen, 0, 0, screen->width, 40, DGX_BLACK(dgx_rgb_to_16));
    dgx_font_draw(&text, 10, 34, line);
    delay(1000);
}
```

Sharing a bus with the `SPI`, `SD` and `Wire` libraries of Arduino, and the
same project built by PlatformIO: [docs/arduino-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/arduino-en.md).

Everything else in this README, fonts made at build time included, works in
a sketch unchanged.

Example: [examples/arduino_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/arduino_demo).

### LVGL on top of DGX

[jef-sure/dgx-lvgl](https://components.espressif.com/components/jef-sure/dgx-lvgl)
([source](https://github.com/jef-sure/esp32-component-dgx-lvgl)) makes any
16-bit screen of DGX an LVGL display, on SPI, QSPI, the 8-bit parallel bus
or MIPI-DSI.

### An effect on the computer

An effect can be written and watched on a PC before it goes to a board.
`host/window` puts a window of SDL2 in place of the display. The screen it
gives is made by `dgx_panel_init()`, as the screen of an ILI9341 is, so
whatever is drawn on it goes through the window of the panel and the buffer
of the bus as it does on the board, and the panel scrolls itself as the
ILI9341 does. Only the lines that make the screen differ:

```c
#ifdef DGX_HOST_WINDOW
#include "dgx_host_screen.h"
#include "drivers/dgx_panel.h"
#else
#include "bus/dgx_spi_esp32.h"
#include "drivers/ili9341.h"
#endif

void app_main(void)
{
#ifdef DGX_HOST_WINDOW
    // the panel of the CYD upright, SPI at 40 MHz; the board held turned, as the screen lies on it below
    const dgx_host_screen_options_t cyd = {.turn = 270};
    dgx_screen_t *scr = dgx_host_screen_init(240, 320, 16, &cyd);
    dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true);
#else
    dgx_bus_protocols_t *bus = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, 13, 12, 14, 15, 2, 40000000);
    dgx_screen_t *scr = dgx_ili9341_init(bus, GPIO_NUM_NC, 21, 16, DgxScreenRGB);
    dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true);
#endif
    for (;;) {
        // draw a frame of the effect
        vTaskDelay(1);
    }
}
```

A Makefile beside `main/` builds it; [examples/morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo)
has one to copy, with an object file for every source:

```make
include path/to/dgx/host/dgx_host.mk
CPPFLAGS += $(DGX_HOST_CPPFLAGS) $(DGX_HOST_WINDOW_CPPFLAGS)
CFLAGS   += $(DGX_HOST_CFLAGS)
LDLIBS   += $(DGX_HOST_LDLIBS) $(DGX_HOST_WINDOW_LDLIBS)
effect: main/main.c $(DGX_HOST_SRCS) $(DGX_HOST_WINDOW_SRCS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ -o $@ $(LDLIBS)
```

It needs SDL2 (`sdl2-config`) and a shell without ESP-IDF activated. The
program's `app_main()` runs as on the board, and `esp_timer_get_time()`,
`vTaskDelay()` and `dgx_delay()` keep real time; the window is shown and
its events are read during the waits, and while pixels go. A program that
never waits still has its window shown, at least every 50 ms while it sends
pixels. Closing
the window ends the program. Ticks are 1000 a second: a board with the 100
of ESP-IDF builds with `-DCONFIG_FREERTOS_HZ=100`, and `vTaskDelay(1)`
waits 10 ms then. Tasks, queues and the rest of ESP-IDF are not there.

Several windows for a board with several displays, the mouse as a finger on
the touch panel and the keyboard as its buttons, what the title of the
window tells of the board, the options, the variables of the environment and
scripts, and the build by ESP-IDF for its linux target:
[docs/host-window-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/host-window-en.md). Example:
[examples/morph_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/morph_demo).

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

```c
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024);
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   blink;

    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    if (dgx_tcl_load(&tcl, dgx_asset_blink, dgx_asset_blink_size, &blink) != DGX_TCL_OK) return;
    if (dgx_tcl_start(&tcl, &blink, 0) != DGX_TCL_OK) return;
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}
```

A script draws on the screens the program lends it. The program names the
display and the fonts with `dgx_tcl_ref_add()` before it starts the script:

```c
#include "dgx_fonts.h"
#include "dgx_tcl_draw.h"

    static dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(8 * 1024);
    dgx_tcl_draw_memory(&pixels);   /* the pixels of the screens the script makes */
    dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen);
    dgx_tcl_ref_add(&tcl, "&title", &dgx_tcl_draw_font_type, (void *)&dgx_font_title);
```

The script draws with the commands `dgx`:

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

[Scripts in Tcl](#scripts-in-tcl) run about as fast as Lua 5.5.1 and take
40% of its RAM. Eleven small programs were written in both languages and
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
| `heapsort` | 13.0 | 9.0 | 10.2 | 7.5 | 5.4 | 4.0 | 10.6 | 14.0 |
| `levenshtein` | 15.8 | 37.6 | 10.3 | 19.0 | 5.4 | 10.9 | 5.5 | 24.4 |
| `life` | 17.1 | 28.9 | 12.4 | 19.7 | 6.6 | 11.2 | 9.0 | 28.9 |
| `mandelbrot` | 13.9 | 15.5 | 10.7 | 12.6 | 6.4 | 6.5 | 3.2 | 10.0 |
| `maze` | 15.4 | 11.4 | 9.6 | 6.5 | 4.3 | 3.4 | 15.0 | 20.5 |
| `nmea` | 22.7 | 25.2 | 27.3 | 29.7 | 3.9 | 6.9 | 5.8 | 27.6 |
| `queens` | 9.0 | 8.1 | 6.6 | 6.7 | 3.8 | 3.7 | 3.9 | 10.8 |
| `sieve` | 4.7 | 5.0 | 3.9 | 4.3 | 2.1 | 2.1 | 19.2 | 25.3 |
| `words` | 11.8 | 12.8 | 11.2 | 10.4 | 3.6 | 3.6 | 8.2 | 19.0 |

By the geometric mean of the eleven, a Tcl program takes 92% of the time of
the Lua one on the ESP32, 93% on the ESP32-S3 and 87% on the ESP32-P4. Tcl
is ahead most in `levenshtein` and `life`. Lua is ahead in `heapsort` and
`maze` on all three, where Tcl takes 1.3 to 1.5 times as long, and in `balls`
on the ESP32.

Arrays of numbers of one type are vectors in Tcl, and one command,
`vector for` or `vector reduce`, computes an expression over all the elements.
The same comparison with vectors in Tcl and tables in Lua: `fire` is a flame
on a field of 362x10 cells, 20 frames, `sound` measures a piece of 1000
samples, 5 times:

| Task | ESP32, vectors | ESP32, Lua | S3, vectors | S3, Lua | P4, vectors | P4, Lua | RAM, vectors | RAM, Lua |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `fire` | 49.2 | 227.2 | 32.8 | 185.2 | 15.1 | 109.0 | 16.0 | 65.8 |
| `heapsort` | 12.7 | 9.0 | 9.9 | 7.5 | 5.4 | 4.0 | 5.0 | 14.0 |
| `life` | 7.8 | 28.9 | 6.9 | 19.7 | 2.3 | 11.2 | 9.7 | 28.9 |
| `sieve` | 4.8 | 5.0 | 3.8 | 4.3 | 2.0 | 2.1 | 5.4 | 25.3 |
| `sound` | 7.5 | 22.1 | 6.0 | 17.7 | 1.7 | 10.5 | 9.3 | 18.0 |

Where one command computes many elements, Tcl is 3 to 7 times as fast as Lua,
most on the ESP32-P4, whose vector instructions it uses, as those of the
ESP32-S3. One element read or written by itself is no faster than in a list.

Lua takes less flash: 141 KB on the ESP32 with its compiler and four
libraries, against about 240 KB of Tcl with the commands of the eleven
programs, both built with `-O2`; the `vector` commands add some 25 KB. On a chip with 4 MB of flash and some 300 KB of free
RAM, tens of kilobytes of flash usually matter less than kilobytes of RAM.

What each program does and how it was measured:
[Tcl beside Lua](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md#tcl-beside-lua).

### Tcl beside MicroPython

The same programs in Python, on MicroPython 1.29.0, take 2.8 times as long as
in Tcl on the ESP32 and on the ESP32-S3, and 3.3 times on the ESP32-P4, by the
geometric mean of the eleven. The time is in milliseconds. The RAM is the most
in use on the ESP32 in KB, for MicroPython with the garbage not yet collected:

| Task | ESP32, Tcl | ESP32, MicroPython | S3, Tcl | S3, MicroPython | P4, Tcl | P4, MicroPython | RAM, Tcl | RAM, MicroPython |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 9.5 | 17.8 | 5.9 | 13.4 | 2.7 | 7.4 | 5.1 | 26.2 |
| `circles` | 2.7 | 6.3 | 2.3 | 5.2 | 1.1 | 2.9 | 3.2 | 0.7 |
| `heapsort` | 13.0 | 35.1 | 10.2 | 28.7 | 5.4 | 15.3 | 10.6 | 2.8 |
| `levenshtein` | 15.8 | 46.4 | 10.3 | 34.1 | 5.4 | 19.6 | 5.5 | 42.8 |
| `life` | 17.1 | 42.8 | 12.4 | 34.9 | 6.6 | 19.7 | 9.0 | 13.3 |
| `mandelbrot` | 13.9 | 132.9 | 10.7 | 111.8 | 6.4 | 55.9 | 3.2 | 54.7 |
| `maze` | 15.4 | 42.1 | 9.6 | 34.7 | 4.3 | 21.6 | 15.0 | 10.3 |
| `nmea` | 22.7 | 22.4 | 27.3 | 21.1 | 3.9 | 6.2 | 5.8 | 19.2 |
| `queens` | 9.0 | 30.1 | 6.6 | 23.7 | 3.8 | 12.6 | 3.9 | 1.3 |
| `sieve` | 4.7 | 18.4 | 3.9 | 15.2 | 2.1 | 8.4 | 19.2 | 13.3 |
| `words` | 11.8 | 27.8 | 11.2 | 18.8 | 3.6 | 8.3 | 8.2 | 26.9 |

MicroPython is ahead in `nmea` on the ESP32-S3. It keeps the core of its
interpreter in IRAM, while all the code of Tcl ran from flash.

MicroPython takes a heap of 64 KB when it starts, whatever the program needs.
Its firmware can be built with a smaller one, and then these programs run in
less RAM than Tcl takes: an element of a list is 4 bytes there and 8 in Tcl.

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
of the CO5300 driver, 434 KB at 466x466, does not fit there.

## Documentation

Beyond the recipes:

| Document | What is in it |
| --- | --- |
| [First steps](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/first-steps-ru.md)) | from nothing to programs of your own: ESP-IDF, a board, five small programs |
| [API reference](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-ru.md)) | every call by header, the flags, colors and tables, buses, batches, several tasks, orientation, Kconfig options, known gaps |
| [Cookbook](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-en.md) ([ru](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/cookbook-ru.md)) | small tasks of every program: text set right or centered, a value that changes in place, text wrapped to a width, the degree sign, a button, a progress bar, a battery icon, the backlight dimmed, a clip, two displays, a picture that looks wrong |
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

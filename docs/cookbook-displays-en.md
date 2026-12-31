# DGX cookbook: OLED, e-paper and MIPI-DSI displays

[Русская версия](cookbook-displays-ru.md)

What is particular to a kind of display, and what every display takes, with DGX
on an ESP32. The backlight, a clip, two displays at once and a picture that looks
wrong are in the [cookbook](cookbook-en.md#the-display); every controller and its
constructor in [Supported panels](panels-en.md).

All recipes by topic: the [cookbook](cookbook-en.md).

## Contents

- [A monochrome OLED](#a-monochrome-oled)
- [An e-paper panel of black, white and red](#an-e-paper-panel-of-black-white-and-red)
- [An e-paper panel of 16 grays](#an-e-paper-panel-of-16-grays)
- [A MIPI-DSI display without tearing](#a-mipi-dsi-display-without-tearing)
- [Rotate the screen](#rotate-the-screen)
- [Draw from several tasks](#draw-from-several-tasks)
- [LVGL on top of DGX](#lvgl-on-top-of-dgx)

## A monochrome OLED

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

## An e-paper panel of black, white and red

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

## An e-paper panel of 16 grays

The panel of an M5Paper, behind an IT8951. Drawing changes the picture in
RAM, 260 KB of PSRAM; the panel shows it when you call
`dgx_it8951_refresh()`, in 0.15 to 0.47 s by the mode, and keeps it with no
power. A color is a gray in the high nibble, from `0 << 4`, black, to
`15 << 4`, white.

```c
#include "bus/dgx_spi_esp32.h"
#include "drivers/it8951.h"
#include "fonts/DejaVuSansBook32.h"

// the M5Paper; GPIO 2 and 23, the power of the board and of the panel, are high already
dgx_bus_protocols_t *bus = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_12, GPIO_NUM_13, GPIO_NUM_14,
                                        GPIO_NUM_15, GPIO_NUM_NC, 20 * 1000 * 1000); // MOSI, MISO, SCK, CS, no D/C
dgx_screen_t *paper = dgx_it8951_init(bus, GPIO_NUM_NC, GPIO_NUM_27); // no reset line, HRDY
dgx_it8951_clear(paper); // once after the power comes on

dgx_font_context_t text = {.scr = paper, .font = &DejaVuSansBook32, .color = 0 << 4};
dgx_font_draw(&text, 40, 80, "Hello");
dgx_fill_circle(paper, 480, 270, 100 | DGX_PEN_SOFT, 9 << 4);
dgx_it8951_refresh(paper, DGX_IT8951_GC16);

dgx_fill_rectangle(paper, 64, 400, 128, 64, 0 << 4); // a button pressed
dgx_it8951_refresh(paper, DGX_IT8951_DU);            // sends this rectangle only
```

`DGX_IT8951_GC16` is for pictures, `DGX_IT8951_DU` and the faster
`DGX_IT8951_A2` show black and white. Traces of the
picture before are left on the panel: now and then show the whole screen in
GC16 twice, one after the other, which clears them. The call returns once the
picture is sent, and `dgx_it8951_busy()` tells when the panel has changed. All
the modes and their times: [Supported panels](panels-en.md).

## A MIPI-DSI display without tearing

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

Example: [examples/dsi_demo](../examples/dsi_demo). The other update modes, an
even frame rate and board settings:
[docs/dsi-usage-en.md](dsi-usage-en.md)
([Russian](dsi-usage-ru.md)).

## Rotate the screen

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
[Controlling a display](api-en.md#controlling-a-display).

A virtual screen is not turned; it is put on the display turned, with
`DGX_VSCREEN_ORIENTED(o)` among the flags of the transfer, see
[Scrolling text](cookbook-text-en.md#scrolling-text).

See [Coordinates and orientation](api-en.md#coordinates-and-orientation).

## Draw from several tasks

A screen takes one task at a time. Let one task own the display and draw,
and let the others send it messages or finished virtual screens; or guard
each batch with a mutex of your own. Both ways are in
[Drawing from several tasks](api-en.md#drawing-from-several-tasks).

## LVGL on top of DGX

[jef-sure/dgx-lvgl](https://components.espressif.com/components/jef-sure/dgx-lvgl)
([source](https://github.com/jef-sure/esp32-component-dgx-lvgl)) makes any
16-bit screen of DGX an LVGL display, on SPI, QSPI, the 8-bit parallel bus
or MIPI-DSI.

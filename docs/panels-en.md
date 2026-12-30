# Supported panels

[Русская версия](panels-ru.md)

The display controllers DGX drives, their constructors and options, and how
to make the screen of a module DGX has no driver for. Getting a display
going: the [README](../README.md#getting-started).

Each driver returns a `dgx_screen_t *` you can draw on. Color panels take a
pixel depth and a channel order; monochrome panels keep a RAM buffer that DGX
flushes for you; the e-paper panels keep one that they show when the program
asks. Use `GPIO_NUM_NC` for any reset, backlight or CS line your
board does not wire.

| Controller | Type | Buses | Constructor | Kconfig option |
| --- | --- | --- | --- | --- |
| ST7735 | color TFT, 128x160 and the 0.96" 80x160 | SPI, P8 | `dgx_st7735_init(bus, rst, backlight, color_bits, cbo, resolution)` | `CONFIG_DGX_ENABLE_SPI_ST7735` |
| ST7789 | color TFT | SPI, P8 | `dgx_st7789_init(bus, rst, backlight, color_bits, cbo, resolution)` | `CONFIG_DGX_ENABLE_SPI_ST7789` |
| ST7796S | color TFT, 320x480 | SPI, P8 | `dgx_st7796s_init(bus, rst, backlight, color_bits, cbo, resolution)` | `CONFIG_DGX_ENABLE_SPI_ST7796S` |
| ILI9341 | color TFT | SPI, P8 | `dgx_ili9341_init(bus, rst, backlight, color_bits, cbo)` | `CONFIG_DGX_ENABLE_SPI_ILI_9341` |
| ILI9342C, ILI9342E | color TFT, 320x240, landscape by itself | SPI, P8 | `dgx_ili9342c_init(bus, rst, backlight, color_bits, cbo)`, `dgx_ili9342e_init()` | `CONFIG_DGX_ENABLE_ILI9342` |
| NV3041A | color TFT, 480x272 | QSPI | `dgx_nv3041a_init(bus, rst, backlight, color_bits, cbo)` | `CONFIG_DGX_ENABLE_NV3041A` |
| NV3007 | color TFT, a 142x428 bar | SPI, P8 | `dgx_nv3007_init(bus, rst, backlight, color_bits, cbo, resolution)` | `CONFIG_DGX_ENABLE_NV3007` |
| ST77916 | round color TFT, 360x360 | QSPI, SPI | `dgx_st77916_init(bus, rst, backlight, color_bits, cbo)` | `CONFIG_DGX_ENABLE_ST77916` |
| GC9B72 | round color TFT, 360x360 | SPI | `dgx_gc9b72_init(bus, rst, backlight, color_bits, cbo)` | `CONFIG_DGX_ENABLE_GC9B72` |
| CO5300 | color AMOLED, round 466x466; 480x480, 368x448 and 280x456 described | QSPI | `dgx_co5300_init(bus, rst, color_bits, cbo, resolution)`, `dgx_co5300_init_with()` also with no copy of the screen | `CONFIG_DGX_ENABLE_CO5300` |
| AXS15231B | color IPS TFT, 320x480, the touch controller in the same chip | QSPI | `dgx_axs15231b_init(bus, rst, backlight, color_bits, cbo, resolution)`, `dgx_axs15231b_init_with()` also with no copy of the screen | `CONFIG_DGX_ENABLE_AXS15231B` |
| GC9A01 | round color TFT | SPI, P8 | `dgx_gc9a01_init(bus, rst, backlight, color_bits, cbo)` | `CONFIG_DGX_ENABLE_SPI_GC9A01` |
| GC9107 | small color TFT, 128x128 | SPI, P8 | `dgx_gc9107_init(bus, rst, backlight, color_bits, cbo)` | `CONFIG_DGX_ENABLE_GC9107` |
| SSD1351 | color OLED | SPI, P8 | `dgx_ssd1351_init(bus, rst, color_bits, cbo)` | `CONFIG_DGX_ENABLE_SSD1351` |
| SSD1322 | 16-gray OLED, 256x64, 240x128, 128x64 | P8, SPI | `dgx_ssd1322_init(bus, rst, resolution)` | `CONFIG_DGX_ENABLE_SSD1322` |
| SSD1306 | mono OLED | SPI, I2C | `dgx_ssd1306_init(bus, rst, resolution, ext_vcc)` | `CONFIG_DGX_ENABLE_SSD1306` |
| SSD1309 | mono OLED | SPI, I2C | `dgx_ssd1309_init(bus, rst, resolution)` | `CONFIG_DGX_ENABLE_SSD1309` |
| SH1106 | mono OLED | SPI, I2C | `dgx_sh1106_init(bus, rst, resolution)` | `CONFIG_DGX_ENABLE_SH1106` |
| ST7565R | mono LCD | SPI | `dgx_st7565r_init(bus, rst, backlight)` | `CONFIG_DGX_ENABLE_ST7565R` |
| ST7920 | mono LCD | SPI | `dgx_st7920_init(bus, rst, backlight)`, its bus with `cs_high` | `CONFIG_DGX_ENABLE_ST7920` |
| SSD1680 | e-paper of black, white and red, 128x296 and 122x250 | SPI | `dgx_ssd1680_init(bus, rst, busy, resolution)` | `CONFIG_DGX_ENABLE_SSD1680` |
| IT8951 | e-paper of 16 grays, 960x540 of the M5Paper; the size is read from the controller | SPI with MISO, no D/C line | `dgx_it8951_init(bus, rst, hrdy)` | `CONFIG_DGX_ENABLE_IT8951` |
| JD9165 | color TFT, 1024x600 | DSI; on RGB it is an RGB panel, the last row | `dgx_jd9165_init(bus, rst, backlight, color_bits, cbo, frames)` | `CONFIG_DGX_ENABLE_JD9165` |
| JD9365 | color TFT, 800x1280 | DSI | `dgx_jd9365_init(bus, rst, backlight, color_bits, cbo, frames)` | `CONFIG_DGX_ENABLE_JD9365` |
| ST7701S | color TFT, 480x800 | DSI; on RGB it is an RGB panel, the last row | `dgx_st7701_init(bus, rst, backlight, color_bits, cbo, frames)` | `CONFIG_DGX_ENABLE_ST7701` |
| an RGB panel (EK9716, ST7262, JD9165, ST7701S, ...) | color TFT, 800x480, 1024x600 and 480x480 described | RGB | `dgx_rgb_panel_init(bus, rst, backlight, color_bits, cbo, &panel, frames)` | `CONFIG_DGX_ENABLE_RGB` |

Common parameters:

- `bus` — a `dgx_bus_protocols_t *` from `dgx_spi_init()`, `dgx_qspi_init()`,
  `dgx_i2c_init()`, `dgx_p8_init()`, `dgx_dsi_init()`, `dgx_rgb_init()` or
  `dgx_rgb_init_with()`.
- `rst` — reset GPIO, or `GPIO_NUM_NC` if the panel has no reset line.
- `backlight` (every display with a backlight: the color TFTs and the mono
  LCDs; the OLEDs and e-paper have none) — backlight GPIO, high for on, or
  `GPIO_NUM_NC` if it is not under software control. The driver turns it on
  once the panel is set up, and `dgx_screen_backlight(scr, on)` turns it
  off and on; without the line that call returns `ESP_ERR_NOT_SUPPORTED`.
  The driver does no more than that. For brightness by PWM the program
  drives the line with LEDC itself and passes `GPIO_NUM_NC` here: once LEDC
  has the pin, the backlight call changes nothing and still returns
  `ESP_OK`.
- `color_bits` — pixel depth; `16` (RGB565) is the usual choice. What each
  driver takes: [Color depths](#color-depths). A driver given a depth it
  cannot set up logs an error and returns NULL. For `18` see
  [docs/18-bit-pixels-en.md](18-bit-pixels-en.md)
  ([Russian](18-bit-pixels-ru.md)).
- `cbo` — channel order, `DgxScreenRGB` or `DgxScreenBGR`: the order colors
  come out in on the usual modules of the controller. The usual modules of
  the ILI9341, ILI9342 and GC9107 show red as red with the BGR bit of the
  controller set, so there `DgxScreenRGB` sets that bit, the other way round
  from the other drivers.
  If red and blue are exchanged on your module, pass the other value.
- `resolution` (ST7789) — the panel: `DGX_ST7789_240X240`,
  `DGX_ST7789_240X320`, or `DGX_ST7789_320X240` for a 240x320
  panel in landscape; `DGX_ST7789_76X284` or
  `DGX_ST7789_284X76` for the 2.25" bar (an ST7789P3, colors in BGR
  order, not yet tried on a module); `DGX_ST7789_135X240` or
  `DGX_ST7789_240X135` for the 1.14" panel, which lies 52 columns and
  40 rows into the memory of the controller. Swapping the axes in
  `dgx_screen_orientation()` turns the screen between the two shapes.
- `resolution` (ST7796S) — the panel: `DGX_ST7796S_320X480`, or
  `DGX_ST7796S_480X320` for it in landscape. The panel fills the memory of
  the controller. With `DgxScreenRGB` the driver sets the BGR bit of MADCTL,
  as TFT_eSPI does; a module that shows red and blue swapped takes
  `DgxScreenBGR`.
- `resolution` (ST7735) — the panel: `DGX_ST7735_128X160`, or
  `DGX_ST7735_160X128` for it in landscape;
  `DGX_ST7735_80X160` or `DGX_ST7735_160X80` for the 0.96" IPS
  panel. Its controller is set for 128x160 on the module, the panel lies 24
  columns into it, and its colors need no inversion and go in BGR order on
  the usual modules: Adafruit starts it as `INITR_MINI160x80`. A module
  that shows cyan for red and noise along two edges is of the other kind,
  see [A panel of your own module](#a-panel-of-your-own-module). Before 0.11
  the constructor had no such argument and made the 128x160.
- `resolution` (CO5300) — the panel: `DGX_CO5300_466X466`, the round panel
  of the Waveshare ESP32-S3-Touch-AMOLED-1.32 and 1.75; `DGX_CO5300_480X480`
  (Waveshare 2.16"), `DGX_CO5300_368X448` (Waveshare 1.8" of the second
  revision) and `DGX_CO5300_280X456` (Waveshare and LilyGO 1.64"), described
  from the code of their vendors and not yet tried on a module.
- `resolution` (AXS15231B) — the panel: `DGX_AXS15231B_320X480`, the 3.5"
  panel of the Guition JC3248W535.
- `resolution` (NV3007) — the panel: `DGX_NV3007_142X428`, the 2.79" bar,
  or `DGX_NV3007_428X142` for it in landscape. The panel lies 12 columns
  into the 168x428 memory of the controller.

Every display is turned, lit and dimmed by the same calls, whatever its
driver: `dgx_screen_orientation()`, `dgx_screen_backlight()`,
`dgx_screen_display()` and `dgx_screen_brightness()`, see
[Controlling a display](api-en.md#controlling-a-display) for what each
display does for them.

`dgx_screen_orientation()` tells a color controller its scan direction. An
ST7920 has no command for that, and the OLED controllers mirror by their segments and rows
only as a module wires its panel: these drivers turn the picture where they
send it to the panel, and with `swap_xy` the screen of a 128x64 panel is
64x128. SSD1680 puts each pixel into the picture turned as it is drawn, and an
IT8951 turns the picture while it takes it. A few drivers add extras beside `dgx_screen_backlight()` and `dgx_screen_display()`:
SSD1351 has `dgx_ssd1351_brightness()`, SSD1306
has `dgx_ssd1306_contrast()`, SSD1309 has `dgx_ssd1309_contrast()` and
`dgx_ssd1309_column_offset()`, and SH1106 the same two under its own name,
`dgx_sh1106_contrast()` and `dgx_sh1106_column_offset()`.
ST7565R has `dgx_st7565r_contrast(scr, resistor_ratio, volume)` for the
voltage of its panel, which modules differ in: with too low a voltage the
pixels that are on hardly differ from the rest, with too high a voltage the
pixels that are off show as well. The two values are those the sample code
of a module sends as `0x20 + ratio` and after `0x81`; the driver starts with
7 and 12, and an EA DOGM128, for one, wants 7 and 24.
`dgx_screen_contrast()` moves the volume alone, 4 levels a step, and keeps
the ratio.

JD9165 is a MIPI-DSI display for an ESP32-P4 with PSRAM. The chip keeps a
frame buffer for it, 1.2 MB at 16 bits per pixel for 1024x600, and drawing
changes that buffer, so a pixel can be read back and all eight orientations
work. The driver has the init commands of the 7-inch panel of the Guition
JC1060P470 board. On the VIEWE UEP4S070 the same panel is mounted upside
down: `dgx_jd9165_init_with()` with `upside_down` makes the controller scan
it from the opposite corner. A JD9165 on an RGB bus, as on the Guition
JC1060F570C, needs neither this driver nor its commands: it is an RGB panel,
`dgx_rgb_panel_jd9165_1024x600`, told of below. JD9365 works the same way: an 800x1280 portrait panel with
the init commands of the newer panel of the 10.1-inch Guition JC8012P4A1C
board, 2 MB a frame at 16 bits. So does ST7701S, a 480x800 portrait panel
with the init commands of the 4.3-inch Guition JC4880P443C board, 750 KB a
frame at 16 bits; an ST7701S on an RGB bus is an RGB panel,
`dgx_rgb_panel_st7701_480x480` below. The last argument of the constructor, `frames`, chooses
how the screen is updated:

| `frames` | Frame buffers | Tearing |
| --- | --- | --- |
| `DgxDsiOneFrame` | 1 | possible |
| `DgxDsiTwoFrames` | 2 | none, for one more frame of PSRAM |
| `DgxDsiOneFrameAfterScan` | 1 | none for a virtual screen sent to the display and for a large rectangle, at the cost of a wait |

Everything else a program should know about such a display is in
[docs/dsi-usage-en.md](dsi-usage-en.md)
([Russian](dsi-usage-ru.md)): batches and an even frame rate, pieces
that bypass the processor, settings that depend on the board, several
tasks. How the bus is built and what was measured on it is in
[docs/dsi-display-en.md](dsi-display-en.md)
([Russian](dsi-display-ru.md)), and
[examples/dsi_demo](../examples/dsi_demo) is a working program.

A panel on the parallel RGB interface of an ESP32-S3 or an ESP32-S31 has no memory, and
most take no commands: the controller is set up by pins on the panel, so it is
described, not driven. `dgx_rgb_panel_t` holds its size, porches and the
pixel clock its sheet allows, and `dgx_rgb_panel_ek9716_800x480` is the 7-inch
800x480 panel of the Sunton ESP32-8048S070. The bus keeps the frame buffer
in PSRAM, 750 KB for 800x480, and sends it through two bounce buffers in
internal memory; the pixel clock is an argument of `dgx_rgb_init()`, 33 MHz
on that board. The screen turns in all eight orientations and a pixel can
be read back; the last argument of the constructor, `frames`, is one frame
buffer, `DgxRgbOneFrame`, or two, `DgxRgbTwoFrames`. The display is made on
the core that draws. A program that writes to the flash sets
`CONFIG_SPIRAM_XIP_FROM_PSRAM`, or the picture is spoilt while it writes,
and `CONFIG_LCD_RGB_RESTART_IN_VSYNC` is best left off. How it works and
what it costs the processor:
[docs/rgb-display-en.md](rgb-display-en.md)
([Russian](rgb-display-ru.md)).

`dgx_rgb_panel_jd9165_1024x600` is the 7-inch 1024x600 panel of the Guition
JC1060F570C, an ESP32-S31, a JD9165 at 44 MHz. That chip sends the frame
buffer straight from PSRAM: no bounce buffers, and the display may be made
on either core.

`dgx_rgb_panel_st7701_480x480` is the round 2.1-inch 480x480 panel of the
Elecrow CrowPanel 2.1 rotary display, an ESP32-S3, at 16 MHz. Its ST7701S is
set up by commands on three more wires, which the program gives to
`dgx_rgb_init_with()`:
[Panels that take commands](rgb-display-en.md#panels-that-take-commands).

NV3041A is the controller of 4.3-inch 480x272 panels on a QSPI bus, as on
the Guition JC4827W543 (ESP32-S3). The driver has the init commands of that
board's panel, takes 16-bit color only, and starts in upright landscape. It
keeps the backlight off until the panel memory has been cleared, so the noise
the panel shows while it starts is never seen. That board has no reset line
for the panel (`GPIO_NUM_NC`) and its backlight on GPIO1:

```c
dgx_bus_protocols_t *bus = dgx_qspi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_21, GPIO_NUM_48, GPIO_NUM_40,
                                         GPIO_NUM_39, GPIO_NUM_47 /* sclk */, GPIO_NUM_45 /* cs */, 40 * 1000 * 1000);
dgx_screen_t *scr = dgx_nv3041a_init(bus, GPIO_NUM_NC, GPIO_NUM_1, 16, DgxScreenRGB);
```

40 MHz is the limit the datasheet sets for four lines and RGB565, and the
panel of that board works there. To stay within the datasheet, ask for
26666667, which runs at 26.7 MHz: the SPI clock is 80 MHz divided by a whole
number, and one that does not divide evenly is rounded down. 80 MHz garbles
the picture, also with the commands left at 40 or 20 MHz. At 18 bits a frame takes 1.5 times as long as at 16, longer
than the panel takes to show one: 18 bits are for a picture that changes
seldom.

The panel of that board now and then writes a pair of pixels just outside a
window it is sent. On a picture updated in small windows they stay behind as
dots; a picture sent whole from a virtual screen, frame after frame, does not
keep them, so send this panel whole frames. A note on the whole panel, from
how it takes pixels to its TE line, with what was measured and tried:
[docs/nv3041a-en.md](nv3041a-en.md) ([Russian](nv3041a-ru.md)).

ST77916 is the controller of round 360x360 panels, on QSPI as a rule, with
the same commands and pixels on that bus as NV3041A. The driver has the init
table of Arduino_GFX for a 1.5-inch panel, seen right at 40 MHz on a module
marked "TFT 1.53 1.0" with the panel T150XV-C16-04. It takes 16 or 18 bits,
keeps the backlight off until the panel memory is black, as NV3041A does, and
scrolls by its own hardware. An init table belongs to its panel: with the table of
another one the picture comes out as stripes, so a module of another panel
takes its own, see [A panel of your own module](#a-panel-of-your-own-module).

GC9107 is the controller of small panels, with 128x160 pixels of memory. The
driver describes the 0.85-inch 128x128 panel of the M5Stack AtomS3, which lies
32 rows down in that memory, and has the init table of LovyanGFX. The lines of
the AtomS3 are MOSI 21, SCK 17, CS 15, D/C 33, reset 34 and backlight 16. The
AtomS3 drew right at 40 and 80 MHz, at both depths and in all eight
orientations; a fill of the whole screen took 6.7 ms at 40 MHz and 3.4 ms at
80 MHz, both at 16 bits. The board is also made with an ST7735S, which answers
the command 0x04 with 7C 89 or 83 76 where the GC9107 answers 00 91 07; its
panel is a copy of `dgx_panel_st7735`, see [A panel of your own module](#a-panel-of-your-own-module).

ILI9342C and ILI9342E drive 320x240 panels that are landscape by themselves,
such as those of the M5Stack CoreS3 and CoreS3-SE. They draw by the same
commands and are set up by different ones, so each has a constructor. Both init
tables are those of LovyanGFX. Their colors are inverted by INVON, as the
panels of M5Stack need. On the CoreS3 the lines are MOSI 37, SCK 36, CS 3 and
D/C 35. Its reset is behind an AW9523B and its backlight is a supply of an
AXP2101, both on I2C: the program sets these two up first and passes
`GPIO_NUM_NC` for `rst` and `backlight`. GPIO 35 is also the MISO of the SD
card there, so the card and the display take turns with it. A CoreS3-SE, which
has the ILI9342C, drew right at 40 MHz, at both depths and in all eight
orientations, and every pixel read back from the memory of its panel was right;
a fill of the whole screen took 31.4 ms at 16 bits and 47.1 ms at 18 bits. At 80
MHz its screen stays black.

GC9B72 is the controller of round 360x360 panels on SPI, 2.1-inch modules
among them. The driver has the init table of VIEWE's esp_lcd_gc9b72
component, which Arduino_GC9B72 has as well, takes 16 or 18 bits, and keeps
the backlight off until the panel memory is black. A 2.1-inch module with
the pads GND VCC SCL SDA RST DC CS BL SDO TE, on an ESP32-S3 over 20 cm
jumper leads, drew right at 40 and 80 MHz, at both depths and in all eight
orientations; a fill of the whole screen took 26.4 ms at 80 MHz and 16 bits,
the time of its bits on the wire.

The controller writes one kind of window wrong. Split the columns into
pairs, 0 and 1, 2 and 3, 4 and 5 and so on: it is a window one row high
whose pixels fall into exactly three pairs, 5 pixels from any column, 4 from
an odd one or 6 from an even one. Five pixels from column 10 (columns 10 to
14), for one, fall into the pairs 10-11, 12-13 and 14-15. Written on the row
below the window before it, such a window loses some of its pixels or has
them moved sideways. Letters are drawn in such windows, row under row, and
come out ragged. The driver sends such a window as two, of one pair and of
two (`DGX_PANEL_SPLIT_THREE_PAIRS`); the extra window goes for those runs
alone.

ST7796S is the controller of 320x480 panels, often 4-inch modules on SPI.
The driver has the init table that TFT_eSPI, LovyanGFX and Espressif's
esp_lcd_st7796 share, and takes 16 or 18 bits. Its serial interface takes no
other depth: the 24-bit format of the controller is for its 8080 parallel
buses. The datasheet gives a write cycle of 66 ns, about 15 MHz, yet a
module on an ESP32 drew right at 40 MHz on SPI, at both depths and in all
eight orientations.

NV3007 is the controller of 142x428 bar panels on SPI, 2.79-inch modules
among them. The driver has the init table Arduino_GFX has for the 2.79"
module, takes 16 or 18 bits, and keeps the backlight off until the panel
memory is black. Such a module on an ESP32-C3 drew right at 20 MHz on SPI,
at 16 bits and in all eight orientations; a fill of the whole screen took
49 ms there, the time of its bits on the wire. Arduino_GFX has another table
for the controller, of another panel: a module that shows washed-out colors
or stripes with the driver's table takes that one, see
[A panel of your own module](#a-panel-of-your-own-module). The table is in
[examples/nv3007_demo](../examples/nv3007_demo), behind `DEMO_TABLE_MAIN`.

CO5300 is the controller of AMOLED panels on QSPI, round ones among them,
with the same commands and pixels on that bus as NV3041A. It does not draw
every window right: a window one column wide or one row high draws nothing,
and in one whose first and last columns are both odd the rows slip. The
code of its vendors sends only windows from an even column and row to odd
ones, and so does DGX. The screen of `dgx_co5300_init()` keeps its picture in
a 16-bit virtual screen, 434 KB for 466x466, from PSRAM on a board that has
it, and sends what a drawing call has changed widened to whole pairs of
columns and rows, as the monochrome displays send whole pages. A pixel can
be read back, and soft text mixes with what lies under it. What is drawn in
a batch (`dgx_screen_batch_begin()`) goes out once, at its end. A fill on
pairs of columns and rows goes to the panel by its color: on the Waveshare
ESP32-S3-Touch-AMOLED-1.32 at 40 MHz a fill of the whole 466x466 takes
22.3 ms, as long as the pixels take on the wire, and the whole picture sent
from PSRAM takes 22.9 ms. The panel turns the picture by MADCTL in all eight
orientations. A turn sends nothing: the picture in memory is turned with the
screen, so the panel keeps what it shows, as on a panel without memory of
its own. There is no backlight; `dgx_screen_brightness()` sets the
brightness of the panel, 0 to 255. On that board:

```c
dgx_bus_protocols_t *bus = dgx_qspi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_12, GPIO_NUM_13, GPIO_NUM_14,
                                         GPIO_NUM_15, GPIO_NUM_11 /* sclk */, GPIO_NUM_10 /* cs */, 40 * 1000 * 1000);
dgx_screen_t *scr = dgx_co5300_init(bus, GPIO_NUM_8, 16, DgxScreenRGB, DGX_CO5300_466X466);
```

The panel of that board drew right at 80 MHz too, its set-up and commands
included: the whole picture goes in 11.7 ms then, and with `tear_free` the
whole screen at 60 frames a second. 40 MHz is what the code of its vendor
uses; to keep the set-up at it and send the rest at 80, see `init_hz` in
[Bus backends](api-en.md#bus-backends).

With Wi-Fi traffic the DMA kept up with the wire: not one of 42,000 pieces of
pixels was late in 12 s. Yet a program that sent much over Wi-Fi drew slower,
though the drawing ran on core 1 and Wi-Fi on core 0. The flash and the
octal PSRAM of an ESP32-S3 share one bus, so the code of Wi-Fi fetched from
flash makes the picture in PSRAM wait. Settings of ESP-IDF mend it; another
core or a higher priority does not.

The whole screen frame after frame at 80 MHz with `tear_free`, on the
ESP32-S3-Touch-AMOLED-1.32 (ESP32-S3 revision 0.2 at 240 MHz, octal PSRAM at
80 MHz) with ESP-IDF 6.1, the board an access point that sends UDP at 12 to
26 Mbit/s and receives 1 to 4 meanwhile, in the default configuration and with one
setting changed. Without Wi-Fi it is 60 frames a second with each of them.

| Setting | Draws a frame | Sends it | Frames a second |
| --- | --- | --- | --- |
| default: flash in DIO mode, 16 KB of instruction cache, 32 KB of data cache | 4.6 ms | 26.7 ms | 30 |
| the TCP/IP task on core 0 (`CONFIG_LWIP_TCPIP_TASK_AFFINITY_CPU0`) | 4.5 ms | 25.4 ms | 30 |
| flash in QIO mode (`CONFIG_ESPTOOLPY_FLASHMODE_QIO`) | 3.0 to 3.3 ms | 17 to 18 ms | 46 to 49 |
| `CONFIG_SPIRAM_XIP_FROM_PSRAM` | 2.3 ms | 13.6 ms | 60 |
| `CONFIG_ESP32S3_INSTRUCTION_CACHE_32KB` and `CONFIG_ESP32S3_DATA_CACHE_64KB` | 1.6 ms | 13.5 ms | 60 |
| QIO, XIP and the caches together | 1.4 ms | 12.8 ms | 60 |

The caches take 48 KB more of internal memory; XIP takes PSRAM instead, as
much as the program has code and constants.

`CONFIG_ESP32S3_DATA_CACHE_LINE_64B`, a data cache of lines of 64 bytes
instead of 32, takes no memory and draws faster in PSRAM, most of all what
touches few pixels of a row.

A frame of the whole screen on that board at 80 MHz with `tear_free`, without
Wi-Fi, with the two lines of cache: 14 bars that move by 2 pixels a frame.

| What is drawn | 32 bytes, the default | 64 bytes |
| --- | --- | --- |
| everything anew, upright bars | 22.8 ms, 28 frames a second | 20.6 ms, 30 |
| only what changed, upright bars | 11.6 ms, 40 | 9.1 ms, 45 |
| only what changed, bars lying down | 1.1 ms, 60 | 0.8 ms, 60 |

64 KB of data cache, for 32 KB of internal memory, add little to that: 45
frames a second on the second row and 30 on the first.

Sent as they are, frames can tear. The panel shows its memory 60 times a
second, scanning its rows, and a frame written while the scan crosses it
shows partly old and partly new. `dgx_co5300_init_with()` with `tear_free`
set listens to the TE line of the panel, which marks the start of each scan,
and sends every rectangle in the order of the scan, after the scan has
passed it and before the next one comes to it. The 466x466 panel of that
board scans from its bottom edge up, against the rows of the upright screen,
so they are sent from the last. A drawing call waits for that time, up to
one scan: on that board a 340x340 rectangle sent frame after frame keeps its
40 frames a second, and the whole screen goes at 20 instead of 21. With the
axes swapped the rows of the screen lie across the scan, and the screen is
sent as without the line. The rows go through three buffers of 8 KB of DMA
memory. On that board the TE line is GPIO 9:

```c
const dgx_co5300_options_t options = {.tear_free = true, .te = GPIO_NUM_9};
dgx_screen_t *scr = dgx_co5300_init_with(bus, GPIO_NUM_8, 16, DgxScreenRGB, DGX_CO5300_466X466, &options);
```

With `no_copy` the screen keeps no picture and takes no PSRAM. The program
marks what has changed and draws it anew in pieces 16 rows high, each into a
small buffer in internal memory:

```c
const dgx_co5300_options_t options = {.tear_free = true, .te = GPIO_NUM_9, .no_copy = true};
dgx_screen_t *scr = dgx_co5300_init_with(bus, GPIO_NUM_8, 16, DgxScreenRGB, DGX_CO5300_466X466, &options);
dgx_bands_start(scr);

/* for every place that has changed, once a frame */
dgx_bands_mark(scr, x, y, w, h);
if (dgx_bands_begin(scr)) {
    dgx_band_t band;
    while (dgx_bands_next(scr, &band)) draw_picture(&band);
}
```

How to write `draw_picture()` is in
[A picture sent by bands](api-en.md#a-picture-sent-by-bands). This way suits a
program that can draw any part of its picture at any time, from a tree of
widgets or a list of figures. A program that draws over what is already on
the screen needs the screen with a copy.

There are three buffers: one is on the wire, one is ready behind it, one is
being drawn. For 466x466 each is 15 KB. As many as fit lie in the buffer of
the bus: at 80 MHz two of the three, and the screen takes 18 KB more.

With `tear_free` one scan of the panel shows the whole frame, as long as the
frame can be drawn and sent between two scans. For the whole screen at 60 Hz
that is a little under 1 ms of drawing a band. A slower frame is sent as its
pieces are ready, and tears. If the drawing takes longer than that, mark less
of the screen, or use the screen with a copy. How long a frame will take is
told by the frames before, so a single frame may tear too when the drawing
suddenly gets much slower.

Table 1. The whole screen sent by bands frame after frame: a
Waveshare ESP32-S3-Touch-AMOLED-1.32, QSPI at 80 MHz, ESP-IDF 5.5.4, 30 bands
a frame, 4 s a row. Torn scans are counted from the times of the transfers
and of the TE line.

| Drawing a band takes | Frames a second | Torn scans |
| --- | --- | --- |
| 300 µs, without the TE line | 80 | 239 of 241 |
| 300 µs | 60 | none |
| 450 µs | 60 | none |
| 700 µs | 40 | none |
| 850 µs | 30 | none |
| 1200 µs | 26 | 143 of 240 |

With the axes swapped the pieces are 16 columns wide instead of 16 rows high,
so that they lie along the scan, and the frames are timed the same way.

The memory of the controller has 480 columns whatever the panel, and the
rows of the panel. The 466x466 panel of that board lies at column 6 the way
its vendor's examples turn it upright, and at column 8 with the columns
counted the other way; both were measured. The other panels take the
offsets and the upright MADCTL from the code Waveshare and Arduino_GFX have
for their boards.

AXS15231B is the controller of the 320x480 IPS panel of the Guition
JC3248W535, with the touch controller in the same chip, on QSPI with the same
commands and pixels as NV3041A. It stores its picture in blocks of 4x4
pixels. A window that starts or ends inside a block spoils the rest of that
block: rows shifted by 4 pixels and stray points, and the panel ripples
while such windows are written. A window of whole blocks is drawn right at
any place, and so is a whole frame. The screen of `dgx_axs15231b_init()`
keeps its picture in a 16-bit virtual screen, 300 KB, from PSRAM on a board
that has it, and sends what a drawing call has changed widened to whole
blocks of the panel, in pieces of whole rows: a piece that ends inside a row,
the next one going on from there, lands in the wrong place. A pixel can be
read back, and soft text mixes with what lies under it. What is drawn in a
batch goes out once, at its end. Outside a batch every call sends the
rectangle around what it drew, and a line across the screen sends nearly the
whole screen, so draw many figures in a batch or in memory. A fill of whole
blocks goes to the panel by its color: on that board at 40 MHz a fill of the
whole screen takes 16.2 ms, as long as its pixels take on the wire. 80 MHz
garbles the picture on that board, also with the commands left at 40 or
20 MHz, though the datasheet allows writes that fast.

On QSPI the controller mirrors its axes but does not swap them: with the
axes swapped by MADCTL the panel shows a strip at its top and nothing else.
MADCTL stays upright, and the driver lays the picture onto the panel itself
as it sends it, in all eight orientations. A turn sends nothing, as on the
CO5300. The backlight is a line of the board; `dgx_screen_brightness()` is
not supported. On that board:

```c
dgx_bus_protocols_t *bus = dgx_qspi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_21, GPIO_NUM_48, GPIO_NUM_40,
                                         GPIO_NUM_39, GPIO_NUM_47 /* sclk */, GPIO_NUM_45 /* cs */, 40 * 1000 * 1000);
dgx_screen_t *scr = dgx_axs15231b_init(bus, GPIO_NUM_NC, GPIO_NUM_1, 16, DgxScreenRGB, DGX_AXS15231B_320X480);
```

With `no_copy` in `dgx_axs15231b_init_with()` the screen keeps no picture and
takes no PSRAM. The program marks what has changed and draws it anew in
pieces, as on the CO5300 above. With `tear_free` the pieces go out in step
with the scan of the panel, told by its TE line, GPIO 38 on that board:

```c
const dgx_axs15231b_options_t options = {.no_copy = true, .tear_free = true, .te = GPIO_NUM_38};
dgx_screen_t *scr =
    dgx_axs15231b_init_with(bus, GPIO_NUM_NC, GPIO_NUM_1, 16, DgxScreenRGB, DGX_AXS15231B_320X480, &options);
dgx_bands_start(scr);
```

A piece is 16 rows of the panel, or 16 columns of a screen that lies on its
side. There are three buffers of 10 KB, one of them in the buffer of the bus
at 40 MHz. On a screen that is not upright the processor lays each piece as
the panel takes it: 0.07 to 0.1 ms for a piece of 320x16.

Frames a second without tearing on that board at 40 MHz, the whole screen
drawn anew, by the time the program takes to draw one piece:

| Drawing a piece | Upright | Mirrored in both axes | On its side |
| --- | --- | --- | --- |
| up to 0.1 ms | 57 | 57 | 57 |
| 0.45 ms | 57 | 57 | 51 |
| 0.6 ms | 40 | 30 | 30 |
| 0.8 ms | 30 | 30 | 30 |

The pixels of the whole screen take 17.3 ms on the wire, longer than a scan,
so 60 frames a second are reached only when less than the screen changes: a
part of 100x100 pixels goes at 60. A frame that cannot be drawn and sent
between two scans is sent as its pieces are ready, and tears.

The board has no reset line for the panel. The screen with a copy does not
use the TE line, and `tear_free` without `no_copy` is refused. The touch controller answers on
I2C at 0x3B, SDA on GPIO 4 and SCL on GPIO 8. The init sequence is the one
ESPHome has for this board: the vendor registers unlocked, C1h set to 33h,
the registers locked again, sleep out. The memory is cleared to black before
the display is turned on and the backlight comes on.

## Color depths

The depths each driver sets up, in bits a pixel, and the depths its
controller takes over that bus but DGX does not set up, where they are known:

| Controller | Buses | Set up by DGX | Taken by the controller, not set up |
| --- | --- | --- | --- |
| ST7735 | SPI, P8 | 12, 16, 18 | |
| ST7789 | SPI, P8 | 12, 16, 18 | |
| ST7796S | SPI, P8 | 16, 18 | 24, on the 8-bit parallel bus |
| GC9A01 | SPI, P8 | 12, 16, 18 | |
| GC9107 | SPI, P8 | 16, 18 | |
| ILI9341 | SPI, P8 | 16, 18 | |
| ILI9342C, ILI9342E | SPI, P8 | 16, 18 | |
| ST77916 | QSPI, SPI | 16, 18 | |
| GC9B72 | SPI | 16, 18 | |
| CO5300 | QSPI | 16 | |
| AXS15231B | QSPI | 16 | 18 |
| NV3041A | QSPI | 16, 18 | |
| NV3007 | SPI, P8 | 16, 18 | |
| SSD1351 | SPI, P8 | 16, 18 | |
| SSD1322 | P8, SPI | 4: 16 grays | |
| SSD1306, SSD1309, SH1106 | SPI, I2C | 1 | |
| ST7565R, ST7920 | SPI | 1 | |
| SSD1680 | SPI | 8: an ink a pixel, black, white or red | |
| IT8951 | SPI | 4: 16 grays | |
| JD9165, JD9365, ST7701S | DSI | 16, 24 | |
| an RGB panel | RGB | 16 | |
| the window on the computer | none | 16, 18; 24 with `no_bus` | |
| a virtual screen | none | 1, 4, 8, 12, 16, 18, 24, 32 | |

An empty cell in the last column means that the datasheet of the controller
was not checked for more, not that there is none. 24 bits come only over
MIPI-DSI: no panel DGX drives on SPI, QSPI or the parallel bus has them set
up. Of the 18-bit depths, only those of the ST77916 and the NV3041A, both
on QSPI, and of the ST7796S and the GC9B72 on SPI have been seen on a panel; see [docs/18-bit-pixels-en.md](18-bit-pixels-en.md).

## A panel of your own module

ST7735, ST7789, ST7796S, ILI9341, ILI9342, GC9A01, GC9107, GC9B72, NV3041A, NV3007 and ST77916 are
descriptions of their panels, `dgx_panel_t` of [include/drivers/dgx_panel.h](../include/drivers/dgx_panel.h),
and their constructors make a screen of one with `dgx_panel_init()`. Their
headers have them under the names `dgx_panel_st7735`, `dgx_panel_st7735_80x160`, `dgx_panel_st7789_240x240`,
`dgx_panel_st7789_240x320`, `dgx_panel_st7789_76x284`, `dgx_panel_st7789_135x240`, `dgx_panel_st7796s`, `dgx_panel_ili9341`, `dgx_panel_ili9342c`,
`dgx_panel_ili9342e`, `dgx_panel_gc9a01`, `dgx_panel_gc9107`,
`dgx_panel_gc9b72`, `dgx_panel_nv3041a`, `dgx_panel_nv3007_142x428` and `dgx_panel_st77916`. A module of another panel is a
copy of one with what the module has otherwise: the size of its panel and
where the panel lies in the memory of the controller, the table of commands
of its maker. For a panel of 240x280 that lies 20 rows down in the 240x320 of
an ST7789:

```c
static dgx_panel_t panel; /* kept by its pointer: it lives as long as the screen */
panel               = dgx_panel_st7789_240x320;
panel.height        = 280;
panel.memory_height = 320;
panel.y_offset      = 20;
dgx_screen_t *scr = dgx_panel_init(bus, rst, GPIO_NUM_NC, 16, DgxScreenRGB, &panel);
```

Turned or mirrored, the window follows the panel: with the rows going up it
lies 20 rows up from the end of the memory.

The other kind of the 0.96" ST7735 module, which Adafruit starts as
`INITR_MINI160x80_PLUGIN`, has its controller set for 132x162, the panel
26 columns and 1 row into it, and needs its colors inverted. The table
`on` goes after the screen is filled with black, with
`DGX_PANEL_CLEAR_FIRST`, and takes the INVON:

```c
static const dgx_lcd_init_cmd_t invert[] = {{0x21, 0, 0, 0, {0}}, {0, 0, 0xff, 0, {0}}}; /* INVON, the end */
static dgx_panel_t panel;
panel               = dgx_panel_st7735_80x160;
panel.memory_width  = 132;
panel.memory_height = 162;
panel.x_offset      = 26;
panel.y_offset      = 1;
panel.flags        |= DGX_PANEL_CLEAR_FIRST;
panel.on            = invert;
dgx_screen_t *scr = dgx_panel_init(bus, rst, GPIO_NUM_NC, 16, DgxScreenBGR, &panel);
```

No module of this kind has been tried. `dgx_screen_orientation()` and
`dgx_screen_backlight()` work for every such screen. A table of the maker
gives MADCTL and COLMOD `dgx_panel_adj_madctl` and `dgx_panel_adj_colmod`
as their adjust functions, so that they follow the order of colors and the
depth of the screen. A depth is set up where its COLMOD in `colmod` is not 0.
A controller with a COLMOD of 0 for a depth it takes, as the NV3041A has for
RGB666, names the depths set up in `depths` instead:
`DGX_PANEL_DEPTH_16 | DGX_PANEL_DEPTH_18`.

An AtomS3 with an ST7735S has the panel upside down in a memory of 132x132, 2
columns and 3 rows from its corner, and needs its colors inverted, by the same
table `invert`:

```c
panel               = dgx_panel_st7735;
panel.height        = 128;
panel.memory_width  = 132;
panel.memory_height = 132;
panel.x_offset      = 2;
panel.y_offset      = 3;
panel.madctl        = 0xC8; /* MY, MX and BGR */
panel.flags        |= DGX_PANEL_CLEAR_FIRST;
panel.on            = invert;
dgx_screen_t *scr = dgx_panel_init(bus, GPIO_NUM_34, GPIO_NUM_16, 16, DgxScreenRGB, &panel);
```

For SSD1306, pick a geometry from `dgx_ssd1306_resolution_t`: `DGX_SSD1306_128X32`,
`DGX_SSD1306_128X64`, `DGX_SSD1306_96X16`, `DGX_SSD1306_64X48` or `DGX_SSD1306_72X40`.
The 0.42" panel of 72x40 has nothing at the IREF pin of its controller, so
its driver turns on the current reference inside the controller, command
`0xAD 0x30`, as u8g2 does for it: without that the picture is dim and the
contrast changes nothing.

SSD1309 is the controller of the larger modules, 2.42 inches as a rule. It
takes the commands of the SSD1306 but has no charge pump, so its constructor
has no supply argument: `dgx_ssd1309_init(bus, rst, DGX_SSD1309_128X64)`, or
`DGX_SSD1309_128X32`. The init commands are those of the u8g2 driver. Some
modules wire the first column of the panel to segment 2 of the controller
and show the picture shifted right by two pixels: tell the driver with
`dgx_ssd1309_column_offset(scr, 2)`.

SSD1322 is the 16-gray OLED controller of the 256x64 modules (Newhaven
NHD-3.12-25664 and the 3.12" clones): `dgx_ssd1322_init(bus, rst,
DGX_SSD1322_256X64)`. Other modules wire their panel to other parts of its memory:
`DGX_SSD1322_256X64_ZJY`, `DGX_SSD1322_240X128`, `DGX_SSD1322_240X128_TOPWIN` and
`DGX_SSD1322_128X64` (Newhaven NHD-2.7-12864WDW3); their settings come from u8g2
and have not been tried on a module. The controller writes its memory in
groups of four pixels, so the driver keeps the picture in a 4-bit virtual
screen (8 KB for 256x64) and sends what has changed. A color is a gray level, 0 (dark) to 15 (bright), in the high
nibble: `15 << 4`, and `dgx_screen_rgb(scr, r, g, b)` gives the level of
the brightness of a color so. On the 8-bit parallel bus the controller needs a write
cycle of 300 ns or longer, a clock of 3.3 MHz at most. The picture is turned
by `dgx_screen_orientation()` in software, as on the ST7920; brightness is
set by `dgx_ssd1322_contrast()` (0..255) and `dgx_ssd1322_brightness()`
(0..15), the gray levels by `dgx_ssd1322_grayscale(scr, levels)` (16 values,
each above the one before and none above 180), and
`dgx_ssd1322_display_mode()` turns the whole panel off, fully on, or inverts
it: `DGX_SSD1322_MODE_ALL_OFF`, `DGX_SSD1322_MODE_ALL_ON`,
`DGX_SSD1322_MODE_INVERSE`, and `DGX_SSD1322_MODE_NORMAL` back.

SH1106 is what most 1.3-inch 128x64 modules have, and they are often sold
as SSD1306. The two are easy to confuse and easy to tell apart: an SH1106
under the SSD1306 driver shows garbage in the top eight rows and nothing
below, because it does not know the addressing commands of the SSD1306 and
takes the whole picture into one page. It has 132 segments and the page
addressing mode only, so the driver sends a changed rectangle page by page,
each with its own address. `dgx_sh1106_init(bus, rst, DGX_SH1106_128X64)` or
`DGX_SH1106_64X32`, the 0.42-inch panel. The panel takes a run of the segments:
from segment 2 for 128 columns and from 32 for 64, as u8g2 has it; if a
module of yours shows a blank stripe at an edge, pass the segment of its
first column to `dgx_sh1106_column_offset()`. The init commands are those
of the u8g2 driver written for the controller after its datasheet.

SSD1680 is the controller of the e-paper modules of black, white and red:
`dgx_ssd1680_init(bus, rst, busy, DGX_SSD1680_128X296_BWR)` for the 2.9" module
of WeAct Studio, seen right on a module, or `DGX_SSD1680_122X250_BWR` for its
2.13" one, not tried. The driver keeps the picture as the controller takes
it, two planes of a bit a pixel, 9.5 KB for the 2.9", and drawing changes
only that. `dgx_ssd1680_refresh()` sends it and has the panel change: all of
it, flashing several times, in about 20 s on the 2.9" at room temperature;
the panel has no fast refresh of a part. `dgx_ssd1680_busy()` is true until
the panel has changed, and the next call of the driver waits for that. A
color is an ink, a byte a pixel: `DGX_BWR_BLACK`, `DGX_BWR_WHITE` or
`DGX_BWR_RED` of `dgx_bits.h`, and `dgx_rgb_to_bwr()` gives the nearest of
them, so `DGX_RED(dgx_rgb_to_bwr)` and the other colors of `dgx_colors.h`
work, and so does `dgx_screen_rgb()`. The calls common to all displays,
`dgx_screen_refresh()` and `dgx_screen_busy()`, do the same as the two of
the driver. Inks do not mix: a font of soft edges is drawn with `DGX_FONT_MONO`.
BUSY has to be wired. With the reset line the controller sleeps between
refreshes; without it, it never sleeps, for only a reset wakes it. The
panel keeps the picture with no power; its maker tests it with a refresh
every 150 s, and more often than every few minutes wears it.
[examples/ssd1680_demo](../examples/ssd1680_demo) is a working program.

IT8951 is the controller of larger e-paper panels of 16 grays, with memory
of its own; the M5Paper has one with a panel of 960x540. It has no D/C line:
the bus is one of `dgx_spi_init()` with `GPIO_NUM_NC` for D/C, and with
MISO, for the driver reads from the controller the size of the panel and the
end of a refresh. `dgx_it8951_init(bus, rst, hrdy)` takes the HRDY line of
the controller, which has to be wired, and the reset line, which the M5Paper
does not have. Turn the power of the panel on first. The controller takes 20
MHz, writing and reading.

The driver keeps the picture in a 4-bit virtual screen, 260 KB for 960x540,
so the board has to have PSRAM. A color is a gray, 0 (black) to 15 (white),
in the high nibble: `15 << 4`; `dgx_screen_rgb()` gives the gray of a color,
and soft fonts, pens and figures mix their edges. A new screen is white.

Drawing changes only the picture. `dgx_it8951_refresh(scr, mode)` sends the
rectangle around what was drawn since the last refresh, and the panel starts
to change; `dgx_it8951_refresh_area()` does it for a rectangle of the
program's choice.

| Mode | Grays | On the M5Paper | For |
| --- | --- | --- | --- |
| `DGX_IT8951_GC16` | 16 | 0.47 s, the area flashes | pictures; leaves the least of the picture before |
| `DGX_IT8951_GL16` | 16 | 0.47 s | text on white |
| `DGX_IT8951_DU4` | 4 | 0.31 s | menus, text with soft edges |
| `DGX_IT8951_DU` | black and white | 0.25 s | input, a clock |
| `DGX_IT8951_A2` | black and white | 0.15 s | fast changes; leaves the most of the picture before |

Table 2. The modes of a refresh of an IT8951, with the time an M5Paper takes
for the whole panel at room temperature; a small area takes nearly as long.

A mode of fewer grays shows those of the picture rounded to its own. The
picture keeps them, and the next `dgx_it8951_refresh()` in a mode of 16
grays shows them. A2 takes the panel only from black and white: show the
area by DU or GC16 in black and white before the first A2. After a number of
fast refreshes, one of the whole screen in GC16 clears the traces.

Sending comes before the change: 105 ms for all of 960x540 at 20 MHz, less
for a part. DU and A2 are sent at a bit a pixel, in a quarter of that time,
when the area begins and ends at multiples of 32 pixels across the panel,
the side of 960. The controller goes from grays to a bit a pixel and back
only while nothing changes, so a refresh that needs the other one waits.

`dgx_it8951_refresh()` returns once the picture is sent, and
`dgx_it8951_busy()` is true until the panel has changed. Up to 16 areas that
do not overlap change at once; one over an area still changing waits until
the panel has finished. Drawing never waits. `dgx_screen_refresh()`, the
call common to all displays, is a refresh in GC16, and `dgx_screen_busy()`
the same as `dgx_it8951_busy()`.

`dgx_it8951_clear()` makes the panel white whatever it shows, in 1.4 s: call
it when the power of the panel has been off, for the controller does not
know then what is on it. `dgx_it8951_sleep()` puts the controller to sleep;
the next refresh wakes it in 5 ms. The voltage VCOM of the panel is left as
the controller has it.
[examples/it8951_demo](../examples/it8951_demo) is a working program.

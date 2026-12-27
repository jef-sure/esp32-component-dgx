# A Parallel RGB Display in DGX

[Русская версия](rgb-display-ru.md)

How DGX drives a display on the parallel RGB interface of an ESP32-S3 or an
ESP32-S31, what a program has to set for it, and what was measured on the
boards. An ESP32-S31 sends the frame without bounce buffers: what differs
there is in [The ESP32-S31](#the-esp32-s31), the rest is told of the
ESP32-S3. The bus is `src/bus/rgb_esp32.c`, the panel `src/drivers/rgb_panel.c`,
the frame buffer core `src/bus/fb_area.c`, shared with the MIPI-DSI bus.

## The calls

A program makes the bus with the pins of the board and the pixel clock, and
the screen with a description of the panel:

```c
static const dgx_rgb_pins_t pins = {
    .pclk = GPIO_NUM_42, .hsync = GPIO_NUM_39, .vsync = GPIO_NUM_40, .de = GPIO_NUM_41, .disp = GPIO_NUM_NC,
    /* D0..D15: blue from its lowest bit, then green, then red */
    .data = {GPIO_NUM_15, GPIO_NUM_7, GPIO_NUM_6, GPIO_NUM_5, GPIO_NUM_4, GPIO_NUM_9, GPIO_NUM_46, GPIO_NUM_3, GPIO_NUM_8, GPIO_NUM_16,
             GPIO_NUM_1, GPIO_NUM_14, GPIO_NUM_21, GPIO_NUM_47, GPIO_NUM_48, GPIO_NUM_45},
};
dgx_bus_protocols_t *bus = dgx_rgb_init(&pins, 33000000);
dgx_screen_t *lcd = dgx_rgb_panel_init(bus, GPIO_NUM_NC, GPIO_NUM_2, 16, DgxScreenRGB, &dgx_rgb_panel_ek9716_800x480, DgxRgbTwoFrames);
```

These are the pins of a Sunton ESP32-8048S070. The pixel clock belongs to
the bus because it is the board's: the panel allows a range, and the board
holds what its PSRAM can feed while the program draws.

Most RGB panels take no commands. Their controller (EK9716, ST7262, ILI6122
and the like) is set up by pins on the panel, and a program sees only the size
and the timing. Those that do are in
[Panels that take commands](#panels-that-take-commands). So there is no driver per controller: a panel is a
`dgx_rgb_panel_t`, with its size, porches, sync levels and the pixel clock
its sheet allows. Another panel is another description. When the clock of
the bus lies outside that range, the log says so once and the display
starts anyway.

The last argument is one frame buffer, `DgxRgbOneFrame`, or two,
`DgxRgbTwoFrames`. The screen is turned by the bus in all eight
orientations, `dgx_screen_orientation()`, and `dgx_screen_backlight()`
switches the backlight line. A pixel can be read back. Color is 16-bit
only: the bus has the 16 lines of RGB565.

## Panels that take commands

An ST7701S shows nothing until it has been set up by a table of commands. It
takes them on three wires of their own, CS, SCK and SDA, which the sheets call
a 3-line SPI: there is no D/C line, and every word is nine bits, the first of
them 0 for a command and 1 for a parameter. The program gives the wires to
the bus, and the description of the panel has the table. This is the round
2.1-inch panel of the Elecrow CrowPanel 2.1 rotary display:

```c
static const dgx_rgb_pins_t pins = {
    .pclk = GPIO_NUM_41, .hsync = GPIO_NUM_15, .vsync = GPIO_NUM_7, .de = GPIO_NUM_40, .disp = GPIO_NUM_NC,
    .data = {GPIO_NUM_5, GPIO_NUM_45, GPIO_NUM_48, GPIO_NUM_47, GPIO_NUM_21, GPIO_NUM_14, GPIO_NUM_13, GPIO_NUM_12, GPIO_NUM_11, GPIO_NUM_10,
             GPIO_NUM_9, GPIO_NUM_46, GPIO_NUM_3, GPIO_NUM_8, GPIO_NUM_18, GPIO_NUM_17},
};
dgx_bus_protocols_t *bus = dgx_rgb_init_with(&pins, 16000000, &(dgx_rgb_options_t){
    .spi = &(dgx_rgb_spi_pins_t){.cs = GPIO_NUM_16, .sck = GPIO_NUM_2, .sda = GPIO_NUM_1},
});
dgx_screen_t *lcd = dgx_rgb_panel_init(bus, GPIO_NUM_NC, GPIO_NUM_6, 16, DgxScreenRGB, &dgx_rgb_panel_st7701_480x480, DgxRgbTwoFrames);
```

The processor sets the levels of the three wires itself, so they may be any
GPIOs and no SPI host is taken. The table goes before the first frame. After
it the wires are used by `dgx_screen_display()` alone, which turns the picture
off and on; a panel with no commands returns `ESP_ERR_NOT_SUPPORTED` there.
A panel with a table on a bus without the wires is refused, and the log says
what is missing.

The size and the controller do not tell the table: the voltages, the gamma
and the order of the rows are of the panel. The one of
`dgx_rgb_panel_st7701_480x480` is of the P021B002 on that board, and another
480x480 panel with an ST7701S may want its own. A program can describe its
panel itself, with the table and the timing from the maker's example:

```c
#include "drivers/rgb_panel.h"

static const dgx_lcd_init_cmd_t my_commands[] = {
    {0xFF, 0, 5, 0, {0x77, 0x01, 0x00, 0x00, 0x10}}, // bank 0
    /* ... */
    {0x11, 0, 0, 120, {0}}, // sleep out
    {0x29, 0, 0, 20, {0}},  // display on
    {0, 0, 0xff, 0, {0}}    // the end
};
static const dgx_rgb_panel_t my_panel = {
    .name  = "ST7701 480x854",
    .video = {.width = 480, .height = 854, /* the timing */},
    .init  = my_commands,
};
```

Table 1. The Elecrow CrowPanel 2.1 rotary display.

| | |
| --- | --- |
| Chip | ESP32-S3R8, 16 MB of flash, 8 MB of octal PSRAM at 80 MHz |
| Panel | P021B002, 2.1 inches, round, 480x480, IPS, an ST7701S |
| Timing | rows and frames: sync 4, back porch 20, front porch 10; 514 x 514 clocks a frame; data on the rising edge |
| Pixel clock | the sheet of the panel allows up to 30 MHz; the maker's demo runs 12, 45 frames a second; 16 MHz are 60 |
| Power and reset | bit 3, on when low, and bit 4 of a PCF8574 at 0x21 on I2C, SDA 38 and SCL 39 |
| Backlight | GPIO 6, on when high |
| USB | the chip's own, through the connector "USB 5V IN" |

The power and the reset of this panel are not on GPIOs. Bit 3 of the PCF8574
drives a P-channel transistor that feeds the panel: low turns the power on,
and after power-up all bits are high. The program sets bits 3 and 4 low,
sets bit 4 high after 20 ms, waits 120 ms more and leaves bit 3 low, all
before `dgx_rgb_panel_init()`, which gets `GPIO_NUM_NC`.

The panel takes 30 MHz as well, but a higher clock leaves less for drawing.
Counted on the board with IDF 5.5.4 and two frame buffers, a program drawing
bars in a 480x240 virtual screen and sending it to the display:

| Pixel clock | Frames a second | Copies, of a core | Pictures drawn a second |
| --- | --- | --- | --- |
| 16 MHz | 60.5 | 8% | 40 |
| 30 MHz | 113.6 | 42% | 27 |

With two frame buffers a frame changes whole at either clock.

## How the bus works

The panel has no memory: the LCD peripheral sends it the picture all the
time, about 60 times a second. The frame buffer, 750 KB for 800x480, lies in
PSRAM. The GDMA does not read it there. It sends from two bounce buffers in
internal memory, 10 rows each (`CONFIG_DGX_RGB_BOUNCE_ROWS`), and whenever
it has sent one, an interrupt of the bus copies the next 10 rows of the
frame buffer into it while the other one is sent.

That copy reads the frame buffer through the cache, so whatever the
processor has drawn is seen without being written back to PSRAM first. A
batch needs nothing done at its end. After each copy the bus asks the cache
to load the rows of the next one, as esp_lcd does with a frame buffer of its
own: the cache reads them from PSRAM meanwhile, and the next copy reads the
cache.

The panel takes RGB565 with the low byte first. DGX keeps a pixel with the
high byte first. The LCD peripheral has a bit that exchanges the two bytes
as it sends them (`lcd_byte_order`); the driver of IDF does not use it. The
bus sets it, so the frame buffer keeps pixels as DGX does, and the rows of a
virtual screen are copied into it as they lie, with no work per pixel.

A pixel, a rectangle and a window are written straight into the frame
buffer by `fb_area`, which also does the orientation. With two frame
buffers the copy reads one and drawing goes into the other. Where a frame
begins, the copy takes the one it was last told to: the two change places
there, between two frames. What the one drawn into lacks of the other is
kept in tiles of 32x4 pixels and copied by the processor, by the same cores
as on a MIPI-DSI display.

## What a program sets

Four things are the program's and not the bus's, because they concern the
whole program.

**The display is made on the core that draws.** The interrupt of the copy
runs on the core that made the display; it then stops the drawing while it
copies, and the copy has PSRAM to itself. Made on the other core, the copy
ran beside the drawing, both in PSRAM, and took twice as long: at 33 MHz it
could not keep up, and the picture shook up and down.

**At 33 MHz the other core keeps off PSRAM.** What the other core does in
PSRAM slows the copy just as drawing there does. A bench that copied PSRAM
to PSRAM on the other core, 18 MB a second, broke the picture at 33 MHz even
with the display on the drawing core. Table 2 gives the clocks that hold.

Table 2. Whether the bus keeps up, by pixel clock and by what the other core
does: no copy starts after the panel has begun to send its bounce buffer.
Two frame buffers, the rows of each copy brought into the cache before it.

| Pixel clock, MHz | 33 | 28 | 24 | 20 | 16 |
| --- | --- | --- | --- | --- | --- |
| The display on the core that draws | yes | yes | yes | yes | yes |
| The display on the other core, the drawing beside it | no | no | no | yes | yes |
| The display on the core that draws, the other core copying in PSRAM | no | no | yes | yes | yes |

The second row was seen on the Sunton ESP32-8048S070 at 33, 24, 20 and
16 MHz: the bars shook at 33 MHz, at 24 MHz only the lowest line of text
moved, and at 20 and 16 MHz the picture was steady.

**A program that writes to the flash sets `CONFIG_SPIRAM_XIP_FROM_PSRAM`.**
In menuconfig it is Component config > ESP PSRAM > SPI RAM config >
"Enable Executable in place from (XiP) from PSRAM feature". Without it, for
every write to the flash IDF turns the cache off, holds every interrupt not
made with `ESP_INTR_FLAG_IRAM`, and stops the other core. The copy reads the
frame buffer through that cache, so the panel gets no new rows: on the
board writing to NVS stopped the copies for up to 38 ms at a time, the
frames fell from 59.5 to 46–48 a second, and the picture jumped up and down
while the writes went on. An interrupt made with that flag would not help: with the
cache off PSRAM cannot be read at all.

With the option the code and the constants of the program are copied from
the flash to PSRAM at start, and IDF keeps the cache on while the flash is
written. On the board, with about 27 writes to NVS a second, Wi-Fi scanning
all the while, or both, the longest time between two copies was 367 µs
against 320, and the picture stayed steady. DGX does not set it, because it
costs PSRAM: the code and the constants take their size again there. A
program for the board with DGX, Wi-Fi and NVS has 600 KB of code and 110 KB
of constants, about 0.75 MB in pages of 64 KB, as much as one frame buffer
of 800x480. With 8 MB of PSRAM that does not matter; with 2 MB two frame
buffers no longer fit. Pictures and fonts kept as constants are copied too.
A partition mapped with `esp_partition_mmap()` stays in the flash, and with
the cache no longer turned off nothing keeps a program from reading it
while the flash is written; IDF does not say such a read is safe. DGX maps
no partitions. menuconfig says so under the RGB option of DGX while the
option is off.

**`CONFIG_LCD_RGB_RESTART_IN_VSYNC` is best left off.** In menuconfig it is
Component config > ESP-Driver:LCD Controller Configurations > "Always
restart RGB LCD transmission in VSYNC". With it, up to IDF 5.5.6, 6.0.3
and 6.1, esp_lcd starts every frame from the first bounce buffer but goes
on counting which buffer to fill as before. A copy that comes more than a
period late merges two of its events into one, and from then on every copy
goes into the buffer the panel is sending: the start of every band of 10
rows shows what was there before, and the picture keeps short stripes until
the display is made again. Without the option esp_lcd counts anew at every
frame and mends itself there. Table 3 shows it on the board.

Table 3. The copies that went into the bounce buffer being sent, out of
about 8570 in three seconds of a still picture right after a phase whose
copies came late, and the three seconds after that. An ESP32-S3 with the
bus at 33 MHz, IDF 5.5.4.

| `CONFIG_LCD_RGB_RESTART_IN_VSYNC` | The first three seconds | The next three |
| --- | ---: | ---: |
| set | 8568 | 8573 |
| not set | 1 | 0 |

IDF 6.1.1 counts anew at every frame with the option too, and so do the
release branches of 5.5 and 6.0 after 5.5.6 and 6.0.3, so their next
versions will. The bus warns in the log
when the option is set with an IDF that does not, and menuconfig shows a
line under the RGB option of DGX while it is set.

## The board, and how it was checked

The bus was made for the Sunton ESP32-8048S070 and checked on one by a
contributor, by eye and by the log of its serial port. The facts below are
from the maker's archive and its schematic V1.1.

Table 4. The Sunton ESP32-8048S070.

| | |
| --- | --- |
| Module | ESP32-S3-WROOM-1, 16 MB of flash, 8 MB of octal PSRAM at 80 MHz, 240 MHz |
| Panel | JC8048B070N, 7 inches, 800x480, TN, an EK9716 in DE mode |
| Timing | rows: sync 30, back porch 16, front porch 210; frames: sync 13, back porch 10, front porch 22; 1056 x 525 clocks a frame; data on the falling edge |
| Pixel clock | the sheet of the panel asks for 29 to 38 MHz; the maker's demos run 12 and 16 |
| Data lines | blue 15, 7, 6, 5, 4; green 9, 46, 3, 8, 16, 1; red 14, 21, 47, 48, 45, each from its lowest bit; the lowest bits of each color on the panel are grounded |
| Sync | PCLK 42, HSYNC 39, VSYNC 40, DE 41; no reset line, no DISP line |
| Backlight | GPIO 2, the enable of a boost converter, on when high |
| USB | through a CH340 to UART0; the S3's own USB pins carry the I2C of the touch controller |

The board was run with IDF 5.5.4 and 6.1, the data cache at 64 KB with lines
of 64 bytes.

What can be counted was also measured on a Guition JC4827W543, an
ESP32-S3R8 with 8 MB of octal PSRAM in the chip: there the bus runs with all
its pins unset, so the LCD peripheral sends the frames of the same panel
into nothing, and the copies and their counters run as on the Sunton
board. The numbers of the two boards agree to the unit; the picture is the
Sunton's alone.

## Three ways to send the frame

Before the bus, a bench swept the pixel clock from 12 to 33 MHz in three
setups: at every clock four seconds of a still picture, then five seconds
with the processor drawing bars into the frame buffer as fast as it could.

Table 5. What the screen showed, by setup and pixel clock.

| Setup | Still picture | While drawing |
| --- | --- | --- |
| The GDMA reads the frame buffer from PSRAM, no bounce buffers | steady at every clock up to 33 MHz | jerks sideways at 12 and 14 MHz, slants at 16, loses sync from 18 on, worse as the clock rises |
| Bounce buffers filled by the driver of IDF, with `bb_invalidate_cache` | steady | steady up to 16 MHz, a single break at 18, unsteady from 20 |
| Bounce buffers filled by the bus | steady up to 33 MHz | steady up to 33 MHz |

Without bounce buffers the panel waits for PSRAM whenever the processor
uses it, and there is no clock low enough for that; this is also how
LovyanGFX 1.2.7 sends the frame. `bb_invalidate_cache` makes the driver of IDF
drop the lines of the cache it has copied from; a line the processor has
written and not yet written back is dropped with them, and the picture
loses it. The bus does not use the flag. The board holds 33 MHz,
59.5 frames a second, where the maker runs 16.

The panel takes more: at 35 MHz the board showed 63 frames a second, at
38 MHz, the top of the sheet, 68.5, with a steady picture both still and
while drawing.

## What the copy costs

The copy into the bounce buffers is the work of the processor, an
interrupt on the core that made the display. Without the rows brought into
the cache before it, the copy read them from PSRAM as it went, and at
33 MHz took half of that core; with them it reads the cache.

Table 6. The share of the core that made the display the copies take, with
the picture still and while the processor draws bars into it as fast as it
can, without the rows brought into the cache before each copy and with
them. The display on the core that draws, two frame buffers, the Guition
JC4827W543.

| Pixel clock, MHz | Frames a second | Still, before | Still, now | Drawing, before | Drawing, now |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 33 | 59.5 | 51% | 12% | 60% | 30% |
| 28 | 50.5 | 44% | 10% | 53% | 17% |
| 24 | 43.2 | 37% | 8% | 44% | 11% |
| 20 | 36.2 | 31% | 7% | 37% | 8% |
| 16 | 29.0 | 25% | 5% | 37% | 6% |

On the Sunton board at 33 MHz the same: 52% and 61% before, 12% and 29%
now. An hour on the Guition board at 33 MHz, the picture still and bars by
turns, gave no copy later than 338 µs after the one before, against 320,
and the free memory did not change.

## Two frame buffers

With one frame buffer a moving picture may tear, unless it is sent by bands
(the next section): drawing goes into the
frame being sent. With two it does not, and the bars on the board ran even;
in exchange a picture waits for the frame that shows it. At 33 MHz a band of
800x160 put from a virtual screen went 35 times a second with one frame
buffer and 29 with two, and the picture of colors took 77 ms and 96 ms. The
second frame buffer takes another 750 KB of PSRAM.

## One frame buffer and no tearing

A picture sent by bands, [include/dgx_bands.h](../include/dgx_bands.h),
goes into one frame buffer behind the scan: DGX copies a piece as soon as the
rows it goes to have been read for the panel, and all the pieces of a frame
are there before the next pass comes to them. So a pass shows the whole
frame, and the second frame buffer, 450 KB for 480x480, is not needed. The
program asks for `DgxRgbOneFrame` and calls `dgx_bands_start()`; there is
nothing else to set. How to draw by bands is in
[A picture sent by bands](api-en.md#a-picture-sent-by-bands).

A frame has a little less than two passes of the scan to be drawn and copied
in; one that takes longer tears.

An Elecrow CrowPanel 2.1" (ESP32-S3, 480x480, 16 MHz, 60.6 passes a second,
the bus with bounce buffers of 10 rows), ESP-IDF 5.5.4, the display and the
drawing on the same core, 2.5 s a row. Torn passes are counted by the
interrupt of the bus from what it copies for the panel:

| What changes | Drawing a band of 16 rows takes | Frames a second | Torn passes |
| --- | --- | --- | --- |
| Figures: a bar of 40x300 and a circle | 0.04 ms, the part of it that changes | 60.6 | none |
| The whole screen | up to 0.45 ms | 60.6 | none |
| The whole screen | 0.5 ms | 40 | none |
| The whole screen | 0.55 to 0.65 ms | 30 | none |
| The whole screen | 0.7 ms | 30 | 1 of 152 |
| The whole screen, two frame buffers | up to 0.35 ms | 30 | none |

One frame buffer is the faster here because of the cache. The rows the bus
has just read are still in it, and a pixel written there right behind the
scan takes 8 ns; 1.5 ms later it takes 50 ns.

The same holds in all eight orientations: with 0.25 ms a band the whole screen
went at 60.6 frames a second in each, with no torn pass. A mirrored or turned
picture takes longer to copy, 17 to 29 ns a pixel, so its frames begin to fall
behind sooner: at 0.3 ms a turned screen is at the edge, and goes at 60 or 45
frames a second by where the linker has put the program in the flash.

An ESP32-S31 has no bounce buffers, and DGX does not know which rows its GDMA
has read: there the pieces go out as they are ready, and two frame buffers
are what keeps a picture from tearing.

## The counters

`dgx_rgb_counters()` gives what the copies have cost since the bus started:
frames, copies, the time of all copies and the longest, the period a copy
has, and the longest time between two copies. Read a second apart, the time
of the copies against the second is the share of the core, and against
copies times the period the share of its time a copy takes. The two
longest are of the time since the last reading.

The longest time between two copies says whether the bus keeps up. A copy
reads the cache faster than the panel sends, so it may start late as long
as it starts before the panel reaches its buffer: up to two periods between
two copies. On the board, with the display on the other core, the longest
time was 967 to 992 µs against 320 at 33 MHz, and the picture shook; 987
against 440 at 24 MHz, where only the lowest line of text moved; 655 against
528 at 20 MHz and 670 against 660 at 16 MHz, both steady.

## The bench and the advice

`dgx_rgb_bench(bus, &bench)` finds the highest pixel clock at which the bus
keeps up on the board at hand, with whatever else the program runs. It
starts from the top of what the panel allows and goes down by an eighth at
a time, eight clocks at most, until one holds by the counters: at each,
half a second with nothing drawn, then a second of filling and copying as
fast as it can in PSRAM of its own, two buffers of a third of the panel,
from the core it is called on. The picture on the screen does not change.
It is called from the task that draws, and what the other tasks of the
program do meanwhile, on either core, is measured with it. At the end the
bus runs at its own clock again.

`dgx_rgb_advise(&bench)` gives the clock that held, to give
`dgx_rgb_init()` at the next start; the structure is flat, to be kept in
NVS. `dgx_rgb_bench_text()` says the rest in words: on which core to make
the display, the work of the other core in PSRAM, XIP off, a restart that
keeps on counting. The bench logs both.

A program measures once and keeps what the bench found. At the first start
it makes the display at a clock low enough for any setup, starts the rest
of its work, since the bench measures with it, runs the bench from the
task that draws, keeps the result in NVS and starts again: the clock is
given to `dgx_rgb_init()` only. Later starts find the result there and
make the display at the clock it advises.

```c
#include "esp_system.h"
#include "nvs.h"
#include "nvs_flash.h"

/* what the bench found at an earlier start, when it was for this panel */
static bool rgb_bench_kept(dgx_rgb_bench_t *bench)
{
    nvs_handle_t nvs;
    size_t       size = sizeof(*bench);
    if (nvs_open("dgx", NVS_READONLY, &nvs) != ESP_OK) return false;
    const bool found = nvs_get_blob(nvs, "rgb_bench", bench, &size) == ESP_OK && size == sizeof(*bench);
    nvs_close(nvs);
    return found && bench->version == DGX_RGB_BENCH_VERSION && bench->size == sizeof(*bench) &&
           bench->width == dgx_rgb_panel_ek9716_800x480.video.width && bench->height == dgx_rgb_panel_ek9716_800x480.video.height;
}

static void rgb_bench_keep(const dgx_rgb_bench_t *bench)
{
    nvs_handle_t nvs;
    if (nvs_open("dgx", NVS_READWRITE, &nvs) != ESP_OK) return;
    if (nvs_set_blob(nvs, "rgb_bench", bench, sizeof(*bench)) == ESP_OK) nvs_commit(nvs);
    nvs_close(nvs);
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    dgx_rgb_bench_t      bench;
    const bool           kept = rgb_bench_kept(&bench);
    const uint32_t       hz   = kept ? dgx_rgb_advise(&bench) : 0;
    dgx_bus_protocols_t *bus  = dgx_rgb_init(&pins, hz ? hz : 16000000);
    dgx_screen_t        *lcd  = dgx_rgb_panel_init(bus, GPIO_NUM_NC, GPIO_NUM_2, 16, DgxScreenRGB, &dgx_rgb_panel_ek9716_800x480, DgxRgbTwoFrames);
    /* ... the rest of the program started: Wi-Fi, its other tasks ... */
    if (!kept && dgx_rgb_bench(bus, &bench) == ESP_OK) {
        rgb_bench_keep(&bench);
        if (dgx_rgb_advise(&bench)) esp_restart();
    }
    /* ... drawing on lcd ... */
}
```

The pins are those of the first example. 16 MHz is what the maker's demo
runs the Sunton panel at; it held in every setup measured, and it is below
what the sheet asks, so the log says so once. A bench that found no clock
holding is kept as well, and the display stays at 16 MHz: the text in the
log says what to mend. A new build that runs other work beside the display
measures again: it erases the key with `nvs_erase_key()`, or the program
keeps the version of the build beside it. Writing NVS writes the flash, and
with `CONFIG_SPIRAM_XIP_FROM_PSRAM` off the picture jumps for that moment.

Table 7. What the bench found on the Guition JC4827W543 at the timing of
the Sunton panel, two frame buffers, by setup.

| Setup | The clock advised | The copies, still and drawing | The bench took |
| --- | --- | --- | --- |
| The display on the core that draws | 38.0 MHz | 14% and 43% | 1.6 s |
| The display on the other core | 19.4 MHz | 7% and 17% | 9.6 s |
| The display on the core that draws, the other core copying in PSRAM | 22.2 MHz | 20% and 69% | 13.6 s |

That agrees with table 2, which the Sunton board showed by eye. The bench
draws harder than bars do: at 38 MHz on the core that draws, the copies
took 43% of it while the bench drew, where bars at 33 MHz cost 30%.

The bench gives no advice on the frame buffers. On a MIPI-DSI display a
second one mends a weakness of the board, which the bench there measures.
Here the copy reads PSRAM the same with one frame buffer or two, and one
does not make the bus fall behind: it only lets a moving picture tear, as
drawing goes into the frame being sent, and whether that shows depends on
what the program draws, which no bench can know. A program that moves its
pictures takes two. One whose picture mostly stands, a clock or a panel of
controls, does with one: it keeps 750 KB of PSRAM, and a picture does not
wait for the frame that shows it. The bench draws into buffers of its own,
not on the screen, so the clock it finds holds with either.

## The copy by the GDMA

A pair of GDMA channels made the copy instead of the processor, and the
option was dropped. With the picture still it took 3% of the core instead
of 12%. But while the processor draws in PSRAM the GDMA shares PSRAM with
the drawing, where the copy by the processor stops the drawing while it
copies: the copies came late, a late one had to be finished by the
processor before the panel reached it, and at 33 MHz the core went to 61%
instead of 30%, the bars to 22 a second instead of 33.

For whoever tries it: a piece of the copy is read out of PSRAM by the TX
channel and written by the RX channel, and is aligned for both. On an
ESP32-S3 IDF gives an alignment of 1 for the TX and of 4 for an RX that
bursts; pieces of 4095 bytes, aligned for the TX only, stopped the RX at
the first one for good.

## The backlight

GPIO 2 enables the boost converter of the LEDs, and DGX switches it on and
off. Driven by PWM from the LEDC, the brightness follows only at low
frequencies, and unevenly: at 200 Hz 100% and 50% look alike, 20% is a
little darker and 5% clearly dark; at 1 kHz the light falls sooner; at
5 kHz and above anything below 100% is dark, the converter cannot follow
pulses that short.

## The ESP32-S31

The GDMA of an ESP32-S31 reads the frame buffer straight from PSRAM, 128
bytes at a time, and keeps up while both cores work there. So there are no
bounce buffers, no interrupt that copies, and no core the display has to be
made on. The bus was run on the Guition JC1060F570C.

Table 8. The Guition JC1060F570C.

| | |
| --- | --- |
| Chip | ESP32-S31, two cores at 320 MHz, 16 MB of flash, 16 MB of octal PSRAM at 200 MHz |
| Panel | `dgx_rgb_panel_jd9165_1024x600`, 7 inches, 1024x600, a JD9165 by the maker's specification, in DE mode |
| Timing | rows: sync 24, back porch 160, front porch 136; frames: sync 1, back porch 23, front porch 11; 1344 x 635 clocks a frame; data on the falling edge |
| Pixel clock | the sheet of the JD9165BA asks for 41.4 to 67.2 MHz at 1024x600, 51.2 the typical one; the board holds 44, 51 frames a second; the maker's demo runs it at 34, 40 frames a second |
| Data lines | blue 36, 37, 38, 39, 46; green 7, 35, 48, 49, 50, 51; red 4, 5, 0, 1, 6, each from its lowest bit |
| Sync | PCLK 40, HSYNC 44, VSYNC 45, DE 43; the reset of the panel is that of the chip, no DISP line |
| Backlight | GPIO 52, on when high |

```c
static const dgx_rgb_pins_t pins = {
    .pclk = GPIO_NUM_40, .hsync = GPIO_NUM_44, .vsync = GPIO_NUM_45, .de = GPIO_NUM_43, .disp = GPIO_NUM_NC,
    .data = {GPIO_NUM_36, GPIO_NUM_37, GPIO_NUM_38, GPIO_NUM_39, GPIO_NUM_46, GPIO_NUM_7, GPIO_NUM_35, GPIO_NUM_48, GPIO_NUM_49, GPIO_NUM_50,
             GPIO_NUM_51, GPIO_NUM_4, GPIO_NUM_5, GPIO_NUM_0, GPIO_NUM_1, GPIO_NUM_6},
};
dgx_bus_protocols_t *bus = dgx_rgb_init(&pins, 44000000);
dgx_screen_t *lcd = dgx_rgb_panel_init(bus, GPIO_NUM_NC, GPIO_NUM_52, 16, DgxScreenRGB, &dgx_rgb_panel_jd9165_1024x600, DgxRgbTwoFrames);
```

ESP-IDF 6.1 has the chip as a preview target: `idf.py --preview set-target
esp32s31`. A frame buffer takes 1.2 MB of PSRAM.

The GDMA does not see the cache, so at the end of a batch the bus writes what
was drawn out of it, as on a MIPI-DSI display. With two frame buffers the
GDMA goes on to the other one where it comes to the end of the one it reads.
On the board, filled with one color after another as fast as it could, 80
frames in a row had one color each with two frame buffers, and 42 of 80 had
both with one.

When PSRAM is too slow for the pixel clock, a frame runs short of data. The
panel is sent whatever comes next, so that frame and all after it would be
shifted, and esp_lcd of IDF 6.1 leaves it so on this chip. The bus looks for
it after every frame, in the blank before the next one, and starts the scan
anew from the first pixel: one frame is spoilt, the next one is whole.
`dgx_rgb_counters()` counts such frames in `underruns`; its numbers of the
copies stay 0. `dgx_rgb_bench()` takes a clock as holding when there were
none.

Table 9. Frames short of data on the Guition JC1060F570C by pixel clock,
with everything at once: both cores filling and copying in PSRAM, a scan for
Wi-Fi networks, sectors of the flash erased and written, and the whole screen
drawn anew ten times a second at most. Two frame buffers, IDF 6.1,
`CONFIG_SPIRAM_XIP_FROM_PSRAM` on.

| Pixel clock, MHz | Frames a second | The run | Frames short of data |
| ---: | ---: | ---: | ---: |
| 34 | 39.8 | 5 min | 0 |
| 40 | 46.9 | 2 min | 0 |
| 44 | 51.6 | 3 min | 0 |
| 45 | 52.7 | 3 min | 0 |
| 48 | 56.2 | 1 min | 0 |
| 49 | 57.3 | 15 s | 1 |
| 50 | 56.4 | 30 s | 65 |
| 51.2 | 54.0 | 5 s | 30 of 270 |

At 50 MHz no frame ran short with nothing else running, in 10 s, nor with the
scan for networks alone, in 15 s.

After runs at 51.2 MHz with 5 to 10 restarts each, 14 in a row, the picture
stood where it had been to the pixel, by the pulses counted on a data line.

`dgx_rgb_bench()` found 58.8 MHz on this board with nothing else running, and
45 MHz with the work of table 9 beside it: call it while the program does its
own work.

A program on this chip that writes to the flash sets
`CONFIG_SPIRAM_XIP_FROM_PSRAM` as on the others: the measurements were made
with it.

## What is not done

- **Other boards.** Only the three panels above were run; a panel with its
  reset line on a GPIO or with a DISP line was not, nor an ESP32-P4 on RGB. The LCD peripheral of
  the P4 has 24 data lines, the whole RGB888 of a panel, where that of the
  S3 has 16; the bus builds for the P4 under IDF 5.5.4 and 6.1, and takes
  16 of them.

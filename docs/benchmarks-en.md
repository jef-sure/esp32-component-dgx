# Benchmarks

[Русская версия](benchmarks-ru.md)

How fast DGX draws on six boards, beside TFT_eSPI, LovyanGFX and
Adafruit_ILI9341 on one of them and beside LovyanGFX on two more. The test is the PDQ graphics test those
libraries ship; DGX runs it as [examples/graphicstest](../examples/graphicstest).
Times are in microseconds, as the test prints them.

Contents:

- [The test](#the-test)
- [The boards](#the-boards)
- [Four libraries on a CYD](#four-libraries-on-a-cyd)
- [Drawn in memory and sent](#drawn-in-memory-and-sent)
- [Three boards side by side](#three-boards-side-by-side)
- [A round ST77916 on QSPI](#a-round-st77916-on-qspi)
- [An AXS15231B on QSPI](#an-axs15231b-on-qspi)
- [The other libraries against their published numbers](#the-other-libraries-against-their-published-numbers)
- [What the SPI bus of DGX does](#what-the-spi-bus-of-dgx-does)
- [DGX before and after, on SPI and QSPI](#dgx-before-and-after-on-spi-and-qspi)
- [Where the code lies in flash](#where-the-code-lies-in-flash)
- [A MIPI-DSI display](#a-mipi-dsi-display)
- [Beside LovyanGFX on DSI and QSPI](#beside-lovyangfx-on-dsi-and-qspi)
- [JPEG pictures on a CYD](#jpeg-pictures-on-a-cyd)
- [Where DGX is still slower](#where-dgx-is-still-slower)

## The test

TFT_eSPI keeps the test as `examples/320 x 240/TFT_graphicstest_PDQ`, and
LovyanGFX keeps the same sketch as `examples/Test/TFT_graphicstest_PDQ`. It
was made from Adafruit's `graphicstest` by Xark for his PDQ_GFX library. Each
line of its table times one kind of drawing on a black screen:

| Line | What is drawn and timed |
| --- | --- |
| HaD pushColor | The Hackaday logo, 240x320 pixels in runs of two colors, 16 times, sent into one window; `pushColor()` is the TFT_eSPI call that sends a run of pixels of one color |
| Screen fill | The whole screen filled 5 times, the time divided by 5 |
| Text | Lines of text in the 5x7 font at sizes 1, 2, 3, 5 and 6 |
| Pixels | Every pixel of the screen set alone, each of another color |
| Lines | Lines from each corner to every 6th pixel of the far sides, the four corners summed |
| Horiz/Vert Lines | A horizontal line every 5 rows and a vertical one every 5 columns |
| Rectangles (outline) | Squares about the middle, every 6 pixels larger |
| Rectangles (filled) | The same squares filled, the largest first, each timed alone |
| Circles (filled) | Filled circles of radius 10 over the whole screen |
| Circles (outline) | Circles of radius 10 over the whole screen and past its edges |
| Triangles (outline) | Triangles about the middle, every 5 pixels larger |
| Triangles (filled) | The same triangles filled, each timed alone |
| Rounded rects (outline) | Squares with corners of a radius of 1/8 of their side |
| Rounded rects (filled) | The same squares filled |

Adafruit's own `graphicstest` differs: its fill line is the sum of the 5
fills, its line test keeps only the time of the fourth corner, and it has no
logo and no pixel test. Its numbers are not those of the PDQ test.

The PDQ test ran on every library as it is published, with these changes:

- **All:** the pins of the board, and the prototypes the Arduino IDE adds to
  a sketch, so that it builds as a C++ file.
- **LovyanGFX:** a class for the panel of the board in place of the one
  `LGFX_TFT_eSPI.hpp` would detect. Its sketch calls `startWrite()` once
  and never ends it, so it holds the SPI bus for the whole run; the
  TFT_eSPI sketch takes the bus for every call.
- **Adafruit_ILI9341**, which ships no PDQ test: the TFT_eSPI sketch, with
  `writeColor()` for the runs of the logo, as Adafruit_GFX has no
  `pushColor()` with a count, and `writePixel()` inside `startWrite()` for
  the pixels, as Adafruit's `drawPixel()` takes the bus itself.

DGX runs the same figures, sizes, colors and order. Where DGX has no single
call for a figure it uses the calls a program would: a horizontal or
vertical line is `dgx_fill_rectangle()` a pixel high or wide, the outline
of a triangle is three `dgx_draw_line()`, the logo goes by `set_area()` and
`write_area()` of the screen, and the text is drawn in `GLCD5x7`, the font
of the other libraries, at the same sizes. A time ends when the display has
the last pixel: DGX may still be sending when a call returns, so the clock
is read after `dgx_screen_wait()`. The other libraries return from these
calls when the bus is done.

The sketches of all three libraries set the pixels of "Pixels" and send each
pass of the logo between `startWrite()` and `endWrite()`, holding the bus
through them; examples/graphicstest draws them as a batch each,
`dgx_screen_batch_begin()` to `dgx_screen_batch_end()`. The tables of the
round ST77916 and the JC1060P470 were made before it did, and that of the
JC3248W535 with an older copy of it: there every pixel and every piece of
the logo is a call of its own.

## The boards

The boards, the first four as they were measured on 2026-10-30, the JC3248W535 on 2026-11-25:

| Board | Chip | Panel | Bus | Upright screen |
| --- | --- | --- | --- | --- |
| CYD, ESP32-2432S028R | ESP32-D0WD-V3, revision 3.1, 240 MHz | ILI9341, 240x320 | SPI2 (HSPI) on pins 14, 13, 12 and 15 of the IO MUX, D/C on 2, 40 MHz | 240x320 |
| Guition JC4827W543 | ESP32-S3 (QFN56), revision 0.2, 240 MHz | NV3041A, 480x272 | QSPI on SPI2, 40 MHz | 272x480 |
| Guition JC1060P470 | ESP32-P4, revision 1.3, 360 MHz | JD9165, 1024x600 | MIPI-DSI, 2 lanes of 750 Mbit/s, one frame buffer in PSRAM | 600x1024 |
| ESP32-S3 dev board with the round module "TFT 1.53 1.0" | ESP32-S3 (QFN56), revision 0.2, 240 MHz | ST77916, 360x360, glass T150XV-C16-04 | QSPI on SPI2, 40 MHz, jumper leads | 360x360 |
| Guition JC3248W535 | ESP32-S3 (QFN56), revision 0.2, 240 MHz, 8 MB of octal PSRAM | AXS15231B, 320x480 | QSPI on SPI2, 40 MHz | 320x480 |

DGX was built with ESP-IDF 5.5.4, GCC 14.2 and `-O2`, the processor at the
clock in the table. TFT_eSPI 2.5.43, LovyanGFX 1.2.7 and Adafruit_ILI9341
1.6.2 with Adafruit GFX Library 1.12.1 were built by PlatformIO 6.2.0,
platform espressif32 6.10.0: the Arduino core 2.0.17 on ESP-IDF 4.4, GCC 8.4
and the `-Os` of that core, the processor at 240 MHz. TFT_eSPI and Adafruit
ran only on the CYD: TFT_eSPI has no QSPI or DSI bus. LovyanGFX 1.3.1 ran
on a DSI and a QSPI display as well, built like DGX: see
[Beside LovyanGFX on DSI and QSPI](#beside-lovyangfx-on-dsi-and-qspi).

## Four libraries on a CYD

The CYD, SPI at 40 MHz, upright at 240x320; the second of two runs of each,
which differed by less than 1 %:

| Test | DGX | TFT_eSPI | LovyanGFX | Adafruit |
| --- | ---: | ---: | ---: | ---: |
| HaD pushColor | 534 152 | 511 150 | 504 381 | 657 095 |
| Screen fill | 31 285 | 31 183 | 30 816 | 40 037 |
| Text | 23 296 | 15 283 | 10 172 | 33 025 |
| Pixels | 623 650 | 224 013 | 226 978 | 583 127 |
| Lines | 600 316 | 266 229 | 258 198 | 1 000 627 |
| Horiz/Vert Lines | 17 045 | 14 376 | 12 594 | 18 297 |
| Rectangles (outline) | 12 261 | 8 905 | 8 097 | 11 990 |
| Rectangles (filled) | 327 487 | 324 090 | 318 123 | 416 103 |
| Circles (filled) | 66 534 | 46 696 | 40 792 | 73 377 |
| Circles (outline) | 50 304 | 26 350 | 23 097 | 112 500 |
| Triangles (outline) | 34 436 | 16 672 | 15 539 | 55 918 |
| Triangles (filled) | 166 325 | 112 404 | 106 946 | 154 952 |
| Rounded rects (outline) | 22 708 | 16 572 | 12 467 | 46 627 |
| Rounded rects (filled) | 346 446 | 326 820 | 322 011 | 423 124 |
| Total | 2 856 245 | 1 940 743 | 1 890 211 | 3 626 799 |

A full screen of 16-bit pixels takes the wire 30.7 ms at 40 MHz. The fills,
the filled rectangles and rounded squares and the logo are that much of the
wire and nearly nothing else, in every library but Adafruit's. Every other line is a great
many small windows, and there DGX is 1.2 to 2.9 times as slow as TFT_eSPI;
see [Where DGX is still slower](#where-dgx-is-still-slower).

## Drawn in memory and sent

However fast the bus, what is drawn on the panel piece by piece is seen
piece by piece. Only a picture finished first and sent whole, a virtual
screen or a prepared image, shows no flicker, so a DGX program draws its
figures in memory and sends the result. The test runs a second time that
way. Each test draws its picture into an 8-bit virtual screen of the size of the display,
its time taken as before, and one transfer of the whole of it to the display
is added, through a table of 256 colors, RGB332. A 16-bit screen of 240x320
is 150 KB, more than a CYD has free in one piece. TFT_eSPI keeps its 8-bit
sprites as RGB332 too, and its sketch run so stands beside DGX: the tests
draw into an 8-bit sprite of the screen, and `pushSprite()` after each is
added to its time.

The CYD, the second of two runs. In "DGX on the display" every call goes
straight to the panel; in the other two columns a time is the drawing in
memory and one send of the whole screen together:

| Test | DGX on the display | DGX in memory | TFT_eSPI, 8-bit sprite |
| --- | ---: | ---: | ---: |
| HaD pushColor | 534 152 | 49 106 | 327 052 |
| Screen fill | 31 285 | 32 355 | 37 860 |
| Text | 23 296 | 36 727 | 40 720 |
| Pixels | 623 650 | 68 598 | 79 425 |
| Lines | 600 316 | 54 988 | 71 186 |
| Horiz/Vert Lines | 17 045 | 32 434 | 41 099 |
| Rectangles (outline) | 12 261 | 32 454 | 39 846 |
| Rectangles (filled) | 327 487 | 34 963 | 41 337 |
| Circles (filled) | 66 534 | 35 440 | 40 448 |
| Circles (outline) | 50 304 | 34 834 | 41 857 |
| Triangles (outline) | 34 436 | 33 381 | 40 419 |
| Triangles (filled) | 166 325 | 36 349 | 40 826 |
| Rounded rects (outline) | 22 708 | 33 232 | 40 788 |
| Rounded rects (filled) | 346 446 | 35 375 | 40 597 |
| Total | 2 856 245 | 550 236 | 923 460 |

A transfer of the whole screen takes DGX 32 ms and TFT_eSPI 39 ms, and that
is most of every test. Pixels set one by one in memory cost DGX 0.47 us
each, 0.53 us TFT_eSPI. They part most on the logo: `write_area()` of a
virtual screen copies whole rows, about 17 ms for the 16 logos, where the
sprite takes about 288 ms. The JC4827W543, its
virtual screen of 130 KB in internal memory:

| Test | on the display | in memory |
| --- | ---: | ---: |
| HaD pushColor | 163 983 | 29 499 |
| Screen fill | 13 376 | 14 092 |
| Text | 20 074 | 17 625 |
| Pixels | 1 027 950 | 64 255 |
| Lines | 993 251 | 48 020 |
| Horiz/Vert Lines | 11 882 | 14 156 |
| Rectangles (outline) | 8 326 | 14 075 |
| Rectangles (filled) | 120 996 | 17 448 |
| Circles (filled) | 80 328 | 18 818 |
| Circles (outline) | 81 578 | 17 374 |
| Triangles (outline) | 41 493 | 15 090 |
| Triangles (filled) | 137 311 | 18 136 |
| Rounded rects (outline) | 23 852 | 15 034 |
| Rounded rects (filled) | 154 659 | 17 912 |
| Total | 2 879 059 | 321 534 |

## Three boards side by side

What the next chips and displays give. Each board draws at the size of its
own screen, so a row shows what that board does, not one picture drawn three
times; only the logo is 240x320 everywhere. In the "display" columns every
call draws straight on the display; in the "memory" columns each test draws
into an 8-bit virtual screen, which is then sent once. The JC1060P470 columns
were not measured again with DGX 0.12.17, which made a pixel set alone in a
virtual screen cheaper:

| Test | CYD 240x320, display | CYD 240x320, memory | JC4827W543 272x480, display | JC4827W543 272x480, memory | JC1060P470 600x1024, display | JC1060P470 600x1024, memory |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HaD pushColor | 534 152 | 49 106 | 163 983 | 29 499 | 412 707 | 41 594 |
| Screen fill | 31 285 | 32 355 | 13 376 | 14 092 | 3 547 | 38 685 |
| Text | 23 296 | 36 727 | 20 074 | 17 625 | 4 936 | 33 503 |
| Pixels | 623 650 | 68 598 | 1 027 950 | 64 255 | 3 295 808 | 191 330 |
| Lines | 600 316 | 54 988 | 993 251 | 48 020 | 632 674 | 238 744 |
| Horiz/Vert Lines | 17 045 | 32 434 | 11 882 | 14 156 | 60 804 | 43 367 |
| Rectangles (outline) | 12 261 | 32 454 | 8 326 | 14 075 | 37 756 | 34 357 |
| Rectangles (filled) | 327 487 | 34 963 | 120 996 | 17 448 | 77 071 | 176 725 |
| Circles (filled) | 66 534 | 35 440 | 80 328 | 18 818 | 60 266 | 51 517 |
| Circles (outline) | 50 304 | 34 834 | 81 578 | 17 374 | 65 880 | 50 297 |
| Triangles (outline) | 34 436 | 33 381 | 41 493 | 15 090 | 39 623 | 39 602 |
| Triangles (filled) | 166 325 | 36 349 | 137 311 | 18 136 | 1 935 747 | 67 570 |
| Rounded rects (outline) | 22 708 | 33 232 | 23 852 | 15 034 | 49 920 | 37 098 |
| Rounded rects (filled) | 346 446 | 35 375 | 154 659 | 17 912 | 637 672 | 189 094 |
| Total | 2 856 245 | 550 236 | 2 879 059 | 321 534 | 7 314 411 | 1 233 483 |

The memory columns that draw least show what sending the whole screen takes:
about 32 ms on the CYD, 14 ms on the JC4827W543 with 1.7 times the pixels,
and 33 ms on the JC1060P470 with eight times the pixels. The long rows of
the JC1060P470 on the display are the writes of the cache of its processor
and its turned screen: see [A MIPI-DSI display](#a-mipi-dsi-display).

## A round ST77916 on QSPI

The same chip and clock as the JC4827W543, on a dev board with a round
module, built from a copy of the example with the pins and the driver
changed. The screen has almost the same number of pixels, 129 600 against
130 560. The filled rectangles, triangles and rounded squares are larger
only because the test sizes them by the shorter side, 360 against 272. This
table was not measured again with DGX 0.12.17, which made a pixel set alone
in a virtual screen cheaper.

The ST77916, one round, microseconds:

| Test | on the display | in memory |
| --- | ---: | ---: |
| HaD pushColor | 163 901 | 29 058 |
| Screen fill | 13 268 | 13 931 |
| Text | 19 842 | 17 267 |
| Pixels | 1 005 658 | 99 077 |
| Lines | 974 642 | 71 277 |
| Horiz/Vert Lines | 11 524 | 14 048 |
| Rectangles (outline) | 12 914 | 14 097 |
| Rectangles (filled) | 275 480 | 20 823 |
| Circles (filled) | 78 325 | 18 682 |
| Circles (outline) | 80 773 | 19 228 |
| Triangles (outline) | 73 444 | 18 224 |
| Triangles (filled) | 280 250 | 20 153 |
| Rounded rects (outline) | 39 173 | 15 974 |
| Rounded rects (filled) | 337 078 | 21 663 |
| Total | 3 366 272 | 393 502 |

A fill of the whole screen takes 13.3 ms at 16 bits a pixel and 20.0 ms at 18.

## An AXS15231B on QSPI

The Guition JC3248W535: an ESP32-S3 at 240 MHz, as on the JC4827W543, with
an AXS15231B of 320x480 on QSPI at 40 MHz. The test is examples/graphicstest
with the pins and the driver changed, and with a third run.

Its controller draws right only windows of whole blocks of 4x4 pixels, so
the driver keeps a copy of the picture, 16 bits a pixel, in PSRAM, see
[AXS15231B](panels-en.md). A drawing call goes into that copy, and the
rectangle around what it drew, widened to whole blocks, is copied out of
PSRAM and sent: at the end of the call, or for all the calls of a batch
(`dgx_screen_batch_begin()` to `dgx_screen_batch_end()`) at its end. On this
display a batch is drawing in memory, the memory of the driver. The three
runs differ in what is sent and how often:

- on the display: every call on its own, its rectangle sent at its end, as
  on the other boards;
- in batches, the run added for this display: the same calls, every timed
  part of a test one batch, its rectangle sent at its end, within the time;
- in memory: the test draws into an 8-bit virtual screen of its own, which
  is put through the table of colors into the copy, and the whole copy is
  sent. This is a batch too, through a second picture and always of the
  whole screen.

The AXS15231B, one round, microseconds:

| Test | on the display | in batches | in memory |
| --- | ---: | ---: | ---: |
| HaD pushColor | 311 336 | 104 442 | 83 709 |
| Screen fill | 16 164 | 12 052 | 35 082 |
| Text | 10 080 | 10 547 | 35 084 |
| Pixels | 1 760 037 | 75 199 | 84 825 |
| Lines | 4 568 335 | 137 618 | 89 074 |
| Horiz/Vert Lines | 83 776 | 46 535 | 36 862 |
| Rectangles (outline) | 207 358 | 19 819 | 33 342 |
| Rectangles (filled) | 306 042 | 306 041 | 77 347 |
| Circles (filled) | 62 066 | 34 630 | 39 145 |
| Circles (outline) | 63 599 | 30 450 | 37 961 |
| Triangles (outline) | 133 600 | 14 098 | 33 517 |
| Triangles (filled) | 159 800 | 159 822 | 45 433 |
| Rounded rects (outline) | 215 399 | 19 804 | 34 360 |
| Rounded rects (filled) | 300 452 | 116 999 | 80 843 |
| Total | 8 198 044 | 1 088 056 | 746 584 |

What the numbers show:

- A batch takes away the cost of the calls sent one by one: Pixels take
  0.08 s instead of 1.8 s, Lines 0.14 s instead of 4.6 s.
- Where a test changes little of the screen, a batch is faster than the
  memory run: that one always ends by sending the whole screen through the
  copy, about 33 ms, and no row of its column takes less. On the JC4827W543,
  which has no copy, that is about 14 ms. Where much is drawn, the memory run
  is faster: it writes 8 bits a pixel into PSRAM, the copy 16.
- Rectangles (filled) and Triangles (filled) time every figure apart, an
  outline drawn between them outside the time, so there a batch holds one
  call and changes nothing.
- Screen fill is the time of one of five fills of the whole screen. On the
  display the driver sends each by its color, in about 16 ms, the time of the
  whole screen on the wire. In a batch the five go into the copy and the
  screen is sent once.

## The other libraries against their published numbers

The closest published run is that of embedded-kiddie on the same board,
[Arduino-CYD-2432S028R](https://github.com/embedded-kiddie/Arduino-CYD-2432S028R/tree/main/TFT_graphicstest_PDQ):
TFT_eSPI 2.5.43 and LovyanGFX 1.2.0 with the Arduino core 3.1.1, the
ILI9341 at 40 MHz on HSPI. The runs here against it:

| Test | TFT_eSPI here | TFT_eSPI published | LovyanGFX here | LovyanGFX published |
| --- | ---: | ---: | ---: | ---: |
| HaD pushColor | 511 150 | 512 817 | 504 381 | 504 361 |
| Screen fill | 31 183 | 31 286 | 30 816 | 30 830 |
| Text | 15 283 | 16 595 | 10 172 | 10 917 |
| Pixels | 224 013 | 247 195 | 226 978 | 231 988 |
| Lines | 266 229 | 287 673 | 258 198 | 263 491 |
| Horiz/Vert Lines | 14 376 | 14 406 | 12 594 | 13 855 |
| Rectangles (outline) | 8 905 | 8 974 | 8 097 | 8 583 |
| Rectangles (filled) | 324 090 | 325 090 | 318 123 | 320 345 |
| Circles (filled) | 46 696 | 48 410 | 40 792 | 42 747 |
| Circles (outline) | 26 350 | 28 130 | 23 097 | 25 617 |
| Triangles (outline) | 16 672 | 17 788 | 15 539 | 15 763 |
| Triangles (filled) | 112 404 | 113 723 | 106 946 | 107 887 |
| Rounded rects (outline) | 16 572 | 17 241 | 12 467 | 12 930 |
| Rounded rects (filled) | 326 820 | 328 424 | 322 011 | 322 329 |

What the wire decides is the same within 0.5 %; the rest is up to 10 %
faster here, on the older Arduino core. No run of Adafruit_ILI9341 on a CYD
was found. The table in the README of
[Arduino_GFX](https://github.com/moononournation/Arduino_GFX) has
Adafruit_GFX on another ESP32 board with an ILI9341 at 40 MHz, with
Arduino_GFX's own version of the test: its lines that time the same work
are within about 8 % of the run here (fills 195 782 for five against 5 x 40 037,
lines 1 062 311 against 1 000 627, outlined circles 118 125 against
112 500).

## What the SPI bus of DGX does

Up to 0.9.3 DGX sent every transfer through the SPI master driver of
ESP-IDF, and the driver takes far longer to start a transfer than the wire
takes to send a few bytes. A window of which only the columns change and a single pixel are four transfers
on SPI: the column command, its four bytes, the memory write command and
the pixel. Measured on the CYD, means of 1000:

| What | us |
| --- | ---: |
| One byte by `spi_device_polling_transmit()`, on a host with DMA | 12.3 |
| The same on a host without DMA | 10.6 |
| The same with the bus acquired beforehand | 8.3 |
| `spi_device_acquire_bus()` and `spi_device_release_bus()` | 6.9 |
| One byte by the registers of the host | 0.95 |
| A window and a pixel by the registers of the host | 4.7 |

Since then a display holds the bus from a window to the end of its drawing,
and while it holds it the short transfers go by the registers of the host:
commands, their short parameters and pixels of up to 256 bytes, in transfers of
60 bytes, whole pixels of 2, 3 and 4 bytes. `spi_device_acquire_bus()` sets
the host for the device; before the first transfer by the registers after a
transfer of the driver, the host is set back for them. Longer pixels go by
DMA through the driver as before, and the processor fills the next piece
while one is sent.

- **When the bus is let go of.** A display made by `dgx_spi_init()` or
  `dgx_qspi_init()` is alone on the host DGX set up, and keeps the bus
  between its drawings: acquiring it costs 6.9 us, more than a pixel. A
  second display of DGX on the host makes it let go, and the two take turns
  at every drawing. A display made by `dgx_spi_init_on_bus()` or
  `dgx_qspi_init_on_bus()` lets go at
  the end of every drawing, or of the batch around it, for the other
  devices of the program's host.
- **QSPI** sends an opcode and an address on one line before the data, on one
  line for parameters and on four for pixels, so a window and its pixels
  switch between one and four lines at almost every transfer.
  `spi_ll_master_set_line_mode()` writes a dozen fields of the registers,
  and on an ESP32-S3 a field is a read of the register too: a transfer of a
  command with four bytes took 5.8 us so, and takes 3.0 us with the one field
  that tells the two apart written alone.
- **Registers written whole** rather than field by field would take a byte
  0.77 us instead of 0.95 us on the CYD, as TFT_eSPI does it, but the layout
  of the registers differs between the chips: DGX keeps to the `spi_ll_*`
  functions of ESP-IDF, which serve every chip.

## DGX before and after, on SPI and QSPI

The CYD, SPI at 40 MHz, 240x320, DGX 0.9.3 and DGX now:

| Test | 0.9.3 | now |
| --- | ---: | ---: |
| HaD pushColor | 533 106 | 534 152 |
| Screen fill | 31 308 | 31 285 |
| Text | 123 100 | 23 296 |
| Pixels | 4 202 678 | 623 650 |
| Lines | 4 186 358 | 600 316 |
| Horiz/Vert Lines | 20 665 | 17 045 |
| Rectangles (outline) | 19 708 | 12 261 |
| Rectangles (filled) | 329 696 | 327 487 |
| Circles (filled) | 224 099 | 66 534 |
| Circles (outline) | 333 608 | 50 304 |
| Triangles (outline) | 231 332 | 34 436 |
| Triangles (filled) | 309 468 | 166 325 |
| Rounded rects (outline) | 102 866 | 22 708 |
| Rounded rects (filled) | 379 536 | 346 446 |
| Total | 11 027 528 | 2 856 245 |

The JC4827W543, QSPI at 40 MHz, 272x480, DGX 0.9.3 and DGX now:

| Test | 0.9.3 | now |
| --- | ---: | ---: |
| HaD pushColor | 162 695 | 163 983 |
| Screen fill | 13 372 | 13 376 |
| Text | 85 578 | 20 074 |
| Pixels | 5 114 085 | 1 027 950 |
| Lines | 4 995 066 | 993 251 |
| Horiz/Vert Lines | 13 417 | 11 882 |
| Rectangles (outline) | 12 308 | 8 326 |
| Rectangles (filled) | 122 217 | 120 996 |
| Circles (filled) | 253 944 | 80 328 |
| Circles (outline) | 395 420 | 81 578 |
| Triangles (outline) | 206 197 | 41 493 |
| Triangles (filled) | 232 015 | 137 311 |
| Rounded rects (outline) | 91 322 | 23 852 |
| Rounded rects (filled) | 172 501 | 154 659 |
| Total | 11 870 137 | 2 879 059 |

The screen of the JC4827W543 has 1.7 times the pixels of the CYD, and four
lines send them four times as fast: its fills and the logo take less time.
A pixel set alone takes 7.9 us there against 8.1 us on the CYD, though a
window on QSPI is two transfers, each with an opcode and an address of 32
bits on one line.

## Where the code lies in flash

On an ESP32 the time of small drawings depends on where the linker puts the
code. Code in flash is read through a cache of 32 KB: two ways, lines of
32 bytes, 512 sets of two lines, and the address of a line modulo 16 KB is
its set (see [The flash cache](pen-en.md#the-flash-cache)). Three lines of
one set that a loop runs in turn push each other out, and each of them is
read from the flash chip again at every turn.

That happened to this test on the CYD. With 2.8 KB of new code elsewhere in
the library and nothing changed in what a pixel runs, the test built as
before took 5.56 s instead of the 3.19 s of 0.11.0, and its pixels 2.48 s
instead of 0.65 s. With the code of the display in IRAM both versions took
2.89 s, so the code was the same and its place was not.

**How the lines were found.** A sampling profiler was added to the slow
build without moving its code: the profiler lies in RAM, code and data, and
the linker starts it, `--wrap=esp_log` leading the log line of the test
before to it. Every symbol in flash kept its address, and the pixels took
2.50 s against 2.48 s without it. A timer interrupts every 97 us; the handler notes the
address the task stood at and the register `DPORT_PRO_DCACHE_DBUG2`, which
holds the address the cache served last: while the processor waits for a
line, the address it missed. One run of the pixel test gave 25 779 samples,
95.5 % of them at six addresses.

The lines of code missed at every pixel in the slow build, and the set the
same code had in 0.11.0:

| Set | Line | Code | Samples | Set in 0.11.0 |
| ---: | --- | --- | ---: | ---: |
| 336 | `0x400d6a00` | The loop of the test | 14.1 % | 336 |
| 336 | `0x400dea00` | `dgx_scr_set_pixel_sb()`, a pixel of a display behind a bus | 17.5 % | 276 |
| 336 | `0x400eea00` | `dgx_screen_with_bus_scroll_window()`, the window led to the scroll of the panel | 17.4 % | 248 |
| 333 | `0x400da9a0` | `dgx_spi_sync_write()`, the wait for the pixel before | 13.6 % | 275 |
| 333 | `0x400de9a0` | `dgx_scr_set_pixel_sb()` | 16.2 % | 274 |
| 333 | `0x400ee9a0` | `dgx_screen_with_bus_send_range()`, a bound of the window | 11.4 % | 245 |

That is six misses a pixel of about 5 us each, 31 us of the 32.5 us a pixel
took.

**Why the code lay so.** A pixel runs functions of three files. The files
between them took 16 KB, and in these builds the functions that load no
constants lay after all the others, 64 KB further. So the code of a pixel
was in three places a multiple of 16 KB apart, and in 0.11.0 many sets held
two of its lines already.

**What was done.** The functions a display behind a bus runs for every
window and every short transfer, and the shapes made of such windows, lines,
rectangles, rounded rectangles, circles and triangles, are marked `DGX_HOT`
in the sources, and the linker fragment of the component gathers them in one
piece of flash. In this test the piece is 11.9 KB, 7.0 KB of it the way of
a window. A piece shorter than 16 KB has one line in a set at most: the
library cannot push its own code out, and the second line of a set is left
to the program. On the Xtensa chips the constants of a function are kept in
the function, `-mtext-section-literals`, where the linker otherwise gathers
them at the start of the code in flash, so they lie in the piece too. It
takes no RAM, and the program is no larger.

The test on the CYD in microseconds: the build that lost, the same sources
with the code in one piece, and the code of the display in IRAM, 21.3 KB of
it, where the cache does not count:

| Test | Before | One piece in flash | In IRAM |
| --- | ---: | ---: | ---: |
| HaD pushColor | 534 228 | 534 063 | 534 048 |
| Screen fill | 31 308 | 31 285 | 31 278 |
| Text | 43 436 | 23 980 | 23 370 |
| Pixels | 2 482 691 | 656 521 | 654 312 |
| Lines | 1 211 913 | 602 564 | 601 928 |
| Horiz/Vert Lines | 20 518 | 17 057 | 17 062 |
| Rectangles (outline) | 15 317 | 12 322 | 12 255 |
| Rectangles (filled) | 328 309 | 327 739 | 327 472 |
| Circles (filled) | 95 443 | 68 587 | 66 527 |
| Circles (outline) | 111 344 | 50 693 | 50 481 |
| Triangles (outline) | 69 032 | 34 617 | 34 638 |
| Triangles (filled) | 208 082 | 166 391 | 166 308 |
| Rounded rects (outline) | 42 413 | 22 899 | 22 759 |
| Rounded rects (filled) | 365 074 | 346 478 | 346 433 |
| Total | 5 559 108 | 2 895 196 | 2 888 871 |

With the piece the profiler finds no address the processor waits at.

**What it does not cover.** The code of text, thick lines, ellipses and
curves lies outside the piece, and so do the tables of fonts and pictures,
which share the cache with code: the text of this test took 30.9 ms in
0.11.0 built the same way. A build can still lose some time there, as
handwriting does by the place of its font; curves and handwriting have
settings that keep their code in IRAM, `CONFIG_DGX_BEZIER_IN_IRAM` and
`CONFIG_DGX_HW_FONT_IN_IRAM`.

**The other chips.** The piece is gathered on every chip, and there it
changes nothing that was measured. On the ESP32-S3 with the round ST77916
every line of the test takes the same time with it and without it, within
0.2 %: the instruction cache of that chip has 8 ways as ESP-IDF sets it. On
the JC1060P470 every line is within 0.5 %, and the pixels take 4 % less; the
functions of the piece keep the 16-byte alignment DGX gives its code on an
ESP32-P4.

## A MIPI-DSI display

The JC1060P470 with one frame buffer: DGX draws into the memory the panel
shows, and the drawing is there when a call returns, and in memory: its
virtual screen of 600 KB lies in PSRAM. The screen is 600x1024, eight times
the pixels of the CYD, so the lines of the test draw more. This table was
not measured again with DGX 0.12.17, which made a pixel set alone in a
virtual screen cheaper.

The JC1060P470, microseconds:

| Test | on the display | in memory |
| --- | ---: | ---: |
| HaD pushColor | 412 707 | 41 594 |
| Screen fill | 3 547 | 38 685 |
| Text | 4 936 | 33 503 |
| Pixels | 3 295 808 | 191 330 |
| Lines | 632 674 | 238 744 |
| Horiz/Vert Lines | 60 804 | 43 367 |
| Rectangles (outline) | 37 756 | 34 357 |
| Rectangles (filled) | 77 071 | 176 725 |
| Circles (filled) | 60 266 | 51 517 |
| Circles (outline) | 65 880 | 50 297 |
| Triangles (outline) | 39 623 | 39 602 |
| Triangles (filled) | 1 935 747 | 67 570 |
| Rounded rects (outline) | 49 920 | 37 098 |
| Rounded rects (filled) | 637 672 | 189 094 |
| Total | 7 314 411 | 1 233 483 |

A fill of 1.2 MB takes 3.5 ms. Every drawing outside a batch ends with the
cache of the processor written back to PSRAM over the bytes it has changed,
from the first changed row to the last, whole rows: a large filled triangle
writes back hundreds of kilobytes, a single pixel a line of the cache. That
is what the filled triangles, the filled rounded squares and the pixels
cost here. A batch around many drawings writes back once, and a picture
drawn in memory is written back once as it is sent.

The logo costs something else: nothing is written back while it is drawn. The
panel is 1024x600 and the test runs it upright, so a row of the screen runs
down a column of the frame buffer: neighbours in it lie 2 KB apart, each on a
cache line of its own. The test sends 2048 pixels a call, eight rows of the
logo and a part of the ninth, and the bus writes the whole rows a column of
the screen at a time: the eight pixels of a column lie side by side in a row
of the panel and share a line of the cache. That is 0.34 us a pixel. Written
a pixel at a time, as until 0.11.0, it was 1.4 us, 1 734 100 us for the
logo. A picture sent whole from memory goes in the order of the panel and
costs less still.

The logo row on the display is of DGX 0.11.0, measured under the same
conditions as the rest, and the total is summed with it. The other rows of
that run came within 2% of the table. The text on the display differs by 5
to 6% from one round to the next in every version: 5 379 and 5 087 us with
0.11.0, 5 278 and 4 978 with the DGX of the table. With the code of
interrupts kept in the instruction cache, `CONFIG_DGX_DSI_LOCK_INTERRUPT_CODE`
of 0.10.16, it is 5% slower, 5 648 and 5 293 us; since 0.11.0 that option is
off by default in a build for revisions below 3, as for this board.

## Beside LovyanGFX on DSI and QSPI

LovyanGFX has a MIPI-DSI bus for the ESP32-P4 since 1.3.0 and QSPI panels on
the ESP32-S3. Version 1.3.1 ran the PDQ test beside DGX 0.12.17 on two
boards, both libraries built with ESP-IDF 5.5.4, GCC 14.2 and `-O2` from the
same settings of the board. The test functions of LovyanGFX are those of its
`examples/Test/TFT_graphicstest_PDQ`, unchanged but for the end of a time.

LovyanGFX writes the cache of the processor back to the frame buffer of a
DSI display only when the outermost `endWrite()` returns, and its sketch
calls `startWrite()` once in `setup()` and never ends it: run as published,
no time of it would include the write-back, and the picture would reach the
panel only as the cache lets lines go. Here the drawing is written back by
`display()` and `waitDisplay()` before a time starts, outside the time, and
again before the clock is read at its end, as DGX waits for the display.
Each round runs three times:

- **each call alone**: no `startWrite()` around the run; DGX draws outside
  batches;
- **each test one batch**: `startWrite()` held through the run, as the
  sketch does; DGX opens a batch at the start of every time and closes it
  at the end;
- **in memory**: the tests draw into an 8-bit `LGFX_Sprite` of the screen and
  `pushSprite()` after each is added to its time; DGX draws into an 8-bit
  virtual screen and sends it, as in [Drawn in memory and sent](#drawn-in-memory-and-sent).

The sketch itself sends the pixels of "Pixels" and each pass of the logo
between `startWrite()` and `endWrite()`; DGX draws them in a batch in all
three runs.

### The 10-inch JC8012P4A1C

An ESP32-P4 of revision 3.2 at 400 MHz with its PSRAM at 250 MHz, a JD9365
of 800x1280 on two DSI lanes of 1000 Mbit/s, the DPI clock at 80 MHz, one
frame buffer in PSRAM, upright as the panel is, so that a row of the screen
is a row of the frame buffer. LovyanGFX has no class for the JD9365: it ran
with a subclass of its `Panel_DSI` that sends the commands of DGX's driver
and keeps its timing.

The JC8012P4A1C, microseconds, the second of two rounds:

| Test | each call, DGX | each call, LovyanGFX | one batch, DGX | one batch, LovyanGFX | in memory, DGX | in memory, LovyanGFX |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HaD pushColor | 50 146 | 42 811 | 50 314 | 35 923 | 38 966 | 129 487 |
| Screen fill | 5 244 | 27 722 | 5 246 | 27 617 | 42 157 | 123 798 |
| Text | 3 573 | 2 806 | 3 512 | 2 793 | 31 011 | 112 032 |
| Pixels | 544 610 | 260 838 | 544 269 | 260 832 | 211 725 | 283 014 |
| Lines | 1 019 037 | 772 094 | 1 018 300 | 443 680 | 252 896 | 426 602 |
| Horiz/Vert Lines | 42 954 | 108 171 | 42 084 | 57 634 | 51 152 | 133 109 |
| Rectangles (outline) | 30 650 | 50 641 | 29 353 | 24 999 | 36 835 | 118 612 |
| Rectangles (filled) | 152 600 | 818 027 | 152 602 | 816 217 | 386 927 | 490 728 |
| Circles (filled) | 97 775 | 91 671 | 85 724 | 63 893 | 67 987 | 157 572 |
| Circles (outline) | 114 666 | 99 888 | 102 148 | 72 647 | 59 460 | 153 390 |
| Triangles (outline) | 53 629 | 35 891 | 52 860 | 20 566 | 36 531 | 122 004 |
| Triangles (filled) | 263 390 | 258 710 | 263 269 | 258 167 | 125 174 | 225 963 |
| Rounded rects (outline) | 47 694 | 56 406 | 45 057 | 30 242 | 41 527 | 124 034 |
| Rounded rects (filled) | 281 853 | 820 422 | 279 318 | 797 812 | 400 563 | 510 711 |
| Total | 2 707 821 | 3 446 098 | 2 674 056 | 2 913 022 | 1 782 911 | 3 111 056 |

DGX fills a large rectangle by the PPA: a screen in 5.2 ms where the
processor of LovyanGFX takes 27.7, and the filled rectangles and rounded
squares in a third to a fifth of the time. An 8-bit picture of the screen
goes to the display in about 40 ms with DGX and about 120 with LovyanGFX,
which is most of every test in memory.

LovyanGFX is faster at what is drawn point by point: a single pixel costs it
0.25 us and DGX 0.53, a line drawn in a batch 2.3 times less, the outlines of
triangles and circles less too. A pixel of DGX goes through the functions of
the screen and of the frame buffer, which work out its place for any
orientation, keep the changed range of memory, and with one frame buffer
write that range back while the batch is still open, each time it grows past
a quarter of the cache. LovyanGFX writes the pixel through a table of rows and
leaves the write-back to the end. How these parts share the 0.53 us has not
been measured.

### The JC4827W543 on QSPI

The NV3041A of the [boards](#the-boards) at 32 MHz for both libraries: the
board file of LovyanGFX, `LGFX_JC4827W543_4.3inch_ESP32S3.hpp`, names 32 MHz
the most the panel takes, and the other tables of this board here are at 40.
Upright at 272x480, the processor at 240 MHz, no PSRAM: the sprite and the
virtual screen of 130 KB lie in internal memory.

The JC4827W543 at 32 MHz, microseconds, the second of two rounds:

| Test | each call, DGX | each call, LovyanGFX | one batch, DGX | one batch, LovyanGFX | in memory, DGX | in memory, LovyanGFX |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HaD pushColor | 225 765 | 312 981 | 225 729 | 312 718 | 35 974 | 40 924 |
| Screen fill | 20 025 | 21 404 | 20 031 | 21 397 | 20 892 | 20 664 |
| Text | 23 051 | 42 966 | 23 060 | 42 722 | 24 382 | 22 855 |
| Pixels | 1 211 217 | 3 383 219 | 1 211 207 | 3 383 207 | 74 303 | 61 587 |
| Lines | 1 194 689 | 2 302 096 | 1 195 388 | 2 299 332 | 54 817 | 54 700 |
| Horiz/Vert Lines | 14 709 | 13 502 | 14 707 | 12 623 | 20 953 | 20 918 |
| Rectangles (outline) | 10 089 | 8 888 | 9 905 | 8 630 | 20 877 | 20 709 |
| Rectangles (filled) | 179 944 | 190 795 | 179 937 | 190 335 | 24 239 | 24 941 |
| Circles (filled) | 95 536 | 172 514 | 95 550 | 170 670 | 25 604 | 25 097 |
| Circles (outline) | 96 608 | 278 614 | 96 518 | 276 549 | 24 201 | 25 247 |
| Triangles (outline) | 49 868 | 95 416 | 49 860 | 95 250 | 21 854 | 22 040 |
| Triangles (filled) | 163 432 | 157 333 | 163 418 | 157 051 | 24 923 | 23 745 |
| Rounded rects (outline) | 28 195 | 62 070 | 28 178 | 61 833 | 21 869 | 21 646 |
| Rounded rects (filled) | 214 162 | 215 681 | 214 172 | 215 443 | 24 679 | 25 206 |
| Total | 3 527 290 | 7 257 479 | 3 527 660 | 7 247 760 | 419 567 | 410 279 |

On the display DGX takes half the time: a pixel set alone costs it 9.3 us,
LovyanGFX 25.9 us, which selects the chip four times for each: the column,
the row, the memory write alone, and the pixel after a second memory write.
In memory LovyanGFX sets single pixels faster, and the lines take both the
same; the rest is the transfer of the screen, the same for both.

The board file of LovyanGFX does not draw this panel right as it is. What
was seen on the screen, and where it comes from:

- **The colors are inverted.** `Panel_NV3041A::setInvert()` sends INVON or
  INVOFF by its argument alone and leaves `cfg.invert` out, so the
  `invert = true` of the file does nothing. `invertDisplay(true)` after
  `init()` gives the right colors.
- **Windows land in wrong places** with the `spi_mode = 1` of the file.
  Mode 0, the one DGX uses, cures most of it.
- **Single pixels are lost.** `end_qspi()` sends `0x32 0x00 0x00 0x00` after
  the pixels, with the chip still selected; the panel takes these bytes for
  pixels, and in a window of one pixel they write over it. With the chip let
  go right after the pixels the points are there.
- **Now and then the edge of a window is wrong** even with the three changes
  above. Not traced further.
- **A sprite of the whole screen does not come out.** `writeImage()` sends
  130 560 pixels in pieces of at most 32 767, 120 rows each, and starts each
  piece with a new memory write, which takes the panel back to the start of
  the window, as its own comment says ("restarting it rewinds the window").
  The pieces fall over one another. The times of LovyanGFX in memory are the
  time to send every byte of the picture, not of a right picture.

The times of LovyanGFX in the table were taken with mode 0,
`invertDisplay(true)` and no bytes after the pixels. DGX draws the test on
this board at 40 MHz without these faults, see
[Drawn in memory and sent](#drawn-in-memory-and-sent).

### A CO5300 AMOLED

On the Waveshare ESP32-S3-Touch-AMOLED-1.32, a CO5300 of 466x466 on QSPI at
40 MHz, LovyanGFX 1.3.1 drew nothing. `Panel_CO5300` was set to the glass as
DGX knows it: memory 480 wide, 6 columns in, rotation 2 for MADCTL C0, the
frame buffer of `Panel_AMOLED` on, without which a window at an odd column
is dropped. The panel lit up in one color all over and stayed so whatever
was drawn, directly or through the frame buffer. These changed nothing: the
start of DGX's driver in place of its list, which has no pause after SLPOUT;
the segmented transfers of its SPI bus off (`LGFX_SPI_SCT_DISABLE`); the
lines D2 and D3 held high between quad transfers, as the SPI driver of
ESP-IDF leaves them. There are no times of it.

## JPEG pictures on a CYD

`dgx_jpeg_draw()` beside `drawJpg()` of LovyanGFX 1.2.7 on the CYD, SPI at
40 MHz, the screen 320x240 across, each picture in its middle. The pictures
are photos saved by Pillow at quality 85, 4:2:0 where the table says nothing
else. Both libraries decode with TJpgDec, the Tiny JPEG Decompressor of
ChaN: LovyanGFX with a copy of an older release changed for it, DGX with
R0.03 changed for it in [src/jpeg/tjpgd.c](../src/jpeg/tjpgd.c). Both are
built as [The boards](#the-boards) says. DGX decodes on both processors of
the ESP32, as it does by default, and on one with
`CONFIG_DGX_JPEG_TWO_CORES` off.

Milliseconds from the call to its return, the last pixel on the wire; each
picture drawn over and over, the runs within 3 % of each other:

| Picture | DGX | DGX, one processor | LovyanGFX |
| --- | ---: | ---: | ---: |
| 320x240 | 39 | 47 | 76 |
| 320x240, 4:2:2 | 39 | 56 | 78 |
| 320x240, 4:4:4 | 42 | 70 | 108 |
| 320x240, grayscale | 38 | 40 | 81 |
| 101x77 | 6.0 | 7.3 | 9.5 |
| 101x77, twice as large | 19.5, turned as well | 24.1, turned as well | 22.8 |
| 320x240, half as large | 28 | 55 | 70 |
| 464x464, its middle | 51 | 68 | 168 |
| 240x240, twice as large, its middle | 47 | 61 | 82 |
| 1280x720, a quarter as large | 242 | 502 | 697 |
| 1280x960, a quarter as large | 320 | 664 | 921 |
| 1280x720, an eighth as large | 129 | 138 | 283 |

For the time of the call DGX took 25.6 KB of the heap on both processors,
the stack of its task included, 9.8 KB on one; LovyanGFX 4.4 KB.
Through the same `dgx_jpeg_draw()` the TJpgDec of espressif/esp_jpeg drew
the first picture in 81 ms from the ROM of the ESP32, which takes no
grayscale picture, and in 72 ms built from its source.

Of the 39 ms of DGX, reading the Huffman codes alone takes 9.5 ms: the
picture drawn with one pixel of it on the screen. Into a 16-bit virtual
screen the picture takes 29 ms, 43 on one processor. The wire alone would
take 30.7 ms; it sends a piece while the next one is decoded, so on both
processors the picture waits mostly for the wire. What makes the
difference:

- **Two processors.** A task on the other processor reads the Huffman codes
  and lists what they give, while the one that called makes the pixels of
  the lists and sends them.
- **The colors.** A pixel is written once, in the 16 bits the display
  takes, and the chroma is reckoned once for the pixels that share it.
  LovyanGFX's TJpgDec gives 24-bit colors, which are converted again for the
  panel.
- **The Huffman codes.** A code of up to 8 bits is found at once by a
  table, as libjpeg does, a longer one by the largest code of each length,
  and an AC element whose code and value take 9 bits or fewer is read
  whole by a table, as stb_image does; not by a search through every code
  of the table.
- **The IDCT.** A column of a block with no AC element is skipped, and more
  than half of the columns of a photo are so.
- **What is not seen.** The blocks outside the screen are read and not
  decoded further, and the decoding stops below the screen: 51 ms for the
  middle of 464x464 against 168.

Both send pieces by DMA while the next ones are decoded: DGX gathers blocks
into pieces of about 1 KB, LovyanGFX sends each block with a window of its
own. LovyanGFX also adds a 4x4 Bayer pattern to the brightness; DGX gives the
pixels of TJpgDec R0.03 to the bit.

## Where DGX is still slower

On the SPI bus DGX is slower in small figures than TFT_eSPI and LovyanGFX.
On QSPI it draws them twice as fast as LovyanGFX, and on DSI it is faster in
total and slower in single pixels and lines, see [Beside LovyanGFX on DSI
and QSPI](#beside-lovyangfx-on-dsi-and-qspi). On SPI every drawing goes
through the functions of a screen and a bus, one code for every kind of
display, and each small window pays for that. This is what it costs on the
CYD.

A small figure is many windows. The pixel test shows what one costs: a
pixel set alone is a window and two bytes, 8.1 us with DGX on the CYD,
2.9 us with TFT_eSPI and 3.0 us with LovyanGFX. The same four transfers by
the registers, with nothing around them, took 4.7 us. The rest:

- **The transfers** take 1.2 us each against about 0.7 us: the `spi_ll_*`
  functions write fields of the registers, each a read of the register as
  well, where TFT_eSPI writes whole registers of the ESP32.
- **The functions of a screen and a bus** that a window goes through:
  `set_area()` of the screen, the commands of the bus, the window remembered
  so that bounds that did not change are not sent again. The same code
  draws on a virtual screen, a QSPI display or a DSI display; TFT_eSPI is
  written for its bus alone.
- **A pixel set alone** waits for the pixel before it to be sent, so that
  its two bytes can be written over.

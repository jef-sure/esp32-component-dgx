# Benchmarks

[Русская версия](benchmarks-ru.md)

How fast DGX draws on six boards, beside TFT_eSPI, LovyanGFX and
Adafruit_ILI9341 on one of them and beside LovyanGFX on two more. The test is the PDQ graphics test those
libraries ship; DGX runs it as [examples/graphicstest](../examples/graphicstest).
Times are in microseconds, as the test prints them. [Tcl beside
Lua](#tcl-beside-lua) and [Tcl beside MicroPython](#tcl-beside-micropython)
time scripts, not drawing.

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
- [Tcl beside Lua](#tcl-beside-lua)
- [Tcl beside MicroPython](#tcl-beside-micropython)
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
`dgx_screen_batch_begin()` to `dgx_screen_batch_end()`. The table of the
round ST77916 was made before it did, and that of the JC3248W535 with an
older copy of it: there every pixel and every piece of the logo is a call of
its own.

## The boards

The boards, the first four as they were measured on 2026-10-30, the JC3248W535 on 2026-11-25:

| Board | Chip | Panel | Bus | Upright screen |
| --- | --- | --- | --- | --- |
| CYD, ESP32-2432S028R | ESP32-D0WD-V3, revision 3.1, 240 MHz | ILI9341, 240x320 | SPI2 (HSPI) on pins 14, 13, 12 and 15 of the IO MUX, D/C on 2, 40 MHz | 240x320 |
| Guition JC4827W543 | ESP32-S3 (QFN56), revision 0.2, 240 MHz | NV3041A, 480x272 | QSPI on SPI2, 40 MHz | 272x480 |
| Guition JC1060P470 | ESP32-P4, revision 1.3, 360 MHz | JD9165, 1024x600 | MIPI-DSI, 2 lanes of 750 Mbit/s, one frame buffer in PSRAM | 600x1024 |
| ESP32-S3 dev board with the round module "TFT 1.53 1.0" | ESP32-S3 (QFN56), revision 0.2, 240 MHz | ST77916, 360x360, panel T150XV-C16-04 | QSPI on SPI2, 40 MHz, jumper leads | 360x360 |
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
way. Each test draws its picture into an 8-bit virtual screen of the size of
the display, and one transfer of the whole of it to the display is added to
its time. A byte of that screen is an RGB332 color: 3 bits of red, 3 of green
and 2 of blue. On the way out a table of 256 entries turns each byte into the
display's 16-bit RGB565, so the bus carries RGB565 with only 256 of its
values in use. A 16-bit screen of 240x320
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
into an 8-bit virtual screen, which is then sent once:

| Test | CYD 240x320, display | CYD 240x320, memory | JC4827W543 272x480, display | JC4827W543 272x480, memory | JC1060P470 600x1024, display | JC1060P470 600x1024, memory |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HaD pushColor | 534 152 | 49 106 | 163 983 | 29 499 | 415 527 | 43 324 |
| Screen fill | 31 285 | 32 355 | 13 376 | 14 092 | 3 511 | 40 302 |
| Text | 23 296 | 36 727 | 20 074 | 17 625 | 4 419 | 35 164 |
| Pixels | 623 650 | 68 598 | 1 027 950 | 64 255 | 851 179 | 148 981 |
| Lines | 600 316 | 54 988 | 993 251 | 48 020 | 495 544 | 164 786 |
| Horiz/Vert Lines | 17 045 | 32 434 | 11 882 | 14 156 | 35 666 | 45 197 |
| Rectangles (outline) | 12 261 | 32 454 | 8 326 | 14 075 | 23 022 | 36 094 |
| Rectangles (filled) | 327 487 | 34 963 | 120 996 | 17 448 | 76 543 | 178 354 |
| Circles (filled) | 66 534 | 35 440 | 80 328 | 18 818 | 58 996 | 52 690 |
| Circles (outline) | 50 304 | 34 834 | 81 578 | 17 374 | 53 381 | 46 477 |
| Triangles (outline) | 34 436 | 33 381 | 41 493 | 15 090 | 34 068 | 36 792 |
| Triangles (filled) | 166 325 | 36 349 | 137 311 | 18 136 | 1 476 720 | 71 009 |
| Rounded rects (outline) | 22 708 | 33 232 | 23 852 | 15 034 | 33 305 | 38 365 |
| Rounded rects (filled) | 346 446 | 35 375 | 154 659 | 17 912 | 579 383 | 190 869 |
| Total | 2 856 245 | 550 236 | 2 879 059 | 321 534 | 4 141 264 | 1 128 404 |

The memory columns that draw least show what sending the whole screen takes:
about 32 ms on the CYD, 14 ms on the JC4827W543 with 1.7 times the pixels,
and 35 ms on the JC1060P470 with eight times the pixels. The long rows of
the JC1060P470 on the display are its turned screen and the length of a row
of its frame buffer: see [A MIPI-DSI display](#a-mipi-dsi-display).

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
the pixels of the CYD, so the lines of the test draw more.

The JC1060P470, microseconds, the second round:

| Test | on the display | in memory |
| --- | ---: | ---: |
| HaD pushColor | 415 527 | 43 324 |
| Screen fill | 3 511 | 40 302 |
| Text | 4 419 | 35 164 |
| Pixels | 851 179 | 148 981 |
| Lines | 495 544 | 164 786 |
| Horiz/Vert Lines | 35 666 | 45 197 |
| Rectangles (outline) | 23 022 | 36 094 |
| Rectangles (filled) | 76 543 | 178 354 |
| Circles (filled) | 58 996 | 52 690 |
| Circles (outline) | 53 381 | 46 477 |
| Triangles (outline) | 34 068 | 36 792 |
| Triangles (filled) | 1 476 720 | 71 009 |
| Rounded rects (outline) | 33 305 | 38 365 |
| Rounded rects (filled) | 579 383 | 190 869 |
| Total | 4 141 264 | 1 128 404 |

A fill of 1.2 MB takes 3.5 ms: the PPA does it. The panel is 1024x600 and
the test runs it upright, so a row of the screen runs down a column of the
frame buffer, its pixels 2 KB apart, each on a line of the cache of its own.
A row of 2048 bytes makes that worse than on the 10-inch board below: the
pixels of a column fall into few sets of the cache, which holds 64 rows of a
column, so a pixel of a row finds nothing of the row before it there. That
is what a pixel costs here, 1.4 us where the 10-inch board turned takes 0.40.
It is also why the row of a filled triangle or rounded square longer than
those 64 pixels goes to the PPA, about 0.1 ms each: left to the processor,
the filled triangles took 4.9 s. A picture drawn in memory is sent in the
order of the panel and pays none of it.

The logo goes through the window, and nothing is written back while it is
drawn. The test sends 2048 pixels a call, eight rows of the logo and a part
of the ninth, and the bus writes the whole rows a column of the screen at a
time: the eight pixels of a column lie side by side in a row of the panel and
share a line of the cache. That is 0.34 us a pixel. Written a pixel at a
time, as until 0.11.0, it was 1.4 us, 1 734 100 us for the logo.

The text on the display differs from one round to the next: 4 832 and 4 419
us here. With the code of interrupts kept in the instruction cache,
`CONFIG_DGX_DSI_LOCK_INTERRUPT_CODE`, it was 5% slower when that was measured
with 0.10.16; since 0.11.0 that option is off by default in a build for
revisions below 3, as for this board.

## Beside LovyanGFX on DSI and QSPI

LovyanGFX has a MIPI-DSI bus for the ESP32-P4 since 1.3.0 and QSPI panels on
the ESP32-S3. Version 1.3.1 ran the PDQ test beside DGX on two boards, on
the DSI display beside DGX 0.12.18 and on QSPI beside 0.12.17, both
libraries built with ESP-IDF 5.5.4, GCC 14.2 and `-O2` from the same
settings of the board. The test functions of LovyanGFX are those of its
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

The JC8012P4A1C, microseconds, the second round:

| Test | each call, DGX | each call, LovyanGFX | one batch, DGX | one batch, LovyanGFX | in memory, DGX | in memory, LovyanGFX |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HaD pushColor | 50 287 | 42 811 | 50 316 | 35 923 | 39 023 | 129 487 |
| Screen fill | 5 244 | 27 722 | 5 244 | 27 617 | 42 129 | 123 798 |
| Text | 3 129 | 2 806 | 3 065 | 2 793 | 31 058 | 112 032 |
| Pixels | 252 015 | 260 838 | 252 000 | 260 832 | 211 733 | 283 014 |
| Lines | 734 413 | 772 094 | 620 866 | 443 680 | 252 918 | 426 602 |
| Horiz/Vert Lines | 42 936 | 108 171 | 42 379 | 57 634 | 51 038 | 133 109 |
| Rectangles (outline) | 29 073 | 50 641 | 27 271 | 24 999 | 36 813 | 118 612 |
| Rectangles (filled) | 152 508 | 818 027 | 152 462 | 816 217 | 387 941 | 490 728 |
| Circles (filled) | 87 556 | 91 671 | 76 339 | 63 893 | 68 225 | 157 572 |
| Circles (outline) | 87 613 | 99 888 | 74 475 | 72 647 | 59 477 | 153 390 |
| Triangles (outline) | 40 989 | 35 891 | 34 064 | 20 566 | 36 504 | 122 004 |
| Triangles (filled) | 260 548 | 258 710 | 260 304 | 258 167 | 124 364 | 225 963 |
| Rounded rects (outline) | 40 761 | 56 406 | 34 999 | 30 242 | 41 677 | 124 034 |
| Rounded rects (filled) | 280 024 | 820 422 | 272 575 | 797 812 | 400 120 | 510 711 |
| Total | 2 067 096 | 3 446 098 | 1 906 359 | 2 913 022 | 1 783 020 | 3 111 056 |

DGX fills a large rectangle by the PPA: a screen in 5.2 ms where the
processor of LovyanGFX takes 27.7, and the filled rectangles and rounded
squares in a third to a fifth of the time. An 8-bit picture of the screen
goes to the display in about 40 ms with DGX and about 120 with LovyanGFX,
which is most of every test in memory.

A single pixel costs both libraries 0.25 us. LovyanGFX is faster at a line
drawn in a batch, 1.4 times, and at the outlines of triangles. A pixel of DGX
is set in the screen function of the bus itself: its place comes from three
numbers worked out when the orientation is set, the changed range of memory
and its weight are kept there too, and nothing is called on the way. With
one frame buffer the range is written back while the batch is still open,
each time it grows to the size of the cache, which takes 8 ms of the 252 of
the pixel test. LovyanGFX writes the pixel through a table of rows and leaves
the write-back to the end.

This is seen on the display as well, with one frame buffer: it shows only what
has reached PSRAM. LovyanGFX writes the cache back when the outermost
`endWrite()` returns, and until then the lines get to PSRAM in the order the
cache evicts them. A long drawing in one batch then appears in pieces, with
gaps that fill in later; DGX looked so on this board with its own write-back
during a batch turned off. With it the picture appears in the order it is
drawn: see [The cache and PSRAM](dsi-display-en.md#the-cache-and-psram).

### The same board turned

The JC8012P4A1C turned a quarter round to 1280x800: DGX by
`dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true)`,
LovyanGFX by `setRotation(1)`, which put the screen on the panel the same
way. A row of the screen is now a column of the frame buffer: neighbouring
pixels of it lie 1600 bytes apart, each in a line of the cache of its own.
The picture in memory is 1280x800 as well.

The JC8012P4A1C turned to 1280x800, microseconds, the first round:

| Test | each call, DGX | each call, LovyanGFX | one batch, DGX | one batch, LovyanGFX | in memory, DGX | in memory, LovyanGFX |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HaD pushColor | 73 083 | 140 729 | 72 864 | 134 899 | 77 439 | 658 248 |
| Screen fill | 5 248 | 27 749 | 5 247 | 27 636 | 73 519 | 646 110 |
| Text | 3 365 | 2 901 | 3 197 | 2 668 | 62 478 | 634 703 |
| Pixels | 412 817 | 318 550 | 412 700 | 318 354 | 243 056 | 805 296 |
| Lines | 737 259 | 800 856 | 621 857 | 470 471 | 241 064 | 923 792 |
| Horiz/Vert Lines | 42 682 | 109 207 | 42 134 | 58 449 | 312 249 | 883 498 |
| Rectangles (outline) | 29 373 | 50 567 | 27 523 | 25 190 | 142 406 | 719 180 |
| Rectangles (filled) | 152 627 | 817 691 | 152 538 | 816 284 | 457 586 | 1 044 410 |
| Circles (filled) | 84 492 | 149 132 | 67 020 | 123 038 | 132 709 | 709 665 |
| Circles (outline) | 76 203 | 91 614 | 55 712 | 63 941 | 135 325 | 715 922 |
| Triangles (outline) | 52 568 | 39 972 | 51 489 | 24 847 | 67 995 | 643 724 |
| Triangles (filled) | 465 551 | 1 314 767 | 465 202 | 1 314 344 | 167 471 | 757 074 |
| Rounded rects (outline) | 40 759 | 56 987 | 34 937 | 30 873 | 133 306 | 709 361 |
| Rounded rects (filled) | 1 021 011 | 2 302 192 | 1 022 172 | 2 278 252 | 460 862 | 1 055 677 |
| Total | 3 197 038 | 6 222 914 | 3 034 592 | 5 689 246 | 2 707 465 | 10 906 660 |

The rows of a filled triangle or rounded square are columns of the panel a
pixel wide. DGX fills one next to the one before by the processor, since
they share lines of the cache, and a large one standing apart by the PPA:
the filled triangles take 0.47 s against 1.31, the rounded squares 1.02 s
against 2.28. An 8-bit picture of the screen goes to the display in about
62 ms with DGX, which makes it 32 columns of the panel at a time, and in
about 635 with LovyanGFX: the text in memory is little more than that.

LovyanGFX is faster at pixels and lines here: a single pixel costs it 0.31
us and DGX 0.40. Of the 0.40, 0.15 is the cache written back: the pixels of a
row lie a row of the panel apart, a line of the cache each, and are counted
so, though the 31 rows beside lie in the same lines; the cache is written
back every row and a half.

Both libraries draw the lines along the axes and the outlines into the
picture of 1280x800 in memory much slower than into the one of 800x1280:
the horizontal and vertical lines take about 250 ms past sending the
picture with DGX and with LovyanGFX alike, against about 20 upright. The
cause is the length of a row, 1280 bytes, a multiple of 256: the bytes of a
column then fall into a quarter of the sets of the cache or fewer, and a
line of 800 rows does not fit in it. Vertical lines every 5 columns over
800 rows of a picture in PSRAM, stored a byte at a time, cost per pixel:

| Row, bytes | 800 | 1024 | 1152 | 1272 | 1280 | 1288 | 1408 | 1536 | 1600 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| ns a pixel | 60 | 1014 | 117 | 50 | 965 | 54 | 108 | 978 | 51 |

The test of the lines along the axes in a DGX virtual screen of 8 bits takes
199 ms at 1280x800, 12.5 at 1272x800 and 13.8 at 1288x800. Over a picture of
1024x600 it takes 125 ms in a screen 1024 wide and 11 ms in one 1040 wide.
When DGX makes a screen in PSRAM whose column the cache does not hold, it
says so in the log and names a width at which it does; what to do with the
width is in the recipe
["When lines down a virtual screen are slow"](cookbook-en.md#when-lines-down-a-virtual-screen-are-slow).

A column fits in the cache while it is no taller than 512 rows at a row of
1280 bytes, 128 at a row of 1024 and 64 at a row of 2048. Below that height
the length of a row does no harm: at a row of 1024 bytes columns of 128 rows
cost 47 ns a pixel, and columns of 256 rows cost 1013.

A column can also be written past the cache. Two ways were measured: by the
2D DMA from a strip of the color in internal memory, and by the processor
through the direct address of the PSRAM, 0x40000000 above the usual one.
Before either, the cache over the column is written to memory and dropped,
and that time is in the figures. Two boards were measured: the JC8012P4A1C
with an ESP32-P4 of revision 3.2 and the JC1060P470 with one of revision 1.3,
at 360 MHz and with the PSRAM at 200 MHz. The display is either not started
or running: DGX shows a still picture, and the scan reads the frame buffer
from the PSRAM all the while. An 8-bit picture in PSRAM, vertical lines every
5 columns, ESP-IDF 5.5.4, microseconds a column:

| Board | Display | Row and height of the column | Through the cache | 2D DMA | Direct address |
| --- | --- | --- | ---: | ---: | ---: |
| JC8012P4A1C | not started | 1280 bytes, 800 rows | 773 | 120 | 91 |
| JC8012P4A1C | not started | 1024 bytes, 600 rows | 602 | 100 | 71 |
| JC8012P4A1C | not started | 1024 bytes, 64 rows | 0.7 | 46 | 17 |
| JC8012P4A1C | running | 1280 bytes, 800 rows | 999 | 151 | 121 |
| JC8012P4A1C | running | 1024 bytes, 600 rows | 781 | 124 | 95 |
| JC8012P4A1C | running | 1024 bytes, 64 rows | 0.7 | 49 | 18 |
| JC1060P470 | not started | 1280 bytes, 800 rows | 905 | 152 | 105 |
| JC1060P470 | not started | 1024 bytes, 600 rows | 707 | 128 | 82 |
| JC1060P470 | not started | 1024 bytes, 64 rows | 0.8 | 65 | 20 |
| JC1060P470 | running | 1280 bytes, 800 rows | 1081 | 175 | 128 |
| JC1060P470 | running | 1024 bytes, 600 rows | 847 | 145 | 102 |
| JC1060P470 | running | 1024 bytes, 64 rows | 0.7 | 67 | 24 |

On the JC8012P4A1C the 2D DMA costs about 41 us a call and 0.1 us a row of
the column, the direct address about 11 us for dropping the cache and the
same 0.1 us a row. A running display makes everything that goes to the PSRAM
20 to 30% dearer and leaves the three ways in the same order. At 16 bits and
a row of 2048 bytes a column of 600 rows costs 605 us through the cache and
105 by the 2D DMA on the JC8012P4A1C. At a row length that is no multiple of
256 the cache is faster than both: a column of 800 rows at a row of 1288
bytes costs 44 us through it.

Under ESP-IDF 6.1 the figures are the same within 4 us on both boards.
ESP-IDF 6.1 writes through the direct address of the PSRAM itself: that is
how it reaches the lists of the GDMA that lie in external memory
(`gdma_link.c`); 5.5.4 applies the offset to internal memory only. With
encrypted PSRAM the direct address was not tried: there was no board with
it. A virtual screen of DGX writes its columns through the cache.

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

The board file of LovyanGFX 1.3.1 does not draw this panel right as it is;
1.3.2 fixes it, see below. What was seen on the screen with 1.3.1, and where
it comes from:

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

LovyanGFX 1.3.2 [fixes these faults](https://github.com/lovyan03/LovyanGFX/issues/1037):
`cfg.invert` is taken into account, no bytes follow the pixels, the pieces of
a picture after the first go with 0x3C (memory write continue), and the board
file uses mode 0. With these fixes the test drew right on this board, straight
to the display and through a sprite of the whole screen, and no wrong edge of
a window was seen in several rounds. A program that calls
`invertDisplay(true)` to correct the colors has to drop that call.

The times of LovyanGFX in the table are of 1.3.1, taken with mode 0,
`invertDisplay(true)` and no bytes after the pixels. DGX draws the test on
this board at 40 MHz without these faults, see
[Drawn in memory and sent](#drawn-in-memory-and-sent).

### A CO5300 AMOLED

On the Waveshare ESP32-S3-Touch-AMOLED-1.32, a CO5300 of 466x466 on QSPI at
40 MHz, LovyanGFX 1.3.1 drew nothing. `Panel_CO5300` was set to the panel as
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

## Tcl beside Lua

The [Tcl of DGX](tcl-en.md) beside Lua 5.5.1, the component
[espressif/lua](https://components.espressif.com/components/espressif/lua),
on fourteen small programs written in both languages, each in the way usual
for its language, in Tcl with vectors where they help:

| Task | What the program does |
| --- | --- |
| `balls` | Moves 10 balls for 50 steps, with bounces: objects with a method, floats |
| `circles` | Draws 10 circles by Bresenham's algorithm, each point by a call of a function in C that only counts it |
| `fire` | Computes 20 frames of a flame on a field of 362x10, each cell from four around it |
| `heapsort` | Sorts 300 numbers with a heap |
| `levenshtein` | Finds how many letters to change to make one text of another |
| `life` | Runs 8 generations of Conway's Life on a field of 16x16 |
| `mandelbrot` | Counts the iterations of the Mandelbrot set on a grid of 24x16, 30 a point at most: floats |
| `maze` | Finds the shortest way through a maze of 20x15 cells, with a queue and a dictionary of the cells visited |
| `nmea` | Checks and parses 4 lines of a GPS receiver, 5 times |
| `plasma` | Computes 20 frames of a plasma on a field of 64x32: two waves of a sine and a shift of the colors, all by the number of the frame |
| `queens` | Counts the ways to place 6 queens on a board of 6x6, by recursion |
| `sieve` | Counts the primes below 2000 by the sieve of Eratosthenes |
| `sound` | Finds the mean, the peak, the power and the crossings of zero of 1000 samples, 5 times |
| `words` | Counts the words of a text and sorts them by their number, 5 times |

In Tcl `fire`, `heapsort`, `life`, `plasma`, `sieve` and `sound` keep their
numbers in [vectors](tcl-reference-en.md#the-vector-commands), arrays of
numbers of one type; in Lua they are in tables, its only kind of array.

Both print the same answers. The programs are compiled on the computer, Tcl
to a module of DGX and Lua to its bytecode, and embedded in the firmware.
Both interpreters have integers and floats of 32 bits, as is the default of
the component of Lua. The firmware is built with ESP-IDF 5.5.4, GCC 14.2 and
`-O2`, the flash is QIO at 80 MHz, and the code of both runs from flash
through the cache. The boards are:

- a board with an ESP32 (ESP32-D0WDQ6) at 240 MHz;
- a Waveshare ESP32-S3-Zero, an ESP32-S3 at 240 MHz with the instruction
  cache of 16 KB it has by default;
- a Waveshare board with an ESP32-P4 at 400 MHz.

The time of a program in milliseconds, the median of 5 runs, without the
loading; and the most RAM it took on the ESP32 in KB, the interpreter and the
headers of the heap included:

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

By the geometric mean of the fourteen, a Tcl program takes 64% of the time of
the Lua one on the ESP32, 66% on the ESP32-S3 and 54% on the ESP32-P4.

Tcl is ahead most where one command computes many elements of a vector, by
[`vector for`](tcl-reference-en.md#vector-for) or `vector reduce`: in `fire`,
`life`, `plasma` and `sound` it is 3.1 to 4.7 times as fast as Lua on the
ESP32, 2.8 to 6.1 times on the ESP32-S3 and 4.9 to 7.8 times on the ESP32-P4.
The last two chips have vector instructions, and these commands use them.

Where Lua is faster:

- `heapsort`: Tcl takes 1.3 to 1.4 times as long. The elements are read and
  written one by one, and one element of a vector costs about as much as that
  of a list.
- `maze`: 1.2 times on the ESP32, 1.3 on the ESP32-P4 and 1.5 on the
  ESP32-S3. The Tcl program keeps the visited cells in a dictionary under
  lists of two numbers, the Lua one in a table under one integer.
- `queens` on the ESP32, 1.2 times.
- `balls`, by 5 to 13%, and `words` on the ESP32-S3, by 9%.

### The layout of the code on the ESP32

The ESP32 has one cache of 32 KB for its code and constants, and the time of a
program there depends on which functions share a place in it, that is on where
the linker put them. So the figures of the ESP32 are the means of several
builds with random gaps between the files of the interpreter: five of Lua and
of the Tcl programs with vectors, which are `fire`, `heapsort`, `life`,
`plasma`, `sieve` and `sound`, and fifteen of the other Tcl programs. The
fastest and the slowest of them, in milliseconds:

| Task | Tcl | Lua |
| --- | ---: | ---: |
| `balls` | 7.2 to 10.5 | 6.3 to 10.0 |
| `circles` | 2.6 to 2.7 | 3.2 to 3.2 |
| `fire` | 47.3 to 49.0 | 227.1 to 227.4 |
| `heapsort` | 12.4 to 15.1 | 9.0 to 9.1 |
| `levenshtein` | 12.1 to 18.4 | 27.9 to 45.5 |
| `life` | 7.4 to 8.1 | 25.4 to 37.8 |
| `mandelbrot` | 13.2 to 16.1 | 15.5 to 15.5 |
| `maze` | 10.8 to 15.3 | 8.2 to 14.5 |
| `nmea` | 20.3 to 23.9 | 24.1 to 25.8 |
| `plasma` | 16.4 to 20.0 | 69.4 to 75.6 |
| `queens` | 7.9 to 15.6 | 8.1 to 8.2 |
| `sieve` | 4.3 to 4.4 | 5.0 to 5.1 |
| `sound` | 7.0 to 7.3 | 22.0 to 22.3 |
| `words` | 10.9 to 13.6 | 10.5 to 14.9 |

With the fastest build of each program taken instead of the mean, Tcl takes 64%
of the time of Lua. The figures of the ESP32-S3 are the means of as many
builds, those of the ESP32-P4 are of one, or of three for the Tcl programs
without vectors.

### The ESP32-S3 with a cache of 32 KB

`CONFIG_ESP32S3_INSTRUCTION_CACHE_32KB` gives the ESP32-S3 an instruction cache
of 32 KB, for which it takes 16 KB of RAM. The same programs on the same
ESP32-S3-Zero, in milliseconds, with 16 KB as above and with 32 KB, where the
figures are the means of five builds:

| Task | Tcl, 16 KB | Tcl, 32 KB | Lua, 16 KB | Lua, 32 KB |
| --- | ---: | ---: | ---: | ---: |
| `balls` | 6.0 | 5.2 | 5.4 | 5.0 |
| `circles` | 2.3 | 2.1 | 2.7 | 2.5 |
| `fire` | 30.6 | 25.3 | 185.2 | 184.8 |
| `heapsort` | 9.7 | 9.5 | 7.5 | 7.1 |
| `levenshtein` | 9.7 | 9.3 | 19.0 | 18.0 |
| `life` | 6.9 | 5.4 | 19.7 | 19.3 |
| `mandelbrot` | 10.2 | 10.0 | 12.6 | 12.4 |
| `maze` | 9.8 | 7.3 | 6.5 | 5.4 |
| `nmea` | 27.5 | 13.9 | 29.7 | 14.8 |
| `plasma` | 15.9 | 8.6 | 56.6 | 56.2 |
| `queens` | 6.6 | 6.2 | 6.7 | 6.5 |
| `sieve` | 3.4 | 3.1 | 4.3 | 3.9 |
| `sound` | 5.6 | 3.9 | 17.7 | 17.3 |
| `words` | 11.3 | 7.8 | 10.4 | 6.9 |

By the geometric mean, Tcl takes 21% less time with the larger cache and Lua
12% less, so Tcl takes 60% of the time of Lua instead of 66%.

- Programs that call many different functions gain most: `nmea` takes half the
  time in both languages, `words` a third less.
- In `sound`, `life`, `plasma` and `fire` the code that prepares an expression
  for a vector fits in the cache together with the rest of the program. Tcl is
  4.5, 3.6, 6.5 and 7.3 times as fast as Lua there. Lua itself gains
  2% at most, as its loops are short.
- The layout of the code hardly matters: the slowest build of a program takes
  5% more time than the fastest at most, and 16% in `nmea`.

### RAM and flash

An interpreter with no program loaded takes 0.3 KB of the heap in Tcl, and
8.4 KB in Lua with its libraries `base`, `table`, `string` and `math`. A
module of Tcl runs in place in flash, while Lua copies the bytecode to the
heap. Values Tcl no longer needs are freed at once, those of Lua by its
garbage collector, here with its default settings. With all that a Tcl
program took 34% of the RAM of the Lua one, by the geometric mean; the
least difference is in `maze`, 73%, and the greatest in `nmea` and `sieve`,
21%. An element of a vector takes 1 to 4 bytes, by its type. Up to 4 KB of the RAM of Tcl are the steps of `vector for` and
`vector reduce` it keeps for the next call. Lua
can also leave a part of the bytecode in flash, loaded as a fixed buffer
(mode `B`): that saves it 2.2 KB at most here and is not in the table.
Another 0.4 KB of Tcl are static variables of the program and are not in the
table either. The option [`DGX_TCL_PAGES`](tcl-c-api-en.md#pages-of-small-pieces)
is on, as it is by default: it makes scripts faster for about 1 KB of RAM, and
that kilobyte is in the figures of Tcl.

Flash on the ESP32, built with `-O2`, without the programs themselves: 141 KB
for Lua with its compiler and the four libraries, 300 KB for Tcl with the
commands these programs call. Of that 41 KB are the `vector` commands, which a
firmware without vectors does not hold, and 15 KB the copies of a table told
of in
[Speed and the instruction cache](tcl-c-api-en.md#speed-and-the-instruction-cache).
So Tcl takes about 160 KB of flash more, and 5 to 22 KB of RAM less in thirteen
of the programs, 50 KB in `fire`. On a chip with 4 MB of
flash and some 300 KB of free RAM, a kilobyte of flash usually matters less
than a kilobyte of RAM.

## Tcl beside MicroPython

The programs of [Tcl beside Lua](#tcl-beside-lua), written once more in
Python, beside MicroPython 1.29.0, on the same boards. The answers are the
same. Python keeps numbers in lists: with `bytearray` and `array` these
programs take less RAM but run longer, `plasma` by 12 to 35% and the others by
1 to 14%.

MicroPython is its port for the ESP32 built from source with its own settings,
which keep the core of the interpreter, 7.4 KB, in IRAM, and with those of the Tcl
firmware for the rest: ESP-IDF 5.5.4, `-O2`, the processor at 240 MHz (the
ESP32-P4 at 400 MHz), the flash QIO at 80 MHz, no PSRAM. The programs are
compiled on the computer and frozen in the firmware, so their bytecode stays
in flash. All the code of Tcl runs from flash.

The time of a program in milliseconds, the median of 5 runs, without the
loading:

| Task | ESP32, Tcl | ESP32, MicroPython | S3, Tcl | S3, MicroPython | P4, Tcl | P4, MicroPython |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `balls` | 8.0 | 16.3 | 6.0 | 13.4 | 2.7 | 7.3 |
| `circles` | 2.7 | 6.3 | 2.3 | 5.2 | 1.1 | 2.9 |
| `fire` | 48.0 | 772.7 | 30.6 | 633.5 | 14.0 | 350.6 |
| `heapsort` | 13.0 | 35.1 | 9.7 | 28.7 | 5.1 | 15.3 |
| `levenshtein` | 13.8 | 46.0 | 9.7 | 34.2 | 5.5 | 19.9 |
| `life` | 7.7 | 42.9 | 6.9 | 34.9 | 2.3 | 19.8 |
| `mandelbrot` | 13.5 | 132.9 | 10.2 | 111.8 | 6.2 | 55.8 |
| `maze` | 13.2 | 42.9 | 9.8 | 34.5 | 4.3 | 20.9 |
| `nmea` | 21.6 | 22.4 | 27.5 | 21.3 | 3.9 | 6.2 |
| `plasma` | 18.2 | 250.2 | 15.9 | 174.2 | 4.3 | 97.7 |
| `queens` | 9.8 | 32.1 | 6.6 | 23.7 | 3.6 | 12.6 |
| `sieve` | 4.3 | 18.7 | 3.4 | 15.2 | 1.8 | 8.5 |
| `sound` | 7.2 | 78.1 | 5.6 | 64.3 | 1.7 | 34.4 |
| `words` | 12.0 | 29.8 | 11.3 | 18.8 | 3.7 | 8.4 |

By the geometric mean of the fourteen, MicroPython takes 4.3 times as long as
Tcl on the ESP32, 4.2 times on the ESP32-S3 and 5.4 times on the ESP32-P4. The
figures of MicroPython on the ESP32 and the ESP32-S3 are the means of three
builds, those on the ESP32-P4 are of one.

- `fire` takes 16 to 25 times as long, `sound` 11 to 21 times, `plasma` 11 to 23
  times and `life` 5 to 9 times: in Tcl one command computes all the elements of
  a vector, in Python every element goes through the interpreter.
- `mandelbrot` takes 9 to 11 times as long: every float MicroPython computes
  is a new object on the heap, while Tcl keeps it in the variable itself.
- `nmea` is faster in MicroPython on the ESP32-S3. The program calls many
  different functions, and the cache of 16 KB does not hold them, so Tcl waits
  for the flash more than half of the time: with its code in IRAM, by the
  option `DGX_TCL_IN_IRAM`, it takes 12 ms instead of 27.
- With `@micropython.native` on every function, which makes machine code of
  it, MicroPython takes 3.0 times as long as Tcl on the ESP32 and 2.9 times on
  the ESP32-S3.

### The RAM of MicroPython

MicroPython takes a heap of 64 KB from the system when it starts, whatever
the program needs, and gives out memory inside it. Its garbage collector runs
when that heap is full. So there are two figures beside that of Tcl, all on
an ESP32 and in KB:

- **peak** is the most that was in use in the heap of 64 KB, garbage not yet
  collected included. The figures of Lua above are taken in the same way,
  with the default settings of its collector;
- **least heap** is the smallest heap in which the program still runs to its
  end, found by trying from 1 KB up. It includes the tables of the collector,
  which the peak does not, so it may be the larger of the two.

| Task | Tcl | MicroPython, peak | MicroPython, least heap |
| --- | ---: | ---: | ---: |
| `balls` | 5.1 | 26.2 | 2.2 |
| `circles` | 3.2 | 0.7 | 1.0 |
| `fire` | 15.4 | 31.1 | 31.2 |
| `heapsort` | 5.0 | 2.8 | 2.8 |
| `levenshtein` | 5.5 | 42.8 | 2.3 |
| `life` | 9.4 | 13.3 | 6.3 |
| `mandelbrot` | 3.2 | 54.7 | 1.0 |
| `maze` | 15.0 | 10.3 | 10.6 |
| `nmea` | 5.8 | 19.2 | 1.8 |
| `plasma` | 10.0 | 54.7 | 11.8 |
| `queens` | 3.9 | 1.3 | 1.0 |
| `sieve` | 5.4 | 13.3 | 8.9 |
| `sound` | 9.2 | 5.2 | 5.1 |
| `words` | 8.2 | 26.9 | 4.1 |

- By the geometric mean, Tcl takes 55% of the peak of MicroPython. Programs
  that make many short-lived values fill the heap of MicroPython with garbage,
  while Tcl frees a value as soon as it is not needed. `mandelbrot` fills the
  64 KB 11 times, `plasma` 7 times.
- The least heap is smaller than the RAM of Tcl in every program but `fire`,
  `plasma` and `sieve`, and with a `bytearray` in place of the lists it is in
  these three as well, 8.8, 3.9 and 4.9 KB. An element of a list takes 4 bytes in MicroPython and 8
  in Tcl; an element of a vector takes 1 to 4 bytes.
- With a heap as large as the RAM Tcl takes, MicroPython is hardly slower than
  with 64 KB: by 17% in `mandelbrot`, by 9% at most in the others. The lists of
  `fire`, `plasma` and `sieve` do not fit in such a heap. The size of the heap at the
  start is set when the firmware is built.
- The figure of Tcl includes 2 KB of the stack for its procedures. In
  MicroPython their frames lie on the stack of the task, which is not in the
  table: the task used up to 3.2 KB of it, and 1.7 KB in Tcl. Static variables
  are not in the table either, 1.3 KB in MicroPython and 0.4 KB in Tcl. With
  both added, the smallest programs, `circles` and `mandelbrot`, need about
  5.5 KB in either language.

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

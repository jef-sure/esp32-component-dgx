# DGX Chart Demo

Charts of values on a CYD with an ILI9341 display, four pages in turn:

1. **A day of weather.** The temperature of 48 half hours as a smooth curve
   with a translucent area under it, the rain as bars of a scale of their own
   on the right, a gap where the sensor was off, and axes on three sides. The
   scales are found from the values, and the lines of the grid stand on the
   steps of the left one, as its ticks do.
2. **Values that move left.** A new value comes in at the right edge, and the
   rest move left by a place, about 19 times a second: the program waits
   25 ms after each, and drawing it and sending the field take 28 ms on a
   CYD. The chart is drawn on a virtual
   screen, which moves its picture in memory and draws only the strips at its
   edges; the field then goes to the display.
3. **A sweep.** A new value takes the place of the oldest, from left to right
   and round again, with a gap after it. The chart is drawn straight onto the
   display: only the strips of columns around the new value are drawn and
   sent.
4. **A pie and a ring** of the same five values, which change every 1.5 s.

The values are the program's own arrays of `int32_t`: the chart reads them
and keeps no copy. Temperatures are kept in tenths of a degree, and the axis
writes them with one digit after the point.

What each page takes to draw goes to the serial log.

CYD wiring:

- MOSI GPIO 13, MISO GPIO 12, SCLK GPIO 14
- CS GPIO 15, DC GPIO 2, no reset pin, backlight GPIO 21
- SPI2 at 40 MHz

Build and flash from this directory:

```sh
idf.py set-target esp32
idf.py flash monitor
```

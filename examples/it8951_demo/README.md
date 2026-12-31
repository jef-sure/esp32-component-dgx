# DGX IT8951 Demo

The M5Paper: an ESP32 with an e-paper panel of 960x540 and 16 grays behind an
IT8951, on SPI, with the driver of DGX.

The wiring is that of the board:

| Signal | GPIO |
|--------|------|
| SCK    | 14   |
| MOSI   | 12   |
| MISO   | 13   |
| CS     | 15   |
| HRDY   | 27   |
| CS of the SD card, on the same bus | 4 |
| power of the board, high | 2 |
| power of the panel, high | 23 |

The controller has no D/C line, and the panel no reset line. The picture takes
260 KB, in PSRAM.

Drawing changes the picture in memory only; `dgx_it8951_refresh()` sends what
has changed and the panel shows it, in one of five modes.

The demo shows:

- the 16 grays, and figures with hard and with soft edges;
- the same strip of grays in every mode: GC16 and GL16 have 16 of them, DU4
  four, DU and A2 black and white;
- a counter in A2, the fastest mode, then the last number again in GC16,
  twice, which clears what is left of those before it;
- the eight ways the screen can lie on the panel, each with its axes, the
  letter F and its name; four of them are seen in a mirror;
- the first picture again, which stays: the panel keeps it with no power.

The log has the time of each refresh.

Build and flash it from this example directory:

```sh
idf.py set-target esp32
idf.py -p /dev/ttyUSB0 flash monitor
```

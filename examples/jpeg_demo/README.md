# DGX JPEG Pictures Demo

JPEG pictures on a CYD with an ILI9341 display, drawn by `dgx_jpeg_draw()`
one scene after another, each for three seconds with the time it took on
the line under it:

- **A picture of the size of the screen**, 320x240, from flash.
- **A picture four times as large each way**, 1280x960, read piece by piece
  by a function of the program, as from a card or the network, and decoded
  a quarter as large. The picture is never whole in memory.
- **The same large picture at its own size**, moving under the screen from
  left to right: only the part on the screen is decoded.
- **A picture decoded half as large and shown twice as large**, with
  `DGX_VSCREEN_SCALE(2)`.
- **An eighth of the large picture, turned** a quarter clockwise with
  `DGX_VSCREEN_ORIENTED(DgxOutputRotate90CW)`.

The pictures are embedded as they are, by `EMBED_FILES` in
`main/CMakeLists.txt`, and decoded on the board. JPEG pictures need
`CONFIG_DGX_ENABLE_VSCREEN`, which `sdkconfig.defaults` turns on. The CYD
decodes on both of its processors, as `CONFIG_DGX_JPEG_TWO_CORES` does by
default.

The two pictures are a landscape drawn by `make_photos.py` with Pillow and
numpy; run it after changing the scene.

On a CYD, SPI at 40 MHz, ESP-IDF 5.5.4:

| Scene | Time |
| --- | --- |
| 320x240 from flash | 39 ms |
| 1280x960 read piece by piece, a quarter as large | 299 ms |
| 1280x960, the part on the screen | 57 to 60 ms |
| 320x240 half as large, twice as large | 71 ms |
| 1280x960 an eighth as large, turned | 121 ms |

CYD wiring:

- MOSI GPIO 13, MISO GPIO 12, SCLK GPIO 14
- CS GPIO 15, DC GPIO 2, no reset pin, backlight GPIO 21
- SPI2 at 40 MHz

Build and flash from this directory:

```sh
idf.py set-target esp32
idf.py flash monitor
```

On the computer, in a window of SDL2 in place of the CYD, with the same
`main/main.c`, from a shell without ESP-IDF activated:

```sh
make run
```

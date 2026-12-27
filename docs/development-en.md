# How DGX is built and tested

How the parts of DGX fit together, how its tests run on a computer, and
where things lie in the repository.

## How it fits together

Everything above the transport layer talks to a `dgx_screen_t` vtable. Bus
backends produce a `dgx_bus_protocols_t`. Driver constructors return a
`dgx_screen_t *`, which on a hardware panel is a `dgx_screen_with_bus_t`. The
drawing and font code never touches SPI, QSPI, I2C or P8 directly — it only goes through the screen vtable. Monochrome panels keep a
RAM page buffer and flush it to the controller, and the ST7920 driver reuses
the color virtual screen the same way. A MIPI-DSI display is sent a frame
buffer all the time; its bus takes the window and the pixels a driver sends,
as a display with memory of its own does, and puts them into that buffer.

```text
application
  └─ dgx_draw.h / dgx_font.h / dgx_hw_font.h / dgx_gauge.h / dgx_morph.h
        └─ dgx_screen_t  (vtable)
              ├─ dgx_screen_with_bus_t  → bus backend (SPI / QSPI / I2C / P8 / DSI)
              ├─ dgx_bw_vscreen_t       → 1-bit RAM buffer
              ├─ dgx_vscreen_t          → color RAM buffer
              └─ vscreen_2h             → composes two child screens
```

The functions a display behind a bus runs for every window and every short
transfer, and the basic shapes made of such windows, carry `DGX_HOT`
(`src/dgx_hot_priv.h`). The linker fragment that `CMakeLists.txt` writes
gathers them in one piece of flash, so that on an ESP32 they cannot push each
other out of its flash cache: see
[Where the code lies in flash](benchmarks-en.md#where-the-code-lies-in-flash).
A new function on that way gets the mark. The piece has to stay shorter than
16 KB, a way of that cache; the link map of a build shows it as the
`.dgx_hot` sections.

## How calls are named and shaped

The rules a new call follows. What DGX 1.0 promises to keep, and how to move
to it from an earlier version, is in [The API of DGX 1.0](changes-1.0-en.md).

- **Names.** `dgx_<thing>_<verb>()`. A filled figure is `dgx_fill_*()`, an
  outline or a line `dgx_draw_*()`. A call that takes its choices in a
  structure beside one that takes none ends in `_with`:
  `dgx_spi_init_with()`, `dgx_hw_writing_begin_with()`. Types are
  `typedef struct dgx_xxx_t { ... } dgx_xxx_t;`, constants `DGX_XXX`.
- **Making and freeing.** `_init()` makes a screen or a bus, freed by
  `dgx_screen_destroy(&scr)` and `dgx_bus_dispose(&bus)`. `_create()` makes
  any other object on the heap, and its `_destroy(&object)` takes the address
  of the pointer, clears it, and accepts `NULL` and a pointer to `NULL`.
  The plan of a dot morph is made by `dgx_morph_plan()` and
  `dgx_morph_text_plan()` and freed the same way, by `dgx_morph_destroy()`
  and `dgx_morph_text_destroy()`. `_begin()` fills a structure the caller
  owns: nothing to free.
- **Results.** A constructor returns the object or `NULL`, with the reason in
  the log. An operation a screen may not support returns `esp_err_t`, with
  `ESP_ERR_NOT_SUPPORTED` for that. A question returns `bool`.
- **Coordinates.** `int` in the arguments of a call, `int16_t` in stored
  data: glyphs, points, tables. A rectangle a program gives is `x, y, width,
  height`. The functions of a screen itself, `set_area()`, `update_screen()`
  and `dgx_screen_touch()`, take bounds, `left, right, top, bottom`, both
  ends inclusive.
- **Angles.** Degrees, counter-clockwise, 90 up. The sweep of a gauge is the
  one exception: positive is clockwise, as a dial reads.
- **Looks are arguments.** How a drawing looks is said in the call: the pen
  in the width (`DGX_PEN_SOFT | width`), the way of a transfer in its flags
  (`DGX_VSCREEN_*`), a text in its context. A screen has no drawing mode.
- **Callbacks.** `user_data` is the first argument.
- **A faster way is not a new call.** A special case hardware or a shorter
  loop can serve is recognised inside the call a program already makes.
- **The clip, not the screen.** Code that writes pixels cuts them by the
  clip of the screen, `dgx_clip_left()`, `dgx_clip_right()` and the two
  others of `src/dgx_clip_priv.h`, never by 0 and the width and height; the
  pitch of the memory stays the width. A call whose figure misses the clip,
  `dgx_clip_misses()`, returns before its work. `test/host/test_clip.c`
  draws every call with a clip and without one, on screens of every kind: a
  new call gets a line there.

Headers are for a program or for a driver.

Table 1. Which headers a program includes and which only a driver of a new display needs.

| For | Headers |
| --- | --- |
| a program | `dgx_screen.h`, `dgx_draw.h`, `dgx_font.h`, `dgx_hw_font.h`, `dgx_vscreen.h`, `dgx_image.h`, `dgx_image_file.h`, `dgx_jpeg.h`, `dgx_font_file.h`, `dgx_romfs.h`, `dgx_snapshot.h`, `dgx_lut.h`, `dgx_overlay.h`, `dgx_bands.h`, `dgx_gauge.h`, `dgx_ease.h`, `dgx_morph.h`, `dgx_morph_sources.h`, `dgx_morph_render.h`, `dgx_matrix_morph.h`, `dgx_colors.h`, `dgx_bits.h`, `dgx_bitmap.h`, `dgx_bw_screen.h`, `drivers/<panel>.h`, `drivers/dgx_panel.h`, `drivers/vscreen_2h.h`, `bus/dgx_<bus>_esp32.h`, `fonts/<font>.h` |
| a driver | `dgx_screen_with_bus.h`, `dgx_screen_functions.h`, `dgx_bw_screen_functions.h`, `dgx_pixels.h`, `dgx_spi_area_protocol.h`, `drivers/dgx_lcd_init.h`, `bus/dgx_bus_protocols.h`, `bus/dgx_dsi_driver.h`, `bus/dgx_rgb_driver.h`, `dgx_arch.h`; what they declare is not kept stable between versions as the calls of a program are |

## Host tests

The platform-independent code (matrices, morphing, renderers, virtual and page
screens, fills, lines, circles and ellipses with their arcs and sectors,
scrolling in memory, the frame buffer of the DSI bus and the
way its two frame buffers change places, fonts,
textured quads, sprites of 1, 4 and 8 bits, color tables, the transfers of virtual screens with every flag, scaling
and smoothing against the shaders it comes from, Bezier curves, handwritten fonts with their writing and
morphing, the arc gauge, the clip of a screen against every drawing call) has host tests built with gcc against small ESP-IDF
stubs and run under ASan/UBSan. A few pieces that do depend on the platform
are tested there too, each against a model of what is on its wires: the
8-bit parallel bus with both drivers of IDF under it, the SPI and QSPI buses
with the SPI master driver of IDF under them, the queue of pieces of the QSPI bus, the
CO5300 driver with a copy of its screen and without one, the ST7920 and ST7789 drivers
in all their orientations, the ILI9341 driver with the scroll of its panel,
the SSD1309, SH1106 and SSD1351 drivers against models of their
controllers, and the window on the computer against a virtual screen. What
every color driver sends, through a bus that records it, is kept in
`test/host/panel_streams.txt`, and a driver that sends a byte more, less or
in another place fails:

```sh
make -C test/host
```

A program can build the same sources on a PC, to run its own `main.c` there
with a window for the display. `host/dgx_host.mk` lists the sources and the
flags for a Makefile, and `host/stubs` stand in for the ESP-IDF headers they
include; both come with the package from the registry. The host tests are
built from that file too.

```make
include path/to/dgx/host/dgx_host.mk
CPPFLAGS += $(DGX_HOST_CPPFLAGS)
CFLAGS   += $(DGX_HOST_CFLAGS)
LDLIBS   += $(DGX_HOST_LDLIBS)
game: main.c $(DGX_HOST_SRCS)
```

`DGX_HOST_SRCS` is the sum of the groups `DGX_HOST_SRCS_SCREEN`, `_DRAW`,
`_VSCREEN`, `_TEXT`, `_MORPH`, `_FB`, `_ROMFS` and `_FONTS`; `DGX_HOST_DIR` is the
directory of the file. A window of the program's own shows a virtual screen
through `dgx_vscreen_to_argb8888()`; the window of DGX is in
[An effect on the computer](host-window-en.md#an-effect-on-the-computer).

The fonts made at build time have a test of their own, `make -C test/fonts`:
it runs the tool on the needs in that directory, checks the characters and
the pairs of face and size, compiles the generated C, and checks that a
program's mistakes are reported properly. It needs what such a program
needs, FreeType, fontconfig and the DejaVu fonts, and says so when they are
missing. With node installed it also reads and writes fonts with the code of
the font editor: a font `font2c` makes comes back from the editor byte for
byte, and the editor and `dgx_fonts.py` read the same glyphs from every
bitmap font of DGX.

The pictures made of PNG files have a test of their own too,
`make -C test/images`: every file `tools/dgx_images.py` makes there is read
and drawn by a program of DGX built for the host under the sanitizers, at
four addresses, and compared with its PNG pixel by pixel, at every depth and
of both kinds; the colors, the refusals and the files of needs are checked,
and `dgx_assets.S` is assembled and linked. The PNG reader is checked on the
test pictures of PngSuite, `test/images/pngsuite/`, by Willem van Schaik,
free to use and distribute (`PngSuite.LICENSE`), against PIL where it is
installed. It needs Python 3 and a C compiler.

A [pack of files](romfs-en.md) is tested by `make -C test/romfs`: the layout,
the sums and the block of the images `tools/dgx_romfs.py` makes are checked,
and what it refuses; then `dgx_romfs.h`, built for the host under the
sanitizers, reads such images from memory, from a file and from a source that
reads in pieces, damaged and cut ones among them, and from a partition of a
chip, a model of its flash with encryption and without. It needs Python 3 and
a C compiler. Where `genromfs` is installed, an image of its making is read too.
The [kit for making packs](romfs-en.md#a-kit-for-making-packs) is tested there as
well, by `make -C test/romfs kit` alone: a kit is put together without ESP-IDF,
the packs it makes are compared with those the tools of the build make, and its
refusals and messages are checked. It needs a C compiler and FreeType too, and
checks fonts of font files where fontconfig finds DejaVu Sans.
`test/romfs/check_cmake.sh`, run in a shell where ESP-IDF is active, builds
the project beside it many times and checks what
`dgx_romfs_create_partition_image()` and the word `ROMFS` make, and that
every mistake stops the configure step or the build with its message. It
flashes nothing.

The documents are checked against the code by `make -C test/docs`: every
function the headers of a program declare, those of Table 1, is named in
[the API reference](api-en.md), or for a panel or a bus in
[Supported panels](panels-en.md). In a checkout of git every link of the documents to a file of
the repository, by a relative path or by its address on GitHub, has to find
the file and the heading. A new call fails it until it is written down. It
needs Python 3.

Every chip is checked by a build of `test/chips`, a program with every option
of DGX turned on: those a chip lacks Kconfig turns off itself. Its configure
step fails when an option of the Kconfig is not named in its
`sdkconfig.defaults`, and it gathers the address of every function the
headers declare whose source that build compiles, so each of them has to
link; a function declared and defined nowhere fails it too. A warning in a
file of DGX fails the build in CI.

```sh
idf.py -C test/chips set-target esp32s3 build
```

CI, `.github/workflows/check.yml`, runs the tests on the computer on every
push. On main, on a pull request and by hand it also builds `test/chips` for
every chip under ESP-IDF 5.2, 5.5 and 6.1, and runs
`test/romfs/check_cmake.sh` under 5.2 and 6.1.

What a host cannot tell, the look of a figure on a panel, the scroll of the
panel itself and the times on the chip, is seen on a board:
[examples/figures_scroll_demo](../examples/figures_scroll_demo), for a CYD or
a JC1060P470. On a display that is read it draws and scrolls the same on the
display and on a virtual screen and compares the two pixel by pixel.

## Repository layout

```
include/                 public headers
  bus/                   transport interfaces (SPI, QSPI, I2C, P8, DSI)
  drivers/               panel drivers + virtual screens
  fonts/                 generated font headers
src/                     implementations, by topic
  screen/                what every screen does: the window of a display behind a bus,
                         pixel runs, 1-bit bitmaps
  draw/                  drawing on any screen: lines, circles, rectangles, polygons, ellipses and arcs,
                         Bezier curves and the pen, textures, scrolling, the gauge
  vscreen/               virtual screens and what puts them on screens: transfers with
                         their flags, scaling and smoothing, the overlay layer, sprites,
                         tables of colors, the 1-bit page screen, two screens as one
  text/                  bitmap and dot fonts, handwritten text and its morphs
  morph/                 the dot morphing framework and its renderers
  romfs/                 the reader of a pack of files: from memory, a partition of the flash, a file
  bus/                   ESP32 bus backends and the frame buffer of a DSI display
  drivers/               panel drivers
  fonts/                 generated font sources (glob-built), each with the notice of the font it was made from;
                         licenses/ holds the texts of their licenses
font2c/                  offline TTF/BDF -> C font generator, and dgx_fonts.py, which makes a program's fonts from its needs
font-editor/             the editor of the glyphs of a font2c font, in the browser; its fixes are patches for font2c
project_include.cmake    dgx_font_need(), dgx_image_need(), dgx_romfs_create_partition_image() and the other
                         functions for a program's CMakeLists
examples/                one project per example, see "Examples"
host/                    dgx_host.mk and ESP-IDF stubs: the platform-independent part built on a PC;
                         window/ holds the window that stands for the display of a board
test/host/               host tests
test/fonts/              the test of the fonts made at build time
test/images/             the test of the pictures made of PNG files, and the PNG pictures of PngSuite
test/romfs/              the test of the packer and the reader of a pack of files, and check_cmake.sh, which checks its builds
test/docs/               the test of the documents against the headers, and of their links
test/chips/              DGX with every option, built for every chip
.github/workflows/       CI: check.yml runs the tests and the builds of test/chips
tools/                   dgx_images.py, which makes pictures of PNG and GIF files into .dgxi files and
                         embeds them; dgx_romfs.py, which makes a directory into a pack of files;
                         dgx_kit.py, which puts together the kit that makes packs without ESP-IDF, of
                         dgx_pack.py, its command, and kit/, its instructions and licenses;
                         dgx_snapshot.py, which reads snapshots off a device; readme_version.py, which puts the version of idf_component.yml into
                         the install lines of the README, not in the component
docs/                    morphing articles, handwritten text guides, fonts made at build time (English and Russian),
                         the converter and the tables of handwritten fonts (Russian),
                         a guide to a display on the DSI bus and notes on how its bus is made,
                         the soft pen, the NV3041A panel, the first piece of a transfer, 18-bit
                         color, benchmarks, a cookbook with recipes by topic, pictures from PNG
                         files and a pack of files in a partition (English and Russian)
Kconfig                  feature toggles
CMakeLists.txt           ESP-IDF component build
```

See [CHANGES.md](../CHANGES.md) for the release history. A release sets its
number in `idf_component.yml` and runs `tools/readme_version.py`, which puts
it into the two install lines of the README; `tools/readme_version.py --check`
changes nothing and fails while they differ.

# Changes

## 0.13.9 - 2027-01-01

A fix for scripts in Tcl that index variables outside procedures. Versions
0.13.6 to 0.13.8 have the fault.

Fixed:

- Tcl: `$x($i)` **at the top level of a script**, outside procedures, could crash
  the program, reading or writing an element of a vector, a list or a structure.
  It happened by chance, depending on what the memory held before. Procedures
  were not affected.

## 0.13.8 - 2027-01-01

Exact pauses in Tcl, and more of the command `uptime`.

Added:

- Tcl: **`uptime us`** gives the microseconds since the start as one number, an
  `int64_t`.
- Tcl: **`uptime max mark ?mark ...?`** and **`uptime min mark ?mark ...?`** give
  the latest and the earliest of several times, such as the nearest of the
  deadlines a script has.

Changed:

- Tcl: **pauses do not depend on the tick of FreeRTOS**. In a program that waits
  in `dgx_tcl_step_wait()` a timer of `esp_timer` wakes the scripts: on an
  ESP32-S3 at 240 MHz `after 1` takes 1.05 ms and `after 20` 20.05 ms with a
  tick of 1 ms and of 10 ms alike. This takes 60 bytes of RAM with an event
  queue, 156 without one.

Fixed:

- Tcl: `after` no longer ends up to a millisecond early.

## 0.13.7 - 2026-12-31

Arithmetic of times in Tcl, and structures as results of commands in C.

Added:

- Tcl: **`uptime diff unit mark earlier`** gives the time between two values of
  `uptime`, in `us`, `ms` or `s`: microseconds as an `int64_t`, milliseconds and
  seconds as a float. `uptime since` takes a unit too, `uptime since us $t`;
  without one it gives whole milliseconds, as before.
- Tcl: **`uptime add mark count unit`** gives a time later or earlier by an
  interval, `uptime add $t 250 ms` or `uptime add $t 250ms`, for deadlines.
- In C `dgx_tcl_return_struct()` makes a structure the result of a command. The
  script reads its fields as `$t(hour)`. See docs/tcl-c-api-en.md.

## 0.13.6 - 2026-12-31

E-paper of 16 grays with the IT8951, the displays of the M5Stack AtomS3 and
CoreS3, and in Tcl integers of 64 bits, faster loops and faster vectors.

Added:

- **IT8951, the controller of e-paper panels of 16 grays**, with the M5Paper
  and its panel of 960x540 as the first board: `dgx_it8951_init()`. Drawing
  changes a picture in PSRAM, and `dgx_it8951_refresh()` sends what has changed
  and shows it in one of five modes, from 16 grays in 0.47 s to black and white
  in 0.15 s. Areas that do not overlap change at the same time. The size of the
  panel is read from the controller. See docs/panels-en.md and
  `examples/it8951_demo`.
- **GC9107 and ILI9342 drivers**: `dgx_gc9107_init()` for the 128x128 panel of
  the M5Stack AtomS3, and `dgx_ili9342c_init()` and `dgx_ili9342e_init()` for
  320x240 panels such as those of the CoreS3 and CoreS3-SE. docs/panels-en.md
  also has the panel of an AtomS3 made with an ST7735S.
- Tcl: **integers of 64 bits**, made by the command `int64_t` and by the
  function `int64_t()` of `expr`, for times in microseconds and counters that
  32 bits do not hold. An operation of one with an integer stays in 64 bits.
  Other integers keep their 32 bits. In C there is the kind `int64` for the
  words of commands, `bind` and the fields of structures. See
  docs/tcl-reference-en.md.
- The SPI bus reads: `exchange` of `dgx_bus_protocols_t`, for drivers of
  controllers that answer. Other displays go as before.
- A page about AMOLED panels with the CO5300, docs/co5300-en.md: the boards and
  their pins, a complete program, how the panel takes pixels, and its speed.
- A page about vectors in Tcl, docs/tcl-vectors-en.md.

Changed:

- Tcl: `vector for` and `vector reduce` prepare their expression once, too, when
  a number in it is another one at every call, as the time in an animation or how
  far a row is scrolled, `$v($x+$t,$y)`. For a short vector the preparation is
  most of the call.
- Tcl: the second call of `vector for` or `vector reduce` already uses what the
  first one prepared, where the third one was the first to do so. Calls with other
  vectors of the same size and type use it, too, so a procedure that makes its
  vectors anew in every frame gains as well. What is kept takes 4 KB of RAM at
  most, as before, but is no longer freed when the vectors are destroyed.
- Tcl: `vector for` is faster over long vectors of floats, `$a($x) * 0.75 +
  $b($x) * 0.25` for 1024 elements by a fifth on an ESP32-S3 and by a seventh on
  an ESP32.
- Tcl: loops that count and the elements of vectors in them are faster. A turn of
  `for {set i 0} {$i < 500} {incr i} {incr s $v($i)}` takes 16 to 22 % less time
  on an ESP32, ESP32-S3, ESP32-P4 and ESP32-S31, one that copies an element 19 to
  26 % less. Any loop of a procedure that ends in `incr i` and goes on while
  `$i < 500` or `$i < $n` gains, one over the elements of a list 8 to 14 %.
- The format of compiled Tcl modules has a new number. A build compiles its
  scripts again by itself, and a program built with this version runs the packs
  made with 0.13.5. A pack made with this version needs a program built with it.

Fixed:

- Tcl: `vector for` and `vector reduce` used the numbers of an earlier call when
  the call before had ended in an error for a value that is no number.
- Tcl: a variable that held a vector lost its elements once it had been read as a
  list, by `llength $v` or `foreach e $v`: `$v(2)` was an error after it, and
  `$v(0)` the name of the vector.

## 0.13.5 - 2026-12-29

QR codes, dithering for 16-bit screens, and faster pictures: a card in
perspective takes less than half the time, and a DSI display with one frame
buffer goes at up to 60 frames a second. Tcl can work on the pixels of a screen
as a vector and write to the log of ESP-IDF.

Programs in C need no change, and neither do scripts. A pack of files with
scripts is made again with 0.13.5: `dgx line`, `dgx rect`, `dgx circle`,
`dgx ellipse`, `dgx ring`, `dgx wedge`, `dgx polygon`, `dgx polyline`,
`dgx quad`, `dgx vscreen copy`, `dgx lut new` and `dgx image lut` have a new
option, and a firmware refuses a compiled script that calls one of them with
its earlier description.

Added:

- **QR codes**, `dgx_qr.h`: `dgx_qr_draw_text()` makes a code of a text and
  draws it in the middle of a rectangle, as large as it fits, with the white
  margin a reader needs. `dgx_qr_create()` makes a code to be drawn many times
  by `dgx_qr_draw()`, or read module by module. The encoder is the library of
  Project Nayuki, with no names seen outside DGX, so it does not clash with
  `espressif/qrcode`. It takes about 9 KB of flash on an ESP32, and only in a
  program that uses it.
- Tcl: `dgx qr draw` draws the QR code of a text, or a code `dgx qr new` made
  once to be drawn many times; `dgx qr size` and `dgx qr module` read a code
  module by module.
- **Dithering for screens of 16 bits**, for shades that change slowly and show
  bands in RGB565. `dgx_vscreen8_rgb_to_screen16()` and
  `dgx_vscreen8_rgb_region_to_screen16()` put an 8-bit screen through a table of
  RGB888 colors, dithered with `DGX_VSCREEN_DITHER`; `dgx_texture_quad_t` takes
  such a table in `rgb`, with `DGX_TEXTURE_DITHER`, and mixes its exact colors
  when bilinear; `DGX_PAINT_DITHER` dithers the gradients of the shapes. The
  grain stands still on the screen while a picture moves over it. The tables are
  filled by `dgx_rgb_gradient()`, `dgx_rgb_mix()` and `dgx_rgb_mix_color()`. On
  an ESP32 a bilinear quad of 148 by 62 pixels takes 6.1 ms dithered and 4.3 ms
  without, a copy of that size 1.0 and 0.6 ms. See docs/api-en.md, "Dithering".
- Tcl: `dgx lut new -rgb888` and `dgx image lut -rgb888` make tables of exact
  colors, and `-dither` dithers `dgx vscreen copy`, `dgx quad` and the gradients
  of the shapes.
- **Tcl: the pixels of a virtual screen as a vector.** `dgx vscreen pixels`
  gives the memory of the screen itself, not a copy, so `vector for`,
  `vector copy` and `vector reduce` work on the pixels directly.
  `dgx vscreen update` then marks what has changed. Vectors have three new types
  for this, `uint16`, `uint4` and `uint1`. See docs/tcl-reference-en.md,
  "dgx vscreen pixels".
- **Tcl: the log of ESP-IDF.** `esp_log error`, `warn`, `info`, `debug` and
  `verbose` write a line with a tag, as `ESP_LOGE()` to `ESP_LOGV()` do, and
  `esp_log level` sets the level of a tag. Only a firmware whose scripts call
  these commands holds them.
- Tcl: `muldiv(a, b, c)` in an expression is `a * b / c` with the product in 64
  bits, so `muldiv(3000000, 1000, 4096)` does not overflow.

Changed:

- **Pictures sent by bands to a DSI display with one frame buffer go faster:**
  a piece is copied while the next one is drawn, so a frame takes the longer of
  the two and not their sum. On a Guition JC8012P4A1C, 800x1280, the whole
  screen goes at 60 frames a second while a band takes up to 0.17 ms to draw,
  where it was 30; on its side 1280x530 goes at 60 instead of 31, and the
  whole screen at 50 instead of 30, without tearing. This takes three buffers
  of internal memory in place of one, 123 KB in all for 800x1280 at 16 bits and
  77 KB for 480x800, and a task with a stack of 4 KB. With less memory
  `dgx_bands_start()` goes with fewer buffers and says so in the log. See
  docs/dsi-usage-en.md.
- Pictures sent by bands: the code that runs for every piece lies together in
  flash, so the frame rate on an ESP32-S3 depends less on where the linker puts
  the rest of the program. On an Elecrow CrowPanel 2.1", turned, with 0.3 ms a
  band, builds that differed only in that gave 30 to 60 frames a second and now
  give 60.
- A piece of a picture sent by bands begins at a multiple of 4 pixels, where it
  could begin at 2 or 1 on some displays: the grain of a dither stands still
  then, whatever has changed.
- **Large letters cost less where only a part of them is drawn:** in a band, or
  under any other clip of the screen, bitmap fonts go through only the columns
  and rows of a letter that lie inside, not through all of it.
- **`dgx_draw_texture_quad_with()` is faster, most of all for a flap in
  perspective:** a quad with level edges above and below goes with one division
  a row in place of one a pixel, and a bilinear sample there mixes a column of
  texels once for all the pixels it serves. On an ESP32 at 240 MHz the flap of
  a flip clock, 148x62 of an 8-bit card with soft edges, takes 4.3 ms bilinear
  instead of 11.1, and 2.3 ms instead of 6.2 with the nearest texel; on an
  ESP32-S3 3.8 instead of 10.4. Any other quad in perspective takes about a
  quarter less.
- `dgx_draw_texture_quad_with()` with a quad that is its region itself, upright,
  at whole pixels and not scaled, copies the texels in a virtual screen,
  whatever the flags: 148x62 of an 8-bit texture takes 0.87 ms on an ESP32
  instead of 8.0 bilinear and 3.4 with the nearest texel, and of a 16-bit one
  0.08 ms instead of 5.6 and 1.5.
- Bilinear samples take the nearest of their 32 steps instead of the one
  below, so a texel right under a pixel is drawn as it is. A channel of a color
  may come out one or two steps different from before.
- **Tcl: a field of a structure is read faster.** On an ESP32 the first of ten
  fields takes 1.0 µs instead of 2.3, and the last one 1.2 instead of 3.6.
- **Linear gradients straight down or straight across are faster:** a row of the
  first is painted in one color, and in a virtual screen a row of the second is
  copied from the one above. A rectangle of 148x62 with round corners on an
  ESP32 takes 0.76 ms instead of 2.6 at 16 bits and 0.65 instead of 5.0 at 8
  bits. Slanting and radial gradients at 8 bits take about half the time. The
  pixels are the same.

Fixed:

- Pictures sent by bands: when the whole screen changed after frames of small
  figures, the first ten frames or so could tear on a DSI display. DGX took
  them for longer than they are, by what the small pieces had cost. Now what
  the first of those frames took is what counts. This holds for every display
  whose frames are timed to its scan.
- Pictures sent by bands: after one frame that took much longer to draw, as when
  a window opens, the next two or three could tear, though they were cheap
  again. And frames that take nearly two scans of the panel to draw now stay
  whole closer to that limit.
- Pictures sent by bands with three buffers, on a CO5300 or an AXS15231B with
  `no_copy`: a frame that just fitted between two scans could be put off to the
  next one.

Documentation:

- The English README is rewritten in plainer English. Its links, numbers and
  examples are the same.

## 0.13.4 - 2026-12-28

A display with no tearing and no second copy of the picture: a frame is drawn
and sent in bands, in step with the scan of the panel, on CO5300, AXS15231B,
RGB and DSI displays. Lines of charts are drawn two to ten times as fast, and
Tcl gets paths into structures and lists.

Scripts and programs in C need no change. A pack of files with scripts made
with 0.13.3 runs as before; one made with 0.13.4 needs a firmware of 0.13.4.

Added:

- **A picture drawn and sent by bands**, include/dgx_bands.h. After
  `dgx_bands_start()` the program marks what has changed with
  `dgx_bands_mark()` and draws it in pieces, which `dgx_bands_next()` hands out
  and sends. Each piece is drawn whole in a small buffer of internal memory,
  so nothing flickers. It works on every color display of 16 or 24 bits, with
  the overlay layer mixed in. `dgx_bands_shown_us()` tells before a frame when
  it will be shown, the time to draw a movement for. See docs/api-en.md, "A
  picture sent by bands".
- **A CO5300 AMOLED with no copy of the screen in memory:** `no_copy` in
  `dgx_co5300_options_t`. It saves 434 KB of PSRAM for 466x466, and the
  picture goes to the panel by bands only. With the TE line of the panel, a
  frame that can be drawn and sent between two scans is shown whole, whichever
  way the screen is turned. On a Waveshare ESP32-S3-Touch-AMOLED-1.32 with QSPI
  at 80 MHz the whole screen goes at 60 frames a second without tearing while a
  band takes up to 450 µs to draw, and at 30 with 850 µs; a slower frame tears.
  See docs/panels-en.md.
- **An AXS15231B with no copy of the screen in memory:**
  `dgx_axs15231b_init_with()` with `no_copy` and `tear_free` in its options.
  It saves 300 KB of PSRAM, and the picture goes to the panel by bands only, in
  all eight orientations. On a Guition JC3248W535 with QSPI at 40 MHz the whole
  screen goes at 57 frames a second without tearing while a band takes up to
  0.45 ms to draw, on its side 51, and at 30 with 0.8 ms; a slower frame tears.
  See docs/panels-en.md.
- **A DSI display with one frame buffer and no tearing:** the pieces of
  dgx_bands.h go into the frame buffer right behind the scan, in every
  orientation, at 16 and 24 bits. On a Guition JC4880P443C (ESP32-P4, 480x800)
  the whole screen goes at 61 frames a second while a band takes up to 0.22 ms
  to draw, and at 30 with 0.47 ms; a slower frame tears. On a 10.1-inch
  JC8012P4A1C, 800x1280, it is 58 frames with 0.08 ms and 30 with 0.26 ms. A
  second frame buffer takes 750 KB of PSRAM on the first and 2 MB on the
  second. See docs/dsi-usage-en.md, "One buffer and a picture sent by bands".
- **`dgx_dsi_frame_ended()` answers with `DgxDsiOneFrame` too:** the bus counts
  the frames of the display whichever way it is updated.
- **An RGB panel with one frame buffer and no tearing:** the pieces of
  dgx_bands.h go into the frame buffer right behind the scan. On an Elecrow
  CrowPanel 2.1" (ESP32-S3, 480x480 at 16 MHz) the whole screen goes at 60
  frames a second while a band takes up to 0.45 ms to draw, twice as many as
  with two frame buffers, and takes 450 KB of PSRAM less. Not on an ESP32-S31.
  See docs/rgb-display-en.md, "One frame buffer and no tearing".
- **Paths in Tcl.** `$cards($i.flaps.end.rush)` reads a value through lists and
  structures at any depth, and `set`, `incr`, `lappend`, `upvar` and every
  other command that takes the name of a variable write it in place. `$l(0)` is
  an element of a list. See docs/tcl-reference-en.md, "Paths".

Faster:

- **Pictures on a turned RGB screen.** Pixels of a virtual screen are copied
  along the rows of the panel in all eight orientations: 17 to 29 ns a pixel
  on the CrowPanel 2.1" with the picture mirrored or on its side, where it was
  70 to 100.
- **Charts.** A line, a curve and the area under it are drawn a column of
  pixels at a time, without the outline they used to be built from. Of these
  and of bars only what reaches the rows of the clip is worked out, which
  matters most for a chart drawn by bands. On a CYD (ESP32 at 240 MHz, compiled
  with -Og) a chart of 288x160 with its axes and two series of 144 values, in
  milliseconds, 0.13.3 in brackets:

  | | bands of 16 rows | bands of 64 rows |
  | --- | --- | --- |
  | lines | 28 (105) | 18 (60) |
  | soft lines, 2 pixels wide | 33 (122) | 23 (70) |
  | the same with soft areas | 57 (148) | 43 (89) |
  | soft curves | 43 (425) | 26 (189) |
  | bars | 15 (266) | 8 (173) |

- **`dgx_fill_round_rectangle_with()` with square corners** builds no outline.

Changed:

- **Some pixels at the edges of the lines of charts are a shade lighter or
  darker.** Close teeth of a line no longer have grey dots at their tips.
- **`$y(0)` of a Tcl variable that holds a number or a list** is its element,
  where it was the error "variable isn't array".

Documentation:

- Most recipes of the README are now in pages by topic, listed in
  docs/cookbook-en.md: text and fonts, gauges and charts, pictures, palettes and
  translucency, handwriting, displays. The recipe of an Arduino sketch opens
  docs/arduino-en.md, that of the window on the computer docs/host-window-en.md.
  The README links to each, and links to its old headings still lead there.

## 0.13.3 - 2026-12-27

Tcl gets vectors, arrays of numbers that one command works on as a whole, and
the drawing it lacked: e-paper, lines drawn part by part, translucent textures
and morphs of pictures.

A pack of files with scripts is made again with 0.13.3: the format of compiled
scripts is new, and a firmware refuses the modules of an earlier version.
Scripts and programs in C need no change.

Added:

- **Vectors.** `vector new` makes an array of integers, floats or colors, of one
  or two dimensions; `$v(5)` and `$v($x,$y)` read an element, and `set v(5) 1`
  writes one. `vector for` computes an expression for every element and
  `vector reduce` makes one value of them all, on the ESP32-S3, the ESP32-P4
  and the ESP32-S31 with the vector instructions of the chip. Commands in C
  take and return vectors, see dgx_tcl_vector.h.
- **`$(expression)`** is a short form of `[expr {expression}]`, and `float()`
  in an expression is the same as `double()`.
- **Tables of colors are vectors**: `$heat(5)` is a color of a table of
  `dgx lut new`, and `vector for` computes them all. `dgx lut mix` mixes two
  tables, or a table and a color, for a fade or a change of colors.
- **`dgx display refresh`** puts what is drawn on e-paper, and
  `dgx display busy` tells whether it is still changing.
  `dgx display contrast` sets the contrast of an ST7565R.
- **`dgx stroke`** draws a line or a curve part by part, as a pen goes.
- **`dgx morph picture`** turns one small picture into another.
  `dgx morph new` takes `-by life`, `-radius`, `-merge` and `-mergeradius`.
- **`dgx quad`** draws a translucent texture with `-opacity`, `-opacities` and
  `-alpha`, and `dgx bezier` a curve with a soft edge with `-soft`.
- **`dgx chart values`** takes a vector.
- **`dgx_screen_refresh()`, `dgx_screen_busy()` and `dgx_screen_contrast()`**
  in C work on every display, or return `ESP_ERR_NOT_SUPPORTED`.
- **A warning of a variable that nothing gives a value**, with the closest
  name: a misspelled variable of a procedure is found when the script is
  compiled.
- **Descriptions of commands written in C** share their enums of numbers and
  their constants, whatever the order of the files. `OLD` of
  `dgx_tcl_commands()` names earlier descriptions, so that modules compiled
  with them go on running after a command has got a new option.

Changed:

- **`dgx chart values`** with a list is about ten times as fast: 240 values
  take 0.3 ms on an ESP32, and 0.09 ms from a vector.
- **The error of a module of another format** says what to do: compile the
  script again, or build the program with a newer DGX.

Fixed:

- **`dgx_screen_rgb()` on an SSD1680** gave a brightness instead of an ink, so
  white of a Tcl script came out red.

Documentation:

- Tcl is measured beside Lua and MicroPython again, with vectors, in the README
  and docs/benchmarks-en.md.

## 0.13.2 - 2026-12-26

Added:

- **A template of the names of C functions** in a description of Tcl commands,
  the line `functions`. With `functions %p%c_%s_%ss` the commands `cell tell`
  and `role tell` of one file call `tcl_cell_tell()` and `tcl_role_tell()`:
  `%p` is the prefix, `%c` the command, `%s` and `%ss` its subcommands. One
  such line does the work of the several `prefix` lines of 0.13.1, which
  still build, and gives the same names. See docs/tcl-c-api-en.md.

## 0.13.1 - 2026-12-25

Tcl scripts can now do most of what DGX does in C: write by hand, draw JPEG
pictures, lay a translucent layer over the picture, make dots shine and
control the display. A firmware holds only the commands its scripts call.

A pack of files with scripts that call `dgx line`, `dgx vscreen copy`,
`dgx morph new` or `dgx morph draw` is made again with 0.13.1: these commands
have new options, and a firmware refuses modules compiled for the old ones.

Added:

- **`dgx writing`** writes text in a handwritten font, at once or stroke by
  stroke as a pen goes.
- **`dgx jpeg`** draws a JPEG picture and tells its size, and `romfs jpeg`
  takes one from a pack of files. On an ESP32-2432S028R a photo of 320x240 is
  drawn in 39 ms, as fast as from C.
- **`dgx overlay`** lays a translucent layer, such as a menu, over a part of
  a screen.
- **`dgx glow`** makes the dots of a morph shine, and their light adds up
  where they meet.
- **`dgx display`** controls the display: `backlight`, `brightness`, `on`,
  `off` and `turn`.
- **`dgx morph new`** takes whole strings, and `-joined` joins the letters of
  a handwritten font. `dgx morph draw -stagger` starts the letters one after
  another, and `-soft` draws strokes with a soft pen. `dgx morph size` gives
  the rectangle a morph paints.
- **`dgx vscreen copy`** copies a part of a screen with `-from`, turns it with
  `-turn`, smooths a scaled one with `-smooth`, mixes it with `-opacity`, puts
  it as a shape of one color with `-mask` and `-paper`, and takes
  `-scale 1.5`.
- **`dgx line`** draws dashes with `-dash`, `-bits` and `-bg`, by a mask of up
  to 32 bits, and returns the mask for the next line to go on with.
- **Several `prefix` lines** in one description of commands written in C.
  Each begins the names of the C functions of the commands below it, so
  `cell tell` and `role tell` can be described in one file. See
  docs/tcl-c-api-en.md.

Changed:

- **The first `prefix` line** of a description names its table, types and
  constants. In a file with two such lines the last one named everything
  before. A first `prefix` line below a command is now an error: move it above
  all commands. A file with one `prefix` line at the top gives the same names
  as before.

Fixed:

- **The error of an unknown subcommand** of a large group of commands, such as
  `dgx`, did not name all the subcommands there are.
- **docs/rgb-display-en.md** said to set P3 of the Elecrow CrowPanel 2.1
  rotary display high. The power of the panel is on when P3 is low.

Examples:

- `flip_clock_demo` and `first_steps_1_hello` to `first_steps_5_pictures` use
  DGX 0.13, with board-setup 0.2 and boards 0.2.11.

## 0.13.0 - 2026-12-25

The Merry Xmas release. It settles the names and the forms of the calls that
DGX 1.0 will promise to keep, in C and in Tcl, so a program written for 0.12
has to be changed. The names deprecated in 0.12 are gone, calls that can fail
return `esp_err_t`, and the drawing commands of Tcl are sorted into groups.
[The API of DGX 1.0](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/changes-1.0-en.md)
lists every change in C with what to write instead.

A program that asks for `^0.12.x` stays with 0.12 until its manifest says
`^0.13.0`.

**The compiler does not catch two of the changes.** A test of a call that
returned `bool`, such as `if (!dgx_overlay_set(...))`, still builds and now
takes success for failure. And an ST7920 shows nothing until its bus is given
the CS line and `cs_high`. Both are under "Changed" below.

Added:

- **RGB panels that are set up by commands**, an ST7701S among them. The
  program gives the bus the wires CS, SCK and SDA of the panel with
  `dgx_rgb_init_with()`, any three GPIOs, and the description of the panel has
  a table of commands in the new field `init` of `dgx_rgb_panel_t`.
  `dgx_screen_display()` turns the picture of such a panel off and on. See
  docs/rgb-display-en.md, "Panels that take commands".
- **`dgx_rgb_panel_st7701_480x480`**, the round 2.1-inch 480x480 panel of the
  Elecrow CrowPanel 2.1 rotary display, an ESP32-S3: 60 frames a second at
  16 MHz.
- **`dgx morph new` and `dgx morph draw`** in Tcl turn one character into
  another: dot by dot, from the nearest dots, or by the strokes of a
  handwritten font.
- **Tables of colors in Tcl**: `dgx lut get` and `dgx lut set` read and change
  colors of a table, `dgx image lut` gives the palette of a picture as a new
  table, and `-lut` of `dgx image draw` draws a picture in the colors of
  another one.
- **Commands of three words** in a description of commands written in C: the
  line `subcommand adc scan start {ms int}` describes `adc scan start 20`. See
  docs/tcl-c-api-en.md.
- **Words of the kind `phrase`**, for programs in several languages: a command
  gets the number of a text in place of the text, and `dgx_tclc -P` lists the
  texts for translation. See docs/tcl-c-api-en.md, "Phrases".
- **`dgx_tclc -r`** runs scripts on the computer in place of writing a module,
  so a build can compute a table or a header with the procedures the firmware
  has.

Changed:

- **Thirteen calls return `esp_err_t`** where they returned `bool`:
  `dgx_overlay_set()`, `dgx_overlay_set_alphas()`, `dgx_vscreen_copy()`,
  `dgx_vscreen_to_argb8888()`, `dgx_matrix_copy()`,
  `dgx_morph_glow_set_filter()`, `dgx_ssd1322_grayscale()`, `dgx_dsi_tune()`,
  `dgx_dsi_bench()`, `dgx_rgb_bench()`, and three for drivers,
  `dgx_dsi_video_setup()`, `dgx_dsi_video_start()` and
  `dgx_rgb_video_setup()`. Compare the result with `ESP_OK`.
- **The constructors of the SPI and QSPI buses** have no last argument
  `cpolpha_mode`. The SPI mode is `spi_mode` of `dgx_spi_options_t`.
- **`dgx_panel_init()` and `dgx_rgb_panel_init()`** take the description of
  the panel after the color order, where the other constructors take the
  resolution.
- **`dgx_st7920_init()`** has no `cs`. The bus drives the line, with `cs_high`
  of `dgx_spi_options_t` set.
- **`dgx_font_glyph()`** gives the advance into an `int`, and
  `dgx_hw_morph_draw_with()` and `dgx_hw_morph_bounds()` take the context
  first.
- **What only a driver of a display calls** is in headers of its own:
  `dgx_bw_screen_functions.h`, `bus/dgx_dsi_driver.h`,
  `bus/dgx_rgb_driver.h`, `drivers/dgx_lcd_init.h` and `dgx_pixels.h`.
- **The tag of a structure** is the name of its type:
  `struct dgx_screen_t`, before `struct _dgx_screen_t`.
- **`dgx_host_screen.h`** of the window on the computer does not include
  `dgx_host_input.h` any more. A program that reads keys or fingers includes
  it itself.
- **The Tcl commands `dgx`** are sorted into groups, and the old names are
  gone. The build names the line of a script that still has one; only
  `dgx size` of a picture is found when the script runs.

  | Before | Now |
  | --- | --- |
  | `dgx pixel`, `dgx get` | `dgx pixel set`, `dgx pixel get` |
  | `dgx text`, `dgx textsize` | `dgx text draw`, `dgx text size` |
  | `dgx image`, `dgx size` of a picture | `dgx image draw`, `dgx image size` |
  | `dgx count`, `delay`, `frame` | `dgx image count`, `delay`, `frame` |
  | `dgx chart`, `dgx plot` | `dgx chart new`, `dgx chart draw` |
  | `dgx series`, `hide`, `values`, `push`, `redraw`, `axis`, `axissize`, `scale`, `place`, `at`, `pie` | the same after `dgx chart` |
  | `dgx vscreen`, `dgx copy` | `dgx vscreen new`, `dgx vscreen copy` |
  | `dgx lut`, `dgx relut` | `dgx lut new`, `dgx lut fill` |
  | `dgx destroy` | `dgx vscreen destroy`, `dgx lut destroy` |

  A pack of files with scripts that call them is made again with 0.13.0.

Removed:

- **The names deprecated in 0.12**, with `dgx_deprecated.h` and
  `drivers/vscreen.h`. A program that builds with 0.12.25 without a warning of
  a deprecated name uses none of them, but for two:
  `dgx_rgb_panel_jc8048b070n` is now `dgx_rgb_panel_ek9716_800x480`, and
  `dgx_rgb_panel_jc1060f570` is `dgx_rgb_panel_jd9165_1024x600`.

Fixed:

- **A firmware for an ESP32 with Tcl**, built with `-Og` or `-O2`, could fail
  to link with "l32r: literal target out of range", depending on what else it
  held. 0.12.25 had this fault.

## 0.12.25 - 2026-12-24

Tcl scripts run about twice as fast as in 0.12.24, and an option keeps the
interpreter in IRAM for scripts that wake between the frames of a game. A
virtual screen can be put on a display 1.5 times as large.

The format of compiled Tcl modules has changed. A build compiles its scripts
again by itself. A pack of files with scripts that was made with 0.12.24, by a
build or by the kit, has to be made again with 0.12.25 for a program built with
0.12.25: such a program refuses the old modules with "unknown version".

Added:

- **`DGX_TCL_IN_IRAM`**, "Keep the code that runs Tcl scripts in IRAM" in the
  DGX menu, off by default. The drawing of a frame pushes the interpreter out
  of the instruction cache, and with the option a script that wakes after it
  does not wait for flash: on an ESP32-2432S028R a small actor of a game wakes
  in 38 us instead of 166, for 34 to 48 KB of IRAM on an ESP32. See
  docs/tcl-c-api-en.md, "Code in IRAM".
- **`dgx_sdspi_recover()`** of `bus/dgx_sdspi_esp32.h` frees the SPI bus of an
  SD card after a reset of the chip. A reset does not take the power from the
  card. A card that was sending a block goes on with it at the next start, and
  `esp_vfs_fat_sdspi_mount()` fails with `ESP_ERR_NOT_SUPPORTED`,
  `ESP_ERR_INVALID_CRC` or another error. The program calls
  `dgx_sdspi_recover()` after such a failure and mounts the card again.
- **`DGX_VSCREEN_SCALE(1.5)`** puts a virtual screen on a screen half again as
  large: a 320x200 frame of a game takes 480x300 of a 480x320 display. The
  picture is made three times as large and every 2x2 pixels of that are mixed
  into one, so lines of one pixel stay equally thick; with
  `DGX_VSCREEN_SMOOTH` or `DGX_VSCREEN_SMOOTH_SFX` it is made larger by
  Scale3x or Scale3xSFX, and slanted edges come out even and soft. All four
  transfers take it, whole or by regions, turned, transparent, as a mask and
  with alpha; through a table the colors are mixed. The scale may be a define
  of the build, 4 for one board and 1.5 for another.
  `dgx_jpeg_draw()` takes whole scales only. Any other fraction, such as 2.5,
  which was cut to 2 before, is refused with `ESP_ERR_INVALID_ARG`.

Fixed:

- **examples/tcl_panel** took a card that a reset had stopped in the middle of
  a reading for an empty slot, and ran the installed pack without a word. It
  now calls `dgx_sdspi_recover()` and mounts the card again, and a card that
  still does not start is told on the display.
- **The linux target of ESP-IDF**: a program could stop for ever when a task
  was switched off inside `malloc()` or `free()` and one of a higher priority
  called them. The tasks are no longer switched there. A build with the
  address sanitizer can still stop so.
- **Tcl**: `set` released the old value of a variable before the new one was
  in its place, and `unset` before the variable was empty, so a release
  function of a C object could find the variable still holding the object
  already freed. The old value is now released last.

Changed:

- **Tcl is faster.** Pairs and triples of common instructions run as one, an
  integer is an index of a list or a string without being written as text,
  numbers of constant lists are read as numbers, and procedures and variables
  are found without their names. Eleven programs timed beside Lua 5.5.1 take
  87 to 94% of its time by the geometric mean, on an ESP32, an ESP32-S3 and an
  ESP32-P4, and 40% of its RAM: see docs/benchmarks-en.md, "Tcl beside Lua".
- **Tcl on an ESP32 built with `-O2`** begins two parts of the interpreter at
  addresses divisible by 16 KB, so that the speed of a script depends less on
  the rest of the firmware. The gaps take 16 KB of flash on average, 32 KB at
  most; a build with `-Os` has none.
- **The Tcl pages** of the documents open with a ready project that
  `idf.py create-project-from-example` makes from the registry.

## 0.12.24 - 2026-12-22

A pack of files: a directory of pictures, fonts, texts and Tcl scripts that
the build makes into one file and writes into a partition of its own. The
program reads the files in place, without a copy in RAM, and
`idf.py res-flash` updates them without the program. The program can also
replace the pack itself, with one from an SD card for example, and a kit
makes such packs without ESP-IDF. Parallel RGB displays work on the
ESP32-S31.

Added:

- **A pack of files in a partition.** `dgx_romfs_create_partition_image()` in
  `CMakeLists.txt` packs a directory into a romfs image at every build, as
  `spiffs_create_partition_image()` of ESP-IDF does, and gives the target
  `<partition>-flash`; with `FLASH_IN_PROJECT` the pack is written by
  `idf.py flash` too. A pack larger than its partition, or a partition the
  table lacks, stops the build. The pack may have a version, `VERSION`, and
  an alignment of its files, `ALIGN`, and always has a CRC32. See
  docs/romfs-en.md.
- **`dgx_romfs.h`** reads the pack: `dgx_romfs_open_partition()`,
  `dgx_romfs_open_memory()`, `dgx_romfs_open_file()` for an SD card and
  `dgx_romfs_open_source()` for a source of the program;
  `dgx_romfs_find()` finds a file by its path, `dgx_romfs_data()` gives its
  bytes in place, `dgx_romfs_read()` reads a part of it from any source,
  `dgx_romfs_dir()` and `dgx_romfs_next()` list a directory.
  `dgx_romfs_version()`, `dgx_romfs_volume()`, `dgx_romfs_size()` and
  `dgx_romfs_verify()` tell about the whole pack. On the chip DGX allocates
  nothing for it: the structures are the program's. On the computer a
  partition is a file of the directory `DGX_ROMFS_DIR`. Images made by
  `genromfs` are read too.
- **`dgx_romfs_install()`** writes a pack, of a file on an SD card or of any
  other source, into its partition. The pack is checked whole before the old
  one is erased, and what is written is read back and checked. When the power
  goes in between, the partition is left without a pack that passes
  `dgx_romfs_verify()`, never with half of one that runs.
  `dgx_romfs_crc32()` gives the CRC32 a pack carries, by which a program tells
  the pack it has already.
- **The program a pack is made for**: `PROGRAM <name> <number>` of
  `dgx_romfs_create_partition_image()` and `--program` of
  `tools/dgx_romfs.py` write it into the pack, and `dgx_romfs_program()` reads
  it. A program whose packs are replaced on their own refuses those made for
  another program or for a later one.
- **`ROMFS <partition>` in a need.** `dgx_image_need()`, `dgx_font_need()`
  and `dgx_tcl_need()` with this word put the file they make into the pack
  instead of the firmware, and `dgx_assets.h` has its path,
  `DGX_ROMFS_<name>`. A file of font needs has the line `romfs <partition>`.
- **The Tcl commands `romfs`.** A program lends a pack as a reference of
  `dgx_tcl_romfs_pack_type`. `romfs picture` and `romfs font` take pictures
  and fonts from it, which the commands `dgx` draw with, `romfs read` reads
  texts and bytes, and `romfs list`, `romfs exists` and `romfs size` tell what
  is there. The module itself may lie in the pack:
  `dgx_tcl_load()` reads it in place, and refuses one that calls a command
  the firmware does not have, with the name of the command.
- **examples/romfs_demo**, for the CYD: a Tcl script, its font, icon and
  text in a pack, which can be changed and written without the program.
- **examples/tcl_panel**, for the CYD: a firmware of two parts. The program has
  the Tcl interpreter with every command and is flashed once; the script and all
  it shows are a pack, which the program takes from an SD card.
- **A kit for making packs without ESP-IDF.** With `KIT <directory>` in
  `dgx_romfs_create_partition_image()`, `idf.py <partition>-kit` makes a zip
  for whoever changes what a display shows. With it, Python and a text editor
  they make a pack for this program by one command, `python3 dgx_pack.py pack`:
  the compiler of scripts, `font2c`, the commands and the constants of the
  program and the fonts of DGX are inside. The scripts, pictures and fonts of
  the pack lie in one directory, which the build of the program reads too.
- **`NAME <name>` in `dgx_tcl_need()`** names the module, which otherwise has
  the name of its first file: a module of several scripts may keep its name
  whichever of them runs first.
- For packs made away from the build of a firmware: `--static` of
  `tools/dgx_tclc_build.py`, `--font2c <program>` of
  `font2c/dgx_fonts.py build`, and `--romfs <partition>` of that and of
  `tools/dgx_images.py build`, the place of the needs that name none.
- **`tools/dgx_romfs.py`** packs, lists, extracts and checks a pack by hand;
  `check` takes a dump of a partition too. The build uses the same tool. It
  needs only Python.
- `font2c/dgx_fonts.py build` has `--stamp`, a file it touches when it is
  done, for a build that compares the times of files.
- **Tables of colors in Tcl scripts**, for screens of 8 bits: `dgx lut` makes
  a table of 256 colors from a few of them, `dgx relut` fills it anew, and
  `dgx copy -lut` puts a screen of 8 bits on one of 16 through it. `dgx quad`
  takes corners between pixels and has `-soft`, `-bilinear`, `-transparent`,
  `-lut` and `-paper`.
- **`expr` in Tcl** has `bits(n)`, how many of the 32 bits of an integer are
  ones, and `smoothstep(s)`, a smooth step from 0 to 1.
- **The words left over of a command in C may be integers**, `{xs args int}`
  in the file of descriptions, or members of an enum of numbers,
  `{cs args color}`, whose names become numbers at build time. The function
  gets them as an array of `int32_t`, `dgx_tcl_ints_t`.
- The build writes the list of the procedures, classes and methods of every
  Tcl module beside it, `build/dgx_tcl/<name>.procs`, for rules of a program
  that make tables from it.
- **Parallel RGB displays on the ESP32-S31.** `dgx_rgb_init()` and
  `dgx_rgb_panel_init()` work there as on an ESP32-S3, but the GDMA of the
  chip reads the frame buffer straight from PSRAM: no bounce buffers in
  internal memory, no copies by a core, and the display may be made on either
  core. A frame that ran short of data spoils itself only: the scan starts
  anew at the next one, where esp_lcd of ESP-IDF 6.1 leaves the picture
  shifted. `dgx_rgb_counters()` counts such frames in the new field
  `underruns`, and `dgx_rgb_bench()` finds the pixel clock by them.
- **`dgx_rgb_panel_jc1060f570`**, the 7-inch 1024x600 panel of the Guition
  JC1060F570C, a JD9165; the board holds it at 44 MHz, 51 frames a second.
  Its pins and what was measured are in docs/rgb-display-en.md, "The
  ESP32-S31".

Changed:

- The names of members of enums of numbers become their numbers in a callback
  of a Tcl script too, as in a call. Members of two enums may have one name,
  and so may a member and a constant, a parameter or a variable of a class:
  each word is looked for in the enum of its own parameter.
- An enum of a file of descriptions may have thousands of members, and a
  structure 255 fields.
- `DGX_TCL_PAGES`, a faster memory for Tcl scripts that take and free much of
  it, is on by default. It takes about 1 KB of RAM; turned off, it gives that
  back.
- The options of Tcl in `menuconfig` say what each one gives, what it costs
  and when to turn it on.
- `dgx_fonts-files.txt`, `dgx_images-files.txt` and `dgx_tcl-files.txt`,
  which the build writes, have a third word, the partition, in the line of a
  need with `ROMFS`. The lines of other needs are as they were.
- The drawing memory of `dgx_tcl_draw_memory()` is counted under a lock, so
  interpreters in different tasks can take from it at the same time.
- `DGX_HOST_SRCS` of `host/dgx_host.mk` has the sources of `dgx_romfs.h`,
  the group `DGX_HOST_SRCS_ROMFS`.

Documentation:

- docs/romfs-en.md and docs/romfs-ru.md cover packs in full, from the first
  one to the format of the file. The API reference, the pages on pictures and
  fonts, the Tcl reference and the Tcl C API tell of them too, and the README
  has a recipe, "Files in a partition of their own".
- docs/tcl-c-api-en.md and docs/tcl-c-api-ru.md have a section on a firmware
  of two parts, a program with the interpreter and a pack with its scripts.
- The README and the Tcl pages tell of DGX Tcl Extra, the peripherals and the
  network for Tcl scripts, and the Tcl reference names every command of
  Tcl 8.6 the dialect leaves out.

Fixed:

- Tcl: `lsort -real` and `lsearch -real` compare an integer above 2^24 with a
  float exactly, as the operators do.
- Tcl: a script of `after` that was due could wait for one made later with a
  delay near 2^31 ms, the longest there is.
- Tcl: `binary format X0` read past its arguments, and `binary scan` kept the
  bytes it had made when its format got no text.
- Tcl: `dict append` with one value fails when there is no memory for the
  text, where it appended nothing before.
- Tcl: `const` takes a number written longer than 64 characters.
- Tcl: `gpio mode` tells when the interrupt of a pin cannot be turned on again.
- A build with the generator Unix Makefiles and `make -j` could fail in a
  program with needs, or make the same file twice at once: the rules that
  make the files of the needs and the compiler of Tcl scripts belonged to
  several targets, which `make` runs side by side. The errors were
  "Text file busy" for `dgx_tclc` and "No such file or directory" for a
  `.used` file. Ninja, which `idf.py` uses, was not affected.
- The RGB bus on an ESP32-P4 set the exchange of the two bytes of a pixel
  after the display had started and asked esp_lcd to restart it. ESP-IDF 6.1
  refuses that on this chip, with an error in the log, so the colors could
  come out wrong. The exchange is set before the start now.

## 0.12.23 - 2026-12-21

Pictures and charts in Tcl scripts: a script draws the pictures of a
`.dgxi` file and plays its animation, and makes, fills and draws charts with
axes, or works a chart its program lends. The README tells of Tcl in its
introduction, and of the pages dgx-ui writes in Tcl with Tk-style commands.
The examples of the ESP32-P4 boards of revision 1 clock their flash at
80 MHz.

Added:

- **Pictures in Tcl scripts.** A program lends a file of pictures of
  `dgx_image_file_open()`, made by `dgx_image_need()` from PNG, SVG or GIF
  files, as a reference of the new type `picture`:
  `dgx_tcl_ref_add(&tcl, "&icon", &dgx_tcl_image_picture_type, &file)`.
  `dgx image screen x y picture` draws one, with `-index`, `-scale`,
  `-turn`, `-color` for a mask or with `-silhouette`, `-bg`, `-paper` and
  `-soft`; `dgx count`, `dgx delay` and `dgx frame` tell how many pictures
  a file holds, how long a frame of an animation is shown and which frame
  a time shows, so a script plays a GIF; `dgx size` gives the size of a
  picture too. The four commands take 1.8 KB of flash on an ESP32 with
  `-Os`; a firmware keeps those its scripts call, and `dgx size` reaches
  the size of a picture only in a firmware whose program lends one.
  examples/tcl_draw draws an icon.
- **Charts in Tcl scripts.** `dgx chart` makes a chart of a field and a
  count of places; `dgx series` adds a line, a curve or bars, up to eight,
  with a width, an area, the right scale and soft or translucent paint;
  `dgx values` sets a series, `dgx push` puts in a value of each and draws
  what it changes, in the shift or the sweep mode, `dgx plot` and
  `dgx redraw` draw it whole or in part. `dgx axis` draws an axis with a
  font, decimals, a unit and, at the bottom, labels from a list; the chart
  remembers its axes and draws them again itself when its scales change or
  its values move. `dgx scale`, `dgx place` and `dgx at` tell the scale, the
  place under a column and the point of a value; `dgx pie` draws a pie or a
  ring. A program lends a chart of its own as a reference of
  `dgx_tcl_chart_type`. The record and values of a chart of a script come
  from the drawing memory of `dgx_tcl_draw_memory()`, which screens in
  memory take their pixels from too, and which now builds without
  `DGX_ENABLE_VSCREEN`. The commands take 8.3 KB of flash on an ESP32 with
  `-Os`, besides the charts of DGX. examples/tcl_chart draws a chart on the
  CYD.

Changed:

- A screen of `dgx vscreen` past the limit of the drawing memory is the
  error `no memory for a screen of … bytes: the drawing memory holds … of
  the … bytes it may`, where it said "the screens hold": the limit is
  shared with charts now.

Documentation:

- The Tcl of DGX is called a dialect of Tcl 8.6, not a subset: it leaves
  out parts of Tcl 8.6 and adds structures, constants, enums and references.
  The first paragraph of docs/tcl-en.md says what the language has, what it
  leaves out and what it adds.
- The README tells of Tcl in its introduction, and the recipe "Scripts in
  Tcl" shows a script that draws on a display the program lends it, as
  examples/tcl_draw does. jef-sure/board-setup is in "Components that work
  with DGX".
- The description of the package names the Tcl interpreter with its GPIO
  commands, commands written in C and the serial console.
- The README, docs/tcl-en.md and docs/tcl-ru.md tell of the pages of
  jef-sure/dgx-ui written in Tcl with Tk-style commands, `column`, `row`,
  `label`, `button`, `scale`, `checkbutton`, and link its page "Pages in
  Tcl". docs/tcl-en.md lists examples/tcl_chart.

Fixed:

- The settings of the examples for the ESP32-P4 boards of revision 1 name
  revision 1.0 as the least the firmware takes,
  `CONFIG_ESP32P4_REV_MIN_100`, as jef-sure/boards does, and ESP-IDF clocks
  their flash at 80 MHz. 0.12.22 said that it clocks such flash at 40 MHz
  below revision 3: it does so only for a build that takes revision 0 as
  well. A firmware with the new settings does not start on a chip of
  revision 0.

## 0.12.22 - 2026-12-20

A driver of the GC9B72, the controller of round 360x360 panels on SPI, and
a JD9165 panel mounted upside down, as on the VIEWE UEP4S070, which
examples/dsi_demo now runs on. The documents call the LCD of a module its
panel, and the examples show no build number.

Added:

- **GC9B72**, the controller of round 360x360 panels on SPI, such as the
  2.1-inch modules: `dgx_gc9b72_init(bus, rst, backlight, color_bits, cbo)`
  and `dgx_panel_gc9b72`, `CONFIG_DGX_ENABLE_GC9B72`, 16 or 18 bits a pixel,
  with the init table of VIEWE's esp_lcd_gc9b72 component. A 2.1-inch module
  on an ESP32-S3 drew right at 40 and 80 MHz over 20 cm jumper leads, at both
  depths and in all eight orientations; a fill of the whole screen takes
  26.4 ms at 80 MHz.
- `DGX_PANEL_SPLIT_THREE_PAIRS` for a `dgx_panel_t`. With the columns split
  into pairs, 0 and 1, 2 and 3 and so on, a window one row high whose pixels
  fall into exactly three pairs (5 pixels from any column, 4 from an odd one
  or 6 from an even one) is sent as two, of one pair and of two. The
  GC9B72 writes such a window wrong when it comes on the row below the window
  before it, and letters, drawn in such windows row under row, came out
  ragged; its driver sets the flag.
- `dgx_jd9165_init_with()` with a `dgx_jd9165_options_t`: `upside_down` for a
  JD9165 panel mounted upside down on its board, which the controller then
  scans from the opposite corner (SS and GS of 36h). The whole picture is
  turned, once, when the screen is made, at no cost: the frame buffer is
  written as for a panel mounted upright. `dgx_jd9165_init()` is the same
  with the defaults.
- examples/dsi_demo runs on the VIEWE UEP4S070 too, a 7-inch board with the
  same JD9165 panel as the Guition JC1060P470, mounted upside down:
  `sdkconfig.defaults.uep4s070` chooses it. The demo switches on the two
  supplies of the panel and runs the lanes at 750 Mbit/s, the most the
  JD9165 takes for 1024x600 on two lanes.
- examples/dsi_demo has the bit rate of the DSI lanes in its menu,
  `CONFIG_EXAMPLE_LCD_DSI_LANE_MBPS`, by default that of the board.

Changed:

- examples/flip_clock_demo is a clock now: two cards, hours and minutes,
  that flip over with shaded flaps, the date below, the time from the
  network through jef-sure/board-setup and its settings page for the time
  zone; on the first sync both cards count up from 00:00. The package takes
  the HTML pages of examples, which that page is made from.
- The examples no longer show a build number on the screen or in the log.
  examples/tcl_draw links the heap free at its start into the script in its
  place, `heap_kb`, still by `dgx_tcl_link_int()`.
- The examples for the ESP32-P4 boards run their flash on four lines (QIO),
  as jef-sure/boards sets those boards up, with the driver of the Boya chip
  of the Guition boards; ESP-IDF clocks it at 40 MHz on a chip of revision 1
  and at 80 MHz from revision 3 on. Their settings for the 10.1-inch board
  keep the log of the bootloader at warnings, which leaves the bootloader on
  four lines room before the partition table.

Fixed:

- `dgx_dsi_tune()` took numbers measured with the DSI lanes at another bit
  rate, and with them a share of the lanes the pixels no longer take, which
  `dgx_dsi_advise()` decides on. It refuses them now, as it refuses those of
  another PSRAM clock, and a program that keeps them measures again.

## 0.12.21 - 2026-12-17

Charts of values: lines, smooth curves and bars over a grid, with axes whose
scales are found from the values, drawn whole or only where values have
changed, and pies.

All the new forms of calls that [Changes planned for DGX 1.0](docs/changes-1.0-en.md)
promised for a 0.12 version: one call with options for a gauge and for a
dot morph, `user_data` first in every function a program gives to DGX, a
glyph morph placed and sized when it is drawn, the names of easing, the SPI
mode in the options. The old forms are deprecated beside them and warn at
their use; they go in 1.0.

Added:

- **Tcl scripts**: an interpreter of a subset of Tcl 8.6, compiled to bytecode
  when the firmware is built and run from flash, with commands written in C,
  classes and objects, and a compiler and a console on the chip; see
  [Tcl scripts](docs/tcl-en.md).
- **Charts**, `dgx_chart.h`: `dgx_chart_draw()` draws series of the
  program's own `int32_t` values in a field: straight lines, smooth curves
  that show no peak the values do not have, and bars; the area under a line
  painted if asked, a gap where a value is missing, a grid, and a second
  scale on the right, so that temperature and rain share a chart. A scale
  the program does not give is found from the values, at round steps. The
  lines of the grid and the ticks of `dgx_chart_axis_draw()` stand on the
  same steps, and the labels are written with a given number of digits after
  the point and a unit, with no printing of floats: a temperature kept in
  tenths of a degree reads in degrees.
- `dgx_chart_redraw()` and `dgx_chart_push()` draw only the strips of
  columns that the changed values reach, and the chart is then the same,
  pixel for pixel, as one drawn whole. A chart is drawn in strips of at most
  32 columns, so a series of any length takes no memory of its own.
  `dgx_chart_push()` either moves the values left, moving the picture of a
  virtual screen or of a panel that scrolls itself and drawing only its
  edges, or sweeps a new value over the oldest with nothing moved, which
  suits a display behind a bus.
- `dgx_chart_pie_draw()`: a pie or a ring of slices by the shares of values,
  with gaps between the slices, or without them and with nothing showing
  through where soft slices meet.
- `examples/chart_demo`: a day of weather with three axes, a chart whose
  values move left, a sweep drawn straight onto the display, and a pie and a
  ring, on a CYD; what each takes goes to the log.
- The description and the tags of the package name charts, gauges and
  scripts in Tcl.
- `dgx_ease_progress()`, `dgx_ease()`, `dgx_easing_t` and
  `DGX_EASE_LINEAR`, `DGX_EASE_IN_OUT`, `DGX_EASE_IN_OUT_3`,
  `DGX_EASE_SMOOTHSTEP`: the names of the easing of `dgx_ease.h`, which
  serves any animation, not only a morph.
- `user_data` of `dgx_jpeg_t`: what its reading function gets first, until
  now called `arg`.
- `dgx_morph_make_dot8()` of `dgx_morph_render.h`: the round soft dot of
  `dgx_font_make_point8()`. It returns `ESP_ERR_INVALID_ARG` for a screen
  that is not square or not of 8 bits and leaves it as it is, and it is
  there with any build options, also without `CONFIG_DGX_ENABLE_MORPH`.
- `spi_mode` of `dgx_spi_options_t`: the SPI mode, 0 to 3, for the SPI and
  QSPI constructors. Until 1.0 they take it as the argument `cpolpha_mode`
  too, which, when it is not 0, is taken in its place.
- `host/window/dgx_host_input.h`: `dgx_host_keys()`,
  `dgx_host_screen_fingers()` and `dgx_host_finger_t`, apart from what the
  window shows. `dgx_host_screen.h` includes it until 1.0.
- `dgx_morph_plan()` plans a dot morph with sources of the type
  `dgx_morph_from_func_t`, which take `user_data` first, as every other
  function a program gives to DGX does, and with options, NULL for none:
  one call in place of `dgx_morph_create()` and `dgx_morph_create_with()`.
  `dgx_morph_text_plan()` does so for every letter of a text, and takes the
  options too. The sources of DGX in the new form are
  `dgx_morph_from_life()`, `dgx_morph_from_cells()` and
  `dgx_morph_from_cells_within()`; given one of these, the planner searches
  on words of bits as before.
- `dgx_gauge_setup()` sets a gauge up from a `dgx_gauge_options_t`: where
  the ring is and how large, its angles and values, its colors, the color
  function, now a `dgx_gauge_color_func_t` that takes `user_data` first, and
  `soft` with `around_color` for soft edges. One call in place of
  `dgx_gauge_init_with()` and `dgx_gauge_init_soft()`, which took thirteen
  and fourteen arguments. It returns `ESP_ERR_INVALID_ARG` for a NULL
  argument.
- `dgx_morph_glyph_create()`, `dgx_morph_glyph_draw()` and
  `dgx_morph_glyph_destroy()` of `dgx_morph_sources.h`: the morph of one
  glyph into another by the order of their dots, made in dots of the font
  and placed and sized when it is drawn, as the other morphs are. The same
  morph may be drawn in several places and sizes.

Deprecated, until DGX 1.0, each with a warning at its use that names the new
form, as [Changes planned for DGX 1.0](docs/changes-1.0-en.md) says:

- `dgx_morph_progress()`, `dgx_morph_ease()`, `dgx_morph_easing_t`,
  `DGX_MORPH_LINEAR`, `DGX_MORPH_EASE_IN_OUT`, `DGX_MORPH_EASE_IN_OUT_3`,
  `DGX_MORPH_SMOOTHSTEP`;
- `arg` of `dgx_jpeg_t`;
- `dgx_font_make_point8()`;
- `dgx_morph_create()`, `dgx_morph_create_with()`, `dgx_morph_text_create()`,
  `dgx_morph_sources_func_t`, `dgx_morph_sources_life()`,
  `dgx_morph_sources_cells()`, `dgx_morph_sources_cells_within()`. They
  give the plans `dgx_morph_plan()` gives; sources of a program's own in
  the old form are called as before;
- `dgx_gauge_init_with()`, `dgx_gauge_init_soft()` and
  `dgx_gauge_color_with_fn_t`. They draw the ring `dgx_gauge_setup()` draws;
- `dgx_font_morph_create()`, `dgx_font_morph_destroy()`,
  `dgx_font_symbol_morph_t` and `dgx_morph_symbol_draw()`, the glyph morph
  placed and sized when it is made. It emits the dots of
  `dgx_morph_glyph_draw()`.

Tests:

- test_deprecated.c uses the names deprecated here; test_spi.c checks which
  SPI mode a device is given, from the options or from the argument;
  test_fonts.c checks that `dgx_morph_make_dot8()` refuses a screen not
  square or not of 8 bits and leaves it as it is.
- test_morph.c compares the plans of the old morph calls with those of
  `dgx_morph_plan()`, for the sources of DGX and for one of a program's own,
  and checks that `dgx_morph_text_plan()` gives every letter its options.
- test_gauge.c compares the rings of the old gauge calls with those of
  `dgx_gauge_setup()`, hard and soft, at several values, and checks the
  refusals of a NULL argument.
- test_morph.c compares the dots of the old glyph morph with those of
  `dgx_morph_glyph_draw()`, one by one, for a dot font and two bitmap ones,
  glyphs of no dots included; test_bw.c, test_hw_font.c and test_soft_text.c
  use the new glyph morph.

Fixed:

- DGX optimized for speed, `-O2`, did not build for an ESP32 or an ESP32-S3
  under ESP-IDF 5.2. Its compiler, GCC 13.2.0, stops on
  `src/text/hw_morph.c` with an internal error, "insn does not satisfy its
  constraints", and has done so since that file took its present form in
  0.12.0; the file is now built with `-Os` under a GCC older than 14.
- The title of a window of `host/window`, and its report when the program
  ends, gave the size of its glass before the `turn` of the board: a CYD
  held on its side, as `examples/morph_demo` holds it, showed 320x240 in a
  window titled 240x320. Both now give the size seen in the window; the
  line on the glass when the window opens gives the glass as before.
- A display behind an SPI bus shared with other devices kept the bus after
  `dgx_jpeg_draw()` sent a picture straight to it, and after soft text with
  a background drew letters made only of runs sent in windows: those pixels
  were not counted as drawn, so the end of the drawing did not let go of the
  bus, and the other devices waited until something else was drawn.
- Destroying a display behind a bus right after `dgx_set_pixel()` could free
  the memory its last pixel was still being sent from, by DMA on a parallel
  bus. The screen now waits for it first.
- `dgx_screen_snapshot()` with a name longer than 47 bytes put bytes from
  past the end of its text into the file. The text now keeps the first 117
  bytes of the name.
- ST7920 on a bus shared with other devices raised its chip select before
  the bus was taken, and could take a transfer meant for another device as
  its own. The bus is now taken first.
- CO5300 with `tear_free` kept its three DMA buffers of rows when the panel
  could not be set up.
- With `dgx_fonts_files()`, a change of a font of C used as it is, or of a
  font of DGX, that left `dgx_fonts.c` as it was left the old file embedded
  in the firmware. The embedding now waits for the index of the files, which
  is written again whenever one of them is.
- `dgx_image_blit()` with `DGX_IMAGE_SILHOUETTE` and `colors` drew the
  colors; it now draws the silhouette in `color`, as the flag says. A
  picture of 16 bits with `DGX_IMAGE_SILHOUETTE` drew its colors too; it is
  now `ESP_ERR_NOT_SUPPORTED`, as a silhouette is made of values.
- `dgx_draw_texture_quad()` took a display behind a bus as its texture and
  drew zeros, black, where it returns `ESP_ERR_NOT_SUPPORTED` for a texture
  that cannot be read.
- TJpgDec, used with `DGX_VSCREEN_EXACT` and wherever no decoder of the chip
  takes a picture, refused a JPEG with fill bytes 0xFF before a marker or
  with an empty segment, such as a comment of no text, which
  `dgx_jpeg_size()` took.
- A panel of `dgx_panel_init()` whose MADCTL at the start has MV or MY made
  its first scroll along the wrong axis or the wrong way, until the
  orientation was set.
- `examples/gif_demo`: `make -j` for the computer could run the generator of
  its pictures twice at once, into the same files.
- The font editor saved a patch that neither font2c nor the editor takes
  when two fonts of a .c of several fonts, made by font2c before 0.9.0, had
  changes. It now tells why and saves no patch.
- The documentation of `dgx_font_bounds()` says that it measures the text
  itself, with no field: it tells whether a text fits in its field.
- On a MIPI-DSI display with one frame buffer drawn behind the scan, an
  opaque picture turned on the panel was left partly drawn when the driver
  of the PPA refused one of its later bands. The rest of it was never drawn.
  Such a picture is now drawn again in full by the processor. A mixed or
  transparent picture still stays as it is: mixed twice, it would come out
  wrong. `test/host/test_dsi_ppa.c` puts pictures through the bus against a
  model of the PPA and the 2D DMA.

## 0.12.20 - 2026-12-07

The scale of the frame may be a fraction, counted in sixteenths, so that a
page laid out in points of a frame fills a display of any size; the program
gets the same scale as a whole number of sixteenths and lays its own sizes
out by it.

Added:

- **A frame scale in sixteenths**: `dgx_fonts_scale(FIT 320 240 FRACTION)`
  takes the largest scale, counted in sixteenths, at which a frame of
  320x240 points fits the display of `dgx_fonts_board()`: 1.3125 on a
  display of 480x320 and 2.5 on 1024x600, where `FIT 320 240` gives 1 and
  2. Sizes in points of fonts and of SVG pictures are multiplied by it and
  rounded to whole pixels, halves up. A needs file says `scale fit 320 240
  fraction`, and `dgx_fonts.py` and `dgx_images.py` take `--scale fit 320
  240 fraction`. `dgx_fonts.h` gives the scale in sixteenths as
  `DGX_FONTS_SCALE16`, a whole number, whenever the scale is a whole number
  of sixteenths, so a program can lay its own sizes out by the same scale
  in whole numbers: `(n * DGX_FONTS_SCALE16 + 8) / 16` pixels for `n`
  points. See
  [Size and board](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md#size-and-board).

## 0.12.19 - 2026-12-06

Pictures of SVG files are made when the program is built, at a size given
as that of a font: in points of the frame, in millimetres or as a share of
the display, so that one drawing serves displays of any size, with soft
edges.

Added:

- **Pictures of SVG files**: `dgx_image_need()` and `tools/dgx_images.py` take
  `SVG <file>...`, drawn into pixels when the files are made, at a size
  reckoned as that of a font: `SIZE 6mm 0`, `SIZE 24 24` in points of the
  frame, `SIZE 100% 100%` of the display, `SCALE 2` of its own size. The
  display and the scale of the frame are those `dgx_fonts_board()` and
  `dgx_fonts_scale()` declare for the fonts; on the host, `--pixels`, `--mm`
  and `--scale`, and `board()` for the module. The edges come out soft and
  are kept by a mask of 4 or 8 bits, a plane of opacity or `ALPHA`. The SVG
  is drawn by resvg, the module resvg-py or the program `resvg`; without
  either it is refused with how to get one. `measure()` and
  `dgx_images.py measure` tell the size in pixels without drawing. See
  [Pictures of SVG files](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-en.md#pictures-of-svg-files).

## 0.12.18 - 2026-12-05

Drawing on a DSI display turned on its panel is faster: an 8-bit picture
sent from memory nine times, filled triangles four times, lines along the
axes and outlines nearly twice. A pixel set alone on a DSI display costs half
of what it did, and lines are faster there in any orientation. The
benchmarks put LovyanGFX 1.3.1 beside DGX on the 10-inch DSI display turned
to 1280x800 as well. A virtual screen in PSRAM of an ESP32-P4 that draws
lines down itself slowly for the length of its rows says so in the log, with
the width that mends it.

Faster:

- **A pixel set alone on a DSI display** with one frame buffer of 16 bits. The
  screen function of the bus sets it in place: where it lies comes from three
  numbers worked out when the orientation is set, the range written and its
  weight are kept there too, and what else may have to be done, for two frame
  buffers or a cache that is full, is called last of all, so that the function
  keeps no registers. Before, a pixel went through four functions that worked
  out its place and its bytes anew and saved eleven registers for a branch not
  taken: about 160 instructions, now about 60. On the JC8012P4A1C the pixels
  of the PDQ test take 252 ms instead of 543, turned 413 instead of 688; each
  call alone, the lines 734 ms instead of 826 and the outlines of circles 88
  instead of 102. The parallel RGB bus finds its pixel by the same three
  numbers; it was not measured.
- **An 8-bit picture through a table of colors into a frame buffer turned on
  its panel**, as `dgx_vscreen8_to_screen16()` sends it. Its rows are made 32
  columns of the panel at a time, as those of a 16-bit picture already were,
  so the pixels written one after another share lines of the cache; before,
  each pixel took a line of its own. On a JC8012P4A1C turned to 1280x800 a
  picture of the whole screen goes in about 62 ms instead of 570, and the PDQ
  test in memory takes 2.71 s instead of 9.84.
- **A rectangle the processor fills in a frame buffer** goes by the rows of
  the panel in any orientation, the first row by words and the others copied
  from it; before, on a screen turned on its panel it went down the columns
  of the frame buffer a byte at a time. Where the rectangle lies on the
  panel is worked out in the fill itself, with no call for it, which every
  short run of a line or a figure used to pay. On the JC8012P4A1C turned, in
  a batch: the lines along the axes 42 ms instead of 81, the outlines of
  rectangles 28 instead of 49; upright, each call alone, the lines 826 ms
  instead of 1019.
- **With one frame buffer the cache is written back in the middle of a batch
  less often**: each time the batch has written as much as the L2 cache
  holds, not a quarter of it. A line of the cache written again after it was
  written back goes out once more, many times over on a turned screen. The
  picture still appears in the order it is drawn, without the gaps the cache
  leaves when nothing is written back before the end. On the JC8012P4A1C, in
  a batch: upright the lines 713 ms instead of 822; turned the pixels 690
  instead of 780 and the lines 709 instead of 821.
- **A rectangle narrower on the panel than a line of the cache, next to the
  one filled before it,** is filled by the processor whatever its size, not
  by the PPA, which costs 57 us a call. The rows of a filled triangle or
  circle on a turned screen are such rectangles. The filled triangles of the
  PDQ test on the JC8012P4A1C turned took 2022 ms with every row given to the
  PPA and 812 with the rows left to the processor. That holds while the cache
  holds the rows of a column of the frame buffer; a narrow rectangle of more
  rows than that goes to the PPA whatever its size. On a JC1060P470, where a
  row of 2048 bytes leaves the cache 64 rows of a column, the filled triangles
  take 1.48 s so and took 4.93 with their rows left to the processor.
- **The rows of a filled figure on a turned screen are counted by the lines
  of the cache they take**, when the bus reckons how full the cache is. Such
  a row is a strip of the panel a pixel wide: a line of the cache for each of
  its pixels, and the same lines as the 31 rows beside it. Counted pixel by
  pixel, the strips had the cache written back every few rows, and each line
  went out several times over. A rectangle narrower than a line of the cache
  and 32 rows of the panel long or longer is counted by the rows it adds to
  its band of the panel, for 4 bytes of memory a band, 100 bytes for a panel
  800 pixels wide. The filled triangles of the PDQ test on the JC8012P4A1C
  turned: 465 ms instead of 812, the cache written back 460 times in a batch
  instead of 4266.

The first two share their code with the parallel RGB bus, where they were not
measured.

The PDQ test on the JC8012P4A1C turned to 1280x800, the totals: each call
alone 3.20 s instead of 5.44, in a batch 3.03 instead of 5.42, in memory 2.71
instead of 9.84; LovyanGFX takes 6.22, 5.69 and 10.91. Upright, each call
alone 2.07 s instead of 2.71, in a batch 1.91 instead of 2.67; LovyanGFX
takes 3.45 and 2.91.

New:

- **A virtual screen in PSRAM of an ESP32-P4 whose column the cache does not
  hold is named in the log**, with a width at which the cache holds it;
  `dgx_vscreen_init()` writes the line. Rows of a length that is a multiple
  of 256 bytes put the pixels of a column into few places of the cache: it
  keeps 128 rows of a column at rows of 1024 bytes and 512 at 1280, and in a
  screen of more rows the lines down the screen and the outlines draw many
  times slower. On a JC8012P4A1C the lines along the axes of the PDQ test
  over 1024x600 at 8 bits take 125 ms in a screen 1024 wide and 11 ms in one
  1040 wide, clipped to the picture and sent as a region; the whole test in
  memory on that board turned to 1280x800 takes 1.96 s at 1288x800 instead
  of 2.71. The recipe is "When lines down a virtual screen are slow" in
  docs/cookbook-en.md.

Documentation:

- **The JC1060P470 measured again** with examples/graphicstest as it is,
  upright at 600x1024: 4.14 s on the display, 1.13 s in memory, in
  docs/benchmarks-en.md. The internal memory the DSI bus and its display take
  and what a pixel costs in a batch and on its own, on both boards, are in
  docs/dsi-display-en.md: 6464 bytes with one frame buffer on the JC1060P470,
  6524 on the JC8012P4A1C.
- **What a column of a picture in PSRAM costs when it is written past the
  cache**, in docs/benchmarks-en.md: by the 2D DMA and through the direct
  address of the PSRAM, on ESP32-P4 chips of revisions 1.3 and 3.2, under
  ESP-IDF 5.5.4 and 6.1, with the display running and not. DGX uses neither.

Tests:

- test_vscreen_rows: the width named for a screen whose column a cache does
  not hold, against a cache counted set by set, for every width by eights at
  8, 16 and 32 bits; and a screen made that wide, clipped to the picture and
  sent as a region, which shows what a screen as wide as the picture shows.
- test_fb_area: a pixel set in place, by the three numbers of its place,
  against the model that places every pixel on its own, in every orientation.
- test_fb_area: a narrow rectangle counted by the rows it adds to its band,
  against the lines of the cache its bytes lie in, in every orientation at 16
  and 24 bits. It is built with the rows of a turned picture made 4 columns
  of the panel at a time, the rows of a filled rectangle copied from 4 pixels
  on and a narrow rectangle counted so from 8 rows on, so that its small
  panels go every way.

## 0.12.17 - 2026-12-04

A pixel set alone in a virtual screen costs a half to two thirds of what it
did, its lines and circles less as well, and a picture written through the
window of a screen that sends what has changed reaches its display.
LovyanGFX 1.3.1 beside DGX on a DSI and a QSPI display. The examples give
the task that draws 8 KB of stack, and every push is checked by a workflow
of GitHub.

Faster:

- **A pixel set alone in a virtual screen.** Each depth has a function of its
  own, chosen when the screen is made, so nothing tests the depth at every
  pixel. The area changed is emptied as left and top at `INT16_MAX` and right
  and bottom at `INT16_MIN`, so a pixel widens it with no test for empty, and
  outside a batch a virtual screen, which sends nothing, keeps no area at all.
  On an ESP32-S3 at 240 MHz, an 8-bit screen in internal memory:
  `dgx_set_pixel()` 80 cycles in a batch instead of 127, 68 outside one
  instead of 140. The pixels of the PDQ test set call by call in memory on a
  CYD: 63 734 us instead of 91 071; on a JC8012P4A1C, in a batch, 211 746
  instead of 243 565, and on its DSI display 543 850 instead of 552 380.
- **A slanted line and the outline of a circle on a virtual screen** of 8, 16,
  18, 24 or 32 bits a pixel. The screen walks them as every screen does, so
  they have the same pixels, but their runs go straight into its memory, cut
  by the clip, and what changed is marked once for the figure; before, every
  run was a call of `fill_rectangle()` with its checks and its mark, and a
  steep line is many runs of a pixel or two. The lines of the PDQ test in
  memory: on a CYD 54 958 us instead of 66 219, on a JC4827W543 54 817
  instead of 70 864, on a JC8012P4A1C 252 896 instead of 357 941.

Fixed:

- `write_area()` of a virtual screen and of a screen of `dgx_bw_init()` did
  not mark what it wrote as changed. On a display drawn through such a screen
  that sends what has changed, the AXS15231B, the CO5300, the ST7920, the
  SSD1306, the SH1106, the SSD1309, the ST7565R and the SSD1322, the pixels a
  program wrote through `set_area()` and `write_area()` reached the glass only
  when a later drawing sent the rows they lay in. Drawing calls of DGX were
  not touched by it: they mark what they draw themselves.
- The RGB bus builds under ESP-IDF 5.2, which has no
  `lcd_ll_swap_dma_data_byte_order()`: there the same bit is set through the
  call of the i80 bus. Not tried on a board under 5.2.
- `dgx_vscreen8_region_to_screen16()` takes its tables of faded colors and of
  the weights of a mask from the heap, only when it needs them: its frame on
  the stack is 448 bytes instead of 1216.

Examples:

- examples/graphicstest sets the pixels of the pixel test and sends each pass
  of the logo in a batch, as the sketches of the other libraries hold the bus
  through them, between `startWrite()` and `endWrite()`. On a CYD the pixels
  take 623 650 us on the display instead of 655 540.

Changes a program may see:

- The area changed of a `dgx_screen_t` is empty as `INT16_MAX` and `INT16_MIN`,
  no longer as zeros. Empty is still `dirty_right <= dirty_left`, and a screen
  a program makes itself out of zeros is empty too: its first change is sent
  from the corner (0, 0), more than changed, once.
- Every example gives the task that draws 8 KB of stack,
  `CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192` (`CONFIG_ARDUINO_LOOP_STACK_SIZE` for
  the Arduino sketch), and 16 KB in the window on the computer where it has one. The deepest
  calls of DGX, the soft pens and shapes, with the program's own code around
  them, overflowed the 3.5 KB that ESP-IDF gives by default.

Documentation:

- [Beside LovyanGFX on DSI and QSPI](docs/benchmarks-en.md#beside-lovyangfx-on-dsi-and-qspi):
  the PDQ test of LovyanGFX 1.3.1 and of DGX on a JC8012P4A1C, a JD9365 on
  MIPI-DSI, and on a JC4827W543, an NV3041A on QSPI, each call alone, each
  test one batch and drawn in memory; what the board file of LovyanGFX for
  the JC4827W543 draws wrong, and that it drew nothing on a CO5300.
- "How fast" in the README is one table of totals, DGX beside LovyanGFX and
  TFT_eSPI on a CYD, a JC4827W543 and a JC8012P4A1C, and a few lines, with
  what LovyanGFX 1.3.1 draws wrong on QSPI; every test is in the
  benchmarks. It no longer calls DGX slower at small figures
  by design: that holds for the SPI bus; on QSPI DGX draws them twice as fast
  as LovyanGFX.
- The tables of DGX in the benchmarks measured again with this version, but
  for the round ST77916 and the JC1060P470.
- The cookbook: when the board restarts while drawing, the stack of the task.

Tests:

- test/host: a pixel written through the window of a virtual screen of every
  depth and of a screen of `dgx_bw_init()` is sent; the lines and the circles
  of a virtual screen have the pixels of those of every screen and send the
  same area as changed, cut by the edges and by a clip, in a batch and
  outside one; every example sets the stack of its drawing task.
- `.github/workflows/check.yml`: the tests on the computer on every push, and
  `test/chips`, every call of DGX with every option, built for every chip
  under ESP-IDF 5.2, 5.5 and 6.1 on main, on a pull request and by hand.

## 0.12.16 - 2026-12-04

First steps for one who has not used ESP-IDF: a guide and five examples on
jef-sure/boards, each first in a window on the computer, then on a board.
The README and the main documents in Russian, the API reference naming
every call, checked by a test of its own. JPEG pictures decoded a sixth
faster on both processors of an ESP32-S3, the decoder kept in IRAM, and
drawn in the window on the computer as well. The JPEG pictures were timed on
a JC3248W535 and an ESP32-S3-Touch-AMOLED-1.32; the first steps ran on a
CYD and in the window.

New:

- **First steps**, [docs/first-steps-en.md](docs/first-steps-en.md) and
  `-ru.md`: from nothing to programs of your own, for one who has not used
  ESP-IDF. Step 0 installs ESP-IDF and builds the first program; five
  examples follow, `first_steps_1_hello` to `first_steps_5_pictures`: a
  greeting, text that changes, shapes and colors, motion without flicker and
  a tap, a photo and an icon. Each runs first in a window on the computer,
  then on the CYD or any other board of jef-sure/boards, which sets the
  display and the touch panel up: the programs name no pin and no driver.
  The README points to it at the top of "Getting started".
- **`CONFIG_DGX_JPEG_IN_IRAM`**, ESP32-S3 with `CONFIG_DGX_JPEG_TWO_CORES`:
  DGX's JPEG decoder kept in IRAM, for 11.5 KB of internal RAM. Decoding on
  both processors, they run different code through one instruction cache of
  16 KB and push each other's lines out of it; in IRAM a picture takes a
  sixth less time. On a JC3248W535 into a virtual screen in PSRAM: 320x240 of
  4:2:0 10.2 ms instead of 12.1, of 4:4:4 16.2 instead of 19.4, 1280x720
  128 ms instead of 150; with `DGX_VSCREEN_EXACT` 16.1 instead of 18.9 and
  196 instead of 231. On an ESP32-S3-Touch-AMOLED-1.32, to the display at
  80 MHz: 4:2:0 15.1 ms instead of 17.7, 4:4:4 21.1 instead of 25.0, gray
  14.5 instead of 17.1. On by default; see "Changes a program may see".
- **[Changes planned for DGX 1.0](docs/changes-1.0-en.md)**: what 1.0 takes
  away and changes for a program, and what stays, kept up to date.
- **examples/jpeg_demo**: JPEG pictures on a CYD, one scene after another,
  each timed: a picture of the screen from flash; one of 1280x960 read piece
  by piece and drawn a quarter as large; the same at its own size moving
  under the screen, only its seen part decoded; one half as large shown
  twice as large; one an eighth as large, turned. Also on the computer, by
  `make run`. Its pictures are a landscape drawn by its `make_photos.py`.
- A recipe "A JPEG picture" in the README, and "A photo fitted to the
  screen" in the cookbook: the picture made smaller as far as the screen
  needs, in its middle.
- `DGX_HOST_SRCS_JPEG` and `DGX_HOST_CFLAGS_JPEG` in `host/dgx_host.mk`: JPEG
  pictures in a program built for the computer. Not in `DGX_HOST_SRCS`, so a
  program that builds from it now takes no more.
- The API reference names every call of the headers of a program: the
  calls one by one of the dot morphs and their renderers, the matrices, the
  1-bit bitmaps, the efforts of handwriting, the helpers of `dgx_bits.h` a
  program may use, the turns of `dgx_output_orientation_t`, and the calls of
  the DSI and RGB buses for drivers.
- The README, the API reference, the supported panels, the window on the
  computer and the Arduino sketch in Russian: `README-ru.md`,
  `docs/api-ru.md`, `docs/panels-ru.md`, `docs/host-window-ru.md`,
  `docs/arduino-ru.md`; the converter of handwritten fonts and its tables in
  English, `docs/hw-font-en.md`. Every document of two languages links the
  other at its top, and `tools/readme_version.py` keeps the install lines of
  both READMEs.

Changes a program may see:

- On an ESP32-S3 with `CONFIG_DGX_JPEG_TWO_CORES` a program that draws JPEG
  pictures has 11.5 KB less of the heap: the decoder is in IRAM.
  `CONFIG_DGX_JPEG_IN_IRAM` off gives them back.

Fixed:

- JPEG pictures in a program built by ESP-IDF for its `linux` target, the
  window on the computer: `dgx_jpeg_draw()` and `dgx_jpeg_size()` were not
  built for it and the program did not link. DGX's TJpgDec is built there
  now, on one processor.
- The documents did not say that JPEG pictures need
  `CONFIG_DGX_ENABLE_VSCREEN`; without it a program that draws them does not
  link. The API reference, `dgx_jpeg.h` and the table of build options say
  it now.
- The API reference called `dgx_bus_dispose(&bus)` the earlier way to give
  up a bus; the earlier way is `bus->dispose(bus)`.
- Documents that said what the code no longer does: the SSD1322 in the
  supported panels was made by `dgx_ssd1322_init(bus, resolution, rst)`, the
  order before 0.12, and is `(bus, rst, resolution)`; the README gave every
  font need a function, where it is the constant `dgx_font_<need>`, and the
  pictures two kinds, where there are three; the benchmarks called columns
  of the table rows. Passages hard to follow are written plainly: the scroll
  of a panel, the window of a program that never waits, the screens
  `dgx_vscreen_array_set()` takes.
- `DGX_INT_SWAP` swaps through a third: a variable swapped with itself became
  0 before. `DGX_MIN` and `DGX_MAX` put their result in parentheses.
- `dgx_screen_destroy()` takes NULL, and a pointer to NULL, and sets the
  pointer to NULL always, as it says.
- Comments and messages that named old forms: the deprecation messages of
  the dot function say `dot_func`, the member it is; and the headers of the
  ST7789, ST7735, ST7920 and the window on the computer name the calls of
  now.

Tests:

- `make -C test/docs` checks the documents against the code: every function
  of the headers of a program is named in the API reference, or for a panel
  or a bus in `docs/panels-en.md`, but for deprecated ones and those that
  1.0 takes out of those headers; and in a checkout of git every link of the
  documents to a file of the repository finds the file and the heading.
- `test_screen` gives `dgx_screen_destroy()` NULL, a pointer to NULL and a
  screen without a destroy function of its own, swaps a variable with
  itself, and takes an assignment as a result of `DGX_MIN` and `DGX_MAX`.

## 0.12.15 - 2026-12-03

JPEG pictures decoded faster: on both processors of a chip that has two, by
the vector instructions of an ESP32-S3, the Huffman codes by tables, straight
into the memory of the screen; DGX's own decoder now before esp_new_jpeg. On
an ESP32-P4 16-bit pictures turned, mixed and transparent by the PPA, and the
scroll by the 2D DMA. `DGX_GREEN` is full again. The JPEG pictures were drawn
on a CYD and on an ESP32-S3-Touch-AMOLED-1.32 and timed on a JC3248W535; the
PPA and the 2D DMA ran on a JC8012P4A1C.

Faster:

- **16-bit pictures on a DSI display turned, mixed and transparent by the
  pixel processing accelerator (PPA)** of the ESP32-P4, read straight from
  the virtual screen: on a screen turned on its panel, as the landscape
  1280x800 of a panel that is 800x1280; turned by `DGX_VSCREEN_ORIENTED`; put
  with `DGX_VSCREEN_ALPHA`; put with `DGX_VSCREEN_TRANSPARENT`; or several of
  these at once. Before, the processor made such a picture into bands, or put
  a transparent one pixel by pixel. A whole screen on a Guition JC8012P4A1C
  (ESP32-P4 at 400 MHz, PSRAM at 250 MHz, two frame buffers) takes, in
  landscape, 20.4 ms instead of 68.6 as it is, 31.1 instead of 89.5 mixed,
  31.1 instead of 636 transparent; in the panel's own portrait, 20.7 instead
  of 43.6 turned half round, 21.4 instead of 58.7 mixed, 21.3 instead of 577
  transparent. A crossfade in landscape, one picture and another mixed over
  it, takes 52 ms a frame with one frame buffer instead of 157. The PPA
  mixes as it does for 8-bit screens, a channel one step off the processor
  at most, and `DGX_VSCREEN_EXACT` keeps the processor's mix; a picture
  turned or transparent is the same to the bit. A transparent picture under
  32x32 pixels stays with the processor, and so does a turned one under flash
  encryption, which keeps the PPA from turning pictures in PSRAM. The bus
  takes 224 bytes more of internal RAM for it.
- **JPEG pictures decoded on both processors** of a chip that has two: for a
  picture of 32 MCUs seen or more, `dgx_jpeg_draw()` starts a task on the
  other processor for the time of the call, which reads the Huffman codes of
  the picture and lists what they give, while the task that called makes the
  blocks of the lists, the pixels, and sends them; when that task falls
  behind, the other makes the chroma blocks itself, or the blocks of a
  grayscale picture. The pixels are the same as on one. The task has the
  priority of the caller and a stack of 4 KB; with the MCUs between the two
  it takes 7 to 16 KB of internal RAM.
  `CONFIG_DGX_JPEG_TWO_CORES`, on by default, turns it off.
- **JPEG pictures on an ESP32-S3 by its vector instructions**: the IDCT of a
  block, TJpgDec's on 16 bits eight columns at a time, what the chroma gives
  the colors and the colors of the pixels, in `src/jpeg/tjpgd_pie.S`.
- **TJpgDec of DGX reads the Huffman codes faster**: a code of up to 8 bits
  is found at once, by a table of 256 entries for each Huffman table, as
  libjpeg does; an AC element whose code and value bits are 9 or fewer, by a
  table of 512 entries for each AC table, as stb_image and libjpeg-turbo do;
  and two bytes of the picture are taken at once where neither is 0xFF. The
  pixels are the same; the decoder takes 4 KB more for the time of the call,
  7.6 KB.
- **TJpgDec of DGX writes into the memory of the screen** a picture put as it
  is, with no overlay layer over it, on a 16-bit virtual screen and on a
  display that keeps its picture in memory, as the CO5300 and the AXS15231B
  do: no pieces, no copy of them.
- Together, on a JC3248W535 (ESP32-S3 at 240 MHz): a picture of 320x240,
  4:2:0, takes into a virtual screen in PSRAM 12.1 ms on both processors and
  16.6 on one, where it took 44, and esp_new_jpeg takes 17.3; one of
  1280x720, 4:2:2, 151 and 202 ms, where it took 566, and esp_new_jpeg 203.
  With `DGX_VSCREEN_EXACT`, by the IDCT of R0.03, they take 18.9 and 231 ms
  on both processors. A frame of a camera, 320x240 4:2:2, put in the middle
  of a screen of 466x466 in memory takes 14.3 ms, 13.7 with
  `CONFIG_ESP32S3_DATA_CACHE_LINE_64B`. A picture of 320x240, 4:4:4, takes
  19.4 ms on both processors and 26.9 on one, a grayscale one 11.6 and 15.9.
  On the display of an ESP32-S3-Touch-AMOLED-1.32, at 80 MHz, a picture of
  320x240 takes 17.7 ms at 4:2:0, 25.0 at 4:4:4 and 17.1 in grayscale, where
  esp_new_jpeg takes 21.9, 28.6 and 18.8. On a CYD (ESP32 at 240 MHz, SPI at
  40 MHz) a picture of 320x240, 4:2:0, takes on the display 39 ms on both
  processors and 47 on one, where it took 53; 4:4:4, 42 and 70 ms, where it
  took 76; into a virtual screen 29 and 43 ms, where it took 49. On both
  processors the decoder takes 25.6 KB of internal RAM for the time of the
  call there, the stack of its task included; 9.8 KB on one.
- **`dgx_scroll()` and `dgx_scroll_no_fill()` on a DSI display move by the 2D
  DMA**, through a band of internal memory where the two places overlap. On
  the JC8012P4A1C the whole screen shifted by 24 rows or columns takes 14.4
  ms instead of 25 to 26, in either orientation, and a rectangle of 320x240
  1.1 to 1.3 ms instead of 1.7 to 2.1.

New:

- `dgx_dsi_counters_t` has a new last member, `turn_kb_a_ms`: behind the
  scan, how fast the PPA turns pictures into the frame buffer, as the bus has
  measured it.
- `dgx_bus_indexed_t` has a new last member, `transparent`, for a bus that
  puts a transparent 16-bit picture itself.
- `DGX_WEBGREEN`, the green of CSS, 0,128,0, under the name X11 gives it.
- `CONFIG_DGX_JPEG_ESP_NEW_JPEG`, off by default: `dgx_jpeg_draw()` takes
  espressif/esp_new_jpeg, where the program has it, before DGX's TJpgDec.

Changes a program may see:

- **`DGX_GREEN` is 0,255,0 again**, full as `DGX_RED` and `DGX_BLUE` are,
  as it was before 0.12.3, the same as `DGX_LIME`. The green of CSS that it
  was since, 0,128,0, is `DGX_WEBGREEN`.
- **A program that has esp_new_jpeg gets its JPEG pictures from DGX's
  TJpgDec**, faster on an ESP32-S3: esp_new_jpeg is taken, and linked by
  DGX, only with `CONFIG_DGX_JPEG_ESP_NEW_JPEG`. The decoder of an ESP32-P4
  is taken first, as before.
- On an ESP32-S3 the pixels of a JPEG decoded by DGX's TJpgDec are those of
  TJpgDec R0.03 within a step of RGB565: of the channels of a photo 98 to 99
  % are the same, the rest one step off. `DGX_VSCREEN_EXACT` gives the pixels
  of R0.03 to the bit, as before.
- The `read` function of a JPEG read piece by piece runs in the task of DGX
  on the other processor when the picture is decoded on both, in its stack
  of 4 KB, while the task that called `dgx_jpeg_draw()` waits.
- The JPEG decoder is no longer in the piece of flash kept together for the
  code a display runs for every window (`DGX_HOT`), which has 4.9 KB more
  room now, 11.4 of 16 KB in a program that draws JPEG pictures.

Fixed:

- With `CONFIG_DGX_DSI_PRIVATE_DMA2D` off the DSI bus was built with
  warnings of functions not used.

## 0.12.14 - 2026-12-02

JPEG pictures on every chip, by a decoder of DGX's own or a faster one the
program has; a clock of their own for the set-up and the commands of SPI and
QSPI panels, with which the CO5300 runs at 80 MHz; 16-bit virtual screens
made larger and turned faster; the texture quad on 8-bit screens. JPEG
pictures were drawn on a CYD by the new decoder, on the
ESP32-S3-Touch-AMOLED-1.32 by esp_new_jpeg and on a Guition JC8012P4A1C by
the decoder of the ESP32-P4; the clocks tried on that AMOLED, a JC4827W543
and a JC3248W535; the quad and the larger screens timed on a CYD.

New:

- **A clock of their own for the commands of an SPI or QSPI display**, for a
  panel that takes pixels at a faster clock than its datasheet allows for
  setting it up. `dgx_spi_options_t` has two more members, for
  `dgx_spi_init_with()`, `dgx_qspi_init_with()` and their `_on_bus` forms:
  `init_hz`, the clock the panel is set up at, with everything after that at
  `clock_speed_hz`; and `commands_at_init_hz`, with which windows, turns and
  brightness go at `init_hz` as well, and only pixels at `clock_speed_hz`.
  See [Bus backends](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#bus-backends).
  `dgx_bus_protocols_t` has a new last member, `init_clock`, which
  `dgx_lcd_init()` calls around its table; a bus without it leaves it NULL.
  A bus of one clock is as fast as before: a pixel on a CYD (ESP32, ILI9341
  on SPI at 40 MHz) takes 11.7 us with and without the change.
- The CO5300 of the Waveshare ESP32-S3-Touch-AMOLED-1.32 draws right at 80 MHz,
  the whole picture in 11.7 ms instead of 22.4 and 60 frames a second with
  `tear_free`. [panels-en.md](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/panels-en.md)
  names the settings of ESP-IDF that keep that rate while Wi-Fi sends. The
  NV3041A of the JC4827W543 and the AXS15231B of the JC3248W535 do not take
  80 MHz, not even with their commands at 40 or 20 MHz.
- **JPEG pictures**, [include/dgx_jpeg.h](https://github.com/jef-sure/esp32-component-dgx/blob/main/include/dgx_jpeg.h):
  `dgx_jpeg_draw()` draws one on any screen, from memory or read piece by
  piece, larger and turned as virtual screens are, or made 2, 4 or 8 times
  smaller as it is decoded; `dgx_jpeg_size()` tells its size. DGX decodes it
  on every chip with its own copy of TJpgDec, the Tiny JPEG Decompressor of
  ChaN, R0.03, in `src/jpeg/tjpgd.c`: its pixels are those of the original to
  the bit, it takes grayscale pictures and frames of MJPEG without Huffman
  tables, it puts only the part the clip lets through, and it is faster.
  Where the program has espressif/esp_new_jpeg, or on an ESP32-P4 with its
  decoder, the faster one is used; DGX depends on none. A picture of 320x240
  takes 53 ms on a CYD and 5.8 KB for the time of the call, shown as it is
  decoded, where LovyanGFX 1.2.7 takes 76 ms on the same board; 22 ms on the
  ESP32-S3-Touch-AMOLED-1.32 with esp_new_jpeg; 1280x720 takes 12 ms on an
  ESP32-P4 into a virtual screen that has the rows for it. See
  [JPEG pictures](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/api-en.md#jpeg-pictures)
  and [JPEG pictures on a CYD](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/benchmarks-en.md#jpeg-pictures-on-a-cyd).
- `dgx_image_need()` and `tools/dgx_images.py` take `JPEG <file>...`, read by
  Pillow when the picture files are made; without Pillow they are refused
  with how to get it.
- `dgx_draw_texture_quad_with()` draws on screens of 8 bits. An 8-bit texture
  is copied value by value, through `remap` where it is given, with a value or
  opacities left out, its edges hard. With `DGX_TEXTURE_INK` the values are
  amounts of ink, and soft edges, opacities and bilinear samples mix them. With
  `inverse`, a table of 4 KB made by the new `dgx_lut_inverse()`, they are
  indices mixed in colors and brought back, and a 16-bit texture goes there as
  well. `dgx_texture_quad_t` has three more members, `remap`, `screen_lut` and
  `inverse`. A quad of 80x80 pixels turned takes 1.8 ms copied on a CYD, 7.2
  as ink with soft edges and bilinear, 11 so in colors. A quad on a 16-bit
  screen takes 1 to 2 % longer there than before.
- examples/soft_shapes_demo sets `CONFIG_ESP32S3_DATA_CACHE_LINE_64B`, with
  which drawing in PSRAM is faster and no more memory is taken.

Faster:

- A 16-bit virtual screen put larger by `DGX_VSCREEN_SCALE` without smoothing,
  or turned into the memory of another one, opaque, with no alpha and no
  overlay layer over it: its pixels go as they lie, two bytes at once, instead
  of each taken apart and put together. On a CYD (ESP32 at 240 MHz) 60x60
  pixels made twice as large into memory take 0.29 ms instead of 4.0, turned
  as well 0.28 instead of 4.1, turned alone 0.09 instead of 2.1; to the display,
  where the wire takes most of it, 6.06 instead of 6.37. On an ESP32-S3 a
  JPEG of 240x240 decoded and put twice as large on the CO5300 takes 32 ms.

Fixed:

- `tear_free` of the CO5300 reckoned with a scan that passes the rows in the
  whole period. It passes them in the period without the pause between two
  scans, the length of the TE pulse: 0.55 ms of 16.7 on that board. A write
  started late ahead of the scan could meet it on the last rows of the scan,
  up to 0.27 ms too late by the numbers, and show a tear there. The pulse is
  measured now. A window as tall as the glass and a few pixels wide, which had
  no time without a tear by the old reckoning and was sent at once, has one.

## 0.12.13 - 2026-11-27

An example of GIF animations on a CYD, faster sprites of 1 or 4 bits drawn
by their colors, and pictures drawn by their colors on 18-bit displays
whole again: since 0.12.12 every run lost its end. Checked by host tests
and builds for ESP32, ESP32-C3, ESP32-S3 and ESP32-P4 under IDF 5.5.4 and
6.1; the example run on a CYD and the sprite timed on one.

New:

- **[examples/gif_demo](https://github.com/jef-sure/esp32-component-dgx/tree/main/examples/gif_demo)**:
  three GIF animations on a CYD, made into files of pictures at build
  time and drawn by the frame of the time: a spinner of 4 bits with a
  transparent background, a bouncing ball of 8 bits, a bar played three
  times as its GIF says; the frame and the time it took under each. Also on
  the computer, in a window, by `make run`. The GIFs are drawn by
  `make_gifs.py` with the standard library of Python alone. GIF files of an
  example go into the package.

Faster:

- A picture of 1 or 4 bits drawn by its colors, a sprite above all, takes
  what each of its values puts from a table made once for the picture,
  without `DGX_IMAGE_OPAQUE` too: on a display behind a bus, by runs, and
  in the memory of a virtual screen, unless a value partly opaque is mixed
  with what lies under it there. Before, every pixel was read, its opacity
  looked at and its value found on its own. On a CYD (ESP32, ILI9341 on
  SPI, 16 bits) a sprite of 100x70 over a drawn background, 125 runs, with
  the cell of 106x80 it is drawn in: 16.6 ms -> 14.0 ms, faster than the
  same sprite put from an 8-bit virtual screen with its value 0 left out
  (15.4 ms). `src/vscreen/image.c` takes 1.7 KB more of flash on an ESP32.

Fixed:

- A picture drawn by its colors without `DGX_IMAGE_OPAQUE` on a display of
  18 bits behind a bus lost the last quarter of every run of a row: a pixel
  of 18 bits lies in three bytes, and the run handed the window 18 bits a
  pixel since 0.12.12. A run of 7 pixels showed 5. It hands it three bytes
  a pixel again.

Tests:

- test_image_soft: a panel of 18 bits, three bytes a pixel, against a
  virtual screen of 18 bits, by runs and in one window, in every turn.
- test/images writes the block of a GIF that tells how many times it is
  played as GIF defines it, a name of 11 bytes and a sub-block of 3, which
  other readers than DGX's take too.
- test_image_soft: pictures of 1 and 4 bits against the same values in 8
  bits, which are drawn without the table, on displays behind a bus and in
  the memory of a virtual screen, with and without opacities, and soft over
  a virtual screen whose pixels differ.

## 0.12.12 - 2026-11-27

Animations of GIF files, snapshots of a screen read off a device, and
pictures drawn by their colors two to three times faster, with
`DGX_IMAGE_BG` for soft icons over a background of a known color. The colors
of pictures made of PNG files, of pictures of 16 bits on deeper screens and
of `dgx_screen_rgb()` on screens of 4 and 32 bits are the colors the program
writes and the screens draw. Checked by host tests and builds for ESP32,
ESP32-C3, ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1; the pictures by
their colors timed on a CYD.

New:

- **Animations of GIF files.** `dgx_image_need(<name> GIF <file> ...)` makes
  the frames of a GIF into a set of pictures of any kind and depth, each
  frame whole, drawn over the one before as the GIF says, its transparent
  color and its disposal kept; `DELAY <ms>` and `LOOPS <n>` make an
  animation of PNG pictures. The file keeps the delay of every picture and
  how many times it is played, in reserved bytes of its head: a DGX before
  this one reads it as a set. `dgx_image_file_frame()` gives the frame to
  show a time after the animation began, its loops counted, and
  `dgx_image_file_delay()` the delay of one; `dgx_image_file_t` has
  `delays` and `loops` at its end. The GIF reader, like the PNG one, needs
  nothing but the standard library of Python.
- **Snapshots of a screen**, `dgx_snapshot.h`: `dgx_screen_snapshot()`
  hands the picture of a screen that can be read, or of a rectangle of it,
  as a `.dgxi` file to a function of the program a piece at a time;
  `dgx_screen_snapshot_print()` writes it to the console as base64 between
  marks, with its length and CRC-32, and lets other tasks run for a tick
  after every 4 KB, so that a long snapshot does not trip the task
  watchdog.
  `tools/dgx_snapshot.py` reads them off a serial port or a saved log and
  writes a `.dgxi` file and a PNG of each; `tools/dgx_images.py png` turns
  any `.dgxi` picture into a PNG.
- **`DGX_IMAGE_BG`** for `dgx_image_blit()` with `DGX_IMAGE_SOFT`: a pixel
  partly covered is mixed with `bg`, not with what lies on the screen, and
  one not covered is left as it is, as soft letters are with
  `DGX_FONT_BG`: a soft icon on a display behind a bus without its box
  written whole.

Faster:

- A picture drawn by its colors (16 bits, `colors`, or a soft mask) walks
  a row of the screen along a row of the picture, reading its pixels by a
  loop for each format and putting them by a loop that needs no division a
  pixel; before, every pixel was looked up in the picture on its own. With
  `DGX_IMAGE_OPAQUE` on a screen of 16 bits one loop for each format reads
  a pixel and writes its value: a value of a picture of 1 or 4 bits is
  worked out once for the picture, and a row of a picture of 16 bits
  without a plane, neither turned nor mirrored, is copied as it lies.
- With `DGX_IMAGE_OPAQUE` on a display behind a bus such a picture goes out
  in one window through the two halves of the buffer of the bus, a row made
  while the one before is on the wire, as a virtual screen goes to a
  display; at a scale a row is made once for all the rows of its band.
  Before, every run of a row had a window of its own. On a virtual screen
  it is written into its memory; before, a row of memory was allocated at
  every call. Without `DGX_IMAGE_OPAQUE` the runs of a display behind a bus
  go one after another through the halves of its buffer, each made while
  the one before is on the wire. On a CYD (ESP32, ILI9341 on SPI, 16 bits),
  a cell of 106x80 drawn again with its paper and the picture in it: a
  picture of 100x70 of 4 bits through `colors` 11.95 ms -> 4.06 ms, of 16
  bits 11.43 ms -> 4.08 ms, faster than the same pictures put through an
  8-bit virtual screen and a map (4.86 ms) or as a virtual screen of 16
  bits (4.45 ms); a soft mask of 64x64 9.51 ms -> 4.81 ms, a picture of 16
  bits with a plane of opacity 9.10 ms -> 4.59 ms. Over a drawn background
  without `DGX_IMAGE_OPAQUE`, where every run keeps a window of its own, 4%
  less. `src/vscreen/image.c` takes 4 KB more of flash on an ESP32.

Fixed:

- A picture drawn by its colors on a screen of 1 or 4 bits a pixel with
  windows, a virtual screen or a monochrome display of `dgx_bw_init()`
  (SSD1306, SH1106, SSD1309, ST7565R), handed each run of a row to the
  window with its length rounded up to whole bytes, and the rest of the
  last byte went around the window onto the first pixels of the run: a
  mask of 12x10 on a virtual screen of 1 bit had 17 to 19 pixels wrong. A
  run now takes as many bits as its pixels; 12-bit pixels go to a display
  behind a bus with the rest of their last byte, as the texture quad sends
  them.
- A picture drawn by its colors on a display behind a bus, a row of it
  longer than the buffer of the bus, went by runs through a row of memory
  of its own, which was filled with the next run, and freed at the end,
  while the run before could still be on its way from it by DMA. The row is
  now waited for, as the buffer of the bus is.
- `tools/dgx_images.py` rounded every channel of a picture of pixels to the
  nearest level, where `DGX_RGB_16()`, `dgx_rgb_to_16()` and
  `dgx_screen_rgb()` keep its high bits: a color of a PNG came one level
  off the same color written by the program in 52 of the 256 values of a
  channel of 5 bits and 42 of 6 bits, so a background drawn in the color of
  an icon met it with a step, and a texture key missed its pixels. The tool
  keeps the high bits now, at every depth; a picture made again may differ
  by one level in a channel. The opacity of a mask is still rounded.
- A picture of 16 bits drawn on a screen of 18 or 24 bits took its
  channels with their low bits 0, white as (248, 252, 248); they are
  widened by their high bits now, as `dgx_vscreen_to_argb8888()` and the
  DSI bus widen them, and white stays white.
- `dgx_screen_rgb()` gave a screen of 4 bits a level 0 .. 15, where such a
  screen, a virtual screen of 4 bits and the SSD1322 on it, keeps the level
  in the high nibble: white came out black, and so did the colors of an
  indexed picture by `dgx_image_file_colors()`. It gives `0x00` .. `0xF0`
  now, the value the screen draws, as the mixing of soft text and of
  pictures, the snapshots and `dgx_vscreen_to_argb8888()` take it. On a
  screen of 32 bits it gave the brightness of the color, and gives the color
  opaque now, `0xFFRRGGBB`.

Tests:

- test_image_soft: a box with `DGX_IMAGE_OPAQUE` on a display behind a bus
  goes in one window, every pixel once and as a virtual screen has it, in
  every turn and at every scale, through the halves of a buffer and through
  a buffer of one row; with `DGX_IMAGE_BG` by runs, as on a virtual screen;
  every format, with and without opacities, and every way of putting it,
  against the pixels the loop for any screen makes; the bus of the test
  takes the pixels sent without waiting off the buffer only later, as DMA
  does, so a buffer written over too early shows; pictures by colors on
  virtual screens of every depth and of an odd width, the pixels near them
  kept; masks on a monochrome screen of `dgx_bw_init()` as on a virtual
  screen of 1 bit.
- test_snapshot: snapshots of virtual screens of every depth, whole and by
  rectangles whose edges cut bytes, read back pixel for pixel; the console
  form against the length and CRC of the file; a screen behind a bus
  refused.
- test_image_file: the delays of an animation and the frame at a time, with
  loops and for ever.
- test/images: GIF files, interlaced or not, with transparency and
  disposal, against frames counted here and against PIL; animations of PNG
  pictures; every kind read back to a PNG; snapshots printed by DGX among
  lines of a log, read by `tools/dgx_snapshot.py`, a spoiled one told.

Documentation:

- Animations, `DGX_IMAGE_BG` and the ways a picture by its colors goes out
  in `docs/pictures-en.md` and `-ru.md`; snapshots in the API reference and
  the cookbook.
- The cookbook turns a picture by any angle: a needle of 16 bits of a
  `.dgxi` file put on the texture quad around its origin, its edges soft,
  its plane of opacity the alpha map; checked on a CYD and the Guition
  JC8012P4A1C.

## 0.12.11 - 2026-11-26

Pictures with soft edges: masks of 4 or 8 bits for icons in one color,
pictures of 16 bits with a plane of opacity drawn by `dgx_image_blit()`,
and indexed pictures put on any screen by the colors of their values.
Checked by host tests, builds for ESP32, ESP32-C3, ESP32-S3 and ESP32-P4
under IDF 5.5.4 and 6.1, and on a CYD and the Guition JC8012P4A1C.

New:

- **Pictures with soft edges.** `dgx_image_blit()` takes `DGX_IMAGE_SOFT`,
  which mixes the edges of a picture by the opacity of every pixel, as soft
  text mixes its letters: with what lies under them on a screen that can be
  read (a virtual screen of 4 to 24 bits, a DSI display), with `bg` under
  `DGX_IMAGE_OPAQUE`, the box written whole, every pixel once, so a soft icon
  on a display behind a bus does not blink; elsewhere a pixel is put whole
  from half its opacity on. DGX does not read a display back.
  - **Masks**: the value of a picture of 4 or 8 bits drawn with
    `DGX_IMAGE_SILHOUETTE | DGX_IMAGE_SOFT` is how much of `color` covers the
    pixel. `dgx_image_need(... BITS 4 MASK)` makes them of the opacity of a
    PNG, or of its brightness (`INK DARK` for the dark), a kind of `.dgxi`
    file of format 2, which an earlier DGX refuses as a later format.
  - **Pictures of 16 bits** in `dgx_image_t`: `DGX_IMAGE_16BPP`, RGB565, and
    a plane of opacity in the new member `alpha`. `dgx_image_file_image()`
    gives the pictures of 16 bits of a `.dgxi` file so, and they go by
    `dgx_image_blit()` with its turns, scale and clip, soft or hard.
  - **Indexed pictures by their colors**: `dgx_image_blit_t` has `colors`
    and `alpha`, the color and the opacity of each value, which take a
    picture of 1, 4 or 8 bits to any screen, not only to an 8-bit virtual
    screen through a map. `dgx_image_file_colors()` fills them from the
    palette of a file for a screen.
  - The new members of `dgx_image_t` and `dgx_image_blit_t` are at their
    end: a structure filled by the names of its members is as before.

Tests:

- test_image_soft: masks, pictures of 16 bits and tables of colors, mixed
  with what lies under them, with the paper, and put from half on a display
  behind a bus, every pixel of an opaque box written once; a picture drawn
  by a table of colors lands as the same picture in one color in every
  turn, at every scale and clip.
- test_image_file: masks, pictures of 16 bits and the colors of a file;
  every spoiled file that is read drawn soft too.
- test/images: masks made of opacity and of brightness, dithered; a picture
  of 16 bits drawn by `dgx_image_blit()` as its virtual screen shows it.

Documentation:

- `docs/pictures-en.md` and `docs/pictures-ru.md`: masks, soft edges and
  what they are mixed with. The icon of the README and of the cookbook is a
  soft mask.

## 0.12.10 - 2026-11-26

Pictures from PNG files, made into `.dgxi` files when a program is built and
read in place; the files of pictures and fonts embedded at an address
divisible by 4 on every version of ESP-IDF; a texture quad that refuses a
16-bit texture at an odd address; the README links the components that work
with DGX. Checked by host tests, builds for ESP32, ESP32-C3, ESP32-S3 and
ESP32-P4 under IDF 5.5.4 and 6.1 and for the linux target, and on a CYD and
the Guition JC8012P4A1C, every embedded file read from flash there.

New:

- **Pictures from PNG files**, `.dgxi`: a set of PNG pictures made, when the
  program is built, into one file of bytes that DGX reads in place.
  - `dgx_image_need(<name> PNG <file>... [BITS n] ...)` in a `CMakeLists.txt`,
    or a need a line in a file of needs, `dgx_image_needs_file(<file>)`, for
    a tool that writes the needs and never the `CMakeLists.txt`. A mistake
    stops the configure step with the file and the line.
  - Every depth of a virtual screen, 1, 4, 8, 12, 16, 18, 24 and 32 bits, of
    two kinds: indexed pictures of 1, 4 or 8 bits for `dgx_image_blit()`,
    with the colors of the PNG in a palette, a value 0 transparent unless the
    palette is full; pictures of pixels laid out as a virtual screen keeps
    them, read by `dgx_vscreen_from_array()`, with a plane of opacity where
    the PNG is transparent. The colors kept exactly, or reduced by median cut
    with `REDUCE`; Floyd-Steinberg with `DITHER` at any depth; `INK`,
    `ALPHA`, `BACKGROUND`, `ORIGIN`.
  - `dgx_image_file_open()`, `dgx_image_file_picture()` and
    `dgx_image_file_image()` (`dgx_image_file.h`) read a file embedded, from
    a file system or from the network: nothing copied, a file spoiled or cut
    refused, at any address and on a processor of any byte order.
  - `tools/dgx_images.py`, the one writer of the format, in Python 3.8 or
    later and its own library: as a command, `make` and `build` on the host,
    or as a module, for a tool that has the PNG files itself.
  - The files are embedded by `build/dgx_assets/dgx_assets.S`, as
    `dgx_asset_<name>` and `dgx_asset_<name>_size` of `dgx_assets.h`, at an
    address divisible by 4 on every version of ESP-IDF and in a section of
    their own, which the linker leaves out when the program does not name
    it. With `dgx_fonts_files()` every font file is embedded the same way,
    by the name of its file, and read in place, its tables not copied.

Fixed:

- **`dgx_draw_texture_quad_with()` refuses a 16-bit texture whose pixels
  start at an odd address**, with `ESP_ERR_INVALID_ARG` and a line in the
  log. It reads them as 16-bit words, and such a read at an odd address is
  a LoadStoreAlignment exception on the Xtensa chips, the ESP32, ESP32-S2
  and ESP32-S3.
  A `const uint16_t` array is always aligned; bytes embedded by
  `EMBED_FILES` of ESP-IDF need not be. The description of
  `dgx_vscreen_from_array()` said that a picture in flash needs no
  alignment, being read byte by byte; it now names this call as the one
  that reads by words. `dgx_draw_texture_quad()` reads byte by byte and
  takes such a texture.

Tests:

- test/images, `make -C test/images`: every file `tools/dgx_images.py`
  makes is read and drawn by DGX built for the host under the sanitizers,
  at four addresses, and compared with its PNG pixel by pixel at every depth
  and of both kinds; the colors, the refusals, the files of needs and
  `dgx_assets.S`. The PNG reader against PIL on the 176 pictures of
  PngSuite, every spoiled one refused.
- test_image_file: files of every kind cut at every length and spoiled byte
  by byte, four ways, at four addresses, refused or read within their
  bounds.
- test_texture_quad: a 16-bit texture at an odd address refused by
  `dgx_draw_texture_quad_with()` and drawn at an even one, and drawn by
  `dgx_draw_texture_quad()` at both.

Documentation:

- `docs/pictures-en.md` and `docs/pictures-ru.md`: the needs of pictures,
  the two kinds, the colors, the files the build makes and embeds, the
  format. The README has a recipe, the cookbook an icon of a PNG in its
  states, and the fonts guide the fonts embedded.
- The README links the components that work with DGX, in the ESP Component
  Registry and their sources: dgx-ui, dgx-di, dgx-ge, boards and dgx-lvgl.
- `docs/fonts-en.md` and `docs/fonts-ru.md` name the ESP-IDF releases whose
  `target_add_binary_data()` takes `ALIGN`: 6.0.3 and 6.1.1. They said 6.0,
  which has none, nor has 6.1 or any 5.5 release up to 5.5.5.

## 0.12.9 - 2026-11-26

The NV3007 of 142x428 bar panels on SPI, checked on a 2.79-inch module, and
a cookbook of small everyday recipes. Checked by host tests, builds for
ESP32, ESP32-C3, ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1, and on the
module.

New:

- **NV3007**: the controller of 142x428 bar panels, 2.79-inch modules among
  them, on SPI or the 8-bit parallel bus: `dgx_nv3007_init(bus, rst,
  backlight, color_bits, cbo, resolution)` with `DGX_NV3007_142X428` or
  `DGX_NV3007_428X142`, enabled by `CONFIG_DGX_ENABLE_NV3007`, and its
  description `dgx_panel_nv3007_142x428` for `dgx_panel_init()`.
  - The memory of the controller is 168x428, and the glass lies 12 columns
    into it. The init table is the one Arduino_GFX has for the 2.79"
    module; 16 or 18 bits a pixel.
  - A module on an ESP32-C3 drew right at 20 MHz on SPI, at 16 bits and in
    all eight orientations; a fill of the whole screen took 49 ms, the time
    of its bits on the wire.
  - `examples/nv3007_demo` checks a module: named colors and ramps, the
    eight orientations, the time of a fill, lines one pixel wide, and the
    log says what each picture should look like. It has the other table
    Arduino_GFX has for the controller, for a module of another glass.

Fixed:

- **`dgx_bits.h` builds without warnings under `-Wextra`**: eight of its
  inline functions left the pixel index unused, which a program built with
  `-Wextra` was warned about once for each.

Tests:

- test_nv3007: against a model of the controller's 168x428 memory, a point
  drawn in each of the eight orientations comes out on the glass where the
  turn puts it and nothing is written outside the glass; 16 and 18 bits and
  no other depth, inversion off, the display on once the screen is black.

Documentation:

- **A cookbook**, `docs/cookbook-en.md` and `docs/cookbook-ru.md`: short
  recipes for the small tasks of almost every program. Text set right or
  centered, and in the middle of a box; a value that changes in place, on a
  plain background by a field and over a picture through a small virtual
  screen; text wrapped to a width; the degree sign and the fonts that have
  it. A button, a progress bar, a battery icon; the backlight dimmed by
  LEDC and turned off when idle; a clip; two displays; and a table of what
  a wrong picture usually means. The pictures are drawn by the code of the
  recipes on a PC, by `docs/images/cookbook.c`.
- The API reference says how to set a text at the end of its place over a
  picture, where a field would paint its whole width.

## 0.12.8 - 2026-11-25

The soft edges of a texture quad by the exact share of a pixel, quads that
are not convex refused, and a README that installs 0.12. Checked by host
tests, builds for ESP32, ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1, and
timed on the Waveshare ESP32-S3-Touch-AMOLED-1.32.

Fixed:

- **The soft edges of `dgx_draw_texture_quad_with()` cover a pixel by the
  share of its area inside the quad**, counted exactly, as the shapes of
  0.12.6 count it. They took the distance from the nearest side, which is
  right along a straight edge but too much at a corner and at a sharp tip: a
  corner of a square a quarter of a pixel off the grid gave 0.75 of its pixel
  instead of 0.5625, and the tip of a thin parallelogram up to 10/32 too
  much. A soft sprite and a soft polygon of the same corners now agree. On
  the Waveshare ESP32-S3-Touch-AMOLED-1.32 a soft card of 125x83 takes
  2.69 ms with the nearest texel instead of 2.28, and 6.98 ms bilinear
  instead of 6.56.
- **A quad that is not convex is refused** by `dgx_draw_texture_quad()` and
  `dgx_draw_texture_quad_with()`, with `ESP_ERR_INVALID_ARG`: one whose sides
  cross or that bends inward drew a mess. `dgx_draw_texture_quad_with()`
  draws nothing for a quad with a corner given twice or three corners on a
  line, as for one of no area: there is no map of the square onto it, and
  such a triangle came out in the color of one texel.

Tests:

- test_texture_quad: the soft edges of a square a quarter of a pixel off the
  grid, a turned rectangle, a thin parallelogram and a quad in perspective
  against the share of every pixel counted by 32 x 32 points; a quad whose
  sides cross and one bent inward refused by both calls, a triangle with each
  of its corners given twice drawn by the one and not by the other.

Documentation:

- The README installs `^0.12.7`; it gave `^0.11.0`, which takes no 0.12.

## 0.12.7 - 2026-11-25

Two drivers: the ST7796S of 320x480 panels on SPI, checked on a module, and
the AXS15231B of the 320x480 IPS panel of the Guition JC3248W535 on QSPI,
which keeps its picture in PSRAM. Checked by host tests, builds for ESP32,
ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1, and on the two displays.

New:

- **ST7796S**: the controller of 320x480 panels, often 4-inch modules, on
  SPI or the 8-bit parallel bus: `dgx_st7796s_init(bus, rst, backlight,
  color_bits, cbo, resolution)` with `DGX_ST7796S_320X480` or
  `DGX_ST7796S_480X320`, enabled by `CONFIG_DGX_ENABLE_SPI_ST7796S`, and its
  description `dgx_panel_st7796s` for `dgx_panel_init()`.
  - The init table is the one TFT_eSPI, LovyanGFX and Espressif's
    esp_lcd_st7796 share. 16 or 18 bits a pixel; the 24-bit format of the
    controller is for its 8080 parallel buses only.
  - A module on an ESP32 drew right at 40 MHz on SPI, at both depths and in
    all eight orientations, though the datasheet gives about 15 MHz.
  - `examples/st7796s_demo` checks a module: named colors and ramps at 16
    and 18 bits, the eight orientations, the time of a fill, and the log
    says what each picture should look like.
- **AXS15231B**: the controller of the 320x480 IPS panel of the Guition
  JC3248W535, on QSPI: `dgx_axs15231b_init(bus, rst, backlight, color_bits,
  cbo, resolution)` with `DGX_AXS15231B_320X480`, enabled by
  `CONFIG_DGX_ENABLE_AXS15231B`.
  - The controller stores its picture in blocks of 4x4 pixels, and a window
    that starts or ends inside a block spoils the rest of it. The screen
    keeps its picture in a 16-bit virtual screen, 300 KB of PSRAM, and sends
    what a call changed widened to whole blocks, in pieces of whole rows.
  - On QSPI the controller mirrors its axes but does not swap them, so the
    driver lays the picture onto the glass itself as it sends it, in all
    eight orientations. A turn sends nothing.
  - A fill of whole blocks goes to the panel by its color: on that board a
    fill of the whole screen takes 16.2 ms at 40 MHz. The PDQ graphics test
    takes 8.0 s drawn straight on the display, 1.2 s with every timed part a
    batch and 0.82 s in memory, see docs/benchmarks-en.md.

Tests:

- test_st7796s: MADCTL at start and after every turn agrees with the size
  and orientation of the screen, the window covers the whole memory every
  way, 16 and 18 bits and no other depth, command set 2 locked again at the
  end of the init, inversion off, the display on once the screen is black.
- test_axs15231b: every window the driver sends is of whole blocks, the
  pixels go in pieces of whole rows, MADCTL never swaps the axes; the glass
  shows what a panel turned by MADCTL shows for the same drawing in all
  eight orientations, and a turn leaves it as it was.

## 0.12.6 - 2026-11-25

A picture on four corners that lie between pixels, an arc gauge with soft
edges, and shapes whose places lie between pixels, painted with gradients,
translucent and soft, with an example of them on a round AMOLED. Checked by
host tests, builds for every ESP32 chip under IDF 5.5.4 and 6.1, and on the
Waveshare ESP32-S3-Touch-AMOLED-1.32.

New:

- **`dgx_draw_texture_quad_with()`** puts a region of a virtual screen on a
  convex quadrilateral that `dgx_texture_quad_t` describes, for motion slower
  than a pixel a frame.
  - The corners are in sixteenths of a pixel, `DGX_SUBPIXEL`. A
    parallelogram is mapped affine, and so are corners rounded each from
    those of one; any other quad is mapped in perspective.
  - `DGX_TEXTURE_BILINEAR` mixes the four texels around a point,
    `DGX_TEXTURE_SOFT` gives a pixel on an edge the share of it the quad
    covers.
  - A texture of 8 bits is indices into `lut`, with an opacity for each in
    `alpha`; `alpha_map`, a virtual screen of 8 bits, gives each texel of a
    texture of either depth an opacity of its own; `DGX_TEXTURE_KEY` leaves
    out one color of a 16-bit texture.
  - Soft edges and translucent texels are mixed with what the screen has
    where it can be read, or with `paper` (`DGX_TEXTURE_PAPER`) on a display
    behind a bus.
  - The quad moved by whole pixels has the same pixels, moved, so strips of
    rows and a clip leave no seams.
  - On that board a turned picture takes 0.18 µs a pixel with the nearest
    texel, where `dgx_draw_texture_quad()` takes 0.16, and 0.57 µs bilinear.
- **`dgx_gauge_init_soft()`**: the arc gauge with soft edges. The color
  around the ring comes after the background color; the edges of the ring
  are mixed with it, and the edge between two steps of different colors
  with both. Every color mixed is one the gauge knows, so the ring is soft
  on a display behind a bus too. `dgx_gauge_t` has two members more for it.
- **Shapes between pixels**, each taking a struct with its place and size in
  sixteenths of a pixel and a paint, `dgx_paint_t`, on a screen of any depth:
  - `dgx_fill_ring_with()`: a ring, the part of it between two angles with
    its ends cut along the rays or round, a sector, a disc;
  - `dgx_draw_wedge_with()`: a straight line whose width changes from one end
    to the other, its ends straight or round: the needle of a dial;
  - `dgx_fill_ellipse_with()`, `dgx_fill_round_rectangle_with()`;
  - `dgx_fill_polygon_with()`: any polygon, filled where its sides go round
    a point, a star of one stroke too;
  - `dgx_draw_polyline_with()`: a line of a width through points with round
    joints, straight, a smooth curve through them (`DGX_POLYLINE_SMOOTH`), or
    a curve for the values of a chart that goes neither above nor below two
    neighbouring values (`DGX_POLYLINE_MONOTONE`).
  - The paint is one color or a linear or radial gradient
    (`DGX_PAINT_LINEAR`, `DGX_PAINT_RADIAL`), translucent by `opacity`
    (`DGX_PAINT_OPACITY`), with soft edges (`DGX_PAINT_SOFT`), mixed with
    what the screen has or with `paper` (`DGX_PAINT_PAPER`).
  - The share of a pixel a shape covers is counted exactly, and a shape
    moved by whole pixels has the same pixels, moved.
  - On that board a soft circle of radius 100 takes 4.1 ms, where the hard
    `dgx_fill_circle()` takes 1.97; the needle of a dial 0.7 ms.
- The example `soft_shapes_demo` for the Waveshare ESP32-S3-Touch-AMOLED-1.32:
  a dial, shapes, a chart, a textured card and a gauge, each drawn in whole
  pixels with hard edges beside the same placed between pixels with soft
  edges; a card faded by an alpha map; lenses of an 8-bit texture with
  translucent parts. Every scene logs its frame rate and the time to draw
  and to send a frame: the soft dial takes 10.0 ms to draw, the one of
  `dgx_draw_arc()` and thick lines 2.5 ms, and either frame about 13 ms to
  send.

Documentation:

- The README has a section on chips: the transports of each ESP32 chip, and
  those DGX has run on, the ESP32, ESP32-C3, ESP32-S3 and ESP32-P4. For the
  ESP32-S2, C2, C5, C6, C61 and H2, a program with every driver builds with
  ESP-IDF 5.5.4 and 6.1, and for the preview targets H21, H4 and S31 of
  ESP-IDF 6.1. Getting started points to it.
- The README links to projects built with DGX: a weather clock in a
  handwritten font, a CO2 meter and a clock on two OLEDs.

Tests:

- test_texture_quad: whole and half pixels, a quarter turn, perspective,
  soft edges over the screen and over paper, the key color, an 8-bit texture
  with opacities, the clip, and a display behind a bus. The loop that fills
  the inside of a quad gives the pixels the pixel-by-pixel way gives; a
  virtual screen and a display behind a bus show the same; the quad moved,
  drawn into strips and clipped keeps its pixels.
- test_gauge: the soft ring has as much ink as its band has area, within 3
  pixels of 1626; each pixel is written once by a redraw, and a value looks
  the same however the gauge came to it.
- test_texture_quad: an alpha map of 255 is none, of 0 draws nothing, and is
  multiplied with the opacities of an 8-bit texture; a virtual screen and a
  display behind a bus show the same with it.
- test_shape: the share of every pixel of every shape against the share
  counted by 32 x 32 points, the area of a ring, the shapes moved, drawn into
  strips and clipped, a display behind a bus against a virtual screen of the
  paper, gradients, opacity, a translucent line painted once at its joints, a
  monotone curve within its values, screens of 1 to 32 bits.

## 0.12.5 - 2026-11-24

Frames without tearing on the CO5300. Checked by host tests, builds for
ESP32, ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1, and on the Waveshare
ESP32-S3-Touch-AMOLED-1.32.

New:

- **`dgx_co5300_init_with()`** takes `dgx_co5300_options_t`. With
  `tear_free` and the TE line of the panel in `te`, every rectangle goes to
  the panel in the order of its scan, after the scan has passed it and
  before the next one comes to it, so no frame is seen torn.
  - The 466x466 glass scans from its bottom edge up, against the rows of the
    upright screen: they are sent from the last, with MY off.
  - A drawing call waits up to one scan, 16.7 ms. On that board a 340x340
    rectangle sent frame after frame keeps its 40 frames a second, and the
    whole screen goes at 20 instead of 21.
  - With the axes swapped the rows of the screen lie across the scan, and
    the screen is sent as without the line.
  - Three buffers of 8 KB of DMA memory. `dgx_co5300_init()` stays as it
    was.

Tests:

- test_co5300 runs everything again with `tear_free`: every window on pairs
  of columns and rows, the glass equal to the picture, the turns, and MY off
  where the axes are not swapped.

## 0.12.4 - 2026-11-24

A driver for the CO5300, the controller of AMOLED panels on QSPI, worked out
on the round 466x466 glass of the Waveshare ESP32-S3-Touch-AMOLED-1.32.
Checked by host tests, builds for ESP32, ESP32-S3 and ESP32-P4 under IDF
5.5.4 and 6.1, and on that board.

New:

- **The CO5300**: `dgx_co5300_init(bus, rst, color_bits, cbo, resolution)`
  on the bus of `dgx_qspi_init()`, enabled by `CONFIG_DGX_ENABLE_CO5300`.
  The controller draws a window right only from an even column and row to
  odd ones: a window one column wide or one row high draws nothing, and in
  one whose first and last columns are both odd the rows slip. So the screen
  keeps its picture in a 16-bit virtual screen, 434 KB for 466x466 (PSRAM on
  a board that has it), and sends what a drawing call has changed widened to
  whole pairs of columns and rows. Pixels can be read back.
  - A fill on pairs of columns and rows goes to the panel by its color while
    the same rows are filled in memory: on that board at 40 MHz a fill of the
    whole screen takes 22.3 ms, as long as the pixels take on the wire, and
    the whole picture sent from PSRAM takes 22.9 ms.
  - The panel turns the picture in all eight orientations. A turn sends
    nothing: the picture in memory is turned so that the glass keeps what it
    shows.
  - There is no backlight; `dgx_screen_brightness()` sets the brightness of
    the panel.
- **Four glasses**: `DGX_CO5300_466X466`, tried on the Waveshare
  ESP32-S3-Touch-AMOLED-1.32; `DGX_CO5300_480X480`, `DGX_CO5300_368X448`
  and `DGX_CO5300_280X456`, with the offsets and the upright orientation of
  the code Waveshare and Arduino_GFX have for their boards, not yet tried on
  a module.

Tests:

- test_co5300 runs the driver against a model of the controller: every
  window goes from an even column and row to odd ones whatever is drawn, the
  glass shows what the picture in memory has, and a turn leaves the glass as
  it was, on all four glasses.

## 0.12.3 - 2026-11-22

The colors by the names of CSS, all of them, with the values of CSS, and a
picture at an integer scale. Checked by host tests and builds for ESP32,
ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1; the scaled picture was not
timed on a board.

Changes a program may see:

- **Eight names of colors take the values of CSS**, which they had from
  TFT_eSPI before: `DGX_GREEN` 0,255,0 is 0,128,0, and the bright green is
  `DGX_LIME`; `DGX_DARKGREEN` 0,128,0 is 0,100,0; `DGX_DARKCYAN` 0,128,128
  is 0,139,139; `DGX_DARKGREY` 128,128,128 is 169,169,169; `DGX_ORANGE`
  255,180,0 is 255,165,0; `DGX_GREENYELLOW` 180,255,0 is 173,255,47;
  `DGX_BROWN` 150,75,0 is 165,42,42; `DGX_VIOLET` 180,46,226 is
  238,130,238. A program that wants the colors of before writes `DGX_LIME`
  for the green, or the numbers.

New:

- **A picture at an integer scale.** `dgx_image_blit_t` has `scale`: every
  pixel of the picture a square of scale x scale, 0 and 1 the same, up to
  255, on every screen, depth and turn, the square of the origin at (x, y)
  as the glyphs of a font stand at a scale, the clips cutting the squares.
  A picture in one color goes as rectangles as high as a row of the picture
  is; with `DGX_IMAGE_OPAQUE` on a display behind a bus it goes in one
  window over the scaled box, a row put into the buffer of the bus once and
  sent as often as it is high, every pixel once. At scale 1 the code is that
  of before.
- **Every name of the colors of CSS** in `dgx_colors.h`, 124 more, as
  `DGX_<NAME>(rgb_func)` with the values of CSS Color Module Level 4: the
  dark blues and grays of an interface, `DGX_MIDNIGHTBLUE`,
  `DGX_CORNFLOWERBLUE`, `DGX_DIMGRAY`, `DGX_GAINSBORO` and the rest, the0/
  grays spelled both ways as CSS spells them. `DGX_COPPER` stays, DGX's own.

Tests:

- test_image, test_image_screens and test_once: their models of a picture
  at a scale, half their rounds at scales 1 to 5, on every screen they had;
  a display behind a bus gets a window a run of a band, or one window for an
  opaque picture with every pixel once; the scale of 255 cut by the screen.
- test_colors: every one of the 148 names of CSS, written out in the test,
  against its `DGX_<NAME>`, through the packing macros and the inline
  wrappers.

Examples:

- screen_demo and dsi_demo draw their bright green with `DGX_LIME`, so they
  look as they did.

Documentation:

- docs/api-en.md, "Colors": the names are those of CSS; `dgx_image_blit()`
  at a scale.

## 0.12.2 - 2026-11-22

The scale of the frame by a rule, so that a program writes one line for
every board. Checked by the host tests of the fonts, through CMake too, and
by builds for ESP32, ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1; the
code that draws is that of 0.12.1.

New:

- **The scale of the frame by a rule.** `dgx_fonts_scale(FIT 320 200)`
  is the largest whole scale at which a frame of 320x200 points fits the
  display of `dgx_fonts_board()`, and `dgx_fonts_scale(MM 0.3)` the whole
  one at which a point is about 0.3 mm on it, halves up. Either is at least
  1, and 1 with no display declared, or for `MM` with no millimetres. The
  build works the rule out when it makes the fonts and tells what it took;
  the program gets the number as `DGX_FONTS_SCALE`, as before. A needs file
  takes `scale fit 320 200` and `scale mm 0.3`, and `dgx_fonts.py build`
  takes `--scale fit 320 200`. A number is taken as before.

Fixed:

- A board declared with `MM 0 0`, as a description of a board gives when it
  does not know the size, stops the build saying so, where it said only
  what a board line looks like.

Tests:

- test_fonts: the rules on five displays, with no display and with no
  millimetres, the same rule twice taken and two different scales refused,
  `--scale` over the needs file, `MM 0 0`; through CMake too.

Documentation:

- docs/fonts-en.md and docs/fonts-ru.md, "Size and board": the two rules.

## 0.12.1 - 2026-11-22

A font as a file of bytes, which a program reads while it runs, and the
glyphs of a font by offsets, so that the tables of such a file are read
where they lie. Checked by host tests and builds for ESP32, ESP32-S3 and
ESP32-P4 under IDF 5.5.4 and 6.1, and timed on the ILI9341 of a CYD with
the lines of the table "What it costs in time" of docs/fonts-en.md: on
virtual screens they take the time of 0.12.0, to 0.6%, and a font read of
its file in flash the time of its C, to 1%. On the display the lines differ
from 0.12.0 by up to 10%, and the same code of 0.12.1 moved by 1 KB in
flash takes one of them from 4.5 to 8.6 ms: there the place of the code in
the flash cache rules, not the change.

Changes a program may see:

- **A glyph gives its data as an offset, a range the number of its first
  glyph.** `dgx_glyph_t` is `{offset, width, height, x_advance, x_offset,
  y_offset, count}`, 16 bytes on every target instead of 20 on an ESP32 and
  32 on a 64-bit computer; `dgx_glyph_array_t` is `{first, number, glyph}`.
  `dgx_font_t` gives the table of its glyphs, `glyphs`, and where their
  offsets count from, `data`; `dgx_hw_font_t` gives the symbols of a
  handwritten font, `symbols`, one for each glyph.
  `dgx_font_glyph_data()`, `dgx_hw_glyph_symbol()` and
  `dgx_hw_glyph_elements()` give what a glyph held pointers to. The tables
  of a font were never a documented format; the calls, the measures of a
  font and those of a glyph, `width` to `y_offset`, are as they were. A
  font of C made before 0.12.1, by font2c or by hand, has pointers in its
  tables and does not build: `dgx_fonts.py upgrade font.c` rewrites it in
  place, with its header, the pictures in its comments as they were, and
  font2c makes the form of now. What 0.12.0 said, that a font made before
  builds as it did, holds no longer. A need of a program's font (`FILE`)
  of the form of before is refused by the build, which names that command.
  Every font of DGX draws pixel for pixel as in 0.12.0, every way, on
  virtual screens of 8 and 16 bits.

New:

- **A font as a file of bytes, `.dgxf`.** `dgx_font_file_memory()` and
  `dgx_font_file_load()` of `dgx_font_file.h` give a font of the bytes of
  a file, from a file system, from the network, embedded in a program, and
  every call of `dgx_font.h` and `dgx_hw_font.h` draws with it. With the
  bytes at an address divisible by 4 the tables are read in place, and the
  memory holds only the `dgx_font_t`: 40 bytes on an ESP32, 72 for a
  handwritten font; at another address the tables are copied. Every offset
  and length is held to the bounds of the file before a font is given: a
  spoiled or cut file is refused with `ESP_ERR_INVALID_ARG` and what is
  wrong in the log, a file of a later format with
  `ESP_ERR_INVALID_VERSION`. A program that does not call it does not
  carry it.
- `dgx_fonts_files()` in CMake, a `files` line in a needs file, or
  `dgx_fonts.py build --files`: every font of the program also as a file
  beside `dgx_fonts.c`, those made for its needs and lists, every font of
  DGX and its fonts of C, with `dgx_fonts-files.txt`, a line `<name in C>
  <file>` for every name a font is taken by.
- `font2c -bin <dir>` writes a font also as a file, of the same numbers and
  bytes as its C, and a text about the font: its name, family, size, and
  the copyright and license its face tells, a long text cut at 300
  characters as in `fonts-used.txt`, the URL of the license whole.
  `font2c/font2bin.c` writes the file of a font of C already made. Both
  write through `font2c/dgxf_write.h`, which tells the format.
- `dgx_fonts.py upgrade` rewrites a font of C of the form before 0.12.1; a
  font of dots written by hand, an array of dots and a table for each
  glyph, gets them merged into one. The font editor reads the three forms
  and writes the tables of now.
- host/stubs/esp_err.h gives `ESP_ERR_INVALID_SIZE` and
  `ESP_ERR_INVALID_VERSION`, of the values ESP-IDF has.

Tests:

- test_font_file: every font of DGX written as a file and read at an
  address divisible by 4, at an even one and at an odd one has the same
  glyphs as its C and draws pixel for pixel the same, every way. Small
  files of every model cut at every length are refused, and spoiled byte
  by byte, four ways a byte, are refused or draw, measure and morph
  without a fault under AddressSanitizer and UndefinedBehaviorSanitizer.
- test_fonts: `font2c -bin` of fonts of 1, 2 and 4 bits and of a
  handwritten one gives the file `font2bin.c` gives of their C compiled,
  but for the text about the font; a build with `files` writes every font
  and the index, and without it takes them away; a font of a program of
  the form before 0.12.1 is refused, upgraded, and then taken with the same
  glyphs.

Documentation:

- docs/fonts-en.md and docs/fonts-ru.md: "Fonts as files of bytes" and
  "Fonts of C made before 0.12.1"; docs/api-en.md: the new calls;
  font2c/README.md: `-bin`, `font2bin.c` and `upgrade`; docs/hw-font-ru.md:
  where a symbol and its elements lie.
- README: fonts as files of bytes, in a paragraph; "Text in your own font"
  gives the font as `&YourFontRegular16`, where it still called it as a
  function, deprecated since 0.12.0.

## 0.12.0 - 2026-11-21

On the way to DGX 1.0: every name that 1.0 takes away still builds and does
what it did, and the compiler warns at every place a program uses it,
naming what to use instead; fonts are constants; the monochrome displays
take their arguments in the order of the others. The fonts as constants
were timed on the ILI9341 of a CYD; the rest is host tests and builds for
ESP32, ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1.

Changes a program may see:

- **A font is a constant.** Its header declares `extern const dgx_font_t
  Name;`, and a program gives `&Name` where a font is asked for, so a style
  that holds a font can be a constant in flash too. The call of before,
  `Name()`, builds until 1.0 with a warning and gives the font without
  `const`, as the function did. Every call takes `const dgx_font_t *`, and
  `dgx_font_context_t`, `dgx_hw_context_t` and the morph calls keep it so: a
  program that copies `ctx.font` into a `dgx_font_t *` gets an error under
  ESP-IDF, which treats a lost `const` as one. A table of the functions of
  fonts, as docs/fonts-en.md showed for `DGX_FONT_NEEDS(X)`, no longer
  builds; a table of `const dgx_font_t *` with `&dgx_font_<need>` takes its
  place. DGX writes into no font. A font made by font2c before 0.12 still
  builds and works through its function; made again it is a constant. On
  the ILI9341 of a CYD the line of the table "What it costs in time" of
  docs/fonts-en.md takes the same time, to 0.1%, with the font as a
  constant in flash as with its `dgx_font_t` in RAM, as 0.11 had it, in
  one build, in every way it is drawn.
- **The members of a glyph are `x_advance`, `x_offset` and `y_offset`**, in
  `dgx_glyph_t`. A font made before gives its glyphs by place and builds as
  it did; a program that reads `glyph->xAdvance` itself does not build. The
  old names cannot stay beside the new ones there: a font of before would
  then need braces it does not have.
- **The constructors of the SSD1306, SH1106, SSD1309, SSD1322 and SSD1680
  take the reset line before the resolution**, as the color displays do:
  `dgx_ssd1306_init(bus, rst, resolution, ext_vcc)`,
  `dgx_sh1106_init(bus, rst, resolution)`, the same for the SSD1309 and
  the SSD1322, and `dgx_ssd1680_init(bus, rst, busy, resolution)`.
  `ext_vcc` is a `bool`. The values of their resolutions begin at 256, a
  number no chip has a pin of, so a call in the order of before, which C
  compiles under ESP-IDF without a word, is refused with a line in the log
  that names the new order, not taken for a pin; C++ does not compile it.
- **Eight calls that only wrote a refusal into the log return it**, an
  `esp_err_t`, as `dgx_image_blit()` does: `dgx_vscreen_to_screen()`,
  `dgx_vscreen_region_to_screen()`, `dgx_vscreen8_to_screen16()`,
  `dgx_vscreen8_region_to_screen16()`, `dgx_vscreen_array_set()`,
  `dgx_draw_texture_quad()`, `dgx_draw_texture_rect()` and
  `dgx_morph_glow_present()`. A call builds as it did; a pointer to one of
  them of a type that returns `void` does not.
- `dgx_ssd1322_display_mode()` takes a `dgx_ssd1322_mode_t`,
  `DGX_SSD1322_MODE_NORMAL` to `DGX_SSD1322_MODE_INVERSE`, of the values 0
  to 3 it took; C++ wants the names, C takes the numbers still.

New:

- `dgx_font_glyph(font, code_point, &advance)`, the font first as in the
  other calls; `dgx_font_find_glyph()` is deprecated.
- `dgx_gauge_init_with()`, whose color function takes `user_data`;
  `dgx_gauge_init()` is deprecated.
- `dgx_glyph_t` and `dgx_glyph_array_t`, and the measures of a font named as
  the rest of DGX is: `y_advance`, `y_offset_lowest`, `x_widest`,
  `x_width_average`, `y_bottom_max`, `x_offset_lowest`, `x_right_max`; the
  old names still read, with a warning, and a font made before gives them.
- `dgx_deprecated.h`: `DGX_DEPRECATED("use ...")`, the mark of every name
  that goes in 1.0.
- font2c writes a font as a constant and its header with the call of before
  beside it; `dgx_fonts.py` declares the needs as constants, and another name
  of a font made once as a macro of its name. The font editor reads both
  forms and writes a font back in the form it read, so that it agrees with
  its header.

Deprecated, until DGX 1.0, every one with a warning at its use; the whole
list is "Deprecated names" in docs/api-en.md:

- the names that were deprecated before and only said so in a comment: the
  figures `dgx_solid_*` and `dgx_draw_*_solid`, `dgx_draw_line_thick()`,
  `dgx_screen_progress_up/down()`, the calls named after a driver,
  `dgx_panel_orientation()` and `dgx_panel_backlight()` among them, the text
  and handwriting calls without a context with their callback types,
  `decodeUTF8next()`, `dgx_morph_text_length()`,
  `dgx_font_make_morph_struct()`, `dgx_matrix_init()`, the resolutions
  without `DGX_`, `drivers/vscreen.h`;
- `scr->wait_buffer(scr)` and `bus->dispose(bus)`: the members are `wait`
  and `dispose_bus` now, called by `dgx_screen_wait()` and
  `dgx_bus_dispose()`;
- the resolution types without `dgx_`, which a comment called kept;
- `DGX_LUT_TRANSPARENT`, `DGX_LUT_EXACT`, `DGX_LUT_SMOOTH`,
  `DGX_LUT_SCALE(n)` and the calls of 0.6, `dgx_vscreen_to_screen()` with
  four arguments, `dgx_vscreen_region_to_screen()` with eight and
  `dgx_vscreen_to_vscreen()`;
- `glyph_t`, `glyph_array_t`, the camelCase measures of a font and
  `fromCP`, `toCP` of a morph of glyphs, `dgx_font_find_glyph()`, a font
  taken by a call, `dgx_gauge_init()`.

Fixed:

- `drivers/dgx_panel.h` included first in a host build did not build: it
  took `gpio_num_t` from what was included before it.

Tests:

- test/host/test_deprecated.c uses every deprecated name as a program of
  before does, and a font as font2c made it before; deprecated_check.py
  builds it as C and as C++ and wants a warning on every line of a
  deprecated name and nothing else.
- test_results checks what the eight calls return; test_gauge the
  `user_data` and the old init; the tests of the five monochrome drivers a
  call in the order of before refused; test_fonts the constants, another
  name of a font as a macro, and a font of before 0.12 as a `FILE`.
- DGX, its tests and its examples build without a deprecation warning.

Documentation:

- docs/api-en.md: "Deprecated names" lists them all and says they go in
  1.0; the calls that return `esp_err_t` tell what. docs/fonts-en.md and
  its Russian version: fonts as constants, the header of the needs, a table
  of fonts by name. The rest of the docs, the README and the examples with
  the names of now.

## 0.11.8 - 2026-11-21

Fixed:

- **`DGX_FONT_FILL` on a 16-bit display behind a bus puts the pixels a
  virtual screen gets** where the boxes of two letters of a soft font
  meet. The cell sent in one pass kept the greater of the two levels in
  such a pixel, and everywhere else the later letter's level replaces the
  earlier one, as its color over the paper does; the two differed there by
  a level or two. Now the cell takes the later level too. With
  `DGX_FONT_MONO` and `DGX_FONT_HARD` the greater level still counts, which
  is what the other ways give for a cut font. test_soft_text compares the
  bus with a virtual screen on a text whose boxes overlap.

Documentation:

- docs/rgb-display-en.md and docs/rgb-display-ru.md: a recipe for the bench
  of an RGB display, measured once at the first start, kept in NVS and its
  advice given to `dgx_rgb_init()` at the next ones.

## 0.11.7 - 2026-11-20

Fixed:

- **A needs file takes `bits`.** A line `bits 4` in a file read by
  `dgx_font_needs_file()` stopped the configure with "not a keyword of a
  need", though docs/fonts-en.md gives it as the form of `BITS 4` in a
  needs file and `dgx_fonts.py build` reads it on the host. It had been so
  since the bits came in, in 0.10.15. `BITS` in `dgx_font_need()` worked.
  test/fonts/test_fonts.py now builds a font of 4 bits from a needs file.

## 0.11.6 - 2026-11-20

The RGB displays were seen on a Sunton ESP32-8048S070 by a contributor with
the board and counted on a Guition JC4827W543 as well; the gauge was timed
on the NV3041A of that board; the rest is host tests and builds for the
ESP32-S3 and ESP32-P4 under IDF 5.5.4 and 6.1.

New:

- **Displays on parallel RGB** (`bus/dgx_rgb_esp32.h`,
  `drivers/rgb_panel.h`, `CONFIG_DGX_ENABLE_RGB`), on the chips that have
  the interface, the ESP32-S3 and the ESP32-P4. `dgx_rgb_init(pins,
  pclk_hz)` makes the bus with the 16 data lines and the syncs of the board
  and the pixel clock, which is the board's. An RGB glass takes no commands,
  so it is described rather than driven: a `dgx_rgb_panel_t` holds its size,
  timing and the pixel clock its sheet allows, and
  `dgx_rgb_panel_init(bus, &panel, rst, backlight, 16, cbo, frames)` makes
  the screen with one frame buffer or two, `DgxRgbOneFrame` or
  `DgxRgbTwoFrames`. `dgx_rgb_panel_jc8048b070n` is the 7-inch 800x480
  glass of the Sunton ESP32-8048S070. A frame buffer, 750 KB, lies in PSRAM
  and goes to the panel through two bounce buffers of 10 rows in internal
  memory (`CONFIG_DGX_RGB_BOUNCE_ROWS`), which the bus fills, the rows of
  each copy brought into the cache before it as esp_lcd does; the LCD
  peripheral exchanges the bytes of a pixel itself, so a virtual screen is
  copied into the frame buffer row by row. The screen turns in all eight
  orientations and a pixel can be read back. On that board the bus holds
  33 MHz, 59.5 frames a second, while the processor draws as fast as it
  can, where the maker runs 16, and the glass takes up to 38; at 33 MHz the
  copies take 12% of the core that made the display with the picture still
  and 29% while it draws, and with two frame buffers a moving picture does
  not tear. `dgx_rgb_counters()` tells what the copies cost and whether the
  bus keeps up.
- **A bench and advice for an RGB display**: `dgx_rgb_bench()` goes down
  from the top of the clocks the glass allows until the bus keeps up on the
  board at hand, with whatever else the program runs, and logs what it
  found; `dgx_rgb_advise()` gives that clock for `dgx_rgb_init()`, and
  `dgx_rgb_bench_text()` the rest in words: on which core to make the
  display, the other core's work in PSRAM, the settings of the build. The
  result is flat, to keep in NVS. On the Guition JC4827W543 it found
  38 MHz with the display on the core that draws, 19.4 with the display on
  the other core, 22.2 with the other core copying in PSRAM.
- **What a program on an RGB display sets**, in
  docs/rgb-display-en.md: the display is made on the core that draws; at
  33 MHz the other core keeps off PSRAM, and with drawing there the bus
  holds 20 MHz; a program that writes to the flash, to NVS or for an
  update, sets `CONFIG_SPIRAM_XIP_FROM_PSRAM` of IDF, or the picture jumps
  while it writes; and `CONFIG_LCD_RGB_RESTART_IN_VSYNC` is best left off:
  up to IDF 5.5.6, 6.0.3 and 6.1 one copy that came late left the picture
  with short stripes until the display was made again. DGX sets neither, as
  both are settings of the whole program; menuconfig shows a line under the
  RGB option of DGX while XIP is off or the restart is on, and the bus warns
  in the log about the restart with an IDF that has the fault.

Fixed:

- **The hard pen draws the same pixels in a screen moved by whole
  pixels.** A segment, a curve or a handwritten line drawn in a screen
  whose top or left edge cuts it, such as the screen of a strip of rows,
  came out a pixel off near that edge in places: the ends of a segment and
  the points of a curve were rounded as `lroundf` rounds, a half away from
  zero, and below zero that is not the same place moved. A half now goes
  up; where the places are 0 and more nothing changes. The soft pen may
  still differ there by an ink level of 1 or 2 of 255 at a few pixels of
  one curve in two hundred: its places are sums of floats.
- **A gauge writes each pixel of its ring once, and a value looks the same
  however the gauge came to it.** A step was a quadrilateral of one degree
  filled with both its edges, so neighbouring steps shared pixels: a ring
  cost about twice the writes to the bus, and a value stepped up to
  differed from the same value redrawn in a line of pixels as long as the
  ring is thick. A step is now the pixels whose centres lie in its degree
  and in the band of the ring. On the 4.3-inch NV3041A of a Guition
  JC4827W543 over QSPI at 40 MHz a whole ring of 270 steps takes 6.6 ms
  instead of 11.3 from 20 to 24 pixels out, 18.2 instead of 22.3 from 30
  to 40, and 43.9 instead of 42.7 from 70 to 90.
- **An odd pixel of a 12-bit screen no longer spoils the pixel before it**
  when its color has bits above the 16 it is read from: they went into the
  half byte the two pixels share.

Inside DGX:

- `fb_area`, the frame buffer core of the DSI and RGB buses, keeps 16-bit
  pixels the high byte first for a video interface that exchanges the bytes
  itself (`dgx_fb_area_high_first()`). `DGX_BUS_RGB` is the last of the bus
  types. `test_fb_area` writes, fills, reads and moves such pixels in every
  orientation, with red and blue exchanged and not.
- The two frame buffers of the RGB bus are kept by the cores of the DSI
  bus, `fb_flip` and `fb_tiles`, built for RGB without DSI as well.

Documentation:

- docs/rgb-display-en.md, with its Russian version: how the RGB bus sends
  the frame, what a program sets, the Sunton ESP32-8048S070 and how it was
  checked, three ways to send a frame tried by eye at 12 to 33 MHz, what
  the copy costs the processor by pixel clock, two frame buffers, the
  counters and how to read them, the bench and the advice, a copy by the
  GDMA tried and dropped, and the backlight driven by PWM. The RGB bus and
  glass in docs/panels-en.md, docs/api-en.md and the README.
- docs/api-en.md: the gauge gives each pixel of its ring to one step.
- docs/pen-en.md, with its Russian version: how the ends of the pieces are
  rounded, and why a half goes up.

Tests:

- `test_moved` is new: segments, curves and handwriting by the hard pen
  drawn in screens moved by whole pixels are the same pixels.
- `test_gauge`: rings thin and thick, a sweep either way and a whole
  circle; a redraw writes each pixel once, and every value is the same
  stepped up to, stepped down to and drawn at once.
- `test_pixels`: the bytes of two 12-bit pixels side by side, the second
  of a color wider than 16 bits.
- `test_rgb_advice` is new: the clock advised and the text of the bench,
  from a bench that held at once, one that held lower down with the display
  on the other core, one that never held, and the text cut short.

## 0.11.5 - 2026-11-18

A program on a 24-bit DSI display sees its virtual screens reach the
display faster, the same pixels. Everything here was seen on the Guition
JC4880P443C; the rest is host tests and builds for the ESP32-P4 under IDF
5.5.4 and 6.1.

New:

- **The ST7701S driver** (`drivers/st7701.h`, `CONFIG_DGX_ENABLE_ST7701`),
  for the 4.3-inch 480x800 panel of the Guition JC4880P443C on MIPI-DSI:
  `dgx_st7701_init(bus, rst, backlight, color_bits, cbo, frames)`, the same
  arguments as the JD9165 and JD9365 drivers. Its init commands are those
  the board's factory firmware sends. The pixel clock is 240/7 MHz, which
  IDF makes exactly, so the DSI host and the bridge have the same line;
  the frame is 16.4 ms, 61 a second. The driver has no calls of its own:
  `dgx_screen_orientation()`, `dgx_screen_backlight()` and
  `dgx_screen_display()` do it. Only the MIPI-DSI kind of the controller is
  driven, not one on an RGB bus. Seen right on that board at 16 and 24 bits:
  the frame on the edge of the glass, the colors, all eight orientations,
  and the backlight. At 16 bits the board measurement asks for two frame
  buffers at PSRAM 200 MHz (27 to 28 drops a frame) and not at 250 (10); at
  24 bits it asks for them at 250 too (50). With one buffer the moving bars
  tore every time and never flashed.

Faster:

- **A 24-bit virtual screen goes to a DSI display by the 2D DMA**, as a
  16-bit one did, under the same rule: at its own size, on a screen neither
  mirrored nor rotated, from the threshold of the board on. The DMA
  exchanges red and blue on the way; the bus sets the field of the chip for
  pixels of 3 bytes itself, as it sets the one for 2 bytes, since IDF 5.5
  sets the field for 2 bytes whatever the pixels and IDF 6.0.3 and later the
  one for 3. On the JC4880P443C a 480x200 part takes 2.6 ms, and the moving
  bars went from 75 pictures a second to 197. Checked there under IDF 5.5.4
  and 6.1 by reading the frame buffer back: 14 rectangles, from odd columns,
  of odd widths, a column one pixel wide, a single pixel, are right in every
  pixel and touch nothing around them, at 24 bits and, as before, at 16.

Documentation:

- The 4.3-inch board in docs/dsi-display-en.md and docs/dsi-usage-en.md,
  with their Russian versions: what is known of it, why 240/7 MHz, the board
  measurement at two PSRAM clocks and two depths; the byte exchange of
  24-bit pixels. docs/panels-en.md said a display is lit by
  `dgx_<driver>_backlight()`; it is `dgx_screen_backlight()`.

## 0.11.4 - 2026-11-16

Both were seen on the ILI9341 of a CYD; the rest is host tests, and builds
for ESP32, ESP32-S3 and ESP32-P4 with every driver.

New:

- **An opaque picture, every pixel once.** `DGX_IMAGE_OPAQUE` in the flags
  of `dgx_image_blit()`: a pixel 0 is not transparent and puts `bg`, a new
  member at the end of `dgx_image_blit_t`. The box of the picture is
  written whole and once: on a display behind a bus by one window, its rows
  put through the buffer of the bus; on another screen by runs of the two
  colors; by values or a map on an 8-bit virtual screen, 0 takes `bg` too.
  An icon drawn again in its place does not blink.
- **A text in a field.** `field` and `align` at the end of
  `dgx_font_context_t`: the text is set in a field of that width at its
  start, middle or end (`DGX_FONT_ALIGN_LEFT`, `_CENTER`, `_RIGHT`), the
  whole field, as high as the cell of `DGX_FONT_FILL`, takes `bg` where no
  letter is, and a text longer than the field is cut at its ends. A line of
  a table, a clock or a counter is one call, and the program keeps nothing
  of what it drew: a shorter text leaves nothing of a longer one. On a
  display of 16 bits a pixel behind a bus every pixel of the field is
  written once, as the cell of `DGX_FONT_FILL` is; the whole width of the
  field goes over the bus every time. `dgx_font_draw()` returns the width of
  the field.
- Both are checked by host tests against the same picture drawn by the box
  or the field filled first, in every orientation, on a model of a 16-bit
  panel behind a bus that counts the writes of every pixel, and seen on the
  ILI9341 of a CYD at 40 MHz: a number of 1 to 5 digits in a field 150
  pixels wide at scale 2 takes 1.87 ms, against 1.90 ms for the box filled
  and the text drawn after; an opaque icon of 40x40 takes 1.31 ms, against
  1.69 ms for the box filled and the icon drawn after.

## 0.11.3 - 2026-11-16

The clip was seen on the ILI9341 of a CYD; the rest is host tests, and
builds for ESP32, ESP32-S3 and ESP32-P4 with every driver.

New:

- **A clip on every screen.** `dgx_screen_clip(scr, x, y, w, h)` lets
  drawing change only the pixels inside a rectangle, `dgx_screen_unclip()`
  gives back the whole screen, and `dgx_screen_clip_get()` tells what the
  clip is, so that it can be put back. Every call that changes pixels keeps
  to it: figures, lines and curves, text and handwriting, pictures,
  transfers onto the screen, morphs, the gauge. A figure, a picture or a
  transfer that lies all outside the clip returns at once, and of a text
  only the letters that reach into it are drawn. `dgx_scroll()` moves only
  what lies inside it, and the area marked as changed is cut by it too. A
  turn of the screen and a new size by `dgx_vscreen_array_set()` give back
  the whole screen. It is meant for a UI module: a widget draws inside its
  own rectangle, and a part of the screen is drawn again under a clip.
  Checked by host tests on virtual screens of every depth, on a screen of
  pages and on a model of a 16-bit panel behind a bus, and seen on the
  ILI9341 of a CYD: fills, circles, lines, thick lines, a triangle, text
  turned and scaled, handwriting, a picture from memory made larger, a
  clip moved from frame to frame and an empty one, all drawn straight on
  the panel, changed nothing outside the clip. On the CYD
  graphicstest takes the same time as before, within 1% on every line;
  RAM is the same, the code is 464 bytes larger, and a screen takes 8
  bytes more of the heap.

Changes a program may see:

- `dgx_screen_t` has four more fields, the clip. A screen made of zeros, by
  `calloc()` or by an initializer, has no clip, so a screen a program makes
  itself works as before; one taken from `malloc()` and filled field by
  field has to have them set to zero.

Documentation:

- README, Getting started: a new project made of an example with
  `compote project create-from-example -p my_project jef-sure/dgx:hw_morph_demo`.

## 0.11.2 - 2026-11-15

What was seen on a display is said at each entry: an SSD1306 of 72x40 on
an ESP32-C3 board and an ST7565R of 128x64 on an ESP32. The rest is host
tests, and builds for ESP32, ESP32-S3 and ESP32-P4 with every driver.

New:

- `dgx_screen_orientation()` turns an ST7565R, the one display that could
  not be turned: in the memory of the screen, as the other page controllers
  are. Checked in all eight ways against a model of the controller, and
  seen in all eight on a 128x64 module.
- `dgx_st7565r_contrast(scr, resistor_ratio, volume)` sets the voltage of
  the glass of an ST7565R, 0..7 and 0..63: the two values the sample code
  of a module sends as `0x20 + ratio` and after `0x81`. The driver had its
  own two and no way to change them, and modules differ: with too low a
  voltage the pixels that are on hardly differ from the rest, with too high
  a voltage the pixels that are off show as well.

Fixed:

- **An ST7565R starts with a volume of 12, not 24.** On the 128x64 module
  the driver was seen on, 24 lit the background: the picture is clean from
  8 to 14, the background begins to light up at 16, and past 40 nothing is
  left of the picture. 24 is the value of an EA DOGM128; a module that
  wants it calls `dgx_st7565r_contrast(scr, 7, 24)`.
- **The SSD1306 glass of 72x40 was dim, and its contrast did nothing.** The
  0.42" module has nothing at the IREF pin of its controller; the driver now
  turns on the current reference inside the controller, `0xAD 0x30`, as
  u8g2 does for this glass. Seen on the module of an ESP32-C3 board: with
  the reference from the pin the picture is dim at every contrast, with the
  one inside it is bright.
- **`dgx_screen_brightness(scr, 0)` turned the picture of an SSD1306 off**,
  where the reference says 0 is dim: a contrast of 0 lights nothing on that
  glass. On SSD1306, SSD1309 and SH1106 the level is now the contrast
  doubled every 32 levels, 1 at level 0, 16 at 128 and 255 at the top,
  because the eye tells ratios of light apart: on the 72x40 glass every
  contrast from 24 up looked the same, and 1 clearly dimmer. With the new
  scale that glass is full at levels 255 and 160, dimmer at 96, and dim but
  lit at 32 and 0, which look alike.
  `dgx_ssd1306_contrast()` and its like send the contrast as it is given.
  The SSD1309 and the SH1106 have not been seen with it.
- Turning the picture off and on by `dgx_screen_display()` has been seen on
  an SSD1306: it goes dark and comes back with what was drawn meanwhile.

Documentation:

- The calls and constants that got another name or form are called
  deprecated: [Deprecated names](docs/api-en.md#deprecated-names) in the API
  reference, in place of "Earlier names", and `@deprecated` with what to
  use instead in the headers. They compile and work as they did; they are
  taken away only with a minor version.
- The API reference named `dgx_screen_batch_begin()` and
  `dgx_screen_batch_end()` as their own earlier names: those are
  `dgx_screen_progress_up()` and `dgx_screen_progress_down()`.

Tests:

- `test_st7565r` is new: the driver against a model of the controller.

## 0.11.1 - 2026-11-15

Every name that changed keeps its earlier form, listed in
[Deprecated names](docs/api-en.md#deprecated-names). What ran on a board is
said at each entry: the two MIPI-DSI boards, the 7-inch JC1060P470 and the
10.1-inch JC8012P4A1C, checked themselves by reading their frame buffers
back. The rest is host tests, and builds for ESP32, ESP32-S3 and ESP32-P4
with every driver.

New:

- The same calls control every display, in `dgx_screen.h`:
  `dgx_screen_orientation(scr, dir_x, dir_y, swap_xy)`,
  `dgx_screen_backlight(scr, on)`, `dgx_screen_display(scr, on)` and
  `dgx_screen_brightness(scr, 0..255)`. A driver answers through a table of
  its own, `dgx_screen_control_t`, and a call the display has no use for
  returns `ESP_ERR_NOT_SUPPORTED`; a virtual screen returns it for all four.
  The calls named after a driver stay.
  - Turning the picture off and on is new for the panels made from a
    `dgx_panel_t` (ILI9341, ST7789, ST7735, NV3041A, ST77916 and a panel of
    a program; the GC9A01 had it), for SSD1306, SSD1309, SH1106, SSD1322,
    SSD1351, ST7565R and ST7920 (the bit G of its extended function set),
    and for JD9165 and JD9365 on MIPI-DSI, where DISPOFF goes to the
    controller beside the running video. A window on the computer goes
    dark. Seen on both DSI boards, the 7-inch JC1060P470 and the 10.1-inch
    JC8012P4A1C: the glass goes dark with the backlight on, and the picture
    is back at DISPON with what was drawn meanwhile. Seen on an ST7920 of
    128x64: the picture goes, and the backlight, wired straight to power
    on that module, stays. Seen on the ILI9341 of a CYD and on an ST7735
    of 80x160, both on SPI, with the backlight switched by the same calls,
    and on a round ST77916 on QSPI. The OLEDs, the ST7565R and the other
    panels have not run it.
  - The brightness is the contrast of SSD1306, SSD1309, SH1106 and SSD1322
    and the master current of SSD1351. A display lit from behind has none:
    its backlight line is only switched.
  - Not there: turning an ST7565R.
  - A program with an ILI9341 and an SSD1306 grows by about 0.6 KB of flash
    and no RAM: a driver's table links its control functions whether they
    are called or not.
- `dgx_screen_wait(scr)` waits until the display has taken what was sent,
  and `dgx_bus_dispose(&bus)` gives up a bus and clears the pointer, in
  place of `scr->wait_buffer(scr)` and `bus->dispose(bus)`.
  `dgx_screen_batch_begin()` and `dgx_screen_batch_end()` are the names of
  `dgx_screen_progress_up()` and `dgx_screen_progress_down()`.
- `dgx_screen_rgb(scr, r, g, b)` packs a color as the depth of the screen
  takes it, at run time: for code that does not know the depth. Below 12
  bits it gives the brightness of the color.
- Drawing:
  - `dgx_draw_polyline(scr, points, count, width, color)` draws a line
    through a list of points by the pen of the curves, with round joints
    and, with a soft pen, joints no darker than the line: a graph, an
    outline. A hard pen of an even width has one axis all along the line,
    half a pixel to the right of the points and below them, so its
    segments meet without a step; a segment alone keeps its axis to the
    right of its own way. Seen on a CYD with pens of 2 and of 4.
  - `dgx_draw_triangle()` is the outline of a triangle, `dgx_fill_ellipse()`
    a filled ellipse, the whole turn of a sector.
  - A filled triangle takes every row from the leftmost to the rightmost
    pixel the lines of its sides have there, by the arithmetic of
    `dgx_draw_line()`, so its outline is its border pixel for pixel. Before,
    a row ended where the side crossed it, and the line of a side that runs
    nearly level reached past the triangle. Seen on a CYD: a white outline
    lies on the edge of a blue triangle. A triangle may differ from the
    one of 0.11.0 by a pixel along its sides. The sides are walked now, not
    divided: on the 7-inch DSI board 300 triangles over the screen take
    559 ms against 538 ms, 300 small ones 10.7 ms against 9.6 ms. On a
    CYD the filled triangles of `examples/graphicstest` take 166.3 ms
    against 164.6 ms on the display and 36.0 ms against 35.2 ms in
    memory, both builds with the code of the display in IRAM, so that
    its place in the flash cache does not count.
  - Filled figures have one scheme of names: `dgx_fill_circle()`,
    `dgx_fill_sector()`, `dgx_fill_triangle()` and `dgx_fill_polygon4()`,
    beside `dgx_fill_rectangle()`. `dgx_draw_thick_line()` is named as
    `dgx_draw_thick_segment()` is.
- Handwritten text is drawn from a context, as bitmap text is:
  `dgx_hw_context_t` holds the screen, the font, the size along each axis,
  the pen, the ink, joined writing and the pace. `dgx_hw_draw(ctx, x, y,
  text)`, `dgx_hw_writing_begin_with()` and `dgx_hw_morph_draw_with()` take
  it; a `scale_y` of its own replaces the `_xy` twins. `dgx_hw_bounds()` and
  `dgx_hw_morph_bounds()` give the pixels a text and a morph paint, the pen
  counted, where `dgx_hw_text_box()` gives cells. The box holds every pixel;
  a side is exact as a rule, often a pixel larger, rarely more.
- Pictures:
  - `dgx_image_blit()` draws a picture in one color, of 1 bit or the
    silhouette of any other, on any screen, a display of any depth too, in
    a color of that screen. `color` of `dgx_image_blit_t` is `uint32_t`
    for that. The call is built without `CONFIG_DGX_ENABLE_VSCREEN` as
    well.
  - A virtual screen of `dgx_vscreen_from_array()` may lie over read-only
    memory, a `const` array in flash, when it is only read: a picture in
    the pixels of the display is shown with no copy in RAM. The processor
    reads it and it goes through the buffer of the bus, on MIPI-DSI
    through the two bands of the bus. The code was already safe for it;
    the contract in the header said RAM. On both DSI boards every kind of
    transfer from flash gave the pixels of the same transfer from PSRAM.
    What it costs is reading the flash chip: 256x160 of 16 bits shown
    again, from the cache, 1.5 ms against 0.6 ms from PSRAM on the 7-inch
    board; 640x400, more than the cache holds, 65.9 ms against 3.3 ms
    there and 35.2 ms against 3.9 ms on the 10.1-inch one. Through a
    table or made larger it takes the same time as from PSRAM. Behind SPI
    and QSPI the wire takes most of the time: 144x96 on a CYD at 40 MHz
    6.3 ms from flash against 5.7 ms from RAM, on a round ST77916 on QSPI
    at 40 MHz 1.50 ms against 1.44 ms; 48x32 on an ST7735 at 10 MHz
    2.7 ms against 2.5 ms.
  - The virtual screens are in `dgx_vscreen.h`; `drivers/vscreen.h`
    includes it.
- `dgx_utf8_next()` and `dgx_utf8_length()` walk and count a UTF-8 string,
  in `dgx_font.h`.
- `dgx_morph_progress()` and `dgx_morph_ease()` are inline, in the new
  `dgx_ease.h`: the handwriting morphs get them without
  `CONFIG_DGX_ENABLE_MORPH`.
- Names: `dgx_font_morph_create()` and `dgx_font_morph_destroy()`,
  `dgx_matrix_create()`, and `DGX_` in front of the panels of the
  constructors, `DGX_SSD1306_128X64`, `DGX_ST7789_240X240` and the like,
  with types `dgx_ssd1306_resolution_t` and the like.

Changes a program may see:

- `RC_CHECK` and `ARCH_ESP32_TAG` are gone from `dgx_arch_esp32.h`, and
  `bit_reverse()` of `dgx_bits.h` is `dgx_bit_reverse()`: names without a
  prefix that every program including DGX got. DGX itself used the first
  two in one place and the third nowhere.
- `dgx_font_morph_create` and `dgx_font_morph_destroy` are functions of
  DGX now, so a font need cannot be named `morph_create` or
  `morph_destroy`.

Fixed:

- **On an ESP32 the time of pixels, lines and other small shapes no longer
  hangs on where the linker puts the code of the library.** The flash cache
  of the chip has two ways, and three lines of code a multiple of 16 KB
  apart that a loop runs in turn are read from flash again at every turn.
  The functions of one pixel lay in three such places:
  `examples/graphicstest` on a CYD took 3.19 s with 0.11.0 against the
  2.88 s published, and 5.56 s once 2.8 KB of code had been added
  elsewhere in the library, its pixels 2.48 s instead of 0.65 s, with
  nothing changed in what a pixel runs. The functions a display behind a
  bus runs for every window and every short transfer, and lines,
  rectangles, rounded rectangles, circles and triangles, now lie in flash
  in one piece shorter than 16 KB, which has one line in a set of the
  cache at most; on the Xtensa chips the constants of a function are kept
  in the function. The test takes 2.90 s built as before, against 2.89 s
  with that code in IRAM; RAM and the size of the program are the same.
  On an ESP32-S3 with an ST77916 on QSPI and on the JC1060P470 the test
  takes the same time with the piece as without it. Text, thick lines,
  ellipses and curves lie outside the piece. How the lines were found, by
  a profiler in the very build that lost, is in
  [Where the code lies in flash](docs/benchmarks-en.md#where-the-code-lies-in-flash).
- The linker fragment of `CONFIG_DGX_HW_FONT_IN_IRAM` names the UTF-8
  decoder by its new name, so it stays in IRAM.
- The window on the computer counted a picture kept as a constant of the
  program as sent by DMA from where it lies. On a board it lies in flash
  and is copied through the buffer of the bus: the window counts it so
  now.

Documentation:

- API reference: [Controlling a display](docs/api-en.md#controlling-a-display)
  with what each display does for the four calls,
  [A picture from flash](docs/api-en.md#a-picture-from-flash),
  [Deprecated names](docs/api-en.md#deprecated-names); the context calls of text
  and of handwriting come first, the positional ones after them as the
  earlier form.
- README: the recipes "A graph" and "An icon or a logo straight on the
  display"; the recipes and the examples use the context calls and the new
  names. The examples were run after that, each for 30 s or more with no
  crash and no error in the log: 18 on a CYD, 6 on the 7-inch DSI board
  and 3 on the 10.1-inch one; what they show was compared with the earlier
  calls on the computer, pixel for pixel. `examples/screen_demo` has the
  pins of another wiring than the CYD and shows nothing there.
- [How calls are named and shaped](docs/development-en.md#how-calls-are-named-and-shaped):
  the rules a new call follows, and which headers are for a program and
  which for a driver.
- The handwriting guides, English and Russian, are written with the
  context.

Tests:

- `test_fill_names`, `test_polyline`, `test_image_screens`,
  `test_const_picture` and `test_hw_context` are new. The calls that
  control a display are checked against the controller models of SSD1306,
  SSD1309, SH1106 and SSD1322 and in the window on the computer.

## 0.11.0 - 2026-11-14

Changes a program may see:

- Every display with a backlight takes its line after the reset line, as
  `dgx_ili9341_init()`, `dgx_nv3041a_init()` and `dgx_st77916_init()` did
  already: `dgx_st7735_init()`, `dgx_st7789_init()`, `dgx_gc9a01_init()`,
  `dgx_st7565r_init()`, `dgx_st7920_init()`, `dgx_jd9165_init()` and
  `dgx_jd9365_init()`. A call made for 0.10 no longer compiles;
  `GPIO_NUM_NC` after the reset line keeps what it did. With the line given
  the driver turns the backlight on once the display is set up, a DSI
  display once its frame buffer, black, is on the glass, and the new
  `dgx_st7735_backlight()`, `dgx_st7789_backlight()`,
  `dgx_gc9a01_backlight()`, `dgx_st7565r_backlight()`,
  `dgx_st7920_backlight()`, `dgx_jd9165_backlight()` and
  `dgx_jd9365_backlight()` turn it off and on. The examples for the DSI
  boards give their GPIO 23 so instead of setting it themselves. Seen on
  the 0.96" ST7735 module, turned off and on, and on the two DSI boards.
  The OLEDs and the e-paper have no backlight.
- `dgx_st7735_init()` takes the panel as its last argument, as
  `dgx_st7789_init()` does: `ST7735_RESOLUTION_128x160` is what it made
  before, `ST7735_RESOLUTION_160x128` the same in landscape.
  `dgx_st7735_init(bus, rst, color_bits, cbo)` becomes
  `dgx_st7735_init(bus, rst, GPIO_NUM_NC, color_bits, cbo,
  ST7735_RESOLUTION_128x160)`.
- `CONFIG_DGX_DSI_LOCK_INTERRUPT_CODE` is on by default only in a build for
  an ESP32-P4 of revision 3 and later, where "Illegal instruction" was seen;
  in a build for revisions below 3 (`CONFIG_ESP32P4_SELECTS_REV_LESS_V3`) it
  is off. The cache it takes is not free: on the 7-inch JC1060P470 of
  revision 1.3 the text of the PDQ test went 5% slower with it, 5 648 and
  5 293 us in two rounds against 5 379 and 5 087, the other tests the same.
  A program for such a chip that wants it turns it on; an sdkconfig made
  with an earlier DGX keeps the value it has.
- Reading a display back through its window is gone: `read_area` of
  `dgx_screen_t`, `read_data` of `dgx_bus_protocols_t`, `rcmd_send` of
  `dgx_screen_with_bus_t` and `ramrd` of `dgx_panel_t`, and the read
  command of `dgx_screen_with_bus_init_area()`, which takes one argument
  less. Nothing in DGX called them. A panel behind a bus is sent the
  window with the command that writes memory, never the one that reads it,
  so what came back was not the picture; a DSI display gave the pixels of
  the window from its frame buffer, and no longer does.
  A panel of a program's own drops its `.ramrd` line, a driver of its own
  the read command in `dgx_screen_with_bus_init_area()`. Pixels are read as
  before by `dgx_get_pixel()`, and a virtual screen also through its
  memory.

New:

- ST7735: the 0.96" IPS glass of 80x160, `ST7735_RESOLUTION_80x160` and
  `ST7735_RESOLUTION_160x80`. The controller of the module is set for
  128x160, the glass lies at column 24, the colors go in BGR order and need
  no inversion, as Adafruit starts `INITR_MINI160x80`; seen right on a
  module in all eight orientations. Its panel, `dgx_panel_st7735_80x160`,
  goes to `dgx_panel_init()` as the others do. docs/panels-en.md shows how
  to set up the other kind, Adafruit's `INITR_MINI160x80_PLUGIN`: 132x162,
  the glass at column 26 and row 1, INVON. `test_st7735`: the window of
  each panel in all eight orientations, and of that other kind;
  `test_panel_streams` records the 80x160 too, the 128x160 byte for byte as
  before.

Faster:

- MIPI-DSI: a window turned a quarter round on the panel is written a
  column of the screen at a time where a call brings whole rows of it. A
  row of such a screen runs down a column of the frame buffer, and written a
  pixel at a time every pixel brought a line of the cache of its own; now
  the rows of a call lie side by side in a row of the panel. The logo of the
  PDQ test, sent 2048 pixels a call into a window of 240x320 on the 7-inch
  JC1060P470 upright, 412 707 us instead of 1 745 682, 0.34 us a pixel
  instead of 1.4; the other rows of the test the same. `test_fb_area` writes
  every window past its end too, in pieces of any length.

Fixed:

- `dgx_font_need()` takes the word after a keyword with a value as that
  value, whatever it says. `LETTERS "DGX"` used to lose its letters to the
  keyword `DGX`, and `LETTERS "MONO"` turned the need monospaced: CMake
  drops the quotes before a function sees its arguments, and
  `cmake_parse_arguments` took any word equal to a keyword for that keyword.
  A keyword with nothing after it is now an error.
- MIPI-DSI with two frame buffers: a long batch that came now and then
  among many short ones kept the finished picture back a frame. The bus
  judges whether a batch still fits into a frame by the longest batch drawn
  lately, and lately was the last few batches: the estimate lost an eighth
  with every batch after a long one, so the short batches of other tasks
  had brought it down to their own length by the time the long one came
  again. Lately is now a time: the longest batch of the span of a second
  going on and of the one before it, so a batch counts for a second at least
  and two at most. On the host model of the bus, with two tasks drawing
  batches of 0.5 to 1 ms all the time and a third drawing 9 to 10 ms every
  0.15 to 0.4 s, 6000 frames: 139 pictures kept back before, none now; with
  the long batch once a second, 40 of 98 before, none now; over 200 random
  mixes of tasks, 2924 in 80 100 frames before, 34 now. The price: while a
  long batch counts, short batches late in a frame wait for the swap instead
  of joining, and the two tasks that draw all the time waited 67% of the
  time instead of 16%. A long batch more seldom than every two seconds is
  still forgotten in between. Not run on a board.
- MIPI-DSI: the speed of the 2D DMA, by which a piece of a finished picture
  is left to be copied after the swap, was timed to when the task came to
  wait for the copy. `write_indexed` makes the next band while the DMA
  moves one, and when making it took longer, the DMA was taken for slower
  than it is and fewer pieces were left for later. It is timed to the end
  its interrupt sees now. On the 7-inch JC1060P470, in `pixel_scale_demo`
  with two frame buffers, the bus took the 2D DMA for 75 to 127 KB/ms with
  the smoothed pictures and now for 149 to 151, the speed the board has, and
  leaves 1.2 MB a picture for later in one more of its nine ways; the times
  of the calls are the same and no piece came late. On the 10-inch
  JC8012P4A1C the processor makes a band faster than the DMA moves it, and
  both took 167 KB/ms.

Documentation:

- A picture through a table goes to a screen of 16 bits only:
  `dgx_vscreen8_to_screen16()` and its region, and with them the mask
  `DGX_VSCREEN_MASK`, refuse a destination of other bits with an error in
  the log, a DSI display of 24 bits and a window on the computer made with
  `no_bus` of 24 bits among them. Said in `vscreen.h`, docs/api-en.md
  (Known gaps), the recipe of the mask in the README and
  docs/host-window-en.md.
- `DGX_VSCREEN_ALPHA`, a mask and the overlay layer mix in 32 steps at every
  depth: a fade has 33 different pictures at most, which a slow crossfade of
  a smooth gradient on a large display of 24 bits may show. Said in
  `vscreen.h` and docs/api-en.md (Known gaps); 256 steps for 24 bits are a
  candidate for later.
- `CONFIG_DGX_DSI_LOCK_INTERRUPT_CODE` is described as what it is, a
  workaround: the cause of the lines of the instruction cache read as zeros
  on the 10.1-inch board is not known, the errata of the ESP32-P4 tell of
  nothing like it for any revision, the code that met it lies in internal
  RAM, and one board has shown it, so the board itself, the supply of its
  core among others, may be the cause. docs/dsi-display-en.md and -ru.md,
  "Illegal instruction on the 10.1-inch board", have a paragraph on the
  cause; the Kconfig help, docs/dsi-usage-*.md and the READMEs of the
  examples say so.
- The backlight line of a panel is turned on and off only. For brightness
  by PWM the program drives the line with LEDC and passes `GPIO_NUM_NC` to
  the driver, whose backlight calls would otherwise do nothing and return
  `ESP_OK`. Said in docs/panels-en.md.
- docs/panels-en.md has the SSD1680 of 0.10.17, which it lacked: its row
  in the table of the controllers and in that of the depths, and what the
  driver does, from the two planes to the refresh and the inks.
- `ssd1680.h` named the glass of each WeAct module after the Good Display
  glass GxEPD2 names its driver for. It now names the glass WeAct's papers
  give: Yingruida YRD0290RWS800F6 for the 2.9" module,
  ZJY128296-029EAAMFGN in older papers, and Yingruida E0213A179 for the
  2.13" one, with the GxEPD2 driver of each. The refresh of 15 s it gave for
  the 2.13" came from GxEPD2 too, and is gone: the papers of the glass give
  no time.
- docs/dsi-usage-en.md and -ru.md, "Several tasks": run the task that draws
  at a raised priority. A drawing task held up for longer than a frame
  between its calls to the bus makes the bus misjudge a batch, and twice in
  a row can make the display show the picture before for a frame; that was
  said only in docs/dsi-display-*.md.
- The README asks for `^0.11.0` in "Getting started": its recipes call the
  constructors with the backlight line.

## 0.10.17 - 2026-11-13

New:

- The SSD1680 driver, for e-paper of black, white and red: the 2.9" module
  of WeAct Studio, 128x296, and its 2.13" one, 122x250, untried. Drawing
  changes the picture in RAM only, kept as the controller takes it: two
  planes of a bit a pixel, 9.5 KB for the 2.9". `dgx_ssd1680_refresh()`
  sends the whole picture and starts the change of the glass, about 20 s,
  and returns at once; `dgx_ssd1680_busy()` is true until the glass is done,
  and the next call of the driver waits for it. Between changes the
  controller is in deep sleep. `dgx_ssd1680_orientation()` turns the screen.
  `examples/ssd1680_demo` runs on the 2.9" module on SPI of an ESP32: a
  change takes 19.4 s there. Seen right on that module, in all eight
  orientations and in landscape with its pins on the right.
- A screen of black, white and red takes a byte a pixel, which is the ink:
  `DGX_BWR_BLACK`, `DGX_BWR_WHITE` or `DGX_BWR_RED`. `dgx_rgb_to_bwr()`
  gives the nearest of them to a color, so the colors of `dgx_colors.h`
  work: `DGX_ORANGE(dgx_rgb_to_bwr)` is red.

Inside DGX:

- The drivers take the memory they send straight from the bus it goes on,
  from its `memory_allocator`: the pages of SSD1306, SH1106, SSD1309 and
  ST7565R (`dgx_bw_init_with()`, `src/vscreen/dgx_bw_screen_priv.h`), the
  picture of SSD1322 (`dgx_vscreen_init_with()`,
  `src/vscreen/dgx_vscreen_priv.h`), the buffer of the I2C bus that the
  first three make when it has none, and the planes of SSD1680. SSD1351
  takes the bytes of its 18-bit pixels from the bus only: every bus of DGX
  has an allocator. `dgx_bw_init()` keeps its pages in memory for DMA, but
  no longer the structure of the screen, which is never sent. Seen right on
  the 72x40 SSD1306 of an ESP32-C3 on I2C, in all eight orientations, and on
  a 3.12" SSD1322 on the 8-bit parallel bus, as fast as before.
- `dgx_gpio_get_level()` reads a pin, the BUSY line of the e-paper.
- `test_ssd1680`: the driver against a model of the controller that takes
  no command while BUSY is high or while it sleeps, on both modules, in all
  eight orientations.

## 0.10.16 - 2026-11-13

New:

- The window on the computer with `no_bus` stands for a display on MIPI-DSI in
  more than the wire: it takes 24 bits, and its screen is read, as the frame
  buffer of a DSI display is, so soft text and soft edges are mixed with what
  it shows, as on the board. A window of a panel on SPI still takes 16 and 18
  bits and is not read. `dgx_panel_t` has a COLMOD for 24 bits, `colmod[3]`;
  the panels on SPI, QSPI and the parallel bus leave it 0, as their
  controllers take 24 bits only over RGB and DSI.
- NV3041A takes 18 bits a pixel, RGB666, as well as 16. Seen right on a
  JC4827W543; a whole frame takes 20.6 ms at 40 MHz instead of 13.8, longer
  than the 15.6 ms the panel takes to show one, so 18 bits are for a picture
  that changes seldom. Its COLMOD for RGB666 is 0, which `dgx_panel_t` reads
  as a depth not set up, so the description of a panel has a new field,
  `depths`, that names the depths set up (`DGX_PANEL_DEPTH_12` to
  `DGX_PANEL_DEPTH_24`) where a COLMOD is 0; left 0, as in every description
  so far, the depths are those with a COLMOD that is not 0. docs/nv3041a-en.md
  has the times and how the panel takes a COLMOD once it has started.
- Every index of an overlay layer can have a share of its own of the alpha of
  the layer: `dgx_overlay_set_alphas(display, alphas)`, 256 shares of 0 to
  255, each times the `alpha` of `dgx_overlay_set()`. A button can be solid
  and its shadow faint, and the alpha of the layer still fades all of them.
  The shares stay with the layer when it is moved or gets other colors, until
  it is taken away; NULL gives the alpha of the layer alone again. A layer
  takes 1 KB more RAM while it lies over a screen: its colors and the shares
  are kept to weigh the indices anew. A layer whose indices weigh alike is
  mixed by one weight, an opaque one put without reading what lies under it,
  and indices that weigh differently by a weight looked up for each pixel,
  each in a loop of its own with no test in it. On a CYD the rows of a layer
  of 320x240 are mixed 7 to 9% faster than before, 12.7 ms instead of 14.0 at
  alpha 160 and 8.5 instead of 9.2 opaque, and with a weight for each index in
  13.4 ms; a picture sent to its ILI9341 takes 32.2 ms as before, the mixing
  going on while the bus sends. On the 10-inch JC8012P4A1C the bands of a DSI
  display are mixed as fast as before or faster, half the screen at alpha 128
  in 37.1 ms instead of 38.0, and a weight for each index costs up to 3%
  (docs/dsi-display-en.md).
- `DGX_VSCREEN_ALPHA(a)` in the flags of the four transfers of virtual
  screens: the picture over what lies under it by `a`, 0 to 255, each channel
  in 32 steps as the overlay layer mixes. A virtual screen of any depth and a
  display that is read, a DSI one, give what they have, so steps of `a`
  crossfade two pictures; a display behind a bus that cannot be read has black
  under it, and a picture fades to black and from it there. Two pictures
  crossfade there with the second as the overlay layer, which is mixed in as
  the bus sends (the recipe "Crossfade between two pictures"). All the other
  flags work with it. Through a table on a display that cannot be read, the
  colors of the table are made darker once and sent as before: a picture of
  320x240 to the ILI9341 of a CYD takes 32.1 ms with the flag as without it, a
  16-bit one of 160x120 8.1 ms instead of 7.9; mixed into another 16-bit
  virtual screen in memory it takes 2.9 ms, and a picture of 160x112 through
  a table 2.7 ms against 1.2 without the flag. A DSI display mixes a picture
  through a table with its frame buffer by the bands it makes the picture in:
  by the accelerator of the ESP32-P4, at most ±1 off in red, green or blue, or
  by the processor to the last bit with `DGX_VSCREEN_EXACT` or under an
  overlay layer. On the 10-inch JC8012P4A1C, PSRAM at 200 MHz, a picture of
  320x200 at `DGX_VSCREEN_SCALE(4)` over the whole screen takes 81 ms so,
  133 ms exact, against 10 ms without the flag; a 16-bit one of 1280x800
  146 ms, 197 ms exact, against 75 ms. The description of a picture for a
  bus, `dgx_bus_indexed_t`, has the weight of what the display has, `under`,
  and `exact`.
- `DGX_FONT_FILL` on a display of 16 bits a pixel behind a bus writes every
  pixel of the cell once: the cell is made of the levels of the font by bands
  of its rows, the greater level where two glyphs meet, and every band is
  sent through the colors of the levels in one window, turned and scaled by
  the transfer of a virtual screen. A number drawn again over itself no
  longer blinks, and the line of DejaVu Sans 16 px of the timing table takes
  2.11 ms on the ILI9341 of a CYD instead of 5.50. Fonts of one, 2 and 4 bits
  go so, with `DGX_FONT_MONO` and `DGX_FONT_HARD` too; on a display of 18 or
  24 bits the cell is filled first as before.
- `DGX_VSCREEN_MASK` for the transfers through a table: the 8-bit picture is
  a mask, a pixel how much of `lut[255]` goes over what lies under it, 0 to
  255, in 32 steps, times the alpha of `DGX_VSCREEN_ALPHA`. A soft shape drawn
  once into an 8-bit screen by the soft pen, the soft circle or soft text is
  put on any picture of a virtual screen or a DSI display, made larger,
  smoothed and turned as the other flags ask; on a display that cannot be
  read the flag changes nothing. A DSI display mixes it by the bands it makes
  the picture in, by the accelerator or by the processor: soft spots of
  320x200 at `DGX_VSCREEN_SCALE(4)` over the whole screen of the 10-inch
  JC8012P4A1C take 101 ms so, 135 ms exact (PSRAM at 200 MHz).
  `dgx_bus_indexed_t` has `unders` and `ink` for it.
- A 16-bit virtual screen goes to a DSI display the way a picture through a
  table goes: made larger and turned by the processor into bands in the order
  of the panel, the bands moved by the 2D DMA, instead of pixel by pixel
  through the window. On the 10-inch JC8012P4A1C, which shows its 800x1280
  panel turned to 1280x800, a picture of 1280x800 takes 68 ms instead of 77.6
  (PSRAM at 250 MHz). One put as it is on a display that lies on its panel as
  it is still goes by rows of memory. A smoothed one goes the old way.
  `dgx_bus_indexed_t` tells the bytes of a pixel, `bytes`: 1, an index through
  `lut`, or 2, a color of 16 bits; a bus that takes indices only refuses
  colors.
- Soft text mixes on a 4-bit virtual screen, where a pixel is a gray level, as
  the SSD1322 keeps its picture: a font of 4 bits has the 16 levels of its
  grays. Before, it was cut to one bit there. Seen right on an SSD1322
  256x64: DejaVu Sans at 12, 16 and 24 px, over black and over a gray ramp.
- Soft text on a virtual screen whose pixels lie in a row in memory, one of
  `dgx_vscreen_init()` or `dgx_vscreen_from_array()`, of 8, 16, 18 or 24 bits,
  is written into that memory, not through the pixel calls of the screen, and
  the changed area is told once a glyph. On a CYD a line of DejaVu Sans 16 px
  takes 1.44 ms mixed on 16 bits instead of 2.47, 1.33 ms on 8 bits instead of
  2.51. Its time no longer depends on where the bitmaps of the font lie in
  flash: through the pixel calls two of 16 places were slower by 13 to 21%,
  written into the memory all came within 1%. The code of `font.c` in IRAM
  changed the time by less than 1% more, so there is no setting to put it
  there, as there is for the pen.
- ST7789: the 1.14" glass of 135x240, `ST7789_RESOLUTION_135x240` and
  `ST7789_RESOLUTION_240x135`, and its description `dgx_panel_st7789_135x240`.
  The glass lies 52 columns and 40 rows into the 240x320 of the memory of the
  controller; mirrored, the 105 columns left over put it 53 from the other
  side. TFT_eSPI and Adafruit_ST7789 put it the same way. Not yet tried on a
  module.
- The example `alpha_demo` for the CYD, the 7-inch JC1060P470 and the
  10.1-inch JC8012P4A1C: two pictures fading into each other, a soft shape
  put by a mask twelve times over a picture, and an overlay layer of buttons
  with a faint shadow over a picture that scrolls; each timed. On a CYD a
  crossfade frame takes 34.1 ms, mixed in a 16-bit virtual screen and sent,
  or 31.8 ms with the second picture as the overlay layer, where sending one
  picture takes 30.0; mixed in the frame buffer, 31.7 ms on the 7-inch board
  and 48.6 ms on the 10.1-inch one.

Fixed:

- On the 10.1-inch JC8012P4A1C (ESP32-P4 v3.2, CPU at 400 MHz) a program
  that kept the display busy stopped now and then with "Illegal instruction"
  in the spinlock of a critical section an interrupt entered: a line of the
  instruction cache came from internal RAM as zeros. About once a minute or
  never, by where the code lay after a build, at a PSRAM of 200 MHz as of
  250. `dgx_dsi_init()` keeps the code every interrupt runs in the
  instruction caches of both cores: the port of FreeRTOS (2.5 KB in ESP-IDF
  6.1), the interrupt handler and the atomic exchange of a spinlock, by the
  prelock sections of the cache and calls of the ROM of the chip.
  `CONFIG_DGX_DSI_LOCK_INTERRUPT_CODE`, on by default, turns it off. So kept,
  a bench that had stopped 6 to 9 times in ten minutes did not stop, with a
  write to flash three times a second, and `alpha_demo` at 250 MHz, a load
  that had stopped about every 25 seconds, ran twenty minutes without a stop.
  The investigation is in docs/dsi-display-en.md, "Illegal instruction on the
  10.1-inch board".
- With one frame buffer behind the scan (`DgxDsiOneFrameAfterScan`) a write
  by the 2D DMA or the accelerator was started as soon as the scan was out of
  its rows, as if every such write were faster than the display reads. On the
  10-inch JC8012P4A1C with the PSRAM at 200 MHz it is not: the 2D DMA copies
  from PSRAM at 127 to 139 KB a millisecond, hardly faster than the 124 the
  display reads, and the accelerator mixes a band at 91, slower, so the scan
  could overtake a write in its rows. The bus now times each kind of write
  as it goes (copies from PSRAM and from internal memory, fills, mixes) and
  starts a write early enough for the scan to come to each of its rows after
  the row is written. A write that has no such moment, on that board one as
  tall as the screen, is started when the scan leaves its rows, as before,
  and counted. `dgx_dsi_counters_t` has `scan_late`, `copy_ram_kb_a_ms`,
  `fill_kb_a_ms` and `mix_kb_a_ms`, and behind the scan `copy_kb_a_ms` is
  the copy from PSRAM. The rule is checked on the computer against the scan
  and the write followed row by row (`test/host/test_dsi_scan.c`).
- `soft_text_demo` builds for speed (`CONFIG_COMPILER_OPTIMIZATION_PERF`), as
  the other examples that print times do: built for a debugger it printed
  three to four times the time of drawing a line.

Documentation:

- docs/dsi-display-en.md and docs/dsi-usage-en.md: on the 10-inch JC8012P4A1C
  PSRAM at 250 MHz keeps one frame buffer free of flashes; at 200 MHz two
  frame buffers do, `dgx_dsi_advise()` asks for them, and examples/dsi_demo
  then takes them by itself. The "Illegal instruction" first laid at the door
  of 250 MHz came from the instruction cache, at 200 MHz as well (see Fixed),
  so the examples for that board keep 250 MHz, `alpha_demo` too.
- docs/dsi-display-en.md, "Behind the scan", and docs/dsi-usage-en.md said
  that a part of any size, the whole screen included, goes behind the scan
  without tearing because the 2D DMA and the PPA write faster than the
  display reads. That held on the 7-inch board; the section now has the
  speeds of both boards, the rule the bus follows (see Fixed) and why a part
  as tall as the screen has no moment in time on either. The lists of what
  goes through the window no longer name a 16-bit picture turned, scaled or
  under an overlay layer, which goes in bands since this version.
- The recipe "Text with soft edges" claimed that `DGX_FONT_FILL` replaces a
  number without a flicker, which was not so: the cell was filled first. It
  is so now on a display of 16 bits (see New); the recipe and `dgx_font.h`
  say where the cell still goes paper first. They also warn that on a screen
  of 4 or 8 bits holding indices into a table of colors the mixed edges come
  out in wrong colors, and that `DGX_FONT_MONO` is for such a screen.
- The API reference has a section of its own on the paper of a text, "The
  paper of a text": what a text with no flag, with `DGX_FONT_BG` and with
  `DGX_FONT_FILL` writes and leaves on the screen, what each is for, how far
  the cell of `DGX_FONT_FILL` goes and where it blinks; the recipe "Text with
  soft edges" and `dgx_font.h` point to it.
- docs/pen-en.md said it described the code of 0.5.4; it names the versions of
  its parts now. docs/handwriting-en.md gave 9.3 KB for the code of the pen in
  IRAM, where the API reference and docs/pen-en.md give 10.3.
- The README and the description of the component in the registry say
  "anti-aliased" for soft edges, the word people search for, and the component
  has the tag `anti-aliasing`.
- The tags of the component also name the controllers DGX drives and the chips
  it runs on (`st7789`, `nv3041a`, `esp32-p4` and so on), which is how people
  search the registry. The README calls the CYD a Cheap Yellow Display once.
- Every link in the README is absolute. The registry shows the same README and
  turns relative links into plain text, so its links to the docs and the
  examples did not work there.
- A new recipe, "LVGL on top of DGX", points to `jef-sure/dgx-lvgl` in the
  registry and on GitHub.
- docs/panels-en.md has a table of the color depths every driver sets up and
  of those its controller takes but DGX does not set up, where they are known;
  the API reference points to it from "Colors".
- The recipe "Text with soft edges" has a picture: DejaVu Sans at 16 px in one
  bit and in 4 bits a pixel, as large as on a display and four times as large.
- A recipe of its own for the circle with a soft edge of 0.10.14, "A circle
  with a soft edge", with a picture: hard circles over soft ones, soft circles
  covering each other and one of paper, and a hard and a soft circle four
  times as large.
- `docs/images/banner.c` draws both, from fonts `font2c` makes first, as its
  comment says, and writes every picture with its transparency (`PNG32:`).
- Two new recipes with pictures, "Crossfade between two pictures" and "A soft
  shape stamped anywhere", and a picture for "Translucent buttons over a
  picture": three buttons with a faint shadow, the layer solid and at 150.
  `docs/images/banner.c` draws the three by DGX's own calls.
- `vscreen.h` and the API reference said `DGX_VSCREEN_EXACT` was for a table
  of colors only; with `DGX_VSCREEN_ALPHA` on a DSI display it chooses the
  processor over the accelerator for a 16-bit picture too.
- docs/fonts-en.md: letters of `dgx_font_need()` that spell one of its
  keywords, `LETTERS "DGX"` for one, are taken by CMake for the keyword; give
  them in another order.

## 0.10.15 - 2026-11-11

New:

- Fonts with soft edges. `font2c -b 4` makes a font of 4 bits a pixel, and
  `-b 2` one of 2 bits: a pixel holds how much of it a glyph covers, and the
  edges of the letters are mixed with what lies under them when text is
  drawn. A font made at build time asks for it with `BITS 4` in
  `dgx_font_need()` (`bits 4` in a needs file). Such a font is rendered gray
  at every size from the outlines of its face, is named with its depth after
  its size (`DejaVuSansBook16Depth4`), tells it in `f_type`
  (`DGX_FONT_BITMAP_DEPTH4`, `DGX_FONT_BITMAP_DEPTH2`) and is not patched.
  At 16 px it takes about 3.3 times the flash of a font of one bit, at 2
  bits about 1.7 times. A font of one bit comes out of `font2c` byte for
  byte as before.
- Text by a context: `dgx_font_context_t` holds what stays the same from one
  text to the next, the screen, the font, the color, the paper, the flags,
  the orientation, the scale and the dot function of a dot font, and
  `dgx_font_draw(ctx, x, y, str)`, `dgx_font_draw_char()` and
  `dgx_font_bounds()` take it with the place and the text. Zero is the
  default of every member. `dgx_font_draw()` returns how far the text goes
  along its line, the scale counted, and `dgx_font_bounds()` measures with
  the scale. The old calls stay and draw as they did.
- The edges of a soft font are mixed with the pixels under them on a
  virtual screen of 12, 16, 18 or 24 bits and on a DSI display, and as
  amounts of ink on an 8-bit virtual screen. A display behind a bus cannot
  be read: `DGX_FONT_BG` mixes them with the paper of the context there,
  every run of touched pixels of a row going as one window, and
  `DGX_FONT_FILL` fills the cell of the text with the paper too, as high as
  the font, so that a number drawn again over itself needs no erase. Without
  a paper such a display, and a screen of one bit, draw the font cut to one
  bit at 110/255, the cut of `font2c`, which `DGX_FONT_MONO` asks for on any
  screen. `DGX_FONT_HARD` draws every pixel a letter touches in full, to
  erase soft text without a halo. The levels between paper and ink are
  raised by the curve `a^(1/1.45)` before the colors are mixed: without it
  dark letters on light paper looked thin on the ILI9341 of a CYD and on the
  JD9165 of a Guition JC1060P470.
- The morphs take of a soft font the pixels `DGX_FONT_MONO` draws.
- The example `soft_text_demo` for the CYD.

Documentation:

- The README is half as long: it keeps what DGX is, getting started, the
  recipes, the examples, how fast it is and what is in the box, and ends with
  a table of the documents. The API reference, with several tasks,
  orientation, the build options and the known gaps, is now
  docs/api-en.md; the supported panels docs/panels-en.md; how the parts fit
  together, the host tests and the layout of the repository
  docs/development-en.md. The recipes of the window on the computer and of
  an Arduino sketch keep how to do it, and the rest of them went to
  docs/host-window-en.md and docs/arduino-en.md. The links of the other
  documents follow them.
- The picture of the bundled fonts in the recipe "Text in your own font"
  shows all fourteen: CozetteRegular13, GLCD5x7, the dot fonts CasusDotView
  and WeatherIconsRegular13, WeatherDotView25 and the handwritten font0ss
  were missing. Made by `docs/images/banner.c`, as before.
- README: the recipe "Text with soft edges"; the API reference: the new
  calls; docs/fonts-en.md and docs/fonts-ru.md: `BITS` and the section "Soft
  edges" with the cost in flash; font2c/README.md: `-b`.

## 0.10.14 - 2026-11-10

New:

- A filled circle with the soft edge of a pen: on a virtual screen of 8 bits
  a pixel, `dgx_solid_circle(scr, x, y, DGX_PEN_SOFT | r, ink)` draws a circle
  with the edge of the dot of a soft pen 2r + 1 wide, spread half a pixel
  either way from the edge of the hard circle. It covers what is under it, as
  the hard circle does, and its edge is mixed with what was there by the
  share of each pixel it covers. With `DGX_PEN_MAX` added, a pixel keeps the
  larger ink instead, as under the pen, and the circle is the dot of the pen
  byte for byte. The inside is filled a row at a time, and only the pixels of
  the edge are worked out one by one. On other screens the circle is the hard
  one. The pens ignore `DGX_PEN_MAX`.
- `dgx_screen_t` has `user_data`, a pointer that belongs to the program: DGX
  neither reads nor writes it, and it is `NULL` when a screen is made. A
  program that shows a virtual screen itself through an `update_screen()` of
  its own keeps there what that needs, the display and the table of colors,
  in place of global variables. The header and the README say which screens
  may have their `update_screen()` replaced.

Documentation:

- The API reference says how the table of colors of an 8-bit screen is made:
  `uint16_t lut[256]` holds RGB565, while the functions of `dgx_lut.h` take
  RGB888, one color as `0xRRGGBB` and a palette as `{r, g, b}` bytes, and a
  color in RGB565 gives wrong colors. The rows that take a table point there,
  the recipes of the soft pen show the line that makes their table, and every
  function of `dgx_lut.h` names the format of its colors.
- `dgx_screen_take_dirty()` and the README say why the batch around the
  drawing must be opened before anything is drawn and left open: any batch
  that closes at depth 0, including one a drawing function opens for itself,
  passes the changed area to the `update_screen()` of a virtual screen, which
  does nothing, and the area is lost.

## 0.10.13 - 2026-11-07

New:

- Straight segments by the pen of the curves, with its soft edge too:
  `dgx_draw_thick_segment()`, and `dgx_draw_thick_segment_part()`, which
  draws a segment on as far as the pen has got along it. Its context,
  `dgx_segment_part_t`, filled with zeros before the first call, takes the
  share `t` and keeps how far the segment is drawn and which discs it has,
  so a call draws only what is new; drawn to 1 in any number of calls, a
  segment is the segment drawn at once. Every call asks for the discs anew,
  and a disc is drawn when it is first asked for: a program may ask for the
  disc at the start in its first call and for the one at the end in its
  last, and the tip on the way is then straight. The ends are `float`: a
  soft segment starts and ends where it is told, between pixels as well.
  `DGX_PEN_START_DISC` and `DGX_PEN_END_DISC`, added to the width as
  `DGX_PEN_SOFT` is, give it a round end at the start or at the end. Without
  them an end is cut straight across the line, sharply even by a soft pen,
  so that the next segment goes on from it without a seam. Curves and arcs
  take no notice of the two: their ends are round as before. The figures are
  those of the curves, in a copy of their own in `src/draw/segment.c`.
  `CONFIG_DGX_BEZIER_IN_IRAM` keeps it in IRAM too, 10.5 KB in a program that
  draws segments.

Faster:

- A long piece of a curve by a soft pen is looked at by its rows, not over
  the whole box around it. The code for the rows was there since 0.5.4, but
  the choice between the two never took it, and its bounds, worked out in
  floats, could leave a pixel out; the bounds now come from the counts of the
  pixels in whole numbers, and the pictures are the same byte for byte. On a
  CYD, with the code in IRAM: a curve of one piece of 110 pixels by a pen of 2
  takes 110 µs instead of 358, of 40 pixels 48 instead of 70; a text at a
  scale of 1 is drawn 3–5% faster, a small one, the name of the place in the
  clock, as before. `src/draw/bezier.c` takes 1 KB more of flash, and of IRAM
  with `CONFIG_DGX_BEZIER_IN_IRAM`.

Tests:

- `test/host/test_segment.c`: a segment with a disc at either end is the
  curve of one piece between its ends on screens of 8, 16 and 24 bits, a
  segment drawn on in uneven parts is the segment drawn at once and is not
  drawn back, two segments along one way have no seam, the ends lie where
  they are given, a soft pen of color 0 takes a segment off.
- `test/host/test_bar_rows.c` and `test/host/test_curve_rows.c`: the soft
  bar of a segment and of a curve looked at by rows has the pixels of its
  whole box, byte for byte.

## 0.10.12 - 2026-11-06

New:

- SSD1306, SSD1309 and SH1106 turn and mirror the screen:
  `dgx_ssd1306_orientation()`, `dgx_ssd1309_orientation()` and
  `dgx_sh1106_orientation()`, with the arguments of the other drivers. As on
  the ST7920 and the SSD1322, the driver turns the picture in software where
  it sends it: the controllers mirror by their segments and rows only as a
  module wires its glass. With the axes swapped the screen of a 128x64 panel
  is 64x128, and what was drawn is cleared. Checked by eye in all eight
  orientations on the 72x40 SSD1306 of an ESP32-C3 board, by a letter F
  and the axes drawn by the screen against labels and an F placed by the
  panel; SH1106 and SSD1309 by the host tests only.

Fixed:

- `drivers/ssd1306.h` included `dgx_arch_esp32.h` itself, so a program for
  the computer could not include it; it includes `dgx_arch.h`, as the
  headers of the other drivers do.

## 0.10.11 - 2026-11-06

New, in the window on the computer, asked for by boards and DGX-GE:

- The keyboard of the computer stands for the buttons of the board:
  `dgx_host_keys()` gives the keys held down by their numbers in USB HID,
  which are those of `SDL_Scancode`. The keyboard is the program's, as a
  board has one set of buttons: a key goes down on whatever window has it,
  and is let go of when it goes up or when the keyboard leaves the windows.
  Any task may ask.
- `DGX_HOST_SCRIPT`: a file of keys and mouse presses and the times they
  come, for runs with nobody at the computer. They are read as the
  keyboard and the mouse are, in the waits of the program, and a window
  that loses the keyboard or the mouse lets go of none of them. A script
  that is wrong ends the program and names its line.
- `no_bus` in `dgx_host_screen_options_t`, for a display on no bus the
  window stands for, as one on MIPI-DSI: no time on a wire is counted, and
  the title and the report no longer speak of an SPI bus the board does
  not have.

Fixed:

- With `SDL_VIDEODRIVER=offscreen` on a computer with the EGL of NVIDIA, a
  program crashed as it ended, after its report: the driver unloads parts
  of itself in a handler of its own, which runs before that of the window,
  and quitting SDL there called into them. The window no longer quits SDL
  at the end; the windows go with the program.

## 0.10.10 - 2026-11-06

New:

- The mouse on a window on the computer is a finger on its glass:
  `dgx_host_screen_fingers()` gives it while the left button, pressed on
  the window, is held, in pixels of the glass upright, as a touch
  controller reports them; the turn of the window, its stretch and the bars
  beside the glass are taken away. Any task may ask. Asked for by DGX-DI,
  which reads it as a touch panel.

## 0.10.9 - 2026-11-06

Changes a program may see, in the window on the computer:

- The time on the bus counts transfers as the SPI and QSPI buses of DGX
  make them. On QSPI the opcode and address of every transfer and its
  parameters go on one line and only the pixels on four; 4 lines took
  every byte four times too fast before, a point of 3x3 at 58 clocks
  instead of 196. Starting a transfer costs 0.75 us by the registers and
  25 us for a piece of pixels by DMA, settable by `transfer_us` and
  `piece_us`; the title shows the transfers of a pass, the report at the
  end the wire and the transfers apart.
- The panel scrolls itself, as the ILI9341: `dgx_scroll()` moves the
  picture with a few commands and the windows the scroll cuts are drawn as
  on the board. It returned `ESP_ERR_NOT_SUPPORTED` before and drew
  nothing, as the panel of the window is not read.
- `heap_caps_get_free_size()`, `heap_caps_get_largest_free_block()`,
  `esp_get_free_heap_size()` and their minimums tell what
  `DGX_HOST_HEAP_MAX` and `DGX_HOST_BLOCK_MAX` leave. Built with make, the
  largest block was a gigabyte whatever the limits, and the others were
  missing.
- The ticks of a build with make follow `CONFIG_FREERTOS_HZ`, 1000 unless
  the program defines it: `pdMS_TO_TICKS()` and `vTaskDelay()` as on a
  board with 100.
- A program that never waits gets its windows once it has made none for
  50 ms; they were never shown before.

New:

- `dgx_host_screen_options_t` has `buffer_max`, as `dgx_spi_options_t`,
  and `turn`: the glass turned in the window as the board is held.
  `examples/morph_demo` makes the screen as on the CYD, the glass 240x320
  with the screen turned on it, and is shown upright.

## 0.10.8 - 2026-11-05

New:

- The window on the computer under ESP-IDF too, built for its `linux`
  target (host-esp-idf): the project as it is, with FreeRTOS, its tasks and
  queues, runs on a PC. DGX builds the window there in place of its buses
  and drivers, with `driver/gpio.h` from `host/esp-idf/include`, defines
  `DGX_HOST_WINDOW` and links SDL2. The task that made the first window
  shows them in its `vTaskDelay()`; a task with too little stack for SDL is
  refused with a message. FreeRTOS's own memory is not counted: its stacks
  are 8 times those of the board there. `examples/morph_demo` builds for
  that target, with `sdkconfig.defaults.linux`. Built and run under
  ESP-IDF 5.5.4 and 6.1.

## 0.10.7 - 2026-11-05

New:

- A window on the computer in place of the display of a board, for writing
  an effect without flashing one: `host/window`, the group
  `DGX_HOST_WINDOW` of `host/dgx_host.mk`, needs SDL2.
  `dgx_host_screen_init()` gives a screen made by `dgx_panel_init()` behind
  a bus whose panel is the window, so what is drawn goes through the window
  of the panel and the buffer of the bus as it does on a CYD. Every call
  makes a window with a bus of its own, for a board with two displays. The
  program's own `app_main()` runs; `esp_timer_get_time()`, `vTaskDelay()`
  and `dgx_delay()` keep real time. The title of a window shows how long
  the bytes sent between two waits take on the wire of the board, and the
  memory the program and DGX hold; limits of memory, a timed end and a
  picture of the glass are set by variables of the environment.
  `examples/morph_demo` builds for it with `make`.

Tests:

- `test_host_screen`, where SDL2 is installed: the same drawing on a
  window and on a virtual screen, pixel for pixel, at 16 and 18 bits in
  all eight orientations; two windows, each with its glass and its bus;
  the bytes of a pass; the memory counted and its limits.

## 0.10.6 - 2026-11-03

New:

- The SSD1322 driver: the 16-gray OLED controller of the 256x64 modules
  (Newhaven NHD-3.12-25664 and the 3.12" clones), on the 8-bit parallel
  bus or SPI. The driver keeps the picture in a 4-bit virtual screen and
  sends what has changed; `dgx_ssd1322_orientation()` turns it,
  `dgx_ssd1322_grayscale()` sets the gray levels. `examples/ssd1322_demo`
  runs on a 3.12" module on the parallel bus of an ESP32. The other modules
  of u8g2 are there too, untried: 256x64 by ZJY, 240x128, 240x128 by
  Topwin, and the 128x64 NHD-2.7-12864WDW3. All are checked against a model
  of the controller in all eight orientations.
- ST7789: the 2.25" bar of 76x284, `ST7789_RESOLUTION_76x284` and
  `ST7789_RESOLUTION_284x76`, and its description `dgx_panel_st7789_76x284`.
  Its ST7789P3 shows the glass from column 82 and row 18 of its memory and
  needs no inversion of colors. The values are those other libraries use for
  it; not yet tried on a module.

Fixed:

- A `dgx_panel_t` whose upright picture has MV in its MADCTL still mirrored
  the wrong axis in four orientations of eight; 0.10.5 mended only the swap.
  No panel DGX describes has MV there.
- On an SPI host set up without DMA, `write_data()` of more than 64 bytes
  was refused by the host, so the SSD1306, SSD1309, SH1106 and ST7565R drew
  nothing there. It now goes in pieces the host takes.
- A window of a black-and-white virtual screen that started off the screen
  kept the window before it, and one over its edge was ignored the same
  way; now, as on the other virtual screens, the first takes nothing and the
  second is clipped.
- `dgx_vscreen_2h_init()` took two screens of different depths, and the
  right one got nothing of the picture; such a pair is now refused.
- Comments: the depths `dgx_vscreen_init()` takes, and what happens to a
  piece the 2D DMA of the DSI bus does not take. The DSI header says that a
  virtual screen sent to the display is at most 16383 pixels wide.

Tests:

- `test_panel_scroll`: a panel described upright across its memory, MV in
  its MADCTL. `test_spi`: a frame by `write_data()` on a host with no DMA.
  `test_bw`: windows off the screen and over its edge. `test_vscreen_2h`:
  two screens of different depths. `test_ssd1322`: the driver against a
  model of the controller, every module. `test_st7789`: the windows of the
  bar in all eight orientations.

Inside DGX:

- The ST7920 and SSD1322 drivers share the code that turns a picture in
  software (`src/vscreen/dgx_soft_turn_priv.h`) and use the destructor of
  the virtual screen.

## 0.10.5 - 2026-11-02

Fixed:

- 18-bit color on the 8-bit parallel bus of an ESP32 drew nothing under
  ESP-IDF 6.0 and later: those versions refuse an odd number of bytes there,
  and an odd number of 18-bit pixels, a single one too, is one. DGX now sends
  such a transfer with one byte more, which the panel drops.
- A display added by `dgx_spi_init_on_bus()` or `dgx_qspi_init_on_bus()` to a
  host that `dgx_spi_init()` or `dgx_qspi_init()` had set up waited for ever:
  the display already there kept the bus. It now joins the host as a display
  of DGX.
- A host set up with `SPI_DMA_DISABLED` stopped the program at the first fill:
  DGX cut pixels into pieces of 4000 bytes, and such a host takes 64.
- A QSPI command with no parameters could still be on the wire when
  `sync_write()` returned or the bus was let go of.
- With two frame buffers on a DSI display, one frame interrupt late by about
  150 us could let a batch draw into the frame buffer on the screen. The guard
  against that measured from the time between the last two frames, which a
  late interrupt stretches; it now takes the time a frame takes over many.
- The copy that a DSI display with two frame buffers makes after the swap ran
  from flash with the cache off during a flash write when a camera option
  turned on `CONFIG_DW_GDMA_ISR_IRAM_SAFE`. DGX now leaves that copy out then,
  as it does for the DSI and 2D-DMA options.
- A DSI display no longer hands the 2D DMA or the accelerator what they cannot
  take: memory in the TCM or the RAM of the low-power part, and, under flash
  encryption, rectangles in PSRAM whose rows do not start and end on 16 bytes.
  The processor moves those. The accelerator is given the size of a frame
  buffer rounded up to a line of the cache, so it no longer refuses panels
  whose frame is not such a multiple.
- A piece of a picture the 2D DMA had not copied within a quarter of a second
  was copied by the task, while the DMA could still copy it later. The task
  now waits for it, and the log tells of the wait once.
- The two-panel screen hung on a bus with no buffer, sent 16-bit rows to a
  right panel of another depth, and left out the overlay layer of a panel when
  whole rows went to both. Those cases now go the general way.
- `set_area()` of a virtual screen past its edge kept the window before, and
  the next pixels landed there. A window off the screen now takes nothing, and
  one that goes past an edge is cut there, as on a display.
- `dgx_vscreen_init()` and `dgx_vscreen_from_array()` refuse a depth other
  than 1, 4, 8, 12, 16, 18, 24 or 32 bits and a size with no pixels. Depth 0
  divided by zero, and other depths drew nothing.
- `dgx_vscreen_array_set()` refused a screen whose overlay layer had been
  taken away until the place it changed was taken; it now forgets that place,
  as its documentation said.
- A thick line of zero length was a dot of the wrong size for even widths.
- The ring of `dgx_gauge_init()` was one pixel thicker than asked.
- A texture put into a single pixel took the texel at the left edge of the
  region instead of the middle one.
- `decodeUTF8next()` took malformed UTF-8 for characters and showed wrong
  glyphs. What is not UTF-8 is now U+FFFD.
- `dgx_ssd1351_init()` with no bus crashed at 18 bits.
- A `dgx_panel_t` whose upright picture has MY in its MADCTL scrolled wrongly,
  and one with MV kept it in every orientation.

Changes a program may see:

- Soft dots of 5, 7, 9 and 11 pixels peaked at 204 to 231; now, like those of
  every other size, they peak at 255. Fonts of dots look brighter.
- The ring of a gauge is a pixel thinner, as thick as asked.

Documentation:

- A display alone on a host set up by `dgx_spi_init()` or `dgx_qspi_init()`
  keeps the bus, and with it the power-management lock of ESP-IDF: with
  `CONFIG_PM_ENABLE` there is no light sleep and no change of clocks while it
  exists. The headers and the README say so, and how to avoid it.
- The README says that 12-bit pixels on the 8-bit bus of an ESP32 or an
  ESP32-S2 reach the display only in the first block of a window.
- The headers give the ranges some functions are written for: a filled
  rectangle whose x + w and y + h fit in an int, triangles whose corners lie
  within 32767 pixels of each other, string widths up to 32767 pixels, the
  turns of `dgx_rol_nbits()` and `dgx_ror_nbits()`. They say that thin lines
  are walked off the screen too, and that thick lines with ends ten million
  pixels away come out a pixel off.
- The headers say that 12-bit pixels go to a display one by one, that
  ellipses, arcs and sectors past int16 draw nothing, and what the glow radius
  of `dgx_morph_glow` is. The notice of `TerminusTTFMedium12` gives the years
  of the font file, and the list of fonts how large the icons of
  `WeatherIconsRegular13` come out.

Tests:

- `test_spi`: a host with no DMA, a display put by `_init_on_bus()` on a host
  of DGX, a QSPI command with no parameters. `test_p8_idf6`: the 8-bit bus
  under ESP-IDF 6 on an ESP32. `test_fb_flip`: frame interrupts that come
  late. Two-panel screens with no buffer and with an overlay layer, windows
  off a virtual screen, refused depths and sizes, dots of thick lines, the
  gauge ring, a one-pixel texture, UTF-8, soft dots, a panel with MY in its
  upright MADCTL.

## 0.10.4 - 2026-11-01

Fixed:

- The archive of the component held files that are not part of DGX: a Python
  cache file of the font tool,
  `font2c/__pycache__/dgx_fonts.cpython-314.pyc`, from 0.7.3 to 0.10.3, and
  `.clangd` in several versions up to 0.7.0. Git tracks neither of them, the
  upload took them from the working directory. `files` in `idf_component.yml`
  is now a list of what goes into the archive, and nothing else does, whether
  git ignores it or not. Builds are not affected.
- `.clang-format`, `.gitignore` and `test/host/.gitignore` are no longer in the
  archive either. The sources, font tools, documents, examples and tests all
  stay.

## 0.10.3 - 2026-11-01

Fixed:

- A QSPI bus that DGX sets up on the IO MUX pins of SPI2 of an ESP32-S2, S3 or
  P4 did not work under ESP-IDF 6.0 and 6.1. DGX passed
  `SPICOMMON_BUSFLAG_QUAD`, these versions handle a bus with that flag as
  octal, and the driver moved the pins to the IO MUX function of octal mode.
  On the S3 that puts FSPIIO6 on GPIO12 instead of the clock. Setting data4 to
  data7 to -1, the fix of 0.9.1, does not help here. DGX no longer passes the
  flag, which only asks the driver to check the pins, so ESP-IDF sets up the
  four data lines as usual on any pins. Panels routed through the GPIO matrix,
  such as the one on the Guition JC4827W543, were not affected.
- `dgx_qspi_init()` now checks that all four data lines are on output-capable
  pins. For D0 and D1 the driver used to do that because of the flag.
- A program that sets up the host for `dgx_qspi_init_on_bus()` has to leave the
  flag out as well. `dgx_qspi_esp32.h` and
  [docs/nv3041a-en.md](docs/nv3041a-en.md) say so.

Tests:

- `test_spi` checks that a QSPI host asks the driver for no quad or octal flag
  on the IO MUX pins of an ESP32-S3.

## 0.10.2 - 2026-10-31

New:

- `dgx_vscreen_from_array()` makes a virtual screen over memory the program
  owns: a camera frame, a decoded picture, a buffer of another library. Nothing
  is copied, and `dgx_screen_destroy()` leaves the memory alone.
  `dgx_vscreen_array_set()` points such a screen at other memory of any size. A
  program no longer has to change `v_array`, `width` and `height` of a
  `dgx_vscreen_t` by hand.

Documentation:

- The README recipe "Translucent buttons over a picture" and `dgx_overlay.h`
  say how to show the layer beside a picture smaller than the screen: put the
  free space from the layer itself, through a table of one color.
- The README says how its pictures were made.

Tests:

- `test_overlay` puts a gamepad on both sides of a smaller picture that way.
- `test_vscreen_array` checks screens over memory of the program at every
  depth: the pixels against a screen with memory of its own, bands of random
  size and row length put on another screen, what is refused, and that nothing
  of the old memory stays in the screen.

## 0.10.1 - 2026-10-30

New:

- **The ST77916 scrolls by its own hardware:** `dgx_scroll()` and
  `dgx_scroll_no_fill()` move the picture with the commands of the panel,
  along y of a screen upright and along x of one with its axes swapped.

Fixed:

- **Two panels on one SPI or QSPI host under `dgx_vscreen_2h_init()`** hung
  on the first picture since 0.10.0: the bus held for the left panel kept the
  right one waiting in the same task. Such panels now get their pixels one
  after the other. Panels on two hosts still go side by side, a row to each.
  Checked on a model of the host in `test_vscreen_2h`, not on two real panels.

Faster:

- **`write_area()` of a virtual screen** copies the pixels that fall on a row
  of its window at once, for 8, 16, 18, 24 and 32 bits a pixel, and no longer
  takes them one at a time. The Hackaday logo of
  [examples/graphicstest](examples/graphicstest) drawn in an 8-bit virtual
  screen and sent took 419 ms on a CYD and takes 49 ms; on a JC4827W543
  339 ms and 29 ms; on a JC1060P470 144 ms and 42 ms. The whole test in memory
  on the CYD took 965 ms and takes 594 ms, ahead of the 923 ms of TFT_eSPI
  with an 8-bit sprite.

Documentation:

- Everything in `docs/` and the README checked against the code, with what
  had gone stale put right: the DSI guide and notes, the NV3041A note,
  fonts, handwriting, morphing, the pen, the comments of the bus headers.
- `docs/benchmarks-en.md` and the README put the CYD, the JC4827W543 and the
  JC1060P470 side by side, and the benchmarks have a round ST77916 on QSPI.

Tests:

- `test_vscreen_2h` models one host under two panels: a bus held for one
  panel must not meet the other waiting for it.
- `test_vscreen_area` checks `write_area()` of a virtual screen of every depth
  against one pixel at a time: windows of every shape, with their bounds the
  wrong way round as well, cut into pieces that go on past the end of the
  window.

## 0.10.0 - 2026-10-30

New:

- **Outlined rectangles and rectangles with round corners:**
  `dgx_draw_rectangle()`, `dgx_draw_round_rectangle()` and
  `dgx_fill_round_rectangle()`. A corner is a quarter of the circle of
  `dgx_draw_circle()` or `dgx_solid_circle()`: a square of 2r + 1 is that
  circle pixel for pixel, and a radius of 0 is the plain rectangle. A
  radius larger than the rectangle allows is cut to (the shorter side - 1) / 2. No pixel is sent twice but where the eighths of a corner meet.
- **`GLCD5x7`**, the classic 5x7 font of the Adafruit GFX Library
  (`glcdfont.c`, BSD License), characters U+0020 to U+007E: the default font
  of Adafruit_GFX, TFT_eSPI and LovyanGFX, readable on small screens.
- **`examples/graphicstest`**, the PDQ graphics test that Adafruit_GFX,
  TFT_eSPI and LovyanGFX ship, made with DGX: the same figures, sizes,
  colors and order, timed the same way, on a CYD, a JC4827W543 or a
  JC1060P470: once on the display, and once drawn in an 8-bit virtual
  screen sent after each test. [docs/benchmarks-en.md](docs/benchmarks-en.md)
  puts its numbers beside those of the other libraries run on the same CYD,
  TFT_eSPI with an 8-bit sprite among them.

Fixed:

- **The ST77916, seen on a panel for the first time:** a round module marked
  "TFT 1.53 1.0", glass T150XV-C16-04, on an ESP32-S3 with QSPI at 40 MHz. The
  init table of `esp_lcd_st77916` shows white stripes on it, so the driver now
  has the table of a 1.5-inch glass from Arduino_GFX, with VCOMS lowered from
  0x2F to 0x28, which keeps the columns that hold bright pixels as black as
  the others; a module of another glass gives its own to `dgx_panel_init()`. With the rows going up the
  picture lay 30 rows off: the glass stays at the same addresses, and
  `dgx_panel_st77916` no longer has 390 rows of memory.

Changes a program may see:

- **A display made by `dgx_spi_init()` or `dgx_qspi_init()` keeps its SPI
  host** while it is the only display on it, from its first window on. The
  host DGX sets up is the display's: a device of the program, such as a
  touch controller or an SD card, goes on a host the program sets up, with
  `dgx_spi_init_on_bus()` or `dgx_qspi_init_on_bus()`. A device the program
  adds to a host of DGX now waits for ever for its first transfer. Another
  display of DGX on the same host takes turns with the first as before.
- **On a host of the program, a display holds the host from a window to
  the end of its drawing**, or to the end of a batch opened with
  `dgx_screen_progress_up()`. Another device of the host used from inside
  such a batch, in the same task, waits for ever; between drawings and
  batches it takes the host as before.

Faster:

- **Short SPI and QSPI transfers go by the registers of the host** while the
  display holds it, not through the SPI master driver of ESP-IDF: windows,
  commands, their parameters and pixels of up to 256 bytes. On a CYD
  (ESP32, ILI9341 on SPI at 40 MHz) the driver takes 12.3 us to send one
  byte that the wire sends in 0.2 us, and a window with its pixel is four
  such transfers; by the registers a byte takes 1 us. Longer pixels go by
  DMA through the driver, as before. The PDQ test of
  [examples/graphicstest](examples/graphicstest) on the CYD took 11.03 s and
  takes 2.88 s: pixels one by one 4.20 s -> 0.65 s, lines 4.19 s -> 0.60 s,
  outlined circles 334 ms -> 50 ms, text 123 ms -> 23 ms; fills and the
  pictures are as fast as before, as the wire was already full. On a
  JC4827W543 (ESP32-S3, NV3041A on QSPI at 40 MHz) the test took 11.87 s and
  takes 2.86 s. See [docs/benchmarks-en.md](docs/benchmarks-en.md).
- **`dgx_set_pixel()` on a display behind a bus** no longer waits for its
  pixel to be sent: the bytes go from the screen, not from the stack, and
  only the pixel before is waited for.

Inside DGX:

- `dgx_bus_protocols_t` has `hold` and `release`: a display behind a bus
  holds it from a window to the end of the drawing. The SPI and QSPI buses
  have them; the others leave them NULL.
- The SPI and QSPI buses share the code of the transfers by the registers
  (`dgx_spi_dev_direct_begin()` and the rest in `dgx_spi_esp32_priv.h`).
  They set the host with the `spi_ll_*` functions of ESP-IDF, but for the
  one field that switches the data of QSPI between one line and four.

Tests:

- `test_rectangles` checks the new rectangles against a model made from the
  midpoint circle of the textbooks, and against pixels sent twice.
- `test_spi` models the registers of the host and the holding of the bus: a
  transfer by the registers only on a held bus and a host set for it, none
  while another is under way, no change of the D/C line under one, and
  another device of the host held off while the bus is held.
  `test_hold` draws on a host of the program with a device of the program
  on it, `test_keep` on a host of DGX with a second display coming and
  going.
- `test/host/panel_streams.txt` lost the 176 waits that followed every
  pixel set alone; the bytes of every panel are the same.

## 0.9.3 - 2026-10-30

0.9.2 was not released: everything made for it comes with this version.

New:

- **`dgx_panel_init()` makes a screen of a panel from its description.**
  `dgx_panel_t` of `include/drivers/dgx_panel.h` holds what a panel of the
  MIPI display command set has: its glass and where the glass lies in the
  memory of the controller, the depths with their pixel formats, the access
  control of the upright picture, the reset, the commands that start it and
  how it is turned on. ST7735, ST7789, ILI9341, GC9A01 and NV3041A are such
  descriptions now; their constructors and other functions take the same
  arguments and send the same bytes as before. Their headers have the
  descriptions, so a module of another glass or with another table of its
  maker is a copy of one with what it has otherwise, given to
  `dgx_panel_init()`. Turned or mirrored, the window follows the glass in
  the memory, as the ST7789 of 240x240 had done on its own.
- **ST77916**, the controller of round 360x360 panels, on QSPI as a rule:
  `dgx_st77916_init()`, `dgx_st77916_orientation()` and
  `dgx_st77916_backlight()`, `CONFIG_DGX_ENABLE_ST77916`. It has the init
  table of Espressif's `esp_lcd_st77916`, takes 16 and 18 bits, and keeps
  the backlight off until the panel is black. Its memory has 390 rows for
  the 360 of the glass, which is taken as lying in the first of them, in
  the last ones when the rows go up. Built and run on the host, not yet on
  a panel.

Changes a program may see:

- **Thick lines are as wide as asked at every angle.** `dgx_draw_line_thick()`
  now draws the rectangle of the given width around the line, cut square at
  the end points, and a pixel belongs to the line when its centre lies
  inside. Before, each corner was rounded to a whole pixel on its own, and
  slanted lines came out narrower: at 45° widths 3, 4 and 5 all looked the
  same, and a 9-pixel line at 30° was 7.8 pixels wide. So slanted lines are
  now wider than in 0.9.1, by about 10 % at 25–30° and up to 1.4 times at
  45°.
  - The even-width rule is kept: the extra pixel goes to the right of the
    direction of travel. A slanted line of width 1 is now exactly
    `dgx_draw_line()`.
  - Gentle lines are filled row by row and steep ones column by column, and
    equal neighbouring runs go as one rectangle. On the CYD (ESP32, ILI9341
    on SPI at 40 MHz), averaged over 10–80°: 12-pixel segments, as in
    curves, are 19–34 % faster on the display and 13–24 % faster on a
    16-bit virtual screen; 200-pixel lines are 1–4 % faster on the display
    and 3–19 % on a virtual screen, except at exactly 45° on a virtual
    screen, which is 16–24 % slower.
  - A line whose ends lie far off the screen no longer overflows: a line of
    width 3 from (-32900, -32900) to (33100, 33100) came out 17 pixels wide.
    Only the rows on the screen are walked now.

- **`dgx_fill_rectangle()` with a negative width or height** draws to the
  left of `x` or above `y` on every screen, as displays behind a bus and DSI
  displays already did. Virtual screens and 1-bit page screens drew nothing,
  so a picture drawn in a virtual screen and the same picture drawn on the
  display could differ.

- **The SSD1351 starts upright.** The driver now sets the remap 0x74 and the
  start line 128, as Adafruit_SSD1351 and the demo of the Waveshare 1.5"
  module do. 0.9.1 set 0x64 and 0, which shows the picture flipped
  vertically on those modules, so every turn of the screen came out as a
  mirror of the turn its arguments named. To get exactly the picture of
  0.9.1, pass the other `dir_y` to `dgx_ssd1351_orientation()`: a program
  that used `(DgxScreenLeftRight, DgxScreenTopBottom, true)` because it
  looked right now wants `(DgxScreenLeftRight, DgxScreenBottomTop, true)`,
  which is `DgxOutputRotate90CCW`.

- **One display per 8-bit parallel bus.** The I80 driver of ESP-IDF does not
  keep two panels on one bus apart: a command for one panel cuts off the
  pixels still on their way to the other, and two DGX displays on one bus
  hung at their first update. `dgx_p8_init()` now refuses a display on any
  pin of a bus it has already set up, and a bus lives and dies with its one
  display. On a bus of the program, `dgx_p8_init_on_bus()` takes one DGX
  display, and the program sends to its own panels there only after
  `scr->wait_buffer(scr)`.

- **Turned text is the upright text turned around the pixel `x`, `y`.** In
  the six orientations that flip an axis (the two mirrors, 180°, both turns
  by 90° and `DgxOutputTransverse`), `dgx_font_char_to_screen()` and
  `dgx_font_string_utf8_screen()` flipped each bitmap glyph inside its own
  box but left the box where it stands upright, so glyphs of different boxes
  drifted apart: the `t` of "text" turned 90° clockwise stood 2 pixels off
  the baseline, and in a mirrored "mi" the `i` stood 8 pixels off the `m`. A
  glyph of a dot font was not flipped at all. Text in these orientations now
  lands on the other side of `x`, `y`, by about the height of the font; a
  program that placed turned text by eye has to move it back.
  `examples/screen_demo` moves its three turned labels by 7 pixels and looks
  as before.

- **Colour drivers refuse a depth they cannot set up.** ST7735, ST7789 and
  GC9A01 take 12, 16 or 18 bits, ILI9341 and SSD1351 16 or 18. Any other
  depth logs an error and returns NULL before anything is allocated or sent.
  Before, the panel ran at 16 bits while the screen packed its pixels at the
  depth it was given, and the picture was noise; only NV3041A refused.

- `dgx_ili9341_backlight()` returns `ESP_ERR_NOT_SUPPORTED` for a screen
  made without a backlight pin, as `dgx_nv3041a_backlight()` does. It used
  to set pin -1, which ESP-IDF logs as an error, and return `ESP_OK`.

- `dgx_rol_nbits()` keeps the value to its `bits` bits, as `dgx_ror_nbits()`
  does: `dgx_rol_nbits(0x81, 8, 1)` gave 0x103 instead of 0x03. It now
  exactly undoes `dgx_ror_nbits()`. `dgx_rol_bits()` and `dgx_ror_bits()`
  are the same rotations by one step; below 32 bits they left a bit above
  the pattern (`dgx_ror_bits(0x03, 8)` gave 0x181). All four are documented
  in `dgx_bits.h`.

- `dgx_hw_writer_t` no longer has `has_joint`, a field that was set and
  never read.

- **The fonts of DGX carry their notices and licences.** Every `.c` in
  `src/fonts/` now begins with the font it was made from, the copyright
  notice of its authors, its licence and what DGX changed, and
  `src/fonts/licenses/` holds the texts of the SIL Open Font License 1.1,
  the Apache License 2.0, the DejaVu fonts licence and the MIT licence of
  Cozette; the package includes them. Before, only the IBM CGA font named
  its source, and the package carried no licence text except DGX's own.
  The Terminus TTF notice is not checked against the font file.

Fixes in the buses and drivers:

- **SPI and QSPI: a piece of pixels that DMA from PSRAM fell behind on was
  not always recognised.** Its result was passed to the check in the same
  call as the function of the driver that fills it in, and C leaves the
  order of the arguments of a call open. GCC for the ESP32 and the ESP32-S3
  happened to read the result after the call; GCC on a PC read it before,
  and then the program stopped on an assertion, or, with assertions off, the
  garbled rectangle stayed on the panel and pixels from PSRAM kept going in
  place. The result is now taken first. Found by the new host test below.
- **ESP-IDF 5.2 to 5.4.** SPI and QSPI used `SPI_TRANS_DMA_USE_PSRAM` and
  `SPI_TRANS_DMA_TX_FAIL`, which the SPI driver has only from IDF 5.5, and
  the build stopped with `CONFIG_DGX_ENABLE_SPI`. Without them, pixels in
  PSRAM go through the bus buffer. The P8 bus builds with IDF 5.2, which has
  no `esp_lcd_io_i80.h`. And on an ESP32-S3 with IDF 5.2 to 5.3.1, which
  lack `SOC_LCDCAM_I80_LCD_SUPPORTED`, the P8 bus no longer drops pixels that
  come without a command, which cut short every fill or virtual screen
  longer than the bus buffer. Checked against the headers of IDF 5.3.1 and
  5.4.1; not built with those versions.
- `esp_lcd` is a public requirement of the component: a component that
  named DGX in its `REQUIRES` and included `bus/dgx_p8_esp32.h` did not
  build.
- SSD1351 on P8 with the axes swapped: every piece of pixels after the first
  landed in the wrong place, and a fill of the whole screen left most of it
  as it was. SPI was not affected.
- ST7920 with its CS tied high: `cs` may be `GPIO_NUM_NC`. Before, the
  driver set up pad -1 through the ROM and logged two GPIO errors per
  transfer, 384 lines per update of the whole panel.
- **`dgx_spi_init()` on an ESP32 above 26.7 MHz on GPIO-matrix pins.** The
  device was full duplex with the driver's dummy cycles allowed, and the
  ESP32 refuses such a device ("The clock_speed_hz should less than ..."):
  at 40 MHz on pins that are not the IOMUX pins of the host, as in the
  README's minimal example, `dgx_spi_init()` returned NULL. The device now
  has `SPI_DEVICE_NO_DUMMY`. Writes are unchanged; `read_data()` at such a
  clock may read wrong bits. Not tried on hardware.
- A `buffer_max` below 12 bytes gave pieces of 0 bytes, so pixels longer
  than the buffer went out as one transfer longer than the host takes, and
  the bus stopped on an assert. Such a buffer now sends 12-byte pieces.
- With assertions disabled (`CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_DISABLE`),
  a piece of pixels the SPI driver refused, for example for lack of memory
  to copy it, was counted as queued, and the next wait hung for good. Now
  only that piece is lost: its descriptor is free again, a 0x2C it carried
  on QSPI is held again, and the pieces before it are waited for, so a
  caller that fills the two halves of the buffer in turn never writes into
  one still in flight. With assertions enabled the bus stops as before.
- On a P4, C5 or C61 under flash encryption, or with PSRAM ECC from ESP-IDF
  6, DMA from PSRAM needs 16-byte alignment, and the SPI driver copied most
  pieces sent from PSRAM into a buffer of its own, because they started or
  ended off 16 bytes. There, pieces from PSRAM are now multiples of 48
  bytes, pixels that start off 16 bytes go through the bus buffer, and a
  last piece off 16 bytes goes without `SPI_TRANS_DMA_USE_PSRAM`, for the
  driver to copy into internal memory. The ESP32-S2 and S3 need no
  alignment and are unchanged. Not tried on hardware.
- A virtual screen sent in place from PSRAM while DMA from PSRAM fell
  behind the wire stayed garbled on the panel until it was drawn again. The
  bus then stops sending from PSRAM, and the rectangle is now sent again
  through the bus buffer. A rectangle also goes in place only when the bus
  takes its last bytes as well as its first.
- QSPI: `sync_write()`, which `wait_buffer()` calls, now keeps a held memory
  write 0x2C for the pixels that follow instead of sending it alone, so a
  window that is set and then waited for still starts with its pixels. Any
  other held command is still sent at once.
- ST7789 with `ST7789_RESOLUTION_320x240`: the panel was turned to
  landscape, but the screen reported `dir_x`, `dir_y` and `swap_xy` as
  upright. Nothing in DGX reads those fields.
- SSD1306: the init loop sends as many parameters as each command of its
  table has; it sent one for any command. Every command has one today, so
  the panel gets the same bytes.

Fixes in MIPI-DSI:

- **JD9165 and JD9365: a display whose start failed can be made again on the
  same bus.** When `esp_lcd_panel_init()` failed, the constructor returned
  NULL, but the panel with its frame buffers stayed on the bus, and the next
  call of the constructor was refused with "the bus already has a display".
  `dgx_dsi_video_start()` now lets go of all that `dgx_dsi_video_setup()`
  made, as the disposal of the bus does. Tried with the first
  `esp_lcd_panel_init()` made to fail by the linker after it had run, on
  the Guition JC1060P470 (JD9165, IDF 5.5.4) and JC8012P4A1C (JD9365, IDF
  6.1): the frame buffer of the failed start is freed and the second
  constructor makes the screen; with 0.9.1 the second one is refused. On
  the JC1060P470 the picture of that screen came out shifted along its rows,
  the end of a row at the start of the next, when the failed start had sent
  frames already; after a start that failed before its first frame it is
  right. Only such a test makes a start fail after its first frames: in
  ESP-IDF 5.5.4 to 6.1 `esp_lcd_panel_init()` of a DPI panel always
  returns `ESP_OK`.
- **Two frame buffers, where frames are counted at the buffer switch**
  (`on_frame_buf_complete`, or `on_refresh_done` below chip revision 3). The
  interrupt counts a frame a moment after the driver has taken the buffer
  for the next one. A batch finished in that moment by a task on the other
  core was taken as shown from the next frame while the display still read
  the old buffer, and the batch after it was drawn into the buffer on the
  screen; the picture could be lost. A batch finished within 0.3 ms of the
  end of a frame (`DGX_FB_FLIP_SWITCH_US`) now waits one more frame, and the
  bus counts the frame first thing in its interrupt. Found with the host
  model. On the Guition JC1060P470 (rev 1.3, IDF 5.5.4) and JC8012P4A1C
  (rev 3.2, IDF 6.1) pictures per second and frames shown are the same with
  and without it, paced, unpaced and at random times.
- A wait for the scan could end at once: when the end of a frame was due
  but not yet counted, the wait was measured from a frame earlier. A window
  written by the processor, a put by the 2D DMA or a fill by the PPA could
  then run into the rows the display was reading.
- The configuration given to `dma2d_enqueue()` lived on the stack. When
  other users of the 2D DMA, a JPEG decoder or the program's PPA, held the
  channels, the transfer started later from an interrupt through a stale
  pointer. It is kept in the bus now.
- With `CONFIG_LCD_DSI_ISR_CACHE_SAFE` or `CONFIG_DMA2D_ISR_IRAM_SAFE` but
  without `CONFIG_DMA2D_OPERATION_FUNC_IN_IRAM`, the interrupts started the
  2D DMA through functions in flash and crashed the chip during a flash
  write. The copy after the swap is off in that configuration, as at 24
  bits.
- A piece is left for the copy after the swap only when its rows start and
  end on cache lines. Otherwise a cache line shared with a neighbouring tile
  could be read before the copy and written back over it later: with the
  128-byte lines of a 512 KB L2 cache, narrower tiles, or rows such as 720
  pixels. Nothing changes for 32-pixel tiles at 16 bits with 64-byte lines.
- The interrupt that finishes a late piece reads the number of pieces before
  it marks its piece done, so it cannot start a piece of the next picture
  early.
- The bands of an 8-bit screen through a colour table are allocated with
  `MALLOC_CAP_DMA`. Under memory pressure, plain internal memory could come
  from the TCM or the LP RAM, which the 2D DMA cannot read.
- The docs and the header of `DgxDsiOneFrameAfterScan` said that every
  virtual screen put to the display is free of tearing. That holds for what
  the 2D DMA puts and for large PPA fills; a large window the processor
  writes, as on a rotated screen (the 10.1-inch panel in landscape), at 24
  bits or under an overlay layer, may tear.

Fixes in drawing:

- 1-bit page screens taller than 2048 rows: `dgx_set_pixel()`,
  `dgx_get_pixel()` and vertical lines put the pixel 2048 rows up.
- An arc from or to an angle a hair below 0°, as a float stepped down to 0
  (45 - 50 × 0.9) or `atan2f()` just under the axis gives, lost a whole
  turn: the arc became the whole ellipse and a quarter more, or nothing.
- Gauges: a range in the millions, such as bytes of PSRAM, overflowed, and a
  nearly full gauge showed empty. A negative sweep drew nothing; it now goes
  counter-clockwise. The header says that the steps go clockwise from the
  start angle.
- Texture quads on a 12-bit display behind a bus: a row of an odd number of
  pixels ended in the middle of a byte, and every row after the first of a
  window was shifted by half a byte.
- The two-panel screen with panels of one width and different heights: a
  band reaching below the shorter panel was sent to it whole, and its window
  wrapped the extra rows back over its top. Rows go to both panels side by
  side now only when the panels are the same size.
- `dgx_font_make_morph_struct()` with a bitmap glyph of 128 pixels or more,
  which `font2c` makes at large sizes: the dots were kept in 8 bits and
  flew to wrong places. When there is no memory for the dots it now returns
  NULL instead of morphing to or from an empty glyph.
- `dgx_font_make_morph_struct_destroy()` accepts NULL and a pointer to NULL,
  as the other destroy functions do. The README's pattern of make, draw,
  destroy crashed with a handwritten font, for which make returns NULL.

Faster:

- The glow of the morph renderers goes to a display behind a bus through the
  two halves of the bus buffer, as virtual screens do, so the colours of the
  next rows are made while the rows before them are on the wire. On the CYD
  (ESP32, ILI9341 on SPI at 40 MHz) a glow of 160x120 with the blur goes in
  8.53 ms instead of 10.90 ms. No memory is added: the halves are the bus
  buffer.

Inside DGX:

- `dgx_lcd_init()` counted the commands of a table in a byte and so took
  tables of 255 at most; the one of ST77916 has 219.
- A color panel given a NULL bus returns NULL, as GC9A01 did; the others
  went on with it. The log of a depth a panel does not take names the panel.
- The SPI and the QSPI bus share the code of their device and of their
  pixels, `dgx_spi_dev_t` in `src/bus/dgx_spi_esp32_priv.h`: the queue of
  two transfers, the pieces, the fallback when DMA from PSRAM falls behind,
  adding the device and disposing of it. The two buses differ only in what a
  transfer of pixels carries before them. The bus of an SPI display takes
  80 bytes less of DMA-capable memory, 208 instead of 288: seven fields that
  were written and never read are gone, and so is the configuration of the
  device kept after the device was added. The code of the two buses is
  about 0.9 KB smaller.
- The SPI bus polls its own commands and parameters of 4 bytes at most;
  `screen_bus.c` no longer has a path of its own for the window of an SPI
  display. Every short command on the bus is polled now, those of the init
  table of a driver too. A window goes through the bus like that of any
  other display and costs about 0.8 us more on the CYD: single pixels, short
  lines, small rectangles and text are 0.7 to 1 % slower there; fills and
  whole frames are as fast as before. On the JC4827W543 (ESP32-S3, NV3041A
  on QSPI at 40 MHz) nothing is slower.
- The buffer of an SPI or QSPI display is as long as makes the start of its
  pieces cost 5 % of the time on the wire, not 6 %: at 40 MHz 4736 bytes
  instead of 4000 on SPI, 736 more of internal memory, and 18992 instead of
  15632 on QSPI. Fills and whole frames are 0.3 % faster on the CYD and 0.4
  to 0.7 % on the JC4827W543; small drawing is as before. The glow of
  160x120 on the JC4827W543 is 2.3 % slower: its colors take the processor
  longer than the wire takes them, and the last half of the buffer, which
  goes alone, is longer.
- Pixels go into the window of a display behind a bus one way, through the
  halves of `src/vscreen/dgx_halves_priv.h`: virtual screens put on a
  display, turned or not, the glow, and the two panels of
  `dgx_vscreen_2h_init()`, which are now fed through the halves of their own
  buffers, a row to one and a row to the other. The two-panel screen keeps a
  `dgx_vscreen_t` inside it instead of a copy of its fields, so a field
  added to `dgx_vscreen_t` can no longer move its own fields.

Examples and tools:

- The examples name `jef-sure/dgx` in `main/idf_component.yml` with an
  `override_path` to the repository, instead of `EXTRA_COMPONENT_DIRS`. A
  project made from an example in the ESP Component Registry had no DGX at
  all; now it takes DGX from the Registry. ESP-IDF 6 warns that the component
  name differs from the directory unless the checkout is called `dgx`.
- `arduino_demo` and `fonts_demo` use the pins of the CYD: SPI2, MOSI 13,
  MISO 12, SCLK 14, CS 15, DC 2, backlight 21, no reset line. They had a
  generic wiring whose pins go to the SD card slot of a CYD: the backlight
  came on and the screen stayed dark.
- Font editor: Save .c is again byte for byte what `font2c` makes (the
  average width is rounded as `%f` rounds it); a font of
  `DGX_FONT_BITMAP_STREAM` is saved as a stream, where every glyph came out
  garbled; a metric field takes whole numbers only, where an empty one gave
  a .c that did not compile; a second patch read keeps what the first had
  for fonts and glyphs the file lacks; Save from the keyboard saves the
  current state.
- Fonts made at build time: a font file that a need names with `SOURCE`, or
  that a line of a list names, may be any font FreeType reads, a BDF at a
  size it has. `dgx_fonts.py` accepted only TTF, OTF and TTC files and
  stopped the build. `fonts-used.txt` gives the COPYRIGHT, FONT_VERSION and
  NOTICE properties of a BDF.
- `font2c` stops when a bitmap-only font lacks the requested size and lists
  the sizes it has. It used to make the font at its own size under the name
  of the requested one: a 20 px BDF asked for at 12 came out as
  `TestbdfRegular12.c` with 20 px glyphs.
- The fonts are made again when a list given to `dgx_font_list()` changes,
  which is now a configure dependency, and, with CMake 3.20 or later, when a
  face found by fontconfig or the rules changes: `dgx_fonts.py build
--depfile` lists every file the fonts were made from. A newly installed
  face is picked up once the rules file is touched.
- `font2c -jo` handles paths of any length. An output path over 297
  characters gave the C file and the header the same truncated name, so the
  header overwrote the C file; a list in a directory with a path over 1024
  characters read its relative paths from the current directory. It also no
  longer calls `memcpy()` with a null source for a list without `-P`.
- `font2c` on Windows accepts drive paths and backslashes, as `dgx_fonts.py`
  passes them there; `-o C:\...\dgx_fonts` was refused, so no font could be
  made at build time on Windows. Checked with and without `_WIN32` on Linux,
  not on Windows.
- `src/fontscan.py` and `src/fonts/fonts.txt` are removed; nothing read
  them.
- Host tests: `test_spi` runs the SPI and QSPI buses against a model of the
  ESP-IDF SPI master driver, with variants for assertions off
  (`test_spi_ndebug`) and for a P4 under flash encryption (`test_spi_p4`);
  `test_st7789` checks the MADCTL of every orientation, and
  `test_vscreen_2h` the two-panel screen. `test/host` builds with gcc unless
  `CC` is given; `CC ?= gcc` had no effect, since make defines `CC` itself.
- README: measurements moved out to CHANGES and the docs; how evenly
  pictures arrive with the two ways of drawing from several tasks is now in
  `docs/dsi-usage-en.md`.
- README: the minimal example uses `SPI3_HOST`, which owns pins 23, 19, 18
  and 5. On `SPI2_HOST` they went through the GPIO matrix, where an ESP32
  refuses a full-duplex device above 26.67 MHz, so `dgx_spi_init()` returned
  NULL at the 40 MHz of the example.
- README: three places said that a driver pulls in its transport. It does
  not, it depends on one: in `sdkconfig.defaults` a driver option without its
  transport is silently dropped, and the link fails.
- README and `font2c/README.md` no longer ask to rerun CMake configure after
  a font file is added or removed: the glob has `CONFIGURE_DEPENDS`. The
  mirrored texture of the README recipe spans 64 by 24 pixels, as the
  texture does, not 65 by 25.
- `test_panel_streams` records what every color driver sends, through a bus
  that takes it all in order: commands and parameters byte by byte, pixels
  by their bits and a sum of their bytes, and the levels of its pins and
  its waits. Each driver is made at every depth it takes, turned to the
  eight orientations, and draws in each. The record must be
  `test/host/panel_streams.txt`, made from the drivers before they were
  moved onto `dgx_panel_init()`; the five send the same bytes since.
- `test_spi`: DMA from PSRAM falling behind in the middle of a virtual
  screen sent in place, which must then come out right through the halves
  and turn sending from PSRAM off; and no transfer of 4 bytes or less queued
  instead of polled. The SPI tests no longer build `screen_bus.c`
  themselves.
- `make -C test/fonts` reads and writes fonts with the code of the font
  editor when node is installed: a font `font2c` makes comes back from the
  editor byte for byte, and so does a stream the editor writes of it, which
  `dgx_fonts.py` must read as the editor does; the editor and `dgx_fonts.py`
  read the same glyphs from every bitmap font of DGX.

## 0.9.1 - 2026-10-29

- A QSPI display is back on the chip select of the SPI hardware, as in
  0.8.3, and every piece of pixels after the first carries 0x3C again. The
  chip select is now held one clock before the first edge and two after the
  last. The NV3041A asks for 10 and 30 ns (TCSS and TCSH, section 8.3.2 of
  its datasheet), and with those fields at 0 the hardware gave about half a
  clock, 12 ns at 40 MHz.
  - 0.9.0 drove the chip select as a GPIO and held it low over a whole
    window, because the NV3041A seemed to reject 0x3C after the chip select
    rises. That was never tested apart from the short hold. With the hold
    fixed, the panel takes 0x3C: on the board, a window written in 89 pieces
    of odd lengths came out exact.
  - The held chip select had two faults, found by reading the code, not
    seen on a board. On a host DGX set up, a transfer of another device
    between two pieces would go into the panel. And a window left
    unfinished, as a rotated sprite whose bottom corner is off the screen
    leaves it, kept the chip select low; on a host of the program it also
    kept the host locked, so a read from an SD card on that host by the same
    task would wait forever.
  - The member `end_pixels` of `dgx_bus_protocols_t`, added in 0.9.0 for the
    held chip select, is removed.
  - The stray pixels of the Guition JC4827W543 come as often as before.

- `dgx_spi_init_with()`, `dgx_spi_init_on_bus_with()`, `dgx_qspi_init_with()`
  and `dgx_qspi_init_on_bus_with()` take the choices of the program in a
  `dgx_spi_options_t`, NULL for the defaults. The first is `buffer_max`, the
  longest the buffer of the display may be. The buffer is internal memory
  that DMA reaches, on every chip: the heap does not give PSRAM for
  `MALLOC_CAP_DMA` even where DMA reaches it. DGX makes it as long as the
  clock asks, about 16000 bytes for QSPI at 40 MHz and up to 32000. A
  program that needs the memory more sets less, below the 4000 bytes DGX
  takes at least too. The buffer is never longer than that: DGX cuts it
  down to a multiple of 16 bytes. A shorter buffer means more pieces:
  - on the Guition JC4827W543, QSPI at 40 MHz, a whole frame of 480x272
    through the copy took 14.48 ms with 8000 bytes, 13.88 ms with the 15640
    DGX picked then (15632 now) and 13.67 ms with 32000; a fill of the
    whole screen took 13.75, 13.45 and 13.33 ms;
  - on the CYD, SPI at 40 MHz, a frame of 320x240 took 34.59 ms with 2000
    bytes and 32.05 ms with the 4000 DGX picks; a fill took 31.99 and
    31.39 ms.

  The fills were timed before they sent their leftover first (below).

- A virtual screen goes to an SPI or QSPI display straight from its memory,
  with nothing copied, when its rows can go as they lie: the same depth as
  the display, not turned or scaled, no overlay layer, and whole rows of it
  or a single row, so that the rows lie one after another. The bus decides
  by the address: internal memory its DMA reaches, from a whole word, or
  PSRAM on a chip whose DMA reaches PSRAM, with `SPI_TRANS_DMA_USE_PSRAM`.
  Anything else goes through the halves of the bus buffer as before.
  - DMA from PSRAM shares PSRAM with the CPU and can fall behind the wire.
    On the Guition JC4827W543, an ESP32-S3 with octal PSRAM at 80 MHz, it
    fell behind on the first frame at 40 MHz on four lines, and kept up at
    26.7 MHz and below, also with the other core writing PSRAM all the
    time. So a bus whose wire is faster than 26.7 MHz on four lines sends
    pixels from PSRAM through the copy. If DMA from PSRAM falls behind
    anyway, the bus logs it once and copies from then on; before, any
    failed transfer stopped the program on an assert.
  - A whole frame of 480x272 from PSRAM on that board: 13.89 ms through the
    copy at 40 MHz, with 59 % of the sending core free; 20.35 ms in place at
    26.7 MHz, with 92 % free, where the copy took 20.81 ms with 68 % free.
    All the numbers are in [docs/nv3041a-en.md](docs/nv3041a-en.md).
  - The bus interface gets `sends_from`, which answers whether the bus
    sends pixels at an address where they lie.

- `font2c` no longer misreads a face that has bitmaps of its own. Asked for
  a size at which the face has an embedded bitmap, FreeType returns that
  bitmap at 1 bit per pixel, and above 16 px `font2c` read it as 8 bits per
  pixel: the glyphs came out as garbage and the reads ran past the end of
  the bitmap. Terminus TTF has such bitmaps at 18 to 32 px. The bitmap is
  now read by its pixel mode, so a face's own bitmaps are taken as they are,
  as they already were at 16 px and below. A glyph whose bitmap is neither
  1 nor 8 bits per pixel is left out with a message. Fonts without embedded
  bitmaps come out byte for byte as before.

- `write_area()` of a display on SPI takes a buffer longer than the bus
  buffer: the bus sends it in pieces of the bus buffer. Before, a buffer
  longer than the host's `max_transfer_sz` made the IDF driver refuse the
  transfer, and the bus stopped on an assert. Nothing in DGX sends such a
  buffer; a program with a whole frame in hand may. The QSPI bus does the
  same, now that the screen no longer cuts the pixels of a QSPI display.

- A virtual screen sent to a display, the glow of a morph and the
  two-panel screen wait for the bus buffer before they set the window, not
  after. On a QSPI display waiting after the window sent the memory write
  command alone, ahead of the pixels: one transfer more per picture.

- A fill on a display behind a bus, and a virtual screen sent through the
  halves of the bus buffer, send what is left over after whole pieces
  first: the bus starts once that much is filled or copied, and the pieces
  are as many. A leftover that does not end on a whole byte stays last. A
  whole frame usually has no leftover and goes as before. In µs per call,
  leftover last and first, on the Guition JC4827W543 (QSPI at 40 MHz,
  buffer 15632 bytes) and on the CYD (SPI at 40 MHz, 4000 bytes):
  - a fill of the whole screen: 13449.5 and 13439.8; 31383.7 and 31378.5;
  - a fill of 480x35 and of 320x26: 1792.1 and 1764.1; 3449.2 and 3442.4;
  - a part of a virtual screen, 460x100 and 300x100, through the copy:
    5003.6 and 4941.2; 12582.6 and 12579.2; mirrored: 5094.1 and 5029.8;
    12600.8 and 12585.4.

  Why it is never slower for a fill, and when it could be for a virtual
  screen, is in [docs/first-piece-en.md](docs/first-piece-en.md).

- A fill of 12-bit pixels on a display behind a bus whose buffer holds an
  odd number of pixels sent half a pixel too many with every buffer, and
  the colors after it came out wrong. A buffer sent more than once now ends
  on a whole byte. ST7789, ST7735 and GC9A01 take 12-bit pixels. Whether it
  showed depends on the length of the buffer, which follows the clock and
  now `buffer_max`. 0.9.0 has it too; a new host test found it.

- A QSPI bus that DGX sets up marks the data4 to data7 pins as unused (-1).
  Under ESP-IDF 6.0 and 6.1, a quad bus routed through the GPIO matrix is
  handled as an octal one, and with those pins left at 0 the SPI driver
  connected its data4 to data7 outputs to GPIO 0, logging "GPIO 0 is
  conflict with others" three times. On the Guition JC4827W543, GPIO 0 is
  the TE line of the panel. ESP-IDF 5.5 is not affected.

- [docs/nv3041a-en.md](docs/nv3041a-en.md) ([Russian](docs/nv3041a-ru.md))
  is now a note on the whole panel of the Guition JC4827W543, not only its
  stray pixels: setting it up with whole frames, how it takes commands and
  pixels, what its start needs, the bus clock, the TE line, the other parts
  of the board, the GPIO0 issue of ESP-IDF 6, and how DGX got here.

- The font editor saves one patch for a whole `.c` file, with a part for
  each font that has changes. Before, a file of several fonts made by
  `font2c -jo` needed a patch per font, saved one at a time. A patch read
  into the editor gives each part to the font it names and keeps the parts
  for fonts the file does not have. The patch format is now version 3: a
  list of parts under `"fonts"`, each with the `"font"`, `"size"` and
  `"glyphs"` of a version 2 patch. `font2c` reads versions 1 to 3, so older
  patches work as before.
  - `font2c` gives each font the part of the patch that names it. With `-P`,
    and for fonts made at build time, it finds the patch of a font by what
    the patch holds, not only by its file name: any `.patch.json` in the
    directory with a part for the font. Two such patches in one directory
    stop the run, and both are named.
  - In 0.9.0, once a patch had been read for one font of a file, the editor
    offered to save the patch of any other font under the name of the patch
    read.
  - A JSON error from `font2c` names the file.

- The font editor fits the metrics of glyphs to their pixels. `Fit to
pixels` trims the empty rows and columns of a glyph, its pixels staying
  where they are, and sets its advance so that the glyph keeps its gap
  before the next glyph: the gap it had before it was changed, which the
  patch remembers as `rightGap`, or the one an advance typed in left.
  Digits keep their advance, so that numbers stay in columns. `Fit changed
glyphs`, beside the button that saves the patch, does the same for every
  changed glyph of the file whose metrics do not fit, tells how many there
  are, and is undone with one Undo.

- `LiberationSansRegular12` is made again with
  `src/fonts/LiberationSansRegular12.patch.json`: 85 glyphs redrawn by hand,
  Latin and Cyrillic letters, digits and signs that came out uneven at
  12 px. Most keep the advance FreeType gave them. Where a letter became
  wider or narrower, its advance or its place was set so that it does not
  run into its neighbours: `l`, `«` and `»` take 1 px more, `r` 2 px, `z`
  1 px, so that its top bar, now as wide as the letter, does not meet `y`,
  `t` and `v`; `Ж`, `ж`, `З` and `з` take 1 px less; `Э`, `э`, `ф`, `ю`,
  `я`, `s` and `0` keep their advance with the room they gained, `0` so
  that the digits stay one width. `(` and `)` sit 1 px higher. The other 519
  glyphs are as they were.

- `DroidSansRegular9` has its advances fitted to the 75 glyphs fixed by
  hand. When those glyphs were redrawn their advances were left as they
  were, so 22 of them stood too close to the next letter or too far from
  it: `' , - ; l r v x х` touched it, `+ D G H M O Q U W` left a gap of 2
  or 3 px. Each now has a gap of 1 px, the usual one of the font; `&`, `{`
  and `}` had 0 px and `1` had 2 px.

- The font editor shows the glyph edited on its line. The grid goes on
  around the glyph's own cells over the whole height of the font, with
  rulers of the columns from the pen and the rows from the baseline, blue
  lines at the pen and at the advance and the baseline row underlined, so
  the offsets and the gaps on both sides are seen. The letters set before
  and after it, `n`, `H`, `н`, `Н` or `0` by its alphabet and case or any
  typed in, are drawn in grey, red where they touch it. Under the metrics,
  `Meets` lists the letters the glyph touches on each side, side by side or
  at a corner, in red those it did not touch when the .c was read; a letter
  clicked there is set beside it in the grid.

- The font editor is laid out anew. The files are on the left of the top
  bar: open a .c, open a patch, save the patch (the main button), save the
  .c. The tools and the moves of the pixels are over the grid, the
  metrics beside it in short fields. The glyphs
  of the font are tiles with the character and its code, the changed ones
  in yellow, all or the changed ones only; a file of several fonts has a
  tab for each. Notes on a patch read are no longer shown as errors, and
  the grid starts at a cell size that suits the height of the font.

- Six fonts of DGX made before 0.9.0, `DejaVuSansBook32`,
  `IBMCGALight8x16Light8x1616`, `IBMPlexMonoMedium28`,
  `LiberationSansRegular12`, `TerminusTTFMedium12` and
  `WeatherIconsRegular27`, now carry the comment that names the font and
  its size, as `font2c` writes it. Without it the font editor could not tell
  which font such a file holds, and the patches it saved for them did not
  name the font. The glyphs are unchanged. `WeatherDotView25` was not made
  by `font2c` from a face and has no such name. The editor now warns
  plainly when a .c does not name its font.

- The origin of `IBMCGALight8x16Light8x1616` is found. It is "IBM CGA
  Light 8x16", `icl8x16u.bdf` of the IBM fonts of farsil
  (github.com/farsil/ibmfonts), turned into a TTF and made at 16 px; the
  current `font2c` makes the same 782 glyphs from that TTF. Its license is
  Creative Commons Attribution-ShareAlike 4.0, which `src/fonts/README.md`
  and so `fonts-used.txt` now give instead of "unknown", and the .c names
  the author, the license and what was changed at its top. The family
  recorded for it is now "IBM CGA Light 8x16"; a `deny "IBM CGA*"` in the
  rules still keeps it out.

- The .c the font editor saves is byte for byte the one `font2c` makes from
  the same glyphs. Before, the rows of each glyph's comment ran together on
  one line, the names of the glyphs were lost, and in a file of several
  fonts the comment before each font after the first was dropped.

- [docs/first-piece-en.md](docs/first-piece-en.md)
  ([Russian](docs/first-piece-ru.md)): a short start cut off the first
  piece of pixels, so that the wire starts sooner, was tried for virtual
  screens and fills and measured on the CYD and the Guition JC4827W543. It
  added one piece, gained at most 0.1 ms a frame, lost 9 µs on the CYD, and
  where it pays depends on the speed of the CPU and its memory, so DGX does
  without it. Fills and virtual screens sent through the halves send their
  leftover first instead.

- The font editor loads Vue 3.5.44, pinned like Pinia and Bootstrap, instead
  of whatever 3.x unpkg serves that day.

## 0.9.0 - 2026-10-28

One call breaks: `dgx_st7789_init()` takes the panel as a fifth argument,
for the 240x320 panels the driver did not know before. Bitmap fonts get a
font editor and patches that keep glyphs fixed by hand when a font is made
again, `DroidSansRegular9` is fixed this way for small panels with large
pixels, and a new pixel font, `CozetteRegular13`, has Cyrillic. A QSPI
display gets all the pixels of a window in one selection of the chip.

- `dgx_st7789_init()` takes the panel as a fifth argument, of the new type
  `st7789_resolution_t`: `ST7789_RESOLUTION_240x240`, the only panel it
  drove before, `ST7789_RESOLUTION_240x320`, or `ST7789_RESOLUTION_320x240`,
  the same panel turned to landscape. A program written for 0.8 adds
  `ST7789_RESOLUTION_240x240` to the call. On a 240x320 panel,
  `dgx_st7789_orientation()` with the axes swapped makes the screen 320x240,
  and without them 240x320 again. An unknown resolution gives NULL. Not yet
  tried on a 240x320 panel.

- A new font of DGX, `CozetteRegular13` (`fonts/CozetteRegular13.h`): the
  Cozette bitmap font, drawn pixel by pixel at 13 px, so it stays crisp
  on panels with few, large pixels, where a vector font scaled down to
  9 or 12 px does not. It has ASCII, Latin-1 and Cyrillic, dashes, quotes,
  € and №, under the MIT License. Its Nerd Font icons are left out; a
  program that wants them makes the font from `cozette.bdf` itself.
  `DroidSansRegular9` stays as it is.

- A font editor, `font-editor/index.html`, for the bitmap fonts `font2c`
  makes: it opens a `.c`, lets you redraw glyphs pixel by pixel and change
  their size, advance and offsets, and saves the fixes as a patch,
  `<name>.patch.json`. `font2c -p <patch>` applies a patch, and `-P <dir>`
  looks for one by the name of the font; every glyph of the patch replaces
  the rendered glyph whole, so the fixes survive when the font is made again.
  A patch records the font and the size it was made for, and `font2c`
  refuses it for any other. The `.c` files `font2c` writes now begin with a
  comment naming the font, which the editor reads for that.

- Fonts made at build time pick up their patches automatically: the one a
  need names with the new `PATCH` keyword (`patch` in a needs file), or else
  `<name>.patch.json` next to the CMakeLists or needs file that declares the
  need, next to its `SOURCE` file, or in `src/fonts/` of DGX. Adding or
  changing a patch there rebuilds the fonts. See "Glyphs fixed by hand" in
  docs/fonts-en.md.

- `font2c` renders bitmap fonts larger than 16 px with FreeType's hinted
  anti-aliased renderer, keeps the pixels with at least 43% coverage and
  crops each glyph to them. The bilevel renderer it used before merged the
  stems of small letters into blobs at those sizes (the arches of an `m` in
  Noto Mono at 28 px) and doubled the crossbar of an `e`. At 16 px and below
  fonts are still rendered bilevel, because its dropout control keeps every
  stem. `NotoMonoRegular28` is made again this way. `DejaVuSansBook32`,
  `IBMPlexMonoMedium28` and `WeatherIconsRegular27` are left as they were;
  made again, they would change too.

- `DroidSansRegular9` is made again from DroidSans.ttf 1.00 with
  `src/fonts/DroidSansRegular9.patch.json`, 75 glyphs fixed by hand for small
  displays with large pixels. It has the same 702 characters as before. 106
  accented letters that are not in the patch differ from 0.8.3 by 1 to 9
  pixels each, mostly an accent moved by a pixel, with the same advances:
  the Droid Sans file 0.8.3 was made from is not available, and this copy
  places its composite glyphs differently.

- A QSPI display gets all the pixels of a window in one selection of the
  chip, as the maker of the Guition JC4827W543 sends them: the window and
  the command that writes memory once, then the pixels in pieces with no
  opcode or address of their own, the chip select held low between them.
  0.8.2 and 0.8.3 sent every piece after the first in a selection of its
  own with 0x3C, the continuing write of the MIPI DCS, and the NV3041A does
  not take that: stripes of stray pixels came at the start of a window. The
  bus now drives the chip select itself, as a GPIO (the pin passed to
  `dgx_qspi_init()` as before); on a host the program shares with other
  devices, it holds the host while the chip select is low. A display learns
  which piece ends a window from the size of the window, so no caller has to
  say it; a bus that holds its chip select gets the new optional member
  `end_pixels` of `dgx_bus_protocols_t`, NULL in every other bus. Checked
  by the host tests `test_frame_to_panel` and `test_life_panel` and on the
  board.

- Known: the NV3041A of the Guition JC4827W543 now and then writes a pair
  of pixels just outside a window, and on a picture updated in small windows
  they stay behind as dots. The commands and pixels DGX sends are right, and
  the maker's own driver shows the same fault; sending whole frames from a
  virtual screen hides it. The measurements, what did not help, and how to
  turn on the TE line of that panel: [docs/nv3041a-en.md](docs/nv3041a-en.md)
  ([Russian](docs/nv3041a-ru.md)).

- A note on 0.8.3: a host that DGX sets up now takes transfers of up to
  32000 bytes, and for that the SPI driver of ESP-IDF keeps more DMA
  descriptors. A display on such a host takes 160 bytes more of internal
  memory than on 0.8.2, as measured on an ESP32 with an ILI9341 on SPI at
  40 MHz, though its buffer is still 4000 bytes there. On that display a
  full screen is filled in 31.4 ms instead of 32.0 ms, where the wire alone
  needs 30.7 ms.

- The panel of the Guition JC4827W543 is IPS, and its true colors need
  inversion on: `dgx_nv3041a_init()` now sends `INVON` after `SLPOUT`,
  where 0.8.2 sent `INVOFF`. `SLPOUT` reloads the maker's defaults into the
  registers during its 120 ms, so the command has to come after it, and
  display commands take effect from the next frame, about 17 ms at 60 Hz.
  Checked by eye on the board.

- MADCTL, which turns the picture and swaps red with blue, was written once
  inside the maker's page before `SLPOUT`: the reload took it away, and the
  orientation the caller asked for never reached the running panel. It goes
  after `SLPOUT` now, after `INVON`, and the display waits 100 ms after
  `DISPON`, as the maker's demo does. The whole of the first table before
  `SLPOUT` is left as the maker sends it.

- The halves of the buffer a virtual screen is sent through are cut at a
  multiple of the row length and of 4 bytes at once. The SPI DMA of the
  ESP32 takes an address and a length of a multiple of 4 bytes; a piece
  that is not, the IDF driver copies into a buffer of its own
  (`setup_priv_desc`), a hidden memcpy of up to half the buffer per piece.
  A row of an odd number of 16-bit pixels is 2 mod 4 bytes, so an odd-width
  window was copied on every piece. A half too small for that many rows is
  cut at rows only, as it was. Checked by the host test `test_region`.

## 0.8.3 - 2026-10-23

Displays on SPI and QSPI send their pixels in longer pieces when the bus is
fast, and a filled rectangle no longer waits for every piece. Nothing
breaks.

- Every piece of pixels costs the same time to start, about 25 µs on an
  ESP32-S3, however long it is. So the buffer of a display now follows the
  clock the display has really got: a virtual screen goes in halves of the
  buffer, and a half is as long as makes that cost 6 % of the time, about
  390 µs on the wire. The buffer is 4000 bytes at least, as before, and
  32000 at most: 4000 bytes on SPI at 40 MHz, so nothing changes there,
  8000 at 80 MHz, about 16000 on QSPI at 40 MHz. On the Guition JC4827W543
  at 40 MHz a virtual screen of 480x272 now goes to the display in 13.9 ms
  instead of 15.8 ms, where the wire alone needs 13.1 ms.
- A host DGX sets up takes transfers of up to 32000 bytes. On a host of the
  program the buffer is no longer than its `max_transfer_sz`; give it 16000
  bytes for QSPI at 40 MHz for the full speed.
- `dgx_fill_rectangle()` on a display with a bus no longer waits after every
  piece: they all come from one buffer of the same pixels, so the next one
  goes into the queue right behind the one on its way. A full screen of the
  JC4827W543 at 40 MHz is filled in 13.45 ms instead of 15.3 ms.

## 0.8.2 - 2026-10-23

A QSPI bus and a driver for the NV3041A, the 480x272 controller of the
4.3-inch panel on the Guition JC4827W543 (ESP32-S3). Nothing breaks. The
driver was checked by eye on that board, with `dgx_qspi_init()`;
`dgx_qspi_init_on_bus()` and a host shared with an SPI display were only
built.

- `dgx_qspi_init()` puts a QSPI panel on an SPI host: commands and their
  parameters go on one line, pixels on four, and there is no D/C line.
  `dgx_qspi_init_on_bus()` puts it on a host that the program has set up
  with four data lines. A host that DGX sets up is shared by its SPI and QSPI
  displays, as SPI hosts were before; a display with one data line can join
  a host set up for four. `DGX_BUS_QSPI` is a new bus type. A picture goes in
  pieces of up to 4000 bytes, each continuing where the previous one ended,
  so the chip select is not held between them.
- `dgx_nv3041a_init()`, `dgx_nv3041a_orientation()` and
  `dgx_nv3041a_backlight()`, enabled by `CONFIG_DGX_ENABLE_NV3041A`. The
  init commands are those of the board maker's demos, with one difference:
  the panel needs `INVOFF` after a software reset, or the colors come out
  inverted, while the demos send `INVON`. The backlight stays off until the
  panel memory has been cleared. Only 16-bit color is supported. On that
  board 40 MHz gives a clean picture, with the whole screen filled in
  15.3 ms; 80 MHz garbles it.

## 0.8.1 - 2026-10-22

A glyph morphed into another dot by dot, as `dgx_font_make_morph_struct()`
plans it, is now drawn by DGX itself, with the same renderers as the morph of
dot matrices, and the dot sprite draws into 8-bit screens as well. Nothing
breaks: the structure of such a morph gains one field. The new drawing was
checked by host tests and built for the ESP32, not yet watched on a display.

- `dgx_morph_symbol_draw()` draws a morph made by
  `dgx_font_make_morph_struct()`, where dot i of one glyph flies to dot i of
  the other, with the renderers of the morphing framework: the glow, the
  sprite or a callback of your own. A dot is emitted at its middle, as
  `dgx_morph_draw()` emits it. A glyph that comes out of nothing lights up,
  and one that turns into nothing goes out. Dots that land on one pixel are
  emitted once. Before, every program drew such a morph by itself, and one
  that added the dots up drew a fat dot where the dots that one glyph has
  more than the other meet, for example at the end of the "2" after a "0" in
  `CasusDotView`.
- `dgx_font_symbol_morph_t` has a new field, `scale`: the size of a dot, as
  passed to `dgx_font_make_morph_struct()`.
- The dot sprite, `dgx_morph_sprite_*`, also draws into an 8-bit virtual
  screen. There it puts the brightness itself, or the value of its LUT for
  it, to be turned into colors later by `dgx_vscreen8_to_screen16()`.
- A font added to `src/fonts` is now built without a separate configure
  step: the source list of the fonts is globbed with `CONFIGURE_DEPENDS`.
- The README now says that the init tables of the panel drivers are not
  locked either: create screens from one task, as with the bus backends.
- `src/fonts/README.md` records two more origins: `CasusDotView` was drawn
  for DGX (MIT), and `WeatherDotView25` is derived from Weather Icons
  (SIL Open Font License 1.1). The origin and license of
  `IBMCGALight8x16Light8x1616` are unknown, so the claim of 0.8.0 that
  every font DGX ships has a free license does not hold for it.

## 0.8.0 - 2026-10-22

This release removes two fonts, `ArialRegular12()` and
`VerdanaRegular32()`: a program that uses them switches to
`LiberationSansRegular12()` and `DejaVuSansBook32()`. Displays can now share
a bus with other devices, DGX builds on a PC from one Makefile include, and a
README recipe covers Arduino sketches. The new bus constructors and the
Arduino sketch were built, not tried on hardware.

- **Breaking: Arial and Verdana are gone from DGX.** `ArialRegular12()` and
  `VerdanaRegular32()` were bitmaps rendered from Microsoft's Core fonts,
  which are not under a free license; they and their headers are removed so
  that every font DGX ships has a free license.
  `LiberationSansRegular12()` takes the place of the first: Liberation Sans
  has the metrics of Arial, and the font has the same characters, except
  Arabic, which Liberation Sans lacks. `DejaVuSansBook32()` takes the place of
  the second: the same characters, U+0020 to U+007E, two pixels shorter
  (`yAdvance` 37 instead of 39). Both fonts are under free licenses. A program
  that still wants Arial or Verdana declares a need for it and renders it on
  its own build machine, under its own license. The demos, the README and the
  pictures of the README use the new fonts.
- **Fonts and their licenses.** DGX does not judge the licenses of the fonts
  a program asks for; it now shows them and lets the program refuse them.
  - Each build of the fonts writes `build/dgx_fonts/fonts-used.txt`: every
    font of the program, the file it came from, what that file says about its
    copyright and license, and which needs and lists use it. The configure
    step and the build print its path, and `dgx_fonts.h` points to it.
  - A `deny` in the program's rules now applies to every font, not only to
    the faces the rules pick: a need or a list that names a denied font
    exactly (`POSTSCRIPT`, `SOURCE`, `DGX`, `FILE`, a list) stops the build,
    and the message names the request and the rule. No other face is put in
    its place.
  - `strict` in the rules admits only the fonts the `allow` lines name, however
    they are asked for. It is off unless the rules say so.
  - Rules with only `deny` lines and no `source` are accepted when no need
    has its face picked by the rules.
  - `src/fonts/README.md` records what each font of DGX was made from and
    under what license.
- **DGX built on a PC.** `host/dgx_host.mk` gives a Makefile the
  platform-independent sources of DGX and the flags to build them:
  `DGX_HOST_SRCS`, also in groups (`DGX_HOST_SRCS_SCREEN`, `_DRAW`,
  `_VSCREEN`, `_TEXT`, `_MORPH`, `_FB`, `_FONTS`), `DGX_HOST_CPPFLAGS`,
  `DGX_HOST_CFLAGS`, `DGX_HOST_LDLIBS` and `DGX_HOST_DIR`. The ESP-IDF stubs
  moved from `test/host/stubs` to `host/stubs`, and the package declares the
  directory. The host tests use the file themselves, so the list cannot fall
  behind the sources.
- **`dgx_vscreen_to_argb8888()`** reads a rectangle of a screen as
  0xAARRGGBB colors, the layout of `SDL_PIXELFORMAT_ARGB8888`, for a window
  on a PC: any depth of a virtual screen, an 8-bit one through an RGB565
  table or as grey, and any other screen that gives its pixels back. Covered
  by the host test `test_argb`.
- **C++ and Arduino.** A new README recipe, "An Arduino sketch", and the
  example `examples/arduino_demo` show DGX in a sketch built as an ESP-IDF
  project with Arduino as a component, including a display on the I2C bus of
  `Wire`. Every public header now compiles on its own in C and in C++:
  - `dgx_screen_with_bus.h` is wrapped in `extern "C"` like the others;
  - `drivers/st7789.h` includes `driver/gpio.h` for `gpio_num_t`;
  - `bus/dgx_spi_esp32.h` no longer includes `hal/gpio_ll.h`, which it did
    not need and which gave C++ warnings on the ESP32-P4.
- **A display on a bus shared with other devices.** `dgx_i2c_init_on_bus()`,
  `dgx_spi_init_on_bus()` and `dgx_p8_init_on_bus()` put a display on an I2C
  master bus, an SPI host or an I80 bus the program has set up and owns, with
  a touch controller, a clock chip or an SD card on it. DGX adds its device
  and removes it on dispose, and never releases the bus itself.
- **Several displays on a bus of DGX.** `dgx_i2c_init()`, `dgx_spi_init()`
  and `dgx_p8_init()` used to set up the bus for each display, so a second
  display on the same port, host or pins failed, and disposing of one
  display released a bus other devices might still use. Displays on the same
  port, host or pins now share one bus, which must be named with the same
  pins; it is released with the last of them, and kept while the program has
  devices of its own on it.
- **I2C probe.** Both I2C constructors probe the address and fail when no
  device answers, instead of logging an error at every transfer.
- **Fonts made at build time, the last small points of the audit.**
  - A need with `POSTSCRIPT` or `SOURCE` and also `MONO` or `FAMILY` is an
    error; the last two used to be ignored in silence.
  - `-t` in a line of a `font2c -jo` list is refused: it advises on what
    `-x` would change, and a list changes nothing. It used to be accepted and
    ignored.
  - font2c writes its `.h` files aside and renames them when complete, as it
    does the `.c` files, and so does `dgx_fonts.py` with `dgx_fonts.c` and
    `dgx_fonts.h`: a stopped build leaves the old file or the new one.
  - The strings of a `.po` file take every escape of C (`\a`, `\b`, `\f`,
    `\v`, `\'`, `\?`, hexadecimal escapes of any length), and a backslash
    before another character stands for that character.
  - On Windows, `dgx_fonts.py` builds `font2c.exe` with `gcc` (or `CC`), and
    font2c replaces its old files there too. Not tried on Windows.

Checked by a host test of who owns the I2C and I80 buses and by ESP-IDF 5.5.4
and 6.0.1 builds of every constructor for the ESP32. Not tried on hardware.

## 0.7.3 - 2026-10-21

Fixes from an audit of the fonts made at build time (0.7.2). Checked by the
host tests of `test/fonts`, which now also run `project_include.cmake`
through a plain CMake project, and by ESP-IDF builds of the test project and
of `examples/fonts_demo`.

- **CMake older than 3.19.** `project_include.cmake` deferred its final step
  with `cmake_language(DEFER)`, which such a CMake does not have, so every
  project that used DGX failed to configure under it, fonts or no fonts.
  Now a project without needs is not affected at all, and the first need
  stops the configure step with a message naming the version; the CMake of
  ESP-IDF's tools is newer than 3.19 on every supported release.
- **Medium before Regular.** When the rules picked a face, Medium counted
  as a plain style, so Poppins, Inter, Roboto or Open Sans could come out
  Medium depending on the order of the font files. A regular face now comes
  first, then Medium, then the bold, italic and other styles.
- **The same need declared twice.** Two declarations of one name with the
  same keywords but different texts were resolved apart, and when the rules
  picked different faces for their different characters the build stopped
  with "declared twice with different fonts". They are now merged first, so
  the face is picked once for the characters of both. Declarations with
  different keywords are still resolved apart and must agree.
- **A letters file of a list.** `dgx_font_list()` took as inputs only the
  words of a list that ended in `.ttf`, `.otf`, `.ttc`, `.json` or `.txt`,
  so a changed `-f` file of another name, `.letters` as in the
  documentation, did not rebuild the fonts. Every word that names a file is
  an input now.
- **Relative paths in the rules.** `source dir` and `source list` lines
  with a relative path were resolved from the current directory, which is
  the build directory under ninja. They are resolved from the rules file
  now, and a relative path inside a source list from that list.
- **Characters with brackets or semicolons.** A `[`, `]` or `;` in
  `LETTERS`, `EXCEPT` or a line of a needs file broke the list CMake keeps
  the needs in; the semicolon used to be refused with a hint. Such
  characters now reach the font like any other.
- **Smaller mistakes of a CMakeLists are reported properly**: a `TEXTS`,
  `FILE` or `SOURCE` file that does not exist, or a `DGX` font that DGX
  does not have, stops the configure step with a message instead of a bare
  ninja error at build time; a keyword given twice stops it instead of
  keeping the last value; two needs whose names differ only in case stop
  the build instead of defining the same macros twice.
- **Sizes, spaces and byte order marks.** A size that comes to a half
  pixel is rounded up, not to the even neighbour; a space among the
  `letters` of a needs file is a character, not trimmed away; a text or
  JSON file that starts with a byte order mark is read without it.
- **font2c -jo.** An option after the font file and its size (`file 12 -f
letters.txt`) was taken for a range and gave a font of no glyphs; options
  may stand anywhere on a line now. Two different files that make a font of
  the same name, two handwritten fonts with the same `name` for example,
  were silently merged into the first; they are refused. A line without
  `-n` lost its function when a line with `-n` asked for the same font; it
  keeps it. A family whose name begins with a digit ("3270") gets `font` in
  front of its generated name, so that the arrays are valid C.
- **The icons of an icon font.** Characters of the Private Use Area
  (U+E000 to U+F8FF), where Weather Icons, Font Awesome and Material Icons
  keep their glyphs, were dropped from `TEXTS` and `LETTERS` as unprintable,
  so a need for such a font stopped with "no characters". Only control and
  format characters are left out now. Found by the handwritten clock,
  which asks for 27 weather icons.
- **font2c with no glyphs.** A run whose ranges or letters hit none of the
  font's characters wrote a `.c` that does not compile and returned 0. It
  now stops with a message and leaves the old file, if any, in place.

## 0.7.2 - 2026-10-21

Fonts made at build time, and fixes from a second review of 0.7.1. The
fonts were built on a CYD, an ESP32-P4 and host projects, not looked at on a
panel; the SSD1351 at 18 bits and the disposal of a DSI bus have not been
tried on hardware. Text drawn turned now turns the other way, as transfers
with the same turn do.

- **Fonts made at build time, from the needs of a program and its
  components.** `dgx_font_need(<name> ...)`, a function of DGX's new
  `project_include.cmake`, declares a font in any CMakeLists: its characters
  (`TEXTS` files, `LETTERS`, `EXCEPT`), its size (`SIZE 12pt`, `4.5mm`,
  `30px`) and its face (`MONO` or `FAMILY` picked by the rules of
  `dgx_fonts_rules()`, `POSTSCRIPT` for an exact face, `SOURCE` for a font
  file, `DGX` or `FILE` for an existing font). `dgx_fonts_board()` declares
  the display and `dgx_fonts_scale()` the frame scale; `dgx_font_needs_file()`
  reads the same keywords from a file that a host build can read too, and
  `dgx_font_list()` passes a list of fonts through to `font2c -jo`. One
  build rule, created at the end of the configure step, renders all of them
  with `font2c/dgx_fonts.py`, one font per face and size with the characters
  of every need that uses it, into `dgx_fonts.c` and `dgx_fonts.h` in the
  build directory: `dgx_font_<name>()`, `DGX_FONT_<NAME>_MADE`, `_PX`,
  `_MM`, `DGX_FONT_NEEDS(X)` and `DGX_FONTS_BOARD_*`. The tool is DGX-GE's
  (`dgx_ge_fonts.py table`, `dgx_ge_font.py`) moved here and reworked: only
  the characters each need asks for, exact faces by PostScript name through
  `fc-list`, sizes in points, millimeters or pixels, and existing fonts
  checked for the characters of their need. Nothing runs outside CMake; a
  project without needs builds as before. `make -C test/fonts` checks it on
  the host; `examples/fonts_demo` shows it on a CYD; docs/fonts-en.md
  describes the mechanism and how to use it.
- **`font2c -jo <list>` and `-o <name>`**: every font of the lists goes into
  one `<name>.c` with a `<name>.h`. A line of a list holds the arguments of
  one font2c run (`[-n name] [-f letters] file size [first last]...`, or a
  handwritten JSON without a size; paths are relative to the list). A font
  asked for by several lines, one face at one size, is rendered once with
  every character they ask for, and each of their `-n` names becomes a
  function of it; a line without `-n` gets `<name>_<FamilyStyleSize>`; the
  arrays are named after the font, so the file holds them all without a
  clash. `-jo` may be repeated. **`-n <name>`** names a font made on its
  own: its function, its files and its static arrays. Without these options
  the output is unchanged.
- **font2c.**
  - A font name that is a C or C++ keyword is refused by `-n`, and gets
    `_font` appended when it comes from the file name of a handwritten font.
  - An odd number of range arguments (a first without a last) is an error;
    the last one used to be dropped.
  - The element counts of a handwritten font are checked before its pairs
    are worked out.
  - The font is written to `<name>.tmp` and renamed when it is complete, so
    a run that fails leaves the old file in place.
- **Turned text.** Text drawn with `DgxOutputRotate90CW` turned
  counter-clockwise, and with `DgxOutputRotate90CCW` clockwise: the opposite
  of transfers, images and bitmaps with the same turns, and of the
  documentation. The text code reads the turn through
  `dgx_output_orientation_xdir()` and `dgx_output_orientation_ydir()`, which
  had these two the wrong way round, as did `dgx_output_orientation_make()`:
  for a driver's `dir_x`, `dir_y` and `swap_xy` with one mirror and swapped
  axes it returned the opposite of the turn the panel shows. All three are
  fixed. A program that draws turned text now sees it turned the other way;
  one that picked the other name to make it read right has to swap the names
  back, as `examples/screen_demo` did. Host tests compare turned text with
  text turned by a transfer, and `dgx_output_orientation_make()` with the
  frame buffer of a turned DSI screen.
- **The SSD1351 at 18 bits.** In its 262k-color mode the SSD1351 takes each
  channel in the low six bits of a byte (Table 8-8 of its datasheet), while
  the panels of the display command set take it in the high six, where
  `DGX_RGB_18()` puts it since 0.7.1. An 18-bit SSD1351 therefore showed
  wrong colors. The driver now shifts each byte down on its way to the
  panel, through a 768-byte buffer it allocates at 18 bits; the pixels
  passed in are left as they are. 16-bit mode is unchanged. Not tried on a
  panel: a host test checks the driver against a model of the controller at
  both depths, with figures, text and virtual screens put on it.
- **Disposing of a DSI bus right after a flip.** The pieces left to copy
  after the flip were disarmed but not dropped, so the disposal waited
  250-500 ms for pieces nothing would start and then logged a false warning
  that a piece had not been copied. Pieces not yet started are now dropped,
  and those the end of a frame has already started are waited for. Not tried
  on hardware.
- **`DGX_VSCREEN_SCALE(n)` evaluates `n` twice**, since 0.7.1 made it clamp
  values above 255. The header now says so.
- **Function alignment on the ESP32-P4.** 0.7.1 aligned the functions of the
  library to 16 bytes with `-falign-functions=16` on every RISC-V chip, but
  GCC ignores that option at `-Os`, and only the P4 was timed. The alignment
  now applies to the ESP32-P4 alone, through `-fmin-function-alignment=16`
  with GCC 14 and later (IDF 5.4 and later), which aligns every function at
  every level of optimization; older compilers keep `-falign-functions=16`.
  At `-O2` every function of the library compiles to the same instructions
  as in 0.7.1.

## 0.7.1 - 2026-10-21

Fixes from a review of 0.7.0. The changes to the SSD1351, ST7789, SSD1306,
ST7565R, ST7920 and JD9365 drivers, to the I2C and P8 buses and to the
disposal of a DSI bus have not been tried on hardware; the transfers, the
pen and the smoothing were timed on a CYD and both P4 boards against 0.7.0.

- **A virtual screen copied onto itself.** When `dgx_vscreen_region_to_screen()`
  had one screen as both source and destination and the two rectangles
  overlapped, the picture got smeared:
  - a copy moved down read rows it had already overwritten;
  - a transparent copy, or one under an overlay layer, smeared along the row
    when moved right;
  - a scaled or rotated copy read pixels it had just drawn.

  A plain copy now runs from the side it moves towards, and a row that moves
  along itself goes through a small buffer on the stack. A scaled or rotated
  copy first copies the part of the screen it reads, with the two pixels
  around it that smoothing looks at, into a temporary screen. A host test
  compares such copies with copies from a duplicate of the screen, at every
  depth, with holes, under an overlay layer, scaled and rotated.

- **A missing pixel at a still end of a soft curve.** When a control point
  lies on the first or last point of a curve, the curve starts or ends at
  zero speed, and its pieces there are very short. At a nearly straight
  joint the soft pen draws no disc and lets the two pieces meet; next to such
  an end they could miss each other by a hair and leave a pixel inside the
  stroke empty. The pieces now always overlap at such a joint. The host test
  checks the case from the review and 4000 random curves with a still end.
- **A soft pen over 1000 pixels wide** overflowed `int` in the squared
  distance towards the corners of its bounding box. The sum is now unsigned.
- **Concave quadrilaterals.** `dgx_draw_polygon4_solid()` filled a concave
  quadrilateral as if it were convex, filling the gap between two tips that
  stand side by side. It is now split into two triangles along the diagonal
  from its reflex vertex. Convex ones are drawn as before. A host test checks
  a chevron and random quadrilaterals against a point-in-polygon model.
- **Textures with large coordinates.** `dgx_draw_texture_quad()` overflowed
  `int` when checking a texture region with a huge width or height. It also
  stepped every edge once more past the last row and at each vertex, and for
  an edge that moves thousands of pixels sideways per row that extra step
  left the 16.16 fixed-point range. A host test draws such quads under UBSan.
- **A transfer whose region starts far outside the source.** 0.7.0 clamped
  each coordinate to ±2^21 before placing a transfer, so a region that started
  further out but reached into the source, or a place far off the screen
  that reached onto it, was drawn in the wrong place or not at all. Such a
  place is now worked out in 64 bits, without clamping. Coordinates within
  ±2^21, the usual ones, are still worked out in an `int`, so a small sprite
  put many times costs no more than before.
- **An 8-bit transfer to a display whose bus has no buffer.**
  `dgx_vscreen8_region_to_screen16()` filled the buffer of the bus without
  checking that there was one. Such a display now gets the pixels one by
  one.
- **Flags.** `DGX_VSCREEN_SCALE(n)` above 255 now means 255; it used to keep
  the low byte only, so 256 meant no scaling. The bit that
  `DGX_VSCREEN_SMOOTH_SFX` adds to `DGX_VSCREEN_SMOOTH` no longer smooths on
  its own. The header now says what `DGX_VSCREEN_TRANSPARENT` does with
  smoothing: 0 is smoothed like any other value, so the outline against the
  holes is smoothed too, and a corner next to a hole may become one.
- **The 0.6 calls with a wrong number of arguments.** The macros that let
  the 0.6 calls without flags still build, `dgx_vscreen_to_screen()` with
  four arguments and `dgx_vscreen_region_to_screen()` with eight, silently
  dropped extra arguments. Any number of arguments other than 4 or 5 (8 or
  9 for the region) now fails to compile, and the error names the right
  count.
- **18-bit colors.** `DGX_RGB_18()` and `dgx_rgb_to_18()` put green and blue
  in the wrong bits. An 18-bit pixel goes to the panel as three bytes, each
  channel in the top six bits of its own byte, and screens store it so; the
  macro packed the 18 bits next to each other instead, so every color with
  green or blue in it came out wrong. The glow of morphs on 18-bit screens
  used it too. A host test checks the bytes sent to the panel.
- **I2C transfers no longer wait forever.** Every transfer passed no timeout
  to the driver, so a missing display or a stuck bus hung the program. A
  transfer now gives up and logs an error after four times the time its
  bytes take at the bus clock, plus 20 ms. The unused `DGX_I2C_TIMEOUT` is
  gone.
- **P8 and I2C buses read nothing.** Their `read_data` cannot read the
  display, but it returned the length asked for and zeroed part of the
  buffer. It now returns 0 and leaves the buffer alone.
- **The P8 bus and IDF 5.2.** It set `dma_burst_size`, which IDF 5.2 does
  not have, although the component declares IDF 5.2 and later. With IDF 5.2
  it now sets the same 64-byte DMA alignment through the fields that version
  has, going by the headers of 5.2 and 5.3; a build with 5.2 itself has not
  been tried.
- **Disposing of a DSI bus** deleted the panel, and with it the frame
  buffers, before stopping the copies that the 2D DMA makes into them after a
  flip. Those copies are now stopped and waited for first.
- **SSD1351 with the axes swapped.** The controller then fills the panel
  column by column, but its address window still counts panel columns and
  rows, while the driver set it as for a controller that swaps the window
  with the axes. A rotated screen drew into the wrong window. The driver now
  swaps the window itself; a host test checks it against a model of the
  controller.
- **ST7789 rotated with the rows going up.** The 80-line offset of a
  240x240 panel went to the rows even with the axes swapped, where it
  belongs to the columns, and the column offset of the previous orientation
  was not cleared.
- **SSD1306 96x16.** Its columns started at 16 instead of 0, where
  Adafruit_SSD1306 and u8g2 address it.
- **ST7565R reset.** The reset pin is set up the way the other drivers do
  it, with its pad selected as a GPIO first.
- **ST7920 without a reset pin** waits 50 ms before its first command: the
  controller ignores commands for 40 ms after power-up, and the program may
  start sooner.
- **JD9365 with three or four lanes.** The lane count register got 0x10 and
  0x11 for three and four lanes: binary numbers written as hex, copied from
  the board's own driver. It holds the number of lanes minus one, so 0x02
  and 0x03 are now written, as the Linux driver of the panel does. Two
  lanes, as on the JC8012P4A1C, are unchanged.
- **Handwriting pace.** `dgx_hw_pace()` takes the least effort of a stroke
  from the font's hyphen. For a hyphen of several strokes it counted every
  stroke after the first as at least the sum of those before it. A
  one-stroke hyphen, as in font0ss, gives the same pace as before.
- **Steadier speed on the ESP32-P4.** The functions of the library now start
  on 16-byte boundaries on RISC-V chips. There, the time of a hot loop
  depends on where it lies within 16 bytes: a change elsewhere in the
  library moved the loop that enlarges an 8-bit picture by squares two bytes
  further, and it took 14% longer on both P4 boards. Aligned, a function
  keeps its loops in place whatever the code before it. It costs about 3 KB
  of flash.
- **Even-width thick lines** are now documented: `dgx_draw_line_thick()`
  puts the spare pixel to the right of the direction of the line, so the
  same line drawn the other way lies a pixel aside.

## 0.7.0 - 2026-10-21

This release changes the transfer API. The calls of 0.6 without flags
still build through macros of the same names; the turned calls and a few
others are gone and need a one-line edit each, see the table below.

- **One set of flags for every transfer of a virtual screen.** The four
  transfers take flags as their last argument:
  `dgx_vscreen_to_screen(dst, x, y, src, flags)`,
  `dgx_vscreen_region_to_screen(dst, x, y, src, x_src, y_src, w, h, flags)`,
  `dgx_vscreen8_to_screen16()` and `dgx_vscreen8_region_to_screen16()`.
  - `DGX_VSCREEN_TRANSPARENT`: pixels of value 0 are not put; `true` still
    means this.
  - `DGX_VSCREEN_SCALE(n)`: every pixel becomes an n by n square, n up to 255.
  - `DGX_VSCREEN_SMOOTH`: Scale2x at a scale of 2, Scale3x at 3, Scale2x
    twice at 4.
  - `DGX_VSCREEN_SMOOTH_SFX`: Scale2xSFX and Scale3xSFX instead (see
    below).
  - `DGX_VSCREEN_ORIENTED(o)`: the picture is rotated or mirrored, `o` being
    a `dgx_output_orientation_t`; it is scaled and smoothed first.
  - `DGX_VSCREEN_EXACT`: as before, the colors of the table to the last bit.

  Every flag works with every transfer, on every destination and at every
  depth: a 16-bit sprite can be put mirrored, three times larger, smoothed
  and with transparent pixels, and an 8-bit picture can be turned on its way
  through a table. The old names `DGX_LUT_TRANSPARENT`, `DGX_LUT_EXACT`,
  `DGX_LUT_SCALE(n)` and `DGX_LUT_SMOOTH` remain as the same values, so the
  table transfers of 0.6 build unchanged.

- **The calls that the flags replace are removed:**

  | 0.6                                                                      | now                                                                                   |
  | ------------------------------------------------------------------------ | ------------------------------------------------------------------------------------- |
  | `dgx_vscreen_to_screen(dst, x, y, src)`                                  | `dgx_vscreen_to_screen(dst, x, y, src, 0)`                                            |
  | `dgx_vscreen_region_to_screen(dst, x, y, src, sx, sy, w, h)`             | `dgx_vscreen_region_to_screen(dst, x, y, src, sx, sy, w, h, 0)`                       |
  | `dgx_vscreen_to_screen_oriented(dst, x, y, src, o)`                      | `dgx_vscreen_to_screen(dst, x, y, src, DGX_VSCREEN_ORIENTED(o))`                      |
  | `dgx_vscreen_region_to_screen_oriented(dst, x, y, src, sx, sy, w, h, o)` | `dgx_vscreen_region_to_screen(dst, x, y, src, sx, sy, w, h, DGX_VSCREEN_ORIENTED(o))` |
  | `dgx_vscreen_to_vscreen(dst, x, y, src, transparent)`                    | `dgx_vscreen_to_screen(dst, x, y, src, transparent)`                                  |
  | `dgx_vscreen_to_vscreen_oriented(dst, x, y, src, transparent, o)`        | `dgx_vscreen_to_screen(dst, x, y, src, transparent \| DGX_VSCREEN_ORIENTED(o))`       |

  The first two rows and `dgx_vscreen_to_vscreen()` need no edit:
  `drivers/vscreen.h` keeps them as macros that call the new functions with
  the flags of the right column.

  Also removed: `dgx_vscreen_output_orientation_t` and
  `dgx_vscreen_output_orientation_make()` (use `dgx_output_orientation_t`
  and `dgx_output_orientation_make()`), `_dgx_start_area_pixel()` and
  `_dgx_move_to_next_area_pixel()`, which nothing in the library used, and
  the empty header `dgx_bw_page_screen.h`. The table of a transfer is
  `const uint16_t *` now.

- **Scale3x, Scale2xSFX and Scale3xSFX.** `DGX_VSCREEN_SMOOTH` at a scale
  of 3 is Scale3x. `DGX_VSCREEN_SMOOTH_SFX` is Scale2xSFX and Scale3xSFX by
  Sp00kyFox (2015), from the shaders of libretro: a corner is not filled
  where its diagonal is a thin line of one pixel that goes on, which keeps
  thin slanted lines from the lumps of Scale2x, and Scale3xSFX fills the
  corners of edges at 45 degrees more evenly. They look at a pixel two
  steps away in each direction as well and do more work per pixel. Pixels
  are compared exactly, by index or by value, where the shaders compare
  colors with a threshold. The real Scale3xSFX is the Cg one in
  `libretro/common-shaders`; the slang and GLSL files with that name hold a
  copy of Scale2xSFX. At 4 the SFX variant is applied twice. A DSI display
  makes all of them in the order of its panel, as it made Scale2x.
- **Transparent transfers to a display go by runs.** A transparent picture
  is sent to a display behind a bus as runs of the pixels it puts, one
  window per run, instead of one window per pixel. A transfer that is not
  transparent goes through one window, now also when it is scaled, smoothed
  or turned. An 18-bit virtual screen goes to an 18-bit
  display through the window, three bytes a pixel, instead of pixel by
  pixel. A DSI display, whose pixels the processor writes itself, takes a
  transparent picture pixel by pixel, which costs less there than a window.
- **The overlay layer is mixed into every transfer**, the turned ones
  included.
- **The sources are grouped by topic.** `src/screen/` holds what every
  screen does (the window of a display behind a bus, pixel runs, bitmaps),
  `src/draw/` drawing (lines, circles, polygons, ellipses, Bezier curves,
  textures, scrolling, the gauge), `src/vscreen/` virtual screens and the
  transfers (with the scaling, the overlay, sprites and tables), `src/text/`
  fonts and handwritten text, `src/morph/` morphing. `src/bus/`,
  `src/drivers/` (now only panels) and `src/fonts/` stay. The public headers
  are where they were. A build that lists the sources of DGX by name, as a
  host test of another project may, needs the new paths.
- **`examples/pixel_scale_demo`**, for a CYD and both DSI boards: a small
  picture two, three and four times as large by squares, by Scale2x and
  Scale3x and by their SFX variants, each way timed on the screen and in the log.
- Tests: `test_scale` checks the smoothing against the shaders written out a
  point at a time, which in turn are checked against the Scale2x of the game
  engine and shown to give the same picture rotated and mirrored; `test_transfer`
  checks every flag on every destination against a model that carries each
  point of the larger picture forward to the pixel it lands on;
  `test_fb_area` checks the rows of a DSI panel for every turn of the
  picture on every turn of the screen. On both DSI boards
  `pixel_scale_demo` checks itself: 320 transfers with every flag, 8-bit
  through the table and 16-bit as it is, to the display and into a virtual
  screen, and no pixel differs.
- **Timed against 0.6.6** on a CYD (ESP32, ILI9341 at 40 MHz over SPI), a
  JC1060P470 (ESP32-P4 rev 1.3, JD9165 1024x600) and a JC8012P4A1C (ESP32-P4
  rev 3.2, JD9365 turned to 1280x800), IDF at `-O2`:
  - between virtual screens, a transparent copy is 30–49% faster, a turned
    one 27–72%, a transparent 8-bit sprite 47–60%;
  - to a DSI display, an 8-bit picture at 1:1 is 15% faster on the
    JC1060P470, by squares at 2 12–13% on both, a 16-bit one mirrored or
    turned by a quarter 20–30%; filled shapes, whose rows are filled two
    pixels a word now, 19–21% (the triangles of `dsi_demo`);
  - a transparent 8-bit sprite to the CYD is 45% faster, a 5x5 dot stamped
    into a virtual screen 100 times, as a dot font is drawn, 7–10%, a
    320x112 band copied between virtual screens on the CYD 8% (13 us);
    everything else is within about 2% of 0.6.6 either way.

  Over SPI smoothing costs nothing visible: the bus sets the pace, and a
  160x120 picture made 320x240 takes 32.1 ms by squares and 32.3 ms by
  Scale2xSFX. On a DSI display the processor makes every pixel, and
  smoothing costs its time. On the JC8012P4A1C, by squares, plain and SFX:

  | Picture to 1280x800 | Squares | Scale2x or Scale3x | SFX     |
  | ------------------- | ------- | ------------------ | ------- |
  | 640x400 at 2        | 19.0 ms | 31.3 ms            | 33.6 ms |
  | 426x266 at 3        | 14.9 ms | 21.8 ms            | 27.7 ms |
  | 320x200 at 4        | 9.9 ms  | 24.9 ms            | 28.1 ms |

## 0.6.6 - 2026-10-18

- **An overlay layer of a screen, `dgx_overlay.h`.** An 8-bit virtual
  screen laid over a part of a 16-bit screen with `dgx_overlay_set()`: its
  index 0 is empty, its other indices are colors of their own table, mixed
  with what lies under them by one transparency for the whole layer, in 32
  steps. What goes to the screen from virtual screens is mixed with it on
  the way: `dgx_vscreen8_to_screen16()` and
  `dgx_vscreen8_region_to_screen16()` with all their flags, scaled and
  smoothed among them, `dgx_vscreen_to_screen()` and
  `dgx_vscreen_region_to_screen()`. On a DSI display the layer is mixed into
  the rows of the panel `write_indexed` makes, in every orientation; a 16-bit
  transfer under the layer goes through the window instead of the 2D DMA.
  Lines, texts and fills drawn straight on the screen, and the oriented
  transfers, are not mixed. The screen cannot redraw what lies under the
  layer, so drawing into the layer, moving it and taking it away mark the
  place, and `dgx_overlay_take_dirty()` hands it to whoever puts the picture
  on the screen. A screen without a layer costs a pointer; a layer, a block
  of about 1.1 KB and a byte for every 32 by 32 of its pixels besides its
  own pixels: empty tiles are passed over whole. Translucent buttons and a
  keyboard over a game are what it is for. On the 10.1-inch JC8012P4A1C
  turned to 1280x800, a whole 320x200 frame at a scale of 4 took 9.9 ms with
  no layer, 13.8 ms under a game pad of a cross and four buttons, 49.6 ms
  with half the screen under a translucent layer.
- **The bands an 8-bit screen goes to a DSI display in are 64 KB each, not
  32**, and `CONFIG_DGX_DSI_INDEXED_BAND_KB` sets them: larger is faster (a
  whole 1280x800 frame 11.1 ms at 32 KB, 9.9 at 64, 9.3 at 100), and where
  internal RAM has no room for two of them, half and a quarter of the size
  are tried before the PSRAM.

## 0.6.5 - 2026-10-18

- **A smoothed picture goes to a DSI display faster.** The lines of the
  smaller pictures Scale2x works from are kept for the whole call instead
  of being made again for every band; the two rows of the panel that are a
  pair are made together from the same indices; two pixels go as one word
  where the rows are aligned; each color is looked up once. On the
  10.1-inch JC8012P4A1C turned to 1280x800, a smoothed 320x200 game frame
  at `DGX_LUT_SCALE(4)` takes 27 ms in the call instead of 34, and the
  whole frame of the game 32 ms instead of 40. The pixels are the same.

## 0.6.4 - 2026-10-18

- **`DGX_LUT_SCALE(n)` makes `dgx_vscreen8_to_screen16()` and
  `dgx_vscreen8_region_to_screen16()` show the picture n times as large**,
  every pixel a square of n by n, n up to 255. A 320x200 game picture fills
  a 1280x800 display with `DGX_LUT_SCALE(4)` in one call. The pixels are
  repeated, never blended, and a destination may cut a square on its edges.
  It is a flag rather than a new function, so the family of transfer calls
  does not grow.
- **`DGX_LUT_SMOOTH` smooths a picture scaled by 2 or 4 with Scale2x**, on
  the indices before the table: once at 2, twice at 4. A corner of a square
  where two equal neighbours meet, while the other two differ, takes their
  index, so the steps of a slanted edge are filled in. A region looks past
  its edges into the source for their neighbours and gives the same pixels
  as the whole source; past the edges of the source its last pixel goes on.
  This is the smoothing of the game engine built on DGX, pixel for pixel; on
  a DSI display it is made in the panel's order like the plain scale, with
  no picture of the larger size in between.
- **An 8-bit screen goes to a turned DSI display the same way as to an
  upright one.** Through the window, a screen rotated by 90 degrees wrote
  each pixel a whole panel row away from the previous one. The bus now has
  an optional function, `write_indexed`: the processor looks the indices
  up and writes the colors in the panel's own order into internal RAM,
  scaled and smoothed if asked, and the 2D DMA moves each band into the
  frame buffer while the next one is being made. It replaces the strips
  through `write_rows`, which served only a screen neither mirrored nor
  rotated. On the 10.1-inch JC8012P4A1C turned
  to 1280x800, a 320x200 game frame at `DGX_LUT_SCALE(4)` now takes 17 ms
  instead of 123–157, and 40 ms smoothed instead of about 145.

## 0.6.3 - 2026-10-18

- **`CONFIG_DGX_DSI_HARDWARE_COPY` is now `CONFIG_DGX_DSI_PRIVATE_DMA2D`**
  and covers only what needs a safeguard. The 2D DMA of a DSI display is
  driven through a private interface of IDF, which may change in any
  release; the option, on by default, is the escape hatch for an IDF that
  no longer builds it, and off it hands the moves to the processor. The
  fill of a rectangle and the mix of two colors by the pixel processing
  accelerator use a public interface and are now built wherever the chip
  has one, with no option. An `sdkconfig` that set the old name to `n` has
  to set the new one.
- **`dgx_dsi_advise()` keeps the one flag a program can act on**,
  `DGX_DSI_ADVISE_TWO_FRAMES`. `DGX_DSI_ADVISE_FASTER_PSRAM` and
  `DGX_DSI_ADVISE_FEWER_BITS` are gone: the PSRAM clock, the color depth and
  the lanes are settings of the build and the board, so they are the
  developer's to change, not the program's, and the clocks a chip has are
  not something the bus can know (250 MHz today, something else in another
  revision). What the numbers say about the board is now words, for whoever
  reads them: `dgx_dsi_tuning_text()` writes a paragraph from
  `dgx_dsi_tuning_t`, with the PSRAM clock and the chip revision, the margin
  under the 2D DMA and what mends a short one, and how much of the lanes the
  pixels take; `dgx_dsi_bench()` logs it, as a warning when the margin is
  short. A library that cannot act on it hands the text on to its user. The
  facts stay in the structure as they were (`fifo_drops`, `lanes_percent`,
  `psram_mhz`, `chip_revision`), and `dgx_dsi_tune()` still refuses numbers
  measured at another PSRAM clock.
- **`src/bus/dsi_esp32.c` is written for a reader**: the long one-line
  comments are wrapped, the quantities carry their units in their names
  (`takes_us`, `cpu_row_cost`), the arithmetic that was repeated is in
  small named functions (where the scan is, what asking the 2D DMA costs),
  and `dgx_dsi_bench()` is three parts: the window and the cache, the copy,
  the fill. The internal flags are named by the block they stand for,
  `DGX_DSI_DMA2D`, `DGX_DSI_PPA_FILL`, `DGX_DSI_PPA_MIX`. No behaviour
  changed; the two configurations build without warnings under IDF 6.0.1.
- **SSD1309 driver** (`drivers/ssd1309.h`, `CONFIG_DGX_ENABLE_SSD1309`): the
  monochrome OLED controller of the 2.42-inch modules, over SPI or I2C. It
  takes the commands of the SSD1306 but has no charge pump, so the
  constructor has no supply argument: `dgx_ssd1309_init(bus, resolution, rst)`
  with `SSD1309_128X64` or `SSD1309_128X32`, and `dgx_ssd1309_contrast()`.
  The init commands and their values are those of the u8g2 driver of the
  controller (`u8x8_d_ssd1309.c`, BSD-2-Clause); the addressing mode is
  horizontal, so a changed rectangle goes in one transfer like on the
  SSD1306. `dgx_ssd1309_column_offset(scr, 2)` is for the modules that wire
  the glass from segment 2, the "noname2" variant of u8g2. Checked by a host
  test against a model of the controller (`test_ssd1309`) and by a build for
  the ESP32, not yet on a panel.
- **SH1106 driver** (`drivers/sh1106.h`, `CONFIG_DGX_ENABLE_SH1106`): the
  controller of most 1.3-inch 128x64 OLED modules, over SPI or I2C. The
  commands of the SSD1306, but 132 segments and the page addressing mode
  only, so the driver sends a changed rectangle page by page with a page and
  a column command before each. `dgx_sh1106_init(bus, resolution, rst)` with
  `SH1106_128X64` or `SH1106_64X32`, `dgx_sh1106_contrast()`,
  `dgx_sh1106_column_offset()` for a glass wired from another segment than
  the usual (2 for 128 columns, 32 for 64, as in u8g2). The init commands are
  the u8g2 sequence written for the SH1106 after its datasheet (the "winstar"
  one of `u8x8_d_ssd1306_128x64_noname.c`, BSD-2-Clause) with the segment
  remap and the scan direction of the generic sequence, so that the picture
  lies as on an SSD1306 module. Checked by a host test against a model of
  the controller (`test_sh1106`) and by a build for the ESP32, not on a
  panel.

## 0.6.2 - 2026-10-17

- **JD9365 driver** (`drivers/jd9365.h`, `CONFIG_DGX_ENABLE_JD9365`): an
  800x1280 MIPI-DSI panel, with the init commands and timings of the newer
  panel of the 10.1-inch Guition JC8012P4A1C board (80 MHz pixel clock,
  60 frames a second, 2 lanes; the factory firmware asks for 70 MHz, which
  IDF turns into 80 with rows of the DSI host and of its bridge 7 ns apart,
  esp-idf issue 19188). It is used like the JD9165 driver:
  `dgx_jd9365_init(bus, rst, color_bits, cbo, frames)` and
  `dgx_jd9365_orientation()`; with `swap_xy` the screen is 1280x800.
  Checked on a JC8012P4A1C with an ESP32-P4 of revision 3.2 under IDF
  6.0.1, the first chip of revision 3 DGX has run on.
- `examples/dsi_demo` builds for either board: a choice in its menu, and
  `sdkconfig.defaults.jc8012p4a1c` for the 10.1-inch one (chip revision 3,
  400 MHz, PSRAM at 250 MHz). Every scene shows the build number. The
  example now shows the whole tuning cycle: the board measured once and the
  numbers kept in NVS, the display made by `dgx_dsi_advise()` at the next
  start (two frame buffers when the numbers say so, a restart after the
  first measurement when that changes the choice), a "tuning" scene with the
  built-in numbers beside the measured ones, and the time of a 60x100 piece
  of a virtual screen with either set.
- `docs/dsi-usage-en.md` (and the Russian one): how a display that runs
  short of PSRAM bandwidth looks (a light-blue flash for a frame), that
  IDF's interrupt for it did not fire on that board, and that PSRAM at
  250 MHz cured it where a higher AXI priority did not. A chip older than
  revision 3 has no 250 MHz: there two frame buffers are the way, which
  showed no flashes on that board with its PSRAM at 200 MHz.
- **`dgx_dsi_advise()`**: what the measured numbers say about the board.
  `dgx_dsi_bench()` ends with a test of about a quarter of a second: the 2D
  DMA copies as fast as it can while the bus counts how often the FIFO of
  the DSI bridge runs empty within a frame. `dgx_dsi_tuning_t` (version 3,
  48 bytes) keeps that count (`fifo_drops`), how much of the lanes the
  pixels take (`lanes_percent`), the PSRAM clock the numbers were measured
  at (`psram_mhz`) and the chip revision (`chip_revision`).
  `dgx_dsi_advise()` measures nothing, it reads those numbers, from NVS for
  example, and returns `DGX_DSI_ADVISE_TWO_FRAMES` (one frame buffer will
  flash under heavy drawing), with it `DGX_DSI_ADVISE_FASTER_PSRAM` when the
  chip has a faster PSRAM clock than the numbers were measured at (250 MHz
  from revision 3 on: rebuild with `CONFIG_SPIRAM_SPEED_250M` instead of a
  second buffer), and `DGX_DSI_ADVISE_FEWER_BITS` (the lanes are nearly full).
  Numbers kept by an earlier version, or measured at another PSRAM clock,
  are not taken by `dgx_dsi_tune()`, and a program that measures when they
  are not taken, as `examples/dsi_demo` does, measures again.
- The host test `test_circle` compares only the box a figure was drawn in:
  3.5 s instead of 130 s, with the same checks.
- **`dgx_scroll_no_fill()`**: `dgx_scroll()` without the fill, for a caller
  that draws the freed strips itself. On an ILI9341 the strip that leaves is
  filled before the scroll command of the panel, and that fill is the cost
  of the move: measured on a CYD at 40 MHz with 0.6.1, a scroll by 1 column
  of 240 rows 247 us, by 8 columns 933 us, by 32 columns 3361 us, the
  commands themselves about 150 us. Without the fill the move is the
  commands alone, and the strip comes in holding what has just left at the
  other edge. On screens that are read the strips keep the old picture.
  `test_scroll` and `test_panel_scroll` cover both; the time without the
  fill is not measured yet, `figures_scroll_demo` prints it.
- `docs/dsi-display-en.md` and the Russian one brought up to date with the
  code: a table of contents, the second board's section with the PSRAM margin
  numbers of the bench, the bench taking about 0.3 s and its 48-byte
  structure, what the revision 3 board has and has not confirmed. The read
  rate of the 800x1280 panel is 160 MB/s within a row (80 MHz pixel clock)
  and 123 MB/s averaged over a frame, not 140, in the usage guide, the
  example's README and its sdkconfig.

## 0.6.1 - 2026-10-16

- **Fix: a character missing from the font now advances by the scaled
  width.** `dgx_font_char_to_screen()` returned the advance of a missing
  glyph unscaled, while `dgx_font_string_bounds()` counts it in full and
  callers multiply the bounds by the scale. At scale 2 and above, the text
  after such a character was drawn too far left, and a right-aligned line
  ended short (by 12 pixels for "—" in `TerminusTTFMedium12` at scale 3).
  Reported by the text harness of the dgx-ge sprite editor.
- **Fix: dot fonts at scale 0.** A dot font drew nothing at scale 0 and
  returned a zero advance. Scale 0 now means 1, as it already did for
  bitmap and handwritten fonts.
- The host test `test_fonts` now checks that drawing a string moves the pen
  by its measured width times the scale, at scales 0 to 4, with missing
  characters, for a bitmap, a dot and a handwritten font.

## 0.6.0 - 2026-10-15

- **`dgx_image_blit()`, sprites and icons of 1, 4 or 8 bits a pixel**
  (`dgx_image.h`). It draws an indexed picture kept in flash or RAM into a
  linear 8-bit virtual screen, in one call:
  - the picture is uncompressed, rows of whole bytes, the leftmost pixel in
    the high bits, the layout of `dgx_bw_bitmap_t`;
  - value 0 is always transparent. Other values are drawn as one `color`
    (1 bit), through a map of 15 (4 bits) or 255 (8 bits) indices, or as
    their own values. The same pictures in other colors are another map;
  - `DGX_IMAGE_SILHOUETTE` draws every visible pixel in one color, for a
    shadow or a flash;
  - any of the eight orientations, around the origin of the picture, so a
    mirrored sprite stays where it stands;
  - a clip rectangle with `DGX_IMAGE_CLIP`;
  - the changed area is marked as by the other drawing functions; nothing
    is allocated.

  Any other destination gets `ESP_ERR_NOT_SUPPORTED` and is left
  unchanged. Unlike `dgx_vscreen_to_vscreen()`, the source is constant data,
  not a screen, it is clipped and can be recolored.
  Measured on a CYD (ESP32 at 240 MHz, ESP-IDF 6.0.1, `-O2`), a 40x60
  sprite with about a third transparent, from flash: 4 bits 0.105 ms as it
  is, 0.100 ms mirrored, 0.066 ms clipped to half its width, 0.133 ms
  rotated by 90°; 8 bits 0.108 ms; 1 bit 0.130 ms.
  New host test `test_image`: every depth, orientation, coloring and
  several clips against a plain model, pixel for pixel.

- **Color tables for 8-bit virtual screens** (`dgx_lut.h`). Four functions
  fill the `uint16_t lut[256]` of RGB565 colors that
  `dgx_vscreen8_to_screen16()` and `dgx_vscreen8_region_to_screen16()`
  take. Changing the table changes the colors of the whole frame without
  redrawing it:
  - `dgx_lut_from_rgb()`: entries from an RGB888 palette;
  - `dgx_lut_gradient()`: a ramp from one color to another, such as the
    table of a soft pen from the paper to the ink;
  - `dgx_lut_mix()`: a mix of two RGB888 palettes, to change one into the
    other;
  - `dgx_lut_mix_color()`: a mix of a palette with one color, for a fade to
    black or a flash to white.

  Each fills the entries `first .. first + count - 1` only and skips those
  past 255. A single color is `0xRRGGBB`, as `dgx_rgb_to_24()` makes it.
  Mixing starts from the RGB888 palette every time, so a fade in many steps
  does not gather the rounding errors of RGB565; it rounds to the nearest,
  and the two ends are exact. Nothing is allocated. New host test
  `test_lut`.

- Faster output to a display behind SPI or another bus with a window.
  `dgx_vscreen8_region_to_screen16()`, `dgx_vscreen8_to_screen16()`,
  `dgx_vscreen_to_screen()`, `dgx_vscreen_region_to_screen()` and their
  rotated or mirrored forms `dgx_vscreen_to_screen_oriented()` and
  `dgx_vscreen_region_to_screen_oriented()` now prepare the next part of
  the picture while the bus is still sending the previous one. The bus
  buffer is split into two halves, so no extra RAM is needed: the CPU fills
  one half while DMA sends the other. On SPI the next half is queued
  behind the one under way, so the bus goes on without waiting for the CPU
  to queue it. Before, the CPU filled the whole buffer, sent it and waited
  for the transfer to finish. An area that fits in the buffer is still sent
  in one piece.
  Measured on a CYD (ESP32-2432S028R: ESP32-D0WD-V3 at 240 MHz, ILI9341,
  SPI at 40 MHz, ESP-IDF 6.0.1, `-O2`), for the full 320x240 screen:
  - an 8-bit virtual screen through a LUT in one call: 40.1 → 32.1 ms
    (the pixel data alone takes 30.7 ms on the bus);
  - the same picture in tiles of 64x64: 41.4 → 34.6 ms; 32x32:
    45.4 → 41.3 ms; 32x4: 75.0 → 71.4 ms; in rows of 320x1:
    57.4 → 53.3 ms;
  - a 16-bit virtual screen as it is: 32.7 → 32.1 ms; mirrored or
    rotated by 90°: 41.6 → 32.3 ms.

  Very small areas gain nothing: one call per 1x1 or 2x2 pixels takes the
  same time within 0.6%, and one-pixel-wide columns are about 1% slower
  (69.1 → 70.0 ms for the screen as 320 columns).

- SPI bus: `write_data_async()` queues a long transfer of pixels behind
  the one under way and then waits for that one, instead of waiting first
  and queuing after. When it returns, only the new transfer may still be
  on its way, as before, so its callers see no difference; the bus just
  goes from one transfer to the next with no pause. Window commands and
  short transfers are polled as before.
- New example `sprite_palette_demo` for a CYD: walkers of 4 bits in three
  maps of colors, mirrored around their feet, one with a reflection and one
  clipped to a window; an arrow of 1 bit in the eight orientations; coins of
  8 bits; a day that turns to night, lightning and a fade to black by the
  color table alone. About 28 FPS for a frame of 320x240 drawn anew.
- Examples: `figures_scroll_demo`, `flip_clock_demo`, `hw_morph_demo` and
  `hw_soft_pen_demo` build their tables with `dgx_lut_gradient()` instead
  of a loop of their own. The old loops truncated, the gradient rounds, so
  about a fifth of the entries move by one step of one RGB565 channel.
  `morph_demo` keeps its loop: the glow renderer takes a table of 32-bit
  colors of the screen format, not this one.
- ESP32: an SPI clock of 60 MHz is not available. The clock is 80 MHz
  divided by an integer, so a request for 60 MHz gives 40 MHz, as
  `spi_device_get_actual_freq()` reports. On the CYD 80 MHz shows
  artifacts in the morphing demo, so 40 MHz is the practical limit there.
- Host tests: the test bus of `test_region` and `test_oriented` reads the
  data of a transfer only when it is done with it, as a DMA bus does: when
  the next transfer, a window or a wait comes, or, for a bus that queues
  as SPI does, when the transfer after it has been queued. Code that
  overwrites a buffer still being sent fails these tests.
- docs: the banner for a light page shows the name as a matrix of dots too,
  as the banner for a dark page does; it had the name written by hand. The
  pictures for a light page use colors of a middle brightness, so they can
  be read on a dark page as well, where a viewer does not tell the themes
  apart.
- ST7920: `dgx_st7920_orientation()` has been checked on a real 128x64
  panel; the 0.5.4 entry said it had only been run against a host model.
  All eight orientations are displayed correctly, including partial
  updates of a rotated or mirrored screen. Measured on an ESP32-P4
  (revision 1.3, 360 MHz, ESP-IDF 6.1) with SPI at 1 MHz: a full-screen
  update takes 27.4 ms in the default orientation and 28.5 ms in the other
  seven, so the rotation itself costs about 1 ms. No code changed.

## 0.5.7 - 2026-10-13

- **`dgx_scroll()` returns `esp_err_t` instead of `bool`**: `ESP_OK` when
  the picture is moved or there was nothing to move, `ESP_ERR_NOT_SUPPORTED`
  when the display can neither be read nor scroll that way itself. This
  changes the meaning of the result: `ESP_OK` is 0, so code that tested the
  `bool` of 0.5.5 and 0.5.6, `if (dgx_scroll(...))`, has to compare with
  `ESP_OK` now. When a display cannot do a scroll, scroll a virtual screen
  and send it to the display, in any orientation; the README recipe says so.
- README: recipes come first. After the installation and a minimal example
  the README goes straight to short recipes for the things people look for:
  animation without flicker, a monochrome OLED, a font of your own, a gauge,
  a pie chart and arcs, scrolling text, a scaled or rotated picture,
  morphing, handwritten text, a DSI display without tearing, screen
  rotation, several tasks. Each recipe is a few sentences and a piece of
  code, and points to a complete example and to the detailed document.
- README: a table of the examples with the board each one runs on.
- README: a banner at the top, drawn by DGX itself on a host: the name in
  glowing dots, a pie chart, a Wi-Fi icon, a gauge and arcs, and a line
  written with the handwritten font. There is a version for a dark page
  and one for a light page, both with a transparent background; GitHub
  shows the one that matches the theme. The program that draws them
  is `docs/images/banner.c`. The pictures are not part of the component
  package.
- README: pictures in four recipes, drawn the same way: the bundled fonts,
  a gauge, a pie chart with arcs and a Wi-Fi icon, a handwritten line.
- The details that were in the README moved next to what they describe:
  - MIPI-DSI displays: `docs/dsi-usage-en.md`, with a Russian version,
    `docs/dsi-usage-ru.md`. The README keeps a short paragraph and the
    table of the `frames` argument.
  - `font2c`: `font2c/README.md`, with the options for bitmap and
    handwritten fonts and the pair check.
  - "Drawing from several tasks" now follows the API reference.
- README: the handwritten text recipe is rewritten in three steps: draw a
  text, fit it to the screen, write it stroke by stroke.

## 0.5.6 - 2026-10-13

- **DSI displays: `dgx_scroll()` now moves whole rows of the frame buffer.**
  In 0.5.5 a DSI display was scrolled like any other readable screen, one
  pixel at a time through the screen functions. The result was correct but
  slow: about half a second for a full 1024x600 screen.
  - A bus can now provide an optional `move` function that moves a rectangle
    of the screen to another position. The DSI bus implements it, and
    `dgx_scroll()` tries it first.
  - With two frame buffers, the bus first brings the back buffer up to date
    over the source and destination rectangles. Then `dgx_fb_area_move()`
    moves the frame buffer row by row with `memmove()`, starting from the
    side the picture moves towards. This works in every screen orientation.
  - Measured on a JC1060P470 (ESP32-P4 revision 1.3, JD9165, 16 bits per
    pixel, two frame buffers, IDF 5.5.4): 320x240 scrolled up by 14 rows
    takes 2.7 ms instead of 61.8 ms; the full screen scrolled up by 28 rows
    takes 24 ms instead of 501 ms; a 400x480 chart scrolled once per frame
    takes 15.5 ms instead of 166 ms or more.
  - Verified on the board in three orientations: the same drawing and 296
    scrolls were applied to the display and to a virtual screen, and the two
    were compared pixel by pixel with no differences. `dgx_fb_area_move()`
    is covered by the host test `test_fb_area`.
  - Details are in the section "A picture scrolled" of
    `docs/dsi-display-en.md` and in its Russian version. The bus structure
    is 4 bytes larger.
- **New example: `examples/figures_scroll_demo`**, for a CYD or a
  JC1060P470. It shows the figures and scrolling added in 0.5.5 the way a
  program would use them:
  - a pie chart made of sectors;
  - a Wi-Fi icon drawn with soft-pen arcs;
  - lines of text scrolled in a virtual screen and sent to the display;
  - a chart and a terminal with a fixed header and footer, scrolled directly
    on the display in four orientations: by the panel on an ILI9341, in the
    frame buffer on a DSI display.

  Each page says what does the scrolling and how long one scroll takes, and
  all timings are printed to the log. On a readable display the example also
  checks itself: it draws and scrolls the same content on the display and on
  a virtual screen and compares the two. This is the firmware that was used
  to check and time these features. The 0.5.5 entry says it is kept outside
  the repository, which was true at that time.

## 0.5.5 - 2026-10-13

- **Ellipse, arc and sector: `dgx_draw_ellipse()`, `dgx_draw_arc()`,
  `dgx_solid_sector()`.** With equal radii they draw a circle, its arc and
  its sector.
  - The outline is one pixel wide. Each pixel is chosen by the rule of the
    midpoint algorithm, so with equal radii the result matches
    `dgx_draw_circle()` pixel for pixel. No pixel is more than half a pixel
    away from the curve, measured along its row or its column. Thin ellipses
    keep their tips, which the textbook midpoint walk gets wrong.
  - Angles are in degrees, counter-clockwise from the ray pointing right, as
    seen on the screen. An angle is the direction of a ray on the screen,
    whatever the radii are. The figure is the part between the two rays, and
    a pixel that lies exactly on a ray is included. A span of 360 degrees or
    more gives the whole ellipse.
  - A sector is filled row by row, and identical rows are sent as one
    rectangle. A full-turn sector with equal radii gives the same pixels as
    `dgx_solid_circle()`.
  - An arc takes a pen, like a curve. A hard pen of width 1 draws the
    outline pixels that lie between the rays. Any other pen is the pen of
    `dgx_draw_bezier4()` moved along the arc, with round ends, and
    `DGX_PEN_SOFT` gives it a soft edge on screens that support one. A Wi-Fi
    icon, a dot with quarter-turn arcs above it, is one call per arc.
  - A hard arc is split into straight pieces that stay within half a pixel
    of it, a soft arc into pieces within an eighth of a pixel. With
    half-pixel pieces a small soft circle looks like a polygon: the middle
    of the line was measured up to 0.49 pixels away from the circle, and
    with the finer pieces it is within 0.18 pixels.
  - An arc of a quarter turn or less is drawn as one cubic curve. A longer
    arc is split at the axes, where its points fall on whole pixels.
  - The code is in `src/ellipse.c` and uses no RAM. The pen code in
    `src/bezier.c` is unchanged. Host test: `test_ellipse`.
- **Scrolling a rectangle in any direction: `dgx_scroll()`.** The contents
  of a rectangle move `dx` pixels to the right and `dy` pixels down;
  negative values move them left and up, and both together move them
  diagonally. Whatever leaves the rectangle is lost, and the freed strips
  are filled with a color.
  - The call reads the picture from the screen, so it needs a screen whose
    pixels are kept in memory. A virtual screen with whole bytes per pixel
    is moved in memory one row at a time. Any other readable screen is moved
    pixel by pixel: virtual screens of 1, 4 or 12 bits, monochrome screens,
    displays drawn through a virtual back screen, DSI displays.
  - `dgx_screen_is_readable()` tells whether a screen returns the pixels
    that were drawn on it.
  - Host test: `test_scroll`, on every virtual screen depth and on a
    monochrome screen.
- **Hardware scrolling on displays that cannot be read.** Where the panel
  can scroll by itself, `dgx_scroll()` uses that. This is enabled for the
  ILI9341, which scrolls along the long side of its panel: vertically in
  portrait orientation, horizontally in landscape.
  - It is used when the scroll goes only along that side and the rectangle
    spans the whole screen across it. The parts of the screen before and
    after the rectangle stay in place, like the header and footer of a
    terminal.
  - The panel shows the rows of the scrolled area starting from a different
    row of its memory. No picture data is sent, only the strip that is
    filled.
  - After a scroll a row is no longer stored where it is shown, so every
    drawing window is translated to the place in memory where its rows are
    (`dgx_screen_with_bus_set_area_window()`). Everything drawn later still
    appears where it was asked for. A window that crosses the wrap point is
    sent in pieces: two pieces in portrait, two per row in landscape.
  - The strip that scrolls out is filled before the scroll, so it comes back
    in at the other end already in the fill color.
  - A panel has only one scroll area. After a rectangle has been scrolled,
    it must be filled by a scroll at least as large as the rectangle before
    a different rectangle can be scrolled. Changing the orientation resets
    the scroll.
  - Any other scroll on such a display (across the long side, or diagonal)
    draws nothing and returns `false`.
  - The implementation uses the two MIPI DCS commands 33h and 37h. A driver
    enables it with `dgx_screen_with_bus_scroll_init()` and
    `dgx_screen_with_bus_scroll_way()`. ST7789, ST7735 and GC9A01 have the
    same commands but are not enabled, because no such panel was available
    for testing. A screen with a bus is 12 bytes larger.
- **Measurements on a CYD** (ESP32-2432S028R: ESP32-D0WD-V3 revision 3.1 at
  240 MHz, ILI9341 on SPI at 40 MHz, IDF 5.5.4, `-O2`). The test firmware is
  kept outside the repository. Its code size is 6.0 KB for the ellipse, arc
  and sector and 1.0 KB for the scroll, linked only where they are called.
  - Drawn directly on the display: ellipse outline 50x50 7.6 ms, circle of
    radius 50 7.5 ms; full-turn arc with a pen of 1 8.3 ms; full-turn sector
    7.6 ms, `dgx_solid_circle()` 7.9 ms.
  - On an 8-bit virtual screen: ellipse outline 146 us, circle 87 us;
    full-turn sector 200 us, solid circle 86 us. A Wi-Fi icon (a dot and
    three arcs of radius 16, 32 and 48, soft pen of 5) takes 0.51 ms; the
    same icon drawn with three-point curves, which use half as many pieces,
    takes 0.43 ms.
  - Scrolling in memory: 320x240 at 8 bits, up by 14 rows 2.8 ms, left by 4
    columns 3.0 ms; 320x112 at 16 bits, 2.4 ms and 2.7 ms, plus 15.2 ms to
    send it to the display; 320x112 at 12 bits, pixel by pixel, 26 ms.
  - Scrolling by the panel: 14 rows up in portrait 1.5 ms, of which 1.4 ms
    is filling the 240x14 strip; 3 columns left in landscape 0.42 ms.
  - Sending a picture across the wrap point of a scrolled area: 320x112 in
    landscape 32 ms instead of 15 ms; 240x112 in portrait 13.0 ms instead of
    11.4 ms.
  - Hardware scrolling was run on the board in four orientations, two
    landscape and two portrait, with the addresses along the long side
    running in either direction. No scroll was refused, and the pictures
    were checked by eye on the panel: a chart extended at its edge, a
    terminal with a fixed header and footer, and a frame drawn at the edges
    of the area after scrolling. The driver and the window translation are
    covered by the host test `test_panel_scroll`, which runs them against a
    model of the controller built from its datasheet.
  - Pixel-by-pixel scrolling of a DSI display was not run or timed.
- docs: the format of a handwritten font is no longer copied into this
  repository. `docs/hw-font-ru.md` used to carry a copy of
  `font-format-ru.md` from the hw-fonts editor, and the copy fell behind. It
  now links to that file and keeps only what belongs to DGX: the converter
  with its pair check, the tables, and glyph placement by the glyph fields.
  The README, the handwriting guides, the examples and the comment in
  `include/dgx_hw_font.h` point to the editor for the format. The rules for
  drawing connections ("Как рисовать связи"), which the 0.5.4 entry places
  in `docs/hw-font-ru.md`, are in the editor's file as well.

## 0.5.4 - 2026-10-13

- **a pen with a soft edge: `DGX_PEN_SOFT` added to the width of a pen**,
  `DGX_PEN_SOFT | 2`, in whatever draws a curve by a pen: `dgx_draw_bezier3()`,
  `dgx_draw_bezier4()`, `dgx_bezier3_begin()`, `dgx_bezier4_begin()` and what
  is built on them, the handwritten text, its writing and its morphs. The
  color of the curve is then an amount of ink, that of a pixel the pen covers
  whole, and a pixel on the edge of the line gets the share of it the pen
  covers, half a pixel either way from where a hard edge would be. A pixel
  keeps the larger of what it has and what it is given, so joints and
  crossings get no darker and a line drawn twice is the line drawn once. A
  soft pen with color 0 takes the ink off every pixel it touches at all:
  nothing is left around a letter taken off by the pen that wrote it. A text
  written in any number of steps is still, byte for byte, the text drawn at
  once. It takes a pixel that is an amount of ink, a byte of a virtual screen
  of 8 bits a pixel, sent to the display through a table that runs from the
  color of the paper to the color of the ink; on any other screen a pen asked
  to be soft draws as a hard one. Without `DGX_PEN_SOFT` nothing has changed:
  the edge is hard on every screen, and a hard pen with color 0 takes off the
  pixels of a hard line as before;
- the ends of the straight pieces of a soft line are not brought to whole
  pixels, only the ends of the curve are whole. It is this, more than the
  edge, that makes a thin line lighter: the name of a place written with a
  pen of 2 in a band of 320x46 takes 2068 pixels of ink instead of 2387, and
  a picture drawn 8 times larger and reduced takes 2101. A soft line of an
  even width runs half a pixel to the right and down of its points, between
  pixels: a dot of a pen of 2 is a square of 2x2 there and is not spread
  over 3x3;
- a soft piece is a bar with soft sides and straight ends, not a rectangle
  with a disc. Where the line turns little at a joint the two bars are made
  longer and meet in a corner, which gives no pixel more than a sixteenth of
  its ink over a round joint; a sharper joint gets the part of a disc that
  lies between the two pieces, an end of a curve the half of a disc past it;
- writing a text takes less time. The bend of a curve is no longer found
  when its number of pieces is given, as it is for every stroke of a
  handwritten font. The soft pen calls nothing: the functions of the C
  library lie elsewhere in flash, and on an ESP32 a miss of the flash cache
  costs more than the function. `hw_font.c` and `bezier.c` are next to each
  other in the list of sources, so that their code lies side by side in flash
  and not on the same lines of the cache. On a CYD, ESP32 at 240 MHz, one
  program with 0.5.3 and with this, the soft pen now against the hard one of
  0.5.3: three lines of 117 strokes, 120 with the font as it is now, at a
  scale of 0.3 with a pen of 3 take 7.0-8.4 ms instead of 18.2, written in
  1000 steps 16.5-17.5 ms instead of
  28.3, the name of a place of 89 strokes with a pen of 2 takes 4.0-4.3 ms
  instead of 11.8; a frame of a morph of two words takes 2.1-3.4 ms instead
  of 2.3-3.6. A range is several builds of the same code: the time depends
  on how the font fell in the flash cache;
- the hard pen is faster on a virtual screen of 8 or 16 bits a pixel with
  linear memory: it writes the rows of its figures into the memory of the
  screen itself and does not ask the screen for every row, counts the chord
  of a disc in 32 bits and rounds the ends of the pieces in place. In one
  build, as it was and now: the name of a place with a pen of 2 takes 3.80 ms
  instead of 4.48, a text at a scale of 1 with a pen of 9 takes 7.65 ms
  instead of 10.45. Its pixels are the same: 80 000 random curves came out
  byte for byte as before. On other screens it draws as it did. In a small
  text the hard pen is now 5-14% faster than the soft one, at a scale of 1
  the soft one is 1.6 times as fast;
- fixed: a curve of a hard pen of an even width from 4, drawn part by part
  with `dgx_bezier_draw_to()`, could get a pixel the curve drawn at once has
  not, 39 of 40 000 random curves did. The disc of a pen stopped just past a
  turn stuck out of the disc of the piece before, for the axis of an even pen
  runs half a pixel beside the way. That disc is now cut by the start of its
  piece. Finished curves and curves drawn at once have the pixels they had;
- `CONFIG_DGX_HW_FONT_IN_IRAM` and `CONFIG_DGX_BEZIER_IN_IRAM`, off by
  default and for an ESP32 only, keep the code that lays out a handwritten
  text and the code of the pen in IRAM, 4.1 and 9.3 KB. On an ESP32 code and
  the tables of a font are read through one flash cache of two ways, and the
  time of a text depends on where the linker has put the font: with one
  code and 25 places of the font, going through the strokes of the name of a
  place takes 0.75-1.21 ms and drawing it with a soft pen 3.80-5.00 ms.
  With both options it takes 0.74 and 3.79 ms at every place. IRAM of an
  ESP32 is no part of the heap; a program with Wi-Fi may have little of it
  left. On an ESP32-P4 the place of the font makes no difference. Putting
  the symbols of the font in the order of the frequency of letters was tried
  and gives nothing. See docs/pen-en.md, "The flash cache";
- a hard pen of 1 pixel is counted in whole numbers, without `lroundf` for
  every pixel, and writes its pixels into the memory of such a screen: the
  name of a place takes 2.19 ms instead of 3.14. Its pixels are the same;
- `font0ss`: the two dots of ä, ö, ü, Ä, Ö, Ü, ё and Ё are 24 cells apart, not
  18 (16 for Ё). At the size of the name of a place, 0.19 of a pixel a cell,
  18 cells are 3.1-3.4 pixels between the centres, and a pen of 2 left a gap
  of one pixel that the eye did not see. Ä is 3 cells wider for it. A colon
  has 6 cells before it and 16 after, not 12 and 28: "::" took 104 cells,
  nearly as much as "M", and is read as one sign. Between digits such a colon
  stands too close, and they have one of their own, "∶", U+2236: two dots one
  above the other at a third and two thirds of the height of a digit, with
  12 cells before it and 28 after. A time in a line is written with it,
  "12∶34".
  155 symbols. The letters of three stems are wider: m, т, ш and щ 1.4 times
  and w 1.2 times along the line, 73, 73, 81, 96 and 80 cells instead of 53,
  53, 58, 69 and 67. Their stems stood 18-23 cells apart where the two stems
  of n stand 30-34, and with a pen of 9 cells such a letter ran together at a
  small size; now they are 25-29 apart. A line with these letters is longer
  for it. The end connections of П and Т go on from the ends of their last
  strokes: they started from the middle of the foot, and in joined writing
  the tip of the foot and the connection beside it made a fork. The foot of
  П is half as long for it and ends where the connection used to start;
- an 8-bit virtual screen goes to a DSI display through a table of colors
  nearly twice as fast. `dgx_vscreen8_region_to_screen16()` and
  `dgx_vscreen8_to_screen16()` make the colors ready by bands of up to 64 KB
  in memory the bus gives and hand every band to the bus by its rows, where
  the bus has that way, so the 2D DMA and not the processor carries them into
  the frame buffer. A rectangle of 367 thousand pixels takes 20.7 ms instead
  of 37.2 on an ESP32-P4, and the move of `examples/hw_soft_pen_demo` runs at
  25.5 frames a second instead of 17.7. The memory, internal RAM, is taken
  for the time of the call. Other buses are served as before;
- a table of two colors needs no processor on a DSI display with two frame
  buffers. `dgx_vscreen8_region_to_screen16()` tells a table that is two
  colors and what lies between them, as a program makes for a screen a pen
  with a soft edge draws on: no color of it is further than a step of red,
  green or blue from the straight way between its first and its last. The
  bus then fills the rectangle with the first color, and the pixel
  accelerator of the ESP32-P4 mixes the second into it by the bytes of the
  screen. A rectangle of 367 thousand pixels takes 10.6 ms where bands
  through the table take 17.1, and `examples/hw_soft_pen_demo` moves its
  lines at 31.2 frames a second. The first and the last color come out as the
  table has them; between them a channel may differ from the table by a
  step, 3.2% of the range of red or blue and 1.6% of green: 2.3% of full
  brightness at most and 0.5% on the average with the colors of that
  example. No call is new; the bus interface has `write_ink` for it, NULL for
  a bus that cannot;
- the last argument of `dgx_vscreen8_to_screen16()` and
  `dgx_vscreen8_region_to_screen16()` is flags, not a bool: `true` and
  `false` mean what they did, `DGX_LUT_TRANSPARENT` and nothing, and
  `DGX_LUT_EXACT` asks for the colors of the table to the last bit, for a
  program that does not want its two colors mixed by hardware. It changes
  nothing where there is no such hardware;
- `font0ss` follows the editor: the connections of 37 symbols are drawn
  anew by the rules now written down in docs/hw-font-ru.md, "Как рисовать
  связи". An end connection starts on the drawing of its letter and goes on
  the way its stroke goes (Н, Г, Р, У, Ф, B, F, H, P, T and others), a begin
  connection ends the way the letter starts (о, o, q, ö), «в», «ф» and «У»
  have end connections of two elements. 692 elements instead of 689; the
  writer needed no change for it;
- `dgx_bezier_t` is 128 bytes instead of 116, `dgx_hw_writing_t` 348 instead
  of 336. The code of the pen is 9.9 KB of flash instead of 3.8 where the
  virtual screen is built in, 4.6 KB where it is not, and takes no RAM;
- docs: `docs/pen-en.md` and `docs/pen-ru.md`, a technical note on how the
  two pens are built: their figures, what they count with, what they call,
  the flash cache of an ESP32 and what all of it costs, with what was tried
  and did not stay;
- added `examples/hw_soft_pen_demo`: four lines written with a soft pen on a
  CYD or on a JC1060P470 board with an ESP32-P4, by the target it is built
  for, two of them getting lower and moving up to make room for the other
  two, and all of it taken off by the same pen with no ink.
  `examples/hw_morph_demo` draws with a soft pen too;
- host tests: `test_soft_pen` checks the share of a pixel against a round pen
  along the same pieces, writing in steps, drawing twice and taking off;
  that a pen is hard unless asked to be soft, on an 8-bit screen as on a
  16-bit one; that a hard pen puts the same pixels whether it writes the
  memory of a screen itself or asks the screen for them. `test_bezier` draws
  curves of an even pen with sharp turns in steps;
- fixed: the 8-bit parallel bus drew nothing right on an ESP32 and an
  ESP32-S2. The bus sent a command on its own and pixels after it as a
  transfer of data alone, a command of -1 for the I80 driver of IDF. The
  driver of an ESP32-S3 and an ESP32-P4, the LCD_CAM peripheral, sends no
  command then. The driver of an ESP32 and an ESP32-S2, the I2S peripheral,
  sends the command byte whatever it is: 0xFF went out before every block,
  and the display took the pixels for parameters of that. Now a command is
  held back until its data comes and goes in one transfer with it, as on the
  DSI bus, and a screen on this bus sends every block of pixels with the
  command that writes memory: the window is told to the display when pixels
  come, and a block that goes on where the one before ended has the window
  set anew, to what is left of it, one or two short commands for every 4000
  bytes. One code for both drivers. On an ESP32 the driver also sends pixels
  two bytes at a time and adds a byte to an odd number of them; now a
  command follows every block, and the display drops that byte. Pixels of 12
  bits, which share bytes, go the old way and need a chip with LCD_CAM.
  Checked on the host against a model of what the display gets from each of
  the two drivers, `test_p8`: the code of 0.5.3 fails it for an ESP32 and
  draws right for an ESP32-S3. Built for an ESP32 and an ESP32-S3 under IDF
  5.5.4 and for an ESP32 under 6.1. Not run on a display: there was no board
  with such a bus;
- fixed: `dgx_gauge_init()` drew nothing, its loop went over the active
  steps of a gauge that has none yet. It draws the empty ring now.
  `dgx_gauge_set_value()` and `dgx_gauge_redraw()` are one batch each, so a
  screen that shows by batches shows the steps together;
- `dgx_st7920_orientation()` was an empty function. It sets how the screen
  lies on the panel now. The controller has no command for it, so the driver
  turns the picture where it sends it; with the axes swapped the screen is
  64x128 in the same memory, and what was drawn before the call is cleared.
  A screen that is not turned is sent as before. Checked on the host against
  a model of the controller in all eight orientations, `test_st7920`; not
  run on a panel. `CONFIG_DGX_ENABLE_ST7920` needs the SPI bus and nothing
  else: the driver speaks the serial protocol of the controller, and with an
  I2C or a parallel bus it could not work;
- fixed: `dgx_delay()` rounded a delay down to ticks. At 100 ticks a second,
  the default of ESP-IDF, a delay under 10 ms was no delay: the reset pulse
  of the JD9165, 5 ms, and the 9 ms the ST7735 is given after a command. It
  is rounded up now and a tick is added, for the tick under way may end at
  once: a start-up takes a few ticks longer;
- a turned virtual screen goes to a display through one window:
  `dgx_vscreen_to_screen_oriented()` and
  `dgx_vscreen_region_to_screen_oriented()` gather every row of the display
  from the source in the order the turn asks for and send it through the
  buffer of the bus. They used to set the pixels one by one, and on a
  display behind a bus every pixel was a window and a transfer of its own. For a source of
  8, 16, 18 or 24 bits a pixel kept as rows in memory; the pixels are the
  same, `test_oriented`. Not timed on a board;
- fixed: a window set off the screen was not set at all, and pixels sent
  after it went into the window before. They are dropped now. No call of the
  library sets such a window; a driver of one's own could;
- the common `fill_rectangle` of a screen that has no draw buffer took one
  from the heap only for a rectangle of more than 64 bytes and refused a
  smaller one, and with a bus that has no buffer it never ended. No screen
  of the library came there. `get_pixel` of a display behind a bus sent a
  window and the command that reads memory to return 0; it sends nothing;
- removed what was not used: `src/drivers/vscreen_bw_functions.c`, which no
  build took, and the transfers of a window in the SPI bus that have not
  been queued since the window went by polling, 5 of them, about 0.2 KB of
  RAM by the size of the structures; not measured on a board;
- `dgx_ili9341_init()`: the header and the README say what `cbo` means
  there. `DgxScreenRGB` sets the BGR bit of the controller, the other way
  round from the other drivers, for the usual modules show red as red so.
  Nothing changed in the driver;
- host tests: `test_p8` and `test_p8_lcdcam`, `test_st7920`, `test_oriented`,
  `test_gauge`. The window code of a screen behind a bus,
  `src/dgx_spi_area_protocol.c`, is built into the host tests itself and has
  no stand-in there any more.

## 0.5.3 - 2026-10-12

- **with `DgxDsiTwoFrames` the bus no longer sets the pace of a program.**
  The end of a batch used to be the order to show it, and the drawing that
  followed waited until the display had: a batch a frame. Now the end of a
  batch tells that there is a picture to show, and the display takes it
  where its frame ends. A batch that comes before that goes into the same
  picture: the display is told to stay with the frame buffer it reads, the
  batch is drawn, the display is told again. So what is drawn in the time of
  a frame is shown together, by one change of the frame buffers, whoever
  drew it. Tasks that draw each its own part of the screen used to get the
  frames in turn, three tasks a third of them each; on an ESP32-P4 three
  tasks that each put a part of 320x100, or a band of 1024x168 of which
  little is redrawn, to the display now get 61 pictures a second each
  instead of 20. A program that draws more often than frames are shown gets
  the last of what it drew into every frame, and has to hold itself back if
  it relied on the wait, see `dgx_dsi_frame_ended()` below. Which of several
  tasks draws when is the program's business as well, and they still have to
  draw on a screen one at a time. A batch does not join a picture when the frame is about to end, by
  the time the longest of the last batches took and 2 ms, and when the
  picture has been kept back over an end of a frame once: it waits then;
- with `DgxDsiTwoFrames` a large piece the frame buffer lacks of the other
  one is not copied when a picture is finished. A row has to be whole when
  the display comes to it, not when the display is told of the picture, so
  the piece is copied after the display has taken the picture, by the 2D
  DMA, which writes twice as fast as the display reads: started from the
  interrupt that tells the end of the frame, one piece after another from
  the top. Until then a batch that goes into the same picture may draw over
  the piece, and then it is not copied at all. With three tasks and bands of
  the whole width less than 1 MB is copied in 10 seconds instead of 411, and
  a batch
  that follows a large one elsewhere takes half the time and less: a square
  of 48x48 after a fill of the whole screen 0.6 ms instead of 8.6, a band of
  200 rows in two places in turn 2.8 ms instead of 5.5. Drawing that would
  write over a piece not copied yet waits for it; a task that waits for the
  display copies the pieces itself meanwhile. The speed of the copy is not
  assumed: the bus times its transfers, and a piece that would not be sure
  to stay ahead of the display is copied at once, as before. For 16-bit
  color only: at 24 bits the display reads half as many bytes more in the
  same time, and pieces fell behind it. Needs the 2D DMA
  (`CONFIG_DGX_DSI_HARDWARE_COPY`) and 0.85 KB of RAM with two frame
  buffers;
- `dgx_dsi_counters()` gives what a display on the DSI bus has done since it
  was started: frames sent, changes of the frame buffers, batches, batches
  that joined a finished picture, ends of frames a finished picture was kept
  back over, waits for the display and for the scan with their time, bytes
  copied from one frame buffer into the other and how many of them after the
  display took the picture, the speed of the 2D DMA as the bus measured it.
  A bus takes 0.2 KB more RAM;
- `dgx_dsi_frame_us()` tells how long a frame of a display on the DSI bus
  takes, so that a program can keep the pace of the display by its own
  clock now that the bus does not hold it back. Reckoned from the timings
  of the panel at first, 16412 us for the JD9165 panel; with two frame
  buffers and behind the scan it is the time of the frames counted from
  half a second on, 256 of them at a time, 16417 us on the same board.
  `dgx_dsi_frame_ended()` tells when the last frame ended. By the two a
  program aims a picture: it starts it so as to finish it a little before a
  frame ends, by how long its last pictures took; `demo_pace()` of
  `examples/dsi_demo` does that. A task that draws a picture every second
  frame got 302 of 303 pictures two frames apart so; by the clock alone it
  was chance, all of them in one run and half in another;
- `dgx_dsi_bench()` measures on the board at hand the numbers a DSI bus
  decides by: from what size on a rectangle is copied by the 2D DMA, rows of
  a program are moved by it and a rectangle is filled by the accelerator,
  how fast the processor writes through a window and the cache brings out,
  how much room a transfer needs to start. They depend on the
  chip, its memory and the display, and the bus had those of one board
  built in. It works in memory of its own, half a megabyte of PSRAM given
  back at the end, while the display runs, for a running display takes its
  share of the memory: nothing on the screen changes. It takes 0.07 s, so
  it is not run by the bus and not at every start: what it gives is a flat
  structure of 40 bytes, `dgx_dsi_tuning_t`, which a program keeps, in NVS
  for one, and gives to the bus by `dgx_dsi_tune()`; `examples/dsi_demo`
  does that. Numbers of another version, another panel or another color
  depth are not taken. `dgx_dsi_tuning()` reads what the bus has. A bus that
  is given nothing works with the numbers it had before. On the board they
  were taken on the measured ones choose the slower way no more often than
  those; rows of a program go by the 2D DMA from 4.5 KB instead of 16, which
  is the faster way for the sizes between. A bus takes 48 bytes more RAM;
- `dgx_dsi_tiles(bus, width, height)`, an optional call that answers by an
  `esp_err_t`, gives the size of
  the tiles a display with two frame buffers keeps what one of them lacks
  by: before the constructor of the display, or between two batches of
  drawing, when the bus waits for the display to take the finished picture
  and makes its maps anew: 11 ms on average and up to 23 ms, so the size is
  to be chosen once and not changed as a program goes;
- **the tiles of a display with two frame buffers are 32x4 pixels, were
  32x8.** The sizes were compared on the nine demos of DGX run on an
  ESP32-P4 and on text of bitmap fonts. Tiles of 32x8 are the fastest on
  every demo, but tiles of 32x4 are only 0 to 3% slower there, which is not
  seen, and 6% faster on such text and 28% faster on pixels set here and
  there, which is. The maps take 0.6 KB of RAM more for a panel of 600
  rows. Tiles one row high are 2.6 times as fast on such pixels, up to one
  and a half times slower on lines, narrow bars and fills, and take 4.2 KB
  more than tiles of 32x8. `dgx_dsi_tiles(bus, 32, 8)` gives the size that
  was;
- the README has a section on drawing from several tasks: what a screen, a
  bus and a virtual screen keep between calls, why a screen takes one task
  at a time, and two ways for a program with several sources of pictures:
  messages to one task that owns the display, which is the way to even
  motion and keeps clear of inversion of priorities, or a mutex of the
  program around a batch. Measured on an ESP32-P4 with three sources that
  each redraw a band of 1024x168 whole, a picture every second frame: by
  messages 302 of 303 pictures of each came two frames apart; with a mutex
  from 170 to 302 of them did;
- fixed: three commands the JD9165 driver sets its controller up with never
  reached the display. They are the registers 0x2A, 0x2B and 0x2C of page 1
  of the controller, the same numbers as the commands of the window, and
  the DSI bus took them for those: it answered the commands of the window
  from the moment it had a frame buffer, which is before the driver sends
  its table. Now it does so from `dgx_dsi_video_start()` on.

## 0.5.2 - 2026-10-12

- **`dgx_jd9165_init()` takes one more argument**, `frames`, the way the
  display is updated. A display on the DSI bus reads its frame buffer all the
  time, also while it is drawn into, so a picture that changes over much of
  the screen may be seen half updated for a frame. There is no way around it
  that suits every program, so the program chooses one of three.
  `DgxDsiOneFrame` is what there was: one frame buffer, drawing shows at
  once. `DgxDsiTwoFrames` draws into a second frame buffer and shows a batch
  whole from the next frame on; nothing tears, for one more frame of PSRAM
  and at most a batch a frame. `DgxDsiOneFrameAfterScan` keeps one frame
  buffer and starts what is put to the display when the scan of the display
  is out of its rows: a compromise, a picture that comes from a virtual
  screen is whole, a batch drawn on the display itself is not shown as one.
  `dgx_dsi_video_setup()`, which a driver calls, takes the same argument;
- a part of a 16-bit virtual screen goes to a DSI display by the 2D DMA of
  the chip when it is 16 KB or more and the screen is not turned. The DMA
  exchanges the bytes of the pixels on the way and writes twice as fast as
  the display reads. On an ESP32-P4 a whole screen of 1024x600 goes in 8 ms
  instead of 34, a part of 320x100 in 0.5 ms instead of 1.1. A bus may now
  have a function `write_rows` for that; a virtual screen offers its rows to
  it before it sends them through the window;
- a large rectangle on a DSI display is filled by the pixel processing
  accelerator of the chip, in any orientation, 16 and 24 bits: the whole
  screen in 3.5 ms instead of 16.4, 100x100 in 0.13 ms instead of 0.18, a
  column of the height of the screen in 0.15 ms instead of 0.5. Short runs
  stay with the processor, text and lines take the time they took;
- `CONFIG_DGX_DSI_HARDWARE_COPY`, on by default, turns the two off; they
  cost 0.8 KB of RAM. Bars moving over the whole screen through a virtual
  screen: 44 frames a second instead of 20 with one frame buffer, 43 instead
  of 20 with two and none broken; in a band of 200 rows 61 instead of 46
  with two. Behind the scan the DMA and the accelerator stay ahead of it, so
  with `DgxDsiOneFrameAfterScan` such a part or rectangle is seen whole, the
  whole screen as well, on one frame buffer;
- with two frame buffers the one drawing goes into lacks what the last batch
  drew. The bus keeps that by tiles of 32x8 pixels, two maps of a bit a tile,
  600 bytes for 1024x600, and copies a tile when something is first drawn in
  it or read from it, the rest before the batch is shown, large pieces of
  the rest by the 2D DMA. What a rectangle or a window sent whole covers is
  not copied; a window that is left before it is full gets what its pixels
  did not reach. The work of a batch against one rectangle around all that
  was drawn: a line from corner to corner erased and drawn 1.9 ms instead of
  21, two squares of 48x48 far apart 0.3 ms instead of 5.9, 2000 pixels all
  over the screen 7.4 ms instead of 16.7, strips of nine bars 17 ms instead
  of 32; a gradient of 256x100 set pixel by pixel 14.3 ms instead of 12.9,
  which is what a look at the maps costs for every pixel;
- the 2D DMA is driven through a private interface of IDF,
  `esp_private/dma2d.h`, and one field of a register of the chip is set
  directly: IDF 6.0.3 and later set up the exchange of bytes for pixels of
  3 bytes only, and a transfer of 16-bit pixels never ends there. Checked
  with IDF 5.5.4, 6.0.3 and 6.1;
- where the driver of IDF has it, in 5.5.5, 6.0.3 and 6.1, the bus is told
  where the display takes a frame buffer by `on_frame_buf_complete`; there,
  and with the older `on_refresh_done` on chips of a revision below 3, a
  batch finished in the last 2 ms of a frame does not wait a frame more.
  Which of the two the IDF has is found out from its header when the
  component is built, not from its version;
- `docs/dsi-display-en.md` and `docs/dsi-display-ru.md`: what was measured
  on a display on the DSI bus and why its updates are made the way they are;
- `examples/dsi_demo`: bars moving sideways, a scene that shows tearing, and
  `CONFIG_EXAMPLE_LCD_TWO_FRAMES` to see it gone.

## 0.5.1 - 2026-10-11

- the DSI bus moves rows of 16-bit pixels into the frame buffer by 4-byte
  words, two pixels at once with their bytes exchanged in the word, where a
  row is 16 pixels or longer and the screen is not mirrored or turned. On an
  ESP32-P4 a whole virtual screen of 1024x600 goes to the display in 34 ms
  instead of 38, a part of 320x100 in 1.1 ms instead of 1.3. A pixel written
  as one 16-bit value was measured too and is slower than two bytes;
- host tests stop at the first report of the sanitizer of undefined behaviour:
  a word written at a wrong boundary is an exception on an ESP32 and only a
  line of text on a PC.

## 0.5.0 - 2026-10-11

- added a MIPI-DSI bus for ESP32-P4, `dgx_dsi_init()`
  (`CONFIG_DGX_ENABLE_DSI`). A display on it is sent a frame buffer in PSRAM
  all the time. For a driver the bus is a display with memory of its own: it
  takes the window and the pixels that follow, as an SPI display does, and
  puts them into the frame buffer in the byte order that buffer has. The
  orientation is carried out by the bus where pixels are put, so all eight
  work with any display, and a pixel can be read back. A pixel and a
  rectangle go straight into the frame buffer. What is drawn is brought out
  of the cache of the chip when the screen is updated, and on the way when a
  batch is long, so it shows in the order it is drawn;
- added a driver of JD9165, `dgx_jd9165_init()` (`CONFIG_DGX_ENABLE_JD9165`):
  1024x600 on two DSI lanes, 16 or 24 bits a pixel, with the commands of the
  7-inch panel of the Guition JC1060P470 board;
- added `examples/dsi_demo` for that board: a test card, ramps of colors that
  show 16-bit color against 24-bit, lines, circles, triangles. Its README has
  what the size of the PSRAM cache costs in internal RAM and gives in speed;
- lines and circles are one code for every screen now, made of the pixels and
  the rectangles a screen draws itself, so a figure has the same pixels on a
  display, on a color virtual screen and on a monochrome one. A line is
  Bresenham's and has the same pixels whichever end it is given from; before,
  a third of the lines depended on the direction, and a pixel could lie 0.86
  of a pixel off the true line, now it is 0.5 at most. A circle is the
  midpoint one, walked for an eighth and reflected; the outline used to send
  every pixel to a display twice. A solid circle is filled by rows, rows of
  one width as one rectangle. **The pixels of lines have changed**, those of
  circles on displays and monochrome screens at radii 4, 11, 134 and 373;
- a color and a monochrome virtual screen take a row and a column of one
  pixel a short way of their own inside `fill_rectangle()`: lines and circles
  are made of them, and the checks a rectangle needs cost more than a few
  pixels. A 16-bit virtual screen is filled by 4-byte words;
- `DGX_FILL_BUFFER` is removed. `dgx_fill_pixels()` fills a run of pixels in
  a buffer for every depth, by words where the bytes of a pixel repeat;
  `dgx_fill_pixels_16()` and `dgx_fill_rows_16()` are the 16-bit case for a
  row and for rows one under another;
- the tables of commands a display is set up with are no longer kept in RAM:
  `dgx_lcd_init()` sends their data through the buffer of the bus. With an
  ILI9341 that is 576 bytes of RAM back; the display is sent the same bytes;
- fixed: a build without the SPI bus did not link, the window code of a
  display always took functions of that bus;
- measured on an ESP32 at 240 MHz against 0.4.9, RAM use the same but for
  the 576 bytes: on an ILI9341 over SPI the outline of a circle is 3.2-3.6
  times faster and a solid circle 1.25-1.3 times, lines, fills and text are
  as they were. On a 16-bit virtual screen a fill of 320x240 takes 350 us
  instead of 1016, a column of 100 pixels 2 us instead of 22, a steep line is
  1.8 times faster, a solid circle up to 2.7 times. On an 8-bit one a steep
  line is 2.5 times faster, circles 1.8-1.9 times, text 1.1 times. On a
  monochrome screen lines are 1.4 times faster, the outline of a circle up to
  5.4 times. Nothing measured is slower;
- host tests: `test_fb_area`, the frame buffer of the DSI bus against a model
  that places every pixel on its own; `test_pixels`, a run filled at once
  against pixels set one by one for every depth; `test_fill`, a rectangle of
  a virtual screen against the same; `test_circle`, lines and circles against
  the algorithms as the textbooks give them.

## 0.4.9 - 2026-10-10

- the glow renderer keeps no frame of colors any more: `dgx_morph_glow_present()`
  maps brightness to colors on the way to the screen, row by row through the
  buffer a display sends from, or right into the pixels of a virtual screen.
  A glow takes 2 bytes a pixel instead of 4 for 16-bit color and instead of 5
  for 18- and 24-bit color; what is shown is the same, byte for byte. An
  18-bit display now gets the frame in transfers of rows and not pixel by
  pixel;
- `dgx_morph_glow_blur()` in one pass no longer takes a copy of the frame: it
  is made row by row on the way to the screen, on four rows, with the same
  result. With the blur on, a glow takes 2 bytes a pixel instead of 5 for
  16-bit color. More passes and filters of one's own get the copy as before,
  made when it is first needed;
- added `examples/weather_morph_demo`: the weather symbols a clock shows,
  one large symbol into the next, in two orders shown in turn. In the first
  every step is one a clock makes, the weather turning into a neighbouring
  one or the day into the night; in the second each weather goes by day and
  then by night;
- a host test of a letter getting its two dots, u to ü and the like: the
  dots bud off the cells of the letter that stay, each from a cell of its
  own, and flow back into them with `DGX_MORPH_ORPHANS_MERGE`.

## 0.4.8 - 2026-10-10

- added `dgx_morph_create_with()`, `dgx_morph_create()` with options: a
  second way for an old cell that nobody took as a source and that is not
  in `to`. By default such a cell fades where it is, as before; with
  `DGX_MORPH_ORPHANS_MERGE` it flies into the nearest cell of `to`, static
  or arriving, and goes out there, so the bottom bar of an "E" is swept into
  the foot of the stem of an "F" instead of melting in place. The nearest
  cell is found along the figure first: a cell next to a cell of `to` takes
  it, the others take the cell of a neighbouring orphan, wave after wave, so
  a bar flows whole into the stem it touches and not partly up into a nearer
  bar; a piece cut off from everything looks by the rings of
  `dgx_morph_scan_vector()`. `merge_radius` bounds the way both ways, 0 is
  no limit. The flights are in a new array `merging` at the end of
  `dgx_morph_t`; `dgx_morph_draw()` draws them full to the middle of the way
  and fading by smoothstep to nothing at the end, where the tail meets the
  head, so the last frame is the clean `to`. `segments`, `static_points` and
  `fading_points` are what they were, and a plan without the option is the
  same bit for bit. On an ESP32 a plan between any two weather symbols
  takes 3.3 ms on average and 9.3 ms at most with the merge, against 2.6 and
  7.7 without; within 8 cells 3.2 and 7.8, with 88% of the orphans merging
  and a flight of 3.7 cells on average. Weather that follows one another
  takes 2.0 ms against 1.6, and every orphan finds a cell within 8. A frame
  costs the same: `examples/glyph_morph_demo` on a CYD runs at 67 frames a
  second either way
- `examples/glyph_morph_demo` has the mode and the radius as defines at the
  top of `main.c`, merging within 8 cells by default, and shows three
  sequences in turn, each with a renderer of its own: digits, beginning with
  E, F, 8, 3, 0, 1 to compare the modes on; the weather symbols a clock
  shows, each by day and then by night, 42x39 cells at 5 px a cell, 45 frames a second;
  the letters

## 0.4.7 - 2026-10-09

- added `dgx_vscreen8_region_to_screen16()`: a rectangular part of an 8-bit
  virtual screen expanded into a 16-bit screen through a LUT, cut by the
  source and by the destination. `dgx_vscreen8_to_screen16()` is that
  function for the whole source and gives the same pixels as before
- added `dgx_screen_take_dirty()`: takes the area a screen has changed in
  since the last time and clears it, without `update_screen()`. With a batch
  kept open on a virtual screen, only what was drawn is sent to the display:
  a step of a pen instead of the whole band. Fill, circles, thick curves,
  writing by a pen and frames of a handwritten morph were checked to mark
  every pixel they change. On an ESP32 with an ILI9341 at 40 MHz a band of
  320x100 takes 16.7 ms whole, a step of a pen 0.09 ms, the place of one
  digit of 60x100 3.2 ms

## 0.4.6 - 2026-10-09

- `font2c` names the symbols of a handwritten font whose own parts stand
  closer than the distance pairs are checked by, such as a dot over a letter
  that a thick pen joins to it
- `font0ss`: the dots stand further from their letters and from each other.
  A dot over "i" was 8 cells from the letter and a pen of 9 cells joined
  them at any size; the dots of "Ö" were 3 cells from it, the two dots of
  "ö" 12 cells apart. The dots of "i", "j", "ё", "ä", "ö", "ü" are on one
  line 22 cells above the lowercase letters, those of "Ё", "Ä", "Ö", "Ü" at
  the top of the cell, and two dots of a letter are 18 cells apart. These
  symbols are taller by 5 to 16 cells
- `font0ss` has a minus sign, U+2212: a line of 50 cells at the middle of
  the digits, 60 cells above the base line. The hyphen-minus "-" stays where
  it is, in the middle of the lowercase letters, 31 cells lower: a name such
  as "Ростов-на-Дону" comes with it. A number is to be written with "−" by
  the code that prints it. The font has 154 symbols

## 0.4.5 - 2026-10-09

- the handwritten font `font0ss`: more space around the punctuation that
  has a dot on the base line. A period, a comma, a colon, a semicolon and
  an ellipsis stand 12 cells further from both neighbours, an exclamation
  and a question mark from the symbol before them. At a small size the dot
  touched the foot of "1" and "2" and the tail of "9": "1.1" and
  "1.9" read as one line. A text with these marks is wider now, 24 cells
  for a period
- `font0ss`: a lowercase letter after "Ф" and after an opening bracket stood
  under them closer than a pen is thick ("Фи", "Фр" at 8.6 cells with a pen
  of 9). "Ф" has 24 cells after it instead of 16, the bracket 18
- `font2c` checks the pairs of symbols of a handwritten font: after
  converting it names the pairs that stand closer in a line than the symbol
  space of the font, by the distance between the lines of the pen in cells.
  `-g cells` sets the distance and lists every such pair, `-g 0` turns the
  check off. With the pairs it tells which `spaceBefore` or `spaceAfter` of a
  symbol moves them apart, and how large it has to be; `-x` puts those spaces
  into the file of the font, `-i` asks about each one, `-t cells` moves the
  pairs further apart than the distance they are found by

## 0.4.4 - 2026-10-09

- added `dgx_morph_sources_cells_within()`: the search by vectors kept
  within a radius given through `user_data`. A new cell with no unused cell
  within it appears from the center at once and no dot flies across the
  picture; the rings beyond the radius are not gone through, and the planner
  does this search on words of bits as well. On an ESP32 a plan between any
  two weather symbols within 5 cells takes 1.4 ms on average and 2.5 ms at
  most, against 2.6 and 7.8 without a limit
- an 18-bit virtual screen counted 18 bits for a pixel when rows were
  written to it or read from it, while a pixel takes three bytes in every
  buffer. A textured quad or a copy drawn into such a screen put a third more
  pixels than it was given, wrong ones, past the end of the row and of the
  screen
- the morphing guides give the time of a plan on five chips: ESP32, S3, C3,
  C6 and P4, and what the same search costs when it is asked through a
  callback

## 0.4.3 - 2026-10-08

- thick Bezier curves: a pen wider than 46340 overflowed an `int` and went
  through every row of its disc, on the screen or not, which took tens of
  seconds. The width is kept within 32767 and only the rows of the screen are
  gone through
- `dgx_font_find_glyph()` wrote the advance through a NULL pointer when it
  was not asked for
- `dgx_draw_line_mask()`: bits of the mask above `mask_bits` came into the
  pattern as it turned
- handwritten text written by a pen: a line and a dot are one piece at any
  size; above size 1 a line was cut into several, which showed along its edge
- morphing of handwritten text returns NULL for a text of more than 65535
  symbols instead of a wrong plan
- `dgx_morph_ring_at()` and `dgx_morph_ring_find()` read beyond the grid
  when asked about a cell that is not on it; `dgx_morph_ring_find()` now
  reaches the grid from such a cell. The number of passes a callback may
  defer overflowed for a grid wider than 23170
- morphing of handwritten text letter by letter: a symbol of one stroke may
  be taken from its other end as well; NULL, as promised, when memory ends
  while the strokes are paired. `dgx_hw_morph_draw_xy()` takes a size that is
  not above nothing as nothing, as writing a text does
- `examples/texture_demo` frees what it has taken when memory ends at the
  start
- `font2c`, handwritten fonts: the keys of `codePoints` must be code points
  and may not repeat, since a table out of order breaks the search by
  halving; the `.c` file is written aside and put in place when it is whole,
  so a font that fails halfway leaves the old file; a font whose name gives
  `hw`, `glyphs` or another name the written file uses itself gets `_font`
  added; `*/` in a name no longer closes the comment; a short `\u`, a file
  nested too deep and a number that is not one are refused

## 0.4.2 - 2026-10-08

- `dgx_morph_sources_cells()` searches vector by vector instead of cell by
  cell. A pass is one vector, the same for the whole grid: every new cell
  still without a source looks at the one cell that lies by that vector from
  it. The vectors go ring by ring, on a ring from the axes toward the corners.
  A line that has moved aside is found as a whole by its vector, and the
  order of the cells decides nothing: no cell can take a source from another
  on a pass. Before, each cell searched all the rings in its turn and could
  take a source four cells away which the next cell had three cells away. On
  the weather symbols the flights are 17% shorter on average
- the planner does that search on rows of bits, skips the rings on which no
  waiting cell has a source, and lets the rest appear at once when no source
  is left. Both matrices are read once into words of bits, and a vector that
  cannot lead from the box of the waiting cells into the box of the unused
  sources is passed over. A plan between two weather symbols which follow one
  another in real weather takes 1.6 ms on an ESP32 on average and under 5 ms
  at most; between any two of them, 2.6 ms and 8 ms. A callback may defer a
  cell as many times as there are vectors to every cell of the grid, not 8
- added `dgx_morph_scan_vector()`, the vector of a pass, and
  `dgx_morph_ring_at()`, the first unused cell on the ring of one radius
- `dgx_morph_glow_set_filter()`: an extra filter of every frame of the glow
  renderer right before it goes to the screen. It works on a copy of the
  finished frame as a brightness map; nothing it does gets into the phosphor
  or the following frames. `dgx_morph_glow_blur()` is a ready one: glyphs of a
  font turned into dots keep the steps of its one-bit picture, a pass or two
  of blur smooths them

## 0.4.1 - 2026-10-08

- `dgx_hw_morph_text_create()`: the strokes of two symbols are paired by the
  shortest way of their points, not in the order of writing, and a stroke may
  be taken from its other end. Symbols are drawn as a hand writes them, which
  is not the order in which their parts answer one another: with the digits
  of `font0ss` a curve flew across the whole digit in a third of the
  transitions. The points now go 30% less on average
- handwritten text with a size of its own along each axis:
  `dgx_hw_draw_text_xy()`, `dgx_hw_writing_begin_xy()` and
  `dgx_hw_morph_draw_xy()` take `scale_x, scale_y` in place of `scale`. The
  pen stays round; the functions with one scale work as before
- added `examples/texture_demo`: a textured card scaled, turned and wobbled on
  a CYD
- README: a tutorial on stretching a texture onto a quad, with the corners for
  scaling, rotation and wobbling

## 0.4.0 - 2026-10-08

- added `dgx_draw_bezier3()` and `dgx_draw_bezier4()`: thick quadratic and
  cubic Bezier curves with round ends. A curve is drawn by the given number
  of straight pieces, or by as many as keep it within half a pixel when none
  is given; a piece has a flat start and a round end that closes the joint
  with the next one
- added `dgx_bezier3_begin()`, `dgx_bezier4_begin()`, `dgx_bezier_draw_to()`
  and `dgx_bezier_length()`: the same curves drawn part by part, to animate
  writing. A curve is drawn on until it is `t` complete, as in morphing; `t`
  goes by the way of the pen, so the pen moves evenly however the curve is
  split into pieces, and a piece is drawn as far as the pen has got
- handwritten fonts, the data part: a font of type `DGX_FONT_HW` keeps every
  symbol as a pen path of Bezier curves. Its glyphs are ordinary `glyph_t`
  found with `dgx_font_find_glyph()`; what a glyph has no place for is in the
  tables of `dgx_hw_font.h`, which repeat the file of the hw-fonts editor.
  Such a font is not drawn by `dgx_font_char_to_screen()` and the like but
  by its own functions. See `docs/hw-font-ru.md`
- `dgx_hw_draw_text()` writes a text of a handwritten font at any size with a
  pen of any thickness, joined or not: two letters are joined by one curve
  made of their connections, postponed strokes are written when the pen
  leaves the paper
- `dgx_hw_writing_begin()` and `dgx_hw_writing_draw_to()` write it by the pace
  of a pen: up to the effort the pen has gone through, adding only what is
  new. `dgx_hw_text_effort()` gives the whole effort of a text, `dgx_hw_pace()`
  the pace of a font with the least effort taken from its hyphen
- `dgx_hw_writer_begin()` and `dgx_hw_writer_next()` give the strokes of a
  text one by one in the order of writing
- `dgx_hw_text_box()` gives the box a text takes, to choose its size and place
- morphing of handwritten texts: every stroke is a cubic curve, a morph is a
  list of pairs of curves and a frame is every pair taken between its two
  curves. `dgx_hw_morph_create()` plans a line into a line as a whole (the
  whole way of the pen into the whole way of the pen, the longest curves cut
  in two until the numbers are equal), `dgx_hw_morph_text_create()` letter by
  letter (strokes in order, what has no pair grows from the point where the
  other pen ended); `dgx_hw_morph_draw()` draws a frame, `dgx_hw_morph_shift()`
  moves the two texts, `dgx_hw_morph_box()` gives the box no frame leaves
- added `docs/handwriting-en.md` and `docs/handwriting-ru.md`: handwritten
  text in detail, from a text at once to writing at the pace of a pen and
  both morphs
- added `examples/hw_morph_demo`: handwritten words morphing one into another
  on a CYD, as a whole and letter by letter in turn
- added `examples/hw_font_demo`: three lines written by hand on a CYD at the
  largest size that fits the screen
- `dgx_hw_element_effort()` and `dgx_hw_stroke_effort()`: the effort of
  writing an element of a handwritten font, `length + k * pieces` but not less
  than the least effort, which a dot and a move of the pen in the air take;
  the measure for the pace of the pen
- `dgx_hw_line_begin()` and `dgx_hw_line_place()` place the symbols of a
  handwritten font in a line: by width, keeping apart the parts of tall
  symbols above the lowercase band. Handwritten fonts are never of fixed
  width, `widthType` of the file is not read
- added the handwritten font `font0ss` (`fonts/font0ss.h`): 153 symbols, Latin,
  German and Russian letters, digits and punctuation
- `font2c` converts handwritten fonts: given a `.json` file of format
  `hw-font` version 1 it writes such a font. Ranges and `-f` select symbols as
  for other fonts; there is no size argument
- `dgx_font_t` has `number_of_ranges`; when a font tells it,
  `dgx_font_find_glyph()` searches the ranges by halving instead of trying
  them in order. `font2c` writes it for every font; fonts generated before
  work as they did
- `dgx_draw_line_thick()`: an exactly horizontal or vertical line of an even
  width put its wider side down or right whatever its direction; now it is on
  the right of the direction, as it always was for slanted lines
- added `dgx_bw_write_value()`: it was declared in `dgx_bw_screen.h` but never
  defined. It writes one pixel at the current position of the area set with
  `dgx_bw_set_area()` and moves on, the way `dgx_bw_write_data()` does for a run
- README: installing from the ESP Component Registry, the `backlight`
  parameter of `dgx_ili9341_init()`, the `-f` option of `font2c` and other
  corrections; `examples/screen_demo` runs in portrait, not landscape
- ST7735, ST7789: `rst` may be `GPIO_NUM_NC`, as the README says; the reset
  pulse was sent to the pin unconditionally
- SSD1351: `dgx_ssd1351_orientation()` still had the `&= 0x40` fixed in the
  init sequence in 0.3.0, so 18-bit mode lost the other remap bits on every
  orientation change
- P8 bus: a failed `esp_lcd_panel_io_tx_color()` no longer leaves the bus
  waiting forever for a completion that will not come
- panels with a bus: `set_pixel` waits for the transfer before returning; it
  sends a buffer from its stack, and the P8 bus transmits asynchronously
  without copying it
- panels with a bus: `fill_rectangle` and `set_pixel` packed 4- and 12-bit
  pixels by the screen column instead of the position in the buffer, so
  everything starting at an odd column was shifted by a nibble
- `dgx_vscreen8_to_screen16()` with transparency sent the palette index instead
  of the color to a physical screen; transparency is now decided by index 0, as
  documented, and not by the color the palette gives (a black entry was
  skipped on virtual screens)
- `dgx_vscreen_to_screen()`, `dgx_vscreen_region_to_screen()` and
  `dgx_vscreen8_to_screen16()` flush the target once per call instead of once
  per pixel when the row cannot be copied as bytes (1-bit targets)
- stream bitmaps (`is_stream`): `dgx_bw_bitmap_get_pixel()` and
  `dgx_bw_bitmap_set_pixel()` addressed the wrong byte for every bit but the
  first of each byte
- gauge: no division by zero when `min_value == max_value` or
  `sweep_degrees == 0`; `start_angle` is in degrees, the header and the README
  example said radians
- `dgx_read_buf_value_32()`: the top byte was shifted as a signed `int`
- Kconfig: the P8 backend depends on `SOC_LCD_I80_SUPPORTED`, so it is not
  offered on targets without an I80 peripheral (ESP32-C3 and the like)

## 0.3.1 - 2026-10-06

- `dgx_draw_texture_quad()`: a quad with two coinciding vertices on a side (a
  triangle passed as a quad) was drawn as a rectangle below that vertex; the
  edge chains now skip vertices that lie on the same scanline

## 0.3.0 - 2026-10-06

- added `dgx_draw_texture_quad()` and `dgx_draw_texture_rect()`: a region of a
  virtual screen stretched onto a convex quadrilateral or scaled into a
  rectangle (affine mapping, nearest texel, any screen as the target), and
  `examples/flip_clock_demo`, a split-flap clock built on them
- added `examples/life_morph_demo` (Conway's Game of Life with morphing
  generations) and `examples/glyph_morph_demo` (one large symbol morphing into
  the next): the cyd-life-morphing and cyd-dotview-morphing projects rewritten
  on the morphing framework
- faster drawing, measured on an ESP32 with an ILI9341 at 40 MHz:
  - SPI panels: the address window is set with polling transfers instead of
    queued, interrupt-driven ones; a single pixel, short lines, circle
    outlines and everything else made of small rectangles take about half the
    time (1000 pixels: 157 ms to 79 ms)
  - text: every run of set pixels in a glyph row is drawn as one rectangle
    (Verdana 32 on the panel: 108 ms to 13 ms; Terminus 12 into a 16-bit
    virtual screen: 0.79 ms to 0.32 ms)
  - text on page screens (SSD1306, ST7565R) sets the bits directly in the
    buffer, 7 times faster; `dgx_bw_blit_or()` and `dgx_bw_screen_is_paged()`
    are public
  - `dgx_vscreen_to_screen()` and `dgx_vscreen_region_to_screen()` copy 8-,
    16- and 24-bit rows into the transfer buffer with `memcpy` (210x231:
    28.0 ms to 20.6 ms, of which 19.4 ms is the transfer itself)
  - the glow renderer skips black pixels a word at a time
  - rectangles on 1-bit screens are filled a byte at a time: by page rows on
    page screens, with the new `dgx_fill_bits_msb()` on linear ones (100x40:
    119 us to 8 us and 260 us to 24 us)
  - with all of it `examples/life_morph_demo` went from 28 to 37 FPS and
    `examples/glyph_morph_demo` from 50 to 66 FPS
- black-and-white page screens (SSD1306, ST7565R): `set_pixel`, `get_pixel`
  and `dgx_bw_fast_vline()` check bounds; `fill_rectangle` clips a rectangle
  that starts above the top edge instead of dropping it; `dgx_bw_init()` sets
  `screen_subtype` before installing the default functions (they read past the
  allocation otherwise); `write_area` wraps inside the area when given more
  data than it holds
- added `dgx_vscreen_is_linear()`. The packed glyph blit, `dgx_vscreen_copy()`,
  `dgx_vscreen_clone()` and `dgx_morph_sprite_set_target()` use it, so page
  screens are no longer accessed as a linear `dgx_vscreen_t`; text on them was
  garbage and could write outside the buffer. The glyph blit is also skipped on
  1-bit virtual screens whose width is not a multiple of 8
- `decodeUTF8next()` no longer steps over the terminator (or swallows the next
  character) on a truncated UTF-8 sequence
- fixed 4-bit pixel reads always returning 0; 12-bit virtual screens addressed
  2 bytes per pixel in a 1.5 bytes per pixel buffer, and writing an even pixel
  cleared part of its right neighbour
- `dgx_vscreen_region_to_screen()` and its oriented variant keep the picture in
  place when the region is cropped by the source or destination edge
- `dgx_font_make_morph_struct()` keeps the symbol when the target code point
  has no glyph; temporary dot arrays are freed on the early-return paths
- SSD1351: 18-bit mode set and then cleared the color depth bit (`&= 0x40`)
- SPI bus: a failed `spi_device_queue_trans()` in `write_command`/`write_data`
  no longer waits forever for a result that was never queued; `read_data` and
  `dispose` wait for pending transactions first; `dgx_spi_init()` frees the
  transfer buffer when `spi_bus_add_device()` fails
- I2C bus: `dgx_i2c_init()` returns NULL when the master bus cannot be created
  (it went on with an uninitialized handle); `dispose` logs errors instead of
  aborting, so the memory is still released
- ST7565R and ST7920 no longer switch their log tag to DEBUG at the end of
  init (leftover debugging; every screen update was logged)
- `dgx_vscreen_2h_init()` no longer leaks the temporary screen's buffer when
  the allocation of the composite screen fails

## 0.2.0 - 2026-10-01

- screens accumulate a pending dirty area (`dirty_left/top/right/bottom` in
  `dgx_screen_t`): primitives report changes with the new `dgx_screen_touch()`,
  and the outermost `dgx_screen_progress_down()` commits the bounding box of
  everything drawn in the batch with one `update_screen()` call. Previously
  only the outer operation's own rectangle was committed, so changes made by
  other calls inside a batch were lost on staged screens (ST7920, SSD1306,
  ST7565R, `vscreen_2h`)
- added `dgx_screen_flush()`; `dgx_screen_progress_down()` now flushes at
  depth 0, so code that called `update_screen()` after it can drop that call;
  do not modify `in_progress` directly any more; an unbalanced extra
  `progress_down()` resets the counter to 0 instead of deferring forever
- `dgx_vscreen_copy()` now marks the destination dirty
- fixed `r == 0` in vscreen circles drawing at (0, 0) instead of the center

## 0.1.2 - 2026-10-01

- fixed the full-screen black fill fast path in `vscreen` (compared `y` with
  the height instead of `h`, so `memset` never ran)
- fixed `examples/screen_demo`: `dgx_ili9341_init()` call lacked the backlight
  argument added in 0.0.11; README no longer promises menuconfig pin options
- `DGX_ENABLE_MORPH` now selects `DGX_ENABLE_VSCREEN` (the renderers need it)
- component requirements: `esp_driver_gpio`, `esp_driver_spi`,
  `esp_driver_i2c` on IDF 5.3+, the legacy `driver` component before that;
  minimum IDF raised to 5.2 (the I2C backend uses `driver/i2c_master.h`)
- `dgx_morph_create` returns NULL for sides above `INT16_MAX` cells;
  `dgx_morph_draw` skips dots whose pixel position does not fit `int16_t`
- added matrix helpers `dgx_matrix_clear`, `dgx_matrix_clone`,
  `dgx_matrix_copy`, `dgx_matrix_equals` and `dgx_matrix_from_bw_bitmap`
- added `dgx_morph_text_create` / `dgx_morph_text_destroy` /
  `dgx_morph_text_duration_us`: per-letter morph between two UTF-8 strings;
  `examples/morph_demo` uses it
- documented that `get_pixel` reads only virtual screens and panels with a
  virtual back screen
- marked the commented-out alternative ILI9341 init sequence as taken from
  TFT_eSPI and fixed its command labels
- added host tests (`make -C test/host`, ASan/UBSan)
- repaired the end of README (Known gaps, Repository layout)

## 0.1.1 - 2026-10-01

- corrected the glow falloff documentation to describe its squared-distance LUT
- enforce a minimum glow radius of 2 pixels so small cell sizes retain a soft dot

## 0.1.0 - 2026-09-30

- `dgx_point_2d_t` fields are now `int16_t` (were `int`): halves point arrays
  (morph segments, glyph dots); code taking `int *` to `.x`/`.y` must adapt
- added font metrics `yBottomMax`, `xOffsetLowest` and `xRightMax` to
  `dgx_font_t` (bounding box of all glyphs); `font2c` emits them and all
  bundled fonts carry them
- added the dot morphing framework (`DGX_ENABLE_MORPH`): one bit-matrix to
  bit-matrix morph (`dgx_morph_create`) with pluggable source-selection
  callbacks (`dgx_morph_sources_life`, `dgx_morph_sources_cells`,
  `dgx_morph_ring_find`), glyph-to-matrix source, stateless per-frame
  `dgx_morph_draw` with head/tail trails, and glow / sprite renderers
  (optimized `collect_glow` core: dx-symmetric writes, incremental squared
  distance, preswapped grayscale LUT)
- added `examples/morph_demo`: CYD demo that morphs Russian words one letter
  at a time using independent per-letter morphs and glow renderers
- added `dgx_bw_bitmap_foreach_set()`: set-pixel scanner that skips whole zero
  bytes (8 pixels at once) for LINES-format bitmaps; used by glyph morphing

## 0.0.13 - 2026-06-22

- added sanity checks to utf-8 decoding

## 0.0.12 - 2026-06-19

- fixed backlight control to ILI9341 driver

## 0.0.11 - 2026-06-19

- added backlight control to ILI9341 driver

## 0.0.10 - 2026-06-15

- fixed MADCTL orientation command data length in ST7735, ST7789 and ILI9341 drivers

## 0.0.9 - 2026-06-14

- `font2c`: added `-f charset_file` (UTF-8 text input)

## 0.0.8 - 2026-06-14

- fixed OOB access in ILI9341/ST7789/ST7735/SSD1351 by embedding `dgx_screen_with_bus_t`
- thanks to **yuwgle** for pointing to the problem

## 0.0.7 - 2026-06-02

- added percent, celsius, dot, `R` and `H` to `CasusDotView` font

## 0.0.6 - 2026-06-01

- fixed `:` (colon) in `CasusDotView` font vertical alignment

## 0.0.5 - 2026-06-01

- added `:` (colon) to `CasusDotView` font

## 0.0.4 - 2026-05-30

- fix GPIO handling in SPI bus functions

## 0.0.3 - 2026-05-30

- added `dgx_gauge_redraw()` to redraw the whole gauge
- improved documentation

## 0.0.2 - 2026-05-13

- added `dgx_gc9a01_display_off()` and `dgx_gc9a01_display_on()` as public GC9A01 driver functions

# The API of DGX 1.0

DGX 1.0 promises that a program written for it, its Tcl scripts included,
builds with every version 1.x. The names and forms it promises are those of
DGX 0.13. This page is for a program that moves to them from 0.12 or earlier:
what changed, and what to write instead.

The compiler finds nearly every place in C. A name that went is an error, and
so is a call with its arguments in another order, or, with a compiler older
than GCC 14, a warning. **Two changes need more than what it says:**

- the calls of [table 2](#calls-that-can-fail-return-esp_err_t) return
  `esp_err_t` in place of `bool`, and a test written for the `bool` builds
  and takes success for failure;
- an ST7920 takes its CS line from the bus, and the bus has to be told that
  the line is high for a selected panel, see [Constructors](#constructors).

A program that builds with 0.12.25 without a warning of a deprecated name has
the first section behind it, but for the two RGB panels in its table, which
got their new names with 0.13.

- [Names that went](#names-that-went)
- [Calls that can fail return esp_err_t](#calls-that-can-fail-return-esp_err_t)
- [Constructors](#constructors)
- [Text and morphing](#text-and-morphing)
- [Headers for drivers](#headers-for-drivers)
- [Names of structures](#names-of-structures)
- [The input of the window](#the-input-of-the-window)
- [Members of a screen](#members-of-a-screen)
- [What else belongs to the API](#what-else-belongs-to-the-api)
- [Tcl](#tcl)

## Names that went

Table 1. Names of DGX 0.12 and earlier, and what to write instead.

| Before | Now |
| --- | --- |
| `dgx_solid_circle()`, `dgx_solid_sector()` | `dgx_fill_circle()`, `dgx_fill_sector()` |
| `dgx_draw_triangle_solid()`, `dgx_draw_polygon4_solid()` | `dgx_fill_triangle()`, `dgx_fill_polygon4()` |
| `dgx_draw_line_thick()` | `dgx_draw_thick_line()` |
| `dgx_screen_progress_up()`, `dgx_screen_progress_down()` | `dgx_screen_batch_begin()`, `dgx_screen_batch_end()` |
| `scr->wait_buffer(scr)` | `dgx_screen_wait(scr)` |
| `bus->dispose(bus)` | `dgx_bus_dispose(&bus)` |
| `dgx_ili9341_orientation()`, `dgx_st7789_backlight()` and the others named after a driver, `dgx_panel_orientation()` and `dgx_panel_backlight()` too; `dgx_gc9a01_display_off()`, `dgx_gc9a01_display_on()` | `dgx_screen_orientation()`, `dgx_screen_backlight()`, `dgx_screen_display()` |
| `dgx_font_string_utf8_screen()`, `dgx_font_char_to_screen()`, `dgx_font_string_bounds()`, with their `dgx_font_draw_sym_func_t`, `dgx_font_dot_func_t` and `dgx_font_sym8_params_t` | `dgx_font_draw()`, `dgx_font_draw_char()`, `dgx_font_bounds()` with a `dgx_font_context_t`, its `dot_func` for a dot font |
| `dgx_hw_draw_text()`, `dgx_hw_writing_begin()`, `dgx_hw_morph_draw()` and their `_xy` twins | `dgx_hw_draw()`, `dgx_hw_writing_begin_with()`, `dgx_hw_morph_draw_with()` with a `dgx_hw_context_t` |
| `decodeUTF8next()`, `dgx_morph_text_length()` | `dgx_utf8_next()`, `dgx_utf8_length()` |
| `dgx_font_make_morph_struct()`, `dgx_font_make_morph_struct_destroy()`, and the names that followed them, `dgx_font_morph_create()`, `dgx_font_morph_destroy()`, with `dgx_font_symbol_morph_t` and `dgx_morph_symbol_draw()`: a glyph morph placed and sized when made | `dgx_morph_glyph_create()`, `dgx_morph_glyph_destroy()` and `dgx_morph_glyph_draw()` of `dgx_morph_sources.h`, which places and sizes it |
| `dgx_matrix_init()` | `dgx_matrix_create()` |
| `dgx_rgb_panel_jc8048b070n`, `dgx_rgb_panel_jc1060f570` | `dgx_rgb_panel_ek9716_800x480`, `dgx_rgb_panel_jd9165_1024x600` |
| `dgx_morph_create()`, `dgx_morph_create_with()`, `dgx_morph_text_create()`, with `dgx_morph_sources_func_t`, whose `user_data` comes last, and `dgx_morph_sources_life()`, `dgx_morph_sources_cells()`, `dgx_morph_sources_cells_within()` | `dgx_morph_plan()`, `dgx_morph_text_plan()`, which take options too, with `dgx_morph_from_func_t`, `user_data` first, and `dgx_morph_from_life()`, `dgx_morph_from_cells()`, `dgx_morph_from_cells_within()` |
| `dgx_font_make_point8(vpoint)` | `dgx_morph_make_dot8(vpoint)` of `dgx_morph_render.h`, which returns `esp_err_t` |
| `dgx_morph_progress()`, `dgx_morph_ease()`, `dgx_morph_easing_t`, `DGX_MORPH_LINEAR`, `DGX_MORPH_EASE_IN_OUT`, `DGX_MORPH_EASE_IN_OUT_3`, `DGX_MORPH_SMOOTHSTEP` | `dgx_ease_progress()`, `dgx_ease()`, `dgx_easing_t`, `DGX_EASE_LINEAR`, `DGX_EASE_IN_OUT`, `DGX_EASE_IN_OUT_3`, `DGX_EASE_SMOOTHSTEP` |
| `glyph_t`, `glyph_array_t` | `dgx_glyph_t`, `dgx_glyph_array_t` |
| `yAdvance`, `yOffsetLowest`, `xWidest`, `xWidthAverage`, `yBottomMax`, `xOffsetLowest`, `xRightMax` of a `dgx_font_t` | `y_advance`, `y_offset_lowest`, `x_widest`, `x_width_average`, `y_bottom_max`, `x_offset_lowest`, `x_right_max` |
| `dgx_font_find_glyph(code_point, font, &advance)` | `dgx_font_glyph(font, code_point, &advance)` |
| `TerminusTTFMedium12()`, `dgx_font_text()` and every other font taken by a call | `&TerminusTTFMedium12`, `&dgx_font_text`: a font is a constant |
| `dgx_gauge_init()`, with its `dgx_gauge_color_fn_t` | `dgx_gauge_setup()`, whose color function takes `user_data` |
| `dgx_gauge_init_with()`, `dgx_gauge_init_soft()`, with their `dgx_gauge_color_with_fn_t`, whose `user_data` comes last | `dgx_gauge_setup()` with a `dgx_gauge_options_t`, `soft` and `around_color` in it for soft edges; its `dgx_gauge_color_func_t` takes `user_data` first |
| `arg` of a `dgx_jpeg_t` | `user_data` |
| `SSD1306_128X64`, `SSD1309_128X64`, `SH1106_128X64`, `SSD1322_256X64`, `SSD1680_128X296_BWR` and the like, with `ssd1306_resolution_t` and the like | the same with `DGX_` and `dgx_` in front: `DGX_SSD1306_128X64`, `dgx_ssd1306_resolution_t` |
| `ST7789_RESOLUTION_240x240`, `ST7735_RESOLUTION_128x160` and the like, with `st7789_resolution_t` and `st7735_resolution_t` | `DGX_ST7789_240X240`, `DGX_ST7735_128X160`, `dgx_st7789_resolution_t`, `dgx_st7735_resolution_t` |
| `DGX_LUT_TRANSPARENT`, `DGX_LUT_EXACT`, `DGX_LUT_SMOOTH`, `DGX_LUT_SCALE(n)`, the names of 0.6 | `DGX_VSCREEN_TRANSPARENT`, `DGX_VSCREEN_EXACT`, `DGX_VSCREEN_SMOOTH`, `DGX_VSCREEN_SCALE(n)` |
| `dgx_vscreen_to_screen()` with four arguments and `dgx_vscreen_region_to_screen()` with eight, the calls of 0.6 | the same with `flags` at the end, 0 for none |
| `dgx_vscreen_to_vscreen(dst, x, y, src, transparent)` | `dgx_vscreen_to_screen(dst, x, y, src, DGX_VSCREEN_TRANSPARENT)`, or 0 |
| `#include "drivers/vscreen.h"` | `#include "dgx_vscreen.h"` |

A few of them ask for more than another name:

- **A font is a constant**, `&TerminusTTFMedium12`, not a call. A font of C
  the program keeps itself, written by `font2c` before 0.12.1, is brought to
  the form of now by `font2c/dgx_fonts.py upgrade`, see
  [Fonts of C made before 0.12.1](fonts-en.md#fonts-of-c-made-before-0121).
- **A function a program gives to DGX takes its `user_data` first**: the
  color function of a gauge, the sources of a dot morph.
- **Text is drawn by a context**, a structure with the screen, the font, the
  color and the scale, instead of a call with ten arguments:

```c
/* before */
dgx_font_string_utf8_screen(scr, 10, 40, "Hello", white, DgxOutputNormal, 1, TerminusTTFMedium12(), NULL, NULL);
/* now */
dgx_font_context_t text = {.scr = scr, .font = &TerminusTTFMedium12, .color = white, .scale = 1};
dgx_font_draw(&text, 10, 40, "Hello");
```

## Calls that can fail return esp_err_t

The calls of table 2 told a failure by `false`. They return `esp_err_t`, like
the other calls that can fail: `ESP_OK` when the work is done, otherwise a
code that names the reason.

Table 2. Calls that return esp_err_t where they returned bool, and the codes of a failure.

| Call | Codes of a failure |
| --- | --- |
| `dgx_overlay_set()` | `ESP_ERR_INVALID_ARG`: the screen is not of 16 bits, or the layer is not a virtual screen of 8 bits or lies over another screen; `ESP_ERR_NO_MEM` |
| `dgx_overlay_set_alphas()` | `ESP_ERR_INVALID_STATE`: the screen has no layer |
| `dgx_vscreen_copy()` | `ESP_ERR_INVALID_ARG`: the sizes or the depths differ, or one of the two is not a virtual screen; `ESP_ERR_NOT_SUPPORTED`: the memory of one is not laid out row by row |
| `dgx_vscreen_to_argb8888()` | `ESP_ERR_INVALID_ARG`: the rectangle is not within the screen; `ESP_ERR_NOT_SUPPORTED`: the screen does not give its pixels back |
| `dgx_matrix_copy()` | `ESP_ERR_INVALID_ARG`: a NULL argument, or matrices of different sizes |
| `dgx_morph_glow_set_filter()` | `ESP_ERR_NO_MEM`: no memory for what the filter needs; `ESP_ERR_INVALID_ARG`: no glow |
| `dgx_ssd1322_grayscale()` | `ESP_ERR_INVALID_ARG`: a level past 180, or not above the one before it |
| `dgx_dsi_tune()` | `ESP_ERR_INVALID_ARG`: numbers of another panel or another depth, or that make no sense; `ESP_ERR_INVALID_STATE`: no display yet |
| `dgx_dsi_bench()`, `dgx_rgb_bench()` | `ESP_ERR_INVALID_STATE`: no display yet; `ESP_ERR_NO_MEM` |
| `dgx_dsi_video_setup()`, `dgx_dsi_video_start()`, `dgx_rgb_video_setup()` | the video mode could not be set up or started; these three are for drivers, see [below](#headers-for-drivers) |

**The compiler does not catch this one.** `esp_err_t` is a number and
`ESP_OK` is 0, so a test written for the `bool`,
`if (!dgx_overlay_set(...))`, still builds and then takes success for
failure. Search the program for the names of table 2 and compare what they
return with `ESP_OK`:

```c
if (dgx_overlay_set(display, layer, 0, 0, lut, 255) != ESP_OK) {
    /* the layer is not there */
}
```

Calls that answer a question return `bool`: `dgx_screen_is_readable()`,
`dgx_vscreen_is_linear()`, `dgx_bw_screen_is_paged()`,
`dgx_overlay_take_dirty()`, `dgx_hw_bounds()`, `dgx_bezier_draw_to()` and
the like.

## Constructors

Every constructor of a display takes its arguments in one order: the bus,
the lines of the panel, then what the panel is.

- `dgx_panel_init(bus, panel, rst, backlight, color_bits, cbo)` is
  `dgx_panel_init(bus, rst, backlight, color_bits, cbo, panel)`: the
  description of the panel stands where the resolution stands in the other
  constructors.
- `dgx_rgb_panel_init(bus, panel, rst, backlight, color_bits, cbo, frames)`
  is `dgx_rgb_panel_init(bus, rst, backlight, color_bits, cbo, panel,
  frames)`.
- The SPI and QSPI constructors have no argument `cpolpha_mode`:
  `dgx_spi_init()`, `dgx_spi_init_on_bus()`, `dgx_qspi_init()`,
  `dgx_qspi_init_on_bus()` and the same with `_with`. Most programs passed 0
  and take the argument away. The SPI mode, 0 to 3, is `spi_mode` of
  `dgx_spi_options_t`, for the calls with `_with`.
- `dgx_st7920_init(bus, rst, backlight, cs)` has no `cs`: the bus drives the
  CS line of an ST7920, as that of any other panel. The line is high while
  the panel listens, which `cs_high` of `dgx_spi_options_t` tells the bus:

```c
const dgx_spi_options_t options = {.cs_high = true};
dgx_bus_protocols_t *bus = dgx_spi_init_with(SPI2_HOST, SPI_DMA_CH_AUTO, PIN_MOSI, GPIO_NUM_NC, PIN_SCLK, PIN_CS, GPIO_NUM_NC, 600 * 1000, &options);
dgx_screen_t        *scr = dgx_st7920_init(bus, PIN_RST, GPIO_NUM_NC);
```

## Text and morphing

- `dgx_font_glyph(font, code_point, &advance)` gives the advance into an
  `int`, not an `int16_t`. `dgx_font_bounds()` fills `int` too, where
  `dgx_font_string_bounds()` filled `int16_t`.
- The morph of handwritten text takes the context first, as
  `dgx_hw_draw(ctx, x, y, text)` and `dgx_hw_bounds(ctx, text, ...)` do:
  `dgx_hw_morph_draw_with(morph, t, ctx, x, y)` is
  `dgx_hw_morph_draw_with(ctx, x, y, morph, t)`, and
  `dgx_hw_morph_bounds(morph, ctx, ...)` is
  `dgx_hw_morph_bounds(ctx, morph, ...)`.
- A morph is placed and sized when it is drawn, that of one glyph into
  another too: `dgx_morph_glyph_create()` and `dgx_morph_glyph_draw()`.

## Headers for drivers

What only a driver of a display calls is in headers of its own, which are not
kept stable between versions, 1.x included. They are listed in
[How DGX is built and tested](development-en.md#how-calls-are-named-and-shaped).

- `dgx_bw_screen_functions.h` has what a driver built on a page screen calls,
  before in `dgx_bw_screen.h`: `dgx_bw_destroy_screen()`,
  `dgx_bw_set_pixel()`, `dgx_bw_get_pixel()`, `dgx_bw_fill_rectangle()`,
  `dgx_bw_fast_vline()`, `dgx_bw_set_area()`, `dgx_bw_wait_data()`,
  `dgx_bw_write_data()`, `dgx_bw_write_value()`.
- `bus/dgx_dsi_driver.h`, before in `bus/dgx_dsi_esp32.h`:
  `dgx_dsi_video_t`, `dgx_dsi_video_setup()`, `dgx_dsi_video_start()`,
  `dgx_dsi_screen_functions()`, `dgx_dsi_orientation()`,
  `dgx_dsi_data_lanes()`.
- `bus/dgx_rgb_driver.h`, before in `bus/dgx_rgb_esp32.h`:
  `dgx_rgb_video_setup()`, `dgx_rgb_screen_functions()`,
  `dgx_rgb_orientation()`, `dgx_rgb_pixel_clock()`, `dgx_rgb_clock_range()`.
- `drivers/dgx_lcd_init.h` declares `dgx_panel_adj_madctl()` and
  `dgx_panel_adj_colmod()`. `drivers/dgx_panel.h` includes it, so a program
  that describes a panel of its own finds them as before.
- `dgx_pixels.h` has what reads and writes pixels in the memory of a screen,
  before in `dgx_bits.h`: `dgx_read_buf_value()`, `dgx_fill_buf_value()` and
  their forms by the depth, `dgx_read_buf_value_16()` and the like,
  `dgx_fill_pixels()`, `dgx_fill_pixels_16()`, `dgx_fill_rows_16()`, and what
  packs bits into rows of one bit a pixel, `dgx_pack_bits_msb()`,
  `dgx_or_bits_msb()`, `dgx_andnot_bits_msb()`, `dgx_fill_bits_msb()`,
  `dgx_bit_reverse()`.
- `dgx_screen_functions.h` has `dgx_overlay_forget()`, before in
  `dgx_screen.h`.

`dgx_hw_pixel()` of `dgx_hw_font.h` and the structure of the I2C bus,
`dgx_i2c_bus_t`, are inside DGX now, in no header others include: a program
holds a bus by the `dgx_bus_protocols_t *` the constructor gives.

## Names of structures

A structure is declared as `typedef struct dgx_xxx_t {...} dgx_xxx_t;`, its
own name, the tag, the same as that of the type. Before, some had another
one: `struct _dgx_screen_t`, `struct _dgx_bus_protocols_t`,
`struct dgx_point_2d`, `struct dgx_hw_font_`. A program that names a type by
its `typedef`, `dgx_screen_t`, sees no change; one that writes
`struct _dgx_screen_t`, in a declaration ahead of the header for instance,
writes `struct dgx_screen_t`.

## The input of the window

On the computer a window stands for a display:
`host/window/dgx_host_screen.h`. What a person does to the window,
`dgx_host_keys()`, `dgx_host_screen_fingers()` and `dgx_host_finger_t`, is in
a header of its own, `host/window/dgx_host_input.h`, and a program that reads
keys or fingers includes it itself.

These calls stay outside the promise of 1.0 until DGX has a way to read
input on a board too: they may change in a version 1.x.

## Members of a screen

`dgx_screen_t` and `dgx_vscreen_t` stay open structures, but only the
members of table 3 are for a program.

Table 3. The members of a screen a program may use, and how.

| Member | What a program does with it |
| --- | --- |
| `width`, `height` | reads |
| `color_bits`, `rgb_order` | reads |
| `dir_x`, `dir_y`, `swap_xy` | reads; `dgx_screen_orientation()` sets them |
| `screen_name`, `screen_subtype` | reads: what the screen is, a display behind a bus or a virtual screen |
| `overlay` | reads: NULL when the screen has no overlay layer |
| `user_data` | its own: DGX neither reads nor writes it |
| `update_screen` | gives its own to a virtual screen it shows itself, see [Flush control and batching](api-en.md#flush-control-and-batching) |
| `base` of a `dgx_vscreen_t` | the screen, for the calls that take a `dgx_screen_t *` |
| `v_array` of a `dgx_vscreen_t` | the pixels: reads them, and writes them followed by `dgx_screen_touch()` |

The other members are DGX's own: the batch counter, the changed area, the
clip, the drawing functions, the buffers, the area of a virtual screen.
They may change, be renamed or go in any version, a 1.x included. A program
changes what they stand for through calls: `dgx_screen_batch_begin()`,
`dgx_screen_clip()`, `dgx_screen_wait()` and the others. A driver of a new display uses them through the headers that
[How DGX is built and tested](development-en.md) lists for a driver, which
are not kept stable either.

## What else belongs to the API

- `dgx_bits.h` is a header for a program: `DGX_MIN()`, `DGX_MAX()`,
  `DGX_ABS()`, `DGX_INT_SWAP()`; the colors, `DGX_RGB_16()`,
  `dgx_rgb_to_16()`, `DGX_R_FROM_16()` and the like; the turns of the bits of
  a mask of a dashed line, `dgx_rol_bits()`, `dgx_ror_bits()`,
  `dgx_rol_nbits()`, `dgx_ror_nbits()`; and the bytes of pixels,
  `dgx_color_points_to_bytes()`, `dgx_bytes_to_color_points()`,
  `dgx_color_bits_to_bytes()`.
- The enumerators named in the old way, `DgxScreenRGB`, `DgxOutputNormal`,
  `DgxDsiOneFrame` and the others, keep their names.
- The calls named after a driver that set its own scale of brightness or
  contrast, `dgx_ssd1351_brightness()`, `dgx_ssd1322_brightness()`,
  `dgx_st7565r_contrast()`, stay beside `dgx_screen_brightness()`.

## Tcl

A program with Tcl scripts can rely on the commands and options of the
[reference](tcl-reference-en.md), the lines of a description of commands, a
`.tcmd` file, and the calls of [Tcl and C](tcl-c-api-en.md).

The commands that draw are in groups, `dgx`, the thing and what is done with
it. The commands of lines and shapes, `dgx line`, `dgx rect` and the others,
stay as they were.

Table 4. Commands of DGX 0.12, and what to write instead.

| Before | Now |
| --- | --- |
| `dgx pixel`, `dgx get` | `dgx pixel set`, `dgx pixel get` |
| `dgx text`, `dgx textsize` | `dgx text draw`, `dgx text size` |
| `dgx image` | `dgx image draw` |
| `dgx size` of a picture | `dgx image size`; `dgx size` is of a screen alone |
| `dgx count`, `dgx delay`, `dgx frame` | `dgx image count`, `dgx image delay`, `dgx image frame` |
| `dgx chart`, `dgx plot` | `dgx chart new`, `dgx chart draw` |
| `dgx series`, `dgx hide`, `dgx values`, `dgx push`, `dgx redraw`, `dgx axis`, `dgx axissize`, `dgx scale`, `dgx place`, `dgx at`, `dgx pie` | the same word after `dgx chart`: `dgx chart series` |
| `dgx vscreen`, `dgx copy` | `dgx vscreen new`, `dgx vscreen copy` |
| `dgx lut`, `dgx relut` | `dgx lut new`, `dgx lut fill` |
| `dgx destroy` | `dgx vscreen destroy`, `dgx lut destroy` |

- **A description of commands has one line `prefix`.** DGX 0.13.1 and 0.13.2
  take several in one file; in 1.0 the second is an error. The line
  `functions` does their work, see
  [The description file](tcl-c-api-en.md#the-description-file).
- **Compiled scripts, `.dgxt` files, go on working from 1.0 on**: a module
  compiled with one version 1.x runs in a program built with the same or a
  later version 1.x. A set of commands of a component keeps its older
  modules running with `OLD` of `dgx_tcl_commands()`, see
  [Changing the commands of a set](tcl-c-api-en.md#changing-the-commands-of-a-set).
  A module of a later version may be refused by an earlier
  program. Before 1.0 the format may change with every version: a pack of
  files with scripts is built with the version of DGX the program was built
  with, and is made again for 1.0.
- **The texts of errors** may change in any version. A script that has to
  tell errors apart reads the code, `-errorcode` in the options of `catch`.

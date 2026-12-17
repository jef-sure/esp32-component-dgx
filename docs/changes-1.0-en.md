# Changes planned for DGX 1.0

What DGX 1.0 changes for a program, written down ahead of it, so that code
written now can be ready. The page grows as each change is settled: what is
not here is not planned. Each entry says what changes, what a program
writes instead, and from which version the new form can be used.

Two ways of change, by what the old form allows:

- **A new name beside the old one.** The new form comes in a 0.12 version,
  the old one is deprecated then: it builds and works, and the compiler
  warns at every use, naming the new one. 1.0 only takes the old one away.
  Where this page says "comes in a 0.12 version", it names the version
  once the form is there.
- **The same name in another form.** Where a call keeps its name and takes
  other arguments, it changes in 1.0 itself. The compiler stops at a call
  in the old form, or, older than GCC 14, warns about it. The one change it
  does not see is that of table 1.

From 1.0 on, a change that breaks a call of a program comes only with 2.0;
the versions 1.x only add.

- [Deprecated names are taken away](#deprecated-names-are-taken-away)
- [Calls that can fail return esp_err_t](#calls-that-can-fail-return-esp_err_t)
- [Callbacks take user_data first](#callbacks-take-user_data-first)
- [The gauge is set up by one call with options](#the-gauge-is-set-up-by-one-call-with-options)
- [Constructors](#constructors)
- [Text and morphing](#text-and-morphing)
- [Easing gets its own names](#easing-gets-its-own-names)
- [Calls for drivers leave the headers of a program](#calls-for-drivers-leave-the-headers-of-a-program)
- [Names of structures](#names-of-structures)
- [The input of the window](#the-input-of-the-window)
- [Members of a screen](#members-of-a-screen)
- [What stays as it is](#what-stays-as-it-is)

## Deprecated names are taken away

Every name in the table [Deprecated names](api-en.md#deprecated-names) goes
in 1.0: the calls, types, constants and members there, the calls that give
a font (`TerminusTTFMedium12()`; a font is the constant
`&TerminusTTFMedium12`), the calls of 0.6 with fewer arguments, and the
header `drivers/vscreen.h`. The compiler warns at every place a program
uses one of them and names what to write instead. A program that builds
with 0.12 without such warnings needs no change for this part. The names
this page deprecates join that table as they come.

## Calls that can fail return esp_err_t

The calls of table 1 tell a failure by `false`. In 1.0 they return
`esp_err_t`, like the other calls that can fail: `ESP_OK` when the work is
done, otherwise an error code that names the reason.

Table 1. Calls that return esp_err_t in place of bool in 1.0, and what their false means now.

| Call | `false` now |
| --- | --- |
| `dgx_overlay_set()` | the screen is not of 16 bits, the layer is not a virtual screen of 8 bits or lies over another screen, or there is no memory |
| `dgx_overlay_set_alphas()` | the screen has no layer |
| `dgx_vscreen_copy()` | the two screens differ in size or depth |
| `dgx_vscreen_to_argb8888()` | the rectangle is not within the screen, or the screen does not give its pixels back |
| `dgx_matrix_copy()` | a NULL argument, or matrices of different sizes |
| `dgx_morph_glow_set_filter()` | no memory for what the filter needs |
| `dgx_ssd1322_grayscale()` | a level past 180, or not above the one before it |
| `dgx_dsi_tune()` | the numbers are not taken: another panel, another depth, or a number that makes no sense |
| `dgx_dsi_bench()`, `dgx_rgb_bench()` | no display yet, or no memory |
| `dgx_dsi_video_setup()`, `dgx_dsi_video_start()`, `dgx_rgb_video_setup()` | the video mode could not be set up or started; these three are for drivers, see [below](#calls-for-drivers-leave-the-headers-of-a-program) |

**The compiler does not catch this one.** `esp_err_t` is a number and
`ESP_OK` is 0, so a test written for the `bool`,
`if (!dgx_overlay_set(...))`, still builds with 1.0 and then takes success
for failure. When moving to 1.0, search the program for the names of
table 1 and compare what they return with `ESP_OK`:

```c
if (dgx_overlay_set(display, layer, 0, 0, lut, 255) != ESP_OK) {
    /* the layer is not there */
}
```

Calls that answer a question stay `bool`: `dgx_screen_is_readable()`,
`dgx_vscreen_is_linear()`, `dgx_bw_screen_is_paged()`,
`dgx_overlay_take_dirty()`, `dgx_hw_bounds()`, `dgx_bezier_draw_to()` and
the like.

## Callbacks take user_data first

A function a program gives to DGX gets the program's `user_data` as its
first argument, as `dgx_bw_bitmap_pixel_func_t`, `dgx_morph_dot_func_t` and
`dgx_morph_glow_filter_t` do already. Two kinds did not until 0.12.21,
which brought their new forms beside the old ones:

- the color function of a gauge, `dgx_gauge_color_with_fn_t`, takes
  `(int value, void *user_data)`; it changed with the gauge in 0.12.21, see
  the next section;
- the sources of a dot morph, `dgx_morph_sources_func_t`, take `user_data`
  last. `dgx_morph_from_func_t`, with `user_data` first, came in 0.12.21,
  with the calls that take it, `dgx_morph_plan()` in place of
  `dgx_morph_create()` and `dgx_morph_create_with()`, and
  `dgx_morph_text_plan()` in place of `dgx_morph_text_create()`, and the
  sources DGX gives in the new form: `dgx_morph_from_life()`,
  `dgx_morph_from_cells()` and `dgx_morph_from_cells_within()`.

The function that reads a JPEG picture has `user_data` first already, but
calls it `arg`: the member `arg` of `dgx_jpeg_t` became `user_data` in
0.12.21, the old name deprecated beside it.

## The gauge is set up by one call with options

`dgx_gauge_init_with()` and `dgx_gauge_init_soft()`, the second with
fourteen arguments, give way to one call that takes a structure of
options: where the ring is and how large, its angles and values, its
colors, the color function with `user_data` first, and soft edges with the
color around them. It came in 0.12.21: `dgx_gauge_setup()` with a
`dgx_gauge_options_t`, the color function a `dgx_gauge_color_func_t`; the
two calls of before are deprecated there.

## Constructors

Every constructor of a display takes its arguments in one order: the bus,
the lines of the panel, then what the panel is. These change in 1.0:

- `dgx_panel_init(bus, panel, rst, backlight, color_bits, cbo)` becomes
  `dgx_panel_init(bus, rst, backlight, color_bits, cbo, panel)`: the
  description of the panel goes where the resolution goes in the other
  constructors;
- `dgx_rgb_panel_init(bus, panel, rst, backlight, color_bits, cbo, frames)`
  becomes `dgx_rgb_panel_init(bus, rst, backlight, color_bits, cbo, panel,
  frames)`;
- `dgx_st7920_init(bus, rst, backlight, cs)` loses `cs`: the CS line of an
  ST7920, which is high while the panel listens, is given to the SPI bus
  as that of any other panel, and the bus drives it;
- the SPI and QSPI constructors lose the argument `cpolpha_mode`: the SPI
  mode, 0 to 3, goes into `dgx_spi_options_t`, where it can be set from
  0.12.21 on, as `spi_mode`.

## Text and morphing

- `dgx_font_glyph(font, code_point, &advance)` gives the advance into an
  `int`, not an `int16_t`, from 1.0 on, as every new call gives a size.
- The morph of handwritten text takes the context first, as
  `dgx_hw_draw(ctx, x, y, text)` and `dgx_hw_bounds(ctx, text, ...)` do:
  `dgx_hw_morph_draw_with(morph, t, ctx, x, y)` becomes
  `dgx_hw_morph_draw_with(ctx, x, y, morph, t)`, and
  `dgx_hw_morph_bounds(morph, ctx, ...)` becomes
  `dgx_hw_morph_bounds(ctx, morph, ...)`, in 1.0.
- The morph of one glyph into another by the order of its dots,
  `dgx_font_morph_create()`, is placed and sized when it is made; the other
  morphs are placed and sized when they are drawn. A form placed and sized
  when drawn came in 0.12.21, `dgx_morph_glyph_create()` and
  `dgx_morph_glyph_draw()`, and `dgx_font_morph_create()`,
  `dgx_font_morph_destroy()`, `dgx_font_symbol_morph_t` and
  `dgx_morph_symbol_draw()`, which draws it, are deprecated there.
- `dgx_font_make_point8()`, which draws a round dot into a small virtual
  screen of 8 bits for the dot renderers, becomes a call of
  `dgx_morph_render.h` that returns `esp_err_t` and refuses a screen that
  is not square or not of 8 bits: `dgx_morph_make_dot8()`, from 0.12.21
  on, there with any build options as the old call is.

## Easing gets its own names

`dgx_morph_progress()`, `dgx_morph_ease()`, `dgx_morph_easing_t` and its
`DGX_MORPH_LINEAR` and the others live in `dgx_ease.h` and serve any
animation, not only a morph. They get the names `dgx_ease_progress()`,
`dgx_ease()`, `dgx_easing_t` and `DGX_EASE_*` in 0.12.21; the old names
are deprecated there.

## Calls for drivers leave the headers of a program

Some calls in the headers a program includes are there only for the
drivers of DGX. In 1.0 they move to the headers that
[How DGX is built and tested](development-en.md) lists for a driver, which
are not kept stable between versions:

- of `dgx_bw_screen.h`: `dgx_bw_destroy_screen()`, `dgx_bw_set_pixel()`,
  `dgx_bw_get_pixel()`, `dgx_bw_fill_rectangle()`, `dgx_bw_fast_vline()`,
  `dgx_bw_set_area()`, `dgx_bw_wait_data()`, `dgx_bw_write_data()`,
  `dgx_bw_write_value()`;
- of `dgx_screen.h`: `dgx_overlay_forget()`;
- of `bus/dgx_dsi_esp32.h`: `dgx_dsi_video_setup()`, `dgx_dsi_video_start()`,
  `dgx_dsi_screen_functions()`, `dgx_dsi_orientation()`,
  `dgx_dsi_data_lanes()`;
- of `bus/dgx_rgb_esp32.h`: `dgx_rgb_video_setup()`,
  `dgx_rgb_screen_functions()`, `dgx_rgb_orientation()`,
  `dgx_rgb_pixel_clock()`, `dgx_rgb_clock_range()`;
- of `drivers/dgx_panel.h`: `dgx_panel_adj_madctl()` and
  `dgx_panel_adj_colmod()`;
- of `dgx_hw_font.h`: `dgx_hw_pixel()`;
- of `dgx_bits.h`: what reads and writes pixels in the memory of a screen,
  `dgx_read_buf_value()`, `dgx_fill_buf_value()` and their forms by the
  depth, `dgx_read_buf_value_16()` and the like, `dgx_fill_pixels()`,
  `dgx_fill_pixels_16()`, `dgx_fill_rows_16()`, and what packs bits into
  rows of one bit a pixel, `dgx_pack_bits_msb()`, `dgx_or_bits_msb()`,
  `dgx_andnot_bits_msb()`, `dgx_fill_bits_msb()`, `dgx_bit_reverse()`.

The structure of the I2C bus, `dgx_i2c_bus_t`, leaves
`bus/dgx_i2c_esp32.h` too, as those of the other buses are not in theirs: a
program holds the bus by the `dgx_bus_protocols_t *` the constructor gives.

## Names of structures

A structure is declared as `typedef struct dgx_xxx_t {...} dgx_xxx_t;`.
The ones whose own name, the tag, is other get that form in 1.0:
`struct _dgx_screen_t`, `_dgx_vscreen_t`, `_dgx_bw_vscreen_t`,
`_dgx_overlay_t`, `_dgx_screen_with_bus_t`, `_dgx_bus_protocols_t`,
`_dgx_lcd_init_cmd_t`, those of the DSI and RGB buses (a name with an
underscore and a capital letter or a second underscore first is reserved
in C), and `dgx_point_2d`, `dgx_font_`, `dgx_font_dot_`, `dgx_hw_font_`,
`dgx_hw_element_`, `dgx_hw_symbol_`, `dgx_morph_ctx`, `dgx_morph_glow`,
`dgx_morph_sprite`. A program that names a type by its `typedef`,
`dgx_screen_t`, sees no change; one that writes `struct _dgx_screen_t`, in
a declaration ahead of the header for instance, writes `dgx_screen_t`
instead.

## The input of the window

On the computer a window stands for a display:
`host/window/dgx_host_screen.h`. What a person does to the window,
`dgx_host_keys()`, `dgx_host_screen_fingers()` and `dgx_host_finger_t`,
moves to a header of its own, `host/window/dgx_host_input.h`, apart from
what the window shows. Until 1.0, `dgx_host_screen.h` includes the new
header, so a program builds either way. From 1.0 on, a program that reads
keys or fingers includes `dgx_host_input.h` itself. The new header came in
0.12.21.

These calls stay outside the promise of 1.0 until DGX has a way to read
input on a board too: they may change in a version 1.x.

## Members of a screen

`dgx_screen_t` and `dgx_vscreen_t` stay open structures, but only the
members of table 2 are for a program.

Table 2. The members of a screen a program may use, and how.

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
They may change, be renamed or go in any version, a 1.x included; this holds
already. A program changes what they stand for through calls:
`dgx_screen_batch_begin()`, `dgx_screen_clip()`, `dgx_screen_wait()` and
the others. A driver of a new display uses them through the headers that
[How DGX is built and tested](development-en.md) lists for a driver, which
are not kept stable either.

## What stays as it is

- `dgx_bits.h` stays a header for a program, with what a program has use
  for: `DGX_MIN()`, `DGX_MAX()`, `DGX_ABS()`, `DGX_INT_SWAP()`; the colors,
  `DGX_RGB_16()`, `dgx_rgb_to_16()`, `DGX_R_FROM_16()` and the like; the
  turns of the bits of a mask of a dashed line, `dgx_rol_bits()`,
  `dgx_ror_bits()`, `dgx_rol_nbits()`, `dgx_ror_nbits()`; and the bytes of
  pixels, `dgx_color_points_to_bytes()`, `dgx_bytes_to_color_points()`,
  `dgx_color_bits_to_bytes()`. What it has besides goes, see
  [above](#calls-for-drivers-leave-the-headers-of-a-program).
- The enumerators named in the old way, `DgxScreenRGB`, `DgxOutputNormal`,
  `DgxDsiOneFrame` and the others, keep their names.
- The calls named after a driver that set its own scale of brightness or
  contrast, `dgx_ssd1351_brightness()`, `dgx_ssd1322_brightness()`,
  `dgx_st7565r_contrast()`, stay beside `dgx_screen_brightness()`.

# DGX cookbook: handwriting and morphing

[Русская версия](cookbook-handwriting-ru.md)

Text written by a pen stroke by stroke, and symbols that turn into one another,
with DGX on an ESP32.

`scr` or `lcd` in the code is the display, made as in
[A minimal example](../README.md#a-minimal-example).

All recipes by topic: the [cookbook](cookbook-en.md).

## Contents

- [Handwritten text](#handwritten-text)
- [Morph handwritten text](#morph-handwritten-text)
- [Morph one glyph into another](#morph-one-glyph-into-another)

## Handwritten text

A handwritten font stores every symbol as pen strokes on a grid. How a text
is written, its size, its pen and its ink, is kept in a context,
`dgx_hw_context_t`, filled by the names of its members. `scale_x` is the
number of pixels per grid cell: a line of `font0ss` is 202 cells high, so
0.25 gives a line of about 50 pixels. The pen width is in pixels.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-light.png" width="560" alt="A handwritten line, finished and half written">
</picture>

```c
#include "dgx_hw_font.h"
#include "fonts/font0ss.h"

// a pen 3 pixels wide, letters joined
dgx_hw_context_t hw = {.scr = scr, .font = &font0ss, .scale_x = 0.25f, .width = 3, .color = color, .joined = true};

// x is the left end of the line, y its base line
dgx_hw_draw(&hw, 10, 80, "Hello, World");
```

To fit a text to the screen, ask for its box in grid cells and choose the
size by it; then ask for the pixels the text paints at that size, the pen
counted, and put them where they belong. Both boxes count from the start of
the line on its base line, so `top` is negative:

```c
// the largest size that fits the width: the pen adds half its width on each side
int left, top, right, bottom;
dgx_hw_text_box(hw.font, text, &left, &top, &right, &bottom);
hw.scale_x = (scr->width - 2 * margin - hw.width) / (float)(right - left + 1);

// the text in the middle of the screen
int x = 0, y = 0, width, height;
if (dgx_hw_bounds(&hw, text, &left, &top, &width, &height)) {
    x = (scr->width - width) / 2 - left;
    y = (scr->height - height) / 2 - top;
}
dgx_hw_draw(&hw, x, y, text);
```

To write it stroke by stroke, begin a writing and draw it on as time goes.
Effort is the distance the pen has travelled, in grid cells:

```c
hw.pace = dgx_hw_pace(hw.font, 6);                  // the pen slows down in bends; left out, an even speed
dgx_hw_writing_t writing;
dgx_hw_writing_begin_with(&writing, &hw, x, y, text);

const float   tempo = 1500;                         // grid cells per second
const int64_t start = esp_timer_get_time();
while (!dgx_hw_writing_draw_to(&writing, tempo * (esp_timer_get_time() - start) * 1e-6f)) {
    vTaskDelay(1);
}
```

For a soft (anti-aliased) pen edge give `.width = DGX_PEN_SOFT | 3` and draw into
an 8-bit virtual screen, where `color` is an amount of ink up to 255; send
it to the display through a color table that runs from the paper color to
the ink color.

Examples: [examples/hw_font_demo](../examples/hw_font_demo),
[examples/hw_soft_pen_demo](../examples/hw_soft_pen_demo). Details:
[docs/handwriting-en.md](handwriting-en.md)
([Russian](handwriting-ru.md)).

## Morph handwritten text

Every stroke is a Bezier curve, so one text can turn into another. Each frame
is a new picture: draw it into a virtual screen and send that to the display.

```c
// the band holds amounts of ink, 0 to 255; lut[] holds the screen colors for them,
// from the paper at 0 to the ink at 255, given as 0xRRGGBB
static uint16_t lut[256];
dgx_lut_gradient(lut, 0, 256, 0xffffff, 0x182478);
dgx_screen_t *band = dgx_vscreen_init(scr->width, 100, 8, DgxScreenRGB);
dgx_hw_morph_t *morph = dgx_hw_morph_create(&font0ss, "hello", "world", true);
const dgx_hw_context_t hw = {.scr = band, .scale_x = 0.4f, .width = 4, .color = 255};

const int64_t start = esp_timer_get_time();
float         t;
do {
    t = dgx_ease_progress(start, esp_timer_get_time(), 1500000);   // 0 .. 1 in 1.5 s
    dgx_fill_rectangle(band, 0, 0, band->width, band->height, 0);
    dgx_hw_morph_draw_with(&hw, 10, 70, morph, dgx_ease(DGX_EASE_SMOOTHSTEP, t));
    dgx_vscreen8_to_screen16(scr, 0, 70, band, lut, 0);
    vTaskDelay(1);
} while (t < 1);

dgx_hw_morph_destroy(&morph);
```

`dgx_hw_morph_text_create()` morphs letter by letter instead, each letter
with a progress of its own, so the letters that stay the same do not move:
a clock, for one. Example: [examples/hw_morph_demo](../examples/hw_morph_demo).

## Morph one glyph into another

A glyph becomes a matrix of dots, and the dots of one glyph fly to the
places of the other. Build with `CONFIG_DGX_ENABLE_MORPH`.

```c
#include "dgx_morph.h"
#include "dgx_morph_render.h"
#include "dgx_morph_sources.h"

const int cell = 8, margin = cell;      // a dot is 8 pixels; its glow needs a margin around the glyph

// both glyphs as dot matrices on the same grid
dgx_bit_matrix_t *from = dgx_morph_glyph_matrix(font, '1');
dgx_bit_matrix_t *to = dgx_morph_glyph_matrix(font, '8');

// the plan: which dot flies where
dgx_morph_t *morph = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);

// a renderer that draws glowing dots into a buffer of its own
const int width = from->width * cell + 2 * margin, height = from->height * cell + 2 * margin;
dgx_morph_glow_t *glow = dgx_morph_glow_create(width, height, cell, scr->color_bits);

// the frames: half a second from the first glyph to the second
const int64_t start = esp_timer_get_time();
float         t;
do {
    t = dgx_ease_progress(start, esp_timer_get_time(), 500000);
    dgx_morph_draw(morph, t, margin, margin, cell, true, dgx_morph_glow_dot, glow);
    dgx_morph_glow_present(glow, t, scr, x, y);
    vTaskDelay(1);
} while (t < 1.0f);

dgx_morph_glow_destroy(&glow);
dgx_morph_destroy(&morph);
dgx_matrix_destroy(&from);
dgx_matrix_destroy(&to);
```

In a dot font whose dots are listed in an order meant for morphing, such as
`CasusDotView`, a glyph can also morph dot by dot: dot i of one glyph flies
to dot i of the other, and the dots one glyph has more than the other go into
its last dot or come out of it. Such a morph is placed and sized when it is
drawn, by the same renderers:

```c
dgx_morph_glyph_t *digit = dgx_morph_glyph_create(&CasusDotView, '0', '2');

// the glyph at (x, y) of the glow's frame, a dot of cell x cell pixels
dgx_morph_glyph_draw(digit, dgx_ease(DGX_EASE_SMOOTHSTEP, t), x, y, cell, dgx_morph_glow_dot, glow);
dgx_morph_glow_present(glow, t, scr, left, top);

dgx_morph_glyph_destroy(&digit);
```

Examples: [examples/glyph_morph_demo](../examples/glyph_morph_demo) (one large
symbol, sized to the screen), [examples/morph_demo](../examples/morph_demo)
(words, letter by letter),
[examples/weather_morph_demo](../examples/weather_morph_demo) and
[examples/life_morph_demo](../examples/life_morph_demo). How the plan is made,
the other renderers and your own patterns in place of glyphs are in
[docs/morphing-en.md](morphing-en.md)
([Russian](morphing-ru.md)).

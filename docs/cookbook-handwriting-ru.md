# Рецепты DGX: рукописный текст и морфинг

[English version](cookbook-handwriting-en.md)

Текст, который перо пишет штрих за штрихом, и символы, которые превращаются
друг в друга, с DGX на ESP32.

`scr` или `lcd` в коде — это дисплей, созданный как в
[минимальном примере](../README-ru.md#минимальный-пример).

Все рецепты по темам — в [общем списке](cookbook-ru.md).

## Содержание

- [Рукописный текст](#рукописный-текст)
- [Морфинг рукописного текста](#морфинг-рукописного-текста)
- [Морфинг одного глифа в другой](#морфинг-одного-глифа-в-другой)

## Рукописный текст

Рукописный шрифт хранит каждый символ как штрихи пера на сетке. То, как
пишется текст, — его размер, перо и чернила — хранится в контексте,
`dgx_hw_context_t`, который заполняют по именам полей. `scale_x` — число
пикселей на клетку сетки: строка `font0ss` высотой 202 клетки, так что 0.25
даёт строку примерно в 50 пикселей. Толщина пера задаётся в пикселях.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/handwriting-light.png" width="560" alt="Рукописная строка, готовая и написанная наполовину">
</picture>

```c
#include "dgx_hw_font.h"
#include "fonts/font0ss.h"

// a pen 3 pixels wide, letters joined
dgx_hw_context_t hw = {.scr = scr, .font = &font0ss, .scale_x = 0.25f, .width = 3, .color = color, .joined = true};

// x is the left end of the line, y its base line
dgx_hw_draw(&hw, 10, 80, "Hello, World");
```

Чтобы вписать текст в экран, спросите, сколько клеток сетки он занимает, и
выберите по этому размер; потом спросите, какие пиксели текст закрашивает в
этом размере, с учётом пера, и поставьте их на место. Оба прямоугольника
отсчитываются от начала строки на её базовой линии, поэтому `top`
отрицательный:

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

Чтобы текст писался штрих за штрихом, начните письмо и дорисовывайте его с
течением времени. Трудоёмкость — это путь, который прошло перо, в клетках
сетки:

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

Для мягкого (сглаженного) края пера задайте `.width = DGX_PEN_SOFT | 3` и
рисуйте в 8-битный виртуальный экран, где `color` — количество чернил до 255;
на дисплей его отправляют через таблицу цветов, которая идёт от цвета бумаги
к цвету чернил.

Примеры: [examples/hw_font_demo](../examples/hw_font_demo),
[examples/hw_soft_pen_demo](../examples/hw_soft_pen_demo). Подробно:
[docs/handwriting-ru.md](handwriting-ru.md)
([English](handwriting-en.md)).

## Морфинг рукописного текста

Каждый штрих — кривая Безье, поэтому один текст может превратиться в другой.
Каждый кадр — новая картинка: рисуйте его в виртуальный экран и отправляйте
на дисплей.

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

`dgx_hw_morph_text_create()` вместо этого превращает текст буква за буквой,
у каждой буквы свой ход, так что одинаковые буквы стоят на месте: это
нужно, например, часам. Пример: [examples/hw_morph_demo](../examples/hw_morph_demo).

## Морфинг одного глифа в другой

Глиф превращается в матрицу точек, и точки одного глифа летят на места
точек другого. Собирайте с `CONFIG_DGX_ENABLE_MORPH`.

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

В точечном шрифте, точки которого перечислены в порядке, рассчитанном на
морфинг, как в `CasusDotView`, глиф может превращаться и точка за точкой:
точка i одного глифа летит в точку i другого, а лишние точки того глифа, у
которого их больше, сливаются в его последнюю точку или выходят из неё.
Место и размер такого морфа задаются при рисовании, рисуют его те же
рендереры:

```c
dgx_morph_glyph_t *digit = dgx_morph_glyph_create(&CasusDotView, '0', '2');

// the glyph at (x, y) of the glow's frame, a dot of cell x cell pixels
dgx_morph_glyph_draw(digit, dgx_ease(DGX_EASE_SMOOTHSTEP, t), x, y, cell, dgx_morph_glow_dot, glow);
dgx_morph_glow_present(glow, t, scr, left, top);

dgx_morph_glyph_destroy(&digit);
```

Примеры: [examples/glyph_morph_demo](../examples/glyph_morph_demo) (один
большой символ в размер экрана), [examples/morph_demo](../examples/morph_demo)
(слова, буква за буквой),
[examples/weather_morph_demo](../examples/weather_morph_demo) и
[examples/life_morph_demo](../examples/life_morph_demo). Как строится план,
другие рендереры и собственные узоры вместо глифов — в
[docs/morphing-ru.md](morphing-ru.md)
([English](morphing-en.md)).

# Рецепты DGX: индикаторы, графики и фигуры

[English version](cookbook-figures-en.md)

Значения в виде колец, секторов, линий и столбцов, фигуры с мягкими краями и
градиентами с DGX на ESP32. Циферблат со стрелкой — в
[README](../README-ru.md#циферблат-со-стрелкой), полоса прогресса и значок
батареи — в [рецептах на каждый день](cookbook-ru.md#элементы-управления).

`scr` или `lcd` в коде — это дисплей, созданный как в
[минимальном примере](../README-ru.md#минимальный-пример).

Все рецепты по темам — в [общем списке](cookbook-ru.md).

## Содержание

- [Кольцевой индикатор](#кольцевой-индикатор)
- [Круговая диаграмма, дуги, значок Wi-Fi](#круговая-диаграмма-дуги-значок-wi-fi)
- [График](#график)
- [График с осями](#график-с-осями)
- [QR-код](#qr-код)
- [Круг с мягким краем](#круг-с-мягким-краем)
- [Фигуры с градиентами, полупрозрачные, между пикселями](#фигуры-с-градиентами-полупрозрачные-между-пикселями)

## Кольцевой индикатор

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/gauge-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/gauge-light.png" width="480" alt="Кольцевой индикатор при трёх значениях">
</picture>

```c
#include "dgx_gauge.h"

static uint32_t gauge_color(void *user_data, int value) {
    return value < 70 ? DGX_GREEN(dgx_rgb_to_16) : DGX_RED(dgx_rgb_to_16);
}

dgx_gauge_t gauge;
const dgx_gauge_options_t ring = {
    .center_x         = scr->width / 2,
    .center_y         = scr->height / 2,
    .inner_radius     = 40,
    .width            = 12,                          // ring width
    .start_angle      = 135.0f,                      // degrees
    .sweep_degrees    = 270,                         // clockwise
    .min_value        = 0,
    .max_value        = 100,
    .background_color = DGX_DARKGREY(dgx_rgb_to_16), // color of the inactive steps
    .color            = gauge_color,
};
dgx_gauge_setup(&gauge, scr, &ring);            // draws the empty ring

dgx_gauge_set_value(&gauge, 42);                // redraws only the steps that changed
```

С `.soft = true` и `.around_color`, цветом вокруг кольца, края кольца мягкие
и смешиваются с этим цветом.
Пример: [examples/soft_shapes_demo](../examples/soft_shapes_demo), сцена GAUGE.

## Круговая диаграмма, дуги, значок Wi-Fi

Углы — в градусах, против часовой стрелки, 0 смотрит вправо. Эллипс с
равными радиусами — это круг.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/figures-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/figures-light.png" width="700" alt="Круговая диаграмма, секторы, дуги, нарисованные перьями разной толщины, и значок Wi-Fi">
</picture>

```c
// a pie chart
dgx_fill_sector(scr, cx, cy, r, r, 0, 100, red);
dgx_fill_sector(scr, cx, cy, r, r, 100, 190, green);
dgx_fill_sector(scr, cx, cy, r, r, 190, 360, blue);
dgx_draw_ellipse(scr, cx, cy, r, r, white);     // the outline

// a Wi-Fi icon: a dot and three quarter-turn arcs, pen 3 pixels wide
dgx_fill_circle(scr, cx, cy, 2, white);
for (int i = 1; i <= 3; ++i) dgx_draw_arc(scr, cx, cy, i * 9, i * 9, 45, 135, 3, white);
```

Пример: [examples/figures_scroll_demo](../examples/figures_scroll_demo).

## График

Линия через список точек, нарисованная пером заданной толщины. Все стыки
круглые, поэтому на поворотах у линии нет зазубрин.

```c
// 48 readings, 6 pixels apart, by a pen 3 pixels wide
static dgx_point_2d_t graph[48];
for (int i = 0; i < 48; ++i) graph[i] = (dgx_point_2d_t){.x = 10 + i * 6, .y = 200 - reading[i]};
dgx_draw_polyline(scr, graph, 48, 3, ink);
```

`DGX_PEN_SOFT | 3` даёт линии мягкий край, как и кривой, см.
[Рукописный текст](cookbook-handwriting-ru.md#рукописный-текст). Замкнутый контур — это список,
последняя точка которого повторяет первую.

На цветном экране мягкая, плавная или полупрозрачная линия рисуется
вызовом `dgx_draw_polyline_with()`, точки которого задаются в шестнадцатых
долях пикселя. Для значений графика `DGX_POLYLINE_MONOTONE` проводит через
них плавную кривую и не показывает пиков, которых в значениях нет:

```c
static dgx_point_2d_t graph[48];
for (int i = 0; i < 48; ++i) graph[i] = (dgx_point_2d_t){.x = (10 + i * 6) * DGX_SUBPIXEL, .y = (200 - reading[i]) * DGX_SUBPIXEL};
dgx_polyline_t line = {.points = graph, .count = 48, .width = 5 * DGX_SUBPIXEL / 2, .way = DGX_POLYLINE_MONOTONE,
                       .paint = {.color = ink, .flags = DGX_PAINT_SOFT}};
dgx_draw_polyline_with(scr, &line);
```

Пример: [examples/soft_shapes_demo](../examples/soft_shapes_demo), сцена CHART.

## График с осями

График рисует в своём поле массивы значений самой программы: линии, плавные
кривые или столбцы, сетку, оси с подписями. Шкалы находятся по значениям, с
круглым шагом, и линии сетки и деления осей стоят на одних и тех же шагах.
Температура, которая хранится в десятых долях градуса, пишется в градусах
через `decimals`.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-light.png" width="700" alt="График суток: температура плавной кривой над закрашенной областью, осадки столбцами на своей шкале, три оси; кольцо из долей">
</picture>

```c
// 48 half hours: the temperature and the rain in tenths, the rain on a scale of its own
static int32_t temperature[48], rain[48];
dgx_chart_series_t series[] = {{.values = rain, .kind = DGX_CHART_BARS, .flags = DGX_CHART_RIGHT, .paint = {.color = blue}},
                               {.values = temperature, .kind = DGX_CHART_CURVE, .width = 2 * DGX_SUBPIXEL, .flags = DGX_CHART_AREA,
                                .paint = {.color = orange, .flags = DGX_PAINT_SOFT},
                                .area = {.color = orange, .opacity = 80, .flags = DGX_PAINT_OPACITY}}};
dgx_chart_t chart = {.x = 40, .y = 10, .w = 240, .h = 140, .series = series, .series_count = 2, .count = 48,
                     .paper = paper, .grid = gray, .flags = DGX_CHART_GRID, .grid_x = 6};
dgx_chart_draw(scr, &chart);

const dgx_font_context_t small = {.scr = scr, .font = &LiberationSansRegular12, .color = gray};
dgx_chart_axis_t left = {.side = DGX_CHART_AXIS_LEFT, .color = gray, .tick = 3, .gap = 2, .text = &small, .decimals = 1, .unit = "°"};
dgx_chart_axis_draw(scr, &chart, &left);
```

График, который продолжается, принимает по значению на каждый ряд за раз и
рисует только то, что они меняют: при `DGX_CHART_SHIFT` значения сдвигаются
влево, при `DGX_CHART_SWEEP` новое занимает место самого старого и ничего не
сдвигается — так удобно рисовать на дисплее за шиной, который нельзя
прочитать.

```c
chart.mode = DGX_CHART_SWEEP;
int32_t now[] = {rain_now, temperature_now};
dgx_chart_push(scr, &chart, now, NULL);
```

`dgx_chart_pie_draw()` рисует круговую диаграмму или кольцо из долей по
значениям. Мягкие линии смешиваются с тем, что под ними, там, где экран можно
прочитать: на дисплее за шиной рисуйте график на виртуальном экране его
размера, как это делает пример.

Пример: [examples/chart_demo](../examples/chart_demo). Подробности: [справочник API, «Графики»](api-ru.md#графики).

## QR-код

Адрес или имя сети с паролем для камеры телефона. Код встаёт в середину
прямоугольника, как можно крупнее, вместе с белым полем, без которого он
плохо читается:

```c
#include "dgx_qr.h"

dgx_qr_draw_text(scr, 0, 0, scr->width, scr->height, "http://192.168.4.1/");
dgx_qr_draw_text(scr, 0, 0, scr->width, scr->height, "WIFI:T:WPA;S:my network;P:its password;;");
```

Код, который рисуется в каждом кадре, делается один раз:

```c
dgx_qr_t *qr = dgx_qr_create("http://192.168.4.1/", DGX_QR_ECC_LOW);
// в каждом кадре
dgx_qr_draw(frame, 10, 10, 120, 120, qr);
// когда код больше не нужен
dgx_qr_destroy(&qr);
```

`dgx_qr_module()` говорит, тёмная ли клетка: это для программы, которая
печатает код в консоль или рисует его по-своему. Подробности:
[справочник API, «QR-коды»](api-ru.md#qr-коды).

## Круг с мягким краем

Залитый круг берёт мягкий край пера: добавьте `DGX_PEN_SOFT` к его радиусу.
Край смешивается с тем, что под ним, по той доле каждого пикселя, которую
закрывает круг, так что пиксель должен быть количеством чернил: рисуйте на
8-битном виртуальном экране и отправляйте его на дисплей через таблицу
цветов от бумаги к чернилам.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-circle-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-circle-light.png" width="575" alt="Жёсткие круги поверх мягких, мягкие круги, закрывающие друг друга на серой бумаге, и жёсткий и мягкий круг вчетверо крупнее">
</picture>

```c
dgx_screen_t   *band = dgx_vscreen_init(320, 60, 8, DgxScreenRGB);
static uint16_t lut[256];
dgx_lut_gradient(lut, 0, 256, 0x102040, 0xffc800);           // from the paper to the ink, as 0xRRGGBB

dgx_fill_rectangle(band, 0, 0, band->width, band->height, 0);  // paper
dgx_fill_circle(band, 30, 30, DGX_PEN_SOFT | 20, 255);        // a circle of ink
dgx_fill_circle(band, 50, 30, DGX_PEN_SOFT | 12, 0);          // ink 0: a circle of paper over it
dgx_vscreen8_to_screen16(lcd, 0, 100, band, lut, 0);
```

Круг закрывает то, что под ним, как и жёсткий.
`DGX_PEN_SOFT | DGX_PEN_MAX | r` вместо этого оставляет большее из
количеств чернил, как перо, и тогда байт в байт совпадает с точкой пера. На
любом другом экране круг рисуется жёстким. Подробно:
[Мягкий круг](pen-ru.md#мягкий-круг)
в docs/pen-ru.md; вызов: [Примитивы рисования](api-ru.md#примитивы-рисования).
На цветном экране круг с мягким краем — это `dgx_fill_ellipse_with()`, см.
следующий рецепт.

## Фигуры с градиентами, полупрозрачные, между пикселями

Кольца, клинья, эллипсы, прямоугольники со скруглёнными углами,
многоугольники и линии через точки принимают положение в шестнадцатых
долях пикселя и заливку: один цвет или градиент, непрозрачную или
полупрозрачную, с жёсткими или мягкими краями. Рисуются они на любом
экране.

```c
// a card: a rectangle with round corners, darker to the bottom, a little translucent
dgx_round_rectangle_t card = {.x = 20 * DGX_SUBPIXEL, .y = 40 * DGX_SUBPIXEL, .w = 200 * DGX_SUBPIXEL, .h = 80 * DGX_SUBPIXEL,
                              .r = 12 * DGX_SUBPIXEL,
                              .paint = {.color = light, .color2 = dark, .gx = {0, 0}, .gy = {40 * DGX_SUBPIXEL, 120 * DGX_SUBPIXEL},
                                        .opacity = 200, .flags = DGX_PAINT_SOFT | DGX_PAINT_LINEAR | DGX_PAINT_OPACITY}};
dgx_fill_round_rectangle_with(scr, &card);

// a dot that moves by a tenth of a pixel a frame
dgx_ellipse_t dot = {.x = lroundf(px * DGX_SUBPIXEL), .y = lroundf(py * DGX_SUBPIXEL), .rx = 3 * DGX_SUBPIXEL, .ry = 3 * DGX_SUBPIXEL,
                     .paint = {.color = white, .flags = DGX_PAINT_SOFT}};
dgx_fill_ellipse_with(scr, &dot);

// a star of five points in one stroke, its middle filled too
static const dgx_point_2d_t star[5] = {{1600, 320}, {2240, 2300}, {560, 1080}, {2640, 1080}, {960, 2300}};
dgx_polygon_t p = {.points = star, .count = 5, .paint = {.color = gold, .flags = DGX_PAINT_SOFT}};
dgx_fill_polygon_with(scr, &p);
```

Мягкие края и полупрозрачная заливка смешиваются с тем, что есть на
экране, там, где его можно прочитать; на дисплее за шиной задайте
`DGX_PAINT_PAPER` и цвет под фигурой в `paper`. Непрозрачному градиенту
ничего под ним не нужно. Фигура, сдвинутая на целые пиксели, даёт те же
пиксели, так что её можно рисовать полосами строк. Правила и скорость:
[Фигуры между пикселями](api-ru.md#фигуры-между-пикселями).
Пример: [examples/soft_shapes_demo](../examples/soft_shapes_demo) рисует каждую фигуру с жёсткими
и с мягкими краями рядом, на круглом AMOLED.

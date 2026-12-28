# DGX cookbook: gauges, charts and shapes

[Русская версия](cookbook-figures-ru.md)

Values shown as rings, pies, lines and bars, and shapes with soft edges and
gradients, with DGX on an ESP32. A dial with a needle is in the
[README](../README.md#a-dial-with-a-needle), a progress bar and a battery icon in
the [cookbook](cookbook-en.md#controls).

`scr` or `lcd` in the code is the display, made as in
[A minimal example](../README.md#a-minimal-example).

All recipes by topic: the [cookbook](cookbook-en.md).

## Contents

- [A gauge](#a-gauge)
- [A pie chart, arcs, a Wi-Fi icon](#a-pie-chart-arcs-a-wi-fi-icon)
- [A graph](#a-graph)
- [A chart with axes](#a-chart-with-axes)
- [A QR code](#a-qr-code)
- [A circle with a soft edge](#a-circle-with-a-soft-edge)
- [Shapes with gradients, translucent, between pixels](#shapes-with-gradients-translucent-between-pixels)

## A gauge

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/gauge-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/gauge-light.png" width="480" alt="A gauge at three values">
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

With `.soft = true` and `.around_color`, the color around the ring, the ring
has soft edges, mixed with that color.
Example: [examples/soft_shapes_demo](../examples/soft_shapes_demo), the scene GAUGE.

## A pie chart, arcs, a Wi-Fi icon

Angles are in degrees, counter-clockwise, and 0 points to the right. With
equal radii an ellipse is a circle.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/figures-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/figures-light.png" width="700" alt="A pie chart, sectors, arcs drawn with pens of several widths and a Wi-Fi icon">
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

Example: [examples/figures_scroll_demo](../examples/figures_scroll_demo).

## A graph

A line through a list of points, drawn by a pen of a width. Every joint is
round, so the line has no notches where it turns.

```c
// 48 readings, 6 pixels apart, by a pen 3 pixels wide
static dgx_point_2d_t graph[48];
for (int i = 0; i < 48; ++i) graph[i] = (dgx_point_2d_t){.x = 10 + i * 6, .y = 200 - reading[i]};
dgx_draw_polyline(scr, graph, 48, 3, ink);
```

`DGX_PEN_SOFT | 3` gives the line a soft edge, as it does to a curve, see
[Handwritten text](cookbook-handwriting-en.md#handwritten-text). A closed outline is a list whose last
point repeats the first.

On a screen of colors a soft line, a smooth one, or a translucent one is
`dgx_draw_polyline_with()`, its points in sixteenths of a pixel. For the
values of a chart, `DGX_POLYLINE_MONOTONE` goes smoothly through them and
shows no peak they do not have:

```c
static dgx_point_2d_t graph[48];
for (int i = 0; i < 48; ++i) graph[i] = (dgx_point_2d_t){.x = (10 + i * 6) * DGX_SUBPIXEL, .y = (200 - reading[i]) * DGX_SUBPIXEL};
dgx_polyline_t line = {.points = graph, .count = 48, .width = 5 * DGX_SUBPIXEL / 2, .way = DGX_POLYLINE_MONOTONE,
                       .paint = {.color = ink, .flags = DGX_PAINT_SOFT}};
dgx_draw_polyline_with(scr, &line);
```

Example: [examples/soft_shapes_demo](../examples/soft_shapes_demo), the scene CHART.

## A chart with axes

A chart draws the program's own arrays of values in a field: lines, smooth
curves or bars, a grid, axes with labels. Its scales are found from the
values, at round steps, and the lines of the grid and the ticks of the axes
stand on the same steps. A temperature kept in tenths of a degree is written
in degrees by `decimals`.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/chart-light.png" width="700" alt="A chart of a day: the temperature as a smooth curve over a shaded area, the rain as bars of a scale of their own, three axes; a ring of slices">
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

A chart that goes on takes a value for every series at a time and draws only
what it changes: with `DGX_CHART_SHIFT` the values move left, with
`DGX_CHART_SWEEP` a new one takes the place of the oldest and nothing moves,
which suits a display behind a bus that cannot be read.

```c
chart.mode = DGX_CHART_SWEEP;
int32_t now[] = {rain_now, temperature_now};
dgx_chart_push(scr, &chart, now, NULL);
```

`dgx_chart_pie_draw()` draws a pie or a ring of slices by the shares of
values. Soft lines mix with what is under them where the screen can be read:
on a display behind a bus, draw the chart on a virtual screen as large as it,
as the example does.

Example: [examples/chart_demo](../examples/chart_demo). Details: [API reference, Charts](api-en.md#charts).

## A QR code

An address, or the name and the password of a network, for the camera of a
phone. The code stands in the middle of the rectangle, as large as it fits,
with the white margin a reader needs:

```c
#include "dgx_qr.h"

dgx_qr_draw_text(scr, 0, 0, scr->width, scr->height, "http://192.168.4.1/");
dgx_qr_draw_text(scr, 0, 0, scr->width, scr->height, "WIFI:T:WPA;S:my network;P:its password;;");
```

A code that is drawn in every frame is made once:

```c
dgx_qr_t *qr = dgx_qr_create("http://192.168.4.1/", DGX_QR_ECC_LOW);
// in every frame
dgx_qr_draw(frame, 10, 10, 120, 120, qr);
// when it is not needed any more
dgx_qr_destroy(&qr);
```

`dgx_qr_module()` tells whether a module is dark, for a program that prints
the code to a console or draws it in its own way. Details: the
[API reference, QR codes](api-en.md#qr-codes).

## A circle with a soft edge

A filled circle takes the soft edge of the pen: add `DGX_PEN_SOFT` to its
radius. The edge is mixed with what lies under it by how much of each pixel
the circle covers, so a pixel has to be an amount of ink: draw on an 8-bit
virtual screen and send it to the display through a table of colors from the
paper to the ink.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-circle-dark.png">
  <img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/soft-circle-light.png" width="575" alt="Hard circles over soft ones, soft circles covering each other on a gray paper, and a hard and a soft circle four times as large">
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

The circle covers what is under it, as the hard one does.
`DGX_PEN_SOFT | DGX_PEN_MAX | r` keeps the larger ink instead, as the pen
does, and is then the dot of the pen byte for byte. On any other screen the
circle is the hard one. Details: [A soft circle](pen-en.md#a-soft-circle)
in docs/pen-en.md; the call: [Drawing primitives](api-en.md#drawing-primitives).
On a screen of colors a circle with a soft edge is `dgx_fill_ellipse_with()`,
see the next recipe.

## Shapes with gradients, translucent, between pixels

Rings, wedges, ellipses, rectangles with round corners, polygons and lines
through points take their places in sixteenths of a pixel and a paint: one
color or a gradient, opaque or translucent, with hard or soft edges. They
draw on any screen.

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

Soft edges and translucent paint are mixed with what the screen has where
it can be read; on a display behind a bus, give `DGX_PAINT_PAPER` and the
color under the shape in `paper`. An opaque gradient needs nothing under it.
A shape moved by whole pixels has the same pixels, so it can be drawn into
strips of rows. The rules and the speed:
[Shapes between pixels](api-en.md#shapes-between-pixels).
Example: [examples/soft_shapes_demo](../examples/soft_shapes_demo) draws each shape with hard edges
and with soft ones side by side on a round AMOLED.

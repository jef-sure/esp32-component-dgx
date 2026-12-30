# API reference

[Русская версия](api-ru.md)

The calls of DGX by header, how screens are shared by tasks, how a screen is
turned, what Kconfig switches on, and what DGX does not do. How to put them
together: the recipes of the [cookbook](cookbook-en.md).

- [The calls](#the-calls)
  - [Drawing primitives](#drawing-primitives)
  - [Text and fonts](#text-and-fonts)
  - [Handwritten fonts](#handwritten-fonts)
  - [Dot morphing framework](#dot-morphing-framework)
  - [Colors](#colors)
  - [Virtual screens](#virtual-screens-api)
  - [Arc gauge](#arc-gauge)
  - [Charts](#charts)
  - [Bus backends](#bus-backends)
  - [Controlling a display](#controlling-a-display)
  - [Drawing inside a rectangle: the clip](#drawing-inside-a-rectangle-the-clip)
  - [Flush control and batching](#flush-control-and-batching)
  - [Snapshots of a screen](#snapshots-of-a-screen)
  - [A pack of files](#a-pack-of-files)
- [Drawing from several tasks](#drawing-from-several-tasks)
- [Coordinates and orientation](#coordinates-and-orientation)
- [Build options](#build-options)
- [Known gaps](#known-gaps)
- [Deprecated names](#deprecated-names)

## The calls

Every drawing and text call takes a `dgx_screen_t *`, so the same code works
across hardware panels and virtual screens. Colors are plain `uint32_t` values
packed for the target pixel format (see [Colors](#colors)).

### Drawing primitives

Declared in [include/dgx_draw.h](../include/dgx_draw.h):

| Function | Description |
| --- | --- |
| `dgx_set_pixel(scr, x, y, color)` | Set one pixel. |
| `dgx_get_pixel(scr, x, y)` | Read one pixel: virtual screens, panels drawn through a virtual back screen and a DSI display only; see [Known gaps](#known-gaps). |
| `dgx_screen_is_readable(scr)` | `true` when the screen gives back the pixels drawn on it, `false` for a display that keeps them in the panel behind a bus. |
| `dgx_draw_line(scr, x1, y1, x2, y2, color)` | Single-pixel line by Bresenham's algorithm; the same pixels whichever end it is given from. |
| `dgx_draw_thick_line(scr, x1, y1, x2, y2, width, color)` | Thick line: the rectangle of `width` around the way, its ends cut square; as wide at every angle, and of width 1 the line of `dgx_draw_line()`. |
| `dgx_draw_thick_segment(scr, x1, y1, x2, y2, width, color)` | Straight segment by the pen of the curves, its ends in `float`. `DGX_PEN_SOFT \| width` gives it a soft edge, `DGX_PEN_START_DISC` and `DGX_PEN_END_DISC` round ends; without them an end is cut straight and sharp, and the next segment goes on from it without a seam. |
| `dgx_draw_thick_segment_part(scr, x1, y1, x2, y2, width, color, part)` | Draw the same segment on as far as the pen has got along it, `part->t` 0 .. 1, in a `dgx_segment_part_t` filled with zeros before the first call; only what is new is drawn. A disc is drawn when a call first asks for it: `DGX_PEN_START_DISC` at the start, `DGX_PEN_END_DISC` where the pen is. Returns `true` when the pen has reached the end. |
| `dgx_draw_polyline(scr, points, count, width, color)` | A line through `count` points, an array of `dgx_point_2d_t`, by the same pen: a graph, an outline. Every joint is round, whatever the turn, and with a soft pen no darker than the line. The two ends are cut straight unless `DGX_PEN_START_DISC` and `DGX_PEN_END_DISC` round them. A hard pen of 1 draws the lines of `dgx_draw_line()`. A closed outline is a list whose last point repeats the first. |
| `dgx_draw_bezier3(scr, points, pieces, width, color)` | Thick quadratic Bezier curve by three `dgx_point_2d_t` points, drawn by `pieces` straight pieces; 0 finds their number from the points, within half a pixel of the curve. `DGX_PEN_SOFT \| width` gives it a soft edge. |
| `dgx_draw_bezier4(scr, points, pieces, width, color)` | Thick cubic Bezier curve by four points. |
| `dgx_bezier3_begin(b, scr, points, pieces, width, color)`, `dgx_bezier4_begin(...)` | Prepare the same curves in a `dgx_bezier_t` for drawing part by part, to animate writing. |
| `dgx_bezier_draw_to(b, t)` | Draw a prepared curve on until it is `t` complete, 0 .. 1 by the way of the pen, and flush what was added; returns `true` when the curve is finished. |
| `dgx_bezier_length(b)` | Length of a prepared curve in pixels, to share time between curves. |
| `dgx_draw_line_mask(scr, x1, y1, x2, y2, color, bg, mask, mask_bits)` | Dashed/dotted line; returns the rotated mask to continue the pattern. |
| `dgx_fill_rectangle(scr, x, y, w, h, color)` | Filled rectangle; a negative `w` or `h` takes it to the left of `x` or up from `y`, on every screen. |
| `dgx_draw_rectangle(scr, x, y, w, h, color)` | Outline of the rectangle `dgx_fill_rectangle()` fills, a pixel wide. |
| `dgx_draw_round_rectangle(scr, x, y, w, h, r, color)` | Outline of a rectangle with round corners: each a quarter of `dgx_draw_circle()` of radius `r`, so a square of 2r + 1 is that circle and `r` 0 the plain outline; a radius too large is cut to (the shorter side - 1) / 2. |
| `dgx_fill_round_rectangle(scr, x, y, w, h, r, color)` | The same rectangle filled, its corners quarters of `dgx_fill_circle()`. |
| `dgx_draw_circle(scr, x, y, r, color)` | Circle outline by the midpoint algorithm. |
| `dgx_fill_circle(scr, x, y, r, color)` | Filled circle, the same outline filled by rows. `DGX_PEN_SOFT \| r` gives it the soft edge of a pen, see below the table. |
| `dgx_draw_ellipse(scr, x, y, rx, ry, color)` | Ellipse outline, a pixel wide, by the rule of the midpoint algorithm: with equal radii it is `dgx_draw_circle()` pixel for pixel. |
| `dgx_fill_ellipse(scr, x, y, rx, ry, color)` | The same ellipse filled: the whole turn of `dgx_fill_sector()`, pixel for pixel. Its edge is hard; a soft circle is `dgx_fill_circle()`. |
| `dgx_draw_arc(scr, x, y, rx, ry, from, to, width, color)` | Arc of an ellipse, of a circle with equal radii, between two angles in degrees, counter-clockwise with 90 up, by a pen of `width`; `DGX_PEN_SOFT \| width` gives it a soft edge. A hard pen of 1 draws the pixels of the outline between the rays. |
| `dgx_fill_sector(scr, x, y, rx, ry, from, to, color)` | Filled sector of an ellipse between two angles, counted as those of the arc; a whole turn is the ellipse filled. |
| `dgx_scroll(scr, x, y, w, h, dx, dy, color)` | Move what a rectangle shows by `dx`, `dy` within it, any way, and fill what it has left with `color`. In memory where a screen is read, by the scroll of the panel where an ILI9341 or an ST77916 can. Returns `ESP_OK`, or `ESP_ERR_NOT_SUPPORTED` when neither is possible. |
| `dgx_scroll_no_fill(scr, x, y, w, h, dx, dy)` | The same move without the fill: what the picture has left is for the caller to draw. On a panel that scrolls itself the move is its commands alone. |
| `dgx_draw_triangle(scr, x0, y0, x1, y1, x2, y2, color)` | Outline of a triangle: its three lines, a pixel wide, in one update. It is the border of `dgx_fill_triangle()` with the same corners, pixel for pixel. |
| `dgx_fill_triangle(scr, x0, y0, x1, y1, x2, y2, color)` | Filled triangle: every row from the leftmost to the rightmost pixel the lines of its sides have there, so two triangles with a side in common leave no gap. |
| `dgx_fill_polygon4(scr, x0..y3, color)` | Filled simple quadrilateral (convex or concave). |
| `dgx_draw_texture_quad(scr, quad, texture, tx, ty, tw, th)` | Stretch a region of a virtual screen onto a convex quadrilateral (affine, nearest texel). Returns `ESP_OK`, or why nothing was drawn: a texture of another depth or a region outside it, a quad that is not convex, a screen without windows, no memory for a row. |
| `dgx_draw_texture_rect(scr, x, y, w, h, texture, tx, ty, tw, th)` | Scale a region of a virtual screen into a rectangle; returns as the quad does. |
| `dgx_draw_texture_quad_with(scr, &quad)` | Put a region of a virtual screen on a convex quadrilateral whose corners lie between pixels, as `dgx_texture_quad_t` describes it: a texture of 16 bits, or of 8 bits through a table of colors with an opacity for each index, and an opacity for each texel from `alpha_map`; the nearest texel or four mixed; hard or soft edges. For a screen of 16 or 8 bits; see below the table. |
| `dgx_fill_ring_with(scr, &ring)` | A ring between two radii, the part of it between two angles with ends cut along the rays or round, a sector, a disc, as `dgx_ring_t` describes it; its place and radii in sixteenths of a pixel. See [Shapes between pixels](#shapes-between-pixels) for this and the calls below. |
| `dgx_draw_wedge_with(scr, &wedge)` | A straight line whose width goes from that at one end to that at the other, its ends cut straight or round: the needle of a dial, a segment of one width, a dot. |
| `dgx_fill_ellipse_with(scr, &ellipse)` | A filled ellipse or circle whose centre and radii lie between pixels. |
| `dgx_fill_round_rectangle_with(scr, &rect)` | A filled rectangle with round corners, or square ones, whose edges lie between pixels. |
| `dgx_fill_polygon_with(scr, &polygon)` | A filled polygon of any number of corners, convex or not, its sides crossing or not. |
| `dgx_draw_polyline_with(scr, &polyline)` | A line of a width through points, with round joints and ends: straight from point to point, a smooth curve through them, or a curve for the values of a chart that shows no peak they do not have. |

Lines, circles, ellipses and sectors are one code for every screen, made of
the pixels and the rectangles a screen draws itself: a figure has the same
pixels on a display, on a virtual screen and on a monochrome one.

An angle of an arc or a sector is counted in degrees from the ray that goes
from the center to the right, against the clock as the screen is seen, so 90
is up; it is the angle of a ray on the screen whatever the radii are. The
figure is what lies between the rays of `from` and `to`, a pixel on a ray
counted in. Angles are not brought into a turn: from 350 to 370 is twenty
degrees across the ray that goes right, and 360 degrees or more between the
two is the whole ellipse. The outline, the arc by a hard pen of 1 and the
sector are the same pixels: the arc is the outline between the rays, the
sector is the outline and what is within it. An arc by any other pen is the
pen of the curves led along it, with round ends:

```c
/* the sign of Wi-Fi: a dot and three arcs of a quarter of a turn over it */
dgx_fill_circle(band, cx, cy, dot, ink);
for (int i = 1; i <= 3; ++i) {
    dgx_draw_arc(band, cx, cy, i * step, i * step, 45, 135, DGX_PEN_SOFT | pen, ink);
}
```

`dgx_scroll()` reads the picture from the screen where pixels are memory: on
a virtual screen, on a display drawn through a virtual back screen and on a
DSI display. A virtual screen of whole bytes a pixel is moved in its memory a
row at a time, and a DSI display in its frame buffer by its bus, a large
rectangle by the 2D DMA of the chip; any other such screen is moved pixel by
pixel.
[examples/figures_scroll_demo](../examples/figures_scroll_demo) shows the
figures and every kind of scroll on a CYD and on a 7-inch DSI display.

A display that keeps its pixels in the panel behind a bus is not read. There
the panel moves the picture itself when it can, and no pixel of the picture
is sent. An ILI9341 scrolls along the long side of its panel, an ST77916 along
the rows of its memory: up and down on a screen upright, left and right on one
with its axes swapped. The rectangle has to take
the screen from edge to edge across that side, what is before it and after
it along the side stays, as the head and the foot of a terminal do:

```c
/* an ILI9341 upright, 240x320: a head of 24 rows stays, the lines under it go up by the panel */
dgx_scroll(lcd, 0, 24, lcd->width, lcd->height - 24, 0, -line_height, paper);
/* ... draw the new line at the bottom, where it is seen ... */
```

The panel shows its rows from another row of its memory on, so a row is not
where it is shown; every window is led to where its rows lie, and a picture
is drawn where it is seen whatever has been scrolled. A window that crosses
the place where the rows turn round goes in pieces: two when the screen is
upright, two for every row of it when the screen lies. The panel has one
such area at a time: once a rectangle has been moved, another one can be moved
only after the first is filled whole, by a move as large as itself, which
gives the area back. Before the move the strip that leaves
is filled with the color, and that fill is what the move costs besides the
commands of the panel. `dgx_scroll_no_fill()` skips the fill for a caller that draws the strip that
comes in anyway; the strip then arrives holding what has just left at the
other edge. Any other move, across the long side
or aslant, returns `ESP_ERR_NOT_SUPPORTED` and draws nothing; a text that
scrolls so is drawn on a virtual screen, which is moved and sent to the
display, in any orientation:

```c
/* a line of text more: the picture goes up by the height of a line */
dgx_scroll(page, 0, 0, page->width, page->height, 0, -line_height, paper);
/* ... draw the new line at the bottom of `page` ... */
dgx_vscreen_to_screen(lcd, 0, 0, page, 0);
```

How a Bezier curve is split into straight pieces and how a curve is drawn on
by `t` is described in
[docs/handwriting-en.md](handwriting-en.md#bezier-curves). What figures
a pen puts on a screen for a piece, what it counts with and what that costs
on an ESP32 is in [docs/pen-en.md](pen-en.md)
([Russian](pen-ru.md)).

The pen of a curve is its `width` and `color`, and its edge is hard: a pixel
is the line or is not. A straight segment by the same pen is
`dgx_draw_thick_segment()`, with a round end or a straight one at either
end. `DGX_PEN_SOFT` added to the width asks for a soft
edge, `DGX_PEN_SOFT | 2`: a pixel on the edge of the line gets the share of
`color` the pen covers of it, a pixel keeps the larger of what it has and
what it is given, and a soft pen with color 0 takes the ink off every pixel
it touches. That takes a pixel that is an amount of ink, a byte of a virtual
screen of 8 bits a pixel; the table such a screen is sent to the display
through, `dgx_vscreen8_to_screen16()`, runs then from the color of the paper
at 0 to the color of the ink: `dgx_lut_gradient(lut, 0, 256, paper, ink)`, the
two colors as `0xRRGGBB`, see
[Tables for 8-bit screens](#tables-for-8-bit-screens). A display that mixes
two colors itself, a DSI display of an ESP32-P4 with two frame buffers, takes
such a table as its first and its last color and mixes the rest, within ±1
of the table in red, green or blue, which the eye rarely sees;
`DGX_VSCREEN_EXACT` for the last argument of the call asks for the
colors of the table to the last bit. On any other screen a pen asked to be
soft draws as a hard one; see
[A soft edge](handwriting-en.md#a-soft-edge).

A filled circle takes the same bit in its radius:
`dgx_fill_circle(scr, x, y, DGX_PEN_SOFT | r, ink)` has the edge of the dot of
a soft pen 2r + 1 wide. It covers what is under it, as the hard circle does:
the inside gets the ink, lighter or darker than the paper, and the edge is
mixed with what was there; color 0 draws a circle of paper with a soft edge.
`DGX_PEN_SOFT | DGX_PEN_MAX | r` draws by the rule of the pen instead, a pixel
keeping the larger ink, and is then the dot of the pen byte for byte. That
rule is for ink on clean paper: on a paper with ink of its own it loses the
part of the edge lighter than the paper, and the edge looks hard.

`quad` is four `dgx_point_2d_t` vertices in the order of the region's corners:
top-left, top-right, bottom-right, bottom-left. The texture needs the same
color depth as the target screen; see
[A picture at any size and angle](cookbook-pictures-en.md#a-picture-at-any-size-and-angle), and
`examples/texture_demo` for `dgx_draw_texture_quad()`.

`dgx_draw_texture_quad_with()` is the quad for motion slower than a pixel a
frame. Its corners are in sixteenths of a pixel, `DGX_SUBPIXEL`, from the
top-left corner of pixel (0, 0): the centre of pixel x is
`x * DGX_SUBPIXEL + 8`. A parallelogram is mapped affine, and so are corners
rounded each from those of a parallelogram, off it by up to two sixteenths;
any other convex quad is mapped in perspective, a plane seen at an angle. A
quad that is not convex, its sides crossing or bending inward, is refused
with `ESP_ERR_INVALID_ARG`. One with a corner given twice, or three corners
on a line, a triangle, has no such map and draws nothing, as a quad of no
area does; `dgx_draw_texture_quad()` draws a triangle. A pixel is sampled at
its centre. The flags of the quad:

- `DGX_TEXTURE_BILINEAR`: a pixel mixes the four texels around its point by
  distance, instead of taking the one it falls in.
- `DGX_TEXTURE_SOFT`: a pixel the edge crosses takes the texture by the share
  of its area the quad covers, counted exactly, at the corners and sharp tips
  too, as for the shapes below.
- `DGX_TEXTURE_KEY`: a texel of a 16-bit texture of the color `key` is not
  drawn.
- `DGX_TEXTURE_PAPER`: soft edges and translucent texels are mixed with
  `paper` instead of with what the screen has.
- `DGX_TEXTURE_DITHER`: an 8-bit texture is dithered, with its colors in
  `rgb`: see [Dithering](#dithering).

An 8-bit texture is indices: `lut` gives each its RGB565 color and `alpha` its
opacity, 0 to 255, or `NULL` for all opaque. `alpha_map`, a virtual screen of
8 bits at least as large as the texture, gives an opacity to each texel
itself, of a texture of either depth; with `alpha` the two are multiplied.
Soft edges and translucent
texels are mixed in 32 steps with what the screen has where it can be read,
as soft text is: a virtual screen, a display drawn through a virtual back
screen such as the CO5300 or the AXS15231B, a DSI or an RGB display. On a display behind a bus
they are mixed with `paper`; without `DGX_TEXTURE_PAPER` a pixel there is
drawn whole from half on, and not at all below. A virtual screen of 16 bits
is written in its memory. The quad moved by whole pixels has the same
pixels, moved: a picture drawn into strips of rows, or under a clip, has no
seams.

In the memory of a 16-bit virtual screen, a pixel of a picture of 148x124 with
soft edges takes this long, the edges counted in; the 8-bit texture has
opacities. Both chips run at 240 MHz, with the screen and the texture in
internal memory:

| Quad | ESP32-D0WDQ6, 16 / 8 bits | Waveshare ESP32-S3-Zero, 16 / 8 bits |
| --- | --- | --- |
| upright, at whole pixels, not scaled | 0.01 / 0.10 µs | 0.01 / 0.08 µs |
| a flap, its edges level above and below, bilinear | 0.39 / 0.48 µs | 0.35 / 0.43 µs |
| the same, the nearest texel | 0.19 / 0.26 µs | 0.17 / 0.23 µs |
| turned, bilinear | 0.70 / 0.86 µs | 0.63 / 0.78 µs |
| the same, the nearest texel | 0.28 / 0.35 µs | 0.25 / 0.31 µs |
| any other, in perspective, bilinear | 0.79 / 0.95 µs | 0.71 / 0.87 µs |
| the same, the nearest texel | 0.44 / 0.51 µs | 0.40 / 0.45 µs |

A quad that is the region itself, upright, at whole pixels and as large as it
is, has its texels copied, whatever its flags, so a program need not call a
transfer for that case. A flap that turns over, a card or a page seen in
perspective with level edges above and below, is the cheapest of the bilinear
ones: the texels of a row lie in the same two rows of the texture.

On a screen of 8 bits a pixel is a value, and the program knows what it
means, an index into a table of colors or an amount of ink:

- As it is, an 8-bit texture is copied, value by value, through `remap` where
  the table of the texture is not that of the screen. The edges are hard and
  the texel is the nearest one, whatever the flags; an opacity draws a texel
  from 128 on, and `DGX_TEXTURE_KEY` leaves the value `key` out. No `lut` is
  needed: turned and scaled sprites on an 8-bit screen.
- With `DGX_TEXTURE_INK` both are amounts of ink, 0 to 255, and soft edges,
  opacities and bilinear samples mix them.
- With `inverse` both are indices, and what is mixed is mixed in the colors of
  `lut` and `screen_lut` and goes back to an index by the table of
  `dgx_lut_inverse()`. The palette should have the colors between its colors,
  or an edge jumps from one to another. A 16-bit texture goes on an 8-bit
  screen this way only.

### Shapes between pixels

`dgx_fill_ring_with()`, `dgx_draw_wedge_with()`, `dgx_fill_ellipse_with()`,
`dgx_fill_round_rectangle_with()`, `dgx_fill_polygon_with()` and
`dgx_draw_polyline_with()` each take a struct: the place and the size of the
shape in sixteenths of a pixel, `DGX_SUBPIXEL`, and its paint,
`dgx_paint_t`. The place counts from the top-left corner of pixel (0, 0), so
the centre of pixel x is `x * DGX_SUBPIXEL + 8`; the disc of
`dgx_fill_circle(x, y, r)` is the one of the centre `16 x + 8` and the radius
`16 r + 8`, the rectangle of `dgx_fill_rectangle(x, y, w, h)` the one of the
corner `16 x` and the size `16 w`. Zero is the default of every member of the
structs but the place and the size: a shape of one opaque color with hard
edges.

The paint, `dgx_paint_t`, is a color or a gradient and its flags:

- `DGX_PAINT_SOFT`: a pixel takes the paint by the share of it the shape
  covers. Without it a pixel is the shape's when the shape covers half of it
  or more.
- `DGX_PAINT_OPACITY`: the paint is translucent by `opacity`, 0 to 255.
- `DGX_PAINT_LINEAR`: a gradient from `color` at `(gx[0], gy[0])` to `color2`
  at `(gx[1], gy[1])` and past it, by where the centre of a pixel lies along
  that line, in 256 steps. `DGX_PAINT_RADIAL`: from `color` at the centre
  `(gx[0], gy[0])` to `color2` on the circle through `(gx[1], gy[1])`. The
  points are on the screen, so a shape moves over its gradient.
- `DGX_PAINT_DITHER`: a gradient on a screen of 16 bits is dithered, so a
  slow one shows no bands: see [Dithering](#dithering). With paint of one
  color and on a screen of another depth the flag changes nothing.
- `DGX_PAINT_PAPER`: soft edges and translucent paint are mixed with `paper`
  instead of with what the screen has.

A share of a pixel is exact, counted in whole numbers from the outline of
the shape, its curves cut into chords within 1/64 of a pixel of them. Soft
edges and translucent paint are mixed in 32 steps with what the screen has
where it can be read, as the texture quad mixes them; on a display behind a
bus with `paper`, or else a pixel is drawn whole from half on and not at all
below. The shapes draw on a screen of any depth: a virtual screen of 16 or 8
bits is written in its memory, a 16-bit display behind a bus by runs of a
row, any other screen by runs of one color; on a screen of 8 bits a pixel is
an amount of ink, mixed as a number. A shape moved by whole pixels has the
same pixels, moved, so a picture drawn into strips of rows, or under a clip,
has no seams.

A polygon is filled where its sides go round a point more times one way
than the other, so a star of five points drawn in one stroke has its middle
filled; a pixel the polygon goes round twice is counted once, exactly. A
line of `dgx_draw_polyline_with()` is one shape: its joints are round and
painted once, so a translucent line is as translucent at its joints as
along its pieces; where a line lies over itself a pixel on its edge may come
out a little darker. Its `way`:

- `DGX_POLYLINE_STRAIGHT`: straight from point to point;
- `DGX_POLYLINE_SMOOTH`: a smooth curve through every point, a centripetal
  Catmull-Rom spline, with no loops or cusps where points lie close;
- `DGX_POLYLINE_MONOTONE`: a smooth curve through points whose x grows, the
  values of a chart: between two points it goes neither above nor below both,
  so it shows no peak the values do not have, and a flat stretch stays flat.

On the Waveshare ESP32-S3-Touch-AMOLED-1.32 at 240 MHz, drawn into the memory
of the screen, which lies in PSRAM:

| Shape | Time |
| --- | --- |
| `dgx_fill_circle()` of r 100, for comparison | 1.97 ms |
| a circle of r 100, hard / soft | 3.9 / 4.1 ms |
| the same with a radial gradient / translucent | 14.4 / 6.0 ms |
| a ring of 270°, radii 81 and 95, round ends, soft / with a gradient | 3.5 / 4.7 ms |
| a star of r 100 in one stroke, soft | 3.1 ms |
| a rectangle of 300 x 120 with corners of 20, soft / translucent with a gradient | 3.2 / 11.1 ms |
| a needle of 74 pixels, 9 to 1.6 wide, round, soft | 0.7 ms |
| a line of 60 points, 3 wide, soft, straight / smooth | 5.7 / 8.2 ms |

Writing a filled shape is bound by the PSRAM there: the comparison circle
spends its time on it. A soft edge reads the pixel under it, and a gradient
finds a color for every pixel, unless it goes straight down, where a row is one
color, or straight across, where in memory a row is copied from the one above.
On an ESP32 at 240 MHz a rectangle of 148 x 62 with corners of 10, soft, in the
internal memory of a 16-bit virtual screen, takes 0.68 ms in one color, 0.76 ms
with a gradient straight down, 0.84 ms with one straight across, 2.2 ms with a
slanting one and 3.9 ms with a radial one.
[examples/soft_shapes_demo](../examples/soft_shapes_demo) draws the shapes on
that board, each with hard edges beside soft ones, and logs the time of a
frame.

### Text and fonts

Declared in [include/dgx_font.h](../include/dgx_font.h):

| Function | Description |
| --- | --- |
| `dgx_font_draw(ctx, x, y, str)` | Draw a UTF-8 text by a context, `dgx_font_context_t`: `scr`, `font`, `color`, `bg`, `flags`, `orientation`, `scale`, `dot_func` with `user_data` for a dot font, and `field` with `align` for a text set in a field. Returns how far the text goes along its line, scale counted; with a field, its width. See [Text with soft edges](cookbook-text-en.md#text-with-soft-edges). |
| `dgx_font_draw_char(ctx, x, y, code_point)` | One character by a context; with `DGX_FONT_FILL` it fills the cell of the one character, with a field it is a text of one character in it. |
| `dgx_font_bounds(ctx, str, top, height)` | Measure a text as `dgx_font_draw()` draws it, scale counted: returns its length along the line, fills the top from the base line and the height. The text itself, a field not counted: it tells whether the text fits in its field. |
| `DGX_FONT_BG`, `DGX_FONT_FILL`, `DGX_FONT_MONO`, `DGX_FONT_HARD` | The flags of a context: mix soft edges with `bg`; fill the cell with `bg` too; draw a soft font cut to one bit; draw every pixel a letter touches in full. |
| `dgx_font_glyph(font, code_point, &advance)` | Look up a single glyph and its advance. |
| `dgx_font_glyph_data(font, glyph)` | The data of a glyph: the rows of its picture, its dots, or the pen path of a handwritten symbol. A glyph gives its data as an offset from `font->data`, and a range of `glyph_ranges` the number of its first glyph in `font->glyphs`, so that the tables hold no pointer. |
| `dgx_font_file_memory(bytes, length, &memory)`, `dgx_font_file_load(bytes, length, memory, size, &font)` | From [include/dgx_font_file.h](../include/dgx_font_file.h): a font of the bytes of a `.dgxf` file, which `font2c -bin` and `dgx_fonts_files()` make; the first tells the memory the second needs. See [Fonts as files of bytes](fonts-en.md#fonts-as-files-of-bytes). |
| `dgx_utf8_next(str, idx)` | Decode the next UTF-8 code point and move the byte index `idx` past it: `for (size_t i = 0; str[i];) cp = dgx_utf8_next(str, &i);` walks a string. A byte that begins no valid sequence gives U+FFFD. |
| `dgx_utf8_length(str)` | The number of code points in a UTF-8 string; 0 for `NULL`. |
| `dgx_bw_bitmap_foreach_set(bmap, func, user_data)` | From [include/dgx_bitmap.h](../include/dgx_bitmap.h): iterate set pixels of a 1-bpp bitmap; zero bytes skip 8 pixels at once (LINES format). |
| `dgx_bw_bitmap_make_of(bytes, width, height, is_stream)` | A `dgx_bw_bitmap_t` over bytes of one bit a pixel, the high bit first: rows each starting at a byte, or with `is_stream` the pixels one after another with no gap at the end of a row, as the bitmaps of Arduino have them. |
| `dgx_bw_bitmap_get_pixel(bmap, x, y)`, `dgx_bw_bitmap_set_pixel(bmap, x, y, on)` | One pixel of a bitmap; `x` and `y` lie within it, they are not checked. |
| `dgx_bw_bitmap_blit_or(dst, x, y, src)` | The set pixels of `src` set in `dst` at `x`, `y`, cut by the sides of `dst`; the others leave it as it is. Both of rows, not `is_stream`: with one of them so it does nothing. |
| `dgx_font_dot_new(x, y)` | A `dgx_font_dot_t`, one dot of a glyph of a dot font. |
| `&dgx_font_<need>` | A font made at build time for a need declared in CMake, from the generated `dgx_fonts.h`, together with `DGX_FONT_<NEED>_MADE`, `_PX`, `_MM`, `DGX_FONT_NEEDS(X)` and `DGX_FONTS_BOARD_*`; see [Fonts made at build time](cookbook-text-en.md#fonts-made-at-build-time). A need with `ROMFS` has no such name: its font is in [a pack](#a-pack-of-files). |

`orientation` is a `dgx_output_orientation_t`: `DgxOutputNormal`,
`DgxOutputMirrorX`, `DgxOutputMirrorY`, `DgxOutputRotate180`,
`DgxOutputTranspose`, `DgxOutputRotate90CCW`, `DgxOutputRotate90CW` or
`DgxOutputTransverse`. `scale` is an integer multiplier (`1` = native size).
Each bundled font header under `include/fonts/` declares the font as a
constant, e.g. `LiberationSansRegular12`, and a program gives its address,
`&LiberationSansRegular12`.

A font tells its kind in `f_type`: bitmaps of one bit a pixel
(`DGX_FONT_BITMAP_LINES`, `DGX_FONT_BITMAP_STREAM`), bitmaps of the coverage
of each pixel in 2 or 4 bits (`DGX_FONT_BITMAP_DEPTH2`,
`DGX_FONT_BITMAP_DEPTH4`, made by `font2c -b`), dots (`DGX_FONT_DOTS`) or pen
paths (`DGX_FONT_HW`). The functions above draw every kind but the last; a
handwritten font shares only the glyph lookup with them and is drawn by the
functions of the next section. Fonts made by the current `font2c` also tell the number of
their ranges, so a glyph is found by halving instead of trying the ranges in
order.

#### The paper of a text: no flag, `DGX_FONT_BG` or `DGX_FONT_FILL`

A soft font mixes the edges of its letters with something, and a text drawn
again over itself has to take the old one away. The flags of the context say
with what, and how much of the screen the text writes.

Table 1. What each way writes and leaves, and what it is for.

| Flags | What is written | What stays as it was | For |
| --- | --- | --- | --- |
| none | the letters; on a screen that is read, a virtual screen of 4 to 24 bits or a DSI display, their edges mixed with what lies under them; on any other, the font cut to one bit | everything around and between the letters | text over a picture on a screen that is read |
| `DGX_FONT_BG` | the letters, their edges mixed with `bg`, whatever lies under them | everything around and between the letters | text on a paper of a known color where what lies near the letters must stay: a label over a line or a frame that crosses its cell, two lines set closer than the height of the font, a background with a pattern near the color of `bg`; on a screen that is read, the same look as on a display that is not |
| `DGX_FONT_FILL` | the whole cell of the text: `bg` where no letter is, the letters over it | nothing in the cell | text drawn again over itself, a clock, a counter, a value: the old text goes in the same call, with no erase of its own |
| a field: `field` and `align` | the whole field: `bg` where no letter is, the text set in it at its start, middle or end | nothing in the field, nothing outside it | a line of a table, a clock, a counter whose text changes its length: one call a line, and nothing of what was drawn before to remember |

The cell of `DGX_FONT_FILL` is as high as the font, from `y_offset_lowest` to
`y_bottom_max`, whatever the letters, and runs from `x` to the end of the
advances of the text, wider where a letter sticks out on either side.
Everything else in it is painted over. A text shorter than the one before
leaves the end of that one outside its cell: draw it as long every time,
with spaces after it, which have their advances. `dgx_font_draw_char()` fills
the cell of its one character.

On a display of 16 bits a pixel behind a bus, an ILI9341 or an ST7789 for
one, `DGX_FONT_FILL` sends the cell in one pass, every pixel of it once, so
the old text does not vanish before the new one comes, and it is faster than
`DGX_FONT_BG` there, which sends a window for every run of the letters. On
one of 18 or 24 bits the cell is filled first and the letters drawn after:
there a text that must not blink goes through a virtual screen. On a virtual
screen and a DSI display nothing blinks either way. The times are in
[What it costs in time](fonts-en.md#what-it-costs-in-time).

A font of one bit has no edges: `DGX_FONT_BG` changes nothing for it, and
`DGX_FONT_FILL` fills its cell as for a soft one. `DGX_FONT_MONO` and
`DGX_FONT_HARD` go with either flag: the letters are cut, the paper is as the
flag says.

A field is a cell of a width the program gives, `field` pixels along the
line from `x`, as high as the cell of `DGX_FONT_FILL`; it implies that flag.
The text is set in it by `align`: `DGX_FONT_ALIGN_LEFT` at its start,
`DGX_FONT_ALIGN_CENTER` in its middle, `DGX_FONT_ALIGN_RIGHT` at its end, by
the advances of the letters, at a whole pixel of the font from the start of
the field. The whole field takes `bg` where no letter is, so a shorter text
leaves nothing of a longer one drawn there before, and nothing goes out of
the field: a text longer than it is cut at its ends, by the clip of the
screen cut to the field for the time of the call. On a display of 16 bits a
pixel behind a bus the field goes in one pass, every pixel once, as the cell
of `DGX_FONT_FILL` does; the price is the whole width of the field over the
bus every time, also when one digit has changed. `dgx_font_draw()` returns
the width of the field, where the next field of the line starts.

```c
const dgx_font_context_t value = {.scr = lcd, .font = font, .color = white, .bg = black,
                                  .field = 80, .align = DGX_FONT_ALIGN_RIGHT};
dgx_font_draw(&value, 150, 40, "1234");
dgx_font_draw(&value, 150, 40, "7"); // the 1234 is gone, the 7 stands where the 4 stood
```

A field paints all of its width, so text over a picture or a gradient, or
text with a shadow drawn by a second call, is set at the end of its place
without one: `dgx_font_bounds()` gives its width, the scale counted, and the
text that must end at `right` is drawn at `right - width`, see
[Text set right or centered](cookbook-en.md#text-set-right-or-centered).

### Handwritten fonts

A handwritten font keeps every symbol as the path of a pen: Bezier curves in
the order a hand writes them. It is a `dgx_font_t` of type `DGX_FONT_HW`, its
symbols are found like any glyphs, but it is drawn by its own functions
declared in [include/dgx_hw_font.h](../include/dgx_hw_font.h): the size and the
thickness of the pen are chosen at drawing, and letters are joined.

| Function | Description |
| --- | --- |
| `dgx_hw_context_t` | How a text is drawn, filled by the names of its members: `scr`, `font`, `scale_x` pixels per cell of the font's grid across (a line is `symbol_size_y` cells high), `scale_y` down (0: as `scale_x`), `width` the thickness of the pen, `color`, `joined` for joined writing, `pace` for writing. A member left out is zero, its default: a scale of 1, a pen of 1. One context serves every call below. |
| `dgx_hw_draw(ctx, x, y, text)` | Write a UTF-8 text at once. `x, y` is the start of the line on its base line; `\n` starts the next line. |
| `dgx_hw_bounds(ctx, text, &left, &top, &width, &height)` | The pixels `dgx_hw_draw()` paints, counted from its `x, y`, the pen included: to choose a size and a place. `false` when nothing would be painted. The box holds every pixel; a side is exact as a rule, often a pixel larger. |
| `dgx_hw_writing_begin_with(writing, ctx, x, y, text)` | Prepare a text for writing by the pace of a pen, `ctx.pace`; draws nothing. The context is copied. |
| `dgx_hw_writing_draw_to(writing, effort)` | Write on until the pen has gone through `effort`, adding only what is new; returns `true` when the text is finished. |
| `dgx_hw_text_effort(font, text, joined, pace)` | The whole effort of a text; `t * effort` leads the writing by a progress `t` of 0 .. 1. |
| `dgx_hw_pace(font, k)` | How effort is counted: an element takes `length + k * pieces`, a dot and a move of the pen in the air as much as the hyphen of the font. A pace of zeros counts the length alone. |
| `dgx_hw_morph_create(font, from, to, joined)` / `dgx_hw_morph_destroy(&morph)` | Plan the morph of a line into a line as a whole: the whole way of the pen into the whole way of the pen. |
| `dgx_hw_morph_text_create(font, from, to, joined)` / `dgx_hw_morph_text_destroy(&text)` | Plan it letter by letter: `text->letters[i]` is a morph for every position, each led by its own `t`. |
| `dgx_hw_morph_draw_with(ctx, x, y, morph, t)` | Draw the frame at `t` of 0 .. 1 on a cleared place. `dgx_ease_progress()` and `dgx_ease()` give the `t` by the clock, see [Dot morphing framework](#dot-morphing-framework). |
| `dgx_hw_morph_bounds(ctx, morph, &left, &top, &width, &height)` | The pixels no frame leaves, counted as those of `dgx_hw_bounds()`. |
| `dgx_hw_morph_shift(morph, from_x, from_y, to_x, to_y)` / `dgx_hw_morph_text_shift(...)` | Move the two texts, each by its own shift in cells: to centre both, say. |
| `dgx_hw_text_box(font, text, left, top, right, bottom)`, `dgx_hw_morph_box(morph, left, top, right, bottom)` | The same boxes in cells of the grid, before any size is chosen: for laying out in cells. |
| `dgx_hw_writer_begin(writer, font, text, joined)` / `dgx_hw_writer_next(writer, stroke)` | The strokes of a text one by one in the order of writing, in cells: for a drawing of your own. |
| `dgx_hw_element_effort(element, &pace)`, `dgx_hw_stroke_effort(stroke, &pace)` | The effort of writing an element or a stroke, in cells: its way and more for a curve that bends more. A writing gives each element the time of its share of the whole effort. |
| `dgx_hw_morph_text_duration_us(text, duration_us, stagger_us)` | How long a morph of a text letter by letter lasts when letter `i` starts at `i * stagger_us` and each takes `duration_us`: until the last letter that changes has ended; 0 when none changes. |
| `dgx_hw_line_begin(line, font)` / `dgx_hw_line_place(line, code_point, shift)` | Where each next symbol of a line stands. |
| `dgx_hw_glyph_symbol(font, glyph)`, `dgx_hw_glyph_elements(font, glyph)` | The symbol of a glyph, its segments and measures, `font->hw->symbols` of the same number as the glyph; and its pen path, `glyph->count` elements. |

```c
dgx_hw_context_t pen = {.scr = scr, .font = &font0ss, .scale_x = 0.4f, .width = 3, .color = ink, .joined = true};
int left, top, width, height;
if (dgx_hw_bounds(&pen, text, &left, &top, &width, &height))                              // in the middle of the screen
    dgx_hw_draw(&pen, (scr->width - width) / 2 - left, (scr->height - height) / 2 - top, text);
```

A stroke of any kind is a cubic curve, so a text is a list of cubic curves in
the order of writing and a morph is a list of pairs of them; a frame is every
pair with its four points taken between the two curves. A frame is drawn anew
every time, so it wants a virtual screen.

`width` is the pen of all of these, and `DGX_PEN_SOFT | width` a pen with a
soft edge: `color` is then an amount of ink, and a text written again by the
same pen with color 0 is taken off, see
[Drawing primitives](#drawing-primitives).

[examples/hw_font_demo](../examples/hw_font_demo) fits three lines to the screen
and writes them by hand, [examples/hw_morph_demo](../examples/hw_morph_demo)
morphs words one into another both ways.

One such font is bundled: `font0ss` from `fonts/font0ss.h`. It has the Latin
alphabet with the German letters `ÄÖÜäöüß`, the Russian alphabet, digits and
punctuation, 155 symbols in all, and nothing else: no accented letters of
other languages, no Greek, no scripts written right to left. Drawing a
handwritten alphabet is slow work and I am not going to draw more of them;
if you need another one, draw it in the editor and send it over, co-authors
are welcome. A font comes from the
[hw-fonts](https://github.com/jef-sure/hw-fonts) editor through `font2c`, see
[font2c/README.md](../font2c/README.md).

Sizing, the thick Bezier curves underneath, writing at the pace of a pen and
both morphs are described in detail in
[docs/handwriting-en.md](handwriting-en.md)
([Russian](handwriting-ru.md)), with two recipes in the cookbook:
[Handwritten text](cookbook-handwriting-en.md#handwritten-text) and
[Morph handwritten text](cookbook-handwriting-en.md#morph-handwritten-text). The format of a font
and the rules of placing and joining letters are described with the editor,
[font-format-ru.md](https://github.com/jef-sure/hw-fonts/blob/main/font-format-ru.md)
(in Russian); how a font is converted and how it lies in the tables of DGX
is in [docs/hw-font-en.md](hw-font-en.md).

### Dot morphing framework

Enable with `CONFIG_DGX_ENABLE_MORPH`. Everything morphs one bit matrix into
another; declared in [include/dgx_matrix_morph.h](../include/dgx_matrix_morph.h),
[include/dgx_morph.h](../include/dgx_morph.h),
[include/dgx_morph_sources.h](../include/dgx_morph_sources.h) and
[include/dgx_morph_render.h](../include/dgx_morph_render.h):

| Part | API | Description |
| --- | --- | --- |
| Data | `dgx_bit_matrix_t`, `dgx_matrix_*()` | Packed 1-bit grid: `dgx_matrix_create(width, height)` and `dgx_matrix_destroy(&matrix)`; inline `get_point`/`set_point`; `clear`, `clone`, `copy`, `equals`. |
| Sources | `dgx_morph_glyph_matrix(font, cp)`, `dgx_matrix_from_bw_bitmap(bmap)` | Glyph of a dot or bitmap font as a matrix in the font-wide box; any 1-bpp bitmap as a matrix. |
| Morph | `dgx_morph_plan(from, to, sources, user_data, options)` | Plans flights in cell coordinates. `sources` decides where each new cell flies in from: `dgx_morph_from_life` (all live neighbors) `dgx_morph_from_cells` (the nearest free cell, searched vector by vector over the whole grid, so a line that moved flies as a whole), `dgx_morph_from_cells_within` (the same no further than a radius, an `int` that `user_data` points to), or your own callback, which is many times slower when it defers pass after pass. Sides above 32767 cells are rejected. `options`, NULL for the defaults, is a `dgx_morph_options_t`: with `DGX_MORPH_ORPHANS_MERGE` an old cell nobody took flies into the nearest cell of `to`, along its figure first, and goes out there instead of fading in place; `merge_radius` bounds the way, 0 is no limit. |
| Text | `dgx_morph_text_plan(font, from, to, length, sources, user_data, options)`, `dgx_morph_text_duration_us()` | One morph per letter between two UTF-8 strings, each planned with the same sources and options; the shorter string is padded with spaces. `changed` tells how many letters actually move. |
| Frame | `dgx_morph_draw(morph, t, x, y, cell, trail, dot, user_data)` | Stateless: emits the dots of progress `t` in pixels through a `dgx_morph_dot_func_t`. |
| Time | `dgx_ease_progress(start_us, now_us, duration_us)`, `dgx_ease(easing, t)` | The progress 0 .. 1 by the clock, and the same eased: `DGX_EASE_LINEAR`, `DGX_EASE_IN_OUT`, `DGX_EASE_IN_OUT_3`, `DGX_EASE_SMOOTHSTEP`. Inline, in [include/dgx_ease.h](../include/dgx_ease.h): available without `CONFIG_DGX_ENABLE_MORPH`, to the handwriting morphs as well. |
| Dot by dot | `dgx_morph_glyph_create(font, from_cp, to_cp)`, `dgx_morph_glyph_draw(morph, t, x, y, cell, dot, user_data)`, `dgx_morph_glyph_destroy(&morph)` | One glyph into another, dot i of one flying to dot i of the other, in dots of the font: drawn with the glyphs at `x`, `y`, a dot `cell` pixels, through the same `dgx_morph_dot_func_t`. A glyph out of nothing lights up, one into nothing goes out; dots that meet in one pixel are emitted once, so the glow does not make them fat. A bitmap font morphs too, its set pixels as its dots. |
| Renderers | `dgx_morph_glow_*` / `dgx_morph_sprite_*` | Additive glow with phosphor persistence, two bytes a pixel at any color depth, or an intensity-scaled dot sprite put over what is there. Both map brightness to colors through a replaceable 256-entry LUT, `uint32_t lut[256]` in the pixel format of the screen (16, 18 or 24 bits), filled entry by entry with `dgx_screen_rgb()` or `dgx_rgb_to_16()` and the like; it is not the `uint16_t` table of [Tables for 8-bit screens](#tables-for-8-bit-screens); the sprite also draws into an 8-bit screen, where it puts the brightness itself, or the value of its LUT for it. |
| Filter | `dgx_morph_glow_set_filter(glow, filter, user_data)`, `dgx_morph_glow_blur` | One more pass over a copy of every finished glow frame right before it is shown; it does not get into the phosphor. The ready blur smooths the steps of glyphs turned into dots; in one pass it works row by row and needs no copy. |

The calls one by one:

| Function | Description |
| --- | --- |
| `dgx_matrix_create(width, height)`, `dgx_matrix_destroy(&matrix)` | A matrix of cells all clear, and letting it go. |
| `dgx_matrix_get_point(matrix, x, y)`, `dgx_matrix_set_point(matrix, x, y, on)` | One cell, inline; outside the matrix get gives false and set does nothing and gives false. |
| `dgx_matrix_clear(matrix)`, `dgx_matrix_clone(src)`, `dgx_matrix_copy(dst, src)`, `dgx_matrix_equals(a, b)` | Every cell cleared; a new copy; the cells of one copied into another of the same size, `ESP_ERR_INVALID_ARG` for another size; true when both are of one size with the same cells, or both NULL. |
| `dgx_matrix_foreach_set(matrix, func, user_data)` | `func(user_data, x, y)` for every set cell, row by row. |
| `dgx_morph_destroy(&morph)`, `dgx_morph_text_destroy(&text)` | Letting a plan go. |
| `dgx_morph_was_set(ctx, x, y)`, `dgx_morph_is_used(ctx, x, y)`, `dgx_morph_ctx_width(ctx)`, `dgx_morph_ctx_height(ctx)` | For a sources function of your own: whether a cell is set in `from`, whether it already feeds a new cell, and the size of the grid. |
| `dgx_morph_scan_vector(pass, &dx, &dy)` | The vector `dgx_morph_from_cells` looks by on a pass: ring by ring, the axes first, then toward the corners. |
| `dgx_morph_ring_at(ctx, x, y, radius, out)`, `dgx_morph_ring_find(ctx, x, y, min_radius, out)` | The first free cell of `from` on the square ring of that radius around a cell, or on the rings from that radius out; 1 when found, in `out[0]`. |
| `dgx_morph_glow_create(width, height, cell_width, color_bits)`, `dgx_morph_glow_destroy(&glow)` | The glow of a picture of that size for a screen of 16, 18 or 24 bits, its colors gray until set. |
| `dgx_morph_glow_set_lut(glow, lut)`, `dgx_morph_glow_reset(glow)` | Its 256 colors, copied; the phosphor forgotten, so the next frame is shown as it is. |
| `dgx_morph_glow_dot` | The dot function of the glow, for `dgx_morph_draw()` with the glow as `user_data`: a soft disc added to the brightness. |
| `dgx_morph_glow_present(glow, t, screen, x, y)` | The dots of the frame mixed into the phosphor by `t` and sent to the screen at `x`, `y`. |
| `dgx_morph_sprite_create(diameter)`, `dgx_morph_sprite_destroy(&sprite)` | A soft dot of that diameter, gray until its colors are set. |
| `dgx_morph_make_dot8(vpoint)` | Paint a round soft dot as large as a square virtual screen of 8 bits, brightness 255 in the middle and less outward, as the sprite has it, for a dot function of your own or the dots of a dot font; `ESP_ERR_INVALID_ARG` for a screen not square or not of 8 bits. There without `CONFIG_DGX_ENABLE_MORPH` too. |
| `dgx_morph_sprite_set_lut(sprite, lut)`, `dgx_morph_sprite_set_target(sprite, vscreen)` | Its 256 colors, or values for an 8-bit target; the virtual screen of 8, 16, 18 or 24 bits it draws into. |
| `dgx_morph_sprite_dot` | The dot function of the sprite, for `dgx_morph_draw()` with the sprite as `user_data`: the dot put over what is there, its black transparent. |

[Morph one glyph into another](cookbook-handwriting-en.md#morph-one-glyph-into-another) is a short
example, and [docs/morphing-en.md](morphing-en.md) walks through all of
it.

### Colors

Which depths a display takes: [Color depths](panels-en.md#color-depths).

The helpers in [include/dgx_colors.h](../include/dgx_colors.h) are parameterized
color constructors, not stored color values. `DGX_RED(rgb_func)` substitutes
the supplied packer into a call with the color's RGB channels. The screen's
pixel format is selected by passing either an uppercase packing macro from
[include/dgx_bits.h](../include/dgx_bits.h) or an inline `dgx_rgb_to_*()` wrapper:

```c
DGX_LIGHTGREY(DGX_RGB_16)   // pure macro expansion, RGB565
DGX_RED(dgx_rgb_to_16)      // inline wrapper, also RGB565
DGX_RED(DGX_RGB_24)         // 24-bit RGB
DGX_WHITE(DGX_RGB_12)       // 12-bit packed color
```

For example, `DGX_RED(DGX_RGB_16)` preprocesses all the way to the bitwise
RGB565 packing expression with channels `(255, 0, 0)`. With
`DGX_RED(dgx_rgb_to_16)`, it preprocesses to `dgx_rgb_to_16(255, 0, 0)`.
The argument is a macro or function name, not a function pointer: there is no
indirect call or runtime format switch.

The names are those of the colors of CSS, all 148 of CSS Color Module Level
4 with the values of CSS: `DGX_MIDNIGHTBLUE`, `DGX_CORNFLOWERBLUE`,
`DGX_GAINSBORO`, the grays spelled both ways as CSS spells them
(`DGX_DIMGRAY` and `DGX_DIMGREY`), and `DGX_COPPER` of DGX's own. One name
differs from CSS: `DGX_GREEN` is 0,255,0, full as `DGX_RED` and `DGX_BLUE`
are, the same as `DGX_LIME`; the green of CSS, 0,128,0, is `DGX_WEBGREEN`, as
X11 calls it. As in CSS, `DGX_DARKGRAY` (169) is lighter than `DGX_GRAY`
(128).

That keeps the color's meaning separate from its binary representation: one
palette of names works for 12-, 16-, 18- and 24-bit screens. Switching a
renderer from RGB565 to 18-bit RGB means changing the packer, not maintaining
a second set of `RED_565`, `RED_666` and `RED_888` constants. Passing the
packing macro gives direct macro expansion; passing the inline wrapper gives
the same result through a typed function-like interface.

Available packers: `DGX_RGB_12` / `dgx_rgb_to_12`, `DGX_RGB_16` /
`dgx_rgb_to_16`, `DGX_RGB_18` / `dgx_rgb_to_18`, `DGX_RGB_24` /
`dgx_rgb_to_24`, and `dgx_rgb_to_bwr` for an e-paper panel of black, white and
red, which gives the nearest of its three inks, `DGX_BWR_BLACK`,
`DGX_BWR_WHITE` and `DGX_BWR_RED`, a byte a pixel. Named colors include `DGX_BLACK`, `DGX_WHITE`, `DGX_RED`,
`DGX_GREEN`, `DGX_BLUE`, `DGX_CYAN`, `DGX_MAGENTA`, `DGX_YELLOW`,
`DGX_ORANGE`, `DGX_NAVY`, `DGX_GOLD`, `DGX_SILVER`, `DGX_SKYBLUE` and more.
For most ESP32 TFT panels here, `DGX_RGB_16` is the right choice.

Code that does not know the depth it will run at, a library or one program
for several boards, asks the screen: `dgx_screen_rgb(scr, r, g, b)` from
[include/dgx_screen.h](../include/dgx_screen.h) packs a color as the depth of
`scr` takes it, at run time. On 12, 16, 18 and 24 bits it gives what the
packers above give, on 32 bits the color opaque, `0xFFRRGGBB`. A screen of
fewer bits has no colors and gets the brightness of the color: 0 or 1 on a
1-bit screen; one of 16 levels in the high nibble on a 4-bit one,
`0x00` .. `0xF0`, as the SSD1322 and the IT8951 take it; 0 .. 255 on an 8-bit one. Every
value is one the screen draws as it is. The inks of black, white and red e-paper are not a
brightness: `dgx_rgb_to_bwr()` gives them.

#### Tables for 8-bit screens

A pixel of an 8-bit virtual screen is an index, or an amount of ink, and it
gets its color on the way to the display: `dgx_vscreen8_to_screen16()`,
`dgx_vscreen8_region_to_screen16()` and `dgx_overlay_set()` take a table of
256 colors, `uint16_t lut[256]`, in RGB565.
[include/dgx_lut.h](../include/dgx_lut.h) fills it, and its functions take the
colors in RGB888: one color as a number `0xRRGGBB`, as `dgx_rgb_to_24(r, g, b)`
and `DGX_SKYBLUE(dgx_rgb_to_24)` make it, a palette as `const uint8_t
rgb[][3]`. A color in RGB565, such as `DGX_SKYBLUE(dgx_rgb_to_16)`, compiles
and gives wrong colors. The colors are mixed in RGB888 and only the result is
turned into RGB565, so a fade in many steps gathers no rounding errors.

```c
static uint16_t lut[256];
// paper at 0, ink at 255, as a soft pen and a soft circle want
dgx_lut_gradient(lut, 0, 256, 0x000000, dgx_rgb_to_24(150, 215, 240));
dgx_vscreen8_to_screen16(lcd, 0, 0, band, lut, 0);
```

Each function fills the entries `first .. first + count - 1` only; entries
past 255 are skipped. Entry `k` of a palette goes to `lut[first + k]`, and a
palette may be in flash. Mixing rounds to the nearest, and `t = 0` and
`t = 255` give the two ends exactly. A palette, a fade and a flash step by
step: [A palette, a fade and a flash](cookbook-effects-en.md#a-palette-a-fade-and-a-flash).

| Function | Description |
| --- | --- |
| `dgx_lut_from_rgb(lut, first, count, rgb)` | The entries from an RGB888 palette. |
| `dgx_lut_gradient(lut, first, count, rgb_from, rgb_to)` | A ramp from one color to another; the first and the last entry exactly these colors. |
| `dgx_lut_mix(lut, first, count, a, b, t)` | A mix of two RGB888 palettes: `t = 0` is `a`, `t = 255` is `b`. |
| `dgx_lut_mix_color(lut, first, count, a, rgb, t)` | A mix of an RGB888 palette with one color: a fade to black, a flash to white. |
| `dgx_rgb_gradient(rgb, first, count, rgb_from, rgb_to)`, `dgx_rgb_mix(rgb, first, count, a, b, t)`, `dgx_rgb_mix_color(rgb, first, count, a, color, t)` | The same ramp and mixes into a table of exact colors, `uint8_t rgb[256][3]`, RGB888: see [Dithering](#dithering). |
| `dgx_lut_inverse(lut, count, inverse)` | The way back: for each of the 4096 colors of 12 bits the index of the nearest color of the table, for `dgx_draw_texture_quad_with()` on a screen of indices. 159 ms for 256 colors on an ESP32 at 240 MHz: once for a palette. |

#### Dithering

RGB565 has 32 steps of red and of blue and 64 of green, so a shade that
changes slowly, a card in half-light or a dark sky, is seen as a few wide
bands. A dither puts the two nearest colors side by side, as many pixels of
each in every 4 by 4 as bring their mean to the color wanted. For this DGX
needs the colors as they were before they were cut down to 16 bits: a table
of RGB888, `uint8_t rgb[256][3]`, 768 bytes, in place of `uint16_t lut[256]`.

```c
static uint8_t shade[256][3];
dgx_rgb_gradient(shade, 0, 256, 0x000005, 0x909090);
dgx_vscreen8_rgb_to_screen16(frame, 8, 0, card, shade, DGX_VSCREEN_DITHER);
```

- The flag alone turns the dither on: without it the same call with the same
  table gives the pixels of `dgx_lut_from_rgb()`.
- `DGX_VSCREEN_DITHER` goes with a whole scale, smoothing, a turn,
  `DGX_VSCREEN_TRANSPARENT`, `DGX_VSCREEN_ALPHA()` and an overlay layer, into
  a virtual screen and straight to a display. With `DGX_VSCREEN_SCALE(1.5)` and
  with `DGX_VSCREEN_MASK` it is `ESP_ERR_INVALID_ARG`.
- `dgx_draw_texture_quad_with()` takes the same table in `rgb`, with
  `DGX_TEXTURE_DITHER`. With `DGX_TEXTURE_BILINEAR` it mixes the exact colors
  of the four texels and dithers the mix.
- `DGX_PAINT_DITHER` dithers the gradients of the shapes, between their two
  colors as the screen has them.
- Which pixels take which color goes by their place on the screen drawn on.
  A picture that moves goes under a grain that stands still, a quad that comes
  to rest has the pixels of a copy put there, and a picture drawn in pieces has
  no seams. In a virtual screen of its own a piece should start at a multiple of
  4 pixels each way of the display, as the bands of `dgx_bands.h` do.
- A dithered shade is up to a step lighter than one without: a color of 16 bits
  is cut down, and a dither keeps the mean.
- A call takes 1 KB from the heap for its time. When it is not there, the
  pixels are the same and take about three times as long.

What it costs, a region of 148 by 62 pixels of 8 bits into a virtual screen of
16 bits, in milliseconds, on an ESP32-D0WDQ6 and a Waveshare ESP32-S3-Zero, both
at 240 MHz:

| | ESP32 | dithered | ESP32-S3 | dithered |
|---|---|---|---|---|
| Copy | 0.60 | 0.97 | 0.48 | 0.89 |
| Copy with `DGX_VSCREEN_TRANSPARENT` | 0.60 | 1.20 | 0.48 | 1.08 |
| Quad in perspective, nearest texel | 2.4 | 3.3 | 2.1 | 2.9 |
| Quad in perspective, `DGX_TEXTURE_BILINEAR` | 4.3 | 6.1 | 3.8 | 5.4 |
| Rectangle, 16 bits, gradient straight down | 0.82 | 0.93 | 0.67 | 0.77 |
| Rectangle, 16 bits, gradient aslant | 2.3 | 3.3 | 1.9 | 2.8 |

[include/dgx_bits.h](../include/dgx_bits.h), the header of the packers of
[Colors](#colors), has a few small helpers a program may use:

| Helper | Description |
| --- | --- |
| `DGX_MIN(a, b)`, `DGX_MAX(a, b)`, `DGX_ABS(a)`, `DGX_INT_SWAP(a, b)` | The smaller, the larger, the absolute value, two variables swapped. The first three take their arguments twice: no side effects in them. |
| `dgx_ror_bits(mask, bits)`, `dgx_rol_bits(mask, bits)`, `dgx_ror_nbits(mask, bits, n)`, `dgx_rol_nbits(mask, bits, n)` | A pattern of `bits` bits, the lowest of `mask`, turned round by one or by `n`: to the right, bit 0 coming to the top, or to the left, back. The mask of a dashed line, `dgx_draw_line_mask()`, turns so from pixel to pixel: to start a line somewhere along a pattern, turn the pattern there. |
| `dgx_color_points_to_bytes(color_bits, pixels)`, `dgx_bytes_to_color_points(color_bits, bytes)`, `dgx_color_bits_to_bytes(color_bits)` | The bytes of so many pixels of a depth, a byte begun counted whole; the pixels in so many bytes; the bytes one pixel takes, a byte begun counted whole. Memory for `dgx_vscreen_from_array()` is `dgx_color_points_to_bytes(bits, width * height)`. |

### Virtual screens (API)

Virtual screens let you draw into RAM first and decide later when and where to
push the result — handy for flicker-free animation, off-screen composition,
shadow buffers behind monochrome controllers, region copies, and LUT-expanded
8-bit assets. Declared in
[include/dgx_vscreen.h](../include/dgx_vscreen.h) (color) and
[include/dgx_bw_screen.h](../include/dgx_bw_screen.h) (1-bit);
the 1-bit screen was declared in `dgx_vscreen.h` before, and `dgx_vscreen.h`
still includes `dgx_bw_screen.h`:

| Function | Description |
| --- | --- |
| `dgx_vscreen_init(width, height, color_bits, cbo)` | Allocate a color RAM screen. On an ESP32-P4, a screen that lands in PSRAM with rows of a length that keeps a column out of the cache gets a line in the log with a width that does not: see [When lines down a virtual screen are slow](cookbook-en.md#when-lines-down-a-virtual-screen-are-slow). |
| `dgx_vscreen_from_array(v_array, width, height, color_bits, cbo)` | Make a RAM screen over memory the program owns: a camera frame, a decoded picture, a buffer of another library. Nothing is copied, and `dgx_screen_destroy()` leaves the memory alone. Rows lie one right after another, the high byte of a pixel first; when the rows of the memory are longer than the picture, `width` is their length and the picture goes by `dgx_vscreen_region_to_screen()`. The memory may be read-only, a `const` array in flash given as `(void *)logo`, when the screen is only read: put on a display or copied, never drawn on. See [A picture from flash](#a-picture-from-flash). |
| `dgx_vscreen_array_set(scr, pixels, width, height)` | Point such a screen at other memory of any size. It costs a few assignments, so one screen can serve every band a renderer gives. `ESP_ERR_INVALID_ARG`, with the screen as it was, for a screen not made by `dgx_vscreen_from_array()`, no pixels or a size of none. |
| `dgx_vscreen_clone(src)` | Allocate a copy with the same geometry and pixels. |
| `dgx_vscreen_copy(dst, src)` | Copy a whole same-sized screen. |
| `dgx_vscreen_to_screen(dst, x, y, src, flags)` | Put a RAM screen on a screen of the same depth: a display or another RAM screen. Returns `ESP_OK`, also when nothing of it falls on the destination; `ESP_ERR_INVALID_ARG` for another depth, a source that is not a RAM screen or a scale of a fraction other than 1.5; `ESP_ERR_NO_MEM` when a transfer that needs lines of its own gets no memory. |
| `dgx_vscreen_region_to_screen(dst, x, y, src, x_src, y_src, w, h, flags)` | The same for a sub-region; `x`, `y` are where the corner of the region goes, scaled and turned as the flags ask. |
| `dgx_vscreen8_to_screen16(dst, x, y, src, lut, flags)` | Expand an 8-bit indexed screen into 16-bit through a LUT, `uint16_t lut[256]` of RGB565 colors: see [Tables for 8-bit screens](#tables-for-8-bit-screens). |
| `dgx_vscreen8_region_to_screen16(dst, x, y, src, x_src, y_src, w, h, lut, flags)` | The same for a sub-region. These two return as `dgx_vscreen_to_screen()`, `ESP_ERR_INVALID_ARG` also for a destination not of 16 bits. |
| `dgx_vscreen8_rgb_to_screen16(dst, x, y, src, rgb, flags)`, `dgx_vscreen8_rgb_region_to_screen16(dst, x, y, src, x_src, y_src, w, h, rgb, flags)` | The same two through a table of RGB888, `uint8_t rgb[256][3]`, dithered with `DGX_VSCREEN_DITHER`: see [Dithering](#dithering). |
| `dgx_vscreen_to_argb8888(scr, x, y, w, h, lut, dst, dst_stride)` | Read a rectangle of a screen as 0xAARRGGBB colors, the layout of `SDL_PIXELFORMAT_ARGB8888`: for a window on a PC. An 8-bit screen goes through `lut`, or as grey without one. |
| `dgx_overlay_set(display, layer, x, y, lut, alpha)` | Lay an 8-bit virtual screen over a 16-bit screen at `x`, `y` (`dgx_overlay.h`), or move it, or give it other colors: index 0 empty, the others the colors of `lut` mixed with what lies under them by `alpha` (0 to 255, in 32 steps). One layer a screen. Mixed into what comes from virtual screens: `dgx_vscreen8_to_screen16()`, `dgx_vscreen8_region_to_screen16()`, `dgx_vscreen_to_screen()`, `dgx_vscreen_region_to_screen()`, with all their flags; not into what is drawn straight on the screen. |
| `dgx_overlay_set_alphas(display, alphas)` | A share of its own for every index, 0 to 255, times the `alpha` of the layer: a button solid and its shadow faint, the alpha of the layer still fading all. Kept when the layer is moved or gets other colors or another alpha, until it is taken away; NULL for 255 each. The place of the layer becomes changed. |
| `dgx_overlay_clear(display)` | Take the layer away; its place becomes changed. |
| `dgx_overlay_take_dirty(display, &x, &y, &w, &h)` | The rectangle the layer changed since the last call: drawn into, laid, moved, taken away. Put it again from the picture. |
| `dgx_image_blit(dst, x, y, image, how)` | Draw a picture of 1, 4 or 8 bits from flash or RAM (`dgx_image.h`): value 0 transparent, or `bg` with `DGX_IMAGE_OPAQUE`, a map or one color for the others, clipped, mirrored or rotated around its origin. A picture in one color, of 1 bit, or of 4 or 8 bits with `DGX_IMAGE_SILHOUETTE` (its `.colors` are not used then), goes on any screen, a display of any depth too, in a color of that screen. By its values or through a map it goes into a linear 8-bit virtual screen only, and returns `ESP_ERR_NOT_SUPPORTED` for another destination. A map is read whole, 15 bytes at 4 bits and 255 at 8, however few colors the picture has. `.scale` makes every pixel of the picture a square of scale x scale, 0 and 1 the same, up to 255, on every screen and turn: the square of the origin stands at (x, y), and the clips cut the squares. With `DGX_IMAGE_OPAQUE` on a display behind a bus a scaled picture goes in one window over its box too, every pixel sent once, so an icon drawn again does not blink. A picture of 16 bits (`DGX_IMAGE_16BPP`, with a plane of opacity in `alpha`), and one of 1, 4 or 8 bits through `.colors` and `.alpha`, go on any screen in their colors. `DGX_IMAGE_SOFT` mixes the edges by the opacity of every pixel, as soft text does: the value of a mask of 4 or 8 bits with `DGX_IMAGE_SILHOUETTE` is how much of `.color` covers the pixel; a pixel partly covered is mixed with what lies under it where the screen can be read, with `bg` with `DGX_IMAGE_OPAQUE` (the box in one window on a display behind a bus), with `bg` with `DGX_IMAGE_BG` (a pixel not covered left as it is, as letters with `DGX_FONT_BG`), and is put whole from half on elsewhere. See [A picture from flash](#a-picture-from-flash) and [Pictures from PNG files](pictures-en.md#soft-edges). |
| `dgx_image_file_open(bytes, length, &file)`, `dgx_image_file_picture(&file, i, &p)`, `dgx_image_file_image(&file, i, &image)`, `dgx_image_file_colors(&file, scr, colors, alpha)`, `dgx_image_file_frame(&file, ms)`, `dgx_image_file_delay(&file, i)` | Read a `.dgxi` file of pictures where it lies (`dgx_image_file.h`): the depth, the kind, the palette and the pictures of a set made of PNG files; a `dgx_image_t` of an indexed picture, a mask or a picture of 16 bits for `dgx_image_blit()`, the pixels of another for `dgx_vscreen_from_array()`; the colors and opacities of the values of an indexed file on a screen; of an animation, a GIF made into a file, the picture to show a time after it began and how long each one is shown. Nothing is copied; a file spoiled or cut is refused. See [Pictures from PNG files](pictures-en.md). |
| `dgx_bw_init(width, height)` | Allocate a 1-bit monochrome RAM screen. |
| `dgx_vscreen_2h_init(left, right)` | Compose two screens as one wide logical screen. |
| `dgx_vscreen_is_linear(scr)` | True when the screen is a `dgx_vscreen_t` with row-major pixels in `v_array`. |
| `dgx_bw_screen_is_paged(scr)` | True when the screen keeps its bits in 8-row pages (`dgx_bw_init()`, SSD1306, SSD1309, SH1106, ST7565R). |
| `dgx_bw_blit_or(scr, x, y, bmap)` | OR a 1-bpp bitmap into a page screen, clipped. |

The last argument of the transfers is 0 or these added together:

| Flag | What it does |
| --- | --- |
| `DGX_VSCREEN_TRANSPARENT` | A pixel of value 0, index 0 through a table, is not put; `true` is the same. |
| `DGX_VSCREEN_SCALE(n)` | `n` times as large. At a whole `n`, up to 255, every pixel is a square of `n` by `n`. At 1.5 320x200 becomes 480x300: the picture is made three times as large and every 2x2 pixels of that are mixed into one, through a table by their colors; with `DGX_VSCREEN_SMOOTH` it is made larger by Scale3x, and slanted edges come out even and soft. A region at (x_src, y_src) of a source shown at (x, y) goes to (x + 3 * x_src / 2, y + 3 * y_src / 2) then. Any other fraction is `ESP_ERR_INVALID_ARG`, and `dgx_jpeg_draw()` takes whole scales only. `n` may be a define of the build, 4 for one board and 1.5 for another: a constant leaves no floating point for the chip. Write 1.5, as 3 / 2 is 1 in C. |
| `DGX_VSCREEN_SMOOTH` | With a scale of 1.5, 2, 3 or 4: Scale3x made half as large, Scale2x, Scale3x, Scale2x twice, instead of plain squares. |
| `DGX_VSCREEN_SMOOTH_SFX` | The same by Scale2xSFX and Scale3xSFX: fewer lumps on thin lines, more work. |
| `DGX_VSCREEN_ORIENTED(o)` | Turned or mirrored, `o` a `dgx_output_orientation_t`; scaled and smoothed first. |
| `DGX_VSCREEN_ALPHA(a)` | The picture over what lies under it by `a`, 0 to 255, in 32 steps: a virtual screen and a display that is read (DSI) give what they have, a display behind a bus that cannot be read has black under it. Steps of `a` make a crossfade, or a fade to black and from it, of 33 different pictures at most at any depth. A pixel under an overlay layer is read with the layer in it. |
| `DGX_VSCREEN_MASK` | Through a table only: the 8-bit picture is a mask, a pixel how much of `lut[255]` goes over what lies under it, 0 to 255, in 32 steps, times `DGX_VSCREEN_ALPHA`. A soft shape drawn once into an 8-bit screen is put on any picture of a virtual screen or a DSI display; on a display that cannot be read the flag changes nothing, so give it a table from the paper to the ink there. 16-bit destinations only, as every transfer through a table: a 24-bit one gets an error in the log and no picture. |
| `DGX_VSCREEN_DITHER` | Through a table of RGB888 only: the colors dithered to RGB565, see [Dithering](#dithering). |
| `DGX_VSCREEN_EXACT` | Through a table: its colors to the last bit, no hardware that mixes two colors. With `DGX_VSCREEN_ALPHA` on a DSI display, through a table or of 16 bits: mixed by the processor, not by the accelerator, which may give red, green or blue ±1 off, rarely seen by the eye. |

Free any screen with `dgx_screen_destroy(&scr)`.

#### A picture from flash

Table 2. Which call shows a picture kept in flash, by the kind of the picture.

| Picture | Kept as | Shown by | RAM it takes |
| --- | --- | --- | --- |
| an icon or a logo in one color | `dgx_image_t` of `DGX_IMAGE_1BPP`: rows from the top, the first pixel in the high bit, each row from a new byte | `dgx_image_blit()` on any screen, with `.color` a color of that screen | none |
| a sprite of up to 256 colors | `dgx_image_t` of 4 or 8 bits, or an 8-bit array | `dgx_image_blit()` into an 8-bit virtual screen, which goes to the display through a table; or `dgx_vscreen_from_array()` over the array and `dgx_vscreen8_to_screen16()` | the 8-bit screen, or none |
| a picture in the pixels of the display | a `const uint8_t` array, for 16 bits two bytes a pixel, the high byte first | `dgx_vscreen_from_array((void *)logo, w, h, 16, cbo)` once, then `dgx_vscreen_to_screen()` with any flags | none |

None of them has to be written by hand: `dgx_image_need()` in the
`CMakeLists.txt` makes them of PNG files when the program is built, at any
depth of a virtual screen, and embeds them, as
[Pictures from PNG files](pictures-en.md) tells.

```c
// a 16x16 icon in one color, straight on the display
static const uint8_t bell[32] = { /* 16 rows of 2 bytes */ };
static const dgx_image_t icon = {.width = 16, .height = 16, .format = DGX_IMAGE_1BPP, .data = bell};
dgx_image_blit(scr, 100, 20, &icon, &(dgx_image_blit_t){.color = dgx_screen_rgb(scr, 255, 200, 0)});

// a picture of the depth of the display, kept in flash
static const uint8_t logo[120 * 40 * 2] = { /* RGB565, the high byte of a pixel first */ };
dgx_screen_t *picture = dgx_vscreen_from_array((void *)logo, 120, 40, 16, DgxScreenRGB);
dgx_vscreen_to_screen(scr, 0, 0, picture, 0);
```

The zero bits of an icon leave the screen as it was, and on a display behind
a bus every run of set pixels along a row is one window, as with the rows of
a letter. With `DGX_IMAGE_OPAQUE` the zero bits take `bg`, and the box of the
icon is written whole, every pixel once: on a display behind a bus by one
window, its rows put through the buffer of the bus, on another screen by
runs of the two colors. An icon drawn again over itself, or another icon in
its place, does not blink then. By values or a map on an 8-bit virtual
screen, a pixel 0 takes `bg` too.

A screen over flash is read by the processor and sent through the buffer of
the bus in pieces, on MIPI-DSI through the two bands the bus makes for such
pictures (64 KB each by default, `CONFIG_DGX_DSI_INDEXED_BAND_KB`): it does
not go by DMA where it lies, as the same picture in RAM does. What it costs
is reading the flash chip. A picture that is shown again and fits the cache
of the chip is read from the cache; a larger one is read from flash every
time. Through a table or made larger the processor makes the pixels either
way, and flash costs nothing more.

Table 3. One transfer to a 16-bit MIPI-DSI display with one frame buffer, the same picture from flash and from PSRAM; ESP32-P4, PSRAM at 200 MHz, a second-level cache of 256 KB.

| Picture | 7-inch JC1060P470, from flash | from PSRAM | 10.1-inch JC8012P4A1C, from flash | from PSRAM |
| --- | --- | --- | --- | --- |
| 256x160 of 16 bits (80 KB), as it is | 1.5 ms | 0.6 ms | 1.4 ms | 0.7 ms |
| 640x400 of 16 bits (500 KB), as it is | 65.9 ms | 3.3 ms | 35.2 ms | 3.9 ms |
| 256x160 of 8 bits through a table | 1.0 ms | 1.0 ms | 0.9 ms | 0.9 ms |
| 256x160 of 16 bits, twice as large | 4.4 ms | 4.4 ms | 3.9 ms | 3.9 ms |

On both boards every kind of transfer from flash gave the pixels of the same
transfer from PSRAM, read back from the frame buffer.

Behind SPI or QSPI the wire takes most of the time, and flash adds only the
copy through the buffer of the bus.

Table 4. One transfer of a 16-bit picture as it is to a display behind a bus, from flash and from internal RAM.

| Board | Picture | From flash | From RAM |
| --- | --- | --- | --- |
| CYD: ESP32, ILI9341 on SPI at 40 MHz | 144x96 (27 KB) | 6.3 ms | 5.7 ms |
| ESP32-S3, round ST77916 on QSPI at 40 MHz | 144x96 (27 KB) | 1.50 ms | 1.44 ms |
| ESP32, ST7735 of 0.96 inch on SPI at 10 MHz | 48x32 (3 KB) | 2.7 ms | 2.5 ms |

These displays cannot be read back: the picture from flash was shown beside
the same picture from RAM.

Never draw on such a screen or give it as a destination. A `uint16_t` array
written as numbers has the low byte of a pixel first on these chips: write
the picture as bytes.

### JPEG pictures

Declared in [include/dgx_jpeg.h](../include/dgx_jpeg.h); they need
`CONFIG_DGX_ENABLE_VSCREEN`, as the pieces of a picture are virtual screens on
their way: without it the program does not link, for `dgx_vscreen_init()`
and the like. [examples/jpeg_demo](../examples/jpeg_demo) draws the pictures
of every kind below on a CYD.

| Function | Description |
| --- | --- |
| `dgx_jpeg_draw(scr, x, y, &jpeg, flags)` | Draw a JPEG, its top left corner at (x, y), on a screen of any depth. `flags` as `dgx_vscreen_to_screen()` takes them: `DGX_VSCREEN_SCALE(n)`, `DGX_VSCREEN_ORIENTED(turn)`, `DGX_VSCREEN_ALPHA(a)`, `DGX_VSCREEN_EXACT`. |
| `dgx_jpeg_size(&jpeg, &width, &height)` | Its size, from its header. |

DGX decodes a picture itself, on every chip, with its own copy of TJpgDec,
the Tiny JPEG Decompressor of ChaN, in
[src/jpeg/tjpgd.c](../src/jpeg/tjpgd.c). The decoder of an ESP32-P4 is taken
before it, and so is esp_new_jpeg where the program has it and
`CONFIG_DGX_JPEG_ESP_NEW_JPEG` asks for it; DGX depends on neither.

On a chip of two processors a picture of 32 MCUs seen or more, 128x64
pixels of 4:2:0, is decoded by both. A task of DGX on the other processor
reads the Huffman codes of the picture and lists what they give; the task
that called makes the blocks of the lists, the pixels, and sends them, as
the screen is its own. When that task falls behind, the other makes the
chroma blocks itself, or the blocks of a grayscale picture, so both are busy
all the time. The task lives for the time of the call, with the priority of the
caller and a stack of 4 KB, and the `read` function of a picture read piece
by piece runs in it. The pixels are the same as on one processor.
`CONFIG_DGX_JPEG_TWO_CORES` turns it off.

On an ESP32-S3 the IDCT of a block and the colors of the pixels go by the
vector instructions of the chip, in
[src/jpeg/tjpgd_pie.S](../src/jpeg/tjpgd_pie.S): the IDCT is that of TJpgDec
on 16 bits, eight columns at a time. Its pixels are those of R0.03 within a
step: of the channels of RGB565, 98 to 99 % are the same in a photo, the
rest one step off. With `DGX_VSCREEN_EXACT` the IDCT of R0.03 is used, and
the pixels are those of R0.03 to the bit, as on every other chip.

The decoders, what each takes and the memory it takes for the time of the call:

| Decoder | Takes | Memory for the time of the call |
| --- | --- | --- |
| TJpgDec of DGX, by blocks | pictures of any size, grayscale as well, frames of MJPEG without Huffman tables, smaller 2, 4 and 8 times, in memory or read piece by piece | 7.6 KB, and two pieces of 1 KB where the picture does not go straight into the memory of the screen; on two processors 7 to 16 KB more of internal RAM, the stack of the task with it |
| `espressif/esp_new_jpeg`, with `CONFIG_DGX_JPEG_ESP_NEW_JPEG` | pictures in memory, any size; by strips when both sides are divisible by 8, else the whole picture in memory | 9.5 KB and one or two strips, 10 KB each for 320 pixels of 4:2:0 |
| the decoder of an ESP32-P4, always there from ESP-IDF 5.3 on | pictures in memory, sides divisible by 8, not reduced | the whole picture, or none when it goes straight into a virtual screen |

Of several the first that takes the picture is used: that of the chip, then
esp_new_jpeg where it is asked for, then TJpgDec. On an ESP32-S3 TJpgDec of
DGX is faster than esp_new_jpeg, on one processor as well, which is why
esp_new_jpeg is off by default. None takes a progressive picture, which is
refused with `ESP_ERR_NOT_SUPPORTED`.

```c
extern const uint8_t photo[] asm("_binary_photo_jpg_start"), photo_end[] asm("_binary_photo_jpg_end");
dgx_jpeg_draw(lcd, 0, 0, &(dgx_jpeg_t){.data = photo, .size = (size_t)(photo_end - photo)}, 0);

// a photo of 1280x960 on a card, a quarter as large, on a display of 320x240: never whole in memory
static size_t read_file(void *file, void *to, size_t len)
{
    if (to) return fread(to, 1, len, file);
    return fseek(file, (long)len, SEEK_CUR) == 0 ? len : 0; // what is skipped
}
FILE *f = fopen("/sd/photo.jpg", "rb");
dgx_jpeg_draw(lcd, 0, 0, &(dgx_jpeg_t){.read = read_file, .user_data = f, .reduce = 4}, 0);
fclose(f);
```

A picture is made smaller by `reduce` as it is decoded, larger by
`DGX_VSCREEN_SCALE(n)`, as any virtual screen is. Reducing 2 and 4 times
saves memory, not time; 8 times it is decoded in less than half of it.

It is drawn in a batch: a screen that shows its memory shows the picture
when it is whole. TJpgDec writes the pixels straight into the memory of a
16-bit virtual screen, or of a display that keeps its picture in memory, as
the CO5300 and the AXS15231B do, when the picture goes there as it is, with
no overlay layer over it. On an ESP32-S3 such memory in PSRAM is written
faster with `CONFIG_ESP32S3_DATA_CACHE_LINE_64B`, which takes no more RAM: a
frame of a camera, 320x240, in the middle of a screen of 466x466, 13.7 ms
instead of 14.3. On both processors of an ESP32-S3 the decoder is faster
again by a sixth in IRAM, `CONFIG_DGX_JPEG_IN_IRAM`, on by default, for 11.5
KB of internal RAM: the two processors run different code through one
instruction cache of 16 KB and push each other's lines out of it. The table
below is timed with it; without it 320x240 takes 12.1 ms, 1280x720 151. On a
16-bit display behind a bus, not made larger or turned, the pieces go to the
display while the next ones are decoded; with esp_new_jpeg only a picture
that lies inside the clip. TJpgDec puts only the part of the picture that
the clip lets through: the blocks outside it are read and not decoded
further, and the decoding stops below it.

A picture of 320x240 and 1280x720, quality 85, 4:2:0, with ESP-IDF 6.1, the
CYD and the JC3248W535 with 5.5.4:

| Where | 320x240, drawn | 1280x720 |
| --- | --- | --- |
| CYD, ESP32 at 240 MHz, TJpgDec on both processors, to the display at 40 MHz | 39 ms; 47 on one | 242 ms, a quarter as large on the display; 502 on one |
| JC3248W535, ESP32-S3 at 240 MHz, TJpgDec on both processors, into a virtual screen in PSRAM | 10.2 ms; 16.6 on one; 16.1 with `DGX_VSCREEN_EXACT` | 128 ms; 202 on one; 196 exact; quality 80, 4:2:2 |
| The same, esp_new_jpeg | 17.3 ms | 203 ms |
| ESP32-S3-Touch-AMOLED-1.32, TJpgDec on both processors, to the display at 80 MHz | 15.1 ms | 187 ms, a quarter as large on the display |
| ESP32-S3-Touch-AMOLED-1.32, esp_new_jpeg, to the display at 80 MHz | 22 ms | 151 ms, decoded only, quality 80, 4:2:2 |
| ESP32-P4 at 400 MHz, PSRAM at 200 MHz, its decoder, into a virtual screen | 6 ms | 40 ms; 12 ms straight |

Straight is into the memory of a 16-bit virtual screen in PSRAM as wide as
the picture, when the sides of the picture are whole blocks of the JPEG (16
pixels, 8 without chroma subsampling) and its rows start and end on a line of
the cache:

```c
uint8_t *pixels = heap_caps_aligned_calloc(128, 1, 1280 * 720 * 2, MALLOC_CAP_SPIRAM);
dgx_screen_t *frame = dgx_vscreen_from_array(pixels, 1280, 720, 16, DgxScreenRGB);
dgx_jpeg_draw(frame, 0, 0, &jpeg, 0);
```

The decoder of the ESP32-P4 turns brightness into colors as video does, 16
for black and 235 for white, where a JPEG has 0 and 255: a picture comes out
with more contrast, its channels 9 of 255 off on average, and its darkest and
lightest places are black and white. With `DGX_VSCREEN_EXACT` TJpgDec
decodes it.

The same pictures on the CYD beside LovyanGFX:
[JPEG pictures on a CYD](benchmarks-en.md#jpeg-pictures-on-a-cyd).

### Arc gauge

Declared in [include/dgx_gauge.h](../include/dgx_gauge.h):

| Function | Description |
| --- | --- |
| `dgx_gauge_setup(gauge, scr, &options)` | Set up a ring gauge and draw its empty ring; `ESP_ERR_INVALID_ARG` for a NULL argument. A `dgx_gauge_options_t` gives the center, `inner_radius` and `width` of the ring, `start_angle` and `sweep_degrees`, `min_value` and `max_value`, `background_color` of the steps not reached, `color(user_data, value)`, the color of a step reached, and `soft` with `around_color` for soft edges. |
| `dgx_gauge_set_value(gauge, value)` | Update the value, redrawing only changed steps. |
| `dgx_gauge_redraw(gauge)` | Redraw the whole gauge. |

A pixel of the ring is of one step: the step whose degree holds its centre,
from `inner_radius - 1/2` to `inner_radius + width - 1/2` from the centre of
the ring. A change of the value writes each pixel of the steps that change
once, and a value looks the same whatever value the gauge came from.

A gauge with `soft` takes the pixels half a pixel past the
band too, and half a pixel past the ends of a sweep shorter than a circle.
A pixel is mixed, in 32 steps, with `around_color` by the share of it the
ring does not cover, and with the step beyond the nearer edge of its step by
the share of it that lies there. Every color mixed is one the gauge knows, so
the ring is soft on a display behind a bus as well, and each pixel is still
written once. A change of the value draws one step more on either side of
the steps that change, for their edges. On the Waveshare
ESP32-S3-Touch-AMOLED-1.32 a ring 20 pixels wide from a radius of 66, over
270 degrees, is drawn whole into the memory of the screen in 22.9 ms soft and
15.5 ms hard.

### Charts

Declared in [include/dgx_chart.h](../include/dgx_chart.h):

| Function | Description |
| --- | --- |
| `dgx_chart_draw(scr, chart)` | Draw the whole chart: the paper of its field, the grid, every series. |
| `dgx_chart_redraw(scr, chart, from, n, &whole)` | Draw again what the values of places `from` to `from + n - 1` change. |
| `dgx_chart_push(scr, chart, values, &whole)` | Put a new value into every series and draw what it changes. |
| `dgx_chart_scale(chart, side, &scale)` | The ends of a scale and its step, as the chart draws them. |
| `dgx_chart_axis_draw(scr, chart, axis)`, `dgx_chart_axis_size(chart, axis)` | An axis outside an edge of the field, and how much room it takes. |
| `dgx_chart_x_of(chart, place)`, `dgx_chart_y_of(scale, chart, value)`, `dgx_chart_place_at(chart, x)` | A place and a value on the screen, in sixteenths of a pixel, and the place nearest a column. |
| `dgx_chart_pie_draw(scr, pie)` | A pie or a ring of slices, by the shares of the values. |

A chart, `dgx_chart_t`, is a field on the screen and series of `count`
values each, `int32_t`, in arrays of the program's own: the chart reads them
and keeps no copy. `DGX_CHART_GAP` is a value that is not there: a line
breaks at it, and no bar stands there. A series, `dgx_chart_series_t`, is
one of three kinds, `DGX_CHART_LINE` straight from value to value,
`DGX_CHART_CURVE` smooth and with no peak the values do not have, as
`DGX_POLYLINE_MONOTONE` goes, and `DGX_CHART_BARS`, and has a paint of the
shapes between pixels, so it may be soft, translucent or a gradient.
`DGX_CHART_AREA` paints the area between a line and zero; `DGX_CHART_RIGHT`
puts a series on the right scale, so temperature and rain share a chart;
`DGX_CHART_HIDDEN` leaves a series out. Zero is the default of every member
but the field, the series and the count.

The places of the values are evenly spaced across the field, from the
middle of its first column to the middle of its last; on a chart with bars,
at the middles of equal cells. A scale whose ends the chart does not give is
found from the values: a round step, 1, 2 or 5 times a power of ten, of
about `step_px` pixels, and the ends at multiples of it; zero is on the scale
of bars and areas. The lines of the grid, `DGX_CHART_GRID`, stand on the
steps of that scale, and so do the ticks of an axis: they come from one
call, `dgx_chart_scale()`. An axis, `dgx_chart_axis_t`, writes the values of
the steps with `decimals` digits after the point, without the formatting of
floats: values kept in tenths of a degree read as degrees.

A chart is drawn in strips of columns, at most 32 wide, each with the
values around it that its lines there depend on, so a series of any length
takes no memory of its own. `dgx_chart_redraw()` and `dgx_chart_push()` draw
only the strips that take the values that changed, every pixel of them, and
the chart is then the same, pixel for pixel, as one drawn whole. A scale
found from the values may change with them: then the whole chart is drawn,
and `whole` tells the program to draw its axes again.

`dgx_chart_push()` takes values as `mode` says. With `DGX_CHART_SHIFT` the
new values come in at the right and the rest move left; when the places are
a whole number of pixels apart and the screen can move its picture, a
virtual screen or a panel that scrolls itself, the field is moved and only
its edges are drawn. With `DGX_CHART_SWEEP` a new value takes the place of
the oldest, from left to right and round again, with a gap after it, and
nothing moves: two strips are drawn, which makes it the way for a display
behind a bus that cannot be read.

The chart writes every part as it draws it, the paper first. On a display
behind a bus draw it on a virtual screen as large as it, which also lets
soft lines be mixed with what is under them, or use hard paints and
`DGX_CHART_SWEEP` straight on the display.
[examples/chart_demo](../examples/chart_demo) draws a day of weather with
three axes, a chart that moves, one that sweeps and a pie on a CYD.

A legend is not drawn yet. A series carries its `name` for it.

### QR codes

Declared in [include/dgx_qr.h](../include/dgx_qr.h):

| Call | Purpose |
| --- | --- |
| `dgx_qr_draw_text(scr, x, y, w, h, text)` | Make a QR code of a text and draw it in a rectangle. |
| `dgx_qr_create(text, ecc)` | Make a code to be drawn many times or read by its modules. |
| `dgx_qr_draw(scr, x, y, w, h, qr)` | Draw a code in a rectangle. |
| `dgx_qr_size(qr)`, `dgx_qr_module(qr, x, y)` | The modules along a side of a code, and whether one of them is dark. |
| `dgx_qr_destroy(&qr)` | Let a code go. |

A code is black on white, on a screen of any depth. It stands in the middle
of the rectangle; its modules, the small squares, are of a whole number of
pixels, the largest that fits together with the light margin of four modules
that readers need. When even one pixel a module does not fit, the call
returns `ESP_ERR_INVALID_SIZE` and paints nothing.

Only the code and its margin are painted, and the rest of the rectangle stays
as it is. A program that puts another text in the same place clears the
rectangle itself, since the new code may be smaller.

`dgx_qr_draw_text()` takes the lowest level of error correction,
`DGX_QR_ECC_LOW`, which gives the largest modules. In both calls the level
is raised as far as the code stays of the same size. A code holds up to 2953
bytes of text at the lowest level, or 4296 characters of `0-9`, `A-Z`, space
and `$%*+-./:`, or 7089 digits.

Making a code takes much longer than drawing it, so for a code drawn in every
frame call `dgx_qr_create()` once. A code takes a bit a module from the heap:
80 bytes for `http://192.168.4.1/`, 3.9 KB for the largest; making it takes
as much again for a while. `dgx_qr_create()` returns `NULL` when there is no
memory or the text is too long, and the log says which.

The encoder is the QR Code generator library of Project Nayuki. A firmware
that draws QR codes is about 9 KB larger on an ESP32, and one that does not
holds nothing of it. The names of the encoder are not seen outside DGX, so a
program may also use `espressif/qrcode`.

### Bus backends

Declared under [include/bus/](../include/bus):

| Function | Description |
| --- | --- |
| `dgx_spi_init(host_id, dma_chan, mosi, miso, sclk, cs, dc, clock_speed_hz)` | SPI master bus. |
| `dgx_spi_init_on_bus(host_id, cs, dc, clock_speed_hz)` | A display on an SPI host the program has initialized. |
| `dgx_qspi_init(host_id, dma_chan, d0, d1, d2, d3, sclk, cs, clock_speed_hz)` | QSPI bus on an SPI host: commands on one line, pixels on four, no D/C line. |
| `dgx_qspi_init_on_bus(host_id, cs, clock_speed_hz)` | A QSPI display on an SPI host the program has initialized with four data lines. |
| `dgx_spi_init_with(..., options)`, `dgx_spi_init_on_bus_with(..., options)`, `dgx_qspi_init_with(..., options)`, `dgx_qspi_init_on_bus_with(..., options)` | The same four with choices of the program in a `dgx_spi_options_t`: the longest buffer, a slower clock for setting the panel up or for all commands; NULL for the defaults. |
| `dgx_i2c_init(i2c_num, i2c_address, sda, sclk, clock_speed_hz)` | I2C master bus. |
| `dgx_i2c_init_on_bus(i2c_bus, i2c_address, clock_speed_hz)` | A display on an I2C master bus the program owns. |
| `dgx_p8_init(d0..d7, wr, rd, cs, dc, pclk_hz)` | 8-bit parallel (I80) bus of ESP32, ESP32-S2, ESP32-S3 and ESP32-P4. |
| `dgx_p8_init_on_bus(i80_bus, rd, cs, pclk_hz)` | A display on an I80 bus the program owns. |
| `dgx_dsi_init(bus_id, data_lanes, lane_bit_rate_mbps, phy_ldo_chan, phy_ldo_mv)` | MIPI-DSI bus of ESP32-P4. `phy_ldo_chan` and `phy_ldo_mv` name the regulator of the chip that powers the DSI PHY, 3 and 2500 on the usual boards; -1 when it is powered otherwise. |
| `dgx_rgb_init(pins, pclk_hz)` | Parallel RGB bus of ESP32-S3, ESP32-P4 and ESP32-S31: the 16 data lines, PCLK, HSYNC, VSYNC, DE and DISP of the board in a `dgx_rgb_pins_t`, and the pixel clock, which is the board's. The frame buffer lies in PSRAM and goes to the panel through two bounce buffers in internal memory, on an ESP32-S31 straight from PSRAM. Made on the core that draws; on an ESP32-S31 on either. A program that writes to the flash sets `CONFIG_SPIRAM_XIP_FROM_PSRAM`, or the picture is spoilt meanwhile, and `CONFIG_LCD_RGB_RESTART_IN_VSYNC` is best left off: [What a program sets](rgb-display-en.md#what-a-program-sets). |
| `dgx_rgb_init_with(pins, pclk_hz, options)` | The same with a `dgx_rgb_options_t`. Its `spi` names the wires CS, SCK and SDA of a panel that is set up by commands, such as an ST7701S; any GPIOs, and no SPI host is taken: [Panels that take commands](rgb-display-en.md#panels-that-take-commands). |
| `dgx_rgb_counters(bus, &counters)` | What the copies into the bounce buffers have cost since the bus started: frames, copies, the time of all copies and of the longest, the period a copy has, and the longest time between two copies, which past two periods means the bus did not keep up. On an ESP32-S31, where nothing is copied, `underruns`, the frames that ran short of data: [The counters](rgb-display-en.md#the-counters). |
| `dgx_rgb_bench(bus, &bench)` | Find the highest pixel clock at which the bus keeps up on the board at hand, with whatever else the program runs; called from the task that draws, 1.5 s a clock, the picture unchanged: [The bench and the advice](rgb-display-en.md#the-bench-and-the-advice). |
| `dgx_rgb_advise(&bench)` | The pixel clock to give `dgx_rgb_init()`: the highest that held in the bench; 0 when none did. |
| `dgx_rgb_bench_text(&bench, text, size)` | What the bench found, in words, and what to mend: the core of the display, the other core's work in PSRAM, XIP off, a restart that keeps on counting. |

A driver of an RGB panel is written with
[include/bus/dgx_rgb_driver.h](../include/bus/dgx_rgb_driver.h):
`dgx_rgb_video_setup()`, `dgx_rgb_screen_functions()`,
`dgx_rgb_orientation()`, `dgx_rgb_pixel_clock()`, the pixel clock the bus was
made with, `dgx_rgb_clock_range()`, the clocks the sheet of the panel allows,
which the bench starts from, and `dgx_rgb_spi_bus()`, the wires of the
commands as a bus. A program with a panel of its own needs no driver: it
describes the panel, see [the display on an RGB bus](rgb-display-en.md).

Each returns a `dgx_bus_protocols_t *` to hand to a driver constructor. The
program gives up a backend with `dgx_bus_dispose(&bus)` after the screens on
it are destroyed; the call clears the pointer, as `dgx_screen_destroy(&scr)`
clears that of a screen.

A display often shares its bus with other devices: a touch controller or a
clock chip on I2C, an SD card or a touch controller on SPI. Who owns the bus
depends on the constructor:

- `dgx_spi_init()`, `dgx_qspi_init()`, `dgx_i2c_init()` and `dgx_p8_init()`
  put the display on a bus DGX sets up: the SPI host, the I2C master bus of the port, the I80
  bus of those pins. Further displays on the same host or port share it, and
  must name the same pins; an I80 bus takes one display. DGX releases the bus
  with the last of its displays, an I2C or I80 bus unless the program has put
  devices of its own on it. An SPI host DGX sets up takes no devices of the program: the only
  display on it keeps the host between its drawings, and a device added to
  it would wait for ever. A touch controller or an SD card beside the display
  goes on a host the program sets up, with `dgx_spi_init_on_bus()`.
  The kept host keeps the lock of power management ESP-IDF takes with it:
  with `CONFIG_PM_ENABLE` the chip neither goes into light sleep nor lowers
  its clocks while that display exists. A program that wants them puts the
  display on a host it sets up itself, with `dgx_spi_init_on_bus()` or
  `dgx_qspi_init_on_bus()`, where the display holds the host only while it
  draws.
- `dgx_spi_init_on_bus()`, `dgx_qspi_init_on_bus()`, `dgx_i2c_init_on_bus()`
  and `dgx_p8_init_on_bus()` put the display on a bus the program has set up and owns. DGX adds its
  device and removes it on dispose; the program releases the bus afterwards.
  Named an SPI host that `dgx_spi_init()` or `dgx_qspi_init()` has set up,
  the first two add a display of DGX to it, as those constructors do.
  On SPI and QSPI the display holds the host from a window to the end of its
  drawing, or of a batch opened with `dgx_screen_batch_begin()`: the other
  devices take it between drawings, and one used from inside such a batch,
  in the same task, would wait for ever.
  An SPI host must have DMA and a `max_transfer_sz` of 0 or at least 4092
  bytes; DGX sends pieces as long as the host takes, see below. An I80 bus must be 8 bits wide with a `max_transfer_bytes` of at
  least 4096; the program sends to its own panels on it only after
  `dgx_screen_wait(scr)`.

An SD card on SPI keeps its power over a reset of the chip and goes on with the
block it was sending, so the next `esp_vfs_fat_sdspi_mount()` may fail.
`dgx_sdspi_recover(host, cs)` of `bus/dgx_sdspi_esp32.h` frees the bus; the
program then mounts the card again, see [An SD card](romfs-en.md#an-sd-card).
The host is one the program sets up, with DMA.

```c
// an SSD1306 and a touch controller on one I2C bus the program owns
i2c_master_bus_config_t cfg = {
    .i2c_port = I2C_NUM_0, .sda_io_num = GPIO_NUM_21, .scl_io_num = GPIO_NUM_22,
    .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true,
};
i2c_master_bus_handle_t i2c;
ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &i2c));
dgx_bus_protocols_t *bus = dgx_i2c_init_on_bus(i2c, 0x3c, 400000);
dgx_screen_t *scr = dgx_ssd1306_init(bus, GPIO_NUM_NC, DGX_SSD1306_128X64, false);
// ... i2c_master_bus_add_device(i2c, ...) for the touch controller ...
```

Both I2C constructors probe the address first and fail when no device
answers. The ESP-IDF drivers take turns between the devices of a bus; a long
picture on SPI or QSPI holds the bus for one piece at a time. Every piece
costs the same time to start, so a fast bus needs long pieces: the buffer of
a display is as long as the wire takes about 0.95 ms to send at the clock the
display has really got, and a virtual screen goes in halves of it. The
buffer is 4000 bytes at least and 32000 at most, in internal memory that DMA
reaches on every chip: about 4700 bytes on SPI at 40 MHz, about 19000 on QSPI
at 40 MHz. A slower clock takes a smaller buffer. DGX sets up its own hosts for
32000 bytes; on a host of the program the buffer is no longer than its
`max_transfer_sz`. A program that needs that memory more than the speed sets
the longest buffer itself:

```c
// the QSPI display of the JC4827W543 with a buffer of 8000 bytes instead of about 19000
const dgx_spi_options_t options = {.buffer_max = 8000};
dgx_bus_protocols_t *bus = dgx_qspi_init_with(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_21, GPIO_NUM_48, GPIO_NUM_40, GPIO_NUM_39,
                                              GPIO_NUM_47 /* sclk */, GPIO_NUM_45 /* cs */, 40 * 1000 * 1000, &options);
```

A shorter buffer sends pixels in more pieces. The buffer is never longer
than the limit, which may go below the 4000 bytes DGX takes at least; DGX
cuts it down to a multiple of 16 bytes.

A panel may take pixels at a clock its datasheet does not allow for setting
it up. Two more options of `dgx_spi_options_t` give the commands a clock of
their own, on SPI and QSPI alike; `clock_speed_hz` is then the clock of the
pixels:

```c
// a CO5300 set up at 40 MHz, its pixels sent at 80
const dgx_spi_options_t options = {.init_hz = 40 * 1000 * 1000};
dgx_bus_protocols_t *bus = dgx_qspi_init_with(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_12, GPIO_NUM_13, GPIO_NUM_14, GPIO_NUM_15,
                                              GPIO_NUM_11 /* sclk */, GPIO_NUM_10 /* cs */, 80 * 1000 * 1000, &options);
```

- `init_hz`: the commands that set the panel up go at this clock, whatever
  comes after them at `clock_speed_hz`. It holds for the drivers that set
  their panel up with a table for `dgx_lcd_init()`: all color panels on SPI
  and QSPI. Those of monochrome panels, of the SSD1322, SSD1680 and IT8951
  do not, and go at `clock_speed_hz`.
- `commands_at_init_hz`, with `init_hz`: the commands after the set-up go at
  it too, the windows, the turns and the brightness; only pixels go at
  `clock_speed_hz`. A window then takes as much longer as its commands take
  on the wire. On QSPI the command that comes with pixels is a part of their
  transfer and goes at their clock.

Both are rounded to a clock the host can make, and the log tells which; an
`init_hz` no lower than `clock_speed_hz` changes nothing. A bus of one clock
takes no time for the choice. A driver of a program's own that sets its panel
up without `dgx_lcd_init()` puts `bus->init_clock(bus, true)` and
`bus->init_clock(bus, false)` around its commands where the bus has that
member.

Two more members tell what the panel wants of the bus: `spi_mode`, the SPI
mode, 0 to 3, 0 for most panels, and `cs_high`, for a panel that listens
while its CS line is high, as an ST7920 does.

A virtual screen of the depth of the display, sent unturned with no overlay
layer, whose rows lie one after another in memory (its whole width, or a
single row), goes to an SPI or QSPI display straight from where it lies, by
DMA in pieces of the buffer, with nothing copied: from internal memory DMA
reaches, or from PSRAM on an ESP32-S2, S3 or P4 with ESP-IDF 5.5 or later
when DMA from PSRAM keeps up with the wire, up to 26.7 MHz on four lines. A
P4 under flash encryption, or with PSRAM ECC from ESP-IDF 6, takes pixels
from PSRAM so only from an address on 16 bytes. Anything else goes through
the halves of the buffer.

The bus tables of DGX and the init tables of the panel drivers are not
locked: create and dispose of backends and screens from one task.

The 8-bit parallel bus stands on the I80 driver of the `esp_lcd` component,
and that driver is two different ones. On an ESP32-S3 and an ESP32-P4 it can
send data alone. On an ESP32 and an ESP32-S2, where the bus is made of the
I2S peripheral, every transfer starts with a command byte. So on this bus a
command goes in one transfer with its data, and every block of pixels goes
with the command that writes memory: a block that continues a window has the
window set anew, to what is left of it. That is one or two short commands
more for every 4000 bytes of pixels, and the same code for both kinds of
chips. 12-bit pixels share bytes and cannot be cut so: on an ESP32 and an
ESP32-S2 only the first block of a window reaches the display, and the log
says once that the rest was dropped. 12 bits on this bus are for an
ESP32-S3 or an ESP32-P4.

[include/bus/dgx_dsi_driver.h](../include/bus/dgx_dsi_driver.h) has what a
driver of another DSI display is written with: `dgx_dsi_video_setup()` makes
the frame buffer from the size and the timing of the picture,
`dgx_dsi_video_start()` starts sending it after the commands of the display,
`dgx_dsi_orientation()` sets how the screen lies on the panel and
`dgx_dsi_screen_functions()` gives the screen its drawing functions, those
that write straight into the frame buffer among them; `dgx_dsi_data_lanes()`
is the number of data lanes the bus was made with. The window and the pixels go
through the bus as to any display, with the commands 0x2A, 0x2B and 0x2C of
the MIPI display command set. The bus answers those itself from
`dgx_dsi_video_start()` on; before it everything goes to the display, so a
controller that has registers of its own under those numbers gets them.
[src/drivers/jd9165.c](../src/drivers/jd9165.c) is such a driver in full.
`dgx_jd9165_init_with()` is `dgx_jd9165_init()` with a
`dgx_jd9165_options_t`: its `upside_down` is for a panel mounted upside
down on its board, as on the VIEWE UEP4S070, which the controller then
scans from the opposite corner. That turns the whole picture, once, when the
screen is made, and costs nothing; `dgx_screen_orientation()` turns what is
drawn next, in the frame buffer.

For a program [include/bus/dgx_dsi_esp32.h](../include/bus/dgx_dsi_esp32.h)
has `dgx_dsi_show()`, `dgx_dsi_counters()`, `dgx_dsi_frame_us()`,
`dgx_dsi_frame_ended()`, `dgx_dsi_tiles()`, and `dgx_dsi_bench()`,
`dgx_dsi_tune()`, `dgx_dsi_tuning()`, `dgx_dsi_advise()` and
`dgx_dsi_tuning_text()` with the structure `dgx_dsi_tuning_t`.

### Controlling a display

Declared in [include/dgx_screen.h](../include/dgx_screen.h). The same
calls work for every display; each driver answers through a table of its own,
and a call the display has no use for returns `ESP_ERR_NOT_SUPPORTED`.

| Function | Description |
| --- | --- |
| `dgx_screen_orientation(scr, dir_x, dir_y, swap_xy)` | Turn or mirror the picture: `dir_x` is `DgxScreenLeftRight` or `DgxScreenRightLeft`, `dir_y` is `DgxScreenTopBottom` or `DgxScreenBottomTop`, `swap_xy` swaps the axes. The width and height of the screen follow. A color display is not redrawn: turn it before drawing. See [Coordinates and orientation](#coordinates-and-orientation). |
| `dgx_screen_backlight(scr, on)` | The backlight line given to the constructor, high for on. `ESP_ERR_NOT_SUPPORTED` for a screen made with `GPIO_NUM_NC`. The line is only switched: a program that dims the backlight gives `GPIO_NUM_NC` and drives the line by its own PWM. |
| `dgx_screen_display(scr, on)` | The picture shown or not. The display keeps its memory and the screen takes drawing meanwhile. An OLED off lights no pixel, which is what saves it from burn-in. A TFT stops showing its memory and its backlight stays as it is. |
| `dgx_screen_brightness(scr, level)` | How bright an OLED is, 0 the dimmest it has, 255 the brightest; 0 is dim, not off. The range of an OLED is short: on a small SSD1306 the eye finds the full brightness, a dim picture and little between. |
| `dgx_screen_contrast(scr, level)` | How strongly the pixels of a monochrome liquid crystal are driven, 0 to 255; which level gives a clean picture depends on the module and on how warm it is. |
| `dgx_screen_refresh(scr)` | Put what is drawn on e-paper, which shows it only then. Returns once the picture is sent; the panel changes for seconds after that. |
| `dgx_screen_busy(scr)` | True while the panel is still changing; false for a display that has nothing to refresh. |
| `dgx_screen_wait(scr)` | Wait until the display has taken everything sent to it: before the memory the pixels came from is freed or changed, before timing, before another device of the same bus is used. Nothing to wait for on a virtual screen. |

Table 5. What each display does for the four calls; a dash is `ESP_ERR_NOT_SUPPORTED`.
The contrast is that of the ST7565R alone, 64 steps, and the refresh that of the SSD1680 and the IT8951.

| Display | Orientation | Backlight | Display on/off | Brightness |
| --- | --- | --- | --- | --- |
| ILI9341, ILI9342, ST7789, ST7796S, ST7735, GC9A01, GC9107, GC9B72, NV3041A, NV3007, ST77916, a panel of `dgx_panel_init()` | by the controller | the line | DISPON / DISPOFF | - |
| CO5300 | by the controller; the picture in memory is turned with it, nothing is sent; with `no_copy` the program draws the screen anew | - | DISPON / DISPOFF | the brightness of the panel, 256 steps |
| AXS15231B | in the memory of the screen, laid onto the panel as it is sent; nothing is sent at a turn; with `no_copy` the program draws the screen anew | the line | DISPON / DISPOFF | - |
| a window on the computer | as the panel | - | the window goes dark | - |
| SSD1351 | by the controller | - | yes | the master current, 16 steps |
| SSD1306, SSD1309, SH1106 | in the memory of the screen | - | yes | the contrast, doubled every 32 levels: 1 at level 0, 16 at 128, 255 at 255 |
| SSD1322 | in the memory of the screen | - | yes | the contrast, 256 steps; `dgx_ssd1322_brightness()` sets the master current |
| SSD1680 (e-paper) | yes | - | - | - |
| IT8951 (e-paper) | by the controller; with the axes swapped the picture is cleared | - | - | - |
| ST7565R | in the memory of the screen | the line | yes | - |
| ST7920 | in the memory of the screen | the line | yes | - |
| JD9165, JD9365, ST7701S (MIPI-DSI) | by the bus, in the frame buffer | the line | DISPON / DISPOFF beside the video | - |
| an RGB panel | by the bus, in the frame buffer | the line | - | - |
| a virtual screen | - | - | - | - |

```c
dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true); // landscape on a CYD
if (dgx_screen_brightness(scr, night ? 16 : 255) == ESP_ERR_NOT_SUPPORTED) {
    dgx_screen_backlight(scr, !night);                                     // not an OLED: its backlight then
}
```

What only one controller has keeps the name of its driver:
`dgx_ssd1322_grayscale()`, `dgx_ssd1322_display_mode()`,
`dgx_sh1106_column_offset()`, `dgx_st7565r_contrast()`,
`dgx_ssd1351_brightness()` and the like, see
[Supported panels](panels-en.md).

### Drawing inside a rectangle: the clip

Declared in [include/dgx_screen.h](../include/dgx_screen.h). A screen has a
clip, a rectangle outside which no drawing changes a pixel. A new screen has
the whole of itself as its clip.

| Function | Description |
| --- | --- |
| `dgx_screen_clip(scr, x, y, w, h)` | Only the pixels inside the rectangle change from now on. The rectangle is cut by the screen; one outside it, or one of no width or height, lets nothing be drawn. It takes the place of the clip before: to draw inside two rectangles, give the part they have in common. |
| `dgx_screen_unclip(scr)` | The whole screen again. |
| `dgx_screen_clip_get(scr, &x, &y, &w, &h)` | The clip as it is now, to give it back by `dgx_screen_clip()` later; `w` and `h` are 0 when nothing may be drawn. |

Every call that changes pixels of the screen keeps to it: figures, lines
and curves, text and handwriting, pictures and icons, transfers of virtual
screens onto it, the morphs, the gauge, `dgx_vscreen_copy()`. The
coordinates stay those of the screen. A figure, a picture or a transfer
that lies all outside the clip returns at once, and of a text only the
letters that reach into the clip are drawn. `dgx_scroll()` moves only what
of its rectangle lies inside the clip, as it moves only what lies on the
screen.

The clip cuts the area marked as changed as well, `dgx_screen_touch()`: what
a virtual screen sends to its display is no more than the clip. Sending is
not drawing, and the clip does not cut it: a virtual screen sends its whole
changed area, and so do the two halves of `dgx_vscreen_2h_init()`. A part of
a display sent again by a program, as after `dgx_overlay_take_dirty()`, is
sent by a transfer, and the clip cuts that as any other: unclip first. The
window calls of a screen itself, `set_area` and `write_area`, are not cut.

A turn of the screen, `dgx_screen_orientation()`, and a new size by
`dgx_vscreen_array_set()` give back the whole screen.

```c
int x, y, w, h;
dgx_screen_clip_get(scr, &x, &y, &w, &h); // the clip of whatever this label lies in
dgx_screen_clip(scr, 20, 40, 100, 16);    // the label inside it: give the common part of the two
dgx_font_draw(&ctx, 22, 52, "a text longer than its label");
dgx_screen_clip(scr, x, y, w, h);         // the clip as it was
```

### Flush control and batching

For a physical display that should not be updated after every primitive, draw
the complete image into a virtual screen in RAM and send it to the panel when
the frame is ready with `dgx_vscreen_to_screen()` (see
[Animation without flicker](../README.md#animation-without-flicker)). The virtual screen is the backbuffer; `in_progress` is not a
pixel buffer.

Some screens stage changes and commit them when `update_screen()` is called
(ST7920, SSD1306, SSD1309, SH1106, ST7565R, the two-head compositor). Every primitive marks
what it changed with `dgx_screen_touch()`; the screen keeps one pending dirty
rectangle. Outside a batch the rectangle is committed at once. Inside a batch
(`in_progress > 0`) rectangles are merged, and the outermost
`dgx_screen_batch_end()` commits their bounding box with a single
`update_screen()` call. One transfer of a larger area is usually cheaper than
several small ones: setting up a transfer costs more latency than the pixels
themselves. On drivers that transmit pixels immediately from `write_area()`,
the batch cannot buffer those transfers; use a virtual screen when the whole
frame must be composed before it is sent.

An e-paper panel (SSD1680) is the exception: its `update_screen()` does
nothing, for a change of the panel takes about 20 s. Drawing changes the
picture in RAM, and `dgx_ssd1680_refresh()` sends the whole of it and starts
the change; `dgx_ssd1680_busy()` is true until the panel is done. An IT8951 is
shown so too, by `dgx_it8951_refresh()`, which sends the rectangle that has changed.

Declared in [include/dgx_screen.h](../include/dgx_screen.h):

| API | Description |
| --- | --- |
| `dgx_screen_batch_begin(scr)` | Open a batch; batches nest. Returns the new depth. |
| `dgx_screen_batch_end(scr)` | Close a batch; the outermost one commits the pending dirty area. Returns the new depth. |
| `dgx_screen_touch(scr, left, right, top, bottom)` | Mark an area as changed (inclusive, cut by the clip of the screen). For code that writes pixels directly, e.g. into `v_array`. |
| `dgx_screen_flush(scr)` | Commit the pending dirty area now. |
| `dgx_screen_take_dirty(scr, &left, &top, &width, &height)` | Take the pending dirty area and clear it without committing; `false` when nothing has changed. For a virtual screen shown by parts: open a batch before anything is drawn and keep it open, see [Animation without flicker](../README.md#animation-without-flicker). |
| `dgx_screen_destroy(&scr)` | Destroy a screen allocated by a driver or virtual screen constructor. |

```c
dgx_screen_batch_begin(scr);
dgx_fill_rectangle(scr, x, y, w, h, bg);
dgx_draw_line(scr, x1, y1, x2, y2, fg);
dgx_font_draw(&text, x, y, "42");   // text: a dgx_font_context_t with scr, font and color
dgx_screen_batch_end(scr);   // one update_screen() for everything above
```

A virtual screen of `dgx_vscreen_init()` or `dgx_vscreen_from_array()` has an
`update_screen()` that does nothing. A program that shows such a screen itself
may give it one of its own, and keep what that needs in `user_data`, a
pointer that belongs to the program: DGX neither reads nor writes it, and it is
`NULL` when a screen is made. Then whatever draws on the screen, in batches of
its own or not, sends the changed area by itself:

```c
typedef struct {
    dgx_screen_t   *display;
    const uint16_t *lut;
} shown_t;

/* left, right, top, bottom: both ends inclusive */
static void show(dgx_screen_t *band, int left, int right, int top, int bottom)
{
    const shown_t *s = band->user_data;
    dgx_vscreen8_region_to_screen16(s->display, left, top, band, left, top, right - left + 1, bottom - top + 1, s->lut, 0);
}

static shown_t shown;
shown.display       = lcd;
shown.lut           = lut;
band->user_data     = &shown;
band->update_screen = show;
```

A screen of a driver sends its picture to the display by its `update_screen()`:
do not replace it there. `dgx_overlay_set()` takes over the `update_screen()`
of a layer and calls the one before it after its own work, so give yours
before that call.

The other way is to take the changed area when the program wants it, once a
frame, with `dgx_screen_take_dirty()`, as
[Animation without flicker](../README.md#animation-without-flicker) does. Then a batch
must stay open around all the drawing, including functions that open batches
of their own: any batch that closes at depth 0 passes the area to the
`update_screen()` that does nothing, and the area is lost. Open one batch
before anything is drawn and leave it open.

Guidelines:

- Most applications only need `dgx_screen_batch_begin()` and
  `dgx_screen_batch_end()` around a group of drawing calls, or nothing at all.
- Always pair every begin with one end; do not modify `in_progress` directly.
- If you write pixels behind the primitives' back, call `dgx_screen_touch()`
  for that area.
- A display on SPI or QSPI holds its host for the whole of a batch. Another
  device of that host is used before or after the batch, not inside it.

### A picture sent by bands

A program that can draw any part of its picture anew, one with a tree of
widgets or a list of figures, can send it by the calls of
[include/dgx_bands.h](../include/dgx_bands.h). It marks what has changed and
gets it back in pieces, each drawn whole in a small buffer in internal
memory. Nothing flickers, and no second picture is kept. The calls are the
same for every color display of 16 or 24 bits; what they give depends on how
its screen was made:

| Screen | What the bands give |
| --- | --- |
| CO5300 or AXS15231B with `no_copy` | no copy of the screen in memory; with `tear_free` and the TE line no torn frames, as long as a frame is drawn and sent between two scans: see [CO5300](co5300-en.md#without-a-copy-of-the-screen) and [Supported panels](panels-en.md) |
| DSI or RGB with two frame buffers | no torn frames, however long the drawing takes; it is done in internal memory |
| DSI or RGB with one frame buffer, RGB not on an ESP32-S31 | no torn frames, as long as a frame is drawn and copied in less than two scans, and no second frame buffer: see [One buffer and a picture sent by bands](dsi-usage-en.md#one-buffer-and-a-picture-sent-by-bands) for DSI and [One frame buffer and no tearing](rgb-display-en.md#one-frame-buffer-and-no-tearing) for RGB |
| SPI, QSPI | no flicker; the pieces go out as they are ready, and a moving picture may tear |

| API | Description |
| --- | --- |
| `dgx_bands_start(scr)` | Take the memory for the pieces: 16 rows of the longer side for each buffer, one, two on SPI and QSPI (20 KB for 320x240), three on a screen with `no_copy` and on a DSI display with one frame buffer (77 KB for 480x800); an AXS15231B with `no_copy` takes 16 rows of its shorter side, 30 KB in all. `ESP_ERR_NOT_SUPPORTED` for another depth, `ESP_ERR_NO_MEM`. |
| `dgx_bands_stop(scr)` | Give it back. `dgx_screen_destroy()` does it too. |
| `dgx_bands_mark(scr, x, y, w, h)` | A rectangle of the picture has changed. Any number of them before a frame. `ESP_ERR_INVALID_STATE` before `dgx_bands_start()`. |
| `dgx_bands_begin(scr)` | Begin a frame of what has been marked. `false` when nothing has. |
| `dgx_bands_next(scr, &band)` | Send the piece given before, and give the next one to draw: `band.scr` is a virtual screen of the depth of the display, `band.x`, `band.y`, `band.w` and `band.h` its place on the display. `false` when there is none left. |
| `dgx_bands_shown_us(scr)` | The time to draw the next frame for, on the clock of `esp_timer_get_time()`. Ask before the marks and move things to where they are at that time. On a screen with `no_copy` and `tear_free`, and on DSI and RGB with one frame buffer, it is when the panel will show the frame, evened out when some frames are seen for two scans, so that the steps of a movement stay alike; elsewhere it is the time now. |

```c
#include "dgx_bands.h"
#include "dgx_bits.h"
#include "dgx_colors.h"
#include "dgx_draw.h"

static int bar_x;

/* the whole picture, moved so that the piece begins at 0, 0; what lies past the piece is cut off */
static void draw_picture(const dgx_band_t *band)
{
    dgx_fill_rectangle(band->scr, 0, 0, band->w, band->h, DGX_BLACK(dgx_rgb_to_16));
    dgx_fill_rectangle(band->scr, bar_x - band->x, 40 - band->y, 60, 200, DGX_SKYBLUE(dgx_rgb_to_16));
    dgx_fill_circle(band->scr, 233 - band->x, 340 - band->y, 50, DGX_YELLOW(dgx_rgb_to_16));
}

/* after dgx_bands_start(scr), and with the whole screen marked and drawn once */
static void frame(dgx_screen_t *scr)
{
    /* 240 pixels a second: where the bar will be when the frame is seen */
    const int x = (int)(dgx_bands_shown_us(scr) * 240 / 1000000 % 406);
    dgx_bands_mark(scr, bar_x, 40, 60, 200); /* where it was */
    dgx_bands_mark(scr, x, 40, 60, 200);
    bar_x = x;
    if (!dgx_bands_begin(scr)) return;
    dgx_band_t band;
    while (dgx_bands_next(scr, &band)) draw_picture(&band);
}
```

- Fill every piece whole. It comes with what was drawn into its buffer
  earlier, not with what the display shows.
- Take a piece as it comes: DGX chooses its size and the order. On most
  displays it is a part of 16 rows, on a CO5300 or an AXS15231B with `no_copy`
  turned on its side a part of 16 columns.
- Mark both places of a figure that moves, the old and the new.
- After `dgx_screen_orientation()` the display keeps what it shows. Mark the
  whole screen and draw it.
- From `dgx_bands_begin()` to the last `dgx_bands_next()` draw into the pieces
  only: they are one batch of the display. Between two frames a program may
  draw on the display itself too. On a screen with `no_copy` that does
  nothing, and the log says so once.
- The [overlay layer](../include/dgx_overlay.h) of the screen is mixed into
  the pieces. Where it has changed is drawn anew without a mark: the program
  does not call `dgx_overlay_take_dirty()`.
- Take the pieces of a frame until `false` comes: the call after the last
  piece sends it.
- `dgx_screen_wait()` waits until the last piece is out.
- On a screen with `no_copy` and `tear_free` pieces that wait for their time are
  started by the task of `esp_timer`. A timer callback that runs for long makes them late.

### Snapshots of a screen

What a real device shows, taken off it (`dgx_snapshot.h`): the picture a
screen holds, as a `.dgxi` file of one picture of the depth of the screen,
which `tools/dgx_images.py png` turns into a PNG.

| Call | What it does |
| --- | --- |
| `dgx_screen_snapshot(scr, x, y, w, h, name, write, ctx)` | The rectangle (all the screen for a `w` or `h` of 0) as the bytes of a file, handed to `write(ctx, bytes, n)` a piece at a time, for a file system, a socket or a port; `write` returns false to stop. Nothing of the size of the picture is allocated. |
| `dgx_screen_snapshot_print(scr, x, y, w, h, name, out)` | The same written to the console, or to `out`, as lines of base64 between `DGXSNAP BEGIN <name>` and `DGXSNAP END <name> <length> <crc32>`. It gives a tick away every 4 KB, so a long snapshot over a slow console does not starve the idle task. |

```c
#include "dgx_snapshot.h"

dgx_screen_snapshot_print(frame, 0, 0, 0, 0, "dial", NULL);
```

```sh
python tools/dgx_snapshot.py /dev/ttyUSB0 --out shots/     # shots/dial.dgxi and shots/dial.png, the log passed through
python tools/dgx_snapshot.py --log saved.log --out shots/   # or the snapshots of a log saved by any terminal
```

Only a screen that can be read is taken: a virtual screen of any depth, a
display on MIPI-DSI, the CO5300 and the AXS15231B, which keep their picture
in memory. DGX does not read a display behind a bus: a program that draws on
one takes the snapshot of the virtual screen it composes its frames in. Lines
of the log of other tasks inside a snapshot are passed by; a snapshot spoiled
on its way, a character lost or a line cut by another message, is told by its
length and CRC and not written. At 115200 baud a screen of 320x240 of 16 bits
takes some 14 seconds; a USB console is much faster.

### A pack of files

Pictures, fonts, texts and scripts in one file, a romfs image, which lies in a
partition of the flash, in memory or on a card and is read in place
(`dgx_romfs.h`). The build makes it with
`dgx_romfs_create_partition_image()`, and `ROMFS <partition>` in
`dgx_image_need()`, `dgx_font_need()` and `dgx_tcl_need()` sends their files
there. The guide is [A pack of files in a partition](romfs-en.md).

| Call | What it does |
| --- | --- |
| `dgx_romfs_open_partition(label, &fs)` | Open the pack of a data partition of the flash by its label, and map it. If it cannot be mapped, the call still succeeds, with a warning in the log, and the files are read in pieces. A partition is opened once: a second opening shares the mapping of the first, see [What must stay in place](romfs-en.md#what-must-stay-in-place). On the computer it opens the file `<label>.romfs` of the directory `DGX_ROMFS_DIR` names. |
| `dgx_romfs_open_memory(data, size, &fs)` | Open a pack that lies in memory, at an address that is a multiple of its alignment, 16 by default. |
| `dgx_romfs_open_file(path, &fs)` | Open a pack that is a file, of an SD card for example. It is read by stdio and never mapped. |
| `dgx_romfs_open_source(&source, &fs)` | Open a pack of a `dgx_romfs_source_t`: its `size`, and either `mapped`, all of it in the address space, or `read(ctx, offset, buf, n)`, which reads a piece. |
| `dgx_romfs_close(&fs)` | Release the mapping or close the file. The pointers into the pack are not valid after it. |
| `dgx_romfs_find(&fs, path, &file)` | Find a file or a directory, `"texts/help.txt"`. `file.size` is its bytes, `file.is_dir` tells a directory. `ESP_ERR_NOT_FOUND` if there is none. |
| `dgx_romfs_data(&fs, &file)` | The bytes of a file where they lie, or `NULL` when the pack is not mapped. |
| `dgx_romfs_read(&fs, &file, offset, buf, n)` | Read `n` bytes of a file, of any source. Past the end of the file it reads nothing and returns `ESP_ERR_INVALID_SIZE`. |
| `dgx_romfs_dir(&fs, path, &dir)`, `dgx_romfs_next(&dir, &entry)` | List a directory: `entry.name`, `entry.size`, `entry.is_dir` and `entry.file`, for the two calls above. `ESP_ERR_NOT_FOUND` after the last entry. |
| `dgx_romfs_version(&fs)`, `dgx_romfs_volume(&fs)` | The version given by `VERSION` in CMake, `NULL` if there is none or the pack was written only in part, without the block after the image, and the name of the volume. |
| `dgx_romfs_verify(&fs)` | Read the whole pack and check its CRC32. A pack made by the build is whole only if this returns `ESP_OK`. `ESP_ERR_INVALID_CRC`: the pack is damaged. `ESP_ERR_NOT_SUPPORTED`: there is no CRC32, as the pack was not written to its end, or is an image of `genromfs`. |
| `dgx_romfs_size(&fs)` | The bytes of the pack, which `dgx_romfs_verify()` reads; 0 if it is not open. |
| `dgx_romfs_crc32(&fs, &crc)` | The CRC32 the pack carries, as it is written there: two whole packs of one size and one CRC32 are the same pack. `ESP_ERR_NOT_SUPPORTED` if it has none. |
| `dgx_romfs_program(&fs, &number)` | The name and the number of the program the pack is made for, given by `PROGRAM` in CMake, or `NULL` if it names none. The program compares them with its own, see [The program a pack is made for](romfs-en.md#the-program-a-pack-is-made-for). |
| `dgx_romfs_install(&pack, label, progress, ctx)` | Write an open pack, of a file for example, into the data partition of a label. The pack is checked whole before the old one is erased, and what is written is read back; `progress(ctx, done, total)`, or `NULL`, is told of the bytes. Close the old pack first. Its errors and what a loss of power leaves: [Updating the pack from the program](romfs-en.md#updating-the-pack-from-the-program). |
| `&dgx_tcl_romfs_pack_type` | From `dgx_tcl_romfs.h`: the type by which a program lends a pack to its Tcl scripts, `dgx_tcl_ref_add(&tcl, "&res", &dgx_tcl_romfs_pack_type, &res)`. The scripts read it by [the romfs commands](tcl-reference-en.md#the-romfs-commands). |

```c
#include "dgx_assets.h"
#include "dgx_image_file.h"
#include "dgx_romfs.h"

static dgx_romfs_t      res;
static dgx_image_file_t wifi;
dgx_romfs_file_t        file;
if (dgx_romfs_open_partition("res", &res) == ESP_OK && dgx_romfs_find(&res, DGX_ROMFS_wifi, &file) == ESP_OK)
    dgx_image_file_open(dgx_romfs_data(&res, &file), file.size, &wifi);
```

The pack stays open as long as anything taken from it is used.

## Drawing from several tasks

DGX has no task of its own and no lock of its own, and nothing in it is
global but its tables of the buses in use. All it keeps is in the objects a program makes: a screen with its
bus, a virtual screen, a morph, a writer of handwriting. So what may run at
the same time follows from what each object keeps between calls.

| Object | What it keeps between calls | What follows |
| --- | --- | --- |
| The screen of a display and its bus | the window being written and the place in it, in the controller or, for MIPI-DSI, in the bus; the one transfer buffer of the bus; transfers under way; how deep in batches the screen is and what is changed but not shown yet | one task at a time |
| A virtual screen | its pixels, how deep in batches it is, what is changed | one task writes it at a time; any number of virtual screens may be written at the same time |
| A font | nothing, it is read only | shared freely |
| A pack of files | nothing, it is read only; one opened as a file, the place in that file | in memory or in a partition, shared freely; of a file, one task at a time. Each task lists directories with a `dgx_romfs_dir_t` of its own |
| A morph, a glow renderer, a writer or a morph of handwriting | its own progress and memory | one task an object |
| Several displays | nothing on hosts of their own, the host when they share one | on separate hosts they do not hinder each other; on one SPI or QSPI host they take turns, and one is not drawn on inside a batch of the other; each takes one task at a time |

Why a screen takes one task at a time: a primitive is "set a window, then
send pixels into it", often in several pieces through the one buffer of the
bus. Two tasks that do it at once send their pixels into each other's
windows. Nothing guards against that, on any bus.

A program with several sources of pictures has two ways.

**One task draws, the others send it messages.** The task that owns the
display is the only one that calls DGX for it, so nothing is shared and
there is no mutex: a mutex guards data, and here no data has two owners. A
source sends what has changed, or a virtual screen it has drawn in, and
does not touch that screen until it is told the picture was taken. The
drawing task puts what came in the time of a frame into one batch and keeps
the pace of the display as any single drawing task does. This way also lets
a program keep clear of inversion of priorities: no source waits for another
source, only for the drawing task, so give that task a priority above the
tasks that prepare pictures. It is the way to choose when pictures are to
come evenly.

**Every task draws itself, under a mutex of the program.** It works as
well, and is less to write when each task has a part of the screen of its
own.

- Lock a batch, not a primitive. What is drawn between
  `dgx_screen_batch_begin()` and `dgx_screen_batch_end()` is shown
  together, so the mutex goes around the two. The depth of batches is kept
  by the screen, not by the task: two tasks that open batches on one screen
  without a mutex make one batch of them.
- Draw into a virtual screen without the lock, send it with the lock: each
  task has a virtual screen of its own and takes the mutex only for
  `dgx_vscreen_to_screen()`.
- A mutex, not a binary semaphore. A task of low priority that is put aside
  while it holds the lock keeps all the others waiting; a mutex of FreeRTOS
  raises its priority meanwhile, a semaphore does not.

In either way no drawing call may be made from an interrupt handler: they
wait for transfers.

What a drawing call may wait for, with the lock held if there is one:

| Bus | What a drawing call waits for |
| --- | --- |
| SPI, QSPI, I2C, 8-bit parallel | the transfer of the pixels, as long as the bus takes for them; on a shared SPI or QSPI host also the turn of the other device |
| MIPI-DSI, one frame buffer | nothing but a transfer or a fill by the hardware of the chip, when the piece is large |
| MIPI-DSI, two frame buffers | the same, and the display: the first drawing after a finished picture may wait until the display has taken it, up to a frame, 16 ms on the JD9165 panel |
| MIPI-DSI, behind the scan | the same as with one frame buffer, and the scan of the display to leave the rows, up to a frame |

What the DSI bus does for several tasks with two frame buffers, how evenly
pictures come by the two ways, as measured, and where DGX uses interrupts,
is in
[docs/dsi-usage-en.md](dsi-usage-en.md#several-tasks).

## Coordinates and orientation

Virtual screens use a single canonical layout:

- origin in the top-left, `x` going right, `y` going down;
- pixels stored row-major at offset `x + y * width`;
- `set_area` and `write_area` always use those canonical bounds and traverse
  left-to-right, top-to-bottom.

A display is turned by `dgx_screen_orientation(scr, dir_x, dir_y, swap_xy)`,
whatever its driver, see [Controlling a display](#controlling-a-display). A color
panel reprograms the scan direction of its controller, a monochrome one turns
the picture in the memory of its screen, a DSI display in its frame buffer.
Text rendering takes an explicit
`dgx_output_orientation_t`, which means you can draw rotated or mirrored text
on any screen without touching the framebuffer layout. Turned text is the
upright text turned around the top left corner of the pixel `x`, `y` it is
drawn at, so its letters keep their places along the line.
`dgx_output_orientation_make(dir_x, dir_y, swap_xy)` gives the turn of the
way a screen lies on a panel, and `dgx_output_orientation_xdir()`,
`dgx_output_orientation_ydir()` and `dgx_output_orientation_swap_xy()` give
the three back from a turn. Handwritten text is
the exception: it has no orientation parameter and is always written left to
right, see [Known gaps](#known-gaps).

The `dir_x`, `dir_y` and `swap_xy` fields on the screen struct are currently
*metadata* on virtual screens — they describe the screen but do not transform
framebuffer access. In practice, treat virtual screens as always stored in
their canonical layout.

## Build options

Everything is wired through Kconfig. Toggle only what you need, a driver
with its transport: see [Getting started](../README.md#getting-started).

| Option | Adds | Notes |
| --- | --- | --- |
| `CONFIG_DGX_ENABLE_SPI` | `bus/spi_esp32.c`, `bus/qspi_esp32.c`, `drivers/panel.c` | SPI and QSPI transports, and `dgx_panel_init()` |
| `CONFIG_DGX_ENABLE_I2C` | `bus/i2c_esp32.c` | I2C transport |
| `CONFIG_DGX_ENABLE_P8` | `bus/p8_esp32.c`, `drivers/panel.c` | 8-bit parallel (I80) transport, and `dgx_panel_init()`; chips that have it (ESP32, ESP32-S2, ESP32-S3, ESP32-P4) |
| `CONFIG_DGX_ENABLE_DSI` | `bus/dsi_esp32.c`, `bus/fb_area.c`, `bus/fb_tiles.c`, `bus/fb_flip.c` | MIPI-DSI transport; chips that have it (ESP32-P4) |
| `CONFIG_DGX_ENABLE_RGB` | `bus/rgb_esp32.c`, `bus/fb_area.c`, `bus/fb_tiles.c`, `bus/fb_flip.c`, `drivers/rgb_panel.c` | parallel RGB transport and `dgx_rgb_panel_init()`; chips that have it (ESP32-S3, ESP32-P4, ESP32-S31); a program that writes to the flash also sets `CONFIG_SPIRAM_XIP_FROM_PSRAM` of IDF |
| `CONFIG_DGX_RGB_BOUNCE_ROWS` | - | rows of the panel in each of the two bounce buffers of the RGB bus, 10 by default; an ESP32-S31 has none |
| `CONFIG_DGX_ENABLE_SPI_ST7735` | `drivers/st7735.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_SPI_ST7789` | `drivers/st7789.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_SPI_ST7796S` | `drivers/st7796s.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_SPI_GC9A01` | `drivers/gc9a01.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_GC9107` | `drivers/gc9107.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_GC9B72` | `drivers/gc9b72.c` | needs SPI |
| `CONFIG_DGX_ENABLE_SPI_ILI_9341` | `drivers/ili9341.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_ILI9342` | `drivers/ili9342.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_SSD1351` | `drivers/ssd1351.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_SSD1322` | `drivers/ssd1322.c` | needs SPI or P8; selects `VSCREEN` |
| `CONFIG_DGX_ENABLE_NV3041A` | `drivers/nv3041a.c` | needs SPI (its QSPI bus) |
| `CONFIG_DGX_ENABLE_NV3007` | `drivers/nv3007.c` | needs SPI or P8 |
| `CONFIG_DGX_ENABLE_ST77916` | `drivers/st77916.c` | needs SPI (its QSPI bus, or SPI for a panel of one data line) |
| `CONFIG_DGX_ENABLE_CO5300` | `drivers/co5300.c`, `bus/qspi_queue_esp32.c` | needs SPI (its QSPI bus); selects `VSCREEN` |
| `CONFIG_DGX_ENABLE_AXS15231B` | `drivers/axs15231b.c`, `bus/qspi_queue_esp32.c` | needs SPI (its QSPI bus); selects `VSCREEN` |
| `CONFIG_DGX_ENABLE_SSD1306` | `drivers/ssd1306.c` | needs SPI or I2C; selects `V_BW_SCREEN` |
| `CONFIG_DGX_ENABLE_SSD1309` | `drivers/ssd1309.c` | needs SPI or I2C; selects `V_BW_SCREEN` |
| `CONFIG_DGX_ENABLE_SH1106` | `drivers/sh1106.c` | needs SPI or I2C; selects `V_BW_SCREEN` |
| `CONFIG_DGX_ENABLE_ST7565R` | `drivers/st7565r.c` | needs SPI; selects `V_BW_SCREEN` |
| `CONFIG_DGX_ENABLE_ST7920` | `drivers/st7920.c` | needs SPI; selects `VSCREEN` |
| `CONFIG_DGX_ENABLE_SSD1680` | `drivers/ssd1680.c` | needs SPI |
| `CONFIG_DGX_ENABLE_IT8951` | `drivers/it8951.c` | needs SPI; selects `VSCREEN` |
| `CONFIG_DGX_ENABLE_JD9165` | `drivers/jd9165.c` | needs DSI |
| `CONFIG_DGX_ENABLE_JD9365` | `drivers/jd9365.c` | needs DSI |
| `CONFIG_DGX_ENABLE_ST7701` | `drivers/st7701.c` | needs DSI |
| `CONFIG_DGX_ENABLE_V_BW_SCREEN` | `vscreen/bw_screen.c` | 1-bit virtual screen |
| `CONFIG_DGX_ENABLE_VSCREEN` | `vscreen/vscreen.c`, `vscreen/transfer.c`, `vscreen/image.c`, `screen/bands.c` | color RAM-backed screen and the transfers; JPEG pictures and pictures sent by bands need it |
| `CONFIG_DGX_ENABLE_VSCREEN_2H` | `vscreen/vscreen_2h.c` | needs `VSCREEN` |
| `CONFIG_DGX_ENABLE_MORPH` | `morph/*.c` | dot morphing; selects `VSCREEN` |
| `CONFIG_DGX_DSI_PRIVATE_DMA2D` | nothing | DSI on chips with a 2D DMA: large pieces are moved past the processor through the private 2D DMA interface of IDF; on by default, an escape hatch for an IDF that no longer builds it |
| `CONFIG_DGX_DSI_INDEXED_BAND_KB` | nothing | DSI: the size of each of the two bands of internal RAM an 8-bit screen is made into on its way to the frame buffer, 64 KB by default; larger is faster, smaller ones are tried where there is no room. Bands of this size also carry a 16-bit picture turned and then mixed, and a scroll whose two places overlap |
| `CONFIG_DGX_HW_FONT_IN_IRAM` | nothing | ESP32 only: the code that lays out a handwritten text is kept in IRAM, 4.1 KB |
| `CONFIG_DGX_BEZIER_IN_IRAM` | nothing | ESP32 only: the code of the pen of Bezier curves is kept in IRAM, 10.3 KB, and 10.5 KB more for straight segments |
| `CONFIG_DGX_JPEG_TWO_CORES` | nothing | chips of two processors: `dgx_jpeg_draw()` decodes a picture of 32 MCUs seen or more on both, by a task of its own on the other processor for the time of the call; on by default. Off leaves the other processor to something else, as the radio |
| `CONFIG_DGX_JPEG_IN_IRAM` | nothing | ESP32-S3 with `DGX_JPEG_TWO_CORES`: the JPEG decoder is kept in IRAM, 11.5 KB of internal RAM; a picture decoded on both processors takes a sixth less time; on by default |

`CONFIG_DGX_HW_FONT_IN_IRAM` and `CONFIG_DGX_BEZIER_IN_IRAM` are for a handwritten text on an ESP32. There code
and the tables of a font are read from flash through one cache of two ways,
and the time of the same text changes from build to build with where the
linker has put the font. With the code in IRAM it does not. Text in bitmap
fonts needs no such option: its time did not depend on the place of the font,
see [What it costs in time](fonts-en.md#what-it-costs-in-time).
IRAM of an ESP32 is no part of the heap, but there are 128 KB of it and a
program with Wi-Fi leaves a few; see
[docs/pen-en.md](pen-en.md#the-flash-cache).

`dgx_lcd_init.c`, the drawing and font code, handwritten fonts included, and
everything in `src/fonts/` are always compiled. Fonts are picked up via a `file(GLOB)` on
`src/fonts/*.c`, so the linker keeps only the font objects your application
actually references. The glob is a configure dependency, so a font file added
or removed is picked up by the next build.

## Known gaps

A couple of practical limitations are worth knowing up front:

- **Pixel readback works only from RAM.** `get_pixel()` reads virtual screens,
  panels that draw into a virtual back screen first (ST7920, SSD1306,
  SSD1309, SH1106, ST7565R, SSD1322, SSD1680, IT8951) and a DSI display, whose frame buffer is memory of the chip
  (JD9165, JD9365, ST7701S) and an RGB display. Direct panels (ILI9341, ST7789, ...) return 0: many SPI modules
  have no MISO line at all, and where RAMRD works it is far too slow.
  A CO5300 or an AXS15231B made with `no_copy` keeps no picture and returns 0 too. If you
  need to read what you drew, draw into a `vscreen` and push it with
  `dgx_vscreen_to_screen()`. `dgx_screen_is_readable()` tells which of the two
  a screen is. `dgx_scroll()` reads the picture it moves; on a screen that is
  not read it moves only what the panel can scroll itself, an ILI9341 along
  its long side, an ST77916 along y of a screen upright.
- **The scroll of the panel is used on an ILI9341 and an ST77916 only.** ST7789, ST7735 and
  GC9A01 have the same two commands and take the same code, three lines of a
  driver each; they are not switched on. `dgx_scroll()` returns
  `ESP_ERR_NOT_SUPPORTED` there.

- **A picture through a table goes to a screen of 16 bits only.**
  `dgx_vscreen8_to_screen16()` and `dgx_vscreen8_region_to_screen16()`, and
  with them the mask `DGX_VSCREEN_MASK`, refuse a destination of other bits
  with an error in the log. A DSI display of 24 bits draws nothing so, and
  neither does a window on the computer made with `no_bus` of 24 bits, which
  stands for one: debug a mask in a window of 16 bits. The mixing itself has
  a way for 24 bits; the calls do not take them.

- **An alpha mixes in 32 steps at every depth.** `DGX_VSCREEN_ALPHA`, a mask
  and the overlay layer weigh the picture by 0 to 32 of 32, so a fade by
  many small steps has 33 different pictures at most. That is as fine as the
  colors of RGB565; on a large display of 24 bits a slow crossfade of a
  smooth gradient may show its steps. 256 steps for 24 bits are a candidate
  for later.

- **Virtual screens don't honor `dir_x`/`dir_y`/`swap_xy` for framebuffer
  access.** Those fields describe orientation metadata, but they do not
  rotate or mirror the stored pixel data. A virtual screen is turned where
  it is put on another screen: `DGX_VSCREEN_ORIENTED(o)` in the flags of the
  transfer.

- **Handwritten text goes left to right only.** There is no orientation
  parameter. A soft edge of the lines, `DGX_PEN_SOFT`, comes out on a virtual
  screen of 8 bits a pixel only; drawn straight to a display or into a screen
  of another depth, the lines are not antialiased. The direction has a plain
  reason: I have never written right to left or top to bottom
  myself, have no handwritten fonts of that kind and do not know such
  languages, so there was nothing to build it on. Send the virtual screen to
  the display turned, with `DGX_VSCREEN_ORIENTED(o)`, if you need the text
  turned.

- **The handwritten font knows Latin with German letters and Russian.** That
  is all `font0ss` has. Other alphabets are to be drawn in the
  [hw-fonts](https://github.com/jef-sure/hw-fonts) editor by those who need
  them; contributions are welcome.

- **A font of 2 or 4 bits a pixel is not fixed by hand.** The font editor
  and its patches work with one bit a pixel: the editor leaves such a font
  as it is, and `font2c` refuses a patch for it. A glyph that comes out
  wrong is fixed in a font of one bit, or by another size or face. See
  [Soft edges](fonts-en.md#soft-edges).

## Deprecated names

There are none. The names DGX 0.12 had deprecated are gone since 0.13;
[Names that went](changes-1.0-en.md#names-that-went) tells what to write
instead of each.

# DGX cookbook

[Русская версия](cookbook-ru.md)

Short answers to the small tasks that come up in almost every program with a
display: text set to the right or in the middle, a value that changes, a
button, a bar, the backlight, a picture that comes out wrong. The larger
features of DGX have their recipes in pages of their own, listed below, and
every call is in the [API reference](api-en.md). The code here is functions to
copy into a program as they are. The pictures were drawn by this code on a PC,
by
[docs/images/cookbook.c](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/images/cookbook.c).

## Recipes by topic

- [Text and fonts](cookbook-text-en.md): fonts made at build time, soft edges, scrolling.
- [Gauges, charts and shapes](cookbook-figures-en.md): a gauge, a pie chart, a graph, a chart with axes, shapes between pixels.
- [Pictures and sprites](cookbook-pictures-en.md): any size and angle, pixel art, sprites, icons, PNG, SVG and JPEG files, a pack in flash.
- [Palettes, fades and translucency](cookbook-effects-en.md): a palette, a crossfade, soft shapes, translucent buttons.
- [Handwriting and morphing](cookbook-handwriting-en.md): text written by strokes, words and symbols that turn into others.
- [Displays](cookbook-displays-en.md): a monochrome OLED, e-paper, MIPI-DSI, turning the screen, several tasks, LVGL.
- [An Arduino sketch](arduino-en.md), [an effect on the computer](host-window-en.md), [scripts in Tcl](tcl-en.md).
- In the README: [animation without flicker](../README.md#animation-without-flicker),
  [text in your own font](../README.md#text-in-your-own-font),
  [a dial with a needle](../README.md#a-dial-with-a-needle).

## Contents

- [Text](#text)
  - [Text set right or centered](#text-set-right-or-centered)
  - [Text in the middle of a box](#text-in-the-middle-of-a-box)
  - [A value that changes in place](#a-value-that-changes-in-place)
  - [Text wrapped to a width](#text-wrapped-to-a-width)
  - [The degree sign and other characters](#the-degree-sign-and-other-characters)
- [Controls](#controls)
  - [A button](#a-button)
  - [A progress bar](#a-progress-bar)
  - [A battery icon](#a-battery-icon)
  - [An icon of a PNG, in states](#an-icon-of-a-png-in-states)
  - [A picture turned by any angle](#a-picture-turned-by-any-angle)
  - [A photo fitted to the screen](#a-photo-fitted-to-the-screen)
- [The display](#the-display)
  - [Dim the backlight, turn it off when idle](#dim-the-backlight-turn-it-off-when-idle)
  - [Draw only inside a rectangle](#draw-only-inside-a-rectangle)
  - [Two displays](#two-displays)
  - [When the picture looks wrong](#when-the-picture-looks-wrong)
  - [When the board restarts while drawing](#when-the-board-restarts-while-drawing)
  - [When lines down a virtual screen are slow](#when-lines-down-a-virtual-screen-are-slow)
  - [A snapshot of the screen](#a-snapshot-of-the-screen)

## Text

`dgx_font_draw(ctx, x, y, str)` starts a text at `x` on its base line `y`
and returns how far it goes. `dgx_font_bounds(ctx, str, &top, &height)`
measures the same text without drawing it. It returns the same width, with
the scale counted, and gives the top of the highest letter above the base
line (a negative number) and the height of the letters. It takes only the
font and the scale from the context, so that context needs no screen. The
recipes of this part are built from these two calls.

### Text set right or centered

<img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/cookbook-align.png" width="320" alt="Left, Center and Right set at three vertical lines; In a box in the middle of a frame">

```c
/* The text ends at x. */
int text_right(const dgx_font_context_t *ctx, int x, int y, const char *str)
{
    return dgx_font_draw(ctx, x - dgx_font_bounds(ctx, str, NULL, NULL), y, str);
}

/* The middle of the text is at x. */
int text_center(const dgx_font_context_t *ctx, int x, int y, const char *str)
{
    return dgx_font_draw(ctx, x - dgx_font_bounds(ctx, str, NULL, NULL) / 2, y, str);
}
```

The width is the sum of the advances of the letters, the distance that
`dgx_font_draw()` moves along the line. For a value that changes, use a
field, see [A value that changes in place](#a-value-that-changes-in-place).

### Text in the middle of a box

```c
/* The text in the middle of a box, both ways, by its own letters. */
void text_in_box(const dgx_font_context_t *ctx, int x, int y, int w, int h, const char *str)
{
    int       top, height;
    const int width = dgx_font_bounds(ctx, str, &top, &height);
    dgx_font_draw(ctx, x + (w - width) / 2, y + (h - height) / 2 - top, str);
}
```

This centers the letters the text has, so "ace" and "Ady" end up at
different heights, each in the middle of its box. That is right for a
label. A text that changes, a clock or a reading, should keep its base line
still. For that, center the cell of the font, which is the same for every
text:

```c
/* The base line that puts the cell of the font in the middle of a box of height h at y. */
int base_line_in_box(const dgx_font_context_t *ctx, int y, int h)
{
    const int scale = ctx->scale ? ctx->scale : 1;
    const int top = ctx->font->y_offset_lowest * scale, bottom = ctx->font->y_bottom_max * scale;
    return y + (h - (bottom - top)) / 2 - top;
}
```

The cell runs from the highest top of any letter of the font to the lowest
bottom, accents and descenders included, so a text is near the middle of
the box rather than exactly in it, but its base line does not move.

### A value that changes in place

On a plain background, a field does the job. A text in a field paints the
whole field, so the new value replaces the old one in the same call,
however long either of them is. Give the field the color of the background:

```c
const dgx_font_context_t reading = {.scr = lcd, .font = font, .color = white, .bg = panel,
                                    .field = 100, .align = DGX_FONT_ALIGN_RIGHT};
char text[16];
snprintf(text, sizeof text, "%.1f", value);
dgx_font_draw(&reading, x, y, text); /* x is the left end of the field, y its base line */
```

On a display of 16 bits a pixel behind a bus, such as an ILI9341 or an
ST7789, the field goes out in one pass, every pixel of it once, so the value
does not blink. In a clock, the digits of most fonts all have the same
advance, so the colons stay in place.

A field paints its whole width. On a picture or a gradient it would leave a
box of `bg`, and with a shadow drawn by a second call, the field of the text
would paint over the shadow. There, draw the value into a small virtual
screen: first the piece of the background it covers, then the text, and
then send the piece to the display.

<img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/cookbook-value.png" width="320" alt="23.5°C with a shadow on a gradient from navy to copper">

```c
static dgx_screen_t *piece; /* dgx_vscreen_init(180, 50, 16, DgxScreenRGB), made once */

/* The value at x, y of the display, its right end at the right end of the piece, with a shadow. */
static void show_temperature(dgx_screen_t *lcd, int x, int y, const char *text)
{
    draw_background(piece, x, y);
    const dgx_font_context_t shadow = {.scr = piece, .font = &dgx_font_temperature, .color = DGX_BLACK(dgx_rgb_to_16)};
    const dgx_font_context_t ink    = {.scr = piece, .font = &dgx_font_temperature, .color = DGX_WHITE(dgx_rgb_to_16)};
    const int                base   = base_line_in_box(&ink, 0, piece->height);
    text_right(&shadow, piece->width, base + 2, text);
    text_right(&ink, piece->width - 2, base, text);
    dgx_vscreen_to_screen(lcd, x, y, piece, 0);
}
```

`draw_background()` is the program's own: it draws into a screen the
background of the display as it lies starting at `x`, `y`. For a gradient
across the display, it is the same gradient moved up by `y`, `LCD_HEIGHT`
being the height of the display, and with 0, 0 it draws the whole
background:

```c
/* The background of the screen, a gradient from navy at its top to copper at its bottom, as it lies at x, y. */
static void draw_background(dgx_screen_t *piece, int x, int y)
{
    const dgx_round_rectangle_t r = {
        .w     = piece->width * DGX_SUBPIXEL,
        .h     = piece->height * DGX_SUBPIXEL,
        .paint = {.color  = DGX_NAVY(dgx_rgb_to_16),
                  .color2 = DGX_COPPER(dgx_rgb_to_16),
                  .gy     = {-y * DGX_SUBPIXEL, (LCD_HEIGHT - y) * DGX_SUBPIXEL},
                  .flags  = DGX_PAINT_LINEAR}};
    (void)x;
    dgx_fill_round_rectangle_with(piece, &r);
}
```

The display gets every pixel of the piece once, so nothing blinks there
either. A virtual screen can be read, so the soft edges of a font of 4 bits
a pixel mix with the gradient under them. The piece takes width x height x
2 bytes, 18000 for this one. The font with the degree sign is made at
build time, see [The degree sign and other characters](#the-degree-sign-and-other-characters).

### Text wrapped to a width

<img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/cookbook-wrap.png" width="230" alt="A weather forecast broken into five lines in a frame">

```c
/*
 * Draws str in lines no wider than w, breaking at spaces and at '\n'; the first base line is y.
 * Returns the base line after the last line. A word wider than w stands on a line of its own.
 */
int text_wrapped(const dgx_font_context_t *ctx, int x, int y, int w, const char *str)
{
    const int step = ctx->font->y_advance * (ctx->scale ? ctx->scale : 1);
    char      line[128];
    for (;;) {
        while (*str == ' ') ++str;
        if (*str == 0) return y;
        size_t end = 0; /* the line is str[0..end) */
        while (str[end] && str[end] != '\n') {
            size_t next = end;
            while (str[next] == ' ') ++next;
            if (str[next] == 0 || str[next] == '\n') break; /* only spaces to the end of the line */
            while (str[next] && str[next] != ' ' && str[next] != '\n') ++next;
            if (next >= sizeof line) break;
            memcpy(line, str, next);
            line[next] = 0;
            if (end > 0 && dgx_font_bounds(ctx, line, NULL, NULL) > w) break;
            end = next;
        }
        if (end == 0 && *str != '\n') { /* a word longer than the buffer: as much of it as fits */
            end = sizeof line - 1;
            while ((str[end] & 0xC0) == 0x80) --end; /* not in the middle of a character */
        }
        memcpy(line, str, end);
        line[end] = 0;
        dgx_font_draw(ctx, x, y, line);
        y += step;
        str += end;
        while (*str == ' ') ++str;
        if (*str == '\n') ++str;
    }
}
```

The lines step by `y_advance` of the font, the distance from one base line
to the next. A line is measured whole each time a word is added to it, so
the breaks are right for any font. A line holds up to 127 bytes; for a wider
screen, make `line` longer. To keep the text inside a box of a given height,
put the call inside a clip, see [Draw only inside a rectangle](#draw-only-inside-a-rectangle).

### The degree sign and other characters

DGX takes text in UTF-8, so `"23.5°C"` in the source works as it is, if
the font has the character. A character the font lacks is drawn as
nothing, and leaves a gap. Whether a font has one:
`dgx_font_glyph(font, 0xB0, NULL) != NULL`.

Of the fonts that come with DGX, `DroidSansRegular9`,
`LiberationSansRegular12`, `TerminusTTFMedium12`, `CozetteRegular13` and
`IBMCGALight8x16Light8x1616` have the degree sign, Latin-1 and Cyrillic.
`DejaVuSansBook32`, `IBMPlexMonoMedium28`, `NotoMonoRegular28` and
`GLCD5x7` have ASCII only. A font made at build time gets exactly the
characters it is asked for, so ask for the degree sign with the rest:

```cmake
# main/CMakeLists.txt, after idf_component_register()
dgx_font_need(temperature SIZE 32px POSTSCRIPT DejaVuSans BITS 4 LETTERS "0123456789.,-+°C")
```

`#include "dgx_fonts.h"` then gives `dgx_font_temperature`. Fonts made at
build time are described in [fonts-en.md](fonts-en.md).

## Controls

DGX draws, but it does not read a touch panel or buttons. The program reads
them, with a driver for its touch controller for example, and draws again
what has changed.

### A button

<img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/cookbook-button.png" width="320" alt="A dark blue button Start, and the same button pressed, orange">

```c
void button(dgx_screen_t *scr, const dgx_font_t *font, int x, int y, int w, int h, const char *label, bool pressed)
{
    const uint32_t face = pressed ? DGX_ORANGE(dgx_rgb_to_16) : DGX_MIDNIGHTBLUE(dgx_rgb_to_16);
    const uint32_t ink  = pressed ? DGX_BLACK(dgx_rgb_to_16) : DGX_WHITE(dgx_rgb_to_16);
    dgx_fill_round_rectangle(scr, x, y, w, h, h / 4, face);
    dgx_draw_round_rectangle(scr, x, y, w, h, h / 4, ink);
    const dgx_font_context_t text = {.scr = scr, .font = font, .color = ink, .bg = face, .flags = DGX_FONT_BG};
    text_in_box(&text, x, y, w, h, label);
}

bool button_hit(int x, int y, int w, int h, int touch_x, int touch_y)
{
    return touch_x >= x && touch_x < x + w && touch_y >= y && touch_y < y + h;
}
```

Draw the button with `pressed` true while it is touched, and false once
it is released. `DGX_FONT_BG` mixes the soft edges of a font of 2 or 4
bits a pixel with the face of the button, so the label looks the same on a
display that cannot be read. The colors are made for a screen of 16 bits
a pixel; for another depth, make them with its `dgx_rgb_to_*()`.

### A progress bar

<img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/cookbook-bars.png" width="320" alt="A bar filled to 70% with 70% beside it; batteries charged to 90, 45 and 10">

```c
/* A bar of w x h at x, y, done to `percent`: every pixel written once, so it does not blink. */
void progress_bar(dgx_screen_t *scr, int x, int y, int w, int h, int percent, uint32_t done, uint32_t rest)
{
    const int inner = w - 4, filled = inner * percent / 100;
    dgx_draw_rectangle(scr, x, y, w, h, done);
    dgx_draw_rectangle(scr, x + 1, y + 1, w - 2, h - 2, rest);
    dgx_fill_rectangle(scr, x + 2, y + 2, filled, h - 4, done);
    dgx_fill_rectangle(scr, x + 2 + filled, y + 2, inner - filled, h - 4, rest);
}
```

The frame, the gap inside it, the done part and the rest do not overlap, so
the bar can be drawn again at every step. The number beside it goes in a
field, which takes away the old number:

```c
const dgx_font_context_t percent = {.scr = lcd, .font = font, .color = white, .bg = black,
                                    .field = 50, .align = DGX_FONT_ALIGN_RIGHT};
snprintf(text, sizeof text, "%d%%", p);
dgx_font_draw(&percent, 250, 33, text);
```

### A battery icon

```c
/* A battery of w x h at x, y, its charge `level` 0 to 100, on a background of the color `back`. */
void battery(dgx_screen_t *scr, int x, int y, int w, int h, int level, uint32_t back)
{
    const uint32_t frame  = DGX_WHITE(dgx_rgb_to_16);
    const uint32_t charge = level < 20   ? DGX_RED(dgx_rgb_to_16)
                            : level < 50 ? DGX_YELLOW(dgx_rgb_to_16)
                                         : DGX_LIMEGREEN(dgx_rgb_to_16);
    const int      tip = w / 10 > 2 ? w / 10 : 2, body = w - tip;
    const int      inner = body - 6, filled = inner * level / 100;
    dgx_draw_round_rectangle(scr, x, y, body, h, 3, frame);
    dgx_fill_rectangle(scr, x + body, y + h / 3, tip, h - 2 * (h / 3), frame);
    dgx_fill_rectangle(scr, x + 3, y + 3, filled, h - 6, charge);
    dgx_fill_rectangle(scr, x + 3 + filled, y + 3, inner - filled, h - 6, back);
}
```

The charge is green above half, yellow below it and red below a fifth. As
the bar does, the icon writes the charged and the empty part separately, so
it can be drawn again over itself.

### An icon of a PNG, in states

The states of an icon drawn in an image editor, each a PNG with a
transparent background, become one set of masks when the program is built:
each pixel keeps how much the icon covers it, so its edges stay soft.

```cmake
# in CMakeLists.txt of the program
dgx_image_need(wifi PNG art/wifi0.png art/wifi1.png art/wifi2.png art/wifi3.png BITS 4 MASK)
```

```c
#include "dgx_assets.h"
#include "dgx_image_file.h"

/* The Wi-Fi icon of `bars` at x, y, in `ink` on `back`: a picture of the set wifi, drawn whole so that it does not blink. */
void wifi_icon(dgx_screen_t *scr, int x, int y, int bars, uint32_t ink, uint32_t back)
{
    static dgx_image_file_t file;
    if (!file.bytes && dgx_image_file_open(dgx_asset_wifi, dgx_asset_wifi_size, &file) != ESP_OK) return;
    dgx_image_t icon;
    if (dgx_image_file_image(&file, (unsigned)bars, &icon) != ESP_OK) return;
    dgx_image_blit(scr, x, y, &icon,
                   &(dgx_image_blit_t){.flags = DGX_IMAGE_SILHOUETTE | DGX_IMAGE_SOFT | DGX_IMAGE_OPAQUE, .color = ink, .bg = back});
}
```

The icon is drawn in `ink`, its edges mixed with `back`: with
`DGX_IMAGE_OPAQUE` every pixel of its box is written once, so a new state
drawn over the old one does not blink, on a display behind a bus too. The pictures
stay in flash, and the icon can be drawn on a display of any depth. A
picture in many colors, the depth of a set, the colors of a PNG reduced:
[Pictures from PNG files](pictures-en.md).

### A picture turned by any angle

<img src="https://raw.githubusercontent.com/jef-sure/esp32-component-dgx/main/docs/images/cookbook-turned.png" width="330" alt="Three dials, their red needles turned to 30, 135 and 250 degrees">

A needle of a dial, a compass arrow, a sprite that turns: the texture quad
turns a picture by any angle, mixing its edges and the transparent places of
its PNG. Order the picture at 16 bits, its origin the point it turns around:

```cmake
dgx_image_need(needle PNG art/needle.png BITS 16 ORIGIN 12 60)
```

```c
#include <math.h>
#include "dgx_draw.h"
#include "dgx_image_file.h"
#include "dgx_vscreen.h"

/* A picture of 16 bits of a file made ready to be turned: a texture over its pixels and its plane, made once. */
typedef struct {
    dgx_screen_t *texture, *opacity;
    float         ox, oy; /* the centre of its origin */
} turnable_t;

bool turnable_init(turnable_t *t, const dgx_image_file_t *file, unsigned index)
{
    dgx_image_file_picture_t p;
    if (file->bits != 16 || dgx_image_file_picture(file, index, &p) != ESP_OK) return false;
    t->texture = dgx_vscreen_from_array((void *)p.pixels, p.width, p.height, 16, DgxScreenRGB);
    t->opacity = p.alpha ? dgx_vscreen_from_array((void *)p.alpha, p.width, p.height, 8, DgxScreenRGB) : NULL;
    t->ox = p.origin_x + 0.5f, t->oy = p.origin_y + 0.5f;
    return t->texture != NULL;
}

/* The picture turned clockwise by `degrees` around its origin and `scale` times larger, the origin at the centre of
   pixel x, y; its edges soft, mixed with `paper` on a screen that cannot be read. */
esp_err_t turnable_draw(dgx_screen_t *scr, const turnable_t *t, float x, float y, float degrees, float scale, uint32_t paper)
{
    const float a = degrees * 3.14159265f / 180.0f, c = cosf(a) * scale, s = sinf(a) * scale;
    const int   w = t->texture->width, h = t->texture->height;
    const float u[4] = {0, (float)w, (float)w, 0}, v[4] = {0, 0, (float)h, (float)h};
    dgx_texture_quad_t q = {.texture = t->texture, .tw = w, .th = h, .alpha_map = t->opacity, .paper = paper,
                            .flags = DGX_TEXTURE_BILINEAR | DGX_TEXTURE_SOFT | (dgx_screen_is_readable(scr) ? 0u : DGX_TEXTURE_PAPER)};
    for (int i = 0; i < 4; ++i) {
        const float du = u[i] - t->ox, dv = v[i] - t->oy;
        q.x[i] = (int)lroundf((x + 0.5f + du * c - dv * s) * DGX_SUBPIXEL);
        q.y[i] = (int)lroundf((y + 0.5f + du * s + dv * c) * DGX_SUBPIXEL);
    }
    return dgx_draw_texture_quad_with(scr, &q);
}
```

```c
static turnable_t needle; /* once */
dgx_image_file_t  file;
dgx_image_file_open(dgx_asset_needle, dgx_asset_needle_size, &file);
turnable_init(&needle, &file, 0);

/* every frame: the face, the needle at its angle, and the frame sent whole, so nothing blinks */
dgx_vscreen_to_screen(frame, 0, 0, face, 0);
turnable_draw(frame, &needle, 99.5f, 99.5f, degrees, 1.0f, back);
dgx_vscreen_to_screen(lcd, x0, y0, frame, 0);
```

The textures are virtual screens over the bytes of the file in flash, and
nothing is copied. The quad draws on a screen of 16 bits. Where the screen
can be read, a virtual screen or a display on MIPI-DSI, the edges are mixed
with what lies under them; a display behind a bus is not read, and they are
mixed with `paper`, which is enough over a plain background. Over a picture,
draw into a virtual screen and send it, as above. On a CYD a frame of
200x200 takes 22.5 ms, most of it the wire at 40 MHz; to go faster, send only
the box the needle sweeps.

### A photo fitted to the screen

```c
#include "dgx_jpeg.h"

/*
 * A JPEG in memory as large as the screen takes it, in its middle: made 1, 2, 4 or 8 times smaller as it is
 * decoded, the rest of the screen painted. In one batch, so a display that shows its memory shows it whole.
 */
esp_err_t photo_fitted(dgx_screen_t *scr, const void *data, size_t size, uint32_t paper)
{
    dgx_jpeg_t jpeg = {.data = data, .size = size, .reduce = 1};
    int        w = 0, h = 0;
    esp_err_t  rc = dgx_jpeg_size(&jpeg, &w, &h);
    if (rc != ESP_OK) return rc; /* not a JPEG, or a progressive one */
    while (jpeg.reduce < 8 && (w / jpeg.reduce > scr->width || h / jpeg.reduce > scr->height)) jpeg.reduce *= 2;
    const int pw = w / jpeg.reduce, ph = h / jpeg.reduce;
    const int x = (scr->width - pw) / 2, y = (scr->height - ph) / 2;
    dgx_screen_batch_begin(scr);
    dgx_fill_rectangle(scr, 0, 0, scr->width, y, paper);                                /* above */
    dgx_fill_rectangle(scr, 0, y + ph, scr->width, scr->height - y - ph, paper);        /* below */
    dgx_fill_rectangle(scr, 0, y, x, ph, paper);                                        /* left */
    dgx_fill_rectangle(scr, x + pw, y, scr->width - x - pw, ph, paper);                 /* right */
    rc = dgx_jpeg_draw(scr, x, y, &jpeg, 0);
    dgx_screen_batch_end(scr);
    return rc;
}
```

A picture larger than the screen even eight times smaller has its middle
on the screen, the rest cut off. A picture read from a file is measured the
same way, by a `dgx_jpeg_t` with `read`; the file is then read again from
its start, `rewind()`, before it is drawn, as measuring has read its
header. JPEG pictures need `CONFIG_DGX_ENABLE_VSCREEN`; the rest about
them: [JPEG pictures](api-en.md#jpeg-pictures).

## The display

### Dim the backlight, turn it off when idle

`dgx_screen_backlight()` turns the backlight line on and off, nothing more.
For anything in between, drive the line with the LEDC PWM of ESP-IDF, and
give the constructor of the display `GPIO_NUM_NC` for its backlight:

```c
#include "driver/ledc.h"
#include "esp_timer.h"

/* The backlight line by PWM; the constructor of the display gets GPIO_NUM_NC in its place. */
void backlight_init(gpio_num_t pin)
{
    const ledc_timer_config_t timer = {.speed_mode      = LEDC_LOW_SPEED_MODE,
                                       .duty_resolution = LEDC_TIMER_8_BIT,
                                       .timer_num       = LEDC_TIMER_0,
                                       .freq_hz         = 5000,
                                       .clk_cfg         = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    const ledc_channel_config_t channel = {
        .gpio_num = pin, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 255};
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
    ESP_ERROR_CHECK(ledc_fade_func_install(0));
}

/* The brightness, 0 dark to 255 full, reached in `ms` milliseconds. */
void backlight_fade(int level, int ms)
{
    ledc_set_fade_time_and_start(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, level, ms, LEDC_FADE_NO_WAIT);
}

/* Called from the main loop: dim after 30 s without input, dark after 60 s, full again at once. */
void screen_saver(int64_t last_input_us)
{
    static int    shown  = 255;
    const int64_t idle_s = (esp_timer_get_time() - last_input_us) / 1000000;
    const int     level  = idle_s < 30 ? 255 : idle_s < 60 ? 24 : 0;
    if (level == shown) return;
    backlight_fade(level, level > shown ? 100 : 1500);
    shown = level;
}
```

The program keeps the time of the last touch or press, from
`esp_timer_get_time()`. A module whose backlight is on when its line is
low takes `.flags.output_invert = 1` in the channel.

An OLED has no backlight. It has a brightness of its own, and with the picture off it
lights no pixel, which also keeps it from burning in. Its controller keeps
the picture, which comes back with `dgx_screen_display(oled, true)`:

```c
/* An OLED has no backlight: its own brightness, and the picture off. */
void oled_saver(dgx_screen_t *oled, int64_t last_input_us)
{
    const int64_t idle_s = (esp_timer_get_time() - last_input_us) / 1000000;
    dgx_screen_brightness(oled, idle_s < 30 ? 255 : 0);
    dgx_screen_display(oled, idle_s < 60);
}
```

### Draw only inside a rectangle

```c
dgx_screen_clip(lcd, 20, 40, 200, 100); /* drawing changes only this rectangle */
draw_graph(lcd);                        /* a line that runs past it is cut at its edges */
dgx_screen_unclip(lcd);
```

The clip holds for every call that changes pixels: figures, text, pictures.
The coordinates stay those of the screen. A new clip replaces the old one;
to draw inside both, give their common part. A function that draws in a box
of its own and leaves the clip as it found it:

```c
int cx, cy, cw, ch;
dgx_screen_clip_get(lcd, &cx, &cy, &cw, &ch);
dgx_screen_clip(lcd, x, y, w, h);
/* ... the drawing of the box ... */
dgx_screen_clip(lcd, cx, cy, cw, ch);
```

### Two displays

A screen of DGX keeps all its state in itself, so two displays are two
screens, drawn independently. On an ESP32 or an ESP32-S3, each can have an
SPI host of its own:

```c
dgx_bus_protocols_t *bus_l = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_13, GPIO_NUM_NC, GPIO_NUM_14, GPIO_NUM_15, GPIO_NUM_2, 40000000);
dgx_bus_protocols_t *bus_r = dgx_spi_init(SPI3_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_23, GPIO_NUM_NC, GPIO_NUM_18, GPIO_NUM_5, GPIO_NUM_16, 40000000);
```

A chip with one SPI host for displays, such as an ESP32-C3 or C6, takes both
on it: the same MOSI and SCLK pins, and a CS and a DC for each display:

```c
dgx_bus_protocols_t *bus_l = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_7, GPIO_NUM_NC, GPIO_NUM_6, GPIO_NUM_10, GPIO_NUM_3, 40000000);
dgx_bus_protocols_t *bus_r = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_7, GPIO_NUM_NC, GPIO_NUM_6, GPIO_NUM_1, GPIO_NUM_2, 40000000);
```

Then a screen on each bus. If both displays are wired to one reset line,
give it to the first constructor only. The second gets `GPIO_NUM_NC`, so
it does not reset the first after that one has been set up:

```c
left  = dgx_st7789_init(bus_l, GPIO_NUM_4, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_ST7789_240X240);
right = dgx_st7789_init(bus_r, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_ST7789_240X240);
```

To draw on two displays side by side as one wide screen, use
`dgx_vscreen_2h_init(left, right)` from `drivers/vscreen_2h.h`, with
`CONFIG_DGX_ENABLE_VSCREEN_2H`. It sends what is drawn on it to the one
display or the other, by x. Who owns a shared bus, and other devices on
it: [Bus backends](api-en.md#bus-backends).

### When the picture looks wrong

Table 1. What a wrong picture usually means, and what to change.

| What the display shows | What to change |
| --- | --- |
| Red and blue are swapped | The color order: `DgxScreenBGR` in place of `DgxScreenRGB` in the constructor, or back. |
| A negative: black is white, every color inverted | The module needs its colors inverted, or not. See [A panel of your own module](panels-en.md#a-panel-of-your-own-module), where a module that needs them inverted gets INVON. |
| The picture is shifted, with noise along two edges | The panel lies elsewhere in the memory of the controller: take the resolution of the driver for this panel, such as `DGX_ST7789_135X240` or `DGX_ST7735_80X160`, or describe the module in a panel of your own with its `x_offset` and `y_offset`. |
| A 1.3" OLED sold as an SSD1306 shows garbage in the top eight rows and nothing below | It is an SH1106: `dgx_sh1106_init()`. |
| Mirrored, upside down or turned | `dgx_screen_orientation()`, see [Rotate the screen](cookbook-displays-en.md#rotate-the-screen). |
| Stripes, shifted lines or stray pixels, more of them at a high clock | A lower SPI clock, 20 MHz in place of 40, and shorter wires. |
| Nothing at all, or a white screen | The wiring of CS, DC and RESET, and the backlight. A constructor that fails logs an error and returns NULL. |

The drivers and their options are in [panels-en.md](panels-en.md).

### When the board restarts while drawing

The board restarts with `***ERROR*** A stack overflow in task main has been
detected`, or with a panic in a drawing call: the task that draws has run out
of stack. ESP-IDF gives `app_main` 3.5 KB by default, and the deeper calls of
DGX, such as the soft pen and shapes with soft edges, together with the
program's own calls, can use it up. Every example gives `app_main` 8 KB in its
`sdkconfig.defaults`:

```
CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192
```

A task of your own gets 8 KB when it is created,
`xTaskCreate(draw, "draw", 8192, NULL, 5, NULL)`: ESP-IDF counts the stack in
bytes. Under Arduino, `setup()` and `loop()` run in a task whose stack is
`CONFIG_ARDUINO_LOOP_STACK_SIZE`, 8 KB by default. The least stack a task has
had left, in bytes, is what `uxTaskGetStackHighWaterMark(NULL)` returns, called
in that task after it has drawn everything once.

### When lines down a virtual screen are slow

On an ESP32-P4 a virtual screen in PSRAM may draw what goes down its rows
many times slower than a screen a few pixels wider does: lines down the
screen, outlines, hatching. The length of a row in bytes decides it. When it
is a multiple of 256, the pixels of a column fall into few places of the
cache, and the cache holds only some rows of a column: 512 at rows of 1280
bytes, 128 at 1024, 64 at 2048, with the second-level cache of 128 KB the
chip has by default. In a screen of more rows a line down the screen costs
about 1 us a pixel instead of 0.05. DGX says so in the log when it makes such
a screen, and names a width without the trouble:

```
W (1040) DGX V-Screen: a screen of 1024x600 at 8 bits in PSRAM has rows of 1024 bytes: the cache holds 128 rows of a column, and a line down the screen costs about 1 us a pixel. Make it 1040 wide, clip it to 1024 and send that region: see docs/cookbook-en.md, "When lines down a virtual screen are slow"
```

The screen is made that wide, a clip keeps drawing out of the added columns,
and the picture goes to the display as a region:

```c
/* a picture of 1024x600 at 8 bits in a screen 16 columns wider */
dgx_screen_t *picture = dgx_vscreen_init(1040, 600, 8, DgxScreenRGB);
dgx_screen_clip(picture, 0, 0, 1024, 600);
/* ... drawing, as into a screen of 1024x600 ... */
dgx_vscreen8_region_to_screen16(lcd, 0, 0, picture, 0, 0, 1024, 600, colors, 0);
```

A 16-bit screen goes by `dgx_vscreen_region_to_screen()` the same way.
`picture->width` is 1040: code that places things by the width of the screen
takes the width of the picture, and code that sets a clip of its own puts
this one back afterwards, not `dgx_screen_unclip()`. The 16 columns take
9.6 KB of PSRAM.

On a JC8012P4A1C the lines along the axes of the PDQ graphics test over
1024x600 at 8 bits take 125 ms in a screen 1024 wide and 11 ms in one 1040
wide; over 1280x800, 199 ms at 1280 and 14 ms at 1288. The whole test in
memory, on that board turned to 1280x800, takes 1.96 s instead of 2.71. The
measurements are in [benchmarks-en.md](benchmarks-en.md#the-same-board-turned).

The line comes on an ESP32-P4 only, where this was measured, and only for a
screen that `dgx_vscreen_init()` has put in PSRAM. A program that keeps such
a screen as it is turns the line off with
`esp_log_level_set("DGX V-Screen", ESP_LOG_ERROR)`.

### A snapshot of the screen

What the device shows, taken off it to look at on the computer: a frame
composed in a virtual screen, or a display on MIPI-DSI itself, printed to
the console.

```c
#include "dgx_snapshot.h"

/* the frame as it was sent, to the console, while the button is held */
if (gpio_get_level(BUTTON_PIN) == 0) dgx_screen_snapshot_print(frame, 0, 0, 0, 0, "frame", NULL);
```

```sh
python managed_components/jef-sure__dgx/tools/dgx_snapshot.py /dev/ttyUSB0 --out shots/
```

The tool passes the log through as a monitor does and writes
`shots/frame.dgxi` and `shots/frame.png`, a second one `frame-2` and on. A
display behind a bus cannot be read: take the virtual screen the frame is
composed in. At 115200 baud a frame of 200x200 of 16 bits takes some 10
seconds, the screen standing still meanwhile.

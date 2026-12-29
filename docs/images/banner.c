/*
 * The pictures of the README, drawn by DGX itself on a host: the banner and the pictures of some recipes.
 *
 *   banner <variant> <out.pam> [dark|light]
 *
 * Variants: a - the banner for a light page, b - the banner for a dark page, c - the name by a pen alone;
 * f - fonts, g - gauges, h - a handwritten text, p - figures, s - pixel art made larger, t - text with soft edges,
 * r - circles with a soft edge, x - a crossfade, m - a soft shape put by a mask, o - translucent buttons, k - a chart
 * of a day and a ring of slices, each for a dark page or, with `light`, a light one.
 *
 * A picture is drawn twice the size it is shown at, on a 16-bit virtual screen, and written as a PAM file
 * with transparency: it has no background, the page shows through it.
 * To build it and make the two banners, from the root of the repository; the picture of soft text takes DejaVu
 * Sans at 16 px in 4 bits a pixel and in one, made by font2c first:
 *
 *   cc font2c/font2c.c -o /tmp/font2c $(pkg-config --cflags --libs freetype2) && mkdir -p /tmp/dgx-pictures
 *   F=$(fc-match -f '%{file}' 'DejaVu Sans:style=Book')
 *   (cd /tmp/dgx-pictures && /tmp/font2c -n soft16 -b 4 $F 16 0x20 0x7e 0x410 0x44f && /tmp/font2c -n hard16 $F 16 0x20 0x7e 0x410 0x44f)
 *   cc -O2 -std=gnu11 -Ihost/stubs -Iinclude -Isrc -I/tmp/dgx-pictures -include host/stubs/esp_log.h docs/images/banner.c \
 *      src/screen/*.c src/draw/*.c src/vscreen/*.c src/text/*.c src/morph/*.c src/fonts/?*.c /tmp/dgx-pictures/*.c -lm -o /tmp/banner
 *   /tmp/banner b /tmp/x.pam && convert /tmp/x.pam docs/images/banner-dark.png
 *   /tmp/banner a /tmp/x.pam && convert /tmp/x.pam docs/images/banner-light.png
 *   for v in f:fonts g:gauge h:handwriting p:figures s:pixel-scale t:soft-text r:soft-circle x:crossfade m:mask o:overlay k:chart; do
 *     for t in dark light; do
 *       /tmp/banner ${v%%:*} /tmp/x.pam $t && convert /tmp/x.pam PNG32:docs/images/${v#*:}-$t.png; done; done
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_bits.h"
#include "dgx_chart.h"
#include "dgx_colors.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_gauge.h"
#include "dgx_hw_font.h"
#include "dgx_lut.h"
#include "dgx_morph.h"
#include "dgx_morph_render.h"
#include "dgx_morph_sources.h"
#include "dgx_overlay.h"
#include "dgx_vscreen.h"
#include "fonts/CasusDotView.h"
#include "fonts/CozetteRegular13.h"
#include "fonts/GLCD5x7.h"
#include "fonts/LiberationSansRegular12.h"
#include "fonts/DroidSansRegular9.h"
#include "fonts/IBMCGALight8x16Light8x1616.h"
#include "fonts/IBMPlexMonoMedium28.h"
#include "fonts/NotoMonoRegular28.h"
#include "fonts/TerminusTTFMedium12.h"
#include "fonts/DejaVuSansBook32.h"
#include "fonts/WeatherDotView25.h"
#include "fonts/WeatherIconsRegular13.h"
#include "fonts/WeatherIconsRegular27.h"
#include "fonts/font0ss.h"
#include "hard16.h"
#include "soft16.h"

/* the size of the picture: twice what it is shown at */
static int W = 1600, H = 400;

static dgx_screen_t *canvas, *ink, *lights;
/* figures with soft edges and colors of their own, drawn twice: over black and over white; only in the pictures that have them */
static dgx_screen_t *on_black, *on_white;

/*
 * A picture has no background of its own: the page shows through. Its figures are drawn over a color nothing
 * else has, its ink is kept as amounts on a layer of its own and its glow as brightness on another, and the
 * three are put together with their transparency when the file is written.
 * A soft edge drawn over that color would keep a part of it, so soft figures of several colors are drawn over
 * black and over white: the difference of the two tells how much of the page each pixel lets through.
 */
#define NOTHING 0xF81Fu
static uint8_t ink_color[3];
/* the glow: its color, and the color its brightest places turn to */
static uint8_t glow_color[3] = {70, 215, 255}, glow_core[3] = {255, 255, 255};

static uint32_t rgb(int r, int g, int b)
{
    return dgx_rgb_to_16((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

static void ink_clear(void)
{
    dgx_fill_rectangle(ink, 0, 0, W, H, 0);
}

/* a handwritten text as large as fits a box, its middle in the middle of the box; returns the scale */
static float written(const char *text, int x, int y, int w, int h, int pen, float most)
{
    const dgx_font_t *font = &font0ss;
    int         left, top, right, bottom;
    if (!dgx_hw_text_box(font, text, &left, &top, &right, &bottom)) return 0;
    const float cw = right - left + 1, ch = bottom - top + 1;
    float       scale = (w - pen) / cw < (h - pen) / ch ? (w - pen) / cw : (h - pen) / ch;
    if (most > 0 && scale > most) scale = most;
    const int tx = (int)lroundf(x + (w - cw * scale) / 2 - left * scale), ty = (int)lroundf(y + (h - ch * scale) / 2 - top * scale);
    dgx_hw_draw(&(dgx_hw_context_t){.scr = ink, .font = font, .scale_x = scale, .width = DGX_PEN_SOFT | pen, .color = 255, .joined = true}, tx, ty, text);
    return scale;
}

static uint32_t gauge_color(void *user_data, int value)
{
    (void)user_data;
    return value < 60 ? rgb(40, 170, 90) : value < 85 ? rgb(240, 190, 40) : rgb(220, 60, 40);
}

/* the figures of the recipes in a row: a pie, the sign of Wi-Fi, a gauge, arcs by pens */
static void figures(int x, int y, int r, uint32_t line, uint32_t rest, bool dark)
{
    const uint32_t red = rgb(215, 70, 55), green = rgb(45, 160, 95), blue = rgb(50, 110, 225), yellow = rgb(240, 195, 50);
    /* a pie */
    dgx_fill_sector(canvas, x, y, r, r, 0, 100, red);
    dgx_fill_sector(canvas, x, y, r, r, 100, 190, green);
    dgx_fill_sector(canvas, x, y, r, r, 190, 300, blue);
    dgx_fill_sector(canvas, x, y, r, r, 300, 360, yellow);
    for (int k = 0; k < 3; ++k) dgx_draw_ellipse(canvas, x, y, r + k, r + k, line);
    /* a gauge */
    static dgx_gauge_t gauge;
    const dgx_gauge_options_t ring = {.center_x = x + r * 6, .center_y = y + r / 6, .inner_radius = r * 2 / 3, .width = r / 3, .start_angle = 225.0f,
                                      .sweep_degrees = 270, .max_value = 100, .background_color = rest, .color = gauge_color};
    dgx_gauge_setup(&gauge, canvas, &ring);
    dgx_gauge_set_value(&gauge, 72);
    /* arcs by pens */
    const int ax = x + r * 9 + r / 2;
    dgx_draw_arc(canvas, ax, y, r, r, 0, 270, r / 20 + 1, line);
    dgx_draw_arc(canvas, ax, y, r * 3 / 4, r * 3 / 4, 45, 315, r / 9, red);
    dgx_draw_arc(canvas, ax, y, r / 2, r / 2, 200, 520, r / 7, dark ? rgb(90, 200, 255) : blue);
    dgx_draw_arc(canvas, ax, y, r / 5, r / 5, 0, 360, r / 14 + 1, green);
}

/* a UTF-8 text in glowing dots, the pixels or the dots of a font, the top of its cells at y; returns its width */
static int glowing_in(const dgx_font_t *font, const char *text, int x, int y, int cell, const uint32_t *colors)
{
    const int radius = cell / 2 + cell / 4;
    int       at = x;
    for (size_t idx = 0; text[idx];) {
        const uint32_t    cp   = dgx_utf8_next(text, &idx);
        dgx_bit_matrix_t *from = dgx_morph_glyph_matrix(font, cp), *to = dgx_morph_glyph_matrix(font, cp);
        dgx_morph_t      *morph = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);
        const int         w = from->width * cell + 2 * radius, h = from->height * cell + 2 * radius;
        dgx_morph_glow_t *glow = dgx_morph_glow_create(w, h, cell, 16);
        dgx_morph_glow_set_lut(glow, colors);
        dgx_morph_draw(morph, 1.0f, radius, radius, cell, true, dgx_morph_glow_dot, glow);
        dgx_morph_glow_present(glow, 1.0f, lights, at, y);
        at += from->width * cell + cell;
        dgx_morph_glow_destroy(&glow);
        dgx_morph_destroy(&morph);
        dgx_matrix_destroy(&from);
        dgx_matrix_destroy(&to);
    }
    return at - x;
}

/* a word in glowing dots, the dots of a bitmap font; returns its width */
static int glowing(const char *text, int x, int y, int cell, const uint32_t *colors)
{
    return glowing_in(&TerminusTTFMedium12, text, x, y, cell, colors);
}

/* an 8-bit screen of ink amounts put into the ink of the picture n times as large, by squares; 0 is no ink */
static void zoom_ink(dgx_screen_t *small, int x, int y, int n)
{
    for (int sy = 0; sy < small->height; ++sy)
        for (int sx = 0; sx < small->width; ++sx) {
            const uint32_t amount = dgx_get_pixel(small, sx, sy);
            if (amount) dgx_fill_rectangle(ink, x + sx * n, y + sy * n, n, n, amount);
        }
}

static void text(const dgx_font_t *font, int x, int y, int scale, uint32_t color, const char *str)
{
    dgx_font_draw(&(dgx_font_context_t){.scr = canvas, .font = font, .color = color, .scale = scale}, (int16_t)x, (int16_t)y, str);
}

/* the first picture of the recipes of alpha: a sky from deep blue to pale, a sun and two hills */
static void landscape(dgx_screen_t *pic, uint16_t *lut)
{
    const int pw = pic->width, ph = pic->height;
    dgx_lut_gradient(lut, 0, 64, 0x102a6a, 0xb4dcff);
    lut[64] = (uint16_t)rgb(255, 216, 74), lut[65] = (uint16_t)rgb(47, 107, 42), lut[66] = (uint16_t)rgb(79, 154, 60);
    for (int y = 0; y < ph; ++y) dgx_fill_rectangle(pic, 0, y, pw, 1, (uint32_t)(y * 63 / (ph - 1)));
    dgx_fill_circle(pic, pw * 3 / 4, ph / 3, ph / 7, 64);
    dgx_fill_circle(pic, pw / 4, ph + ph / 3, ph * 3 / 5, 65);
    dgx_fill_circle(pic, pw * 4 / 5, ph + ph / 2, ph * 3 / 4, 66);
}

/* the second: tiles of two colors under rings of warm ones */
static void tiles(dgx_screen_t *pic, uint16_t *lut)
{
    const int pw = pic->width, ph = pic->height, tile = ph / 6;
    lut[1] = (uint16_t)rgb(60, 20, 80), lut[2] = (uint16_t)rgb(90, 40, 120);
    lut[3] = (uint16_t)rgb(255, 138, 92), lut[4] = (uint16_t)rgb(255, 192, 106), lut[5] = (uint16_t)rgb(255, 92, 138);
    for (int y = 0; y < ph; y += tile)
        for (int x = 0; x < pw; x += tile) dgx_fill_rectangle(pic, x, y, tile, tile, (uint32_t)(((x / tile) ^ (y / tile)) & 1 ? 1 : 2));
    for (int i = 0; i < 9; ++i)
        for (int k = 0; k < 3; ++k) dgx_draw_circle(pic, pw * (1 + i % 3) / 4, ph * (1 + i / 3) / 4, ph / 9 - k, (uint32_t)(3 + i % 3));
}

/* the pictures of the recipes; `dark` is the page they are for */
/* the label of a place of the chart of a day: its hour */
static void half_hour(const dgx_chart_t *chart, int place, char *buf, int size, void *user_data)
{
    (void)chart, (void)user_data;
    snprintf(buf, (size_t)size, "%02d:00", place / 2);
}

static void recipe(char variant, bool dark)
{
    /* the colors of text and lines, of what is of less weight, and two to tell things apart */
    /*
     * A picture for a light page may end up on a dark one, where a viewer does not tell the themes apart:
     * its colors are of a middle brightness, to be read on both.
     */
    const uint32_t line = dark ? rgb(230, 235, 245) : rgb(40, 105, 225), dim = dark ? rgb(140, 146, 160) : rgb(128, 132, 142);
    const uint32_t warm = dark ? rgb(255, 190, 70) : rgb(215, 125, 0), cold = dark ? rgb(110, 215, 255) : rgb(0, 140, 200);
    const uint32_t rest = dark ? rgb(84, 90, 104) : rgb(160, 164, 172);
    dgx_fill_rectangle(canvas, 0, 0, W, H, NOTHING);
    ink_clear();
    ink_color[0] = dark ? 230 : 40, ink_color[1] = dark ? 235 : 105, ink_color[2] = dark ? 245 : 225;
    switch (variant) {
    case 'f': { /* the fonts that come with the library, each naming itself */
        /* the dots of the dot fonts glow, as on a clock of LEDs: blue on a light page */
        uint32_t brightness[256];
        for (int i = 0; i < 256; ++i) brightness[i] = rgb(i, i, i);
        if (!dark) glow_color[0] = 70, glow_color[1] = 140, glow_color[2] = 245, glow_core[0] = 30, glow_core[1] = 90, glow_core[2] = 215;
        int y = 44;
        text(&TerminusTTFMedium12, 24, y, 2, line, "TerminusTTFMedium12  Привет, мир! Grüße"), y += 50;
        text(&LiberationSansRegular12, 24, y, 2, line, "LiberationSansRegular12  Hello, world! ¿Qué tal?"), y += 50;
        text(&CozetteRegular13, 24, y, 2, line, "CozetteRegular13  Съешь же ещё этих булок № 5 €"), y += 46;
        text(&DroidSansRegular9, 24, y, 2, dim, "DroidSansRegular9  the quick brown fox jumps over the lazy dog"), y += 44;
        text(&GLCD5x7, 24, y, 3, cold, "GLCD5x7  READY."), y += 30;
        text(&IBMCGALight8x16Light8x1616, 24, y + 22, 2, cold, "IBMCGALight8x16  C:\\> dir /w"), y += 94;
        text(&DejaVuSansBook32, 24, y, 2, warm, "DejaVu Sans 32"), text(&DejaVuSansBook32, 560, y, 1, warm, "DejaVuSansBook32"), y += 84;
        text(&IBMPlexMonoMedium28, 24, y, 2, line, "12:34"), text(&IBMPlexMonoMedium28, 360, y, 1, line, "IBMPlexMonoMedium28"),
            text(&NotoMonoRegular28, 760, y, 1, dim, "NotoMonoRegular28"), y += 40;
        /* a dot font of a clock and the weather symbols a clock shows, in its dots and in two bitmap fonts */
        const int dots = glowing_in(&CasusDotView, "12:34 21°", 24, y, 6, brightness);
        text(&TerminusTTFMedium12, 24 + dots + 24, y + 56, 2, dim, "CasusDotView");
        static const char *weather = "\xef\x80\x8d \xef\x80\x82 \xef\x80\x93 \xef\x80\x99 \xef\x80\x9e \xef\x80\x9b \xef\x80\x94";
        static const char *dotted  = "\xef\x80\x8d\xef\x80\x82\xef\x80\x90\xef\x80\x94\xef\x80\xa1\xef\x80\xae";
        y += 162;
        text(&WeatherIconsRegular27, 24, y, 2, cold, weather), text(&TerminusTTFMedium12, 1000, y - 16, 2, dim, "WeatherIconsRegular27"), y += 40;
        const int glyphs = glowing_in(&WeatherDotView25, dotted, 24, y, 3, brightness);
        text(&TerminusTTFMedium12, 24 + glyphs + 24, y + 56, 2, dim, "WeatherDotView25");
        text(&WeatherIconsRegular13, 1000, y + 64, 2, cold, dotted);
        text(&TerminusTTFMedium12, 1000, y + 112, 2, dim, "WeatherIconsRegular13"), y += 124;
        /* the handwritten font, by a soft pen */
        written("font0ss  Привет, мир!", 24, y, 700, 90, 4, 0);
        break;
    }
    case 't': { /* text with soft edges: a line in a font of one bit and of 4 bits, as large as on a display and four times */
        /*
         * The letters are ink, amounts of it on an 8-bit screen: the soft edges are amounts between, as the font
         * mixes them there, and the page shows through them as through the edge on a display.
         */
        dgx_screen_t *small = dgx_vscreen_init(300, 24, 8, DgxScreenRGB);
        const char   *line_text = "Привет, мир! Quick fox 0123", *word = "Мир!";
        const dgx_font_t   *fonts[2] = {&hard16, &soft16};
        static const char *names[2] = {"1 bit", "4 bits"};
        for (int i = 0; i < 2; ++i) {
            /* a pixel of the display is two of the file, one of the page */
            dgx_fill_rectangle(small, 0, 0, small->width, small->height, 0);
            const dgx_font_context_t ctx = {.scr = small, .font = fonts[i], .color = 255};
            dgx_font_draw(&ctx, 2, 18, line_text);
            zoom_ink(small, 170, 24 + i * 56, 2);
            text(&TerminusTTFMedium12, 24, 56 + i * 56, 2, dim, names[i]);
            /* and a word four times as large on the page */
            dgx_fill_rectangle(small, 0, 0, small->width, small->height, 0);
            dgx_font_draw(&ctx, 2, 18, word);
            zoom_ink(small, 170 + i * 400, 150, 8);
            text(&TerminusTTFMedium12, 170 + i * 400, 150 + 24 * 8 + 30, 2, dim, i ? "4 bits, four times" : "1 bit, four times");
        }
        dgx_screen_destroy(&small);
        break;
    }
    case 'r': { /* circles with a soft edge: a row of hard ones over a row of soft ones, two of them four times, covering */
        dgx_screen_t *small = dgx_vscreen_init(330, 120, 8, DgxScreenRGB);
        dgx_fill_rectangle(small, 0, 0, small->width, small->height, 0);
        static const int radii[] = {1, 2, 3, 5, 8, 12, 18};
        for (int i = 0, x = 6; i < 7; x += 2 * radii[i] + 12, ++i) {
            dgx_fill_circle(small, x + radii[i], 20, radii[i], 255);
            dgx_fill_circle(small, x + radii[i], 62, DGX_PEN_SOFT | radii[i], 255);
        }
        /* covering: a soft circle takes the place of what is under it, its edge mixed; ink 0 a circle of paper */
        dgx_fill_rectangle(small, 210, 4, 116, 112, 110);
        static const int inks[] = {255, 60, 180, 0};
        for (int i = 0; i < 4; ++i) dgx_fill_circle(small, 236 + (i % 2) * 34, 32 + (i / 2) * 34 + (i % 2) * 12, DGX_PEN_SOFT | 20, (uint32_t)inks[i]);
        zoom_ink(small, 24, 24, 2);
        text(&TerminusTTFMedium12, 24, 24 + 2 * 120 + 34, 2, dim, "hard over soft");
        text(&TerminusTTFMedium12, 24 + 2 * 210, 24 + 2 * 120 + 34, 2, dim, "covering, ink 0 a hole");
        /* one of each four times as large on the page */
        dgx_screen_t *two = dgx_vscreen_init(40, 20, 8, DgxScreenRGB);
        dgx_fill_rectangle(two, 0, 0, 40, 20, 0);
        dgx_fill_circle(two, 9, 9, 7, 255);
        dgx_fill_circle(two, 29, 9, DGX_PEN_SOFT | 7, 255);
        zoom_ink(two, 740, 24, 8);
        text(&TerminusTTFMedium12, 740, 24 + 20 * 8 + 34, 2, dim, "hard and soft, r 7, four times");
        dgx_screen_destroy(&two), dgx_screen_destroy(&small);
        break;
    }
    case 'x': { /* a crossfade: the second picture over the first by five alphas, 0 the first alone and 255 the second */
        enum { PW = 112, PH = 72, SHOW = 2, GAP = 24, LEFT = 24, TOP = 8 };
        dgx_screen_t   *a = dgx_vscreen_init(PW, PH, 8, DgxScreenRGB), *b = dgx_vscreen_init(PW, PH, 8, DgxScreenRGB);
        static uint16_t lut_a[256], lut_b[256];
        landscape(a, lut_a), tiles(b, lut_b);
        static const int alphas[5] = {0, 64, 128, 192, 255};
        for (int i = 0; i < 5; ++i) {
            /* a pixel of the pictures is two of the file, one of the page */
            const int x = LEFT + i * (SHOW * PW + GAP);
            char      label[16];
            dgx_vscreen8_to_screen16(canvas, x, TOP, a, lut_a, DGX_VSCREEN_SCALE(SHOW));
            dgx_vscreen8_to_screen16(canvas, x, TOP, b, lut_b, DGX_VSCREEN_SCALE(SHOW) | DGX_VSCREEN_ALPHA(alphas[i]));
            snprintf(label, sizeof(label), "a = %d", alphas[i]);
            text(&TerminusTTFMedium12, x, TOP + SHOW * PH + 36, 2, dim, label);
        }
        dgx_screen_destroy(&a), dgx_screen_destroy(&b);
        break;
    }
    case 'm': { /* a soft shape drawn once as amounts of ink, then put many times over a picture by a mask */
        enum { SW = 72, SH = 36, PW = 300, PH = 150, SHOW = 2, LEFT = 24, TOP = 24 };
        dgx_screen_t *shape = dgx_vscreen_init(SW, SH, 8, DgxScreenRGB), *scene = dgx_vscreen_init(PW, PH, 16, DgxScreenRGB);
        dgx_screen_t *pic   = dgx_vscreen_init(PW, PH, 8, DgxScreenRGB);
        dgx_fill_rectangle(shape, 0, 0, SW, SH, 0);
        dgx_fill_circle(shape, 17, 18, DGX_PEN_SOFT | 15, 255);
        const dgx_font_context_t word = {.scr = shape, .font = &soft16, .color = 255};
        dgx_font_draw(&word, 37, 24, "DGX");
        /* the shape twice as large on the page, its ink as it is: the page shows through where there is little */
        zoom_ink(shape, LEFT, TOP, 4);
        text(&TerminusTTFMedium12, LEFT, TOP + SH * 4 + 34, 2, dim, "the shape: amounts of ink");
        static uint16_t lut[256], inks[4][256];
        landscape(pic, lut);
        dgx_vscreen8_to_screen16(scene, 0, 0, pic, lut, 0);
        static const uint32_t colors[4] = {0xffffff, 0xffe066, 0x66e0ff, 0xff7090};
        for (int i = 0; i < 4; ++i) inks[i][255] = (uint16_t)rgb(colors[i] >> 16, (colors[i] >> 8) & 0xff, colors[i] & 0xff);
        /* where each goes, turned how, how large, in which ink and how strong */
        static const struct {
            int16_t x, y;
            uint8_t turn, n, ink, alpha;
        } puts[7] = {
            {8, 8, DgxOutputNormal, 1, 0, 255},       {104, 6, DgxOutputMirrorX, 1, 2, 255},    {214, 10, DgxOutputNormal, 1, 3, 110},
            {12, 58, DgxOutputRotate90CCW, 1, 1, 255}, {66, 64, DgxOutputNormal, 2, 1, 255},     {252, 56, DgxOutputRotate90CW, 1, 0, 255},
            {196, 108, DgxOutputRotate180, 1, 2, 110},
        };
        for (int i = 0; i < 7; ++i)
            dgx_vscreen8_to_screen16(scene, puts[i].x, puts[i].y, shape, inks[puts[i].ink],
                                     DGX_VSCREEN_MASK | DGX_VSCREEN_ORIENTED(puts[i].turn) | DGX_VSCREEN_SCALE(puts[i].n) | DGX_VSCREEN_ALPHA(puts[i].alpha));
        dgx_vscreen_to_screen(canvas, LEFT + SW * 4 + 48, TOP, scene, DGX_VSCREEN_SCALE(SHOW));
        dgx_screen_destroy(&shape), dgx_screen_destroy(&scene), dgx_screen_destroy(&pic);
        break;
    }
    case 'o': { /* translucent buttons over a picture: the face solid, the shadow faint, the whole layer at two alphas */
        enum { PW = 240, PH = 120, SHOW = 2, GAP = 24, LEFT = 24, TOP = 8 };
        dgx_screen_t *pic = dgx_vscreen_init(PW, PH, 8, DgxScreenRGB), *scene = dgx_vscreen_init(PW, PH, 16, DgxScreenRGB);
        const int     lw = PW * 3 / 4, lh = PH / 2, r = lh / 3;
        dgx_screen_t *layer = dgx_vscreen_init(lw, lh, 8, DgxScreenRGB);
        static uint16_t lut[256], lut_l[256];
        static uint8_t  shares[256];
        tiles(pic, lut);
        dgx_fill_rectangle(layer, 0, 0, lw, lh, 0);
        for (int i = 0; i < 3; ++i) {
            const int cx = lw * (1 + 2 * i) / 6, cy = lh / 2;
            dgx_fill_circle(layer, cx + r / 4, cy + r / 4, r, 2);
            dgx_fill_circle(layer, cx, cy, r, 1);
            dgx_draw_circle(layer, cx, cy, r / 2, 3);
            dgx_draw_circle(layer, cx, cy, r / 2 - 1, 3);
        }
        lut_l[1] = (uint16_t)rgb(232, 232, 232), lut_l[2] = (uint16_t)rgb(0, 0, 0), lut_l[3] = (uint16_t)rgb(208, 48, 48);
        memset(shares, 255, sizeof(shares));
        shares[2] = 90; /* the shadow */
        static const int alphas[2] = {255, 150};
        for (int i = 0; i < 2; ++i) {
            const int x = LEFT + i * (SHOW * PW + GAP);
            char      label[24];
            dgx_overlay_set(scene, layer, (PW - lw) / 2, PH - lh - 4, lut_l, (uint8_t)alphas[i]);
            dgx_overlay_set_alphas(scene, shares);
            dgx_vscreen8_to_screen16(scene, 0, 0, pic, lut, 0);
            dgx_overlay_clear(scene);
            dgx_vscreen_to_screen(canvas, x, TOP, scene, DGX_VSCREEN_SCALE(SHOW));
            snprintf(label, sizeof(label), "the layer at %d", alphas[i]);
            text(&TerminusTTFMedium12, x, TOP + SHOW * PH + 36, 2, dim, label);
        }
        dgx_screen_destroy(&layer), dgx_screen_destroy(&scene), dgx_screen_destroy(&pic);
        break;
    }
    case 'g': { /* a gauge at three values */
        static dgx_gauge_t gauge[3];
        static const int   values[3] = {18, 64, 93};
        for (int i = 0; i < 3; ++i) {
            const int cx = W / 6 + i * W / 3, cy = H / 2 + 16;
            char      label[8];
            const dgx_gauge_options_t ring = {.center_x = cx, .center_y = cy, .inner_radius = 96, .width = 40, .start_angle = 225.0f,
                                              .sweep_degrees = 270, .max_value = 100, .background_color = rest, .color = gauge_color};
            dgx_gauge_setup(&gauge[i], canvas, &ring);
            dgx_gauge_set_value(&gauge[i], values[i]);
            snprintf(label, sizeof(label), "%d", values[i]);
            int       yc, hh;
            const int w = dgx_font_bounds(&(dgx_font_context_t){.font = &DejaVuSansBook32, .scale = 1}, label, &yc, &hh) * 2;
            text(&DejaVuSansBook32, cx - w / 2, cy + 22, 2, line, label);
        }
        break;
    }
    case 'h': { /* a text written by hand: finished, and the pen half way through it */
        const dgx_font_t *font = &font0ss;
        const char *words = "Hello, World";
        int         left, top, right, bottom;
        dgx_hw_text_box(font, words, &left, &top, &right, &bottom);
        const int   pen = 9, row = H / 2;
        const float cw = right - left + 1, ch = bottom - top + 1;
        const float scale = (W - 80 - pen) / cw < (row - 36 - pen) / ch ? (W - 80 - pen) / cw : (row - 36 - pen) / ch;
        const int   x = (int)lroundf((W - cw * scale) / 2 - left * scale), y = (int)lroundf((row - ch * scale) / 2 - top * scale);
        dgx_hw_draw(&(dgx_hw_context_t){.scr = ink, .font = font, .scale_x = scale, .width = DGX_PEN_SOFT | pen, .color = 255, .joined = true}, x, y, words);
        dgx_hw_pace_t    pace = dgx_hw_pace(font, 6);
        dgx_hw_writing_t writing;
        dgx_hw_writing_begin_with(&writing, &(dgx_hw_context_t){.scr = ink, .font = font, .scale_x = scale, .width = DGX_PEN_SOFT | pen, .color = 255, .joined = true, .pace = pace}, x, y + row, words);
        dgx_hw_writing_draw_to(&writing, 0.56f * dgx_hw_text_effort(font, words, true, &pace));
        break;
    }
    case 's': { /* pixel art made larger: a small picture three times as large by squares, by Scale3x and by Scale3xSFX */
        enum { PW = 64, PH = 40, N = 3, SHOW = 2, GAP = 40, LEFT = 24, TOP = 16 };
        dgx_screen_t   *pic = dgx_vscreen_init(PW, PH, 8, DgxScreenRGB), *big = dgx_vscreen_init(N * PW, N * PH, 16, DgxScreenRGB);
        static uint16_t lut[256];
        /* index 0 is the page itself */
        lut[0] = NOTHING, lut[1] = (uint16_t)line, lut[2] = (uint16_t)warm, lut[3] = (uint16_t)cold;
        dgx_fill_rectangle(pic, 0, 0, PW, PH, 0);
        /* thin lines at three slopes from one corner: where plain smoothing grows lumps */
        dgx_draw_line(pic, 3, PH - 4, 21, 4, 1);
        dgx_draw_line(pic, 3, PH - 4, 29, 13, 2);
        dgx_draw_line(pic, 3, PH - 4, 33, 26, 3);
        /* a ring with a dot, and a word in a bitmap font */
        dgx_draw_circle(pic, 50, 12, 9, 3);
        dgx_fill_circle(pic, 50, 12, 3, 2);
        dgx_font_draw(&(dgx_font_context_t){.scr = pic, .font = &TerminusTTFMedium12, .color = 1, .scale = 1}, 36, PH - 2, "DGX");
        static const uint32_t ways[3]  = {0, DGX_VSCREEN_SMOOTH, DGX_VSCREEN_SMOOTH_SFX};
        static const char    *names[3] = {"squares", "Scale3x", "Scale3xSFX"};
        for (int i = 0; i < 3; ++i) {
            /* the larger picture is shown at two pixels of the file a pixel: one of the page */
            const int x = LEFT + i * (SHOW * N * PW + GAP);
            dgx_fill_rectangle(big, 0, 0, big->width, big->height, NOTHING);
            dgx_vscreen8_to_screen16(big, 0, 0, pic, lut, DGX_VSCREEN_SCALE(N) | ways[i]);
            dgx_vscreen_to_screen(canvas, x, TOP, big, DGX_VSCREEN_SCALE(SHOW));
            text(&TerminusTTFMedium12, x, TOP + SHOW * N * PH + 40, 2, dim, names[i]);
        }
        dgx_screen_destroy(&pic), dgx_screen_destroy(&big);
        break;
    }
    case 'k': { /* a chart of a day: the temperature, smooth, with the area under it, the rain in bars; a ring of slices */
        enum { DAY = 48 };
        static int32_t temperature[DAY], rain[DAY];
        for (int i = 0; i < DAY; ++i) {
            /* tenths of a degree and of a millimetre, as a sensor gives them */
            temperature[i] = (int32_t)lroundf(95 + 60 * sinf((i - 15) * 6.2832f / DAY) + 9 * sinf(i * 1.7f));
            rain[i]        = i > 22 && i < 31 ? (i * 37) % 23 : 0;
        }
        temperature[36] = temperature[37] = DGX_CHART_GAP;
        const uint32_t     paper = dark ? rgb(26, 29, 38) : rgb(255, 255, 255), grid = dark ? rgb(52, 57, 70) : rgb(222, 224, 230);
        dgx_chart_series_t series[] = {
            {.values = rain, .kind = DGX_CHART_BARS, .flags = DGX_CHART_RIGHT, .paint = {.color = cold}},
            {.values = temperature,
             .kind   = DGX_CHART_CURVE,
             .width  = 5 * DGX_SUBPIXEL,
             .flags  = DGX_CHART_AREA,
             .paint  = {.color = warm, .flags = DGX_PAINT_SOFT},
             .area   = {.color = warm, .color2 = paper, .gy = {76 * 16, 406 * 16}, .opacity = 120, .flags = DGX_PAINT_LINEAR | DGX_PAINT_OPACITY | DGX_PAINT_SOFT}},
        };
        dgx_chart_t chart = {.x = 120, .y = 76, .w = 840, .h = 330, .series = series, .series_count = 2, .count = DAY, .paper = paper,
                             .grid = grid, .flags = DGX_CHART_GRID, .grid_x = 6, .step_px = 80};
        dgx_chart_draw(canvas, &chart);
        const dgx_font_context_t labels = {.scr = canvas, .font = &DejaVuSansBook32, .color = dim};
        const dgx_chart_axis_t   axes[] = {
            {.side = DGX_CHART_AXIS_LEFT, .color = dim, .tick = 8, .gap = 6, .text = &labels, .decimals = 1},
            {.side = DGX_CHART_AXIS_RIGHT, .color = dim, .tick = 8, .gap = 6, .text = &labels, .decimals = 1},
            {.side = DGX_CHART_AXIS_BOTTOM, .color = dim, .tick = 8, .gap = 6, .text = &labels, .every = 12, .label = half_hour},
        };
        for (int i = 0; i < 3; ++i) dgx_chart_axis_draw(canvas, &chart, &axes[i]);
        /* the units over the scales: the font has no sign of a degree, a small circle stands for it */
        text(&DejaVuSansBook32, 62, 54, 1, dim, "C");
        for (int k = 0; k < 2; ++k) dgx_draw_circle(canvas, 52, 36, 5 + k, dim);
        text(&DejaVuSansBook32, 990, 54, 1, dim, "mm");
        /* the share of each kind of weather in a month, a ring of soft slices with gaps */
        static const int32_t share[] = {11, 7, 5, 4, 3};
        const dgx_paint_t    slices[] = {{.color = warm, .flags = DGX_PAINT_SOFT},
                                         {.color = cold, .flags = DGX_PAINT_SOFT},
                                         {.color = dark ? rgb(120, 210, 140) : rgb(40, 150, 80), .flags = DGX_PAINT_SOFT},
                                         {.color = dark ? rgb(220, 100, 130) : rgb(200, 60, 90), .flags = DGX_PAINT_SOFT},
                                         {.color = rest, .flags = DGX_PAINT_SOFT}};
        const dgx_chart_pie_t ring = {.x = 1230 * 16, .y = 241 * 16, .r_inner = 80 * 16, .r_outer = 150 * 16, .values = share, .count = 5,
                                      .paints = slices, .gap = 8 * 16};
        on_black = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
        on_white = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
        dgx_fill_rectangle(on_black, 0, 0, W, H, rgb(0, 0, 0));
        dgx_fill_rectangle(on_white, 0, 0, W, H, rgb(255, 255, 255));
        dgx_chart_pie_draw(on_black, &ring);
        dgx_chart_pie_draw(on_white, &ring);
        break;
    }
    default: { /* figures: a pie, sectors, arcs by pens, the sign of Wi-Fi */
        const uint32_t red = rgb(215, 70, 55), green = rgb(45, 160, 95), blue = rgb(50, 110, 225), yellow = rgb(240, 195, 50);
        const int      y = H / 2, r = 110;
        int            x = 150;
        dgx_fill_sector(canvas, x, y, r, r, 0, 100, red);
        dgx_fill_sector(canvas, x, y, r, r, 100, 190, green);
        dgx_fill_sector(canvas, x, y, r, r, 190, 300, blue);
        dgx_fill_sector(canvas, x, y, r, r, 300, 360, yellow);
        for (int k = 0; k < 3; ++k) dgx_draw_ellipse(canvas, x, y, r + k, r + k, line);
        x += 300; /* a sector over a half turn, and one taken out of it */
        dgx_fill_sector(canvas, x, y, r, r, 30, 330, yellow);
        dgx_fill_sector(canvas, x + 26, y, r, r, -30, 30, red);
        x += 330; /* sectors and the outline of an ellipse */
        dgx_fill_sector(canvas, x, y, 150, 80, 20, 160, green);
        dgx_fill_sector(canvas, x, y, 150, 80, 200, 340, blue);
        for (int k = 0; k < 3; ++k) dgx_draw_ellipse(canvas, x, y, 150 + k, 80 + k, line);
        x += 330; /* arcs by hard pens */
        dgx_draw_arc(canvas, x, y, 110, 110, 0, 270, 4, line);
        dgx_draw_arc(canvas, x, y, 84, 84, 45, 315, 10, red);
        dgx_draw_arc(canvas, x, y, 54, 54, 200, 520, 16, blue);
        dgx_draw_arc(canvas, x, y, 24, 24, 0, 360, 6, green);
        x += 300; /* the sign of Wi-Fi by a soft pen */
        dgx_fill_circle(ink, x, y + 80, 16, 255);
        for (int i = 1; i <= 3; ++i) dgx_draw_arc(ink, x, y + 80, i * 52, i * 52, 45, 135, DGX_PEN_SOFT | 20, 255);
        break;
    }
    }
}

int main(int argc, char **argv)
{
    const char variant = argc > 1 ? argv[1][0] : 'a';
    if (variant == 'f') W = 1400, H = 960;
    if (variant == 'g') W = 1200, H = 420;
    if (variant == 'h') W = 1400, H = 420;
    if (variant == 'p') W = 1560, H = 300;
    if (variant == 's') W = 1280, H = 320;
    if (variant == 't') W = 1000, H = 400;
    if (variant == 'r') W = 1150, H = 320;
    if (variant == 'x') W = 1264, H = 200;
    if (variant == 'm') W = 984, H = 348;
    if (variant == 'o') W = 1032, H = 300;
    if (variant == 'k') W = 1400, H = 466;
    canvas = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    ink = dgx_vscreen_init(W, H, 8, DgxScreenRGB);
    lights = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    const bool banner = variant == 'a' || variant == 'b' || variant == 'c';
    if (!banner) recipe(variant, argc < 4 || argv[3][0] != 'l');
    const char *words = "display graphics for microcontrollers";
    if (!banner) {
        /* drawn above */
    } else if (variant == 'a') {
        /*
         * For a light page: the same picture in colors of a middle brightness, which are read on a dark page
         * as well. The dots of the name do not glow on white: they are a blue that gets deeper to their middle.
         */
        dgx_fill_rectangle(canvas, 0, 0, W, H, NOTHING);
        uint32_t brightness[256];
        for (int i = 0; i < 256; ++i) brightness[i] = rgb(i, i, i);
        glowing("DGX", 40, 60, 22, brightness);
        glow_color[0] = 70, glow_color[1] = 140, glow_color[2] = 245;
        glow_core[0] = 30, glow_core[1] = 90, glow_core[2] = 215;
        figures(742, 150, 76, rgb(40, 105, 225), rgb(160, 164, 172), false);
        ink_clear();
        const int wx = 742 + 76 * 3, wy = 150 + 76 * 3 / 5, step = 76 * 2 / 5, pen = 76 / 6;
        dgx_fill_circle(ink, wx, wy, pen, 255);
        for (int i = 1; i <= 3; ++i) dgx_draw_arc(ink, wx, wy, i * step, i * step, 45, 135, DGX_PEN_SOFT | pen, 255);
        written(words, 660, 270, 900, 110, 6, 0);
        ink_color[0] = 40, ink_color[1] = 105, ink_color[2] = 225;
    } else if (variant == 'b') {
        /* for a dark page: the name in glowing dots, the words by a light pen, the figures */
        dgx_fill_rectangle(canvas, 0, 0, W, H, NOTHING);
        uint32_t brightness[256];
        for (int i = 0; i < 256; ++i) brightness[i] = rgb(i, i, i);
        glowing("DGX", 40, 60, 22, brightness);
        figures(742, 150, 76, rgb(225, 230, 240), rgb(84, 90, 104), true);
        ink_clear();
        const int wx = 742 + 76 * 3, wy = 150 + 76 * 3 / 5, step = 76 * 2 / 5, pen = 76 / 6;
        dgx_fill_circle(ink, wx, wy, pen, 255);
        for (int i = 1; i <= 3; ++i) dgx_draw_arc(ink, wx, wy, i * step, i * step, 45, 135, DGX_PEN_SOFT | pen, 255);
        written(words, 660, 270, 900, 110, 6, 0);
        ink_color[0] = 230, ink_color[1] = 235, ink_color[2] = 245;
    } else {
        /* the pen alone: the name and the words */
        dgx_fill_rectangle(canvas, 0, 0, W, H, NOTHING);
        ink_clear();
        written("DGX", 60, 10, 620, 380, 24, 0);
        written(words, 720, 120, 840, 160, 7, 0);
        ink_color[0] = 24, ink_color[1] = 36, ink_color[2] = 120;
    }
    /* a PAM file: red, green, blue and how much of the page each pixel covers */
    FILE *out = fopen(argc > 2 ? argv[2] : "banner.pam", "wb");
    fprintf(out, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const uint32_t c = dgx_get_pixel(canvas, x, y);
            float          r = ((c >> 11) & 31) * 255 / 31.0f, g = ((c >> 5) & 63) * 255 / 63.0f, b = (c & 31) * 255 / 31.0f, a = 1;
            {
                if (c == NOTHING) r = g = b = a = 0;
                /* the glow over the figures: as bright, so much of it; the brightest of it turns white */
                const float lit = ((dgx_get_pixel(lights, x, y) >> 5) & 63) / 63.0f, hot = lit > 0.7f ? (lit - 0.7f) / 0.3f : 0;
                const float glow[3] = {glow_color[0] + (glow_core[0] - glow_color[0]) * hot, glow_color[1] + (glow_core[1] - glow_color[1]) * hot,
                                       glow_color[2] + (glow_core[2] - glow_color[2]) * hot};
                /* then the ink, by its amount */
                const float amount = dgx_get_pixel(ink, x, y) / 255.0f;
                /* and the soft figures: what they cover is what white does not add to black */
                float soft[4] = {0, 0, 0, 0};
                if (on_black) {
                    const uint32_t k = dgx_get_pixel(on_black, x, y), w = dgx_get_pixel(on_white, x, y);
                    const float    part[3] = {((k >> 11) & 31) / 31.0f, ((k >> 5) & 63) / 63.0f, (k & 31) / 31.0f};
                    const float    through = (((w >> 11) & 31) / 31.0f - part[0] + ((w >> 5) & 63) / 63.0f - part[1] + (w & 31) / 31.0f - part[2]) / 3;
                    soft[3] = through < 0 ? 1 : 1 - through;
                    for (int i = 0; i < 3 && soft[3] > 0; ++i) soft[i] = fminf(255, 255 * part[i] / soft[3]);
                }
                const float layers[3][4] = {
                    {glow[0], glow[1], glow[2], lit}, {ink_color[0], ink_color[1], ink_color[2], amount}, {soft[0], soft[1], soft[2], soft[3]}};
                for (int i = 0; i < 3; ++i) {
                    const float over = layers[i][3], all = over + a * (1 - over);
                    if (all > 0) {
                        r = (layers[i][0] * over + r * a * (1 - over)) / all;
                        g = (layers[i][1] * over + g * a * (1 - over)) / all;
                        b = (layers[i][2] * over + b * a * (1 - over)) / all;
                    }
                    a = all;
                }
            }
            fputc((int)(r + 0.5f), out), fputc((int)(g + 0.5f), out), fputc((int)(b + 0.5f), out), fputc((int)(a * 255 + 0.5f), out);
        }
    }
    fclose(out);
    return 0;
}

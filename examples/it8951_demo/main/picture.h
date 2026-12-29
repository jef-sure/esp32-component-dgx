/*
 * The pictures of the demo, apart from the board, so that they can be drawn
 * on the computer too. They take the size of the screen from it.
 */
#pragma once
#include <stdio.h>

#include "dgx_draw.h"
#include "dgx_font.h"
#include "drivers/it8951.h"
#include "fonts/DejaVuSansBook32.h"
#include "fonts/TerminusTTFMedium12.h"

/* a gray, 0 black to 15 white, as a pixel of the screen */
#define GRAY(level) ((uint32_t)(level) << 4)
#define INK         GRAY(0)
#define PAPER       GRAY(15)

static void clear(dgx_screen_t *scr)
{
    dgx_fill_rectangle(scr, 0, 0, scr->width, scr->height, PAPER);
}

/* y is that of the base line */
static void text(dgx_screen_t *scr, int x, int y, int scale, const char *what)
{
    dgx_font_draw(&(dgx_font_context_t){.scr = scr, .font = &DejaVuSansBook32, .color = INK, .scale = scale}, x, y, what);
}

/* the 16 grays side by side, black first */
static void strip(dgx_screen_t *scr, int x, int y, int w, int h)
{
    for (int i = 0; i < 16; ++i) dgx_fill_rectangle(scr, x + i * w / 16, y, (i + 1) * w / 16 - i * w / 16, h, GRAY(i));
    dgx_draw_rectangle(scr, x, y, w, h, INK);
}

static void picture_grays(dgx_screen_t *scr)
{
    clear(scr);
    dgx_draw_rectangle(scr, 0, 0, scr->width, scr->height, INK);
    text(scr, 40, 70, 1, "DGX IT8951: 16 grays");
    strip(scr, 40, 100, scr->width - 80, 120);
    /* the same three figures with hard edges and with soft ones */
    for (int soft = 0; soft < 2; ++soft) {
        const int pen = soft ? DGX_PEN_SOFT : 0, x = 40 + soft * (scr->width / 2 - 20);
        text(scr, x, 280, 1, soft ? "soft edges" : "hard edges");
        dgx_fill_circle(scr, x + 80, 400, 80 | pen, GRAY(4));
        dgx_fill_circle(scr, x + 80, 400, 40 | pen, GRAY(12));
        dgx_draw_thick_segment(scr, x + 200, 480, x + 380, 320, 5 | pen, INK);
        dgx_draw_thick_segment(scr, x + 200, 320, x + 380, 480, 2 | pen, GRAY(7));
    }
}

static const struct {
    dgx_it8951_mode_t mode;
    const char       *name;
} modes[] = {
    {DGX_IT8951_GC16, "GC16"}, {DGX_IT8951_GL16, "GL16"}, {DGX_IT8951_DU4, "DU4"}, {DGX_IT8951_DU, "DU"}, {DGX_IT8951_A2, "A2"},
};
#define MODES ((int)(sizeof(modes) / sizeof(modes[0])))

/* the strip of one mode: at multiples of 32 pixels, so that black and white go at a bit a pixel */
static void picture_mode_strip(dgx_screen_t *scr, int i, int *x, int *y, int *w, int *h)
{
    *x = 192, *w = (scr->width - 192 - 32) / 32 * 32;
    *h = (scr->height - 40) / MODES - 20, *y = 30 + i * (*h + 20);
    strip(scr, *x, *y, *w, *h);
}

static void picture_modes(dgx_screen_t *scr)
{
    clear(scr);
    for (int i = 0; i < MODES; ++i) {
        const int h = (scr->height - 40) / MODES;
        text(scr, 40, 30 + i * h + h / 2, 1, modes[i].name);
    }
}

static void picture_counter_page(dgx_screen_t *scr)
{
    clear(scr);
    text(scr, 40, 70, 1, "A2: black and white, fast");
}

static void picture_counter(dgx_screen_t *scr, int number)
{
    char digits[12];
    snprintf(digits, sizeof(digits), "%d", number);
    dgx_fill_rectangle(scr, 320, 192, 320, 160, PAPER);
    text(scr, 384, 320, 4, digits);
}

/* the eight ways the screen can lie on the panel */
static const struct {
    dgx_orientation_t dir_x, dir_y;
    bool              swap_xy;
    const char       *name;
} ways[] = {
    {DgxScreenLeftRight, DgxScreenTopBottom, false, "x right, y down"},
    {DgxScreenRightLeft, DgxScreenTopBottom, false, "x left, y down"},
    {DgxScreenLeftRight, DgxScreenBottomTop, false, "x right, y up"},
    {DgxScreenRightLeft, DgxScreenBottomTop, false, "x left, y up"},
    {DgxScreenLeftRight, DgxScreenTopBottom, true, "x down, y right"},
    {DgxScreenRightLeft, DgxScreenTopBottom, true, "x down, y left"},
    {DgxScreenLeftRight, DgxScreenBottomTop, true, "x up, y right"},
    {DgxScreenRightLeft, DgxScreenBottomTop, true, "x up, y left"},
};
#define WAYS ((int)(sizeof(ways) / sizeof(ways[0])))

/* the axes, a letter F and the name of the way, all turned with the screen: four of the ways are seen in a mirror */
static void picture_way(dgx_screen_t *scr, int way)
{
    clear(scr);
    dgx_draw_rectangle(scr, 0, 0, scr->width, scr->height, INK);
    dgx_fill_rectangle(scr, 12, 12, 24, 24, INK); /* the pixel (0, 0) is in this corner */
    const int tip = 300;
    dgx_draw_thick_segment(scr, 48, 24, tip, 24, 3, INK);
    dgx_draw_thick_segment(scr, tip, 24, tip - 20, 12, 3, INK);
    dgx_draw_thick_segment(scr, tip, 24, tip - 20, 36, 3, INK);
    dgx_draw_thick_segment(scr, 24, 48, 24, tip, 3, INK);
    dgx_draw_thick_segment(scr, 24, tip, 12, tip - 20, 3, INK);
    dgx_draw_thick_segment(scr, 24, tip, 36, tip - 20, 3, INK);
    text(scr, tip + 24, 36, 1, "x");
    text(scr, 14, tip + 44, 1, "y");
    dgx_fill_rectangle(scr, 120, 100, 24, 200, GRAY(5));
    dgx_fill_rectangle(scr, 120, 100, 120, 24, GRAY(5));
    dgx_fill_rectangle(scr, 120, 180, 84, 24, GRAY(5));
    text(scr, 120, 400, 1, ways[way].name);
}

/*
 * First steps, 2: text that changes.
 *
 * Two values on the screen that change in place: the time since the start, every second, and the number of taps on
 * the display. A value is written over the one before it in the same place, its cell filled first, so nothing of the
 * old one is left. On the computer the mouse is the finger.
 */
#include <stdio.h>

#include "boards.h"
#include "boards_dgx.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "esp_timer.h"
#include "fonts/IBMPlexMonoMedium28.h"
#include "fonts/LiberationSansRegular12.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#if CONFIG_BOARD_TOUCH
#include "boards_dgx_di.h" /* the touch panel, on a board that has one */
#endif

/* Make it yours: the words over the values, and the colors. */
static const char *const TIME_LABEL = "Since the start";
static const char *const TAPS_LABEL = "Taps on the display";
static const int         PAPER[3]   = {20, 40, 30};
static const int         INK[3]     = {150, 255, 170};

/* a text with its middle at x; returns how wide it is */
static int centered(const dgx_font_context_t *ctx, int x, int y, const char *text)
{
    int       top, height;
    const int width = dgx_font_bounds(ctx, text, &top, &height);
    dgx_font_draw(ctx, x - width / 2, y, text);
    return width;
}

void app_main(void)
{
    board_display_t display = {0};
    if (!board_display_init(&display)) return;
    dgx_screen_t  *screen = board_dgx_screen(&display);
    const uint32_t paper  = dgx_screen_rgb(screen, PAPER[0], PAPER[1], PAPER[2]);
    const uint32_t ink    = dgx_screen_rgb(screen, INK[0], INK[1], INK[2]);
    const uint32_t gray   = dgx_screen_rgb(screen, 150, 170, 160);
    printf("on %s\n", board_info()->title);

#if CONFIG_BOARD_TOUCH
    /* the fingers on the display, in its pixels: dgx-di reads them, boards sets the panel up */
    board_touch_t     touch;
    dgx_di_pointer_t *fingers  = board_touch_start(&display, &touch) ? board_dgx_di_pointer(&touch) : NULL;
    bool              was_down = false;
#endif

    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, paper);
    const int middle = screen->width / 2, line = screen->height / 4;

    /* the labels, drawn once */
    const dgx_font_context_t label = {.scr = screen, .font = &LiberationSansRegular12, .color = gray};
    centered(&label, middle, line - 4, TIME_LABEL);
    centered(&label, middle, 3 * line - 4, TAPS_LABEL);

    /*
     * The values: a font whose digits are all as wide, so a number does not move as it changes, and DGX_FONT_FILL,
     * which fills the cell of the text with bg before the letters go on it: the old value goes with that cell.
     */
    const dgx_font_context_t value = {.scr = screen, .font = &IBMPlexMonoMedium28, .color = ink, .bg = paper, .flags = DGX_FONT_FILL};
    int  taps = 0, shown_seconds = -1;
    char text[32];
    snprintf(text, sizeof text, "%d", taps);
    centered(&value, middle, 3 * line + 30, text);

    for (;;) {
        /* the time, once a second */
        const int seconds = (int)(esp_timer_get_time() / 1000000);
        if (seconds != shown_seconds) {
            snprintf(text, sizeof text, "%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
            centered(&value, middle, line + 30, text);
            shown_seconds = seconds;
        }
#if CONFIG_BOARD_TOUCH
        /* a tap: the first finger down now and not at the read before */
        if (fingers) {
            int x, y;
            dgx_di_pointer_read(fingers, (uint32_t)(esp_timer_get_time() / 1000));
            const bool down = dgx_di_pointer_first(fingers, &x, &y);
            if (down && !was_down) {
                ++taps;
                /* spaces around it: a shorter number fills the place a longer one took */
                snprintf(text, sizeof text, " %d ", taps);
                centered(&value, middle, 3 * line + 30, text);
            }
            was_down = down;
        }
#endif
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

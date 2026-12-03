/*
 * First steps, 4: motion without flicker.
 *
 * A ball flies over the screen and bounces off its edges; a tap throws it toward the finger. Drawn straight on a
 * display, a ball wiped and drawn again blinks: for a moment the display shows the place without it. So each frame
 * is drawn in memory first, in a small virtual screen that holds the old place of the ball and the new one, and goes
 * to the display in one piece: the display never shows a frame half drawn.
 */
#include <math.h>
#include <stdio.h>

#include "boards.h"
#include "boards_dgx.h"
#include "dgx_draw.h"
#include "dgx_vscreen.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#if CONFIG_BOARD_TOUCH
#include "boards_dgx_di.h" /* the touch panel, on a board that has one */
#endif

/* Make it yours: the size and the colors of the ball, how fast it flies (pixels a frame), how much a bounce keeps. */
static const int   RADIUS     = 14;
static const float SPEED      = 4.0f;
static const float BOUNCE     = 1.0f;
static const int   PAPER[3]   = {15, 15, 35};
static const int   BALL[3]    = {255, 120, 40};
static const int   FRAME_MS   = 16; /* about 60 frames a second */

void app_main(void)
{
    board_display_t display = {0};
    if (!board_display_init(&display)) return;
    dgx_screen_t  *screen = board_dgx_screen(&display);
    const uint32_t paper  = dgx_screen_rgb(screen, PAPER[0], PAPER[1], PAPER[2]);
    const uint32_t ball   = dgx_screen_rgb(screen, BALL[0], BALL[1], BALL[2]);
    printf("on %s\n", board_info()->title);
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, paper);

#if CONFIG_BOARD_TOUCH
    board_touch_t     touch;
    dgx_di_pointer_t *fingers = board_touch_start(&display, &touch) ? board_dgx_di_pointer(&touch) : NULL;
    bool              was_down = false;
#endif

    /*
     * The piece of memory a frame is drawn in: as large as the ball with the way it goes in one frame on each side,
     * of the depth of the display. Its colors are those of the display.
     */
    const int     side  = 2 * RADIUS + 2 * (int)ceilf(SPEED) + 2;
    dgx_screen_t *piece = dgx_vscreen_init(side, side, screen->color_bits, screen->rgb_order);
    if (!piece) {
        printf("no memory for %d x %d pixels\n", side, side);
        return;
    }

    float x = (float)screen->width / 3, y = (float)screen->height / 3, dx = SPEED * 0.8f, dy = SPEED * 0.6f;
    int   old_x = (int)x, old_y = (int)y;
    for (;;) {
#if CONFIG_BOARD_TOUCH
        /* a tap throws the ball toward the finger, as fast as it flies */
        if (fingers) {
            int fx, fy;
            dgx_di_pointer_read(fingers, (uint32_t)(esp_timer_get_time() / 1000));
            const bool down = dgx_di_pointer_first(fingers, &fx, &fy);
            if (down && !was_down) {
                const float vx = (float)fx - x, vy = (float)fy - y, len = sqrtf(vx * vx + vy * vy);
                if (len > 1) dx = SPEED * vx / len, dy = SPEED * vy / len;
            }
            was_down = down;
        }
#endif
        /* the next place, and a bounce off an edge */
        x += dx, y += dy;
        if (x < RADIUS) x = RADIUS, dx = -dx * BOUNCE;
        if (x > screen->width - 1 - RADIUS) x = (float)(screen->width - 1 - RADIUS), dx = -dx * BOUNCE;
        if (y < RADIUS) y = RADIUS, dy = -dy * BOUNCE;
        if (y > screen->height - 1 - RADIUS) y = (float)(screen->height - 1 - RADIUS), dy = -dy * BOUNCE;
        const int nx = (int)lroundf(x), ny = (int)lroundf(y);

        /* the piece covers both places of the ball: its left top corner on the screen */
        int left = (nx < old_x ? nx : old_x) - RADIUS - 1, top = (ny < old_y ? ny : old_y) - RADIUS - 1;
        if (left > screen->width - side) left = screen->width - side;
        if (top > screen->height - side) top = screen->height - side;
        if (left < 0) left = 0;
        if (top < 0) top = 0;

        /* drawn in memory: the paper, then the ball where it is now, in coordinates of the piece */
        dgx_fill_rectangle(piece, 0, 0, side, side, paper);
        dgx_fill_circle(piece, nx - left, ny - top, RADIUS, ball);
        /* and sent to the display in one piece: the old ball is gone and the new one there at once */
        dgx_vscreen_to_screen(screen, left, top, piece, 0);

        old_x = nx, old_y = ny;
        vTaskDelay(pdMS_TO_TICKS(FRAME_MS));
    }
}

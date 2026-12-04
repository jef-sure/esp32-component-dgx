/*
 * circles.c
 *
 *  The outline of a circle and a solid circle, as every screen draws them
 *  by its pixels and rectangles.
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>

#include "dgx_draw_priv.h"
#include "../dgx_clip_priv.h"
#include "../dgx_hot_priv.h"

/* the points (xa..xb, yoff) of the upper right eighth and their seven reflections, see DGX_CIRCLE_EIGHTHS() */
DGX_HOT static void dgx_draw_circle_eighths(dgx_screen_t *scr, int x, int y, int yoff, int xa, int xb, uint32_t color)
{
#define DGX_RUNS_ROW(xa_, xb_, y_)    dgx_draw_row_run(scr, xa_, xb_, y_, color)
#define DGX_RUNS_COLUMN(x_, ya_, yb_) dgx_draw_column_run(scr, x_, ya_, yb_, color)
    DGX_CIRCLE_EIGHTHS(x, y, yoff, xa, xb, DGX_RUNS_ROW, DGX_RUNS_COLUMN);
#undef DGX_RUNS_ROW
#undef DGX_RUNS_COLUMN
}

/*
 * A circle by the midpoint algorithm: one eighth is walked, from the top to
 * the diagonal, and every point of it is reflected into the other seven.
 * The points of the eighth that lie in one row go as one run.
 */
DGX_HOT void dgx_draw_circle_runs(dgx_screen_t *scr, int x, int y, int r, uint32_t color)
{
    if (r < 0) return;
    if (dgx_clip_misses(scr, x - r, x + r, y - r, y + r)) return;
    if (r == 0) {
        scr->set_pixel(scr, x, y, color);
        return;
    }
    dgx_screen_batch_begin(scr);
#define DGX_RUNS_EIGHTHS(yoff, xa, xb) dgx_draw_circle_eighths(scr, x, y, yoff, xa, xb, color)
    DGX_CIRCLE_WALK(r, DGX_RUNS_EIGHTHS);
#undef DGX_RUNS_EIGHTHS
    dgx_screen_batch_end(scr);
}

/*
 * A solid circle by the same walk, filled by rows. A row at the height of a
 * point of the eighth reaches as far to the sides as that point lies from
 * the top; rows that reach equally far, as those near the middle do, go as
 * one rectangle. A row of the cap is done when the walk leaves it.
 *
 * Rows and not columns: where a screen is memory, a row is one piece of it
 * and a column is a pixel in every row it crosses. To a display that takes a
 * window it is all the same.
 */
DGX_HOT void dgx_draw_solid_circle_rows(dgx_screen_t *scr, int x, int y, int r, uint32_t color)
{
    if (r < 0) return;
    if (dgx_clip_misses(scr, x - r, x + r, y - r, y + r)) return;
    if (r == 0) {
        scr->set_pixel(scr, x, y, color);
        return;
    }
    int f    = 1 - r;
    int ddx  = 1;
    int ddy  = -2 * r;
    int xs   = 0;
    int ys   = r;
    int band = 0; /* the nearest to the middle of the rows that reach ys to each side */
    dgx_screen_batch_begin(scr);
    while (1) {
        int  reach = ys;
        int  end   = xs;
        bool more  = xs < ys;
        if (more) {
            if (f >= 0) {
                --ys;
                ddy += 2;
                f += ddy;
            }
            ++xs;
            ddx += 2;
            f += ddx;
            if (ys == reach) continue;
        }
        /* the rows from band to end reach `reach` to each side: above and below the middle, or across it */
        if (band == 0) {
            scr->fill_rectangle(scr, x - reach, y - end, 2 * reach + 1, 2 * end + 1, color);
        } else {
            scr->fill_rectangle(scr, x - reach, y - end, 2 * reach + 1, end - band + 1, color);
            scr->fill_rectangle(scr, x - reach, y + band, 2 * reach + 1, end - band + 1, color);
        }
        /* the row of the cap the walk has left reaches as far as the walk came in it; the middle row is filled already */
        if (end > 0 && reach > 0) {
            scr->fill_rectangle(scr, x - end, y - reach, 2 * end + 1, 1, color);
            scr->fill_rectangle(scr, x - end, y + reach, 2 * end + 1, 1, color);
        }
        if (!more) break;
        band = xs;
    }
    dgx_screen_batch_end(scr);
}

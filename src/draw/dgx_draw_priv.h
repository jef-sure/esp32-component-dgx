#pragma once
/*
 * dgx_draw_priv.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  The figures every screen draws by its own pixels and rectangles, a
 *  display behind a bus and a virtual screen alike: each through its own
 *  set_pixel() and fill_rectangle(), so a figure has the same pixels
 *  wherever it is drawn. A screen gets them as its draw_line, circle and
 *  solid_circle, see dgx_scr_init_slow_bus_optimized_funcs().
 */

#include <stdint.h>

#include "dgx_screen.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/* a row of pixels from xa to xb, either may be the left one; one pixel is not worth a rectangle */
static inline void dgx_draw_row_run(dgx_screen_t *scr, int xa, int xb, int y, uint32_t color)
{
    if (xa == xb) {
        scr->set_pixel(scr, xa, y, color);
    } else if (xa < xb) {
        scr->fill_rectangle(scr, xa, y, xb - xa + 1, 1, color);
    } else {
        scr->fill_rectangle(scr, xb, y, xa - xb + 1, 1, color);
    }
}

/* a column of pixels from ya to yb */
static inline void dgx_draw_column_run(dgx_screen_t *scr, int x, int ya, int yb, uint32_t color)
{
    if (ya == yb) {
        scr->set_pixel(scr, x, ya, color);
    } else if (ya < yb) {
        scr->fill_rectangle(scr, x, ya, 1, yb - ya + 1, color);
    } else {
        scr->fill_rectangle(scr, x, yb, 1, ya - yb + 1, color);
    }
}

/* a line by Bresenham's algorithm, the pixels of a row or a column of it as one rectangle: see lines.c */
void dgx_draw_line_runs(dgx_screen_t *scr, int x1, int y1, int x2, int y2, uint32_t color);

/*
 * The walk of a slanted line by Bresenham's algorithm, from its upper end, so
 * that it has the same pixels whichever end it is given from. The pixels of
 * one row of a shallow line go to ROW(xa, xb, y), those of one column of a
 * steep one to COLUMN(x, ya, yb), the ends of a run in either order, and the
 * pixels of a diagonal one by one to PIXEL(x, y). dgx_draw_line_runs() walks
 * it with the rectangles of a screen, and a screen that puts runs a faster way
 * walks the same, so that a line has the same pixels on every screen. The
 * variables x1, y1, x2, y2 are changed; the line is neither a point, a row nor
 * a column.
 */
/*
 * The points (xa..xb, yoff) of the upper right eighth of a circle about
 * (x, y) and their seven reflections: four rows to ROW(xa, xb, y) and four
 * columns to COLUMN(x, ya, yb). A run that starts on an axis meets its
 * reflection there, and the two go as one. The order matters to a display
 * that takes a window: its columns and its rows are set by two commands, and
 * one that has not changed is not sent again, so the runs follow one another
 * with the columns or the rows kept: of the eight only the first and the
 * fifth set both.
 */
#define DGX_CIRCLE_EIGHTHS(x, y, yoff, xa, xb, ROW, COLUMN)                                                              \
    do {                                                                                                                 \
        if ((xa) == 0) {                                                                                                 \
            ROW((x) - (xb), (x) + (xb), (y) - (yoff));                                                                   \
            ROW((x) - (xb), (x) + (xb), (y) + (yoff));    /* the same columns */                                         \
            COLUMN((x) - (yoff), (y) - (xb), (y) + (xb));                                                                \
            COLUMN((x) + (yoff), (y) - (xb), (y) + (xb)); /* the same rows */                                            \
        } else {                                                                                                         \
            ROW((x) + (xa), (x) + (xb), (y) - (yoff));                                                                   \
            ROW((x) - (xb), (x) - (xa), (y) - (yoff));    /* the same row */                                             \
            ROW((x) - (xb), (x) - (xa), (y) + (yoff));    /* the same columns */                                         \
            ROW((x) + (xa), (x) + (xb), (y) + (yoff));    /* the same row */                                             \
            COLUMN((x) + (yoff), (y) + (xa), (y) + (xb));                                                                \
            COLUMN((x) - (yoff), (y) + (xa), (y) + (xb)); /* the same rows */                                            \
            COLUMN((x) - (yoff), (y) - (xb), (y) - (xa)); /* the same column */                                          \
            COLUMN((x) + (yoff), (y) - (xb), (y) - (xa)); /* the same rows */                                            \
        }                                                                                                                \
    } while (0)

/*
 * The outline of a circle of radius r > 0 by the midpoint algorithm: one
 * eighth is walked, from the top to the diagonal, and the points of it that
 * lie in one row go to EIGHTHS(yoff, xa, xb) as one run, to be reflected
 * into the other seven by DGX_CIRCLE_EIGHTHS(). A screen that puts runs a
 * faster way walks the same, so that a circle has the same pixels on every
 * screen.
 */
#define DGX_CIRCLE_WALK(r, EIGHTHS)                                                                                      \
    do {                                                                                                                 \
        int dgx_f_   = 1 - (r);                                                                                          \
        int dgx_ddx_ = 1;                                                                                                \
        int dgx_ddy_ = -2 * (r);                                                                                         \
        int dgx_xs_  = 0;                                                                                                \
        int dgx_ys_  = (r);                                                                                              \
        int dgx_run_ = 0; /* the first point of the row the walk is in */                                                \
        while (dgx_xs_ < dgx_ys_) {                                                                                      \
            const int dgx_row_ = dgx_ys_;                                                                                \
            const int dgx_end_ = dgx_xs_;                                                                                \
            if (dgx_f_ >= 0) {                                                                                           \
                --dgx_ys_;                                                                                               \
                dgx_ddy_ += 2;                                                                                           \
                dgx_f_ += dgx_ddy_;                                                                                      \
            }                                                                                                            \
            ++dgx_xs_;                                                                                                   \
            dgx_ddx_ += 2;                                                                                               \
            dgx_f_ += dgx_ddx_;                                                                                          \
            if (dgx_ys_ != dgx_row_) {                                                                                   \
                EIGHTHS(dgx_row_, dgx_run_, dgx_end_);                                                                   \
                dgx_run_ = dgx_xs_;                                                                                      \
            }                                                                                                            \
        }                                                                                                                \
        EIGHTHS(dgx_ys_, dgx_run_, dgx_xs_);                                                                             \
    } while (0)

#define DGX_LINE_WALK(x1, y1, x2, y2, ROW, COLUMN, PIXEL)                                                                \
    do {                                                                                                                 \
        if ((y1) > (y2)) {                                                                                               \
            DGX_INT_SWAP(x1, x2);                                                                                        \
            DGX_INT_SWAP(y1, y2);                                                                                        \
        }                                                                                                                \
        const int dgx_adx_ = DGX_ABS((x2) - (x1));                                                                       \
        const int dgx_ady_ = (y2) - (y1);                                                                                \
        const int dgx_sx_  = (x1) < (x2) ? 1 : -1;                                                                       \
        int       dgx_err_ = dgx_adx_ - dgx_ady_;                                                                        \
        if (dgx_adx_ == dgx_ady_) {                                                                                      \
            /* the diagonal: a pixel a row, nothing to join */                                                           \
            for (; (y1) <= (y2); ++(y1), (x1) += dgx_sx_) PIXEL(x1, y1);                                                 \
        } else if (dgx_adx_ > dgx_ady_) {                                                                                \
            /* shallow: every step goes along x, and a row ends where the line goes down */                              \
            int dgx_run_ = (x1);                                                                                         \
            for (int dgx_steps_ = dgx_adx_; dgx_steps_; --dgx_steps_) {                                                  \
                const int dgx_e2_ = 2 * dgx_err_;                                                                        \
                dgx_err_ -= dgx_ady_;                                                                                    \
                if (dgx_e2_ <= dgx_adx_) {                                                                               \
                    ROW(dgx_run_, x1, y1);                                                                               \
                    dgx_err_ += dgx_adx_;                                                                                \
                    ++(y1);                                                                                              \
                    dgx_run_ = (x1) + dgx_sx_;                                                                           \
                }                                                                                                        \
                (x1) += dgx_sx_;                                                                                         \
            }                                                                                                            \
            ROW(dgx_run_, x1, y1);                                                                                       \
        } else {                                                                                                         \
            /* steep: every step goes down, and a column ends where the line goes to the side */                         \
            int dgx_run_ = (y1);                                                                                         \
            for (int dgx_steps_ = dgx_ady_; dgx_steps_; --dgx_steps_) {                                                  \
                const int dgx_e2_ = 2 * dgx_err_;                                                                        \
                dgx_err_ += dgx_adx_;                                                                                    \
                if (dgx_e2_ >= -dgx_ady_) {                                                                              \
                    COLUMN(x1, dgx_run_, y1);                                                                            \
                    dgx_err_ -= dgx_ady_;                                                                                \
                    (x1) += dgx_sx_;                                                                                     \
                    dgx_run_ = (y1) + 1;                                                                                 \
                }                                                                                                        \
                ++(y1);                                                                                                  \
            }                                                                                                            \
            COLUMN(x1, dgx_run_, y1);                                                                                    \
        }                                                                                                                \
    } while (0)

/* Whether a pen of this width, DGX_PEN_SOFT among its bits or not, has a soft edge on this screen: segment.c. */
bool dgx_pen_is_soft(dgx_screen_t *scr, int width);

/* the outline of a circle by the midpoint algorithm, by runs: see circles.c */
void dgx_draw_circle_runs(dgx_screen_t *scr, int x, int y, int r, uint32_t color);

/* a solid circle by the same walk, by rows: see circles.c */
void dgx_draw_solid_circle_rows(dgx_screen_t *scr, int x, int y, int r, uint32_t color);

/*
 * A solid circle with the soft edge of a pen, the dot of a soft pen of the width 2r + 1, on a virtual
 * screen of a byte a pixel; `cover` but for DGX_PEN_MAX. False where there is no soft edge, nothing drawn:
 * the hard circle is for it then. See segment.c.
 */
bool dgx_soft_circle(dgx_screen_t *scr, int x, int y, int r, uint32_t color, bool cover);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

#pragma once
/*
 * dgx_shape_priv.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Drawing of shape.c for other files of the library: the lines of a chart.
 */

#include "dgx_draw.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/* the most columns dgx_shape_columns() draws at a time */
#define DGX_SHAPE_COLUMNS 32

/*
 * The columns l..r of a line, open, straight or DGX_POLYLINE_MONOTONE, through
 * points whose x grows by 1/16 of a pixel or more, with a round joint at each
 * and round ends. `line` holds the points around the columns: all whose pieces
 * reach them with the width of the line, and for a curve one more on either
 * side. With `under`, the area between the line and the row `base`, in
 * sixteenths of a pixel, is painted first: above and below the row alike. A
 * line of one point has no area. Rows are counted from oy. For the
 * same l and r a pixel is the same whatever the clip. Takes 2 KB of stack and
 * no other memory.
 */
esp_err_t dgx_shape_columns(dgx_screen_t *scr, const dgx_polyline_t *line, const dgx_paint_t *under, int base, int oy, int l, int r);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

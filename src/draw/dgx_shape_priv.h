#pragma once
/*
 * dgx_shape_priv.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Shapes of shape.c for other drawing of the library: a chart draws its
 *  lines in strips of columns, and a line of a strip has to be the same
 *  numbers as the whole line there. An outline is counted from a pixel of its
 *  own; given the same pixel, two outlines that share pieces share their
 *  numbers.
 */

#include "dgx_draw.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/* dgx_draw_polyline_with(), the outline counted from the pixel (ox, oy); the polyline is checked by the caller */
esp_err_t dgx_shape_polyline_from(dgx_screen_t *scr, const dgx_polyline_t *l, int ox, int oy);

/*
 * The area between the way of an open polyline whose x grows, straight or
 * DGX_POLYLINE_MONOTONE, and the row `base`, in sixteenths of a pixel,
 * painted with `paint`; the outline counted from the pixel (ox, oy). Above and
 * below the row alike. A way of one point is no area.
 */
esp_err_t dgx_shape_under_from(dgx_screen_t *scr, const dgx_polyline_t *l, int base, const dgx_paint_t *paint, int ox, int oy);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

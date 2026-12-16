#pragma once
/*
 * dgx_chart.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Charts of values: lines, smooth curves and bars over a field with a grid,
 *  scales of round steps found from the values, drawn whole or only where some
 *  values have changed.
 */

#include <stdbool.h>
#include <stdint.h>

#include "dgx_draw.h"
#include "dgx_font.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/** A value of a series that is not there: a line breaks at it, and no bar stands there. */
#define DGX_CHART_GAP INT32_MIN

/** The kind of a series: straight from value to value. */
#define DGX_CHART_LINE 0
/**
 * The kind of a series: a smooth curve through the values that shows no peak
 * they do not have, the way DGX_POLYLINE_MONOTONE of dgx_draw_polyline_with()
 * goes.
 */
#define DGX_CHART_CURVE 1
/** The kind of a series: a bar at every value, from zero, or from the edge of the scale nearer zero. */
#define DGX_CHART_BARS 2

/** A flag of a series: the area between a line or a curve and zero painted with dgx_chart_series_t::area. */
#define DGX_CHART_AREA 0x1u
/** A flag of a series: not drawn, nor counted in a scale found from the values. */
#define DGX_CHART_HIDDEN 0x2u
/** A flag of a series: its values are of the right scale, dgx_chart_t::min[1] and max[1], not of the left one. */
#define DGX_CHART_RIGHT 0x4u

/** A flag of a chart: lines across the field at the steps of the left scale, or of the right one when no series is of the left. */
#define DGX_CHART_GRID 0x1u

/**
 * How dgx_chart_push() takes new values: they come in at the right, the
 * others move left by a place, and the oldest leaves at the left edge.
 */
#define DGX_CHART_SHIFT 0
/**
 * How dgx_chart_push() takes new values: they take the place of the oldest,
 * from left to right and round again, and nothing moves; the place after
 * the newest is left empty, a gap between the new values and the old.
 */
#define DGX_CHART_SWEEP 1

/** The scale on the left of a chart, of the series without DGX_CHART_RIGHT. */
#define DGX_CHART_LEFT_SCALE 0
/** The scale on the right of a chart, of the series with DGX_CHART_RIGHT. */
#define DGX_CHART_RIGHT_SCALE 1

/**
 * @brief A series of values of a chart.
 * Zero is the default of every member but the values.
 */
typedef struct dgx_chart_series_t {
    /**
     * dgx_chart_t::count values, the program's own: the chart reads them and
     * keeps no copy. The first one drawn, at the left, is values[first] of the
     * chart, and they go on round the end of the array to values[first - 1].
     * DGX_CHART_GAP where a value is not there.
     */
    int32_t    *values;
    int         kind;  /**< DGX_CHART_LINE, DGX_CHART_CURVE or DGX_CHART_BARS. */
    int         width; /**< Of a line, in sixteenths of a pixel, 0 for one pixel; of a bar, in sixteenths, 0 to share three quarters of the place of a value with the bars of the other series. */
    uint32_t    flags; /**< DGX_CHART_AREA, DGX_CHART_HIDDEN, DGX_CHART_RIGHT. */
    dgx_paint_t paint; /**< Of the line or the bars. */
    dgx_paint_t area;  /**< Of the area under a line, with DGX_CHART_AREA. */
    const char *name;  /**< The name of the series, for a legend; not drawn by the chart. */
} dgx_chart_series_t;

/**
 * @brief A chart: its field on the screen, its series and its scales.
 * Zero is the default of every member but the field, the series and the count.
 *
 * The places of the values across the field are evenly spaced: the first at
 * the middle of the first column of the field and the last at the middle of
 * the last; on a chart with bars, at the middles of equal cells, so that the
 * bars at the ends are whole. Up is more.
 */
typedef struct dgx_chart_t {
    int                 x, y, w, h; /**< The field, in pixels: the rectangle the chart draws in, all of it. */
    dgx_chart_series_t *series;     /**< The series, drawn in this order, each over the ones before. */
    int                 series_count;
    int                 count; /**< How many values a series has: the places across the field, at most 16 a pixel. */
    int                 first; /**< The index of the value drawn first, at the left: where a ring of values begins. */
    /**
     * The left scale, [0], and the right one, [1]: the value at the bottom of
     * the field and the one at its top. Equal, as they are by default, the
     * scale is found from the values; see dgx_chart_scale().
     */
    int32_t  min[2], max[2];
    int      step_px; /**< About how many pixels a step of a scale found from the values takes, 0 for 40. */
    uint32_t paper;   /**< The color of the field under everything. */
    uint32_t grid;    /**< The color of the lines of the grid. */
    int      grid_x;  /**< A line of the grid down the field at every grid_x-th value from the first, 0 for none. */
    uint32_t flags;   /**< DGX_CHART_GRID. */
    int      mode;    /**< How dgx_chart_push() takes values: DGX_CHART_SHIFT or DGX_CHART_SWEEP. */
    int      next;    /**< With DGX_CHART_SWEEP, the place the next values go to, left empty: kept by dgx_chart_push(). */
    /**
     * How many places the values have moved to the left, kept by
     * dgx_chart_push() with DGX_CHART_SHIFT: the lines of the grid down the
     * field and the marks of the bottom axis go with the values.
     */
    uint32_t shifted;
    /** The scales of the last drawing, kept by the calls that draw: dgx_chart_redraw() draws all when they change. */
    int32_t drawn_min[2], drawn_max[2];
    bool    drawn; /**< A drawing has been made: kept by the calls that draw. */
} dgx_chart_t;

/**
 * @brief A scale of a chart: its ends and the step of its marks and lines.
 */
typedef struct dgx_chart_scale_t {
    int32_t min;  /**< The value at the bottom of the field. */
    int32_t max;  /**< The value at its top. */
    int32_t step; /**< The step of the lines of the grid and of the marks of an axis, from the multiple of it nearest min upward. */
} dgx_chart_scale_t;

/**
 * @brief The scale a chart draws on one side: its ends and its step.
 *
 * Given by the chart, the ends are taken as they are, and the step is the
 * round one, 1, 2 or 5 times a power of ten, that makes a step of about
 * dgx_chart_t::step_px. Found from the values, the step is found the same
 * way from the smallest and the largest value of the series of that side that
 * are not hidden, and the ends are the multiples of it at or past them; zero
 * is one of the values when a series of the side has bars or an area. A
 * scale of no values runs from 0 to 1; one of values all alike, a step either
 * way of them.
 *
 * @param chart The chart.
 * @param side  DGX_CHART_LEFT_SCALE or DGX_CHART_RIGHT_SCALE.
 * @param scale Out: the scale.
 */
void dgx_chart_scale(const dgx_chart_t *chart, int side, dgx_chart_scale_t *scale);

/**
 * @brief Draws a chart: the paper of its field, the grid and every series that is not hidden.
 *
 * All of the field is drawn, and nothing outside it. The chart is drawn in
 * strips of columns of pixels, at most 32 wide and with a few dozen values
 * each, so a series of any length takes no memory of its own, and a strip is
 * drawn again the same.
 *
 * On a display behind a bus each part is written as it is drawn, the paper
 * first; draw the chart on a virtual screen as large as it and send that,
 * which also lets soft lines be mixed with what is under them.
 *
 * @param scr   The screen to draw on, of any depth.
 * @param chart The chart; the scales it is drawn with are kept in it.
 * @return ESP_OK; ESP_ERR_INVALID_ARG for a chart of no field, no count, more than 16 values a pixel of its width
 *         or a first value past the count, or a series of no values; ESP_ERR_NO_MEM when a shape gets no memory.
 */
esp_err_t dgx_chart_draw(dgx_screen_t *scr, dgx_chart_t *chart);

/**
 * @brief Draws again what some values of a chart change: the strips of dgx_chart_draw() that take them.
 *
 * The values are counted by their places, from 0 at the left, not by their
 * indices in the arrays. A strip that takes a value has every pixel of its
 * own drawn again, paper, grid and every series, so the chart is the same as
 * one drawn whole: where a line lies over itself, at a sharp turn, a value
 * may change a pixel farther off than the line reaches from it. A scale found from the values may change with them: then the whole
 * chart is drawn, and @p whole tells it, for the marks of its axes have to be
 * drawn again too. So is a chart not drawn yet.
 *
 * @param scr   The screen to draw on.
 * @param chart The chart.
 * @param from  The place of the first value that has changed.
 * @param n     How many values from it have changed.
 * @param whole Out, may be NULL: true when the whole chart has been drawn.
 * @return As dgx_chart_draw().
 */
esp_err_t dgx_chart_redraw(dgx_screen_t *scr, dgx_chart_t *chart, int from, int n, bool *whole);

/**
 * @brief Puts a new value into every series of a chart and draws what it changes.
 *
 * With DGX_CHART_SHIFT the values go in at dgx_chart_t::first, which moves
 * on by one: they are the last values now, and the oldest are gone. When the
 * places are a whole number of pixels apart and the screen can move a
 * picture, a virtual screen or a panel that scrolls itself (see
 * dgx_scroll()), the field is moved left by a place and the strips at its
 * ends are drawn again; otherwise, and once every few dozen values, the
 * whole chart is drawn. The marks of a bottom axis move with the values:
 * draw it again after every push.
 *
 * With DGX_CHART_SWEEP the values go to the place dgx_chart_t::next, and the
 * next place is left empty; only the strips of those two places are drawn.
 *
 * A chart not drawn yet, or one whose scale found from the values changes,
 * is drawn whole, and @p whole tells it: the axes have to be drawn again.
 *
 * @param scr    The screen to draw on.
 * @param chart  The chart.
 * @param values A value for every series, in their order, hidden ones too: DGX_CHART_GAP for none.
 * @param whole  Out, may be NULL: true when the whole chart has been drawn for a scale or a first drawing.
 * @return As dgx_chart_draw().
 */
esp_err_t dgx_chart_push(dgx_screen_t *scr, dgx_chart_t *chart, const int32_t *values, bool *whole);

/** Where an axis of a chart is: along the left edge of its field, with the marks of the left scale. */
#define DGX_CHART_AXIS_LEFT 0
/** Where an axis of a chart is: along the right edge of its field, with the marks of the right scale. */
#define DGX_CHART_AXIS_RIGHT 1
/** Where an axis of a chart is: along the bottom edge of its field, with marks at places. */
#define DGX_CHART_AXIS_BOTTOM 2

/** A flag of an axis: a line along the edge of the field, just outside it. */
#define DGX_CHART_AXIS_LINE 0x1u
/** A flag of an axis: the band it takes filled with its paper first, so that marks drawn again leave nothing of the old ones. */
#define DGX_CHART_AXIS_PAPER 0x2u

/**
 * @brief An axis of a chart: ticks and labels outside an edge of its field.
 * Zero is the default of every member.
 *
 * The labels of the left and the right axis are the values of the steps of
 * the scale, the same steps as the lines of the grid, written with
 * @c decimals digits after the point: 254 with 1 is "25.4", so values kept in
 * tenths read as units. The bottom axis has a mark at every @c every-th
 * place, counted with the values as the lines of the grid are.
 */
typedef struct dgx_chart_axis_t {
    int                       side;  /**< DGX_CHART_AXIS_LEFT, DGX_CHART_AXIS_RIGHT or DGX_CHART_AXIS_BOTTOM. */
    uint32_t                  flags; /**< DGX_CHART_AXIS_LINE, DGX_CHART_AXIS_PAPER. */
    uint32_t                  color; /**< Of the line and the ticks. */
    uint32_t                  paper; /**< With DGX_CHART_AXIS_PAPER, of the band. */
    int                       tick;  /**< How long a tick is, pixels, out from the edge; 0 for none. */
    int                       gap;   /**< Pixels between the ticks and the labels. */
    const dgx_font_context_t *text;  /**< The font and the color of the labels, upright; NULL for none. */
    int                       decimals; /**< Digits after the point, 0 to 9. */
    const char               *unit;     /**< Written after every number: "°", " %"; NULL for none. */
    /**
     * Of the bottom axis: a mark at every @c every-th place; 0 for those of
     * the grid of the chart, or without one, as often as the labels leave
     * room for.
     */
    int every;
    /**
     * Of the bottom axis: writes the label of a place into @p buf, of
     * @p size bytes; NULL for the number of the place counted with the
     * values, dgx_chart_t::shifted + place.
     */
    void (*label)(const dgx_chart_t *chart, int place, char *buf, int size, void *user_data);
    void *user_data; /**< Given to @c label. */
} dgx_chart_axis_t;

/**
 * @brief How far an axis reaches out from the edge of the field, pixels: the line, the tick, the gap and the labels.
 *
 * The labels of a left or a right axis also stand half their height above
 * the top of the field and below its bottom; those of a bottom axis half
 * their width past its ends. Leave room for that around the chart.
 *
 * @param chart The chart.
 * @param axis  The axis.
 * @return The width of a left or a right axis, the height of a bottom one.
 */
int dgx_chart_axis_size(const dgx_chart_t *chart, const dgx_chart_axis_t *axis);

/**
 * @brief Draws an axis of a chart: its line, ticks and labels, outside the field.
 *
 * The marks are of the scale the chart is drawn with now; after a drawing
 * whose scale has changed, draw the axes again, with DGX_CHART_AXIS_PAPER so
 * that the old labels go.
 *
 * @param scr   The screen to draw on.
 * @param chart The chart.
 * @param axis  The axis.
 * @return ESP_OK; ESP_ERR_INVALID_ARG for a chart that dgx_chart_draw() would refuse or an axis of no side.
 */
esp_err_t dgx_chart_axis_draw(dgx_screen_t *scr, const dgx_chart_t *chart, const dgx_chart_axis_t *axis);

/**
 * @brief A pie chart, or a ring of one, for dgx_chart_pie_draw().
 * Zero is the default of every member but the centre, the outer radius, the values and their paints.
 */
typedef struct dgx_chart_pie_t {
    int                x, y;             /**< The centre, in sixteenths of a pixel, as of dgx_fill_ring_with(). */
    int                r_inner, r_outer; /**< The radii, in sixteenths of a pixel; r_inner 0 for a pie, more for a ring. */
    const int32_t     *values;           /**< The values; a slice for every one above 0, as large a share of the circle as of their sum. */
    int                count;            /**< How many values. */
    const dgx_paint_t *paints;           /**< A paint for every value. */
    float              turn;             /**< Degrees clockwise from the top where the first slice begins; the slices go on clockwise. */
    int                gap;              /**< Sixteenths of a pixel between two slices, at the outer edge; 0 for none. */
} dgx_chart_pie_t;

/**
 * @brief Draws a pie chart: a slice of a circle, or of a ring, for every value above 0, by its share of their sum.
 *
 * Without a gap, a slice is drawn on to the middle of the next one, which is
 * drawn over it, and the first one back to the middle of the last: where two slices meet,
 * the soft edge of the one drawn over lies on the other, and nothing of what
 * is under them shows through, unless the one drawn over is translucent.
 * What lies around the slices and in the gaps is not drawn.
 *
 * @param scr The screen to draw on, of any depth.
 * @param pie The pie.
 * @return ESP_OK, also for values none of which is above 0; ESP_ERR_INVALID_ARG for no values, no paints or no
 *         outer radius; what dgx_fill_ring_with() returns.
 */
esp_err_t dgx_chart_pie_draw(dgx_screen_t *scr, const dgx_chart_pie_t *pie);

/**
 * @brief Where a place of a chart is across the screen, in sixteenths of a pixel: the middle of its value.
 * @param chart The chart.
 * @param place The place, from 0 at the left.
 * @return The x of the place, in sixteenths of a pixel of the screen.
 */
int dgx_chart_x_of(const dgx_chart_t *chart, int place);

/**
 * @brief Where a value of a scale is on the screen, in sixteenths of a pixel.
 * @param scale The scale, from dgx_chart_scale().
 * @param chart The chart, for its field.
 * @param value The value; one past the scale lies past the field.
 * @return The y of the value, in sixteenths of a pixel of the screen.
 */
int dgx_chart_y_of(const dgx_chart_scale_t *scale, const dgx_chart_t *chart, int32_t value);

/**
 * @brief The place of a chart nearest a column of the screen: of a touch, a cursor.
 * @param chart The chart.
 * @param x     The column, in pixels of the screen.
 * @return The place, from 0 to count - 1.
 */
int dgx_chart_place_at(const dgx_chart_t *chart, int x);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

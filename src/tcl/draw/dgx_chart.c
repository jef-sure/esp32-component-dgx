/*
 * dgx_chart.c
 *
 *  The commands dgx of the Tcl interpreter for charts of values, described
 *  in dgx_chart.tcmd: a chart made, its series and their values, drawn by
 *  dgx_chart.h. A chart a script makes is a record in the drawing memory,
 *  with up to eight series, each with an array of its values there too; its
 *  colors are kept as 0xRRGGBB and made colors of a screen when it is drawn,
 *  so one chart is drawn on any screen.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../dgx_tcl_priv.h"
#include "../vector/vector_priv.h"
#include "dgx_chart.h"
#include "dgx_tcl_draw.h"
#include "draw_memory.h"

#include "dgx_chart_tcl.h"

/* the series a chart may have */
#define SERIES_MAX 8
/* the largest side of a field in pixels */
#define SIDE_MAX 32767
/* how far a field may reach from 0 on a screen, in pixels: the charts of DGX keep their places in sixteenths in 16 bits */
#define FIELD_MAX 2047
/* the longest unit of an axis and label of a bottom axis, in bytes: a label of DGX, a number and its unit, has 47 */
#define UNIT_MAX  15
#define LABEL_MAX 47

/* an axis the chart remembers and draws again itself: its colors 0xRRGGBB, its unit and labels in the drawing memory */
typedef struct
{
    bool              on;
    dgx_chart_axis_t  axis;
    int32_t           color, paper; /* paper -1 for none */
    const dgx_font_t *font;         /* NULL for no labels */
    bool              held;         /* the font is of a pack, and this axis one of its holders */
    char             *text;         /* the unit and the labels of a bottom axis, each ended by a 0 */
    size_t            text_size;    /* 0 for a text the axis does not own */
    int               labels;       /* how many labels follow the unit, or are in the list */
    /* of an axis of a chart the program lends, drawn within its command: the labels read from the words of the call */
    dgx_tcl_call_t *call;
    dgx_tcl_list_t  list;
} chart_axis_t;

struct dgx_tcl_chart_t
{
    dgx_chart_t       *chart; /* the chart drawn: made, or one the program lends */
    dgx_chart_t        made;  /* the chart of a script */
    dgx_chart_series_t series[SERIES_MAX];
    /* of a chart a script made: the colors 0xRRGGBB of the paper, the grid and each series, -1 for none */
    int32_t           paper, grid;
    int32_t           color[SERIES_MAX], area[SERIES_MAX], mix[SERIES_MAX];
    chart_axis_t      axes[3]; /* by dgx_chart_axis_t::side */
    bool              own;     /* made by a script: its colors and arrays are its own */
    dgx_tcl_memory_t *memory;  /* where the record and the arrays go back to */
};

/* a color 0xRRGGBB of a screen; false with the error set */
static bool color_ok(dgx_tcl_call_t *call, int32_t rgb)
{
    if (rgb >= 0 && rgb <= 0xffffff) return true;
    dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
    return false;
}

static uint32_t on(const dgx_screen_t *scr, int32_t rgb)
{
    return dgx_screen_rgb(scr, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
}

/* the screen a value refers to; NULL with the error set */
static dgx_screen_t *screen_of(dgx_tcl_call_t *call, dgx_tcl_value_t value)
{
    void *screen;
    return dgx_tcl_value_ref(call, value, &dgx_tcl_draw_screen_type, &screen) == DGX_TCL_OK ? (dgx_screen_t *)screen : NULL;
}

/*
 * The charts a program lends: its own dgx_chart_t, which it set up and whose values are its own. A command takes one for
 * the call by a view of it, which remembers nothing: its axes are drawn when a script asks, as a program in C draws
 * them.
 */
const dgx_tcl_type_t dgx_tcl_chart_type = {"chart", NULL, NULL};

/* a chart a command works on: the chart drawn, and the record of a chart of a script, NULL for one the program lends */
typedef struct
{
    dgx_chart_t     *chart;
    dgx_tcl_chart_t *rec;
} chart_view_t;

/* the chart a word refers to, one the program lends or one a script made; false with the error set */
static bool chart_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, chart_view_t *v)
{
    void *object;
    /* a value tried one way may be tried another: a word that is neither keeps the error of a chart of a script */
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_chart_type, &object) == DGX_TCL_OK) {
        *v = (chart_view_t){.chart = object};
        return true;
    }
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_charts_chart_type, &object) != DGX_TCL_OK) return false;
    dgx_tcl_chart_t *c = object;
    *v                 = (chart_view_t){.chart = c->chart, .rec = c};
    return true;
}

/* whether n names a series of the chart; false with the error set */
static bool series_ok(dgx_tcl_call_t *call, const dgx_chart_t *chart, int32_t n)
{
    if (n >= 0 && n < chart->series_count) return true;
    if (!chart->series_count) dgx_tcl_error(call, DGX_TCL_LIT("the chart has no series"));
    else dgx_tcl_errorf(call, "no series %d: the chart has %d, from 0", (int)n, chart->series_count);
    return false;
}

/* the colors of a chart a script made, as colors of the screen it is drawn on */
static void colors_for(dgx_tcl_chart_t *c, const dgx_screen_t *scr)
{
    if (!c) return;
    c->chart->paper = on(scr, c->paper);
    c->chart->grid  = c->grid >= 0 ? on(scr, c->grid) : 0;
    for (int i = 0; i < c->chart->series_count; ++i) {
        dgx_chart_series_t *s = &c->series[i];
        s->paint.color        = on(scr, c->color[i]);
        if (c->mix[i] >= 0) s->paint.paper = on(scr, c->mix[i]);
        if (c->area[i] >= 0) s->area.color = on(scr, c->area[i]);
    }
}

/* what a drawing of a chart returned, as a result or an error of Tcl */
static dgx_tcl_status_t drawn(dgx_tcl_call_t *call, esp_err_t err)
{
    if (err == ESP_OK) return DGX_TCL_OK;
    /* an error of DGX with its code, as ESP_ERR ESP_ERR_NO_MEM 257 */
    if (err == ESP_ERR_NO_MEM) return dgx_tcl_error_code(call, "no memory for a shape of the chart", "ESP_ERR", "ESP_ERR_NO_MEM", err);
    if (err == ESP_ERR_INVALID_ARG)
        return dgx_tcl_error_code(call, "the chart can not be drawn: its field, count, first place or a series without values is wrong", "ESP_ERR",
                                  "ESP_ERR_INVALID_ARG", err);
    return dgx_tcl_error_code(call, "the chart can not be drawn", "ESP_ERR", esp_err_to_name(err), err);
}

/* the label of a place of a bottom axis: the label of the list at the place counted with the values, round the list */
static void axis_label(const dgx_chart_t *chart, int place, char *buf, int size, void *user_data)
{
    const chart_axis_t *a = user_data;
    const uint32_t      k = (chart->shifted + (uint32_t)place) % (uint32_t)a->labels;
    if (a->call) {
        dgx_tcl_str_t t;
        if (dgx_tcl_value_str(a->call, dgx_tcl_list_item(a->list, k), &t) == DGX_TCL_OK) snprintf(buf, (size_t)size, "%.*s", (int)t.len, t.text);
        return;
    }
    const char *t = a->text + strlen(a->text) + 1;
    for (uint32_t i = k; i; --i)
        t += strlen(t) + 1;
    snprintf(buf, (size_t)size, "%s", t);
}

/* an axis the chart remembers, drawn on a screen */
static esp_err_t axis_draw(dgx_screen_t *scr, dgx_chart_t *chart, chart_axis_t *a)
{
    dgx_font_context_t text = {.scr = scr, .font = a->font, .color = on(scr, a->color)};
    dgx_chart_axis_t   axis = a->axis;
    axis.color              = text.color;
    if (a->paper >= 0) {
        axis.paper = text.bg = on(scr, a->paper);
        text.flags           = DGX_FONT_BG;
    }
    axis.text      = a->font ? &text : NULL;
    axis.unit      = a->text && a->text[0] ? a->text : NULL;
    axis.label     = a->labels ? axis_label : NULL;
    axis.user_data = a;
    return dgx_chart_axis_draw(scr, chart, &axis);
}

/* the axes the chart remembers drawn again: all of them after a drawing of the whole chart, else the bottom one */
static esp_err_t axes_again(dgx_screen_t *scr, dgx_tcl_chart_t *c, bool whole)
{
    if (!c) return ESP_OK;
    for (int i = 0; i < 3; ++i) {
        if (!c->axes[i].on || (!whole && i != DGX_CHART_AXIS_BOTTOM)) continue;
        const esp_err_t err = axis_draw(scr, c->chart, &c->axes[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

void dgx_tcl_charts_release(dgx_tcl_chart_t *c)
{
    for (int i = 0; i < 3; ++i) {
        dgx_tcl_draw_free(c->memory, c->axes[i].text, c->axes[i].text_size);
        if (c->axes[i].held) dgx_tcl_draw_record_release(c->axes[i].font);
    }
    if (!c->own) return;
    const size_t bytes = (size_t)c->chart->count * sizeof(int32_t);
    for (int i = 0; i < c->chart->series_count; ++i)
        dgx_tcl_draw_free(c->memory, c->series[i].values, bytes);
    dgx_tcl_draw_free(c->memory, c, sizeof *c);
}

dgx_tcl_status_t dgx_tcl_charts_chart_new(dgx_tcl_call_t *call, int32_t x, int32_t y, int32_t width, int32_t height, int32_t count, int32_t paper,
                                      int32_t grid, int32_t gridx, int32_t min, int32_t max, int32_t rmin, int32_t rmax, int32_t step, bool sweep)
{
    if (width < 1 || height < 1 || width > SIDE_MAX || height > SIDE_MAX)
        return dgx_tcl_errorf(call, "bad field %dx%d: each side must be from 1 to %d", (int)width, (int)height, SIDE_MAX);
    if ((int64_t)x < -FIELD_MAX || (int64_t)y < -FIELD_MAX || (int64_t)x + width > FIELD_MAX || (int64_t)y + height > FIELD_MAX)
        return dgx_tcl_errorf(call, "bad field at %d %d of %dx%d: a chart must lie within %d pixels", (int)x, (int)y, (int)width, (int)height,
                              FIELD_MAX);
    if (count < 1) return dgx_tcl_errorf(call, "bad count %d: a chart has at least one place", (int)count);
    if (count > 1 && count - 1 > (width - 1) * DGX_SUBPIXEL)
        return dgx_tcl_errorf(call, "%d values do not fit %d pixels: at most %d a pixel", (int)count, (int)width, DGX_SUBPIXEL);
    if (!color_ok(call, paper) || (grid != -1 && !color_ok(call, grid))) return DGX_TCL_ERROR;
    if (gridx < 0 || step < 0) return dgx_tcl_error(call, DGX_TCL_LIT("-gridx and -step are counts, from 0"));
    dgx_tcl_memory_t *memory;
    dgx_tcl_chart_t  *c = dgx_tcl_draw_alloc(call, sizeof *c, "a chart", "charts", &memory);
    if (!c) return DGX_TCL_ERROR;
    c->memory = memory;
    c->own    = true;
    c->paper  = paper;
    c->grid   = grid;
    c->chart  = &c->made;
    c->made   = (dgx_chart_t){
          .x       = (int)x,
          .y       = (int)y,
          .w       = (int)width,
          .h       = (int)height,
          .series  = c->series,
          .count   = (int)count,
          .min     = {(int32_t)min, (int32_t)rmin},
          .max     = {(int32_t)max, (int32_t)rmax},
          .step_px = (int)step,
          .grid_x  = (int)gridx,
          .flags   = grid != -1 ? DGX_CHART_GRID : 0u,
          .mode    = sweep ? DGX_CHART_SWEEP : DGX_CHART_SHIFT
    };
    return dgx_tcl_return_ref(call, &dgx_tcl_charts_chart_type, c);
}

dgx_tcl_status_t dgx_tcl_charts_chart_series(dgx_tcl_call_t *call, dgx_tcl_value_t chart, dgx_tcl_charts_kind_t kind, int32_t color, float width,
                                       int32_t area, bool right, bool hidden, bool soft, int32_t opacity, int32_t paper)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    dgx_tcl_chart_t *c       = v.rec;
    static const int kinds[] = {
        [DGX_TCL_CHARTS_KIND_LINE] = DGX_CHART_LINE, [DGX_TCL_CHARTS_KIND_CURVE] = DGX_CHART_CURVE, [DGX_TCL_CHARTS_KIND_BARS] = DGX_CHART_BARS};
    if (!c) return dgx_tcl_error(call, DGX_TCL_LIT("the program set up this chart: its series are its own"));
    const int n = v.chart->series_count;
    if (n == SERIES_MAX) return dgx_tcl_errorf(call, "a chart has at most %d series", SERIES_MAX);
    if (!color_ok(call, color) || (area != -1 && !color_ok(call, area)) || (paper != -1 && !color_ok(call, paper))) return DGX_TCL_ERROR;
    if (opacity < 0 || opacity > 255) return dgx_tcl_errorf(call, "bad opacity %d: must be from 0 to 255", (int)opacity);
    if (!(width >= 0.0f && width <= 255.0f)) return dgx_tcl_errorf(call, "bad width %g: must be from 0 to 255 pixels", (double)width);
    int32_t *values = dgx_tcl_draw_alloc_in(call, c->memory, (size_t)v.chart->count * sizeof(int32_t), "the values of a series");
    if (!values) return DGX_TCL_ERROR;
    for (int i = 0; i < v.chart->count; ++i)
        values[i] = DGX_CHART_GAP;
    dgx_chart_series_t *s = &c->series[n];
    *s                    = (dgx_chart_series_t){.values = values, .kind = kinds[kind], .width = (int)lroundf(width * 16.0f)};
    if (area != -1) s->flags |= DGX_CHART_AREA;
    if (right) s->flags |= DGX_CHART_RIGHT;
    if (hidden) s->flags |= DGX_CHART_HIDDEN;
    if (soft) s->paint.flags |= DGX_PAINT_SOFT;
    if (opacity != 255) s->paint.flags |= DGX_PAINT_OPACITY, s->paint.opacity = (uint8_t)opacity;
    if (paper != -1) s->paint.flags |= DGX_PAINT_PAPER;
    c->color[n] = color, c->area[n] = area, c->mix[n] = paper;
    v.chart->series_count = n + 1;
    return dgx_tcl_return_int(call, n);
}

dgx_tcl_status_t dgx_tcl_charts_chart_hide(dgx_tcl_call_t *call, dgx_tcl_value_t chart, int32_t series, bool hide)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    if (!series_ok(call, v.chart, series)) return DGX_TCL_ERROR;
    if (hide) v.chart->series[series].flags |= DGX_CHART_HIDDEN;
    else v.chart->series[series].flags &= ~DGX_CHART_HIDDEN;
    return DGX_TCL_OK;
}

/* a value of a chart: an integer, or an empty word for none */
static bool value_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, int32_t *x)
{
    dgx_tcl_str_t t;
    /* a number needs no text, which would be kept until the command ends */
    if (word.kind == DGXT_INT) {
        *x = word.i;
        return true;
    }
    if (dgx_tcl_value_str(call, word, &t) != DGX_TCL_OK) return false;
    *x = DGX_CHART_GAP;
    return !t.len || dgx_tcl_value_int(call, word, x) == DGX_TCL_OK;
}

/* element i of a vector of numbers, counted row by row; a float loses its fraction, as in vector copy */
static int32_t number_at(const dgx_tcl_vector_t *v, uint32_t i)
{
    if (v->stride != v->width) i = i / v->width * v->stride + i % v->width;
    switch (v->kind) {
    case DGX_TCL_VECTOR_INT8:
        return ((const int8_t *)v->data)[i];
    case DGX_TCL_VECTOR_UINT8:
        return ((const uint8_t *)v->data)[i];
    case DGX_TCL_VECTOR_INT16:
        return ((const int16_t *)v->data)[i];
    case DGX_TCL_VECTOR_UINT16:
        return ((const uint16_t *)v->data)[i];
    case DGX_TCL_VECTOR_UINT1:
    case DGX_TCL_VECTOR_UINT4:
        return dgxt_vector_small_at(v, i);
    case DGX_TCL_VECTOR_FLOAT:
        return (int32_t)((const float *)v->data)[i];
    default:
        return ((const int32_t *)v->data)[i];
    }
}

/* the values of a series from a vector; a value that is not there is DGX_CHART_GAP, the least int32 */
static dgx_tcl_status_t values_of_vector(dgx_tcl_call_t *call, const dgx_chart_t *chart, int32_t series, const dgx_tcl_vector_t *vector)
{
    if (vector->kind >= DGX_TCL_VECTOR_RGB565) return dgx_tcl_error(call, DGX_TCL_LIT("the values of a chart are numbers, not colors"));
    if (vector->count != (uint32_t)chart->count)
        return dgx_tcl_errorf(call, "%u values to a chart of %d places", (unsigned)vector->count, chart->count);
    for (int i = 0; i < chart->count; ++i)
        chart->series[series].values[(chart->first + i) % chart->count] = number_at(vector, (uint32_t)i);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_charts_chart_values(dgx_tcl_call_t *call, dgx_tcl_value_t chart, int32_t series, dgx_tcl_value_t given)
{
    chart_view_t   v;
    dgx_tcl_list_t values;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    if (!series_ok(call, v.chart, series)) return DGX_TCL_ERROR;
    const dgx_tcl_vector_t *vector = dgx_tcl_draw_vector_of(call, given);
    if (vector) return values_of_vector(call, v.chart, series, vector);
    if (dgx_tcl_value_list(call, given, &values) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const size_t n = dgx_tcl_list_count(values);
    if (n != (size_t)v.chart->count) return dgx_tcl_errorf(call, "%u values to a chart of %d places", (unsigned)n, v.chart->count);
    int32_t *a = v.chart->series[series].values;
    /* first the words, then the array: a word that is no number leaves the values as they were */
    int32_t x;
    for (size_t i = 0; i < n; ++i)
        if (!value_of(call, dgx_tcl_list_item(values, i), &x)) return DGX_TCL_ERROR;
    for (size_t i = 0; i < n; ++i) {
        value_of(call, dgx_tcl_list_item(values, i), &x);
        a[(v.chart->first + (int)i) % v.chart->count] = x;
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_charts_chart_draw(dgx_tcl_call_t *call, dgx_tcl_value_t screen, dgx_tcl_value_t chart)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    dgx_tcl_chart_t *c   = v.rec;
    dgx_screen_t    *scr = screen_of(call, screen);
    if (!scr) return DGX_TCL_ERROR;
    colors_for(c, scr);
    if (drawn(call, dgx_chart_draw(scr, v.chart)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return drawn(call, axes_again(scr, c, true));
}

dgx_tcl_status_t dgx_tcl_charts_chart_push(dgx_tcl_call_t *call, dgx_tcl_value_t screen, dgx_tcl_value_t chart, dgx_tcl_list_t values)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    dgx_tcl_chart_t *c   = v.rec;
    dgx_screen_t    *scr = screen_of(call, screen);
    if (!scr) return DGX_TCL_ERROR;
    /* a chart the program lends may have more series than the values a push holds */
    if (v.chart->series_count > SERIES_MAX)
        return dgx_tcl_errorf(call, "dgx chart push takes at most %d values: the chart has %d series", SERIES_MAX, v.chart->series_count);
    const size_t n = dgx_tcl_list_count(values);
    if (n != (size_t)v.chart->series_count) return dgx_tcl_errorf(call, "%u values to a chart of %d series", (unsigned)n, v.chart->series_count);
    int32_t x[SERIES_MAX];
    for (size_t i = 0; i < n; ++i)
        if (!value_of(call, dgx_tcl_list_item(values, i), &x[i])) return DGX_TCL_ERROR;
    bool whole = false;
    colors_for(c, scr);
    if (drawn(call, dgx_chart_push(scr, v.chart, x, &whole)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* the marks of a bottom axis move with the values; a chart drawn whole has every axis drawn again */
    if ((whole || v.chart->mode == DGX_CHART_SHIFT) && drawn(call, axes_again(scr, c, whole)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, whole);
}

dgx_tcl_status_t dgx_tcl_charts_chart_redraw(dgx_tcl_call_t *call, dgx_tcl_value_t screen, dgx_tcl_value_t chart, int32_t from, int32_t n)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    dgx_tcl_chart_t *c   = v.rec;
    dgx_screen_t    *scr = screen_of(call, screen);
    if (!scr) return DGX_TCL_ERROR;
    if (from < 0 || n < 1 || from > v.chart->count - n)
        return dgx_tcl_errorf(call, "bad places from %d, %d of them: the chart has %d, from 0", (int)from, (int)n, v.chart->count);
    bool whole = false;
    colors_for(c, scr);
    if (drawn(call, dgx_chart_redraw(scr, v.chart, (int)from, (int)n, &whole)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (whole && drawn(call, axes_again(scr, c, true)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, whole);
}

/* the font a word names, NULL for {}; false with the error set */
static bool font_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, const dgx_font_t **font)
{
    dgx_tcl_str_t t;
    void         *f = NULL;
    if (dgx_tcl_value_str(call, word, &t) != DGX_TCL_OK) return false;
    if (t.len && dgx_tcl_value_ref(call, word, &dgx_tcl_draw_font_type, &f) != DGX_TCL_OK) return false;
    *font = f;
    return true;
}

/* the words an axis and its size share, into an axis; false with the error set */
static bool axis_of(dgx_tcl_call_t *call, dgx_tcl_charts_side_t side, bool line, int32_t tick, int32_t gap, int32_t decimals, dgx_chart_axis_t *axis)
{
    static const int sides[] = {[DGX_TCL_CHARTS_SIDE_LEFT]   = DGX_CHART_AXIS_LEFT,
                                [DGX_TCL_CHARTS_SIDE_RIGHT]  = DGX_CHART_AXIS_RIGHT,
                                [DGX_TCL_CHARTS_SIDE_BOTTOM] = DGX_CHART_AXIS_BOTTOM};
    if (decimals < 0 || decimals > 9) {
        dgx_tcl_errorf(call, "bad decimals %d: must be from 0 to 9", (int)decimals);
        return false;
    }
    if (tick < 0 || gap < 0 || tick > 255 || gap > 255) {
        dgx_tcl_error(call, DGX_TCL_LIT("-tick and -gap are pixels, from 0 to 255"));
        return false;
    }
    *axis = (dgx_chart_axis_t){
        .side = sides[side], .flags = line ? DGX_CHART_AXIS_LINE : 0u, .tick = (int)tick, .gap = (int)gap, .decimals = (int)decimals};
    return true;
}

dgx_tcl_status_t dgx_tcl_charts_chart_axis(dgx_tcl_call_t *call, dgx_tcl_value_t screen, dgx_tcl_value_t chart, dgx_tcl_charts_side_t side,
                                     dgx_tcl_value_t font, int32_t color, bool line, int32_t paper, int32_t tick, int32_t gap, int32_t decimals,
                                     dgx_tcl_str_t unit, int32_t every, dgx_tcl_list_t labels)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    dgx_tcl_chart_t *c   = v.rec;
    dgx_screen_t    *scr = screen_of(call, screen);
    chart_axis_t     a   = {.on = true, .color = color, .paper = paper};
    if (!scr || !font_of(call, font, &a.font) || !axis_of(call, side, line, tick, gap, decimals, &a.axis)) return DGX_TCL_ERROR;
    if (!color_ok(call, color) || (paper != -1 && !color_ok(call, paper))) return DGX_TCL_ERROR;
    if (every < 0) return dgx_tcl_errorf(call, "bad -every %d: a count, from 0", (int)every);
    if (unit.len > UNIT_MAX) return dgx_tcl_errorf(call, "a unit of %u bytes: at most %d", (unsigned)unit.len, UNIT_MAX);
    const size_t n      = dgx_tcl_list_count(labels);
    const bool   bottom = a.axis.side == DGX_CHART_AXIS_BOTTOM;
    if (n && !bottom) return dgx_tcl_error(call, DGX_TCL_LIT("-labels are of a bottom axis"));
    if (every && !bottom) return dgx_tcl_error(call, DGX_TCL_LIT("-every is of a bottom axis"));
    size_t size = unit.len + 1;
    for (size_t i = 0; i < n; ++i) {
        dgx_tcl_str_t t;
        if (dgx_tcl_value_str(call, dgx_tcl_list_item(labels, i), &t) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (t.len > LABEL_MAX) return dgx_tcl_errorf(call, "a label of %u bytes: at most %d", (unsigned)t.len, LABEL_MAX);
        size += t.len + 1;
    }
    if (paper != -1) a.axis.flags |= DGX_CHART_AXIS_PAPER;
    a.axis.every = (int)every;
    a.labels     = (int)n;
    colors_for(c, scr);
    if (!c) {
        /* a chart the program lends remembers no axis and takes no memory: the unit on the stack, the labels read from the words */
        char u[UNIT_MAX + 2] = {0};
        memcpy(u, unit.text, unit.len);
        a.text = u;
        a.call = call;
        a.list = labels;
        return drawn(call, axis_draw(scr, v.chart, &a));
    }
    /* the unit and the labels, each ended by a 0, in one piece of the memory of the chart; the old axis goes first */
    chart_axis_t *kept = &c->axes[a.axis.side];
    dgx_tcl_draw_free(c->memory, kept->text, kept->text_size);
    if (kept->held) dgx_tcl_draw_record_release(kept->font);
    *kept = (chart_axis_t){0};
    if (!(a.text = dgx_tcl_draw_alloc_in(call, c->memory, size, "the labels of an axis"))) return DGX_TCL_ERROR;
    a.text_size = size;
    memcpy(a.text, unit.text, unit.len);
    char *at = a.text + unit.len + 1;
    for (size_t i = 0; i < n; ++i) {
        dgx_tcl_str_t t;
        dgx_tcl_value_str(call, dgx_tcl_list_item(labels, i), &t);
        memcpy(at, t.text, t.len);
        at += t.len + 1;
    }
    *kept = a;
    /* a font of a pack stays while the axis draws with it, though the script lets its last reference go */
    kept->held = dgx_tcl_draw_record_hold(a.font);
    return drawn(call, axis_draw(scr, v.chart, kept));
}

dgx_tcl_status_t dgx_tcl_charts_chart_axissize(dgx_tcl_call_t *call, dgx_tcl_value_t chart, dgx_tcl_charts_side_t side, dgx_tcl_value_t font, bool line,
                                         int32_t tick, int32_t gap, int32_t decimals, dgx_tcl_str_t unit)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    const dgx_font_t *f;
    dgx_chart_axis_t  axis;
    char              u[32];
    if (!font_of(call, font, &f) || !axis_of(call, side, line, tick, gap, decimals, &axis)) return DGX_TCL_ERROR;
    if (unit.len > UNIT_MAX) return dgx_tcl_errorf(call, "a unit of %u bytes: at most %d", (unsigned)unit.len, UNIT_MAX);
    memcpy(u, unit.text, unit.len);
    u[unit.len]                   = 0;
    const dgx_font_context_t text = {.font = f};
    axis.text                     = f ? &text : NULL;
    axis.unit                     = unit.len ? u : NULL;
    return dgx_tcl_return_int(call, dgx_chart_axis_size(v.chart, &axis));
}

dgx_tcl_status_t dgx_tcl_charts_chart_scale(dgx_tcl_call_t *call, dgx_tcl_value_t chart, dgx_tcl_charts_which_t which)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    dgx_chart_scale_t sc;
    dgx_chart_scale(v.chart, which == DGX_TCL_CHARTS_WHICH_RIGHT ? DGX_CHART_RIGHT_SCALE : DGX_CHART_LEFT_SCALE, &sc);
    if (dgx_tcl_append_int(call, sc.min) != DGX_TCL_OK || dgx_tcl_append_int(call, sc.max) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, sc.step);
}

dgx_tcl_status_t dgx_tcl_charts_chart_place(dgx_tcl_call_t *call, dgx_tcl_value_t chart, int32_t x)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, dgx_chart_place_at(v.chart, (int)x));
}

/* sixteenths of a pixel as pixels of the words of dgx: a whole x is the middle of pixel x */
static float pixels_of(int v16)
{
    return (float)(v16 - 8) / 16.0f;
}

dgx_tcl_status_t dgx_tcl_charts_chart_at(dgx_tcl_call_t *call, dgx_tcl_value_t chart, int32_t place, dgx_tcl_list_t args)
{
    chart_view_t v;
    if (!chart_of(call, chart, &v)) return DGX_TCL_ERROR;
    const size_t n = dgx_tcl_list_count(args);
    if (n != 0 && n != 2) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"dgx chart at chart place ?left|right value?\""));
    if (place < 0 || place >= v.chart->count) return dgx_tcl_errorf(call, "no place %d: the chart has %d, from 0", (int)place, v.chart->count);
    if (dgx_tcl_append_float(call, pixels_of(dgx_chart_x_of(v.chart, (int)place))) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (!n) return DGX_TCL_OK;
    dgx_tcl_str_t side;
    int32_t       value;
    if (dgx_tcl_value_str(call, dgx_tcl_list_item(args, 0), &side) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const bool left = side.len == 4 && !memcmp(side.text, "left", 4), right = side.len == 5 && !memcmp(side.text, "right", 5);
    if (!left && !right) return dgx_tcl_errorf(call, "bad side \"%.*s\": must be left or right", (int)side.len, side.text);
    if (dgx_tcl_value_int(call, dgx_tcl_list_item(args, 1), &value) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_chart_scale_t sc;
    dgx_chart_scale(v.chart, right ? DGX_CHART_RIGHT_SCALE : DGX_CHART_LEFT_SCALE, &sc);
    return dgx_tcl_append_float(call, pixels_of(dgx_chart_y_of(&sc, v.chart, value)));
}

/* the slices a pie may have, whose paints are on the stack */
#define SLICES_MAX 16

dgx_tcl_status_t dgx_tcl_charts_chart_pie(dgx_tcl_call_t *call, dgx_tcl_value_t screen, float x, float y, float inner, float outer, dgx_tcl_list_t values,
                                    dgx_tcl_list_t colors, float turn, float gap, bool soft, int32_t opacity, int32_t paper)
{
    dgx_screen_t *scr = screen_of(call, screen);
    if (!scr) return DGX_TCL_ERROR;
    const size_t n = dgx_tcl_list_count(values);
    if (n != dgx_tcl_list_count(colors))
        return dgx_tcl_errorf(call, "%u values and %u colors: a color for every value", (unsigned)n, (unsigned)dgx_tcl_list_count(colors));
    if (!n || n > SLICES_MAX) return dgx_tcl_errorf(call, "a pie has from 1 to %d slices", SLICES_MAX);
    if (!isfinite(x) || !isfinite(y) || fabsf(x) > SIDE_MAX || fabsf(y) > SIDE_MAX)
        return dgx_tcl_errorf(call, "bad centre %g %g: from -32767 to 32767", (double)x, (double)y);
    if (!isfinite(inner) || !isfinite(outer) || inner < 0 || outer <= inner || outer > SIDE_MAX)
        return dgx_tcl_errorf(call, "bad radii %g %g: from 0 to 32767, the inner one below the outer one", (double)inner, (double)outer);
    if (!isfinite(turn) || !isfinite(gap) || gap < 0 || gap > 255) return dgx_tcl_error(call, DGX_TCL_LIT("-gap is pixels, from 0 to 255"));
    if (opacity < 0 || opacity > 255) return dgx_tcl_errorf(call, "bad opacity %d: must be from 0 to 255", (int)opacity);
    if (paper != -1 && !color_ok(call, paper)) return DGX_TCL_ERROR;
    int32_t     v[SLICES_MAX];
    dgx_paint_t paints[SLICES_MAX];
    for (size_t i = 0; i < n; ++i) {
        int32_t rgb;
        if (dgx_tcl_value_int(call, dgx_tcl_list_item(values, i), &v[i]) != DGX_TCL_OK ||
            dgx_tcl_value_int(call, dgx_tcl_list_item(colors, i), &rgb) != DGX_TCL_OK || !color_ok(call, rgb))
            return DGX_TCL_ERROR;
        paints[i] = (dgx_paint_t){.color = on(scr, rgb)};
        if (soft) paints[i].flags |= DGX_PAINT_SOFT;
        if (opacity != 255) paints[i].flags |= DGX_PAINT_OPACITY, paints[i].opacity = (uint8_t)opacity;
        if (paper != -1) paints[i].flags |= DGX_PAINT_PAPER, paints[i].paper = on(scr, paper);
    }
    /* the pixels from inner to outer away from the middle of pixel x y, as dgx ring takes them */
    const int             in16 = (int)lroundf(inner * 16.0f) - 8;
    const dgx_chart_pie_t pie  = {.x       = (int)lroundf(x * 16.0f) + 8,
                                  .y       = (int)lroundf(y * 16.0f) + 8,
                                  .r_inner = in16 > 0 ? in16 : 0,
                                  .r_outer = (int)lroundf(outer * 16.0f) + 8,
                                  .values  = v,
                                  .count   = (int)n,
                                  .paints  = paints,
                                  .turn    = turn,
                                  .gap     = (int)lroundf(gap * 16.0f)};
    const esp_err_t       err  = dgx_chart_pie_draw(scr, &pie);
    if (err == ESP_OK) return DGX_TCL_OK;
    if (err == ESP_ERR_NO_MEM) return dgx_tcl_error_code(call, "no memory for a slice of the pie", "ESP_ERR", "ESP_ERR_NO_MEM", err);
    return dgx_tcl_error_code(call, "the pie can not be drawn", "ESP_ERR", esp_err_to_name(err), err);
}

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

#include "dgx_chart.h"
#include "dgx_tcl_draw.h"
#include "draw_memory.h"

#include "dgx_chart_tcl.h"

/* the series a chart may have */
#define SERIES_MAX 8
/* the largest side of a field in pixels */
#define SIDE_MAX 32767

/* an axis the chart remembers and draws again itself: its colors 0xRRGGBB, its unit and labels in the drawing memory */
typedef struct
{
    bool              on;
    dgx_chart_axis_t  axis;
    int32_t           color, paper; /* paper -1 for none */
    const dgx_font_t *font;         /* NULL for no labels */
    char             *text;         /* the unit and the labels of a bottom axis, each ended by a 0 */
    size_t            text_size;
    int               labels; /* how many labels follow the unit */
} chart_axis_t;

struct dgx_tcl_chart_t
{
    dgx_chart_t        chart;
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

/* whether n names a series of the chart; false with the error set */
static bool series_ok(dgx_tcl_call_t *call, const dgx_tcl_chart_t *c, int32_t n)
{
    if (n >= 0 && n < c->chart.series_count) return true;
    dgx_tcl_errorf(call, "no series %d: the chart has %d, from 0", (int)n, c->chart.series_count);
    return false;
}

/* the colors of a chart a script made, as colors of the screen it is drawn on */
static void colors_for(dgx_tcl_chart_t *c, const dgx_screen_t *scr)
{
    if (!c->own) return;
    c->chart.paper = on(scr, c->paper);
    c->chart.grid  = c->grid >= 0 ? on(scr, c->grid) : 0;
    for (int i = 0; i < c->chart.series_count; ++i) {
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
    if (err == ESP_ERR_NO_MEM) return dgx_tcl_error_code(call, "no memory for a shape of the chart", "ESP_ERR", "ESP_ERR_NO_MEM", err);
    return dgx_tcl_error_code(call, "the chart can not be drawn: a series has no values", "ESP_ERR", "ESP_ERR_INVALID_ARG", err);
}

/* the label of a place of a bottom axis: the label of the list at the place counted with the values, round the list */
static void axis_label(const dgx_chart_t *chart, int place, char *buf, int size, void *user_data)
{
    const chart_axis_t *a = user_data;
    const char         *t = a->text + strlen(a->text) + 1;
    for (uint32_t k = (chart->shifted + (uint32_t)place) % (uint32_t)a->labels; k; --k)
        t += strlen(t) + 1;
    snprintf(buf, (size_t)size, "%s", t);
}

/* an axis the chart remembers, drawn on a screen */
static esp_err_t axis_draw(dgx_screen_t *scr, dgx_tcl_chart_t *c, chart_axis_t *a)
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
    return dgx_chart_axis_draw(scr, &c->chart, &axis);
}

/* the axes the chart remembers drawn again: all of them after a drawing of the whole chart, else the bottom one */
static esp_err_t axes_again(dgx_screen_t *scr, dgx_tcl_chart_t *c, bool whole)
{
    for (int i = 0; i < 3; ++i) {
        if (!c->axes[i].on || (!whole && i != DGX_CHART_AXIS_BOTTOM)) continue;
        const esp_err_t err = axis_draw(scr, c, &c->axes[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

void dgx_tcl_charts_release(dgx_tcl_chart_t *c)
{
    for (int i = 0; i < 3; ++i)
        dgx_tcl_draw_free(c->memory, c->axes[i].text, c->axes[i].text_size);
    if (!c->own) return;
    const size_t bytes = (size_t)c->chart.count * sizeof(int32_t);
    for (int i = 0; i < c->chart.series_count; ++i)
        dgx_tcl_draw_free(c->memory, c->series[i].values, bytes);
    dgx_tcl_draw_free(c->memory, c, sizeof *c);
}

dgx_tcl_status_t dgx_tcl_charts_chart(dgx_tcl_call_t *call, int32_t x, int32_t y, int32_t width, int32_t height, int32_t count, int32_t paper,
                                      int32_t grid, int32_t gridx, int32_t min, int32_t max, int32_t rmin, int32_t rmax, int32_t step, bool sweep)
{
    if (width < 1 || height < 1 || width > SIDE_MAX || height > SIDE_MAX)
        return dgx_tcl_errorf(call, "bad field %dx%d: each side must be from 1 to %d", (int)width, (int)height, SIDE_MAX);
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
    c->chart  = (dgx_chart_t){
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

dgx_tcl_status_t dgx_tcl_charts_series(dgx_tcl_call_t *call, dgx_tcl_chart_t *c, dgx_tcl_charts_kind_t kind, int32_t color, float width, int32_t area,
                                       bool right, bool hidden, bool soft, int32_t opacity, int32_t paper)
{
    static const int kinds[] = {
        [DGX_TCL_CHARTS_KIND_LINE] = DGX_CHART_LINE, [DGX_TCL_CHARTS_KIND_CURVE] = DGX_CHART_CURVE, [DGX_TCL_CHARTS_KIND_BARS] = DGX_CHART_BARS};
    if (!c->own) return dgx_tcl_error(call, DGX_TCL_LIT("the program set up this chart: its series are its own"));
    const int n = c->chart.series_count;
    if (n == SERIES_MAX) return dgx_tcl_errorf(call, "a chart has at most %d series", SERIES_MAX);
    if (!color_ok(call, color) || (area != -1 && !color_ok(call, area)) || (paper != -1 && !color_ok(call, paper))) return DGX_TCL_ERROR;
    if (opacity < 0 || opacity > 255) return dgx_tcl_errorf(call, "bad opacity %d: must be from 0 to 255", (int)opacity);
    if (!(width >= 0.0f && width <= 255.0f)) return dgx_tcl_errorf(call, "bad width %g: must be from 0 to 255 pixels", (double)width);
    dgx_tcl_memory_t *memory;
    int32_t          *values = dgx_tcl_draw_alloc(call, (size_t)c->chart.count * sizeof(int32_t), "the values of a series", "charts", &memory);
    if (!values) return DGX_TCL_ERROR;
    for (int i = 0; i < c->chart.count; ++i)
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
    c->chart.series_count = n + 1;
    return dgx_tcl_return_int(call, n);
}

dgx_tcl_status_t dgx_tcl_charts_hide(dgx_tcl_call_t *call, dgx_tcl_chart_t *c, int32_t series, bool hide)
{
    if (!series_ok(call, c, series)) return DGX_TCL_ERROR;
    if (hide) c->series[series].flags |= DGX_CHART_HIDDEN;
    else c->series[series].flags &= ~DGX_CHART_HIDDEN;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_charts_values(dgx_tcl_call_t *call, dgx_tcl_chart_t *c, int32_t series, dgx_tcl_list_t values)
{
    if (!series_ok(call, c, series)) return DGX_TCL_ERROR;
    const size_t n = dgx_tcl_list_count(values);
    if (n != (size_t)c->chart.count) return dgx_tcl_errorf(call, "%u values to a chart of %d places", (unsigned)n, c->chart.count);
    int32_t *a = c->series[series].values;
    /* first the words, then the array: a word that is no number leaves the values as they were */
    for (size_t i = 0; i < n; ++i) {
        dgx_tcl_str_t t;
        int32_t       v;
        if (dgx_tcl_value_str(call, dgx_tcl_list_item(values, i), &t) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (t.len && dgx_tcl_value_int(call, dgx_tcl_list_item(values, i), &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    for (size_t i = 0; i < n; ++i) {
        dgx_tcl_str_t t;
        int32_t       v = DGX_CHART_GAP;
        dgx_tcl_value_str(call, dgx_tcl_list_item(values, i), &t);
        if (t.len) dgx_tcl_value_int(call, dgx_tcl_list_item(values, i), &v);
        a[(c->chart.first + (int)i) % c->chart.count] = v;
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_charts_plot(dgx_tcl_call_t *call, dgx_tcl_value_t screen, dgx_tcl_chart_t *c)
{
    dgx_screen_t *scr = screen_of(call, screen);
    if (!scr) return DGX_TCL_ERROR;
    colors_for(c, scr);
    if (drawn(call, dgx_chart_draw(scr, &c->chart)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return drawn(call, axes_again(scr, c, true));
}

dgx_tcl_status_t dgx_tcl_charts_push(dgx_tcl_call_t *call, dgx_tcl_value_t screen, dgx_tcl_chart_t *c, dgx_tcl_list_t values)
{
    dgx_screen_t *scr = screen_of(call, screen);
    if (!scr) return DGX_TCL_ERROR;
    const size_t n = dgx_tcl_list_count(values);
    if (n != (size_t)c->chart.series_count) return dgx_tcl_errorf(call, "%u values to a chart of %d series", (unsigned)n, c->chart.series_count);
    int32_t v[SERIES_MAX];
    for (size_t i = 0; i < n; ++i) {
        dgx_tcl_str_t t;
        v[i] = DGX_CHART_GAP;
        if (dgx_tcl_value_str(call, dgx_tcl_list_item(values, i), &t) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (t.len && dgx_tcl_value_int(call, dgx_tcl_list_item(values, i), &v[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    bool whole = false;
    colors_for(c, scr);
    if (drawn(call, dgx_chart_push(scr, &c->chart, v, &whole)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* the marks of a bottom axis move with the values; a chart drawn whole has every axis drawn again */
    if ((whole || c->chart.mode == DGX_CHART_SHIFT) && drawn(call, axes_again(scr, c, whole)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, whole);
}

dgx_tcl_status_t dgx_tcl_charts_redraw(dgx_tcl_call_t *call, dgx_tcl_value_t screen, dgx_tcl_chart_t *c, int32_t from, int32_t n)
{
    dgx_screen_t *scr = screen_of(call, screen);
    if (!scr) return DGX_TCL_ERROR;
    if (from < 0 || n < 1 || from > c->chart.count - n)
        return dgx_tcl_errorf(call, "bad places %d to %d: the chart has %d, from 0", (int)from, (int)(from + n - 1), c->chart.count);
    bool whole = false;
    colors_for(c, scr);
    if (drawn(call, dgx_chart_redraw(scr, &c->chart, (int)from, (int)n, &whole)) != DGX_TCL_OK) return DGX_TCL_ERROR;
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

dgx_tcl_status_t dgx_tcl_charts_axis(dgx_tcl_call_t *call, dgx_tcl_value_t screen, dgx_tcl_chart_t *c, dgx_tcl_charts_side_t side,
                                     dgx_tcl_value_t font, int32_t color, bool line, int32_t paper, int32_t tick, int32_t gap, int32_t decimals,
                                     dgx_tcl_str_t unit, int32_t every, dgx_tcl_list_t labels)
{
    dgx_screen_t *scr = screen_of(call, screen);
    chart_axis_t  a   = {.on = true, .color = color, .paper = paper};
    if (!scr || !font_of(call, font, &a.font) || !axis_of(call, side, line, tick, gap, decimals, &a.axis)) return DGX_TCL_ERROR;
    if (!color_ok(call, color) || (paper != -1 && !color_ok(call, paper))) return DGX_TCL_ERROR;
    if (every < 0) return dgx_tcl_errorf(call, "bad -every %d: a count, from 0", (int)every);
    const size_t n = dgx_tcl_list_count(labels);
    if (n && a.axis.side != DGX_CHART_AXIS_BOTTOM) return dgx_tcl_error(call, DGX_TCL_LIT("-labels are of a bottom axis"));
    if (paper != -1) a.axis.flags |= DGX_CHART_AXIS_PAPER;
    a.axis.every = (int)every;
    /* the unit and the labels, each ended by a 0, in one piece of the drawing memory */
    size_t size = unit.len + 1;
    for (size_t i = 0; i < n; ++i) {
        dgx_tcl_str_t t;
        if (dgx_tcl_value_str(call, dgx_tcl_list_item(labels, i), &t) != DGX_TCL_OK) return DGX_TCL_ERROR;
        size += t.len + 1;
    }
    dgx_tcl_memory_t *memory;
    if (!(a.text = dgx_tcl_draw_alloc(call, size, "the labels of an axis", "charts", &memory))) return DGX_TCL_ERROR;
    a.text_size = size;
    memcpy(a.text, unit.text, unit.len);
    char *at = a.text + unit.len + 1;
    for (size_t i = 0; i < n; ++i) {
        dgx_tcl_str_t t;
        dgx_tcl_value_str(call, dgx_tcl_list_item(labels, i), &t);
        memcpy(at, t.text, t.len);
        at += t.len + 1;
    }
    a.labels           = (int)n;
    chart_axis_t *kept = &c->axes[a.axis.side];
    dgx_tcl_draw_free(c->memory, kept->text, kept->text_size);
    *kept = a;
    colors_for(c, scr);
    return drawn(call, axis_draw(scr, c, kept));
}

dgx_tcl_status_t dgx_tcl_charts_axissize(dgx_tcl_call_t *call, dgx_tcl_chart_t *c, dgx_tcl_charts_side_t side, dgx_tcl_value_t font, bool line,
                                         int32_t tick, int32_t gap, int32_t decimals, dgx_tcl_str_t unit)
{
    const dgx_font_t *f;
    dgx_chart_axis_t  axis;
    char              u[32];
    if (!font_of(call, font, &f) || !axis_of(call, side, line, tick, gap, decimals, &axis)) return DGX_TCL_ERROR;
    if (unit.len >= sizeof u) return dgx_tcl_errorf(call, "a unit of %u bytes: at most %u", (unsigned)unit.len, (unsigned)sizeof u - 1);
    memcpy(u, unit.text, unit.len);
    u[unit.len]                   = 0;
    const dgx_font_context_t text = {.font = f};
    axis.text                     = f ? &text : NULL;
    axis.unit                     = unit.len ? u : NULL;
    return dgx_tcl_return_int(call, dgx_chart_axis_size(&c->chart, &axis));
}

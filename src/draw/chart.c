/*
 * chart.c
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Charts of values. A chart is drawn in strips of columns of pixels, laid
 *  from the left edge of its field at a width of its own: a strip is clipped
 *  to its columns and gets the paper, the grid and every series, each line
 *  with the points around the strip that its pieces there depend on. Drawing
 *  again what some values change draws the strips that take them, whole.
 */
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_chart.h"
#include "dgx_shape_priv.h"
#include "esp_log.h"

static const char TAG[] = "DGX CHART";

/* points of a line a strip takes from its stack; more come from the heap */
#define CH_POINTS 96
/* about how many places a strip covers, and the most columns it is wide: what a change draws again */
#define CH_STRIP_PLACES 48
#define CH_STRIP_MAX DGX_SHAPE_COLUMNS
/* places a strip takes on either side past the nearest one: where a piece begins, and what the slopes of a curve depend on */
#define CH_SPARE_LINE 1
#define CH_SPARE_CURVE 2

typedef struct {
    dgx_chart_scale_t scale[2];
    bool              cells;  /* places at the middles of cells: the chart has bars */
    int               nbars;  /* bar series that are drawn */
    int               bars16; /* the width of the bars of a place together, sixteenths */
    int               margin; /* how far a line or a bar reaches from its place, sixteenths */
    int               strip;  /* the width of a strip, pixels */
    int               phase;  /* how far left of the field the strips begin, pixels: they go with the values */
} ch_ctx_t;

static inline int64_t ch_floor_div(int64_t a, int64_t b)
{
    /* the numbers of nearly every chart: a division of 64 bits is a slow call on a 32-bit chip */
    if (a >= 0 && a <= INT32_MAX && b <= INT32_MAX) return (int32_t)a / (int32_t)b;
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static inline int ch_line_width(const dgx_chart_series_t *s)
{
    return s->width > 0 ? s->width : DGX_SUBPIXEL;
}

static inline bool ch_on_side(const dgx_chart_series_t *s, int side)
{
    return ((s->flags & DGX_CHART_RIGHT) != 0) == (side == DGX_CHART_RIGHT_SCALE);
}

/* the value at a place; the place a sweep writes next is a gap, where the new values meet the old */
static inline int32_t ch_value(const dgx_chart_t *c, const dgx_chart_series_t *s, int place)
{
    if (c->mode == DGX_CHART_SWEEP && place == c->next) return DGX_CHART_GAP;
    int i = c->first + place;
    if (i >= c->count) i -= c->count;
    return s->values[i];
}

/* the chart has bars, so its places are the middles of cells: hidden or not, so that hiding moves nothing */
static bool ch_cells(const dgx_chart_t *c)
{
    for (int i = 0; i < c->series_count; ++i)
        if (c->series[i].kind == DGX_CHART_BARS) return true;
    return false;
}

static int ch_x(const dgx_chart_t *c, bool cells, int place)
{
    if (cells) return c->x * DGX_SUBPIXEL + (int)ch_floor_div((int64_t)(2 * place + 1) * c->w * DGX_SUBPIXEL, 2 * c->count);
    if (c->count == 1) return c->x * DGX_SUBPIXEL + c->w * DGX_SUBPIXEL / 2;
    return c->x * DGX_SUBPIXEL + DGX_SUBPIXEL / 2 + (int)ch_floor_div((int64_t)place * (c->w - 1) * DGX_SUBPIXEL, c->count - 1);
}

/* the distance between two places when it is a whole number of pixels, else 0 */
static int ch_whole_step(const dgx_chart_t *c, bool cells)
{
    if (cells) return c->w % c->count ? 0 : c->w / c->count;
    if (c->count < 2) return 0;
    return (c->w - 1) % (c->count - 1) ? 0 : (c->w - 1) / (c->count - 1);
}

static int ch_place_at(const dgx_chart_t *c, bool cells, int x)
{
    int64_t k;
    if (cells) {
        k = ch_floor_div((int64_t)(x - c->x) * c->count, c->w);
    } else if (c->count == 1) {
        k = 0;
    } else {
        const int64_t d = (int64_t)(x - c->x) * (c->count - 1);
        k = ch_floor_div(2 * d + (c->w - 1), 2 * (int64_t)(c->w - 1));
    }
    return k < 0 ? 0 : k >= c->count ? c->count - 1 : (int)k;
}

int dgx_chart_x_of(const dgx_chart_t *chart, int place)
{
    return ch_x(chart, ch_cells(chart), place);
}

int dgx_chart_place_at(const dgx_chart_t *chart, int x)
{
    return ch_place_at(chart, ch_cells(chart), x);
}

/* the least of 1, 2 and 5 times a power of ten that is at least span / steps */
static int64_t ch_round_step(int64_t span, int steps)
{
    int64_t raw = (span + steps - 1) / steps;
    if (raw < 1) raw = 1;
    for (int64_t m = 1;; m *= 10) {
        if (m >= raw) return m;
        if (2 * m >= raw) return 2 * m;
        if (5 * m >= raw) return 5 * m;
    }
}

static int32_t ch_int32(int64_t v)
{
    return v > INT32_MAX ? INT32_MAX : v <= INT32_MIN ? INT32_MIN + 1 : (int32_t)v;
}

void dgx_chart_scale(const dgx_chart_t *c, int side, dgx_chart_scale_t *scale)
{
    side            = side == DGX_CHART_RIGHT_SCALE;
    const int steps = c->h / (c->step_px > 0 ? c->step_px : 40) > 1 ? c->h / (c->step_px > 0 ? c->step_px : 40) : 1;
    int64_t   lo = c->min[side], hi = c->max[side];
    if (lo != hi) {
        if (lo > hi) {
            const int64_t t = lo;
            lo = hi, hi = t;
        }
        *scale = (dgx_chart_scale_t){.min = (int32_t)lo, .max = (int32_t)hi, .step = ch_int32(ch_round_step(hi - lo, steps))};
        return;
    }
    bool any = false, zero = false;
    for (int i = 0; i < c->series_count; ++i) {
        const dgx_chart_series_t *s = &c->series[i];
        if ((s->flags & DGX_CHART_HIDDEN) || !ch_on_side(s, side) || !s->values) continue;
        if (s->kind == DGX_CHART_BARS || (s->flags & DGX_CHART_AREA)) zero = true;
        for (int k = 0; k < c->count; ++k) {
            const int32_t v = ch_value(c, s, k);
            if (v == DGX_CHART_GAP) continue;
            if (!any) lo = hi = v, any = true;
            else if (v < lo) lo = v;
            else if (v > hi) hi = v;
        }
    }
    if (!any) lo = hi = 0;
    if (zero) {
        if (lo > 0) lo = 0;
        if (hi < 0) hi = 0;
    }
    if (lo == hi) {
        if (!any || (zero && lo == 0)) hi = lo + 1;
        else --lo, ++hi;
    }
    const int64_t step = ch_round_step(hi - lo, steps);
    *scale = (dgx_chart_scale_t){.min = ch_int32(ch_floor_div(lo, step) * step), .max = ch_int32(-ch_floor_div(-hi, step) * step), .step = ch_int32(step)};
}

int dgx_chart_y_of(const dgx_chart_scale_t *scale, const dgx_chart_t *c, int32_t value)
{
    const int64_t span = scale->max > scale->min ? (int64_t)scale->max - scale->min : 1;
    /* the middles of the first and the last row of the field */
    const int64_t top = (int64_t)c->y * DGX_SUBPIXEL + DGX_SUBPIXEL / 2, bottom = (int64_t)(c->y + c->h - 1) * DGX_SUBPIXEL + DGX_SUBPIXEL / 2;
    const int64_t num = ((int64_t)value - scale->min) * (bottom - top);
    int64_t       y   = bottom - ch_floor_div(2 * num + span, 2 * span);
    /* a value far past the scale stays a field away from it, within what a point holds */
    const int64_t far = (int64_t)c->h * DGX_SUBPIXEL;
    if (y < top - far) y = top - far;
    if (y > bottom + far) y = bottom + far;
    if (y < -32000) y = -32000;
    if (y > 32000) y = 32000;
    return (int)y;
}

/* the row zero is drawn from: zero on the scale, or the edge of the scale nearer it */
static int ch_base(const dgx_chart_t *c, const dgx_chart_scale_t *sc)
{
    const int32_t z = sc->min > 0 ? sc->min : sc->max < 0 ? sc->max : 0;
    return dgx_chart_y_of(sc, c, z);
}

static void ch_context(const dgx_chart_t *c, ch_ctx_t *x)
{
    memset(x, 0, sizeof(*x));
    dgx_chart_scale(c, DGX_CHART_LEFT_SCALE, &x->scale[0]);
    dgx_chart_scale(c, DGX_CHART_RIGHT_SCALE, &x->scale[1]);
    x->cells = ch_cells(c);
    int reach = 0;
    for (int i = 0; i < c->series_count; ++i) {
        const dgx_chart_series_t *s = &c->series[i];
        if (s->flags & DGX_CHART_HIDDEN) continue;
        if (s->kind == DGX_CHART_BARS) {
            ++x->nbars;
            if (s->width > 0) x->bars16 += s->width;
        } else {
            const int r = ch_line_width(s) / 2;
            if (r > reach) reach = r;
        }
    }
    if (x->nbars) {
        /* the bars of no width of their own share three quarters of a cell */
        const int cell = c->w * DGX_SUBPIXEL / c->count, share = cell * 3 / 4;
        int       own  = 0;
        for (int i = 0; i < c->series_count; ++i) {
            const dgx_chart_series_t *s = &c->series[i];
            if (!(s->flags & DGX_CHART_HIDDEN) && s->kind == DGX_CHART_BARS && s->width <= 0) ++own;
        }
        if (own) x->bars16 += own * (share / x->nbars > 1 ? share / x->nbars : 1);
        if (x->bars16 / 2 > reach) reach = x->bars16 / 2;
    }
    /* a pixel more: the pixel a soft edge just touches */
    x->margin = reach + DGX_SUBPIXEL;
    x->strip  = c->w * CH_STRIP_PLACES / c->count;
    if (x->strip > CH_STRIP_MAX) x->strip = CH_STRIP_MAX;
    if (x->strip < 8) x->strip = 8;
    /*
     * Values that move by whole pixels take their strips with them, so the
     * picture moved is the one they would be drawn as.
     */
    const int step = ch_whole_step(c, x->cells);
    x->phase       = step ? (int)(c->shifted % (uint32_t)x->strip) * step % x->strip : 0;
}

static int ch_bar_width(const dgx_chart_t *c, const ch_ctx_t *x, const dgx_chart_series_t *s)
{
    if (s->width > 0) return s->width;
    const int share = c->w * DGX_SUBPIXEL / c->count * 3 / 4 / x->nbars;
    return share > 1 ? share : 1;
}

/* the bars of a series in the strip of columns l..r */
static esp_err_t ch_bars(dgx_screen_t *scr, const dgx_chart_t *c, const ch_ctx_t *x, int index, int l, int r)
{
    const dgx_chart_series_t *s  = &c->series[index];
    const dgx_chart_scale_t  *sc = &x->scale[(s->flags & DGX_CHART_RIGHT) != 0];
    /* where the bar of this series stands among the bars of a place */
    int offset = -x->bars16 / 2;
    for (int i = 0; i < index; ++i) {
        const dgx_chart_series_t *o = &c->series[i];
        if (!(o->flags & DGX_CHART_HIDDEN) && o->kind == DGX_CHART_BARS) offset += ch_bar_width(c, x, o);
    }
    const int bw = ch_bar_width(c, x, s), base = ch_base(c, sc);
    const int span = x->margin / DGX_SUBPIXEL + 1;
    int       k0 = ch_place_at(c, x->cells, l - span), k1 = ch_place_at(c, x->cells, r + span);
    /* what the clip leaves, sixteenths */
    int cx, cy, cw, ch;
    dgx_screen_clip_get(scr, &cx, &cy, &cw, &ch);
    const int left = cx * DGX_SUBPIXEL, right = left + cw * DGX_SUBPIXEL, upper = cy * DGX_SUBPIXEL, lower = upper + ch * DGX_SUBPIXEL;
    for (int k = k0; k <= k1; ++k) {
        const int32_t v = ch_value(c, s, k);
        if (v == DGX_CHART_GAP) continue;
        const int at = ch_x(c, true, k) + offset;
        if (at >= right || at + bw <= left) continue;
        const int y = dgx_chart_y_of(sc, c, v), top = y < base ? y : base, h = y < base ? base - y : y - base;
        if (!h || top >= lower || top + h <= upper) continue;
        const dgx_round_rectangle_t bar = {.x = at, .y = top, .w = bw, .h = h, .paint = s->paint};
        const esp_err_t             err = dgx_fill_round_rectangle_with(scr, &bar);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

/* one run of values with no gap, its points from place a to place b, drawn: the area under it, then the line */
static esp_err_t ch_run(dgx_screen_t *scr, const dgx_chart_t *c, const ch_ctx_t *x, const dgx_chart_series_t *s, dgx_point_2d_t *pts,
                        int a, int b, int l, int r)
{
    const dgx_chart_scale_t *sc = &x->scale[(s->flags & DGX_CHART_RIGHT) != 0];
    const int                n  = b - a + 1;
    for (int k = a; k <= b; ++k) pts[k - a] = (dgx_point_2d_t){(int16_t)ch_x(c, x->cells, k), (int16_t)dgx_chart_y_of(sc, c, ch_value(c, s, k))};
    const dgx_polyline_t line = {
        .points = pts,
        .count  = n,
        .width  = ch_line_width(s),
        .way    = s->kind == DGX_CHART_CURVE ? DGX_POLYLINE_MONOTONE : DGX_POLYLINE_STRAIGHT,
        .paint  = s->paint,
    };
    const bool area = (s->flags & DGX_CHART_AREA) && n > 1;
    return dgx_shape_columns(scr, &line, area ? &s->area : NULL, area ? ch_base(c, sc) : 0, c->y, l, r);
}

/* the places whose values the strip of columns l..r takes, `spare` of them past the nearest on either side */
static void ch_strip_places(const dgx_chart_t *c, const ch_ctx_t *x, int spare, int l, int r, int *k0, int *k1)
{
    const int span = x->margin / DGX_SUBPIXEL + 1;
    *k0            = ch_place_at(c, x->cells, l - span) - spare;
    *k1            = ch_place_at(c, x->cells, r + span) + spare;
    if (*k0 < 0) *k0 = 0;
    if (*k1 > c->count - 1) *k1 = c->count - 1;
}

/* no line between the values of the places k0..k1, nor the area under it, reaches the rows of the clip */
static bool ch_passes(const dgx_screen_t *scr, const dgx_chart_t *c, const ch_ctx_t *x, const dgx_chart_series_t *s, int k0, int k1)
{
    const dgx_chart_scale_t *sc     = &x->scale[(s->flags & DGX_CHART_RIGHT) != 0];
    const int64_t            span   = sc->max > sc->min ? (int64_t)sc->max - sc->min : 1;
    const int                high   = (c->h - 1) * DGX_SUBPIXEL; /* the rows of the scale, as dgx_chart_y_of() counts them */
    const int                bottom = (c->y + c->h - 1) * DGX_SUBPIXEL + DGX_SUBPIXEL / 2, reach = ch_line_width(s) / 2 + DGX_SUBPIXEL;
    if (high <= 0 || reach > high) return false;
    int cx, cy, cw, ch;
    dgx_screen_clip_get(scr, &cx, &cy, &cw, &ch);
    /* the rows a line stands past when it is out of the clip, and the values past which it surely does */
    const int     over = cy * DGX_SUBPIXEL - reach, under = (cy + ch) * DGX_SUBPIXEL + reach;
    const int64_t most  = sc->min + ch_floor_div((int64_t)(bottom - over + 1) * span, high) + 1;
    const int64_t least = sc->min + ch_floor_div((int64_t)(bottom - under - 1) * span, high);
    bool          above = most < INT32_MAX, below = least > INT32_MIN;
    if (s->flags & DGX_CHART_AREA) {
        const int base = ch_base(c, sc);
        above          = above && base < over;
        below          = below && base > under;
    }
    const int32_t mo = most < INT32_MIN ? INT32_MIN : (int32_t)(most > INT32_MAX ? INT32_MAX : most);
    const int32_t le = least > INT32_MAX ? INT32_MAX : (int32_t)(least < INT32_MIN ? INT32_MIN : least);
    for (int k = k0; k <= k1 && (above || below); ++k) {
        const int32_t v = ch_value(c, s, k);
        if (v == DGX_CHART_GAP) continue;
        above = above && v > mo;
        below = below && v < le;
    }
    return above || below;
}

/* the line of a series in the strip of columns l..r */
static esp_err_t ch_line(dgx_screen_t *scr, const dgx_chart_t *c, const ch_ctx_t *x, const dgx_chart_series_t *s, int l, int r)
{
    int k0, k1;
    ch_strip_places(c, x, s->kind == DGX_CHART_CURVE ? CH_SPARE_CURVE : CH_SPARE_LINE, l, r, &k0, &k1);
    if (ch_passes(scr, c, x, s, k0, k1)) return ESP_OK;
    dgx_point_2d_t  own[CH_POINTS];
    dgx_point_2d_t *pts = own;
    if (k1 - k0 + 1 > CH_POINTS) {
        pts = malloc((size_t)(k1 - k0 + 1) * sizeof(*pts));
        if (!pts) {
            ESP_LOGE(TAG, "failed to allocate %d points", k1 - k0 + 1);
            return ESP_ERR_NO_MEM;
        }
    }
    esp_err_t err = ESP_OK;
    for (int k = k0; k <= k1 && err == ESP_OK;) {
        if (ch_value(c, s, k) == DGX_CHART_GAP) {
            ++k;
            continue;
        }
        int e = k;
        while (e < k1 && ch_value(c, s, e + 1) != DGX_CHART_GAP) ++e;
        err = ch_run(scr, c, x, s, pts, k, e, l, r);
        k   = e + 1;
    }
    if (pts != own) free(pts);
    return err;
}

/* the strip of columns sl..sr, which may begin left of the field */
static esp_err_t ch_strip(dgx_screen_t *scr, const dgx_chart_t *c, const ch_ctx_t *x, int sl, int sr)
{
    int l = sl > c->x ? sl : c->x, r = sr < c->x + c->w - 1 ? sr : c->x + c->w - 1;
    int cx, cy, cw, ch;
    dgx_screen_clip_get(scr, &cx, &cy, &cw, &ch);
    int t = c->y, b = c->y + c->h - 1;
    if (l < cx) l = cx;
    if (r > cx + cw - 1) r = cx + cw - 1;
    if (t < cy) t = cy;
    if (b > cy + ch - 1) b = cy + ch - 1;
    if (l > r || t > b) return ESP_OK;
    dgx_screen_clip(scr, l, t, r - l + 1, b - t + 1);
    dgx_fill_rectangle(scr, l, c->y, r - l + 1, c->h, c->paper);
    if (c->flags & DGX_CHART_GRID) {
        /* the scale of the left, unless only the right one has series */
        int side = 1;
        for (int i = 0; i < c->series_count; ++i)
            if (!(c->series[i].flags & DGX_CHART_RIGHT)) side = 0;
        const dgx_chart_scale_t *sc = &x->scale[side];
        for (int64_t v = -ch_floor_div(-(int64_t)sc->min, sc->step) * sc->step; v <= sc->max; v += sc->step)
            dgx_fill_rectangle(scr, l, (int)ch_floor_div(dgx_chart_y_of(sc, c, (int32_t)v), DGX_SUBPIXEL), r - l + 1, 1, c->grid);
    }
    if (c->grid_x > 0) {
        const int k1 = ch_place_at(c, x->cells, r + 1);
        for (int k = ch_place_at(c, x->cells, l - 1); k <= k1; ++k)
            if ((c->shifted + (uint32_t)k) % (uint32_t)c->grid_x == 0) dgx_fill_rectangle(scr, (int)ch_floor_div(ch_x(c, x->cells, k), DGX_SUBPIXEL), c->y, 1, c->h, c->grid);
    }
    esp_err_t err = ESP_OK;
    for (int i = 0; i < c->series_count && err == ESP_OK; ++i) {
        const dgx_chart_series_t *s = &c->series[i];
        if (s->flags & DGX_CHART_HIDDEN) continue;
        err = s->kind == DGX_CHART_BARS ? ch_bars(scr, c, x, i, sl, sr) : ch_line(scr, c, x, s, sl, sr);
    }
    dgx_screen_clip(scr, cx, cy, cw, ch);
    return err;
}

static esp_err_t ch_check(const dgx_screen_t *scr, const dgx_chart_t *c)
{
    if (!scr || !c) return ESP_ERR_INVALID_ARG;
    if (c->w < 1 || c->h < 1 || c->count < 1 || c->series_count < 0 || (c->series_count && !c->series)) {
        ESP_LOGE(TAG, "a chart takes a field, a count and its series");
        return ESP_ERR_INVALID_ARG;
    }
    if (c->count > 1 && c->count - 1 > (c->w - 1) * DGX_SUBPIXEL) {
        ESP_LOGE(TAG, "%d values do not fit %d pixels: at most %d a pixel", c->count, c->w, DGX_SUBPIXEL);
        return ESP_ERR_INVALID_ARG;
    }
    if (c->first < 0 || c->first >= c->count) {
        ESP_LOGE(TAG, "the first value %d is not one of %d", c->first, c->count);
        return ESP_ERR_INVALID_ARG;
    }
    if (c->mode == DGX_CHART_SWEEP && (c->next < 0 || c->next >= c->count)) {
        ESP_LOGE(TAG, "the next place %d is not one of %d", c->next, c->count);
        return ESP_ERR_INVALID_ARG;
    }
    for (int i = 0; i < c->series_count; ++i)
        if (!c->series[i].values) {
            ESP_LOGE(TAG, "series %d has no values", i);
            return ESP_ERR_INVALID_ARG;
        }
    return ESP_OK;
}

/*
 * The strips of the chart, each of a few dozen places or of CH_STRIP_MAX
 * columns, whichever is narrower: the ones that take a value of the places
 * from..to, or all of them.
 */
static esp_err_t ch_strips(dgx_screen_t *scr, const dgx_chart_t *c, const ch_ctx_t *x, bool all, int from, int to)
{
    const int right = c->x + c->w - 1;
    esp_err_t err   = ESP_OK;
    dgx_screen_batch_begin(scr);
    for (int l = c->x - x->phase; l <= right && err == ESP_OK; l += x->strip) {
        const int r = l + x->strip - 1;
        if (r < c->x) continue;
        if (!all) {
            int k0, k1;
            ch_strip_places(c, x, CH_SPARE_CURVE, l, r, &k0, &k1);
            if (k1 < from || k0 > to) continue;
        }
        err = ch_strip(scr, c, x, l, r);
    }
    dgx_screen_batch_end(scr);
    return err;
}

static void ch_keep(dgx_chart_t *c, const ch_ctx_t *x)
{
    for (int i = 0; i < 2; ++i) c->drawn_min[i] = x->scale[i].min, c->drawn_max[i] = x->scale[i].max;
    c->drawn = true;
}

esp_err_t dgx_chart_draw(dgx_screen_t *scr, dgx_chart_t *chart)
{
    esp_err_t err = ch_check(scr, chart);
    if (err != ESP_OK) return err;
    ch_ctx_t x;
    ch_context(chart, &x);
    err = ch_strips(scr, chart, &x, true, 0, 0);
    ch_keep(chart, &x);
    return err;
}

esp_err_t dgx_chart_redraw(dgx_screen_t *scr, dgx_chart_t *chart, int from, int n, bool *whole)
{
    if (whole) *whole = false;
    esp_err_t err = ch_check(scr, chart);
    if (err != ESP_OK) return err;
    ch_ctx_t x;
    ch_context(chart, &x);
    bool all = !chart->drawn;
    for (int i = 0; i < 2; ++i) all = all || x.scale[i].min != chart->drawn_min[i] || x.scale[i].max != chart->drawn_max[i];
    if (all) {
        if (whole) *whole = true;
        err = ch_strips(scr, chart, &x, true, 0, 0);
        ch_keep(chart, &x);
        return err;
    }
    if (n < 1) return ESP_OK;
    if (from < 0) n += from, from = 0;
    if (from + n > chart->count) n = chart->count - from;
    if (n < 1) return ESP_OK;
    return ch_strips(scr, chart, &x, false, from, from + n - 1);
}

/* the scales drawn last are not those of now */
static bool ch_rescaled(const dgx_chart_t *c, const ch_ctx_t *x)
{
    bool changed = !c->drawn;
    for (int i = 0; i < 2; ++i) changed = changed || x->scale[i].min != c->drawn_min[i] || x->scale[i].max != c->drawn_max[i];
    return changed;
}

esp_err_t dgx_chart_push(dgx_screen_t *scr, dgx_chart_t *chart, const int32_t *values, bool *whole)
{
    if (whole) *whole = false;
    esp_err_t err = ch_check(scr, chart);
    if (err != ESP_OK) return err;
    if (!values && chart->series_count) return ESP_ERR_INVALID_ARG;
    dgx_chart_t *c    = chart;
    const bool   wipe = c->mode == DGX_CHART_SWEEP;
    const int    at   = wipe ? c->next : 0;
    int          i    = c->first + at;
    if (i >= c->count) i -= c->count;
    for (int k = 0; k < c->series_count; ++k) c->series[k].values[i] = values[k];
    if (wipe) {
        c->next = at + 1 == c->count ? 0 : at + 1;
    } else {
        c->first = c->first + 1 == c->count ? 0 : c->first + 1;
        ++c->shifted;
    }
    ch_ctx_t x;
    ch_context(c, &x);
    if (ch_rescaled(c, &x)) {
        if (whole) *whole = true;
        err = ch_strips(scr, c, &x, true, 0, 0);
        ch_keep(c, &x);
        return err;
    }
    if (wipe) {
        /* the new values and the gap after them */
        err = ch_strips(scr, c, &x, false, at, at);
        if (err == ESP_OK) err = ch_strips(scr, c, &x, false, c->next, c->next);
        return err;
    }
    /* the pixel the outlines are counted from comes back after a strip of places: the numbers change then */
    const int step = c->shifted % (uint32_t)x.strip ? ch_whole_step(c, x.cells) : 0;
    dgx_screen_batch_begin(scr);
    if (step && dgx_scroll_no_fill(scr, c->x, c->y, c->w, c->h, -step, 0) == ESP_OK) {
        /* what came in at the right, and the line that now begins at the left edge */
        err = ch_strips(scr, c, &x, false, c->count - 2, c->count - 1);
        if (err == ESP_OK) err = ch_strips(scr, c, &x, false, 0, 1);
    } else {
        err = ch_strips(scr, c, &x, true, 0, 0);
    }
    dgx_screen_batch_end(scr);
    return err;
}

/* ---------------------------------------------------------------- the axes */

/* a whole number written with `decimals` digits after the point, then the unit */
static void ch_number(char *buf, int size, int64_t v, int decimals, const char *unit)
{
    if (decimals < 0) decimals = 0;
    if (decimals > 9) decimals = 9;
    char     d[32];
    int      n = 0;
    uint64_t u = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
    do {
        d[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    while (n <= decimals) d[n++] = '0';
    int o = 0;
    if (v < 0 && o < size - 1) buf[o++] = '-';
    for (int k = n - 1; k >= 0 && o < size - 1; --k) {
        buf[o++] = d[k];
        if (k == decimals && k && o < size - 1) buf[o++] = '.';
    }
    for (const char *p = unit; p && *p && o < size - 1; ++p) buf[o++] = *p;
    buf[o] = 0;
}

static void ch_label(const dgx_chart_t *c, const dgx_chart_axis_t *a, int place, char *buf, int size)
{
    buf[0] = 0;
    if (a->label) {
        a->label(c, place, buf, size, a->user_data);
        buf[size - 1] = 0;
    } else {
        ch_number(buf, size, (int64_t)c->shifted + place, a->decimals, a->unit);
    }
}

static inline int ch_text_width(const dgx_chart_axis_t *a, const char *str)
{
    return a->text && a->text->font ? dgx_font_bounds(a->text, str, NULL, NULL) : 0;
}

/* how many places apart the marks of a bottom axis are */
static int ch_every(const dgx_chart_t *c, const ch_ctx_t *x, const dgx_chart_axis_t *a)
{
    if (a->every > 0) return a->every;
    if (c->grid_x > 0) return c->grid_x;
    const int apart = c->count > 1 ? ch_x(c, x->cells, 1) - ch_x(c, x->cells, 0) : c->w * DGX_SUBPIXEL;
    int       room  = 8;
    if (a->text && a->text->font) {
        char buf[48];
        int  top, height;
        dgx_font_bounds(a->text, "0", &top, &height);
        ch_label(c, a, 0, buf, sizeof(buf));
        int wide = ch_text_width(a, buf);
        ch_label(c, a, c->count - 1, buf, sizeof(buf));
        if (ch_text_width(a, buf) > wide) wide = ch_text_width(a, buf);
        room = wide + height;
    }
    const int every = (room * DGX_SUBPIXEL + apart - 1) / (apart > 0 ? apart : 1);
    return every > 1 ? every : 1;
}

/* the line, the tick and the gap of an axis */
static int ch_axis_reach(const dgx_chart_axis_t *a)
{
    return ((a->flags & DGX_CHART_AXIS_LINE) ? 1 : 0) + (a->tick > 0 ? a->tick : 0) + (a->gap > 0 ? a->gap : 0);
}

/* the widest label of a left or a right axis */
static int ch_widest_step(const dgx_chart_t *c, const dgx_chart_scale_t *sc, const dgx_chart_axis_t *a)
{
    int wide = 0;
    for (int64_t v = -ch_floor_div(-(int64_t)sc->min, sc->step) * sc->step; v <= sc->max; v += sc->step) {
        char buf[48];
        ch_number(buf, sizeof(buf), v, a->decimals, a->unit);
        const int w = ch_text_width(a, buf);
        if (w > wide) wide = w;
    }
    return wide;
}

int dgx_chart_axis_size(const dgx_chart_t *chart, const dgx_chart_axis_t *axis)
{
    if (!chart || !axis) return 0;
    const int reach = ch_axis_reach(axis);
    if (!axis->text || !axis->text->font) return reach;
    if (axis->side == DGX_CHART_AXIS_BOTTOM) {
        int top, height;
        dgx_font_bounds(axis->text, "0123456789", &top, &height);
        return reach + height;
    }
    dgx_chart_scale_t sc;
    dgx_chart_scale(chart, axis->side == DGX_CHART_AXIS_RIGHT ? DGX_CHART_RIGHT_SCALE : DGX_CHART_LEFT_SCALE, &sc);
    return reach + ch_widest_step(chart, &sc, axis);
}

esp_err_t dgx_chart_axis_draw(dgx_screen_t *scr, const dgx_chart_t *chart, const dgx_chart_axis_t *axis)
{
    esp_err_t err = ch_check(scr, chart);
    if (err != ESP_OK) return err;
    if (!axis || axis->side < DGX_CHART_AXIS_LEFT || axis->side > DGX_CHART_AXIS_BOTTOM) {
        ESP_LOGE(TAG, "an axis is left, right or bottom");
        return ESP_ERR_INVALID_ARG;
    }
    const dgx_chart_t *c = chart;
    ch_ctx_t           x;
    ch_context(c, &x);
    const bool text = axis->text && axis->text->font;
    const int  line = (axis->flags & DGX_CHART_AXIS_LINE) ? 1 : 0, tick = axis->tick > 0 ? axis->tick : 0, gap = axis->gap > 0 ? axis->gap : 0;
    const int  size = dgx_chart_axis_size(c, axis);
    int        top = 0, height = 0;
    if (text) dgx_font_bounds(axis->text, "0123456789", &top, &height);
    char buf[48];
    dgx_screen_batch_begin(scr);
    if (axis->side == DGX_CHART_AXIS_BOTTOM) {
        const int every = ch_every(c, &x, axis), row = c->y + c->h;
        if (axis->flags & DGX_CHART_AXIS_PAPER) {
            int over = 0;
            for (int k = 0; text && k < c->count; ++k)
                if ((c->shifted + (uint32_t)k) % (uint32_t)every == 0) {
                    ch_label(c, axis, k, buf, sizeof(buf));
                    const int w = ch_text_width(axis, buf) / 2 + 1;
                    if (w > over) over = w;
                }
            dgx_fill_rectangle(scr, c->x - over, row, c->w + 2 * over, size, axis->paper);
        }
        if (line) dgx_fill_rectangle(scr, c->x, row, c->w, 1, axis->color);
        for (int k = 0; k < c->count; ++k) {
            if ((c->shifted + (uint32_t)k) % (uint32_t)every) continue;
            const int at = ch_x(c, x.cells, k);
            if (tick) dgx_fill_rectangle(scr, (int)ch_floor_div(at, DGX_SUBPIXEL), row + line, 1, tick, axis->color);
            if (!text) continue;
            ch_label(c, axis, k, buf, sizeof(buf));
            const int w = ch_text_width(axis, buf);
            dgx_font_draw(axis->text, (int)ch_floor_div(at - w * DGX_SUBPIXEL / 2, DGX_SUBPIXEL), row + line + tick + gap - top, buf);
        }
    } else {
        const bool               right = axis->side == DGX_CHART_AXIS_RIGHT;
        const dgx_chart_scale_t *sc    = &x.scale[right];
        const int                edge  = right ? c->x + c->w : c->x - 1; /* the column just outside the field */
        if (axis->flags & DGX_CHART_AXIS_PAPER) {
            const int over = text ? (height + 1) / 2 + 1 : 0;
            dgx_fill_rectangle(scr, right ? edge : edge - size + 1, c->y - over, size, c->h + 2 * over, axis->paper);
        }
        if (line) dgx_fill_rectangle(scr, edge, c->y, 1, c->h, axis->color);
        for (int64_t v = -ch_floor_div(-(int64_t)sc->min, sc->step) * sc->step; v <= sc->max; v += sc->step) {
            const int row = (int)ch_floor_div(dgx_chart_y_of(sc, c, (int32_t)v), DGX_SUBPIXEL);
            if (tick) dgx_fill_rectangle(scr, right ? edge + line : edge - line - tick + 1, row, tick, 1, axis->color);
            if (!text) continue;
            ch_number(buf, sizeof(buf), v, axis->decimals, axis->unit);
            const int w = ch_text_width(axis, buf), reach = line + tick + gap;
            dgx_font_draw(axis->text, right ? edge + reach : edge - reach - w + 1, row - top - height / 2, buf);
        }
    }
    dgx_screen_batch_end(scr);
    return ESP_OK;
}

/* ----------------------------------------------------------------- the pie */

esp_err_t dgx_chart_pie_draw(dgx_screen_t *scr, const dgx_chart_pie_t *pie)
{
    if (!scr || !pie || !pie->values || !pie->paints || pie->count < 1 || pie->r_outer <= 0) {
        ESP_LOGE(TAG, "a pie takes values, their paints and an outer radius");
        return ESP_ERR_INVALID_ARG;
    }
    int64_t total = 0;
    int     first = -1, last = -1;
    for (int i = 0; i < pie->count; ++i)
        if (pie->values[i] > 0) {
            total += pie->values[i], last = i;
            if (first < 0) first = i;
        }
    if (!total) return ESP_OK;
    const double deg = 180.0 / 3.14159265358979323846, gap = pie->gap > 0 ? (double)pie->gap / pie->r_outer * deg : 0;
    int64_t      sum = 0;
    esp_err_t    err = ESP_OK;
    dgx_screen_batch_begin(scr);
    for (int i = 0; i < pie->count && err == ESP_OK; ++i) {
        if (pie->values[i] <= 0) continue;
        /* where the slice begins and ends, in values clockwise from where the first begins */
        double begin = (double)sum, end = (double)(sum += pie->values[i]);
        int    next  = i + 1;
        while (next < pie->count && pie->values[next] <= 0) ++next;
        /*
         * Without a gap a slice goes on to the middle of the next one, which is
         * drawn over it, and the first one back to the middle of the last: an
         * edge where two slices meet is soft on the one drawn over, under it
         * lies the other, whole, at every radius, and no other edge lies
         * there.
         */
        if (!gap && first != last) {
            if (next < pie->count && !(pie->paints[next].flags & DGX_PAINT_OPACITY)) end += pie->values[next] / 2.0;
            if (i == first && !(pie->paints[last].flags & DGX_PAINT_OPACITY)) begin -= pie->values[last] / 2.0;
        }
        /* clockwise from the top: down from 90 in the degrees of a ring, which go counter-clockwise */
        double from = 90.0 - pie->turn - begin * 360.0 / (double)total, to = 90.0 - pie->turn - end * 360.0 / (double)total;
        if (gap > 0) {
            from -= gap / 2, to += gap / 2;
            if (to >= from) continue;
        }
        const dgx_ring_t ring = {.x       = pie->x,
                                 .y       = pie->y,
                                 .r_inner = pie->r_inner > 0 ? pie->r_inner : 0,
                                 .r_outer = pie->r_outer,
                                 .from    = (float)to,
                                 .to      = (float)from,
                                 .paint   = pie->paints[i]};
        err = dgx_fill_ring_with(scr, &ring);
    }
    dgx_screen_batch_end(scr);
    return err;
}

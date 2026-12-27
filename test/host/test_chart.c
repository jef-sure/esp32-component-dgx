/*
 * dgx_chart.h: the scales found from the values, the places across the field and back, the chart drawn in its field
 * and nowhere else, within the clip of the program, which it gives back; bars, gaps and the area under a line where
 * they belong. Lines, curves and areas lie where their shapes do, sampled 64 times a pixel. A chart drawn by bands of
 * rows is the same pixels as the chart drawn whole. A chart whose values change in a few places and is drawn again
 * there is the same pixels as the chart of the new values drawn whole, for lines, curves, bars and areas, hard and
 * soft, opaque and translucent, on screens of 24, 16, 8 and 1 bits. Values put in by dgx_chart_push(), moving or
 * swept, leave the chart drawn whole. The numbers of the labels; the ticks of the axes on the rows and the columns of
 * the lines of the grid, the labels outside the field, the band of an axis filled.
 */
#include "draw/chart.c"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_chart.h"
#include "dgx_vscreen.h"
#include "fonts/LiberationSansRegular12.h"

#define W 170
#define H 130

static uint32_t seed = 20261215;

static int rnd(int lo, int hi)
{
    seed = seed * 1103515245u + 12345u;
    return lo + (int)((seed >> 8) % (uint32_t)(hi - lo + 1));
}

static uint8_t *memory(dgx_screen_t *s)
{
    return ((dgx_vscreen_t *)s)->v_array;
}

static size_t size_of(dgx_screen_t *s)
{
    return ((size_t)W * H * s->color_bits + 7) / 8;
}

static uint32_t pixel(dgx_screen_t *s, int x, int y)
{
    return s->get_pixel(s, x, y);
}

static void fill(dgx_screen_t *s, uint32_t color)
{
    dgx_fill_rectangle(s, 0, 0, W, H, color);
}

/* ---- the scale ---- */

static dgx_chart_scale_t scale_of(int32_t *values, int count, int kind, uint32_t flags, int h)
{
    dgx_chart_series_t s = {.values = values, .kind = kind, .flags = flags};
    dgx_chart_t        c = {.x = 0, .y = 0, .w = 100, .h = h, .series = &s, .series_count = 1, .count = count};
    dgx_chart_scale_t  sc;
    dgx_chart_scale(&c, (flags & DGX_CHART_RIGHT) ? DGX_CHART_RIGHT_SCALE : DGX_CHART_LEFT_SCALE, &sc);
    return sc;
}

static void test_scale(void)
{
    int32_t           warm[] = {18, 21, 24, 19, DGX_CHART_GAP};
    dgx_chart_scale_t sc     = scale_of(warm, 5, DGX_CHART_LINE, 0, 100);
    CHECK(sc.min == 15 && sc.max == 25 && sc.step == 5);
    /* bars and areas stand on zero */
    int32_t rain[] = {3, 17, 9};
    sc             = scale_of(rain, 3, DGX_CHART_BARS, 0, 100);
    CHECK(sc.min == 0 && sc.max == 20 && sc.step == 10);
    sc = scale_of(warm, 5, DGX_CHART_LINE, DGX_CHART_AREA, 100);
    CHECK(sc.min == 0 && sc.max == 40 && sc.step == 20);
    int32_t frost[] = {-13, 4, -2};
    sc              = scale_of(frost, 3, DGX_CHART_LINE, 0, 100);
    CHECK(sc.min == -20 && sc.max == 10 && sc.step == 10);
    /* a taller field, more steps */
    sc = scale_of(frost, 3, DGX_CHART_LINE, 0, 400);
    CHECK(sc.step == 2 && sc.min == -14 && sc.max == 4);
    /* values all alike: a step either way; none: 0 to 1 */
    int32_t flat[] = {7, 7, DGX_CHART_GAP};
    sc             = scale_of(flat, 3, DGX_CHART_LINE, 0, 100);
    CHECK(sc.min == 6 && sc.max == 8 && sc.step == 1);
    int32_t none[] = {DGX_CHART_GAP, DGX_CHART_GAP};
    sc             = scale_of(none, 2, DGX_CHART_LINE, 0, 100);
    CHECK(sc.min == 0 && sc.max == 1 && sc.step == 1);
    int32_t zeros[] = {0, 0};
    sc              = scale_of(zeros, 2, DGX_CHART_BARS, 0, 100);
    CHECK(sc.min == 0 && sc.max == 1);
    /* large values do not overflow */
    int32_t big[] = {INT32_MAX, INT32_MIN + 1};
    sc            = scale_of(big, 2, DGX_CHART_LINE, 0, 100);
    CHECK(sc.min <= INT32_MIN + 1 + 0 && sc.max == INT32_MAX && sc.step > 0);

    /* a scale given is kept, its step round; hidden series and the other side count for nothing */
    int32_t            hot[] = {1000, 2000};
    dgx_chart_series_t two[] = {{.values = warm, .kind = DGX_CHART_LINE}, {.values = hot, .kind = DGX_CHART_LINE, .flags = DGX_CHART_HIDDEN},
                                {.values = rain, .kind = DGX_CHART_BARS, .flags = DGX_CHART_RIGHT}};
    dgx_chart_t        c     = {.w = 100, .h = 100, .series = two, .series_count = 3, .count = 3};
    dgx_chart_scale(&c, DGX_CHART_LEFT_SCALE, &sc);
    CHECK(sc.min == 15 && sc.max == 25);
    dgx_chart_scale(&c, DGX_CHART_RIGHT_SCALE, &sc);
    CHECK(sc.min == 0 && sc.max == 20);
    c.min[0] = 100, c.max[0] = -50;
    dgx_chart_scale(&c, DGX_CHART_LEFT_SCALE, &sc);
    CHECK(sc.min == -50 && sc.max == 100 && sc.step == 100);
    c.step_px = 10;
    dgx_chart_scale(&c, DGX_CHART_LEFT_SCALE, &sc);
    CHECK(sc.step == 20);
}

/* ---- places and values on the screen ---- */

static void test_places(void)
{
    int32_t            v[40] = {0};
    dgx_chart_series_t line  = {.values = v};
    dgx_chart_t        c     = {.x = 10, .y = 20, .w = 79, .h = 50, .series = &line, .series_count = 1, .count = 40};
    CHECK(dgx_chart_x_of(&c, 0) == 10 * 16 + 8);
    CHECK(dgx_chart_x_of(&c, 39) == 88 * 16 + 8);
    CHECK(dgx_chart_x_of(&c, 1) == 12 * 16 + 8);
    for (int k = 0; k < 40; ++k) CHECK(dgx_chart_place_at(&c, dgx_chart_x_of(&c, k) / 16) == k);
    CHECK(dgx_chart_place_at(&c, 0) == 0 && dgx_chart_place_at(&c, 500) == 39);
    c.count = 1;
    CHECK(dgx_chart_x_of(&c, 0) == 10 * 16 + 79 * 8);
    /* with bars: the middles of cells */
    line.kind = DGX_CHART_BARS, c.count = 10, c.w = 80;
    CHECK(dgx_chart_x_of(&c, 0) == 10 * 16 + 64);
    CHECK(dgx_chart_x_of(&c, 9) == 10 * 16 + 80 * 16 - 64);
    for (int k = 0; k < 10; ++k) CHECK(dgx_chart_place_at(&c, dgx_chart_x_of(&c, k) / 16) == k);
    CHECK(dgx_chart_place_at(&c, 10 + 7) == 0 && dgx_chart_place_at(&c, 10 + 8) == 1);
    /* the ends of a scale: the middles of the first and the last row */
    const dgx_chart_scale_t sc = {.min = -10, .max = 30, .step = 10};
    CHECK(dgx_chart_y_of(&sc, &c, 30) == 20 * 16 + 8);
    CHECK(dgx_chart_y_of(&sc, &c, -10) == 69 * 16 + 8);
    CHECK(dgx_chart_y_of(&sc, &c, 10) == (20 * 16 + 8 + 69 * 16 + 8) / 2);
    /* far past the scale, a field away */
    CHECK(dgx_chart_y_of(&sc, &c, 1000000) == 20 * 16 + 8 - 50 * 16);
    CHECK(dgx_chart_y_of(&sc, &c, -1000000) == 69 * 16 + 8 + 50 * 16);
}

/* ---- what goes where ---- */

static void test_parts(dgx_screen_t *s)
{
    const uint32_t paper = s->color_bits == 8 ? 3 : 0x1111, ink = s->color_bits == 8 ? 200 : 0xf800, area = s->color_bits == 8 ? 90 : 0x07e0;
    const uint32_t grid = s->color_bits == 8 ? 40 : 0x4208, outside = s->color_bits == 8 ? 7 : 0xabcd;
    /* bars of 0, 5 and 10 on a scale of 0 to 10, three cells of 30 pixels */
    int32_t            bars[] = {0, 5, 10};
    dgx_chart_series_t b      = {.values = bars, .kind = DGX_CHART_BARS, .paint = {.color = ink}};
    dgx_chart_t        c = {.x = 20, .y = 10, .w = 90, .h = 101, .series = &b, .series_count = 1, .count = 3, .min = {0}, .max = {10}, .paper = paper};
    fill(s, outside);
    CHECK(dgx_chart_draw(s, &c) == ESP_OK);
    CHECK(c.drawn && c.drawn_min[0] == 0 && c.drawn_max[0] == 10);
    /* the field all drawn, and nothing past it */
    int out = 0, in = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const bool field = x >= 20 && x < 110 && y >= 10 && y < 111;
            if (field) in += pixel(s, x, y) == outside;
            else out += pixel(s, x, y) != outside;
        }
    CHECK(in == 0 && out == 0);
    /* a bar of 0 is none, one of 5 stands half the field, one of 10 all of it; three quarters of a cell wide */
    CHECK(pixel(s, 35, 100) == paper);
    CHECK(pixel(s, 65, 100) == ink && pixel(s, 65, 65) == ink && pixel(s, 65, 55) == paper);
    CHECK(pixel(s, 95, 11) == ink && pixel(s, 95, 109) == ink);
    CHECK(pixel(s, 95 - 11, 60) == ink && pixel(s, 95 + 10, 60) == ink && pixel(s, 95 - 13, 60) == paper && pixel(s, 95 + 12, 60) == paper);

    /* a line with a gap, and the area under it down to zero; the grid at the steps */
    int32_t            vals[] = {20, 20, DGX_CHART_GAP, DGX_CHART_GAP, 60, 60, 60};
    dgx_chart_series_t l      = {.values = vals, .kind = DGX_CHART_LINE, .width = 32, .flags = DGX_CHART_AREA, .paint = {.color = ink}, .area = {.color = area}};
    c = (dgx_chart_t){.x = 10, .y = 10, .w = 121, .h = 101, .series = &l, .series_count = 1, .count = 7, .min = {-50}, .max = {50},
                      .paper = paper, .grid = grid, .flags = DGX_CHART_GRID};
    fill(s, outside);
    CHECK(dgx_chart_draw(s, &c) == ESP_OK);
    /* places 20 pixels apart from x 10.5; zero at row 60.5, 20 at 40.5; 60 past the top, the line cut off, the area up to it */
    CHECK(pixel(s, 20, 40) == ink && pixel(s, 20, 36) == paper && pixel(s, 20, 50) == area);
    CHECK(pixel(s, 20, 70) == paper || pixel(s, 20, 70) == grid);
    CHECK(pixel(s, 60, 45) == paper);
    CHECK(pixel(s, 100, 10) == area && pixel(s, 100, 45) == area && pixel(s, 100, 62) == paper);
    /* the grid: rows of -50, 0 and 50 */
    CHECK(pixel(s, 55, 110) == grid && pixel(s, 55, 60) == grid && pixel(s, 55, 10) == grid && pixel(s, 55, 35) == paper);

    /* the clip of the program is kept to, and given back */
    fill(s, outside);
    dgx_screen_clip(s, 50, 0, 30, 40);
    CHECK(dgx_chart_draw(s, &c) == ESP_OK);
    int cx, cy, cw, ch;
    dgx_screen_clip_get(s, &cx, &cy, &cw, &ch);
    CHECK(cx == 50 && cy == 0 && cw == 30 && ch == 40);
    dgx_screen_unclip(s);
    out = in = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const bool drawn = x >= 50 && x < 80 && y >= 10 && y < 40;
            if (drawn) in += pixel(s, x, y) == outside;
            else out += pixel(s, x, y) != outside;
        }
    CHECK(in == 0 && out == 0);
}

static void test_refused(dgx_screen_t *s)
{
    int32_t            v[32] = {0};
    dgx_chart_series_t l    = {.values = v};
    dgx_chart_t        c    = {.x = 0, .y = 0, .w = 1, .h = 10, .series = &l, .series_count = 1, .count = 2};
    CHECK(dgx_chart_draw(s, &c) == ESP_ERR_INVALID_ARG); /* two values on one pixel */
    c.w = 2, c.count = 17;
    CHECK(dgx_chart_draw(s, &c) == ESP_OK); /* 16 a pixel */
    c.count = 18;
    CHECK(dgx_chart_draw(s, &c) == ESP_ERR_INVALID_ARG);
    c.count = 8;
    CHECK(dgx_chart_draw(s, &c) == ESP_OK);
    c.first = 8;
    CHECK(dgx_chart_draw(s, &c) == ESP_ERR_INVALID_ARG);
    c.first = 0, l.values = NULL;
    CHECK(dgx_chart_draw(s, &c) == ESP_ERR_INVALID_ARG);
    l.values = v, c.h = 0;
    CHECK(dgx_chart_draw(s, &c) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_chart_draw(NULL, &c) == ESP_ERR_INVALID_ARG && dgx_chart_draw(s, NULL) == ESP_ERR_INVALID_ARG);
    /* no series: the paper and the grid */
    c = (dgx_chart_t){.w = 10, .h = 10, .count = 3};
    CHECK(dgx_chart_draw(s, &c) == ESP_OK);
}

/* ---- drawn again where values change: the chart of the new values ---- */

#define MAXC 640

static int32_t values[3][MAXC];

static uint32_t any_color(dgx_screen_t *s)
{
    return s->color_bits == 8 ? (uint32_t)rnd(1, 255) : (uint32_t)rnd(1, 0xffff);
}

static dgx_paint_t any_paint(dgx_screen_t *s, const dgx_chart_t *c)
{
    dgx_paint_t p = {.color = any_color(s)};
    if (rnd(0, 1)) p.flags |= DGX_PAINT_SOFT;
    if (rnd(0, 3) == 0) p.flags |= DGX_PAINT_OPACITY, p.opacity = (uint8_t)rnd(40, 220);
    if (rnd(0, 4) == 0) {
        p.flags |= DGX_PAINT_LINEAR, p.color2 = any_color(s);
        p.gx[0] = p.gx[1] = c->x * 16, p.gy[0] = c->y * 16, p.gy[1] = (c->y + c->h) * 16;
    }
    return p;
}

static int differ(dgx_screen_t *a, dgx_screen_t *b, int *worst)
{
    int n = 0;
    *worst = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const uint32_t p = pixel(a, x, y), q = pixel(b, x, y);
            if (p == q) continue;
            ++n;
            const int d = a->color_bits == 8 ? abs((int)p - (int)q) : 99;
            if (d > *worst) *worst = d;
        }
    return n;
}

static void test_again(dgx_screen_t *a, dgx_screen_t *b, int rounds)
{
    int bad = 0, wholes = 0, total = 0;
    for (int round = 0; round < rounds; ++round) {
        dgx_chart_series_t series[3];
        dgx_chart_t        c = {.x = rnd(0, 20), .y = rnd(0, 20), .w = rnd(30, 140), .h = rnd(20, 100)};
        const int          many = rnd(0, 9);
        c.count                 = many == 0 ? rnd(1, 4) : many < 7 ? rnd(2, c.w) : rnd(c.w, c.w * 4);
        if (c.count > MAXC) c.count = MAXC;
        c.first        = rnd(0, c.count - 1);
        c.series_count = rnd(1, 3);
        c.paper        = any_color(a);
        c.grid         = any_color(a);
        c.flags        = rnd(0, 1) ? DGX_CHART_GRID : 0;
        c.grid_x       = rnd(0, 2) ? 0 : rnd(1, 7);
        const bool given = rnd(0, 2) != 0;
        if (given) c.min[0] = -40, c.max[0] = 140, c.min[1] = 0, c.max[1] = 1000;
        for (int i = 0; i < c.series_count; ++i) {
            dgx_chart_series_t *s = &series[i];
            *s                    = (dgx_chart_series_t){.values = values[i], .kind = rnd(0, 2), .paint = any_paint(a, &c), .area = any_paint(a, &c)};
            s->width              = rnd(0, 3) ? rnd(8, 72) : 0;
            if (s->kind != DGX_CHART_BARS && rnd(0, 2) == 0) s->flags |= DGX_CHART_AREA;
            if (rnd(0, 3) == 0) s->flags |= DGX_CHART_RIGHT;
            if (rnd(0, 9) == 0) s->flags |= DGX_CHART_HIDDEN;
            const int scale = s->flags & DGX_CHART_RIGHT ? 10 : 1;
            int       v     = rnd(-50, 150);
            for (int k = 0; k < c.count; ++k) {
                v += rnd(-25, 25);
                values[i][k] = rnd(0, 11) == 0 ? DGX_CHART_GAP : v * scale;
            }
        }
        c.series = series;
        /* the old chart drawn whole, some values changed and drawn again; the new chart drawn whole */
        memset(memory(b), 0, size_of(b));
        CHECK(dgx_chart_draw(b, &c) == ESP_OK);
        const int from = rnd(-2, c.count - 1), n = rnd(0, 6);
        for (int i = 0; i < c.series_count; ++i)
            for (int k = from; k < from + n; ++k) {
                if (k < 0 || k >= c.count) continue;
                const int j = (c.first + k) % c.count;
                values[i][j] = rnd(0, 5) == 0 ? DGX_CHART_GAP : rnd(-60, 160) * (series[i].flags & DGX_CHART_RIGHT ? 10 : 1);
            }
        bool whole;
        CHECK(dgx_chart_redraw(b, &c, from, n, &whole) == ESP_OK);
        wholes += whole;
        if (given) CHECK(!whole);
        memset(memory(a), 0, size_of(a));
        CHECK(dgx_chart_draw(a, &c) == ESP_OK);
        int       worst;
        const int d = differ(a, b, &worst);
        total += d;
        if (d) {
            ++bad;
            if (bad <= 5)
                fprintf(stderr, "round %d on %d bits: %d pixels differ (worst %d), count %d, w %d, from %d n %d\n", round, a->color_bits, d, worst,
                        c.count, c.w, from, n);
        }
    }
    CHECK(bad == 0);
    printf("%d bits: %d charts drawn again in part, %d of them whole for a new scale; %d differ, %d pixels\n", a->color_bits, rounds,
           wholes, bad, total);
}

/* ---- values put in ---- */

static void random_chart(dgx_screen_t *a, dgx_chart_t *c, dgx_chart_series_t *series, bool whole_step)
{
    *c = (dgx_chart_t){.x = rnd(0, 20), .y = rnd(0, 20), .h = rnd(20, 100)};
    c->series_count = rnd(1, 3);
    bool bars       = false;
    for (int i = 0; i < c->series_count; ++i) {
        dgx_chart_series_t *s = &series[i];
        *s                    = (dgx_chart_series_t){.values = values[i], .kind = rnd(0, 2), .paint = any_paint(a, c), .area = any_paint(a, c)};
        bars                  = bars || s->kind == DGX_CHART_BARS;
        s->width              = rnd(0, 3) ? rnd(8, 72) : 0;
        if (s->kind != DGX_CHART_BARS && rnd(0, 2) == 0) s->flags |= DGX_CHART_AREA;
        if (rnd(0, 3) == 0) s->flags |= DGX_CHART_RIGHT;
    }
    c->series = series;
    /* places a whole number of pixels apart, or not */
    const int step = rnd(1, 9);
    c->count       = rnd(2, 140 / step);
    c->w           = whole_step ? (bars ? c->count * step : (c->count - 1) * step + 1) : rnd(c->count, 140);
    c->first       = rnd(0, c->count - 1);
    c->paper       = any_color(a);
    c->grid        = any_color(a);
    c->flags       = rnd(0, 1) ? DGX_CHART_GRID : 0;
    c->grid_x      = rnd(0, 2) ? 0 : rnd(1, 7);
    c->shifted     = rnd(0, 3) ? 0 : (uint32_t)rnd(0, 100000);
    if (rnd(0, 2)) c->min[0] = -40, c->max[0] = 140, c->min[1] = 0, c->max[1] = 1000;
    for (int i = 0; i < c->series_count; ++i)
        for (int k = 0; k < c->count; ++k) values[i][k] = rnd(0, 11) == 0 ? DGX_CHART_GAP : rnd(-50, 150) * (series[i].flags & DGX_CHART_RIGHT ? 10 : 1);
}

static void test_push(dgx_screen_t *a, dgx_screen_t *b, int rounds)
{
    int bad = 0, pushes = 0, wholes = 0;
    for (int round = 0; round < rounds; ++round) {
        dgx_chart_series_t series[3];
        dgx_chart_t        c;
        random_chart(a, &c, series, rnd(0, 3) != 0);
        c.mode = rnd(0, 2) ? DGX_CHART_SHIFT : DGX_CHART_SWEEP;
        c.next = rnd(0, c.count - 1);
        memset(memory(b), 0, size_of(b));
        if (rnd(0, 3)) CHECK(dgx_chart_draw(b, &c) == ESP_OK);
        /* more than a strip of values: the strips begin where they did */
        const int n = rnd(1, 40);
        for (int p = 0; p < n; ++p) {
            int32_t v[3];
            for (int i = 0; i < 3; ++i) v[i] = rnd(0, 9) == 0 ? DGX_CHART_GAP : rnd(-50, 150) * (series[i].flags & DGX_CHART_RIGHT ? 10 : 1);
            bool whole;
            CHECK(dgx_chart_push(b, &c, v, &whole) == ESP_OK);
            wholes += whole, ++pushes;
            dgx_chart_t again = c;
            memset(memory(a), 0, size_of(a));
            CHECK(dgx_chart_draw(a, &again) == ESP_OK);
            int       worst;
            const int d = differ(a, b, &worst);
            if (d) {
                if (++bad <= 5)
                    fprintf(stderr, "round %d push %d on %d bits, %s: %d pixels differ (worst %d), count %d, w %d, shifted %u\n", round, p,
                            a->color_bits, c.mode == DGX_CHART_SWEEP ? "sweep" : "shift", d, worst, c.count, c.w, (unsigned)c.shifted);
                break;
            }
        }
    }
    CHECK(bad == 0);
    printf("%d bits: %d values pushed, %d drew the whole chart; %d differ\n", a->color_bits, pushes, wholes, bad);
}

/* ---- drawn by bands: the picture of the chart drawn whole ---- */

static void test_bands(dgx_screen_t *a, dgx_screen_t *b, int rounds)
{
    int bad = 0;
    for (int round = 0; round < rounds; ++round) {
        dgx_chart_series_t series[3];
        dgx_chart_t        c;
        random_chart(a, &c, series, rnd(0, 1));
        /* every other chart is past the edges of the screen, above and left of it */
        if (round & 1) c.x -= 30, c.y -= 40;
        memset(memory(a), 0, size_of(a)), memset(memory(b), 0, size_of(b));
        CHECK(dgx_chart_draw(a, &c) == ESP_OK);
        const int rows = rnd(0, 2) ? 16 : rnd(1, 40);
        for (int y = 0; y < H; y += rows) {
            dgx_screen_clip(b, 0, y, W, rows);
            CHECK(dgx_chart_draw(b, &c) == ESP_OK);
        }
        dgx_screen_unclip(b);
        int       worst;
        const int d = differ(a, b, &worst);
        if (d && ++bad <= 5) fprintf(stderr, "round %d on %d bits: bands of %d rows, %d pixels differ\n", round, a->color_bits, rows, d);
    }
    CHECK(bad == 0);
    printf("%d bits: %d charts drawn by bands; %d differ\n", a->color_bits, rounds, bad);
}

/* ---- lines against the shapes they stand for, sampled ---- */

#define SAMPLES 8

static double sign_of(double v)
{
    return (v > 0) - (v < 0);
}

/* the points of a line, or of a monotone curve in chords far shorter than a pixel, in pixels */
static int way_of(const dgx_chart_t *c, const dgx_chart_scale_t *sc, const int32_t *v, bool curve, double *px, double *py)
{
    double    x[MAXC], y[MAXC], m[MAXC];
    const int n = c->count;
    for (int i = 0; i < n; ++i) x[i] = dgx_chart_x_of(c, i) / 16., y[i] = dgx_chart_y_of(sc, c, v[i]) / 16.;
    if (!curve || n < 3) {
        for (int i = 0; i < n; ++i) px[i] = x[i], py[i] = y[i];
        return n;
    }
    for (int i = 1; i < n - 1; ++i) {
        const double h0 = x[i] - x[i - 1], h1 = x[i + 1] - x[i], a = (y[i] - y[i - 1]) / h0, b = (y[i + 1] - y[i]) / h1;
        m[i] = (sign_of(a) + sign_of(b)) * fmin(fmin(fabs(a), fabs(b)), .5 * fabs((a * h1 + b * h0) / (h0 + h1)));
    }
    for (int e = 0; e < 2; ++e) {
        const int    i = e ? n - 1 : 0, j = e ? n - 2 : 1;
        const double a = (y[i] - y[j]) / (x[i] - x[j]);
        double       t = (3 * a - m[j]) / 2;
        if (sign_of(t) != sign_of(a)) t = 0;
        else if (fabs(t) > 3 * fabs(a)) t = 3 * a;
        m[i] = t;
    }
    int k = 0;
    px[k] = x[0], py[k++] = y[0];
    for (int i = 0; i + 1 < n; ++i)
        for (int j = 1; j <= 16; ++j) {
            const double h = x[i + 1] - x[i], t = j / 16., d = y[i + 1] - y[i], c1 = m[i] * h, c3 = c1 + m[i + 1] * h - 2 * d;
            px[k] = x[i] + h * t, py[k++] = y[i] + t * (c1 + t * (d - c1 - c3 + t * c3));
        }
    return k;
}

/* the share of the pixel (x, y) the line covers, or the area between it and the row `base` */
static double share_of(const double *px, const double *py, int n, double hw, bool area, double base, int x, int y)
{
    int in = 0, k0 = 0, k1 = n - 1;
    while (k0 + 1 < k1 && px[k0 + 1] + hw < x) ++k0;
    while (k1 > k0 + 1 && px[k1 - 1] - hw > x + 1) --k1;
    for (int j = 0; j < SAMPLES * SAMPLES; ++j) {
        const double sx = x + (j % SAMPLES + .5) / SAMPLES, sy = y + (j / SAMPLES + .5) / SAMPLES;
        for (int k = k0; k < k1; ++k) {
            const double dx = px[k + 1] - px[k], dy = py[k + 1] - py[k];
            if (area) {
                if (sx < px[k] || sx >= px[k + 1]) continue;
                const double at = py[k] + dy * (sx - px[k]) / dx;
                in += sy >= fmin(at, base) && sy < fmax(at, base);
                break;
            }
            double t = ((sx - px[k]) * dx + (sy - py[k]) * dy) / (dx * dx + dy * dy);
            t        = t < 0 ? 0 : t > 1 ? 1 : t;
            const double ex = px[k] + t * dx - sx, ey = py[k] + t * dy - sy;
            if (ex * ex + ey * ey <= hw * hw) {
                ++in;
                break;
            }
        }
    }
    return (double)in / (SAMPLES * SAMPLES);
}

static void test_true(int rounds)
{
    enum { FW = 100, FH = 70 };
    static double px[MAXC * 16], py[MAXC * 16];
    dgx_screen_t *s = dgx_vscreen_init(FW, FH, 24, DgxScreenRGB);
    CHECK(s);
    static const char *const kinds[] = {"lines", "curves", "areas", "areas under curves"};
    for (int kind = 0; kind < 4; ++kind) {
        const bool curve = kind & 1, area = kind & 2;
        double     worst = 0, sum = 0;
        int        lit   = 0;
        for (int round = 0; round < rounds; ++round) {
            /* values that wander, and in every fourth chart leap */
            const int n = rnd(1, 40), leap = round % 4 ? 12 : 60;
            values[0][0] = rnd(0, 100);
            for (int k = 1; k < n; ++k) values[0][k] = values[0][k - 1] + rnd(-leap, leap);
            dgx_chart_series_t one = {.values = values[0], .kind = curve ? DGX_CHART_CURVE : DGX_CHART_LINE, .width = round % 8 == 7 ? rnd(130, 300) : rnd(16, 80)};
            const dgx_paint_t  ink = {.color = 0xffffff, .flags = DGX_PAINT_SOFT}, none = {.color = 0};
            one.paint              = area ? none : ink;
            if (area) one.flags = DGX_CHART_AREA, one.area = ink, one.width = 16;
            dgx_chart_t       c = {.x = 7, .y = 3, .w = rnd(40, 90), .h = 60, .count = n, .series = &one, .series_count = 1, .min = {-20}, .max = {120}};
            dgx_chart_scale_t sc;
            dgx_chart_scale(&c, 0, &sc);
            dgx_fill_rectangle(s, 0, 0, FW, FH, 0);
            CHECK(dgx_chart_draw(s, &c) == ESP_OK);
            const int    m    = way_of(&c, &sc, values[0], curve, px, py);
            const double base = dgx_chart_y_of(&sc, &c, 0) / 16., hw = one.width / 32.;
            for (int y = c.y; y < c.y + c.h; ++y)
                for (int x = c.x; x < c.x + c.w; ++x) {
                    /* a line of one value is a dot; the black line over an area hides its edge */
                    const double u = n == 1 ? (area ? 0 : hypot(x + .5 - px[0], y + .5 - py[0]) < hw) : share_of(px, py, m, hw, area, base, x, y);
                    if (n == 1 && !area && fabs(hypot(x + .5 - px[0], y + .5 - py[0]) - hw) < 1) continue;
                    if (area && share_of(px, py, m, hw + .1, false, 0, x, y) > 0) continue;
                    const double e = fabs((pixel(s, x, y) & 255) / 255. - u);
                    lit += u > 0, sum += e;
                    if (e > worst) worst = e;
                }
        }
        printf("%d charts, %s: a pixel off by %.3f at the most, by %.4f on average\n", rounds, kinds[kind], worst, sum / lit);
        CHECK(worst < 0.3 && sum / lit < 0.02);
    }
    dgx_screen_destroy(&s);
}

/* ---- the axes ---- */

static void test_numbers(void)
{
    char b[32];
    ch_number(b, sizeof(b), 254, 1, NULL);
    CHECK(!strcmp(b, "25.4"));
    ch_number(b, sizeof(b), 5, 2, " %");
    CHECK(!strcmp(b, "0.05 %"));
    ch_number(b, sizeof(b), -5, 1, NULL);
    CHECK(!strcmp(b, "-0.5"));
    ch_number(b, sizeof(b), 0, 1, "°");
    CHECK(!strcmp(b, "0.0°"));
    ch_number(b, sizeof(b), -120, 0, NULL);
    CHECK(!strcmp(b, "-120"));
    ch_number(b, sizeof(b), INT64_MIN + 1, 0, NULL);
    CHECK(!strcmp(b, "-9223372036854775807"));
    ch_number(b, 4, 12345, 0, NULL);
    CHECK(!strcmp(b, "123"));
    ch_number(b, sizeof(b), 7, 12, NULL);
    CHECK(!strcmp(b, "0.000000007"));
}

static void place_label(const dgx_chart_t *c, int place, char *buf, int size, void *user)
{
    snprintf(buf, size, "%s%d", (const char *)user, place);
}

static void test_axes(dgx_screen_t *s)
{
    const uint32_t paper = s->color_bits == 8 ? 3 : 0x1111, grid = s->color_bits == 8 ? 40 : 0x4208, tick = s->color_bits == 8 ? 250 : 0xffe0;
    const uint32_t outside = s->color_bits == 8 ? 7 : 0xabcd, ink = s->color_bits == 8 ? 200 : 0xf800;
    int32_t            v[13];
    for (int k = 0; k < 13; ++k) v[k] = k * 17 - 40;
    dgx_chart_series_t l = {.values = v, .kind = DGX_CHART_LINE, .paint = {.color = ink}};
    dgx_chart_t        c = {.x = 50, .y = 15, .w = 97, .h = 90, .series = &l, .series_count = 1, .count = 13,
                            .paper = paper, .grid = grid, .flags = DGX_CHART_GRID, .grid_x = 3};
    const dgx_font_context_t text = {.scr = s, .font = &LiberationSansRegular12, .color = ink};
    dgx_chart_axis_t         left = {.side = DGX_CHART_AXIS_LEFT, .flags = DGX_CHART_AXIS_LINE, .color = tick, .tick = 4, .gap = 2, .text = &text, .decimals = 1};
    fill(s, outside);
    CHECK(dgx_chart_draw(s, &c) == ESP_OK);
    CHECK(dgx_chart_axis_draw(s, &c, &left) == ESP_OK);
    dgx_chart_scale_t sc;
    dgx_chart_scale(&c, DGX_CHART_LEFT_SCALE, &sc);
    const int size = dgx_chart_axis_size(&c, &left);
    /* the widest label is "-6.0" or "16.0": wider than a digit, narrower than the room left of the field */
    CHECK(size > 1 + 4 + 2 + 10 && size < 50);
    int ticks = 0;
    for (int y = c.y; y < c.y + c.h; ++y) {
        /* a tick on every row of the grid, and on none else; the line along the edge */
        const bool on_grid = pixel(s, c.x + 40, y) == grid || (pixel(s, c.x + 40, y) != paper && pixel(s, c.x + 41, y) == grid);
        CHECK(pixel(s, c.x - 1, y) == tick);
        if (pixel(s, c.x - 3, y) == tick) {
            ++ticks;
            CHECK(pixel(s, c.x + 1, y) == grid || pixel(s, c.x + 1, y) == ink);
            CHECK(pixel(s, c.x - 5, y) == tick && pixel(s, c.x - 6, y) != tick);
        } else {
            CHECK(pixel(s, c.x + 1, y) != grid || !on_grid);
        }
    }
    CHECK(ticks == (int)((sc.max - sc.min) / sc.step + 1));
    /* labels in the band, none past it */
    int in_band = 0, past = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < c.x; ++x) {
            if (pixel(s, x, y) != ink) continue;
            if (x >= c.x - size) ++in_band;
            else ++past;
        }
    CHECK(in_band > 20 && past == 0);

    /* the bottom axis: ticks under the lines of the grid down the field, with the values moved */
    c.shifted                 = 2;
    dgx_chart_axis_t bottom   = {.side = DGX_CHART_AXIS_BOTTOM, .color = tick, .tick = 3, .gap = 1, .text = &text, .label = place_label, .user_data = "t"};
    fill(s, outside);
    CHECK(dgx_chart_draw(s, &c) == ESP_OK);
    CHECK(dgx_chart_axis_draw(s, &c, &bottom) == ESP_OK);
    int marks = 0;
    for (int x = c.x; x < c.x + c.w; ++x) {
        const bool down = pixel(s, x, c.y + 5) == grid || pixel(s, x, c.y + 5) == ink;
        const bool mark = pixel(s, x, c.y + c.h + 1) == tick;
        marks += mark;
        if (mark) CHECK(down && pixel(s, x, c.y + c.h + 2) == tick && pixel(s, x, c.y + c.h + 3) != tick);
    }
    /* places 1, 4, 7, 10 with two moved: (2 + k) % 3 == 0 */
    CHECK(marks == 4);
    CHECK(pixel(s, c.x + 8, c.y + c.h) == tick);
    const int bsize = dgx_chart_axis_size(&c, &bottom);
    int       below = 0, under = 0;
    for (int y = c.y + c.h; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (pixel(s, x, y) == ink) {
                if (y < c.y + c.h + bsize) ++below;
                else ++under;
            }
    CHECK(below > 10 && under == 0);

    /* the band filled: what was there goes */
    left.flags |= DGX_CHART_AXIS_PAPER, left.paper = paper;
    dgx_fill_rectangle(s, 0, 0, c.x, H, ink);
    CHECK(dgx_chart_axis_draw(s, &c, &left) == ESP_OK);
    CHECK(pixel(s, c.x - size, c.y + 10) == paper || pixel(s, c.x - size, c.y + 10) == ink);
    CHECK(pixel(s, c.x - size + 1, c.y - 2) == paper && pixel(s, c.x - size - 1, c.y + 10) == ink);
    CHECK(dgx_chart_axis_draw(s, &c, NULL) == ESP_ERR_INVALID_ARG);
    bottom.side = 3;
    CHECK(dgx_chart_axis_draw(s, &c, &bottom) == ESP_ERR_INVALID_ARG);
}

/* ---- the pie ---- */

static void test_pie(dgx_screen_t *s)
{
    const uint32_t paper = s->color_bits == 8 ? 3 : 0x1111;
    const uint32_t c0 = s->color_bits == 8 ? 50 : 0xf800, c1 = s->color_bits == 8 ? 100 : 0x07e0, c2 = s->color_bits == 8 ? 150 : 0x001f;
    int32_t           v[] = {1, 0, 1, -5, 2};
    const dgx_paint_t p[] = {{.color = c0}, {.color = 1}, {.color = c1}, {.color = 2}, {.color = c2}};
    /* a quarter from the top to the right, a quarter down to the bottom, the left half */
    dgx_chart_pie_t pie = {.x = 80 * 16 + 8, .y = 60 * 16 + 8, .r_outer = 50 * 16, .values = v, .count = 5, .paints = p};
    fill(s, paper);
    CHECK(dgx_chart_pie_draw(s, &pie) == ESP_OK);
    CHECK(pixel(s, 100, 40) == c0 && pixel(s, 100, 80) == c1 && pixel(s, 60, 40) == c2 && pixel(s, 60, 80) == c2);
    CHECK(pixel(s, 80, 5) == paper && pixel(s, 140, 60) == paper);
    /* turned a quarter clockwise: the first quarter is the lower right one */
    pie.turn = 90;
    CHECK(dgx_chart_pie_draw(s, &pie) == ESP_OK);
    CHECK(pixel(s, 100, 80) == c0 && pixel(s, 60, 80) == c1 && pixel(s, 60, 40) == c2 && pixel(s, 100, 40) == c2);
    /* a ring with gaps: the middle and the gaps left as they were */
    fill(s, paper);
    pie = (dgx_chart_pie_t){.x = 80 * 16 + 8, .y = 60 * 16 + 8, .r_inner = 25 * 16, .r_outer = 50 * 16, .values = v, .count = 5, .paints = p, .gap = 6 * 16};
    CHECK(dgx_chart_pie_draw(s, &pie) == ESP_OK);
    CHECK(pixel(s, 80, 60) == paper && pixel(s, 80, 20) == paper && pixel(s, 120, 60) == paper);
    CHECK(pixel(s, 110, 30) == c0 && pixel(s, 110, 90) == c1 && pixel(s, 40, 60) == c2);
    /* soft slices that meet: the paper does not show between them */
    fill(s, paper);
    const dgx_paint_t soft[] = {{.color = c0, .flags = DGX_PAINT_SOFT}, {.color = 1}, {.color = c1, .flags = DGX_PAINT_SOFT}, {.color = 2},
                                {.color = c2, .flags = DGX_PAINT_SOFT}};
    pie                      = (dgx_chart_pie_t){.x = 80 * 16 + 3, .y = 60 * 16 + 11, .r_outer = 50 * 16, .values = v, .count = 5, .paints = soft, .turn = 17};
    CHECK(dgx_chart_pie_draw(s, &pie) == ESP_OK);
    /* two of red, green and blue mixed leave the third out: all three in a pixel are the paper, but at the middle */
    int seam = 0;
    for (int y = 20; s->color_bits == 16 && y < 100; ++y)
        for (int x = 40; x < 120; ++x) {
            const int dx = x - 80, dy = y - 60;
            if (dx * dx + dy * dy > 44 * 44 || dx * dx + dy * dy < 9) continue;
            const uint32_t q = pixel(s, x, y);
            seam += (q & 0xf800) && (q & 0x07e0) && (q & 0x001f);
        }
    CHECK(seam == 0);
    /* nothing above 0: nothing drawn */
    int32_t none[] = {0, -1};
    pie            = (dgx_chart_pie_t){.x = 0, .y = 0, .r_outer = 16, .values = none, .count = 2, .paints = p};
    CHECK(dgx_chart_pie_draw(s, &pie) == ESP_OK);
    pie.paints = NULL;
    CHECK(dgx_chart_pie_draw(s, &pie) == ESP_ERR_INVALID_ARG);
}

int main(void)
{
    test_scale();
    test_places();
    dgx_screen_t *a16 = dgx_vscreen_init(W, H, 16, DgxScreenRGB), *b16 = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    dgx_screen_t *a8 = dgx_vscreen_init(W, H, 8, DgxScreenRGB), *b8 = dgx_vscreen_init(W, H, 8, DgxScreenRGB);
    CHECK(a16 && b16 && a8 && b8);
    test_parts(a16);
    test_parts(a8);
    test_refused(a16);
    test_numbers();
    test_pie(a16);
    test_pie(a8);
    test_axes(a16);
    test_axes(a8);
    test_true(60);
    test_bands(a16, b16, 200);
    test_bands(a8, b8, 200);
    test_push(a16, b16, 300);
    test_push(a8, b8, 300);
    test_again(a16, b16, 600);
    test_again(a8, b8, 600);
    static const uint8_t others[] = {24, 1};
    for (int i = 0; i < 2; ++i) {
        dgx_screen_t *a = dgx_vscreen_init(W, H, others[i], DgxScreenRGB), *b = dgx_vscreen_init(W, H, others[i], DgxScreenRGB);
        CHECK(a && b);
        test_bands(a, b, 100);
        test_push(a, b, 60);
        test_again(a, b, 200);
        dgx_screen_destroy(&a), dgx_screen_destroy(&b);
    }
    dgx_screen_destroy(&a16), dgx_screen_destroy(&b16), dgx_screen_destroy(&a8), dgx_screen_destroy(&b8);
    CHECK_DONE();
}

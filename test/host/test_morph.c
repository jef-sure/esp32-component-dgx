#include <stdint.h>
#include <string.h>

#include "check.h"
#include "dgx_matrix_morph.h"
#include "dgx_morph.h"
#include "dgx_morph_sources.h"
#include "fonts/CasusDotView.h"
#include "fonts/TerminusTTFMedium12.h"
#include "fonts/WeatherIconsRegular13.h"

typedef struct {
    int count;
    int last_x, last_y;
    uint8_t last_intensity;
} dots_t;

static void collect(void *user_data, const dgx_point_2d_t *p, uint8_t intensity)
{
    dots_t *d = user_data;
    ++d->count;
    d->last_x = p->x;
    d->last_y = p->y;
    d->last_intensity = intensity;
}

static dgx_bit_matrix_t *row(const char *cells)
{
    dgx_bit_matrix_t *m = dgx_matrix_create((uint16_t)strlen(cells), 1);
    for (int i = 0; cells[i]; ++i) dgx_matrix_set_point(m, i, 0, cells[i] == '#');
    return m;
}

static void test_classification(void)
{
    dgx_bit_matrix_t *from = row("##..");
    dgx_bit_matrix_t *to = row("#.#.");

    dgx_morph_t *m = dgx_morph_plan(from, to, NULL, NULL, NULL);
    CHECK(m && m->width == 4 && m->height == 1);
    CHECK(m->number_of_static_points == 1);
    CHECK(m->number_of_segments == 1);
    CHECK(m->number_of_fading_points == 1);
    /* without sources a new cell appears from the center */
    CHECK(m->segments[0].start.x == 2 && m->segments[0].end.x == 2);
    CHECK(m->segments[0].start_intensity == 0 && m->segments[0].end_intensity == 255);
    dgx_morph_destroy(&m);
    CHECK(m == NULL);

    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);
    CHECK(m && m->number_of_segments >= 1 && m->number_of_fading_points == 0);
    for (size_t i = 0; m && i < m->number_of_segments; ++i) {
        CHECK(dgx_matrix_get_point(from, m->segments[i].start.x, m->segments[i].start.y));
    }
    dgx_morph_destroy(&m);

    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);
}

static void test_to_empty(void)
{
    dgx_bit_matrix_t *from = row("#.##.");
    dgx_morph_t *m = dgx_morph_plan(from, NULL, dgx_morph_from_cells, NULL, NULL);
    CHECK(m && m->number_of_segments == 3 && m->number_of_static_points == 0);
    for (size_t i = 0; m && i < m->number_of_segments; ++i) {
        CHECK(m->segments[i].end.x == 2 && m->segments[i].end.y == 0);
        CHECK(m->segments[i].start_intensity == 255 && m->segments[i].end_intensity == 0);
    }
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);

    m = dgx_morph_plan(NULL, NULL, NULL, NULL, NULL);
    CHECK(m && m->width == 0 && m->number_of_segments == 0);
    dgx_morph_destroy(&m);
}

static int from_origin(void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass,
                       dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES])
{
    (void)ctx, (void)x, (void)y, (void)pass, (void)user_data;
    out[0] = (dgx_point_2d_t){ .x = 0, .y = 0 };
    return 1;
}

static void test_draw(void)
{
    dgx_bit_matrix_t *from = row("#...");
    dgx_bit_matrix_t *to = row("...#");
    dgx_morph_t *m = dgx_morph_plan(from, to, from_origin, NULL, NULL);
    CHECK(m && m->number_of_segments == 1 && m->number_of_fading_points == 0);

    dots_t d = { 0 };
    dgx_morph_draw(m, 1.0f, 10, 20, 4, false, collect, &d);
    CHECK(d.count == 1 && d.last_x == 10 + 2 + 3 * 4 && d.last_y == 20 + 2);

    memset(&d, 0, sizeof(d));
    dgx_morph_draw(m, 0.5f, 0, 0, 4, true, collect, &d);
    CHECK(d.count == 2);

    /* dots that do not fit int16_t are skipped */
    memset(&d, 0, sizeof(d));
    dgx_morph_draw(m, 1.0f, INT16_MAX, 0, 4, false, collect, &d);
    CHECK(d.count == 0);
    memset(&d, 0, sizeof(d));
    dgx_morph_draw(m, 0.0f, 0, 0, 20000, false, collect, &d);
    CHECK(d.count == 1);
    memset(&d, 0, sizeof(d));
    dgx_morph_draw(m, 1.0f, 0, 0, 20000, false, collect, &d);
    CHECK(d.count == 0);

    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);
}

static void test_int16_guard(void)
{
    dgx_bit_matrix_t *wide = dgx_matrix_create(INT16_MAX + 1, 1);
    CHECK(wide != NULL);
    CHECK(dgx_morph_plan(wide, NULL, NULL, NULL, NULL) == NULL);
    dgx_matrix_destroy(&wide);
}

static dgx_bit_matrix_t *grid(int w, int h, const int (*cells)[2], int n)
{
    dgx_bit_matrix_t *m = dgx_matrix_create((uint16_t)w, (uint16_t)h);
    for (int i = 0; i < n; ++i) dgx_matrix_set_point(m, cells[i][0], cells[i][1], true);
    return m;
}

static void test_life_blinker(void)
{
    const int v[][2] = { { 2, 1 }, { 2, 2 }, { 2, 3 } };
    const int h[][2] = { { 1, 2 }, { 2, 2 }, { 3, 2 } };
    dgx_bit_matrix_t *from = grid(5, 5, v, 3);
    dgx_bit_matrix_t *to = grid(5, 5, h, 3);
    dgx_morph_t *m = dgx_morph_plan(from, to, dgx_morph_from_life, NULL, NULL);
    CHECK(m && m->number_of_segments == 6);
    CHECK(m->number_of_static_points == 1 && m->number_of_fading_points == 0);
    for (size_t i = 0; m && i < m->number_of_segments; ++i) {
        CHECK(m->segments[i].start_intensity == 85 && m->segments[i].end_intensity == 85);
    }
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);
}

static void expect_single_flight(const int (*f)[2], int nf, const int (*t)[2], int nt,
                                 int sx, int sy, int ex, int ey, size_t fading)
{
    dgx_bit_matrix_t *from = grid(10, 10, f, nf);
    dgx_bit_matrix_t *to = grid(10, 10, t, nt);
    dgx_morph_t *m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);
    CHECK(m && m->number_of_segments == 1 && m->number_of_fading_points == fading);
    if (m && m->number_of_segments == 1) {
        const dgx_morph_segment_t *s = &m->segments[0];
        CHECK(s->start.x == sx && s->start.y == sy && s->end.x == ex && s->end.y == ey);
        CHECK(s->start_intensity == 255 && s->end_intensity == 255);
    }
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);
}

static void test_cells(void)
{
    /* far source found on a ring */
    expect_single_flight((const int[][2]){ { 7, 5 } }, 1, (const int[][2]){ { 5, 2 } }, 1, 7, 5, 5, 2, 0);
    /* static dot may be a source */
    expect_single_flight((const int[][2]){ { 2, 2 } }, 1, (const int[][2]){ { 2, 2 }, { 3, 2 } }, 2, 2, 2, 3, 2, 0);
    /* axis neighbor before diagonal; the unused diagonal fades */
    expect_single_flight((const int[][2]){ { 1, 1 }, { 2, 1 } }, 2, (const int[][2]){ { 2, 2 } }, 1, 2, 1, 2, 2, 1);
}

/* count the cells of a morph that fly in from a given cell */
static int flights_from(const dgx_morph_t *m, int x, int y, int *to_x)
{
    int n = 0;
    for (size_t i = 0; i < m->number_of_segments; ++i) {
        if (m->segments[i].start.x == x && m->segments[i].start.y == y && m->segments[i].start_intensity) {
            ++n;
            if (to_x) *to_x = m->segments[i].end.x;
        }
    }
    return n;
}

/*
 * All the new cells look at one radius before any of them looks at the next:
 * a cell earlier in the scan does not take a source four cells away from a
 * cell that has it three cells away.
 */
static void test_cells_by_radius(void)
{
    dgx_bit_matrix_t *from = dgx_matrix_create(12, 1), *to = dgx_matrix_create(12, 1);
    dgx_matrix_set_point(from, 5, 0, true);
    dgx_matrix_set_point(to, 1, 0, true); /* four cells from the source, first in the scan */
    dgx_matrix_set_point(to, 8, 0, true); /* three cells from it */
    dgx_morph_t *m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);
    int          to_x = -1;
    CHECK(m && m->number_of_segments == 2 && m->number_of_fading_points == 0);
    CHECK(flights_from(m, 5, 0, &to_x) == 1 && to_x == 8);
    /* the other one has nothing left and appears from the center */
    for (size_t i = 0; i < m->number_of_segments; ++i) {
        if (m->segments[i].end.x == 1) CHECK(m->segments[i].start_intensity == 0 && m->segments[i].start.x == 6);
    }
    dgx_morph_destroy(&m);

    /* two sources, two cells: each gets the nearer one whatever the scan order is */
    dgx_matrix_set_point(from, 0, 0, true);
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);
    CHECK(m && m->number_of_segments == 2);
    CHECK(flights_from(m, 0, 0, &to_x) == 1 && to_x == 1);
    CHECK(flights_from(m, 5, 0, &to_x) == 1 && to_x == 8);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);

    /* a source farther than eight rings is still found: a grid 40 cells across */
    from = dgx_matrix_create(40, 3), to = dgx_matrix_create(40, 3);
    dgx_matrix_set_point(from, 0, 1, true);
    dgx_matrix_set_point(to, 39, 1, true);
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);
    CHECK(m && m->number_of_segments == 1 && flights_from(m, 0, 1, &to_x) == 1 && to_x == 39);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);
}

/* the vectors of the search: ring by ring, the axes first, then from each axis toward the corners */
static void test_scan_vector(void)
{
    static const int ring1[8][2] = {{0, -1}, {0, 1}, {1, 0}, {-1, 0}, {1, -1}, {-1, -1}, {1, 1}, {-1, 1}};
    static const int ring2[16][2] = {{0, -2}, {0, 2}, {2, 0}, {-2, 0}, {1, -2}, {-1, -2}, {1, 2}, {-1, 2},
                                     {2, -1}, {2, 1}, {-2, -1}, {-2, 1}, {2, -2}, {-2, -2}, {2, 2}, {-2, 2}};
    int              dx, dy;
    for (int i = 0; i < 8; ++i) CHECK(dgx_morph_scan_vector(i, &dx, &dy) && dx == ring1[i][0] && dy == ring1[i][1]);
    for (int i = 0; i < 16; ++i) CHECK(dgx_morph_scan_vector(8 + i, &dx, &dy) && dx == ring2[i][0] && dy == ring2[i][1]);
    CHECK(!dgx_morph_scan_vector(-1, &dx, &dy) && dgx_morph_scan_vector(3, NULL, NULL));
    /* every ring has each of its cells once, and the nearer ones come first */
    int pass = 0;
    for (int r = 1; r <= 9; ++r) {
        static uint8_t seen[19][19];
        memset(seen, 0, sizeof(seen));
        int side = 0;
        for (int i = 0; i < 8 * r; ++i, ++pass) {
            CHECK(dgx_morph_scan_vector(pass, &dx, &dy));
            int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            CHECK((ax > ay ? ax : ay) == r);
            CHECK(!seen[dy + 9][dx + 9]);
            seen[dy + 9][dx + 9] = 1;
            int off = ax < ay ? ax : ay;
            CHECK(off >= side);
            side = off;
        }
    }
}

static int same_as_cells(void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass, dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES])
{
    return dgx_morph_from_cells(user_data, ctx, x, y, pass, out);
}

static int segment_cmp(const void *a, const void *b)
{
    return memcmp(a, b, sizeof(dgx_morph_segment_t));
}

/* the planner's own quick search by vectors gives what asking the callback cell by cell, pass by pass, gives */
static void check_same_plans(dgx_morph_t *quick, dgx_morph_t *asked)
{
    CHECK(quick && asked && quick->number_of_segments == asked->number_of_segments);
    CHECK(quick->number_of_fading_points == asked->number_of_fading_points);
    if (quick && asked && quick->number_of_segments == asked->number_of_segments) {
        /* zeroed first: a segment has padding */
        dgx_morph_segment_t *q = calloc(quick->number_of_segments + 1, sizeof(*q)), *c = calloc(quick->number_of_segments + 1, sizeof(*c));
        for (size_t i = 0; i < quick->number_of_segments; ++i) {
            q[i].start = quick->segments[i].start, q[i].end = quick->segments[i].end;
            q[i].start_intensity = quick->segments[i].start_intensity, q[i].end_intensity = quick->segments[i].end_intensity;
            c[i].start = asked->segments[i].start, c[i].end = asked->segments[i].end;
            c[i].start_intensity = asked->segments[i].start_intensity, c[i].end_intensity = asked->segments[i].end_intensity;
        }
        qsort(q, quick->number_of_segments, sizeof(*q), segment_cmp);
        qsort(c, quick->number_of_segments, sizeof(*c), segment_cmp);
        CHECK(memcmp(q, c, quick->number_of_segments * sizeof(*q)) == 0);
        free(q);
        free(c);
    }
    dgx_morph_destroy(&quick);
    dgx_morph_destroy(&asked);
}

static int same_as_within(void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass, dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES])
{
    return dgx_morph_from_cells_within(user_data, ctx, x, y, pass, out);
}

static void check_same_plan(const dgx_bit_matrix_t *a, const dgx_bit_matrix_t *b)
{
    check_same_plans(dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL), dgx_morph_plan(a, b, same_as_cells, NULL, NULL));
    /* and kept within a radius: no dot flies further, the planner and the callback agree again */
    static const int radii[] = {1, 2, 3, 5, 9, 40};
    for (unsigned k = 0; k < sizeof(radii) / sizeof(radii[0]); ++k) {
        int          radius = radii[k];
        dgx_morph_t *m = dgx_morph_plan(a, b, dgx_morph_from_cells_within, &radius, NULL);
        CHECK(m != NULL);
        for (size_t i = 0; m && i < m->number_of_segments; ++i) {
            const dgx_morph_segment_t *g = &m->segments[i];
            if (!g->start_intensity || !g->end_intensity) continue; /* from the center, or into it */
            CHECK(abs(g->end.x - g->start.x) <= radius && abs(g->end.y - g->start.y) <= radius);
        }
        check_same_plans(m, dgx_morph_plan(a, b, same_as_within, &radius, NULL));
    }
    /* a radius of the whole grid, none, or one that is not a radius: the search without a limit */
    int all = 1000, none = 0, minus = -5;
    check_same_plans(dgx_morph_plan(a, b, dgx_morph_from_cells_within, &all, NULL), dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL));
    check_same_plans(dgx_morph_plan(a, b, dgx_morph_from_cells_within, &none, NULL), dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL));
    check_same_plans(dgx_morph_plan(a, b, dgx_morph_from_cells_within, &minus, NULL), dgx_morph_plan(a, b, same_as_cells, NULL, NULL));
    check_same_plans(dgx_morph_plan(a, b, dgx_morph_from_cells_within, NULL, NULL), dgx_morph_plan(a, b, same_as_within, NULL, NULL));
}

static void test_cells_by_vector(void)
{
    /* a line moved aside by a vector is found by that vector as a whole: every cell flies the same way */
    static const struct {
        int step_x, step_y; /* how the line goes */
        int move_x, move_y; /* how it is moved */
    } lines[] = {{1, 0, 0, 2}, {1, 0, 0, -3}, {0, 1, 3, 0}, {0, 1, -2, 0}, {1, 1, 4, -4}, {1, -1, 2, 2}};
    for (unsigned k = 0; k < sizeof(lines) / sizeof(lines[0]); ++k) {
        dgx_bit_matrix_t *from = dgx_matrix_create(28, 28), *to = dgx_matrix_create(28, 28);
        for (int i = 0; i < 9; ++i) {
            int x = 10 + i * lines[k].step_x, y = 14 + i * lines[k].step_y;
            dgx_matrix_set_point(from, x, y, true);
            dgx_matrix_set_point(to, x + lines[k].move_x, y + lines[k].move_y, true);
        }
        dgx_morph_t *m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);
        CHECK(m && m->number_of_segments == 9 && m->number_of_static_points == 0 && m->number_of_fading_points == 0);
        for (size_t i = 0; m && i < m->number_of_segments; ++i) {
            const dgx_morph_segment_t *g = &m->segments[i];
            CHECK(g->start_intensity == 255);
            CHECK(g->end.x - g->start.x == lines[k].move_x && g->end.y - g->start.y == lines[k].move_y);
        }
        check_same_plan(from, to);
        dgx_morph_destroy(&m);
        dgx_matrix_destroy(&from);
        dgx_matrix_destroy(&to);
    }

    /* random grids, wider than a word of bits too: the quick search and the callback agree */
    unsigned seed = 7;
    for (int round = 0; round < 60; ++round) {
        int               w = round % 3 == 0 ? 37 : 9 + round % 7, h = 5 + round % 6;
        dgx_bit_matrix_t *a = dgx_matrix_create((uint16_t)w, (uint16_t)h), *b = dgx_matrix_create((uint16_t)w, (uint16_t)h);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                seed = seed * 1103515245u + 12345u;
                if ((seed >> 16) % 5 == 0) dgx_matrix_set_point(a, x, y, true);
                if ((seed >> 20) % (2 + round % 5) == 0) dgx_matrix_set_point(b, x, y, true);
            }
        }
        check_same_plan(a, b);
        check_same_plan(b, a);
        dgx_matrix_destroy(&a);
        dgx_matrix_destroy(&b);
    }
    /* and on glyphs */
    const dgx_font_t *font = &TerminusTTFMedium12;
    static const uint32_t pairs[][2] = {{'1', '8'}, {'A', 'W'}, {'.', 'M'}, {'i', ' '}, {' ', '%'}, {0x416, 0x449}};
    for (unsigned k = 0; k < sizeof(pairs) / sizeof(pairs[0]); ++k) {
        dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, pairs[k][0]), *b = dgx_morph_glyph_matrix(font, pairs[k][1]);
        check_same_plan(a, b);
        dgx_matrix_destroy(&a);
        dgx_matrix_destroy(&b);
    }
}

static int ring_probe_radius, ring_probe_found;
static dgx_point_2d_t ring_probe_cell;

static int ring_probe(void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass, dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES])
{
    (void)pass, (void)user_data;
    dgx_point_2d_t cell[DGX_MORPH_MAX_SOURCES];
    ring_probe_found = dgx_morph_ring_at(ctx, x, y, ring_probe_radius, cell);
    ring_probe_cell = cell[0];
    (void)out;
    return 0;
}

/* the ring of exactly one radius: nothing nearer or farther is taken, the cells nearest to the axes come first */
/* the rings of cells that are not on the grid: asked about from a callback of one's own */
static int off_grid_found;

static int off_grid_probe(void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass, dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES])
{
    (void)x, (void)y, (void)pass, (void)user_data;
    static const int far[] = {-2000000000, -70000, -40, -3, 0, 5, 10, 11, 14, 60, 70000, 2000000000};
    static const int radii[] = {1, 2, 3, 9, 12, 50, 100000, 2000000000};
    dgx_point_2d_t   cell[DGX_MORPH_MAX_SOURCES];
    for (unsigned i = 0; i < sizeof(far) / sizeof(far[0]); ++i) {
        for (unsigned j = 0; j < sizeof(far) / sizeof(far[0]); ++j) {
            for (unsigned k = 0; k < sizeof(radii) / sizeof(radii[0]); ++k) {
                if (dgx_morph_ring_at(ctx, far[i], far[j], radii[k], cell)) {
                    CHECK(cell[0].x == 6 && cell[0].y == 5);
                    ++off_grid_found;
                }
            }
            /* the source is found from anywhere but its own cell */
            if (far[i] > -100 && far[i] < 100 && far[j] > -100 && far[j] < 100) {
                CHECK(dgx_morph_ring_find(ctx, far[i], far[j], 1, cell) == !(far[i] == 6 && far[j] == 5));
            }
        }
    }
    /* the only source is at (6, 5): three cells left of the grid on its row it is on the ring of radius 9 */
    CHECK(dgx_morph_ring_at(ctx, -3, 5, 9, out) == 1 && out[0].x == 6 && out[0].y == 5);
    CHECK(dgx_morph_ring_at(ctx, -3, 5, 8, out) == 0);
    CHECK(dgx_morph_ring_at(ctx, 6, 14, 9, out) == 1 && dgx_morph_ring_at(ctx, 6, -40, 45, out) == 1);
    CHECK(dgx_morph_ring_find(ctx, 14, 14, 1, out) == 1 && out[0].x == 6 && out[0].y == 5);
    return 0;
}

static void test_ring_off_grid(void)
{
    dgx_bit_matrix_t *from = dgx_matrix_create(11, 11), *to = dgx_matrix_create(11, 11);
    dgx_matrix_set_point(to, 5, 5, true);
    dgx_matrix_set_point(from, 6, 5, true);
    dgx_morph_t *m = dgx_morph_plan(from, to, off_grid_probe, NULL, NULL);
    CHECK(m != NULL && off_grid_found > 0);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);
}

static void test_ring_at(void)
{
    dgx_bit_matrix_t *from = dgx_matrix_create(11, 11), *to = dgx_matrix_create(11, 11);
    dgx_matrix_set_point(to, 5, 5, true);
    dgx_matrix_set_point(from, 6, 5, true); /* radius 1 */
    dgx_matrix_set_point(from, 8, 8, true); /* radius 3, a corner */
    dgx_matrix_set_point(from, 4, 2, true); /* radius 3, next to the axis */
    dgx_matrix_set_point(from, 5, 10, true); /* radius 5 */
    static const int expect[6][3] = {{0, 0, 0}, {1, 6, 5}, {0, 0, 0}, {1, 4, 2}, {0, 0, 0}, {1, 5, 10}};
    for (ring_probe_radius = 0; ring_probe_radius <= 5; ++ring_probe_radius) {
        dgx_morph_t *m = dgx_morph_plan(from, to, ring_probe, NULL, NULL);
        CHECK(ring_probe_found == expect[ring_probe_radius][0]);
        if (ring_probe_found) CHECK(ring_probe_cell.x == expect[ring_probe_radius][1] && ring_probe_cell.y == expect[ring_probe_radius][2]);
        dgx_morph_destroy(&m);
    }
    ring_probe_radius = 40;
    dgx_morph_t *m = dgx_morph_plan(from, to, ring_probe, NULL, NULL);
    CHECK(ring_probe_found == 0);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);
}

static int always_defer(void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass,
                        dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES])
{
    (void)ctx, (void)x, (void)y, (void)pass, (void)out, (void)user_data;
    return DGX_MORPH_DEFER;
}

static void test_edge_cases(void)
{
    dgx_bit_matrix_t *a = row("#..");
    dgx_bit_matrix_t *b = row("..#");
    dgx_morph_t *m = dgx_morph_plan(a, b, always_defer, NULL, NULL);
    CHECK(m && m->number_of_segments == 1 && m->segments[0].start_intensity == 0);
    dgx_morph_destroy(&m);

    /* empty from: everything appears from the center */
    m = dgx_morph_plan(NULL, b, dgx_morph_from_cells, NULL, NULL);
    CHECK(m && m->number_of_segments == 1 && m->segments[0].start.x == 1);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&a);
    dgx_matrix_destroy(&b);

    /* different sizes: the morph grid is their union */
    a = dgx_matrix_create(3, 3);
    b = dgx_matrix_create(5, 2);
    m = dgx_morph_plan(a, b, NULL, NULL, NULL);
    CHECK(m && m->width == 5 && m->height == 3);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&a);
    dgx_matrix_destroy(&b);

    /* dense checkerboard: more flights than new cells */
    a = dgx_matrix_create(16, 16);
    b = dgx_matrix_create(16, 16);
    size_t n_new = 0;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            dgx_matrix_set_point((x + y) % 2 ? a : b, x, y, true);
            n_new += (x + y) % 2 == 0;
        }
    }
    m = dgx_morph_plan(a, b, dgx_morph_from_life, NULL, NULL);
    CHECK(m && m->number_of_segments > n_new);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&a);
    dgx_matrix_destroy(&b);
}

static void sum_at(void *user_data, const dgx_point_2d_t *p, uint8_t intensity)
{
    int *sum = user_data;
    if (p->x == 2 + 3 * 4 && p->y == 2) *sum += intensity;
}

static void test_trail_end(void)
{
    dgx_bit_matrix_t *from = row("#...");
    dgx_bit_matrix_t *to = row("...#");
    dgx_morph_t *m = dgx_morph_plan(from, to, from_origin, NULL, NULL);
    int sum = 0;
    dgx_morph_draw(m, 1.0f, 0, 0, 4, true, sum_at, &sum);
    CHECK(sum == 254);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from);
    dgx_matrix_destroy(&to);
}

static void test_glyphs(void)
{
    const dgx_font_t *font = &CasusDotView;
    dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, '0');
    dgx_bit_matrix_t *b = dgx_morph_glyph_matrix(font, '1');
    CHECK(a && b && a->width == b->width && a->height == b->height);
    CHECK(a->height == font->y_bottom_max - font->y_offset_lowest);

    for (const dgx_glyph_array_t *r = font->glyph_ranges; r && r->number; ++r) {
        for (uint32_t i = 0; i < r->number; ++i) {
            dgx_bit_matrix_t *g = dgx_morph_glyph_matrix(font, r->first + i);
            CHECK(g && g->number_of_set_cells == font->glyphs[r->glyph + i].count);
            dgx_matrix_destroy(&g);
        }
    }

    dgx_bit_matrix_t *space = dgx_morph_glyph_matrix(font, ' ');
    dgx_morph_t *m = dgx_morph_plan(a, space, dgx_morph_from_cells, NULL, NULL);
    CHECK(m && m->number_of_segments == a->number_of_set_cells);
    for (size_t i = 0; m && i < m->number_of_segments; ++i) {
        CHECK(m->segments[i].end.x == a->width / 2 && m->segments[i].end.y == a->height / 2);
    }
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&space);
    dgx_matrix_destroy(&a);
    dgx_matrix_destroy(&b);
}

static void test_timing(void)
{
    CHECK(dgx_ease_progress(100, 50, 100) == 0.0f);
    CHECK(dgx_ease_progress(100, 150, 100) == 0.5f);
    CHECK(dgx_ease_progress(100, 500, 100) == 1.0f);
    CHECK(dgx_ease_progress(100, 0, 0) == 1.0f);
    CHECK(dgx_ease(DGX_EASE_SMOOTHSTEP, 0.5f) == 0.5f);
    CHECK(dgx_ease(DGX_EASE_IN_OUT, 1.0f) == 1.0f);
}

static void test_text(void)
{
    const dgx_font_t *font = &TerminusTTFMedium12;
    CHECK(dgx_utf8_length("привет") == 6);
    CHECK(dgx_utf8_length("") == 0 && dgx_utf8_length(NULL) == 0);

    dgx_morph_text_t *t = dgx_morph_text_plan(font, "кот", "кит", 0, dgx_morph_from_cells, NULL, NULL);
    CHECK(t && t->length == 3 && t->changed == 2);
    CHECK(t->width == font->x_right_max - font->x_offset_lowest);
    CHECK(t->height == font->y_bottom_max - font->y_offset_lowest);
    CHECK(dgx_morph_text_duration_us(t, 500, 250) == 250 + 500);
    for (size_t i = 0; t && i < t->length; ++i) CHECK(t->letters[i] != NULL);
    CHECK(t->letters[0]->number_of_segments == 0 && t->letters[0]->number_of_fading_points == 0);
    dgx_morph_text_destroy(&t);
    CHECK(t == NULL);

    t = dgx_morph_text_plan(font, NULL, "ab", 5, NULL, NULL, NULL);
    CHECK(t && t->length == 5 && t->changed == 2);
    dgx_morph_text_destroy(&t);

    t = dgx_morph_text_plan(font, "same", "same", 0, NULL, NULL, NULL);
    CHECK(t && t->changed == 0 && dgx_morph_text_duration_us(t, 500, 250) == 0);
    dgx_morph_text_destroy(&t);

    t = dgx_morph_text_plan(font, "abcdef", "", 2, NULL, NULL, NULL);
    CHECK(t && t->length == 2 && t->changed == 2);
    dgx_morph_text_destroy(&t);

    CHECK(dgx_morph_text_plan(NULL, "a", "b", 0, NULL, NULL, NULL) == NULL);
}

/* a matrix from rows of text, '#' a set cell */
static dgx_bit_matrix_t *picture(const char *const *rows, int height)
{
    dgx_bit_matrix_t *m = dgx_matrix_create((uint16_t)strlen(rows[0]), (uint16_t)height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; rows[y][x]; ++x) dgx_matrix_set_point(m, x, y, rows[y][x] == '#');
    }
    return m;
}

static const dgx_morph_options_t merge_all = { DGX_MORPH_ORPHANS_MERGE, 0 };
static const dgx_morph_options_t fade_all = { DGX_MORPH_ORPHANS_FADE, 0 };

/* how many merging flights of a morph end in a cell */
static int merging_into(const dgx_morph_t *m, int x, int y)
{
    int n = 0;
    for (size_t i = 0; i < m->number_of_merging; ++i) {
        const dgx_morph_segment_t *g = &m->merging[i];
        if (g->end.x == x && g->end.y == y && g->start_intensity == 255 && g->end_intensity == 0) ++n;
    }
    return n;
}

/* the plans of two morphs are the same but for the orphans */
static void check_same_but_orphans(const dgx_morph_t *a, const dgx_morph_t *b)
{
    CHECK(a && b && a->number_of_segments == b->number_of_segments && a->number_of_static_points == b->number_of_static_points);
    if (!a || !b || a->number_of_segments != b->number_of_segments || a->number_of_static_points != b->number_of_static_points) return;
    for (size_t i = 0; i < a->number_of_segments; ++i) {
        CHECK(memcmp(&a->segments[i].start, &b->segments[i].start, sizeof(dgx_point_2d_t)) == 0);
        CHECK(memcmp(&a->segments[i].end, &b->segments[i].end, sizeof(dgx_point_2d_t)) == 0);
        CHECK(a->segments[i].start_intensity == b->segments[i].start_intensity && a->segments[i].end_intensity == b->segments[i].end_intensity);
    }
    CHECK(memcmp(a->static_points, b->static_points, a->number_of_static_points * sizeof(dgx_point_2d_t)) == 0);
}

/* the bottom bar of an E sweeps whole into the foot of the stem of an F */
static void test_merge_e_to_f(void)
{
    static const char *const e[] = { "####", "#...", "###.", "#...", "####" };
    static const char *const f[] = { "####", "#...", "###.", "#...", "#..." };
    dgx_bit_matrix_t *from = picture(e, 5), *to = picture(f, 5);
    dgx_morph_t *fade = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, NULL);
    dgx_morph_t *merge = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(fade && fade->number_of_fading_points == 3 && fade->number_of_merging == 0 && fade->merging == NULL);
    CHECK(merge && merge->number_of_merging == 3 && merge->number_of_fading_points == 0);
    CHECK(merge && merging_into(merge, 0, 4) == 3);
    for (size_t i = 0; merge && i < merge->number_of_merging; ++i) CHECK(merge->merging[i].start.y == 4 && merge->merging[i].start.x == (int)i + 1);
    check_same_but_orphans(fade, merge);
    dgx_morph_destroy(&fade);
    dgx_morph_destroy(&merge);

    /* a bar two rows thick: each row flows into its own cell of the stem */
    static const char *const e2[] = { "####", "#...", "###.", "#...", "####", "####" };
    static const char *const f2[] = { "####", "#...", "###.", "#...", "#...", "#..." };
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&to);
    from = picture(e2, 6), to = picture(f2, 6);
    merge = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(merge && merge->number_of_merging == 6 && merge->number_of_fading_points == 0);
    CHECK(merge && merging_into(merge, 0, 4) == 3 && merging_into(merge, 0, 5) == 3);
    for (size_t i = 0; merge && i < merge->number_of_merging; ++i) CHECK(merge->merging[i].start.y == merge->merging[i].end.y);
    dgx_morph_destroy(&merge);
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&to);
}

/* a piece cut off from everything finds the nearest cell of `to` by the rings, within the radius only */
static void test_merge_apart(void)
{
    dgx_bit_matrix_t *from = row("#..#"), *to = row("#...");
    dgx_morph_t *m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(m && m->number_of_merging == 1 && m->number_of_fading_points == 0 && m->number_of_static_points == 1);
    CHECK(m && merging_into(m, 0, 0) == 1 && m->merging[0].start.x == 3);
    dgx_morph_destroy(&m);
    dgx_morph_options_t near = { DGX_MORPH_ORPHANS_MERGE, 2 };
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &near);
    CHECK(m && m->number_of_merging == 0 && m->number_of_fading_points == 1 && m->fading_points[0].x == 3);
    dgx_morph_destroy(&m);
    near.merge_radius = 3;
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &near);
    CHECK(m && m->number_of_merging == 1 && m->number_of_fading_points == 0);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&to);

    /* the radius bounds the way along the figure as well: a bar of four, the stem at its left */
    static const char *const bar[] = { "#....", "#####" };
    static const char *const stem[] = { "#....", "#...." };
    from = picture(bar, 2), to = picture(stem, 2);
    near.merge_radius = 2;
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &near);
    CHECK(m && m->number_of_merging == 2 && m->number_of_fading_points == 2);
    CHECK(m && merging_into(m, 0, 1) == 2);
    for (size_t i = 0; m && i < m->number_of_fading_points; ++i) CHECK(m->fading_points[i].x >= 3);
    dgx_morph_destroy(&m);
    near.merge_radius = 1;
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &near);
    CHECK(m && m->number_of_merging == 1 && m->number_of_fading_points == 3);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&to);
}

/* with a cell of `to` above and one to the left, the one above is taken: the order of the neighbours */
static void test_merge_neighbour_order(void)
{
    static const char *const a[] = { ".#.", "##.", "..." };
    static const char *const b[] = { ".#.", "#..", "..." };
    dgx_bit_matrix_t *from = picture(a, 3), *to = picture(b, 3);
    dgx_morph_t *m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(m && m->number_of_merging == 1 && merging_into(m, 1, 0) == 1);
    dgx_morph_destroy(&m);
    /* a wave reaching a cell from above and from the left: the one above wins too */
    static const char *const c[] = { ".##", "###", "..." };
    static const char *const d[] = { "..#", "#..", "..." };
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&to);
    from = picture(c, 3), to = picture(d, 3);
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &merge_all);
    /* (1, 0) takes (2, 0) to its right, (1, 1) takes (0, 1) to its left, (2, 1) takes (2, 0) above; nobody waits for a wave */
    CHECK(m && m->number_of_merging == 3 && merging_into(m, 2, 0) == 2 && merging_into(m, 0, 1) == 1);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&to);
    /* now a wave: a bar between two stems, the middle cell reached from the left and from the right at once */
    static const char *const e[] = { "#....", "#....", "#####", "....." };
    static const char *const f[] = { "#....", "#....", "....#", "....." };
    from = picture(e, 4), to = picture(f, 4);
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &merge_all);
    /* (0, 2) and (1, 2) are next to the stem at (0, 1), (3, 2) next to (4, 2); (2, 2) is a wave from (1, 2) or from (3, 2): left before right */
    CHECK(m && m->number_of_merging == 4 && merging_into(m, 0, 1) == 3 && merging_into(m, 4, 2) == 1);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&to);
}

static void check_plans_equal(const dgx_morph_t *a, const dgx_morph_t *b)
{
    check_same_but_orphans(a, b);
    CHECK(a && b && a->number_of_fading_points == b->number_of_fading_points && a->number_of_merging == b->number_of_merging);
    if (a && b && a->number_of_fading_points == b->number_of_fading_points) {
        CHECK(memcmp(a->fading_points, b->fading_points, a->number_of_fading_points * sizeof(dgx_point_2d_t)) == 0);
    }
}

/* by default, and with the fade option, the plan is what it was */
static void test_merge_default_unchanged(void)
{
    static const struct { const dgx_font_t *font; uint32_t a, b; } pairs[] = {
        { &WeatherIconsRegular13, 0xf002, 0xf008 }, { &WeatherIconsRegular13, 0xf00d, 0xf02e }, { &WeatherIconsRegular13, 0xf0c8, 0xf021 },
        { &CasusDotView, '0', '1' }, { &CasusDotView, '8', '3' }, { &CasusDotView, 'E', 'F' },
    };
    for (unsigned k = 0; k < sizeof(pairs) / sizeof(pairs[0]); ++k) {
        const dgx_font_t *font = pairs[k].font;
        dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, pairs[k].a), *b = dgx_morph_glyph_matrix(font, pairs[k].b);
        CHECK(a && b);
        dgx_morph_t *plain = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL);
        dgx_morph_t *null_options = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL);
        dgx_morph_t *fade = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, &fade_all);
        check_plans_equal(plain, null_options);
        check_plans_equal(plain, fade);
        CHECK(plain && plain->number_of_merging == 0 && fade && fade->number_of_merging == 0 && fade->merging == NULL);
        dgx_morph_destroy(&plain), dgx_morph_destroy(&null_options), dgx_morph_destroy(&fade);
        dgx_matrix_destroy(&a), dgx_matrix_destroy(&b);
    }
}

/* on every pair of symbols: merging takes exactly the orphans, the rest of the plan stays, every flight ends in `to` */
static void check_merge_invariant(const dgx_font_t *font, const uint32_t *codes, int n)
{
    dgx_morph_options_t within = { DGX_MORPH_ORPHANS_MERGE, 4 };
    long orphans = 0, merged = 0, merged_within = 0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            if (i == j) continue;
            dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, codes[i]), *b = dgx_morph_glyph_matrix(font, codes[j]);
            dgx_morph_t *fade = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL);
            dgx_morph_t *merge = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, &merge_all);
            dgx_morph_t *near = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, &within);
            CHECK(a && b && fade && merge && near);
            if (a && b && fade && merge && near) {
                check_same_but_orphans(fade, merge);
                check_same_but_orphans(fade, near);
                CHECK(merge->number_of_merging + merge->number_of_fading_points == fade->number_of_fading_points);
                CHECK(near->number_of_merging + near->number_of_fading_points == fade->number_of_fading_points);
                /* with no limit nothing is left to fade while `to` has a cell */
                CHECK(b->number_of_set_cells == 0 || merge->number_of_fading_points == 0);
                for (size_t k = 0; k < merge->number_of_merging; ++k) {
                    const dgx_morph_segment_t *g = &merge->merging[k];
                    CHECK(dgx_matrix_get_point(b, g->end.x, g->end.y) && dgx_matrix_get_point(a, g->start.x, g->start.y));
                    CHECK(!dgx_matrix_get_point(b, g->start.x, g->start.y));
                    CHECK(g->start_intensity == 255 && g->end_intensity == 0);
                }
                for (size_t k = 0; k < near->number_of_merging; ++k) {
                    const dgx_morph_segment_t *g = &near->merging[k];
                    CHECK(dgx_matrix_get_point(b, g->end.x, g->end.y));
                    CHECK(abs(g->end.x - g->start.x) <= within.merge_radius && abs(g->end.y - g->start.y) <= within.merge_radius);
                }
                /* a fading cell of the limited plan is an orphan of the plain one */
                for (size_t k = 0; k < near->number_of_fading_points; ++k) {
                    const dgx_point_2d_t *p = &near->fading_points[k];
                    bool found = false;
                    for (size_t q = 0; q < fade->number_of_fading_points && !found; ++q) found = fade->fading_points[q].x == p->x && fade->fading_points[q].y == p->y;
                    CHECK(found);
                }
                orphans += (long)fade->number_of_fading_points;
                merged += (long)merge->number_of_merging;
                merged_within += (long)near->number_of_merging;
            }
            dgx_morph_destroy(&fade), dgx_morph_destroy(&merge), dgx_morph_destroy(&near);
            dgx_matrix_destroy(&a), dgx_matrix_destroy(&b);
        }
    }
    CHECK(orphans > 0 && merged == orphans && merged_within <= merged && merged_within > 0);
}

static void test_merge_invariant(void)
{
    /* every weather symbol into every other */
    const dgx_font_t *font = &WeatherIconsRegular13;
    uint32_t codes[40];
    int n = 0;
    for (const dgx_glyph_array_t *r = font->glyph_ranges; r && r->number; ++r) {
        for (int i = 0; i < r->number && n < 40; ++i) codes[n++] = r->first + (uint32_t)i;
    }
    CHECK(n == 27);
    check_merge_invariant(font, codes, n);

    /* the digits, the Latin capitals and the Russian capitals of a bitmap font, each set into itself */
    font = &TerminusTTFMedium12;
    for (n = 0; n < 10; ++n) codes[n] = (uint32_t)('0' + n);
    check_merge_invariant(font, codes, 10);
    for (n = 0; n < 26; ++n) codes[n] = (uint32_t)('A' + n);
    check_merge_invariant(font, codes, 26);
    for (n = 0; n < 32; ++n) codes[n] = 0x410 + (uint32_t)n;
    check_merge_invariant(font, codes, 32);
    /* and the digits of a dot font */
    for (n = 0; n < 10; ++n) codes[n] = (uint32_t)('0' + n);
    check_merge_invariant(&CasusDotView, codes, 10);
}

/* the letters the demo starts with: the bar of a bitmap E sweeps whole into the foot of the stem of the F */
static void test_merge_letters(void)
{
    const dgx_font_t *font = &TerminusTTFMedium12;
    dgx_bit_matrix_t *e = dgx_morph_glyph_matrix(font, 'E'), *f = dgx_morph_glyph_matrix(font, 'F');
    dgx_morph_t *m = dgx_morph_plan(e, f, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(m && e && f && m->number_of_segments == 0 && m->number_of_fading_points == 0 && m->number_of_merging > 0);
    if (m && e && f && m->number_of_merging) {
        /* the orphans are the bottom bar: one row, all but the stem */
        int row = m->merging[0].start.y, stem = 0;
        while (stem < e->width && !dgx_matrix_get_point(f, stem, row)) ++stem;
        CHECK(stem < e->width);
        for (size_t i = 0; i < m->number_of_merging; ++i) {
            CHECK(m->merging[i].start.y == row && m->merging[i].start.x > stem);
            /* and every one of them ends in the foot of the stem, the cell the bar touches */
            CHECK(m->merging[i].end.x == stem && m->merging[i].end.y == row);
        }
        CHECK((int)m->number_of_merging == e->number_of_set_cells - f->number_of_set_cells);
    }
    dgx_morph_destroy(&m);
    /* within one cell the bar's near end merges and the rest fades */
    dgx_morph_options_t one = { DGX_MORPH_ORPHANS_MERGE, 1 };
    m = dgx_morph_plan(e, f, dgx_morph_from_cells, NULL, &one);
    CHECK(m && m->number_of_merging == 1 && m->number_of_fading_points == (size_t)(e->number_of_set_cells - f->number_of_set_cells - 1));
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&e), dgx_matrix_destroy(&f);

    /* 8 to 3: the left side of the 8 goes to the ends of the rows of the 3, nothing fades; 0 to 1: nothing fades either */
    static const uint32_t pairs[][2] = { { '8', '3' }, { '0', '1' }, { 'B', 'P' }, { 0x428, 0x41f } }; /* Ш -> П */
    for (unsigned k = 0; k < sizeof(pairs) / sizeof(pairs[0]); ++k) {
        dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, pairs[k][0]), *b = dgx_morph_glyph_matrix(font, pairs[k][1]);
        m = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, &merge_all);
        CHECK(m && m->number_of_fading_points == 0 && m->number_of_merging > 0);
        for (size_t i = 0; m && i < m->number_of_merging; ++i) {
            const dgx_morph_segment_t *g = &m->merging[i];
            CHECK(dgx_matrix_get_point(b, g->end.x, g->end.y) && !dgx_matrix_get_point(b, g->start.x, g->start.y));
            /* a letter is one figure: no orphan flies further than a few cells */
            CHECK(abs(g->end.x - g->start.x) <= 4 && abs(g->end.y - g->start.y) <= 4);
        }
        dgx_morph_destroy(&m);
        dgx_matrix_destroy(&a), dgx_matrix_destroy(&b);
    }
}

/*
 * A letter gets its two dots: every cell of the letter stays, so the only
 * sources there are stay as well. The dots bud off the tops of the letter at
 * full brightness, and nothing comes from the center; back, the dots are
 * orphans and fade, or flow into the cells they came from.
 */
static void test_dots_over_letter(void)
{
    const dgx_font_t *font = &TerminusTTFMedium12;
    static const uint32_t pairs[][2] = { { 'u', 0xfc }, { 'a', 0xe4 }, { 'o', 0xf6 }, { 'U', 0xdc }, { 0x435, 0x451 } }; /* the last is е -> ё */
    for (unsigned k = 0; k < sizeof(pairs) / sizeof(pairs[0]); ++k) {
        dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, pairs[k][0]), *b = dgx_morph_glyph_matrix(font, pairs[k][1]);
        dgx_morph_t *m = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL);
        CHECK(a && b && m && b->number_of_set_cells > a->number_of_set_cells);
        if (a && b && m) {
            CHECK((int)m->number_of_static_points == a->number_of_set_cells && m->number_of_fading_points == 0);
            CHECK((int)m->number_of_segments == b->number_of_set_cells - a->number_of_set_cells);
            for (size_t i = 0; i < m->number_of_segments; ++i) {
                const dgx_morph_segment_t *g = &m->segments[i];
                /* from a cell that stays, each from its own, and not from far */
                CHECK(g->start_intensity == 255 && g->end_intensity == 255);
                CHECK(dgx_matrix_get_point(a, g->start.x, g->start.y) && dgx_matrix_get_point(b, g->start.x, g->start.y));
                CHECK(abs(g->end.x - g->start.x) <= 3 && abs(g->end.y - g->start.y) <= 3);
                for (size_t j = 0; j < i; ++j) CHECK(m->segments[j].start.x != g->start.x || m->segments[j].start.y != g->start.y);
            }
        }
        dgx_morph_destroy(&m);
        /* and back */
        m = dgx_morph_plan(b, a, dgx_morph_from_cells, NULL, NULL);
        CHECK(m && m->number_of_segments == 0 && m->number_of_merging == 0 &&
              (int)m->number_of_fading_points == b->number_of_set_cells - a->number_of_set_cells);
        dgx_morph_destroy(&m);
        m = dgx_morph_plan(b, a, dgx_morph_from_cells, NULL, &merge_all);
        CHECK(m && m->number_of_segments == 0 && m->number_of_fading_points == 0 &&
              (int)m->number_of_merging == b->number_of_set_cells - a->number_of_set_cells);
        for (size_t i = 0; m && i < m->number_of_merging; ++i) {
            const dgx_morph_segment_t *g = &m->merging[i];
            CHECK(dgx_matrix_get_point(a, g->end.x, g->end.y) && abs(g->end.x - g->start.x) <= 2 && abs(g->end.y - g->start.y) <= 2);
        }
        dgx_morph_destroy(&m);
        dgx_matrix_destroy(&a), dgx_matrix_destroy(&b);
    }
    /* u to ü cell by cell: each dot of two cells takes the two top cells of the stem next to it */
    dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, 'u'), *b = dgx_morph_glyph_matrix(font, 0xfc);
    dgx_morph_t *m = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL);
    static const int flights[4][4] = { { 4, 4, 3, 3 }, { 0, 4, 1, 3 }, { 4, 5, 3, 2 }, { 0, 5, 1, 2 } };
    CHECK(m && m->number_of_segments == 4);
    for (size_t i = 0; m && i < m->number_of_segments && i < 4; ++i) {
        const dgx_morph_segment_t *g = &m->segments[i];
        CHECK(g->start.x == flights[i][0] && g->start.y == flights[i][1] && g->end.x == flights[i][2] && g->end.y == flights[i][3]);
    }
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&a), dgx_matrix_destroy(&b);
}

static int at_x, at_y;
static int at_intensity, at_count;

static void at_cell(void *user_data, const dgx_point_2d_t *p, uint8_t intensity)
{
    (void)user_data;
    ++at_count;
    if (p->x == at_x && p->y == at_y) at_intensity += intensity;
}

/* a merging flight is drawn full to the middle of the way and goes out by the end, where its tail meets it */
static void test_merge_draw(void)
{
    dgx_bit_matrix_t *from = row("#..#"), *to = row("#...");
    dgx_morph_t *m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(m && m->number_of_merging == 1 && m->number_of_static_points == 1);
    dots_t d = { 0 };
    dgx_morph_draw(m, 0.25f, 0, 0, 4, false, collect, &d);
    CHECK(d.count == 2); /* the static dot and the head */
    /* the head: from cell 3 toward cell 0, a quarter of the way: 2 + 12 - 3 = 11 */
    at_x = 11, at_y = 2, at_intensity = 0, at_count = 0;
    dgx_morph_draw(m, 0.25f, 0, 0, 4, false, at_cell, NULL);
    CHECK(at_intensity == 255);
    at_x = 2 + 12 - 9, at_intensity = 0;
    dgx_morph_draw(m, 0.75f, 0, 0, 4, false, at_cell, NULL);
    CHECK(at_intensity > 0 && at_intensity < 255);
    /* at the end: in the cell of `to`, where the static dot is, with nothing added to it */
    at_x = 2, at_intensity = 0, at_count = 0;
    dgx_morph_draw(m, 1.0f, 0, 0, 4, false, at_cell, NULL);
    CHECK(at_count == 2 && at_intensity == 255);
    at_intensity = 0, at_count = 0;
    dgx_morph_draw(m, 1.0f, 0, 0, 4, true, at_cell, NULL);
    CHECK(at_count == 3 && at_intensity == 255);
    /* and with a tail halfway: head and tail apart, half each */
    at_x = 2 + 12 - 6, at_intensity = 0;
    dgx_morph_draw(m, 0.5f, 0, 0, 4, true, at_cell, NULL);
    CHECK(at_intensity == 127);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&to);
}

/* into nothing: everything flies into the center as before, no orphan merges */
static void test_merge_to_empty(void)
{
    dgx_bit_matrix_t *from = row("#.##.");
    dgx_morph_t *m = dgx_morph_plan(from, NULL, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(m && m->number_of_segments == 3 && m->number_of_merging == 0 && m->number_of_fading_points == 0);
    for (size_t i = 0; m && i < m->number_of_segments; ++i) {
        CHECK(m->segments[i].end.x == 2 && m->segments[i].start_intensity == 255 && m->segments[i].end_intensity == 0);
    }
    dgx_morph_destroy(&m);
    dgx_bit_matrix_t *empty = dgx_matrix_create(5, 1);
    m = dgx_morph_plan(from, empty, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(m && m->number_of_segments == 3 && m->number_of_merging == 0);
    dgx_morph_destroy(&m);
    /* from nothing: nothing to merge */
    m = dgx_morph_plan(NULL, from, dgx_morph_from_cells, NULL, &merge_all);
    CHECK(m && m->number_of_segments == 3 && m->number_of_merging == 0 && m->merging == NULL);
    dgx_morph_destroy(&m);
    /* a negative radius is no limit */
    dgx_morph_options_t minus = { DGX_MORPH_ORPHANS_MERGE, -3 };
    dgx_bit_matrix_t *to = row("#....");
    m = dgx_morph_plan(from, to, dgx_morph_from_cells, NULL, &minus);
    CHECK(m && m->number_of_merging == 2 && m->number_of_fading_points == 0);
    dgx_morph_destroy(&m);
    /* a callback of one's own, and no callback: the orphans merge the same */
    m = dgx_morph_plan(from, to, NULL, NULL, &merge_all);
    CHECK(m && m->number_of_merging == 2);
    dgx_morph_destroy(&m);
    m = dgx_morph_plan(from, to, always_defer, NULL, &merge_all);
    CHECK(m && m->number_of_merging == 2);
    dgx_morph_destroy(&m);
    dgx_matrix_destroy(&from), dgx_matrix_destroy(&empty), dgx_matrix_destroy(&to);
}

typedef struct {
    int     count;
    int     x[64], y[64];
    uint8_t intensity;
} symbol_dots_t;

static void symbol_dot(void *user_data, const dgx_point_2d_t *p, uint8_t intensity)
{
    symbol_dots_t *d = user_data;
    if (d->count < 64) {
        d->x[d->count] = p->x;
        d->y[d->count] = p->y;
    }
    ++d->count;
    d->intensity = intensity;
}

/* whether the dots emitted are the middles of the dots of a glyph at (x, y), each once */
static bool symbol_is_glyph(const symbol_dots_t *d, const dgx_font_t *font, uint32_t cp, int x, int y, int scale)
{
    int16_t        advance;
    const dgx_glyph_t *g = dgx_font_glyph(font, cp, &advance);
    if (!g || d->count != (int)g->count) return false;
    const dgx_font_dot_t *dots = dgx_font_glyph_data(font, g);
    for (size_t i = 0; i < g->count; ++i) {
        int px = x + (g->x_offset + dots[i].x) * scale + scale / 2, py = y + (g->y_offset + dots[i].y) * scale + scale / 2;
        int found = 0;
        for (int k = 0; k < d->count; ++k) found += d->x[k] == px && d->y[k] == py;
        if (found != 1) return false;
    }
    return true;
}

/* a morph by the order of the dots: the dots "0" has more than "2" end in the last dot of "2" as one dot */
static void test_symbol_draw(void)
{
    const dgx_font_t  *font = &CasusDotView;
    dgx_morph_glyph_t *m    = dgx_morph_glyph_create(font, '0', '2');
    CHECK(m != NULL);
    symbol_dots_t d = {0};
    dgx_morph_glyph_draw(m, 1.0f, 10, 50, 3, symbol_dot, &d);
    CHECK(symbol_is_glyph(&d, font, '2', 10, 50, 3) && d.intensity == 255);
    d = (symbol_dots_t){0};
    dgx_morph_glyph_draw(m, 0.0f, 10, 50, 3, symbol_dot, &d);
    CHECK(symbol_is_glyph(&d, font, '0', 10, 50, 3));
    /* placed and sized when drawn: the same morph elsewhere and larger */
    d = (symbol_dots_t){0};
    dgx_morph_glyph_draw(m, 0.0f, 100, 20, 5, symbol_dot, &d);
    CHECK(symbol_is_glyph(&d, font, '0', 100, 20, 5));
    dgx_morph_glyph_destroy(&m);
    CHECK(m == NULL);

    /* and the other way: they come out of it */
    m = dgx_morph_glyph_create(font, '2', '0');
    d = (symbol_dots_t){0};
    dgx_morph_glyph_draw(m, 0.0f, 10, 50, 3, symbol_dot, &d);
    CHECK(symbol_is_glyph(&d, font, '2', 10, 50, 3));
    dgx_morph_glyph_destroy(&m);

    /* out of nothing: nothing at the start, half lit from the middle half way */
    m = dgx_morph_glyph_create(font, ' ', '2');
    d = (symbol_dots_t){0};
    dgx_morph_glyph_draw(m, 0.0f, 10, 50, 3, symbol_dot, &d);
    CHECK(d.count == 0);
    dgx_morph_glyph_draw(m, 0.5f, 10, 50, 3, symbol_dot, &d);
    CHECK(d.count > 0 && d.intensity == 128);
    d = (symbol_dots_t){0};
    dgx_morph_glyph_draw(m, 1.0f, 10, 50, 3, symbol_dot, &d);
    CHECK(symbol_is_glyph(&d, font, '2', 10, 50, 3));
    dgx_morph_glyph_destroy(&m);

    /* into nothing: gone at the end */
    m = dgx_morph_glyph_create(font, '2', ' ');
    d = (symbol_dots_t){0};
    dgx_morph_glyph_draw(m, 1.0f, 10, 50, 3, symbol_dot, &d);
    CHECK(d.count == 0);
    dgx_morph_glyph_destroy(&m);

    /* nothing to draw and nothing to draw with */
    dgx_morph_glyph_draw(NULL, 0.5f, 0, 0, 1, symbol_dot, &d);
    m = dgx_morph_glyph_create(font, ' ', ' ');
    CHECK(m != NULL);
    d = (symbol_dots_t){0};
    dgx_morph_glyph_draw(m, 0.5f, 0, 0, 1, symbol_dot, &d);
    dgx_morph_glyph_draw(m, 0.5f, 0, 0, 1, NULL, NULL);
    CHECK(d.count == 0);
    dgx_morph_glyph_destroy(&m);
    dgx_morph_glyph_destroy(&m);
    dgx_morph_glyph_destroy(NULL);
    m = dgx_morph_glyph_create(font, '0', '2');
    dgx_morph_glyph_draw(m, 0.5f, 0, 0, 0, symbol_dot, &d); /* a cell of no pixels */
    CHECK(d.count == 0);
    dgx_morph_glyph_destroy(&m);
    CHECK(dgx_morph_glyph_create(NULL, '0', '2') == NULL);
}

/* a bitmap glyph larger than the 8 bits a dot of a dot font has: its dots keep their places */
static void test_symbol_large(void)
{
    enum { SIDE = 150, PITCH = (SIDE + 7) / 8 };
    static uint8_t diagonal[SIDE * PITCH];
    for (int i = 0; i < SIDE; ++i) diagonal[i * PITCH + i / 8] |= (uint8_t)(0x80u >> (i % 8));
    const dgx_glyph_t       glyph[]  = {{0, SIDE, SIDE, SIDE + 2, 1, 1 - SIDE, 0}};
    const dgx_glyph_array_t ranges[] = {{'\\', 1, 0}, {0, 0, 0}};
    dgx_font_t              font = {.glyph_ranges = ranges, .y_advance = SIDE + 4, .f_type = DGX_FONT_BITMAP_LINES, .glyphs = glyph, .data = diagonal};
    dgx_morph_glyph_t      *m    = dgx_morph_glyph_create(&font, '\\', '\\');
    symbol_dots_t           d    = {0};
    dgx_morph_glyph_draw(m, 0.0f, 20, 400, 2, symbol_dot, &d);
    bool placed = m && d.count == SIDE;
    for (int i = 0; placed && i < 64; ++i) placed = d.x[i] == 20 + (1 + i) * 2 + 1 && d.y[i] == 400 + (1 - SIDE + i) * 2 + 1;
    CHECK(placed);
    dgx_morph_glyph_destroy(&m);
}

/*
 * The form of 0.12.20, deprecated: dgx_font_morph_create() at one place and dgx_morph_symbol_draw() emit the dots of
 * dgx_morph_glyph_create() drawn there, one by one, for dot fonts and bitmap ones, glyphs of no dots too.
 */
typedef struct {
    int     count;
    int16_t x[400], y[400];
    uint8_t intensity[400];
} glyph_trace_t;

static void glyph_trace(void *user_data, const dgx_point_2d_t *p, uint8_t intensity)
{
    glyph_trace_t *g = user_data;
    if (g->count < 400) g->x[g->count] = p->x, g->y[g->count] = p->y, g->intensity[g->count] = intensity;
    ++g->count;
}

DGX_DEPRECATED_USE_BEGIN
static void test_symbol_old_form(void)
{
    const dgx_font_t *fonts[]  = {&CasusDotView, &TerminusTTFMedium12, &WeatherIconsRegular13};
    static const char pairs[][2] = {{'0', '2'}, {'8', '1'}, {' ', '7'}, {'4', ' '}, {' ', ' '}, {'A', 'g'}};
    static const int  places[][3] = {{10, 50, 3}, {-7, 200, 1}, {300, 30, 4}};
    for (size_t f = 0; f < sizeof(fonts) / sizeof(fonts[0]); ++f)
        for (size_t k = 0; k < sizeof(pairs) / sizeof(pairs[0]); ++k)
            for (size_t p = 0; p < sizeof(places) / sizeof(places[0]); ++p) {
                const int                x = places[p][0], y = places[p][1], cell = places[p][2];
                dgx_font_symbol_morph_t *old = dgx_font_morph_create(fonts[f], (uint32_t)pairs[k][0], (uint32_t)pairs[k][1], x, y, x, y, cell);
                dgx_morph_glyph_t       *now = dgx_morph_glyph_create(fonts[f], (uint32_t)pairs[k][0], (uint32_t)pairs[k][1]);
                CHECK(old && now);
                for (float t = 0.0f; old && now && t <= 1.0f; t += 0.125f) {
                    static glyph_trace_t a, b;
                    memset(&a, 0, sizeof(a)), memset(&b, 0, sizeof(b));
                    dgx_morph_symbol_draw(old, t, glyph_trace, &a);
                    dgx_morph_glyph_draw(now, t, x, y, cell, glyph_trace, &b);
                    CHECK(a.count == b.count && a.count <= 400 && memcmp(&a, &b, sizeof(a)) == 0);
                }
                dgx_font_morph_destroy(&old);
                dgx_morph_glyph_destroy(&now);
            }
}
DGX_DEPRECATED_USE_END

/* the same plan, the merging flights counted too */
static void check_same_merge(dgx_morph_t *a, dgx_morph_t *b)
{
    CHECK(a && b && a->number_of_merging == b->number_of_merging && a->number_of_static_points == b->number_of_static_points);
    check_same_plans(a, b);
}

/* the options of a text go to every letter, as dgx_morph_plan() takes them */
static void test_text_options(void)
{
    const dgx_font_t         *font  = &CasusDotView;
    const dgx_morph_options_t merge = {.orphans = DGX_MORPH_ORPHANS_MERGE};
    dgx_morph_text_t         *t     = dgx_morph_text_plan(font, "80", "17", 0, dgx_morph_from_cells, NULL, &merge);
    CHECK(t && t->length == 2);
    static const uint32_t from[2] = {'8', '0'}, to[2] = {'1', '7'};
    size_t merging = 0;
    for (size_t i = 0; t && i < 2; ++i) {
        dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, from[i]), *b = dgx_morph_glyph_matrix(font, to[i]);
        merging += t->letters[i]->number_of_merging;
        dgx_morph_t *alone = dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, &merge);
        check_same_merge(alone, t->letters[i]);
        t->letters[i] = NULL; /* destroyed by check_same_plans */
        dgx_matrix_destroy(&a);
        dgx_matrix_destroy(&b);
    }
    CHECK(merging > 0); /* what 8 has more than 1 goes into the stem of 1 */
    dgx_morph_text_destroy(&t);
}

/*
 * The forms of 0.12.20, deprecated: each gives the plan dgx_morph_plan() gives. The sources of DGX are known as
 * theirs, so the planner searches on words of bits as for the new ones; one of the program's own is called through.
 */
DGX_DEPRECATED_USE_BEGIN
static int old_same_as_cells(const dgx_morph_ctx_t *ctx, int x, int y, int pass, dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES], void *user_data)
{
    ++*(int *)user_data;
    return dgx_morph_from_cells(NULL, ctx, x, y, pass, out);
}

static void test_old_forms(void)
{
    const dgx_font_t         *font  = &CasusDotView;
    const dgx_morph_options_t merge = {.orphans = DGX_MORPH_ORPHANS_MERGE};
    static const char         pairs[][2] = {{'8', '1'}, {'3', '8'}, {'1', '7'}, {'0', '2'}};
    int                       calls = 0;
    for (size_t k = 0; k < sizeof(pairs) / sizeof(pairs[0]); ++k) {
        dgx_bit_matrix_t *a = dgx_morph_glyph_matrix(font, (uint32_t)pairs[k][0]), *b = dgx_morph_glyph_matrix(font, (uint32_t)pairs[k][1]);
        CHECK(a && b && !dgx_matrix_equals(a, b));
        int radius = 2;
        check_same_merge(dgx_morph_create(a, b, dgx_morph_sources_cells, NULL), dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, NULL));
        check_same_merge(dgx_morph_create(a, b, dgx_morph_sources_life, NULL), dgx_morph_plan(a, b, dgx_morph_from_life, NULL, NULL));
        check_same_merge(dgx_morph_create(a, b, dgx_morph_sources_cells_within, &radius),
                         dgx_morph_plan(a, b, dgx_morph_from_cells_within, &radius, NULL));
        check_same_merge(dgx_morph_create(a, b, NULL, NULL), dgx_morph_plan(a, b, NULL, NULL, NULL));
        check_same_merge(dgx_morph_create_with(a, b, dgx_morph_sources_cells, NULL, &merge),
                         dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, &merge));
        check_same_merge(dgx_morph_create_with(a, b, old_same_as_cells, &calls, &merge), dgx_morph_plan(a, b, dgx_morph_from_cells, NULL, &merge));
        dgx_matrix_destroy(&a);
        dgx_matrix_destroy(&b);
    }
    CHECK(calls > 0); /* asked, with its own user_data */
    dgx_morph_text_t *old = dgx_morph_text_create(font, "83", "18", 0, dgx_morph_sources_cells, NULL);
    dgx_morph_text_t *now = dgx_morph_text_plan(font, "83", "18", 0, dgx_morph_from_cells, NULL, NULL);
    CHECK(old && now && old->length == now->length && old->changed == now->changed);
    for (size_t i = 0; old && now && i < old->length; ++i) {
        check_same_merge(old->letters[i], now->letters[i]);
        old->letters[i] = now->letters[i] = NULL;
    }
    dgx_morph_text_destroy(&old);
    dgx_morph_text_destroy(&now);
    calls = 0;
    old = dgx_morph_text_create(font, "1", "7", 0, old_same_as_cells, &calls);
    now = dgx_morph_text_plan(font, "1", "7", 0, dgx_morph_from_cells, NULL, NULL);
    CHECK(old && now && calls > 0);
    if (old && now) {
        check_same_merge(old->letters[0], now->letters[0]);
        old->letters[0] = now->letters[0] = NULL;
    }
    dgx_morph_text_destroy(&old);
    dgx_morph_text_destroy(&now);
}
DGX_DEPRECATED_USE_END

int main(void)
{
    test_classification();
    test_to_empty();
    test_draw();
    test_life_blinker();
    test_cells();
    test_cells_by_radius();
    test_ring_at();
    test_ring_off_grid();
    test_scan_vector();
    test_cells_by_vector();
    test_edge_cases();
    test_trail_end();
    test_glyphs();
    test_int16_guard();
    test_timing();
    test_text();
    test_merge_e_to_f();
    test_merge_apart();
    test_merge_neighbour_order();
    test_merge_default_unchanged();
    test_merge_invariant();
    test_merge_letters();
    test_dots_over_letter();
    test_merge_draw();
    test_merge_to_empty();
    test_symbol_draw();
    test_symbol_large();
    test_symbol_old_form();
    test_text_options();
    test_old_forms();

    /* the progress by the clock and its easing, which dgx_ease.h has for the handwriting morphs too */
    CHECK(dgx_ease_progress(100, 100, 50) == 0.0f && dgx_ease_progress(100, 125, 50) == 0.5f);
    CHECK(dgx_ease_progress(100, 90, 50) == 0.0f && dgx_ease_progress(100, 400, 50) == 1.0f && dgx_ease_progress(0, 0, 0) == 1.0f);
    for (int e = DGX_EASE_LINEAR; e <= DGX_EASE_SMOOTHSTEP; ++e) {
        CHECK(dgx_ease((dgx_easing_t)e, 0.0f) == 0.0f && dgx_ease((dgx_easing_t)e, 1.0f) == 1.0f);
        CHECK(dgx_ease((dgx_easing_t)e, 0.5f) == 0.5f);
        if (e != DGX_EASE_LINEAR) CHECK(dgx_ease((dgx_easing_t)e, 0.25f) < 0.25f);
    }
    /* a text counted by the name of before */
    CHECK(dgx_utf8_length("12:\xC3\xA4") == 4 && dgx_utf8_length(NULL) == 0);
    CHECK_DONE();
}

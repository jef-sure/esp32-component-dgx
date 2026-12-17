#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dgx_deprecated.h"
#include "dgx_ease.h"
#include "dgx_matrix_morph.h"
#include "dgx_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup dgx_morph Morphing framework
 *
 * Morphs one dgx_bit_matrix_t into another. Everything happens in cell
 * coordinates; placement and scale are chosen only when drawing:
 *
 *     m = dgx_morph_plan(from, to, dgx_morph_from_life, NULL, NULL);
 *     do {
 *         t = dgx_ease_progress(t0, esp_timer_get_time(), 1000000);
 *         dgx_morph_draw(m, t, 0, 0, cell, true, dgx_morph_glow_dot, glow);
 *         dgx_morph_glow_present(glow, t, screen, ox, oy);
 *     } while (t < 1.0f);
 *     dgx_morph_destroy(&m);
 *
 * Cells set in both matrices are static, cells only in `from` fade out unless
 * they became a source, and every cell only in `to` asks a sources callback
 * where its dots fly in from. If `to` is empty, all dots fly into the grid
 * center and fade there.
 *
 * What becomes of an old cell that nobody took is a choice of the
 * application, see dgx_morph_plan(): by default it fades where it is
 * (DGX_MORPH_ORPHANS_FADE); with DGX_MORPH_ORPHANS_MERGE it flies into the
 * nearest cell of `to`, first along its own figure, then across the grid, and
 * goes out there. The bottom bar of an "E" that becomes an "F" is thus swept
 * into the foot of the stem instead of melting in place.
 */

#define DGX_MORPH_MAX_SOURCES 8
/** Sources callback result: retry this cell in the next pass. */
#define DGX_MORPH_DEFER       (-1)

/** One flight in cell coordinates. */
typedef struct {
    dgx_point_2d_t start;
    dgx_point_2d_t end;
    uint8_t start_intensity;
    uint8_t end_intensity;
} dgx_morph_segment_t;

typedef struct {
    dgx_morph_segment_t *segments;
    size_t number_of_segments;
    dgx_point_2d_t *static_points;
    size_t number_of_static_points;
    dgx_point_2d_t *fading_points;
    size_t number_of_fading_points;
    int width;  ///< Grid size in cells: union of both matrices.
    int height;
    /** Orphans on their way into a cell of `to`: 255 at the start, 0 at the end, fading late. Empty unless merging. */
    dgx_morph_segment_t *merging;
    size_t number_of_merging;
} dgx_morph_t;

/** What becomes of an old cell that is not in `to` and became nobody's source: an orphan. */
typedef enum {
    DGX_MORPH_ORPHANS_FADE = 0, /**< it fades where it is */
    DGX_MORPH_ORPHANS_MERGE,    /**< it flies into the nearest cell of `to` and goes out there */
} dgx_morph_orphans_t;

/** Options of a plan; a NULL options pointer is the same as all zeros. */
typedef struct {
    dgx_morph_orphans_t orphans;
    /**
     * How far an orphan may go to merge, in cells: along its figure, then
     * across the grid by the rings of dgx_morph_scan_vector(). 0 is no limit,
     * and then nothing is left to fade while `to` has a cell at all.
     */
    int merge_radius;
} dgx_morph_options_t;

/** Planning state passed to a sources callback. */
typedef struct dgx_morph_ctx dgx_morph_ctx_t;

/** @return true if cell (x, y) is set in the `from` matrix. */
bool dgx_morph_was_set(const dgx_morph_ctx_t *ctx, int x, int y);

/** @return true if cell (x, y) already feeds some target. */
bool dgx_morph_is_used(const dgx_morph_ctx_t *ctx, int x, int y);

/** @return Grid width/height in cells. */
int dgx_morph_ctx_width(const dgx_morph_ctx_t *ctx);
int dgx_morph_ctx_height(const dgx_morph_ctx_t *ctx);

/**
 * @brief Choose where the dots of new cell (x, y) fly in from.
 *
 * Called in scan order for every cell set only in `to`; deferred cells are
 * called again with pass + 1 after all cells of the current pass. A cell may
 * be deferred as many times as there are vectors to every cell of the grid,
 * see dgx_morph_scan_vector(), and 8 times at least.
 * Returned cells are marked used; brightness is split evenly between them.
 *
 * @param user_data The one given to dgx_morph_plan().
 * @return Number of cells written to out; 0 = appear from the grid center;
 *         DGX_MORPH_DEFER = retry in the next pass.
 */
typedef int (*dgx_morph_from_func_t)(
    void                  *user_data,
    const dgx_morph_ctx_t *ctx,
    int                    x,
    int                    y,
    int                    pass,
    dgx_point_2d_t         out[DGX_MORPH_MAX_SOURCES]
);

/** Game of Life: every live neighbor is a parent, parents may be shared. */
int dgx_morph_from_life(
    void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES]);

/**
 * Dot glyphs: a new cell flies in from the nearest unused cell of the old
 * glyph, and the search goes vector by vector, not cell by cell. A pass is
 * one vector, the same for the whole grid: every new cell still without a
 * source looks at the one cell that lies by that vector from it, see
 * dgx_morph_scan_vector(). A line that has moved by a vector is thus found as
 * a whole, each of its cells flying from its own cell of the old line, and
 * the order in which the cells are asked decides nothing: two cells never
 * look at the same cell on a pass. With no unused cell left, the rest appear
 * from the grid center.
 *
 * Given this very function, dgx_morph_plan() does the search itself on
 * words of bits. Called from a callback of one's own it gives the same plan
 * 6 to 16 times slower on average: a call per waiting cell per vector.
 */
int dgx_morph_from_cells(
    void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES]);

/**
 * As dgx_morph_from_cells(), but no further than a radius: a new cell with
 * no unused cell within it appears from the grid center at once, and an old
 * cell that nobody took fades where it is. No dot flies across the whole
 * picture, and the rings beyond the radius are not gone through at all.
 *
 * user_data points to an int, the radius in cells; it is read while the plan
 * is made. NULL, or a radius below 1, is no limit. Given this very function,
 * dgx_morph_plan() does the search itself on words of bits, as it does for
 * dgx_morph_from_cells().
 *
 * @code
 * int radius = 6;
 * m = dgx_morph_plan(from, to, dgx_morph_from_cells_within, &radius, NULL);
 * @endcode
 */
int dgx_morph_from_cells_within(
    void *user_data, const dgx_morph_ctx_t *ctx, int x, int y, int pass,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES]);

/**
 * @brief The vector dgx_morph_from_cells() looks by on a pass: from a new
 * cell to the cell that may be its source.
 *
 * The vectors go ring by ring, radius 1, then 2 and so on; a square ring of
 * radius r has 8 * r of them. On a ring: the axes first — up, down, right,
 * left; then a cell away from each axis toward the corners — from the top to
 * the right and to the left, from the bottom to the right and to the left,
 * from the right up and down, from the left up and down; then two cells away
 * in the same order, and so on to the corners.
 *
 * @param pass  From 0.
 * @param dx,dy Out: the vector; either may be NULL.
 * @return false for a negative pass.
 */
bool dgx_morph_scan_vector(int pass, int *dx, int *dy);

/**
 * @brief Find the first unused `from` cell on the square ring of exactly this
 * radius around (x, y): axis points first, then toward the corners.
 *
 * @return 1 when found (written to out[0]), 0 otherwise.
 */
int dgx_morph_ring_at(
    const dgx_morph_ctx_t *ctx, int x, int y, int radius,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES]);

/**
 * @brief Find the first unused `from` cell on rings of radius min_radius and up
 * (axis points first, then toward the corners).
 * @return 1 when found (written to out[0]), 0 otherwise.
 */
int dgx_morph_ring_find(
    const dgx_morph_ctx_t *ctx, int x, int y, int min_radius,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES]);

/**
 * @brief Plan a morph between two matrices.
 *
 * Every cell set only in `to` asks @p sources where its dots fly in from. With
 * DGX_MORPH_ORPHANS_MERGE in the options an old cell that nobody took does not fade where
 * it is but flies into the nearest cell of `to`, static or arriving, and
 * goes out there; a cell of `to` may take in any number of them. The
 * nearest is found in three steps, each orphan by the first that gives it
 * one: a cell of `to` among the eight neighbours; the cell its neighbouring
 * orphan flows into, wave after wave along the figure, so that a bar sweeps
 * whole into the stem it touches instead of scattering to whatever is
 * nearest by the rings; the nearest cell of `to` by the rings of
 * dgx_morph_scan_vector(). What is still left, further than `merge_radius`
 * by both ways, fades where it is. Such a flight keeps its brightness to the
 * middle of the way and fades after it; `segments`, `static_points` and
 * `fading_points` mean what they mean without the option, and with `to`
 * empty everything flies into the center as before.
 *
 * @param from,to   Matrices; NULL means empty. Sizes may differ.
 * @param sources   Where the dots of a new cell fly in from; NULL makes every new cell appear.
 * @param user_data Given to @p sources with every call.
 * @param options   NULL for the defaults: orphans fade.
 * @return Owned morph, or NULL on allocation failure or if a side exceeds INT16_MAX.
 */
dgx_morph_t *dgx_morph_plan(
    const dgx_bit_matrix_t    *from,
    const dgx_bit_matrix_t    *to,
    dgx_morph_from_func_t      sources,
    void                      *user_data,
    const dgx_morph_options_t *options
);

/*
 * The forms of 0.12.20 and before, with user_data last in the sources: deprecated, they go in 1.0. Each gives the
 * plan dgx_morph_plan() gives with the sources of the new form.
 */

/** @deprecated The sources of dgx_morph_create(); dgx_morph_from_func_t takes user_data first. */
typedef int (*dgx_morph_sources_func_t)(
    const dgx_morph_ctx_t *ctx,
    int                    x,
    int                    y,
    int                    pass,
    dgx_point_2d_t         out[DGX_MORPH_MAX_SOURCES],
    void                  *user_data
) DGX_DEPRECATED("use dgx_morph_from_func_t, which takes user_data first, and dgx_morph_plan()");

DGX_DEPRECATED("use dgx_morph_from_life() with dgx_morph_plan()")
int dgx_morph_sources_life(
    const dgx_morph_ctx_t *ctx, int x, int y, int pass,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES], void *user_data);

DGX_DEPRECATED("use dgx_morph_from_cells() with dgx_morph_plan()")
int dgx_morph_sources_cells(
    const dgx_morph_ctx_t *ctx, int x, int y, int pass,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES], void *user_data);

DGX_DEPRECATED("use dgx_morph_from_cells_within() with dgx_morph_plan()")
int dgx_morph_sources_cells_within(
    const dgx_morph_ctx_t *ctx, int x, int y, int pass,
    dgx_point_2d_t out[DGX_MORPH_MAX_SOURCES], void *user_data);

DGX_DEPRECATED_USE_BEGIN
/** @deprecated dgx_morph_plan() with NULL options and sources that take user_data first. */
DGX_DEPRECATED("use dgx_morph_plan(), whose sources take user_data first")
dgx_morph_t *dgx_morph_create(
    const dgx_bit_matrix_t  *from,
    const dgx_bit_matrix_t  *to,
    dgx_morph_sources_func_t sources,
    void                    *user_data
);

/** @deprecated dgx_morph_plan() with sources that take user_data first. */
DGX_DEPRECATED("use dgx_morph_plan(), whose sources take user_data first")
dgx_morph_t *dgx_morph_create_with(
    const dgx_bit_matrix_t     *from,
    const dgx_bit_matrix_t     *to,
    dgx_morph_sources_func_t    sources,
    void                       *user_data,
    const dgx_morph_options_t  *options
);
DGX_DEPRECATED_USE_END

void dgx_morph_destroy(dgx_morph_t **morph);

/** Receives one dot in pixels. */
typedef void (*dgx_morph_dot_func_t)(
    void                 *user_data,
    const dgx_point_2d_t *point,
    uint8_t               intensity
);

/*
 * dgx_ease_progress(), dgx_easing_t and dgx_ease() are in
 * dgx_ease.h, included above: the progress of a morph by the clock, eased.
 */

/**
 * @brief Emit the dots of one frame.
 *
 * Cell (cx, cy) maps to pixel (x + cx*cell_width + cell_width/2, ...).
 * With trail each flight emits a head and a lagging tail at half brightness
 * each; trails need an additive renderer. Dots outside the int16_t range are skipped.
 * A merging orphan is drawn as a flight whose brightness stays full to the
 * middle of the way and goes to zero by the end, where its tail meets it.
 */
void dgx_morph_draw(
    const dgx_morph_t   *morph,
    float                t,
    int                  x,
    int                  y,
    int                  cell_width,
    bool                 trail,
    dgx_morph_dot_func_t dot,
    void                *user_data
);

#ifdef __cplusplus
}
#endif

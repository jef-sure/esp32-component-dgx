#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "dgx_deprecated.h"
#include "dgx_screen.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/** The color of a step of a gauge for its value; `user_data` is that of the options of dgx_gauge_setup(). */
typedef uint32_t (*dgx_gauge_color_func_t)(void *user_data, int value);

/** The color function of dgx_gauge_init_with(), with user_data last; deprecated with it. */
typedef uint32_t (*dgx_gauge_color_with_fn_t)(int value, void *user_data)
    DGX_DEPRECATED("use dgx_gauge_color_func_t, which takes user_data first, and dgx_gauge_setup()");

/** The color function of dgx_gauge_init(), without user_data; deprecated with it. */
typedef uint32_t (*dgx_gauge_color_fn_t)(int value) DGX_DEPRECATED("use dgx_gauge_color_func_t and dgx_gauge_setup()");

/**
 * @brief Where the ring of a gauge is, its steps, values and colors: what dgx_gauge_setup() takes.
 *
 * Every member left 0 is 0: a program sets the ring, the sweep and the values. Angles are those of dgx_draw_arc()
 * and dgx_fill_sector(): degrees counter-clockwise from the ray that goes right, 90 is up. The sweep runs the other
 * way: a positive sweep_degrees goes clockwise from start_angle, while the angles of an arc and a sector grow
 * counter-clockwise.
 */
typedef struct dgx_gauge_options_t {
    int      center_x, center_y; /**< The center of the ring, in pixels. */
    int      inner_radius;       /**< The inner radius of the ring, in pixels. */
    int      width;              /**< The thickness of the ring, in pixels. */
    float    start_angle;        /**< The angle the first step begins at, in degrees, counter-clockwise from the right. */
    /** The span of the gauge in degrees, a step a degree: the steps go clockwise from start_angle, counter-clockwise when it is negative. */
    int      sweep_degrees;
    int      min_value;          /**< The value of the first step; the gauge starts at it. */
    int      max_value;          /**< The value of the last step. */
    uint32_t background_color;   /**< The color of the steps not reached. */
    /** The color of a step reached, for its value; NULL draws it in background_color. */
    dgx_gauge_color_func_t color;
    void                  *user_data; /**< Given to color with every value. */
    /**
     * Soft edges: the outer and the inner edge of the ring, and the ends of a sweep shorter than a circle, are mixed
     * with around_color by the share of a pixel the ring covers. Where two steps of different colors meet, a pixel is
     * mixed from both by its distance from the edge between them. Every color mixed is one the gauge knows, so the
     * ring is soft on a display behind a bus as well, and drawn again it is the same. The mixing is in 32 steps; a
     * screen of 1 bit takes the nearer color.
     */
    bool     soft;
    uint32_t around_color; /**< With soft: the color around the ring, of the screen under it where it is drawn. */
} dgx_gauge_options_t;

typedef struct {
    dgx_screen_t          *scr;
    int                    center_x;
    int                    center_y;
    int                    inner_radius;
    int                    width;
    int                    min_value;
    int                    max_value;
    int                    value;
    int                    active_steps;
    int                    sweep_degrees;
    float                  start_angle;
    uint32_t               background_color;
    DGX_DEPRECATED_USE_BEGIN
    dgx_gauge_color_fn_t   color_fn; /* of dgx_gauge_init(), NULL from dgx_gauge_init_with() */
    DGX_DEPRECATED_USE_END
    dgx_gauge_color_func_t    color;      /* of dgx_gauge_setup() */
    DGX_DEPRECATED_USE_BEGIN
    dgx_gauge_color_with_fn_t color_with; /* of dgx_gauge_init_with() and dgx_gauge_init_soft() */
    DGX_DEPRECATED_USE_END
    void                     *user_data;
    bool                      soft;         /* of dgx_gauge_init_soft(): soft edges, mixed with around_color */
    uint32_t                  around_color; /* what lies around the ring, for its soft edges */
} dgx_gauge_t;

/**
 * @brief Set up an arc or ring gauge and draw its empty ring.
 *
 * The gauge starts at the min_value of the options: every step is drawn in background_color. What is under the ring
 * is not cleared. The options are copied: they may go once the call returns.
 *
 * @param gauge   The gauge to set up; the program owns it, nothing to free.
 * @param scr     The screen it is drawn on.
 * @param options Where the ring is, its steps, values and colors.
 * @return ESP_OK; ESP_ERR_INVALID_ARG for a NULL argument, with nothing drawn.
 */
esp_err_t dgx_gauge_setup(dgx_gauge_t *gauge, dgx_screen_t *scr, const dgx_gauge_options_t *options);

/*
 * The forms of 0.12.20 and before, the color function with user_data last: deprecated, they go in 1.0. Each sets
 * the gauge up as dgx_gauge_setup() does with the same values in its options.
 */
DGX_DEPRECATED_USE_BEGIN
/** @deprecated dgx_gauge_setup() with these values in its options. */
DGX_DEPRECATED("use dgx_gauge_setup() with a dgx_gauge_options_t")
void dgx_gauge_init_with(dgx_gauge_t *gauge, dgx_screen_t *scr, int center_x, int center_y, int inner_radius, int width,
                         float start_angle, int sweep_degrees, int min_value, int max_value, uint32_t background_color,
                         dgx_gauge_color_with_fn_t color, void *user_data);

/** @deprecated dgx_gauge_setup() with soft and around_color in its options. */
DGX_DEPRECATED("use dgx_gauge_setup() with soft and around_color in a dgx_gauge_options_t")
void dgx_gauge_init_soft(dgx_gauge_t *gauge, dgx_screen_t *scr, int center_x, int center_y, int inner_radius, int width,
                         float start_angle, int sweep_degrees, int min_value, int max_value, uint32_t background_color,
                         uint32_t around_color, dgx_gauge_color_with_fn_t color, void *user_data);
DGX_DEPRECATED_USE_END

/**
 * @brief dgx_gauge_init_with() with a color function that takes no user_data.
 * @deprecated Use dgx_gauge_setup().
 */
DGX_DEPRECATED_USE_BEGIN
DGX_DEPRECATED("use dgx_gauge_setup(), whose color function takes user_data")
void dgx_gauge_init(dgx_gauge_t *gauge, dgx_screen_t *scr, int center_x, int center_y, int inner_radius, int width,
                    float start_angle, int sweep_degrees, int min_value, int max_value, uint32_t background_color,
                    dgx_gauge_color_fn_t color_fn);
DGX_DEPRECATED_USE_END

/**
 * @brief Set the gauge value and redraw only the steps that changed.
 * @param gauge Gauge set up with dgx_gauge_setup().
 * @param value New value (clamped to [min_value, max_value]).
 */
void dgx_gauge_set_value(dgx_gauge_t *gauge, int value);

/**
 * @brief Redraw the entire gauge (all steps and background).
 * @param gauge Gauge set up with dgx_gauge_setup().
 */
void dgx_gauge_redraw(dgx_gauge_t *gauge);
#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif
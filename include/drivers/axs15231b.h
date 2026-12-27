#pragma once
/*
 * axs15231b.h
 *
 *  The AXS15231B: IPS panels on QSPI with the touch controller in the same
 *  chip. The screen keeps its picture in memory, as the monochrome displays
 *  do, because the controller takes only windows of whole blocks of 4x4
 *  pixels; without it the picture goes by bands.
 */

#include <stdbool.h>
#include <stdint.h>

#include "bus/dgx_bus_protocols.h"
#include "dgx_screen.h"
#include "driver/gpio.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/** AXS15231B panels. */
typedef enum dgx_axs15231b_resolution_t {
    DGX_AXS15231B_320X480 = 1, /**< Guition JC3248W535, 3.5", portrait */
} dgx_axs15231b_resolution_t;

/**
 * @brief Create an AXS15231B screen on a bus of dgx_qspi_init().
 *
 * The screen is a 16-bit virtual screen of the size of the panel, 300 KB for
 * 320x480, taken from the heap: PSRAM on a board that has it. Every drawing
 * call goes into it, and what changed is sent to the panel at the end of the
 * call, or of a batch (dgx_screen_batch_begin()), widened to whole blocks of
 * 4x4 pixels of the panel: the controller stores its picture by such blocks,
 * and a window that cuts one spoils the rest of it.
 *
 * The controller does not swap its axes on QSPI, so the driver lays the
 * picture onto the panel itself as it sends it, in all eight orientations.
 * dgx_screen_orientation() turns the picture in memory and sends nothing: the
 * panel keeps what it shows, as on other displays. A turn that swaps the axes
 * takes as much memory again as the picture for a moment.
 *
 * @param bus        Bus returned by dgx_qspi_init().
 * @param rst        Reset GPIO, GPIO_NUM_NC for none (the Guition JC3248W535 has none).
 * @param backlight  Backlight GPIO, high for on, GPIO_NUM_NC for none: GPIO 1 on the Guition JC3248W535.
 * @param color_bits 16, the one depth it takes.
 * @param cbo        Color order: DgxScreenRGB on the Guition JC3248W535.
 * @param resolution The panel (see dgx_axs15231b_resolution_t).
 * @return The screen, or NULL for another depth, an unknown resolution or no memory. Free with dgx_screen_destroy().
 */
dgx_screen_t *dgx_axs15231b_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo,
                                 dgx_axs15231b_resolution_t resolution);

/**
 * @brief Choices of dgx_axs15231b_init_with(); zero for each is the default.
 */
typedef struct dgx_axs15231b_options_t {
    /**
     * Keep no copy of the screen, and take no PSRAM: 300 KB less for 320x480.
     * The picture then goes to the panel by bands only, see dgx_bands.h:
     * after dgx_bands_start() the program draws what has changed piece by
     * piece. Drawing on the screen itself does nothing, and the log says so
     * once. The calls that control the display work as with the copy; after
     * dgx_screen_orientation() the glass keeps what it shows: mark the whole
     * screen and draw it. On a screen that is not upright the processor lays
     * each piece as the panel takes it before it is sent.
     *
     * Takes a bus of dgx_qspi_init_with() whose transfers hold 16 rows, and
     * not one with commands_at_init_hz.
     */
    bool       no_copy;
    /**
     * With @c no_copy: send in step with the scan of the panel. The TE line,
     * @c te, tells when a scan starts, and a frame that is drawn and sent in
     * time is shown whole by one scan, whichever way the screen is turned.
     */
    bool       tear_free;
    gpio_num_t te; /**< The TE line, for @c tear_free; GPIO 38 on the Guition JC3248W535. */
} dgx_axs15231b_options_t;

/**
 * @brief dgx_axs15231b_init() with choices of the program.
 * @param options NULL for the defaults, as dgx_axs15231b_init().
 * @return The screen, or NULL as dgx_axs15231b_init(), for @c tear_free without @c no_copy, when the TE line cannot be listened to, and for a bus
 *         @c no_copy does not take.
 */
dgx_screen_t *dgx_axs15231b_init_with(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo,
                                      dgx_axs15231b_resolution_t resolution, const dgx_axs15231b_options_t *options);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

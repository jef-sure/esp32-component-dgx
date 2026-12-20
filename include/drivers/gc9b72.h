#pragma once
/*
 * gc9b72.h
 *
 *  The GC9B72: round 360x360 panels on SPI. The panel fills the controller
 *  memory.
 */

#include <stdint.h>

#include "bus/dgx_bus_protocols.h"
#include "dgx_screen.h"
#include "driver/gpio.h"
#include "drivers/dgx_panel.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/**
 * @brief Create a GC9B72 round 360x360 panel screen on top of a bus.
 *
 * The backlight stays off until the screen is cleared to black.
 *
 * @param bus        Bus backend returned by dgx_spi_init().
 * @param rst        Reset GPIO (use GPIO_NUM_NC if the panel has no reset line).
 * @param backlight  Backlight GPIO, high for on (use GPIO_NUM_NC if the panel has no backlight control). It is on once the
 *                   panel is set up; dgx_screen_backlight() turns it off and on.
 * @param color_bits Pixel depth in bits: 16 for RGB565, the usual one, or 18 for RGB666.
 * @param cbo        Color channel order (DgxScreenRGB or DgxScreenBGR).
 * @return Newly allocated screen, or NULL on failure or another depth. Free with dgx_screen_destroy().
 */
dgx_screen_t *dgx_gc9b72_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo);

/**
 * @brief The panel dgx_gc9b72_init() builds its screen from. A module with another panel passes a copy of it, with its
 * own init table, to dgx_panel_init().
 */
extern const dgx_panel_t dgx_panel_gc9b72;

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

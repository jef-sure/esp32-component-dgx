#pragma once
/*
 * gc9107.h
 *
 *  The GC9107: small panels on SPI, such as the 0.85" 128x128 one of the
 *  M5Stack AtomS3. The memory of the controller is 128x160.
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
 * @brief Create a GC9107 panel screen of 128x128 on top of a bus.
 *
 * The panel is that of the AtomS3: it lies 32 rows down in the 128x160
 * memory of the controller. A module whose panel lies elsewhere or has
 * another size passes a copy of dgx_panel_gc9107 to dgx_panel_init().
 *
 * The backlight stays off until the screen is cleared to black.
 *
 * @param bus        Bus backend returned by dgx_spi_init() or dgx_p8_init().
 * @param rst        Reset GPIO (use GPIO_NUM_NC if the panel has no reset line).
 * @param backlight  Backlight GPIO, high for on (use GPIO_NUM_NC if the panel has no backlight control). It is on once the
 *                   panel is set up; dgx_screen_backlight() turns it off and on.
 * @param color_bits Pixel depth in bits: 16 for RGB565, the usual one, or 18 for RGB666.
 * @param cbo        Color channel order (DgxScreenRGB or DgxScreenBGR). The panels of this controller show red as red with
 *                   its BGR bit set, so DgxScreenRGB sets that bit, as on the ILI9341.
 * @return Newly allocated screen, or NULL on failure or another depth. Free with dgx_screen_destroy().
 */
dgx_screen_t *dgx_gc9107_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo);

/**
 * @brief The panel dgx_gc9107_init() makes its screen of: a copy of it with what a module has otherwise goes to dgx_panel_init().
 */
extern const dgx_panel_t dgx_panel_gc9107;

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

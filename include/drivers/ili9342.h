#pragma once
/*
 * ili9342.h
 *
 *  The ILI9342C and the ILI9342E: 320x240 panels that are landscape by
 *  themselves, such as those of the M5Stack CoreS3 and CoreS3-SE. The panel
 *  fills the memory of the controller. The two take the same drawing
 *  commands and different ones for their power and gamma.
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
 * @brief Create an ILI9342C panel screen, 320x240 in landscape, on top of a bus.
 *
 * The colors are inverted by the controller, as IPS panels need it. A
 * module whose colors come out as their opposites passes a copy of
 * dgx_panel_ili9342c with a table without INVON to dgx_panel_init().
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
dgx_screen_t *dgx_ili9342c_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo);

/**
 * @brief The same for an ILI9342E, which a table of the ILI9342C does not set up.
 */
dgx_screen_t *dgx_ili9342e_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo);

/**
 * @brief The panels the two functions make their screens of: a copy of one with what a module has otherwise goes to
 * dgx_panel_init().
 */
extern const dgx_panel_t dgx_panel_ili9342c;
extern const dgx_panel_t dgx_panel_ili9342e;

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

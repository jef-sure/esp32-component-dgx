#pragma once
#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

#include "bus/dgx_bus_protocols.h"
#include "drivers/dgx_panel.h"
#include "dgx_screen.h"
#include "driver/gpio.h"

/**
 * @brief Create an NV3041A panel screen, 480x272, on top of a QSPI bus.
 *
 * The panel starts upright in landscape, 480 pixels across.
 *
 * @param bus        Bus backend returned by dgx_qspi_init() or dgx_qspi_init_on_bus().
 * @param rst        Reset GPIO (use GPIO_NUM_NC if the panel has no reset line: it is reset by a command then).
 * @param backlight  Backlight GPIO (use GPIO_NUM_NC if the panel has no backlight control).
 * @param color_bits Pixel depth in bits: 16 (RGB565) or 18 (RGB666). At 18 a frame takes 1.5 times as long on the wire.
 * @param cbo        Color channel order (DgxScreenRGB or DgxScreenBGR). If red and blue are exchanged on a module, pass the other value.
 * @return Newly allocated screen, or NULL on failure. Free with dgx_screen_destroy().
 */
dgx_screen_t *dgx_nv3041a_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo);

/**
 * @brief The panel dgx_nv3041a_init() makes its screen of: a copy of it with what a module has otherwise goes to dgx_panel_init().
 */
extern const dgx_panel_t dgx_panel_nv3041a;

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

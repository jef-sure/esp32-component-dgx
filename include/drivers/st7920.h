#pragma once
#include "dgx_screen.h"
#include "bus/dgx_bus_protocols.h"
#include "driver/gpio.h"
#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/**
 * @brief Create an ST7920 monochrome LCD screen on top of a bus.
 *
 * The driver renders into a color virtual screen and flushes it to the
 * controller, so CONFIG_DGX_ENABLE_VSCREEN must be enabled.
 *
 * The controller is driven by its serial protocol, a sync byte and two
 * nibbles for every byte, so the bus is an SPI one. Its chip select is high
 * while it listens: the bus is made by dgx_spi_init_with() with `cs_high` of
 * dgx_spi_options_t set. A panel with its CS tied high, alone on its lines,
 * takes every transfer; the bus gets GPIO_NUM_NC for the CS then. It gets
 * GPIO_NUM_NC for the D/C line as well, which the panel does not have.
 *
 * @param bus       Bus backend returned by dgx_spi_init_with().
 * @param rst       Reset GPIO (use GPIO_NUM_NC if the panel has no reset line).
 * @param backlight Backlight GPIO, high for on (use GPIO_NUM_NC if the module has no backlight control). It is on once the
 *                  panel is set up; dgx_screen_backlight() turns it off and on.
 * @return Newly allocated screen, or NULL on failure. Free with dgx_screen_destroy().
 */
dgx_screen_t* dgx_st7920_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif


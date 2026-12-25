#pragma once
#include "dgx_screen.h"
#include "bus/dgx_bus_protocols.h"
#include "driver/gpio.h"
#include "dgx_arch.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/*
 * The values begin at 256, a number no chip has a pin of: a call in the order of
 * before DGX 0.12, with the resolution second, is refused, not taken for a pin.
 */
typedef enum dgx_ssd1306_resolution_t {
    DGX_SSD1306_128X32 = 256,
    DGX_SSD1306_128X64,
    DGX_SSD1306_96X16,
    DGX_SSD1306_64X48,
    DGX_SSD1306_72X40,
} dgx_ssd1306_resolution_t;

/**
 * @brief Set the SSD1306 contrast/brightness.
 * @param scr      Screen created by dgx_ssd1306_init().
 * @param contrast Contrast value, 0 (dim) to 255 (bright).
 */
void dgx_ssd1306_contrast(dgx_screen_t *scr, uint8_t contrast);

/**
 * @brief Create an SSD1306 monochrome OLED screen on top of a bus (SPI or I2C).
 *
 * The driver keeps a 1-bit RAM page buffer; drawing updates RAM and is flushed
 * to the controller via the screen's update_screen function.
 *
 * @param bus        Bus backend returned by dgx_spi_init() or dgx_i2c_init().
 * @param rst        Reset GPIO (use GPIO_NUM_NC if the panel has no reset line).
 * @param resolution Panel geometry (see dgx_ssd1306_resolution_t).
 * @param ext_vcc    true if the panel is driven from an external VCC supply.
 * @return Newly allocated screen, or NULL on failure. Free with dgx_screen_destroy().
 */
dgx_screen_t *dgx_ssd1306_init(dgx_bus_protocols_t *bus, gpio_num_t rst, dgx_ssd1306_resolution_t resolution, bool ext_vcc);

#ifdef __cplusplus
// @formatter:off
    }
    // @formatter:on
#endif


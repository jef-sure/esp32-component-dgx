#pragma once
#include "dgx_screen.h"
#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

#include "bus/dgx_bus_protocols.h"
#include "bus/dgx_rgb_esp32.h"
#include "dgx_deprecated.h"
#include "driver/gpio.h"
#include "drivers/dgx_lcd_init.h"

/**
 * @brief The panel of a parallel RGB display: its size, its timing, the pixel clock its sheet allows and the commands that set it up.
 *
 * Many RGB panels take no commands: their controller (EK9716, ST7262, ILI6122
 * and the like) is set up by its pins on the panel, and a program sees only
 * the size and the timing. Others, with an ST7701S for one, wait for a table
 * of commands on three wires of their own before they show a picture. Either
 * way a panel is a description, and another panel is another description: a
 * program may have one of its own.
 */
typedef struct _dgx_rgb_panel_t {
    const char     *name;        /*!< the panel, as the log and the screen name it */
    dgx_rgb_video_t video;       /*!< size, timing and the levels of its lines */
    uint32_t        pclk_min_hz; /*!< the pixel clock its sheet allows; 0 when it is not known */
    uint32_t        pclk_max_hz;
    /*!
     * The commands that set the panel up, ended by an entry of 0xFF data
     * bytes, or NULL for a panel that takes none. They go before the picture,
     * on the wires of dgx_rgb_options_t::spi. The controller is one of the
     * MIPI display command set, and the table leaves it ready for the
     * commands of that set: dgx_screen_display() sends it 0x28 and 0x29.
     */
    const dgx_lcd_init_cmd_t *init;
} dgx_rgb_panel_t;

/**
 * @brief An EK9716 with an 800x480 panel: the 7-inch TN one of the Sunton ESP32-8048S070, JC8048B070N, in DE mode.
 *
 * The timing is that of the maker's demo; the sheet allows a pixel clock of
 * 29 to 38 MHz. The board holds 33, 60 frames a second.
 */
extern const dgx_rgb_panel_t dgx_rgb_panel_ek9716_800x480;

/**
 * @brief A JD9165 with a 1024x600 panel: the 7-inch one of the Guition JC1060F570C, an ESP32-S31.
 *
 * The timing is that of the maker's demo. A pixel clock of 44 MHz, 51
 * frames a second, is within the 41.4 to 67.2 MHz the sheet asks for.
 */
extern const dgx_rgb_panel_t dgx_rgb_panel_jd9165_1024x600;

/**
 * @brief An ST7701S with a 480x480 panel: the 2.1-inch round IPS one of the Elecrow CrowPanel 2.1 rotary display, P021B002.
 *
 * It takes commands: make the bus by dgx_rgb_init_with() with the three wires
 * of the SPI. The table and the timing are those of the maker's demo, and
 * they are of this panel: another 480x480 one with an ST7701S may want a
 * table of its own. The sheet allows a pixel clock of up to 30 MHz; 16 MHz
 * are 60 frames a second.
 */
extern const dgx_rgb_panel_t dgx_rgb_panel_st7701_480x480;

/** @deprecated Use dgx_rgb_panel_ek9716_800x480 */
extern const dgx_rgb_panel_t dgx_rgb_panel_jc8048b070n DGX_DEPRECATED("use dgx_rgb_panel_ek9716_800x480");
/** @deprecated Use dgx_rgb_panel_jd9165_1024x600 */
extern const dgx_rgb_panel_t dgx_rgb_panel_jc1060f570 DGX_DEPRECATED("use dgx_rgb_panel_jd9165_1024x600");

/** @brief How many frame buffers the display has. */
typedef enum {
    DgxRgbOneFrame  = 1, /*!< drawing shows at the next pass of the scan, and a moving picture may tear */
    DgxRgbTwoFrames = 2, /*!< a batch of drawing is shown whole at the start of a frame, for one more frame buffer in PSRAM */
} dgx_rgb_frames_t;

/**
 * @brief Create a screen of a panel on a parallel RGB bus.
 *
 * The frame buffers are in PSRAM, 750 KB each for 800x480; the screen is
 * black and the backlight on when it returns. When the pixel clock of the bus lies
 * outside what the sheet of the panel allows, the log says so once: many
 * boards run their panel below it, as fast as their PSRAM brings the pixels.
 *
 * @param bus        Bus from dgx_rgb_init().
 * @param panel      The panel, such as &dgx_rgb_panel_ek9716_800x480. One with commands needs a bus with the wires for them.
 * @param rst        Reset GPIO, low for reset (GPIO_NUM_NC when the panel has none, as on most RGB modules, or when the program resets it itself,
 *                   through a port expander for one, before this call).
 * @param backlight  Backlight GPIO, high for on (GPIO_NUM_NC when it is not under control). dgx_screen_backlight() turns it off and on.
 * @param color_bits 16: the bus has 16 data lines of RGB565.
 * @param cbo        Color channel order (DgxScreenRGB or DgxScreenBGR); BGR exchanges red and blue where pixels are put.
 * @param frames     DgxRgbOneFrame, or DgxRgbTwoFrames for a picture shown whole.
 * @return Newly allocated screen, or NULL on failure. Free with dgx_screen_destroy().
 */
dgx_screen_t *dgx_rgb_panel_init(dgx_bus_protocols_t *bus, const dgx_rgb_panel_t *panel, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits,
                                 dgx_color_order_t cbo, dgx_rgb_frames_t frames);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

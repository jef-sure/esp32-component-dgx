#pragma once
/*
 * dgx_panel.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  A panel of the MIPI display command set behind a bus with a window (SPI,
 *  QSPI, 8-bit parallel), made from a description of it: its glass, the
 *  memory of its controller around the glass, the depths and their pixel
 *  formats, the access control of the upright picture, the reset and the
 *  commands that start it. The drivers of DGX for such panels are
 *  descriptions of this kind with their functions of old; a program makes a
 *  screen of a module of its own from a copy of one with what its module has
 *  otherwise: another size of glass and where it lies, another table of
 *  commands from the maker of the module.
 */

#include <stdbool.h>
#include <stdint.h>

#include "bus/dgx_bus_protocols.h"
#include "dgx_screen.h"
#include "dgx_screen_with_bus.h"
#include "driver/gpio.h"
#include "drivers/dgx_lcd_init.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Both bounds of the window are sent every time, also one that has not changed: the GC9A01 does not work with one left out. */
#define DGX_PANEL_BOTH_BOUNDS 0x01u
/**
 * The panel shows noise until its memory is written: the backlight is off from
 * the start, the screen is filled with black after the commands of `init`,
 * then the commands of `on` go and the backlight comes on.
 */
#define DGX_PANEL_CLEAR_FIRST 0x02u
/**
 * With the columns split into pairs, 0 and 1, 2 and 3 and so on, a window
 * one row high whose pixels fall into exactly three pairs (5 pixels from any
 * column, 4 from an odd one, 6 from an even one) goes as two windows, of one pair and of two: the GC9B72 writes
 * such a window wrong when it comes on the row below the window before it.
 */
#define DGX_PANEL_SPLIT_THREE_PAIRS 0x04u

/**
 * Depths for `depths` of dgx_panel_t, for a panel one of whose pixel formats
 * has the COLMOD 0, as RGB666 of the NV3041A.
 */
#define DGX_PANEL_DEPTH_12 0x01u
#define DGX_PANEL_DEPTH_16 0x02u
#define DGX_PANEL_DEPTH_18 0x04u
#define DGX_PANEL_DEPTH_24 0x08u

/**
 * @brief What a panel is, for dgx_panel_init(). It is kept by its pointer: a description that lives as long as the screen.
 *
 * The glass is width by height pixels upright and lies at x_offset, y_offset
 * of the memory of the controller, which is memory_width by memory_height
 * pixels, or the size of the glass where these are 0. Turned or mirrored,
 * the window lies where the glass is in the memory then: a glass of 240 rows
 * at the top of 320 is at the bottom of them when the rows go up.
 */
typedef struct dgx_panel_t {
    const char *name;                     /**< The name of the screen. */
    uint16_t    width, height;            /**< The glass upright, in pixels. */
    uint16_t    memory_width;             /**< Columns of the memory of the controller, 0 for as many as the glass has. */
    uint16_t    memory_height;            /**< Rows of it, 0 for as many as the glass has. */
    uint16_t    x_offset, y_offset;       /**< Where the glass begins in that memory, upright. */
    uint8_t     colmod[4];                /**< COLMOD for 12, 16, 18 and 24 bits a pixel; 0 for a depth that is not set up, where `depths` is 0. */
    uint8_t     depths;                   /**< The depths set up, DGX_PANEL_DEPTH_*; 0 for those with a COLMOD that is not 0. */
    uint8_t     madctl;                   /**< MADCTL of the upright picture with the colors in RGB order; MX, MY, MV and BGR are turned on it. */
    uint8_t     reset_high_ms;            /**< The reset line high so long first; 0 to begin with it low. */
    uint8_t     reset_low_ms;             /**< Then low so long. */
    uint8_t     reset_after_ms;           /**< And high again, waited for so long. */
    uint8_t     flags;                    /**< DGX_PANEL_BOTH_BOUNDS, DGX_PANEL_CLEAR_FIRST, DGX_PANEL_SPLIT_THREE_PAIRS. */
    uint16_t    scroll_lines;             /**< Rows of memory the vertical scroll of the panel goes along; 0 for a panel not scrolled so. */
    uint8_t     scroll_area_cmd;          /**< The command that sets the scrolled area, VSCRDEF. */
    uint8_t     scroll_start_cmd;         /**< The command that sets its first row, VSCRSADD. */
    const dgx_lcd_init_cmd_t *init;       /**< The commands after the reset; MADCTL and COLMOD in it take dgx_panel_adj_madctl() and dgx_panel_adj_colmod(). */
    const dgx_lcd_init_cmd_t *on;         /**< With DGX_PANEL_CLEAR_FIRST, the commands once the screen is black; NULL for none. */
} dgx_panel_t;

/**
 * @brief A screen of a panel on a bus.
 * @param bus        The bus of the panel.
 * @param panel      Its description, kept by the pointer.
 * @param rst        The reset line, GPIO_NUM_NC for none.
 * @param backlight  The backlight line, GPIO_NUM_NC for none.
 * @param color_bits 12, 16, 18 or 24, as `panel` sets it up. The panels of DGX on SPI, QSPI and the
 *                   parallel bus have none for 24: their controllers take 24 bits only over RGB and DSI.
 * @param cbo        The order of the colors.
 * @return The screen, or NULL for a depth the panel does not take or without memory.
 */
dgx_screen_t *dgx_panel_init(dgx_bus_protocols_t *bus, const dgx_panel_t *panel, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits,
                             dgx_color_order_t cbo);

/**
 * @brief How the screen lies on the panel, by MADCTL; the window follows the glass in the memory of the controller.
 * @deprecated Use dgx_screen_orientation().
 */
DGX_DEPRECATED("use dgx_screen_orientation()")
void dgx_panel_orientation(dgx_screen_t *scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy);

/**
 * @brief The backlight on or off; ESP_ERR_NOT_SUPPORTED for a screen made without its line.
 * @deprecated Use dgx_screen_backlight().
 */
DGX_DEPRECATED("use dgx_screen_backlight()")
esp_err_t dgx_panel_backlight(dgx_screen_t *scr, bool on);

/** @brief For MADCTL in the commands of `init`: the upright picture of the panel in the order of colors of the screen. */
uint8_t *dgx_panel_adj_madctl(dgx_screen_with_bus_t *scr, const struct _dgx_lcd_init_cmd_t *init_cmd);

/** @brief For COLMOD in the commands of `init`: the pixel format of the depth of the screen. */
uint8_t *dgx_panel_adj_colmod(dgx_screen_with_bus_t *scr, const struct _dgx_lcd_init_cmd_t *init_cmd);

#ifdef __cplusplus
}
#endif

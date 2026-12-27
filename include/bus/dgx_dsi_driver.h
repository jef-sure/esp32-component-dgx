#pragma once
/*
 * dgx_dsi_driver.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  What a driver of a panel on the bus of dgx_dsi_init() is written with.
 *
 *  For drivers: what is here is not kept stable between versions as the calls
 *  of a program are.
 */
#include <stdbool.h>
#include <stdint.h>

#include "bus/dgx_dsi_esp32.h"
#include "dgx_screen.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/** @brief The picture a display takes: its size and the timing of a frame. */
typedef struct dgx_dsi_video_t {
    uint16_t width;             /*!< pixels in a row of the panel */
    uint16_t height;            /*!< rows of the panel */
    uint32_t pixel_clock_khz;   /*!< pixel clock in kHz */
    uint16_t hsync_pulse_width; /*!< horizontal sync, in pixels */
    uint16_t hsync_back_porch;
    uint16_t hsync_front_porch;
    uint16_t vsync_pulse_width; /*!< vertical sync, in rows */
    uint16_t vsync_back_porch;
    uint16_t vsync_front_porch;
} dgx_dsi_video_t;

/**
 * @brief Make the frame buffer of a display; it is black and not shown yet.
 *
 * Called by a panel driver once, before it sends its commands.
 *
 * @param bus        Bus from dgx_dsi_init().
 * @param video      Size and timing of the picture.
 * @param color_bits 16 or 24.
 * @param swap_rb    The display takes red and blue the other way round.
 * @param frames     The way to update the display the program asked its constructor for.
 * @return ESP_OK; ESP_ERR_INVALID_STATE for a bus that has a display, ESP_ERR_INVALID_ARG for a depth or a way to update it
 *         does not know, or the error of esp_lcd.
 */
esp_err_t dgx_dsi_video_setup(dgx_bus_protocols_t *bus, const dgx_dsi_video_t *video, uint8_t color_bits, bool swap_rb, dgx_dsi_frames_t frames);

/**
 * @brief Start sending the frame buffer to the display, after its commands.
 * @return ESP_OK; ESP_ERR_INVALID_STATE before dgx_dsi_video_setup(), or the error of esp_lcd: what
 *         dgx_dsi_video_setup() made is let go then, and the bus takes a display again.
 */
esp_err_t dgx_dsi_video_start(dgx_bus_protocols_t *bus);

/**
 * @brief Set how the screen lies on the panel, as the MX, MY and MV bits of a display controller do.
 *
 * It is done by the bus where pixels are put, so it works with any display.
 * What the frame buffer holds stays as it is. The window becomes the whole
 * screen.
 *
 * @param mirror_x Columns of the panel are counted from the right.
 * @param mirror_y Rows of the panel are counted from the bottom.
 * @param swap_xy  x of the screen runs along the rows of the panel.
 */
void dgx_dsi_orientation(dgx_bus_protocols_t *bus, bool mirror_x, bool mirror_y, bool swap_xy);

/**
 * @brief Give a screen on this bus its drawing functions; called by a panel driver last, when the display is set up.
 *
 * The functions are those of any display behind a bus, but a pixel and a
 * rectangle are put straight into the frame buffer and a pixel is read
 * back from it, as a virtual screen does with its memory. update_screen()
 * brings out what was drawn, see dgx_dsi_show().
 *
 * @param scr A dgx_screen_with_bus_t whose bus is this one, with the size and the color depth set.
 */
void dgx_dsi_screen_functions(dgx_screen_t *scr);

struct dgx_bands_way_t;
/**
 * @brief dgx_screen_control_t.bands of a display on this bus.
 *
 * With one frame buffer the pieces of dgx_bands.h go into it behind the
 * scan; with two they go as any picture does.
 */
void dgx_dsi_bands(dgx_screen_t *scr, struct dgx_bands_way_t *way);

/** @brief Number of data lanes the bus was made with. */
uint8_t dgx_dsi_data_lanes(dgx_bus_protocols_t *bus);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

#pragma once
/*
 * dgx_rgb_driver.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  What a driver of a panel on the bus of dgx_rgb_init() is written with.
 *
 *  For drivers: what is here is not kept stable between versions as the calls
 *  of a program are.
 */
#include <stdbool.h>
#include <stdint.h>

#include "bus/dgx_rgb_esp32.h"
#include "dgx_screen.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/**
 * @brief Make the frame buffers of a display and start sending them; they are black.
 *
 * Called by a panel driver once.
 *
 * @param bus     Bus from dgx_rgb_init().
 * @param video   Size and timing of the picture.
 * @param swap_rb The panel takes red and blue the other way round.
 * @param frames  1, or 2: drawing goes into the one the panel is not sent, and a batch is shown whole.
 * @return ESP_OK; ESP_ERR_INVALID_STATE for a bus that has a display, ESP_ERR_INVALID_ARG for a number of frames other than
 *         1 and 2, ESP_ERR_NO_MEM, or the error of esp_lcd; after the last two the bus takes a display again.
 */
esp_err_t dgx_rgb_video_setup(dgx_bus_protocols_t *bus, const dgx_rgb_video_t *video, bool swap_rb, uint8_t frames);

/** @brief The wires of the commands as a bus, for dgx_lcd_init() and commands of a panel; NULL when the program gave none. */
dgx_bus_protocols_t *dgx_rgb_spi_bus(dgx_bus_protocols_t *bus);

/** @brief The pixel clock the bus was made with. */
uint32_t dgx_rgb_pixel_clock(dgx_bus_protocols_t *bus);

/**
 * @brief Set how the screen lies on the panel, as the MX, MY and MV bits of a display controller do.
 *
 * It is done by the bus where pixels are put. What the frame buffer holds
 * stays as it is. The window becomes the whole screen.
 */
void dgx_rgb_orientation(dgx_bus_protocols_t *bus, bool mirror_x, bool mirror_y, bool swap_xy);

/** @brief The pixel clocks the sheet of the panel allows, for dgx_rgb_bench() to start from. */
void dgx_rgb_clock_range(dgx_bus_protocols_t *bus, uint32_t min_hz, uint32_t max_hz);

/** @brief Give a screen on this bus the drawing functions of a screen whose pixels are memory. */
void dgx_rgb_screen_functions(dgx_screen_t *scr);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

#pragma once
/*
 * dgx_host_screen.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  Displays on the computer: windows of SDL2 that show the glass of a panel,
 *  for writing an effect without flashing a board. The panel is a
 *  panel of the MIPI display command set behind a bus with a window, as the
 *  ILI9341 of the CYD is: the screen is made by dgx_panel_init(), and what is
 *  drawn on it goes the way it goes on the board, through the window, the
 *  buffer of the bus and its pieces. The bus puts the pixels into the glass
 *  in place of a wire.
 *
 *  What the computer does not tell: how long the drawing takes on the chip.
 *  What it tells instead, in the title of a window and when the program
 *  ends: how long the bytes sent would take on the wire of the board, from
 *  one wait of the program to the next, and how much memory the program and
 *  DGX hold. See "An effect on the computer" in README.md and
 *  docs/host-window-en.md.
 *
 *  Built with host/dgx_host.mk, its group DGX_HOST_WINDOW, or by ESP-IDF
 *  for its linux target, never for a chip. A program tells the builds apart
 *  by DGX_HOST_WINDOW.
 */

#include <stdbool.h>
#include <stdint.h>

#include "dgx_screen.h"
/* What a person does to the window; from 1.0 on a program that reads it includes this header itself. */
#include "dgx_host_input.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief The board the host screen stands for, as far as its bus goes, and how it is held. */
typedef struct {
    /** The clock the bus of the board runs at, as spi_device_get_actual_freq() tells it there; 0 for 40 MHz, as on the CYD. */
    uint32_t    bus_hz;
    uint8_t     bus_lines;   /**< The data lines it sends pixels over: 1 for SPI, 4 for QSPI; 0 for 1. */
    const char *title;       /**< The title of the window; NULL for "DGX", "DGX 2" for the second one and so on. */
    uint32_t    buffer_max;  /**< As dgx_spi_options_t::buffer_max: the longest buffer of the bus; 0 for no limit. */
    /** What a transfer by the registers of the host costs above its bits, in us; 0 for 0.75, as on the CYD; below 0 for nothing. */
    float       transfer_us;
    /** What a piece of pixels by DMA costs to start, in us; 0 for 25, DGX_SPI_PIECE_COST_US; below 0 for nothing. */
    float       piece_us;
    /** The glass turned clockwise as the board is held, in degrees: 0, 90, 180 or 270. */
    uint16_t    turn;
    /**
     * The display of the board is on no bus the window stands for, as one on
     * MIPI-DSI is: the window counts no time on a wire, and the fields of the
     * bus above mean nothing. It stands for such a display in the rest too:
     * it takes 24 bits as well, and its screen is read, dgx_get_pixel() and
     * dgx_screen_is_readable(), as the frame buffer of a DSI display is; soft
     * text and soft edges are mixed with what it shows.
     */
    bool        no_bus;
} dgx_host_screen_options_t;

/**
 * @brief The screen of a window on the computer, its glass width by height pixels.
 *
 * Every call makes a window of its own, with a bus of its own: a program for
 * a board with two displays has two windows. The windows are shown from the
 * first wait of the program on, vTaskDelay() or dgx_delay(), or once no
 * window has been made for 50 ms, and in its waits and while pixels go after
 * that; those made before are put side by side, each glass the same whole
 * number of times as large, and may be stretched. The panel scrolls itself
 * along the rows of the glass upright, as the ILI9341 does. Each window
 * counts what its own bus sends: two displays on one SPI host of the board
 * share its wire, and their times add up there. A closed window ends the
 * program. dgx_bus_dispose(&bus) of the screen's bus closes the window.
 *
 * @param width,height The glass, upright; dgx_screen_orientation() turns the screen on it as on a board.
 * @param color_bits   16 or 18, as a panel on SPI takes them; with no_bus 24 too.
 * @param options      NULL for the CYD: SPI at 40 MHz.
 * @return The screen, or NULL when there is no window.
 */
dgx_screen_t *dgx_host_screen_init(int width, int height, uint8_t color_bits, const dgx_host_screen_options_t *options);

#ifdef __cplusplus
}
#endif

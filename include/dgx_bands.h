#pragma once
/*
 * dgx_bands.h
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

#include "dgx_screen.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/**
 * @file
 * @brief A picture drawn and sent by bands: in pieces, each in a small buffer in internal memory.
 *
 * For a program that can draw any part of its picture anew, one with a tree
 * of widgets or a list of figures. It says what has changed and is handed
 * the pieces of it one by one; each is drawn whole out of sight, so nothing
 * flickers and no second picture is kept. The calls are the same for every
 * color display of 16 or 24 bits, and what they give depends on it:
 *
 * - a CO5300 made with no_copy keeps no copy of its screen, which takes
 *   434 KB for 466x466. With its TE line a frame goes out so that one scan
 *   of the panel shows all of it and the scan before none of it, as long as
 *   it can be sent between the two: about 1 ms a band for a whole screen of
 *   30 bands at 60 Hz. A frame that takes longer is sent as its pieces are
 *   ready, and is seen coming;
 * - an AXS15231B made with no_copy does the same without the 300 KB of its
 *   320x480 screen; at 40 MHz a whole screen takes a little longer on the
 *   wire than a scan, 57 frames a second at the most;
 * - a DSI display with one frame buffer, and an RGB one on every chip but an
 *   ESP32-S31, gets each piece right behind the scan, so that one scan shows
 *   all of a frame that is drawn and copied in less than the time of two;
 * - a DSI or RGB display with two frame buffers shows every frame whole,
 *   however long it takes to draw;
 * - any other display gets the pieces one after another, as they are ready.
 *
 * @code
 *     dgx_bands_start(scr);
 *
 *     move_things(dgx_bands_shown_us(scr));         // to where they are when the frame is seen
 *     dgx_bands_mark(scr, x, y, w, h);              // for every place that has changed
 *     if (dgx_bands_begin(scr)) {
 *         dgx_band_t band;
 *         while (dgx_bands_next(scr, &band)) {
 *             dgx_fill_rectangle(band.scr, 0, 0, band.w, band.h, background);
 *             draw_picture(band.scr, -band.x, -band.y); // the whole picture, shifted: what lies past the piece is cut off
 *         }
 *     }
 * @endcode
 *
 * Every piece is drawn whole: it comes with whatever was in its buffer. A
 * piece is a rectangle of the size and place the display takes best, in any
 * order, wider and higher than what was marked: on most a part of 16 rows,
 * on a CO5300 or an AXS15231B made with no_copy and turned on its side a
 * part of 16 columns.
 *
 * The overlay layer of the screen (dgx_overlay.h) is mixed into the pieces,
 * and where it has changed is drawn anew with no mark: dgx_bands_begin()
 * takes its changed area, dgx_overlay_take_dirty() is not called.
 *
 * The pieces of a frame are one batch of the display, see
 * dgx_screen_batch_begin(). On a display that keeps its picture a program may
 * draw on the screen itself too, between two frames: not from
 * dgx_bands_begin() to the last dgx_bands_next().
 */

/** @brief A piece of the picture to draw. */
typedef struct dgx_band_t
{
    dgx_screen_t *scr; /**< Where to draw it: a virtual screen of w by h pixels, with the depth and the color order of the display, good until the
                            next dgx_bands_next(). */
    int x, y;          /**< The place of its upper left pixel on the display. */
    int w, h;          /**< Its size. */
} dgx_band_t;

/**
 * @brief Make a display ready to be sent by bands: take the memory for the pieces.
 *
 * Internal DMA memory of 16 rows of the longer side of the screen for each
 * buffer: one; two where the bus sends one piece while the next is drawn, on
 * SPI and QSPI, 20 KB for 320x240; three on a screen made with no_copy, 45 KB
 * for a CO5300 of 466x466 and 30 KB for an AXS15231B, whose bands always lie
 * along its shorter side, those of them that fit in the buffer of the bus
 * taken from there. Three on a DSI display with one frame buffer too, 77 KB
 * for 480x800 of 16 bits: a piece is copied while the next is drawn. Where
 * there is no room for three it goes with fewer, and frames take longer. A
 * second call does nothing.
 *
 * @return ESP_OK; ESP_ERR_NOT_SUPPORTED for a depth other than 16 and 24 bits or a side longer than 2048 pixels;
 *         ESP_ERR_NO_MEM, also when a side of the screen is odd and its panel takes only pairs of columns and rows.
 */
esp_err_t dgx_bands_start(dgx_screen_t *scr);

/** @brief Give the memory back, once the last piece is out. dgx_screen_destroy() does it too. */
void dgx_bands_stop(dgx_screen_t *scr);

/**
 * @brief Tell that a rectangle of the picture has changed; any number of them before a frame.
 *
 * What of it lies on the screen goes with the next frame. Rectangles side by
 * side in a band are drawn apart when at least 48 pixels lie between them, up
 * to four in a band. dgx_screen_orientation() forgets the marks: the program
 * marks the whole screen after it. Between dgx_bands_begin() and the last
 * dgx_bands_next() nothing is marked.
 *
 * @return ESP_OK, or ESP_ERR_INVALID_STATE before dgx_bands_start().
 */
esp_err_t dgx_bands_mark(dgx_screen_t *scr, int x, int y, int w, int h);

/** @brief Begin a frame of what has been marked; false when nothing has, and before dgx_bands_start(). */
bool dgx_bands_begin(dgx_screen_t *scr);

/**
 * @brief Send the piece given before, now drawn, and give the next one.
 *
 * Returns at once when a buffer is free, and otherwise waits for one. The
 * last pieces may still be on their way when it has returned false:
 * dgx_screen_wait() waits for them.
 *
 * @param band Filled with the piece to draw.
 * @return false when the frame has no more: every piece has been given to the bus.
 */
bool dgx_bands_next(dgx_screen_t *scr, dgx_band_t *band);

/**
 * @brief The time to draw the next frame for, by esp_timer_get_time(): where the things that move are when it is seen.
 *
 * Ask before the marks of the frame. On a screen made with no_copy and
 * tear_free and on a DSI or RGB display with one frame buffer it is the start
 * of the scan that will show the frame, reckoned from how long the last one took, and the
 * frame is held to that scan. When frames take longer than a scan and some
 * are seen for two, the time is evened out over them, so that the steps of a
 * movement stay alike. On a display that does not tell where its scan is, it
 * is the time now. It never goes back.
 */
int64_t dgx_bands_shown_us(dgx_screen_t *scr);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

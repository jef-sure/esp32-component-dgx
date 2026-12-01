#pragma once
/*
 * dgx_jpeg.h: a JPEG picture drawn on a screen.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * DGX has no decoder of its own: it takes the one the program has. Any of them is enough, and of several the fastest
 * that takes the picture is used:
 *
 * - the JPEG decoder of an ESP32-P4, which is always there: baseline pictures whose sides are divisible by 8, not made
 *   smaller. The picture is decoded whole, into a buffer in PSRAM. Its colors are those of video: what it makes of the
 *   brightness takes 16 for black and 235 for white, where a JPEG has 0 and 255, so a picture comes out with more
 *   contrast, and its darkest and lightest places are black and white. DGX_VSCREEN_EXACT asks for another decoder.
 * - the component espressif/esp_new_jpeg, written for the vector instructions of an ESP32-S3: by strips of 8 or 16 rows
 *   where both sides are divisible by 8, whole into a buffer otherwise.
 * - the component espressif/esp_jpeg, whose decoder, TJpgDec, takes pictures of any size by blocks of 8 to 16 pixels, with
 *   the least memory, and makes them smaller as it goes.
 *
 *     idf.py add-dependency "espressif/esp_jpeg"
 *
 * A program with none of them, on a chip without a decoder, has no dgx_jpeg_draw(): the linker tells so. Progressive
 * pictures are refused by all of them.
 */
#include <stddef.h>
#include <stdint.h>

#include "dgx_screen.h"
#include "dgx_vscreen.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/**
 * @brief The next bytes of a JPEG that is not in memory: of a file on a card, of a connection.
 * @param arg What dgx_jpeg_t::arg is.
 * @param to  Where the bytes go; NULL to skip them.
 * @param len How many are wanted.
 * @return How many came, at least one; 0 at the end.
 */
typedef size_t (*dgx_jpeg_read_func_t)(void *arg, void *to, size_t len);

/**
 * @brief A JPEG picture, in memory or read piece by piece. Zero is the default of every member.
 */
typedef struct dgx_jpeg_t {
    const void *data; /**< The bytes of the picture, embedded, received or loaded; NULL with @c read. */
    size_t      size; /**< Their number. With @c read it is wanted only where the decoder takes whole files: without esp_jpeg. */
    /**
     * Reads the picture piece by piece. With esp_jpeg the file is never whole in memory; another decoder gets it loaded
     * into a buffer of @c size bytes first.
     */
    dgx_jpeg_read_func_t read;
    void                *arg;    /**< For @c read. */
    uint8_t              reduce; /**< The picture made 1, 2, 4 or 8 times smaller as it is decoded; 0 is the same as 1. */
} dgx_jpeg_t;

/**
 * @brief The size of a picture, from its header, as it is drawn: `reduce` counted in.
 *
 * A picture that is read is read up to its header, so its file is to be opened again, or rewound, to draw it.
 *
 * @return ESP_OK; ESP_ERR_INVALID_ARG for what is not a JPEG; ESP_ERR_NOT_SUPPORTED for one no decoder takes, as a
 *         progressive one, the size given all the same.
 */
esp_err_t dgx_jpeg_size(const dgx_jpeg_t *jpeg, int *width, int *height);

/**
 * @brief Draw a JPEG picture, its top left corner at (x, y).
 *
 * On any screen: a virtual one, a display behind a bus, a DSI or an RGB one. It is drawn in a batch, so a display that
 * shows its memory shows it when it is whole. On a display of 16 bits behind a bus a picture that lies inside the clip
 * goes there by pieces while the next ones are decoded, with no picture in memory. A 16-bit virtual screen in PSRAM
 * gets the picture straight from the decoder of an ESP32-P4 when its rows are those of the picture, as wide and from
 * its first column, the picture's sides are whole blocks of the JPEG (16 pixels, or 8 without chroma subsampling) and
 * the memory of the rows starts and ends on a line of the cache: heap_caps_aligned_calloc(128, ...) and
 * dgx_vscreen_from_array() make such a screen.
 *
 * The memory is taken for the time of the call: about 3.5 KB and two pieces of 1 KB with esp_jpeg; 9.5 KB and one or two
 * strips of the width of the picture with esp_new_jpeg; the whole picture, 2 or 3 bytes a pixel, with the decoder of an
 * ESP32-P4.
 *
 * @param scr   The screen.
 * @param x,y   Where the top left corner of the picture, larger and turned as the flags ask, goes.
 * @param jpeg  The picture.
 * @param flags DGX_VSCREEN_SCALE(n), DGX_VSCREEN_ORIENTED(turn), DGX_VSCREEN_ALPHA(a), DGX_VSCREEN_EXACT as
 *              dgx_vscreen_to_screen() takes them; 0 for the picture as it is. With DGX_VSCREEN_EXACT esp_jpeg decodes
 *              it, if the program has it, as the one whose colors are exact to a rounding. Not DGX_VSCREEN_SMOOTH, which
 *              looks at pixels that are not decoded yet, and not DGX_VSCREEN_TRANSPARENT.
 * @return ESP_OK; ESP_ERR_INVALID_ARG for what is not a JPEG or a flag it does not take; ESP_ERR_NOT_SUPPORTED for a
 *         picture no decoder of the program takes; ESP_ERR_NO_MEM; ESP_FAIL for one that is cut or spoiled: what has
 *         been decoded of it is drawn.
 */
esp_err_t dgx_jpeg_draw(dgx_screen_t *scr, int x, int y, const dgx_jpeg_t *jpeg, uint32_t flags);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

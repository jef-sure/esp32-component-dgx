#pragma once
/*
 * dgx_jpeg.h: a JPEG picture drawn on a screen.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * DGX decodes a picture itself, on every chip, with its own copy of TJpgDec, the Tiny JPEG Decompressor of ChaN
 * (src/jpeg/tjpgd.c): pictures of any size, grayscale as well, frames of MJPEG without Huffman tables, by blocks of 8 to
 * 16 pixels, with the least memory, made smaller as they are decoded; only the part of the picture the clip lets through
 * is decoded. On a chip of two processors a picture of 32 MCUs seen or more is decoded by both, see
 * CONFIG_DGX_JPEG_TWO_CORES. On an ESP32-S3 the IDCT and the colors of the pixels go by its vector instructions: the pixels are those of TJpgDec R0.03 within a step of RGB565, now and then one step off, and
 * DGX_VSCREEN_EXACT asks for the IDCT of R0.03, whose pixels are those of R0.03 to the bit, as on every other chip.
 * Two more decoders are taken before it, where they are there and take the picture; DGX depends on none:
 *
 * - the JPEG decoder of an ESP32-P4, which is always there: baseline pictures in memory whose sides are divisible by 8,
 *   not made smaller. The picture is decoded whole, into a buffer in PSRAM. Its colors are those of video: what it makes
 *   of the brightness takes 16 for black and 235 for white, where a JPEG has 0 and 255, so a picture comes out with more
 *   contrast, and its darkest and lightest places are black and white. DGX_VSCREEN_EXACT asks for TJpgDec.
 * - the component espressif/esp_new_jpeg, only with CONFIG_DGX_JPEG_ESP_NEW_JPEG: pictures in memory, by strips of 8
 *   or 16 rows where both sides are divisible by 8, whole into a buffer otherwise. TJpgDec of DGX is faster on an
 *   ESP32-S3, so it is off by default.
 *
 * Progressive pictures are refused by all of them. The calls need CONFIG_DGX_ENABLE_VSCREEN: the pieces of a picture
 * are virtual screens on their way to the screen, and without it the program does not link.
 */
#include <stddef.h>
#include <stdint.h>

#include "dgx_deprecated.h"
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
 *
 * With CONFIG_DGX_JPEG_TWO_CORES it is called by a task of DGX on the other processor, while the task that called
 * dgx_jpeg_draw() waits there: in a stack of 4 KB, and not at the same time as anything else of that call.
 *
 * @param user_data What dgx_jpeg_t::user_data is.
 * @param to  Where the bytes go; NULL to skip them.
 * @param len How many are wanted.
 * @return How many came, at least one; 0 at the end.
 */
typedef size_t (*dgx_jpeg_read_func_t)(void *user_data, void *to, size_t len);

/**
 * @brief A JPEG picture, in memory or read piece by piece. Zero is the default of every member.
 */
typedef struct dgx_jpeg_t {
    const void *data; /**< The bytes of the picture, embedded, received or loaded; NULL with @c read. */
    size_t      size; /**< Their number; not wanted with @c read. */
    /**
     * Reads the picture piece by piece: the file is never whole in memory, and TJpgDec decodes it, the one decoder that
     * takes a picture so.
     */
    dgx_jpeg_read_func_t read;
    union {
        void *user_data;                          /**< For @c read. */
        void *arg DGX_DEPRECATED("use user_data"); /**< The name of user_data in 0.12.20 and before. */
    };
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
 * shows its memory shows it when it is whole. On a display of 16 bits behind a bus a picture not made larger or turned
 * goes there by pieces while the next ones are decoded, with no picture in memory; with esp_new_jpeg only one that lies
 * inside the clip. TJpgDec writes a picture as it is, with no overlay layer over it, straight into the memory of a 16-bit
 * virtual screen or of a display that keeps its picture in memory. A 16-bit virtual screen in PSRAM
 * gets the picture straight from the decoder of an ESP32-P4 when its rows are those of the picture, as wide and from
 * its first column, the picture's sides are whole blocks of the JPEG (16 pixels, or 8 without chroma subsampling) and
 * the memory of the rows starts and ends on a line of the cache: heap_caps_aligned_calloc(128, ...) and
 * dgx_vscreen_from_array() make such a screen.
 *
 * The memory is taken for the time of the call: about 7.6 KB with TJpgDec, and two pieces of 1 KB where the picture does
 * not go straight into the memory of the screen, and 7 to 16 KB more of
 * internal RAM when it decodes on two processors, the stack of its task with it; 9.5 KB and one or two
 * strips of the width of the picture with esp_new_jpeg; the whole picture, 2 or 3 bytes a pixel, with the decoder of an
 * ESP32-P4.
 *
 * @param scr   The screen.
 * @param x,y   Where the top left corner of the picture, larger and turned as the flags ask, goes.
 * @param jpeg  The picture.
 * @param flags DGX_VSCREEN_SCALE(n), n whole, DGX_VSCREEN_ORIENTED(turn), DGX_VSCREEN_ALPHA(a), DGX_VSCREEN_EXACT as
 *              dgx_vscreen_to_screen() takes them; 0 for the picture as it is. With DGX_VSCREEN_EXACT TJpgDec decodes
 *              it, as the one whose colors are exact to a rounding, by the IDCT of R0.03 on an ESP32-S3 too. Not
 *              DGX_VSCREEN_SMOOTH, which
 *              looks at pixels that are not decoded yet, nor a scale of 1.5, which mixes them, and not
 *              DGX_VSCREEN_TRANSPARENT.
 * @return ESP_OK; ESP_ERR_INVALID_ARG for what is not a JPEG or a flag it does not take; ESP_ERR_NOT_SUPPORTED for a
 *         picture no decoder takes, a progressive one; ESP_ERR_NO_MEM; ESP_FAIL for one that is cut or spoiled: what has
 *         been decoded of it is drawn.
 */
esp_err_t dgx_jpeg_draw(dgx_screen_t *scr, int x, int y, const dgx_jpeg_t *jpeg, uint32_t flags);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

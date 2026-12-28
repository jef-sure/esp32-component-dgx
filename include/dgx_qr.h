#pragma once
/*
 * dgx_qr.h
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  QR codes: made of a text and drawn on a screen of any depth, as large as
 *  a rectangle takes, with the light margin a reader needs.
 */

#include <stdbool.h>

#include "dgx_screen.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/** The light modules around a code on every side, as the standard asks. */
#define DGX_QR_QUIET 4

/**
 * How much of a code may be spoiled and still be read. A higher level takes
 * more modules for the same text, so they come out smaller; a display does
 * not get dirty as paper does, and the lowest level is enough for it. It is
 * worth raising where something covers a part of the code, such as a logo.
 */
typedef enum
{
    DGX_QR_ECC_LOW,      /**< about 7% */
    DGX_QR_ECC_MEDIUM,   /**< about 15% */
    DGX_QR_ECC_QUARTILE, /**< about 25% */
    DGX_QR_ECC_HIGH      /**< about 30% */
} dgx_qr_ecc_t;

/** A QR code made by dgx_qr_create(). */
typedef struct dgx_qr_ dgx_qr_t;

/**
 * @brief Makes a QR code of a text and draws it.
 *
 * The same as dgx_qr_create() with DGX_QR_ECC_LOW, dgx_qr_draw() and
 * dgx_qr_destroy(). Making a code takes much longer than drawing it: for a
 * code drawn again and again, in every frame of a virtual screen, make it
 * once by dgx_qr_create().
 *
 * @param scr  The screen to draw on, of any depth.
 * @param x    The left edge of the rectangle the code is put in.
 * @param y    The top edge of the rectangle.
 * @param w    The width of the rectangle, pixels.
 * @param h    The height of the rectangle, pixels.
 * @param text The text, UTF-8, ended by a 0.
 * @return ESP_OK; ESP_ERR_INVALID_SIZE when the code does not fit in the rectangle even at a pixel a module;
 *         ESP_ERR_INVALID_ARG for no screen, no text or a text longer than a QR code holds, see dgx_qr_create();
 *         ESP_ERR_NO_MEM. Nothing is painted unless ESP_OK is returned.
 */
esp_err_t dgx_qr_draw_text(dgx_screen_t *scr, int x, int y, int w, int h, const char *text);

/**
 * @brief Draws a QR code in the middle of a rectangle, black on white.
 *
 * The modules, the small squares of the code, are of a whole number of
 * pixels, the largest that fits together with DGX_QR_QUIET light modules
 * on each side. Only the code and this margin are painted, each pixel once,
 * and the rest of the rectangle stays as it is. So a program that puts
 * another text in the same place clears the rectangle itself: the new code
 * may be smaller.
 *
 * @param scr The screen to draw on, of any depth.
 * @param x   The left edge of the rectangle the code is put in.
 * @param y   The top edge of the rectangle.
 * @param w   The width of the rectangle, pixels.
 * @param h   The height of the rectangle, pixels.
 * @param qr  The code.
 * @return ESP_OK; ESP_ERR_INVALID_SIZE, with nothing painted, when the code does not fit in the rectangle even at a
 *         pixel a module; ESP_ERR_INVALID_ARG for no screen or no code.
 */
esp_err_t dgx_qr_draw(dgx_screen_t *scr, int x, int y, int w, int h, const dgx_qr_t *qr);

/**
 * @brief Makes a QR code of a text.
 *
 * The code is the smallest that holds the text at this level, and the level
 * is raised as far as the code stays of the same size. At the lowest level
 * the largest code, 177x177 modules, holds 2953 bytes, or 4296 characters of
 * 0-9, A-Z, space and $%*+-./:, or 7089 digits. A code takes from the heap
 * a bit a module, 80 bytes for an address such as http://192.168.4.1/ and
 * 3.9 KB for the largest, and as much again while it is made.
 *
 * @param text The text, UTF-8, ended by a 0.
 * @param ecc  The least level of correction.
 * @return The code, to be let go by dgx_qr_destroy(), or NULL: no memory, or the text is too long for a QR code. The
 *         log says which.
 */
dgx_qr_t *dgx_qr_create(const char *text, dgx_qr_ecc_t ecc);

/**
 * @brief Lets a QR code go and sets the pointer to it to NULL.
 * @param qr Where the pointer to the code is; nothing is done for NULL or a pointer that is NULL.
 */
void dgx_qr_destroy(dgx_qr_t **qr);

/**
 * @brief The modules along a side of a code, without the light margin.
 * @param qr The code.
 * @return From 21 to 177; 0 for no code.
 */
int dgx_qr_size(const dgx_qr_t *qr);

/**
 * @brief Whether a module of a code is dark: for a program that draws or prints the code in its own way.
 * @param qr The code.
 * @param x  The column, from 0 at the left.
 * @param y  The row, from 0 at the top.
 * @return true for a dark module; false for a light one, and for any place outside the code.
 */
bool dgx_qr_module(const dgx_qr_t *qr, int x, int y);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

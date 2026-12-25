#pragma once
/*
 * dgx_bw_screen_functions.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  The functions of a page screen, dgx_bw_init(), that a driver built on one
 *  calls or puts its own in front of.
 *
 *  For drivers: what is here is not kept stable between versions as the calls
 *  of a program are.
 */
#include <stdint.h>

#include "dgx_bw_screen.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

void dgx_bw_destroy_screen(dgx_screen_t **pscr);
void dgx_bw_set_pixel(dgx_screen_t *scr, int x, int y, uint32_t color);
uint32_t dgx_bw_get_pixel(dgx_screen_t *scr, int x, int y);
void dgx_bw_fill_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, uint32_t color);
void dgx_bw_fast_vline(dgx_screen_t *scr, int x, int y, int h, uint32_t color);
void dgx_bw_set_area(dgx_screen_t *scr, uint16_t caset_lo, uint16_t caset_hi, uint16_t raset_lo, uint16_t raset_hi);
void dgx_bw_wait_data(dgx_screen_t *scr);
void dgx_bw_write_data(dgx_screen_t *scr, uint8_t *data, uint32_t lenbits);
/**
 * @brief Write one pixel at the current position of the area set with
 * dgx_bw_set_area() and move on to the next one, the way dgx_bw_write_data()
 * does for a whole run: left to right, top to bottom, wrapping inside the area.
 * @param value Non-zero sets the pixel, zero clears it.
 */
void dgx_bw_write_value(dgx_screen_t *scr, uint32_t value);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

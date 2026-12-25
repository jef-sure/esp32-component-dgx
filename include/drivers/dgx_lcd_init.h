#pragma once
/*
 * dgx_lcd_init.h
 *
 *  Created on: 16.12.2022
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */


#include <stdint.h>

#include "dgx_screen_with_bus.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

struct dgx_lcd_init_cmd_t;

typedef uint8_t *(*dgx_lcd_init_adj_func)(dgx_screen_with_bus_t *scr, const struct dgx_lcd_init_cmd_t *init_cmd);

typedef struct dgx_lcd_init_cmd_t {
    uint8_t cmd;
    dgx_lcd_init_adj_func adjust_func;
    uint8_t databytes; //No of data in data; 0xFF = end of cmds.
    uint32_t delay;
    uint8_t data[20];
}dgx_lcd_init_cmd_t;

void dgx_lcd_init(dgx_screen_with_bus_t *scr, const dgx_lcd_init_cmd_t *lcd_init_cmds);

/** @brief For MADCTL in the commands of a dgx_panel_t: the upright picture of the panel in the order of colors of the screen. */
uint8_t *dgx_panel_adj_madctl(dgx_screen_with_bus_t *scr, const struct dgx_lcd_init_cmd_t *init_cmd);

/** @brief For COLMOD in the commands of a dgx_panel_t: the pixel format of the depth of the screen. */
uint8_t *dgx_panel_adj_colmod(dgx_screen_with_bus_t *scr, const struct dgx_lcd_init_cmd_t *init_cmd);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif


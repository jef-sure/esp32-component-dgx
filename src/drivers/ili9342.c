/*
 * ili9342.c
 *
 *  The ILI9342C and the ILI9342E of 320x240 panels that are landscape by
 *  themselves, the one of the M5Stack CoreS3 among them. The glass fills
 *  the controller memory, so the window always starts at the memory origin
 *  and every orientation is a change of MADCTL alone.
 *
 *  The init sequences are those LovyanGFX (Panel_ILI9342.hpp) has for the
 *  two: the external commands opened, C8h with a key on the C and DDh on the
 *  E, then the power and the gamma, whose registers are not the same. Each
 *  begins with a software reset, for a board whose reset line is not wired
 *  to the chip. INVON is for the IPS panels of M5Stack.
 *
 *  Reading tells the two apart: DDh written as 01h is read back by D9h as
 *  01h on the E, and as a constant on the C.
 */

#include "drivers/ili9342.h"

#include "drivers/dgx_lcd_init.h"

// clang-format off
static const dgx_lcd_init_cmd_t ili9342c_init_cmds[] = {
    {0x01, 0, 0, 150, {0}},
    {0xC8, 0, 3, 0, {0xFF, 0x93, 0x42}},
    {0xC0, 0, 2, 0, {0x12, 0x12}},
    {0xC1, 0, 1, 0, {0x03}},
    {0xC5, 0, 1, 0, {0xF2}},
    {0xB0, 0, 1, 0, {0xE0}},
    {0xF6, 0, 3, 0, {0x01, 0x00, 0x00}},
    {0xE0, 0, 15, 0, {0x00, 0x0C, 0x11, 0x04, 0x11, 0x08, 0x37, 0x89, 0x4C, 0x06, 0x0C, 0x0A, 0x2E, 0x34, 0x0F}},
    {0xE1, 0, 15, 0, {0x00, 0x0B, 0x11, 0x05, 0x13, 0x09, 0x33, 0x67, 0x48, 0x07, 0x0E, 0x0B, 0x2E, 0x33, 0x0F}},
    {0xB6, 0, 4, 0, {0x08, 0x82, 0x1D, 0x04}},
    {0x36, dgx_panel_adj_madctl, 1, 0, {0x00}},
    {0x3A, dgx_panel_adj_colmod, 1, 0, {0x55}},
    {0x38, 0, 0, 0, {0}},
    {0x21, 0, 0, 0, {0}},
    {0x11, 0, 0, 120, {0}},
    {0, 0, 0xFF, 0, {0}},
};

static const dgx_lcd_init_cmd_t ili9342e_init_cmds[] = {
    {0x01, 0, 0, 150, {0}},
    {0xDD, 0, 1, 0, {0x01}},
    {0xD5, 0, 1, 0, {0x00}},
    {0xB1, 0, 1, 0, {0x22}},
    {0xC8, 0, 1, 0, {0x38}},
    {0xCB, 0, 1, 0, {0x1C}},
    {0xC9, 0, 1, 0, {0x1A}},
    {0xCA, 0, 1, 0, {0x1A}},
    {0xB7, 0, 4, 0, {0x5A, 0x41, 0x11, 0x19}},
    {0xE4, 0, 15, 0, {0x04, 0x08, 0x11, 0x06, 0x12, 0x07, 0x3A, 0x76, 0x47, 0x07, 0x0F, 0x0A, 0x11, 0x19, 0x05}},
    {0xE5, 0, 15, 0, {0x02, 0x03, 0x07, 0x06, 0x12, 0x07, 0x36, 0x5F, 0x48, 0x06, 0x10, 0x0C, 0x16, 0x14, 0x09}},
    {0x36, dgx_panel_adj_madctl, 1, 0, {0x00}},
    {0x3A, dgx_panel_adj_colmod, 1, 0, {0x55}},
    {0x38, 0, 0, 0, {0}},
    {0x21, 0, 0, 0, {0}},
    {0x11, 0, 0, 120, {0}},
    {0, 0, 0xFF, 0, {0}},
};

/* once the memory is black */
static const dgx_lcd_init_cmd_t ili9342_on_cmds[] = {
    {0x29, 0, 0, 20, {0}}, /* display on */
    {0, 0, 0xFF, 0, {0}},
};
// clang-format on

const dgx_panel_t dgx_panel_ili9342c = {
    .name           = "ILI9342C",
    .width          = 320,
    .height         = 240,
    .colmod         = {0, 0x55, 0x66},
    .madctl         = 0x08, /* the BGR bit, for colors in RGB order */
    .reset_low_ms   = 10,
    .reset_after_ms = 120,
    .flags          = DGX_PANEL_CLEAR_FIRST,
    .init           = ili9342c_init_cmds,
    .on             = ili9342_on_cmds,
};

const dgx_panel_t dgx_panel_ili9342e = {
    .name           = "ILI9342E",
    .width          = 320,
    .height         = 240,
    .colmod         = {0, 0x55, 0x66},
    .madctl         = 0x08, /* the BGR bit, for colors in RGB order */
    .reset_low_ms   = 10,
    .reset_after_ms = 120,
    .flags          = DGX_PANEL_CLEAR_FIRST,
    .init           = ili9342e_init_cmds,
    .on             = ili9342_on_cmds,
};

dgx_screen_t *dgx_ili9342c_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo)
{
    return dgx_panel_init(bus, rst, backlight, color_bits, cbo, &dgx_panel_ili9342c);
}

dgx_screen_t *dgx_ili9342e_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo)
{
    return dgx_panel_init(bus, rst, backlight, color_bits, cbo, &dgx_panel_ili9342e);
}

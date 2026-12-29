/*
 * gc9107.c
 *
 *  The GC9107 of small panels on SPI, with the 128x128 panel of the M5Stack
 *  AtomS3. The memory of the controller is 128x160 and the panel lies 32
 *  rows down in it; with the rows going up it is at the top of the memory.
 *
 *  The init sequence is the one LovyanGFX (Panel_GC9A01.hpp) has for this
 *  controller: the inter registers opened by FEh and EFh, the timings, the
 *  power and the gamma. A module with other glass passes its own table to
 *  dgx_panel_init() in a copy of dgx_panel_gc9107.
 *
 *  Both bounds of the window go every time, as LovyanGFX sends them to the
 *  whole family: the GC9A01 does not work with one left out.
 */

#include "drivers/gc9107.h"

#include "drivers/dgx_lcd_init.h"

// clang-format off
static const dgx_lcd_init_cmd_t gc9107_init_cmds[] = {
    {0xFE, 0, 0, 5, {0}},
    {0xEF, 0, 0, 5, {0}},
    {0xB0, 0, 1, 0, {0xC0}},
    {0xB2, 0, 1, 0, {0x2F}},
    {0xB3, 0, 1, 0, {0x03}},
    {0xB6, 0, 1, 0, {0x19}},
    {0xB7, 0, 1, 0, {0x01}},
    {0xAC, 0, 1, 0, {0xCB}},
    {0xAB, 0, 1, 0, {0x0E}},
    {0xB4, 0, 1, 0, {0x04}},
    {0xA8, 0, 1, 0, {0x19}},
    {0xB8, 0, 1, 0, {0x08}},
    {0xE8, 0, 1, 0, {0x24}},
    {0xE9, 0, 1, 0, {0x48}},
    {0xEA, 0, 1, 0, {0x22}},
    {0xC6, 0, 1, 0, {0x30}},
    {0xC7, 0, 1, 0, {0x18}},
    {0xF0, 0, 14, 0, {0x01, 0x2B, 0x23, 0x3C, 0xB7, 0x12, 0x17, 0x60, 0x00, 0x06, 0x0C, 0x17, 0x12, 0x1F}},
    {0xF1, 0, 14, 0, {0x05, 0x2E, 0x2D, 0x44, 0xD6, 0x15, 0x17, 0xA0, 0x02, 0x0D, 0x0D, 0x1A, 0x18, 0x1F}},
    {0x36, dgx_panel_adj_madctl, 1, 0, {0x00}},
    {0x3A, dgx_panel_adj_colmod, 1, 0, {0x55}},
    {0x20, 0, 0, 0, {0}},
    {0x11, 0, 0, 120, {0}},
    {0, 0, 0xFF, 0, {0}},
};

/* once the memory is black */
static const dgx_lcd_init_cmd_t gc9107_on_cmds[] = {
    {0x29, 0, 0, 20, {0}}, /* display on */
    {0, 0, 0xFF, 0, {0}},
};
// clang-format on

const dgx_panel_t dgx_panel_gc9107 = {
    .name           = "GC9107",
    .width          = 128,
    .height         = 128,
    .memory_width   = 128,
    .memory_height  = 160,
    .x_offset       = 0,
    .y_offset       = 32,
    .colmod         = {0, 0x55, 0x66},
    .madctl         = 0x08, /* the BGR bit, for colors in RGB order */
    .reset_low_ms   = 10,
    .reset_after_ms = 120,
    .flags          = DGX_PANEL_BOTH_BOUNDS | DGX_PANEL_CLEAR_FIRST,
    .init           = gc9107_init_cmds,
    .on             = gc9107_on_cmds,
};

dgx_screen_t *dgx_gc9107_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo)
{
    return dgx_panel_init(bus, rst, backlight, color_bits, cbo, &dgx_panel_gc9107);
}

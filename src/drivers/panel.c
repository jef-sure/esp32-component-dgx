/*
 * panel.c
 *
 *  A panel of the MIPI display command set made from its description, see
 *  drivers/dgx_panel.h.
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "drivers/dgx_panel.h"

#include <stdio.h>
#include <stdlib.h>

#include "dgx_arch.h"
#include "dgx_draw.h"
#include "dgx_screen_functions.h"
#include "dgx_spi_area_protocol.h"
#include "esp_log.h"
#include "../dgx_hot_priv.h"
#include "../dgx_clip_priv.h"

static const char TAG[] = "DGX PANEL";

#define DGX_PANEL_CASET  0x2Au
#define DGX_PANEL_RASET  0x2Bu
#define DGX_PANEL_RAMWR  0x2Cu
#define DGX_PANEL_MADCTL 0x36u
#define DGX_PANEL_DISPOFF 0x28u
#define DGX_PANEL_DISPON  0x29u

#define DGX_PANEL_MY  0x80u
#define DGX_PANEL_MX  0x40u
#define DGX_PANEL_MV  0x20u
#define DGX_PANEL_BGR 0x08u

typedef struct dgx_panel_screen_t {
    dgx_screen_with_bus_t   base;
    const dgx_panel_t      *panel;
    gpio_num_t              rst;
    gpio_num_t              backlight;
    /* DGX_PANEL_SPLIT_THREE_PAIRS: the window and pixels of the screen, and the second window of one split */
    dgx_scr_set_area_func   area_set;
    dgx_scr_write_area_func area_write;
    uint32_t                split_bits; /* bits of pixels still to go into the first window; 0 for no split */
    uint16_t                split_left, split_right, split_row;
} dgx_panel_screen_t;

/* the place of a depth in colmod[]: 12, 16, 18 and 24 bits, -1 for any other */
static int dgx_panel_depth(uint8_t color_bits)
{
    switch (color_bits) {
    case 12:
        return 0;
    case 16:
        return 1;
    case 18:
        return 2;
    case 24:
        return 3;
    default:
        return -1;
    }
}

/*
 * MADCTL of the screen as it lies: the upright one with its axes turned and
 * the order of its colors. MX and MY turn the columns and rows of memory;
 * an upright picture with MV lies across them, its columns along the rows.
 */
static uint8_t dgx_panel_madctl(const dgx_screen_with_bus_t *scr)
{
    uint8_t    madctl = ((const dgx_panel_screen_t *)scr)->panel->madctl;
    const bool across = (madctl & DGX_PANEL_MV) != 0;
    if (scr->scr.dir_x == DgxScreenRightLeft) madctl ^= across ? DGX_PANEL_MY : DGX_PANEL_MX;
    if (scr->scr.dir_y == DgxScreenBottomTop) madctl ^= across ? DGX_PANEL_MX : DGX_PANEL_MY;
    if (scr->scr.swap_xy) madctl ^= DGX_PANEL_MV;
    if (scr->scr.rgb_order == DgxScreenBGR) madctl ^= DGX_PANEL_BGR;
    return madctl;
}

/*
 * Where the glass lies in the memory of the controller as the screen lies: a
 * mirrored axis counts the memory from its other end, so a glass that does
 * not fill it moves along it. With the axes swapped the columns of the
 * screen go along the rows of the memory.
 */
static void dgx_panel_shifts(dgx_screen_with_bus_t *scr)
{
    const dgx_panel_t *panel = ((dgx_panel_screen_t *)scr)->panel;
    const int          mw    = panel->memory_width ? panel->memory_width : panel->width;
    const int          mh    = panel->memory_height ? panel->memory_height : panel->height;
    const int          col   = scr->scr.dir_x == DgxScreenRightLeft ? mw - panel->width - panel->x_offset : panel->x_offset;
    const int          row   = scr->scr.dir_y == DgxScreenBottomTop ? mh - panel->height - panel->y_offset : panel->y_offset;
    scr->scr.cg_col_shift    = scr->scr.swap_xy ? row : col;
    scr->scr.cg_row_shift    = scr->scr.swap_xy ? col : row;
}

uint8_t *dgx_panel_adj_madctl(dgx_screen_with_bus_t *scr, const struct _dgx_lcd_init_cmd_t *init_cmd)
{
    static uint8_t data[1];
    (void)init_cmd;
    data[0] = dgx_panel_madctl(scr);
    return data;
}

uint8_t *dgx_panel_adj_colmod(dgx_screen_with_bus_t *scr, const struct _dgx_lcd_init_cmd_t *init_cmd)
{
    static uint8_t data[1];
    const int      depth = dgx_panel_depth(scr->scr.color_bits);
    data[0]              = depth < 0 ? init_cmd->data[0] : ((const dgx_panel_screen_t *)scr)->panel->colmod[depth];
    return data;
}

/* the set_area of every display behind a bus, but with both bounds of the window sent every time: DGX_PANEL_BOTH_BOUNDS */
DGX_HOT static void dgx_panel_set_area_both(dgx_screen_t *_scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    dgx_screen_with_bus_t *scr = (dgx_screen_with_bus_t *)_scr;
    if (left > right) {
        uint16_t tmp = left;
        left         = right;
        right        = tmp;
    }
    if (top > bottom) {
        uint16_t tmp = top;
        top          = bottom;
        bottom       = tmp;
    }
    /* a window off the screen is no window: what is sent into it must not land in the one before */
    scr->area_void = left >= _scr->width || top >= _scr->height;
    if (scr->area_void) return;
    if (right > _scr->width - 1) right = _scr->width - 1;
    if (bottom > _scr->height - 1) bottom = _scr->height - 1;
    left += _scr->cg_col_shift;
    right += _scr->cg_col_shift;
    top += _scr->cg_row_shift;
    bottom += _scr->cg_row_shift;
    dgx_screen_with_bus_set_area_window_full(scr, left, right, top, bottom);
}

/*
 * DGX_PANEL_SPLIT_THREE_PAIRS. A window one row high whose columns in memory
 * touch three pairs (2k, 2k + 1) is sent as its first pair, and the rest as a
 * window of its own once the pixels of the first are in: two windows of one
 * pair and of two, which the panel writes right.
 */
DGX_HOT static void dgx_panel_set_area_split(dgx_screen_t *_scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    dgx_panel_screen_t *scr = (dgx_panel_screen_t *)_scr;
    scr->split_bits         = 0;
    if (top == bottom && left <= right && left < _scr->width && top < _scr->height) {
        if (right > _scr->width - 1) right = _scr->width - 1;
        const int first = left + _scr->cg_col_shift, last = right + _scr->cg_col_shift;
        if (last / 2 - first / 2 == 2) {
            const uint16_t end = (uint16_t)((first | 1) - _scr->cg_col_shift); /* the last column of the first pair */
            scr->split_bits    = dgx_color_points_to_bytes(_scr->color_bits, (uint32_t)(end - left + 1)) * 8u;
            scr->split_left    = (uint16_t)(end + 1);
            scr->split_right   = right;
            scr->split_row     = top;
            scr->area_set(_scr, left, end, top, bottom);
            return;
        }
    }
    scr->area_set(_scr, left, right, top, bottom);
}

DGX_HOT static void dgx_panel_write_area_split(dgx_screen_t *_scr, uint8_t *data, uint32_t lenbits)
{
    dgx_panel_screen_t *scr = (dgx_panel_screen_t *)_scr;
    if (!scr->split_bits) {
        scr->area_write(_scr, data, lenbits);
        return;
    }
    if (lenbits < scr->split_bits) {
        scr->area_write(_scr, data, lenbits);
        scr->split_bits -= lenbits;
        return;
    }
    const uint32_t first = scr->split_bits;
    scr->area_write(_scr, data, first);
    scr->split_bits = 0;
    scr->area_set(_scr, scr->split_left, scr->split_right, scr->split_row, scr->split_row);
    if (lenbits > first) scr->area_write(_scr, data + first / 8u, lenbits - first);
}

/* is the depth at `depth` of colmod[] set up: named in `depths`, or with a COLMOD that is not 0 where `depths` is 0 */
static bool dgx_panel_takes(const dgx_panel_t *panel, int depth)
{
    return panel->depths ? (panel->depths >> depth & 1u) != 0 : panel->colmod[depth] != 0;
}

/* the depths a panel takes, for the log: "16 and 18" */
static void dgx_panel_depths(const dgx_panel_t *panel, char *text, size_t size)
{
    static const int bits[4] = {12, 16, 18, 24};
    int              taken[4], n = 0;
    for (int i = 0; i < 4; ++i) {
        if (dgx_panel_takes(panel, i)) taken[n++] = bits[i];
    }
    if (!n) {
        snprintf(text, size, "none");
        return;
    }
    size_t at = 0;
    for (int i = 0; i < n && at < size; ++i)
        at += (size_t)snprintf(text + at, size - at, "%s%d", i == 0 ? "" : i == n - 1 ? " and " : ", ", taken[i]);
}

/* DISPON or DISPOFF: the panel shows its memory or does not, and keeps it */
static esp_err_t dgx_panel_display(dgx_screen_t *_scr, bool on)
{
    dgx_screen_with_bus_t *scr = (dgx_screen_with_bus_t *)_scr;
    scr->bus->write_command(scr->bus, on ? DGX_PANEL_DISPON : DGX_PANEL_DISPOFF);
    /* a bus that sends a command together with its data holds it back until it knows there is none */
    if (scr->bus->sync_write) scr->bus->sync_write(scr->bus);
    return ESP_OK;
}

static void      panel_orientation(dgx_screen_t *_scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy);
static esp_err_t panel_backlight(dgx_screen_t *_scr, bool on);

static const dgx_screen_control_t dgx_panel_control = {
    .orientation = panel_orientation,
    .backlight   = panel_backlight,
    .display     = dgx_panel_display,
};

dgx_screen_t *dgx_panel_init(dgx_bus_protocols_t *bus, const dgx_panel_t *panel, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits,
                             dgx_color_order_t cbo)
{
    if (!bus) {
        ESP_LOGE(TAG, "%s: the bus of the display is not initialized", panel->name);
        return NULL;
    }
    const int depth = dgx_panel_depth(color_bits);
    if (depth < 0 || !dgx_panel_takes(panel, depth)) {
        char depths[24];
        dgx_panel_depths(panel, depths, sizeof(depths));
        ESP_LOGE(TAG, "%s: %u-bit color is not set up for this panel, only %s", panel->name, (unsigned)color_bits, depths);
        return NULL;
    }
    dgx_panel_screen_t *scr = (dgx_panel_screen_t *)calloc(1, sizeof(dgx_panel_screen_t));
    if (!scr) {
        ESP_LOGE(TAG, "%s: screen structure memory allocation failed", panel->name);
        return NULL;
    }
    dgx_screen_t *s       = &scr->base.scr;
    scr->panel            = panel;
    scr->rst              = rst;
    scr->backlight        = backlight;
    scr->base.bus         = bus;
    s->width              = panel->width;
    s->height             = panel->height;
    s->dir_x              = DgxScreenLeftRight;
    s->dir_y              = DgxScreenTopBottom;
    s->swap_xy            = false;
    s->color_bits         = color_bits;
    s->rgb_order          = cbo;
    s->screen_name        = panel->name;
    s->screen_submodel    = 0;
    s->screen_subtype     = DgxPhysicalScreenWithBus;
    dgx_screen_dirty_clear(s); /* nothing changed yet */
    s->control            = &dgx_panel_control;
    dgx_panel_shifts(&scr->base);
    dgx_screen_with_bus_init_area(&scr->base, DGX_PANEL_CASET, DGX_PANEL_RASET, DGX_PANEL_RAMWR, DGX_SCREEN_AREA_PROTO_STD16);
    if (panel->scroll_lines) {
        dgx_screen_with_bus_scroll_init(&scr->base, panel->scroll_lines, panel->scroll_area_cmd, panel->scroll_start_cmd);
        /* the way of the scroll by the MADCTL the set-up sends, as panel_orientation() takes it from what it sends */
        const uint8_t sent = dgx_panel_madctl(&scr->base);
        dgx_screen_with_bus_scroll_way(&scr->base, (sent & DGX_PANEL_MV) != 0, (sent & DGX_PANEL_MY) != 0);
    }
    const bool clear_first = panel->flags & DGX_PANEL_CLEAR_FIRST;
    if (backlight >= 0 && clear_first) {
        /* dark until there is a picture */
        dgx_gpio_set_direction(backlight, GPIO_MODE_OUTPUT);
        panel_backlight(s, false);
    }
    if (rst >= 0) {
        dgx_gpio_set_direction(rst, GPIO_MODE_OUTPUT);
        if (panel->reset_high_ms) {
            dgx_gpio_set_level(rst, 1);
            dgx_delay(panel->reset_high_ms);
        }
        dgx_gpio_set_level(rst, 0);
        dgx_delay(panel->reset_low_ms);
        dgx_gpio_set_level(rst, 1);
        if (panel->reset_after_ms) dgx_delay(panel->reset_after_ms);
    }
    dgx_lcd_init(&scr->base, panel->init);
    if (backlight >= 0 && !clear_first) {
        dgx_gpio_set_direction(backlight, GPIO_MODE_OUTPUT);
        panel_backlight(s, true);
    }
    dgx_scr_init_slow_bus_optimized_funcs(s);
    if (panel->flags & DGX_PANEL_BOTH_BOUNDS) s->set_area = dgx_panel_set_area_both;
    if (panel->flags & DGX_PANEL_SPLIT_THREE_PAIRS) {
        scr->area_set   = s->set_area;
        scr->area_write = s->write_area;
        s->set_area     = dgx_panel_set_area_split;
        s->write_area   = dgx_panel_write_area_split;
    }
    if (clear_first) {
        dgx_fill_rectangle(s, 0, 0, panel->width, panel->height, 0);
        s->wait(s);
        if (panel->on) dgx_lcd_init(&scr->base, panel->on);
        if (backlight >= 0) panel_backlight(s, true);
    }
    return s;
}

static void panel_orientation(dgx_screen_t *_scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    dgx_panel_screen_t *scr   = (dgx_panel_screen_t *)_scr;
    const dgx_panel_t  *panel = scr->panel;
    _scr->dir_x               = dir_x;
    _scr->dir_y               = dir_y;
    _scr->swap_xy             = swap_xy;
    _scr->width               = swap_xy ? panel->height : panel->width;
    _scr->height              = swap_xy ? panel->width : panel->height;
    dgx_screen_unclip(_scr);
    dgx_panel_shifts(&scr->base);
    const uint8_t madctl[1] = {dgx_panel_madctl(&scr->base)};
    scr->base.bus->write_command(scr->base.bus, DGX_PANEL_MADCTL);
    scr->base.bus->write_data(scr->base.bus, madctl, 8);
    /*
     * The rows of memory are the rows of the screen, or its columns when the
     * axes are swapped; MY turns the addresses along them round whichever
     * they are. MY and MV are those MADCTL gets, the upright picture's own
     * turned by the orientation.
     */
    const uint8_t sent = madctl[0];
    if (panel->scroll_lines) dgx_screen_with_bus_scroll_way(&scr->base, (sent & DGX_PANEL_MV) != 0, (sent & DGX_PANEL_MY) != 0);
}

static esp_err_t panel_backlight(dgx_screen_t *_scr, bool on)
{
    dgx_panel_screen_t *scr = (dgx_panel_screen_t *)_scr;
    if (scr->backlight < 0) return ESP_ERR_NOT_SUPPORTED;
    dgx_gpio_set_level(scr->backlight, on ? 1 : 0);
    return ESP_OK;
}

/* deprecated: dgx_screen_orientation() and dgx_screen_backlight() */
void dgx_panel_orientation(dgx_screen_t *_scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    panel_orientation(_scr, dir_x, dir_y, swap_xy);
}

esp_err_t dgx_panel_backlight(dgx_screen_t *_scr, bool on) { return panel_backlight(_scr, on); }

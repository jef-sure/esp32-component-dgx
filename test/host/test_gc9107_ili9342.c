/*
 * The GC9107 and ILI9342 drivers against a model of their controllers: a
 * memory of its own size with the glass at a place in it, MADCTL as the
 * controllers take it (MV exchanges the counters, MX turns the columns of the
 * memory, MY its rows). In each of the eight orientations and at 16 and 18
 * bits the glass must hold what a virtual screen of the same size holds
 * after the same drawing, and nothing may be written beside the glass. The
 * GC9107 gets both bounds of every window. A depth that is not set up gives
 * no screen and nothing is sent. The panel is lit after it is cleared, and
 * the commands that open the registers of a controller are those of its own.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "check.h"

#include "driver/gpio.h" /* the waits of the init table, for nothing on the host */
#include "drivers/dgx_lcd_init.c"
/* the panel and the driver both name their log tag TAG */
#define TAG TAG_PANEL
#include "drivers/panel.c"
#undef TAG
#include "drivers/gc9107.c"
#include "drivers/ili9342.c"

#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_vscreen.h"
#include "fonts/LiberationSansRegular12.h"

typedef dgx_screen_t *(*init_func)(dgx_bus_protocols_t *, gpio_num_t, gpio_num_t, uint8_t, dgx_color_order_t);

static const struct {
    init_func init;
    int       w, h, mw, mh, left, top; /* the glass, the memory, and where the glass lies in it */
    bool      both;                    /* both bounds of every window */
    uint8_t   key, invert;             /* the command that opens the registers; INVON or INVOFF */
} chips[] = {
    {dgx_gc9107_init, 128, 128, 128, 160, 0, 32, true, 0xFE, 0x20},
    {dgx_ili9342c_init, 320, 240, 320, 240, 0, 0, false, 0xC8, 0x21},
    {dgx_ili9342e_init, 320, 240, 320, 240, 0, 0, false, 0xDD, 0x21},
};
static int chip;

static uint8_t memory[240][320][3];
static uint8_t command, madctl, colmod, params[16], part[3];
static int     params_n, part_n, commands, beside, off_window, half_windows, bounds, not_black_when_lit;
static bool    awake, display_on, keyed, inverted;
static int     sc, ec, sp, ep, column, page;

static void power_off(void)
{
    memset(memory, 0x5a, sizeof(memory));
    madctl = 0xff, colmod = 0, commands = beside = off_window = half_windows = bounds = not_black_when_lit = 0;
    awake = display_on = keyed = inverted = false;
}

static void pixel(const uint8_t *b)
{
    const bool swap = madctl & 0x20;
    int        x = swap ? page : column, y = swap ? column : page;
    if (x > chips[chip].mw - 1 || y > chips[chip].mh - 1) {
        ++off_window;
    } else {
        if (madctl & 0x40) x = chips[chip].mw - 1 - x;
        if (madctl & 0x80) y = chips[chip].mh - 1 - y;
        const int gx = x - chips[chip].left, gy = y - chips[chip].top;
        if (gx < 0 || gx >= chips[chip].w || gy < 0 || gy >= chips[chip].h) ++beside;
        memcpy(memory[y][x], b, 3);
    }
    if (++column > ec) {
        column = sc;
        if (++page > ep) page = sp;
    }
}

static const uint8_t *glass(int gx, int gy)
{
    return memory[gy + chips[chip].top][gx + chips[chip].left];
}

static void bus_command(struct dgx_bus_protocols_t *bus, uint8_t value)
{
    (void)bus;
    command = value, params_n = 0, part_n = 0, ++commands;
    if (value == 0x2C) {
        column = sc, page = sp;
        if (bounds != 3) ++half_windows;
        bounds = 0;
    }
    if (value == 0x11) awake = true;
    if (value == 0x20 || value == 0x21) inverted = value == chips[chip].invert;
    if (value == chips[chip].key) keyed = true;
    if (value == 0x29) {
        CHECK(awake);
        display_on = true;
        for (int y = 0; y < chips[chip].h; ++y)
            for (int x = 0; x < chips[chip].w; ++x)
                if (glass(x, y)[0] | glass(x, y)[1] | glass(x, y)[2]) ++not_black_when_lit;
    }
}

static void bus_data(struct dgx_bus_protocols_t *bus, const uint8_t *data, uint32_t bits)
{
    (void)bus;
    for (uint32_t i = 0; i < bits / 8; ++i) {
        if (command == 0x2C) {
            part[part_n++] = data[i];
            if (part_n == (colmod == 0x66 ? 3 : 2)) {
                if (part_n == 2) part[2] = 0;
                pixel(part), part_n = 0;
            }
            continue;
        }
        if (params_n < (int)sizeof(params)) params[params_n] = data[i];
        const int n = ++params_n;
        if (command == 0x2A && n == 4) sc = params[0] << 8 | params[1], ec = params[2] << 8 | params[3], bounds |= 1;
        if (command == 0x2B && n == 4) sp = params[0] << 8 | params[1], ep = params[2] << 8 | params[3], bounds |= 2;
        if (command == 0x36 && n == 1) madctl = params[0];
        if (command == 0x3A && n == 1) colmod = params[0];
    }
}

static void bus_sync(struct dgx_bus_protocols_t *bus)
{
    (void)bus;
}

/* where a point of the screen shows on the upright glass: the axes swapped first, then x and y mirrored */
static void on_glass(const dgx_screen_t *scr, int x, int y, int *gx, int *gy)
{
    const int ax = scr->swap_xy ? y : x, ay = scr->swap_xy ? x : y;
    *gx          = scr->dir_x == DgxScreenRightLeft ? chips[chip].w - 1 - ax : ax;
    *gy          = scr->dir_y == DgxScreenBottomTop ? chips[chip].h - 1 - ay : ay;
}

/* the color of the glass, as one of the depth */
static uint32_t glass_color(int gx, int gy, int bits)
{
    const uint8_t *m = glass(gx, gy);
    return bits == 18 ? (uint32_t)m[0] << 16 | (uint32_t)m[1] << 8 | m[2] : (uint32_t)m[0] << 8 | m[1];
}

static uint32_t color_of(int bits, int r, int g, int b)
{
    return bits == 18 ? dgx_rgb_to_18((uint8_t)r, (uint8_t)g, (uint8_t)b) : dgx_rgb_to_16((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

/* a frame along the edges, letters, a line, a circle, runs of a row and of a column, and pixels in the corners */
static void drawing(dgx_screen_t *scr, int bits, int way)
{
    const int w = scr->width, h = scr->height;
    dgx_fill_rectangle(scr, 0, 0, w, h, color_of(bits, 0, 0, 8 * way));
    dgx_fill_rectangle(scr, 0, 0, w, 1, color_of(bits, 255, 255, 255));
    dgx_fill_rectangle(scr, 0, h - 1, w, 1, color_of(bits, 255, 0, 0));
    dgx_fill_rectangle(scr, 0, 0, 1, h, color_of(bits, 0, 255, 0));
    dgx_fill_rectangle(scr, w - 1, 0, 1, h, color_of(bits, 0, 0, 255));
    const dgx_font_context_t ctx = {.scr = scr, .font = &LiberationSansRegular12, .color = color_of(bits, 250, 200, 100)};
    dgx_font_draw(&ctx, 6, 20, "Bab 0123 xyz");
    dgx_draw_line(scr, 5, 30, w - 7, h - 9, color_of(bits, 200, 60, 200));
    dgx_fill_circle(scr, w / 2, h / 2, 17, color_of(bits, 60, 200, 200));
    for (int i = 1; i <= 12; ++i) {
        dgx_fill_rectangle(scr, 4, 40 + 2 * i, i, 1, color_of(bits, 255, 255, 0));
        dgx_fill_rectangle(scr, 30 + 2 * i, 40, 1, i, color_of(bits, 255, 0, 255));
    }
    dgx_set_pixel(scr, 0, 0, color_of(bits, 255, 128, 0));
    dgx_set_pixel(scr, w - 1, h - 1, color_of(bits, 0, 128, 255));
    dgx_screen_wait(scr);
}

static void drawings(dgx_bus_protocols_t *bus, int bits)
{
    power_off();
    dgx_screen_t *scr = chips[chip].init(bus, GPIO_NUM_NC, GPIO_NUM_NC, (uint8_t)bits, DgxScreenRGB);
    CHECK(scr && scr->width == chips[chip].w && scr->height == chips[chip].h);
    if (!scr) return;
    CHECK(madctl == 0x08 && colmod == (bits == 18 ? 0x66 : 0x55));
    CHECK(display_on && keyed && inverted && not_black_when_lit == 0);
    for (int way = 0; way < 8; ++way) {
        dgx_screen_orientation(scr, way & 1 ? DgxScreenRightLeft : DgxScreenLeftRight, way & 2 ? DgxScreenBottomTop : DgxScreenTopBottom,
                               (way & 4) != 0);
        dgx_screen_t *ref = dgx_vscreen_init(scr->width, scr->height, (uint8_t)bits, DgxScreenRGB);
        CHECK(ref);
        if (!ref) return;
        drawing(scr, bits, way);
        drawing(ref, bits, way);
        int wrong = 0;
        for (int y = 0; y < scr->height; ++y)
            for (int x = 0; x < scr->width; ++x) {
                int gx, gy;
                on_glass(scr, x, y, &gx, &gy);
                if (glass_color(gx, gy, bits) != dgx_get_pixel(ref, x, y)) ++wrong;
            }
        CHECK(wrong == 0);
        dgx_screen_destroy(&ref);
    }
    CHECK(beside == 0 && off_window == 0);
    CHECK(!chips[chip].both || half_windows == 0);
    dgx_screen_destroy(&scr);
}

int main(void)
{
    static uint8_t      buffer[1024];
    dgx_bus_protocols_t bus = {.bus_type         = DGX_BUS_SPI,
                               .write_command    = bus_command,
                               .write_data       = bus_data,
                               .write_data_async = bus_data,
                               .sync_write       = bus_sync,
                               .buffer           = buffer,
                               .buffer_len       = sizeof(buffer)};
    for (chip = 0; chip < 3; ++chip) {
        power_off();
        CHECK(chips[chip].init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 12, DgxScreenRGB) == NULL && commands == 0);
        CHECK(chips[chip].init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 24, DgxScreenRGB) == NULL && commands == 0);
        drawings(&bus, 16);
        drawings(&bus, 18);
        dgx_screen_t *scr = chips[chip].init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenBGR);
        CHECK(scr && madctl == 0x00);
        dgx_screen_destroy(&scr);
    }
    CHECK_DONE();
}

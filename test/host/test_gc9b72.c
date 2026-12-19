/*
 * The GC9B72 driver against a model of its controller: 360 columns by 360
 * rows of memory, the glass the whole of it, MADCTL as the window on the
 * computer has it (MV exchanges the counters, MX turns the columns of the
 * memory, MY its rows). A point drawn in each of the eight orientations must
 * come out where the turn puts it. The panel writes a window one row high
 * that touches three pairs of columns (2k, 2k + 1) wrong when it lies below
 * the row written before it, so no such window may reach it: letters, runs
 * of every width and pictures are drawn in every orientation and at 16 and
 * 18 bits, and the memory must hold what a virtual screen of the same size
 * holds after the same drawing. The depth is 16 or 18 bits a pixel: 12 and
 * 24 give no screen and nothing is sent. The display goes on after the
 * screen is cleared.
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
#include "drivers/gc9b72.c"

#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_vscreen.h"
#include "fonts/DejaVuSansBook32.h"

#define MW 360
#define MH 360

static uint8_t  memory[MH][MW][3];
static uint8_t  command, madctl, colmod, params[8], part[3];
static int      params_n, part_n, commands, three_pairs;
static bool     display_on;
static uint16_t sc, ec, sp, ep, column, page;

static void pixel(const uint8_t *b)
{
    const bool swap = madctl & 0x20;
    int        x = swap ? page : column, y = swap ? column : page;
    if (madctl & 0x40) x = MW - 1 - x;
    if (madctl & 0x80) y = MH - 1 - y;
    if (x >= 0 && x < MW && y >= 0 && y < MH) memcpy(memory[y][x], b, 3);
    if (++column > ec) {
        column = sc;
        if (++page > ep) page = sp;
    }
}

static void bus_command(struct _dgx_bus_protocols_t *bus, uint8_t value)
{
    (void)bus;
    command = value, params_n = 0, part_n = 0, ++commands;
    if (value == 0x2C) {
        column = sc, page = sp;
        if (sp == ep && ec / 2 - sc / 2 == 2) ++three_pairs;
    }
    if (value == 0x29) display_on = true;
}

static void bus_data(struct _dgx_bus_protocols_t *bus, const uint8_t *data, uint32_t bits)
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
        if (command == 0x2A && n == 4) sc = (uint16_t)(params[0] << 8 | params[1]), ec = (uint16_t)(params[2] << 8 | params[3]);
        if (command == 0x2B && n == 4) sp = (uint16_t)(params[0] << 8 | params[1]), ep = (uint16_t)(params[2] << 8 | params[3]);
        if (command == 0x36 && n == 1) madctl = params[0];
        if (command == 0x3A && n == 1) colmod = params[0];
    }
}

static void bus_sync(struct _dgx_bus_protocols_t *bus)
{
    (void)bus;
}

/* where a point of the screen shows on the upright glass: the axes swapped first, then x and y mirrored */
static void on_glass(const dgx_screen_t *scr, int x, int y, int *gx, int *gy)
{
    const int ax = scr->swap_xy ? y : x, ay = scr->swap_xy ? x : y;
    *gx          = scr->dir_x == DgxScreenRightLeft ? MW - 1 - ax : ax;
    *gy          = scr->dir_y == DgxScreenBottomTop ? MH - 1 - ay : ay;
}

static void turn(dgx_screen_t *scr, int way)
{
    dgx_screen_orientation(scr, way & 1 ? DgxScreenRightLeft : DgxScreenLeftRight, way & 2 ? DgxScreenBottomTop : DgxScreenTopBottom, (way & 4) != 0);
}

/* the pixel of the memory, as a color of the depth */
static uint32_t memory_color(int gx, int gy, int bits)
{
    const uint8_t *m = memory[gy][gx];
    return bits == 18 ? (uint32_t)m[0] << 16 | (uint32_t)m[1] << 8 | m[2] : (uint32_t)m[0] << 8 | m[1];
}

/* letters, runs one row high of every width from every column of a pair, and a rectangle: the same on both screens */
static void drawing(dgx_screen_t *scr, int bits)
{
    const uint32_t ink = bits == 18 ? dgx_rgb_to_18(250, 200, 100) : dgx_rgb_to_16(250, 200, 100);
    const uint32_t red = bits == 18 ? dgx_rgb_to_18(255, 0, 0) : dgx_rgb_to_16(255, 0, 0);
    dgx_fill_rectangle(scr, 0, 0, scr->width, scr->height, 0);
    const dgx_font_context_t ctx = {.scr = scr, .font = &DejaVuSansBook32, .color = ink};
    dgx_font_draw(&ctx, 10, 60, "Bab 0123 xyz");
    for (int w = 1; w <= 12; ++w)
        for (int shift = 0; shift < 2; ++shift)
            for (int r = 0; r < 6; ++r) dgx_fill_rectangle(scr, 20 + w * 25 + shift, 120 + shift * 10 + r, w, 1, ink);
    dgx_fill_rectangle(scr, 101, 200, 5, 30, red);
    dgx_screen_wait(scr);
}

/* in every orientation and depth, what the panel holds is what a virtual screen holds, and no window of three pairs went */
static void drawings(dgx_bus_protocols_t *bus, int bits)
{
    dgx_screen_t *scr = dgx_gc9b72_init(bus, GPIO_NUM_NC, GPIO_NUM_NC, (uint8_t)bits, DgxScreenRGB);
    dgx_screen_t *ref = dgx_vscreen_init(MW, MH, (uint8_t)bits, DgxScreenRGB);
    CHECK(scr && ref);
    if (!scr || !ref) return;
    for (int way = 0; way < 8; ++way) {
        turn(scr, way);
        three_pairs = 0;
        drawing(scr, bits);
        drawing(ref, bits);
        CHECK(three_pairs == 0);
        int wrong = 0;
        for (int y = 0; y < MH; ++y)
            for (int x = 0; x < MW; ++x) {
                int gx, gy;
                on_glass(scr, x, y, &gx, &gy);
                if (memory_color(gx, gy, bits) != dgx_get_pixel(ref, x, y)) ++wrong;
            }
        CHECK(wrong == 0);
    }
    dgx_screen_destroy(&ref);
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
    /* a depth the controller is not set up for gives no screen, and nothing is sent */
    CHECK(dgx_gc9b72_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 12, DgxScreenRGB) == NULL && commands == 0);
    CHECK(dgx_gc9b72_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 24, DgxScreenRGB) == NULL && commands == 0);
    madctl = 0xff, colmod = 0, display_on = false;
    dgx_screen_t *scr = dgx_gc9b72_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB);
    CHECK(scr && scr->width == MW && scr->height == MH);
    CHECK(madctl == 0x00 && colmod == 0x55 && display_on);
    /* points at the corners and inside, each of its own color, found on the glass where the turn puts them */
    for (int way = 0; way < 8 && scr; ++way) {
        turn(scr, way);
        const int pts[5][2] = {{0, 0}, {MW - 1, 0}, {0, MH - 1}, {MW - 1, MH - 1}, {37, 101}};
        for (int i = 0; i < 5; ++i) {
            const uint16_t color = (uint16_t)(0x1111 * (way + 1) + i);
            dgx_set_pixel(scr, pts[i][0], pts[i][1], color);
            int gx, gy;
            on_glass(scr, pts[i][0], pts[i][1], &gx, &gy);
            CHECK(memory_color(gx, gy, 16) == color);
        }
    }
    dgx_screen_destroy(&scr);
    drawings(&bus, 16);
    drawings(&bus, 18);
    /* 18 bits a pixel; the colors turned the other way by the BGR bit */
    colmod = 0;
    scr = dgx_gc9b72_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 18, DgxScreenRGB);
    CHECK(scr && colmod == 0x66);
    dgx_screen_destroy(&scr);
    madctl = 0xff;
    scr    = dgx_gc9b72_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenBGR);
    CHECK(scr && madctl == 0x08);
    dgx_screen_destroy(&scr);
    CHECK_DONE();
}

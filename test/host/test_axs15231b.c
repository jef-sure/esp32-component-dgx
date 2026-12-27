/*
 * The AXS15231B driver against a model of its controller. The controller
 * stores its picture by blocks of 4x4 pixels, so every window the driver
 * sends must start and end on whole blocks, whatever is drawn: points, lines
 * one pixel wide, rectangles at any place, text, fills. The pixels of a
 * window go in pieces of whole rows. MADCTL never swaps the axes, which the
 * controller does not do on QSPI; the driver lays the picture onto the glass
 * itself, and the glass must show what a panel turned by MADCTL shows for the
 * same drawing, in all eight orientations. Sent again whole, the picture
 * changes nothing on the glass, and a turn changes nothing on it either. The
 * model: memory of the size of the glass, MADCTL as the window on the
 * computer has it (MV exchanges the counters, MX turns the columns of the
 * memory, MY its rows).
 *
 * Then the same panel without the picture in memory, sent by bands: the
 * windows are whole blocks still, and what is drawn into the pieces is on
 * the glass where that orientation has it.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"

#include "driver/gpio.h" /* the waits of the init table, for nothing on the host */
#include "drivers/dgx_lcd_init.c"
/* the panel and the driver both name their log tag TAG */
#define TAG TAG_PANEL
#include "drivers/panel.c"
#undef TAG
#include "drivers/axs15231b.c"
#include "drivers/te.c"

#include "dgx_bands.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_overlay.h"
#include "fonts/GLCD5x7.h"

/* ---- the controller ---- */

#define GW 320
#define GH 480
static uint8_t  glass[GH][GW][2];
static uint8_t  command, madctl, params[8], part[2];
static int      params_n, part_n, bad_windows, bad_pieces, swapped, outside, commands;
static bool     display_on, writing;
static uint16_t sc, ec, sp, ep, column, page;

static void pixel(const uint8_t *b)
{
    const bool swap = madctl & 0x20;
    int        x = swap ? page : column, y = swap ? column : page;
    if (madctl & 0x40) x = GW - 1 - x;
    if (madctl & 0x80) y = GH - 1 - y;
    if (x >= 0 && x < GW && y >= 0 && y < GH) glass[y][x][0] = b[0], glass[y][x][1] = b[1];
    else ++outside;
    if (++column > ec) {
        column = sc;
        if (++page > ep) page = sp;
    }
}

static void bus_command(struct dgx_bus_protocols_t *bus, uint8_t value)
{
    (void)bus;
    command = value, params_n = 0, part_n = 0, ++commands;
    writing = value == 0x2C;
    if (value == 0x2C) {
        column = sc, page = sp;
        if ((sc & 3) || (ec & 3) != 3 || (sp & 3) || (ep & 3) != 3) ++bad_windows;
    }
    if (value == 0x28 || value == 0x29) display_on = value == 0x29;
}

static void bus_data(struct dgx_bus_protocols_t *bus, const uint8_t *data, uint32_t bits)
{
    (void)bus;
    for (uint32_t i = 0; i < bits / 8; ++i) {
        if (writing) {
            part[part_n++] = data[i];
            if (part_n == 2) pixel(part), part_n = 0;
            continue;
        }
        if (params_n < (int)sizeof(params)) params[params_n] = data[i];
        const int n = ++params_n;
        if (command == 0x2A && n == 4) sc = (uint16_t)(params[0] << 8 | params[1]), ec = (uint16_t)(params[2] << 8 | params[3]);
        if (command == 0x2B && n == 4) sp = (uint16_t)(params[0] << 8 | params[1]), ep = (uint16_t)(params[2] << 8 | params[3]);
        if (command == 0x36 && n == 1) {
            madctl = params[0];
            if (madctl & 0x20) ++swapped;
        }
    }
    /* a piece of pixels ends where a row of the window ends */
    if (writing && (part_n || column != sc)) ++bad_pieces;
}

static void bus_sync(struct dgx_bus_protocols_t *bus)
{
    (void)bus;
}

/* the picture sent again whole changes nothing on the glass: the glass shows what the picture has */
static bool glass_is_picture(dgx_screen_t *scr)
{
    static uint8_t before[GH][GW][2];
    memcpy(before, glass, sizeof(glass));
    scr->update_screen(scr, 0, scr->width - 1, 0, scr->height - 1);
    return !memcmp(before, glass, sizeof(glass));
}

static bool glass_black(void)
{
    for (int y = 0; y < GH; ++y)
        for (int x = 0; x < GW; ++x)
            if (glass[y][x][0] || glass[y][x][1]) return false;
    return true;
}

static const struct {
    dgx_orientation_t x, y;
    bool              swap;
} ways[] = {
    {DgxScreenLeftRight, DgxScreenTopBottom, false},
    {DgxScreenRightLeft, DgxScreenTopBottom, false},
    {DgxScreenLeftRight, DgxScreenBottomTop, false},
    {DgxScreenRightLeft, DgxScreenBottomTop, false},
    {DgxScreenLeftRight, DgxScreenTopBottom, true },
    {DgxScreenRightLeft, DgxScreenTopBottom, true },
    {DgxScreenLeftRight, DgxScreenBottomTop, true },
    {DgxScreenRightLeft, DgxScreenBottomTop, true },
};

/* what a controller of blocks draws wrong when it is sent as it is: points, lines one pixel wide, rectangles anywhere */
static void draw_scene(dgx_screen_t *scr)
{
    const uint32_t white = dgx_rgb_to_16(255, 255, 255), red = dgx_rgb_to_16(255, 0, 0), green = dgx_rgb_to_16(0, 255, 0);
    for (int i = 0; i < 9; ++i) dgx_set_pixel(scr, 31 + i, 41 + 2 * i, white);
    dgx_fill_rectangle(scr, 51, 61, 1, 37, red);
    dgx_fill_rectangle(scr, 63, 70, 41, 1, green);
    dgx_fill_rectangle(scr, 77, 101, 41, 31, white);
    dgx_draw_line(scr, 5, 200, 201, 251, red);
    dgx_draw_circle(scr, 140, 150, 41, green);
    /* fills on whole blocks go to the glass by the color itself, in every orientation */
    dgx_fill_rectangle(scr, 40, 120, 100, 60, dgx_rgb_to_16(0, 200, 100));
    dgx_fill_rectangle(scr, 8, 236, scr->width - 16, 4, red);
    dgx_fill_rectangle(scr, 0, 0, 12, 8, dgx_rgb_to_16(20, 40, 200));
    const dgx_font_context_t ctx = {.scr = scr, .font = &GLCD5x7, .color = white, .scale = 3};
    dgx_font_draw(&ctx, 33, 290, "F 0.12");
    /* the same inside one batch */
    dgx_screen_batch_begin(scr);
    for (int i = 0; i < 9; ++i) dgx_set_pixel(scr, 101 + i, 21, red);
    dgx_fill_rectangle(scr, 120, 20, 40, 40, green);
    dgx_fill_rectangle(scr, 201, 17, 3, 61, white);
    dgx_screen_batch_end(scr);
}

/* ---- by bands: the queue of the bus, sending when it is waited for, as late as can be ---- */

struct dgx_qspi_queue_t
{
    dgx_bus_protocols_t *bus;
    uint32_t             most;
    int                  on_way;
    struct {
        uint8_t        columns[4], rows[4];
        const uint8_t *pixels;
        uint32_t       bytes;
    } piece[DGX_QSPI_QUEUE_PIECES];
};
static int  queues, bad_order;
static bool queue_refused;

dgx_qspi_queue_t *dgx_qspi_queue_new(dgx_bus_protocols_t *bus, uint32_t most)
{
    if (queue_refused) return NULL;
    dgx_qspi_queue_t *queue = calloc(1, sizeof(*queue));
    queue->bus = bus, queue->most = most;
    ++queues;
    return queue;
}

void dgx_qspi_queue_free(dgx_qspi_queue_t *queue)
{
    if (!queue) return;
    dgx_qspi_queue_wait(queue, 0);
    --queues;
    free(queue);
}

void dgx_qspi_queue_send(dgx_qspi_queue_t *queue, const uint8_t columns[4], const uint8_t rows[4], const uint8_t *pixels, uint32_t bytes, int64_t at_us)
{
    dgx_qspi_queue_wait(queue, DGX_QSPI_QUEUE_PIECES - 1);
    CHECK(bytes <= queue->most);
    memcpy(queue->piece[queue->on_way].columns, columns, 4);
    memcpy(queue->piece[queue->on_way].rows, rows, 4);
    queue->piece[queue->on_way].pixels  = pixels;
    queue->piece[queue->on_way++].bytes = bytes;
}

void dgx_qspi_queue_wait(dgx_qspi_queue_t *queue, int left)
{
    while (queue->on_way > left) {
        bus_command(queue->bus, 0x2A), bus_data(queue->bus, queue->piece[0].columns, 32);
        bus_command(queue->bus, 0x2B), bus_data(queue->bus, queue->piece[0].rows, 32);
        bus_command(queue->bus, 0x2C), bus_data(queue->bus, queue->piece[0].pixels, queue->piece[0].bytes * 8);
        memmove(queue->piece, queue->piece + 1, sizeof(queue->piece[0]) * (size_t)--queue->on_way);
    }
}

uint32_t dgx_qspi_queue_us(const dgx_qspi_queue_t *queue, uint32_t bytes)
{
    return 65 + bytes / 20;
}

/* a command of the driver itself while a piece is on its way would land between its window and its pixels */
static dgx_screen_t *by_bands;
static void bus_command_alone(struct dgx_bus_protocols_t *bus, uint8_t value)
{
    if (by_bands && ((dgx_axs15231b_bands_t *)by_bands)->queue->on_way) ++bad_order;
    bus_command(bus, value);
}

static uint16_t picture_color(int x, int y, int turn)
{
    return (uint16_t)(x * 97 + y * 31 * 257 + turn * 4001);
}

static int draw_bands(dgx_screen_t *scr, int turn)
{
    int        pieces = 0;
    dgx_band_t band;
    if (!dgx_bands_begin(scr)) return 0;
    for (; dgx_bands_next(scr, &band); ++pieces)
        for (int y = 0; y < band.h; ++y)
            for (int x = 0; x < band.w; ++x) dgx_set_pixel(band.scr, x, y, picture_color(band.x + x, band.y + y, turn));
    dgx_screen_wait(scr);
    return pieces;
}

/* whether a pixel of the screen has its color where that orientation has it on the glass */
static bool on_glass(const dgx_screen_t *scr, int x, int y, uint32_t color)
{
    int gx = scr->swap_xy ? y : x, gy = scr->swap_xy ? x : y;
    if (scr->dir_x == DgxScreenRightLeft) gx = GW - 1 - gx;
    if (scr->dir_y == DgxScreenBottomTop) gy = GH - 1 - gy;
    return glass[gy][gx][0] == color >> 8 && glass[gy][gx][1] == (color & 0xff);
}

static void test_bands(dgx_bus_protocols_t *bus, uint32_t buffer_len)
{
    const dgx_axs15231b_options_t options = {.no_copy = true, .tear_free = true, .te = 38};
    bus->buffer_len    = buffer_len;
    bus->write_command = bus_command_alone;
    bad_windows = bad_pieces = swapped = outside = bad_order = 0, display_on = false, madctl = 0xff;
    memset(glass, 0x55, sizeof(glass));
    dgx_screen_t *scr = dgx_axs15231b_init_with(bus, GPIO_NUM_NC, (gpio_num_t)1, 16, DgxScreenRGB, DGX_AXS15231B_320X480, &options);
    CHECK(scr && scr->width == GW && scr->height == GH && queues == 1);
    if (!scr) return;
    by_bands = scr;
    CHECK(madctl == 0x00 && display_on && glass_black());
    dgx_axs15231b_bands_t *b = (dgx_axs15231b_bands_t *)scr;

    /* what is drawn on the screen itself goes nowhere */
    const int before = commands;
    CHECK(!dgx_bands_begin(scr) && dgx_bands_mark(scr, 0, 0, 9, 9) == ESP_ERR_INVALID_STATE);
    CHECK(dgx_bands_start(scr) == ESP_OK && !dgx_bands_begin(scr));
    draw_scene(scr);
    CHECK(commands == before && !dgx_screen_is_readable(scr));
    CHECK(dgx_screen_backlight(scr, false) == ESP_OK && dgx_screen_backlight(scr, true) == ESP_OK);
    CHECK(dgx_screen_brightness(scr, 0x80) == ESP_ERR_NOT_SUPPORTED);

    for (int w = 0; w < 8; ++w) {
        static uint8_t kept[GH][GW][2];
        memcpy(kept, glass, sizeof(glass));
        CHECK(dgx_screen_orientation(scr, ways[w].x, ways[w].y, ways[w].swap) == ESP_OK);
        const bool across = ways[w].swap;
        CHECK(scr->width == (across ? GH : GW) && scr->height == (across ? GW : GH));
        CHECK(!dgx_bands_begin(scr) && !memcmp(kept, glass, sizeof(glass))); /* a turn marks nothing and keeps the glass */
        dgx_bands_mark(scr, 0, 0, scr->width, scr->height);
        CHECK(draw_bands(scr, w) == GH / 16);
        int right = 0;
        for (int y = 0; y < scr->height; ++y)
            for (int x = 0; x < scr->width; ++x) right += on_glass(scr, x, y, picture_color(x, y, w));
        CHECK(right == GW * GH);
        /* a part: changed inside its bands, to whole blocks, the rest as it was */
        dgx_bands_mark(scr, 101, 50, 31, 21);
        CHECK(draw_bands(scr, w + 8) == (across ? 3 : 2));
        right = 0;
        for (int y = 0; y < scr->height; ++y)
            for (int x = 0; x < scr->width; ++x) {
                const bool in = across ? x >= 96 && x < 144 && y >= 48 && y < 72 : x >= 100 && x < 132 && y >= 48 && y < 80;
                right += on_glass(scr, x, y, picture_color(x, y, in ? w + 8 : w));
            }
        CHECK(right == GW * GH);

        dgx_bands_scan_t scan = {0};
        b->te.end_us = 0;
        CHECK(!dgx_axs15231b_bands_scan(b, &scan)); /* no pulse has come */
        b->te.end_us = -3000, b->te.period_us = 16669, b->te.pulse_us = 600;
        CHECK(dgx_axs15231b_bands_scan(b, &scan));
        CHECK(scan.at_us == -3000 && scan.period_us == 16669 && scan.pause_us == 600 && scan.margin_us > 0);
        CHECK(scan.reversed == (ways[w].y == DgxScreenBottomTop));
        b->te.end_us = 0;

        /* a layer is mixed into the pieces before they are laid, and drawn without a mark */
        dgx_screen_t *layer = dgx_vscreen_init(40, 30, 8, DgxScreenRGB);
        uint16_t      lut[256];
        for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)(i * 7919);
        dgx_bands_mark(scr, 0, 0, scr->width, scr->height);
        draw_bands(scr, w);
        CHECK(dgx_overlay_set(scr, layer, 101, 53, lut, 255) == ESP_OK);
        dgx_fill_rectangle(layer, 3, 4, 30, 20, 9);
        CHECK(draw_bands(scr, w) > 0);
        right = 0;
        for (int y = 0; y < scr->height; ++y)
            for (int x = 0; x < scr->width; ++x) {
                const bool in = x >= 104 && x < 134 && y >= 57 && y < 77;
                right += on_glass(scr, x, y, in ? lut[9] : picture_color(x, y, w));
            }
        CHECK(right == GW * GH);
        dgx_overlay_clear(scr);
        dgx_screen_destroy(&layer);
        draw_bands(scr, w); /* what the layer lay over is drawn anew */
    }

    /* a frame left halfway, its pieces on their way: the display is switched and turned once they are out */
    dgx_bands_mark(scr, 0, 0, scr->width, scr->height);
    dgx_band_t left;
    CHECK(dgx_bands_begin(scr) && dgx_bands_next(scr, &left) && dgx_bands_next(scr, &left) && dgx_bands_next(scr, &left) && b->queue->on_way);
    CHECK(dgx_screen_display(scr, false) == ESP_OK && !display_on && dgx_screen_display(scr, true) == ESP_OK && display_on);
    dgx_bands_stop(scr);
    CHECK(!scr->bands && !dgx_bands_begin(scr) && dgx_bands_start(scr) == ESP_OK);

    CHECK(bad_windows == 0 && bad_pieces == 0 && swapped == 0 && outside == 0 && bad_order == 0 && madctl == 0x00);
    by_bands = NULL;
    dgx_screen_destroy(&scr);
    CHECK(scr == NULL && queues == 0);
    bus->write_command = bus_command;
}

int main(void)
{
    static uint8_t      buffer[32000];
    static uint8_t      reference[GH][GW][2];
    dgx_bus_protocols_t bus = {.bus_type         = DGX_BUS_QSPI,
                               .write_command    = bus_command,
                               .write_data       = bus_data,
                               .write_data_async = bus_data,
                               .sync_write       = bus_sync,
                               .buffer           = buffer,
                               .buffer_len       = 16000};
    /* a depth not set up, or a glass there is none of, gives no screen, and nothing is sent */
    CHECK(dgx_axs15231b_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 18, DgxScreenRGB, DGX_AXS15231B_320X480) == NULL && commands == 0);
    CHECK(dgx_axs15231b_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, (dgx_axs15231b_resolution_t)0) == NULL && commands == 0);
    CHECK(dgx_axs15231b_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, (dgx_axs15231b_resolution_t)2) == NULL && commands == 0);

    /* a panel of the same glass turned by MADCTL, for what the glass must show */
    const dgx_panel_t turned = {.name = "turned", .width = GW, .height = GH, .colmod = {0, 0x55}, .init = axs15231b_init_cmds};

    for (size_t w = 0; w < sizeof(ways) / sizeof(ways[0]); ++w) {
        memset(glass, 0x55, sizeof(glass));
        dgx_screen_t *ref = dgx_panel_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, &turned);
        CHECK(ref != NULL);
        if (!ref) continue;
        CHECK(dgx_screen_orientation(ref, ways[w].x, ways[w].y, ways[w].swap) == ESP_OK);
        dgx_fill_rectangle(ref, 0, 0, ref->width, ref->height, 0);
        draw_scene(ref);
        memcpy(reference, glass, sizeof(glass));
        dgx_screen_destroy(&ref);

        memset(glass, 0x55, sizeof(glass));
        bad_windows = bad_pieces = swapped = outside = 0, display_on = false, madctl = 0xff;
        dgx_screen_t *scr = dgx_axs15231b_init(&bus, GPIO_NUM_NC, (gpio_num_t)1, 16, DgxScreenRGB, DGX_AXS15231B_320X480);
        CHECK(scr && scr->width == GW && scr->height == GH);
        if (!scr) continue;
        /* upright, the glass black and the display on */
        CHECK(madctl == 0x00 && display_on && glass_black());
        CHECK(dgx_screen_orientation(scr, ways[w].x, ways[w].y, ways[w].swap) == ESP_OK);
        CHECK(scr->width == (ways[w].swap ? GH : GW) && glass_black());
        draw_scene(scr);
        CHECK(!memcmp(glass, reference, sizeof(glass)));
        CHECK(glass_is_picture(scr));
        CHECK(bad_windows == 0 && bad_pieces == 0 && swapped == 0 && outside == 0 && madctl == 0x00);
        /* a point is on the glass where the picture has it */
        CHECK(dgx_get_pixel(scr, 31, 41) == dgx_rgb_to_16(255, 255, 255) && dgx_get_pixel(scr, 51, 97) == dgx_rgb_to_16(255, 0, 0));
        dgx_screen_destroy(&scr);
        CHECK(scr == NULL);
    }

    /* the controls: the backlight by its line, the display on and off, no brightness of its own */
    {
        dgx_screen_t *scr = dgx_axs15231b_init(&bus, GPIO_NUM_NC, (gpio_num_t)1, 16, DgxScreenRGB, DGX_AXS15231B_320X480);
        CHECK(scr != NULL);
        CHECK(dgx_screen_backlight(scr, false) == ESP_OK && dgx_screen_backlight(scr, true) == ESP_OK);
        CHECK(dgx_screen_brightness(scr, 0x80) == ESP_ERR_NOT_SUPPORTED);
        CHECK(dgx_screen_display(scr, false) == ESP_OK && !display_on);
        CHECK(dgx_screen_display(scr, true) == ESP_OK && display_on);
        dgx_screen_destroy(&scr);
        scr = dgx_axs15231b_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_AXS15231B_320X480);
        CHECK(scr && dgx_screen_backlight(scr, true) == ESP_ERR_NOT_SUPPORTED);
        dgx_screen_destroy(&scr);
    }

    /* a turn keeps the glass; drawn turned, the glass still shows the picture */
    {
        static const int chain[] = {1, 5, 2, 7, 4, 3, 6, 0, 6, 5, 3, 1, 7, 2, 4, 0};
        memset(glass, 0x55, sizeof(glass));
        bad_windows = bad_pieces = swapped = outside = 0;
        dgx_screen_t *scr = dgx_axs15231b_init(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_AXS15231B_320X480);
        CHECK(scr != NULL);
        if (scr) {
            draw_scene(scr);
            int kept = 0;
            for (size_t c = 0; c < sizeof(chain) / sizeof(chain[0]); ++c) {
                const int     w = chain[c];
                static uint8_t before[GH][GW][2];
                memcpy(before, glass, sizeof(glass));
                CHECK(dgx_screen_orientation(scr, ways[w].x, ways[w].y, ways[w].swap) == ESP_OK);
                CHECK(scr->width == (ways[w].swap ? GH : GW));
                kept += !memcmp(before, glass, sizeof(glass)) && glass_is_picture(scr);
                dgx_set_pixel(scr, 3 + (int)c, 5, dgx_rgb_to_16(255, 255, 255));
                dgx_fill_rectangle(scr, 11, 13 + (int)c, 7, 3, dgx_rgb_to_16(255, 0, 0));
                kept += glass_is_picture(scr);
            }
            CHECK(kept == 2 * (int)(sizeof(chain) / sizeof(chain[0])));
            CHECK(bad_windows == 0 && bad_pieces == 0 && swapped == 0 && outside == 0);
            dgx_screen_destroy(&scr);
        }
    }
    /* one band of three in the buffer of the bus, all of them, none */
    test_bands(&bus, 19000);
    test_bands(&bus, 32000);
    test_bands(&bus, 4000);
    /* refused before anything is sent: a depth and a glass there are none of, a bus with no queue, the TE line for the copy */
    {
        const dgx_axs15231b_options_t none = {0}, no_copy = {.no_copy = true}, copy_in_step = {.tear_free = true, .te = 38};
        commands = 0;
        CHECK(!dgx_axs15231b_init_with(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 18, DgxScreenRGB, DGX_AXS15231B_320X480, &no_copy));
        CHECK(!dgx_axs15231b_init_with(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, (dgx_axs15231b_resolution_t)2, &no_copy));
        CHECK(!dgx_axs15231b_init_with(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_AXS15231B_320X480, &copy_in_step));
        queue_refused = true;
        CHECK(!dgx_axs15231b_init_with(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_AXS15231B_320X480, &no_copy));
        queue_refused = false;
        CHECK(commands == 0 && queues == 0);
        /* one with a copy takes the bands as any other screen */
        dgx_screen_t *usual = dgx_axs15231b_init_with(&bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_AXS15231B_320X480, &none);
        CHECK(usual && dgx_bands_start(usual) == ESP_OK && dgx_bands_mark(usual, 33, 41, 200, 100) == ESP_OK);
        CHECK(draw_bands(usual, 3) == 7 && glass_is_picture(usual) && dgx_get_pixel(usual, 34, 42) == picture_color(34, 42, 3));
        dgx_screen_destroy(&usual);
    }
    CHECK_DONE();
}

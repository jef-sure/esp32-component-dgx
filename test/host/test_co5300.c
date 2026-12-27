/*
 * The CO5300 driver against a model of its controller. The controller draws
 * a window right only from an even column and row to odd ones, so every
 * window the driver sends must be such a one, whatever is drawn: points,
 * lines one pixel wide, rectangles at odd places, text, fills. The glass must
 * show what the picture in memory has: sent again whole, the picture changes
 * nothing on it. A turn changes nothing on the glass either, in all eight
 * orientations of all four glasses, two of them not square. All of it again
 * with tear_free, where the rows go in the order of the scan of the panel: MY
 * off where the axes are not swapped, the rows sent from the last. The model: 480
 * columns of memory whatever the glass, the rows of the glass, MADCTL as the
 * window on the computer has it (MV exchanges the counters, MX turns the
 * columns of the memory, MY its rows).
 *
 * Then the same glasses without the picture in memory, sent by bands: what is
 * marked is drawn and comes to its place in all eight orientations, the rest
 * of the glass stays, and the scan is told to run the way it does.
 *
 * The times tear_free lets a write start at are held against a scan that
 * stands still for the length of the pulse between two passes.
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
#include "drivers/co5300.c"
#include "drivers/te.c"

#include "dgx_bands.h"
#include "dgx_overlay.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "fonts/GLCD5x7.h"

/* ---- the controller ---- */

#define MW 480
static int      mh;
static uint8_t  glass[480][MW][2];
static uint8_t  command, madctl, params[8], part[2], brightness;
static int      params_n, part_n, bad_windows, outside, commands;
static bool     display_on;
static uint16_t sc, ec, sp, ep, column, page;

static void pixel(const uint8_t *b)
{
    const bool swap = madctl & 0x20;
    int        x = swap ? page : column, y = swap ? column : page;
    if (madctl & 0x40) x = MW - 1 - x;
    if (madctl & 0x80) y = mh - 1 - y;
    if (x >= 0 && x < MW && y >= 0 && y < mh) glass[y][x][0] = b[0], glass[y][x][1] = b[1];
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
    if (value == 0x2C) {
        column = sc, page = sp;
        if ((sc & 1) || !(ec & 1) || (sp & 1) || !(ep & 1)) ++bad_windows;
    }
    if (value == 0x28 || value == 0x29) display_on = value == 0x29;
}

static void bus_data(struct dgx_bus_protocols_t *bus, const uint8_t *data, uint32_t bits)
{
    (void)bus;
    for (uint32_t i = 0; i < bits / 8; ++i) {
        if (command == 0x2C || command == 0x3C) {
            part[part_n++] = data[i];
            if (part_n == 2) pixel(part), part_n = 0;
            continue;
        }
        if (params_n < (int)sizeof(params)) params[params_n] = data[i];
        const int n = ++params_n;
        if (command == 0x2A && n == 4) sc = (uint16_t)(params[0] << 8 | params[1]), ec = (uint16_t)(params[2] << 8 | params[3]);
        if (command == 0x2B && n == 4) sp = (uint16_t)(params[0] << 8 | params[1]), ep = (uint16_t)(params[2] << 8 | params[3]);
        if (command == 0x36 && n == 1) madctl = params[0];
        if (command == 0x51 && n == 1) brightness = params[0];
    }
}

static void bus_sync(struct dgx_bus_protocols_t *bus)
{
    (void)bus;
}

/* the picture sent again whole changes nothing on the glass: the glass shows what the picture has */
static bool glass_is_picture(dgx_screen_t *scr)
{
    static uint8_t before[480][MW][2];
    memcpy(before, glass, sizeof(glass));
    scr->update_screen(scr, 0, scr->width - 1, 0, scr->height - 1);
    return !memcmp(before, glass, sizeof(glass));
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

/*
 * A scan passes the rows in the period without its pause, and the write
 * starts at the first or the last time it is let. Row by row, the write must
 * come to a row when the scan has left it and be done with it before the next
 * scan comes: 466 rows, 60 Hz and a pause of 553 us, as measured on the glass.
 */
static void test_start_span(void)
{
    const int     rows   = 466;
    const int32_t period = 16675, pulse = 553;
    const double  line   = (double)(period - pulse) / rows;
    long          windows = 0, met = 0, nowhere = 0;
    for (int g0 = 0; g0 < rows; g0 += 14)
        for (int g1 = g0 + 1; g1 < rows; g1 += 14)
            for (int width = 2; width <= 466; width += 58) {
                const double  byte_us  = width & 4 ? 0.051 : 0.026; /* 40 and 80 MHz */
                const int64_t duration = (int64_t)((g1 - g0 + 1) * width * 2 * byte_us);
                int64_t       at[2];
                ++windows;
                if (!dgx_co5300_start_span(rows, g0, g1, period, pulse, duration, &at[0], &at[1])) {
                    ++nowhere;
                    continue;
                }
                for (int k = 0; k < 2; ++k)
                    for (int r = g0; r <= g1; ++r) {
                        const double row = (double)duration / (g1 - g0 + 1), from = at[k] + (r - g0) * row, to = from + row;
                        if (from < (r + 1) * line || to > period + r * line) {
                            ++met;
                            break;
                        }
                    }
            }
    CHECK(windows > 4000 && met == 0 && nowhere == 0);
    int64_t first, last;
    /* the whole glass in the time it takes at 40 MHz starts well behind the scan; in more than two periods it has no time */
    CHECK(dgx_co5300_start_span(rows, 0, rows - 1, period, pulse, 22200, &first, &last) && first > 0 && last < period);
    CHECK(!dgx_co5300_start_span(rows, 0, rows - 1, period, pulse, 2 * period, &first, &last));
    /* a glass whose pulse has not been seen yet is reckoned with no pause */
    CHECK(dgx_co5300_start_span(rows, 0, 99, period, 0, 5000, &first, &last));
}

/* ---- by bands: the queue of the bus, sending at once ---- */

struct dgx_qspi_queue_t
{
    dgx_bus_protocols_t *bus;
    uint32_t             most;
    int                  on_way;
};
static int queues;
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
    --queues;
    free(queue);
}

void dgx_qspi_queue_send(dgx_qspi_queue_t *queue, const uint8_t columns[4], const uint8_t rows[4], const uint8_t *pixels, uint32_t bytes, int64_t at_us)
{
    CHECK(bytes <= queue->most && queue->on_way < DGX_QSPI_QUEUE_PIECES);
    ++queue->on_way;
    bus_command(queue->bus, 0x2A), bus_data(queue->bus, columns, 32);
    bus_command(queue->bus, 0x2B), bus_data(queue->bus, rows, 32);
    bus_command(queue->bus, 0x2C), bus_data(queue->bus, pixels, bytes * 8);
}

void dgx_qspi_queue_wait(dgx_qspi_queue_t *queue, int left)
{
    if (queue->on_way > left) queue->on_way = left;
}

uint32_t dgx_qspi_queue_us(const dgx_qspi_queue_t *queue, uint32_t bytes)
{
    return 35 + bytes / 40;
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
    return pieces;
}

/* whether a pixel of the screen has its color on the glass, by MADCTL and where the screen lies in the window's addresses */
static bool on_glass(int x, int y, uint32_t color, uint8_t m, int x0, int y0)
{
    int c = x + x0, p = y + y0;
    int gx = m & 0x20 ? p : c, gy = m & 0x20 ? c : p;
    if (m & 0x40) gx = MW - 1 - gx;
    if (m & 0x80) gy = mh - 1 - gy;
    return glass[gy][gx][0] == color >> 8 && glass[gy][gx][1] == (color & 0xff);
}

static void test_bands(dgx_bus_protocols_t *bus, dgx_co5300_resolution_t resolution, int height)
{
    mh = height, bad_windows = 0, outside = 0, display_on = false;
    memset(glass, 0x55, sizeof(glass));
    const dgx_co5300_options_t options = {.tear_free = true, .te = 9, .no_copy = true};
    dgx_screen_t              *scr     = dgx_co5300_init_with(bus, GPIO_NUM_NC, 16, DgxScreenRGB, resolution, &options);
    CHECK(scr != NULL);
    if (!scr) return;
    CHECK(display_on && queues == 1);
    dgx_co5300_bands_t *b = (dgx_co5300_bands_t *)scr;

    /* nothing marked, nothing sent; what is drawn on the screen itself goes nowhere */
    const int before = commands;
    CHECK(!dgx_bands_begin(scr) && dgx_bands_mark(scr, 0, 0, 9, 9) == ESP_ERR_INVALID_STATE);
    CHECK(dgx_bands_start(scr) == ESP_OK && dgx_bands_start(scr) == ESP_OK);
    CHECK(!dgx_bands_begin(scr));
    dgx_fill_rectangle(scr, 0, 0, 50, 50, 0xffff);
    dgx_set_pixel(scr, 1, 1, 0xffff);
    dgx_draw_line(scr, 3, 3, 90, 70, 0xffff);
    dgx_draw_circle(scr, 80, 80, 20, 0xffff);
    dgx_fill_circle(scr, 80, 80, 20, 0xffff);
    const dgx_font_context_t ctx = {.scr = scr, .font = &GLCD5x7, .color = 0xffff, .scale = 3};
    dgx_font_draw(&ctx, 33, 60, "F 0.12");
    CHECK(commands == before && !dgx_screen_is_readable(scr));
    CHECK(dgx_screen_brightness(scr, 0x41) == ESP_OK && brightness == 0x41);
    CHECK(dgx_screen_display(scr, false) == ESP_OK && !display_on);
    CHECK(dgx_screen_display(scr, true) == ESP_OK && display_on);
    CHECK(dgx_screen_backlight(scr, true) == ESP_ERR_NOT_SUPPORTED);

    for (int w = 0; w < 8; ++w) {
        CHECK(dgx_screen_orientation(scr, ways[w].x, ways[w].y, ways[w].swap) == ESP_OK);
        CHECK(scr->width == b->panel->width && scr->height == b->panel->height);
        const uint8_t m = madctl;
        const int     x0 = b->panel->cg_col_shift, y0 = b->panel->cg_row_shift;
        CHECK(!dgx_bands_begin(scr)); /* a turn marks nothing */
        CHECK(dgx_bands_mark(scr, 0, 0, scr->width, scr->height) == ESP_OK);
        /* with the axes swapped the bands are columns: those of the screen run along the scan */
        const bool across = m & 0x20;
        CHECK(draw_bands(scr, w) == ((across ? scr->width : scr->height) + 15) / 16);
        CHECK(b->queue->on_way > 0);
        dgx_screen_wait(scr);
        CHECK(b->queue->on_way == 0);
        int right = 0;
        for (int y = 0; y < scr->height; ++y)
            for (int x = 0; x < scr->width; ++x) right += on_glass(x, y, picture_color(x, y, w), m, x0, y0);
        CHECK(right == scr->width * scr->height);
        /* a part: changed inside its bands and columns, the rest as it was */
        dgx_bands_mark(scr, 101, 50, 31, 20);
        CHECK(draw_bands(scr, w + 8) == (across ? 3 : 2));
        right = 0;
        for (int y = 0; y < scr->height; ++y)
            for (int x = 0; x < scr->width; ++x) {
                const bool in = across ? x >= 96 && x < 144 && y >= 50 && y < 70 : x >= 100 && x < 132 && y >= 48 && y < 80;
                right += on_glass(x, y, picture_color(x, y, in ? w + 8 : w), m, x0, y0);
            }
        CHECK(right == scr->width * scr->height);

        /* the scan goes down the rows of the memory; the clock of the host stands at 0 */
        dgx_bands_scan_t scan = {0};
        b->te.end_us = 0;
        CHECK(!dgx_co5300_bands_scan(b, &scan) && dgx_bands_shown_us(scr) == 0); /* no pulse has come */
        b->te.end_us = -3000, b->te.period_us = 16600, b->te.pulse_us = 600;
        CHECK(dgx_co5300_bands_scan(b, &scan));
        CHECK(scan.at_us == -3000 && scan.period_us == 16600 && scan.pause_us == 600 && scan.margin_us > 0 && scan.reversed == !!(m & 0x80));
        b->te.end_us = -100000; /* long ago: the panel sleeps */
        CHECK(!dgx_co5300_bands_scan(b, &scan));
        b->te.end_us = 0;
    }
    /* a layer is mixed into the pieces, and one that has changed is drawn without a mark; upright again, as the glass is read below */
    CHECK(dgx_screen_orientation(scr, ways[0].x, ways[0].y, ways[0].swap) == ESP_OK);
    dgx_screen_t *layer = dgx_vscreen_init(40, 30, 8, DgxScreenRGB);
    uint16_t      lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)(i * 7919);
    dgx_bands_mark(scr, 0, 0, scr->width, scr->height);
    draw_bands(scr, 1);
    CHECK(dgx_overlay_set(scr, layer, 101, 53, lut, 255) == ESP_OK);
    dgx_fill_rectangle(layer, 3, 4, 30, 20, 9);
    CHECK(draw_bands(scr, 1) > 0 && !dgx_bands_begin(scr));
    int laid = 0;
    for (int y = 0; y < scr->height; ++y)
        for (int x = 0; x < scr->width; ++x) {
            const bool in = x >= 104 && x < 134 && y >= 57 && y < 77;
            laid += on_glass(x, y, in ? lut[9] : picture_color(x, y, 1), madctl, b->panel->cg_col_shift, b->panel->cg_row_shift);
        }
    CHECK(laid == scr->width * scr->height);
    dgx_screen_destroy(&layer);

    /* the memory given back and taken again; a frame left halfway does no harm */
    dgx_bands_stop(scr);
    CHECK(!scr->bands && !dgx_bands_begin(scr));
    CHECK(dgx_bands_start(scr) == ESP_OK && dgx_bands_mark(scr, 0, 0, 40, 200) == ESP_OK && dgx_bands_begin(scr));
    dgx_band_t left;
    CHECK(dgx_bands_next(scr, &left) && dgx_bands_next(scr, &left));

    CHECK(bad_windows == 0 && outside == 0);
    dgx_screen_destroy(&scr);
    CHECK(scr == NULL && queues == 0);
}

int main(void)
{
    test_start_span();
    static uint8_t      buffer[16000];
    dgx_bus_protocols_t bus = {.bus_type         = DGX_BUS_QSPI,
                               .write_command    = bus_command,
                               .write_data       = bus_data,
                               .write_data_async = bus_data,
                               .sync_write       = bus_sync,
                               .buffer           = buffer,
                               .buffer_len       = sizeof(buffer)};
    /* a depth not set up, or a glass there is none of, gives no screen, and nothing is sent */
    CHECK(dgx_co5300_init(&bus, GPIO_NUM_NC, 18, DgxScreenRGB, DGX_CO5300_466X466) == NULL && commands == 0);
    CHECK(dgx_co5300_init(&bus, GPIO_NUM_NC, 16, DgxScreenRGB, (dgx_co5300_resolution_t)0) == NULL && commands == 0);
    CHECK(dgx_co5300_init(&bus, GPIO_NUM_NC, 16, DgxScreenRGB, (dgx_co5300_resolution_t)5) == NULL && commands == 0);

    static const struct {
        dgx_co5300_resolution_t resolution;
        int                     width, height;
        uint8_t                 madctl;
    } glasses[] = {
        {DGX_CO5300_466X466, 466, 466, 0xC0},
        {DGX_CO5300_480X480, 480, 480, 0xA0},
        {DGX_CO5300_368X448, 368, 448, 0x00},
        {DGX_CO5300_280X456, 280, 456, 0x00},
    };
    static const int chain[] = {1, 5, 2, 7, 4, 3, 6, 0, 6, 5, 3, 1, 7, 2, 4, 0};
    for (int tear = 0; tear < 2; ++tear)
    for (size_t g = 0; g < sizeof(glasses) / sizeof(glasses[0]); ++g) {
        mh = glasses[g].height, bad_windows = 0, outside = 0, display_on = false, madctl = 0xff;
        memset(glass, 0x55, sizeof(glass));
        const dgx_co5300_options_t options = {.tear_free = tear, .te = 9};
        dgx_screen_t *scr = dgx_co5300_init_with(&bus, GPIO_NUM_NC, 16, DgxScreenRGB, glasses[g].resolution, &options);
        CHECK(scr && scr->width == glasses[g].width && scr->height == glasses[g].height);
        if (!scr) continue;
        /* upright as the vendor turns it, the glass black and lit; with tear_free MY off where the axes are not swapped */
        CHECK(madctl == (tear && !(glasses[g].madctl & 0x20) ? (glasses[g].madctl & ~0x80) : glasses[g].madctl));
        CHECK(display_on);
        CHECK(glass_is_picture(scr));
        CHECK(dgx_screen_backlight(scr, true) == ESP_ERR_NOT_SUPPORTED);
        CHECK(dgx_screen_brightness(scr, 0x80) == ESP_OK && brightness == 0x80);
        CHECK(dgx_screen_display(scr, false) == ESP_OK && !display_on);
        CHECK(dgx_screen_display(scr, true) == ESP_OK && display_on);

        /* what the controller draws wrong when it is sent as it is: points, lines one pixel wide, rectangles at odd places */
        const uint32_t white = dgx_rgb_to_16(255, 255, 255), red = dgx_rgb_to_16(255, 0, 0), green = dgx_rgb_to_16(0, 255, 0);
        for (int i = 0; i < 9; ++i) dgx_set_pixel(scr, 31 + i, 41 + 2 * i, white);
        dgx_fill_rectangle(scr, 51, 61, 1, 37, red);
        dgx_fill_rectangle(scr, 63, 70, 41, 1, green);
        dgx_fill_rectangle(scr, 77, 101, 41, 31, white);
        dgx_draw_line(scr, 5, 200, 201, 251, red);
        dgx_draw_circle(scr, 140, 150, 41, green);
        /* a fill on pairs of columns and rows goes to the glass by the color itself */
        dgx_fill_rectangle(scr, 40, 120, 100, 60, dgx_rgb_to_16(0, 200, 100));
        dgx_fill_rectangle(scr, 40, 300, scr->width - 80, 2, red);
        const dgx_font_context_t ctx = {.scr = scr, .font = &GLCD5x7, .color = white, .scale = 3};
        dgx_font_draw(&ctx, 33, 250, "F 0.12");
        /* the same inside one batch */
        dgx_screen_batch_begin(scr);
        for (int i = 0; i < 9; ++i) dgx_set_pixel(scr, 101 + i, 21, red);
        dgx_fill_rectangle(scr, 120, 20, 40, 40, green);
        dgx_screen_batch_end(scr);
        CHECK(bad_windows == 0);
        CHECK(glass_is_picture(scr));
        /* a point is on the glass where the picture has it */
        CHECK(dgx_get_pixel(scr, 31, 41) == white && dgx_get_pixel(scr, 51, 97) == red);

        /* a turn keeps the glass; a glass that is not square swaps the sides of the screen */
        int kept = 0;
        for (size_t c = 0; c < sizeof(chain) / sizeof(chain[0]); ++c) {
            const int w = chain[c];
            CHECK(dgx_screen_orientation(scr, ways[w].x, ways[w].y, ways[w].swap) == ESP_OK);
            CHECK(scr->width == (ways[w].swap ? glasses[g].height : glasses[g].width));
            if (tear) CHECK((madctl & 0x20) || !(madctl & 0x80));
            kept += glass_is_picture(scr);
            /* drawn turned, the glass still shows the picture */
            dgx_set_pixel(scr, 3 + (int)c, 5, white);
            dgx_fill_rectangle(scr, 11, 13 + (int)c, 7, 3, red);
            kept += glass_is_picture(scr);
        }
        CHECK(kept == 2 * (int)(sizeof(chain) / sizeof(chain[0])));
        CHECK(bad_windows == 0 && outside == 0);
        dgx_screen_destroy(&scr);
        CHECK(scr == NULL);
    }
    /* buffers all of their own, and as many as fit in that of the bus */
    for (int room = 0; room < 2; ++room) {
        static uint8_t large[32000];
        bus.buffer = room ? large : buffer, bus.buffer_len = room ? sizeof(large) : 9000;
        for (size_t g = 0; g < sizeof(glasses) / sizeof(glasses[0]); ++g) test_bands(&bus, glasses[g].resolution, glasses[g].height);
    }
    commands = 0;
    const dgx_co5300_options_t no_copy = {.no_copy = true};
    CHECK(dgx_co5300_init_with(&bus, GPIO_NUM_NC, 18, DgxScreenRGB, DGX_CO5300_466X466, &no_copy) == NULL && commands == 0);
    CHECK(dgx_co5300_init_with(&bus, GPIO_NUM_NC, 16, DgxScreenRGB, (dgx_co5300_resolution_t)0, &no_copy) == NULL && commands == 0);
    queue_refused = true;
    CHECK(dgx_co5300_init_with(&bus, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_CO5300_466X466, &no_copy) == NULL && commands == 0);
    /* one with a copy takes the bands as any other screen: into the copy, and to the glass at the end of the frame */
    mh                  = 466;
    dgx_screen_t *usual = dgx_co5300_init(&bus, GPIO_NUM_NC, 16, DgxScreenRGB, DGX_CO5300_466X466);
    CHECK(dgx_bands_start(usual) == ESP_OK && dgx_bands_mark(usual, 33, 41, 200, 100) == ESP_OK);
    CHECK(draw_bands(usual, 3) == 7 && glass_is_picture(usual) && dgx_get_pixel(usual, 34, 42) == picture_color(34, 42, 3));
    dgx_screen_destroy(&usual);
    CHECK_DONE();
}

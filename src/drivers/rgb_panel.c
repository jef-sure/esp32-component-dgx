#include <stdlib.h>

#include "bus/dgx_rgb_esp32.h"
#include "dgx_arch.h"
#include "dgx_backlight_priv.h"
#include "drivers/rgb_panel.h"
#include "dgx_screen_with_bus.h"
#include "../dgx_clip_priv.h"

/* the window of the frame buffer: commands of the bus, not of the panel */
#define DGX_RGB_CASET 0x2A
#define DGX_RGB_RASET 0x2B
#define DGX_RGB_RAMWR 0x2C

/* the picture off and on, for a panel that takes commands */
#define DGX_RGB_DISPOFF 0x28
#define DGX_RGB_DISPON  0x29

typedef struct _dgx_rgb_panel_screen_t {
    dgx_screen_with_bus_t  base;
    const dgx_rgb_panel_t *panel;
    gpio_num_t             rst;
    gpio_num_t             backlight;
} dgx_rgb_panel_screen_t;

static const char TAG[] = "DGX RGB PANEL";

/*
 * JC8048B070N, the 7-inch glass of the Sunton ESP32-8048S070: 800x480, an
 * EK9716 in DE mode (its MODE pin is high on the board). The timing of the
 * maker's demo for it, 1056 pixel clocks a row and 525 rows a frame; its
 * sheet asks for 29 to 38 MHz. The demo runs it at 16; the board holds 33
 * with the bounce buffers of the bus, 60 frames a second.
 */
const dgx_rgb_panel_t dgx_rgb_panel_ek9716_800x480 = {
    .name = "JC8048B070N",
    .video =
        {
            .width             = 800,
            .height            = 480,
            .hsync_pulse_width = 30,
            .hsync_back_porch  = 16,
            .hsync_front_porch = 210,
            .vsync_pulse_width = 13,
            .vsync_back_porch  = 10,
            .vsync_front_porch = 22,
            .hsync_idle_low    = true,
            .vsync_idle_low    = true,
            .de_idle_high      = false,
            .pclk_active_neg   = true,
        },
    .pclk_min_hz = 29000000u,
    .pclk_max_hz = 38000000u,
};

/*
 * The 7-inch 1024x600 panel of the Guition JC1060F570C, an ESP32-S31: a
 * JD9165 by the maker's specification, in DE mode (its MODE pin is high on
 * the board). The timing of the maker's demo, 1344 pixel clocks a row and 635
 * rows a frame, which are the typical ones of the JD9165BA sheet at 1024x600;
 * the sheet asks for 41.4 to 67.2 MHz. The demo runs it at 34; the board holds
 * 44, 51 frames a second.
 */
const dgx_rgb_panel_t dgx_rgb_panel_jd9165_1024x600 = {
    .name = "JC1060F570",
    .video =
        {
            .width             = 1024,
            .height            = 600,
            .hsync_pulse_width = 24,
            .hsync_back_porch  = 160,
            .hsync_front_porch = 136,
            .vsync_pulse_width = 1,
            .vsync_back_porch  = 23,
            .vsync_front_porch = 11,
            .hsync_idle_low    = false,
            .vsync_idle_low    = false,
            .de_idle_high      = false,
            .pclk_active_neg   = true,
        },
    .pclk_min_hz = 41400000u,
    .pclk_max_hz = 67200000u,
};

/*
 * The commands of the P021B002, the round 480x480 panel of the Elecrow
 * CrowPanel 2.1 rotary display, as the maker's demo sends them: the table
 * "type 5" of Arduino_GFX. Two things differ. The order of colors, 0x36, is
 * red first here, for the bus brings red on the lines of red; and the wait
 * after sleep out is 120 ms, as for the ST7701S on MIPI-DSI, not 100.
 */
static const dgx_lcd_init_cmd_t st7701_480x480_init[] = {
    // Bank 0: rows, porches, inversion, gamma
    {0xFF, 0, 5, 0, {0x77, 0x01, 0x00, 0x00, 0x10}}, //
    {0xC0, 0, 2, 0, {0x3B, 0x00}}, // 480 rows
    {0xC1, 0, 2, 0, {0x0B, 0x02}}, // porches
    {0xC2, 0, 2, 0, {0x00, 0x02}}, // inversion
    {0xCC, 0, 1, 0, {0x10}}, //
    {0xCD, 0, 1, 0, {0x08}}, //
    {0xB0, 0, 16, 0, {0x02, 0x13, 0x1B, 0x0D, 0x10, 0x05, 0x08, 0x07, 0x07, 0x24, 0x04, 0x11, 0x0E, 0x2C, 0x33, 0x1D}}, // positive gamma
    {0xB1, 0, 16, 0, {0x05, 0x13, 0x1B, 0x0D, 0x11, 0x05, 0x08, 0x07, 0x07, 0x24, 0x04, 0x11, 0x0E, 0x2C, 0x33, 0x1D}}, // negative gamma

    // Bank 1: voltages and the timing of the gate driver
    {0xFF, 0, 5, 0, {0x77, 0x01, 0x00, 0x00, 0x11}}, //
    {0xB0, 0, 1, 0, {0x5D}}, //
    {0xB1, 0, 1, 0, {0x43}}, //
    {0xB2, 0, 1, 0, {0x81}}, //
    {0xB3, 0, 1, 0, {0x80}}, //
    {0xB5, 0, 1, 0, {0x43}}, //
    {0xB7, 0, 1, 0, {0x85}}, //
    {0xB8, 0, 1, 0, {0x20}}, //
    {0xC1, 0, 1, 0, {0x78}}, //
    {0xC2, 0, 1, 0, {0x78}}, //
    {0xD0, 0, 1, 0, {0x88}}, //
    {0xE0, 0, 3, 0, {0x00, 0x00, 0x02}}, //
    {0xE1, 0, 11, 0, {0x03, 0xA0, 0x00, 0x00, 0x04, 0xA0, 0x00, 0x00, 0x00, 0x20, 0x20}}, //
    {0xE2, 0, 13, 0, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}}, //
    {0xE3, 0, 4, 0, {0x00, 0x00, 0x11, 0x00}}, //
    {0xE4, 0, 2, 0, {0x22, 0x00}}, //
    {0xE5, 0, 16, 0, {0x05, 0xEC, 0xA0, 0xA0, 0x07, 0xEE, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}}, //
    {0xE6, 0, 4, 0, {0x00, 0x00, 0x11, 0x00}}, //
    {0xE7, 0, 2, 0, {0x22, 0x00}}, //
    {0xE8, 0, 16, 0, {0x06, 0xED, 0xA0, 0xA0, 0x08, 0xEF, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}}, //
    {0xEB, 0, 7, 0, {0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00}}, //
    {0xED, 0, 16, 0, {0xFF, 0xFF, 0xFF, 0xBA, 0x0A, 0xBF, 0x45, 0xFF, 0xFF, 0x54, 0xFB, 0xA0, 0xAB, 0xFF, 0xFF, 0xFF}}, //
    {0xEF, 0, 6, 0, {0x10, 0x0D, 0x04, 0x08, 0x3F, 0x1F}}, //

    // Bank 3
    {0xFF, 0, 5, 0, {0x77, 0x01, 0x00, 0x00, 0x13}}, //
    {0xEF, 0, 1, 0, {0x08}}, //

    // Back to the display command set
    {0xFF, 0, 5, 0, {0x77, 0x01, 0x00, 0x00, 0x00}}, //
    {0x36, 0, 1, 0, {0x00}}, // red first, as the wires of the bus bring it
    {0x3A, 0, 1, 0, {0x60}}, // 18 bits a pixel, of which the board wires 16
    {0x11, 0, 0, 120, {0}}, // sleep out
    {0x29, 0, 0, 50, {0}}, // display on
    {0, 0, 0xff, 0, {0}} // Stop
};

/*
 * The timing of the maker's demo, 514 pixel clocks a row and 514 rows a
 * frame. The panel takes the data at the rising edge of the pixel clock, and
 * its sheet asks for a cycle of 33 ns at least. The demo runs it at 12 MHz,
 * 45 frames a second.
 */
const dgx_rgb_panel_t dgx_rgb_panel_st7701_480x480 = {
    .name = "ST7701",
    .video =
        {
            .width             = 480,
            .height            = 480,
            .hsync_pulse_width = 4,
            .hsync_back_porch  = 20,
            .hsync_front_porch = 10,
            .vsync_pulse_width = 4,
            .vsync_back_porch  = 20,
            .vsync_front_porch = 10,
            .hsync_idle_low    = false,
            .vsync_idle_low    = false,
            .de_idle_high      = false,
            .pclk_active_neg   = false,
        },
    .pclk_min_hz = 0,
    .pclk_max_hz = 30000000u,
    .init        = st7701_480x480_init,
};

/* the names of before are the same objects */
extern const dgx_rgb_panel_t dgx_rgb_panel_jc8048b070n __attribute__((alias("dgx_rgb_panel_ek9716_800x480")));
extern const dgx_rgb_panel_t dgx_rgb_panel_jc1060f570 __attribute__((alias("dgx_rgb_panel_jd9165_1024x600")));

static void dgx_rgb_panel_orientation(dgx_screen_t *_scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    dgx_rgb_panel_screen_t *scr   = (dgx_rgb_panel_screen_t *)_scr;
    const uint16_t          width = scr->panel->video.width, height = scr->panel->video.height;
    _scr->dir_x   = dir_x;
    _scr->dir_y   = dir_y;
    _scr->swap_xy = swap_xy;
    _scr->width   = swap_xy ? height : width;
    _scr->height  = swap_xy ? width : height;
    dgx_screen_unclip(_scr);
    dgx_rgb_orientation(scr->base.bus, dir_x == DgxScreenRightLeft, dir_y == DgxScreenBottomTop, swap_xy);
    /* the bus has set the window to the whole screen */
    scr->base.cached_area.left = scr->base.cached_area.right = 0xffff;
    scr->base.cached_area.top = scr->base.cached_area.bottom = 0xffff;
}

static esp_err_t dgx_rgb_panel_backlight(dgx_screen_t *scr, bool on)
{
    return dgx_backlight_set(((dgx_rgb_panel_screen_t *)scr)->backlight, on);
}

/* the panel shows nothing, while the frame buffer is kept and sent on; the picture is there again when it is on */
static esp_err_t dgx_rgb_panel_display(dgx_screen_t *scr, bool on)
{
    dgx_bus_protocols_t *spi = dgx_rgb_spi_bus(((dgx_rgb_panel_screen_t *)scr)->base.bus);
    spi->write_command(spi, on ? DGX_RGB_DISPON : DGX_RGB_DISPOFF);
    return ESP_OK;
}

/* the picture is turned by the bus, in its frame buffer */
static const dgx_screen_control_t dgx_rgb_panel_control = {
    .orientation = dgx_rgb_panel_orientation,
    .backlight   = dgx_rgb_panel_backlight,
};

/* of a panel that takes commands */
static const dgx_screen_control_t dgx_rgb_panel_commands_control = {
    .orientation = dgx_rgb_panel_orientation,
    .backlight   = dgx_rgb_panel_backlight,
    .display     = dgx_rgb_panel_display,
};

dgx_screen_t *dgx_rgb_panel_init(dgx_bus_protocols_t *bus, const dgx_rgb_panel_t *panel, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits,
                                 dgx_color_order_t cbo, dgx_rgb_frames_t frames)
{
    if (!bus || bus->bus_type != DGX_BUS_RGB) {
        ESP_LOGE(TAG, "the display needs a bus made by dgx_rgb_init()");
        return NULL;
    }
    if (!panel || !panel->video.width || !panel->video.height) {
        ESP_LOGE(TAG, "no glass given");
        return NULL;
    }
    if (color_bits != 16) {
        ESP_LOGE(TAG, "%u bits a pixel: the bus has the 16 lines of RGB565", color_bits);
        return NULL;
    }
    if (frames != DgxRgbOneFrame && frames != DgxRgbTwoFrames) {
        ESP_LOGE(TAG, "%d frame buffers: one or two", (int)frames);
        return NULL;
    }
    dgx_bus_protocols_t *spi = panel->init ? dgx_rgb_spi_bus(bus) : NULL;
    if (panel->init && !spi) {
        ESP_LOGE(TAG, "%s is set up by commands: give the bus the wires for them, dgx_rgb_options_t::spi of dgx_rgb_init_with()", panel->name);
        return NULL;
    }
    dgx_rgb_panel_screen_t *scr = (dgx_rgb_panel_screen_t *)calloc(1, sizeof(dgx_rgb_panel_screen_t));
    if (!scr) {
        ESP_LOGE(TAG, "Screen structure memory allocation failed");
        return NULL;
    }
    scr->panel                    = panel;
    scr->rst                      = rst;
    scr->backlight                = backlight;
    scr->base.bus                 = bus;
    scr->base.scr.cg_row_shift    = 0;
    scr->base.scr.cg_col_shift    = 0;
    scr->base.scr.width           = panel->video.width;
    scr->base.scr.height          = panel->video.height;
    scr->base.scr.color_bits      = color_bits;
    scr->base.scr.rgb_order       = cbo;
    scr->base.scr.screen_name     = panel->name;
    scr->base.scr.screen_submodel = 0;
    scr->base.scr.screen_subtype  = DgxPhysicalScreenWithBus;
    dgx_screen_dirty_clear(&scr->base.scr); /* nothing changed yet */
    scr->base.scr.control         = panel->init ? &dgx_rgb_panel_commands_control : &dgx_rgb_panel_control;
    dgx_screen_with_bus_init_area(&scr->base, DGX_RGB_CASET, DGX_RGB_RASET, DGX_RGB_RAMWR, DGX_SCREEN_AREA_PROTO_STD16);
    if (rst >= 0) {
        dgx_gpio_set_direction(rst, GPIO_MODE_OUTPUT);
        dgx_gpio_set_level(rst, 0);
        dgx_delay(10);
        dgx_gpio_set_level(rst, 1);
        dgx_delay(20);
    }
    const uint32_t pclk = dgx_rgb_pixel_clock(bus);
    if ((panel->pclk_min_hz && pclk < panel->pclk_min_hz) || (panel->pclk_max_hz && pclk > panel->pclk_max_hz)) {
        ESP_LOGI(TAG, "%s: a pixel clock of %u kHz, its sheet allows %u to %u kHz", panel->name, (unsigned)(pclk / 1000u),
                 (unsigned)(panel->pclk_min_hz / 1000u), (unsigned)(panel->pclk_max_hz / 1000u));
    }
    if (panel->init) {
        /* the table goes to the panel, not into the window of the frame buffer */
        dgx_screen_with_bus_t commands = scr->base;
        commands.bus                   = spi;
        dgx_lcd_init(&commands, panel->init);
    }
    /* the frame buffer is black and sent from now on */
    if (!dgx_rgb_video_setup(bus, &panel->video, cbo == DgxScreenBGR, (uint8_t)frames)) {
        free(scr);
        return NULL;
    }
    /* where dgx_rgb_bench() starts from, and what it measures against */
    dgx_rgb_clock_range(bus, panel->pclk_min_hz, panel->pclk_max_hz);
    dgx_rgb_screen_functions((dgx_screen_t *)scr);
    dgx_backlight_on_start(backlight);
    return (dgx_screen_t *)scr;
}

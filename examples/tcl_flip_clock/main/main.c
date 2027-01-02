/*
 * tcl_flip_clock: a flip clock for a CYD (ESP32-2432S028R: an ESP32 with a 320x240 ILI9341 on SPI), written in Tcl. The
 * program sets up the display, gets the network and the time through jef-sure/board-setup, lends the script the display
 * as &screen and the two fonts of main/CMakeLists.txt as &font_digits and &font_small, gives it memory for its screens,
 * and runs it. The script, flip_clock.tcl, is the clock itself: the cards, the falling flaps, the date and the button.
 * Its commands are added by dgx_tcl_init(), as it calls them.
 */
#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "esp_log.h"

#include "board_setup.h"
#include "bus/dgx_spi_esp32.h"
#include "dgx_assets.h"
#include "dgx_fonts.h"
#include "dgx_screen.h"
#include "dgx_tcl.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_freertos.h"
#include "drivers/ili9341.h"
#include "settings.h" /* generated from settings.html: settings_form */

static const char *TAG = "tcl_flip_clock";

/* the display of the CYD: SPI2, and no reset line of its own */
#define LCD_HOST SPI2_HOST

enum
{
    PIN_MOSI      = 13,
    PIN_MISO      = 12,
    PIN_CLK       = 14,
    PIN_CS        = 15,
    PIN_DC        = 2,
    PIN_RST       = GPIO_NUM_NC,
    PIN_BACKLIGHT = 21,
    SPI_CLOCK_MHZ = 40,
};

void app_main(void)
{
    /* the script takes its memory from the common heap, and the pixels of its screens apart */
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(64 * 1024);
    static dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(160 * 1024);
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   clock;

    dgx_bus_protocols_t *bus = dgx_spi_init(LCD_HOST, SPI_DMA_CH_AUTO, (gpio_num_t)PIN_MOSI, (gpio_num_t)PIN_MISO, (gpio_num_t)PIN_CLK,
                                            (gpio_num_t)PIN_CS, (gpio_num_t)PIN_DC, SPI_CLOCK_MHZ * 1000 * 1000);
    if (!bus) {
        ESP_LOGE(TAG, "dgx_spi_init failed");
        return;
    }
    dgx_screen_t *screen = dgx_ili9341_init(bus, (gpio_num_t)PIN_RST, (gpio_num_t)PIN_BACKLIGHT, 16, DgxScreenRGB);
    if (!screen) {
        ESP_LOGE(TAG, "dgx_ili9341_init failed");
        dgx_bus_dispose(&bus);
        return;
    }
    dgx_screen_orientation(screen, DgxScreenRightLeft, DgxScreenTopBottom, true); /* landscape, 320x240 */

    /* With no network kept this shows a QR code for the phone and restarts once it has one. Otherwise it connects in
       the background and sets the clock by SNTP. */
    board_setup_start(&(board_setup_t){.name = "CLOCK", .pop = "flipclock", .screen = screen, .form = &settings_form});

    /* the ready-made configuration: the clock of esp_timer, puts on the serial port, errors in the log */
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    dgx_tcl_draw_memory(&pixels);
    if (dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&font_digits", &dgx_tcl_draw_font_type, (void *)&dgx_font_digits) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&font_small", &dgx_tcl_draw_font_type, (void *)&dgx_font_small) != DGX_TCL_OK)
        return;
    if (dgx_tcl_load(&tcl, dgx_asset_flip_clock, dgx_asset_flip_clock_size, &clock) != DGX_TCL_OK ||
        dgx_tcl_start(&tcl, &clock, 0) != DGX_TCL_OK)
        return;
    /* the script runs while the task waits for its time */
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}

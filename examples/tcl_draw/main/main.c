/*
 * tcl_draw: a Tcl script draws on the display of a CYD (ESP32-2432S028R: an ESP32 with a 320x240 ILI9341 on SPI),
 * compiled with the firmware and run by the interpreter of DGX. The program sets up the display and the interpreter,
 * lends the script the display as &screen, the two fonts of main/CMakeLists.txt as &title and &font and its icon as &icon, gives it
 * the free heap at its start, in KB, in the variable heap_kb and memory for the screens it makes, and runs it. The script, draw.tcl,
 * draws the picture and moves a ball; its commands dgx are added by dgx_tcl_init(), as it calls them.
 */
#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

#include "bus/dgx_spi_esp32.h"
#include "dgx_assets.h"
#include "dgx_fonts.h"
#include "dgx_screen.h"
#include "dgx_tcl.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_freertos.h"
#include "drivers/ili9341.h"


static const char *TAG = "tcl_draw";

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
    /* the script takes its memory from the common heap, at most 16 KB of it, and the pixels of its screens apart, at most 8 KB */
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024);
    static dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(8 * 1024);
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   draw;
    static int32_t          heap_kb;
    static dgx_image_file_t icon;

    heap_kb = (int32_t)(heap_caps_get_free_size(MALLOC_CAP_8BIT) / 1024);
    ESP_LOGI(TAG, "%u bytes of heap free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    dgx_bus_protocols_t *bus = dgx_spi_init(LCD_HOST, SPI_DMA_CH_AUTO, (gpio_num_t)PIN_MOSI, (gpio_num_t)PIN_MISO, (gpio_num_t)PIN_CLK,
                                            (gpio_num_t)PIN_CS, (gpio_num_t)PIN_DC, SPI_CLOCK_MHZ * 1000 * 1000, 0);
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

    /* the ready-made configuration: the clock of esp_timer, puts on the serial port, errors in the log */
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    config.stack_cells      = 128;
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    /* what the script draws on and with: the display, the fonts, which are constants, the icon, a file of pictures that
       lives as long as the program, and the memory of its screens */
    dgx_tcl_draw_memory(&pixels);
    if (dgx_image_file_open(dgx_asset_icon, dgx_asset_icon_size, &icon) != ESP_OK) return;
    if (dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&icon", &dgx_tcl_image_picture_type, &icon) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&title", &dgx_tcl_draw_font_type, (void *)&dgx_font_title) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&font", &dgx_tcl_draw_font_type, (void *)&dgx_font_body) != DGX_TCL_OK ||
        dgx_tcl_link_int(&tcl, "heap_kb", &heap_kb) != DGX_TCL_OK)
        return;
    if (dgx_tcl_load(&tcl, dgx_asset_draw, dgx_asset_draw_size, &draw) != DGX_TCL_OK || dgx_tcl_start(&tcl, &draw, 0) != DGX_TCL_OK) return;
    /* the script runs while the task waits for its time */
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}

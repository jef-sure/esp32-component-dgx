/*
 * romfs_demo: the pictures, fonts, texts and scripts of a program in a partition of their own, on a CYD
 * (ESP32-2432S028R: an ESP32 with a 320x240 ILI9341 on SPI). The build packs them into a romfs image, which
 * idf.py res-flash writes without the program. The program opens the pack, checks its CRC32 and its version, loads
 * the module of bytecode of the script from it, lends the script the pack as &res and the display as &screen, and
 * runs it. The script, demo.tcl, takes its icon, font and text from the pack and draws them.
 *
 * A pack that does not open, is damaged or is of another version is told on the display, in a font built into the
 * program, and in the log; the script is not run.
 */
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "bus/dgx_spi_esp32.h"
#include "dgx_assets.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_fonts.h"
#include "dgx_romfs.h"
#include "dgx_screen.h"
#include "dgx_tcl.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_freertos.h"
#include "dgx_tcl_romfs.h"
#include "drivers/ili9341.h"


static const char *TAG = "romfs_demo";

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

/* RES_VERSION, the version of the pack this program accepts, comes from main/CMakeLists.txt, which packs with it */

/*
 * The letters of a line of a message: a letter of GLCD5x7 takes 6 pixels, 12 at scale 2, so from x = 4 the 320 pixels
 * of the display hold 26 of them. Every line given to tell() is no longer.
 */
enum
{
    LINE_LETTERS = 26,
};

/* a version after its label, in one line: of a longer one the end, after "...", as versions mostly differ there */
static void version_line(char *line, const char *label, const char *version)
{
    const size_t room   = LINE_LETTERS - strlen(label);
    const size_t length = strlen(version);
    if (length <= room) {
        snprintf(line, LINE_LETTERS + 1, "%s%s", label, version);
        return;
    }
    const char *end = version + length - (room - 3);
    while ((*end & 0xC0) == 0x80) ++end; /* not from the middle of a letter of UTF-8 */
    snprintf(line, LINE_LETTERS + 1, "%s...%s", label, end);
}

/* says on the display and in the log why the script is not run: up to four lines of LINE_LETTERS letters */
static void tell(dgx_screen_t *screen, const char *first, const char *second, const char *third, const char *fourth)
{
    const char *const        lines[] = {first, second, third, fourth};
    const dgx_font_context_t text    = {.scr = screen, .font = &dgx_font_message, .color = dgx_screen_rgb(screen, 255, 255, 255), .scale = 2};
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, dgx_screen_rgb(screen, 128, 0, 0));
    for (int i = 0; i < 4; ++i) {
        if (!lines[i][0]) continue;
        ESP_LOGE(TAG, "%s", lines[i]);
        dgx_font_draw(&text, 4, 60 + 30 * i, lines[i]);
    }
}

/* opens the pack of the partition res and checks it; false with the reason told */
static bool open_pack(dgx_screen_t *screen, dgx_romfs_t *res)
{
    /* an erased partition, as after flashing the program alone, does not open */
    esp_err_t err = dgx_romfs_open_partition("res", res);
    if (err != ESP_OK) {
        tell(screen, "No pack in partition res:", esp_err_to_name(err), "Write it with", "idf.py res-flash");
        return false;
    }
    /* before the version, which a pack written only in part does not have */
    const int64_t start = esp_timer_get_time();
    err                 = dgx_romfs_verify(res);
    const int64_t took  = esp_timer_get_time() - start;
    if (err == ESP_ERR_NOT_SUPPORTED) { /* the CRC32 lies after the image, at the end of the pack */
        tell(screen, "The pack was written only", "in part: it has no CRC32.", "Write it again with", "idf.py res-flash");
        return false;
    }
    if (err != ESP_OK) {
        tell(screen, "The pack is damaged:", esp_err_to_name(err), "Write it again with", "idf.py res-flash");
        return false;
    }
    ESP_LOGI(TAG, "the CRC32 of the %u bytes of the pack checked in %u.%03u ms", (unsigned)dgx_romfs_size(res),
             (unsigned)(took / 1000), (unsigned)(took % 1000));
    const char *version = dgx_romfs_version(res);
    if (!version) version = "none";
    if (strcmp(version, RES_VERSION) != 0) {
        char found[LINE_LETTERS + 1], expected[LINE_LETTERS + 1];
        version_line(found, "Pack:    ", version);
        version_line(expected, "Program: ", RES_VERSION);
        ESP_LOGE(TAG, "the version of the pack is \"%s\", the program expects \"%s\"", version, RES_VERSION);
        tell(screen, found, expected, "Write both with", "idf.py flash");
        return false;
    }
    return true;
}

void app_main(void)
{
    /* the script takes its memory from the common heap, at most 16 KB of it, and the fonts and pictures it takes from
       the pack theirs apart, at most 8 KB */
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024);
    static dgx_tcl_memory_t drawing = DGX_TCL_MEMORY_HEAP(8 * 1024);
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   demo;
    static dgx_romfs_t      res;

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

    if (!open_pack(screen, &res)) return;

    /* the module of the script is read where it lies, in the mapped partition, for as long as the interpreter lives */
    dgx_romfs_file_t module;
    if (dgx_romfs_find(&res, DGX_ROMFS_demo, &module) != ESP_OK) {
        tell(screen, "The pack has no script.", "Write it again with", "idf.py res-flash", "");
        return;
    }
    const void *bytes = dgx_romfs_data(&res, &module);
    if (!bytes) { /* the warning of dgx_romfs_open_partition() in the log has the reason */
        tell(screen, "The partition could not be", "mapped, the log says why.", "", "");
        return;
    }

    /* the ready-made configuration: the clock of esp_timer, puts on the serial port, errors in the log */
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    /* why dgx_tcl_init(), dgx_tcl_ref_add() and dgx_tcl_load() refuse, the error function of config logs */
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    dgx_tcl_draw_memory(&drawing);
    if (dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&res", &dgx_tcl_romfs_pack_type, &res) != DGX_TCL_OK)
        return;
    /* a module that calls a command this program does not have is refused here, with its name in the log */
    if (dgx_tcl_load(&tcl, bytes, module.size, &demo) != DGX_TCL_OK) {
        tell(screen, "The script does not fit", "this program.", "Write both with", "idf.py flash");
        return;
    }
    /* dgx_tcl_start() without memory for the stack of the script says nothing itself */
    if (dgx_tcl_start(&tcl, &demo, 0) != DGX_TCL_OK) {
        ESP_LOGE(TAG, "the script is not started: no memory for its stack");
        return;
    }
    /* the script runs while the task waits for its time */
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}

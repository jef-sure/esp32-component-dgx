/*
 * tcl_panel: a program that is flashed once, and a pack that is all it shows, on a CYD (ESP32-2432S028R: an ESP32 with
 * a 320x240 ILI9341 on SPI and a slot for an SD card).
 *
 * The program has the Tcl interpreter of DGX with every command, and nothing of what the display shows. The script,
 * its picture, font and text are a romfs pack in a partition of its own. A new pack comes from the card, as the file
 * res.rom, or by cable, with idf.py res-flash; the program stays as it is.
 *
 * At its start the program looks for a pack on the card. One that is whole, made for this program and not the installed
 * one is written into the partition. Then the script of the partition, tcl/main.dgxt, is run, with the display as
 * &screen and the pack as &res. What stops it is told on the display, in a font built into the program, and in the log.
 */
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "bus/dgx_spi_esp32.h"
#include "card.h"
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

/* PANEL_NAME and PANEL_NUMBER, this program, come from main/CMakeLists.txt, which makes the pack for them */

static const char *TAG = "tcl_panel";

/* where the program looks for the script in a pack: every pack made for it has one */
#define SCRIPT "tcl/main.dgxt"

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

enum
{
    LETTERS = 26,  /* in a line: a letter of GLCD5x7 at scale 2 takes 12 of the 320 pixels */
    LINE    = 20,  /* from one base line to the next */
    HINT    = 190, /* the base line under the text of a page, where trouble() says what to do */
    WHY     = 200, /* bytes for a sentence that says why a pack is not run */
};

/* one line of a text: the words that fit in LETTERS letters, or as much of a longer one; returns where the next starts */
static const char *next_line(const char *at, char line[4 * LETTERS + 1])
{
    const char *end = at, *space = NULL;
    for (int letters = 0; *end && *end != '\n' && end - at < 4 * LETTERS; ++end) {
        if ((*end & 0xC0) != 0x80 && ++letters > LETTERS) break; /* a letter of UTF-8 has one byte that is not 10xxxxxx */
        if (*end == ' ') space = end;
    }
    if (*end && *end != '\n' && *end != ' ' && space) end = space;
    memcpy(line, at, end - at);
    line[end - at] = 0;
    return *end == '\n' || *end == ' ' ? end + 1 : end;
}

/* a text in white, broken into lines, from the base line y down to the line last at most: the log has all of it */
static void write_text(dgx_screen_t *screen, int y, int last, const char *text)
{
    const dgx_font_context_t font = {.scr = screen, .font = &dgx_font_message, .color = dgx_screen_rgb(screen, 255, 255, 255), .scale = 2};
    char                     line[4 * LETTERS + 1];
    for (; *text && y <= last; y += LINE) {
        text = next_line(text, line);
        dgx_font_draw(&font, 4, y, line);
    }
}

/* a page of the program itself, in place of what the display shows; a clip the script has set would cut it */
static void page(dgx_screen_t *screen, uint32_t paper, const char *text)
{
    dgx_screen_unclip(screen);
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, paper);
    write_text(screen, 24, HINT - LINE, text);
}

/* the page about a pack that comes from the card */
static void card_page(dgx_screen_t *screen, const char *text) { page(screen, dgx_screen_rgb(screen, 0, 40, 100), text); }

/* why no script runs, or why one has stopped, and what a person can do about it */
static void trouble(dgx_screen_t *screen, const char *why)
{
    page(screen, dgx_screen_rgb(screen, 128, 0, 0), why);
    write_text(screen, HINT, screen->height - 1, "Put res.rom on a card and press RST, or write it with idf.py res-flash");
}

/* whether a pack is whole, by the error its check gave; if not, why says so */
static bool is_whole(esp_err_t err, const char *what, char why[WHY])
{
    if (err == ESP_OK) return true;
    if (err == ESP_ERR_NOT_SUPPORTED) snprintf(why, WHY, "%s has no CRC32 at its end: it is not whole.", what);
    else snprintf(why, WHY, "%s is damaged: %s", what, esp_err_to_name(err));
    return false;
}

/* whether a pack is made for this program: for one of its name, and of no later number; if not, why says so */
static bool is_ours(const dgx_romfs_t *pack, const char *what, char why[WHY])
{
    uint32_t    number;
    const char *name = dgx_romfs_program(pack, &number);
    if (!name) snprintf(why, WHY, "%s does not say what program it is made for. This is %s %u.", what, PANEL_NAME, (unsigned)PANEL_NUMBER);
    else if (strcmp(name, PANEL_NAME) != 0 || number > PANEL_NUMBER)
        snprintf(why, WHY, "%s is made for the program %s %u. This is %s %u.", what, name, (unsigned)number, PANEL_NAME, (unsigned)PANEL_NUMBER);
    else return true;
    return false;
}

/* whether two whole packs are the same one */
static bool is_same(const dgx_romfs_t *a, const dgx_romfs_t *b)
{
    uint32_t crc_a, crc_b;
    return dgx_romfs_size(a) == dgx_romfs_size(b) && dgx_romfs_crc32(a, &crc_a) == ESP_OK && dgx_romfs_crc32(b, &crc_b) == ESP_OK &&
           crc_a == crc_b;
}

/* the pack of the partition, open and whole; false with why */
static bool open_installed(dgx_romfs_t *res, char why[WHY])
{
    const esp_err_t err = dgx_romfs_open_partition("res", res); /* an erased partition does not open */
    if (err == ESP_OK) return is_whole(dgx_romfs_verify(res), "The installed pack", why);
    snprintf(why, WHY, "There is no pack in the partition res: %s", esp_err_to_name(err));
    return false;
}

/* how far the writing of a pack is, as a bar */
typedef struct
{
    dgx_screen_t *screen;
    int           filled; /* pixels of its 280 */
} bar_t;

static void show_progress(void *ctx, uint32_t done, uint32_t total)
{
    bar_t    *bar = ctx;
    const int to  = (int)((uint64_t)done * 280 / total);
    if (!done) card_page(bar->screen, "Installing res.rom of the card. Leave the card in."); /* the pack is checked, the writing begins */
    if (to > bar->filled) dgx_fill_rectangle(bar->screen, 20 + bar->filled, 110, to - bar->filled, 20, dgx_screen_rgb(bar->screen, 255, 200, 40));
    bar->filled = to;
}

/*
 * Writes the pack of the card into the partition, if it is another than the installed one and made for this program;
 * if it cannot be, why says so. Returns whether the partition was closed for it: then it is to be opened again.
 *
 * The pack that is installed already is not written again, or a card left in its slot would wear out the flash, start
 * after start. It counts as the same only if the installed one is whole: a damaged one is written anew.
 */
static bool install(dgx_screen_t *screen, dgx_romfs_t *res, bool installed, const dgx_romfs_t *pack, char why[WHY])
{
    static const char what[] = "res.rom of the card";
    uint32_t          crc;
    if (installed && is_same(res, pack)) {
        ESP_LOGI(TAG, "%s is the pack that is installed", what);
        return false;
    }
    /* what a glance at the end of the file tells; all of it is read once, by dgx_romfs_install() */
    if (!is_whole(dgx_romfs_crc32(pack, &crc), what, why) || !is_ours(pack, what, why)) return false;

    card_page(screen, "Checking res.rom of the card");
    dgx_romfs_close(res); /* nothing may read the partition while it is written */
    bar_t           bar   = {.screen = screen};
    const int64_t   start = esp_timer_get_time();
    const esp_err_t err   = dgx_romfs_install(pack, "res", show_progress, &bar);
    if (err == ESP_OK) ESP_LOGI(TAG, "%s, %u bytes, installed in %u ms", what, (unsigned)dgx_romfs_size(pack), (unsigned)((esp_timer_get_time() - start) / 1000));
    else if (err == ESP_ERR_INVALID_CRC) is_whole(err, what, why);
    else snprintf(why, WHY, "%s is not installed: %s", what, esp_err_to_name(err));
    return true;
}

/* takes the pack of the card, if there is one, into the partition; returns as install() does */
static bool take_from_card(dgx_screen_t *screen, dgx_romfs_t *res, bool installed)
{
    char        why[WHY] = "";
    bool        closed   = false;
    dgx_romfs_t pack;
    esp_err_t   err = card_mount();
    if (err == ESP_ERR_NOT_FOUND) return false;
    if (err == ESP_FAIL) snprintf(why, sizeof why, "The card is not read. Its file system has to be FAT32, not exFAT.");
    else if (err != ESP_OK) snprintf(why, sizeof why, "The card does not start: %s. Take it out, put it in and press RST.", esp_err_to_name(err));
    else {
        err = dgx_romfs_open_file(CARD_PACK, &pack);
        if (err == ESP_OK) {
            closed = install(screen, res, installed, &pack, why);
            dgx_romfs_close(&pack);
        } else if (err != ESP_ERR_NOT_FOUND) snprintf(why, sizeof why, "res.rom of the card is not a pack: %s", esp_err_to_name(err));
        card_unmount();
    }
    if (why[0]) { /* the installed pack is run all the same: time to read why it is not the one of the card */
        ESP_LOGE(TAG, "%s", why);
        card_page(screen, why);
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
    return closed;
}

/* an error no script caught, or a call of the interpreter refused, a module it does not take for example: the log gets
   it as dgx_tcl_config_default() writes it, with the chain of calls, the display the message */
static void script_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    char why[WHY];
    if (*file) {
        ESP_LOGE("tcl", "%s:%d: %s", file, line, info);
        snprintf(why, sizeof why, "An error of the script, %s line %d:\n%s", file, line, message);
    } else {
        ESP_LOGE("tcl", "%s", info);
        snprintf(why, sizeof why, "The script does not run:\n%s", message);
    }
    trouble(arg, why);
}

void app_main(void)
{
    /* limits, not reservations: the script takes its memory from the common heap, and the fonts, pictures and screens
       in memory it makes theirs apart */
    static dgx_tcl_memory_t memory  = DGX_TCL_MEMORY_HEAP(64 * 1024);
    static dgx_tcl_memory_t drawing = DGX_TCL_MEMORY_HEAP(64 * 1024);
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   script;
    static dgx_romfs_t      res;
    char                    why[WHY];

    /* before the display: setting up a second bus resets the DMA both share */
    if (card_bus() != ESP_OK) ESP_LOGE(TAG, "the bus of the card is not set up: a pack comes only by cable");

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

    bool installed = open_installed(&res, why);
    if (take_from_card(screen, &res, installed)) installed = open_installed(&res, why);
    if (!installed || !is_ours(&res, "The installed pack", why)) {
        ESP_LOGE(TAG, "%s", why);
        trouble(screen, why);
        return;
    }
    const char *version = dgx_romfs_version(&res);
    ESP_LOGI(TAG, "%s %u runs the pack %s, %u bytes", PANEL_NAME, (unsigned)PANEL_NUMBER, version ? version : "without a version", (unsigned)dgx_romfs_size(&res));

    /* the module of the script is read where it lies, in the mapped partition, for as long as the interpreter lives */
    dgx_romfs_file_t module;
    if (dgx_romfs_find(&res, SCRIPT, &module) != ESP_OK) {
        ESP_LOGE(TAG, "the pack has no %s", SCRIPT);
        trouble(screen, "The installed pack has no " SCRIPT ".");
        return;
    }
    const void *bytes = dgx_romfs_data(&res, &module);
    if (!bytes) { /* the warning of dgx_romfs_open_partition() in the log has the reason */
        trouble(screen, "The partition res could not be mapped, the log says why.");
        return;
    }

    /* the ready-made configuration, the clock of esp_timer and puts on the serial port, but the errors on the display too;
       what the calls below refuse is told by script_error() */
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    config.error            = script_error;
    config.arg              = screen;
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    dgx_tcl_draw_memory(&drawing);
    if (dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&res", &dgx_tcl_romfs_pack_type, &res) != DGX_TCL_OK)
        return;
    if (dgx_tcl_load(&tcl, bytes, module.size, &script) != DGX_TCL_OK) return;
    if (dgx_tcl_start(&tcl, &script, 0) != DGX_TCL_OK) {
        ESP_LOGE(TAG, "the script is not started: no memory for its stack");
        trouble(screen, "The script is not started: no memory for its stack.");
        return;
    }
    /* the script runs while the task waits for its time */
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}

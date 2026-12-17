/*
 * JPEG pictures on a CYD, by dgx_jpeg_draw(), one scene after another, each with the time it took under it:
 *
 * - a picture of the size of the screen, from flash;
 * - a picture four times as large each way, read piece by piece by a function, as from a card or the network,
 *   decoded a quarter as large: the picture is never whole in memory;
 * - the same large picture at its own size, moving under the screen: only the part seen is decoded;
 * - a picture decoded half as large and shown twice as large;
 * - the large picture an eighth as large, turned.
 *
 * The pictures are drawn by make_photos.py: a landscape, no photo of anyone.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifdef DGX_HOST_WINDOW
/* on the computer, in a window: make in this directory */
#include "dgx_host_screen.h"
#else
#include "driver/gpio.h"
#include "driver/spi_common.h"

#include "bus/dgx_spi_esp32.h"
#include "drivers/ili9341.h"
#endif

#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_jpeg.h"
#include "dgx_screen.h"
#include "fonts/TerminusTTFMedium12.h"

/* shown on the screen and in the log; changed at every flash of a build to be looked at */
#define BUILD 1121

static const char *TAG = "dgx_jpeg_demo";

#ifndef DGX_HOST_WINDOW
/* The CYD: an ILI9341 on SPI2. */
#define EXAMPLE_LCD_HOST SPI2_HOST
static const int EXAMPLE_LCD_PIN_NUM_MOSI      = 13;
static const int EXAMPLE_LCD_PIN_NUM_MISO      = 12;
static const int EXAMPLE_LCD_PIN_NUM_CLK       = 14;
static const int EXAMPLE_LCD_PIN_NUM_CS        = 15;
static const int EXAMPLE_LCD_PIN_NUM_DC        = 2;
static const int EXAMPLE_LCD_PIN_NUM_RST       = GPIO_NUM_NC;
static const int EXAMPLE_LCD_PIN_NUM_BACKLIGHT = 21;
static const int EXAMPLE_LCD_SPI_CLOCK_MHZ     = 40;
#endif

/* the two pictures, embedded by main/CMakeLists.txt */
extern const uint8_t landscape[] asm("_binary_landscape_jpg_start"), landscape_end[] asm("_binary_landscape_jpg_end");
extern const uint8_t large[] asm("_binary_large_jpg_start"), large_end[] asm("_binary_large_jpg_end");

/* how long a scene stays */
#define SCENE_MS 3000

static uint32_t paper, ink;

/* a picture read piece by piece: here from flash, as it would be from a file or a socket */
typedef struct {
    const uint8_t *at, *end;
} reader_t;

/* `len` bytes into `to`, or skipped when `to` is NULL; how many there were, 0 at the end */
static size_t read_piece(void *arg, void *to, size_t len)
{
    reader_t    *r    = arg;
    const size_t left = (size_t)(r->end - r->at);
    if (len > left) len = left;
    if (to) memcpy(to, r->at, len);
    r->at += len;
    return len;
}

/* the line under a scene: what it is and the time it took, on a band of paper over the bottom of the picture */
static void caption(dgx_screen_t *lcd, const char *what, int64_t us)
{
    char line[80];
    snprintf(line, sizeof line, "%s: %.1f ms", what, (double)us / 1000.0);
    dgx_fill_rectangle(lcd, 0, lcd->height - 16, lcd->width, 16, paper);
    dgx_font_draw(&(dgx_font_context_t){.scr = lcd, .font = &TerminusTTFMedium12, .color = ink, .scale = 1}, 4, lcd->height - 4, line);
    ESP_LOGI(TAG, "%s", line);
}

/* a picture drawn, the time it took to the last pixel on the display */
static int64_t draw(dgx_screen_t *lcd, int x, int y, const dgx_jpeg_t *jpeg, uint32_t flags)
{
    const int64_t   t0 = esp_timer_get_time();
    const esp_err_t rc = dgx_jpeg_draw(lcd, x, y, jpeg, flags);
    dgx_screen_wait(lcd);
    const int64_t t1 = esp_timer_get_time();
    if (rc != ESP_OK) ESP_LOGE(TAG, "dgx_jpeg_draw: %s", esp_err_to_name(rc));
    return t1 - t0;
}

void app_main(void)
{
#ifdef DGX_HOST_WINDOW
    /* the glass of the CYD, 240x320, its SPI at 40 MHz, the screen turned on it as below and the board held so */
    const dgx_host_screen_options_t cyd = {.turn = 270};
    dgx_screen_t                   *lcd = dgx_host_screen_init(240, 320, 16, &cyd);
    if (!lcd) {
        ESP_LOGE(TAG, "dgx_host_screen_init failed");
        return;
    }
#else
    dgx_bus_protocols_t *bus = dgx_spi_init(EXAMPLE_LCD_HOST, SPI_DMA_CH_AUTO, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_MOSI,
                                            (gpio_num_t)EXAMPLE_LCD_PIN_NUM_MISO, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_CLK,
                                            (gpio_num_t)EXAMPLE_LCD_PIN_NUM_CS, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_DC,
                                            EXAMPLE_LCD_SPI_CLOCK_MHZ * 1000 * 1000, 0);
    if (!bus) {
        ESP_LOGE(TAG, "dgx_spi_init failed");
        return;
    }
    dgx_screen_t *lcd = dgx_ili9341_init(bus, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_RST, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_BACKLIGHT, 16, DgxScreenRGB);
    if (!lcd) {
        ESP_LOGE(TAG, "dgx_ili9341_init failed");
        dgx_bus_dispose(&bus);
        return;
    }
#endif
    dgx_screen_orientation(lcd, DgxScreenRightLeft, DgxScreenTopBottom, true);
    paper = dgx_screen_rgb(lcd, 30, 32, 40);
    ink   = dgx_screen_rgb(lcd, 220, 224, 232);

    const dgx_jpeg_t small = {.data = landscape, .size = (size_t)(landscape_end - landscape)};
    int              w = 0, h = 0;
    dgx_jpeg_size(&small, &w, &h);
    int lw = 0, lh = 0;
    dgx_jpeg_size(&(dgx_jpeg_t){.data = large, .size = (size_t)(large_end - large)}, &lw, &lh);
    ESP_LOGI(TAG, "build %d, display %dx%d; landscape.jpg %dx%d, %u bytes; large.jpg %dx%d, %u bytes", BUILD, lcd->width, lcd->height, w, h,
             (unsigned)small.size, lw, lh, (unsigned)(large_end - large));

    char what[64];
    for (;;) {
        /* the size of the screen, from flash */
        snprintf(what, sizeof what, "b%d %dx%d from flash", BUILD, w, h);
        caption(lcd, what, draw(lcd, 0, 0, &small, 0));
        vTaskDelay(pdMS_TO_TICKS(SCENE_MS));

        /* four times as large each way, read piece by piece, a quarter as large */
        reader_t r = {large, large_end};
        snprintf(what, sizeof what, "%dx%d read in pieces, 1/4", lw, lh);
        caption(lcd, what, draw(lcd, 0, 0, &(dgx_jpeg_t){.read = read_piece, .user_data = &r, .reduce = 4}, 0));
        vTaskDelay(pdMS_TO_TICKS(SCENE_MS));

        /* the large picture at its size under the screen, left to right along its middle: the part seen is decoded */
        const dgx_jpeg_t whole = {.data = large, .size = (size_t)(large_end - large)};
        const int        steps = 32, y = -(lh - lcd->height) / 2;
        for (int k = 0; k <= steps; ++k) {
            const int x = -(lw - lcd->width) * k / steps;
            snprintf(what, sizeof what, "%dx%d, the part seen", lw, lh);
            caption(lcd, what, draw(lcd, x, y, &whole, 0));
            vTaskDelay(pdMS_TO_TICKS(SCENE_MS / steps));
        }

        /* half as large, shown twice as large: squares of 2x2 pixels */
        caption(lcd, "1/2, twice as large", draw(lcd, 0, 0, &(dgx_jpeg_t){.data = landscape, .size = small.size, .reduce = 2}, DGX_VSCREEN_SCALE(2)));
        vTaskDelay(pdMS_TO_TICKS(SCENE_MS));

        /* an eighth of the large picture, 160x120, turned a quarter clockwise: 120x160 in the middle */
        dgx_fill_rectangle(lcd, 0, 0, lcd->width, lcd->height, paper);
        caption(lcd, "1/8, turned",
                draw(lcd, (lcd->width - lh / 8) / 2, (lcd->height - 16 - lw / 8) / 2, &(dgx_jpeg_t){.data = large, .size = whole.size, .reduce = 8},
                     DGX_VSCREEN_ORIENTED(DgxOutputRotate90CW)));
        vTaskDelay(pdMS_TO_TICKS(SCENE_MS));
    }
}

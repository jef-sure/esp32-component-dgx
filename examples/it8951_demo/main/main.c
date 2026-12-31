/*
 * The M5Paper: an ESP32 with an e-paper panel of 960x540 and 16 grays behind
 * an IT8951, on SPI. Drawing changes the picture in memory, and the panel
 * shows it after dgx_it8951_refresh().
 *
 * The demo shows, one after another (picture.h):
 *  - the 16 grays, text and figures with soft edges;
 *  - the same strip of grays in each of the five modes of a refresh;
 *  - a counter in the mode A2, as fast as the panel goes;
 *  - the eight ways the screen can lie on the panel: its axes and a letter F;
 *  - the first picture again, which stays: the panel keeps it with no power.
 * The log has the time of each refresh.
 */
#include <stdio.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "bus/dgx_spi_esp32.h"

#include "picture.h"

static const char *TAG = "dgx_it8951_demo";

/* the wiring of the M5Paper; the panel has no reset line of its own */
enum {
    PIN_SCK       = 14,
    PIN_MOSI      = 12,
    PIN_MISO      = 13,
    PIN_CS        = 15,
    PIN_HRDY      = 27,
    PIN_CARD_CS   = 4,  /* the SD card on the same bus */
    PIN_POWER     = 2,  /* high keeps the board on when it runs from its battery */
    PIN_EPD_POWER = 23, /* high powers the panel and its controller */
};

#define SPI_CLOCK_HZ (20 * 1000 * 1000)

static void pin_high(gpio_num_t pin)
{
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 1);
}

/* what is drawn to the panel, and the wait until it is there */
static void show(dgx_screen_t *scr, dgx_it8951_mode_t mode, const char *what)
{
    const int64_t t0 = esp_timer_get_time();
    dgx_it8951_refresh(scr, mode);
    const int64_t t1 = esp_timer_get_time();
    while (dgx_it8951_busy(scr)) vTaskDelay(pdMS_TO_TICKS(10));
    const int64_t t2 = esp_timer_get_time();
    ESP_LOGI(TAG, "%s: sent in %d ms, on the panel after %d ms", what, (int)((t1 - t0) / 1000), (int)((t2 - t1) / 1000));
}

static void hold(int seconds)
{
    vTaskDelay(pdMS_TO_TICKS(seconds * 1000));
}

/* a row for every mode: its name in GC16 first, then its strip of grays in the mode itself */
static void show_modes(dgx_screen_t *scr)
{
    picture_modes(scr);
    show(scr, DGX_IT8951_GC16, "the names of the modes");
    hold(2);
    for (int i = 0; i < MODES; ++i) {
        int x, y, w, h;
        picture_mode_strip(scr, i, &x, &y, &w, &h);
        const int64_t t0 = esp_timer_get_time();
        dgx_it8951_refresh_area(scr, x, y, w, h, modes[i].mode);
        while (dgx_it8951_busy(scr)) vTaskDelay(1);
        ESP_LOGI(TAG, "%s: the strip in %d ms", modes[i].name, (int)((esp_timer_get_time() - t0) / 1000));
    }
}

/* the number is black on white, and its box lies at multiples of 32 pixels: it goes at a bit a pixel */
static void count(dgx_screen_t *scr)
{
    enum { TIMES = 60 };
    picture_counter_page(scr);
    show(scr, DGX_IT8951_GC16, "the page of the counter");
    const int64_t t0 = esp_timer_get_time();
    for (int i = 1; i <= TIMES; ++i) {
        picture_counter(scr, i);
        dgx_it8951_refresh(scr, DGX_IT8951_A2);
    }
    while (dgx_it8951_busy(scr)) vTaskDelay(1);
    ESP_LOGI(TAG, "A2: %d numbers, %d ms each", TIMES, (int)((esp_timer_get_time() - t0) / 1000 / TIMES));
    hold(3);
    /* the last number in GC16, twice, clears what is left of those before it */
    for (int i = 0; i < 2; ++i) dgx_it8951_refresh_area(scr, 0, 0, scr->width, scr->height, DGX_IT8951_GC16);
    hold(3);
}

void app_main(void)
{
    pin_high(PIN_POWER);
    pin_high(PIN_CARD_CS);
    pin_high(PIN_EPD_POWER);
    /* the controller has no D/C line */
    dgx_bus_protocols_t *bus = dgx_spi_init(SPI2_HOST, SPI_DMA_CH_AUTO, PIN_MOSI, PIN_MISO, PIN_SCK, PIN_CS, GPIO_NUM_NC, SPI_CLOCK_HZ);
    if (!bus) {
        ESP_LOGE(TAG, "SPI bus initialization failed");
        return;
    }
    dgx_screen_t *scr = dgx_it8951_init(bus, GPIO_NUM_NC, PIN_HRDY);
    if (!scr) {
        ESP_LOGE(TAG, "screen initialization failed");
        return;
    }
    dgx_it8951_clear(scr); /* the power has just come on: the controller does not know what the panel shows */

    picture_grays(scr);
    show(scr, DGX_IT8951_GC16, "16 grays");
    hold(8);
    show_modes(scr);
    hold(8);
    count(scr);
    for (int way = 0; way < WAYS; ++way) {
        dgx_screen_orientation(scr, ways[way].dir_x, ways[way].dir_y, ways[way].swap_xy);
        picture_way(scr, way);
        show(scr, DGX_IT8951_GC16, ways[way].name);
        hold(3);
    }
    dgx_screen_orientation(scr, DgxScreenLeftRight, DgxScreenTopBottom, false);
    picture_grays(scr);
    show(scr, DGX_IT8951_GC16, "16 grays");
    dgx_it8951_sleep(scr);
    ESP_LOGI(TAG, "done: the panel keeps the last picture");
}

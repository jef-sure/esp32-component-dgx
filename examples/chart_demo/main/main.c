/*
 * Charts on a CYD (ESP32-2432S028R: an ILI9341 of 320x240 over SPI), four pages in turn:
 *
 *   A  a day of weather: the temperature as a smooth curve with the area under it, the rain as bars of a scale of
 *      their own, axes on three sides; drawn once into a virtual screen and sent;
 *   B  a chart whose values move left as new ones come in, on a virtual screen as large as the charts, which moves
 *      the picture in its memory and draws only the new edge;
 *   C  a chart that sweeps, drawn straight onto the display: a new value takes the place of the oldest, and only the
 *      strips of columns around it are drawn and sent;
 *   D  a pie and a ring of slices whose values change.
 *
 * What every page takes to draw goes to the serial log.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "bus/dgx_spi_esp32.h"
#include "dgx_chart.h"
#include "dgx_colors.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_screen.h"
#include "dgx_vscreen.h"
#include "drivers/ili9341.h"
#include "fonts/LiberationSansRegular12.h"

static const char *TAG = "dgx_chart_demo";

#define EXAMPLE_LCD_HOST SPI2_HOST

static const int EXAMPLE_LCD_PIN_NUM_MOSI      = 13;
static const int EXAMPLE_LCD_PIN_NUM_MISO      = 12;
static const int EXAMPLE_LCD_PIN_NUM_CLK       = 14;
static const int EXAMPLE_LCD_PIN_NUM_CS        = 15;
static const int EXAMPLE_LCD_PIN_NUM_DC        = 2;
static const int EXAMPLE_LCD_PIN_NUM_RST       = GPIO_NUM_NC;
static const int EXAMPLE_LCD_PIN_NUM_BACKLIGHT = 21;
static const int EXAMPLE_LCD_SPI_CLOCK_MHZ     = 40;

/* the band of the screen under the title where the charts are, and the virtual screen as large as it */
#define BAND_Y 22
#define BAND_H 176
/* how long a page stays */
#define PAGE_US 10000000LL

static uint32_t rgb(int r, int g, int b)
{
    return dgx_rgb_to_16(r, g, b);
}

static uint32_t paper, ink, dim, lines;
static dgx_font_context_t label;

static void title(dgx_screen_t *lcd, const char *text)
{
    dgx_fill_rectangle(lcd, 0, 0, lcd->width, BAND_Y, paper);
    const dgx_font_context_t big = {.scr = lcd, .font = &LiberationSansRegular12, .color = ink};
    dgx_font_draw(&big, 8, 16, text);
}

static int64_t now_us(void)
{
    return esp_timer_get_time();
}

/* ---- A: a day of weather ---- */

enum { DAY = 48 }; /* half hours */

static void half_hour(const dgx_chart_t *chart, int place, char *buf, int size, void *user_data)
{
    snprintf(buf, size, "%02d:00", place / 2);
}

static void page_day(dgx_screen_t *lcd, dgx_screen_t *band)
{
    static int32_t temperature[DAY], rain[DAY];
    for (int i = 0; i < DAY; ++i) {
        /* tenths of a degree, and of a millimetre */
        temperature[i] = (int32_t)lroundf(95 + 60 * sinf((i - 15) * 6.2832f / DAY) + 9 * sinf(i * 1.7f));
        rain[i]        = i > 22 && i < 31 ? (i * 37) % 23 : 0;
    }
    temperature[36] = temperature[37] = DGX_CHART_GAP; /* the sensor was off for an hour */
    const uint32_t     warm     = rgb(255, 170, 60);
    dgx_chart_series_t series[] = {
        {.values = rain, .kind = DGX_CHART_BARS, .flags = DGX_CHART_RIGHT, .paint = {.color = rgb(70, 110, 200)}},
        {.values = temperature,
         .kind   = DGX_CHART_CURVE,
         .width  = 40,
         .flags  = DGX_CHART_AREA,
         .paint  = {.color = warm, .flags = DGX_PAINT_SOFT},
         .area   = {.color = warm, .color2 = paper, .gy = {8 * 16, 148 * 16}, .opacity = 110, .flags = DGX_PAINT_LINEAR | DGX_PAINT_OPACITY | DGX_PAINT_SOFT}},
    };
    dgx_chart_t chart = {.x = 40, .y = 8, .w = 240, .h = 140, .series = series, .series_count = 2, .count = DAY, .paper = paper, .grid = lines,
                         .flags = DGX_CHART_GRID, .grid_x = 6};
    const dgx_chart_axis_t axes[] = {
        {.side = DGX_CHART_AXIS_LEFT, .color = dim, .tick = 3, .gap = 2, .text = &label, .decimals = 1, .unit = "\xc2\xb0"},
        {.side = DGX_CHART_AXIS_RIGHT, .color = dim, .tick = 3, .gap = 2, .text = &label, .decimals = 1},
        {.side = DGX_CHART_AXIS_BOTTOM, .flags = DGX_CHART_AXIS_LINE, .color = dim, .tick = 3, .gap = 2, .text = &label, .every = 12, .label = half_hour},
    };
    title(lcd, "A  a day: degrees and millimetres of rain");
    label.scr = band;
    dgx_fill_rectangle(band, 0, 0, band->width, band->height, paper);
    int64_t t0 = now_us();
    dgx_chart_draw(band, &chart);
    int64_t t1 = now_us();
    for (int i = 0; i < 3; ++i) dgx_chart_axis_draw(band, &chart, &axes[i]);
    int64_t t2 = now_us();
    dgx_vscreen_to_screen(lcd, 0, BAND_Y, band, 0);
    int64_t t3 = now_us();
    ESP_LOGI(TAG, "A: chart %lld us, three axes %lld us, sent in %lld us", t1 - t0, t2 - t1, t3 - t2);
    vTaskDelay(pdMS_TO_TICKS(PAGE_US / 1000));
}

/* ---- B: values that move left ---- */

/* a reading: two waves and a little noise */
static int32_t reading(float s)
{
    return (int32_t)lroundf(55 * sinf(s * 0.9f) + 25 * sinf(s * 3.1f) + (float)(rand() % 13 - 6));
}

static void page_moving(dgx_screen_t *lcd, dgx_screen_t *band)
{
    /* 140 values two pixels apart: the picture moves by whole pixels, in the memory of the virtual screen */
    enum { N = 140 };
    static int32_t     values[N];
    const uint32_t     green  = rgb(90, 210, 130);
    dgx_chart_series_t series = {.values = values,
                                 .kind   = DGX_CHART_CURVE,
                                 .width  = 32,
                                 .flags  = DGX_CHART_AREA,
                                 .paint  = {.color = green, .flags = DGX_PAINT_SOFT},
                                 .area   = {.color = green, .opacity = 60, .flags = DGX_PAINT_OPACITY}};
    dgx_chart_t chart = {.x = 40, .y = 8, .w = (N - 1) * 2 + 1, .h = 150, .series = &series, .series_count = 1, .count = N, .min = {-100}, .max = {100},
                         .paper = paper, .grid = lines, .flags = DGX_CHART_GRID, .grid_x = 20, .mode = DGX_CHART_SHIFT};
    for (int i = 0; i < N; ++i) values[i] = DGX_CHART_GAP;
    const dgx_chart_axis_t left = {.side = DGX_CHART_AXIS_LEFT, .color = dim, .tick = 3, .gap = 2, .text = &label};
    title(lcd, "B  values come in at the right and move left");
    label.scr = band;
    dgx_fill_rectangle(band, 0, 0, band->width, band->height, paper);
    dgx_chart_draw(band, &chart);
    dgx_chart_axis_draw(band, &chart, &left);
    dgx_vscreen_to_screen(lcd, 0, BAND_Y, band, 0);
    int64_t start = now_us(), drawing = 0, sending = 0;
    int     pushes = 0;
    while (now_us() - start < PAGE_US) {
        const int32_t v  = reading((now_us() - start) * 1e-6f);
        const int64_t t0 = now_us();
        dgx_chart_push(band, &chart, &v, NULL);
        const int64_t t1 = now_us();
        dgx_vscreen_region_to_screen(lcd, chart.x, BAND_Y + chart.y, band, chart.x, chart.y, chart.w, chart.h, 0);
        drawing += t1 - t0, sending += now_us() - t1, ++pushes;
        vTaskDelay(pdMS_TO_TICKS(25));
    }
    ESP_LOGI(TAG, "B: %d values, a value drawn in %lld us, the field sent in %lld us", pushes, drawing / pushes, sending / pushes);
}

/* ---- C: a sweep, straight onto the display ---- */

static void page_sweep(dgx_screen_t *lcd)
{
    /* 100 values three pixels apart, a line and bars of how much it changed, hard edges: the display cannot be read */
    enum { N = 100 };
    static int32_t     line[N], change[N];
    dgx_chart_series_t series[] = {
        {.values = change, .kind = DGX_CHART_BARS, .width = 32, .paint = {.color = rgb(70, 80, 120)}},
        {.values = line, .kind = DGX_CHART_LINE, .width = 32, .paint = {.color = rgb(255, 210, 80)}},
    };
    for (int i = 0; i < N; ++i) line[i] = change[i] = DGX_CHART_GAP;
    dgx_chart_t chart = {.x = 10, .y = BAND_Y + 8, .w = N * 3, .h = 160, .series = series, .series_count = 2, .count = N, .min = {-100}, .max = {100},
                         .paper = paper, .grid = lines, .flags = DGX_CHART_GRID, .grid_x = 10, .mode = DGX_CHART_SWEEP};
    title(lcd, "C  a sweep, written straight to the display");
    dgx_fill_rectangle(lcd, 0, BAND_Y, lcd->width, BAND_H, paper);
    dgx_chart_draw(lcd, &chart);
    int64_t start = now_us(), drawing = 0;
    int     pushes = 0;
    int32_t was    = 0;
    while (now_us() - start < PAGE_US) {
        const int32_t v      = reading((now_us() - start) * 1e-6f);
        const int32_t pair[] = {(v - was) * 3, v};
        was                  = v;
        const int64_t t0     = now_us();
        dgx_chart_push(lcd, &chart, pair, NULL);
        drawing += now_us() - t0, ++pushes;
        vTaskDelay(pdMS_TO_TICKS(25));
    }
    ESP_LOGI(TAG, "C: %d values, a value drawn and sent in %lld us", pushes, drawing / pushes);
}

/* ---- D: a pie and a ring ---- */

static void page_pie(dgx_screen_t *lcd, dgx_screen_t *band)
{
    int32_t           values[5];
    const uint32_t    colors[] = {rgb(255, 170, 60), rgb(70, 110, 200), rgb(90, 200, 120), rgb(200, 80, 110), rgb(220, 220, 220)};
    dgx_paint_t       paints[5];
    for (int i = 0; i < 5; ++i) paints[i] = (dgx_paint_t){.color = colors[i], .flags = DGX_PAINT_SOFT};
    title(lcd, "D  a pie and a ring of the same values");
    int64_t start = now_us(), drawing = 0;
    int     drawn = 0;
    while (now_us() - start < PAGE_US) {
        for (int i = 0; i < 5; ++i) values[i] = 5 + rand() % 40;
        const dgx_chart_pie_t pie  = {.x = 80 * 16, .y = 88 * 16, .r_outer = 72 * 16, .values = values, .count = 5, .paints = paints};
        const dgx_chart_pie_t ring = {.x = 240 * 16, .y = 88 * 16, .r_inner = 42 * 16, .r_outer = 72 * 16, .values = values, .count = 5,
                                      .paints = paints, .gap = 3 * 16};
        const int64_t         t0   = now_us();
        dgx_fill_rectangle(band, 0, 0, band->width, band->height, paper);
        dgx_chart_pie_draw(band, &pie);
        dgx_chart_pie_draw(band, &ring);
        drawing += now_us() - t0, ++drawn;
        dgx_vscreen_to_screen(lcd, 0, BAND_Y, band, 0);
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    ESP_LOGI(TAG, "D: the pie and the ring drawn in %lld us", drawing / drawn);
}

void app_main(void)
{
    ESP_LOGI(TAG, "Starting chart demo on CYD");
    dgx_bus_protocols_t *bus = dgx_spi_init(EXAMPLE_LCD_HOST, SPI_DMA_CH_AUTO, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_MOSI, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_MISO,
                                            (gpio_num_t)EXAMPLE_LCD_PIN_NUM_CLK, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_CS, (gpio_num_t)EXAMPLE_LCD_PIN_NUM_DC,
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
    dgx_screen_orientation(lcd, DgxScreenRightLeft, DgxScreenTopBottom, true);
    paper = rgb(16, 18, 24), ink = rgb(230, 232, 240), dim = rgb(110, 115, 130), lines = rgb(42, 46, 58);
    label = (dgx_font_context_t){.font = &LiberationSansRegular12, .color = rgb(170, 175, 190)};
    dgx_fill_rectangle(lcd, 0, 0, lcd->width, lcd->height, paper);
    /* the charts of A, B and D are drawn here, 110 KB, and sent */
    dgx_screen_t *band = dgx_vscreen_init(lcd->width, BAND_H, 16, DgxScreenRGB);
    if (!band) {
        ESP_LOGE(TAG, "No memory for the band of the charts");
        dgx_screen_destroy(&lcd);
        dgx_bus_dispose(&bus);
        return;
    }
    for (;;) {
        page_day(lcd, band);
        page_moving(lcd, band);
        page_sweep(lcd);
        page_pie(lcd, band);
    }
}

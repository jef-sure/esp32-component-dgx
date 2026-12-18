/*
 * Flip clock for the CYD. Hours and minutes flip on two cards, with the date below. jef-sure/board-setup gets the Wi-Fi
 * credentials from a phone (QR code on screen, ESP BLE Provisioning app) and sets the clock by SNTP. Hold BOOT for two
 * seconds to open the settings page, where the time zone is set. The drawing is in clock_face.c.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board_setup.h"
#include "bus/dgx_spi_esp32.h"
#include "clock_face.h"
#include "dgx_screen.h"
#include "drivers/ili9341.h"
#include "settings.h" /* generated from settings.html: settings_t, settings_get(), settings_form */

static const char *TAG = "flip_clock";

/* CYD: ILI9341 on SPI2 */
#define LCD_HOST      SPI2_HOST
#define PIN_MOSI      13
#define PIN_MISO      12
#define PIN_CLK       14
#define PIN_CS        15
#define PIN_DC        2
#define PIN_BACKLIGHT 21
#define LCD_SPI_HZ    (40 * 1000 * 1000)
#define LCD_BITS      16

#define DATE_MAX 32 /* "Wednesday, 30 September" with its terminating zero fits */

#define PIN_BOOT         0                 /* the BOOT button */
#define SETTINGS_HOLD_US (2 * 1000 * 1000) /* held this long, it opens the settings page */

static const char *const weekdays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const months[]   = {"January", "February", "March",     "April",   "May",      "June",
                                       "July",    "August",   "September", "October", "November", "December"};

/* Two digits, "07" */
static void card_text(int value, char out[CLOCK_TEXT_MAX])
{
    out[0] = (char)('0' + value / 10);
    out[1] = (char)('0' + value % 10);
    out[2] = '\0';
}

/*
 * On the first time sync the clock counts up from 00:00 in fast flaps, each starting when the previous one is halfway
 * down, and then makes one normal flip to the current time. shown[] holds what each card shows, -1 for "--".
 */
typedef struct
{
    int  shown[2];
    bool done;
} catch_up_t;

static void catch_up(catch_up_t *cu, const struct tm *t, int64_t now_us)
{
    const int target[2] = {[CLOCK_HOURS] = t->tm_hour, [CLOCK_MINUTES] = t->tm_min};
    char      text[CLOCK_TEXT_MAX];
    cu->done = true;
    for (clock_card_t card = CLOCK_HOURS; card <= CLOCK_MINUTES; ++card) {
        int *shown = &cu->shown[card];
        if (*shown + 1 < target[card]) {
            card_text(*shown + 1, text);
            if (clock_face_rush(card, text, now_us)) ++*shown;
            cu->done = false;
        } else if (*shown != target[card]) {
            /* the final flip; also where the time has passed the hour or midnight during the count */
            card_text(target[card], text);
            clock_face_flip(card, text, now_us);
            *shown = target[card];
        }
    }
}

void app_main(void)
{
    settings_t settings;
    settings_get(&settings);
    setenv("TZ", settings.timezone, 1);
    tzset();

    dgx_bus_protocols_t *bus    = dgx_spi_init(LCD_HOST, SPI_DMA_CH_AUTO, PIN_MOSI, PIN_MISO, PIN_CLK, PIN_CS, PIN_DC, LCD_SPI_HZ, 0);
    dgx_screen_t        *screen = bus ? dgx_ili9341_init(bus, GPIO_NUM_NC, PIN_BACKLIGHT, LCD_BITS, DgxScreenRGB) : NULL;
    if (!screen) {
        ESP_LOGE(TAG, "display init failed");
        return;
    }
    dgx_screen_orientation(screen, DgxScreenRightLeft, DgxScreenTopBottom, true);

    /* With no stored Wi-Fi credentials this shows a QR code for the phone and restarts once it has them. Otherwise it
       connects in the background and sets the clock by SNTP. */
    board_setup_start(&(board_setup_t){.name = "CLOCK", .pop = "flipclock", .screen = screen, .form = &settings_form});

    gpio_config(&(gpio_config_t){.pin_bit_mask = 1ull << PIN_BOOT, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE});

    if (!clock_face_start(screen, "--", "--", "Waiting for the time")) {
        ESP_LOGE(TAG, "out of memory for the clock face");
        return;
    }

    catch_up_t cu = {
        .shown = {-1, -1}
    };
    char    shown_date[DATE_MAX] = "";
    int64_t pressed_us = 0, draw_us = 0;
    int     frames = 0;
    while (true) {
        const int64_t now_us = esp_timer_get_time();
        if (board_setup_has_time()) {
            const time_t now = time(NULL);
            struct tm    t;
            localtime_r(&now, &t);
            if (!cu.done) {
                catch_up(&cu, &t, now_us);
            } else {
                char text[CLOCK_TEXT_MAX];
                card_text(t.tm_hour, text);
                clock_face_flip(CLOCK_HOURS, text, now_us);
                card_text(t.tm_min, text);
                clock_face_flip(CLOCK_MINUTES, text, now_us);
            }
            char date[DATE_MAX];
            snprintf(date, sizeof date, "%s, %d %s", weekdays[t.tm_wday], t.tm_mday, months[t.tm_mon]);
            if (strcmp(date, shown_date)) {
                clock_face_date(date);
                strcpy(shown_date, date);
            }
        }

        const bool    moving  = clock_face_frame(now_us);
        const int64_t done_us = esp_timer_get_time();
        if (moving) {
            draw_us += done_us - now_us;
            ++frames;
        } else if (frames) {
            ESP_LOGI(TAG, "flip: %d frames, %.1f ms each", frames, draw_us / 1000.0f / frames);
            frames  = 0;
            draw_us = 0;
        }

        if (gpio_get_level(PIN_BOOT) == 0) {
            if (!pressed_us) pressed_us = done_us;
            if (done_us - pressed_us >= SETTINGS_HOLD_US) board_setup_settings(); /* restarts into the settings page */
        } else {
            pressed_us = 0;
        }
        /* draw as fast as possible while anything moves or the count goes on; otherwise check the clock 5 times a second */
        vTaskDelay(moving || (board_setup_has_time() && !cu.done) ? 1 : pdMS_TO_TICKS(200));
    }
}

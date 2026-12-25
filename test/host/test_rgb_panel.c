/*
 * A panel of the RGB bus that is set up by commands, on the three wires of
 * its SPI: what the levels of the wires say is read as the panel reads them,
 * a bit at every rising edge of the clock while the panel is selected, nine
 * bits a word, the first of them 0 for a command and 1 for a parameter. The
 * words have to be the table of the panel, sent before the picture; a panel
 * with no table sends nothing and needs no wires, and one with a table and
 * no wires is refused.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "check.h"

#include "driver/gpio.h"

/* ---- the wires, as the panel sees them ---- */

enum { CS = 16, SCK = 2, SDA = 1, LIGHT = 6, PINS = 32 };

static int      level[PINS];      /* what each pin is at; -1 when it is no output yet */
static uint16_t words[1024];      /* what the panel took */
static int      words_n, bits, word;
static uint32_t waited_ms;        /* all waits together */
static int      wait_after[1024]; /* the wait after so many words */
static int      wrong;            /* the data changed while the clock was high, or a word broke off */
static int      video_after;      /* how many words had come when the picture started; -1 when it did not */

static void wire_mode(gpio_num_t pin, int mode)
{
    if (mode != GPIO_MODE_OUTPUT) ++wrong;
    if (level[pin] < 0) level[pin] = 0;
}

static void wire_level(gpio_num_t pin, int to)
{
    if (pin == SCK && to && !level[SCK] && level[CS] == 0) {
        word = word << 1 | level[SDA];
        if (++bits == 9) {
            if (words_n < 1024) words[words_n++] = (uint16_t)word;
            bits = word = 0;
        }
    }
    if (pin == SDA && to != level[SDA] && level[SCK] == 1 && level[CS] == 0) ++wrong;
    if (pin == CS && to && bits) ++wrong, bits = word = 0;
    level[pin] = to;
}

static void wait_ms(uint32_t ms)
{
    waited_ms += ms;
    wait_after[words_n] += (int)ms;
}

#define dgx_gpio_set_level(pin, to)       wire_level((pin), (int)(to))
#define dgx_gpio_set_direction(pin, mode) wire_mode((pin), (int)(mode))
#define dgx_delay(ms)                     wait_ms(ms)

#include "drivers/dgx_lcd_init.c"
#include "bus/dgx_rgb_spi_priv.h"
#include "drivers/rgb_panel.c"

/* ---- the bus of the picture ---- */

static dgx_bus_protocols_t rgb = {.bus_type = DGX_BUS_RGB, .bus_name = "RGB"};
static dgx_rgb_spi_t       spi;
static bool                has_spi, video_works;

bool dgx_rgb_video_setup(dgx_bus_protocols_t *bus, const dgx_rgb_video_t *video, bool swap_rb, uint8_t frames)
{
    (void)bus, (void)video, (void)swap_rb, (void)frames;
    video_after = words_n;
    return video_works;
}
dgx_bus_protocols_t *dgx_rgb_spi_bus(dgx_bus_protocols_t *bus) { return bus == &rgb && has_spi ? &spi.protocols : NULL; }
uint32_t dgx_rgb_pixel_clock(dgx_bus_protocols_t *bus) { (void)bus; return 16000000u; }
void     dgx_rgb_orientation(dgx_bus_protocols_t *bus, bool mirror_x, bool mirror_y, bool swap_xy) { (void)bus, (void)mirror_x, (void)mirror_y, (void)swap_xy; }
void     dgx_rgb_clock_range(dgx_bus_protocols_t *bus, uint32_t min_hz, uint32_t max_hz) { (void)bus, (void)min_hz, (void)max_hz; }
static void destroy(dgx_screen_t **scr) { free(*scr), *scr = NULL; }
void     dgx_rgb_screen_functions(dgx_screen_t *scr) { scr->destroy = destroy; }

static void begin(bool with_spi)
{
    for (int i = 0; i < PINS; ++i) level[i] = -1;
    memset(wait_after, 0, sizeof(wait_after));
    words_n = bits = word = wrong = 0;
    waited_ms   = 0;
    video_after = -1;
    video_works = true;
    has_spi     = with_spi;
    if (with_spi) dgx_rgb_spi_begin(&spi, &(dgx_rgb_spi_pins_t){.cs = CS, .sck = SCK, .sda = SDA});
}

static dgx_screen_t *make(const dgx_rgb_panel_t *panel)
{
    return dgx_rgb_panel_init(&rgb, panel, GPIO_NUM_NC, LIGHT, 16, DgxScreenRGB, DgxRgbOneFrame);
}

/* the words from `at` on are those of the table; the place after them, or -1 */
static int follows(int at, const dgx_lcd_init_cmd_t *table)
{
    for (; table->databytes != 0xff; ++table) {
        if (words[at++] != table->cmd) return -1;
        for (int i = 0; i < table->databytes; ++i)
            if (words[at++] != (0x100 | table->data[i])) return -1;
        if (table->delay && wait_after[at] != (int)table->delay) return -1;
    }
    return at;
}

/* ---- the tests ---- */

static void test_words(void)
{
    static const dgx_lcd_init_cmd_t few[] = {
        {0xFF, 0, 5, 0, {0x77, 0x01, 0x00, 0x00, 0x10}},
        {0x11, 0, 0, 120, {0}},
        {0xA5, 0, 1, 0, {0x5A}},
        {0, 0, 0xff, 0, {0}},
    };
    static const uint16_t want[] = {0x0FF, 0x177, 0x101, 0x100, 0x100, 0x110, 0x011, 0x0A5, 0x15A};
    dgx_rgb_panel_t       panel  = dgx_rgb_panel_st7701_480x480;
    panel.init                   = few;
    begin(true);
    CHECK(level[CS] == 1 && level[SCK] == 0); /* the panel is not selected before the first command */
    dgx_screen_t *scr = make(&panel);
    CHECK(scr != NULL); /* a panel with commands and wires is made */
    CHECK(words_n == 9 && !memcmp(words, want, sizeof(want)));
    CHECK(wait_after[7] == 120); /* the wait of the table comes after its command */
    CHECK(video_after == 9); /* the commands go before the picture */
    CHECK(wrong == 0 && bits == 0); /* whole words, the data still while the clock is high */
    CHECK(level[CS] == 1); /* the panel is let go of: what the wires do later is not for it */
    CHECK(level[LIGHT] == 1); /* the backlight is on at the end */
    dgx_screen_destroy(&scr);
}

static void test_st7701(void)
{
    begin(true);
    dgx_screen_t *scr = make(&dgx_rgb_panel_st7701_480x480);
    CHECK(scr != NULL); /* the ST7701 of 480x480 is made */
    if (!scr) return;
    CHECK(scr->width == 480 && scr->height == 480);
    CHECK(follows(0, dgx_rgb_panel_st7701_480x480.init) == words_n && words_n > 100); /* the whole table of the panel */
    /* the commands of the end mean themselves only with no bank chosen */
    int bank = -1, slpout = -1, dispon = -1;
    for (int i = 0; i < words_n; ++i) {
        if (words[i] == 0x0FF) bank = words[i + 5] & 0xff;
        if (words[i] == 0x011) slpout = bank;
        if (words[i] == 0x029) dispon = bank;
    }
    CHECK(slpout == 0 && dispon == 0); /* no bank chosen */

    int at = words_n;
    CHECK(dgx_screen_display(scr, false) == ESP_OK); /* the picture off */
    CHECK(words_n == at + 1 && words[at] == 0x028); /* DISPOFF and nothing else */
    CHECK(dgx_screen_display(scr, true) == ESP_OK); /* the picture on */
    CHECK(words_n == at + 2 && words[at + 1] == 0x029); /* DISPON and nothing else */
    CHECK(level[CS] == 1 && wrong == 0); /* let go of after each */
    dgx_screen_destroy(&scr);
}

static void test_without(void)
{
    begin(false);
    CHECK(make(&dgx_rgb_panel_st7701_480x480) == NULL); /* commands and no wires for them: refused */
    CHECK(video_after == -1); /* and before the picture is started */

    /* a panel with no commands is what it was, with wires or without */
    for (int with = 0; with < 2; ++with) {
        begin(with);
        dgx_screen_t *scr = make(&dgx_rgb_panel_ek9716_800x480);
        CHECK(scr != NULL && words_n == 0); /* no table, nothing sent */
        CHECK(dgx_screen_display(scr, false) == ESP_ERR_NOT_SUPPORTED && words_n == 0); /* and its picture is not turned off by a command */
        dgx_screen_destroy(&scr);
    }

    begin(true);
    video_works = false;
    CHECK(make(&dgx_rgb_panel_st7701_480x480) == NULL); /* no picture, no screen */
    CHECK(level[LIGHT] != 1); /* and no backlight */
}

/* the names of before are the same panels */
static void test_names(void)
{
    DGX_DEPRECATED_USE_BEGIN
    const dgx_rgb_panel_t *volatile before[] = {&dgx_rgb_panel_jc8048b070n, &dgx_rgb_panel_jc1060f570};
    DGX_DEPRECATED_USE_END
    CHECK(before[0] == &dgx_rgb_panel_ek9716_800x480);
    CHECK(before[1] == &dgx_rgb_panel_jd9165_1024x600);
}

int main(void)
{
    test_words();
    test_st7701();
    test_without();
    test_names();
    CHECK_DONE();
}

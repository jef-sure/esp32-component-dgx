/*
 * The IT8951 driver against a model of the controller, as one with a panel
 * of 960x540 behaves: transfers of 16-bit words that begin with 6000h (a
 * command), 0000h (data) or 1000h (a read); HRDY low for a while after any
 * of them, and nothing taken then; the words of a long answer now and then
 * late, and then the word before once more, a violation when they are read
 * faster than at 1 MHz; the picture a byte a pixel in its memory,
 * turned while it is loaded, a row of a load beginning at a multiple of a
 * word; a refresh of a bit a pixel by a register the whole panel shares;
 * grays that a mode does not have left on the glass as they were. What the
 * glass shows has to be the screen as it lies on the panel, in the grays of
 * the mode, inside the areas refreshed, and what it was before elsewhere.
 * The model counts as a violation whatever would go wrong on a panel: a
 * transfer HRDY was not looked at before, pixels into an area that is still
 * changing, two refreshes of one place, the register changed under a refresh.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"

#include "driver/gpio.h"

#define PIN_RST  16
#define PIN_HRDY 27

static int hrdy_level(int pin);
static int resets, inputs;

static esp_err_t pin_set_level(gpio_num_t pin, uint32_t level)
{
    CHECK(pin == PIN_RST);
    resets += !level;
    return ESP_OK;
}

static esp_err_t pin_set_direction(gpio_num_t pin, gpio_mode_t mode)
{
    CHECK(pin == PIN_RST ? mode == GPIO_MODE_OUTPUT : pin == PIN_HRDY && mode == GPIO_MODE_INPUT);
    inputs += mode == GPIO_MODE_INPUT;
    return ESP_OK;
}

#define dgx_gpio_set_level(pin, level)    pin_set_level(pin, level)
#define dgx_gpio_set_direction(pin, mode) pin_set_direction(pin, mode)
#define dgx_gpio_get_level(pin)           hrdy_level(pin)

static uint32_t paused_us; /* since the last transfer */
#define dgx_delay_us(us) ((void)(paused_us += (us)))

static bool no_memory;

static void *test_calloc(size_t n, size_t size)
{
    return no_memory ? NULL : calloc(n, size);
}

#define calloc test_calloc
#include "drivers/it8951.c"
#undef calloc

#include "dgx_colors.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_vscreen.h"
#include "fonts/TerminusTTFMedium12.h"

/* the panel under test */
static int pw, ph;

static uint32_t seed = 8951;

static int rnd(int lo, int hi)
{
    seed = seed * 1664525u + 1013904223u;
    return lo + (int)((seed >> 8) % (uint32_t)(hi - lo + 1));
}

/* ---- the controller ---- */

#define MOST    (1872 * 1404)
#define PICTURE 0x001236E0u

static uint8_t  memory[MOST], glass[MOST], want[MOST]; /* a byte a pixel; grays 0..15 on the glass */
static uint16_t regs[0x2000];
static uint16_t cmd, args[8];
static int      nargs;
static uint16_t answer[20];
static int      answers;
static int      low_left; /* looks at HRDY that still find it low */
static bool     looked;   /* HRDY was found high since the last transfer */
static bool     asleep, loading, mute;
static struct {
    int  bpp, turn, x, y, w, h, row, word;
    bool big;
} load;
static struct {
    int x, y, w, h, left; /* left: looks at the register of the engines it still takes */
} engine[16];
static long violations, transfers, pixel_bytes, longest;
static int  refreshes, bit_refreshes, most_engines, wakes, last_mode;

#define VIOLATION(...)                                       \
    do {                                                     \
        if (violations++ < 10) {                             \
            fprintf(stderr, "model: " __VA_ARGS__);          \
            fputc('\n', stderr);                             \
        }                                                    \
    } while (0)

static int engines_at_work(void)
{
    int bits = 0;
    for (int i = 0; i < 16; ++i) bits |= (engine[i].left > 0) << i;
    return bits;
}

static bool changing(int x, int y)
{
    for (int i = 0; i < 16; ++i) {
        if (engine[i].left > 0 && x >= engine[i].x && x < engine[i].x + engine[i].w && y >= engine[i].y && y < engine[i].y + engine[i].h) return true;
    }
    return false;
}

static void power_on(int w, int h)
{
    pw = w, ph = h;
    memset(regs, 0, sizeof(regs));
    memset(engine, 0, sizeof(engine));
    for (int i = 0; i < pw * ph; ++i) memory[i] = (uint8_t)rnd(0, 255), want[i] = glass[i] = (uint8_t)rnd(0, 15);
    asleep = loading = false, looked = false, low_left = 150, cmd = 0, answers = 0;
    regs[0x113A] = 0x0010; /* something of its own beside the bit of the mode */
}

/* pixel (px, py) of a load, of 8 bits */
static void load_pixel(int px, int py, uint8_t value)
{
    const int x = load.x + px, y = load.y + py;
    int       mx = x, my = y;
    if (load.turn == 1) mx = y, my = ph - 1 - x;
    if (load.turn == 2) mx = pw - 1 - x, my = ph - 1 - y;
    if (load.turn == 3) mx = pw - 1 - y, my = x;
    if (mx < 0 || my < 0 || mx >= pw || my >= ph) {
        VIOLATION("a pixel off the memory");
        return;
    }
    /* the glass a byte is read for: eight pixels in a refresh of a bit a pixel, one otherwise */
    if (engines_at_work() && ((regs[0x113A] & 4) ? changing(mx * 8, my) : changing(mx, my))) VIOLATION("pixels into an area that is changing");
    memory[my * pw + mx] = value;
}

static void load_word(uint16_t word)
{
    if (load.row >= load.h) {
        VIOLATION("pixels past the end of a load");
        return;
    }
    if (!load.big) word = (uint16_t)(word << 8 | word >> 8);
    const int per = load.bpp == 2 ? 4 : 2, bits = 16 / per, lead = load.x % per;
    for (int i = 0; i < per; ++i) {
        const int at = load.word * per + i, value = word >> (16 - bits * (i + 1)) & ((1 << bits) - 1);
        if (at >= lead && at < lead + load.w) load_pixel(at - lead, load.row, (uint8_t)(bits == 4 ? value << 4 : value));
    }
    if (++load.word * per >= lead + load.w) load.word = 0, ++load.row;
}

static void show_area(int x, int y, int w, int h, int mode)
{
    const bool one_bit = regs[0x113A] & 4;
    if (w <= 0 || h <= 0 || x + w > pw || y + h > ph) {
        VIOLATION("a refresh of %d,%d %dx%d", x, y, w, h);
        return;
    }
    int slot = -1, busy = 0;
    for (int i = 0; i < 16; ++i) {
        if (engine[i].left <= 0) {
            if (slot < 0) slot = i;
            continue;
        }
        ++busy;
        if (x < engine[i].x + engine[i].w && engine[i].x < x + w && y < engine[i].y + engine[i].h && engine[i].y < y + h) VIOLATION("a refresh over one under way");
    }
    if (slot < 0) {
        VIOLATION("a refresh with every engine at work");
        return;
    }
    if (busy + 1 > most_engines) most_engines = busy + 1;
    if (one_bit && ((x & 31) || ((x + w) & (x + w == pw ? 15 : 31)))) VIOLATION("a bit a pixel for %d,%d %dx%d", x, y, w, h);
    engine[slot].x = x, engine[slot].y = y, engine[slot].w = w, engine[slot].h = h, engine[slot].left = rnd(3, 40);
    ++refreshes, bit_refreshes += one_bit, last_mode = mode;
    for (int j = y; j < y + h; ++j) {
        for (int i = x; i < x + w; ++i) {
            uint8_t v = memory[j * pw + i] >> 4;
            if (one_bit) v = (memory[j * pw + i / 8] >> (i & 7) & 1 ? regs[0x1250] & 0xff : regs[0x1250] >> 8) >> 4;
            uint8_t *g = &glass[j * pw + i];
            switch (mode) {
            case 0:
                *g = 15;
                break;
            case 1:
            case 6:
                if (v == 0 || v == 15) *g = v;
                break;
            case 7:
                if (v % 5 == 0) *g = v;
                break;
            case 2:
            case 3:
                *g = v;
                break;
            default:
                VIOLATION("mode %d", mode);
            }
        }
    }
}

static int  infos, info_bad; /* how often the controller was asked of itself, and which answer has a wrong size, the first is 1 */

static void take_command(uint16_t c)
{
    if (asleep && c != 0x0001) VIOLATION("command %04x in sleep", c);
    if (loading && c != 0x0022) VIOLATION("command %04x inside a load", c);
    cmd = c, nargs = 0, answers = 0;
    switch (c) {
    case 0x0001:
        wakes += asleep;
        asleep = false;
        break;
    case 0x0003:
        if (engines_at_work()) VIOLATION("sleep under a refresh");
        asleep = true;
        break;
    case 0x0010:
    case 0x0011:
    case 0x0021:
    case 0x0037:
        break;
    case 0x0022:
        if (!loading || load.row != load.h || load.word) VIOLATION("a load ends at row %d of %d", load.row, load.h);
        loading = false;
        break;
    case 0x0302:
        memset(answer, 0, sizeof(answer));
        answer[0] = (uint16_t)pw, answer[1] = (uint16_t)ph, answer[2] = (uint16_t)PICTURE, answer[3] = (uint16_t)(PICTURE >> 16);
        if (++infos == info_bad) answer[1] = answer[0];
        answers = 20;
        break;
    default:
        VIOLATION("command %04x", c);
    }
}

static void take_data(uint16_t v)
{
    if (loading) {
        load_word(v);
        return;
    }
    if (nargs == 8) {
        VIOLATION("too many arguments");
        return;
    }
    args[nargs++] = v;
    if (cmd == 0x0010 && nargs == 1) {
        if (v == 0x1224) {
            answer[0] = (uint16_t)engines_at_work();
            for (int i = 0; i < 16; ++i) engine[i].left -= engine[i].left > 0;
        } else {
            answer[0] = regs[v & 0x1fff];
        }
        answers = 1;
    } else if (cmd == 0x0011 && nargs == 2) {
        if ((args[0] == 0x113A || args[0] == 0x1250) && engines_at_work()) VIOLATION("register %04x changed under a refresh", args[0]);
        regs[args[0] & 0x1fff] = args[0] == 0x020A ? v & 0x3ff : v; /* the high part of an address of 26 bits */
    } else if (cmd == 0x0021 && nargs == 5) {
        load.big = args[0] >> 8 & 1, load.bpp = args[0] >> 4 & 3, load.turn = args[0] & 3;
        load.x = args[1], load.y = args[2], load.w = args[3], load.h = args[4], load.row = load.word = 0;
        const bool swap = load.turn & 1;
        if (!load.w || !load.h || load.x + load.w > (swap ? ph : pw) || load.y + load.h > (swap ? pw : ph)) VIOLATION("a load of %d,%d %dx%d", load.x, load.y, load.w, load.h);
        if ((regs[0x0208] | (uint32_t)regs[0x020A] << 16) != PICTURE || regs[0x0004] != 1) VIOLATION("a load not set up");
        loading = true;
    } else if (cmd == 0x0037 && nargs == 7) {
        if ((args[5] | (uint32_t)args[6] << 16) != PICTURE) VIOLATION("a refresh from elsewhere");
        show_area(args[0], args[1], args[2], args[3], args[4]);
    }
}

static int  read_hz; /* what a read is not to go faster than, 0 for the clock of the bus */
static int  late_words = 12; /* of a hundred in a long answer */
static long late_seen;
static int  read_words; /* chip select is low, and so many words of a read have gone */

/* a part of a read: two words of nothing, then the answer, HRDY looked at before each of the three, and not at once: it
   falls a moment after what went before. In an answer of many words one may be late, which nothing tells of: it is the one
   before it once more, and those after it are that much later, until the controller has caught up. A register comes in time */
static void read_part(const uint8_t *bytes, uint32_t n, uint8_t *in, bool more)
{
    static int late;
    if (!read_words) late = 0;
    if (paused_us < 5) VIOLATION("word %d of a read at once", read_words);
    for (uint32_t i = 0; i + 1 < n; i += 2, ++read_words) {
        if (!read_words && (bytes[0] << 8 | bytes[1]) != 0x1000) VIOLATION("a read of kind %02x%02x", bytes[0], bytes[1]);
        if (i && read_words < 3) {
            VIOLATION("word %d of a read without a look at HRDY", read_words);
            ++late;
        }
        if (read_words >= 2 && !i && answers > 1 && (!read_hz || read_hz > 1000000)) VIOLATION("a long answer read at %d Hz", read_hz);
        if (read_words > 2 && answers > 1) {
            if (rnd(0, 99) < late_words) ++late, ++late_seen;
            else if (late && rnd(0, 1)) late = 0;
        }
        uint16_t v = 0xA5A5;
        if (read_words > 1) {
            const int at = read_words - 2 > late ? read_words - 2 - late : 0;
            if (read_words - 2 >= answers) VIOLATION("nothing to read");
            v = mute ? 0xffff : at < answers ? answer[at] : 0;
        }
        in[i] = (uint8_t)(v >> 8), in[i + 1] = (uint8_t)v;
    }
    if (!more) {
        if (read_words < 3) VIOLATION("a read of %d words", read_words);
        read_words = 0;
    }
}

/* a transfer, whole: chip select went low before it and high after it; a read may come in parts, chip select low between them */
static void transfer(const uint8_t *bytes, uint32_t n, uint8_t *in, bool more)
{
    ++transfers;
    if ((long)n > longest) longest = (long)n;
    if (low_left || !looked) VIOLATION("a transfer with HRDY low, or not looked at");
    looked = false, low_left = rnd(0, 3) ? 0 : rnd(1, 130);
    if (n < (in ? 2 : 4) || n % 2) VIOLATION("a transfer of %u bytes", (unsigned)n);
    if (in) {
        read_part(bytes, n, in, more);
        paused_us = 0;
        return;
    }
    paused_us = 0;
    if (read_words) VIOLATION("a read not finished");
    const unsigned kind = (unsigned)(bytes[0] << 8 | bytes[1]);
    if (kind == 0x6000) {
        if (n != 4) VIOLATION("a command of %u bytes", (unsigned)n);
        take_command((uint16_t)(bytes[2] << 8 | bytes[3]));
    } else if (kind == 0x0000) {
        if (loading) pixel_bytes += n - 2;
        for (uint32_t i = 2; i + 1 < n; i += 2) take_data((uint16_t)(bytes[i] << 8 | bytes[i + 1]));
    } else {
        VIOLATION("a transfer of kind %04x", kind);
    }
}

/* ---- the bus ---- */

static const uint8_t *queued; /* on its way by DMA: read when it has gone, so a buffer written over shows */
static uint32_t       queued_bytes;

static void queue_out(void)
{
    if (!queued) return;
    const uint8_t *bytes = queued;
    queued               = NULL;
    transfer(bytes, queued_bytes, NULL, false);
}

static void line_sync_write(struct dgx_bus_protocols_t *bus)
{
    (void)bus;
    queue_out();
}

static void line_write_data(struct dgx_bus_protocols_t *bus, const uint8_t *data, uint32_t bits)
{
    CHECK(bits % 8 == 0 && bits / 8 <= bus->buffer_len);
    queue_out();
    transfer(data, bits / 8, NULL, false);
}

static void line_write_data_async(struct dgx_bus_protocols_t *bus, const uint8_t *data, uint32_t bits)
{
    CHECK(bits > 2048); /* the SPI bus may cut a shorter one in pieces */
    CHECK(data >= bus->buffer && data + bits / 8 <= bus->buffer + bus->buffer_len);
    queue_out();
    queued = data, queued_bytes = bits / 8;
}

static bool exchange_fails;

static bool line_exchange(struct dgx_bus_protocols_t *bus, const uint8_t *out, uint8_t *in, uint32_t bits, int most_hz, bool more)
{
    read_hz = most_hz;
    CHECK(bits / 8 <= bus->buffer_len);
    CHECK(in >= out + bits / 8 || out >= in + bits / 8);
    CHECK(((uintptr_t)out | (uintptr_t)in) % 4 == 0);
    queue_out();
    if (exchange_fails) return false;
    transfer(out, bits / 8, in, more);
    return true;
}

static int hrdy_level(int pin)
{
    CHECK(pin == PIN_HRDY);
    if (queued) VIOLATION("HRDY looked at before what was sent is out");
    if (low_left) --low_left;
    looked = !low_left;
    return looked;
}

/* ---- the tests ---- */

static const dgx_it8951_mode_t modes[] = {DGX_IT8951_DU, DGX_IT8951_GC16, DGX_IT8951_GL16, DGX_IT8951_A2, DGX_IT8951_DU4};

static uint8_t gray_of(int mode, int gray)
{
    if (mode == DGX_IT8951_DU || mode == DGX_IT8951_A2) return gray < 8 ? 0 : 15;
    if (mode != DGX_IT8951_DU4) return (uint8_t)gray;
    static const uint8_t four[16] = {0, 0, 0, 5, 5, 5, 5, 5, 10, 10, 10, 10, 10, 15, 15, 15};
    return four[gray];
}

/* what the glass is to show from here on: a rectangle of the screen in a mode */
static void expect(dgx_screen_t *scr, int x, int y, int w, int h, int mode)
{
    for (int sy = y < 0 ? 0 : y; sy < y + h && sy < scr->height; ++sy) {
        for (int sx = x < 0 ? 0 : x; sx < x + w && sx < scr->width; ++sx) {
            const int ax = scr->swap_xy ? sy : sx, ay = scr->swap_xy ? sx : sy;
            const int px = scr->dir_x == DgxScreenRightLeft ? pw - 1 - ax : ax, py = scr->dir_y == DgxScreenBottomTop ? ph - 1 - ay : ay;
            want[py * pw + px] = gray_of(mode, (int)(dgx_get_pixel(scr, sx, sy) >> 4));
        }
    }
}

static int mismatches(void)
{
    int wrong = 0;
    for (int i = 0; i < pw * ph; ++i) {
        if (glass[i] == want[i]) continue;
        if (!wrong++) fprintf(stderr, "first at (%d,%d) on the glass: want %u got %u\n", i % pw, i / pw, want[i], glass[i]);
    }
    return wrong;
}

static dgx_bus_protocols_t *a_bus(uint32_t buffer_len)
{
    static dgx_bus_protocols_t bus;
    free(bus.buffer);
    bus = (dgx_bus_protocols_t){.write_data = line_write_data, .write_data_async = line_write_data_async, .sync_write = line_sync_write, .exchange = line_exchange};
    bus.buffer     = buffer_len ? aligned_alloc(16, (buffer_len + 15u) & ~15u) : NULL;
    bus.buffer_len = buffer_len;
    return &bus;
}

static uint32_t any_gray(void)
{
    return (uint32_t)rnd(0, 15) << 4;
}

static void draw_something(dgx_screen_t *scr)
{
    const int x = rnd(-5, scr->width + 4), y = rnd(-5, scr->height + 4);
    switch (rnd(0, 4)) {
    case 0:
        dgx_fill_rectangle(scr, x, y, rnd(-30, 90), rnd(-20, 60), any_gray());
        break;
    case 1:
        dgx_set_pixel(scr, x, y, any_gray());
        break;
    case 2:
        dgx_draw_line(scr, x, y, rnd(-5, scr->width + 4), rnd(-5, scr->height + 4), any_gray());
        break;
    case 3:
        dgx_font_draw(&(dgx_font_context_t){.scr = scr, .font = &TerminusTTFMedium12, .color = any_gray(), .scale = 1}, x, y, "IT8951");
        break;
    default:
        dgx_fill_circle(scr, x, y, rnd(0, 20), any_gray());
        break;
    }
}

/* every pixel of the picture another gray, the address of it */
static void fill_noise(dgx_screen_t *scr)
{
    for (int y = 0; y < scr->height; ++y)
        for (int x = 0; x < scr->width; ++x) dgx_set_pixel(scr, x, y, any_gray());
}

static void test_panel(int w, int h, uint32_t buffer_len, gpio_num_t rst, int rounds)
{
    power_on(w, h);
    const int     r0  = resets;
    dgx_screen_t *scr = dgx_it8951_init(a_bus(buffer_len), rst, PIN_HRDY);
    CHECK(scr && scr->width == w && scr->height == h && scr->color_bits == 4);
    CHECK(resets == r0 + (rst != GPIO_NUM_NC));
    if (!scr) return;
    CHECK(regs[0x113A] == 0x0010 && !dgx_it8951_busy(scr));

    /* cleared after the power came on: white, and the picture is all to be shown after it */
    dgx_it8951_clear(scr);
    CHECK(last_mode == 0 && dgx_it8951_busy(scr));
    memset(want, 15, sizeof(want));
    CHECK(mismatches() == 0);
    int before = refreshes;
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    CHECK(refreshes == before + 1 && mismatches() == 0); /* a new screen is white */
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    CHECK(refreshes == before + 1); /* nothing drawn, nothing shown */
    CHECK(dgx_screen_rgb(scr, 0xff, 0xff, 0xff) == 0xf0 && dgx_screen_rgb(scr, 0, 0, 0) == 0);

    for (int turn = 0; turn < 8; ++turn) {
        dgx_screen_orientation(scr, turn & 1 ? DgxScreenRightLeft : DgxScreenLeftRight, turn & 2 ? DgxScreenBottomTop : DgxScreenTopBottom, (turn & 4) != 0);
        CHECK(scr->width == (turn & 4 ? ph : pw) && scr->height == (turn & 4 ? pw : ph));
        if (turn == 4) CHECK(dgx_get_pixel(scr, 0, 0) == 0xf0 && dgx_get_pixel(scr, scr->width - 1, scr->height - 1) == 0xf0); /* white again */
        /* the whole picture in every mode, from noise, and how many bytes it took */
        fill_noise(scr);
        for (unsigned m = 0; m < sizeof(modes) / sizeof(modes[0]); ++m) {
            const bool bits = (modes[m] == DGX_IT8951_DU || modes[m] == DGX_IT8951_A2) && pw % 16 == 0 && !(turn & 5);
            const long p0 = pixel_bytes, b0 = bit_refreshes;
            dgx_it8951_refresh_area(scr, 0, 0, scr->width, scr->height, modes[m]);
            expect(scr, 0, 0, scr->width, scr->height, modes[m]);
            const int wrong = mismatches();
            CHECK(wrong == 0);
            if (wrong) fprintf(stderr, "%dx%d turn %d mode %d: %d wrong\n", w, h, turn, modes[m], wrong);
            while (dgx_it8951_busy(scr)) {}
            CHECK(bit_refreshes == b0 + bits);
            CHECK(pixel_bytes - p0 == (bits ? (long)pw / 8 * ph : (long)(scr->width + 3) / 4 * 2 * scr->height));
        }
        for (int round = 0; round < rounds; ++round) {
            const dgx_it8951_mode_t mode = modes[rnd(0, 4)];
            for (int k = rnd(1, 4); k > 0; --k) draw_something(scr);
            if (rnd(0, 9) == 0) dgx_it8951_sleep(scr);
            if (rnd(0, 2)) {
                /* a rectangle; on the panel at multiples of 16 pixels now and then, one of 32 or not */
                int x = rnd(-9, scr->width), y = rnd(-9, scr->height), aw = rnd(-1, scr->width), ah = rnd(-1, scr->height / 2);
                if (rnd(0, 1) && !scr->swap_xy) x = x / 16 * 16, aw = aw / 16 * 16;
                if (rnd(0, 1) && scr->swap_xy) y = y / 16 * 16, ah = ah / 16 * 16;
                dgx_it8951_refresh_area(scr, x, y, aw, ah, mode);
                expect(scr, x, y, aw, ah, mode);
            } else {
                /* all that was drawn: what the glass does not show yet, by the whole screen, is the same */
                dgx_it8951_refresh(scr, mode);
                const it8951_rect_t *left = &((dgx_it8951_t *)scr)->drawn;
                CHECK(it8951_empty(left));
                dgx_it8951_refresh_area(scr, 0, 0, scr->width, scr->height, mode);
                expect(scr, 0, 0, scr->width, scr->height, mode);
            }
            const int wrong = mismatches();
            CHECK(wrong == 0);
            if (wrong) {
                fprintf(stderr, "%dx%d turn %d round %d mode %d\n", w, h, turn, round, mode);
                break;
            }
        }
    }
    dgx_screen_destroy(&scr);
    CHECK(!scr && !engines_at_work()); /* waited for */
    CHECK(violations == 0);
}

/* dgx_it8951_refresh() shows the box of what was drawn, and grays a mode of fewer had rounded come with one of 16 */
static void test_drawn(void)
{
    power_on(960, 540);
    dgx_screen_t *scr = dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, PIN_HRDY);
    CHECK(scr != NULL);
    if (!scr) return;
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    expect(scr, 0, 0, 960, 540, DGX_IT8951_GC16);

    long p0 = pixel_bytes;
    dgx_fill_rectangle(scr, 101, 50, 10, 5, 3 << 4);
    dgx_it8951_refresh(scr, DGX_IT8951_DU);
    CHECK(pixel_bytes - p0 == 6 * 5); /* pixels 100 to 111, at 4 bits */
    expect(scr, 101, 50, 10, 5, DGX_IT8951_DU);
    CHECK(mismatches() == 0 && glass[50 * 960 + 101] == 0);
    int before = refreshes;
    dgx_it8951_refresh(scr, DGX_IT8951_DU);
    CHECK(refreshes == before); /* shown already */
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    CHECK(refreshes == before + 1 && glass[50 * 960 + 101] == 3); /* the gray itself */
    expect(scr, 101, 50, 10, 5, DGX_IT8951_GC16);
    CHECK(mismatches() == 0);
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    CHECK(refreshes == before + 1);

    /* black and white have nothing rounded, at a bit a pixel or at four */
    dgx_fill_rectangle(scr, 64, 64, 128, 40, 0);
    before = refreshes;
    dgx_it8951_refresh(scr, DGX_IT8951_A2);
    dgx_fill_rectangle(scr, 301, 64, 12, 40, 0);
    dgx_it8951_refresh(scr, DGX_IT8951_A2);
    CHECK(refreshes == before + 2);
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    CHECK(refreshes == before + 2);
    /* one gray among them, its left pixel and its right one, in both */
    for (int i = 0; i < 4; ++i) {
        const int x = i & 1 ? 71 : 70, w = i & 2 ? 64 : 61;
        dgx_fill_rectangle(scr, 64, 64, w, 40, 0xf0);
        dgx_set_pixel(scr, x, 70, 9 << 4);
        while (dgx_it8951_busy(scr)) {}
        const long b0 = bit_refreshes;
        dgx_it8951_refresh(scr, DGX_IT8951_DU);
        CHECK(bit_refreshes == b0 + (w == 64) && glass[70 * 960 + x] == 15);
        dgx_it8951_refresh(scr, DGX_IT8951_GL16);
        CHECK(glass[70 * 960 + x] == 9);
    }
    /* and alone in its area: the right pixel of a byte, then the left one */
    for (int x = 401; x >= 400; --x) {
        dgx_set_pixel(scr, x, 90, 3 << 4);
        dgx_it8951_refresh(scr, DGX_IT8951_DU4);
        CHECK(glass[90 * 960 + x] == 5);
        dgx_it8951_refresh(scr, DGX_IT8951_GC16);
        CHECK(glass[90 * 960 + x] == 3);
    }
    expect(scr, 0, 0, 960, 540, DGX_IT8951_GC16);
    CHECK(mismatches() == 0);

    /* a rectangle that leaves out a part of what was drawn: that waits */
    dgx_fill_rectangle(scr, 10, 10, 20, 20, 0);
    dgx_it8951_refresh_area(scr, 10, 10, 10, 20, DGX_IT8951_GC16);
    CHECK(glass[10 * 960 + 25] == 15);
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    CHECK(glass[10 * 960 + 25] == 0);

    /* a batch still open: what is in it goes too */
    dgx_screen_batch_begin(scr);
    dgx_fill_rectangle(scr, 500, 500, 8, 8, 0);
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    CHECK(glass[503 * 960 + 503] == 0);
    dgx_screen_batch_end(scr);

    /* the calls of any screen */
    dgx_fill_rectangle(scr, 700, 100, 30, 30, 6 << 4);
    CHECK(dgx_screen_refresh(scr) == ESP_OK && dgx_screen_busy(scr) && glass[100 * 960 + 700] == 6 && last_mode == 2);

    /* areas apart change at once, sixteen of them, and the next waits; so does one over another */
    while (dgx_it8951_busy(scr)) {}
    most_engines = 0;
    for (int i = 0; i < 20; ++i) {
        for (int k = 0; k < 16; ++k) if (engine[k].left > 0) engine[k].left = 40; /* none ends by itself */
        dgx_it8951_refresh_area(scr, i % 10 * 90 + 1, i / 10 * 200, 50, 50, DGX_IT8951_DU);
    }
    CHECK(most_engines == 16);
    dgx_it8951_refresh_area(scr, 40, 40, 50, 50, DGX_IT8951_DU);

    /* nothing to do, and modes there are not */
    before = refreshes;
    dgx_it8951_refresh_area(scr, 960, 0, 10, 10, DGX_IT8951_DU);
    dgx_it8951_refresh_area(scr, -10, 0, 10, 10, DGX_IT8951_DU);
    dgx_it8951_refresh_area(scr, 0, 0, 0, 10, DGX_IT8951_DU);
    dgx_it8951_refresh_area(scr, 0, 0, 10, 10, (dgx_it8951_mode_t)0);
    dgx_it8951_refresh_area(scr, 0, 0, 10, 10, (dgx_it8951_mode_t)4);
    CHECK(refreshes == before);
    dgx_it8951_refresh_area(scr, 950, 530, INT32_MAX, INT32_MAX, DGX_IT8951_GC16);
    CHECK(refreshes == before + 1);

    /* asleep: not touched but by a refresh, which wakes it once */
    dgx_it8951_sleep(scr);
    CHECK(asleep);
    const long t0 = transfers;
    dgx_it8951_sleep(scr);
    dgx_fill_rectangle(scr, 5, 5, 9, 9, 0);
    CHECK(!dgx_it8951_busy(scr) && transfers == t0);
    const int w0 = wakes;
    dgx_it8951_refresh(scr, DGX_IT8951_DU);
    CHECK(wakes == w0 + 1 && !asleep && glass[9 * 960 + 9] == 0);
    CHECK(longest <= 2000);

    /* the program starts again while a bit a pixel is set and a refresh is under way */
    dgx_it8951_refresh_area(scr, 0, 0, 960, 540, DGX_IT8951_A2);
    CHECK((regs[0x113A] & 4) && engines_at_work());
    dgx_screen_t *again = dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, PIN_HRDY);
    CHECK(again && regs[0x113A] == 0x0010 && !engines_at_work());
    if (again) {
        dgx_it8951_refresh(again, DGX_IT8951_GC16);
        memset(want, 15, sizeof(want));
        CHECK(mismatches() == 0);
        dgx_screen_destroy(&again);
    }
    dgx_screen_destroy(&scr);
    CHECK(violations == 0);
}

static void test_refused(void)
{
    power_on(960, 540);
    CHECK(!dgx_it8951_init(NULL, GPIO_NUM_NC, PIN_HRDY));
    CHECK(!dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, GPIO_NUM_NC));
    dgx_bus_protocols_t *bus = a_bus(4000);
    bus->exchange            = NULL; /* a bus that does not read */
    CHECK(!dgx_it8951_init(bus, GPIO_NUM_NC, PIN_HRDY));
    CHECK(!dgx_it8951_init(a_bus(0), GPIO_NUM_NC, PIN_HRDY));
    CHECK(!dgx_it8951_init(a_bus(900), GPIO_NUM_NC, PIN_HRDY)); /* two rows do not fit */
    mute = true; /* MISO not wired */
    CHECK(!dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, PIN_HRDY));
    mute           = false;
    exchange_fails = true;
    CHECK(!dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, PIN_HRDY));
    exchange_fails = false;
    late_words     = 100; /* no answer is right */
    CHECK(!dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, PIN_HRDY));
    late_words = 12;
    no_memory  = true;
    CHECK(!dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, PIN_HRDY));
    no_memory = false;
    CHECK(violations == 0);
}

/* one answer is never enough, and one that cannot be right is passed over */
static void test_info_twice(void)
{
    static const int asked[] = {2, 3, 3, 2};
    late_words = 0;
    for (int bad = 0; bad < 4; ++bad) {
        power_on(960, 540);
        infos = 0, info_bad = bad;
        dgx_screen_t *scr = dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, PIN_HRDY);
        CHECK(scr && scr->width == 960 && scr->height == 540 && infos == asked[bad]);
        if (scr) dgx_screen_destroy(&scr);
    }
    info_bad = 0, late_words = 12;
}

/* the size and the place of the picture are those of the panel however often words of the answer are late */
static void test_late_words(void)
{
    const long before = late_seen;
    for (int i = 0; i < 3000; ++i) {
        late_words = i % 30;
        power_on(960, 540);
        dgx_screen_t *scr = dgx_it8951_init(a_bus(4000), GPIO_NUM_NC, PIN_HRDY);
        CHECK(scr && scr->width == 960 && scr->height == 540 && ((dgx_it8951_t *)scr)->picture == PICTURE);
        CHECK((regs[0x0208] | (uint32_t)regs[0x020A] << 16) == PICTURE);
        if (scr) dgx_screen_destroy(&scr);
    }
    late_words = 12;
    CHECK(late_seen - before > 10000);
    CHECK(violations == 0);
}

int main(void)
{
    test_info_twice();
    test_late_words();
    test_refused();
    test_drawn();
    test_panel(960, 540, 4000, GPIO_NUM_NC, 10); /* the M5Paper */
    test_panel(800, 120, 4096, PIN_RST, 40);
    /* the sides of larger panels, one at a time */
    test_panel(1872, 96, 4000, PIN_RST, 40);
    test_panel(100, 1404, 4000, PIN_RST, 40);
    test_panel(1200, 65, 4000, PIN_RST, 40);
    test_panel(64, 825, 4000, PIN_RST, 40);
    test_panel(135, 67, 512, PIN_RST, 400); /* neither side a multiple of anything */
    test_panel(144, 64, 400, PIN_RST, 400); /* its width one of 16, not of 32 */
    free(a_bus(0)->buffer);
    CHECK_DONE();
}

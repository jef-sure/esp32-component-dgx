/*
 * it8951.c
 *
 * IT8951, the controller of e-paper panels of 16 grays with memory of its
 * own, a byte a pixel. Over SPI it takes 16-bit words, the high byte first,
 * and has no D/C line: the first word of every transfer tells what the rest
 * is, 6000h a command, 0000h data, 1000h words to be read, a word of
 * nothing before them. It is ready for a transfer while HRDY is high.
 *
 * The driver keeps the picture in a virtual screen of 4 bits a pixel. A
 * refresh packs an area of it, its grays rounded to those of the mode, into
 * the buffer of the bus, half a buffer going out while the other is filled,
 * and has the panel show it. The controller turns the picture while it
 * takes it: a load has one of four turns, and the four mirrored ways of a
 * screen are those with the rows sent from right to left.
 *
 * A large area of black and white goes at a bit a pixel, in half the
 * time. The controller has no such load: the bits go as a picture of 8
 * bits an eighth as wide, and a register has the refresh take every byte
 * for eight pixels. The register holds for the whole panel, so it is
 * changed only while nothing is being refreshed.
 *
 * What of the commands is not in the datasheet, the bit a pixel and the
 * register of the busy engines, is as LovyanGFX and ESPHome have it.
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 */

#include "drivers/it8951.h"

#include <stdlib.h>
#include <string.h>

#include "dgx_arch.h"
#include "dgx_vscreen.h"
#include "esp_log.h"

#include "../dgx_clip_priv.h"
#include "../vscreen/dgx_soft_turn_priv.h"

#define IT8951_COMMAND 0x6000 ///< the first word of a transfer
#define IT8951_DATA    0x0000
#define IT8951_READ    0x1000

#define IT8951_CMD_SYS_RUN      0x0001
#define IT8951_CMD_SLEEP        0x0003
#define IT8951_CMD_REG_READ     0x0010
#define IT8951_CMD_REG_WRITE    0x0011
#define IT8951_CMD_LOAD_AREA    0x0021 ///< the pixels of an area follow: endianness, depth and turn; x, y, width, height
#define IT8951_CMD_LOAD_END     0x0022
#define IT8951_CMD_REFRESH_AREA 0x0037 ///< x, y, width, height, mode, the picture in memory, low word and high
#define IT8951_CMD_DEVICE_INFO  0x0302 ///< 20 words: width, height, the picture in memory, low word and high; names

#define IT8951_REG_I80CPCR 0x0004 ///< 1: pixels packed into words
#define IT8951_REG_LISAR   0x0208 ///< where a load goes, low word; the high one at + 2
#define IT8951_REG_UP1SR2  0x113A ///< bit 2: a refresh takes a bit a pixel
#define IT8951_REG_ENGINES 0x1224 ///< a bit for every engine that is refreshing an area
#define IT8951_REG_BGVR    0x1250 ///< the grays of a bit: of 0 in the high byte, of 1 in the low one

#define IT8951_LOAD_BIG_ENDIAN 0x0100 ///< the first pixel in the high bits of a word
#define IT8951_LOAD_4BPP       0x0020
#define IT8951_LOAD_8BPP       0x0030

#define IT8951_MODE_INIT 0 ///< to white from anything

#define IT8951_FALL_US    10        ///< until HRDY tells of what has just been sent
#define IT8951_INFO_HZ    1000000   ///< what the controller tells of itself comes right at
#define IT8951_INFO_TRIES 50        ///< 7 ms each

#define IT8951_AREAS     16 ///< the engines of the controller: as many areas at once
#define IT8951_BIT_ALIGN 32 ///< an area of a bit a pixel begins and ends at a multiple of it, or ends with the panel

/* a rectangle, right and bottom exclusive; empty when right <= left */
typedef struct {
    int left, top, right, bottom;
} it8951_rect_t;

typedef struct dgx_it8951_t {
    dgx_vscreen_t               base;
    dgx_scr_screen_destroy_func screen_destroy; /* that of the virtual screen */
    dgx_bus_protocols_t        *bus;
    gpio_num_t                  hrdy;
    int                         pw, ph;  /* the panel */
    uint32_t                    picture; /* where it lies in the memory of the controller */
    uint16_t                    up1sr2;  /* the register as the controller has it, bit 2 clear */
    bool                        one_bit; /* bit 2 is set */
    bool                        asleep;
    it8951_rect_t               drawn;   /* of the screen: changed since it was shown */
    it8951_rect_t               rounded; /* of the screen: shown with grays the picture does not have */
    int                         areas;   /* being refreshed, or done and not yet known to be */
    it8951_rect_t               area[IT8951_AREAS]; /* of the panel */
} dgx_it8951_t;

static const char TAG[] = "DGX IT8951";

/* ---- rectangles ---- */

static inline bool it8951_empty(const it8951_rect_t *r)
{
    return r->right <= r->left || r->bottom <= r->top;
}

static void it8951_add(it8951_rect_t *to, const it8951_rect_t *r)
{
    if (it8951_empty(r)) return;
    if (it8951_empty(to)) {
        *to = *r;
        return;
    }
    if (r->left < to->left) to->left = r->left;
    if (r->top < to->top) to->top = r->top;
    if (r->right > to->right) to->right = r->right;
    if (r->bottom > to->bottom) to->bottom = r->bottom;
}

/* a rectangle all of which `by` covers is empty from here on */
static void it8951_cover(it8951_rect_t *r, const it8951_rect_t *by)
{
    if (by->left <= r->left && by->top <= r->top && by->right >= r->right && by->bottom >= r->bottom) *r = (it8951_rect_t){0};
}

static inline bool it8951_overlap(const it8951_rect_t *a, const it8951_rect_t *b)
{
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

/* ---- words ---- */

/* what was sent is out, and the controller ready for the next transfer; an HRDY that stays low is told of every minute or two */
static void it8951_ready(dgx_it8951_t *scr)
{
    scr->bus->sync_write(scr->bus);
    /* mostly it is ready at once or within some microseconds, and after a few commands within some milliseconds */
    for (int i = 0; i < 100; ++i) {
        if (dgx_gpio_get_level(scr->hrdy)) return;
        dgx_delay_us(1);
    }
    for (uint32_t polls = 1; !dgx_gpio_get_level(scr->hrdy); ++polls) {
        dgx_delay(polls < 100u ? 1 : 10);
        if (polls % 6100u == 0) ESP_LOGE(TAG, "HRDY (GPIO %d) has been low for %u min at least: is the panel powered?", (int)scr->hrdy, (unsigned)(polls / 6100u));
    }
}

static void it8951_word(dgx_it8951_t *scr, uint16_t kind, uint16_t word)
{
    const uint8_t bytes[4] = {(uint8_t)(kind >> 8), (uint8_t)kind, (uint8_t)(word >> 8), (uint8_t)word};
    it8951_ready(scr);
    scr->bus->write_data(scr->bus, bytes, 32);
}

/* a command and its arguments, every word a transfer of its own: HRDY is looked at before each */
static void it8951_command(dgx_it8951_t *scr, uint16_t cmd, const uint16_t *args, int count)
{
    it8951_word(scr, IT8951_COMMAND, cmd);
    for (int i = 0; i < count; ++i) it8951_word(scr, IT8951_DATA, args[i]);
}

/*
 * The words the command before has the controller send, at the clock given or
 * that of the bus, 0. HRDY is looked at before the word of nothing and before
 * the answer, and not at once after what went before, the command as well: it
 * takes a moment to fall.
 */
static bool it8951_read(dgx_it8951_t *scr, uint16_t *words, int count, int hz)
{
    uint8_t *out = scr->bus->buffer, *in = out + 64; /* on a word of memory, for DMA */
    memset(out, 0, 64);
    out[0] = IT8951_READ >> 8;
    scr->bus->sync_write(scr->bus);
    /* what comes back with the first word of the transfer and with the next, a word of nothing, is no part of the answer */
    for (int part = 0; part < 3; ++part) {
        dgx_delay_us(IT8951_FALL_US);
        it8951_ready(scr);
        if (!scr->bus->exchange(scr->bus, out, in, part < 2 ? 16u : (uint32_t)count * 16u, hz, part < 2)) return false;
        out[0] = 0;
    }
    for (int i = 0; i < count; ++i) words[i] = (uint16_t)(in[2 * i] << 8 | in[2 * i + 1]);
    return true;
}

static void it8951_reg_write(dgx_it8951_t *scr, uint16_t reg, uint16_t value)
{
    it8951_command(scr, IT8951_CMD_REG_WRITE, (const uint16_t[]){reg, value}, 2);
}

static uint16_t it8951_reg_read(dgx_it8951_t *scr, uint16_t reg)
{
    uint16_t value = 0xffff;
    it8951_command(scr, IT8951_CMD_REG_READ, &reg, 1);
    return it8951_read(scr, &value, 1, 0) ? value : 0xffff;
}

/*
 * What the controller tells of itself: 20 words, the first four the size of
 * the panel and the place of the picture. The controller has every word
 * ready in its own time, and one read before that is the word before it once
 * more, or a mixture of both. An M5Paper answered wrong in half of the reads
 * or more at 20 MHz, HRDY looked at before every word, in 6 of 100 at 2 MHz
 * and in none of 300 at 1. The programming guide of ITE (v2.7, 3.5) has a
 * slower clock here as well. To be safe an answer with two neighbours alike
 * among the four is passed over, and one is taken when it is the same as the
 * last that was not. The panels are not square, and none has the picture where
 * its neighbours would be alike.
 */
static bool it8951_device_info(dgx_it8951_t *scr, uint16_t about[4])
{
    uint16_t info[20], last[4] = {0};
    for (int i = 0; i < IT8951_INFO_TRIES; ++i) {
        it8951_command(scr, IT8951_CMD_DEVICE_INFO, NULL, 0);
        if (!it8951_read(scr, info, 20, IT8951_INFO_HZ)) return false;
        memcpy(about, info, sizeof(last));
        if (info[0] == info[1] || info[1] == info[2] || info[2] == info[3]) continue;
        if (info[0] < 32 || info[1] < 32 || info[0] > 4096 || info[1] > 4096) continue;
        if (memcmp(info, last, sizeof(last)) == 0) return true;
        memcpy(last, info, sizeof(last));
    }
    ESP_LOGE(TAG, "the controller answers with a panel of %ux%u, the picture at %04x%04x: is MISO wired, is the SPI clock no faster than 20 MHz?", about[0], about[1],
             about[3], about[2]);
    return false;
}

/* ---- the panel at work ---- */

static bool it8951_showing(dgx_it8951_t *scr)
{
    if (scr->areas && it8951_reg_read(scr, IT8951_REG_ENGINES) == 0) scr->areas = 0;
    return scr->areas != 0;
}

/* until nothing is being refreshed; an engine that never ends is told of */
static void it8951_finish(dgx_it8951_t *scr)
{
    for (uint32_t polls = 1; it8951_showing(scr); ++polls) {
        dgx_delay(5);
        if (polls % 6000u == 0) ESP_LOGE(TAG, "a refresh has been under way for half a minute at least");
    }
}

static void it8951_wake(dgx_it8951_t *scr)
{
    if (!scr->asleep) return;
    it8951_command(scr, IT8951_CMD_SYS_RUN, NULL, 0);
    scr->asleep = false;
}

/* the area may be loaded and refreshed: nothing in it is changing, and an engine is free for it */
static void it8951_make_way(dgx_it8951_t *scr, const it8951_rect_t *area)
{
    bool wait = scr->areas == IT8951_AREAS;
    for (int i = 0; i < scr->areas && !wait; ++i) wait = it8951_overlap(&scr->area[i], area);
    if (wait) it8951_finish(scr);
}

/* a refresh takes a bit a pixel or not: a register of the whole panel, so not under a refresh */
static void it8951_set_bits(dgx_it8951_t *scr, bool one_bit)
{
    if (scr->one_bit == one_bit) return;
    it8951_finish(scr);
    it8951_reg_write(scr, IT8951_REG_UP1SR2, one_bit ? scr->up1sr2 | 4u : scr->up1sr2);
    if (one_bit) it8951_reg_write(scr, IT8951_REG_BGVR, 0xff00); /* 0 is white, 1 is black */
    scr->one_bit = one_bit;
}

static void it8951_show(dgx_it8951_t *scr, const it8951_rect_t *area, int mode)
{
    const uint16_t args[7] = {(uint16_t)area->left,
                              (uint16_t)area->top,
                              (uint16_t)(area->right - area->left),
                              (uint16_t)(area->bottom - area->top),
                              (uint16_t)mode,
                              (uint16_t)scr->picture,
                              (uint16_t)(scr->picture >> 16)};
    it8951_command(scr, IT8951_CMD_REFRESH_AREA, args, 7);
    scr->bus->sync_write(scr->bus);
    scr->area[scr->areas++] = *area;
}

/* ---- pixels to the controller ---- */

/* the halves of the buffer of the bus, one filled while the other goes; a half begins with the first word of its transfer */
typedef struct {
    uint8_t *half[2];
    size_t   room; /* bytes of pixels a half takes */
    size_t   used;
    int      now;
} it8951_out_t;

static void it8951_load_begin(dgx_it8951_t *scr, it8951_out_t *out, uint16_t how, int x, int y, int w, int h)
{
    const uint16_t args[5] = {how, (uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h};
    it8951_command(scr, IT8951_CMD_LOAD_AREA, args, 5);
    scr->bus->sync_write(scr->bus);
    const size_t half = scr->bus->buffer_len / 2u & ~(size_t)15u;
    out->half[0] = scr->bus->buffer, out->half[1] = scr->bus->buffer + half;
    out->room = half - 2u, out->used = 0, out->now = 0;
}

static void it8951_load_send(dgx_it8951_t *scr, it8951_out_t *out)
{
    if (!out->used) return;
    uint8_t       *half = out->half[out->now];
    const uint32_t bits = (uint32_t)(out->used + 2u) * 8u;
    half[0] = half[1] = 0; /* data */
    it8951_ready(scr);     /* the other half is out */
    /* a short transfer of write_data_async() may go in several, and only the first would begin with the word it needs */
    if (bits <= 2048u) scr->bus->write_data(scr->bus, half, bits);
    else scr->bus->write_data_async(scr->bus, half, bits);
    out->now ^= 1, out->used = 0;
}

/* room for so many bytes of whole rows, which are no more than a half takes */
static uint8_t *it8951_load_room(dgx_it8951_t *scr, it8951_out_t *out, size_t bytes)
{
    if (out->used + bytes > out->room) it8951_load_send(scr, out);
    uint8_t *at = out->half[out->now] + 2 + out->used;
    out->used += bytes;
    return at;
}

static void it8951_load_end(dgx_it8951_t *scr, it8951_out_t *out)
{
    it8951_load_send(scr, out);
    it8951_command(scr, IT8951_CMD_LOAD_END, NULL, 0);
}

/* the gray a mode shows for one of the picture */
static uint8_t it8951_gray(int mode, uint8_t gray)
{
    switch (mode) {
    case DGX_IT8951_DU:
    case DGX_IT8951_A2:
        return gray & 8 ? 15 : 0;
    case DGX_IT8951_DU4:
        return (uint8_t)((gray + 2) / 5 * 5);
    default:
        return gray;
    }
}

/* the turn of a load for the way the screen lies on the panel, and whether its rows go from right to left */
static int it8951_turn(const dgx_screen_t *s, bool *mirror)
{
    const bool rl = s->dir_x == DgxScreenRightLeft, bt = s->dir_y == DgxScreenBottomTop;
    /* load turns: 0 as it is, 1 down the columns from the bottom, 2 by 180 degrees, 3 down the columns from the right */
    *mirror = s->swap_xy ? rl == bt : rl != bt;
    if (s->swap_xy) return rl ? 3 : 1;
    return bt ? 2 : 0;
}

/* the rectangle of the screen at 4 bits a pixel; true when a gray was rounded */
static bool it8951_load_grays(dgx_it8951_t *scr, const it8951_rect_t *r, int mode)
{
    const dgx_screen_t *s = &scr->base.base;
    bool                mirror;
    const int           turn = it8951_turn(s, &mirror);
    const int           w = r->right - r->left, h = r->bottom - r->top;
    const int           x     = mirror ? s->width - r->right : r->left;
    const int           lead  = x & 3; /* a row begins at a multiple of four pixels: those before x are not taken */
    const size_t        bytes = (size_t)(lead + w + 3) / 4u * 2u;
    uint8_t             round[256]; /* two pixels at once */
    for (int i = 0; i < 256; ++i) round[i] = (uint8_t)(it8951_gray(mode, (uint8_t)(i >> 4)) << 4 | it8951_gray(mode, i & 15));
    uint8_t      lost = 0;
    it8951_out_t out;
    it8951_load_begin(scr, &out, (uint16_t)(IT8951_LOAD_BIG_ENDIAN | IT8951_LOAD_4BPP | turn), x, r->top, w, h);
    for (int y = r->top; y < r->bottom; ++y) {
        uint8_t       *to   = it8951_load_room(scr, &out, bytes);
        const uint32_t from = (uint32_t)y * (uint32_t)s->width + (uint32_t)r->left; /* the first pixel in the virtual screen */
        memset(to, 0, bytes);
        if (!mirror && !((from ^ (uint32_t)lead) & 1u)) {
            /* the two pixels of a byte are those of a byte there; a neighbour at either end is not taken */
            const uint8_t *src = scr->base.v_array + from / 2u;
            uint8_t       *at  = to + lead / 2;
            int            n   = ((lead & 1) + w + 1) / 2;
            const uint8_t *last = src + n - 1;
            if (lead & 1) lost |= (uint8_t)((round[*src] ^ *src) & 0x0f), *at++ = round[*src++], --n;
            if (n > 0 && (((lead & 1) + w) & 1)) --n;
            for (; n > 0; --n, ++src) lost |= round[*src] ^ *src, *at++ = round[*src];
            if (src <= last) lost |= (uint8_t)((round[*src] ^ *src) & 0xf0), *at = round[*src];
            continue;
        }
        const int step = mirror ? -1 : 1;
        uint32_t  p    = mirror ? from + (uint32_t)w - 1u : from;
        for (int i = lead; i < lead + w; ++i, p += (uint32_t)step) {
            const uint8_t byte = scr->base.v_array[p / 2u], gray = p & 1u ? byte & 15 : byte >> 4, shown = round[gray] & 15;
            lost |= shown ^ gray;
            to[i >> 1] |= (uint8_t)(i & 1 ? shown : shown << 4);
        }
    }
    it8951_load_end(scr, &out);
    return lost != 0;
}

/*
 * A bit a pixel can be sent: the rows of the panel are those of the screen,
 * from left to right, and the ends are multiples of 32. With the left end at
 * a multiple of 16 alone the memory of the controller is right, but an
 * M5Paper shows the first 16 pixels wrong.
 */
static bool it8951_bits_fit(const dgx_it8951_t *scr, const it8951_rect_t *area)
{
    const dgx_screen_t *s = &scr->base.base;
    if (s->swap_xy || s->dir_x == DgxScreenRightLeft || (s->width & 1)) return false;
    return !(area->left % IT8951_BIT_ALIGN) && (!(area->right % IT8951_BIT_ALIGN) || (area->right == scr->pw && !(scr->pw % 16)));
}

/*
 * The rectangle of the panel at a bit a pixel, where it8951_bits_fit(). In a
 * word the byte of pixels 8 to 15 comes first, and the lowest bit of a byte is
 * its left pixel. The controller would turn whole bytes, so a screen turned any
 * other way goes at four bits a pixel: turning the bits here took longer than
 * sending those, 123 to 174 ms for the panel of an M5Paper in place of 112.
 * True when a gray was rounded.
 */
static bool it8951_load_bits(dgx_it8951_t *scr, const it8951_rect_t *r)
{
    const dgx_screen_t *s     = &scr->base.base;
    const bool          bt    = s->dir_y == DgxScreenBottomTop;
    const int           bytes = (r->right - r->left) / 8;
    uint8_t             lost  = 0;
    it8951_out_t        out;
    it8951_load_begin(scr, &out, IT8951_LOAD_8BPP, r->left / 8, r->top, bytes, r->bottom - r->top);
    for (int row = r->top; row < r->bottom; ++row) {
        uint8_t       *to  = it8951_load_room(scr, &out, (size_t)bytes);
        const int      y   = bt ? scr->ph - 1 - row : row;
        const uint8_t *src = scr->base.v_array + ((size_t)y * (size_t)s->width + (size_t)r->left) / 2u;
        for (int b = 0; b < bytes; ++b, src += 4) {
            uint8_t bits = 0;
            for (int k = 0; k < 4; ++k) {
                const uint8_t two = src[k], ink = (uint8_t)~two;
                bits |= (uint8_t)((ink >> 7 | (ink >> 2 & 2)) << (2 * k));
                lost |= two ^ (uint8_t)((two >> 7) * 0xf0u | (two >> 3 & 1u) * 0x0fu);
            }
            to[b ^ 1] = bits;
        }
    }
    it8951_load_end(scr, &out);
    return lost != 0;
}

/* ---- the calls ---- */

static bool it8951_mode_known(dgx_it8951_mode_t mode)
{
    switch (mode) {
    case DGX_IT8951_DU:
    case DGX_IT8951_GC16:
    case DGX_IT8951_GL16:
    case DGX_IT8951_A2:
    case DGX_IT8951_DU4:
        return true;
    }
    ESP_LOGE(TAG, "no mode %d", (int)mode);
    return false;
}

/* what an open batch has not handed over yet counts as drawn too */
static void it8951_take_drawn(dgx_it8951_t *scr)
{
    int x, y, w, h;
    if (dgx_screen_take_dirty(&scr->base.base, &x, &y, &w, &h)) it8951_add(&scr->drawn, &(it8951_rect_t){x, y, x + w, y + h});
}

/* a rectangle of the screen, inside it and not empty */
static void it8951_refresh_rect(dgx_it8951_t *scr, const it8951_rect_t *r, dgx_it8951_mode_t mode)
{
    int left = r->left, right = r->right - 1, top = r->top, bottom = r->bottom - 1;
    if (!dgx_soft_turn_rect(&scr->base.base, scr->pw, scr->ph, &left, &right, &top, &bottom)) return;
    const it8951_rect_t area = {left, top, right + 1, bottom + 1};
    it8951_wake(scr);
    it8951_make_way(scr, &area);
    /*
     * A bit a pixel where the ends allow it. Not when that would have to wait
     * for grays under way elsewhere: four bits go at once.
     */
    const bool one_bit = (mode == DGX_IT8951_DU || mode == DGX_IT8951_A2) && it8951_bits_fit(scr, &area) && (scr->one_bit || !it8951_showing(scr));
    it8951_set_bits(scr, one_bit);
    const bool lost = one_bit ? it8951_load_bits(scr, &area) : it8951_load_grays(scr, r, mode);
    it8951_show(scr, &area, mode);
    it8951_cover(&scr->drawn, r);
    it8951_cover(&scr->rounded, r);
    if (lost) it8951_add(&scr->rounded, r);
}

void dgx_it8951_refresh(dgx_screen_t *_scr, dgx_it8951_mode_t mode)
{
    dgx_it8951_t *scr = (dgx_it8951_t *)_scr;
    if (!it8951_mode_known(mode)) return;
    it8951_take_drawn(scr);
    it8951_rect_t r = scr->drawn;
    if (mode == DGX_IT8951_GC16 || mode == DGX_IT8951_GL16) it8951_add(&r, &scr->rounded);
    if (!it8951_empty(&r)) it8951_refresh_rect(scr, &r, mode);
}

void dgx_it8951_refresh_area(dgx_screen_t *_scr, int x, int y, int w, int h, dgx_it8951_mode_t mode)
{
    dgx_it8951_t *scr = (dgx_it8951_t *)_scr;
    if (w <= 0 || h <= 0 || !it8951_mode_known(mode)) return;
    it8951_take_drawn(scr);
    /* the far corner in 64 bits, for x + w of a huge w */
    const it8951_rect_t r = {x < 0 ? 0 : x, y < 0 ? 0 : y, (int64_t)x + w > _scr->width ? _scr->width : x + w,
                             (int64_t)y + h > _scr->height ? _scr->height : y + h};
    if (!it8951_empty(&r)) it8951_refresh_rect(scr, &r, mode);
}

bool dgx_it8951_busy(dgx_screen_t *scr)
{
    return it8951_showing((dgx_it8951_t *)scr);
}

void dgx_it8951_clear(dgx_screen_t *_scr)
{
    dgx_it8951_t       *scr   = (dgx_it8951_t *)_scr;
    const it8951_rect_t panel = {0, 0, scr->pw, scr->ph};
    it8951_wake(scr);
    it8951_make_way(scr, &panel);
    it8951_set_bits(scr, false);
    /* the memory white too, so that the controller has there what the panel shows */
    const size_t bytes = (size_t)(scr->pw + 3) / 4u * 2u;
    it8951_out_t out;
    it8951_load_begin(scr, &out, IT8951_LOAD_BIG_ENDIAN | IT8951_LOAD_4BPP, 0, 0, scr->pw, scr->ph);
    for (int y = 0; y < scr->ph; ++y) memset(it8951_load_room(scr, &out, bytes), 0xff, bytes);
    it8951_load_end(scr, &out);
    it8951_show(scr, &panel, IT8951_MODE_INIT);
    scr->rounded = (it8951_rect_t){0};
    scr->drawn   = (it8951_rect_t){0, 0, _scr->width, _scr->height};
}

void dgx_it8951_sleep(dgx_screen_t *_scr)
{
    dgx_it8951_t *scr = (dgx_it8951_t *)_scr;
    if (scr->asleep) return;
    it8951_finish(scr);
    it8951_command(scr, IT8951_CMD_SLEEP, NULL, 0);
    scr->bus->sync_write(scr->bus);
    scr->asleep = true;
}

/* drawing changes the picture in memory only: the panel is changed by a refresh */
static void it8951_update_screen(dgx_screen_t *_scr, int left, int right, int top, int bottom)
{
    it8951_add(&((dgx_it8951_t *)_scr)->drawn, &(it8951_rect_t){left, top, right + 1, bottom + 1});
}

static void it8951_orientation(dgx_screen_t *_scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    dgx_it8951_t *scr   = (dgx_it8951_t *)_scr;
    const int     width = _scr->width;
    dgx_soft_turn_set(_scr, scr->base.v_array, scr->pw, scr->ph, dir_x, dir_y, swap_xy);
    if (_scr->width != width) memset(scr->base.v_array, 0xff, ((size_t)scr->pw * (size_t)scr->ph + 1u) / 2u); /* white */
    scr->rounded = (it8951_rect_t){0};
    scr->drawn   = (it8951_rect_t){0, 0, _scr->width, _scr->height};
}

static esp_err_t it8951_refresh(dgx_screen_t *scr)
{
    dgx_it8951_refresh(scr, DGX_IT8951_GC16);
    return ESP_OK;
}

/* e-paper has no backlight, and its picture stays without power: nothing to turn off */
static const dgx_screen_control_t it8951_control = {
    .orientation = it8951_orientation,
    .refresh     = it8951_refresh,
    .busy        = dgx_it8951_busy,
};

static void it8951_destroy(dgx_screen_t **_pscr)
{
    dgx_it8951_t *scr = (dgx_it8951_t *)*_pscr;
    if (!scr) return;
    it8951_finish(scr); /* a refresh is not cut short: the panel would keep what it had got to */
    scr->screen_destroy(_pscr);
}

/* the size of the panel and the place of the picture, once the controller has started */
static bool it8951_start(dgx_it8951_t *scr, gpio_num_t rst)
{
    if (rst != GPIO_NUM_NC) {
        dgx_gpio_set_direction(rst, GPIO_MODE_OUTPUT);
        dgx_gpio_set_level(rst, 0);
        dgx_delay(100);
        dgx_gpio_set_level(rst, 1);
        dgx_delay(300); /* until HRDY tells of the start, as ESPHome waits */
    }
    it8951_command(scr, IT8951_CMD_SYS_RUN, NULL, 0);
    it8951_reg_write(scr, IT8951_REG_I80CPCR, 1);
    uint16_t info[4];
    if (!it8951_device_info(scr, info)) return false;
    scr->pw = info[0], scr->ph = info[1];
    scr->picture = info[2] | (uint32_t)info[3] << 16;
    it8951_reg_write(scr, IT8951_REG_LISAR + 2, info[3]);
    it8951_reg_write(scr, IT8951_REG_LISAR, info[2]);
    /* a program that has started again finds the controller as it left it */
    const uint16_t up1sr2 = it8951_reg_read(scr, IT8951_REG_UP1SR2);
    scr->up1sr2           = up1sr2 & (uint16_t)~4u;
    scr->areas            = 1; /* perhaps: it has not been asked */
    it8951_finish(scr);
    if (up1sr2 & 4u) it8951_reg_write(scr, IT8951_REG_UP1SR2, scr->up1sr2);
    ESP_LOGI(TAG, "panel %dx%d", scr->pw, scr->ph);
    return true;
}

dgx_screen_t *dgx_it8951_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t hrdy)
{
    if (!bus || !bus->exchange || hrdy == GPIO_NUM_NC) {
        ESP_LOGE(TAG, "no bus of dgx_spi_init(), or no HRDY line");
        return NULL;
    }
    if (!bus->buffer || bus->buffer_len < 128) {
        ESP_LOGE(TAG, "the buffer of the bus is shorter than 128 bytes");
        return NULL;
    }
    dgx_it8951_t *scr = (dgx_it8951_t *)calloc(1, sizeof(dgx_it8951_t));
    if (!scr) {
        ESP_LOGE(TAG, "IT8951 screen structure memory allocation failed");
        return NULL;
    }
    scr->bus  = bus;
    scr->hrdy = hrdy;
    dgx_gpio_set_direction(hrdy, GPIO_MODE_INPUT);
    if (!it8951_start(scr, rst)) {
        free(scr);
        return NULL;
    }
    /* a row with its three pixels of lead, and the first word: the longer side, for a screen across it */
    const int    row  = scr->pw > scr->ph ? scr->pw : scr->ph;
    const size_t need = ((size_t)(row + 6) / 4u * 2u + 2u + 15u) / 16u * 32u;
    if (bus->buffer_len < need) {
        ESP_LOGE(TAG, "the buffer of the bus has %u bytes, a panel of %dx%d takes %u", (unsigned)bus->buffer_len, scr->pw, scr->ph, (unsigned)need);
        free(scr);
        return NULL;
    }
    dgx_vscreen_t *vscreen = (dgx_vscreen_t *)dgx_vscreen_init(scr->pw, scr->ph, 4, DgxScreenRGB);
    if (!vscreen) {
        ESP_LOGE(TAG, "no memory for the picture, %u bytes in one piece: it takes PSRAM", (unsigned)(((size_t)scr->pw * (size_t)scr->ph + 1u) / 2u));
        free(scr);
        return NULL;
    }
    scr->base = *vscreen;
    free(vscreen); /* its pixels now belong to the screen */
    memset(scr->base.v_array, 0xff, ((size_t)scr->pw * (size_t)scr->ph + 1u) / 2u); /* white */
    dgx_screen_t *s   = &scr->base.base;
    s->screen_name    = "IT8951";
    s->screen_subtype = DgxVirtualBackScreen;
    s->update_screen  = it8951_update_screen;
    s->control        = &it8951_control;
    scr->screen_destroy = s->destroy;
    s->destroy          = it8951_destroy;
    dgx_screen_dirty_clear(s);
    scr->drawn = (it8951_rect_t){0, 0, s->width, s->height}; /* the panel shows something else */
    return s;
}

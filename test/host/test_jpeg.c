/*
 * JPEG pictures, src/jpeg/, with TJpgDec as the decoder, built from its
 * source in test/host/tjpgd. What dgx_jpeg_draw() puts is held against the
 * picture as TJpgDec alone gives it whole: on a virtual screen and on a
 * display behind a bus, at any place, under a clip, larger, turned, smaller,
 * in memory and read in short pieces, on screens of every depth. The bus of
 * the display sends a piece only when it has to, as DMA does: a piece written
 * over while it is on its way comes out wrong. Files cut or spoiled anywhere
 * are refused or drawn in part, never read past their end.
 */
#define CONFIG_JD_SZBUF     512
#define CONFIG_JD_FORMAT    0
#define CONFIG_JD_USE_SCALE 1
#define CONFIG_JD_TBLCLIP   1
#ifndef CONFIG_JD_FASTDECODE
#define CONFIG_JD_FASTDECODE 1
#endif
#define DGX_JPEG_TJPGD 1

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"

#include "tjpgd/tjpgd.c"
#undef BYTECLIP

/* the files name their log tag TAG */
#define TAG TAG_JPEG
#include "jpeg/jpeg.c"
#undef TAG
#define TAG TAG_TJPGD
#include "jpeg/jpeg_tjpgd.c"
#undef TAG

#include "dgx_screen_functions.h"
#include "dgx_screen_with_bus.h"
#include "test_jpeg_files.h"

#define W 93
#define H 61

static uint32_t seed = 4711;

static int rnd(int lo, int hi)
{
    /* xorshift: the low bits of a linear generator repeat soon, and some choices would never meet */
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return lo + (int)(seed % (uint32_t)(hi - lo + 1));
}

static const struct {
    const char    *name;
    const uint8_t *data;
    size_t         size;
} files[] = {
    {"420", jpeg_420, sizeof(jpeg_420)},       {"422", jpeg_422, sizeof(jpeg_422)},                {"444", jpeg_444, sizeof(jpeg_444)},
    {"gray", jpeg_gray, sizeof(jpeg_gray)},    {"restarts", jpeg_restarts, sizeof(jpeg_restarts)},
};
#define FILES (int)(sizeof(files) / sizeof(files[0]))

/* ---- the picture as TJpgDec gives it ---- */

static uint8_t whole[W * H * 3];
static int     whole_w, whole_h, whole_shift;

typedef struct {
    const uint8_t *data;
    size_t         size, at;
} ref_t;

static size_t ref_in(JDEC *d, uint8_t *to, size_t len)
{
    ref_t       *r = d->device;
    const size_t n = len < r->size - r->at ? len : r->size - r->at;
    if (to) memcpy(to, r->data + r->at, n);
    r->at += n;
    return n;
}

static int ref_out(JDEC *d, void *bitmap, JRECT *r)
{
    const uint8_t *from = bitmap;
    for (int y = r->top; y <= r->bottom; ++y)
        for (int x = r->left; x <= r->right; ++x, from += 3)
            if (x < whole_w && y < whole_h) memcpy(whole + (y * whole_w + x) * 3, from, 3);
    return 1;
}

static void reference(const uint8_t *data, size_t size, int shift)
{
    static uint32_t work[2048];
    ref_t           r = {data, size, 0};
    JDEC            d;
    CHECK(jd_prepare(&d, ref_in, work, sizeof(work), &r) == JDR_OK);
    whole_shift = shift, whole_w = d.width >> shift, whole_h = d.height >> shift;
    CHECK(jd_decomp(&d, ref_out, (uint8_t)shift) == JDR_OK);
}

static uint32_t ref_color(dgx_screen_t *scr, int x, int y)
{
    const uint8_t *p = whole + (y * whole_w + x) * 3;
    return scr->color_bits == 16 ? (uint32_t)((p[0] & 0xF8) << 8 | (p[1] & 0xFC) << 3 | p[2] >> 3) : dgx_screen_rgb(scr, p[0], p[1], p[2]);
}

/* the pixel of the larger, turned picture at (u, v) */
static uint32_t ref_turned(dgx_screen_t *scr, int u, int v, int n, int turn)
{
    int c = turn & 4 ? v : u, r = turn & 4 ? u : v;
    if (turn & 1) c = whole_w * n - 1 - c;
    if (turn & 2) r = whole_h * n - 1 - r;
    return ref_color(scr, c / n, r / n);
}

/* ---- a display behind a bus that sends a piece when it has to ---- */

#define PW 120
#define PH 90
static uint16_t       panel[PW * PH];
static int            win_l, win_r, win_t, win_b, at_x, at_y;
static const uint8_t *on_its_way;
static uint32_t       on_its_way_len;
static int            command, params_n;
static uint8_t        params[4];
static long           pieces, longest;

static void bus_goes(void)
{
    for (uint32_t i = 0; i + 1 < on_its_way_len; i += 2) {
        panel[at_x + at_y * PW] = (uint16_t)(on_its_way[i] << 8 | on_its_way[i + 1]);
        if (++at_x > win_r) at_x = win_l, ++at_y;
    }
    on_its_way_len = 0;
}

static void bus_command(dgx_bus_protocols_t *b, uint8_t c)
{
    (void)b;
    bus_goes();
    command = c, params_n = 0;
    if (c == 0x2C) at_x = win_l, at_y = win_t;
}

static void bus_data(dgx_bus_protocols_t *b, const uint8_t *data, uint32_t len)
{
    (void)b;
    bus_goes();
    for (uint32_t i = 0; i < len / 8u; ++i) {
        if (params_n < 4) params[params_n++] = data[i];
        if (params_n == 4) {
            const int from = params[0] << 8 | params[1], to = params[2] << 8 | params[3];
            CHECK(from <= to && to < (command == 0x2A ? PW : PH));
            if (command == 0x2A) win_l = from, win_r = to;
            else win_t = from, win_b = to;
        }
    }
}

static void bus_async(dgx_bus_protocols_t *b, const uint8_t *data, uint32_t len)
{
    (void)b;
    bus_goes();
    on_its_way = data, on_its_way_len = len / 8u;
    ++pieces;
    if ((long)on_its_way_len > longest) longest = on_its_way_len;
}

static void bus_sync(dgx_bus_protocols_t *b)
{
    (void)b;
    bus_goes();
}

static dgx_screen_with_bus_t panel_screen;
static dgx_screen_t         *panel_of(dgx_bus_protocols_t *bus)
{
    memset(&panel_screen, 0, sizeof(panel_screen));
    panel_screen.bus       = bus;
    panel_screen.scr.width = PW, panel_screen.scr.height = PH, panel_screen.scr.color_bits = 16;
    panel_screen.scr.screen_subtype = DgxPhysicalScreenWithBus;
    dgx_screen_with_bus_init_area(&panel_screen, 0x2A, 0x2B, 0x2C, DGX_SCREEN_AREA_PROTO_STD16);
    dgx_scr_init_slow_bus_optimized_funcs(&panel_screen.scr);
    return &panel_screen.scr;
}

/* ---- the tests ---- */

typedef struct {
    const uint8_t *p;
    size_t         left;
} stream_t;

/* as many bytes as it likes, as a card or a connection gives them */
static size_t stream_read(void *arg, void *to, size_t len)
{
    stream_t *s = arg;
    size_t    n = len < s->left ? len : s->left;
    if (n > 1 && rnd(0, 1)) n = (size_t)rnd(1, (int)n);
    if (to) memcpy(to, s->p, n);
    s->p += n, s->left -= n;
    return n;
}

static void test_draw(void)
{
    static uint8_t      buffer[512] __attribute__((aligned(4)));
    dgx_bus_protocols_t bus = {.bus_type = DGX_BUS_SPI, .write_command = bus_command, .write_data = bus_data, .write_data_async = bus_async, .sync_write = bus_sync, .buffer = buffer, .buffer_len = sizeof(buffer)};
    long direct = 0;
    for (int round = 0; round < 1200; ++round) {
        const int f = rnd(0, FILES - 1), shift = rnd(0, 3) ? 0 : rnd(1, 3), n = rnd(0, 2) ? 1 : rnd(2, 3), turn = rnd(0, 1) ? 0 : rnd(0, 7);
        const bool on_panel = rnd(0, 1);
        dgx_screen_t *scr   = on_panel ? panel_of(&bus) : dgx_vscreen_init(PW, PH, 16, DgxScreenRGB);
        reference(files[f].data, files[f].size, shift);
        const uint16_t mark = 0x1234;
        dgx_fill_rectangle(scr, 0, 0, PW, PH, mark);
        dgx_screen_wait(scr);
        const bool near = rnd(0, 1);
        const int  x = near ? rnd(0, PW - W) : rnd(-100, PW + 10), y = near ? rnd(0, PH - H) : rnd(-100, PH + 10);
        int        cx = 0, cy = 0, cw = PW, ch = PH;
        if (rnd(0, 3) == 0) {
            cx = rnd(0, 60), cy = rnd(0, 40), cw = rnd(1, PW - cx), ch = rnd(1, PH - cy);
            dgx_screen_clip(scr, cx, cy, cw, ch);
        }
        stream_t   st = {files[f].data, files[f].size};
        dgx_jpeg_t j  = {.data = files[f].data, .size = files[f].size, .reduce = (uint8_t)(rnd(0, 1) && !shift ? 0 : 1 << shift)};
        if (rnd(0, 2) == 0) j = (dgx_jpeg_t){.read = stream_read, .arg = &st, .reduce = (uint8_t)(1 << shift)};
        pieces = 0, longest = 0;
        CHECK(dgx_jpeg_draw(scr, x, y, &j, DGX_VSCREEN_SCALE(n) | DGX_VSCREEN_ORIENTED(turn)) == ESP_OK);
        if (on_panel) {
            CHECK(on_its_way_len == 0); /* all of it has gone when the call returns: the pieces are no more */
            if (n == 1 && !turn && x >= cx && y >= cy && x + whole_w <= cx + cw && y + whole_h <= cy + ch && whole_w) {
                ++direct;
                if (!shift) CHECK(longest > 400 && longest <= 1024); /* gathered */
            }
        }
        const int tw = (turn & 4 ? whole_h : whole_w) * n, th = (turn & 4 ? whole_w : whole_h) * n;
        int       wrong = 0;
        for (int py = 0; py < PH; ++py)
            for (int px = 0; px < PW; ++px) {
                const bool     in  = px >= x && px < x + tw && py >= y && py < y + th && px >= cx && px < cx + cw && py >= cy && py < cy + ch;
                const uint32_t has = on_panel ? panel[px + py * PW] : dgx_get_pixel(scr, px, py);
                wrong += has != (in ? ref_turned(scr, px - x, py - y, n, turn) : mark);
            }
        CHECK(wrong == 0);
        if (wrong) {
            fprintf(stderr, "%s at %d,%d 1/%d x%d turn %d, %s: %d wrong\n", files[f].name, x, y, 1 << shift, n, turn, on_panel ? "panel" : "memory", wrong);
            break;
        }
        if (!on_panel) dgx_screen_destroy(&scr);
    }
    CHECK(direct > 50);
}

/* screens of every depth get the color dgx_screen_rgb() makes of the pixel */
static void test_depths(void)
{
    static const uint8_t bits[] = {1, 4, 8, 12, 18, 24, 32};
    for (unsigned b = 0; b < sizeof(bits); ++b)
        for (int f = 0; f < FILES; ++f)
            for (int turn = 0; turn < 8; turn += 3) {
                dgx_screen_t *scr = dgx_vscreen_init(PW, PH, bits[b], DgxScreenRGB);
                reference(files[f].data, files[f].size, 0);
                CHECK(dgx_jpeg_draw(scr, 3, 5, &(dgx_jpeg_t){.data = files[f].data, .size = files[f].size}, DGX_VSCREEN_ORIENTED(turn)) == ESP_OK);
                int wrong = 0;
                for (int v = 0; v < (turn & 4 ? W : H); ++v)
                    for (int u = 0; u < (turn & 4 ? H : W); ++u)
                        if (5 + v < PH) wrong += dgx_get_pixel(scr, 3 + u, 5 + v) != ref_turned(scr, u, v, 1, turn);
                CHECK(wrong == 0);
                dgx_screen_destroy(&scr);
            }
}

static void test_refused(void)
{
    dgx_screen_t *scr = dgx_vscreen_init(PW, PH, 16, DgxScreenRGB);
    int           w = 0, h = 0;
    CHECK(dgx_jpeg_size(&(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, &w, &h) == ESP_OK && w == W && h == H);
    CHECK(dgx_jpeg_size(&(dgx_jpeg_t){.data = jpeg_gray, .size = sizeof(jpeg_gray), .reduce = 4}, &w, &h) == ESP_OK && w == W / 4 && h == H / 4);
    stream_t st = {jpeg_444, sizeof(jpeg_444)};
    CHECK(dgx_jpeg_size(&(dgx_jpeg_t){.read = stream_read, .arg = &st}, &w, &h) == ESP_OK && w == W && h == H);
    CHECK(dgx_jpeg_size(&(dgx_jpeg_t){.data = jpeg_progressive, .size = sizeof(jpeg_progressive)}, &w, &h) == ESP_ERR_NOT_SUPPORTED && w == W);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_progressive, .size = sizeof(jpeg_progressive)}, 0) == ESP_ERR_NOT_SUPPORTED);
    st = (stream_t){jpeg_progressive, sizeof(jpeg_progressive)};
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.read = stream_read, .arg = &st}, 0) == ESP_ERR_NOT_SUPPORTED);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420), .reduce = 3}, 0) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){0}, 0) == ESP_ERR_INVALID_ARG && dgx_jpeg_draw(scr, 0, 0, NULL, 0) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(NULL, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, 0) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, DGX_VSCREEN_SMOOTH) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, DGX_VSCREEN_TRANSPARENT) == ESP_ERR_INVALID_ARG);
    static const uint8_t png[] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = png, .size = sizeof(png)}, 0) == ESP_ERR_INVALID_ARG);
    CHECK(scr->in_progress == 0); /* no batch is left open */
    /* cut at every length: the bytes end where the memory of the test does, which the sanitizer watches */
    for (size_t len = 0; len < sizeof(jpeg_420); len += 1 + len / 64) {
        uint8_t *cut = malloc(len ? len : 1);
        memcpy(cut, jpeg_420, len);
        CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = cut, .size = len}, 0) != ESP_OK || len > sizeof(jpeg_420) - 600);
        CHECK(scr->in_progress == 0);
        free(cut);
    }
    /* and spoiled: whatever comes of it, nothing is read or written outside */
    for (int round = 0; round < 3000; ++round) {
        const int f   = rnd(0, FILES - 1);
        uint8_t  *bad = malloc(files[f].size);
        memcpy(bad, files[f].data, files[f].size);
        for (int k = rnd(1, 4); k; --k) bad[rnd(0, (int)files[f].size - 1)] = (uint8_t)rnd(0, 255);
        dgx_jpeg_head_t head;
        const dgx_jpeg_t j = {.data = bad, .size = files[f].size};
        /* only the header of DGX's own is spoiled here: TJpgDec is not what is tested */
        dgx_jpeg_head(&j, &head);
        free(bad);
    }
    dgx_screen_destroy(&scr);
}

int main(void)
{
    test_draw();
    test_depths();
    test_refused();
    CHECK_DONE();
}

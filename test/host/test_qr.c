#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_draw.h"
#include "dgx_qr.h"
#include "dgx_screen_functions.h"
#include "dgx_vscreen.h"
/* the encoder as its author published it: the modules of DGX's codes are held against its own. Its functions share the
 * program with DGX, as espressif/qrcode does in a firmware: DGX adds no name of them. */
#include "qrcodegen/qrcodegen.h"

/*
 * QR codes: the modules of every version and level against the encoder of
 * Project Nayuki, what is painted against a picture made of those modules one
 * by one, and what is refused, the memory included, which the linker sends
 * through __wrap_malloc().
 */

#define W     220
#define H     200
#define PAPER 0x1234u

static int    malloc_left = -1; /* how many more calls get memory; -1 for all */
static size_t malloc_most;      /* the largest block asked for */

void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size);
void *__wrap_malloc(size_t size)
{
    if (size > malloc_most) malloc_most = size;
    if (malloc_left == 0) return NULL;
    if (malloc_left > 0) --malloc_left;
    return __real_malloc(size);
}

static const enum qrcodegen_Ecc levels[] = {qrcodegen_Ecc_LOW, qrcodegen_Ecc_MEDIUM, qrcodegen_Ecc_QUARTILE, qrcodegen_Ecc_HIGH};

/* the code of DGX against that of the author's encoder; both may refuse the text */
static int same_code(const char *text, dgx_qr_ecc_t ecc)
{
    static uint8_t want[qrcodegen_BUFFER_LEN_MAX], work[qrcodegen_BUFFER_LEN_MAX];
    const bool fits = qrcodegen_encodeText(text, work, want, levels[ecc], qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true);
    dgx_qr_t  *qr   = dgx_qr_create(text, ecc);
    CHECK(fits == (qr != NULL));
    if (!qr) return 0;
    const int size = dgx_qr_size(qr);
    CHECK(size == qrcodegen_getSize(want));
    int wrong = 0;
    for (int y = -2; y < size + 2; ++y) {
        for (int x = -2; x < size + 2; ++x)
            wrong += dgx_qr_module(qr, x, y) != qrcodegen_getModule(want, x, y);
    }
    CHECK(wrong == 0);
    dgx_qr_destroy(&qr);
    CHECK(qr == NULL);
    return size;
}

static void test_codes(void)
{
    static const char *const texts[] = {"",
                                        "0",
                                        "31415926535",
                                        "HTTP://EXAMPLE.COM/A-1",
                                        "http://192.168.4.1/",
                                        "WIFI:S:My network;T:WPA;P:secret pass;;",
                                        "{\"ver\":\"v1\",\"name\":\"PROV_1234\",\"pop\":\"abcd1234\",\"transport\":\"ble\"}",
                                        "Привет, 世界"};
    for (size_t i = 0; i < sizeof texts / sizeof *texts; ++i) {
        for (int ecc = DGX_QR_ECC_LOW; ecc <= DGX_QR_ECC_HIGH; ++ecc)
            same_code(texts[i], (dgx_qr_ecc_t)ecc);
    }
    /* longer and longer, in digits, in capitals and in bytes, up to what no code holds */
    static char text[7200];
    static const struct
    {
        char fill;
        int  most[4]; /* the longest text at each level */
    } kinds[] = {
        {'7', {7089, 5596, 3993, 3057}},
        {'A', {4296, 3391, 2420, 1852}},
        {'a', {2953, 2331, 1663, 1273}}
    };
    for (size_t k = 0; k < sizeof kinds / sizeof *kinds; ++k) {
        for (int ecc = 0; ecc < 4; ++ecc) {
            const int most = kinds[k].most[ecc];
            memset(text, kinds[k].fill, sizeof text);
            text[most] = 0;
            CHECK(same_code(text, (dgx_qr_ecc_t)ecc) == 177);
            text[most]     = kinds[k].fill;
            text[most + 1] = 0;
            CHECK(same_code(text, (dgx_qr_ecc_t)ecc) == 0);
        }
        for (int len = 1; len < kinds[k].most[0]; len += 1 + len / 6) {
            memset(text, kinds[k].fill, sizeof text);
            text[len] = 0;
            same_code(text, DGX_QR_ECC_LOW);
        }
    }
}

/* where the light square of a code of size modules stands in a rectangle, and the side of a module; 0 when it does not fit */
static int place(int size, int x, int y, int w, int h, int *left, int *top)
{
    const int side = (w < h ? w : h) / (size + 8);
    *left          = x + (w - side * (size + 8)) / 2;
    *top           = y + (h - side * (size + 8)) / 2;
    return side;
}

static void check_drawn(int bits, const dgx_qr_t *qr, int x, int y, int w, int h)
{
    dgx_screen_t *scr = dgx_vscreen_init(W, H, bits, DgxScreenRGB);
    dgx_fill_rectangle(scr, 0, 0, W, H, PAPER & ((1u << bits) - 1u));
    CHECK(dgx_qr_draw(scr, x, y, w, h, qr) == ESP_OK);
    CHECK(scr->in_progress == 0);
    const uint32_t light = dgx_screen_rgb(scr, 255, 255, 255), dark = dgx_screen_rgb(scr, 0, 0, 0);
    const int      size = dgx_qr_size(qr);
    int            left, top, wrong = 0;
    const int      side = place(size, x, y, w, h, &left, &top);
    CHECK(side > 0);
    for (int py = 0; py < H; ++py) {
        for (int px = 0; px < W; ++px) {
            const bool     in   = px >= left && py >= top && px < left + side * (size + 8) && py < top + side * (size + 8);
            const uint32_t want = !in ? PAPER & ((1u << bits) - 1u) : dgx_qr_module(qr, (px - left) / side - 4, (py - top) / side - 4) ? dark : light;
            wrong += dgx_get_pixel(scr, px, py) != want;
        }
    }
    CHECK(wrong == 0);
    dgx_screen_destroy(&scr);
}

/* a display that counts how often each pixel is written */
static uint8_t hits[H][W];

static void put_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, uint32_t color)
{
    (void)scr, (void)color;
    CHECK(w > 0 && h > 0 && x >= 0 && y >= 0 && x + w <= W && y + h <= H);
    for (int j = y; j < y + h; ++j) {
        for (int i = x; i < x + w; ++i)
            ++hits[j][i];
    }
}

static void test_drawing(void)
{
    dgx_qr_t *qr = dgx_qr_create("http://192.168.4.1/", DGX_QR_ECC_LOW);
    CHECK(qr != NULL);
    if (!qr) return;
    const int size = dgx_qr_size(qr), all = size + 8;
    for (int bits = 8; bits <= 16; bits += 8) {
        check_drawn(bits, qr, 0, 0, W, H);
        check_drawn(bits, qr, 10, 20, 150, 101);
        check_drawn(bits, qr, 3, 5, all, all);         /* a pixel a module */
        check_drawn(bits, qr, 0, 7, 2 * all - 1, 150); /* a pixel short of two */
        check_drawn(bits, qr, -30, -20, W, H);         /* past the edges of the screen */
    }
    dgx_screen_t scr = {.width = W, .height = H, .color_bits = 16, .fill_rectangle = put_rectangle};
    CHECK(dgx_qr_draw(&scr, 5, 0, W - 5, H, qr) == ESP_OK);
    int       left, top, wrong = 0;
    const int side = place(size, 5, 0, W - 5, H, &left, &top);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x)
            wrong += hits[y][x] != (x >= left && x < left + side * all && y >= top && y < top + side * all);
    }
    CHECK(wrong == 0); /* each pixel of the square once, and none around it */

    /* refused, with nothing painted */
    memset(hits, 0, sizeof hits);
    CHECK(dgx_qr_draw(&scr, 0, 0, all - 1, H, qr) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_qr_draw(&scr, 0, 0, W, all - 1, qr) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_qr_draw(&scr, 0, 0, -5, -5, qr) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_qr_draw(&scr, 0, 0, W, H, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_qr_draw(NULL, 0, 0, W, H, qr) == ESP_ERR_INVALID_ARG);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x)
            wrong += hits[y][x];
    }
    CHECK(wrong == 0);
    dgx_qr_destroy(&qr);
}

static void test_text(void)
{
    /* drawn from a text as the code of the lowest level is */
    static const char text[] = "WIFI:S:My network;T:WPA;P:secret pass;;";
    dgx_screen_t     *a = dgx_vscreen_init(W, H, 16, DgxScreenRGB), *b = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
    dgx_fill_rectangle(a, 0, 0, W, H, PAPER);
    dgx_fill_rectangle(b, 0, 0, W, H, PAPER);
    dgx_qr_t *qr = dgx_qr_create(text, DGX_QR_ECC_LOW);
    CHECK(dgx_qr_draw(a, 1, 2, 130, 140, qr) == ESP_OK);
    CHECK(dgx_qr_draw_text(b, 1, 2, 130, 140, text) == ESP_OK);
    int wrong = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x)
            wrong += dgx_get_pixel(a, x, y) != dgx_get_pixel(b, x, y);
    }
    CHECK(wrong == 0);
    dgx_qr_destroy(&qr);

    static char longest[2955];
    memset(longest, 'a', sizeof longest - 1);
    CHECK(dgx_qr_draw_text(b, 0, 0, W, H, longest) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_qr_draw_text(b, 0, 0, W, H, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_qr_draw_text(b, 0, 0, 28, 28, text) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_qr_create(NULL, DGX_QR_ECC_LOW) == NULL);
    CHECK(dgx_qr_create(text, (dgx_qr_ecc_t)4) == NULL);
    dgx_qr_destroy(&qr);
    dgx_qr_destroy(NULL);
    CHECK(dgx_qr_size(NULL) == 0);
    CHECK(!dgx_qr_module(NULL, 0, 0));

    /* no memory, at each of the two blocks; what was got is given back, as the sanitizer sees */
    for (int left = 0; left < 2; ++left) {
        malloc_left = left;
        CHECK(dgx_qr_draw_text(b, 0, 0, W, H, text) == ESP_ERR_NO_MEM);
        malloc_left = left;
        CHECK(dgx_qr_create(text, DGX_QR_ECC_LOW) == NULL);
    }
    /* a short text takes little */
    malloc_left = -1, malloc_most = 0;
    CHECK(dgx_qr_draw_text(b, 0, 0, W, H, "http://192.168.4.1/") == ESP_OK);
    CHECK(malloc_most <= 100);
    dgx_screen_destroy(&a);
    dgx_screen_destroy(&b);
}

int main(void)
{
    test_codes();
    test_drawing();
    test_text();
    CHECK_DONE();
}

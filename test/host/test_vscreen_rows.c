/*
 * The width dgx_vscreen_width_for_cache() names for a screen whose column a
 * cache does not hold, against a cache counted here set by set; and the
 * screen made that wide, clipped to the picture and sent as a region, which
 * shows what a screen as wide as the picture shows.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_draw.h"
#include "dgx_screen.h"
#include "dgx_vscreen.h"
#include "vscreen/dgx_vscreen_priv.h"

#define CACHE 0x20000u /* the second-level cache of an ESP32-P4 as ESP-IDF sets it: 128 KB in lines of 64 bytes */
#define LINE  64u
#define WAYS  8u

/*
 * Whether a cache of `cache` bytes in lines of `line`, WAYS of them in a
 * set, holds the lines of one column of a picture: no set gets more lines
 * than it has places. A pixel of the column at byte `x` of every row, the
 * rows `pitch` bytes apart.
 */
static bool column_held(uint32_t pitch, uint32_t rows, uint32_t x, uint32_t cache, uint32_t line)
{
    const uint32_t sets = cache / line / WAYS;
    uint16_t      *in   = calloc(sets, sizeof(*in));
    uint32_t       last = UINT32_MAX;
    bool           held = true;
    for (uint32_t y = 0; y < rows && held; ++y) {
        const uint32_t at = (x + y * pitch) / line; /* the line of the cache, counted from the start of the picture */
        if (at == last) continue;                   /* rows shorter than a line share it */
        last = at;
        held = ++in[at % sets] <= WAYS;
    }
    free(in);
    return held;
}

static uint32_t advice(int width, int height, uint8_t bits, uint32_t *rows)
{
    return dgx_vscreen_width_for_cache(width, height, bits, CACHE, LINE, rows);
}

/* the sizes that were timed on the chip, docs/benchmarks-en.md: a column is slow from the first row the cache does not hold */
static void test_measured(void)
{
    uint32_t rows = 0;
    CHECK(advice(1280, 800, 8, &rows) == 1288 && rows == 512);
    CHECK(advice(1280, 512, 8, NULL) == 0);
    CHECK(advice(1280, 513, 8, NULL) == 1288);
    CHECK(advice(1024, 600, 8, &rows) == 1040 && rows == 128);
    CHECK(advice(1024, 128, 8, NULL) == 0);
    CHECK(advice(1024, 256, 8, NULL) == 1040);
    CHECK(advice(1024, 600, 16, &rows) == 1056 && rows == 64);
    CHECK(advice(1024, 64, 16, NULL) == 0);
    CHECK(advice(1024, 128, 16, NULL) == 1056);
    CHECK(advice(640, 800, 16, &rows) == 648 && rows == 512);
    CHECK(advice(1536, 800, 8, &rows) != 0 && rows == 256);
    /* the fast ones */
    static const int fast[] = {800, 1152, 1216, 1264, 1272, 1276, 1284, 1288, 1296, 1344, 1408, 1600, 1040};
    for (size_t i = 0; i < sizeof(fast) / sizeof(fast[0]); ++i) CHECK(advice(fast[i], 800, 8, NULL) == 0);
    CHECK(advice(800, 1280, 8, NULL) == 0);
}

/* every depth: the length of a row is counted in bits, 18 bits as the three bytes they are kept in */
static void test_depths(void)
{
    uint32_t rows = 0;
    CHECK(advice(8192, 600, 1, &rows) == 8320 && rows == 128);
    CHECK(advice(2048, 600, 4, &rows) == 2080 && rows == 128);
    CHECK(advice(1024, 600, 12, &rows) == 1032 && rows == 256);
    CHECK(advice(1024, 600, 18, &rows) == 1040 && rows == 128);
    CHECK(advice(1024, 600, 24, &rows) == 1040 && rows == 128);
    CHECK(advice(320, 600, 32, &rows) == 328 && rows == 512);
    CHECK(advice(1023, 600, 8, NULL) == 0);
    CHECK(advice(1023, 600, 12, NULL) == 0); /* rows that do not end on a byte */
}

/* a larger cache holds more rows; nothing to advise without a screen or a cache */
static void test_caches(void)
{
    uint32_t rows = 0;
    CHECK(dgx_vscreen_width_for_cache(1280, 800, 8, 0x40000, 64, NULL) == 0);
    CHECK(dgx_vscreen_width_for_cache(1024, 600, 8, 0x40000, 64, &rows) == 1032 && rows == 256);
    CHECK(dgx_vscreen_width_for_cache(1024, 600, 8, 0x80000, 128, &rows) == 1032 && rows == 512);
    CHECK(dgx_vscreen_width_for_cache(1024, 512, 8, 0x80000, 128, NULL) == 0);
    CHECK(dgx_vscreen_width_for_cache(0, 600, 8, CACHE, LINE, NULL) == 0);
    CHECK(dgx_vscreen_width_for_cache(1024, 0, 8, CACHE, LINE, NULL) == 0);
    CHECK(dgx_vscreen_width_for_cache(1024, 600, 8, 0, LINE, NULL) == 0);
    CHECK(dgx_vscreen_width_for_cache(1024, 600, 8, CACHE, 0, NULL) == 0);
    /* lines shorter than the function was made for: it still returns, with a wider screen */
    CHECK(dgx_vscreen_width_for_cache(1024, 600, 32, CACHE, 16, NULL) > 1024);
}

/*
 * Against the cache counted set by set, for every width by eights: no
 * advice means the cache holds a column wherever it lies in the row; advice
 * means it does not, and holds one of the screen made as wide as advised.
 */
static void test_against_cache(void)
{
    static const int     heights[] = {300, 480, 600, 800};
    static const uint8_t depths[]  = {8, 16, 32};
    for (size_t d = 0; d < sizeof(depths) / sizeof(depths[0]); ++d) {
        const uint32_t bytes = depths[d] / 8u;
        for (size_t h = 0; h < sizeof(heights) / sizeof(heights[0]); ++h) {
            for (int width = 64; width <= 2048; width += 8) {
                const uint32_t rows = (uint32_t)heights[h], pitch = (uint32_t)width * bytes;
                const uint32_t wider = advice(width, heights[h], depths[d], NULL);
                bool           held  = true, wider_held = true;
                for (uint32_t x = 0; x < 64u; x += 7u) {
                    held = held && column_held(pitch, rows, x, CACHE, LINE);
                    if (wider) wider_held = wider_held && column_held(wider * bytes, rows, x, CACHE, LINE);
                }
                if (held != !wider || !wider_held) {
                    fprintf(stderr, "%dx%d at %u bits: advice %u, the cache holds a column: %d, of the wider screen: %d\n", width, heights[h],
                            (unsigned)depths[d], (unsigned)wider, held, wider_held);
                }
                CHECK(held == !wider);
                CHECK(wider_held);
                CHECK(!wider || (wider > (uint32_t)width && advice((int)wider, heights[h], depths[d], NULL) == 0));
            }
        }
    }
}

/*
 * In the wider screen the step in memory that kept a column out belongs to
 * a line leaning by the added pixels a row: it has left the picture before
 * it took more rows than the cache holds of it.
 */
static void test_leaning_line(void)
{
    static const int sizes[][3] = {{1280, 800, 8}, {1024, 600, 8}, {1024, 600, 16}, {640, 800, 16}, {512, 300, 8}, {1536, 800, 8}};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        uint32_t       rows  = 0;
        const uint32_t wider = advice(sizes[i][0], sizes[i][1], (uint8_t)sizes[i][2], &rows);
        CHECK(wider > (uint32_t)sizes[i][0]);
        /* rows such a line takes to cross the width of the picture */
        CHECK((uint32_t)sizes[i][0] / (wider - (uint32_t)sizes[i][0]) <= rows / 2u);
    }
}

#define PICTURE_W 1024
#define PICTURE_H 600

static void draw_picture(dgx_screen_t *s)
{
    dgx_fill_rectangle(s, 0, 0, PICTURE_W, PICTURE_H, 3);
    for (int x = 0; x < 1100; x += 5) dgx_fill_rectangle(s, x, 0, 1, PICTURE_H, 9);    /* lines down the screen, past its right edge */
    for (int y = 0; y < PICTURE_H; y += 50) dgx_fill_rectangle(s, 0, y, 1100, 1, 17);  /* and across it */
    dgx_draw_line(s, 900, 10, 1090, 590, 33);
    dgx_draw_circle(s, 1020, 300, 60, 65);
    dgx_fill_rectangle(s, 1000, 500, 80, 80, 129);
    dgx_set_pixel(s, 1030, 5, 255);
}

/* the recipe of the cookbook: a screen wider than the picture, clipped to it, its region sent */
static void test_recipe(void)
{
    const uint32_t wide_w = advice(PICTURE_W, PICTURE_H, 8, NULL);
    CHECK(wide_w == 1040);
    dgx_screen_t *plain = dgx_vscreen_init(PICTURE_W, PICTURE_H, 8, DgxScreenRGB);
    dgx_screen_t *wide  = dgx_vscreen_init((int)wide_w, PICTURE_H, 8, DgxScreenRGB);
    dgx_screen_t *shown[2] = {dgx_vscreen_init(PICTURE_W, PICTURE_H, 16, DgxScreenRGB), dgx_vscreen_init(PICTURE_W, PICTURE_H, 16, DgxScreenRGB)};
    CHECK(plain && wide && shown[0] && shown[1]);
    if (!plain || !wide || !shown[0] || !shown[1]) return;
    uint16_t colors[256];
    for (int i = 0; i < 256; ++i) colors[i] = (uint16_t)(i * 257 + 1);

    draw_picture(plain);
    dgx_screen_clip(wide, 0, 0, PICTURE_W, PICTURE_H);
    draw_picture(wide);

    /* nothing was drawn into the added columns */
    const uint8_t *pixels = ((dgx_vscreen_t *)wide)->v_array;
    uint32_t       spoiled = 0, differ = 0;
    for (int y = 0; y < PICTURE_H; ++y) {
        for (uint32_t x = PICTURE_W; x < wide_w; ++x) spoiled += pixels[(size_t)y * wide_w + x] != 0;
        differ += memcmp(pixels + (size_t)y * wide_w, ((dgx_vscreen_t *)plain)->v_array + (size_t)y * PICTURE_W, PICTURE_W) != 0;
    }
    CHECK(spoiled == 0);
    CHECK(differ == 0);

    CHECK(dgx_vscreen8_to_screen16(shown[0], 0, 0, plain, colors, 0) == ESP_OK);
    CHECK(dgx_vscreen8_region_to_screen16(shown[1], 0, 0, wide, 0, 0, PICTURE_W, PICTURE_H, colors, 0) == ESP_OK);
    CHECK(memcmp(((dgx_vscreen_t *)shown[0])->v_array, ((dgx_vscreen_t *)shown[1])->v_array, (size_t)PICTURE_W * PICTURE_H * 2u) == 0);

    dgx_screen_destroy(&plain);
    dgx_screen_destroy(&wide);
    dgx_screen_destroy(&shown[0]);
    dgx_screen_destroy(&shown[1]);
}

int main(void)
{
    test_measured();
    test_depths();
    test_caches();
    test_against_cache();
    test_leaning_line();
    test_recipe();
    CHECK_DONE();
}

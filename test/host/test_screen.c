#include <stdint.h>

#include "check.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_vscreen.h"
#include "fonts/TerminusTTFMedium12.h"

static int calls;
static int last_l, last_r, last_t, last_b;

static void record(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    (void)scr;
    ++calls;
    last_l = left, last_r = right, last_t = top, last_b = bottom;
}

static bool last_is(int l, int r, int t, int b)
{
    return last_l == l && last_r == r && last_t == t && last_b == b;
}

/* user_data: the program's own, NULL on a new screen, given back to its update_screen as it was put */
typedef struct {
    int calls;
    int left, right, top, bottom;
} shown_t;

static void show(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    shown_t *s = scr->user_data;
    ++s->calls;
    s->left = left, s->right = right, s->top = top, s->bottom = bottom;
}

static void test_user_data(void)
{
    dgx_screen_t *a = dgx_vscreen_init(30, 20, 8, DgxScreenRGB), *b = dgx_vscreen_init(30, 20, 16, DgxScreenRGB);
    CHECK(a && b && a->user_data == NULL && b->user_data == NULL);
    shown_t sa = {0}, sb = {0};
    a->user_data = &sa, a->update_screen = show;
    b->user_data = &sb, b->update_screen = show;
    dgx_fill_rectangle(a, 3, 4, 5, 2, 9);
    CHECK(sa.calls == 1 && sa.left == 3 && sa.right == 7 && sa.top == 4 && sa.bottom == 5 && sb.calls == 0);
    /* a batch of its own, as code that draws makes one, sends by itself at its end */
    dgx_screen_batch_begin(b);
    dgx_set_pixel(b, 1, 2, 0xffff);
    dgx_set_pixel(b, 20, 15, 0xffff);
    dgx_screen_batch_end(b);
    CHECK(sb.calls == 1 && sb.left == 1 && sb.right == 20 && sb.top == 2 && sb.bottom == 15 && sa.calls == 1);
    CHECK(a->user_data == &sa && b->user_data == &sb);
    dgx_screen_destroy(&a), dgx_screen_destroy(&b);
}

static int disposed;

static void bus_gone(struct dgx_bus_protocols_t *bus)
{
    ++disposed;
}

int main(void)
{
    dgx_screen_t *s = dgx_vscreen_init(20, 10, 16, DgxScreenRGB);
    s->update_screen = record;

    dgx_fill_rectangle(s, 2, 3, 4, 2, 0xffff);
    CHECK(calls == 1 && last_is(2, 5, 3, 4));

    /* changes at opposite corners are merged into one update */
    calls = 0;
    dgx_screen_batch_begin(s);
    dgx_set_pixel(s, 1, 1, 0xffff);
    dgx_fill_rectangle(s, 15, 8, 3, 2, 0xffff);
    dgx_screen_batch_begin(s);
    dgx_draw_line(s, 4, 6, 9, 6, 0xffff);
    CHECK(dgx_screen_batch_end(s) == 1);
    CHECK(calls == 0);
    CHECK(dgx_screen_batch_end(s) == 0);
    CHECK(calls == 1 && last_is(1, 17, 1, 9));

    /* the same under the names of a batch */
    calls = 0;
    CHECK(dgx_screen_batch_begin(s) == 1);
    dgx_set_pixel(s, 1, 1, 0xffff);
    CHECK(dgx_screen_batch_begin(s) == 2);
    dgx_set_pixel(s, 17, 9, 0xffff);
    CHECK(dgx_screen_batch_end(s) == 1 && calls == 0);
    CHECK(dgx_screen_batch_end(s) == 0 && calls == 1 && last_is(1, 17, 1, 9));

    /* a virtual screen is no display: nothing to turn, light or dim, and nothing to wait for */
    CHECK(dgx_screen_orientation(s, DgxScreenRightLeft, DgxScreenTopBottom, true) == ESP_ERR_NOT_SUPPORTED);
    CHECK(s->width == 20 && s->height == 10 && s->dir_x == DgxScreenLeftRight && !s->swap_xy);
    CHECK(dgx_screen_backlight(s, true) == ESP_ERR_NOT_SUPPORTED);
    CHECK(dgx_screen_display(s, false) == ESP_ERR_NOT_SUPPORTED);
    CHECK(dgx_screen_brightness(s, 128) == ESP_ERR_NOT_SUPPORTED);
    dgx_screen_wait(s);

    /* a color of dgx_screen_rgb() is one a virtual screen of every depth keeps as it is, and shows as that color: white
       white, black black, a gray of every depth gray, as a window on a PC takes the screen */
    {
        static const uint8_t depths[] = {1, 4, 8, 12, 16, 18, 24, 32};
        for (unsigned i = 0; i < sizeof depths; ++i) {
            dgx_screen_t  *v = dgx_vscreen_init(3, 1, depths[i], DgxScreenRGB);
            const uint32_t white = dgx_screen_rgb(v, 255, 255, 255), black = dgx_screen_rgb(v, 0, 0, 0), gray = dgx_screen_rgb(v, 160, 160, 160);
            dgx_set_pixel(v, 0, 0, white), dgx_set_pixel(v, 1, 0, black), dgx_set_pixel(v, 2, 0, gray);
            CHECK(dgx_get_pixel(v, 0, 0) == white && dgx_get_pixel(v, 1, 0) == black && dgx_get_pixel(v, 2, 0) == gray);
            uint32_t argb[3];
            CHECK(dgx_vscreen_to_argb8888(v, 0, 0, 3, 1, NULL, argb, 3) == ESP_OK);
            CHECK(argb[0] == 0xFFFFFFFFu && argb[1] == 0xFF000000u);
            const uint32_t r = argb[2] >> 16 & 0xFF, g = argb[2] >> 8 & 0xFF, b = argb[2] & 0xFF;
            if (depths[i] == 1) CHECK(argb[2] == 0xFFFFFFFFu); /* from a mid gray on, light */
            else CHECK(r >= 144 && r <= 176 && g >= 144 && g <= 176 && b >= 144 && b <= 176); /* a level of 4 bits off at most */
            dgx_screen_destroy(&v);
        }
    }

    /* a color by the depth of the screen; below 12 bits, the brightness as the depth holds it */
    CHECK(dgx_screen_rgb(s, 255, 128, 8) == dgx_rgb_to_16(255, 128, 8));
    {
        dgx_screen_t d = {.color_bits = 12};
        CHECK(dgx_screen_rgb(&d, 255, 128, 8) == dgx_rgb_to_12(255, 128, 8));
        d.color_bits = 18;
        CHECK(dgx_screen_rgb(&d, 255, 128, 8) == dgx_rgb_to_18(255, 128, 8));
        d.color_bits = 24;
        CHECK(dgx_screen_rgb(&d, 255, 128, 8) == 0xFF8008u);
        d.color_bits = 8;
        CHECK(dgx_screen_rgb(&d, 0, 0, 0) == 0 && dgx_screen_rgb(&d, 255, 255, 255) == 255 && dgx_screen_rgb(&d, 0, 255, 0) == 149);
        d.color_bits = 4;
        CHECK(dgx_screen_rgb(&d, 0, 0, 0) == 0 && dgx_screen_rgb(&d, 255, 255, 255) == 0xF0 && dgx_screen_rgb(&d, 128, 128, 128) == 0x80);
        d.color_bits = 32;
        CHECK(dgx_screen_rgb(&d, 255, 128, 8) == 0xFFFF8008u && dgx_screen_rgb(&d, 0, 0, 0) == 0xFF000000u);
        d.color_bits = 1;
        CHECK(dgx_screen_rgb(&d, 0, 0, 0) == 0 && dgx_screen_rgb(&d, 255, 255, 255) == 1);
        CHECK(dgx_screen_rgb(&d, 127, 127, 127) == 0 && dgx_screen_rgb(&d, 129, 129, 129) == 1);
    }

    /* a bus given up by its call: dispose() once, the pointer cleared, a cleared one left alone */
    {
        dgx_bus_protocols_t wire = {.dispose_bus = bus_gone}, *bus = &wire;
        dgx_bus_dispose(&bus);
        CHECK(disposed == 1 && bus == NULL);
        dgx_bus_dispose(&bus);
        CHECK(disposed == 1 && bus == NULL);
    }

    /* a screen given up: NULL and a pointer to NULL left alone; the pointer cleared even where the screen has no destroy */
    {
        dgx_screen_destroy(NULL);
        dgx_screen_t *none = NULL;
        dgx_screen_destroy(&none);
        CHECK(none == NULL);
        dgx_screen_t bare = {0}, *p = &bare;
        dgx_screen_destroy(&p);
        CHECK(p == NULL);
    }

    /* dgx_bits.h: a variable swapped with itself keeps its value; MIN and MAX take any expression as a result */
    {
        int xs[2] = {3, 7}, i = 1, j = 1;
        DGX_INT_SWAP(xs[i], xs[j]);
        CHECK(xs[0] == 3 && xs[1] == 7);
        DGX_INT_SWAP(xs[0], xs[1]);
        CHECK(xs[0] == 7 && xs[1] == 3);
        int v = 0, w = 0;
        CHECK(DGX_MAX(1, v = 2) == 2 && v == 2);
        CHECK(DGX_MIN(5, w = 4) == 4 && w == 4);
    }

    /* empty batch does not flush */
    calls = 0;
    dgx_screen_batch_begin(s);
    dgx_screen_batch_end(s);
    CHECK(calls == 0);

    /* an extra down does not leave the screen deferred forever */
    CHECK(dgx_screen_batch_end(s) == 0 && s->in_progress == 0);
    dgx_set_pixel(s, 3, 3, 0xffff);
    CHECK(calls == 1 && last_is(3, 3, 3, 3));
    calls = 0;

    /* clipping */
    dgx_screen_touch(s, -5, 3, -2, 100);
    CHECK(calls == 1 && last_is(0, 3, 0, 9));
    calls = 0;
    dgx_screen_touch(s, 30, 40, 0, 1);
    CHECK(calls == 0);

    /* composite primitives and text flush once */
    calls = 0;
    dgx_draw_thick_line(s, 2, 2, 15, 7, 3, 0xffff);
    CHECK(calls == 1);
    calls = 0;
    dgx_fill_triangle(s, 1, 1, 18, 2, 9, 8, 0xffff);
    CHECK(calls == 1 && last_t == 1 && last_b == 8);
    calls = 0;
    dgx_font_draw(&(dgx_font_context_t){.scr = s, .font = &TerminusTTFMedium12, .color = 0xffff, .scale = 1}, 0, 9, "ab");
    CHECK(calls == 1);

    /* a dashed line: the pattern is the lowest bits of the mask, what lies above them never comes into it */
    dgx_fill_rectangle(s, 0, 0, 20, 10, 0);
    uint32_t turned = dgx_draw_line_mask(s, 0, 0, 11, 0, 0xffff, 0, 0xfffffff5u, 4);
    for (int x = 0; x < 12; ++x) CHECK((dgx_get_pixel(s, x, 0) != 0) == !(x & 1));
    CHECK(turned == 0x5u);

    dgx_screen_destroy(&s);
    test_user_data();
    CHECK_DONE();
}

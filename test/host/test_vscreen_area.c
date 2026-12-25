/*
 * The window of a virtual screen as write_area() fills it: the pixels of whole
 * bytes go by rows of the window, and the result has to be that of one pixel
 * at a time. Every depth, against a model that does it so: windows of every
 * shape, with their bounds the wrong way round as well, cut into pieces that
 * end anywhere and go on past the end of the window, where it starts again.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_bits.h"
#include "dgx_pixels.h"
#include "dgx_bw_screen.h"
#include "dgx_draw.h"
#include "dgx_vscreen.h"
#include "vscreen/dgx_vscreen_priv.h"

#define W 23
#define H 17

static uint32_t seed = 2654435769u;

static uint32_t next(uint32_t limit)
{
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) % limit;
}

/* the next pixel of the window, whatever way its bounds go */
static void model_step(dgx_vscreen_t *m)
{
    if (m->area.x_offset >= m->area.right) {
        m->area.x_offset = m->area.left;
        m->area.y_offset = m->area.y_offset >= m->area.bottom ? m->area.top : m->area.y_offset + 1;
    } else {
        m->area.x_offset++;
    }
}

/* one pixel at a time */
static void model_write(dgx_vscreen_t *m, uint8_t *data, uint32_t lenbits)
{
    const uint8_t  bits       = m->base.color_bits;
    const uint32_t pixel_bits = bits == 18 ? 24u : bits;
    for (int idx = 0; lenbits >= pixel_bits; ++idx, lenbits -= pixel_bits) {
        uint32_t offset = DGX_VSCR_OFFSET(m, m->area.x_offset, m->area.y_offset);
        uint32_t color  = dgx_read_buf_value(bits, &data, idx);
        dgx_fill_buf_value(bits, DGX_VSCR_PTR(m, offset), offset, color);
        model_step(m);
    }
}

static void check_depth(uint8_t bits)
{
    dgx_screen_t *s = dgx_vscreen_init(W, H, bits, DgxScreenRGB);
    CHECK(s != NULL);
    if (!s) return;
    dgx_vscreen_t  *v     = (dgx_vscreen_t *)s;
    const uint32_t  size  = dgx_color_points_to_bytes(bits, W * H);
    uint8_t        *array = calloc(size, 1);
    dgx_vscreen_t   m     = *v;
    const uint32_t  pbits = bits == 18 ? 24u : bits;
    static uint8_t  data[8 * W * H * 4];
    m.v_array = array;
    CHECK(array != NULL);
    for (int round = 0; round < 4000 && array; ++round) {
        int left = (int)next(W), right = (int)next(W), top = (int)next(H), bottom = (int)next(H);
        switch (round & 3) {
        case 1: left = 0, right = W - 1, top = 0, bottom = H - 1; break; /* the whole screen */
        case 2: right = left; break;                                     /* one column */
        case 3: bottom = top; break;                                     /* one row */
        default: break;                                                  /* may well go the wrong way round */
        }
        s->set_area(s, (uint16_t)left, (uint16_t)right, (uint16_t)top, (uint16_t)bottom);
        m.area = v->area;
        const uint32_t window = (uint32_t)(abs(right - left) + 1) * (uint32_t)(abs(bottom - top) + 1);
        for (int piece = next(6) + 1; piece; --piece) {
            const uint32_t pixels = next(next(2) ? window * 3u + 2u : 9u);
            uint32_t       bytes  = (pixels * pbits + 7u) / 8u;
            for (uint32_t i = 0; i < bytes; ++i) data[i] = (uint8_t)next(256);
            /* bits past the last whole pixel are not a pixel */
            const uint32_t lenbits = pixels * pbits + next(pbits);
            uint8_t        stale   = data[(lenbits + 7u) / 8u];
            s->write_area(s, data, lenbits);
            model_write(&m, data, lenbits);
            CHECK(data[(lenbits + 7u) / 8u] == stale);
            if (memcmp(array, v->v_array, size) || m.area.x_offset != v->area.x_offset || m.area.y_offset != v->area.y_offset) {
                fprintf(stderr, "%u bits, round %d, window %d..%d x %d..%d, %u pixels: at %u,%u, the model at %u,%u\n", bits, round, left, right, top,
                        bottom, (unsigned)pixels, v->area.x_offset, v->area.y_offset, m.area.x_offset, m.area.y_offset);
                CHECK(0);
                goto done;
            }
        }
    }
done:
    free(array);
    dgx_screen_destroy(&s);
}

/*
 * What is written into a window off the screen does not land in the window
 * before; one that goes past an edge is cut there,
 * as a display behind a bus cuts it.
 */
static void test_window_off_screen(void)
{
    dgx_screen_t *s = dgx_vscreen_init(10, 10, 16, DgxScreenRGB);
    CHECK(s != NULL);
    if (!s) return;
    uint8_t pixels[4] = {0x12, 0x34, 0x56, 0x78};
    s->set_area(s, 2, 4, 2, 2);
    s->set_area(s, 20, 25, 1, 1);
    s->write_area(s, pixels, 32);
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x) CHECK(dgx_get_pixel(s, x, y) == 0);
    s->set_area(s, 8, 15, 3, 3);
    s->write_area(s, pixels, 32);
    CHECK(dgx_get_pixel(s, 8, 3) == 0x1234 && dgx_get_pixel(s, 9, 3) == 0x5678);
    dgx_screen_destroy(&s);
}

/*
 * A screen that sends what has changed, such as the copy of an AXS15231B or a
 * CO5300 on a virtual screen, or a monochrome display on dgx_bw_init(), is
 * sent the pixels a program writes through its window: each write_area()
 * outside a batch sends once, a rectangle of the window that holds every
 * pixel it wrote, also when the pixels go round the window and start again.
 */
static int sent_calls, sent_l, sent_r, sent_t, sent_b;

static void sent(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    (void)scr;
    ++sent_calls;
    sent_l = left, sent_r = right, sent_t = top, sent_b = bottom;
}

static void check_window_sent(dgx_screen_t *s, uint8_t buffer_bits)
{
    static uint8_t buf[2 * W * H * 4];
    s->update_screen = sent;
    for (int round = 0; round < 2000; ++round) {
        int l = (int)next(W), r = (int)next(W), t = (int)next(H), b = (int)next(H);
        if (l > r) { const int k = l; l = r, r = k; }
        if (t > b) { const int k = t; t = b, b = k; }
        s->set_area(s, (uint16_t)l, (uint16_t)r, (uint16_t)t, (uint16_t)b);
        const int w = r - l + 1, size = w * (b - t + 1);
        int       x = l, y = t;
        for (int piece = 0; piece < 3; ++piece) {
            const int n = 1 + (int)next((uint32_t)(2 * size));
            sent_calls  = 0;
            s->write_area(s, buf, (uint32_t)n * buffer_bits);
            CHECK(sent_calls == 1);
            CHECK(sent_l >= l && sent_r <= r && sent_t >= t && sent_b <= b);
            for (int i = 0; i < n && i < size; ++i) {
                const int px = l + (x - l + i) % w, py = t + ((y - t) + (x - l + i) / w) % (b - t + 1);
                if (px < sent_l || px > sent_r || py < sent_t || py > sent_b) {
                    fprintf(stderr, "%d bits: pixel %d of %d at (%d, %d) not in what was sent, %d..%d x %d..%d\n", s->color_bits, i, n, px, py,
                            sent_l, sent_r, sent_t, sent_b);
                    ++check_failures;
                    break;
                }
            }
            const int at = (y - t) * w + (x - l) + n;
            x = l + at % w, y = t + (at / w) % (b - t + 1);
        }
    }
}

static void test_window_sent(void)
{
    static const uint8_t depths[] = {1, 4, 8, 12, 16, 18, 24, 32};
    for (size_t i = 0; i < sizeof(depths); ++i) {
        dgx_screen_t *s = dgx_vscreen_init(W, H, depths[i], DgxScreenRGB);
        const uint8_t bytes = dgx_vscreen_pixel_bytes(depths[i]);
        check_window_sent(s, bytes ? (uint8_t)(8u * bytes) : depths[i]);
        dgx_screen_destroy(&s);
    }
    dgx_screen_t *bw = dgx_bw_init(W, 24);
    check_window_sent(bw, 1);
    dgx_screen_destroy(&bw);
}

int main(void)
{
    static const uint8_t depths[] = {1, 4, 8, 12, 16, 18, 24, 32};
    for (size_t i = 0; i < sizeof(depths); ++i) check_depth(depths[i]);
    test_window_off_screen();
    test_window_sent();
    CHECK_DONE();
}

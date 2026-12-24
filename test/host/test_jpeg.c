/*
 * JPEG pictures, src/jpeg/, with DGX's own TJpgDec, src/jpeg/tjpgd.c. Its
 * pixels are held against those of TJpgDec R0.03 as ChaN wrote it, in
 * test/host/tjpgd: the whole picture and any part of it, smaller 1 to 8
 * times, in 24 and 16 bits. What dgx_jpeg_draw() puts is held against the
 * same: on a virtual screen and on a display behind a bus, at any place,
 * under a clip, larger, turned, smaller, in memory and read in short pieces,
 * on screens of every depth. The bus of the display sends a piece only when
 * it has to, as DMA does: a piece written over while it is on its way comes
 * out wrong. Files cut or spoiled anywhere are refused or drawn in part,
 * never read past their end.
 */

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"

#include "tjpgd/tjpgd.c"
#undef BYTECLIP
#include "jpeg/tjpgd.c"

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
    {"gray", jpeg_gray, sizeof(jpeg_gray)},    {"restarts", jpeg_restarts, sizeof(jpeg_restarts)}, {"best", jpeg_best, sizeof(jpeg_best)},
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

/* ---- DGX's TJpgDec alone ---- */

typedef struct {
    const uint8_t *data;
    size_t         size, at;
    int            fmt, width; /* of the output */
    uint8_t       *out;
    dgx_jd_rect_t  want;
    long           blocks;
    int            stop_at; /* the block whose place or done stops the decoding; 0: none */
} own_t;

static size_t own_in(dgx_jdec_t *d, uint8_t *to, size_t len)
{
    own_t       *o = d->device;
    const size_t n = len < o->size - o->at ? len : o->size - o->at;
    if (to) memcpy(to, o->data + o->at, n);
    o->at += n;
    return n;
}

static uint8_t *own_place(dgx_jdec_t *d, const dgx_jd_rect_t *r, size_t *pitch)
{
    own_t *o = d->device;
    /* only what is asked for, and inside the picture */
    CHECK(r->left <= r->right && r->top <= r->bottom && r->left >= o->want.left && r->right <= o->want.right && r->top >= o->want.top &&
          r->bottom <= o->want.bottom && r->right < whole_w && r->bottom < whole_h);
    if (++o->blocks == o->stop_at && rnd(0, 1)) return NULL;
    *pitch = (size_t)o->width * (size_t)o->fmt;
    return o->out + ((size_t)r->top * (size_t)o->width + r->left) * (size_t)o->fmt;
}

static int own_done(dgx_jdec_t *d, const dgx_jd_rect_t *r)
{
    own_t *o = d->device;
    return o->blocks != o->stop_at;
}

/*
 * dgx_jd_decomp() in its two halves, the loading one in a thread of its own,
 * as two processors do it, and a ring of 1 to 3 MCUs between them.
 */
typedef struct {
    dgx_jdec_t     *d;
    uint8_t         shift;
    unsigned        n; /* MCUs in the ring */
    dgx_jd_mcu_t    mcu[3];
    int16_t         blocks[3][6 * 64];
    uint8_t         list[3][6 * DGX_JD_LIST_BLOCK] __attribute__((aligned(16)));
    int16_t         putting[6 * 64]; /* the blocks the putting half makes of a list */
    unsigned        loaded, put;
    int             stop, finished;
    dgx_jd_result_t rc;
    pthread_mutex_t m;
    pthread_cond_t  c;
} two_t;

static dgx_jd_mcu_t *two_take(void *ctx)
{
    two_t *t = ctx;
    pthread_mutex_lock(&t->m);
    while (t->loaded - t->put == t->n && !t->stop) pthread_cond_wait(&t->c, &t->m);
    dgx_jd_mcu_t *m = t->stop ? NULL : &t->mcu[t->loaded % t->n];
    /* the chroma made by the loading half now and then, as the ring of DGX does when the putting half is behind */
    if (m) m->make = t->loaded % 3 == 1;
    pthread_mutex_unlock(&t->m);
    return m;
}

static void two_loaded(void *ctx, dgx_jd_mcu_t *m)
{
    two_t *t = ctx;
    pthread_mutex_lock(&t->m);
    CHECK(m == &t->mcu[t->loaded % t->n]);
    ++t->loaded;
    pthread_cond_broadcast(&t->c);
    pthread_mutex_unlock(&t->m);
}

static void *two_loader(void *arg)
{
    two_t                *t  = arg;
    const dgx_jd_result_t rc = dgx_jd_decomp_load(t->d, t->shift, two_take, two_loaded, t);
    pthread_mutex_lock(&t->m);
    t->rc = rc, t->finished = 1;
    pthread_cond_broadcast(&t->c);
    pthread_mutex_unlock(&t->m);
    return NULL;
}

/* with `later` the loading half only lists, the putting half makes the blocks */
static dgx_jd_result_t two_decomp(dgx_jdec_t *d, dgx_jd_place_t place, dgx_jd_done_t done, uint8_t shift, unsigned n, bool later)
{
    static two_t t;
    memset(&t, 0, sizeof(t));
    t.d = d, t.shift = shift, t.n = n;
    for (unsigned i = 0; i < n; ++i) t.mcu[i].blocks = later ? t.putting : t.blocks[i], t.mcu[i].list = later ? t.list[i] : NULL;
    CHECK(dgx_jd_mcu_bytes(d) <= sizeof(t.blocks[0]) && dgx_jd_list_bytes(d) <= sizeof(t.list[0]));
    pthread_mutex_init(&t.m, NULL);
    pthread_cond_init(&t.c, NULL);
    d->scale = shift;
    pthread_t loader;
    CHECK(pthread_create(&loader, NULL, two_loader, &t) == 0);
    dgx_jd_result_t put = DGX_JDR_OK;
    for (;;) {
        pthread_mutex_lock(&t.m);
        while (t.put == t.loaded && !t.finished) pthread_cond_wait(&t.c, &t.m);
        if (t.put == t.loaded) {
            pthread_mutex_unlock(&t.m);
            break;
        }
        dgx_jd_mcu_t *m = &t.mcu[t.put % n];
        pthread_mutex_unlock(&t.m);
        put = dgx_jd_mcu_put(d, place, done, m);
        pthread_mutex_lock(&t.m);
        if (put != DGX_JDR_OK) t.stop = 1;
        else ++t.put;
        pthread_cond_broadcast(&t.c);
        pthread_mutex_unlock(&t.m);
        if (put != DGX_JDR_OK) break;
    }
    pthread_join(loader, NULL);
    pthread_mutex_destroy(&t.m);
    pthread_cond_destroy(&t.c);
    return put != DGX_JDR_OK ? put : t.rc;
}

/*
 * The pixels of the original R0.03 to the bit, of the whole picture and of
 * any part of it, decoded at once or in two halves; the memory it takes.
 */
static void test_decoder(void)
{
    static uint8_t out[W * H * 3] __attribute__((aligned(2)));
    static uint8_t pool[DGX_TJPGD_WORK] __attribute__((aligned(8)));
    size_t         most = 0;
    for (int f = 0; f < FILES; ++f)
        for (int shift = 0; shift <= 3; ++shift) {
            reference(files[f].data, files[f].size, shift);
            for (int round = 0; round < 60; ++round) {
                own_t      o = {.data = files[f].data, .size = files[f].size, .fmt = rnd(0, 1) ? DGX_JD_565 : DGX_JD_888, .width = whole_w, .out = out};
                dgx_jdec_t d;
                CHECK(dgx_jd_prepare(&d, own_in, pool, sizeof(pool), &o) == DGX_JDR_OK);
                if (sizeof(pool) - d.sz_pool > most) most = sizeof(pool) - d.sz_pool;
                CHECK((d.width >> shift) == whole_w && (d.height >> shift) == whole_h);
                if (round) {
                    /* a part, maybe past the sides of the picture */
                    const int l = rnd(0, whole_w + 2), t = rnd(0, whole_h + 2);
                    d.want = (dgx_jd_rect_t){(uint16_t)l, (uint16_t)rnd(l, whole_w + 9), (uint16_t)t, (uint16_t)rnd(t, whole_h + 9)};
                }
                d.format = (uint8_t)o.fmt, o.want = d.want;
                memset(out, 0xA5, sizeof(out));
                o.stop_at = round % 7 == 3 ? rnd(1, 6) : 0;
                const int             halves = rnd(0, 1);
                const dgx_jd_result_t rc =
                    halves ? two_decomp(&d, own_place, own_done, (uint8_t)shift, (unsigned)rnd(1, 3), rnd(0, 1)) : dgx_jd_decomp(&d, own_place, own_done, (uint8_t)shift);
                if (o.stop_at && o.blocks >= o.stop_at) {
                    CHECK(rc == DGX_JDR_INTR && o.blocks == o.stop_at);
                    continue;
                }
                CHECK(rc == DGX_JDR_OK);
                int wrong = 0;
                for (int y = 0; y < whole_h; ++y)
                    for (int x = 0; x < whole_w; ++x) {
                        const uint8_t *p = out + (y * whole_w + x) * o.fmt, *q = whole + (y * whole_w + x) * 3;
                        if (x < d.want.left || x > d.want.right || y < d.want.top || y > d.want.bottom)
                            wrong += p[0] != 0xA5 || p[1] != 0xA5 || (o.fmt == 3 && p[2] != 0xA5);
                        else if (o.fmt == DGX_JD_888)
                            wrong += memcmp(p, q, 3) != 0;
                        else
                            wrong += p[0] != ((q[0] & 0xF8) | q[1] >> 5) || p[1] != ((q[1] << 3 & 0xE0) | q[2] >> 3);
                    }
                CHECK(wrong == 0);
                if (wrong) {
                    fprintf(stderr, "%s 1/%d, %d bits, part %d-%d x %d-%d, %s: %d wrong\n", files[f].name, 1 << shift, o.fmt * 8, d.want.left,
                            d.want.right, d.want.top, d.want.bottom, halves ? "in halves" : "at once", wrong);
                    return;
                }
            }
        }
    printf("TJpgDec of DGX: %u bytes of its pool taken at most\n", (unsigned)most);
}

/* without its DHT segments a picture of the standard tables, as a frame of MJPEG, is the same */
static void test_no_tables(void)
{
    static uint8_t out[W * H * 3] __attribute__((aligned(2)));
    static uint8_t pool[DGX_TJPGD_WORK] __attribute__((aligned(8)));
    int            tried = 0;
    /* the four standard tables, each of the 12 or 162 values its counts tell, and nothing past them */
    size_t at = 0, tables = 0;
    while (at < sizeof(dgx_jd_std_dht)) {
        size_t values = 0;
        for (int i = 1; i <= 16; ++i) values += dgx_jd_std_dht[at + i];
        CHECK(values == (dgx_jd_std_dht[at] >> 4 ? 162u : 12u));
        at += 17 + values, ++tables;
    }
    CHECK(at == sizeof(dgx_jd_std_dht) && tables == 4);
    for (int f = 0; f < FILES; ++f) {
        if (!strcmp(files[f].name, "best")) continue; /* tables of its own */
        uint8_t *cut = malloc(files[f].size);
        size_t   n   = 0;
        for (size_t i = 0; i < files[f].size;) {
            const uint8_t *p = files[f].data + i;
            if (p[0] == 0xFF && p[1] == 0xC4) {
                i += 2 + (size_t)(p[2] << 8 | p[3]);
                continue;
            }
            if (p[0] == 0xFF && p[1] == 0xDA) {
                /* the rest is the scan */
                memcpy(cut + n, p, files[f].size - i);
                n += files[f].size - i;
                break;
            }
            cut[n++] = *p, ++i;
        }
        CHECK(n < files[f].size - 200); /* two tables at least, those of Y */
        reference(files[f].data, files[f].size, 0);
        own_t      o = {.data = cut, .size = n, .fmt = DGX_JD_888, .width = whole_w, .out = out};
        dgx_jdec_t d;
        CHECK(dgx_jd_prepare(&d, own_in, pool, sizeof(pool), &o) == DGX_JDR_OK);
        o.want = d.want;
        CHECK(dgx_jd_decomp(&d, own_place, own_done, 0) == DGX_JDR_OK);
        CHECK(memcmp(out, whole, (size_t)(whole_w * whole_h * 3)) == 0);
        dgx_screen_t *scr = dgx_vscreen_init(W, H, 16, DgxScreenRGB);
        CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = cut, .size = n}, 0) == ESP_OK);
        int wrong = 0;
        for (int y = 0; y < whole_h; ++y)
            for (int x = 0; x < whole_w; ++x) wrong += dgx_get_pixel(scr, x, y) != ref_color(scr, x, y);
        CHECK(wrong == 0);
        dgx_screen_destroy(&scr);
        free(cut);
        ++tried;
    }
    CHECK(tried == FILES - 1);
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

/* the bus taken by a window and let go of when the drawing is done, as SPI does for the other devices on it */
static bool bus_held;
static void bus_hold(dgx_bus_protocols_t *b) { (void)b, bus_held = true; }
static void bus_release(dgx_bus_protocols_t *b) { (void)b, bus_held = false; }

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
    dgx_bus_protocols_t bus = {.bus_type = DGX_BUS_SPI, .write_command = bus_command, .write_data = bus_data, .write_data_async = bus_async, .sync_write = bus_sync,
                               .buffer = buffer, .buffer_len = sizeof(buffer), .hold = bus_hold, .release = bus_release};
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
        if (rnd(0, 2) == 0) j = (dgx_jpeg_t){.read = stream_read, .user_data = &st, .reduce = (uint8_t)(1 << shift)};
        pieces = 0, longest = 0;
        /* in a batch of the test's own, which keeps what the screen was told is drawn */
        dgx_screen_batch_begin(scr);
        scr->dirty_left = scr->dirty_top = INT16_MAX, scr->dirty_right = scr->dirty_bottom = INT16_MIN; /* nothing changed */
        CHECK(dgx_jpeg_draw(scr, x, y, &j, DGX_VSCREEN_SCALE(n) | DGX_VSCREEN_ORIENTED(turn)) == ESP_OK);
        const int dl = scr->dirty_left, dt = scr->dirty_top, dr = scr->dirty_right, db = scr->dirty_bottom;
        dgx_screen_batch_end(scr);
        if (on_panel) {
            CHECK(on_its_way_len == 0); /* all of it has gone when the call returns: the pieces are no more */
            CHECK(!bus_held);           /* and the bus is let go of, for the other devices on it */
            if (n == 1 && !turn && x >= cx && y >= cy && x + whole_w <= cx + cw && y + whole_h <= cy + ch && whole_w) {
                ++direct;
                if (!shift) CHECK(longest > 400 && longest <= 1024); /* gathered */
            }
        }
        const int tw = (turn & 4 ? whole_h : whole_w) * n, th = (turn & 4 ? whole_w : whole_h) * n;
        int       wrong = 0, untold = 0;
        for (int py = 0; py < PH; ++py)
            for (int px = 0; px < PW; ++px) {
                const bool     in  = px >= x && px < x + tw && py >= y && py < y + th && px >= cx && px < cx + cw && py >= cy && py < cy + ch;
                const uint32_t has = on_panel ? panel[px + py * PW] : dgx_get_pixel(scr, px, py);
                wrong += has != (in ? ref_turned(scr, px - x, py - y, n, turn) : mark);
                /* the screen is told of every pixel drawn: a display that keeps its picture in memory sends what it is told, a
                 * display behind a bus lets go of the bus at the end of a drawing it is told of */
                untold += has != mark && !(px >= dl && px < dr && py >= dt && py < db);
            }
        CHECK(wrong == 0 && untold == 0);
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
    CHECK(dgx_jpeg_size(&(dgx_jpeg_t){.read = stream_read, .user_data = &st}, &w, &h) == ESP_OK && w == W && h == H);
    CHECK(dgx_jpeg_size(&(dgx_jpeg_t){.data = jpeg_progressive, .size = sizeof(jpeg_progressive)}, &w, &h) == ESP_ERR_NOT_SUPPORTED && w == W);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_progressive, .size = sizeof(jpeg_progressive)}, 0) == ESP_ERR_NOT_SUPPORTED);
    st = (stream_t){jpeg_progressive, sizeof(jpeg_progressive)};
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.read = stream_read, .user_data = &st}, 0) == ESP_ERR_NOT_SUPPORTED);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420), .reduce = 3}, 0) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){0}, 0) == ESP_ERR_INVALID_ARG && dgx_jpeg_draw(scr, 0, 0, NULL, 0) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(NULL, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, 0) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, DGX_VSCREEN_SMOOTH) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, DGX_VSCREEN_TRANSPARENT) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, DGX_VSCREEN_SCALE(1.5)) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_jpeg_draw(scr, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, DGX_VSCREEN_SCALE(2.5)) == ESP_ERR_INVALID_ARG);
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
        dgx_jpeg_head(&j, &head);
        dgx_jpeg_draw(scr, rnd(-50, 50), rnd(-30, 30), &j, rnd(0, 1) ? 0 : DGX_VSCREEN_SCALE(2));
        CHECK(scr->in_progress == 0);
        free(bad);
    }
    dgx_screen_destroy(&scr);
}

/* an empty comment, and a byte 0xFF filling up a marker: TJpgDec takes the file as dgx_jpeg_size() does, the same picture */
static void test_filled(void)
{
    const size_t n      = sizeof(jpeg_420) + 5;
    uint8_t     *filled = malloc(n);
    memcpy(filled, jpeg_420, 2);                                        /* SOI */
    memcpy(filled + 2, (const uint8_t[]){0xFF, 0xFE, 0x00, 0x02, 0xFF}, 5); /* COM of no bytes, then a fill before the marker */
    memcpy(filled + 7, jpeg_420 + 2, sizeof(jpeg_420) - 2);
    int w = 0, h = 0;
    CHECK(dgx_jpeg_size(&(dgx_jpeg_t){.data = filled, .size = n}, &w, &h) == ESP_OK && w == W && h == H);
    dgx_screen_t *a = dgx_vscreen_init(PW, PH, 16, DgxScreenRGB), *b = dgx_vscreen_init(PW, PH, 16, DgxScreenRGB);
    CHECK(dgx_jpeg_draw(a, 0, 0, &(dgx_jpeg_t){.data = jpeg_420, .size = sizeof(jpeg_420)}, DGX_VSCREEN_EXACT) == ESP_OK);
    CHECK(dgx_jpeg_draw(b, 0, 0, &(dgx_jpeg_t){.data = filled, .size = n}, DGX_VSCREEN_EXACT) == ESP_OK);
    int differ = 0;
    for (int y = 0; y < PH; ++y)
        for (int x = 0; x < PW; ++x) differ += dgx_get_pixel(a, x, y) != dgx_get_pixel(b, x, y);
    CHECK(differ == 0);
    dgx_screen_destroy(&a), dgx_screen_destroy(&b);
    free(filled);
}

int main(void)
{
    test_decoder();
    test_no_tables();
    test_filled();
    test_draw();
    test_depths();
    test_refused();
    CHECK_DONE();
}

/*
 * A picture sent by bands (src/screen/bands.c) against a model of a display: a clock that goes only when the
 * program draws or waits, a wire that takes one piece at a time, and a scan. Held against it:
 * the glass has what a screen kept whole in memory has; a buffer is not drawn into while it is on its way;
 * every changed pixel is sent, from even columns and rows to odd ones; and no scan shows a part of a frame,
 * as long as the frame fits between two scans.
 */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_draw.h"
#include "dgx_overlay.h"
#include "dgx_screen_with_bus.h"
#include "dgx_clip_priv.h"
#include "vscreen/dgx_overlay_priv.h"
#include "dgx_vscreen.h"
#include "screen/dgx_bands_priv.h"

#define MOST  480
#define BANDS 80 /* the most a screen here has */

typedef struct {
    int     y, h;
    int64_t from, to; /* on the wire */
} sent_t;

typedef struct {
    const uint8_t *pixels;
    int            x, y, w, h;
    int64_t        to;
} way_t;

typedef struct {
    int64_t          t; /* the clock */
    int              width, height;
    bool             across; /* the bands are columns, and the scan goes along them */
    bool             lays;   /* a piece goes with its rows and columns exchanged, as to a panel that does not turn the picture */
    dgx_bands_scan_t scan;
    bool             scans;
    int              ns_per_byte;
    int              sooner_us; /* how much sooner than port_send_us() says a piece is out */
    int              send_takes_us; /* the call that sends a piece, in the time of the program */
    way_t            way[8];
    int              ways, ways_most;
    int64_t          wire_to;
    uint16_t         glass[800 * 1280];
    sent_t           sent[4 * BANDS];
    int              sents;
    unsigned         rnd;
} model_t;

static model_t m;
static bool    columns; /* the screens to come are turned on their side */
static bool    laid;    /* and their panels do not turn the picture */
static int     wire_ns = 26;

static int any(int below)
{
    m.rnd = m.rnd * 1103515245u + 12345u;
    return (int)((m.rnd >> 8) % (unsigned)below);
}

/* the clock goes on, and the pieces that are out by then are on the glass: their pixels are read as late as can be */
static void until(int64_t t)
{
    if (t > m.t) m.t = t;
    while (m.ways && m.way[0].to <= m.t) {
        const way_t *w = &m.way[0];
        for (int y = 0; y < w->h; ++y) {
            uint16_t *to = &m.glass[(w->y + y) * m.width + w->x];
            if (!m.lays) memcpy(to, w->pixels + y * w->w * 2, (size_t)w->w * 2);
            else
                for (int x = 0; x < w->w; ++x) to[x] = ((const uint16_t *)w->pixels)[x * w->h + y];
        }
        memmove(m.way, m.way + 1, sizeof(m.way[0]) * (size_t)--m.ways);
    }
}

static int64_t port_now(void *context)
{
    CHECK(context == &m);
    return m.t;
}

static bool port_scan(void *context, dgx_bands_scan_t *scan)
{
    if (!m.scans) return false;
    *scan = m.scan;
    /* the last scan that has started, as the interrupt of a display tells it */
    scan->at_us += (m.t - scan->at_us) / scan->period_us * scan->period_us;
    return true;
}

static uint32_t port_send_us(void *context, int w, int h, bool near)
{
    return 20u + (uint32_t)(w * h * 2 * m.ns_per_byte / 1000);
}

static void port_send(void *context, const uint8_t *pixels, int x, int y, int w, int h, int64_t at)
{
    CHECK(!(x & 1) && !(y & 1) && !(w & 1) && !(h & 1) && w > 0 && h > 0 && x >= 0 && y >= 0 && x + w <= m.width && y + h <= m.height);
    CHECK(m.across ? x / DGX_BANDS_ROWS == (x + w - 1) / DGX_BANDS_ROWS : y / DGX_BANDS_ROWS == (y + h - 1) / DGX_BANDS_ROWS);
    CHECK(m.ways < 8 && m.sents < 4 * BANDS);
    int64_t from = m.t > m.wire_to ? m.t : m.wire_to;
    if (from < at) from = at;
    m.wire_to               = from + port_send_us(context, w, h, false) - m.sooner_us;
    m.way[m.ways++]         = (way_t){pixels, x, y, w, h, m.wire_to};
    m.sent[m.sents++]       = m.across ? (sent_t){x, w, from, m.wire_to} : (sent_t){y, h, from, m.wire_to};
    if (m.ways > m.ways_most) m.ways_most = m.ways;
    until(m.t + m.send_takes_us);
}

static void port_wait(void *context, int left)
{
    while (m.ways > left) until(m.way[0].to);
}

static bool port_across(void *context)
{
    return m.across;
}

static bool port_lays(void *context)
{
    return m.lays;
}

/* 18 ns a pixel */
static void port_lay(void *context, const uint8_t *pixels, int w, int h, uint8_t *out)
{
    CHECK(pixels != out && m.ways <= DGX_BANDS_BUFFERS - 2);
    for (int i = 0; i < m.ways; ++i) CHECK(m.way[i].pixels != out);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) ((uint16_t *)out)[x * h + y] = ((const uint16_t *)pixels)[y * w + x];
    until(m.t + w * h * 18 / 1000);
}

static const dgx_bands_port_t port = {port_now, port_scan, port_send_us, port_send, port_wait, port_across, NULL, port_lays, port_lay};
static uint8_t                memory[DGX_BANDS_BUFFERS][MOST * DGX_BANDS_ROWS * 2];
static const dgx_bands_way_t  way = {.port = &port, .context = &m, .step = 2, .buffers = 3, .buffer = {memory[0], memory[1], memory[2]}};

static void start(int width, int height, dgx_bands_scan_t scan)
{
    memset(&m, 0, sizeof(m));
    m.t = 1000000, m.across = columns, m.width = width, m.height = height, m.scan = scan, m.scans = scan.period_us > 0, m.ns_per_byte = wire_ns, m.rnd = 7;
    m.lays = laid;
}

/* scan n of the panel comes to row y, and has left it, as the model has it */
static int64_t comes(int n, int y)
{
    const dgx_bands_scan_t *s = &m.scan;
    const int               rows = m.across ? m.width : m.height, r = s->reversed ? rows - 1 - y : y;
    return s->at_us + (int64_t)n * s->period_us + (int64_t)r * (s->period_us - s->pause_us) / rows + (s->pause_row && r >= s->pause_row ? s->pause_us : 0);
}

static int64_t leaves(int n, int y)
{
    return comes(n, y) + (m.scan.period_us - m.scan.pause_us) / (m.across ? m.width : m.height);
}

/* whether some scan shows a part of the frame whose pieces are in m.sent, or a row while it is written; the first scan that shows it into *shown */
static bool torn(int *shown)
{
    int first = -1;
    for (int i = 0; i < m.sents; ++i)
        for (int y = m.sent[i].y; y < m.sent[i].y + m.sent[i].h; ++y) {
            int n = (int)((m.sent[i].to - m.scan.at_us) / m.scan.period_us) - 2;
            while (comes(n, y) < m.sent[i].to) ++n;
            if (leaves(n - 1, y) > m.sent[i].from) return true; /* the scan before met the write */
            if (first >= 0 && n != first) return true;
            first = n;
        }
    *shown = first;
    return false;
}

/* random rectangles, by bands and into a whole picture: the glass is the same */
static void pictures(int width, int height, dgx_bands_scan_t scan)
{
    start(width, height, scan);
    dgx_bander_t   bands;
    dgx_screen_t *whole = dgx_vscreen_init(width, height, 16, DgxScreenRGB);
    CHECK(dgx_bander_init(&bands, &way, width, height, 16, DgxScreenRGB));
    dgx_band_t band;
    CHECK(!dgx_bander_begin(&bands));
    CHECK(!dgx_bander_next(&bands, &band));
    static uint8_t changed[MOST * MOST];
    for (int f = 0; f < 300; ++f) {
        struct { int x, y, w, h; uint32_t color; } r[7];
        const int n = 1 + any(7);
        memset(changed, 0, sizeof(changed));
        for (int i = 0; i < n; ++i) {
            r[i].x = any(width + 40) - 20, r[i].y = any(height + 40) - 20, r[i].color = (uint32_t)any(65536);
            r[i].w = 1 + any(f % 3 ? 60 : width), r[i].h = 1 + any(f % 3 ? 60 : height);
            dgx_fill_rectangle(whole, r[i].x, r[i].y, r[i].w, r[i].h, r[i].color);
            dgx_bander_mark(&bands, r[i].x, r[i].y, r[i].w, r[i].h);
            for (int y = r[i].y < 0 ? 0 : r[i].y; y < r[i].y + r[i].h && y < height; ++y)
                for (int x = r[i].x < 0 ? 0 : r[i].x; x < r[i].x + r[i].w && x < width; ++x) changed[y * width + x] = 1;
        }
        m.sents = 0;
        if (!dgx_bander_begin(&bands)) continue; /* all of them past the edges */
        int last = -1;
        while (dgx_bander_next(&bands, &band)) {
            CHECK(band.scr->width == band.w && band.scr->height == band.h);
            /* the bands in the order of the scan */
            const int at = m.across ? band.x : band.y;
            CHECK(last < 0 || (scan.reversed ? at <= last : at >= last));
            last = at;
            until(m.t + any(400));
            dgx_vscreen_region_to_screen(band.scr, 0, 0, whole, band.x, band.y, band.w, band.h, 0);
            for (int y = band.y; y < band.y + band.h; ++y) memset(&changed[y * width + band.x], 0, (size_t)band.w);
        }
        CHECK(!dgx_bander_next(&bands, &band));
        CHECK(!memchr(changed, 1, (size_t)(width * height)));
        if (f % 5 == 0) {
            port_wait(&m, 0);
            CHECK(!memcmp(m.glass, ((dgx_vscreen_t *)whole)->v_array, (size_t)(width * height * 2)));
        }
    }
    /* one on the wire, one behind it, and the one just handed over; a piece that is laid waits for a buffer before it is handed over */
    CHECK(m.ways_most == DGX_BANDS_BUFFERS - m.lays);
    dgx_bander_free(&bands);
    CHECK(!m.ways);
    dgx_screen_destroy(&whole);
}

typedef struct {
    int frames, torn, untimed, twice; /* twice: a frame no scan has shown before the next came */
    double fps;
} run_t;

/* the whole screen, frame after frame; band_us a band, more or less by a fifth; `jump` tenths of it in every other hundred frames */
static run_t frames(dgx_bands_scan_t scan, int width, int height, int band_us, int jump, int part)
{
    start(width, height, scan);
    dgx_bander_t bands;
    CHECK(dgx_bander_init(&bands, &way, width, height, 16, DgxScreenRGB));
    run_t     run  = {.frames = 1000};
    int       seen = -1, first = 0;
    int       sooner = 0; /* times the last piece was reckoned to be out before it was: a frame taken to fit would then be late */
    for (int f = 0; f < run.frames; ++f) {
        if (part) dgx_bander_mark(&bands, any(width - part), any(height - part), part, part);
        else dgx_bander_mark(&bands, 0, 0, width, height);
        m.sents = 0;
        CHECK(dgx_bander_begin(&bands));
        const int64_t shows = bands.timed ? bands.scan_us : 0;
        dgx_band_t    band;
        while (dgx_bander_next(&bands, &band)) {
            int64_t us = (int64_t)band_us * band.w * band.h / (width * DGX_BANDS_ROWS);
            us         = us * (80 + any(41)) / 100;
            if (jump && f % 200 >= 100) us = us * jump / 10;
            until(m.t + us);
            sooner += m.ways && bands.out_us[DGX_BANDS_BUFFERS - 1] < m.wire_to;
        }
        sooner += bands.out_us[DGX_BANDS_BUFFERS - 1] < m.wire_to;
        int n = -1;
        if (torn(&n)) ++run.torn;
        else {
            run.twice += n == seen;
            CHECK(n >= seen);
            if (shows && n >= 0) CHECK(shows == scan.at_us + (int64_t)n * scan.period_us); /* the scan it said would show it */
            if (seen < 0) first = n;
            seen = n;
        }
    }
    CHECK(!sooner);
    run.untimed = (int)bands.untimed;
    run.fps     = run.frames * 1e6 / ((double)(seen - first + 1) * scan.period_us);
    dgx_bander_free(&bands);
    return run;
}

typedef enum { EVEN, UNEVEN, BURSTS, PARTS, LOADS } load_t;
typedef struct {
    int     late, torn, untimed;
    int     off; /* steps of the movement that differ from the time between their frames by more than 1 ms */
    int jerk_us; /* how much a step differs from the one before, in the mean */
} pace_t;

/*
 * A movement: each frame is drawn for some time, and seen by some scan. It
 * is even when as much time lies between two of them drawn as shown. `told`:
 * the time is that of dgx_bander_shown_us(), and not the clock.
 */
static pace_t pace(dgx_bands_scan_t scan, load_t load, int band_us, bool told)
{
    start(466, 466, scan);
    dgx_bander_t bands;
    CHECK(dgx_bander_init(&bands, &way, 466, 466, 16, DgxScreenRGB));
    pace_t  p      = {0};
    int64_t before = 0, seen = 0, step = 0, jerk = 0;
    int     n;
    for (int f = 0; f < 1000; ++f) {
        const int64_t t = told ? dgx_bander_shown_us(&bands) : m.t;
        if (told) CHECK(dgx_bander_shown_us(&bands) == t && t >= before); /* the same until the frame begins, and never back */
        until(m.t + 200 + any(300)); /* the program moves its things */
        if (load == PARTS && f % 8) dgx_bander_mark(&bands, any(366), f % 366, 100, 100);
        else dgx_bander_mark(&bands, 0, 0, 466, 466);
        m.sents = 0;
        const bool planned = bands.planned;
        CHECK(dgx_bander_begin(&bands));
        if (planned && bands.timed) CHECK(bands.scan_us > bands.plan_us - scan.period_us / 2); /* held to its scan, also when it could go sooner */
        int us = band_us;
        if (load == UNEVEN) us = us / 3 + any(us * 2 / 3);
        if (load == BURSTS && f % 40 == 39) us *= 2;
        dgx_band_t band;
        while (dgx_bander_next(&bands, &band)) until(m.t + (int64_t)us * band.w * band.h / (466 * DGX_BANDS_ROWS) * (90 + any(21)) / 100);
        const bool whole = !torn(&n);
        p.torn += !whole;
        const int64_t shown = scan.at_us + (int64_t)n * scan.period_us;
        if (whole && f > 20) {
            if (seen) p.off += llabs((shown - seen) - (t - before)) > 1000;
            seen = shown;
        } else seen = 0;
        if (f > 20) jerk += llabs(t - before - step);
        step = t - before, before = t;
    }
    p.jerk_us = (int)(jerk / 979);
    p.late = (int)bands.late, p.untimed = (int)bands.untimed;
    dgx_bander_free(&bands);
    return p;
}

/*
 * Handing a piece over takes the program some time too. Frames that just fit
 * between two scans, or just do not, are where it shows: one taken to fit by
 * its drawing alone comes too late to its last bands.
 */
static int handing_over(dgx_bands_scan_t scan, int band_us, int send_us)
{
    start(466, 466, scan);
    m.send_takes_us = send_us;
    dgx_bander_t bands;
    CHECK(dgx_bander_init(&bands, &way, 466, 466, 16, DgxScreenRGB));
    int bad = 0;
    for (int f = 0; f < 300; ++f) {
        dgx_bander_mark(&bands, 0, 0, 466, 466);
        m.sents = 0;
        CHECK(dgx_bander_begin(&bands));
        dgx_band_t band;
        while (dgx_bander_next(&bands, &band)) until(m.t + (int64_t)band_us * band.h / DGX_BANDS_ROWS);
        int n;
        if (f) bad += torn(&n); /* what the first one costs is not known before */
    }
    CHECK(!bands.untimed);
    /* two frames in three scans, and not each in two */
    if (band_us == 700 && send_us <= 80) CHECK(m.t - 1000000 < 300 * 26000);
    dgx_bander_free(&bands);
    return bad;
}

/* the pieces one band is cut into: marks of one row as pairs of x and w, the lefts and rights expected in any order */
static void spans(const int (*marks)[2], int n, const int (*expected)[2], int pieces)
{
    start(480, 480, (dgx_bands_scan_t){0});
    dgx_bander_t bands;
    dgx_band_t  band;
    CHECK(dgx_bander_init(&bands, &way, 480, 480, 16, DgxScreenRGB));
    for (int i = 0; i < n; ++i) dgx_bander_mark(&bands, marks[i][0], 37, marks[i][1], 1);
    int got = 0;
    CHECK(dgx_bander_begin(&bands));
    while (dgx_bander_next(&bands, &band)) {
        bool found = false;
        for (int i = 0; i < pieces; ++i) found |= expected[i][0] == band.x && expected[i][1] == band.x + band.w - 1;
        CHECK(found && band.y == 32 && band.h == 16);
        ++got;
    }
    CHECK(got == pieces);
    CHECK(!dgx_bander_begin(&bands));
    dgx_bander_free(&bands);
}
#define SPANS(marks, expected) spans(marks, (int)(sizeof(marks) / sizeof(marks[0])), expected, (int)(sizeof(expected) / sizeof(expected[0])))

static void all_spans(void)
{
    /* to whole pairs of columns, and cut at the edges */
    SPANS(((const int[][2]){{7, 1}}), ((const int[][2]){{6, 7}}));
    SPANS(((const int[][2]){{-5, 8}, {479, 9}}), ((const int[][2]){{0, 3}, {478, 479}}));
    /* 46 columns between them make one, 48 make two, whichever comes first; a third between them makes one of all */
    SPANS(((const int[][2]){{0, 10}, {56, 10}}), ((const int[][2]){{0, 65}}));
    SPANS(((const int[][2]){{56, 10}, {0, 10}}), ((const int[][2]){{0, 65}}));
    SPANS(((const int[][2]){{0, 10}, {58, 10}}), ((const int[][2]){{0, 9}, {58, 67}}));
    SPANS(((const int[][2]){{58, 10}, {0, 10}}), ((const int[][2]){{0, 9}, {58, 67}}));
    SPANS(((const int[][2]){{0, 10}, {80, 10}, {40, 10}}), ((const int[][2]){{0, 89}}));
    /* the fifth joins the one that grows least, a narrow one near by and not the first */
    SPANS(((const int[][2]){{0, 4}, {100, 4}, {200, 4}, {400, 4}, {300, 4}}), ((const int[][2]){{0, 3}, {100, 103}, {200, 303}, {400, 403}}));
}

/*
 * The wire is a little faster than the port says, and the scan is unknown for
 * a while: pieces go one behind another, and what the reckoning is wrong by
 * must not add up. Once the scan is known the frames keep to it.
 */
static void scan_comes_late(dgx_bands_scan_t scan)
{
    start(466, 466, scan);
    m.scans = false, m.sooner_us = 15;
    dgx_bander_t bands;
    CHECK(dgx_bander_init(&bands, &way, 466, 466, 16, DgxScreenRGB));
    int torn_late = 0;
    for (int f = 0; f < 400; ++f) {
        if (f == 300) m.scans = true;
        dgx_bander_mark(&bands, 0, 0, 466, 466);
        m.sents = 0;
        CHECK(dgx_bander_begin(&bands));
        /* the first frame known to the scan comes behind the last one that was not */
        if (f > 301) CHECK(bands.timed);
        dgx_band_t band;
        while (dgx_bander_next(&bands, &band)) until(m.t + 300);
        int n = -1;
        if (f > 301) torn_late += torn(&n);
    }
    CHECK(!torn_late);
    dgx_bander_free(&bands);
}

/* ---- a display with no way of its own ---- */

/* one behind a bus that sends the pixels of a buffer while the program goes on: they are read as late as can be */
static struct {
    dgx_bus_protocols_t bus;
    bool                in_place;
    int                 left, right, top, bottom;
    const uint8_t      *way; /* the pixels on their way */
    uint32_t            bytes;
    int                 ends; /* of batches */
    uint8_t             room[64];
} b;

static void bus_sync(dgx_bus_protocols_t *bus)
{
    if (!b.way) return;
    const size_t row = (size_t)(b.right - b.left + 1) * 2u;
    CHECK(b.bytes == row * (size_t)(b.bottom - b.top + 1));
    for (int y = b.top; y <= b.bottom; ++y) memcpy(&m.glass[y * m.width + b.left], b.way + (size_t)(y - b.top) * row, row);
    b.way = NULL;
}

static bool bus_from(dgx_bus_protocols_t *bus, const void *pixels)
{
    return b.in_place;
}

static void any_wait(dgx_screen_t *scr)
{
    bus_sync(&b.bus);
}

static void any_area(dgx_screen_t *scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    CHECK(!b.way && scr->in_progress > 0);
    b.left = left, b.right = right, b.top = top, b.bottom = bottom;
}

static void any_write(dgx_screen_t *scr, uint8_t *data, uint32_t lenbits)
{
    CHECK(!b.way);
    b.way = data, b.bytes = lenbits / 8u;
}

static void any_update(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    ++b.ends;
}

/* random rectangles and a layer over them: on the glass of the bus, or in a virtual screen the pieces are copied into */
static void any_screen(bool behind_bus)
{
    enum { W = 121, H = 77 }; /* odd sides, and a last band of 13 rows */
    start(W, H, (dgx_bands_scan_t){0});
    memset(&b, 0, sizeof(b));
    dgx_screen_with_bus_t display = {0};
    dgx_screen_t         *memory_of = dgx_vscreen_init(W, H, 16, DgxScreenRGB), *scr = memory_of;
    if (behind_bus) {
        b.in_place = true;
        b.bus      = (dgx_bus_protocols_t){.buffer = b.room, .buffer_len = sizeof(b.room), .sync_write = bus_sync, .sends_from = bus_from};
        display.bus = &b.bus;
        scr         = &display.scr;
        *scr        = (dgx_screen_t){.screen_subtype = DgxPhysicalScreenWithBus, .width = W, .height = H, .color_bits = 16, .set_area = any_area,
                                     .write_area = any_write, .wait = any_wait};
        dgx_screen_dirty_clear(scr);
    }
    scr->update_screen = any_update;
    dgx_screen_t *whole = dgx_vscreen_init(W, H, 16, DgxScreenRGB), *layer = dgx_vscreen_init(60, 40, 8, DgxScreenRGB);
    uint16_t      lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)any(65536);

    dgx_screen_t *gray = dgx_vscreen_init(16, 16, 8, DgxScreenRGB);
    CHECK(dgx_bands_start(NULL) == ESP_ERR_INVALID_ARG && dgx_bands_start(gray) == ESP_ERR_NOT_SUPPORTED);
    dgx_screen_destroy(&gray);
    CHECK(dgx_bands_mark(scr, 0, 0, 1, 1) == ESP_ERR_INVALID_STATE && !dgx_bands_begin(scr));
    CHECK(dgx_bands_start(scr) == ESP_OK && dgx_bands_start(scr) == ESP_OK);
    CHECK(scr->bands->bander.buffers == (behind_bus ? 2 : 1));
    dgx_bands_mark(scr, 0, 0, W, H);
    const uint8_t *glass = behind_bus ? (const uint8_t *)m.glass : ((dgx_vscreen_t *)memory_of)->v_array;
    dgx_band_t     band;
    int64_t        last_shown = 0;
    for (int f = 0; f < 300; ++f) {
        if (f) {
            const int x = any(W + 20) - 10, y = any(H + 20) - 10, w = 1 + any(60), h = 1 + any(60);
            dgx_fill_rectangle(whole, x, y, w, h, (uint32_t)any(65536));
            dgx_bands_mark(scr, x, y, w, h);
        }
        /* the layer is laid, drawn into, moved and taken away: none of it is marked */
        if (f % 50 == 10) CHECK(dgx_overlay_set(scr, layer, any(80) - 10, any(60) - 10, lut, (uint8_t)(f % 100 == 10 ? 255 : 128)) == ESP_OK);
        if (f % 50 > 10 && f % 3 == 0) dgx_fill_rectangle(layer, any(60), any(40), 1 + any(20), 1 + any(20), (uint32_t)any(4));
        if (f % 50 == 45) dgx_overlay_clear(scr);
        /* no scan is known: it is the clock */
        const int64_t shown = dgx_bands_shown_us(scr);
        CHECK(shown > 0 && shown >= last_shown);
        last_shown     = shown;
        const int ends = b.ends;
        if (dgx_bands_begin(scr)) {
            while (dgx_bands_next(scr, &band)) {
                CHECK(band.scr->color_bits == 16 && band.scr->width == band.w && band.scr->height == band.h);
                dgx_vscreen_region_to_screen(band.scr, 0, 0, whole, band.x, band.y, band.w, band.h, 0);
            }
            CHECK(b.ends == ends + 1 && scr->in_progress == 0); /* one batch */
        }
        dgx_screen_wait(scr);
        const dgx_bus_overlay_t *over = dgx_overlay_over(scr, 0, 0, W - 1, H - 1);
        int                      wrong = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const uint8_t *at   = glass + (y * W + x) * 2;
                uint16_t       want = (uint16_t)dgx_get_pixel(whole, x, y);
                if (over) want = dgx_overlay_pixel(over, x, y, want);
                wrong += (at[0] << 8 | at[1]) != want;
            }
        CHECK(!wrong);
    }
    /* left halfway: the batch ends all the same */
    dgx_bands_mark(scr, 0, 0, W, H);
    CHECK(dgx_bands_begin(scr) && dgx_bands_next(scr, &band) && dgx_bands_next(scr, &band) && scr->in_progress == 1);
    dgx_bands_stop(scr);
    CHECK(!scr->bands && scr->in_progress == 0 && !b.way);
    dgx_overlay_clear(scr);
    int x, y, w, h;
    dgx_overlay_take_dirty(scr, &x, &y, &w, &h); /* the record of the layer goes with the last of what it changed */
    dgx_screen_destroy(&layer);
    dgx_screen_destroy(&whole);
    CHECK(dgx_bands_start(memory_of) == ESP_OK); /* what is not given back goes with the screen */
    dgx_screen_destroy(&memory_of);
}

/* ---- a display with one frame buffer that is scanned all the time ---- */

/* the memory of the pieces is refused from the one numbered `refused` on; the linker puts this in place of malloc() */
static size_t piece_bytes;
static int    refused, given;
void         *__real_malloc(size_t size);
void         *__wrap_malloc(size_t size)
{
    return piece_bytes && size == piece_bytes && given++ >= refused ? NULL : __real_malloc(size);
}

static int held_up; /* the scan is behind its times: the bus lets a piece go later than they say */

static void scanned_left(void *context, const dgx_band_t *piece, int64_t at)
{
    CHECK(context == &m);
    if (at > m.t) until(at - m.scan.margin_us / 2 + (held_up ? any(100) : 0));
}

static bool rows_copied(dgx_bus_protocols_t *bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *rows, uint32_t pitch);

static bool copies_itself; /* the display copies a piece itself */
static int  start_us;      /* by a machine that takes so long to start, whatever the piece: the same of every pixel then */
static int  whole_from;    /* the frame from which on the whole screen changes after figures did; 0: never */

static void scanned_put(void *context, const dgx_band_t *piece, uint8_t *pixels)
{
    CHECK(context == &m);
    rows_copied(NULL, (uint16_t)piece->x, (uint16_t)piece->y, (uint16_t)piece->w, (uint16_t)piece->h, pixels, (uint32_t)piece->w * 2u);
    memset(pixels, 0x5a, (size_t)piece->w * (size_t)piece->h * 2u);
}

static const dgx_bands_scanned_t scanned = {.now = port_now, .scan = port_scan, .across = port_across, .left = scanned_left};
static const dgx_bands_scanned_t scanned_puts = {.now = port_now, .scan = port_scan, .across = port_across, .left = scanned_left,
                                                 .put = scanned_put, .copy_ps = 50000};
static const dgx_bands_scanned_t scanned_starts = {.now = port_now, .scan = port_scan, .across = port_across, .left = scanned_left,
                                                   .put = scanned_put, .copy_ps = 20000, .copy_us = 45};

/*
 * A display that copies past the processor: a piece waits there for those
 * before it and for the scan, and the clock of the program goes on
 * meanwhile. Its pixels are read when the copy ends, by until().
 */
static bool     copies_in_turn;
static int64_t  turn_from, turn_to;
static uint32_t turn_us[8];
static int      turns, told;

static void scanned_hand(void *context, const dgx_band_t *piece, uint8_t *pixels, int64_t at)
{
    CHECK(context == &m && turns - told < DGX_BANDS_BUFFERS);
    int64_t from = m.t > turn_to ? m.t : turn_to;
    if (at > from) from = at - m.scan.margin_us / 2 + (held_up ? any(100) : 0);
    if (from < turn_to) from = turn_to;
    turn_from          = from;
    turn_us[turns % 8] = (uint32_t)(start_us + piece->w * piece->h * 17 / 1000 * (90 + any(21)) / 100);
    turn_to            = from + turn_us[turns++ % 8];
    m.way[m.ways++]    = (way_t){pixels, piece->x, piece->y, piece->w, piece->h, turn_to};
    CHECK(m.sents < 4 * BANDS);
    m.sent[m.sents++] = m.across ? (sent_t){piece->x, piece->w, turn_from, turn_to} : (sent_t){piece->y, piece->h, turn_from, turn_to};
    until(m.t + 10);
}

static uint32_t scanned_copied(void *context)
{
    CHECK(context == &m && told < turns);
    const int still = turns - told - 1; /* on their way when this one is not */
    while (m.ways > still)
        until(m.way[0].to);
    return turn_us[told++ % 8];
}

static const dgx_bands_scanned_t scanned_turns = {.now     = port_now,
                                                  .scan    = port_scan,
                                                  .across  = port_across,
                                                  .left    = scanned_left,
                                                  .put     = scanned_put,
                                                  .hand    = scanned_hand,
                                                  .copied  = scanned_copied,
                                                  .copy_ps = 20000,
                                                  .copy_us = 45};

static void scanned_way(dgx_screen_t *scr, struct dgx_bands_way_t *way)
{
    way->scanned = copies_in_turn ? &scanned_turns : start_us ? &scanned_starts : copies_itself ? &scanned_puts : &scanned;
    way->context = &m;
}
static const dgx_screen_control_t scanned_control = {.bands = scanned_way};

/* the program copies the rows itself, and the clock goes on meanwhile */
static bool rows_copied(dgx_bus_protocols_t *bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *rows, uint32_t pitch)
{
    const int64_t from = m.t;
    CHECK(left + width <= m.width && top + height <= m.height);
    for (int y = 0; y < height; ++y) memcpy(&m.glass[(top + y) * m.width + left], rows + (size_t)y * pitch, (size_t)width * 2u);
    /* what the scan has read last is in the cache, and written there in a sixth of the time */
    const int last = m.across ? (m.scan.reversed ? left : left + width - 1) : (m.scan.reversed ? top : top + height - 1);
    int       n    = (int)((m.t - m.scan.at_us) / m.scan.period_us) + 1;
    while (leaves(n, last) > m.t) --n;
    const int ns = m.t - leaves(n, last) < m.scan.near_us ? m.ns_per_byte / 3 : 2 * m.ns_per_byte;
    if (start_us) until(m.t + start_us + (int64_t)width * height * 17 / 1000);
    else until(m.t + 5 + (int64_t)width * height * ns / 1000 * (90 + any(21)) / 100);
    CHECK(m.sents < 4 * BANDS);
    m.sent[m.sents++] = m.across ? (sent_t){left, width, from, m.t} : (sent_t){top, height, from, m.t};
    return true;
}

static int dear_every, dear; /* every so many frames one costs `dear` times as much, as a window that opens */
static int piece_us;         /* what drawing a piece costs beside its pixels, however few they are */

/* figures that move, or the whole screen: the picture is right, and no scan shows a part of a frame */
static run_t behind_scan(dgx_bands_scan_t scan, int width, int height, int band_us, int part)
{
    start(width, height, scan);
    memset(&b, 0, sizeof(b));
    m.ns_per_byte = 28;
    b.bus         = (dgx_bus_protocols_t){.buffer = b.room, .buffer_len = sizeof(b.room), .sync_write = bus_sync, .write_rows = rows_copied};
    dgx_screen_with_bus_t display = {.bus = &b.bus};
    dgx_screen_t         *scr = &display.scr, *whole = dgx_vscreen_init(width, height, 16, DgxScreenRGB);
    *scr = (dgx_screen_t){.screen_subtype = DgxPhysicalScreenWithBus, .width = width, .height = height, .color_bits = 16, .set_area = any_area,
                          .write_area = any_write, .wait = any_wait, .update_screen = any_update, .control = &scanned_control};
    dgx_screen_dirty_clear(scr);
    turn_from = turn_to = 0, turns = told = 0;
    CHECK(dgx_bands_start(scr) == ESP_OK && scr->bands->bander.buffers == (refused ? refused : copies_in_turn ? DGX_BANDS_BUFFERS : 1));
    run_t     run  = {.frames = 600};
    int       last = -1;
    int64_t   from = 0;
    for (int f = 0; f < run.frames; ++f) {
        if (f == 20) from = m.t;
        const bool all = !part || !f || (whole_from && f >= whole_from);
        if (all) {
            dgx_fill_rectangle(whole, 0, 0, width, height, (uint32_t)any(65536));
            dgx_bands_mark(scr, 0, 0, width, height);
        }
        for (int i = 0; !all && i < 2; ++i) {
            const int x = any(width - part), y = any(height - part);
            dgx_fill_rectangle(whole, x, y, part, part, (uint32_t)any(65536));
            dgx_bands_mark(scr, x, y, part, part);
        }
        m.sents = 0;
        CHECK(dgx_bands_begin(scr));
        dgx_band_t band;
        while (dgx_bands_next(scr, &band)) {
            until(m.t + piece_us +
                  (int64_t)band_us * (dear_every && f % dear_every == dear_every - 1 ? dear : 1) * band.w * band.h /
                      ((m.across ? height : width) * DGX_BANDS_ROWS) * (90 + any(21)) / 100);
            dgx_vscreen_region_to_screen(band.scr, 0, 0, whole, band.x, band.y, band.w, band.h, 0);
        }
        CHECK(scr->in_progress == 0 && !scr->bands->holds && !m.ways); /* all of it is in the frame buffer */
        CHECK(!memcmp(m.glass, ((dgx_vscreen_t *)whole)->v_array, (size_t)(width * height * 2)));
        int shown = -1;
        if (f > 1) {
            if (torn(&shown)) ++run.torn;
            else if (shown == last) ++run.twice;
        }
        last = shown;
    }
    run.untimed = (int)scr->bands->bander.untimed;
    run.fps     = (run.frames - 20) * 1e6 / (double)(m.t - from);
    /* left halfway: the piece that was drawn is copied, the one given out is not */
    m.sents = 0;
    dgx_bands_mark(scr, 0, 0, width, height);
    dgx_band_t band;
    CHECK(dgx_bands_begin(scr) && dgx_bands_next(scr, &band) && dgx_bands_next(scr, &band));
    dgx_bands_stop(scr);
    CHECK(m.sents == 1 && scr->in_progress == 0);
    dgx_screen_destroy(&whole);
    return run;
}

/* pieces the clip of the screen cuts go past the queue, those inside it through it: the picture is right in both, and as it was outside */
static void clipped_in_turn(dgx_bands_scan_t scan, int width, int height)
{
    start(width, height, scan);
    memset(&b, 0, sizeof(b));
    b.bus = (dgx_bus_protocols_t){.buffer = b.room, .buffer_len = sizeof(b.room), .sync_write = bus_sync, .write_rows = rows_copied};
    dgx_screen_with_bus_t display = {.bus = &b.bus};
    dgx_screen_t         *scr     = &display.scr;
    *scr                          = (dgx_screen_t){.screen_subtype = DgxPhysicalScreenWithBus,
                                                   .width          = width,
                                                   .height         = height,
                                                   .color_bits     = 16,
                                                   .set_area       = any_area,
                                                   .write_area     = any_write,
                                                   .wait           = any_wait,
                                                   .update_screen  = any_update,
                                                   .control        = &scanned_control};
    dgx_screen_dirty_clear(scr);
    turn_from = turn_to = 0, turns = told = 0;
    CHECK(dgx_bands_start(scr) == ESP_OK);
    const int left = 100, top = 200, right = width - 90, bottom = height - 170;
    dgx_screen_clip(scr, left, top, right - left, bottom - top);
    for (int f = 1; f <= 20; ++f) {
        m.sents = 0;
        dgx_bands_mark(scr, 0, 0, width, height);
        dgx_bands_mark(scr, 150, 250, 40, 40);
        CHECK(dgx_bands_begin(scr));
        dgx_band_t band;
        while (dgx_bands_next(scr, &band)) {
            until(m.t + 60);
            for (int y = 0; y < band.h; ++y)
                for (int x = 0; x < band.w; ++x)
                    dgx_set_pixel(band.scr, x, y, (uint32_t)((band.x + x) * 7 + (band.y + y) * 13 + f) & 0xffffu);
        }
        CHECK(!m.ways);
        int wrong = 0;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const uint8_t *at     = (const uint8_t *)&m.glass[y * width + x];
                const bool     inside = x >= left && x < right && y >= top && y < bottom;
                wrong += (at[0] << 8 | at[1]) != (inside ? ((x * 7 + y * 13 + f) & 0xffff) : 0);
            }
        CHECK(!wrong);
        /* a part of the screen that lies inside goes through the queue */
        const int through = turns;
        dgx_bands_mark(scr, 150, 250, 40, 40);
        m.sents = 0;
        CHECK(dgx_bands_begin(scr));
        while (dgx_bands_next(scr, &band)) {
            for (int y = 0; y < band.h; ++y)
                for (int x = 0; x < band.w; ++x)
                    dgx_set_pixel(band.scr, x, y, (uint32_t)((band.x + x) * 7 + (band.y + y) * 13 + f) & 0xffffu);
        }
        CHECK(turns > through);
    }
    dgx_bands_stop(scr);
}

/* a display with a queue goes with the buffers there are, and with one the program copies: the picture is right and whole */
static void short_of_memory(dgx_bands_scan_t scan)
{
    piece_bytes = 1280u * DGX_BANDS_ROWS * 2u;
    for (refused = 1; refused <= 2; ++refused) {
        given              = 0;
        const run_t turned = behind_scan(scan, 1280, 530, 140, 0);
        /* with one buffer the first frame, whose cost is not known, is taken for one that does not fit */
        CHECK(!turned.torn && turned.untimed <= (refused == 1) && turned.fps > (refused == 1 ? 29 : 50));
    }
    given = refused = 0;
    start(1280, 530, scan);
    dgx_screen_t none = {.width = 1280, .height = 530, .color_bits = 16, .control = &scanned_control};
    CHECK(dgx_bands_start(&none) == ESP_ERR_NO_MEM && !none.bands);
    piece_bytes = 0;
}

int main(void)
{
    /* the 466x466 AMOLED, its scan from the last row; the same from the first; an RGB panel that takes its first 20 rows ahead of the pause */
    const dgx_bands_scan_t amoled = {.at_us = 990000, .period_us = 16690, .pause_us = 551, .margin_us = 277, .reversed = true};
    const dgx_bands_scan_t plain  = {.at_us = 990000, .period_us = 16690, .pause_us = 551, .margin_us = 277};
    const dgx_bands_scan_t rgb    = {.at_us = 990000, .period_us = 16512, .pause_us = 1092, .margin_us = 350, .pause_row = 20};
    const dgx_bands_scan_t none   = {0};

    dgx_bander_t bands;
    CHECK(!dgx_bander_init(&bands, &way, 465, 466, 16, DgxScreenRGB));
    CHECK(!dgx_bander_init(&bands, &way, 466, 0, 16, DgxScreenRGB));

    all_spans();
    scan_comes_late(amoled);
    scan_comes_late(plain);
    pictures(466, 466, amoled);
    pictures(480, 480, rgb);
    pictures(280, 456, none);

    columns = true;
    pictures(466, 466, amoled);
    pictures(456, 280, plain);
    scan_comes_late(amoled);
    laid = true;
    pictures(456, 280, plain);
    scan_comes_late(amoled);
    columns = false;
    pictures(466, 466, amoled);
    laid = false;
    any_screen(true);
    any_screen(false);

    /* a frame of up to 0.5 ms a band goes into every scan, and the time told is that of its scan */
    for (int l = 0; l < LOADS; ++l)
        for (int us = 300; us <= 600; us += 100) {
            if (l == BURSTS && us > 300) continue; /* the bursts are of twice as much */
            const pace_t even = pace(l & 1 ? plain : amoled, (load_t)l, us, true);
            CHECK(!even.torn && !even.untimed && even.late <= 1 && (us == 600 || (!even.off && even.jerk_us < 20)));
        }
    /* of 0.6 ms some are seen for two scans: the steps stay nearly alike, and no less so than by the clock */
    const pace_t told = pace(amoled, EVEN, 600, true), clock = pace(amoled, EVEN, 600, false);
    CHECK(told.jerk_us < 2000 && told.jerk_us < clock.jerk_us);
    /* the movement of one drawn by the clock is not even, or this test sees nothing */
    CHECK(clock.off > 500 && pace(amoled, PARTS, 300, false).off > 100);
    int bad = 0;
    for (int us = 300; us <= 800; us += 10)
        for (int send = 0; send <= 120; send += 40) bad += handing_over(us % 20 ? amoled : plain, us, send);
    CHECK(!bad);

    for (int p = 0; p < 4; ++p) {
        const dgx_bands_scan_t scan = p == 0 || p == 3 ? amoled : p == 1 ? plain : rgb;
        const int              side = p == 2 ? 480 : 466;
        columns = p == 3;
        static const int cost[]     = {30, 100, 300, 450, 700, 850, 1050, 1400};
        for (int c = 0; c < 8; ++c) {
            const run_t even = frames(scan, side, side, cost[c], 0, 0), jumps = frames(scan, side, side, cost[c], 16, 0), part = frames(scan, side, side, cost[c], 0, 100);
            /* 30 bands of 0.45 ms go into a scan, and of 1.05 ms into two; those of 1.4 ms do not, and nothing helps them */
            if (cost[c] <= 450) CHECK(!even.torn && !even.untimed && !even.twice && even.fps > 59.5 && !jumps.torn && !jumps.untimed);
            /* the first frame may tear: what its bands cost is not known before they are drawn */
            if (cost[c] == 700) CHECK(even.torn <= 1 && !even.untimed && even.fps > 38);
            if (cost[c] == 850) CHECK(even.torn <= 100 && even.fps > 29);
            if (cost[c] == 1050 && p != 2) CHECK(even.torn <= 5 && !even.untimed && even.fps > 29);
            if (cost[c] == 1400) CHECK(even.untimed > 990 && even.torn > 990);
            CHECK(!part.torn && !part.untimed && part.fps > 59.5);
        }
    }

    /*
     * A panel of 320x480 at 40 MHz, 0.53 ms a band on the wire, whichever way
     * it is turned. A whole frame takes nearly a scan to send: some scans show
     * the one before again.
     */
    wire_ns = 50;
    for (int lies = 0; lies < 4; ++lies) {
        const dgx_bands_scan_t ips = {.at_us = 990000, .period_us = 16669, .pause_us = 500, .margin_us = 270, .reversed = lies & 1};
        columns = laid = lies >> 1;
        const int width = columns ? 480 : 320, height = columns ? 320 : 480;
        for (int us = 100; us <= 400; us += 150) {
            const run_t all = frames(ips, width, height, columns ? us * 480 / 320 : us, 0, 0), part = frames(ips, width, height, us, 0, 100);
            CHECK(all.torn <= 1 && !all.untimed && all.fps > 50);
            CHECK(!part.torn && !part.untimed && part.fps > 59.5);
        }
    }
    /* one of 320x480 on its side, laid by the program: the third piece is drawn while the first waits for the scan, and a frame at the edge fits */
    const dgx_bands_scan_t edge = {.at_us = 990000, .period_us = 16650, .pause_us = 2700, .margin_us = 232};
    const run_t            full = frames(edge, 480, 320, 1240, 0, 0);
    CHECK(full.torn <= 1 && !full.untimed && full.fps > 30);
    columns = laid = false, wire_ns = 26;

    /* the same RGB panel by itself, turned upside down and on its sides, and one of 800x480 whose first rows are more */
    dgx_bands_scan_t panel = rgb, wide = {.at_us = 990000, .period_us = 16800, .pause_us = 1400, .margin_us = 380, .pause_row = 40};
    panel.margin_us = 380;
    for (int lies = 0; lies < 8; ++lies) {
        columns        = lies & 1;
        panel.reversed = wide.reversed = lies >> 1 & 1;
        held_up        = lies >> 2;
        copies_itself           = (lies ^ lies >> 1) & 1;
        for (int us = 0; us <= 300; us += 100) {
            const run_t figures = behind_scan(panel, 480, 480, us, 100), all = behind_scan(panel, 480, 480, us, 0);
            CHECK(!figures.torn && !figures.untimed && !figures.twice && figures.fps > 60);
            CHECK(!all.torn && !all.untimed && !all.twice && all.fps > 30);
        }
        panel.near_us = 1100;
        for (int us = 350; us <= 550; us += 50) {
            const run_t all = behind_scan(panel, 480, 480, us, 0);
            /* a band of up to 0.45 ms goes right behind the scan, every time; one of 0.55 ms takes two scans */
            CHECK(!all.torn && !all.untimed && all.fps > (us <= 450 ? 60 : 30));
        }
        panel.near_us = 0;
        const run_t figures = behind_scan(wide, columns ? 480 : 800, columns ? 800 : 480, 200, 100);
        /* what the first frame takes is not known yet, and it is taken for one that does not fit */
        CHECK(!figures.torn && figures.untimed <= 1 && figures.fps > 59);
    }
    /*
     * A DSI display whose pieces a DMA copies: figures of 40x40 cost it more
     * by the pixel than the whole screen does, and the frame of the whole
     * screen that follows them goes behind the scan all the same.
     */
    const dgx_bands_scan_t dsi = {.at_us = 990000, .period_us = 16400, .pause_us = 2960, .margin_us = 250, .pause_row = 6};
    columns = false, held_up = 0, start_us = 45, whole_from = 100;
    for (int us = 0; us <= 300; us += 50) {
        const run_t both = behind_scan(dsi, 480, 800, us, 40);
        CHECK(!both.torn && !both.untimed && both.fps > 30);
    }
    /*
     * The same with a queue, on a panel of 800x1280 turned on its side, a part of
     * it 530 high or all of the screen: drawing goes on while a piece is copied,
     * and a frame takes the longer of the two and not both.
     */
    const dgx_bands_scan_t tall = {.at_us = 990000, .period_us = 16680, .pause_us = 700, .margin_us = 230, .pause_row = 6};
    columns = true, whole_from = 0;
    const run_t alone  = behind_scan(tall, 1280, 530, 140, 0);
    copies_in_turn     = true;
    const run_t turned = behind_scan(tall, 1280, 530, 140, 0), all = behind_scan(tall, 1280, 800, 140, 0);
    CHECK(!alone.torn && alone.fps < 31);
    CHECK(!turned.torn && !turned.untimed && !turned.twice && turned.fps > 59.5);
    CHECK(!all.torn && !all.untimed && all.fps > 44);
    clipped_in_turn(tall, 1280, 800);
    short_of_memory(tall);
    /*
     * Small figures cost more by the pixel to draw than the whole screen that
     * follows them. The first of its frames is given the most time there is,
     * and those after it go by what it took.
     */
    whole_from = 100;
    for (piece_us = 40; piece_us <= 160; piece_us += 40) {
        const run_t both = behind_scan(tall, 1280, 800, 280 - piece_us, 60);
        CHECK(!both.torn && !both.untimed && both.fps > 30);
    }
    piece_us = 0, whole_from = 0;
    /* a frame that costs five times as much, too much for any scan, now and then: it tears, and those after it do not */
    dear_every = 60, dear = 5;
    for (int us = 100; us <= 200; us += 50) {
        const run_t some = behind_scan(tall, 1280, 530, us, 0);
        CHECK(some.torn <= some.frames / dear_every && !some.untimed && some.fps > 50);
    }
    dear_every = 0;
    /* the same of copying: a piece of a figure takes three times as much by the pixel, and that is forgotten with the first frame of them all */
    start_us           = 110;
    const run_t costly = behind_scan(tall, 1280, 800, 140, 100);
    CHECK(costly.torn <= 1 && costly.untimed <= 1 && costly.fps > 30);
    start_us = 45, whole_from = 0;
    columns = false;
    for (held_up = 0; held_up < 2; ++held_up) {
        const run_t light = behind_scan(dsi, 480, 800, 250, 0), heavy = behind_scan(dsi, 480, 800, 450, 0);
        CHECK(!light.torn && !light.untimed && !light.twice && light.fps > 60);
        CHECK(!heavy.torn && !heavy.untimed && heavy.fps > 30);
    }
    clipped_in_turn(dsi, 480, 800);
    CHECK_DONE();
}

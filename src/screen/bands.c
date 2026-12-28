/*
 * bands.c
 *
 *  A picture sent by bands of rows, drawn in small buffers: see
 *  dgx_bands_priv.h. The idea of the bands, their height, and the way
 *  changed columns are gathered into a few spans are those of the Halo engine
 *  of PopkaStudio (github.com/PopaSpinka/PopkaStudio).
 *
 *  A frame is seen whole when one scan of the panel shows all of it and the
 *  scan before shows none of it. So every piece goes out after the scan
 *  before has left its rows, and is out before the scan that shows the frame
 *  comes to them. That scan is chosen once a frame, by what drawing each
 *  band has cost before and by what the wire takes.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_bands_priv.h"

#include <stdlib.h>
#include <string.h>

#include "dgx_overlay.h"
#include "dgx_vscreen.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#else
#include <time.h>
#endif

#include "../dgx_clip_priv.h"
#include "../dgx_hot_priv.h"
#include "../vscreen/dgx_halves_priv.h"
#include "../vscreen/dgx_overlay_priv.h"

static const char TAG[] = "DGX BANDS";

/* what a band is taken to cost before it has been drawn once */
#define DGX_BANDS_FIRST_US 300u
/* scans looked at for a frame: with no time in any of them the frame is longer than the time between two scans, and a later one is no better */
#define DGX_BANDS_SCANS 4
/* no band is taken to cost more, so that its product with the pixels of the widest band stays within 32 bits */
#define DGX_BANDS_COST_MOST 100000u
#define DGX_BANDS_WIDEST    2048
/* a wait for a buffer no longer than this has found one free: it is the time of the call itself */
#define DGX_BANDS_NO_WAIT_US 50
/* a frame seen so many scans later than expected, or more, begins a new movement */
#define DGX_BANDS_PAUSE 3

/* the screen as it lies now; seen along its bands, one whose bands are columns has its sides swapped */
static void dgx_bands_lay(dgx_bander_t *bands, int width, int height)
{
    bands->across = bands->port->across && bands->port->across(bands->context);
    bands->lays   = bands->port->lays && bands->port->lays(bands->context);
    bands->width  = bands->across ? height : width;
    bands->height = bands->across ? width : height;
    bands->count  = (bands->height + DGX_BANDS_ROWS - 1) / DGX_BANDS_ROWS;
    bands->at     = bands->count;
}

bool dgx_bander_init(dgx_bander_t *bands, const dgx_bands_way_t *way, int width, int height, uint8_t color_bits, dgx_color_order_t cbo)
{
    memset(bands, 0, sizeof(*bands));
    const int longest = width > height ? width : height;
    if (width <= 0 || height <= 0 || longest > DGX_BANDS_WIDEST || ((width | height) & (way->step - 1))) return false;
    bands->port    = way->port;
    bands->context = way->context;
    bands->step    = way->step;
    bands->buffers = way->buffers;
    dgx_bands_lay(bands, width, height);
    /* as many as the screen has either way up */
    bands->rows = (longest + DGX_BANDS_ROWS - 1) / DGX_BANDS_ROWS;
    bands->row  = (dgx_bands_row_t *)calloc((size_t)bands->rows, sizeof(dgx_bands_row_t));
    bool made   = bands->row != NULL;
    for (int i = 0; made && i < bands->buffers; ++i) {
        bands->buffer[i] = way->buffer[i];
        bands->screen[i] = dgx_vscreen_from_array(way->buffer[i], bands->width, DGX_BANDS_ROWS, color_bits, cbo);
        made             = bands->screen[i] != NULL;
    }
    if (!made) dgx_bander_free(bands);
    return made;
}

/* the port hears of the end of a frame once, also when the program has left it before its last piece */
static void dgx_bands_close(dgx_bander_t *bands)
{
    if (bands->open && bands->port->frame) bands->port->frame(bands->context, false);
    bands->open = false;
}

void dgx_bander_free(dgx_bander_t *bands)
{
    dgx_bands_close(bands);
    if (bands->row) bands->port->wait(bands->context, 0);
    for (int i = 0; i < DGX_BANDS_BUFFERS; ++i)
        if (bands->screen[i]) dgx_screen_destroy(&bands->screen[i]);
    free(bands->row);
    bands->row = NULL;
}

void dgx_bander_resize(dgx_bander_t *bands, int width, int height)
{
    dgx_bands_close(bands);
    bands->port->wait(bands->context, 0);
    dgx_bands_lay(bands, width, height);
    bands->drawing = false;
    bands->asked = bands->planned = false;
    memset(bands->row, 0, sizeof(dgx_bands_row_t) * (size_t)bands->rows);
}

static bool dgx_bands_near(const dgx_bands_span_t *a, const dgx_bands_span_t *b)
{
    return a->left - b->right <= DGX_BANDS_NEAR && b->left - a->right <= DGX_BANDS_NEAR;
}

static dgx_bands_span_t dgx_bands_joined(const dgx_bands_span_t *a, const dgx_bands_span_t *b)
{
    return (dgx_bands_span_t){.left = a->left < b->left ? a->left : b->left, .right = a->right > b->right ? a->right : b->right};
}

/* a span joins those near it, and what they make together those near that; with no place left, the one that grows least by it */
static void dgx_bands_add(dgx_bands_row_t *row, dgx_bands_span_t span)
{
    for (;;) {
        int with = -1, least = 0;
        for (int i = 0; i < row->spans; ++i)
            if (dgx_bands_near(&row->span[i], &span)) {
                with = i;
                break;
            }
        if (with < 0) {
            if (row->spans < DGX_BANDS_SPANS) {
                row->span[row->spans++] = span;
                return;
            }
            for (int i = 0; i < row->spans; ++i) {
                const dgx_bands_span_t both = dgx_bands_joined(&row->span[i], &span);
                const int              more = (both.right - both.left) - (row->span[i].right - row->span[i].left);
                if (with < 0 || more < least) with = i, least = more;
            }
        }
        span            = dgx_bands_joined(&row->span[with], &span);
        row->span[with] = row->span[--row->spans];
    }
}

void dgx_bander_mark(dgx_bander_t *bands, int x, int y, int w, int h)
{
    if (w < 0) x += w, w = -w;
    if (h < 0) y += h, h = -h;
    if (bands->across) {
        const int x0 = x, w0 = w;
        x = y, y = x0, w = h, h = w0;
    }
    int right = x + w, bottom = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > bands->width) right = bands->width;
    if (bottom > bands->height) bottom = bands->height;
    if (x >= right || y >= bottom) return;
    /* a piece begins at a multiple of 4: the grain of a dither goes by the pixels of the piece, and stands still on the display so */
    const int              grid = bands->step > 4 ? bands->step : 4;
    const dgx_bands_span_t span = {.left = (int16_t)(x & ~(grid - 1)), .right = (int16_t)((right - 1) | (bands->step - 1))};
    for (int i = y / DGX_BANDS_ROWS; i <= (bottom - 1) / DGX_BANDS_ROWS; ++i)
        dgx_bands_add(&bands->row[i], span);
}

static int dgx_bands_rows(const dgx_bander_t *bands, int band)
{
    const int left = bands->height - band * DGX_BANDS_ROWS;
    return left < DGX_BANDS_ROWS ? left : DGX_BANDS_ROWS;
}

/* when the scan that starts at `start` comes to row r of the screen as the scan counts them */
DGX_HOT static int64_t dgx_bands_scan_at(const dgx_bander_t *bands, int64_t start, int r, bool paused)
{
    const dgx_bands_scan_t *scan = &bands->scan;
    return start + r * (scan->period_us - scan->pause_us) / bands->height + (paused ? scan->pause_us : 0);
}

/* when a piece of this band may start: the scan before the one of the frame has left its rows */
DGX_HOT static int64_t dgx_bands_opens(const dgx_bander_t *bands, int64_t start, int band)
{
    const dgx_bands_scan_t *scan = &bands->scan;
    const int               top = band * DGX_BANDS_ROWS, end = top + dgx_bands_rows(bands, band);
    const int               r = scan->reversed ? bands->height - top : end; /* the row after its last */
    return dgx_bands_scan_at(bands, start - scan->period_us, r, scan->pause_row && r > scan->pause_row) + scan->margin_us;
}

/* when it is to be out: the scan of the frame comes to its rows */
static int64_t dgx_bands_closes(const dgx_bander_t *bands, int64_t start, int band)
{
    const dgx_bands_scan_t *scan = &bands->scan;
    const int               top = band * DGX_BANDS_ROWS, end = top + dgx_bands_rows(bands, band);
    const int               r = scan->reversed ? bands->height - end : top;
    return dgx_bands_scan_at(bands, start, r, scan->pause_row && r >= scan->pause_row) - scan->margin_us;
}

/*
 * How the drawing is reckoned: with some time to spare, as it is, or at the
 * least it may be. More pixels than a band has had are taken to cost as many
 * times more, and small pieces cost more by the pixel than large ones: at the
 * least they cost what the few did. And one costly frame is remembered for a
 * dozen of cheap ones: at the least a band costs the lesser of the last two.
 */
typedef enum
{
    DGX_BANDS_AT_LEAST,
    DGX_BANDS_AS_KEPT,
    DGX_BANDS_SPARE
} dgx_bands_guess_t;

/* what w pixels of 16 rows, or of the last ones, will cost to draw; to spare: a sixteenth more */
static uint32_t dgx_bands_cost(const dgx_bands_row_t *row, uint32_t px, dgx_bands_guess_t guess)
{
    if (!row->cost_px) return DGX_BANDS_FIRST_US;
    if (guess == DGX_BANDS_AT_LEAST) return row->lately_us[0] < row->lately_us[1] ? row->lately_us[0] : row->lately_us[1];
    uint32_t us = row->cost_us;
    if (px > row->cost_px) us = us * px / row->cost_px;
    if (us > DGX_BANDS_COST_MOST) us = DGX_BANDS_COST_MOST;
    return guess == DGX_BANDS_SPARE ? us + us / 16u : us;
}

/*
 * Whether all of the frame goes out in time for the scan that starts at
 * `start`: the drawing and the wire gone through from now on. Drawing waits
 * for a buffer: with three of them the last two pieces may still be on their
 * way, with one none may. Laying a piece takes one buffer more, after it is
 * drawn.
 * `was`: of a frame like the last one, and not of what is marked.
 */
static bool dgx_bands_in_time(const dgx_bander_t *bands, int64_t now, int64_t start, bool was, dgx_bands_guess_t guess)
{
    int64_t out[DGX_BANDS_BUFFERS];
    memcpy(out, bands->out_us, sizeof(out));
    const int ahead = DGX_BANDS_BUFFERS - bands->buffers + bands->lays, last = DGX_BANDS_BUFFERS - 1;
    int64_t t = now;
    for (int step = 0; step < bands->count; ++step) {
        const int              band = bands->scan.reversed ? bands->count - 1 - step : step;
        const dgx_bands_row_t  *row  = &bands->row[band];
        const dgx_bands_span_t *span = was ? row->was : row->span;
        const int               spans = was ? row->were : row->spans;
        if (!spans) continue;
        const int h  = dgx_bands_rows(bands, band);
        uint32_t  px = 0;
        for (int i = 0; i < spans; ++i)
            px += (uint32_t)((span[i].right - span[i].left + 1) * h);
        const uint32_t cost  = dgx_bands_cost(row, px, guess);
        const int64_t  opens = dgx_bands_opens(bands, start, band), closes = dgx_bands_closes(bands, start, band);
        for (int i = 0; i < spans; ++i) {
            const int w = span[i].right - span[i].left + 1;
            /* a piece that is laid is drawn before that wait: only the laying comes after it */
            if (!bands->lays && t < out[ahead]) t = out[ahead];
            t += cost * (uint32_t)(w * h) / px;
            if (bands->lays && t < out[ahead] + bands->lay_us) t = out[ahead] + bands->lay_us;
            t += bands->over_us;
            int64_t at = t > out[last] ? t : out[last];
            if (at < opens) at = opens;
            at += bands->port->send_us(bands->context, w, h, at - opens + bands->scan.margin_us < bands->scan.near_us);
            if (at > closes) return false;
            memmove(out, out + 1, sizeof(out) - sizeof(out[0]));
            out[last] = at;
        }
    }
    return true;
}

/*
 * The scan for a frame begun at `now`: the first one still to come to the
 * last rows, not before `from`, that all of the frame can be out for. Where
 * only a guess at the drawing says there is none, it is the first one whose
 * time is all to come: no other leaves the frame more. False: there is none.
 */
static bool dgx_bands_find(const dgx_bander_t *bands, int64_t now, int64_t from, bool was, int64_t *found)
{
    const int32_t period = bands->scan.period_us;
    int64_t       start  = bands->scan.at_us;
    if (start + period <= now) start += (now - start) / period * period;
    while (start < from)
        start += period;
    /* with nothing to spare a frame may still be whole; one that keeps to no scan is not */
    for (int guess = DGX_BANDS_SPARE; guess >= DGX_BANDS_AS_KEPT; --guess)
        for (int i = 0; i < DGX_BANDS_SCANS; ++i)
            if (dgx_bands_in_time(bands, now, start + i * (int64_t)period, was, (dgx_bands_guess_t)guess)) {
                *found = start + i * (int64_t)period;
                return true;
            }
    while (dgx_bands_opens(bands, start, bands->scan.reversed ? bands->count - 1 : 0) < now)
        start += period;
    if (!dgx_bands_in_time(bands, now, start, was, DGX_BANDS_AT_LEAST)) return false;
    *found = start;
    return true;
}

static bool dgx_bands_scan_known(dgx_bander_t *bands)
{
    return bands->port->scan(bands->context, &bands->scan) && bands->scan.period_us > bands->scan.pause_us;
}

/*
 * The time told for the next frame, from when it will be seen. Told as it is,
 * a frame that is seen for two scans would be followed by a step twice as
 * long, and the eye takes that for a jerk. So the time goes on by the mean
 * step of the frames before, and is drawn to the real one by a quarter of
 * the difference. Where every scan has a frame of its own the two are the
 * same. After a pause it starts anew.
 */
static void dgx_bands_even(dgx_bander_t *bands, int64_t seen)
{
    const int32_t period = bands->scan.period_us;
    const int64_t off    = seen - (bands->even_us + bands->pace_us);
    bands->next_pace_us  = period;
    if (off <= DGX_BANDS_PAUSE * period && off >= -DGX_BANDS_PAUSE * period) {
        bands->next_pace_us = bands->pace_us + (int32_t)off / 32;
        if (bands->next_pace_us < period / 2) bands->next_pace_us = period / 2;
        seen -= off - off / 4;
    }
    if (seen > bands->told_us) bands->told_us = seen;
}

/*
 * The program draws a movement for the time told here, so the frame is to be
 * seen by the scan it is reckoned from and no sooner: dgx_bander_begin()
 * holds it to that. What the frame will change is not known yet; the last one
 * tells how much it may be.
 */
int64_t dgx_bander_shown_us(dgx_bander_t *bands)
{
    const int64_t now = bands->port->now(bands->context);
    if (bands->asked && now < bands->asked_us + bands->scan.period_us) return bands->told_us;
    const int64_t from = bands->timed ? bands->scan_us + bands->scan.period_us / 2 : INT64_MIN / 2;
    bands->planned     = false;
    /* the pieces of a frame under way keep to the scan as it was known when the frame began */
    if (bands->drawing || !dgx_bands_scan_known(bands)) return now;
    bands->asked    = true;
    bands->asked_us = now;
    bands->planned  = dgx_bands_find(bands, now + bands->prepare_us, from, true, &bands->plan_us);
    dgx_bands_even(bands, bands->planned ? bands->plan_us : now);
    return bands->told_us;
}

/* a time kept for the frames to come: a longer one at once, a shorter one by an eighth of the difference */
static uint32_t dgx_bands_kept(uint32_t kept, int64_t took)
{
    const uint32_t us = took < DGX_BANDS_COST_MOST ? (uint32_t)took : DGX_BANDS_COST_MOST;
    return us >= kept ? us : kept - (kept - us + 7u) / 8u;
}

bool dgx_bander_begin(dgx_bander_t *bands)
{
    const bool asked = bands->asked, planned = bands->planned;
    bands->asked = bands->planned = false;
    int marked                    = 0;
    while (marked < bands->count && !bands->row[marked].spans)
        ++marked;
    if (marked == bands->count) return false;
    const int64_t now  = bands->port->now(bands->context);
    int64_t       from = bands->timed ? bands->scan_us + bands->scan.period_us / 2 : INT64_MIN / 2;
    if (asked) {
        bands->even_us = bands->told_us;
        bands->pace_us = bands->next_pace_us;
    }
    if (planned) {
        bands->prepare_us = dgx_bands_kept(bands->prepare_us, now - bands->asked_us);
        if (from < bands->plan_us - bands->scan.period_us / 2) from = bands->plan_us - bands->scan.period_us / 2;
    }
    dgx_bands_close(bands);
    bands->at      = 0;
    bands->drawing = false;
    bands->band_us = bands->band_px = 0;
    ++bands->frames;
    bands->open = true;
    if (bands->port->frame) bands->port->frame(bands->context, true);
    const bool known = dgx_bands_scan_known(bands);
    bands->timed     = known && dgx_bands_find(bands, now, from, false, &bands->scan_us);
    if (!known) bands->scan.reversed = false;
    else if (!bands->timed) ++bands->untimed;
    if (planned && (!bands->timed || bands->scan_us > bands->plan_us + bands->scan.period_us / 2)) ++bands->late;
    for (int i = 0; i < bands->count; ++i) {
        dgx_bands_row_t *row = &bands->row[i];
        row->were            = row->spans;
        memcpy(row->was, row->span, sizeof(row->was));
    }
    return true;
}

/* how long the port waited for a buffer from `since` on; one it has found free took the time of the call */
static int64_t dgx_bands_waited(const dgx_bander_t *bands, int64_t since)
{
    const int64_t waited = bands->port->now(bands->context) - since;
    return waited > DGX_BANDS_NO_WAIT_US ? waited : 0;
}

/*
 * The piece drawn is laid as the panel takes it, into the buffer that is
 * drawn into next, once that one is out. The two change places: the laid one
 * is sent, and the one drawn into is free at once. Returns the time it took,
 * with the wait; the laying is a part of what the band costs.
 */
DGX_HOT static int64_t dgx_bands_lay_piece(dgx_bander_t *bands, int64_t now)
{
    uint8_t **drawn = &bands->buffer[bands->drawn], **next = &bands->buffer[(bands->drawn + 1) % bands->buffers];
    bands->port->wait(bands->context, bands->buffers - 2);
    const int64_t waited = dgx_bands_waited(bands, now);
    bands->port->lay(bands->context, *drawn, bands->piece.w, bands->piece.h, *next);
    uint8_t *laid = *next;
    *next         = *drawn;
    *drawn        = laid;
    const int64_t took = bands->port->now(bands->context) - now;
    bands->band_us += (uint32_t)(took - waited);
    bands->lay_us = dgx_bands_kept(bands->lay_us, took - waited);
    return took;
}

/* the piece that has been drawn goes to the port, and its cost to its band; returns the time that was no part of handing it over */
DGX_HOT static int64_t dgx_bands_hand_over(dgx_bander_t *bands)
{
    const dgx_band_t *piece = &bands->piece;
    int64_t           now   = bands->port->now(bands->context);
    const int         band  = (bands->across ? piece->x : piece->y) / DGX_BANDS_ROWS;
    bands->drawing          = false;
    bands->band_us += (uint32_t)(now - bands->since_us);
    bands->band_px += (uint32_t)(piece->w * piece->h);
    const int64_t laid = bands->lays ? dgx_bands_lay_piece(bands, now) : 0;
    now += laid;
    const int64_t opens = bands->timed ? dgx_bands_opens(bands, bands->scan_us, band) : now;
    bands->port->send(bands->context, bands->buffer[bands->drawn], piece->x, piece->y, piece->w, piece->h, opens);
    const int last = DGX_BANDS_BUFFERS - 1;
    int64_t   at   = opens > now ? opens : now;
    if (at < bands->out_us[last]) at = bands->out_us[last];
    memmove(bands->out_us, bands->out_us + 1, sizeof(bands->out_us) - sizeof(bands->out_us[0]));
    const bool     near    = bands->timed && at - opens + bands->scan.margin_us < bands->scan.near_us;
    const uint32_t send_us = bands->port->send_us(bands->context, piece->w, piece->h, near);
    bands->out_us[last]    = at + send_us;
    memmove(bands->opens_us, bands->opens_us + 1, sizeof(bands->opens_us) - sizeof(bands->opens_us[0]));
    memmove(bands->send_us, bands->send_us + 1, sizeof(bands->send_us) - sizeof(bands->send_us[0]));
    bands->opens_us[last] = opens;
    bands->send_us[last]  = send_us;
    bands->drawn          = (bands->drawn + 1) % bands->buffers;
    return laid;
}

/*
 * A buffer is free: the pieces before the last ones are out by now, so the
 * last ones are out no later than counted from here. Without this a wire a
 * little faster than reckoned would leave the reckoning further behind with
 * every piece while they go one behind another, until no scan seems in reach.
 */
DGX_HOT static void dgx_bands_freed(dgx_bander_t *bands)
{
    const int64_t now    = bands->port->now(bands->context);
    int64_t       before = now;
    for (int i = 0; i < DGX_BANDS_BUFFERS; ++i) {
        if (i <= DGX_BANDS_BUFFERS - bands->buffers) {
            if (bands->out_us[i] > now) bands->out_us[i] = now;
            continue;
        }
        const int64_t from = before > bands->opens_us[i] ? before : bands->opens_us[i];
        if (bands->out_us[i] > from + bands->send_us[i]) bands->out_us[i] = from + bands->send_us[i];
        if (before < bands->out_us[i]) before = bands->out_us[i];
    }
}

DGX_HOT static void dgx_bands_count_cost(dgx_bander_t *bands, dgx_bands_row_t *row)
{
    const uint32_t us = bands->band_us < DGX_BANDS_COST_MOST ? bands->band_us : DGX_BANDS_COST_MOST, px = bands->band_px;
    bands->band_us = bands->band_px = 0;
    if (!px) return;
    const uint16_t us16 = us < UINT16_MAX ? (uint16_t)us : UINT16_MAX;
    row->lately_us[0]   = row->cost_px ? row->lately_us[1] : us16;
    row->lately_us[1]   = us16;
    /* more pixels than before cost what they have now, and not as many times more as they are */
    const uint32_t kept = row->cost_us;
    if (!row->cost_px || us >= kept) {
        row->cost_us = us;
        row->cost_px = (uint16_t)px;
        return;
    }
    row->cost_us = kept - (kept - us + 7u) / 8u;
    row->cost_px = (uint16_t)(px > row->cost_px ? px : row->cost_px - (row->cost_px - px) / 8u);
}

DGX_HOT bool dgx_bander_next(dgx_bander_t *bands, dgx_band_t *band)
{
    const bool    more = bands->drawing;
    const int64_t came = more ? bands->port->now(bands->context) : 0;
    const int64_t laid = more ? dgx_bands_hand_over(bands) : 0;
    for (; bands->at < bands->count; ++bands->at) {
        const int        at  = bands->scan.reversed ? bands->count - 1 - bands->at : bands->at;
        dgx_bands_row_t *row = &bands->row[at];
        if (!row->spans) {
            dgx_bands_count_cost(bands, row);
            continue;
        }
        const dgx_bands_span_t span = row->span[--row->spans];
        const int              w = span.right - span.left + 1, h = dgx_bands_rows(bands, at);
        const int64_t handed = more ? bands->port->now(bands->context) : 0;
        bands->port->wait(bands->context, bands->buffers - 1);
        const int64_t waited = more ? dgx_bands_waited(bands, handed) : 0;
        dgx_bands_freed(bands);
        const int top = at * DGX_BANDS_ROWS;
        bands->piece =
            bands->across ? (dgx_band_t){.x = top, .y = span.left, .w = h, .h = w} : (dgx_band_t){.x = span.left, .y = top, .w = w, .h = h};
        bands->piece.scr = bands->screen[bands->drawn];
        dgx_vscreen_array_set(bands->piece.scr, bands->buffer[bands->drawn], bands->piece.w, bands->piece.h);
        bands->drawing  = true;
        bands->since_us = bands->port->now(bands->context);
        if (more) bands->over_us = dgx_bands_kept(bands->over_us, bands->since_us - came - laid - waited);
        *band = bands->piece;
        return true;
    }
    dgx_bands_close(bands);
    return false;
}

/* ---- a screen with no way of its own: a piece goes to it as any picture does ---- */

static int64_t dgx_bands_plain_now(void *context)
{
#ifdef ESP_PLATFORM
    return esp_timer_get_time();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
#endif
}

static bool dgx_bands_plain_scan(void *context, dgx_bands_scan_t *scan)
{
    return false;
}

static uint32_t dgx_bands_plain_send_us(void *context, int w, int h, bool near)
{
    return 0; /* asked only for the times of a frame that keeps to a scan */
}

/* the bus takes the pixels of the buffers where they lie, and sends them while the next piece is drawn */
static bool dgx_bands_in_place(const dgx_screen_t *scr, const uint8_t *pixels)
{
    if (!dgx_transfer_bus_takes(scr, dgx_vscreen_pixel_bytes(scr->color_bits))) return false;
    dgx_bus_protocols_t *bus = ((const dgx_screen_with_bus_t *)scr)->bus;
    return !bus->write_rows && bus->sends_from && bus->sends_from(bus, pixels) && scr->set_area && scr->write_area && scr->wait;
}

/* the overlay layer over a piece, mixed into its pixels */
DGX_HOT static void dgx_bands_mix(const dgx_screen_t *scr, uint8_t *pixels, int x, int y, int w, int h)
{
    const dgx_bus_overlay_t *over = dgx_overlay_over(scr, x, y, x + w - 1, y + h - 1);
    if (!over) return;
    for (int r = 0; r < h; ++r)
        dgx_overlay_row(over, pixels + (size_t)r * (size_t)w * 2u, x, y + r, w);
}

static void dgx_bands_plain_send(void *context, const uint8_t *pixels, int x, int y, int w, int h, int64_t at_us)
{
    dgx_screen_t       *scr   = (dgx_screen_t *)context;
    const dgx_bander_t *bands = &scr->bands->bander;
    if (!dgx_bands_in_place(scr, pixels) || !dgx_clip_holds(scr, x, x + w - 1, y, y + h - 1)) {
        dgx_vscreen_to_screen(scr, x, y, bands->screen[bands->drawn], 0);
        return;
    }
    dgx_bands_mix(scr, bands->buffer[bands->drawn], x, y, w, h);
    /* the piece before is out by the end of this wait: two buffers are enough */
    scr->wait(scr);
    scr->set_area(scr, (uint16_t)x, (uint16_t)(x + w - 1), (uint16_t)y, (uint16_t)(y + h - 1));
    scr->write_area(scr, bands->buffer[bands->drawn], dgx_color_points_to_bytes(scr->color_bits, (uint32_t)(w * h)) * 8u);
    dgx_screen_touch_inside(scr, x, x + w - 1, y, y + h - 1);
}

static void dgx_bands_plain_wait(void *context, int left)
{
    if (!left) dgx_screen_wait((dgx_screen_t *)context);
}

/* the pieces of a frame are one batch: a screen that shows a batch whole, one with two frame buffers, shows the frame so */
static void dgx_bands_plain_frame(void *context, bool begins)
{
    if (begins) dgx_screen_batch_begin((dgx_screen_t *)context);
    else dgx_screen_batch_end((dgx_screen_t *)context);
}

static const dgx_bands_port_t dgx_bands_plain = {
    .now     = dgx_bands_plain_now,
    .scan    = dgx_bands_plain_scan,
    .send_us = dgx_bands_plain_send_us,
    .send    = dgx_bands_plain_send,
    .wait    = dgx_bands_plain_wait,
    .frame   = dgx_bands_plain_frame,
};

/* ---- a screen with one frame buffer that is scanned all the time: a piece is copied into it behind the scan ---- */

/* what copying a pixel is taken to cost before a frame has been copied, and what is kept to spare on every piece */
#define DGX_BANDS_COPY_PS 60000u
#define DGX_BANDS_COPY_US 10u
/* a smaller piece tells little of what a pixel takes */
#define DGX_BANDS_COPY_PX 1024u

DGX_HOT static int64_t dgx_bands_scanned_now(void *context)
{
    const dgx_bands_t *bands = (const dgx_bands_t *)context;
    return bands->way.scanned->now(bands->display);
}

static bool dgx_bands_scanned_scan(void *context, dgx_bands_scan_t *scan)
{
    const dgx_bands_t *bands = (const dgx_bands_t *)context;
    return bands->way.scanned->scan(bands->display, scan);
}

static bool dgx_bands_scanned_across(void *context)
{
    const dgx_bands_t *bands = (const dgx_bands_t *)context;
    return bands->way.scanned->across(bands->display);
}

DGX_HOT static uint32_t dgx_bands_scanned_send_us(void *context, int w, int h, bool near)
{
    const dgx_bands_t *bands = (const dgx_bands_t *)context;
    return DGX_BANDS_COPY_US + bands->way.scanned->copy_us + (uint32_t)((uint64_t)(w * h) * bands->copy_ps[near] / 1000000u);
}

/* what copying a piece took, `us`, goes to that of the frame */
DGX_HOT static void dgx_bands_scanned_took(dgx_bands_t *bands, uint32_t px, int64_t us, bool near)
{
    if (px < DGX_BANDS_COPY_PX) return;
    us -= bands->way.scanned->copy_us;
    if (us > 0) bands->copied_us[near] += us < DGX_BANDS_COST_MOST ? (uint32_t)us : DGX_BANDS_COST_MOST;
    bands->copied_px[near] += px;
}

/* until no more than `left` pieces are in the queue of the display */
DGX_HOT static void dgx_bands_scanned_out(dgx_bands_t *bands, int left)
{
    while (bands->on_way > left) {
        const uint32_t us = bands->way.scanned->copied(bands->display);
        dgx_bands_scanned_took(bands, bands->way_px[DGX_BANDS_BUFFERS - bands->on_way--], us, false);
    }
}

DGX_HOT static bool dgx_bands_scanned_whole(const dgx_bands_t *bands, const dgx_band_t *piece)
{
    return bands->way.scanned->put && dgx_clip_holds(bands->scr, piece->x, piece->x + piece->w - 1, piece->y, piece->y + piece->h - 1);
}

static void dgx_bands_scanned_copy(dgx_bands_t *bands);

/*
 * With one buffer nothing goes out here: the copy is made where the bander
 * waits for the buffer, so that its time is not taken for that of the call.
 * Nor is a piece the clip of the screen cuts for the queue: the program puts
 * it itself, after those before it.
 */
DGX_HOT static void dgx_bands_scanned_send(void *context, const uint8_t *pixels, int x, int y, int w, int h, int64_t at_us)
{
    dgx_bands_t *bands = (dgx_bands_t *)context;
    const int    drawn = bands->bander.drawn;
    bands->held        = (dgx_band_t){.scr = bands->bander.screen[drawn], .x = x, .y = y, .w = w, .h = h};
    bands->held_us     = at_us;
    bands->holds       = true;
    if (!bands->queued) return;
    if (!dgx_bands_scanned_whole(bands, &bands->held)) {
        dgx_bands_scanned_out(bands, 0);
        dgx_bands_scanned_copy(bands);
        return;
    }
    bands->holds = false;
    dgx_bands_mix(bands->scr, bands->bander.buffer[drawn], x, y, w, h);
    memmove(bands->way_px, bands->way_px + 1, sizeof(bands->way_px) - sizeof(bands->way_px[0]));
    bands->way_px[DGX_BANDS_BUFFERS - 1] = (uint32_t)(w * h);
    ++bands->on_way;
    bands->way.scanned->hand(bands->display, &bands->held, bands->bander.buffer[drawn], at_us);
    dgx_screen_touch_inside(bands->scr, x, x + w - 1, y, y + h - 1);
}

DGX_HOT static void dgx_bands_scanned_wait(void *context, int left)
{
    dgx_bands_t *bands = (dgx_bands_t *)context;
    dgx_bands_scanned_out(bands, left);
    if (bands->holds) dgx_bands_scanned_copy(bands);
}

/* the piece held, by the program itself */
DGX_HOT static void dgx_bands_scanned_copy(dgx_bands_t *bands)
{
    bands->holds            = false;
    const dgx_band_t *piece = &bands->held;
    bands->way.scanned->left(bands->display, piece, bands->held_us);
    const int64_t from  = dgx_bands_scanned_now(bands);
    dgx_screen_t *scr   = bands->scr;
    const int     right = piece->x + piece->w - 1, bottom = piece->y + piece->h - 1;
    if (dgx_bands_scanned_whole(bands, piece)) {
        uint8_t *pixels = bands->bander.buffer[0]; /* the only one */
        dgx_bands_mix(scr, pixels, piece->x, piece->y, piece->w, piece->h);
        bands->way.scanned->put(bands->display, piece, pixels);
        dgx_screen_touch_inside(scr, piece->x, right, piece->y, bottom);
    } else {
        dgx_vscreen_to_screen(scr, piece->x, piece->y, piece->scr, 0);
    }
    const int64_t took = dgx_bands_scanned_now(bands) - from;
    /* an untimed piece may be near the scan too: it is taken for a far one */
    const dgx_bander_t *bander = &bands->bander;
    const int           band   = (bander->across ? piece->x : piece->y) / DGX_BANDS_ROWS;
    const bool near = bander->timed && from - dgx_bands_opens(bander, bander->scan_us, band) + bander->scan.margin_us < bander->scan.near_us;
    dgx_bands_scanned_took(bands, (uint32_t)(piece->w * piece->h), took, near);
}

/* one piece may take more than another: what a frame takes is steadier */
static void dgx_bands_scanned_count(dgx_bands_t *bands)
{
    for (int near = 0; near < 2; ++near) {
        const uint32_t us = bands->copied_us[near], px = bands->copied_px[near], kept = bands->copy_ps[near];
        bands->copied_us[near] = bands->copied_px[near] = 0;
        if (!px) continue;
        uint64_t ps = (uint64_t)us * 1000000u / px;
        /* a frame that was held up by another task does not put the next ones off for long */
        if (ps > 2u * (uint64_t)kept) ps = 2u * (uint64_t)kept;
        /* small pieces cost more by the pixel: what a few of them told is not held against many */
        const bool tells     = ps >= kept || px / 2u > bands->copy_px[near];
        bands->copy_ps[near] = tells ? (uint32_t)ps : kept - (kept - (uint32_t)ps + 7u) / 8u;
        bands->copy_px[near] = tells || px > bands->copy_px[near] ? px : bands->copy_px[near] - (bands->copy_px[near] - px) / 8u;
    }
}

static void dgx_bands_scanned_frame(void *context, bool begins)
{
    dgx_bands_t *bands = (dgx_bands_t *)context;
    dgx_bands_scanned_wait(context, 0);
    /* all of it is out now, whatever was reckoned */
    const int64_t now = dgx_bands_scanned_now(bands);
    for (int i = 0; i < DGX_BANDS_BUFFERS; ++i)
        if (bands->bander.out_us[i] > now) bands->bander.out_us[i] = now;
    if (!begins) dgx_bands_scanned_count(bands);
    dgx_bands_plain_frame(bands->scr, begins);
}

static const dgx_bands_port_t dgx_bands_scanned = {
    .now     = dgx_bands_scanned_now,
    .scan    = dgx_bands_scanned_scan,
    .send_us = dgx_bands_scanned_send_us,
    .send    = dgx_bands_scanned_send,
    .wait    = dgx_bands_scanned_wait,
    .across  = dgx_bands_scanned_across,
    .frame   = dgx_bands_scanned_frame,
};

/* ---- the calls of the program, include/dgx_bands.h ---- */

static uint8_t dgx_bands_turn(const dgx_screen_t *scr)
{
    return (uint8_t)dgx_output_orientation_make(scr->dir_x, scr->dir_y, scr->swap_xy);
}

/* the bands of a screen as it lies now: after a turn nothing is marked */
static dgx_bands_t *dgx_bands_of(dgx_screen_t *scr)
{
    dgx_bands_t *bands = scr ? scr->bands : NULL;
    if (!bands) return NULL;
    const uint8_t turn = dgx_bands_turn(scr);
    if (turn != bands->turn || scr->width != bands->width || scr->height != bands->height) {
        if (scr->width > bands->longest || scr->height > bands->longest) return NULL; /* a virtual screen given other memory */
        dgx_bander_resize(&bands->bander, scr->width, scr->height);
        bands->turn   = turn;
        bands->width  = scr->width;
        bands->height = scr->height;
    }
    return bands;
}

void dgx_bands_stop(dgx_screen_t *scr)
{
    dgx_bands_t *bands = scr ? scr->bands : NULL;
    if (!bands) return;
    dgx_bander_free(&bands->bander);
    for (int i = 0; i < DGX_BANDS_BUFFERS; ++i)
        heap_caps_free(bands->own[i]);
    free(bands);
    scr->bands = NULL;
}

esp_err_t dgx_bands_start(dgx_screen_t *scr)
{
    if (!scr) return ESP_ERR_INVALID_ARG;
    if (scr->bands) return ESP_OK;
    if (scr->color_bits != 16 && scr->color_bits != 24) return ESP_ERR_NOT_SUPPORTED;
    const int longest = scr->width > scr->height ? scr->width : scr->height;
    if (longest > DGX_BANDS_WIDEST) return ESP_ERR_NOT_SUPPORTED;
    dgx_bands_t *bands = (dgx_bands_t *)calloc(1, sizeof(dgx_bands_t));
    if (!bands) return ESP_ERR_NO_MEM;
    bands->stop          = dgx_bands_stop;
    bands->longest       = longest;
    bands->turn          = dgx_bands_turn(scr);
    bands->width         = scr->width;
    bands->height        = scr->height;
    dgx_bands_way_t *way = &bands->way;
    if (scr->control && scr->control->bands) scr->control->bands(scr, way);
    if (way->scanned) {
        bands->scr     = scr;
        bands->display = way->context;
        bands->copy_ps[0] = bands->copy_ps[1] = way->scanned->copy_ps ? way->scanned->copy_ps : DGX_BANDS_COPY_PS;
        way->port      = &dgx_bands_scanned;
        way->context   = bands;
        way->step      = 1;
        way->buffers                          = way->scanned->hand ? DGX_BANDS_BUFFERS : 1;
        way->mixes     = true;
    }
    const bool plain = !way->port;
    if (plain) *way = (dgx_bands_way_t){.port = &dgx_bands_plain, .context = scr, .step = 1, .buffers = 1, .mixes = true};
    const size_t bytes = dgx_color_points_to_bytes(scr->color_bits, (uint32_t)(way->longest ? way->longest : longest) * DGX_BANDS_ROWS);
    bool         made  = true;
    for (int i = 0; made && i < way->buffers; ++i) {
        if (!way->buffer[i]) way->buffer[i] = bands->own[i] = (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        made = way->buffer[i] != NULL;
        if (!made && i && way->scanned) {
            /* it goes with fewer too: the program waits for the copies then */
            ESP_LOGW(TAG, "internal DMA memory for %d of %d buffers of %u bytes: frames take longer", i, way->buffers, (unsigned)bytes);
            way->buffers = i;
            made         = true;
        }
        /* a second one where the bus sends one piece while another is drawn */
        if (made && plain && !i && dgx_bands_in_place(scr, way->buffer[0])) way->buffers = 2;
    }
    bands->queued = way->scanned && way->buffers > 1;
    if (!made) ESP_LOGE(TAG, "no internal DMA memory for %d buffers of %u bytes", way->buffers, (unsigned)bytes);
    if (!made || !dgx_bander_init(&bands->bander, way, scr->width, scr->height, scr->color_bits, scr->rgb_order)) {
        for (int i = 0; i < DGX_BANDS_BUFFERS; ++i)
            heap_caps_free(bands->own[i]);
        free(bands);
        return ESP_ERR_NO_MEM;
    }
    scr->bands = bands;
    return ESP_OK;
}

esp_err_t dgx_bands_mark(dgx_screen_t *scr, int x, int y, int w, int h)
{
    dgx_bands_t *bands = dgx_bands_of(scr);
    if (!bands) return ESP_ERR_INVALID_STATE;
    dgx_bander_mark(&bands->bander, x, y, w, h);
    return ESP_OK;
}

bool dgx_bands_begin(dgx_screen_t *scr)
{
    dgx_bands_t *bands = dgx_bands_of(scr);
    if (!bands) return false;
    int x, y, w, h;
    if (dgx_overlay_take_dirty(scr, &x, &y, &w, &h)) dgx_bander_mark(&bands->bander, x, y, w, h);
    return dgx_bander_begin(&bands->bander);
}

DGX_HOT bool dgx_bands_next(dgx_screen_t *scr, dgx_band_t *band)
{
    dgx_bands_t *bands = dgx_bands_of(scr);
    if (!bands) return false;
    const dgx_bander_t *bander = &bands->bander;
    const dgx_band_t   *piece  = &bander->piece;
    if (bander->drawing && !bands->way.mixes) dgx_bands_mix(scr, bander->buffer[bander->drawn], piece->x, piece->y, piece->w, piece->h);
    return dgx_bander_next(&bands->bander, band);
}

int64_t dgx_bands_shown_us(dgx_screen_t *scr)
{
    dgx_bands_t *bands = dgx_bands_of(scr);
    return bands ? dgx_bander_shown_us(&bands->bander) : dgx_bands_plain_now(NULL);
}

/* ---- the screen that takes no drawing ---- */

static void dgx_bands_nowhere(void)
{
    static bool told;
    if (told) return;
    told = true;
    ESP_LOGW(TAG, "this display keeps no picture: draw into the pieces of dgx_bands_next(), not on the screen itself");
}

static void dgx_bands_no_area(dgx_screen_t *scr, uint16_t left, uint16_t right, uint16_t top, uint16_t bottom)
{
    dgx_bands_nowhere();
}

static void dgx_bands_no_pixels(dgx_screen_t *scr, uint8_t *data, uint32_t lenbits)
{
}

static void dgx_bands_no_wait(dgx_screen_t *scr)
{
}

static void dgx_bands_no_pixel(dgx_screen_t *scr, int x, int y, uint32_t color)
{
    dgx_bands_nowhere();
}

static void dgx_bands_no_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, uint32_t color)
{
    dgx_bands_nowhere();
}

static void dgx_bands_no_line(dgx_screen_t *scr, int x1, int y1, int x2, int y2, uint32_t color)
{
    dgx_bands_nowhere();
}

static void dgx_bands_no_circle(dgx_screen_t *scr, int x, int y, int r, uint32_t color)
{
    dgx_bands_nowhere();
}

void dgx_bands_screen_init(dgx_screen_t *scr, int width, int height, dgx_color_order_t cbo)
{
    scr->screen_subtype = DgxVirtualBackScreen; /* not one with a bus: DGX would look for the bus behind it */
    scr->dir_x          = DgxScreenLeftRight;
    scr->dir_y          = DgxScreenTopBottom;
    scr->width          = width;
    scr->height         = height;
    scr->color_bits     = 16;
    scr->rgb_order      = cbo;
    scr->set_area       = dgx_bands_no_area;
    scr->write_area     = dgx_bands_no_pixels;
    scr->wait           = dgx_bands_no_wait;
    scr->set_pixel      = dgx_bands_no_pixel;
    scr->get_pixel      = dgx_scr_get_pixel_sb;
    scr->update_screen  = dgx_screen_update_nothing;
    scr->fill_rectangle = dgx_bands_no_rectangle;
    scr->draw_line      = dgx_bands_no_line;
    scr->circle         = dgx_bands_no_circle;
    scr->solid_circle   = dgx_bands_no_circle;
    dgx_screen_dirty_clear(scr);
}

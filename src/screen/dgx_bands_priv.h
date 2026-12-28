#pragma once
/*
 * dgx_bands_priv.h
 *
 *  A picture sent by bands of 16 rows, drawn in small buffers. The program marks what has changed and is given it back in pieces, band
 *  after band in the order of the scan of the panel: it draws a piece into
 *  the virtual screen of the piece, and the next call hands that to the
 *  display and gives the next one. With three buffers one is on the wire,
 *  one is ready behind it, and one is being drawn.
 *
 *  Nothing here knows the panel or the bus: a port sends the pieces and
 *  tells the times of the scan. A driver has a port of its own where that is
 *  worth it; every other screen takes the pieces as it takes any picture.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

#include "dgx_bands.h"
#include "dgx_screen.h"

#define DGX_BANDS_ROWS    16 /* rows of a band, or columns; the last band of a screen may have fewer */
#define DGX_BANDS_BUFFERS 3  /* the most there are */
#define DGX_BANDS_SPANS   4  /* spans of changed columns a band keeps apart */
#define DGX_BANDS_NEAR    48 /* spans with fewer columns than this between them become one */

/*
 * The scan of the panel: one scan passes row r, counted from the row it
 * starts at, at at_us + r * passing / rows, and the next one a period later;
 * passing is the period without the pause. The pause lies between two scans,
 * or, on a display that takes its first rows before it, ahead of pause_row.
 */
typedef struct dgx_bands_scan_t
{
    int64_t at_us; /* when some scan was at its first row, not long ago */
    int32_t period_us;
    int32_t pause_us;
    int32_t margin_us; /* how far a piece keeps from the scan, on each side */
    int     pause_row; /* 0: the pause is between two scans */
    int32_t near_us;   /* for so long after the scan has read some rows they lie in a cache, and writing them is cheap; 0 where nothing is */
    bool    reversed;  /* the scan starts at the last row of the screen, or its last column where the bands are columns */
} dgx_bands_scan_t;

typedef struct dgx_bands_port_t
{
    int64_t (*now)(void *context);
    /* the scan as it is known now; false when it is not: the pieces go out as they are ready */
    bool (*scan)(void *context, dgx_bands_scan_t *scan);
    /* what a piece of w by h pixels takes on the wire, with its window; near: it goes out within near_us of the scan */
    uint32_t (*send_us)(void *context, int w, int h, bool near);
    /* a piece goes into the queue: out after those before it and not before at_us. Returns at once; its pixels stay as they are until it is out. */
    void (*send)(void *context, const uint8_t *pixels, int x, int y, int w, int h, int64_t at_us);
    /* returns when no more than `left` pieces are still to go out */
    void (*wait)(void *context, int left);
    /*
     * Whether the bands are columns of the screen and not rows: the panel
     * scans along them so when its axes are swapped. Asked when the bands are
     * made and after a turn; NULL for rows always.
     */
    bool (*across)(void *context);
    /* a frame begins, or its last piece has been handed over; may be NULL */
    void (*frame)(void *context, bool begins);
    /*
     * For a panel that does not turn the picture itself. lays: whether the
     * screen lies otherwise than the panel, asked when across is; NULL: it
     * never does. lay: the w by h pixels of a piece in the order the panel
     * takes them, into another buffer, which is sent instead. It takes two
     * buffers at least.
     */
    bool (*lays)(void *context);
    void (*lay)(void *context, const uint8_t *pixels, int w, int h, uint8_t *laid);
} dgx_bands_port_t;

/*
 * A display whose panel is sent one frame buffer over and over, as on an RGB
 * bus. The program copies its pieces into the frame buffer itself, each one
 * once the scan has read the rows it goes to: the bus tells where the scan
 * is, and waits for it. One buffer is enough where the processor copies:
 * nothing is sent while the next piece is drawn. A display that copies past
 * the processor has a queue for the pieces, hand and copied, and three
 * buffers: one is copied, one waits for the scan, and one is drawn into.
 */
typedef struct dgx_bands_scanned_t
{
    int64_t (*now)(void *context);
    bool (*scan)(void *context, dgx_bands_scan_t *scan); /* as in dgx_bands_port_t, and so is across */
    bool (*across)(void *context);
    /* returns once the scan has read the rows of the panel the piece lies on; by the times of scan() that is to be before at_us */
    void (*left)(void *context, const dgx_band_t *piece, int64_t at_us);
    /*
     * Copies the pixels of a piece into the frame buffer and brings them
     * there: when it returns the display reads them. They may be spoilt. NULL:
     * the piece goes as any virtual screen goes to this one.
     */
    void (*put)(void *context, const dgx_band_t *piece, uint8_t *pixels);
    /*
     * The queue, both or neither; where it is, put is there too. hand: a
     * piece is to be copied after those before it, once the scan has read the
     * rows it lies on. Returns at once; the pixels stay as they are until it
     * is copied, and nothing else is asked of the display before. No more
     * than DGX_BANDS_BUFFERS pieces are there. copied: returns when the
     * first piece it has not told of yet is copied, with the microseconds
     * that took, the wait for the scan and for the pieces before not counted.
     */
    void (*hand)(void *context, const dgx_band_t *piece, uint8_t *pixels, int64_t at_us);
    uint32_t (*copied)(void *context);
    uint32_t copy_ps; /* what copying a pixel is taken to cost before a frame has been copied; 0 where nothing is known of it */
    uint32_t copy_us; /* what a piece costs on top of its pixels, however small it is */
} dgx_bands_scanned_t;

/* how a screen takes the pieces: what its driver answers dgx_bands_start() with, either the port or `scanned`, and the context of it */
typedef struct dgx_bands_way_t
{
    const dgx_bands_port_t    *port;
    const dgx_bands_scanned_t *scanned; /* nothing below is asked of a driver that gives this */
    void                      *context;
    int                     step; /* a piece starts at a multiple of so many columns and is as many wide: 1, 2, 4 .. 16; the screen is, both ways */
    int                     buffers;                   /* 1 .. DGX_BANDS_BUFFERS */
    uint8_t                *buffer[DGX_BANDS_BUFFERS]; /* those the driver lends, for the longest band; NULL: memory is taken */
    int                     longest;                   /* the pixels along the longest band, however the screen lies; 0: those of its longer side */
    bool                    mixes;                     /* the port mixes the overlay layer into the pieces itself */
} dgx_bands_way_t;

typedef struct dgx_bands_span_t
{
    int16_t left, right; /* both ends included */
} dgx_bands_span_t;

typedef struct dgx_bands_row_t
{
    dgx_bands_span_t span[DGX_BANDS_SPANS]; /* changed and not drawn yet */
    uint8_t          spans;
    /* what the last frame changed: the next one of a movement is taken to change as much */
    uint8_t          were;
    dgx_bands_span_t was[DGX_BANDS_SPANS];
    /* what drawing this band has cost, and how many pixels that was for: heavier at once, lighter by an eighth of the difference a frame */
    uint16_t lately_us[2]; /* what it cost the last two times, no more than fits */
    uint16_t cost_px;      /* of 16 rows of a side of 2048 pixels at most */
    uint32_t cost_us;
} dgx_bands_row_t;

typedef struct dgx_bander_t
{
    const dgx_bands_port_t *port;
    void                   *context;
    int                     step, buffers;
    bool                    across;               /* the bands are columns: width and height are those of the screen seen along them */
    bool                    lays;                 /* the port lays a drawn piece into another buffer */
    int                     width, height, count; /* the screen, and its bands */
    dgx_bands_row_t        *row;
    int                     rows; /* how many of them there is memory for */
    uint8_t                *buffer[DGX_BANDS_BUFFERS];
    dgx_screen_t           *screen[DGX_BANDS_BUFFERS];
    int                     drawn; /* the buffer drawn into */
    /* the frame under way */
    bool             drawing; /* a piece has been given out */
    bool             open;    /* the port has been told that a frame begins, and not that it has ended */
    bool             timed;   /* the pieces keep to the scan `scan_us` */
    int              at;      /* bands gone through, in the order of the scan */
    dgx_band_t       piece;
    int64_t          since_us;         /* when the piece was given out */
    uint32_t         band_us, band_px; /* of the band so far */
    uint32_t         over_us;          /* what lies between the drawing of two pieces: one handed over, the next one made ready */
    uint32_t         lay_us;           /* what laying a piece takes, kept as over_us is */
    dgx_bands_scan_t scan;
    int64_t          scan_us;                     /* when the scan that shows the frame starts */
    int64_t          out_us[DGX_BANDS_BUFFERS];   /* when the last pieces are out, by reckoning, the last of all last */
    int64_t          opens_us[DGX_BANDS_BUFFERS]; /* when each of them was let start, */
    uint32_t         send_us[DGX_BANDS_BUFFERS];  /* and what it takes on the wire */
    uint32_t         frames, untimed;             /* frames begun, and those of them no scan could be found for */
    /* the next frame, once the program has asked when it will be shown */
    bool     asked;
    bool     planned;               /* there is a scan for it */
    int64_t  plan_us;               /* that scan */
    int64_t  asked_us;              /* when the program asked */
    int64_t  told_us;               /* the last time told: none after it is earlier */
    int64_t  even_us;               /* the time told for the last frame that was drawn, */
    int32_t  pace_us, next_pace_us; /* and the mean step from one to the next: with that frame, and with the one asked for */
    uint32_t prepare_us; /* from the question to the beginning of the frame: more at once, less by an eighth of the difference a frame */
    uint32_t late;       /* frames shown by a later scan than told */
} dgx_bander_t;

/*
 * All the buffers of the way are there, of DGX_BANDS_ROWS rows of the longest
 * band, in memory the port can send from; they stay the caller's. False: no
 * memory, a size that is not whole steps, or a side longer than 2048.
 */
bool dgx_bander_init(dgx_bander_t *bands, const dgx_bands_way_t *way, int width, int height, uint8_t color_bits, dgx_color_order_t cbo);
/* waits for the pieces on their way first */
void dgx_bander_free(dgx_bander_t *bands);

/*
 * The screen has other sides, as after a turn; nothing is marked then. The
 * buffers are to be long enough for the width, and the height no more than
 * the longer side was at first.
 */
void dgx_bander_resize(dgx_bander_t *bands, int width, int height);

/* a rectangle has changed: what of it lies on the screen, widened to whole steps of columns, and to whole bands */
void dgx_bander_mark(dgx_bander_t *bands, int x, int y, int w, int h);

/* a frame of what has been marked; false when nothing has */
bool dgx_bander_begin(dgx_bander_t *bands);
/* hands over the piece given before and gives the next one, once a buffer is free; false when there is none left */
bool dgx_bander_next(dgx_bander_t *bands, dgx_band_t *band);
/*
 * The time to draw the next frame for: when the scan that will show it
 * starts, evened out over the frames before; the frame is held to that scan.
 * The time now when no scan is known.
 */
int64_t dgx_bander_shown_us(dgx_bander_t *bands);

/* what a screen has after dgx_bands_start() */
typedef struct dgx_bands_t
{
    dgx_bander_t    bander;
    dgx_bands_way_t way;
    void (*stop)(dgx_screen_t *scr); /* dgx_bands_stop(), for dgx_screen_destroy() */
    uint8_t *own[DGX_BANDS_BUFFERS]; /* the buffers the driver has not lent */
    /* of a display with one frame buffer that is scanned all the time */
    dgx_screen_t *scr;
    void         *display; /* the context of way.scanned */
    bool          holds;   /* a piece is drawn and not copied yet: */
    dgx_band_t    held;
    int64_t       held_us; /* and when it may be */
    bool          queued;  /* or it goes into the queue of the display: */
    int           on_way;  /* pieces handed over and not known to be copied, */
    uint32_t      way_px[DGX_BANDS_BUFFERS]; /* the pixels of the last ones, the last of all last */
    /* what copying a pixel takes, over a whole frame, far behind the scan and near: more at once, less by an eighth of the difference a frame */
    uint32_t copy_ps[2];
    uint32_t copied_us[2], copied_px[2]; /* the pieces of the frame so far */
    uint32_t copy_px[2];                 /* the pixels copy_ps is known from */
    int      longest;                /* the side they are for */
    int      width, height;          /* of the screen when the bands were counted, */
    uint8_t  turn;                   /* and how it lay, a dgx_output_orientation_t */
} dgx_bands_t;

/*
 * A screen that keeps no picture and has no window: whatever is drawn on it
 * goes nowhere, and the log tells of the first such drawing. For a display
 * whose picture goes by bands only; its driver gives the rest.
 */
void dgx_bands_screen_init(dgx_screen_t *scr, int width, int height, dgx_color_order_t cbo);

/*
 * transfer.c
 *
 *  A virtual screen put on a screen, a display or another virtual screen:
 *  as it is, or made larger, smoothed, turned and with its pixels of value
 *  0 left out; at the same depth, or as 8-bit indices through a table of
 *  colors on a 16-bit screen.
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_alpha_priv.h"
#include "dgx_arch.h"
#include "dgx_bits.h"
#include "dgx_pixels.h"
#include "dgx_draw.h"
#include "dgx_halves_priv.h"
#include "dgx_lut.h"
#include "dgx_overlay_priv.h"
#include "dgx_scale_priv.h"
#include "dgx_screen_with_bus.h"
#include "dgx_vscreen_priv.h"
#include "dgx_vscreen.h"
#include "../dgx_clip_priv.h"
#include "../dgx_dither_priv.h"
#include "../dgx_hot_priv.h"

static const char TAG[] = "DGX V-Screen";

/* ------------------------------------------------------------------------- */
/*  What a transfer is asked for, and where it puts what                     */
/* ------------------------------------------------------------------------- */

typedef struct {
    bool    transparent;
    bool    exact;
    uint8_t scale;  /* 1 to 255 */
    uint8_t halved; /* 1: half again as large, 3 times and every 2x2 pixels one, `scale` being 3; else 0 */
    uint8_t smooth; /* 0, DGX_BUS_SMOOTH or DGX_BUS_SMOOTH_SFX; 0 at any scale but 1.5, 2, 3 and 4 */
    uint8_t turn;   /* a dgx_output_orientation_t: bit 0 the columns of the source from the right, bit 1 its rows from the bottom, bit 2 the axes swapped */
    uint32_t weight; /* of the picture over what lies under it, 0 to 32: 32 without DGX_VSCREEN_ALPHA */
} dgx_transfer_asked_t;

/* whole scales and 1.5 are taken, no other fraction; a dither only by the calls that take exact colors, which leave its flag out here */
static inline bool dgx_transfer_scale_taken(uint32_t flags)
{
    if (__builtin_expect(!(flags & (DGX_VSCREEN_SCALE_PART_ | DGX_VSCREEN_DITHER)), 1)) return true;
    if (flags & DGX_VSCREEN_DITHER) {
        ESP_LOGE(TAG, "DGX_VSCREEN_DITHER takes a table of RGB888: dgx_vscreen8_rgb_to_screen16()");
        return false;
    }
    if (__builtin_expect((flags & (0xff00u | DGX_VSCREEN_SCALE_PART_)) == DGX_VSCREEN_SCALE(1.5), 1)) return true;
    ESP_LOGE(TAG, "a scale is a whole number or 1.5");
    return false;
}

static dgx_transfer_asked_t dgx_transfer_asked(uint32_t flags)
{
    dgx_transfer_asked_t asked;
    asked.transparent = (flags & DGX_VSCREEN_TRANSPARENT) != 0;
    asked.exact       = (flags & DGX_VSCREEN_EXACT) != 0;
    /* half again as large is 3 times and then half as large; dgx_transfer_scale_taken() let no other fraction through */
    asked.halved      = (flags & DGX_VSCREEN_SCALE_PART_) != 0;
    asked.scale       = asked.halved ? 3u : (flags >> 8) & 0xffu ? (uint8_t)((flags >> 8) & 0xffu) : 1u;
    /* SFX is a way of smoothing: its bit means nothing without DGX_VSCREEN_SMOOTH, which DGX_VSCREEN_SMOOTH_SFX holds */
    asked.smooth      = asked.scale < 2 || asked.scale > 4 || !(flags & DGX_VSCREEN_SMOOTH) ? 0 : flags & 8u ? DGX_BUS_SMOOTH_SFX : DGX_BUS_SMOOTH;
    asked.turn        = (uint8_t)((flags >> 16) & 7u);
    asked.weight      = dgx_alpha_weight(flags);
    return asked;
}

/*
 * The source made `scale` times as large and then turned is a picture, the
 * turned one. The region asked for is a rectangle of it, and its corner goes
 * to (x, y). What of that rectangle the turned picture has and the
 * destination has room for is put: the rectangle (x, y, w, h) of the
 * destination, its corner showing the point (u, v) of the turned picture.
 */
typedef struct {
    int     x, y, w, h;
    int32_t u, v;
    int32_t wide, high; /* the larger picture before it is turned */
    uint8_t scale, turn;
    uint8_t halved;
} dgx_transfer_place_t;

/* the same as dgx_transfer_place_far() below, in an int for coordinates near enough: a small sprite put many times costs less so */
static inline bool dgx_transfer_place_near(const dgx_screen_t *dst, const dgx_screen_t *src, int x, int y, int x_src, int y_src, int width,
                                           int height, const dgx_transfer_asked_t *asked, dgx_transfer_place_t *place)
{
    const int  n = asked->scale, wide = src->width * n, high = src->height * n;
    const bool swapped = asked->turn & 4u;
    const int  c0 = x_src * n, c1 = (x_src + width) * n, r0 = y_src * n, r1 = (y_src + height) * n;
    const int  cl = asked->turn & 1u ? wide - c1 : c0, ch = asked->turn & 1u ? wide - c0 : c1;
    const int  rl = asked->turn & 2u ? high - r1 : r0, rh = asked->turn & 2u ? high - r0 : r1;
    const int  ul = swapped ? rl : cl, uh = swapped ? rh : ch, vl = swapped ? cl : rl, vh = swapped ? ch : rh;
    const int  tw = swapped ? high : wide, th = swapped ? wide : high;
    int        left = x + ((ul > 0 ? ul : 0) - ul), right = x + ((uh < tw ? uh : tw) - ul);
    int        top = y + ((vl > 0 ? vl : 0) - vl), bottom = y + ((vh < th ? vh : th) - vl);
    if (left < dgx_clip_left(dst)) left = dgx_clip_left(dst);
    if (top < dgx_clip_top(dst)) top = dgx_clip_top(dst);
    if (right > dgx_clip_right(dst)) right = dgx_clip_right(dst);
    if (bottom > dgx_clip_bottom(dst)) bottom = dgx_clip_bottom(dst);
    if (right <= left || bottom <= top) return false;
    place->x = left, place->y = top, place->w = right - left, place->h = bottom - top;
    place->u = ul + (left - x), place->v = vl + (top - y);
    place->wide = wide, place->high = high;
    place->scale = asked->scale, place->turn = asked->turn;
    place->halved = 0;
    return true;
}

/*
 * Counted in 64 bits: a region or a place however far off is cut where it is,
 * and nothing overflows on the way. Out of line, as only a far one comes
 * here, or one half again as large: inlined, it made the usual place of a
 * small sprite slower on the ESP32.
 */
static __attribute__((noinline)) bool dgx_transfer_place_far(const dgx_screen_t *dst, const dgx_screen_t *src, int x, int y, int x_src, int y_src,
                                                             int width, int height, const dgx_transfer_asked_t *asked, dgx_transfer_place_t *place)
{
    /* halved, a size is rounded up, and a region has every pixel it has a part in: its start rounded down, its end up */
    const unsigned half = asked->halved;
    const int64_t  n = asked->scale, wide = ((int64_t)src->width * n + half) >> half, high = ((int64_t)src->height * n + half) >> half;
    const bool    swapped = asked->turn & 4u;
    /* the region in the larger picture, along its columns and along its rows, counted the way the turn takes them */
    const int64_t c0 = ((int64_t)x_src * n) >> half, c1 = (((int64_t)x_src + width) * n + half) >> half;
    const int64_t r0 = ((int64_t)y_src * n) >> half, r1 = (((int64_t)y_src + height) * n + half) >> half;
    const int64_t cl = asked->turn & 1u ? wide - c1 : c0, ch = asked->turn & 1u ? wide - c0 : c1;
    const int64_t rl = asked->turn & 2u ? high - r1 : r0, rh = asked->turn & 2u ? high - r0 : r1;
    /* the rectangle in the turned picture, and as much of it as that has */
    const int64_t ul = swapped ? rl : cl, uh = swapped ? rh : ch, vl = swapped ? cl : rl, vh = swapped ? ch : rh;
    const int64_t tw = swapped ? high : wide, th = swapped ? wide : high;
    int64_t       left = x + ((ul > 0 ? ul : 0) - ul), right = x + ((uh < tw ? uh : tw) - ul);
    int64_t       top = y + ((vl > 0 ? vl : 0) - vl), bottom = y + ((vh < th ? vh : th) - vl);
    /* and of the clip of the destination */
    if (left < dgx_clip_left(dst)) left = dgx_clip_left(dst);
    if (top < dgx_clip_top(dst)) top = dgx_clip_top(dst);
    if (right > dgx_clip_right(dst)) right = dgx_clip_right(dst);
    if (bottom > dgx_clip_bottom(dst)) bottom = dgx_clip_bottom(dst);
    if (right <= left || bottom <= top) return false;
    place->x = (int)left, place->y = (int)top, place->w = (int)(right - left), place->h = (int)(bottom - top);
    place->u = (int32_t)(ul + (left - x)), place->v = (int32_t)(vl + (top - y));
    place->wide = (int32_t)wide, place->high = (int32_t)high;
    place->scale = asked->scale, place->turn = asked->turn;
    place->halved = asked->halved;
    return true;
}

/* in the call itself, the far place out of line: a small sprite put many times does not pay for a call */
static inline __attribute__((always_inline)) bool dgx_transfer_place(const dgx_screen_t *dst, const dgx_screen_t *src, int x, int y, int x_src,
                                                                     int y_src, int width, int height, const dgx_transfer_asked_t *asked,
                                                                     dgx_transfer_place_t *place)
{
    if (width <= 0 || height <= 0) return false;
    /*
     * Coordinates within 2^21 either way: the end of a region, its start and
     * its width added, times a scale of up to 255, and what the place adds to
     * it stay within an int. Moved up by 2^21, each such one is below 2^22,
     * and so is what they make together bit by bit: one test, which the
     * usual place passes.
     */
    const uint32_t near = 1u << 21;
    const uint32_t all  = ((uint32_t)x + near) | ((uint32_t)y + near) | ((uint32_t)x_src + near) | ((uint32_t)y_src + near) |
                         ((uint32_t)width + near) | ((uint32_t)height + near);
    if (__builtin_expect(all < 2u * near && !asked->halved, 1)) return dgx_transfer_place_near(dst, src, x, y, x_src, y_src, width, height, asked, place);
    return dgx_transfer_place_far(dst, src, x, y, x_src, y_src, width, height, asked, place);
}

static inline bool dgx_transfer_virtual(const dgx_screen_t *scr)
{
    return scr->screen_subtype == DgxVirtualScreen || scr->screen_subtype == DgxVirtualBackScreen;
}

/* ------------------------------------------------------------------------- */
/*  The buffer of a bus in two halves: dgx_halves_priv.h                     */
/* ------------------------------------------------------------------------- */

/*
 * A row of pixels of `bytes` each into the halves, mixed on the way with
 * what lies under them by the alpha of the transfer, then with the overlay
 * layer of a 16-bit screen: the pixels from x on of the row y of the screen.
 */
static void dgx_vscreen_send_row_over(dgx_vscreen_halves_t *h, const uint8_t *src, uint32_t len, uint8_t bytes, const dgx_bus_overlay_t *overlay,
                                      const dgx_alpha_t *alpha, int x, int y)
{
    while (len) {
        const uint32_t room  = dgx_vscreen_halves_room(h);
        const uint32_t chunk = len < room ? len : room;
        memcpy(h->at, src, chunk);
        if (alpha) dgx_alpha_row_on(alpha, h->scr, h->at, x, y, chunk / bytes, bytes);
        if (overlay) dgx_overlay_row(overlay, h->at, x, y, (int)(chunk / 2u));
        x += (int)(chunk / bytes);
        h->at += chunk;
        src += chunk;
        len -= chunk;
        if (chunk == room) dgx_vscreen_halves_send(h);
    }
}

/* ------------------------------------------------------------------------- */
/*  The same depth, as it is or turned                                       */
/* ------------------------------------------------------------------------- */

/*
 * A display behind a bus that has a faster way than its window takes a
 * rectangle of a virtual screen as it lies in memory: whole bytes a pixel,
 * the same depth on both sides, the rectangle inside both screens. Returns
 * false when the pixels have to go through the window.
 */
static bool dgx_vscreen_rows_to_bus(dgx_screen_t *_scr_dst, int x_dst, int y_dst, dgx_vscreen_t *scr_src, int x_src, int y_src, int width, int height)
{
    if (_scr_dst->screen_subtype != DgxPhysicalScreenWithBus || _scr_dst->color_bits % 8u != 0) return false;
    dgx_bus_protocols_t *bus = ((dgx_screen_with_bus_t *)_scr_dst)->bus;
    if (!bus->write_rows) return false;
    const uint32_t bip = dgx_color_points_to_bytes(scr_src->base.color_bits, 1);
    return bus->write_rows(bus, (uint16_t)x_dst, (uint16_t)y_dst, (uint16_t)width, (uint16_t)height,
                           DGX_VSCR_PTR(scr_src, DGX_VSCR_OFFSET(scr_src, x_src, y_src)), (uint32_t)scr_src->base.width * bip);
}

/*
 * Does the bus send the `len` bytes at `from` where they lie? It answers for
 * an address, and all of them have to lie where its DMA reaches: it is asked
 * for the first one and for the 16 bytes that hold the last one, by the
 * address they start at, as a bus takes an address only from an alignment of
 * its own: a word of internal memory, 16 bytes of PSRAM where its DMA asks
 * them (a P4 under flash encryption). Memory changes what reaches it at 16
 * bytes at least, so the two answers hold for every byte between them.
 */
static bool dgx_vscreen_bus_sends(dgx_bus_protocols_t *bus, const uint8_t *from, uint32_t len)
{
    const uint8_t *last = (const uint8_t *)((uintptr_t)(from + len - 1u) & ~(uintptr_t)15u);
    if (last < from) last = from;
    return bus->sends_from && bus->sends_from(bus, from) && bus->sends_from(bus, last);
}

/*
 * A rectangle whose rows lie one after another in the virtual screen, its
 * whole rows or a single row, handed in one write to a display whose bus
 * sends from there by DMA as the pixels lie: no copy into the bus buffer,
 * the bus cuts the pixels into its transfers. The depth is the same on both
 * sides, a virtual screen keeps the byte order of the wire, and the picture
 * is not turned, so the rows go as they are. All of them have gone when this
 * returns, as through the halves.
 *
 * DMA from PSRAM can fall behind the wire. The bus then loses the pixels of
 * that transfer, and from then on it sends nothing from PSRAM: it refuses
 * the same bytes when it is asked again. A rectangle refused after it has
 * gone is put again by the caller through the halves, and false is returned.
 */
static bool dgx_vscreen_in_place_to_bus(dgx_screen_t *dst, int x_dst, int y_dst, dgx_vscreen_t *scr_src, int x_src, int y_src, int width, int height,
                                        uint8_t bytes)
{
    if (!dgx_transfer_bus_takes(dst, bytes)) return false;
    if (width != scr_src->base.width && height != 1) return false;
    if (!dst->set_area || !dst->write_area || !dst->wait) return false;
    dgx_bus_protocols_t *bus  = ((dgx_screen_with_bus_t *)dst)->bus;
    uint8_t             *from = DGX_VSCR_PTR(scr_src, DGX_VSCR_OFFSET(scr_src, x_src, y_src));
    const uint32_t       len  = (uint32_t)width * (uint32_t)height * bytes;
    if (!dgx_vscreen_bus_sends(bus, from, len)) return false;
    dst->wait(dst);
    dst->set_area(dst, (uint16_t)x_dst, (uint16_t)(x_dst + width - 1), (uint16_t)y_dst, (uint16_t)(y_dst + height - 1));
    dst->write_area(dst, from, len * 8u);
    dst->wait(dst);
    return dgx_vscreen_bus_sends(bus, from, len);
}

/*
 * n pixels of `bytes` each copied but for those of value 0, which leave the
 * destination as it was: a loop for every size, as a pixel of one is tested
 * and copied whole.
 */
static void dgx_transfer_copy_holes(uint8_t *restrict to, const uint8_t *restrict from, int n, uint8_t bytes)
{
    switch (bytes) {
    case 1:
        for (int i = 0; i < n; ++i)
            if (from[i]) to[i] = from[i];
        return;
    case 2:
        for (int i = 0; i < n; ++i, from += 2, to += 2)
            if (from[0] | from[1]) to[0] = from[0], to[1] = from[1];
        return;
    case 3:
        for (int i = 0; i < n; ++i, from += 3, to += 3)
            if (from[0] | from[1] | from[2]) to[0] = from[0], to[1] = from[1], to[2] = from[2];
        return;
    default:
        for (int i = 0; i < n; ++i, from += 4, to += 4)
            if (from[0] | from[1] | from[2] | from[3]) to[0] = from[0], to[1] = from[1], to[2] = from[2], to[3] = from[3];
        return;
    }
}

/*
 * n pixels of a row put into the memory of a virtual screen of `bits`, the
 * pixels from x on of its row y: those of value 0 left out when
 * transparent, mixed with what lies there by the alpha of the transfer, the
 * overlay layer of a 16-bit screen mixed in when there is one.
 */
static void dgx_transfer_row(uint8_t *restrict to, const uint8_t *restrict from, int n, uint8_t bytes, uint8_t bits, bool transparent,
                             const dgx_bus_overlay_t *over, const dgx_alpha_t *alpha, int x, int y)
{
    if (!over && !alpha) {
        if (transparent) dgx_transfer_copy_holes(to, from, n, bytes);
        else memcpy(to, from, (size_t)n * bytes);
        return;
    }
    if (!over && !transparent) {
        /* a crossfade: the row mixed with itself as it lies */
        dgx_alpha_row(to, to, from, (uint32_t)n, bits, alpha->weight);
        return;
    }
    for (int c = 0; c < n; ++c, from += bytes, to += bytes) {
        uint32_t color = dgx_vscreen_value(from, bytes);
        if (transparent && !color) continue;
        if (alpha) color = dgx_alpha_apply(alpha, bits, dgx_vscreen_value(to, bytes), color);
        if (over) color = dgx_overlay_pixel(over, x + c, y, (uint16_t)color);
        dgx_vscreen_put_value(to, bytes, color);
    }
}

/*
 * The same along one row of a screen put onto itself, where its pixels
 * would be read after they are put: they go through a copy a piece at a
 * time, from the end of the row they move towards.
 */
static void dgx_transfer_row_onto_itself(uint8_t *to, const uint8_t *from, int n, uint8_t bytes, uint8_t bits, bool transparent,
                                         const dgx_bus_overlay_t *over, const dgx_alpha_t *alpha, int x, int y)
{
    uint8_t    copy[256];
    const int  piece = (int)sizeof(copy) / 4; /* pixels of up to four bytes */
    const bool back  = to > from;
    for (int done = 0; done < n;) {
        const int k  = n - done < piece ? n - done : piece;
        const int at = back ? n - done - k : done;
        memcpy(copy, from + (size_t)at * bytes, (size_t)k * bytes);
        dgx_transfer_row(to + (size_t)at * bytes, copy, k, bytes, bits, transparent, over, alpha, x + at, y);
        done += k;
    }
}

/*
 * The source as it is, its pixel (u, v) at the corner of the rectangle. A
 * display whose bus takes rows of memory gets them so; one behind a window
 * gets them through the halves; a virtual screen of whole bytes a pixel is
 * copied a row at a time; anything else pixel by pixel. A transparent one
 * goes so to a virtual screen only: false is returned for a display then.
 */
static bool dgx_transfer_as_it_is(dgx_screen_t *dst, const dgx_transfer_place_t *p, dgx_screen_t *src, const dgx_bus_overlay_t *over,
                                  const dgx_alpha_t *alpha, bool transparent)
{
    dgx_vscreen_t *scr_src = (dgx_vscreen_t *)src;
    const int      sx = p->u, sy = p->v;
    const uint8_t  bytes = dgx_vscreen_pixel_bytes(src->color_bits);
    const bool     rows = bytes && dgx_vscreen_is_linear(src);
    /* a transparent picture goes to a display behind a window by its runs, the general way; to a display that is memory, pixel by pixel below */
    if (transparent && dst->screen_subtype == DgxPhysicalScreenWithBus && !dgx_screen_is_readable(dst)) return false;
    if (!transparent && !over && !alpha && rows && dgx_vscreen_rows_to_bus(dst, p->x, p->y, scr_src, sx, sy, p->w, p->h)) {
        /* the bus has taken the pixels as they lie in memory */
        return true;
    }
    if (!transparent && !over && !alpha && rows && dgx_vscreen_in_place_to_bus(dst, p->x, p->y, scr_src, sx, sy, p->w, p->h, bytes)) return true;
    /* through the halves: also a rectangle the bus has lost on its way from PSRAM, which is sent again so */
    if (rows && !transparent && dgx_transfer_bus_takes(dst, bytes)) {
        dgx_vscreen_halves_t halves;
        dgx_vscreen_halves_window(&halves, dst, p->x, p->y, p->w, p->h, bytes);
        for (int r = 0; r < p->h; ++r) {
            const uint8_t *from = DGX_VSCR_PTR(scr_src, DGX_VSCR_OFFSET(scr_src, sx, sy + r));
            if (over || alpha) dgx_vscreen_send_row_over(&halves, from, (uint32_t)p->w * bytes, bytes, over, alpha, p->x, p->y + r);
            else dgx_vscreen_send_row(&halves, from, (uint32_t)p->w * bytes);
        }
        dgx_vscreen_halves_end(&halves);
        return true;
    }
    if (rows && dgx_vscreen_is_linear(dst)) {
        dgx_vscreen_t *scr_dst = (dgx_vscreen_t *)dst;
        /*
         * A screen put onto itself further down goes from its last row up, so
         * that no row is read after it is put; put onto the same rows, every
         * row moves along itself.
         */
        const bool      up = dst == src && p->y > sy, along = dst == src && p->y == sy;
        const int       first = up ? p->h - 1 : 0, dy = up ? -1 : 1;
        const ptrdiff_t from_step = dy * (ptrdiff_t)src->width * bytes, to_step = dy * (ptrdiff_t)dst->width * bytes;
        const uint8_t  *from_row = DGX_VSCR_PTR(scr_src, DGX_VSCR_OFFSET(scr_src, sx, sy + first));
        uint8_t        *to_row   = DGX_VSCR_PTR(scr_dst, DGX_VSCR_OFFSET(scr_dst, p->x, p->y + first));
        for (int k = 0, y = p->y + first; k < p->h; ++k, y += dy, from_row += from_step, to_row += to_step) {
            if (!transparent && !over && !alpha) {
                /* memmove() of the ESP32 goes a byte at a time, memcpy() by words */
                if (along) memmove(to_row, from_row, (size_t)p->w * bytes);
                else memcpy(to_row, from_row, (size_t)p->w * bytes);
            } else if (along) {
                dgx_transfer_row_onto_itself(to_row, from_row, p->w, bytes, dst->color_bits, transparent, over, alpha, p->x, y);
            } else {
                dgx_transfer_row(to_row, from_row, p->w, bytes, dst->color_bits, transparent, over, alpha, p->x, y);
            }
        }
        return true;
    }
    /*
     * Pixel by pixel, the source read in place where it is memory. The place
     * is copied out first: after every call through the screen the compiler
     * would read it again.
     */
    const int     x = p->x, y = p->y, w = p->w, h = p->h;
    const uint8_t bits = src->color_bits;
    if (dst == src) {
        /*
         * A screen put onto itself, read through its calls as it is not rows
         * of whole bytes: from the side the rectangle moves to, its rows from
         * the bottom when it moves down and a row from the right when it moves
         * right, so that no pixel is read after it is put.
         */
        const bool up = y > sy, back = y == sy && x > sx;
        for (int k = 0; k < h; ++k) {
            const int r = up ? h - 1 - k : k;
            for (int j = 0; j < w; ++j) {
                const int c     = back ? w - 1 - j : j;
                uint32_t  color = src->get_pixel(src, sx + c, sy + r);
                if (transparent && !color) continue;
                if (alpha) color = dgx_alpha_pixel(alpha, dst, x + c, y + r, color);
                if (over) color = dgx_overlay_pixel(over, x + c, y + r, (uint16_t)color);
                dst->set_pixel(dst, x + c, y + r, color);
            }
        }
        return true;
    }
    for (int r = 0; r < h; ++r) {
        uint8_t *from = rows ? DGX_VSCR_PTR(scr_src, DGX_VSCR_OFFSET(scr_src, sx, sy + r)) : NULL;
        for (int c = 0; c < w; ++c) {
            uint32_t color = from ? dgx_read_buf_value(bits, &from, c) : src->get_pixel(src, sx + c, sy + r);
            if (transparent && !color) continue;
            if (alpha) color = dgx_alpha_pixel(alpha, dst, x + c, y + r, color);
            if (over) color = dgx_overlay_pixel(over, x + c, y + r, (uint16_t)color);
            dst->set_pixel(dst, x + c, y + r, color);
        }
    }
    return true;
}

/*
 * A turned source for a display behind a bus, not scaled and not
 * transparent. A pixel set alone costs such a display a window and a
 * transfer of its own, so the rectangle goes through one window: the rows of
 * the place it takes on the display, each gathered from the source in the
 * order the turn asks for and sent through the buffer of the bus. Along a
 * row of the display the source is walked by a step of its own, a pixel or a
 * row of it, forth or back. Returns false when the source is not rows of
 * whole bytes in memory, or the bus has no buffer for a pixel.
 */
static bool dgx_transfer_turned_to_bus(dgx_screen_t *dst, const dgx_transfer_place_t *p, dgx_screen_t *src, const dgx_bus_overlay_t *over,
                                       const dgx_alpha_t *alpha)
{
    if (dst->screen_subtype != DgxPhysicalScreenWithBus || !dgx_vscreen_is_linear(src)) return false;
    const size_t bip = dgx_vscreen_pixel_bytes(src->color_bits);
    if (!bip) return false;
    const dgx_vscreen_t *scr_src = (const dgx_vscreen_t *)src;
    dgx_bus_protocols_t *bus     = ((dgx_screen_with_bus_t *)dst)->bus;
    const size_t         pitch   = (size_t)src->width * bip;
    if (!bus->buffer || bus->buffer_len < bip || !dst->set_area || !dst->write_area || !dst->wait) return false;
    const bool swapped = p->turn & 4u, x_back = p->turn & 1u, y_back = p->turn & 2u;
    dgx_vscreen_halves_t halves;
    dgx_vscreen_halves_window(&halves, dst, p->x, p->y, p->w, p->h, (uint32_t)bip);
    for (int r = 0; r < p->h; ++r) {
        /* the pixel of the source the first pixel of this row of the display shows */
        const int32_t u = p->u, v = p->v + r;
        int32_t       sx, sy;
        ptrdiff_t     step;
        if (!swapped) {
            sx   = x_back ? p->wide - 1 - u : u;
            sy   = y_back ? p->high - 1 - v : v;
            step = x_back ? -(ptrdiff_t)bip : (ptrdiff_t)bip;
        } else {
            /* a row of the display runs down a column of the source */
            sx   = x_back ? p->wide - 1 - v : v;
            sy   = y_back ? p->high - 1 - u : u;
            step = y_back ? -(ptrdiff_t)pitch : (ptrdiff_t)pitch;
        }
        const uint8_t *from = scr_src->v_array + (size_t)sy * pitch + (size_t)sx * bip;
        for (int count = p->w, x = p->x; count;) {
            /* as many pixels as the half has room for, then the half is sent if it is full */
            const int room = (int)(dgx_vscreen_halves_room(&halves) / bip);
            const int n    = count < room ? count : room;
            uint8_t  *to   = halves.at;
            /* each size of a pixel its own loop: a loop over the bytes of every pixel costs as much again */
            switch (bip) {
            case 1:
                for (int i = 0; i < n; ++i, from += step) *to++ = from[0];
                break;
            case 2:
                for (int i = 0; i < n; ++i, from += step, to += 2) to[0] = from[0], to[1] = from[1];
                break;
            case 3:
                for (int i = 0; i < n; ++i, from += step, to += 3) to[0] = from[0], to[1] = from[1], to[2] = from[2];
                break;
            default:
                for (int i = 0; i < n; ++i, from += step, to += 4) to[0] = from[0], to[1] = from[1], to[2] = from[2], to[3] = from[3];
                break;
            }
            if (alpha) dgx_alpha_row_on(alpha, dst, halves.at, x, p->y + r, (uint32_t)n, (uint8_t)bip);
            if (over) dgx_overlay_row(over, halves.at, x, p->y + r, n);
            halves.at = to;
            count -= n;
            x += n;
            if (n == room) dgx_vscreen_halves_send(&halves);
        }
    }
    dgx_vscreen_halves_end(&halves);
    return true;
}

/*
 * A 16-bit picture to a display whose bus puts pictures itself, a DSI one:
 * as colors of 16 bits, made larger, turned, mixed with an overlay layer and
 * with what the display has, transparent, by ways of its own instead of
 * through the window. Not smoothed; mixed only where the display is read,
 * as black under the picture is mixed in the halves. Returns false when the
 * bus has not done it.
 */
static bool dgx_transfer16_by_bus(dgx_screen_t *dst, const dgx_transfer_place_t *p, dgx_screen_t *src, const dgx_bus_overlay_t *over,
                                  const dgx_alpha_t *alpha, const dgx_transfer_asked_t *asked)
{
    if (dst->screen_subtype != DgxPhysicalScreenWithBus || dst->color_bits != 16 || src->color_bits != 16) return false;
    if (asked->smooth || asked->halved || !dgx_vscreen_is_linear(src) || (alpha && !alpha->read)) return false;
    dgx_bus_protocols_t *bus = ((dgx_screen_with_bus_t *)dst)->bus;
    if (!bus->write_indexed) return false;
    const dgx_bus_indexed_t picture = {
        .pixels      = ((dgx_vscreen_t *)src)->v_array,
        .bytes       = 2,
        .pitch       = (uint32_t)src->width * 2u,
        .width       = (uint32_t)src->width,
        .height      = (uint32_t)src->height,
        .x           = (uint32_t)p->u,
        .y           = (uint32_t)p->v,
        .scale       = p->scale,
        .orientation = p->turn,
        .overlay     = over,
        .under       = alpha ? (uint8_t)(32u - alpha->weight) : 0u,
        .exact       = asked->exact,
        .transparent = asked->transparent,
    };
    return bus->write_indexed(bus, (uint16_t)p->x, (uint16_t)p->y, (uint16_t)p->w, (uint16_t)p->h, &picture);
}

/* ------------------------------------------------------------------------- */
/*  8 bits through a table, as it is                                         */
/* ------------------------------------------------------------------------- */

/*
 * Is the table two colors and what lies between them? It is when every color of it is not further
 * than 1 in red, in green and in blue from the straight way between its first color and its
 * last: a table a program has made for a pen with a soft edge, from the paper to the ink, however it
 * rounded. Such a table a bus with hardware that mixes two colors does not need: the first color, the
 * last one and the bytes of the screen are enough for it.
 */
static bool dgx_vscreen8_two_colors(const uint16_t *lut)
{
    static const uint8_t shift[3] = {11, 5, 0}, mask[3] = {31, 63, 31};
    for (int c = 0; c < 3; ++c) {
        const int from = (lut[0] >> shift[c]) & mask[c], way = ((lut[255] >> shift[c]) & mask[c]) - from;
        for (int a = 1; a < 255; ++a) {
            const int off = 255 * (((lut[a] >> shift[c]) & mask[c]) - from) - way * a;
            if (off > 255 || off < -255) return false;
        }
    }
    return true;
}

/* n indices made into colors of two bytes each, the high one first, as a display takes them */
static inline void dgx_vscreen8_lut_run(uint8_t *restrict to, const uint8_t *restrict ink, int n, const uint16_t *restrict lut)
{
    for (int i = 0; i < n; ++i) {
        const uint16_t color = lut[ink[i]];
        to[2 * i]            = (uint8_t)(color >> 8);
        to[2 * i + 1]        = (uint8_t)color;
    }
}

/*
 * n pixels of a row of indices made `scale` times as wide, from the pixel
 * `at` of the widened row on, into colors as dgx_vscreen8_lut_run() makes
 * them.
 */
static void dgx_vscreen8_lut_scaled(uint8_t *restrict to, const uint8_t *restrict ink, uint32_t at, int n, uint32_t scale, const uint16_t *restrict lut)
{
    if (scale == 1) {
        dgx_vscreen8_lut_run(to, ink + at, n, lut);
        return;
    }
    const uint8_t *index = ink + at / scale;
    uint32_t       run   = scale - at % scale;
    while (n > 0) {
        const int      k     = (int)run < n ? (int)run : n;
        const uint16_t color = lut[*index];
        for (int i = 0; i < k; ++i) {
            to[2 * i]     = (uint8_t)(color >> 8);
            to[2 * i + 1] = (uint8_t)color;
        }
        to += 2 * k;
        n -= k;
        ++index;
        run = scale;
    }
}

/*
 * An upright picture of indices in squares, not smoothed and not
 * transparent, to a display behind a bus: the colors of the next half are
 * made while the one before it goes to the display.
 */
static void dgx_transfer8_upright_to_bus(dgx_screen_t *dst, const dgx_transfer_place_t *p, const dgx_bus_indexed_t *picture, const dgx_alpha_t *alpha)
{
    const uint32_t       scale = p->scale, cut_x = (uint32_t)p->u % scale, cut_y = (uint32_t)p->v % scale;
    const uint8_t       *first = picture->pixels + (size_t)((uint32_t)p->v / scale) * picture->pitch + (uint32_t)p->u / scale;
    const uint16_t      *lut   = picture->lut;
    const uint32_t       row_bytes = 2u * (uint32_t)p->w;
    dgx_vscreen_halves_t halves;
    dgx_vscreen_halves_window(&halves, dst, p->x, p->y, p->w, p->h, 2u);
    const bool whole_rows = halves.len % row_bytes == 0;
    for (int br = 0; br < p->h; ++br) {
        const uint8_t *ink = first + ((uint32_t)br + cut_y) / scale * picture->pitch;
        if (whole_rows) {
            /* a row is never cut: the half is looked at after it */
            dgx_vscreen8_lut_scaled(halves.at, ink, cut_x, p->w, scale, lut);
            if (alpha) dgx_alpha_row_on(alpha, dst, halves.at, p->x, p->y + br, (uint32_t)p->w, 2u);
            if (picture->overlay) dgx_overlay_row(picture->overlay, halves.at, p->x, p->y + br, p->w);
            halves.at += row_bytes;
            if (!dgx_vscreen_halves_room(&halves)) dgx_vscreen_halves_send(&halves);
            continue;
        }
        for (int bc = 0; bc < p->w;) {
            /* as much of the row as the half has room for, then the half is sent if it is full */
            const int room = (int)(dgx_vscreen_halves_room(&halves) / 2u);
            const int n    = p->w - bc < room ? p->w - bc : room;
            dgx_vscreen8_lut_scaled(halves.at, ink, cut_x + (uint32_t)bc, n, scale, lut);
            if (alpha) dgx_alpha_row_on(alpha, dst, halves.at, p->x + bc, p->y + br, (uint32_t)n, 2u);
            if (picture->overlay) dgx_overlay_row(picture->overlay, halves.at, p->x + bc, p->y + br, n);
            halves.at += 2 * n;
            bc += n;
            if (n == room) dgx_vscreen_halves_send(&halves);
        }
    }
    dgx_vscreen_halves_end(&halves);
}

/*
 * A row of an upright picture of indices into the memory of a 16-bit virtual
 * screen, mixed with what lies there: n pixels, a pixel of the source a run
 * of `scale` of them, the first run `run` long. Without `unders` each run is
 * its color of the table by `weight`, with them `ink` by the weight of its
 * index, made ready once a run. A function of its own, called once a row:
 * inlined into the transfer, which has many values to keep, its loop kept
 * them on the stack and read them there for every pixel. On an ESP32 that
 * made a crossfade in memory 8 times as long as a plain put.
 */
static __attribute__((noinline)) void dgx_transfer8_mix_row(uint8_t *to, const uint8_t *from, int n, uint32_t run, uint32_t scale,
                                                            const uint16_t *lut, bool transparent, const uint8_t *unders, uint16_t ink,
                                                            uint32_t weight)
{
    if (scale == 1 && !unders) {
        /* the usual crossfade: a pixel of the source a pixel */
        const uint32_t under = 32u - weight;
        for (int i = 0; i < n; ++i, to += 2) {
            const uint8_t index = from[i];
            if (transparent && !index) continue;
            const uint32_t color = lut[index];
            const uint16_t mixed = dgx_bus_overlay_mix((uint16_t)(to[0] << 8 | to[1]), ((color | color << 16) & 0x07E0F81Fu) * weight, under);
            to[0] = (uint8_t)(mixed >> 8), to[1] = (uint8_t)mixed;
        }
        return;
    }
    for (int bc = 0; bc < n; ++from, run = scale) {
        const uint8_t  index = *from;
        int            k     = (int)run < n - bc ? (int)run : n - bc;
        const uint16_t color = unders ? ink : lut[index];
        const uint32_t w     = unders ? 32u - unders[lut[index] & 0xffu] : weight;
        /* a hole, or a pixel of a mask with no ink: what lies there stays */
        if ((transparent && !index) || !w) {
            bc += k, to += 2 * k;
            continue;
        }
        const uint32_t pre = ((color | (uint32_t)color << 16) & 0x07E0F81Fu) * w;
        for (; k; --k, ++bc, to += 2) {
            const uint16_t mixed = dgx_bus_overlay_mix((uint16_t)(to[0] << 8 | to[1]), pre, 32u - w);
            to[0] = (uint8_t)(mixed >> 8), to[1] = (uint8_t)mixed;
        }
    }
}

/*
 * An upright picture of indices in squares, not smoothed, into a virtual
 * screen of 16 bits a pixel: every pixel looked up where it lies, as a
 * point of a dot font is stamped many times a text, with nothing to set up.
 */
static void dgx_transfer8_upright_to_memory(dgx_screen_t *dst, const dgx_transfer_place_t *p, const dgx_bus_indexed_t *picture, bool transparent,
                                            const dgx_alpha_t *alpha)
{
    dgx_vscreen_t  *scr_dst = (dgx_vscreen_t *)dst;
    const uint32_t  scale = p->scale, cut_x = (uint32_t)p->u % scale, cut_y = (uint32_t)p->v % scale;
    const uint8_t  *first = picture->pixels + (size_t)((uint32_t)p->v / scale) * picture->pitch + (uint32_t)p->u / scale;
    const uint16_t *lut   = picture->lut;
    for (int br = 0; br < p->h; ++br) {
        const uint8_t *ink = first + ((uint32_t)br + cut_y) / scale * picture->pitch;
        uint8_t       *to  = DGX_VSCR_PTR(scr_dst, DGX_VSCR_OFFSET(scr_dst, p->x, p->y + br));
        if (alpha && !picture->overlay) {
            dgx_transfer8_mix_row(to, ink, p->w, scale - cut_x, scale, lut, transparent, alpha->unders, alpha->ink, alpha->weight);
            continue;
        }
        if (picture->overlay || alpha) {
            for (int bc = 0; bc < p->w; ++bc, to += 2) {
                const uint8_t index = ink[((uint32_t)bc + cut_x) / scale];
                if (transparent && !index) continue;
                uint16_t color = lut[index];
                if (alpha) color = (uint16_t)dgx_alpha_apply(alpha, 16u, (uint16_t)(to[0] << 8 | to[1]), color);
                if (picture->overlay) color = dgx_overlay_pixel(picture->overlay, p->x + bc, p->y + br, color);
                to[0] = (uint8_t)(color >> 8), to[1] = (uint8_t)color;
            }
            continue;
        }
        if (scale == 1) {
            for (int bc = 0; bc < p->w; ++bc, to += 2) {
                const uint8_t index = ink[bc];
                if (transparent && !index) continue;
                const uint16_t color = lut[index];
                to[0] = (uint8_t)(color >> 8), to[1] = (uint8_t)color;
            }
            continue;
        }
        /* the squares by runs of their pixels along the row */
        uint32_t run = scale - cut_x;
        for (int bc = 0; bc < p->w; ++ink, run = scale) {
            const uint8_t  index = *ink;
            const uint16_t color = lut[index];
            for (; run && bc < p->w; --run, ++bc, to += 2) {
                if (transparent && !index) continue;
                to[0] = (uint8_t)(color >> 8), to[1] = (uint8_t)color;
            }
        }
    }
}

/* the same pixel by pixel through the screen, the pixels of index 0 left out: for a display whose pixels are memory */
static void dgx_transfer8_upright_pixels(dgx_screen_t *dst, const dgx_transfer_place_t *p, const dgx_bus_indexed_t *picture, const dgx_alpha_t *alpha)
{
    /* copied out: after every call through the screen the compiler would read them again */
    const int                x = p->x, y = p->y, w = p->w, h = p->h;
    const uint32_t           scale = p->scale, cut_x = (uint32_t)p->u % scale, cut_y = (uint32_t)p->v % scale, pitch = picture->pitch;
    const uint16_t          *lut   = picture->lut;
    const dgx_bus_overlay_t *over  = picture->overlay;
    const uint8_t           *first = picture->pixels + (size_t)((uint32_t)p->v / scale) * pitch + (uint32_t)p->u / scale;
    if (scale == 1 && !over && !alpha) {
        /* the usual sprite: an index a pixel, nothing to mix in */
        for (int br = 0; br < h; ++br, first += pitch) {
            for (int bc = 0; bc < w; ++bc) {
                if (first[bc]) dst->set_pixel(dst, x + bc, y + br, lut[first[bc]]);
            }
        }
        return;
    }
    for (int br = 0; br < h; ++br) {
        const uint8_t *ink = first + ((uint32_t)br + cut_y) / scale * pitch;
        for (int bc = 0; bc < w; ++bc) {
            const uint8_t index = ink[scale == 1 ? (uint32_t)bc : ((uint32_t)bc + cut_x) / scale];
            if (!index) continue;
            uint32_t color = lut[index];
            if (alpha) color = dgx_alpha_pixel(alpha, dst, x + bc, y + br, color);
            dst->set_pixel(dst, x + bc, y + br, over ? dgx_overlay_pixel(over, x + bc, y + br, (uint16_t)color) : color);
        }
    }
}

/* ------------------------------------------------------------------------- */
/*  Any of it: a line of the larger picture for every row                    */
/* ------------------------------------------------------------------------- */

/*
 * The general way. A row of the destination is a line of the larger
 * picture, a row of it or a column of it, read forward or back; the next
 * row is the line next to it. The lines are made by the lines of scale.c,
 * of indices put through the table or of values put as they are, and a row
 * goes to the destination as it can take it: through the halves of a bus,
 * into the memory of a virtual screen, or pixel by pixel. A transparent row
 * goes to a display behind a window by its runs of pixels that are not 0, a
 * window each.
 */
typedef struct {
    union {
        dgx_scale_lines_t lines;
        dgx_scale_3_2_t   half_again; /* the picture half again as large: lines of colors or values */
    };
    bool              halved;
    bool              wire;   /* halved: the lines are of 16-bit pixels, the high byte first */
    const uint8_t    *put;    /* halved and transparent: 0 for a pixel of the line that is left out; else NULL */
    uint8_t          *scratch;
    const uint16_t   *lut;    /* lines of indices through it; NULL: lines of values */
    int32_t           at;     /* the line the first row of the rectangle is */
    int               across; /* the line of the next row: at + across */
    int               dir;    /* a row runs along its line forward (1) or back (-1) */
    uint32_t          count;  /* the points of a line: the width of the rectangle */
    uint8_t           bytes;  /* of a pixel as the destination takes it */
} dgx_transfer_rows_t;

static bool dgx_transfer_rows_begin(dgx_transfer_rows_t *t, const dgx_transfer_place_t *p, const dgx_bus_indexed_t *picture,
                                    const dgx_scale_source_t *source, uint8_t smooth, uint8_t bytes, uint8_t bits, bool transparent)
{
    const bool swapped = p->turn & 4u, x_back = p->turn & 1u, y_back = p->turn & 2u;
    /* along a row of the destination the turned picture runs along u: a row of the larger one, or a column of it when swapped */
    const bool    back  = swapped ? y_back : x_back;
    const int32_t along = swapped ? p->high : p->wide, first = back ? along - 1 - p->u : p->u;
    const int32_t from  = back ? first - (p->w - 1) : first;
    /* across the rows v runs: the rows of the larger picture, or its columns */
    const bool across_back = swapped ? x_back : y_back;
    t->at                  = across_back ? (swapped ? p->wide : p->high) - 1 - p->v : p->v;
    t->across              = across_back ? -1 : 1;
    t->dir                 = back ? -1 : 1;
    t->count               = (uint32_t)p->w;
    t->bytes               = bytes;
    t->halved              = p->halved;
    t->put                 = NULL;
    t->wire                = false;
    /* halved, the lines are of colors: the table is looked up before they are mixed */
    t->lut                 = picture && !p->halved ? picture->lut : NULL;
    t->scratch = malloc(p->halved ? dgx_scale_3_2_scratch(t->count, picture ? 1u : 4u, transparent)
                                  : dgx_scale_scratch(p->scale, smooth, t->count, picture ? 1u : 4u));
    if (!t->scratch) {
        ESP_LOGE(TAG, "no memory for the lines of a transfer %d wide", p->w);
        return false;
    }
    if (p->halved) {
        /* the indices of a mask are amounts of its ink: they are mixed, 8 bits each, not the colors of a table */
        const bool amounts = picture && picture->unders;
        dgx_scale_3_2_begin(&t->half_again, picture, source, picture && !amounts ? picture->lut : NULL, amounts ? 8u : bits, transparent, smooth, swapped,
                            from, t->count, t->scratch);
        t->wire = t->half_again.wire;
    } else if (picture) dgx_scale_lines_begin(&t->lines, picture, swapped, from, t->count, t->scratch);
    else dgx_scale_values_begin(&t->lines, source, p->scale, smooth, swapped, from, t->count, t->scratch);
    return true;
}

/* the line of the row r of the rectangle */
static inline const void *dgx_transfer_line(dgx_transfer_rows_t *t, int r)
{
    const int32_t at = t->at + r * t->across;
    if (t->halved) return dgx_scale_3_2_line(&t->half_again, at, &t->put);
    return t->lut ? (const void *)dgx_scale_line(&t->lines, at) : (const void *)dgx_scale_values(&t->lines, at);
}

/* the pixel i of a row: its index or its value, or whether it is put; 0 for a pixel a transparent transfer leaves out */
static inline uint32_t dgx_transfer_key(const dgx_transfer_rows_t *t, const void *line, uint32_t i)
{
    const uint32_t point = t->dir > 0 ? i : t->count - 1u - i;
    if (t->put) return t->put[point];
    return t->lut ? ((const uint8_t *)line)[point] : ((const uint32_t *)line)[point];
}

/* the color or the value of the pixel i */
static inline uint32_t dgx_transfer_color(const dgx_transfer_rows_t *t, const void *line, uint32_t i)
{
    const uint32_t point = t->dir > 0 ? i : t->count - 1u - i;
    if (t->wire) return dgx_vscreen_value((const uint8_t *)line + 2u * point, 2);
    return t->lut ? t->lut[((const uint8_t *)line)[point]] : ((const uint32_t *)line)[point];
}

/* n pixels of a row from its pixel i on, the high byte of each first, as a display takes them and a virtual screen keeps them */
static void dgx_transfer_pixels(const dgx_transfer_rows_t *t, const void *line, uint32_t i, uint32_t n, uint8_t *to)
{
    if (t->lut && t->dir > 0) {
        dgx_vscreen8_lut_run(to, (const uint8_t *)line + i, (int)n, t->lut);
        return;
    }
    if (t->wire && t->dir > 0) {
        memcpy(to, (const uint8_t *)line + 2u * i, 2u * (size_t)n);
        return;
    }
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t color = dgx_transfer_color(t, line, i + k);
        dgx_vscreen_put_value(to, t->bytes, color);
        to += t->bytes;
    }
}

/* the pixels i .. i + n - 1 of the row r through the window of a display, the window being set already */
static void dgx_transfer_send(dgx_transfer_rows_t *t, dgx_vscreen_halves_t *halves, const void *line, uint32_t i, uint32_t n, int x, int y,
                              const dgx_bus_overlay_t *over, const dgx_alpha_t *alpha)
{
    while (n) {
        const uint32_t room  = dgx_vscreen_halves_room(halves) / t->bytes;
        const uint32_t chunk = n < room ? n : room;
        dgx_transfer_pixels(t, line, i, chunk, halves->at);
        if (alpha) dgx_alpha_row_on(alpha, halves->scr, halves->at, x, y, chunk, t->bytes);
        if (over) dgx_overlay_row(over, halves->at, x, y, (int)chunk);
        halves->at += chunk * t->bytes;
        i += chunk, x += (int)chunk, n -= chunk;
        if (chunk == room) dgx_vscreen_halves_send(halves);
    }
}

/*
 * A line of indices of a turned, smoothed or larger picture into the memory
 * of a 16-bit virtual screen, mixed with what lies there as by
 * dgx_transfer8_mix_row(): n points of `line`, forward or, with `dir` -1,
 * from its end back. A function of its own for the same reason.
 */
static __attribute__((noinline)) void dgx_transfer8_mix_line(uint8_t *to, const uint8_t *line, uint32_t n, int dir, const uint16_t *lut,
                                                             bool transparent, const uint8_t *unders, uint16_t ink, uint32_t weight)
{
    const uint8_t *from = dir > 0 ? line : line + n - 1u;
    for (uint32_t i = 0; i < n; ++i, from += dir, to += 2) {
        const uint8_t index = *from;
        if (transparent && !index) continue;
        const uint32_t color = unders ? ink : lut[index];
        const uint32_t w     = unders ? 32u - unders[lut[index] & 0xffu] : weight;
        if (!w) continue; /* a pixel of a mask with no ink */
        const uint16_t mixed = dgx_bus_overlay_mix((uint16_t)(to[0] << 8 | to[1]), ((color | color << 16) & 0x07E0F81Fu) * w, 32u - w);
        to[0] = (uint8_t)(mixed >> 8), to[1] = (uint8_t)mixed;
    }
}

static void dgx_transfer_rows(dgx_screen_t *dst, const dgx_transfer_place_t *p, dgx_transfer_rows_t *t, bool transparent,
                              const dgx_bus_overlay_t *over, const dgx_alpha_t *alpha)
{
    /*
     * A transparent picture goes to a display behind a window by its runs, a
     * window each, which costs less than a window a pixel; to a display whose
     * pixels are memory at hand, a DSI one, a pixel at a time, which costs
     * less than a window.
     */
    if (dgx_transfer_bus_takes(dst, t->bytes) && !(transparent && dgx_screen_is_readable(dst))) {
        if (!transparent) {
            dgx_vscreen_halves_t halves;
            dgx_vscreen_halves_window(&halves, dst, p->x, p->y, p->w, p->h, t->bytes);
            for (int r = 0; r < p->h; ++r) dgx_transfer_send(t, &halves, dgx_transfer_line(t, r), 0, t->count, p->x, p->y + r, over, alpha);
            dgx_vscreen_halves_end(&halves);
            return;
        }
        for (int r = 0; r < p->h; ++r) {
            const void *line = dgx_transfer_line(t, r);
            for (uint32_t i = 0; i < t->count;) {
                /* a run of pixels that are put, a window of its own */
                while (i < t->count && !dgx_transfer_key(t, line, i)) ++i;
                uint32_t end = i;
                while (end < t->count && dgx_transfer_key(t, line, end)) ++end;
                if (end == i) break;
                dgx_vscreen_halves_t halves;
                dgx_vscreen_halves_window(&halves, dst, p->x + (int)i, p->y + r, (int)(end - i), 1, t->bytes);
                dgx_transfer_send(t, &halves, line, i, end - i, p->x + (int)i, p->y + r, over, alpha);
                dgx_vscreen_halves_end(&halves);
                i = end;
            }
        }
        return;
    }
    if (t->bytes && dgx_vscreen_is_linear(dst) && dgx_vscreen_pixel_bytes(dst->color_bits) == t->bytes) {
        dgx_vscreen_t *scr_dst = (dgx_vscreen_t *)dst;
        for (int r = 0; r < p->h; ++r) {
            const void *line = dgx_transfer_line(t, r);
            uint8_t    *to   = DGX_VSCR_PTR(scr_dst, DGX_VSCR_OFFSET(scr_dst, p->x, p->y + r));
            if (!transparent && !over && !alpha) {
                dgx_transfer_pixels(t, line, 0, t->count, to);
                continue;
            }
            if (alpha && !over && t->lut && dst->color_bits == 16) {
                dgx_transfer8_mix_line(to, (const uint8_t *)line, t->count, t->dir, t->lut, transparent, alpha->unders, alpha->ink, alpha->weight);
                continue;
            }
            for (uint32_t i = 0; i < t->count; ++i, to += t->bytes) {
                if (transparent && !dgx_transfer_key(t, line, i)) continue;
                uint32_t color = dgx_transfer_color(t, line, i);
                if (alpha) color = dgx_alpha_apply(alpha, dst->color_bits, dgx_vscreen_value(to, t->bytes), color);
                if (over) color = dgx_overlay_pixel(over, p->x + (int)i, p->y + r, (uint16_t)color);
                dgx_vscreen_put_value(to, t->bytes, color);
            }
        }
        return;
    }
    /* pixel by pixel; what a pixel is read with is copied out, as after every call through the screen the compiler would read it again */
    const int       x = p->x, y = p->y, h = p->h;
    const uint32_t  count   = t->count;
    const bool      forward = t->dir > 0;
    const uint16_t *lut     = t->lut;
    for (int r = 0; r < h; ++r) {
        const void *line = dgx_transfer_line(t, r);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t point = forward ? i : count - 1u - i;
            const uint32_t key   = lut       ? ((const uint8_t *)line)[point]
                                   : t->wire ? dgx_vscreen_value((const uint8_t *)line + 2u * point, 2)
                                             : ((const uint32_t *)line)[point];
            if (transparent && !(t->put ? t->put[point] : key)) continue;
            uint32_t color = lut ? lut[key] : key;
            if (alpha) color = dgx_alpha_pixel(alpha, dst, x + (int)i, y + r, color);
            if (over) color = dgx_overlay_pixel(over, x + (int)i, y + r, (uint16_t)color);
            dst->set_pixel(dst, x + (int)i, y + r, color);
        }
    }
}

/*
 * Squares of a 16-bit picture: every pixel n times along a row, taken by a
 * step of its own, a pixel of the source or a row of it, forth or back. Both
 * the source and the destination keep the high byte of a pixel first, so the
 * pixels go as they lie, two bytes at once. `run` is what is left of the
 * square at `from`: a row goes on in the next call where it stopped.
 */
typedef uint32_t __attribute__((may_alias)) dgx_two_pixels_t;

typedef struct {
    const uint16_t *from;
    ptrdiff_t       step;
    uint32_t        n, run;
} dgx_squares16_t;

static __attribute__((noinline)) void dgx_squares16(dgx_squares16_t *s, uint16_t *to, uint32_t count)
{
    const uint16_t *from = s->from;
    const ptrdiff_t step = s->step;
    const uint32_t  n    = s->n;
    uint32_t        run  = s->run;
    if (n == 1) {
        for (; count; --count, from += step) *to++ = *from;
    } else if (n == 2) {
        if (run == 1 && count) *to++ = *from, from += step, run = 2, --count;
        if ((uintptr_t)to & 2u) {
            for (; count >= 2; count -= 2, from += step, to += 2) to[0] = to[1] = *from;
        } else {
            for (; count >= 2; count -= 2, from += step, to += 2) *(dgx_two_pixels_t *)(void *)to = *from * 0x10001u;
        }
        if (count) *to = *from, run = 1;
    } else {
        while (count) {
            const uint32_t k     = run < count ? run : count;
            const uint16_t color = *from;
            for (uint32_t i = 0; i < k; ++i) *to++ = color;
            count -= k, run -= k;
            if (!run) from += step, run = n;
        }
    }
    s->from = from;
    s->run  = run;
}

/*
 * A 16-bit picture in memory, larger or turned, of squares, put whole: into
 * the memory of a virtual screen or through the halves of a bus. A row equal
 * to the one before is a copy of it in memory, and is made again for a bus.
 * Returns false when it goes another way.
 */
static bool dgx_transfer16_squares(dgx_screen_t *dst, const dgx_transfer_place_t *p, dgx_screen_t *src)
{
    if (src->color_bits != 16 || !dgx_vscreen_is_linear(src)) return false;
    const uint16_t *first = (const uint16_t *)(const void *)((dgx_vscreen_t *)src)->v_array;
    const bool      bus   = dgx_transfer_bus_takes(dst, 2);
    if ((uintptr_t)first & 1u) return false;
    if (bus ? (uintptr_t)((dgx_screen_with_bus_t *)dst)->bus->buffer & 1u
            : !dgx_vscreen_is_linear(dst) || (uintptr_t)((dgx_vscreen_t *)dst)->v_array & 1u)
        return false;
    const bool    swapped = p->turn & 4u, x_back = p->turn & 1u, y_back = p->turn & 2u;
    const int32_t n = p->scale, pitch = src->width;
    /* along a row of the destination, and from one row to the next: what the first point is, which way, and how far apart its pixels lie */
    const bool    along_back = swapped ? y_back : x_back, across_back = swapped ? x_back : y_back;
    const int32_t along  = along_back ? (swapped ? p->high : p->wide) - 1 - p->u : p->u;
    const int32_t across = across_back ? (swapped ? p->wide : p->high) - 1 - p->v : p->v;
    const int32_t along_pitch = swapped ? pitch : 1, across_pitch = swapped ? 1 : pitch;
    const int32_t point = along / n, cut = along - point * n;
    dgx_vscreen_halves_t halves = {0};
    if (bus) dgx_vscreen_halves_window(&halves, dst, p->x, p->y, p->w, p->h, 2);
    int32_t line = across / n, left = across_back ? across - line * n + 1 : (line + 1) * n - across;
    bool    fresh = true;
    for (int r = 0; r < p->h; ++r) {
        dgx_squares16_t s = {.from = first + (size_t)line * (size_t)across_pitch + (size_t)point * (size_t)along_pitch,
                             .step = along_back ? -(ptrdiff_t)along_pitch : (ptrdiff_t)along_pitch,
                             .n    = (uint32_t)n,
                             .run  = (uint32_t)(along_back ? cut + 1 : n - cut)};
        if (bus) {
            for (uint32_t count = (uint32_t)p->w; count;) {
                const uint32_t room = dgx_vscreen_halves_room(&halves) / 2u, k = count < room ? count : room;
                dgx_squares16(&s, (uint16_t *)(void *)halves.at, k);
                halves.at += k * 2u;
                count -= k;
                if (k == room) dgx_vscreen_halves_send(&halves);
            }
        } else {
            uint8_t *to = DGX_VSCR_PTR((dgx_vscreen_t *)dst, DGX_VSCR_OFFSET((dgx_vscreen_t *)dst, p->x, p->y + r));
            if (fresh) dgx_squares16(&s, (uint16_t *)(void *)to, (uint32_t)p->w);
            else memcpy(to, to - (size_t)dst->width * 2u, (size_t)p->w * 2u);
        }
        fresh = !--left;
        if (fresh) line += across_back ? -1 : 1, left = n;
    }
    if (bus) dgx_vscreen_halves_end(&halves);
    return true;
}

/* ------------------------------------------------------------------------- */
/*  8 bits through a table of RGB888                                         */
/* ------------------------------------------------------------------------- */

/* the colors of a transfer through RGB888: `fine` holds them ready for the dither, NULL when each is made where it is put */
typedef struct {
    const uint8_t (*rgb)[3];
    const uint32_t *fine;
    bool            dithered; /* else they are cut down to 16 bits */
} dgx_exact_t;

/* the indices of a row as its pixels go: each `scale` times, `left` of the first one */
typedef struct {
    const uint8_t *at;
    int            step;
    uint32_t       scale, left;
} dgx_exact_walk_t;

static inline uint8_t dgx_exact_next(dgx_exact_walk_t *w)
{
    const uint8_t index = *w->at;
    if (!--w->left) w->at += w->step, w->left = w->scale;
    return index;
}

/* the color of an index at the pixel (x, y) of the destination, RGB565 */
DGX_ASIDE static uint16_t dgx_exact_pixel(const dgx_exact_t *c, uint8_t index, int x, int y)
{
    const uint8_t *rgb = c->rgb[index];
    if (!c->dithered) return (uint16_t)dgx_rgb_to_16(rgb[0], rgb[1], rgb[2]);
    return dgx_dither_565((c->fine ? c->fine[index] : dgx_dither_color(rgb[0], rgb[1], rgb[2])) + dgx_dither_at(x, y));
}

/* n pixels of the row y from x on, the high byte of each first; a pixel of index 0 left out when transparent */
static inline __attribute__((always_inline)) void dgx_exact_row_of(uint8_t *to, dgx_exact_walk_t *w, uint32_t n, const dgx_exact_t *c, int x, int y,
                                                                   bool transparent)
{
    if (c->fine && w->scale == 1) {
        uint32_t threshold[4];
        dgx_dither_row(threshold, x, y);
        const uint32_t *const fine = c->fine;
        const uint8_t        *at   = w->at;
        const int             step = w->step;
        for (uint32_t i = 0; i < n; ++i, at += step, to += 2) {
            const uint8_t index = *at;
            if (transparent && !index) continue;
            const uint16_t color = dgx_dither_565(fine[index] + threshold[i & 3u]);
            to[0] = (uint8_t)(color >> 8), to[1] = (uint8_t)color;
        }
        w->at = at;
        return;
    }
    for (uint32_t i = 0; i < n; ++i, to += 2) {
        const uint8_t index = dgx_exact_next(w);
        if (transparent && !index) continue;
        const uint16_t color = dgx_exact_pixel(c, index, x + (int)i, y);
        to[0] = (uint8_t)(color >> 8), to[1] = (uint8_t)color;
    }
}

DGX_ASIDE static void dgx_exact_row(uint8_t *to, dgx_exact_walk_t *w, uint32_t n, const dgx_exact_t *c, int x, int y)
{
    dgx_exact_row_of(to, w, n, c, x, y, false);
}

DGX_ASIDE static void dgx_exact_row_holes(uint8_t *to, dgx_exact_walk_t *w, uint32_t n, const dgx_exact_t *c, int x, int y)
{
    dgx_exact_row_of(to, w, n, c, x, y, true);
}

/* the same into the memory of a virtual screen, mixed with what lies there and with the overlay layer */
DGX_ASIDE static void dgx_exact_row_mixed(uint8_t *to, dgx_exact_walk_t *w, uint32_t n, const dgx_exact_t *c, int x, int y,
                                                          bool transparent, const dgx_bus_overlay_t *over, const dgx_alpha_t *alpha)
{
    for (uint32_t i = 0; i < n; ++i, ++x, to += 2) {
        const uint8_t index = dgx_exact_next(w);
        if (transparent && !index) continue;
        uint16_t color = dgx_exact_pixel(c, index, x, y);
        if (alpha) color = (uint16_t)dgx_alpha_apply(alpha, 16u, (uint16_t)(to[0] << 8 | to[1]), color);
        if (over) color = dgx_overlay_pixel(over, x, y, color);
        to[0] = (uint8_t)(color >> 8), to[1] = (uint8_t)color;
    }
}

/* n pixels of the row y from x on through the window of a display, the window being set already */
DGX_ASIDE static void dgx_exact_send(dgx_vscreen_halves_t *halves, dgx_exact_walk_t *w, uint32_t n, const dgx_exact_t *c, int x, int y,
                           const dgx_bus_overlay_t *over, const dgx_alpha_t *alpha)
{
    while (n) {
        const uint32_t room = dgx_vscreen_halves_room(halves) / 2u, chunk = n < room ? n : room;
        dgx_exact_row(halves->at, w, chunk, c, x, y);
        if (alpha) dgx_alpha_row_on(alpha, halves->scr, halves->at, x, y, chunk, 2u);
        if (over) dgx_overlay_row(over, halves->at, x, y, (int)chunk);
        halves->at += 2u * chunk;
        x += (int)chunk, n -= chunk;
        if (chunk == room) dgx_vscreen_halves_send(halves);
    }
}

/*
 * A picture of indices through colors of RGB888, every way the transfers
 * above take one but half again as large: into the memory of a virtual
 * screen, through the window of a display, the whole or a window for each run
 * of a transparent one, or pixel by pixel. The grain goes by the pixels of
 * the destination, so no row is a copy of another.
 */
static esp_err_t dgx_exact_transfer(dgx_screen_t *dst, const dgx_transfer_place_t *p, const dgx_bus_indexed_t *picture, const dgx_exact_t *c,
                                    bool transparent, const dgx_alpha_t *alpha)
{
    const dgx_bus_overlay_t *over  = picture->overlay;
    const uint32_t           scale = p->scale, cut_x = (uint32_t)p->u % scale, cut_y = (uint32_t)p->v % scale, n = (uint32_t)p->w;
    const uint8_t           *first = picture->pixels + (size_t)((uint32_t)p->v / scale) * picture->pitch + (uint32_t)p->u / scale;
    /* turned or smoothed, the rows are the lines of the larger picture */
    dgx_transfer_rows_t rows  = {0};
    const bool          lines = p->turn || picture->smooth;
    if (lines && !dgx_transfer_rows_begin(&rows, p, picture, NULL, picture->smooth, 2u, 16u, transparent)) return ESP_ERR_NO_MEM;
    const bool bus    = dgx_transfer_bus_takes(dst, 2) && !(transparent && dgx_screen_is_readable(dst));
    const bool memory = !bus && dgx_vscreen_is_linear(dst);
    dgx_vscreen_halves_t halves;
    if (bus && !transparent) dgx_vscreen_halves_window(&halves, dst, p->x, p->y, p->w, p->h, 2u);
    for (int r = 0; r < p->h; ++r) {
        const int        y = p->y + r;
        dgx_exact_walk_t w;
        if (lines) {
            const uint8_t *line = dgx_scale_line(&rows.lines, rows.at + r * rows.across);
            w                   = (dgx_exact_walk_t){.at = rows.dir > 0 ? line : line + n - 1u, .step = rows.dir, .scale = 1u, .left = 1u};
        } else {
            w = (dgx_exact_walk_t){.at = first + ((uint32_t)r + cut_y) / scale * picture->pitch, .step = 1, .scale = scale, .left = scale - cut_x};
        }
        if (memory) {
            uint8_t *to = DGX_VSCR_PTR((dgx_vscreen_t *)dst, DGX_VSCR_OFFSET((dgx_vscreen_t *)dst, p->x, y));
            if (alpha || over) dgx_exact_row_mixed(to, &w, n, c, p->x, y, transparent, over, alpha);
            else (transparent ? dgx_exact_row_holes : dgx_exact_row)(to, &w, n, c, p->x, y);
        } else if (bus && !transparent) {
            dgx_exact_send(&halves, &w, n, c, p->x, y, over, alpha);
        } else if (bus) {
            for (uint32_t i = 0; i < n;) {
                /* a run of pixels that are put, a window of its own */
                dgx_exact_walk_t ahead = w;
                uint32_t         end   = i;
                if (!dgx_exact_next(&ahead)) {
                    w = ahead, ++i;
                    continue;
                }
                do ++end;
                while (end < n && dgx_exact_next(&ahead));
                dgx_vscreen_halves_window(&halves, dst, p->x + (int)i, y, (int)(end - i), 1, 2u);
                dgx_exact_send(&halves, &w, end - i, c, p->x + (int)i, y, over, alpha);
                dgx_vscreen_halves_end(&halves);
                i = end;
            }
        } else {
            for (int x = p->x; x < p->x + p->w; ++x) {
                const uint8_t index = dgx_exact_next(&w);
                if (transparent && !index) continue;
                uint32_t color = dgx_exact_pixel(c, index, x, y);
                if (alpha) color = dgx_alpha_pixel(alpha, dst, x, y, color);
                dst->set_pixel(dst, x, y, over ? dgx_overlay_pixel(over, x, y, (uint16_t)color) : color);
            }
        }
    }
    if (bus && !transparent) dgx_vscreen_halves_end(&halves);
    if (lines) free(rows.scratch);
    return ESP_OK;
}

/* ------------------------------------------------------------------------- */
/*  The calls                                                                */
/* ------------------------------------------------------------------------- */

/*
 * A screen put onto itself made larger or turned would read rows it has
 * already put. The part of it the place shows, with the pixels around it
 * that smoothing looks at, is put aside into a screen of its own first, and
 * the transfer is made from there. Returns ESP_ERR_NOT_FOUND when the place
 * does not cover any of that, and nothing needs to be put aside; else how
 * the transfer went.
 */
static esp_err_t dgx_transfer_aside(dgx_screen_t *scr, int x_dst, int y_dst, int x_src, int y_src, int width, int height, uint32_t flags,
                               const dgx_transfer_asked_t *asked, const dgx_transfer_place_t *p)
{
    /* the place along the columns and the rows of the larger picture, flipped back as the turn flipped them */
    const bool swapped = p->turn & 4u;
    int32_t    cl = swapped ? p->v : p->u, ch = cl + (swapped ? p->h : p->w);
    int32_t    rl = swapped ? p->u : p->v, rh = rl + (swapped ? p->w : p->h);
    if (p->turn & 1u) {
        const int32_t f = cl;
        cl = p->wide - ch, ch = p->wide - f;
    }
    if (p->turn & 2u) {
        const int32_t f = rl;
        rl = p->high - rh, rh = p->high - f;
    }
    /* in pixels of the source, inside it */
    const int32_t n = p->scale, reach = asked->smooth ? 2 : 0;
    int           x0, y0;
    if (p->halved) {
        /* a pixel is two of the picture 3 times as large; the pixels of a source start anew only at its even ones */
        cl *= 2, ch *= 2, rl *= 2, rh *= 2;
    }
    x0 = cl / n - reach > 0 ? (int)(cl / n - reach) : 0, y0 = rl / n - reach > 0 ? (int)(rl / n - reach) : 0;
    if (p->halved) x0 &= ~1, y0 &= ~1;
    const int     x1 = (ch + n - 1) / n + reach < scr->width ? (int)((ch + n - 1) / n + reach) : scr->width;
    const int     y1 = (rh + n - 1) / n + reach < scr->height ? (int)((rh + n - 1) / n + reach) : scr->height;
    if (x1 <= p->x || p->x + p->w <= x0 || y1 <= p->y || p->y + p->h <= y0) return ESP_ERR_NOT_FOUND;
    dgx_screen_t *aside = dgx_vscreen_init(x1 - x0, y1 - y0, scr->color_bits, scr->rgb_order);
    if (!aside) {
        ESP_LOGE(TAG, "no memory to put aside %dx%d pixels of a screen put onto itself", x1 - x0, y1 - y0);
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = dgx_vscreen_region_to_screen(aside, 0, 0, scr, x0, y0, x1 - x0, y1 - y0, 0u);
    /* the region where it now lies: every pixel of it lands where it would have, and what is not aside the place did not show */
    if (err == ESP_OK) err = dgx_vscreen_region_to_screen(scr, x_dst, y_dst, aside, x_src - x0, y_src - y0, width, height, flags);
    dgx_screen_destroy(&aside);
    return err;
}

esp_err_t dgx_vscreen_region_to_screen(dgx_screen_t *_scr_dst, int x_dst, int y_dst, dgx_screen_t *_scr_src, int x_src, int y_src, int width,
                                       int height, uint32_t flags)
{
    if (_scr_dst->color_bits != _scr_src->color_bits) {
        ESP_LOGE(TAG, "dgx_vscreen_to_screen: source color bits %d != destination %d", _scr_src->color_bits, _scr_dst->color_bits);
        return ESP_ERR_INVALID_ARG;
    }
    if (!dgx_transfer_virtual(_scr_src)) {
        ESP_LOGE(TAG, "dgx_vscreen_to_screen: source is not virtual");
        return ESP_ERR_INVALID_ARG;
    }
    if (!dgx_transfer_scale_taken(flags)) return ESP_ERR_INVALID_ARG;
    const dgx_transfer_asked_t asked = dgx_transfer_asked(flags);
    dgx_transfer_place_t       p;
    if (!dgx_transfer_place(_scr_dst, _scr_src, x_dst, y_dst, x_src, y_src, width, height, &asked, &p)) return ESP_OK;
    /* the alpha of the transfer: what lies under is read where the destination can be, black under it elsewhere */
    const dgx_alpha_t  alpha_of = {.weight = asked.weight, .read = dgx_screen_is_readable(_scr_dst)};
    const dgx_alpha_t *alpha    = asked.weight < 32u ? &alpha_of : NULL;
    if (alpha && !alpha->weight && alpha->read) return ESP_OK; /* nothing of the picture, and what lies under stays */
    if (_scr_dst == _scr_src && (p.scale > 1 || p.turn)) {
        const esp_err_t aside = dgx_transfer_aside(_scr_dst, x_dst, y_dst, x_src, y_src, width, height, flags, &asked, &p);
        if (aside != ESP_ERR_NOT_FOUND) return aside;
    }
    esp_err_t err = ESP_OK;
    /* the overlay layer of a 16-bit screen over the rectangle is mixed in on the way */
    const dgx_bus_overlay_t *over = _scr_dst->color_bits == 16 ? dgx_overlay_over(_scr_dst, p.x, p.y, p.x + p.w - 1, p.y + p.h - 1) : NULL;
    dgx_screen_batch_begin(_scr_dst);
    /* a picture put as it is goes as rows of memory where the bus takes them; one it would put another way, by the bus as a picture of colors */
    const bool plain = p.scale == 1 && !p.turn && !over && !alpha && !asked.transparent && dgx_vscreen_pixel_bytes(_scr_src->color_bits) &&
                       dgx_vscreen_is_linear(_scr_src);
    if (plain && dgx_vscreen_rows_to_bus(_scr_dst, p.x, p.y, (dgx_vscreen_t *)_scr_src, p.u, p.v, p.w, p.h)) {
        /* the bus has taken the pixels as they lie in memory */
    } else if (dgx_transfer16_by_bus(_scr_dst, &p, _scr_src, over, alpha, &asked)) {
        /* the bus has made the picture into its bands */
    } else if (p.scale == 1 && !p.turn && dgx_transfer_as_it_is(_scr_dst, &p, _scr_src, over, alpha, asked.transparent)) {
        /* as it lies in memory */
    } else if (p.scale == 1 && !asked.transparent && dgx_transfer_turned_to_bus(_scr_dst, &p, _scr_src, over, alpha)) {
        /* turned through one window */
    } else if (!asked.smooth && !asked.halved && !asked.transparent && !over && !alpha && dgx_transfer16_squares(_scr_dst, &p, _scr_src)) {
        /* squares of 16-bit pixels, as they lie */
    } else {
        /* the values of the pixels, read from memory where the source is rows of whole bytes */
        dgx_scale_source_t source = {.screen = _scr_src};
        const uint8_t      bytes  = dgx_vscreen_pixel_bytes(_scr_src->color_bits);
        if (bytes && dgx_vscreen_is_linear(_scr_src)) {
            source.memory = ((dgx_vscreen_t *)_scr_src)->v_array;
            source.bytes  = bytes;
            source.pitch  = (uint32_t)_scr_src->width * bytes;
        }
        dgx_transfer_rows_t t;
        if (dgx_transfer_rows_begin(&t, &p, NULL, &source, asked.smooth, bytes, _scr_src->color_bits, asked.transparent)) {
            dgx_transfer_rows(_scr_dst, &p, &t, asked.transparent, over, alpha);
            free(t.scratch);
        } else {
            err = ESP_ERR_NO_MEM;
        }
    }
    dgx_screen_touch(_scr_dst, p.x, p.x + p.w - 1, p.y, p.y + p.h - 1);
    dgx_screen_batch_end(_scr_dst);
    return err;
}

esp_err_t dgx_vscreen_to_screen(dgx_screen_t *_scr_dst, int x_dst, int y_dst, dgx_screen_t *_scr_src, uint32_t flags)
{
    return dgx_vscreen_region_to_screen(_scr_dst, x_dst, y_dst, _scr_src, 0, 0, _scr_src->width, _scr_src->height, flags);
}

static inline __attribute__((always_inline)) bool dgx_transfer8_taken(const dgx_screen_t *dst, dgx_screen_t *src, uint32_t flags)
{
    if (dst->color_bits != 16 || src->color_bits != 8) {
        ESP_LOGE(TAG, "vscreen8_to_screen16: source color bits %d != 8 or destination %d != 16", src->color_bits, dst->color_bits);
        return false;
    }
    if (!dgx_transfer_virtual(src) || !dgx_vscreen_is_linear(src)) {
        ESP_LOGE(TAG, "vscreen8_to_screen16: source is not a virtual screen of rows of bytes");
        return false;
    }
    return dgx_transfer_scale_taken(flags);
}

esp_err_t dgx_vscreen8_region_to_screen16(dgx_screen_t *_scr_dst, int x_dst, int y_dst, dgx_screen_t *_scr_src, int x_src, int y_src, int width,
                                          int height, const uint16_t *lut, uint32_t flags)
{
    if (!dgx_transfer8_taken(_scr_dst, _scr_src, flags)) return ESP_ERR_INVALID_ARG;
    const dgx_transfer_asked_t asked = dgx_transfer_asked(flags);
    dgx_transfer_place_t       p;
    if (!dgx_transfer_place(_scr_dst, _scr_src, x_dst, y_dst, x_src, y_src, width, height, &asked, &p)) return ESP_OK;
    /*
     * The alpha of the transfer. Over black, on a display that cannot be read, it is in the colors of the table, and
     * every way of the transfer puts them as they are; where the destination is read, every pixel is mixed.
     */
    dgx_alpha_t        alpha_of = {.weight = asked.weight, .read = dgx_screen_is_readable(_scr_dst)};
    const bool         mask     = (flags & DGX_VSCREEN_MASK) && alpha_of.read;
    const dgx_alpha_t *alpha    = (asked.weight < 32u && alpha_of.read) || mask ? &alpha_of : NULL;
    /* the tables a transfer makes for itself lie on the heap while it goes, not on the stack of the task */
    uint8_t  *unders = NULL;
    uint16_t *faded  = NULL;
    if (mask) {
        /*
         * A mask: an index is how much of lut[255] goes over what lies under
         * it, times the alpha of the transfer, in 32 steps. The picture goes
         * through the table of indices, and its indices are mixed as weights.
         * The weight grows with the index, so index 255 has the most of it.
         */
        const uint32_t alpha_255 = 255u - (flags >> 24);
        if (!((alpha_255 * 32u + 127u) / 255u)) return ESP_OK; /* nothing of the ink, and what lies under stays */
        unders = malloc(256u);
        if (!unders) {
            ESP_LOGE(TAG, "vscreen8_to_screen16: no memory for the weights of a mask");
            return ESP_ERR_NO_MEM;
        }
        for (uint32_t i = 0; i < 256u; ++i) {
            const uint32_t share = (i * alpha_255 + 127u) / 255u, w = (share * 32u + 127u) / 255u;
            unders[i] = (uint8_t)(32u - w);
        }
        alpha_of.unders = unders;
        alpha_of.ink    = lut[255];
        lut             = dgx_alpha_indices();
    } else if (alpha && !alpha->weight) {
        return ESP_OK; /* nothing of the picture, and what lies under stays */
    }
    if (asked.weight < 32u && !alpha_of.read) {
        /* a mask needs a display that is read, so the two tables are never made together */
        faded = malloc(256u * sizeof *faded);
        if (!faded) {
            ESP_LOGE(TAG, "vscreen8_to_screen16: no memory for the faded colors of a table");
            return ESP_ERR_NO_MEM;
        }
        dgx_alpha_lut(faded, lut, asked.weight);
        lut = faded;
    }
    dgx_vscreen_t *scr_src = (dgx_vscreen_t *)_scr_src;
    /* the whole source, and where the rectangle starts in it made larger and turned */
    const dgx_bus_indexed_t picture = {
        .pixels      = scr_src->v_array,
        .pitch       = (uint32_t)_scr_src->width,
        .width       = (uint32_t)_scr_src->width,
        .height      = (uint32_t)_scr_src->height,
        .x           = (uint32_t)p.u,
        .y           = (uint32_t)p.v,
        .scale       = p.scale,
        .smooth      = asked.smooth,
        .orientation = p.turn,
        .lut         = lut,
        /* the overlay layer of the screen, when it is over the rectangle */
        .overlay = dgx_overlay_over(_scr_dst, p.x, p.y, p.x + p.w - 1, p.y + p.h - 1),
        /* mixed with what a display that is read has there, by a bus that can */
        .under  = alpha && !mask ? (uint8_t)(32u - alpha->weight) : 0u,
        .exact  = asked.exact,
        .unders = mask ? unders : NULL,
        .ink    = mask ? alpha_of.ink : 0u,
    };
    const bool upright_squares = !p.turn && !asked.smooth && !asked.halved;
    dgx_screen_batch_begin(_scr_dst);
    bool done = false;
    if (_scr_dst->screen_subtype == DgxPhysicalScreenWithBus && !asked.transparent) {
        dgx_bus_protocols_t *bus = ((dgx_screen_with_bus_t *)_scr_dst)->bus;
        /* the two colors of a bus are put over what was there; its pictures of indices it mixes with that itself, or refuses */
        if (upright_squares && p.scale == 1 && !picture.overlay && !alpha && !asked.exact && bus->write_ink && dgx_vscreen8_two_colors(lut)) {
            /* the bus mixes the two colors of the table itself */
            const uint8_t *first = picture.pixels + (size_t)p.v * picture.pitch + (size_t)p.u;
            done = bus->write_ink(bus, (uint16_t)p.x, (uint16_t)p.y, (uint16_t)p.w, (uint16_t)p.h, first, picture.pitch, lut[0], lut[255]);
        }
        /* the bus makes the colors itself and puts them its own faster way */
        if (!done && !asked.halved && bus->write_indexed) done = bus->write_indexed(bus, (uint16_t)p.x, (uint16_t)p.y, (uint16_t)p.w, (uint16_t)p.h, &picture);
        /* through the halves of the buffer of the bus; a bus without one is given the pixels one at a time below */
        if (!done && upright_squares && dgx_transfer_bus_takes(_scr_dst, 2)) {
            dgx_transfer8_upright_to_bus(_scr_dst, &p, &picture, alpha);
            done = true;
        }
    } else if (upright_squares && dgx_vscreen_is_linear(_scr_dst)) {
        dgx_transfer8_upright_to_memory(_scr_dst, &p, &picture, asked.transparent, alpha);
        done = true;
    }
    if (!done && upright_squares && asked.transparent && dgx_screen_is_readable(_scr_dst)) {
        /* holes onto a display that is memory: a pixel costs less there than a window for a run */
        dgx_transfer8_upright_pixels(_scr_dst, &p, &picture, alpha);
        done = true;
    }
    esp_err_t err = ESP_OK;
    if (!done) {
        dgx_transfer_rows_t t;
        if (dgx_transfer_rows_begin(&t, &p, &picture, NULL, asked.smooth, 2u, 16u, asked.transparent)) {
            dgx_transfer_rows(_scr_dst, &p, &t, asked.transparent, picture.overlay, alpha);
            free(t.scratch);
        } else {
            err = ESP_ERR_NO_MEM;
        }
    }
    dgx_screen_touch(_scr_dst, p.x, p.x + p.w - 1, p.y, p.y + p.h - 1);
    dgx_screen_batch_end(_scr_dst);
    free(faded);
    free(unders);
    return err;
}

esp_err_t dgx_vscreen8_to_screen16(dgx_screen_t *_scr_dst, int x_dst, int y_dst, dgx_screen_t *_scr_src, const uint16_t *lut, uint32_t flags)
{
    return dgx_vscreen8_region_to_screen16(_scr_dst, x_dst, y_dst, _scr_src, 0, 0, _scr_src->width, _scr_src->height, lut, flags);
}

/* a table of the colors made ready pays from so many pixels on; fewer make the color of each */
#define DGX_EXACT_TABLE_PIXELS 512

esp_err_t dgx_vscreen8_rgb_region_to_screen16(dgx_screen_t *_scr_dst, int x_dst, int y_dst, dgx_screen_t *_scr_src, int x_src, int y_src, int width,
                                              int height, const uint8_t (*rgb)[3], uint32_t flags)
{
    dgx_exact_t colors = {.rgb = rgb, .dithered = (flags & DGX_VSCREEN_DITHER) != 0};
    flags &= ~DGX_VSCREEN_DITHER;
    if (!dgx_transfer8_taken(_scr_dst, _scr_src, flags)) return ESP_ERR_INVALID_ARG;
    const dgx_transfer_asked_t asked = dgx_transfer_asked(flags);
    const bool                 mask  = (flags & DGX_VSCREEN_MASK) != 0;
    if (colors.dithered && (asked.halved || mask)) {
        ESP_LOGE(TAG, "a dither goes neither with DGX_VSCREEN_SCALE(1.5) nor with DGX_VSCREEN_MASK");
        return ESP_ERR_INVALID_ARG;
    }
    dgx_transfer_place_t p;
    if (!dgx_transfer_place(_scr_dst, _scr_src, x_dst, y_dst, x_src, y_src, width, height, &asked, &p)) return ESP_OK;
    if (!colors.dithered) {
        uint16_t *lut = malloc(256u * sizeof *lut);
        if (lut) {
            dgx_lut_from_rgb(lut, 0, 256, rgb);
            const esp_err_t err = dgx_vscreen8_region_to_screen16(_scr_dst, x_dst, y_dst, _scr_src, x_src, y_src, width, height, lut, flags);
            free(lut);
            return err;
        }
        /* these two need memory of their own as well */
        if (asked.halved || mask) return ESP_ERR_NO_MEM;
    }
    const dgx_alpha_t  alpha_of = {.weight = asked.weight, .read = dgx_screen_is_readable(_scr_dst)};
    const dgx_alpha_t *alpha    = asked.weight < 32u ? &alpha_of : NULL;
    if (alpha && !alpha->weight && alpha->read) return ESP_OK; /* nothing of the picture, and what lies under stays */
    uint32_t *fine = colors.dithered && (int64_t)p.w * p.h >= DGX_EXACT_TABLE_PIXELS ? malloc(256u * sizeof *fine) : NULL;
    if (fine)
        for (int i = 0; i < 256; ++i) fine[i] = dgx_dither_color(rgb[i][0], rgb[i][1], rgb[i][2]);
    colors.fine = fine;
    const dgx_bus_indexed_t picture = {
        .pixels      = ((dgx_vscreen_t *)_scr_src)->v_array,
        .pitch       = (uint32_t)_scr_src->width,
        .width       = (uint32_t)_scr_src->width,
        .height      = (uint32_t)_scr_src->height,
        .x           = (uint32_t)p.u,
        .y           = (uint32_t)p.v,
        .scale       = p.scale,
        .smooth      = asked.smooth,
        .orientation = p.turn,
        .overlay     = dgx_overlay_over(_scr_dst, p.x, p.y, p.x + p.w - 1, p.y + p.h - 1),
    };
    dgx_screen_batch_begin(_scr_dst);
    const esp_err_t err = dgx_exact_transfer(_scr_dst, &p, &picture, &colors, asked.transparent, alpha);
    dgx_screen_touch(_scr_dst, p.x, p.x + p.w - 1, p.y, p.y + p.h - 1);
    dgx_screen_batch_end(_scr_dst);
    free(fine);
    return err;
}

esp_err_t dgx_vscreen8_rgb_to_screen16(dgx_screen_t *_scr_dst, int x_dst, int y_dst, dgx_screen_t *_scr_src, const uint8_t (*rgb)[3], uint32_t flags)
{
    return dgx_vscreen8_rgb_region_to_screen16(_scr_dst, x_dst, y_dst, _scr_src, 0, 0, _scr_src->width, _scr_src->height, rgb, flags);
}

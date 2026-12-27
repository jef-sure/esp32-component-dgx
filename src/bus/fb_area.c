/*
 * fb_area.c
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stddef.h>
#include <string.h>

#include "dgx_fb_area_priv.h"
#include "../vscreen/dgx_overlay_priv.h"

#define DGX_FB_AREA_CACHE_LINE 64u
/*
 * A rectangle narrower than a line of the cache is counted by the rows of
 * its band from this many rows of the panel on. Shorter ones are the runs of
 * a slanted line and the rows of a small figure, a great many of a few
 * pixels each: counting them so costs each more than it spares.
 */
#ifndef DGX_FB_AREA_COUNT_ROWS
#define DGX_FB_AREA_COUNT_ROWS 32u
#endif
/* rows of a filled rectangle narrower than this are stored pixel by pixel, wider ones copied from the row above */
#ifndef DGX_FB_AREA_FILL_COPY
#define DGX_FB_AREA_FILL_COPY 16u
#endif
/* columns of the panel made together from rows of a picture turned on it */
#ifndef DGX_FB_AREA_TILE
#define DGX_FB_AREA_TILE 32u
#endif

void dgx_fb_area_init(dgx_fb_area_t *area, uint8_t *fb, uint16_t fb_width, uint16_t fb_height, uint8_t pixel_bytes, bool swap_rb)
{
    area->fb          = fb;
    area->fb_width    = fb_width;
    area->fb_height   = fb_height;
    area->pixel_bytes = pixel_bytes;
    area->swap_rb     = swap_rb;
    area->high_first  = false;
    area->plain_16    = pixel_bytes == 2 && !swap_rb;
    area->dirty_from  = UINT32_MAX;
    area->dirty_to    = 0;
    area->dirty_weight               = 0;
    area->dirty_rows                 = NULL;
    area->dirty_bands                = 0;
    area->dirty_counted              = false;
    area->command                    = 0;
    dgx_fb_area_orientation(area, false, false, false);
}

void dgx_fb_area_orientation(dgx_fb_area_t *area, bool mirror_x, bool mirror_y, bool swap_xy)
{
    area->mirror_x = mirror_x;
    area->mirror_y = mirror_y;
    area->swap_xy  = swap_xy;
    /* a step along a row of the panel and from a row of it to the next, as the mirrors turn them, and the pixel all starts from */
    const int32_t bytes = area->pixel_bytes, pitch = (int32_t)area->fb_width * bytes;
    const int32_t along = mirror_x ? -bytes : bytes, down = mirror_y ? -pitch : pitch;
    area->at_0 = (mirror_y ? (int32_t)(area->fb_height - 1) * pitch : 0) + (mirror_x ? (int32_t)(area->fb_width - 1) * bytes : 0);
    area->at_x = swap_xy ? down : along;
    area->at_y = swap_xy ? along : down;
    /* pixels of a row that follow one another share lines of a cache, pixels a row of the panel apart take a line each */
    area->pixel_weight = (uint8_t)(swap_xy && pitch >= (int32_t)DGX_FB_AREA_CACHE_LINE ? DGX_FB_AREA_CACHE_LINE : DGX_FB_AREA_CACHE_LINE + (uint32_t)bytes);
    area->left = area->top = 0;
    area->right  = dgx_fb_area_width(area) - 1;
    area->bottom = dgx_fb_area_height(area) - 1;
    dgx_fb_area_rewind(area);
}

static void dgx_fb_area_cut(uint16_t *from, uint16_t *to, uint16_t size)
{
    if (*from > *to) {
        uint16_t t = *from;
        *from      = *to;
        *to        = t;
    }
    if (*to >= size) *to = size - 1;
    if (*from >= size) *from = size - 1;
}

void dgx_fb_area_set_columns(dgx_fb_area_t *area, uint16_t from, uint16_t to)
{
    dgx_fb_area_cut(&from, &to, dgx_fb_area_width(area));
    area->left  = from;
    area->right = to;
    dgx_fb_area_rewind(area);
}

void dgx_fb_area_set_rows(dgx_fb_area_t *area, uint16_t from, uint16_t to)
{
    dgx_fb_area_cut(&from, &to, dgx_fb_area_height(area));
    area->top    = from;
    area->bottom = to;
    dgx_fb_area_rewind(area);
}

/* Where the pixel (x, y) of the screen lies in the frame buffer and how many bytes further the next one of its row */
static uint8_t *dgx_fb_area_at(const dgx_fb_area_t *area, uint32_t x, uint32_t y, ptrdiff_t *step)
{
    *step = area->at_x;
    return dgx_fb_area_pixel(area, x, y);
}

/*
 * The pixels of a row of the window from the next one to the end of the row,
 * or `pixels` of them when that is less: where the first lies in the frame
 * buffer and how many bytes further each following one. The next pixel moves
 * past them.
 */
static uint32_t dgx_fb_area_run(dgx_fb_area_t *area, uint32_t pixels, uint8_t **first, ptrdiff_t *step)
{
    uint32_t count = (uint32_t)(area->right - area->x) + 1u;
    if (count > pixels) count = pixels;
    *first = dgx_fb_area_at(area, area->x, area->y, step);
    area->x += count;
    if (area->x > area->right) {
        area->x = area->left;
        area->y = area->y >= area->bottom ? area->top : area->y + 1;
    }
    return count;
}

static void dgx_fb_area_touch(dgx_fb_area_t *area, const uint8_t *first, ptrdiff_t step, uint32_t count)
{
    const uint8_t *last = first + step * (ptrdiff_t)(count - 1u);
    uint32_t       from = (uint32_t)((step < 0 ? last : first) - area->fb);
    uint32_t       to   = (uint32_t)((step < 0 ? first : last) - area->fb) + area->pixel_bytes;
    if (from < area->dirty_from) area->dirty_from = from;
    if (to > area->dirty_to) area->dirty_to = to;
    /* pixels that follow one another share lines of a cache, pixels a row apart take a line each */
    uint32_t apart = (uint32_t)(step < 0 ? -step : step);
    area->dirty_weight += apart >= DGX_FB_AREA_CACHE_LINE ? count * DGX_FB_AREA_CACHE_LINE : DGX_FB_AREA_CACHE_LINE + count * apart;
}

/*
 * The rows of the panel from `y` on, `rows` of them, are written in a band:
 * how many of them the band did not have. A band keeps the rows of what
 * followed one another without a gap; rows apart from them are all new, and
 * the band begins anew with them, what it had forgotten.
 */
static inline uint32_t dgx_fb_area_rows_add(dgx_fb_area_rows_t *band, uint32_t y, uint32_t rows)
{
    const uint32_t from = band->from, to = band->to, end = y + rows;
    if (from >= to || y > to || end < from) {
        band->from = (uint16_t)y, band->to = (uint16_t)end;
        return rows;
    }
    uint32_t more = 0;
    if (y < from) more = from - y, band->from = (uint16_t)y;
    if (end > to) more += end - to, band->to = (uint16_t)end;
    return more;
}

/*
 * `columns` columns of the panel from `x` on in `rows` of its rows from `y`
 * on are about to be written, fewer bytes a row than a line of the cache
 * has, and to be counted in dirty_weight as `counted`: they take the rows
 * new to the one band or the two they lie in, a line each, and dirty_weight
 * is put that much behind, so that with `counted` added it has those. Not
 * inline: a fill comes here for a few of its rectangles, and would keep more
 * in registers for all of them.
 */
static __attribute__((noinline)) void dgx_fb_area_count(dgx_fb_area_t *area, uint32_t x, uint32_t y, uint32_t columns, uint32_t rows, uint32_t counted)
{
    const uint32_t bytes = area->pixel_bytes, band = x * bytes / DGX_FB_AREA_CACHE_LINE, last = ((x + columns) * bytes - 1u) / DGX_FB_AREA_CACHE_LINE;
    uint32_t       more  = dgx_fb_area_rows_add(&area->dirty_rows[band], y, rows);
    if (last != band) more += dgx_fb_area_rows_add(&area->dirty_rows[last], y, rows);
    area->dirty_weight += more * DGX_FB_AREA_CACHE_LINE - counted;
    area->dirty_counted = true;
}

/* `rows` rows of `row_bytes` each, `pitch` apart, from `first` on: as many calls of dgx_fb_area_touch() for one row each */
static inline void dgx_fb_area_touch_rows(dgx_fb_area_t *area, const uint8_t *first, size_t pitch, uint32_t row_bytes, uint32_t rows)
{
    const uint32_t from = (uint32_t)(first - area->fb), to = from + (uint32_t)((rows - 1u) * pitch) + row_bytes;
    if (from < area->dirty_from) area->dirty_from = from;
    if (to > area->dirty_to) area->dirty_to = to;
    area->dirty_weight += rows * (DGX_FB_AREA_CACHE_LINE + row_bytes);
}


static inline uint16_t dgx_fb_area_swap_565(uint16_t color)
{
    return (uint16_t)((color & 0x07e0u) | (color >> 11) | ((color & 0x1fu) << 11));
}

/* a word of a pixel buffer: the buffers are bytes, and are moved by words where that is faster */
typedef uint32_t __attribute__((may_alias)) dgx_fb_word_t;

/* From this many pixels on a run of 16-bit pixels is moved by words: measured on an ESP32-P4 */
#define DGX_FB_AREA_WORDS_FROM 16u

/* the two bytes of each of the two pixels in a word exchanged */
static inline uint32_t dgx_fb_area_swap_word(uint32_t word)
{
    return ((word & 0x00ff00ffu) << 8) | ((word >> 8) & 0x00ff00ffu);
}

/*
 * 16-bit pixels of a buffer, the high byte first, into pixels of the frame
 * buffer that follow one another, the low byte first. Two pixels are one
 * word, and their bytes are exchanged in it at once: a third faster than
 * byte by byte on a long run. Words are read and written at their own
 * boundaries only, so when the buffer and the frame buffer start at
 * different halves of a word, a pixel is carried from one word to the next.
 */
static void dgx_fb_area_write_words(uint8_t *to, const uint8_t *data, uint32_t count)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if (count >= DGX_FB_AREA_WORDS_FROM && !(((uintptr_t)to | (uintptr_t)data) & 1u)) {
        if ((uintptr_t)to & 2u) {
            to[0] = data[1], to[1] = data[0];
            to += 2, data += 2, --count;
        }
        dgx_fb_word_t *wp = (dgx_fb_word_t *)(void *)to;
        if (!((uintptr_t)data & 2u)) {
            const dgx_fb_word_t *rp = (const dgx_fb_word_t *)(const void *)data;
            for (uint32_t pairs = count >> 1; pairs; --pairs) *wp++ = dgx_fb_area_swap_word(*rp++);
            data = (const uint8_t *)rp;
            count &= 1u;
        } else {
            /* the first pixel waits for the one that shares its word in the frame buffer */
            uint32_t             carry = (uint32_t)data[1] | (uint32_t)data[0] << 8;
            const dgx_fb_word_t *rp    = (const dgx_fb_word_t *)(const void *)(data + 2);
            --count;
            for (uint32_t pairs = count >> 1; pairs; --pairs) {
                uint32_t word = dgx_fb_area_swap_word(*rp++);
                *wp++         = carry | word << 16;
                carry         = word >> 16;
            }
            data = (const uint8_t *)rp;
            to   = (uint8_t *)wp;
            to[0] = (uint8_t)carry, to[1] = (uint8_t)(carry >> 8);
            wp    = (dgx_fb_word_t *)(void *)(to + 2); /* only as a place: the pixel left over goes by bytes */
            count &= 1u;
        }
        to = (uint8_t *)wp;
    }
#endif
    for (; count; --count, data += 2, to += 2) {
        to[0] = data[1];
        to[1] = data[0];
    }
}

/*
 * Whole rows of the window, `rows` of them from the next one, when the axes
 * are swapped. A row of the screen runs down a column of the frame buffer:
 * its pixels lie a row of the panel apart, each on a line of the cache of
 * its own, and written so every pixel brings a line. Written a column of
 * the screen at a time instead, the rows given lie side by side along a row
 * of the panel, and a line takes as many of them as fit. The next pixel is
 * the first of the row after them.
 */
static void dgx_fb_area_write_across(dgx_fb_area_t *area, const uint8_t *data, uint32_t width, uint32_t rows)
{
    ptrdiff_t       along; /* from a column of the screen to the next one: a row of the panel */
    uint8_t        *first  = dgx_fb_area_at(area, area->left, area->y, &along);
    const uint32_t  bytes  = area->pixel_bytes;
    const ptrdiff_t across = area->mirror_x ? -(ptrdiff_t)bytes : (ptrdiff_t)bytes; /* from a row of the screen to the next one */
    const size_t    pitch  = (size_t)width * bytes;                                   /* a row of the window in the buffer */
    for (uint32_t column = 0; column < width; ++column, first += along, data += bytes) {
        dgx_fb_area_touch(area, first, across, rows);
        uint8_t       *to   = first;
        const uint8_t *from = data;
        if (bytes == 2 && !area->swap_rb && area->high_first) {
            for (uint32_t row = rows; row; --row, from += pitch, to += across) {
                to[0] = from[0];
                to[1] = from[1];
            }
        } else if (bytes == 2 && !area->swap_rb) {
            for (uint32_t row = rows; row; --row, from += pitch, to += across) {
                to[0] = from[1];
                to[1] = from[0];
            }
        } else if (bytes == 2) {
            const uint32_t hi = area->high_first ? 0 : 1;
            for (uint32_t row = rows; row; --row, from += pitch, to += across) {
                uint16_t color = dgx_fb_area_swap_565((uint16_t)(from[0] << 8 | from[1]));
                to[hi]         = (uint8_t)(color >> 8);
                to[hi ^ 1u]    = (uint8_t)color;
            }
        } else {
            uint32_t r = area->swap_rb ? 0 : 2, b = 2 - r;
            for (uint32_t row = rows; row; --row, from += pitch, to += across) {
                to[r] = from[0];
                to[1] = from[1];
                to[b] = from[2];
            }
        }
    }
    const uint32_t next = (uint32_t)area->y + rows;
    area->y             = next > area->bottom ? area->top : (uint16_t)next;
}

void dgx_fb_area_write(dgx_fb_area_t *area, const uint8_t *data, uint32_t pixels)
{
    while (pixels) {
        if (area->swap_xy && area->x == area->left) {
            /* the whole rows that are here, down to the bottom of the window */
            const uint32_t width = (uint32_t)(area->right - area->left) + 1u, down = (uint32_t)(area->bottom - area->y) + 1u;
            uint32_t       rows  = pixels / width;
            if (rows > down) rows = down;
            if (rows >= 2u) {
                dgx_fb_area_write_across(area, data, width, rows);
                data += (size_t)width * rows * area->pixel_bytes;
                pixels -= width * rows;
                continue;
            }
        }
        uint8_t  *to;
        ptrdiff_t step;
        uint32_t  count = dgx_fb_area_run(area, pixels, &to, &step);
        dgx_fb_area_touch(area, to, step, count);
        pixels -= count;
        if (area->pixel_bytes == 2) {
            if (!area->swap_rb && area->high_first && step == 2) {
                /* the frame buffer keeps pixels as the buffer does */
                memcpy(to, data, (size_t)count * 2u);
                data += (size_t)count * 2u;
            } else if (!area->swap_rb && area->high_first) {
                for (; count; --count, data += 2, to += step) {
                    to[0] = data[0];
                    to[1] = data[1];
                }
            } else if (!area->swap_rb && step == 2) {
                /* the buffer has the high byte first, the frame buffer the low one */
                dgx_fb_area_write_words(to, data, count);
                data += (size_t)count * 2u;
            } else if (!area->swap_rb) {
                /* mirrored, or a part of a row turned: a pixel at a time */
                for (; count; --count, data += 2, to += step) {
                    to[0] = data[1];
                    to[1] = data[0];
                }
            } else {
                const uint32_t hi = area->high_first ? 0 : 1;
                for (; count; --count, data += 2, to += step) {
                    uint16_t color = dgx_fb_area_swap_565((uint16_t)(data[0] << 8 | data[1]));
                    to[hi]         = (uint8_t)(color >> 8);
                    to[hi ^ 1u]    = (uint8_t)color;
                }
            }
        } else {
            /* the buffer has red, green, blue; the frame buffer blue, green, red */
            uint8_t r = area->swap_rb ? 0 : 2, b = 2 - r;
            for (; count; --count, data += 3, to += step) {
                to[r] = data[0];
                to[1] = data[1];
                to[b] = data[2];
            }
        }
    }
}

/* a color as the frame buffer holds it */
static void dgx_fb_area_stored(const dgx_fb_area_t *area, uint32_t color, uint8_t *stored)
{
    if (area->pixel_bytes == 2) {
        if (area->swap_rb) color = dgx_fb_area_swap_565((uint16_t)color);
        const uint32_t hi = area->high_first ? 0 : 1;
        stored[hi]        = (uint8_t)(color >> 8);
        stored[hi ^ 1u]   = (uint8_t)color;
    } else {
        uint8_t r = area->swap_rb ? 0 : 2;
        stored[r]     = (uint8_t)(color >> 16);
        stored[1]     = (uint8_t)(color >> 8);
        stored[2 - r] = (uint8_t)color;
    }
}

void dgx_fb_area_set_pixel(dgx_fb_area_t *area, uint16_t x, uint16_t y, uint32_t color)
{
    uint8_t *to = dgx_fb_area_pixel(area, x, y);
    dgx_fb_area_stored(area, color, to);
    dgx_fb_area_touch_pixel(area, to);
}

uint32_t dgx_fb_area_get_pixel(const dgx_fb_area_t *area, uint16_t x, uint16_t y)
{
    ptrdiff_t      step;
    const uint8_t *from = dgx_fb_area_at(area, x, y, &step);
    if (area->pixel_bytes == 2) {
        const uint32_t hi    = area->high_first ? 0 : 1;
        uint16_t       color = (uint16_t)(from[hi] << 8 | from[hi ^ 1u]);
        return area->swap_rb ? dgx_fb_area_swap_565(color) : color;
    }
    uint8_t r = area->swap_rb ? 0 : 2;
    return (uint32_t)from[r] << 16 | (uint32_t)from[1] << 8 | from[2 - r];
}

/* rows of the picture taken together where they run down the panel: as many pixels of 16 bits as a line of 64 bytes holds */
#define DGX_FB_AREA_ACROSS 32u

typedef uint16_t __attribute__((may_alias)) dgx_fb_half_t;

/* `count` pixels of 16 bits that lie `step` bytes apart, to places one after another, the bytes of each exchanged or not */
static inline __attribute__((always_inline)) void dgx_fb_area_gather_16(uint8_t *_to, const uint8_t *from, ptrdiff_t step, uint32_t count, bool exchange)
{
#define DGX_FB_AREA_PIXEL(n) ((uint32_t) * (const dgx_fb_half_t *)(const void *)(from + (n) * step))
#define DGX_FB_AREA_WORD(w)  (exchange ? dgx_fb_area_swap_word(w) : (w))
    dgx_fb_half_t *to = (dgx_fb_half_t *)(void *)_to;
    if (((uintptr_t)to & 2u) && count) {
        *to++ = (uint16_t)DGX_FB_AREA_WORD(DGX_FB_AREA_PIXEL(0));
        from += step;
        --count;
    }
    dgx_fb_word_t *wp = (dgx_fb_word_t *)(void *)to;
    for (uint32_t fours = count >> 2; fours; --fours, wp += 2, from += 4 * step) {
        wp[0] = DGX_FB_AREA_WORD(DGX_FB_AREA_PIXEL(0) | DGX_FB_AREA_PIXEL(1) << 16);
        wp[1] = DGX_FB_AREA_WORD(DGX_FB_AREA_PIXEL(2) | DGX_FB_AREA_PIXEL(3) << 16);
    }
    to = (dgx_fb_half_t *)(void *)wp;
    for (count &= 3u; count; --count, from += step) *to++ = (uint16_t)DGX_FB_AREA_WORD(DGX_FB_AREA_PIXEL(0));
#undef DGX_FB_AREA_WORD
#undef DGX_FB_AREA_PIXEL
}

/* the same of 24 bits: red, green, blue into blue, green, red */
static inline __attribute__((always_inline)) void dgx_fb_area_gather_24(uint8_t *to, const uint8_t *from, ptrdiff_t step, uint32_t count)
{
    for (; count; --count, from += step, to += 3) {
        const uint8_t r = from[0], g = from[1], b = from[2];
        to[0] = b, to[1] = g, to[2] = r;
    }
}

/* how the pixels of a picture differ from those of the frame buffer */
typedef enum
{
    DgxFbAreaSame,     /* 16 bits, copied as they are */
    DgxFbAreaExchange, /* 16 bits, the two bytes exchanged */
    DgxFbAreaReverse   /* 24 bits, the three bytes the other way round */
} dgx_fb_area_change_t;

/*
 * The copy itself. `change` is known where this is compiled, so each of the
 * three below is a loop of its own, with nothing in it of the other two. On
 * an ESP32-S3 a mirrored picture takes 14 ns a pixel so, and 18 where the kind
 * is asked for every run of pixels.
 */
static inline __attribute__((always_inline)) void dgx_fb_area_put(const dgx_fb_area_t *area, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *rows,
                                                                  uint32_t pitch, dgx_fb_area_change_t change)
{
    const uint32_t bytes = change == DgxFbAreaReverse ? 3u : 2u;
#define DGX_FB_AREA_GATHER(to, from, step, count)                                       \
    do {                                                                                \
        if (change == DgxFbAreaReverse) dgx_fb_area_gather_24(to, from, step, count);   \
        else dgx_fb_area_gather_16(to, from, step, count, change == DgxFbAreaExchange); \
    } while (0)
    if (!area->swap_xy) {
        for (uint32_t r = 0; r < height; ++r, rows += pitch) {
            uint8_t *to = dgx_fb_area_pixel(area, area->mirror_x ? left + width - 1u : left, top + r);
            if (area->mirror_x) DGX_FB_AREA_GATHER(to, rows + (width - 1u) * bytes, -(ptrdiff_t)bytes, width);
            else if (change == DgxFbAreaSame) memcpy(to, rows, (size_t)width * 2u);
            else if (change == DgxFbAreaExchange) dgx_fb_area_write_words(to, rows, width);
            else dgx_fb_area_gather_24(to, rows, 3, width);
        }
        return;
    }
    for (uint32_t r = 0; r < height; r += DGX_FB_AREA_ACROSS) {
        const uint32_t count = height - r < DGX_FB_AREA_ACROSS ? height - r : DGX_FB_AREA_ACROSS;
        /* the row of the picture that the first pixel along the panel comes from */
        const uint32_t  first = area->mirror_x ? r + count - 1u : r;
        const ptrdiff_t step  = area->mirror_x ? -(ptrdiff_t)pitch : (ptrdiff_t)pitch;
        for (uint32_t x = 0; x < width; ++x)
            DGX_FB_AREA_GATHER(dgx_fb_area_pixel(area, left + x, top + first), rows + first * pitch + x * bytes, step, count);
    }
#undef DGX_FB_AREA_GATHER
}

static __attribute__((noinline)) void dgx_fb_area_put_exchange(const dgx_fb_area_t *area, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *rows,
                                                               uint32_t pitch)
{
    dgx_fb_area_put(area, left, top, width, height, rows, pitch, DgxFbAreaExchange);
}

static __attribute__((noinline)) void dgx_fb_area_put_reverse(const dgx_fb_area_t *area, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *rows,
                                                              uint32_t pitch)
{
    dgx_fb_area_put(area, left, top, width, height, rows, pitch, DgxFbAreaReverse);
}

void dgx_fb_area_put_rows(const dgx_fb_area_t *area, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *rows, uint32_t pitch)
{
    if (area->high_first) dgx_fb_area_put(area, left, top, width, height, rows, pitch, DgxFbAreaSame);
    else if (area->pixel_bytes == 3) dgx_fb_area_put_reverse(area, left, top, width, height, rows, pitch);
    else dgx_fb_area_put_exchange(area, left, top, width, height, rows, pitch);
}

void dgx_fb_area_fill(dgx_fb_area_t *area, uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint32_t color)
{
    /*
     * One color everywhere: the rectangle is filled as it lies on the panel,
     * row after row of the frame buffer, whatever the orientation. A row of
     * a turned screen would be a column of the frame buffer, every pixel of
     * it a line of the cache of its own.
     */
    /* its first column and row on the panel and how many of each: dgx_fb_area_to_panel() here in place, as every row of a figure comes by */
    uint32_t x0 = x, y0 = y, columns = width, rows = height;
    if (area->swap_xy) x0 = y, y0 = x, columns = height, rows = width;
    if (area->mirror_x) x0 = area->fb_width - x0 - columns;
    if (area->mirror_y) y0 = area->fb_height - y0 - rows;
    const uint32_t bytes = area->pixel_bytes;
    const size_t   row_bytes = (size_t)columns * bytes;
    /*
     * Narrower than a line of the cache and long: a row of a figure on a
     * turned screen, which lies in the lines of the row before it, counted by
     * the rows of its band it adds. First of all, before anything is worked
     * out that would have to be kept over the call.
     */
    if (rows >= DGX_FB_AREA_COUNT_ROWS && row_bytes < DGX_FB_AREA_CACHE_LINE && area->dirty_rows) {
        dgx_fb_area_count(area, x0, y0, columns, rows, rows * (DGX_FB_AREA_CACHE_LINE + (uint32_t)row_bytes));
    }
    uint8_t stored[3];
    dgx_fb_area_stored(area, color, stored);
    /* the bytes in locals: every store into the frame buffer would have the compiler read `stored` again */
    const uint8_t  s0 = stored[0], s1 = stored[1], s2 = stored[2];
    const uint16_t pixel = (uint16_t)(s0 | s1 << 8);
    const size_t   pitch = (size_t)area->fb_width * bytes;
    uint8_t       *first = area->fb + (size_t)y0 * pitch + (size_t)x0 * bytes;
    dgx_fb_area_touch_rows(area, first, pitch, (uint32_t)row_bytes, rows);
    uint8_t *to = first;
    if (columns < DGX_FB_AREA_FILL_COPY) {
        /* a few pixels a row, the narrow strip a row of a turned screen is: stored where they are */
        for (uint32_t r = 0; r < rows; ++r, to += pitch) {
            if (bytes == 2) {
                uint16_t *p = (uint16_t *)(void *)to;
                for (uint32_t i = 0; i < columns; ++i) p[i] = pixel;
            } else {
                uint8_t *lp = to;
                for (uint32_t i = 0; i < columns; ++i, lp += 3) lp[0] = s0, lp[1] = s1, lp[2] = s2;
            }
        }
        return;
    }
    if (bytes == 2) {
        /* a halfword a pixel, two pixels a word from a boundary of a word on */
        uint16_t *p = (uint16_t *)(void *)to;
        uint32_t  n = columns;
        if ((uintptr_t)p & 2u) *p++ = pixel, --n;
        uint32_t      *w    = (uint32_t *)(void *)p;
        const uint32_t both = pixel | (uint32_t)pixel << 16;
        for (; n >= 2; n -= 2) *w++ = both;
        if (n) *(uint16_t *)(void *)w = pixel;
    } else {
        for (uint32_t i = 0; i < columns; ++i) to[3 * i] = s0, to[3 * i + 1] = s1, to[3 * i + 2] = s2;
    }
    /* the other rows copied from the one above */
    for (uint32_t r = 1; r < rows; ++r, to += pitch) memcpy(to + pitch, to, row_bytes);
}

void dgx_fb_area_to_panel(const dgx_fb_area_t *area, int left, int right, int top, int bottom, uint16_t *x0, uint16_t *y0, uint16_t *x1,
                          uint16_t *y1)
{
    /* two opposite corners are enough: mirroring and swapping keep a rectangle a rectangle */
    uint32_t ax = area->swap_xy ? (uint32_t)top : (uint32_t)left, ay = area->swap_xy ? (uint32_t)left : (uint32_t)top;
    uint32_t bx = area->swap_xy ? (uint32_t)bottom : (uint32_t)right, by = area->swap_xy ? (uint32_t)right : (uint32_t)bottom;
    if (area->mirror_x) ax = area->fb_width - 1u - ax, bx = area->fb_width - 1u - bx;
    if (area->mirror_y) ay = area->fb_height - 1u - ay, by = area->fb_height - 1u - by;
    *x0 = (uint16_t)(ax < bx ? ax : bx), *x1 = (uint16_t)(ax < bx ? bx : ax);
    *y0 = (uint16_t)(ay < by ? ay : by), *y1 = (uint16_t)(ay < by ? by : ay);
}

void dgx_fb_area_move(dgx_fb_area_t *area, uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t to_x, uint16_t to_y)
{
    if (!width || !height || (x == to_x && y == to_y)) return;
    uint16_t from_x0, from_y0, to_x0, to_y0, x1, y1;
    dgx_fb_area_to_panel(area, x, x + width - 1, y, y + height - 1, &from_x0, &from_y0, &x1, &y1);
    const uint32_t columns = (uint32_t)x1 - from_x0 + 1u, rows = (uint32_t)y1 - from_y0 + 1u;
    dgx_fb_area_to_panel(area, to_x, to_x + width - 1, to_y, to_y + height - 1, &to_x0, &to_y0, &x1, &y1);
    const size_t   pitch = (size_t)area->fb_width * area->pixel_bytes, bytes = (size_t)columns * area->pixel_bytes;
    const uint8_t *from = area->fb + from_y0 * pitch + (size_t)from_x0 * area->pixel_bytes;
    uint8_t       *to   = area->fb + to_y0 * pitch + (size_t)to_x0 * area->pixel_bytes;
    /* a picture that goes down the panel is moved from its last row: no row is written over before it is read */
    const bool     down = to_y0 > from_y0;
    for (uint32_t i = 0; i < rows; ++i) {
        const uint32_t row = down ? rows - 1u - i : i;
        memmove(to + row * pitch, from + row * pitch, bytes);
        dgx_fb_area_touch(area, to + row * pitch, area->pixel_bytes, columns);
    }
}

/*
 * How a row of the panel runs along the picture made `scale` times as large,
 * see dgx_fb_area_indexed_rows(). The picture is turned on the screen and
 * the screen on the panel; whatever the two turns, a row of the panel is a
 * row or a column of the larger picture, read forward or back, and the next
 * row of the panel is the line next to it, one way or the other.
 */
typedef struct {
    uint16_t x0, y0, x1, y1; /* the rectangle on the panel */
    bool     along_y;        /* a row of the panel runs along a column of the larger picture */
    int      dir;            /* along it forward, or back */
    int32_t  runs_at;        /* where it is in the first column of the rectangle */
    int      across;         /* the next row of the panel is the line after this one, or the one before it */
    int32_t  line_at;        /* the line the first row of the rectangle on the panel is */
} dgx_fb_area_runs_t;

/* the point of the larger picture, as it lies before it is turned, the pixel (px, py) of the panel shows */
static void dgx_fb_area_picture_point(const dgx_fb_area_t *area, uint16_t left, uint16_t top, const dgx_bus_indexed_t *picture, int32_t px,
                                      int32_t py, int32_t *u, int32_t *v)
{
    /* the pixel of the screen, as dgx_fb_area_point_to_panel() tells the other way */
    const int32_t ax = area->mirror_x ? area->fb_width - 1 - px : px, ay = area->mirror_y ? area->fb_height - 1 - py : py;
    const int32_t sx = area->swap_xy ? ay : ax, sy = area->swap_xy ? ax : ay;
    /* the point of the turned picture, and of the picture before the turn */
    const int32_t tx = (int32_t)picture->x + sx - left, ty = (int32_t)picture->y + sy - top;
    const int32_t wide = (int32_t)picture->width * picture->scale, high = (int32_t)picture->height * picture->scale;
    const unsigned turn = picture->orientation;
    if (!(turn & 4u)) {
        *u = turn & 1u ? wide - 1 - tx : tx;
        *v = turn & 2u ? high - 1 - ty : ty;
    } else {
        *u = turn & 1u ? wide - 1 - ty : ty;
        *v = turn & 2u ? high - 1 - tx : tx;
    }
}

static void dgx_fb_area_runs(const dgx_fb_area_t *area, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const dgx_bus_indexed_t *picture,
                             dgx_fb_area_runs_t *runs)
{
    dgx_fb_area_to_panel(area, left, left + width - 1, top, top + height - 1, &runs->x0, &runs->y0, &runs->x1, &runs->y1);
    /* the first pixel of the rectangle on the panel, the one right of it and the one below it: one point of the picture changes by one each time */
    int32_t u, v, u_right, v_right, u_below, v_below;
    dgx_fb_area_picture_point(area, left, top, picture, runs->x0, runs->y0, &u, &v);
    dgx_fb_area_picture_point(area, left, top, picture, runs->x0 + 1, runs->y0, &u_right, &v_right);
    dgx_fb_area_picture_point(area, left, top, picture, runs->x0, runs->y0 + 1, &u_below, &v_below);
    runs->along_y = v_right != v;
    runs->dir     = runs->along_y ? (int)(v_right - v) : (int)(u_right - u);
    runs->runs_at = runs->along_y ? v : u;
    runs->across  = runs->along_y ? (int)(u_below - u) : (int)(v_below - v);
    runs->line_at = runs->along_y ? u : v;
}

void dgx_fb_area_indexed_lines(const dgx_fb_area_t *area, dgx_scale_lines_t *lines, uint16_t left, uint16_t top, uint16_t width, uint16_t height,
                               const dgx_bus_indexed_t *picture, uint8_t *scratch)
{
    dgx_fb_area_runs_t runs;
    dgx_fb_area_runs(area, left, top, width, height, picture, &runs);
    const uint32_t columns = (uint32_t)runs.x1 - runs.x0 + 1u;
    /* the points of a line the row takes, from the first one */
    const int32_t from = runs.dir > 0 ? runs.runs_at : runs.runs_at - (int32_t)columns + 1;
    dgx_scale_lines_begin(lines, picture, runs.along_y, from, columns, scratch);
}

void dgx_fb_area_picture_block(const dgx_fb_area_t *area, uint16_t left, uint16_t top, uint16_t width, uint16_t height,
                               const dgx_bus_indexed_t *picture, uint16_t first, uint16_t rows, dgx_fb_area_block_t *block)
{
    dgx_fb_area_runs_t runs;
    dgx_fb_area_runs(area, left, top, width, height, picture, &runs);
    const uint32_t columns = (uint32_t)runs.x1 - runs.x0 + 1u;
    /* the points the columns of the rows take along a line, and the lines the rows are, each from the lowest */
    const int32_t along  = runs.dir > 0 ? runs.runs_at : runs.runs_at - (int32_t)columns + 1;
    const int32_t line_a = runs.line_at + (int32_t)first * runs.across;
    const int32_t line_b = line_a + (int32_t)(rows - 1u) * runs.across;
    const int32_t line   = line_a < line_b ? line_a : line_b;
    block->x0            = runs.x0;
    block->y0            = (uint16_t)(runs.y0 + first);
    /*
     * Turned a quarter counter-clockwise, the first row of a block becomes
     * its first column and its first column its last row: the columns of the
     * panel run down the rows of the block, the rows of the panel up its
     * columns. Mirrors come after the turn, on the panel.
     */
    if (!runs.along_y) {
        block->u = (uint16_t)along, block->w = (uint16_t)columns;
        block->v = (uint16_t)line, block->h = rows;
        block->quarters = 0;
        block->mirror_x = runs.dir < 0;
        block->mirror_y = runs.across < 0;
    } else {
        block->u = (uint16_t)line, block->w = rows;
        block->v = (uint16_t)along, block->h = (uint16_t)columns;
        block->quarters = 1;
        block->mirror_x = runs.dir < 0;
        block->mirror_y = runs.across > 0;
    }
}

/*
 * A smoothed picture: every row of the panel is a line of the larger
 * picture, a row of it or a column, made by dgx_scale_colors() in the
 * direction the panel runs. Rows of the panel next to each other that are
 * made from the same line of the smaller picture are made together.
 */
static void dgx_fb_area_smooth_rows(uint16_t *row, uint32_t columns, const dgx_fb_area_runs_t *runs, uint32_t first, uint32_t rows,
                                    dgx_scale_lines_t *lines)
{
    /* a row made backwards starts at its end */
    const uint32_t start = runs->dir > 0 ? 0u : columns - 1u;
    for (uint32_t r = 0; r < rows;) {
        const int32_t at   = runs->line_at + (int32_t)(first + r) * runs->across;
        uint32_t      some = dgx_scale_lines_left(lines, at, runs->across);
        if (some > rows - r) some = rows - r;
        dgx_scale_colors(lines, at, runs->across, some, row + start, (ptrdiff_t)columns, runs->dir);
        row += (size_t)some * columns;
        r += some;
    }
}

void dgx_fb_area_indexed_rows(const dgx_fb_area_t *area, uint8_t *to, uint16_t left, uint16_t top, uint16_t width, uint16_t height,
                              const dgx_bus_indexed_t *picture, uint16_t first, uint16_t rows, dgx_scale_lines_t *lines)
{
    dgx_fb_area_runs_t runs;
    dgx_fb_area_runs(area, left, top, width, height, picture, &runs);
    const uint32_t columns = (uint32_t)runs.x1 - runs.x0 + 1u;
    const uint32_t scale   = picture->scale;
    const int      dir     = runs.dir;
    /* both the ESP32-P4 and the hosts the tests run on keep the low byte of a pixel first, as the frame buffer does */
    uint16_t *row = (uint16_t *)to;
    if (picture->smooth && (scale == 2 || scale == 3 || scale == 4)) {
        dgx_fb_area_smooth_rows(row, columns, &runs, first, rows, lines);
        return;
    }
    /* the first index of a row, how many pixels it has there, and the step to the next index */
    const uint32_t  runs_index = (uint32_t)runs.runs_at / scale;
    const uint32_t  first_run  = dir > 0 ? scale - (uint32_t)runs.runs_at % scale : (uint32_t)runs.runs_at % scale + 1u;
    const uint32_t  pitch      = picture->pitch;
    const uint16_t *lut        = picture->lut;
    uint32_t        line_last  = UINT32_MAX;
    if (runs.along_y) {
        /*
         * A row of the panel runs down a column of the picture, a row of the
         * picture apart each pixel: read so, every pixel of a large picture
         * is a line of the cache of its own, seven times as slow on the
         * ESP32-P4. The rows are made DGX_FB_AREA_TILE columns of the panel
         * at a time instead: as many rows of the picture, each read along
         * itself as the rows of the panel go down, its line of the cache read
         * again by the next.
         */
        const uint8_t *from[DGX_FB_AREA_TILE];
        const uint32_t bytes = picture->bytes == 2 ? 2u : 1u;
        for (uint32_t i0 = 0; i0 < columns; i0 += DGX_FB_AREA_TILE) {
            const uint32_t k = columns - i0 < DGX_FB_AREA_TILE ? columns - i0 : DGX_FB_AREA_TILE;
            for (uint32_t i = 0; i < k; ++i) from[i] = picture->pixels + (size_t)((uint32_t)(runs.runs_at + (int32_t)(i0 + i) * dir) / scale) * pitch;
            uint16_t *out     = row + i0;
            size_t    at_last = SIZE_MAX;
            for (uint32_t r = 0; r < rows; ++r, out += columns) {
                const size_t at = bytes * ((uint32_t)(runs.line_at + (int32_t)(first + r) * runs.across) / scale);
                if (at == at_last) {
                    /* the same column of the picture again: the row above */
                    memcpy(out, out - columns, k * 2u);
                    continue;
                }
                at_last = at;
                if (bytes == 2)
                    for (uint32_t i = 0; i < k; ++i) out[i] = (uint16_t)(from[i][at] << 8 | from[i][at + 1]);
                else
                    for (uint32_t i = 0; i < k; ++i) out[i] = lut[from[i][at]];
            }
        }
        return;
    }
    if (picture->bytes == 2) {
        /* colors of 16 bits, the high byte first: two bytes a step along a row of the picture */
        const ptrdiff_t step = dir * 2;
        for (uint32_t r = 0; r < rows; ++r, row += columns) {
            const uint32_t line_index = (uint32_t)(runs.line_at + (int32_t)(first + r) * runs.across) / scale;
            if (line_index == line_last) {
                memcpy(row, row - columns, columns * 2u);
                continue;
            }
            line_last = line_index;
            const uint8_t *at = picture->pixels + (size_t)line_index * pitch + runs_index * 2u;
            if (scale == 1) {
                for (uint32_t i = 0; i < columns; ++i, at += step) row[i] = (uint16_t)(at[0] << 8 | at[1]);
                continue;
            }
            uint16_t *out     = row;
            uint32_t  left_px = columns, run = first_run;
            while (left_px) {
                const uint32_t n     = run < left_px ? run : left_px;
                const uint16_t color = (uint16_t)(at[0] << 8 | at[1]);
                for (uint32_t i = 0; i < n; ++i) out[i] = color;
                out += n;
                left_px -= n;
                at += step;
                run = scale;
            }
        }
        return;
    }
    const ptrdiff_t step = dir;
    for (uint32_t r = 0; r < rows; ++r, row += columns) {
        const uint32_t line_index = (uint32_t)(runs.line_at + (int32_t)(first + r) * runs.across) / scale;
        if (line_index == line_last) {
            /* the indices of the row above: the same line of the picture again */
            memcpy(row, row - columns, columns * 2u);
            continue;
        }
        line_last            = line_index;
        const uint8_t *index = picture->pixels + (size_t)line_index * pitch + runs_index;
        if (scale == 1 && step == 1) {
            /*
             * Every index a pixel, the indices side by side: four at a time, so
             * that the loads of one pixel do not wait for those of another.
             */
            uint32_t i = 0;
            for (; i + 4u <= columns; i += 4u, index += 4) {
                const uint16_t c0 = lut[index[0]], c1 = lut[index[1]], c2 = lut[index[2]], c3 = lut[index[3]];
                row[i] = c0, row[i + 1] = c1, row[i + 2] = c2, row[i + 3] = c3;
            }
            for (; i < columns; ++i) row[i] = lut[*index++];
            continue;
        }
        if (scale == 1) {
            /* every index a pixel: nothing to repeat */
            for (uint32_t i = 0; i < columns; ++i, index += step) row[i] = lut[*index];
            continue;
        }
        uint16_t *out     = row;
        uint32_t  left_px = columns, run = first_run;
        while (left_px) {
            const uint32_t n     = run < left_px ? run : left_px;
            const uint16_t color = lut[*index];
            for (uint32_t i = 0; i < n; ++i) out[i] = color;
            out += n;
            left_px -= n;
            index += step;
            run = scale;
        }
    }
}

/*
 * The run of indices that are not empty from j on, mixed into the band from `out` on, `step` apart; where it ends.
 * `way` is a constant at every call: each way of weighing is a loop of its own with no branch in it.
 */
static inline __attribute__((always_inline)) uint32_t dgx_fb_area_overlay_run(const dgx_bus_overlay_t *overlay, uint16_t *out, ptrdiff_t step,
                                                                             const uint8_t *index, uint32_t j, uint32_t n, dgx_overlay_way_t way)
{
    const uint32_t *pre = overlay->pre;
    for (; j < n && index[j]; ++j, out += step) {
        const uint32_t color = pre[index[j]];
        if (way == DGX_OVERLAY_PUT) *out = (uint16_t)((color >> 5) | (color >> 21));
        else *out = dgx_bus_overlay_mix(*out, color, way == DGX_OVERLAY_ONE ? overlay->under : overlay->unders[index[j]]);
    }
    return j;
}

/* the run by the loop of the way the layer weighs */
static inline __attribute__((always_inline)) uint32_t dgx_fb_area_overlay_runs(const dgx_bus_overlay_t *overlay, uint16_t *out, ptrdiff_t step,
                                                                              const uint8_t *index, uint32_t j, uint32_t n, dgx_overlay_way_t way)
{
    return way == DGX_OVERLAY_PUT   ? dgx_fb_area_overlay_run(overlay, out, step, index, j, n, DGX_OVERLAY_PUT)
           : way == DGX_OVERLAY_ONE ? dgx_fb_area_overlay_run(overlay, out, step, index, j, n, DGX_OVERLAY_ONE)
                                    : dgx_fb_area_overlay_run(overlay, out, step, index, j, n, DGX_OVERLAY_EACH);
}

void dgx_fb_area_overlay_rows(const dgx_fb_area_t *area, uint8_t *to, uint16_t left, uint16_t top, uint16_t width, uint16_t height,
                              const dgx_bus_overlay_t *overlay, uint16_t first, uint16_t rows)
{
    /* the part of the rectangle the layer has something in, and where both lie on the panel */
    const int l = left > overlay->left ? left : overlay->left, r = left + width - 1 < overlay->right ? left + width - 1 : overlay->right;
    const int t = top > overlay->top ? top : overlay->top, b = top + height - 1 < overlay->bottom ? top + height - 1 : overlay->bottom;
    if (l > r || t > b) return;
    uint16_t x0, y0, x1, y1, px0, py0, px1, py1;
    dgx_fb_area_to_panel(area, left, left + width - 1, top, top + height - 1, &x0, &y0, &x1, &y1);
    dgx_fb_area_to_panel(area, l, r, t, b, &px0, &py0, &px1, &py1);
    /* the rows of the band under the layer */
    const uint32_t band_first = (uint32_t)y0 + first, band_last = band_first + rows - 1u;
    const uint32_t from_py = band_first > py0 ? band_first : py0, to_py = band_last < py1 ? band_last : py1;
    if (from_py > to_py) return;
    const uint32_t  columns = (uint32_t)x1 - x0 + 1u, count = (uint32_t)px1 - px0 + 1u;
    const dgx_overlay_way_t way = dgx_overlay_way_of(overlay);
    uint16_t       *band = (uint16_t *)to;
    /* where a point of the panel lies on the screen, across the rows and along them */
#define DGX_ACROSS(py) ((int32_t)(area->mirror_y ? area->fb_height - 1u - (py) : (py)))
#define DGX_ALONG(px) ((int32_t)(area->mirror_x ? area->fb_width - 1u - (px) : (px)))
    if (!area->swap_xy) {
        /* a row of the panel is a row of the screen and of the layer: the layer is read along it */
        for (uint32_t py = from_py; py <= to_py; ++py) {
            const int32_t  sy = DGX_ACROSS(py), sx = area->mirror_x ? DGX_ALONG(px1) : DGX_ALONG(px0);
            const uint8_t *index = overlay->pixels + (size_t)(sy - overlay->y) * overlay->pitch + (size_t)(sx - overlay->x);
            uint16_t      *row   = band + (size_t)(py - band_first) * columns;
            /* the layer's points from the left of the screen on; on the panel from px0 on, or from px1 back when mirrored */
            /* the pixel of the band the layer's point j goes to, and the step to the next one */
            uint16_t *const base = row + ((area->mirror_x ? px1 : px0) - x0);
            const ptrdiff_t step = area->mirror_x ? -1 : 1;
            const int32_t lx = sx - overlay->x, ly = sy - overlay->y;
            for (uint32_t j = dgx_overlay_next_in(overlay, index, lx, ly, 0, count); j < count; j = dgx_overlay_next_in(overlay, index, lx, ly, j, count)) {
                j = dgx_fb_area_overlay_runs(overlay, base + (ptrdiff_t)j * step, step, index, j, count, way);
            }
        }
    } else {
        /*
         * A row of the panel is a column of the screen. The layer is read
         * along its own rows all the same: for every column of the panel,
         * the row of the layer at that y, over the x of the band's rows.
         */
        const int32_t  sx_a = DGX_ACROSS(from_py), sx_b = DGX_ACROSS(to_py);
        const int32_t  sx_lo = sx_a < sx_b ? sx_a : sx_b;
        const uint32_t n     = to_py - from_py + 1u;
        for (uint32_t k = 0; k < count; ++k) {
            const uint32_t px    = px0 + k;
            const int32_t  sy    = DGX_ALONG(px);
            const uint8_t *index = overlay->pixels + (size_t)(sy - overlay->y) * overlay->pitch + (size_t)(sx_lo - overlay->x);
            /* the screen's x = sx_lo + j is across the panel row from_py + j, or to_py - j when mirrored: a column of the band */
            uint16_t *const base = band + (size_t)((area->mirror_y ? to_py : from_py) - band_first) * columns + (px - x0);
            const ptrdiff_t step = area->mirror_y ? -(ptrdiff_t)columns : (ptrdiff_t)columns;
            const int32_t lx = sx_lo - overlay->x, ly = sy - overlay->y;
            for (uint32_t j = dgx_overlay_next_in(overlay, index, lx, ly, 0, n); j < n; j = dgx_overlay_next_in(overlay, index, lx, ly, j, n)) {
                j = dgx_fb_area_overlay_runs(overlay, base + (ptrdiff_t)j * step, step, index, j, n, way);
            }
        }
    }
#undef DGX_ACROSS
#undef DGX_ALONG
}

bool dgx_fb_area_command(dgx_fb_area_t *area, uint8_t command)
{
    switch (command) {
    case DGX_FB_AREA_WRITE:
        dgx_fb_area_rewind(area);
        break;
    case DGX_FB_AREA_SET_COLUMNS:
    case DGX_FB_AREA_SET_ROWS:
    case DGX_FB_AREA_WRITE_CONTINUE:
        break;
    default:
        area->command = 0;
        return false;
    }
    area->command = command;
    return true;
}

bool dgx_fb_area_data(dgx_fb_area_t *area, const uint8_t *data, uint32_t bytes)
{
    switch (area->command) {
    case DGX_FB_AREA_SET_COLUMNS:
        if (bytes >= 4) dgx_fb_area_set_columns(area, (uint16_t)(data[0] << 8 | data[1]), (uint16_t)(data[2] << 8 | data[3]));
        return true;
    case DGX_FB_AREA_SET_ROWS:
        if (bytes >= 4) dgx_fb_area_set_rows(area, (uint16_t)(data[0] << 8 | data[1]), (uint16_t)(data[2] << 8 | data[3]));
        return true;
    case DGX_FB_AREA_WRITE:
    case DGX_FB_AREA_WRITE_CONTINUE:
        dgx_fb_area_write(area, data, bytes / area->pixel_bytes);
        return true;
    default:
        return false;
    }
}

bool dgx_fb_area_take_dirty(dgx_fb_area_t *area, uint32_t *from, uint32_t *length)
{
    bool dirty = area->dirty_to > area->dirty_from;
    *from      = dirty ? area->dirty_from : 0;
    *length    = dirty ? area->dirty_to - area->dirty_from : 0;
    if (area->dirty_counted) {
        memset(area->dirty_rows, 0, (size_t)area->dirty_bands * sizeof(dgx_fb_area_rows_t));
        area->dirty_counted = false;
    }
    area->dirty_from   = UINT32_MAX;
    area->dirty_to     = 0;
    area->dirty_weight = 0;
    return dirty;
}

size_t dgx_fb_area_rows_size(const dgx_fb_area_t *area)
{
    const size_t pitch = (size_t)area->fb_width * area->pixel_bytes;
    if (!area->fb || (uintptr_t)area->fb % DGX_FB_AREA_CACHE_LINE || pitch % DGX_FB_AREA_CACHE_LINE) return 0;
    return pitch / DGX_FB_AREA_CACHE_LINE * sizeof(dgx_fb_area_rows_t);
}

void dgx_fb_area_count_rows(dgx_fb_area_t *area, dgx_fb_area_rows_t *rows)
{
    const size_t size = dgx_fb_area_rows_size(area);
    if (!size) rows = NULL;
    if (rows) memset(rows, 0, size);
    area->dirty_rows    = rows;
    area->dirty_bands   = (uint16_t)(size / sizeof(dgx_fb_area_rows_t));
    area->dirty_counted = false;
}

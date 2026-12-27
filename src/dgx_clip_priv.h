#pragma once
/*
 * The clip of a screen as the drawing code reads it: left and top are the
 * first column and row that may change, right and bottom one past the last.
 * A screen with no clip has 0, 0, width, height; an empty clip has right 0
 * or bottom 0. The pitch of the memory of a screen stays its width.
 */
#include <stdbool.h>

#include "dgx_screen.h"

static inline int dgx_clip_left(const dgx_screen_t *scr)
{
    return scr->clip_left;
}

static inline int dgx_clip_top(const dgx_screen_t *scr)
{
    return scr->clip_top;
}

static inline int dgx_clip_right(const dgx_screen_t *scr)
{
    return scr->width - scr->clip_right_inset;
}

static inline int dgx_clip_bottom(const dgx_screen_t *scr)
{
    return scr->height - scr->clip_bottom_inset;
}

/* the pixel may change */
static inline bool dgx_clip_has(const dgx_screen_t *scr, int x, int y)
{
    return x >= scr->clip_left && y >= scr->clip_top && x < scr->width - scr->clip_right_inset && y < scr->height - scr->clip_bottom_inset;
}

/* nothing of the rectangle, both ends included, may change */
static inline bool dgx_clip_misses(const dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    return right < scr->clip_left || bottom < scr->clip_top || left >= scr->width - scr->clip_right_inset ||
           top >= scr->height - scr->clip_bottom_inset;
}

/* all of the rectangle, both ends included, may change */
static inline bool dgx_clip_holds(const dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    return left >= scr->clip_left && top >= scr->clip_top && right < scr->width - scr->clip_right_inset &&
           bottom < scr->height - scr->clip_bottom_inset;
}

/* the whole screen may change */
static inline bool dgx_clip_is_whole(const dgx_screen_t *scr)
{
    return !(scr->clip_left | scr->clip_top | scr->clip_right_inset | scr->clip_bottom_inset);
}

/* the pending dirty area emptied, ready to be widened by a minimum and a maximum, see dgx_screen_t */
static inline void dgx_screen_dirty_clear(dgx_screen_t *scr)
{
    scr->dirty_left = scr->dirty_top = INT16_MAX;
    scr->dirty_right = scr->dirty_bottom = INT16_MIN;
}

/*
 * The pending dirty area widened by a rectangle, both ends included. A side is
 * stored only when it moves: pixels set one after another seldom move one, and
 * on the ESP32-P4 four stores at every pixel cost more than the tests.
 */
static inline void dgx_screen_dirty_widen(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    if (left < scr->dirty_left) scr->dirty_left = (int16_t)left;
    if (top < scr->dirty_top) scr->dirty_top = (int16_t)top;
    if (right + 1 > scr->dirty_right) scr->dirty_right = (int16_t)(right + 1);
    if (bottom + 1 > scr->dirty_bottom) scr->dirty_bottom = (int16_t)(bottom + 1);
}

/*
 * The update_screen() of a screen that sends nothing, a virtual screen: the
 * changed area of such a screen is kept only inside a batch, where a program
 * can take it.
 */
void dgx_screen_update_nothing(dgx_screen_t *scr, int left, int right, int top, int bottom);
/* get_pixel() of a screen that is not read, by which dgx_screen_is_readable() knows it: 0 */
uint32_t dgx_scr_get_pixel_sb(struct dgx_screen_t *scr, int x, int y);

/* the area widened and sent at once, outside a batch: a call of its own, so that the pixel functions stay short */
void dgx_screen_touch_now(dgx_screen_t *scr, int left, int right, int top, int bottom);

/*
 * The area marked as changed, as dgx_screen_touch() marks it, for an area
 * that is already inside the clip: the cut is left out. The pixels and the
 * rectangles of the screens come here, every one of them; the area is not
 * empty. Outside a batch the area of a screen that sends nothing would be
 * cleared again at once, so it is not kept at all.
 */
static inline void dgx_screen_touch_inside(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    if (scr->in_progress) {
        dgx_screen_dirty_widen(scr, left, right, top, bottom);
        return;
    }
    if (scr->update_screen != dgx_screen_update_nothing) dgx_screen_touch_now(scr, left, right, top, bottom);
}

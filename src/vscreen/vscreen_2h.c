#include <string.h>

#include "dgx_arch.h"
#include "dgx_bits.h"
#include "dgx_halves_priv.h"
#include "dgx_overlay_priv.h"
#include "dgx_screen_functions.h"
#include "drivers/dgx_lcd_init.h"
#include "dgx_vscreen.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../dgx_clip_priv.h"

typedef struct _dgx_vscreen_2h_t {
    /* first: the screen is a virtual screen to every function that takes one, its pixels and drawing are those of dgx_vscreen_init() */
    dgx_vscreen_t vscreen;
    dgx_screen_t *left_screen;
    dgx_screen_t *right_screen;
} dgx_vscreen_2h_t;

static const char TAG[] = "DGX V-Screen 2H";

// Initialize the display

/* the two panels share what only one of them can hold at a time */
static bool dgx_vscreen_2h_one_wire(const dgx_vscreen_2h_t *scr)
{
    const void *left = ((const dgx_screen_with_bus_t *)scr->left_screen)->bus->wire;
    return left && left == ((const dgx_screen_with_bus_t *)scr->right_screen)->bus->wire;
}

/* to a panel what the screen has: sending it is no drawing, and a clip the program gave the panel does not cut it */
static void dgx_vscreen_2h_send(dgx_screen_t *panel, int x, dgx_screen_t *src, int x_src, int top, int width, int height)
{
    const int16_t left = panel->clip_left, up = panel->clip_top, right = panel->clip_right_inset, down = panel->clip_bottom_inset;
    dgx_screen_unclip(panel);
    dgx_vscreen_region_to_screen(panel, x, top, src, x_src, top, width, height, 0);
    panel->clip_left = left, panel->clip_top = up, panel->clip_right_inset = right, panel->clip_bottom_inset = down;
}

static void dgx_vscreen_2h_update_area(dgx_screen_t *_scr, int left, int right, int top, int bottom) {
    dgx_vscreen_2h_t *scr = (dgx_vscreen_2h_t *)_scr;
    int ll = DGX_MAX(0, left);
    int lr = DGX_MIN(scr->left_screen->width - 1, right);
    int rl = DGX_MAX(scr->left_screen->width, left);
    int rr = DGX_MIN(scr->left_screen->width + scr->right_screen->width - 1, right);
    int lw = lr - ll + 1;
    int rw = rr - rl + 1;
    /*
     * Whole rows of both panels go side by side through their buses, the same
     * rows to each: only when the panels are of one height, or the shorter one
     * would be sent rows its window has no room for, and the window would take
     * them from its top again. Each panel is sent through the halves of its
     * bus buffer, a row to one and then a row to the other: both are 16-bit
     * and behind a bus that has a buffer, and no layer lies over either,
     * which only the way of one panel at a time mixes in. Two panels on one
     * host cannot go so: the bus held for one keeps the other waiting.
     */
    const int rows_top = DGX_MAX(0, top), rows_bottom = DGX_MIN(_scr->height - 1, bottom);
    if (dgx_transfer_bus_takes(scr->left_screen, 2u) && dgx_transfer_bus_takes(scr->right_screen, 2u) && lw == rw && lw == scr->left_screen->width &&
        rw == scr->right_screen->width && scr->left_screen->height == scr->right_screen->height && !dgx_vscreen_2h_one_wire(scr) &&
        !dgx_overlay_over(scr->left_screen, 0, rows_top, lw - 1, rows_bottom) &&
        !dgx_overlay_over(scr->right_screen, 0, rows_top, rw - 1, rows_bottom)) {
        top = DGX_MAX(0, top);
        bottom = DGX_MIN(_scr->height - 1, bottom);
        if (top > bottom) return;
        dgx_vscreen_halves_t lh, rh;
        dgx_vscreen_halves_window(&lh, scr->left_screen, ll, top, lw, bottom - top + 1, 2u);
        dgx_vscreen_halves_window(&rh, scr->right_screen, rl - scr->left_screen->width, top, rw, bottom - top + 1, 2u);
        for (int br = top; br <= bottom; ++br) {
            const uint8_t *lp_src = scr->vscreen.v_array + (size_t)_scr->width * (size_t)br * 2u;
            dgx_vscreen_send_row(&lh, lp_src, (uint32_t)lw * 2u);
            dgx_vscreen_send_row(&rh, lp_src + (size_t)scr->left_screen->width * 2u, (uint32_t)rw * 2u);
        }
        /* the last pieces of both are on their way when this returns, as before: whatever writes a bus buffer next waits for it */
        dgx_vscreen_halves_flush(&lh);
        dgx_vscreen_halves_flush(&rh);
    } else {
        if (lw > 0) dgx_vscreen_2h_send(scr->left_screen, ll, _scr, ll, top, lw, bottom - top + 1);
        if (rw > 0) dgx_vscreen_2h_send(scr->right_screen, rl - scr->left_screen->width, _scr, rl, top, rw, bottom - top + 1);
    }
}

dgx_screen_t *dgx_vscreen_2h_init(dgx_screen_t *left_screen, dgx_screen_t *right_screen) {
    /* the picture is kept in one depth for both: a panel of another one would get nothing */
    if (!left_screen || !right_screen || left_screen->color_bits != right_screen->color_bits) {
        ESP_LOGE(TAG, "two screens of one depth are needed");
        return NULL;
    }
    dgx_vscreen_t *vscr = (dgx_vscreen_t *)dgx_vscreen_init(1, 1, left_screen->color_bits, left_screen->rgb_order);
    if (!vscr) {
        ESP_LOGE(TAG, "Screen structure memory allocation failed");
        return NULL;
    }
    dgx_vscreen_2h_t *scr = (dgx_vscreen_2h_t *)calloc(1, sizeof(dgx_vscreen_2h_t));
    if (!scr) {
        ESP_LOGE(TAG, "Screen structure memory allocation failed");
        dgx_screen_destroy((dgx_screen_t **)&vscr);
        return NULL;
    }
    dgx_screen_t *base = &scr->vscreen.base;
    base->cg_row_shift = 0;
    base->cg_col_shift = 0;
    base->width = left_screen->width + right_screen->width;
    base->height = DGX_MAX(left_screen->height, right_screen->height);
    base->color_bits = left_screen->color_bits;
    base->rgb_order = left_screen->rgb_order;
    base->dir_x = DgxScreenLeftRight;
    base->dir_y = DgxScreenTopBottom;
    base->swap_xy = false;
    base->screen_name = "V-SCREEN 2H";
    base->screen_submodel = 0;
    base->screen_subtype = DgxVirtualBackScreen;
    dgx_screen_dirty_clear(base); /* nothing changed yet */
    base->circle = vscr->base.circle;
    base->destroy = vscr->base.destroy;
    base->set_pixel = vscr->base.set_pixel;
    base->fill_rectangle = vscr->base.fill_rectangle;
    base->draw_line = vscr->base.draw_line;
    base->get_pixel = vscr->base.get_pixel;
    base->set_area = vscr->base.set_area;
    base->write_area = vscr->base.write_area;
    base->wait = vscr->base.wait;
    base->solid_circle = vscr->base.solid_circle;
    base->update_screen = dgx_vscreen_2h_update_area;
    scr->left_screen = left_screen;
    scr->right_screen = right_screen;
    dgx_screen_destroy((dgx_screen_t **)&vscr);
    uint32_t asize = dgx_color_points_to_bytes(base->color_bits, base->width * base->height);

    scr->vscreen.v_array = calloc(asize, 1);
    if (!scr->vscreen.v_array) {
        ESP_LOGE(TAG, "Impossible to allocation memory");
        free(scr);
        return NULL;
    }
    return base;
}

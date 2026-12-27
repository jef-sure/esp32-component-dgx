/*
 * dgx_display.c
 *
 *  The commands dgx display of the Tcl interpreter, described in
 *  dgx_draw.tcmd: the backlight, the brightness, the contrast, the picture
 *  shown or not, the turn of a display and the refresh of e-paper, each by the
 *  call of dgx_screen.h of that name.
 *  What a display cannot do is an error of the script.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_screen.h"
#include "dgx_tcl_draw.h"

#include "dgx_draw_tcl.h"

/* what a call of a display gave: a display without the thing says so in the words of the command */
static dgx_tcl_status_t told(dgx_tcl_call_t *call, esp_err_t err, const char *without)
{
    if (err == ESP_OK) return DGX_TCL_OK;
    return dgx_tcl_error_code(call, err == ESP_ERR_NOT_SUPPORTED ? without : "the display did not take the command", "ESP_ERR", esp_err_to_name(err), err);
}

dgx_tcl_status_t dgx_tcl_draw_display_backlight(dgx_tcl_call_t *call, dgx_screen_t *screen, bool on)
{
    return told(call, dgx_screen_backlight(screen, on), "the screen has no backlight line of its own");
}

dgx_tcl_status_t dgx_tcl_draw_display_brightness(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t level)
{
    if (level < 0 || level > 255) return dgx_tcl_errorf(call, "bad brightness %d: must be from 0 to 255", (int)level);
    return told(call, dgx_screen_brightness(screen, (uint8_t)level), "the screen has no brightness to set");
}

dgx_tcl_status_t dgx_tcl_draw_display_contrast(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t level)
{
    if (level < 0 || level > 255) return dgx_tcl_errorf(call, "bad contrast %d: must be from 0 to 255", (int)level);
    return told(call, dgx_screen_contrast(screen, (uint8_t)level), "the screen has no contrast to set");
}

/* a second refresh would hold every script until the first one ends, about 20 s: the script waits for that itself */
dgx_tcl_status_t dgx_tcl_draw_display_refresh(dgx_tcl_call_t *call, dgx_screen_t *screen)
{
    if (dgx_screen_busy(screen)) return dgx_tcl_error(call, DGX_TCL_LIT("the panel is still changing its picture: dgx display busy tells when it is done"));
    return told(call, dgx_screen_refresh(screen), "the screen shows what is drawn by itself: only e-paper is refreshed");
}

dgx_tcl_status_t dgx_tcl_draw_display_busy(dgx_tcl_call_t *call, dgx_screen_t *screen)
{
    return dgx_tcl_return_bool(call, dgx_screen_busy(screen));
}

dgx_tcl_status_t dgx_tcl_draw_display_on(dgx_tcl_call_t *call, dgx_screen_t *screen)
{
    return told(call, dgx_screen_display(screen, true), "the screen cannot be turned on and off");
}

dgx_tcl_status_t dgx_tcl_draw_display_off(dgx_tcl_call_t *call, dgx_screen_t *screen)
{
    return told(call, dgx_screen_display(screen, false), "the screen cannot be turned on and off");
}

/*
 * The degrees are counted from how the program set the display up, which screen->turned keeps: a quarter turn at a
 * time from how it lies now. A quarter turn clockwise swaps the axes, and the two directions with them, one of them
 * reversed. Which one depends on the panel: one whose own columns or rows run the other way is set up mirrored to
 * look right, and there the same step would turn the picture counter-clockwise.
 */
dgx_tcl_status_t dgx_tcl_draw_display_turn(dgx_tcl_call_t *call, dgx_screen_t *screen, int32_t degrees)
{
    if (degrees < 0 || degrees > 270 || degrees % 90) return dgx_tcl_errorf(call, "bad turn %d: must be 0, 90, 180, or 270", (int)degrees);
    const uint8_t     turned = (uint8_t)(degrees / 90);
    dgx_orientation_t x = screen->dir_x, y = screen->dir_y;
    bool              swap     = screen->swap_xy;
    const bool        mirrored = (x != y) != swap;
    for (int n = (turned - screen->turned) & 3; n; n--) {
        const dgx_orientation_t was = x;
        x                           = (dgx_orientation_t)(mirrored ? (int)y : -(int)y);
        y                           = (dgx_orientation_t)(mirrored ? -(int)was : (int)was);
        swap                        = !swap;
    }
    const esp_err_t err = dgx_screen_orientation(screen, x, y, swap);
    if (err == ESP_OK) screen->turned = turned;
    return told(call, err, "the screen cannot be turned");
}

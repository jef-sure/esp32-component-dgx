/*
 * dgx_qr.c
 *
 *  The command dgx qr of the Tcl interpreter, described in dgx_qr.tcmd: a
 *  QR code made of a text and drawn, by dgx_qr_draw_text().
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_qr.h"
#include "dgx_tcl_draw.h"

#include "dgx_qr_tcl.h"

/* the largest coordinate in pixels, as the other commands dgx take them */
#define SIDE_MAX 32767

dgx_tcl_status_t dgx_tcl_qrs_qr(dgx_tcl_call_t *call, dgx_tcl_value_t screen, int32_t x, int32_t y, int32_t width, int32_t height, dgx_tcl_str_t text)
{
    void         *object;
    const int32_t place[] = {x, y, width, height};
    if (dgx_tcl_value_ref(call, screen, &dgx_tcl_draw_screen_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    for (size_t i = 0; i < 4; i++)
        if (place[i] < -SIDE_MAX || place[i] > SIDE_MAX) return dgx_tcl_errorf(call, "bad rectangle: %d must be from -32767 to 32767", (int)place[i]);
    /* a code of the part before a zero would be read as another text */
    if (strlen(text.text) != text.len) return dgx_tcl_error(call, DGX_TCL_LIT("a character of code 0 in the text of a QR code"));
    switch (dgx_qr_draw_text(object, (int)x, (int)y, (int)width, (int)height, text.text)) {
    case ESP_OK:
        return DGX_TCL_OK;
    case ESP_ERR_NO_MEM:
        return dgx_tcl_error(call, DGX_TCL_LIT("no memory for the QR code"));
    case ESP_ERR_INVALID_SIZE:
        return dgx_tcl_errorf(call, "the QR code does not fit in %dx%d pixels", (int)width, (int)height);
    default:
        return dgx_tcl_errorf(call, "a text of %u bytes is too long for a QR code", (unsigned)text.len);
    }
}

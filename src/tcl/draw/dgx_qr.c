/*
 * dgx_qr.c
 *
 *  The commands dgx qr of the Tcl interpreter, described in dgx_qr.tcmd: a
 *  QR code drawn of a text, or made once in the drawing memory and drawn
 *  many times, by dgx_qr.h.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "../../draw/dgx_qr_priv.h"
#include "dgx_tcl_draw.h"
#include "draw_memory.h"

#include "dgx_qr_tcl.h"

/* the largest coordinate in pixels, as the other commands dgx take them */
#define SIDE_MAX 32767

void dgx_tcl_qrs_release(dgx_qr_t *qr)
{
    dgx_tcl_draw_record_release(qr);
}

/* a code of a text in the common heap; false with the error set */
static bool make(dgx_tcl_call_t *call, dgx_tcl_str_t text, dgx_qr_ecc_t ecc, dgx_qr_t **qr)
{
    /* a code of the part before a zero would be read as another text */
    if (strlen(text.text) != text.len) {
        dgx_tcl_error(call, DGX_TCL_LIT("a character of code 0 in the text of a QR code"));
        return false;
    }
    const esp_err_t err = dgx_qr_make(text.text, ecc, qr);
    if (err == ESP_OK) return true;
    if (err == ESP_ERR_NO_MEM) dgx_tcl_error(call, DGX_TCL_LIT("no memory for the QR code"));
    else dgx_tcl_errorf(call, "a text of %u bytes is too long for a QR code", (unsigned)text.len);
    return false;
}

dgx_tcl_status_t dgx_tcl_qrs_qr_draw(dgx_tcl_call_t *call, dgx_tcl_value_t screen, int32_t x, int32_t y, int32_t width, int32_t height,
                                     dgx_tcl_value_t what)
{
    void         *on, *code;
    dgx_qr_t     *made = NULL;
    dgx_tcl_str_t text;
    const int32_t place[] = {x, y, width, height};
    if (dgx_tcl_value_ref(call, screen, &dgx_tcl_draw_screen_type, &on) != DGX_TCL_OK) return DGX_TCL_ERROR;
    for (size_t i = 0; i < 4; i++) {
        if (place[i] < -SIDE_MAX || place[i] > SIDE_MAX) return dgx_tcl_errorf(call, "bad rectangle: %d must be from -32767 to 32767", (int)place[i]);
    }
    if (dgx_tcl_value_str(call, what, &text) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (text.len && text.text[0] == '&') {
        /* a wrong name is an error, not a drawing of the name */
        if (dgx_tcl_value_ref(call, what, &dgx_tcl_qrs_qr_type, &code) != DGX_TCL_OK) return DGX_TCL_ERROR;
    } else {
        if (!make(call, text, DGX_QR_ECC_LOW, &made)) return DGX_TCL_ERROR;
        code = made;
    }
    const esp_err_t err = dgx_qr_draw(on, (int)x, (int)y, (int)width, (int)height, code);
    dgx_qr_destroy(&made);
    if (err == ESP_OK) return DGX_TCL_OK;
    return dgx_tcl_errorf(call, "the QR code does not fit in %dx%d pixels", (int)width, (int)height);
}

dgx_tcl_status_t dgx_tcl_qrs_qr_new(dgx_tcl_call_t *call, dgx_tcl_str_t text, dgx_tcl_qrs_ecc_t ecc)
{
    static const uint8_t levels[] = {[DGX_TCL_QRS_ECC_LOW]      = DGX_QR_ECC_LOW,
                                     [DGX_TCL_QRS_ECC_MEDIUM]   = DGX_QR_ECC_MEDIUM,
                                     [DGX_TCL_QRS_ECC_QUARTILE] = DGX_QR_ECC_QUARTILE,
                                     [DGX_TCL_QRS_ECC_HIGH]     = DGX_QR_ECC_HIGH};
    dgx_qr_t            *made;
    if (!make(call, text, (dgx_qr_ecc_t)levels[ecc], &made)) return DGX_TCL_ERROR;
    const size_t bytes = dgx_qr_bytes(made);
    void        *code  = dgx_tcl_draw_record(call, bytes, NULL, 0, NULL, "a QR code");
    if (code) memcpy(code, made, bytes);
    dgx_qr_destroy(&made);
    return code ? dgx_tcl_return_ref(call, &dgx_tcl_qrs_qr_type, code) : DGX_TCL_ERROR;
}

dgx_tcl_status_t dgx_tcl_qrs_qr_size(dgx_tcl_call_t *call, dgx_qr_t *code)
{
    return dgx_tcl_return_int(call, dgx_qr_size(code));
}

dgx_tcl_status_t dgx_tcl_qrs_qr_module(dgx_tcl_call_t *call, dgx_qr_t *code, int32_t x, int32_t y)
{
    return dgx_tcl_return_int(call, dgx_qr_module(code, (int)x, (int)y));
}

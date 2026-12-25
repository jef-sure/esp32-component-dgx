/*
 * dgx_jpeg.c
 *
 *  The commands dgx jpeg of the Tcl interpreter, described in dgx_jpeg.tcmd:
 *  the size of a JPEG picture, and the picture drawn. Its bytes are read
 *  where they lie: in a value of a script, in a pack of files, in what the
 *  program lends. Built with DGX_ENABLE_VSCREEN.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_jpeg.h"
#include "dgx_tcl_draw.h"
#include "dgx_vscreen.h"

#include "dgx_jpeg_tcl.h"

/* past this nothing of a picture is on any screen, and the places stay far from the ends of int */
#define PLACE_MAX 0x1000000

/* the picture a word gives, its bytes or a reference to one, made smaller; false with the error set */
static bool picture_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, int32_t reduce, dgx_jpeg_t *jpeg)
{
    dgx_tcl_bytes_t bytes;
    void           *object;
    if (reduce != 1 && reduce != 2 && reduce != 4 && reduce != 8) {
        dgx_tcl_errorf(call, "bad reduce %d: must be 1, 2, 4, or 8", (int)reduce);
        return false;
    }
    /* the bytes first: a picture read as the text of a reference would be copied. The name of one begins with & */
    if (dgx_tcl_value_bytes(call, word, &bytes) == DGX_TCL_OK && (!bytes.len || bytes.data[0] != '&')) {
        *jpeg = (dgx_jpeg_t){.data = bytes.data, .size = bytes.len};
    } else {
        if (dgx_tcl_value_ref(call, word, &dgx_tcl_jpeg_type, &object) != DGX_TCL_OK) return false;
        *jpeg = *(const dgx_jpeg_t *)object;
    }
    jpeg->reduce = (uint8_t)reduce;
    return true;
}

/* what dgx_jpeg.h returned, with its name and number in -errorcode */
static dgx_tcl_status_t failed(dgx_tcl_call_t *call, esp_err_t err)
{
    const char *message = "the picture can not be drawn";
    if (err == ESP_ERR_INVALID_ARG) message = "not a JPEG picture";
    else if (err == ESP_ERR_NOT_SUPPORTED) message = "a JPEG DGX does not decode: a progressive one, or of more than 8 bits a color";
    else if (err == ESP_ERR_NO_MEM) message = "no memory to decode the picture";
    else if (err == ESP_FAIL) message = "the picture is cut or spoiled: what has been decoded of it is drawn";
    return dgx_tcl_error_code(call, message, "ESP_ERR", esp_err_to_name(err), err);
}

dgx_tcl_status_t dgx_tcl_jpegs_jpeg_size(dgx_tcl_call_t *call, dgx_tcl_value_t picture, int32_t reduce)
{
    dgx_jpeg_t jpeg;
    int        width, height;
    if (!picture_of(call, picture, reduce, &jpeg)) return DGX_TCL_ERROR;
    const esp_err_t err = jpeg.read || jpeg.size ? dgx_jpeg_size(&jpeg, &width, &height) : ESP_ERR_INVALID_ARG;
    if (err != ESP_OK) return failed(call, err);
    if (dgx_tcl_append_int(call, width) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, height);
}

/* the ways -turn names, as DGX_VSCREEN_ORIENTED() takes them */
static const uint8_t turns[] = {
    [DGX_TCL_JPEGS_TURN_NONE] = DgxOutputNormal,         [DGX_TCL_JPEGS_TURN_90] = DgxOutputRotate90CW,
    [DGX_TCL_JPEGS_TURN_180] = DgxOutputRotate180,       [DGX_TCL_JPEGS_TURN_270] = DgxOutputRotate90CCW,
    [DGX_TCL_JPEGS_TURN_MIRRORX] = DgxOutputMirrorX,     [DGX_TCL_JPEGS_TURN_MIRRORY] = DgxOutputMirrorY,
    [DGX_TCL_JPEGS_TURN_TRANSPOSE] = DgxOutputTranspose, [DGX_TCL_JPEGS_TURN_TRANSVERSE] = DgxOutputTransverse,
};

dgx_tcl_status_t dgx_tcl_jpegs_jpeg_draw(dgx_tcl_call_t *call, dgx_tcl_value_t on, int32_t x, int32_t y, dgx_tcl_value_t picture, int32_t reduce,
                                         int32_t scale, dgx_tcl_jpegs_turn_t turn, int32_t opacity)
{
    void      *screen;
    dgx_jpeg_t jpeg;
    if (dgx_tcl_value_ref(call, on, &dgx_tcl_draw_screen_type, &screen) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (scale < 1 || scale > 255) return dgx_tcl_errorf(call, "bad scale %d: must be from 1 to 255", (int)scale);
    if (opacity < 0 || opacity > 255) return dgx_tcl_errorf(call, "bad opacity %d: must be from 0 to 255", (int)opacity);
    if (!picture_of(call, picture, reduce, &jpeg)) return DGX_TCL_ERROR;
    if (!jpeg.read && !jpeg.size) return failed(call, ESP_ERR_INVALID_ARG);
    if (x < -PLACE_MAX || x > PLACE_MAX || y < -PLACE_MAX || y > PLACE_MAX) return DGX_TCL_OK;
    const esp_err_t err =
        dgx_jpeg_draw(screen, (int)x, (int)y, &jpeg, DGX_VSCREEN_SCALE((int)scale) | DGX_VSCREEN_ORIENTED(turns[turn]) | DGX_VSCREEN_ALPHA(opacity));
    return err == ESP_OK ? DGX_TCL_OK : failed(call, err);
}

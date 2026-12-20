/*
 * dgx_image.c
 *
 *  The commands dgx of the Tcl interpreter for pictures of .dgxi files,
 *  described in dgx_image.tcmd: how many pictures a file holds, how long a
 *  picture of an animation is shown, and which picture a time shows.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_image_file.h"
#include "dgx_tcl_draw.h"

#include "dgx_image_tcl.h"

/* whether index names a picture of the file; false with the error set */
static bool index_ok(dgx_tcl_call_t *call, const dgx_image_file_t *file, int32_t index)
{
    if (index >= 0 && index < (int32_t)file->count) return true;
    dgx_tcl_errorf(call, "no picture %d: the file holds %d, from 0", (int)index, (int)file->count);
    return false;
}

dgx_tcl_status_t dgx_tcl_image_count(dgx_tcl_call_t *call, const dgx_image_file_t *picture)
{
    return dgx_tcl_return_int(call, picture->count);
}

dgx_tcl_status_t dgx_tcl_image_delay(dgx_tcl_call_t *call, const dgx_image_file_t *picture, int32_t index)
{
    if (!index_ok(call, picture, index)) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, (int32_t)dgx_image_file_delay(picture, (unsigned)index));
}

dgx_tcl_status_t dgx_tcl_image_frame(dgx_tcl_call_t *call, const dgx_image_file_t *picture, int32_t ms)
{
    if (ms < 0) return dgx_tcl_errorf(call, "a time before the start: %d", (int)ms);
    return dgx_tcl_return_int(call, (int32_t)dgx_image_file_frame(picture, (uint64_t)ms));
}

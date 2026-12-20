/*
 * image_size.h
 *
 *  What dgx size of dgx_draw.c asks of dgx_image.c: the type of the pictures and the size of one. dgx_draw.c reaches
 *  both through weak symbols, so that a firmware whose scripts draw no picture holds none of the code of pictures.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#pragma once

#include "dgx_image_file.h"
#include "dgx_tcl.h"

/** dgx size of a picture: the width and the height of picture index of the file, 0 when index is -1. */
dgx_tcl_status_t dgx_tcl_image_size_of(dgx_tcl_call_t *call, const dgx_image_file_t *picture, int32_t index);

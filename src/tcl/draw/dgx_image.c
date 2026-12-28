/*
 * dgx_image.c
 *
 *  The commands dgx of the Tcl interpreter for pictures of .dgxi files,
 *  described in dgx_image.tcmd: a picture drawn on a screen, its size, how
 *  many pictures a file holds, how long a picture of an animation is shown,
 *  and which picture a time shows.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_image.h"
#include "dgx_image_file.h"
#include "dgx_tcl_draw.h"
#include "draw_memory.h"

#include "dgx_image_tcl.h"

void dgx_tcl_image_picture_release(const dgx_image_file_t *file)
{
    dgx_tcl_draw_record_release(file);
}

/* whether index names a picture of the file; false with the error set */
static bool index_ok(dgx_tcl_call_t *call, const dgx_image_file_t *file, int32_t index)
{
    if (index >= 0 && index < (int32_t)file->count) return true;
    dgx_tcl_errorf(call, "no picture %d: the file holds %d, from 0", (int)index, (int)file->count);
    return false;
}

dgx_tcl_status_t dgx_tcl_image_image_count(dgx_tcl_call_t *call, const dgx_image_file_t *picture)
{
    return dgx_tcl_return_int(call, picture->count);
}

dgx_tcl_status_t dgx_tcl_image_image_size(dgx_tcl_call_t *call, const dgx_image_file_t *picture, int32_t index)
{
    dgx_image_file_picture_t one;
    if (!index_ok(call, picture, index)) return DGX_TCL_ERROR;
    if (dgx_image_file_picture(picture, (unsigned)index, &one) != ESP_OK)
        return dgx_tcl_error(call, DGX_TCL_LIT("the file gives no such picture"));
    if (dgx_tcl_append_int(call, one.width) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, one.height);
}

dgx_tcl_status_t dgx_tcl_image_image_delay(dgx_tcl_call_t *call, const dgx_image_file_t *picture, int32_t index)
{
    if (!index_ok(call, picture, index)) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, (int32_t)dgx_image_file_delay(picture, (unsigned)index));
}

dgx_tcl_status_t dgx_tcl_image_image_frame(dgx_tcl_call_t *call, const dgx_image_file_t *picture, int32_t ms)
{
    if (ms < 0) return dgx_tcl_errorf(call, "a time before the start: %d", (int)ms);
    return dgx_tcl_return_int(call, (int32_t)dgx_image_file_frame(picture, (uint64_t)ms));
}

/* a color 0xRRGGBB made a color of the screen; false with the error set */
static bool color_ok(dgx_tcl_call_t *call, const dgx_screen_t *screen, int32_t rgb, uint32_t *color)
{
    if (rgb < 0 || rgb > 0xffffff) {
        dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)rgb);
        return false;
    }
    *color = dgx_screen_rgb(screen, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
    return true;
}

/* the ways -turn names, as dgx_image_blit() takes them */
static const dgx_output_orientation_t turns[] = {
    [DGX_TCL_IMAGE_TURN_NONE] = DgxOutputNormal,         [DGX_TCL_IMAGE_TURN_90] = DgxOutputRotate90CW,
    [DGX_TCL_IMAGE_TURN_180] = DgxOutputRotate180,       [DGX_TCL_IMAGE_TURN_270] = DgxOutputRotate90CCW,
    [DGX_TCL_IMAGE_TURN_MIRRORX] = DgxOutputMirrorX,     [DGX_TCL_IMAGE_TURN_MIRRORY] = DgxOutputMirrorY,
    [DGX_TCL_IMAGE_TURN_TRANSPOSE] = DgxOutputTranspose, [DGX_TCL_IMAGE_TURN_TRANSVERSE] = DgxOutputTransverse,
};

/*
 * A picture of a palette drawn in the colors of its file, or in those of a table, the opacities being those of the file.
 * The colors and the opacities, 1.25 KB, are on the stack of this call alone, not of the command, so that a mask, a
 * silhouette or a picture of 16 bits does not take them.
 */
static __attribute__((noinline)) esp_err_t blit_in_colors(dgx_screen_t *scr, int x, int y, const dgx_image_file_t *file, const dgx_image_t *image,
                                                          const dgx_tcl_draw_colors_t *table, dgx_image_blit_t how)
{
    uint32_t colors[256];
    uint8_t  alpha[256];
    if (dgx_image_file_colors(file, scr, colors, alpha) != ESP_OK) return ESP_ERR_INVALID_ARG;
    for (int i = 0; (table->lut || table->rgb) && i < 256; i++) {
        const int32_t rgb = dgx_tcl_draw_color_at(table, i);
        colors[i]         = dgx_screen_rgb(scr, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb);
    }
    how.colors = colors, how.alpha = alpha;
    return dgx_image_blit(scr, x, y, image, &how);
}

dgx_tcl_status_t dgx_tcl_image_image_draw(dgx_tcl_call_t *call, dgx_tcl_value_t screen, int32_t x, int32_t y, const dgx_image_file_t *picture,
                                          int32_t index, int32_t scale, dgx_tcl_image_turn_t turn, int32_t color, int32_t bg, int32_t paper, bool soft,
                                          bool silhouette, dgx_tcl_value_t lut)
{
    dgx_tcl_draw_colors_t table;
    void            *ref;
    dgx_image_t      image;
    dgx_image_blit_t how = {.orientation = turns[turn], .scale = (uint8_t)scale};
    if (dgx_tcl_value_ref(call, screen, &dgx_tcl_draw_screen_type, &ref) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_screen_t *scr = ref;
    if (!index_ok(call, picture, index)) return DGX_TCL_ERROR;
    if (scale < 1 || scale > 255) return dgx_tcl_errorf(call, "bad scale %d: must be from 1 to 255", (int)scale);
    if (!dgx_tcl_draw_colors_of(call, lut, &table)) return DGX_TCL_ERROR;
    if ((table.lut || table.rgb) && (silhouette || picture->kind != DGX_IMAGE_FILE_INDEXED))
        return dgx_tcl_error(call, DGX_TCL_LIT("-lut gives the colors of a picture with a palette, not of a mask, a silhouette or a picture of colors"));
    if (bg != -1 && paper != -1) return dgx_tcl_error(call, DGX_TCL_LIT("-bg and -paper exclude each other"));
    const bool mask = picture->kind == DGX_IMAGE_FILE_MASK;
    if (silhouette && picture->kind == DGX_IMAGE_FILE_PIXELS)
        return dgx_tcl_error(call, DGX_TCL_LIT("-silhouette is for a picture of 1, 4 or 8 bits, which holds values, not colors"));
    if ((mask || silhouette) && color == -1)
        return mask ? dgx_tcl_error(call, DGX_TCL_LIT("a mask is drawn in one color: give -color"))
                    : dgx_tcl_error(call, DGX_TCL_LIT("a silhouette is drawn in one color: give -color"));
    if (!mask && !silhouette && color != -1) return dgx_tcl_error(call, DGX_TCL_LIT("-color is the color of a mask or of a silhouette"));
    if (color != -1 && !color_ok(call, scr, color, &how.color)) return DGX_TCL_ERROR;
    if (bg != -1) {
        if (!color_ok(call, scr, bg, &how.bg)) return DGX_TCL_ERROR;
        how.flags |= DGX_IMAGE_OPAQUE;
    }
    if (paper != -1) {
        if (!color_ok(call, scr, paper, &how.bg)) return DGX_TCL_ERROR;
        how.flags |= DGX_IMAGE_SOFT | DGX_IMAGE_BG;
    }
    if (soft) how.flags |= DGX_IMAGE_SOFT;
    if (mask || silhouette) how.flags |= DGX_IMAGE_SILHOUETTE;
    if (dgx_image_file_image(picture, (unsigned)index, &image) != ESP_OK)
        return dgx_tcl_error(call, DGX_TCL_LIT("the file gives no picture DGX draws: a file of pixels of another depth than 16"));
    const esp_err_t err = picture->kind == DGX_IMAGE_FILE_INDEXED && !silhouette ? blit_in_colors(scr, (int)x, (int)y, picture, &image, &table, how)
                                                                                 : dgx_image_blit(scr, (int)x, (int)y, &image, &how);
    if (err == ESP_OK) return DGX_TCL_OK;
    /* an error of DGX with its code, as ESP_ERR ESP_ERR_NO_MEM 257 */
    if (err == ESP_ERR_NO_MEM)
        return dgx_tcl_error_code(call, "no memory for a row of the picture on its way to the display", "ESP_ERR", "ESP_ERR_NO_MEM", err);
    return dgx_tcl_error_code(call, "the picture can not be drawn on this screen", "ESP_ERR", esp_err_to_name(err), err);
}

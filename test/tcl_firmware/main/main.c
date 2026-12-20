/*
 * A firmware that runs the script blink.tcl, compiled with it, whose
 * command lamp comes from the extension of components/lamp, added by
 * dgx_tcl_init(); or, built with TCL_FIRMWARE_DRAW, the script draw.tcl,
 * whose commands dgx draw on a screen in memory the program lends and ask
 * the size of a picture it lends.
 */
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#if TCL_FIRMWARE_DRAW
#include "dgx_tcl_draw.h"
#include "dgx_vscreen.h"
#define MODULE      dgx_asset_draw
#define MODULE_SIZE dgx_asset_draw_size
#else
#include "house_tcl.h"
#define MODULE      dgx_asset_blink
#define MODULE_SIZE dgx_asset_blink_size
/* the C of the program has the constants of its scripts by the header the build makes of house.tcmd */
_Static_assert(TCL_HOUSE_SWITCHES == 10 && TCL_HOUSE_PAUSE_MS == 250, "the constants of house.tcmd");
#endif

static void tcl_output(void *arg, const char *text, size_t len)
{
    fwrite(text, 1, len, stdout);
}

static void tcl_failed(void *arg, const char *message, const char *file, int line, const char *info)
{
    ESP_LOGE("tcl", "%s:%d: %s\n%s", file, line, message, info);
}

void app_main(void)
{
    static dgx_tcl_t        tcl;
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024);
    static dgx_tcl_unit_t   unit;
    const dgx_tcl_config_t  config = {
         .memory    = &memory,
         .uptime_us = esp_timer_get_time,
         .output    = tcl_output,
         .error     = tcl_failed,
    };
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
#if TCL_FIRMWARE_DRAW
    /* the screen the script draws on, as a program lends its display */
    static uint8_t frame[32 * 24 * 2];
    dgx_screen_t  *screen = dgx_vscreen_from_array(frame, 32, 24, 16, DgxScreenRGB);
    if (!screen || dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen) != DGX_TCL_OK) return;
    /* a picture of a file, as a program lends its icons; the script asks only its size */
    static dgx_image_file_t icon;
    if (dgx_image_file_open(dgx_asset_icon, dgx_asset_icon_size, &icon) != ESP_OK ||
        dgx_tcl_ref_add(&tcl, "&icon", &dgx_tcl_image_picture_type, &icon) != DGX_TCL_OK)
        return;
#endif
    if (dgx_tcl_load(&tcl, MODULE, MODULE_SIZE, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 64) == DGX_TCL_OK)
        for (;;) {
            int32_t wait = dgx_tcl_step(&tcl, (uint32_t)(esp_timer_get_time() / 1000), 100);
            if (wait < 0) break;
            vTaskDelay(pdMS_TO_TICKS(wait) + 1);
        }
    dgx_tcl_deinit(&tcl);
}

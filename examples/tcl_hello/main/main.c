/*
 * tcl_hello: a Tcl script on a CYD (ESP32-2432S028R), compiled with the
 * firmware and run by the interpreter of DGX. The script, hello.tcl, blinks
 * the LED of the board, takes the next color at each press of the BOOT
 * button and prints to the serial port; the program only sets the
 * interpreter up, with the ready-made configuration of dgx_tcl_freertos.h
 * and a queue for the events of the pins, and runs it. The commands gpio of
 * the script are added by dgx_tcl_init(), as the script calls them.
 */
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

#define BUILD 1340

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024); /* at most 16 KB of the common heap */
    static dgx_tcl_queue_t  events;
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   hello;

    ESP_LOGI("tcl_hello", "build %d, %u bytes of heap free", BUILD, (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    /* the interrupts of the pins, which gpio wait and gpio on turn on: the service is the program's choice for the whole chip */
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    /* where the interrupts put the events of the pins for the scripts */
    if (dgx_tcl_queue_init(&events, 16) != DGX_TCL_OK) return;
    /* the clock of esp_timer, puts on the serial port, errors in the log */
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    config.queue            = &events;
    config.stack_cells      = 128; /* the stack of each script, 1 KB; 256 cells without this line */
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    if (dgx_tcl_load(&tcl, dgx_asset_hello, dgx_asset_hello_size, &hello) != DGX_TCL_OK) return;
    if (dgx_tcl_start(&tcl, &hello, 0) != DGX_TCL_OK) return;
    /* the scripts run while the task waits for their time or for an event */
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}

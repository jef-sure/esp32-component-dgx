/*
 * tcl_console: Tcl typed on the serial port of a CYD (ESP32-2432S028R), and
 * a script given to the firmware as text, both compiled on the chip by the
 * interpreter of DGX. The program compiles a few procedures for the LED of
 * the board from a string with dgx_tcl_compile(), then reads commands from
 * the port that idf.py monitor opens and runs each, as tclsh does, while
 * the scripts it started go on.
 */
#include <stdio.h>
#include <string.h>

#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#include "dgx_tcl_gpio.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#if CONFIG_ESP_CONSOLE_UART
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#elif CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#endif

#define BUILD 1400

static const char *TAG = "tcl_console";

/*
 * The script of the program, compiled on the chip like any text that comes
 * while it runs: the LED of the CYD, red GPIO 4, green 16 and blue 17, each
 * lit while its pin is low.
 */
static const char led_script[] = "set leds {red 4 green 16 blue 17}\n"
                                 "dict for {color pin} $leds {\n"
                                 "    gpio set $pin 1\n"
                                 "    gpio mode $pin output\n"
                                 "}\n"
                                 "# led red, led green, led blue, led off\n"
                                 "proc led {color} {\n"
                                 "    global leds\n"
                                 "    dict for {c pin} $leds {gpio set $pin [expr {$c ne $color}]}\n"
                                 "}\n"
                                 "# blink green 5: five blinks, as a script of its own, while the console goes on\n"
                                 "proc blink {color times} {\n"
                                 "    for {set i 0} {$i < $times} {incr i} {\n"
                                 "        led $color\n"
                                 "        after 200\n"
                                 "        led off\n"
                                 "        after 200\n"
                                 "    }\n"
                                 "}\n"
                                 "puts {try: led green, after 0 {blink blue 5}, gpio get 0, uptime}\n";

/* the text of puts, and the results of the commands of the console */
static void tcl_output(void *arg, const char *text, size_t len)
{
    fwrite(text, 1, len, stdout);
}

/* an error no script caught, and the errors of the commands of the console */
static void tcl_failed(void *arg, const char *message, const char *file, int line, const char *info)
{
    printf("%s:%d: %s\n", file, line, message);
}

/*
 * The standard input through the driver of the port of the console, whose
 * buffer keeps what comes while the scripts run, a pasted script too: the
 * port alone keeps 128 bytes. The console sets it to read without waiting.
 */
static void console_driver(void)
{
#if CONFIG_ESP_CONSOLE_UART
    ESP_ERROR_CHECK(uart_driver_install(CONFIG_ESP_CONSOLE_UART_NUM, 2048, 0, 0, NULL, 0));
    uart_vfs_dev_use_driver(CONFIG_ESP_CONSOLE_UART_NUM);
#elif CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    config.rx_buffer_size                  = 2048;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&config));
    usb_serial_jtag_vfs_use_driver();
#endif
}

void app_main(void)
{
    /* the scripts, and the compiling of what is typed, take their memory from the common heap, at most 48 KB of it */
    static dgx_tcl_memory_t  memory = DGX_TCL_MEMORY_HEAP(48 * 1024);
    static dgx_tcl_queue_t   events;
    static dgx_tcl_t         tcl;
    static dgx_tcl_unit_t    leds;
    static dgx_tcl_console_t console;

    ESP_LOGI(TAG, "build %d, %u bytes of heap free", BUILD, (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    /* the interrupts of the pins, which gpio wait and gpio on turn on: the service is the program's choice for the whole chip */
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    if (dgx_tcl_queue_init(&events, 16) != DGX_TCL_OK) return;
    const dgx_tcl_config_t config = {
        .memory      = &memory,
        .queue       = &events,
        .stack_cells = 128,
        .uptime_us   = esp_timer_get_time,
        .output      = tcl_output,
        .error       = tcl_failed,
    };
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    /* a firmware that compiles no script at build time adds the commands gpio itself */
    if (dgx_tcl_gpio_init(&tcl) != DGX_TCL_OK) return;
    if (dgx_tcl_compile(&tcl, led_script, strlen(led_script), "leds.tcl", &leds) != DGX_TCL_OK || dgx_tcl_start(&tcl, &leds, 0) != DGX_TCL_OK) return;
    console_driver();
    dgx_tcl_console_init(&console, &tcl, 0);
    /* the scripts run, and every 20 ms at most the console reads what is typed */
    for (;;)
        dgx_tcl_console_step(&console, 1000, -1);
}

/*
 * sdspi_esp32.c
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#include "bus/dgx_sdspi_esp32.h"

#include <string.h>

/* The card finishes the block it has begun before it takes the next command, and a CMD12 without the clocks for that block
   is not enough: the first command of the mount would still meet its bytes. All of it goes under one CS. */
esp_err_t dgx_sdspi_recover(spi_host_device_t host_id, gpio_num_t cs)
{
    uint8_t out[1 + 6 + 512 + 32]; /* ones, and among them CMD12: 0x61 has its CRC7 */
    memset(out, 0xFF, sizeof out);
    memcpy(out + 1, (const uint8_t[]){0x40 | 12, 0, 0, 0, 0, 0x61}, 6);

    /* 400 kHz: the most a card takes before it is started */
    const spi_device_interface_config_t slow = {.clock_speed_hz = 400 * 1000, .spics_io_num = cs, .queue_size = 1};
    spi_device_handle_t                 device;
    esp_err_t                           err = spi_bus_add_device(host_id, &slow, &device);
    if (err != ESP_OK) return err;
    spi_transaction_t t = {.length = 8 * sizeof out, .tx_buffer = out};
    err                 = spi_device_polling_transmit(device, &t);
    spi_bus_remove_device(device);
    return err;
}

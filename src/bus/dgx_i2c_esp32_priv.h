#pragma once
/*
 * dgx_i2c_esp32_priv.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  The bus of dgx_i2c_init(), for its own code and the drivers of the panels of
 *  one bit a pixel, which send a page with its control byte in one transfer.
 */
#include <stdbool.h>
#include <stdint.h>

#include "bus/dgx_i2c_esp32.h"

typedef struct dgx_i2c_bus_t {
    dgx_bus_protocols_t     protocols;
    uint8_t                 i2c_address;
    i2c_port_t              i2c_num;
    gpio_num_t              sda;
    gpio_num_t              sclk;
    int                     clock_speed_hz;
    i2c_master_dev_handle_t dev_handle;
    i2c_master_bus_handle_t bus_handle;
    uint8_t                 cmd_single;
    uint8_t                 cmd_stream;
    uint8_t                 data_stream;
    bool                    owns_master_bus; /* the master bus is DGX's, shared by its displays on the port */
} dgx_i2c_bus_t;

/*
 * dgx_rgb_spi_priv.h
 *
 *  The three wires an RGB panel takes its commands on, a bus of its own
 *  beside the picture: CS, SCK and SDA of an SPI with no D/C line. A word is
 *  nine bits, the first of them 0 for a command and 1 for a parameter, the
 *  rest a byte from its highest bit; the panel takes a bit at the rising edge
 *  of the clock. The processor sets the levels itself: a table of commands is
 *  a few hundred bytes, sent once, and no SPI host of the chip is taken.
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#pragma once

#include <stdint.h>
#include <string.h>

#include "bus/dgx_bus_protocols.h"
#include "bus/dgx_rgb_esp32.h"
#include "dgx_arch.h"

typedef struct {
    dgx_bus_protocols_t protocols;
    dgx_rgb_spi_pins_t  pins;
} dgx_rgb_spi_t;

static inline void dgx_rgb_spi_word(const dgx_rgb_spi_pins_t *pins, uint32_t word)
{
    for (uint32_t bit = 0x100u; bit; bit >>= 1) {
        dgx_gpio_set_level(pins->sda, word & bit ? 1 : 0);
        dgx_gpio_set_level(pins->sck, 1);
        dgx_gpio_set_level(pins->sck, 0);
    }
}

/* the panel is selected for the words of one call only: levels that change on SCK and SDA later are not for it */
static inline void dgx_rgb_spi_words(dgx_bus_protocols_t *bus, uint32_t kind, const uint8_t *bytes, uint32_t count)
{
    const dgx_rgb_spi_pins_t *pins = &((dgx_rgb_spi_t *)bus)->pins;
    dgx_gpio_set_level(pins->cs, 0);
    for (uint32_t i = 0; i < count; ++i) dgx_rgb_spi_word(pins, kind | bytes[i]);
    dgx_gpio_set_level(pins->cs, 1);
}

static void dgx_rgb_spi_command(dgx_bus_protocols_t *bus, uint8_t command)
{
    dgx_rgb_spi_words(bus, 0x000u, &command, 1);
}

static void dgx_rgb_spi_data(dgx_bus_protocols_t *bus, const uint8_t *data, uint32_t len)
{
    dgx_rgb_spi_words(bus, 0x100u, data, len / 8u);
}

/* the wires as outputs, the panel not selected; they stay so for as long as the program runs */
static inline void dgx_rgb_spi_begin(dgx_rgb_spi_t *spi, const dgx_rgb_spi_pins_t *pins)
{
    memset(spi, 0, sizeof(*spi));
    spi->pins                    = *pins;
    spi->protocols.bus_type      = DGX_BUS_SPI;
    spi->protocols.bus_name      = "SPI of an RGB panel";
    spi->protocols.write_command = dgx_rgb_spi_command;
    spi->protocols.write_data    = dgx_rgb_spi_data;
    dgx_gpio_set_level(pins->cs, 1);
    dgx_gpio_set_direction(pins->cs, GPIO_MODE_OUTPUT);
    dgx_gpio_set_level(pins->cs, 1);
    dgx_gpio_set_direction(pins->sck, GPIO_MODE_OUTPUT);
    dgx_gpio_set_level(pins->sck, 0);
    dgx_gpio_set_direction(pins->sda, GPIO_MODE_OUTPUT);
    dgx_gpio_set_level(pins->sda, 0);
}

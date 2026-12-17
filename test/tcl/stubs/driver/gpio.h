#pragma once
/*
 * driver/gpio.h
 *
 *  The part of the GPIO driver of ESP-IDF that src/tcl/gpio.c calls, for
 *  its test on a computer: pins made up by test_tcl_gpio.c, which drives
 *  their lines and runs the handlers of their interrupts, as the service
 *  of GPIO interrupts does on a chip. The pins are those of an ESP32: 0 to
 *  39 without 20, 24 and 28 to 31, and 34 to 39 only inputs.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef int gpio_num_t;
#define GPIO_NUM_MAX 40

#define GPIO_IS_VALID_GPIO(pin)        ((pin) >= 0 && (pin) < GPIO_NUM_MAX && ((0xFF0EEFFFFFull >> (pin)) & 1))
#define GPIO_IS_VALID_OUTPUT_GPIO(pin) (GPIO_IS_VALID_GPIO(pin) && (pin) < 34)

typedef enum
{
    GPIO_MODE_DISABLE         = 0,
    GPIO_MODE_INPUT           = 1,
    GPIO_MODE_OUTPUT          = 2,
    GPIO_MODE_INPUT_OUTPUT    = 3,
    GPIO_MODE_OUTPUT_OD       = 6,
    GPIO_MODE_INPUT_OUTPUT_OD = 7,
} gpio_mode_t;

typedef enum
{
    GPIO_PULLUP_DISABLE,
    GPIO_PULLUP_ENABLE,
} gpio_pullup_t;

typedef enum
{
    GPIO_PULLDOWN_DISABLE,
    GPIO_PULLDOWN_ENABLE,
} gpio_pulldown_t;

typedef enum
{
    GPIO_INTR_DISABLE,
    GPIO_INTR_POSEDGE,
    GPIO_INTR_NEGEDGE,
    GPIO_INTR_ANYEDGE,
} gpio_int_type_t;

typedef struct
{
    uint64_t        pin_bit_mask;
    gpio_mode_t     mode;
    gpio_pullup_t   pull_up_en;
    gpio_pulldown_t pull_down_en;
    gpio_int_type_t intr_type;
} gpio_config_t;

typedef void (*gpio_isr_t)(void *arg);

esp_err_t gpio_config(const gpio_config_t *config);
esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level);
int       gpio_get_level(gpio_num_t pin);
esp_err_t gpio_set_intr_type(gpio_num_t pin, gpio_int_type_t type);
esp_err_t gpio_intr_disable(gpio_num_t pin);
/* ESP_ERR_INVALID_STATE without the service of GPIO interrupts, as on a chip; the interrupt of the pin is turned on */
esp_err_t gpio_isr_handler_add(gpio_num_t pin, gpio_isr_t handler, void *arg);
/* the interrupt of the pin is turned off */
esp_err_t gpio_isr_handler_remove(gpio_num_t pin);

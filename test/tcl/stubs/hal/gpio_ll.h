#pragma once
/*
 * hal/gpio_ll.h
 *
 *  The registers of the pins of ESP-IDF that src/tcl/gpio.c reads and
 *  writes itself, their levels, which its interrupt reads, and their
 *  inputs, for its test on a computer: the pins of stubs/driver/gpio.h,
 *  made up by test_tcl_gpio.c.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>

typedef struct gpio_dev_t gpio_dev_t;
extern gpio_dev_t         GPIO;

int  gpio_ll_get_level(gpio_dev_t *hw, uint32_t pin);
void gpio_ll_input_enable(gpio_dev_t *hw, uint32_t pin);

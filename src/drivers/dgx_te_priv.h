#pragma once
/*
 * dgx_te_priv.h
 *
 *  The TE line of a panel with memory of its own: high in the pause between
 *  two scans. An interrupt takes the times of its edges.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"

#include "../screen/dgx_bands_priv.h"

/* what the TE line of a panel tells */
typedef struct {
    gpio_num_t       gpio;
    volatile int64_t end_us;   /* the last end of a pulse: the panel starts a scan */
    volatile int32_t period_us;
    volatile int64_t start_us; /* the last start of a pulse */
    volatile int32_t pulse_us; /* how long a pulse is, the pause between two scans; 0 until one has been seen */
} dgx_te_t;

/* listen to the line te->gpio; false when it cannot be listened to. On the computer there is no line, and the time stands at 0. */
bool    dgx_te_start(dgx_te_t *te);
void    dgx_te_stop(dgx_te_t *te);
int64_t dgx_te_now(void);

/*
 * The scan as the line tells it, over `rows` rows of the panel; reversed: it
 * runs against the rows of the screen. False when no pulse has come lately.
 */
bool dgx_te_scan(const dgx_te_t *te, int rows, bool reversed, dgx_bands_scan_t *scan);

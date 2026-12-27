/*
 * te.c
 *
 *  The TE line of a panel, see dgx_te_priv.h.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_te_priv.h"

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_timer.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"

static void IRAM_ATTR dgx_te_isr(void *arg)
{
    dgx_te_t     *te  = (dgx_te_t *)arg;
    const int64_t now = esp_timer_get_time();
    if (gpio_ll_get_level(&GPIO, (uint32_t)te->gpio)) {
        te->start_us = now;
        return;
    }
    const int64_t period = now - te->end_us;
    if (period > 5000 && period < 50000) te->period_us = (int32_t)period;
    te->end_us = now;
    /* no pulse takes a quarter of the period: such a one has lost an edge, as one read late has */
    const int64_t pulse = now - te->start_us;
    if (pulse > 0 && pulse < te->period_us / 4) te->pulse_us = te->pulse_us ? (int32_t)((te->pulse_us * 7 + pulse) / 8) : (int32_t)pulse;
}

int64_t dgx_te_now(void)
{
    return esp_timer_get_time();
}

bool dgx_te_start(dgx_te_t *te)
{
    /* the service of GPIO interrupts is installed once: IDF logs an error at a second install, which serves the same */
    static bool         service_up;
    const gpio_config_t io = {.pin_bit_mask = 1ull << te->gpio, .mode = GPIO_MODE_INPUT, .intr_type = GPIO_INTR_ANYEDGE};
    if (gpio_config(&io) != ESP_OK) return false;
    if (!service_up) {
        const esp_err_t service = gpio_install_isr_service(0);
        if (service != ESP_OK && service != ESP_ERR_INVALID_STATE) return false; /* one the program has installed serves too */
        service_up = true;
    }
    return gpio_isr_handler_add(te->gpio, dgx_te_isr, te) == ESP_OK;
}

void dgx_te_stop(dgx_te_t *te)
{
    gpio_isr_handler_remove(te->gpio);
}
#else
int64_t dgx_te_now(void)
{
    return 0;
}

bool dgx_te_start(dgx_te_t *te)
{
    (void)te;
    return true;
}

void dgx_te_stop(dgx_te_t *te)
{
    (void)te;
}
#endif

bool dgx_te_scan(const dgx_te_t *te, int rows, bool reversed, dgx_bands_scan_t *scan)
{
    /* a pulse may end while its time is read in two halves */
    int64_t end;
    do end = te->end_us;
    while (end != te->end_us);
    const int32_t period = te->period_us, pulse = te->pulse_us;
    if (!end || period <= 0 || dgx_te_now() - end > 4 * (int64_t)period) return false;
    *scan = (dgx_bands_scan_t){
        .at_us     = end,
        .period_us = period,
        .pause_us  = pulse,
        .margin_us = 8 * (period - pulse) / rows, /* 8 rows */
        .reversed  = reversed,
    };
    return true;
}

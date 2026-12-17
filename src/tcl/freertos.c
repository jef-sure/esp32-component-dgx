/*
 * freertos.c
 *
 *  The ready-made configuration of the Tcl interpreter on a chip; the
 *  ready-made queue of events, a FreeRTOS queue of pairs of an event and
 *  its value, and the loop of the task of the interpreter that empties it;
 *  the ready-made ring of the messages of dgx_tcl_method_post(), a ring
 *  buffer of ESP-IDF. Built only with ESP-IDF: the core of the interpreter
 *  knows nothing of FreeRTOS.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"

#include "dgx_tcl_freertos.h"

/* the text of puts, on the standard output */
static void config_output(void *arg, const char *text, size_t len)
{
    fwrite(text, 1, len, stdout);
}

/* an error no script caught, with the chain of calls that led to it; a call refused, by its reason alone */
static void config_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    if (*file) ESP_LOGE("tcl", "%s:%d: %s", file, line, info);
    else ESP_LOGE("tcl", "%s", info);
}

dgx_tcl_config_t dgx_tcl_config_default(dgx_tcl_memory_t *memory)
{
    return (dgx_tcl_config_t){.memory = memory, .uptime_us = esp_timer_get_time, .output = config_output, .error = config_error};
}

typedef struct
{
    uint32_t event;
    int32_t  value;
} pair_t;

/* puts an event from an interrupt or from a task, whichever calls it; in IRAM, for an interrupt that runs while the flash is busy */
static bool IRAM_ATTR queue_put(void *arg, uint32_t event, int32_t value)
{
    const pair_t p = {event, value};
    if (xPortInIsrContext()) {
        BaseType_t woken = pdFALSE;
        bool       ok    = xQueueSendFromISR((QueueHandle_t)arg, &p, &woken) == pdTRUE;
        /* the form with the flag, which every port of FreeRTOS takes, that of the linux target too */
        portYIELD_FROM_ISR(woken);
        return ok;
    }
    return xQueueSend((QueueHandle_t)arg, &p, 0) == pdTRUE;
}

dgx_tcl_status_t dgx_tcl_queue_init(dgx_tcl_queue_t *queue, uint32_t length)
{
    QueueHandle_t q = xQueueCreate(length, sizeof(pair_t));
    queue->put      = q ? queue_put : NULL;
    queue->arg      = q;
    return q ? DGX_TCL_OK : DGX_TCL_ERROR;
}

void dgx_tcl_queue_deinit(dgx_tcl_queue_t *queue)
{
    if (queue->put == queue_put && queue->arg) vQueueDelete((QueueHandle_t)queue->arg);
    queue->put = NULL;
    queue->arg = NULL;
}

/* ticks of at least ms milliseconds: a wait cut short by rounding would only call dgx_tcl_step() for nothing */
static TickType_t ticks_of(int32_t ms)
{
    if (ms < 0) return portMAX_DELAY;
    return (TickType_t)(((uint32_t)ms + portTICK_PERIOD_MS - 1) / portTICK_PERIOD_MS);
}

int32_t dgx_tcl_step_wait(dgx_tcl_t *tcl, uint32_t steps, int32_t max_ms)
{
    int32_t wait = dgx_tcl_step(tcl, (uint32_t)(esp_timer_get_time() / 1000), steps), sleep = wait;
    if (sleep < 0 || (max_ms >= 0 && sleep > max_ms)) sleep = max_ms;
    const dgx_tcl_queue_t *q = tcl->config.queue;
    if (!q || q->put != queue_put) {
        /*
         * No queue to wait on: events come from the loop of the program,
         * which gets its turn after a tick when nothing limits the wait, so
         * that the task never spins while the scripts wait.
         */
        if (sleep < 0) vTaskDelay(1);
        else if (sleep > 0) vTaskDelay(ticks_of(sleep));
        return wait;
    }
    pair_t p;
    if (xQueueReceive((QueueHandle_t)q->arg, &p, ticks_of(sleep)) == pdTRUE) {
        /* event 0 is none: a message of the ring woke the task, which dgx_tcl_step() takes */
        do
            if (p.event) dgx_tcl_post(tcl, p.event, p.value);
        while (xQueueReceive((QueueHandle_t)q->arg, &p, 0) == pdTRUE);
    }
    return wait;
}

/*
 * The ring of messages: a ring buffer of ESP-IDF whose items are not split,
 * each message one item, written in the room the buffer gives it, and a
 * flag under a lock of its own: a message was sent since the task of the
 * interpreter last found the ring empty, so that only the first one wakes
 * it. The flag is cleared before the ring is looked at again, so that a
 * message sent meanwhile is taken or wakes the task.
 */
typedef struct
{
    RingbufHandle_t buf;
    portMUX_TYPE    lock;
    bool            woken;
} ring_t;

static void *ring_reserve(void *arg, size_t len)
{
    ring_t *r = arg;
    void   *p = NULL;
    return xRingbufferSendAcquire(r->buf, &p, len, 0) == pdTRUE ? p : NULL;
}

static bool ring_send(void *arg, void *message)
{
    ring_t *r = arg;
    xRingbufferSendComplete(r->buf, message);
    taskENTER_CRITICAL(&r->lock);
    bool wake = !r->woken;
    r->woken  = true;
    taskEXIT_CRITICAL(&r->lock);
    return wake;
}

static const void *ring_take(void *arg, size_t *len)
{
    ring_t *r = arg;
    void   *p = xRingbufferReceive(r->buf, len, 0);
    if (p) return p;
    taskENTER_CRITICAL(&r->lock);
    r->woken = false;
    taskEXIT_CRITICAL(&r->lock);
    return xRingbufferReceive(r->buf, len, 0);
}

static void ring_done(void *arg, const void *message)
{
    ring_t *r = arg;
    vRingbufferReturnItem(r->buf, (void *)message);
}

dgx_tcl_status_t dgx_tcl_ring_init(dgx_tcl_ring_t *ring, size_t bytes)
{
    ring_t *r = calloc(1, sizeof *r);
    if (r) r->buf = xRingbufferCreate(bytes, RINGBUF_TYPE_NOSPLIT);
    if (!r || !r->buf) {
        free(r);
        *ring = (dgx_tcl_ring_t){0};
        return DGX_TCL_ERROR;
    }
    portMUX_INITIALIZE(&r->lock);
    *ring = (dgx_tcl_ring_t){ring_reserve, ring_send, ring_take, ring_done, r};
    return DGX_TCL_OK;
}

void dgx_tcl_ring_deinit(dgx_tcl_ring_t *ring)
{
    ring_t *r = ring->arg;
    if (ring->reserve != ring_reserve || !r) return;
    vRingbufferDelete(r->buf);
    free(r);
    *ring = (dgx_tcl_ring_t){0};
}

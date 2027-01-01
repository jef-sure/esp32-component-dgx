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
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"

#include "dgx_tcl_freertos.h"
#include "dgx_tcl_priv.h"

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

/* waits for an event of the queue and hands those that came to the interpreter */
static void take_events(dgx_tcl_t *tcl, QueueHandle_t queue, TickType_t ticks)
{
    pair_t p;
    if (xQueueReceive(queue, &p, ticks) != pdTRUE) return;
    /* event 0 is none: a message of the ring, or the timer, woke the task, which dgx_tcl_step() serves */
    do
        if (p.event) dgx_tcl_post(tcl, p.event, p.value);
    while (xQueueReceive(queue, &p, 0) == pdTRUE);
}

/* the linux target of ESP-IDF has no one-shot timers of esp_timer: there a wait ends at a tick */
#if !CONFIG_IDF_TARGET_LINUX

/*
 * What wakes the task at the time a script is due: a timer of esp_timer,
 * which counts microseconds, where a wait of FreeRTOS ends at a tick, 1 or
 * 10 ms apart. It puts event 0 into the queue the task waits on, the
 * ready-made one, or a queue of one item of its own.
 */
typedef struct
{
    dgxt_waker_t       base;
    esp_timer_handle_t timer;
    QueueHandle_t      queue, own; /* the one it puts into; its own, NULL with the ready-made one */
    volatile bool      armed;      /* from the start of the timer until its function has ended, or the timer is stopped */
} waker_t;

static void waker_fire(void *arg)
{
    waker_t     *w = arg;
    const pair_t p = {0, 0};
    /* a full queue has woken the task already */
    xQueueSend(w->queue, &p, 0);
    w->armed = false;
}

/*
 * Stops the timer; when its function runs already, waits for it to end, as
 * it uses the queue. On the other core it ends within microseconds, which
 * are waited here: a tick would make the pause of a script 10 ms longer. A
 * task above that of esp_timer on its core has to let it run.
 */
static void waker_stop(waker_t *w)
{
    if (!w->armed) return;
    if (esp_timer_stop(w->timer) == ESP_OK) w->armed = false;
    for (int i = 0; w->armed && i < 100; i++)
        esp_rom_delay_us(1);
    while (w->armed)
        vTaskDelay(1);
}

static void waker_free(dgxt_waker_t *base)
{
    waker_t *w = (waker_t *)base;
    waker_stop(w);
    if (w->timer) esp_timer_delete(w->timer);
    if (w->own) vQueueDelete(w->own);
    free(w);
}

/* the waker of an interpreter, made at its first wait for a time; NULL without memory for it */
static waker_t *waker_of(dgx_tcl_t *tcl, QueueHandle_t queue)
{
    if (tcl->waker) return (waker_t *)tcl->waker;
    waker_t *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->base.free = waker_free;
    w->own       = queue ? NULL : xQueueCreate(1, sizeof(pair_t));
    w->queue     = queue ? queue : w->own;

    const esp_timer_create_args_t args = {.callback = waker_fire, .arg = w, .name = "dgx_tcl"};
    if (!w->queue || esp_timer_create(&args, &w->timer) != ESP_OK) {
        waker_free(&w->base);
        return NULL;
    }
    tcl->waker = &w->base;
    return w;
}

/* waits us microseconds, or for an event of the queue, NULL for none; false when nothing can wake the task then */
static bool wait_until_due(dgx_tcl_t *tcl, QueueHandle_t queue, int64_t us)
{
    waker_t *w = waker_of(tcl, queue);
    if (!w) return false;
    w->armed = true;
    if (esp_timer_start_once(w->timer, (uint64_t)us) != ESP_OK) {
        w->armed = false;
        return false;
    }
    take_events(tcl, w->queue, portMAX_DELAY);
    waker_stop(w);
    return true;
}

#else

static bool wait_until_due(dgx_tcl_t *tcl, QueueHandle_t queue, int64_t us)
{
    return false;
}

#endif

int32_t dgx_tcl_step_wait(dgx_tcl_t *tcl, uint32_t steps, int32_t max_ms)
{
    const int64_t at   = esp_timer_get_time();
    const bool    same = tcl->config.uptime_us == esp_timer_get_time;
    int32_t       wait = same ? dgxt_step_at(tcl, at, steps) : dgx_tcl_step(tcl, (uint32_t)((uint64_t)at / 1000), steps);

    const dgx_tcl_queue_t *q     = tcl->config.queue;
    const QueueHandle_t    queue = q && q->put == queue_put ? (QueueHandle_t)q->arg : NULL;
    if (wait > 0 && (max_ms < 0 || wait <= max_ms) && wait_until_due(tcl, queue, (int64_t)wait * 1000 - tcl->over_us)) return wait;
    int32_t sleep = wait < 0 || (max_ms >= 0 && wait > max_ms) ? max_ms : wait;
    if (queue) take_events(tcl, queue, ticks_of(sleep));
    /*
     * No queue to wait on: events come from the loop of the program,
     * which gets its turn after a tick when nothing limits the wait, so
     * that the task never spins while the scripts wait.
     */
    else if (sleep < 0) vTaskDelay(1);
    else if (sleep > 0) vTaskDelay(ticks_of(sleep));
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

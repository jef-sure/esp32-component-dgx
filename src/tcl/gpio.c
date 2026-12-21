/*
 * gpio.c
 *
 *  The commands gpio of the Tcl interpreter, described in gpio.tcmd: the
 *  mode and the level of a pin, a wait for an edge of it, and handlers of
 *  its edges. The interrupt of a pin, added to the service of GPIO
 *  interrupts the program installs, posts the event of the edge to the
 *  queue of the interpreter. Built only with ESP-IDF.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "hal/gpio_ll.h"

#include "dgx_tcl_gpio.h"
#include "gpio_tcl.h"

/* the edges of dgx_tcl_gpio_edge_t, rising, falling and any, a bit each */
#define EDGES        3u
#define EDGE(e)      (1u << (e))
#define RISING       EDGE(DGX_TCL_GPIO_EDGE_RISING)
#define FALLING      EDGE(DGX_TCL_GPIO_EDGE_FALLING)
#define ANY          EDGE(DGX_TCL_GPIO_EDGE_ANY)
#define ALL_EDGES    (RISING | FALLING | ANY)
#define WAITED_SHIFT 3u

/*
 * The pins of the chip, which serve one interpreter. The event of pin n at
 * edge e is first + n * EDGES + e. For each pin, want holds the edges it
 * has handlers of and, shifted by WAITED_SHIFT, the edges the commands
 * gpio wait that wait for it are waiting for, those of all of them until
 * the last ends. The interrupt reads tcl, first and want.
 */
static struct
{
    dgx_tcl_t *tcl;
    uint32_t   first;
    uint8_t    want[GPIO_NUM_MAX];
    uint16_t   waits[GPIO_NUM_MAX];
} pins;

/* the edges the interrupt of a pin is for */
static inline uint32_t edges_of(uint32_t want)
{
    return (want | want >> WAITED_SHIFT) & ALL_EDGES;
}

/*
 * The interrupt of a pin: the event of its edge, and that of any edge, for
 * those waited for or handled, valued by the level after the edge. An
 * interrupt of falling edges alone comes at a falling one, at level 0, and
 * one of rising edges alone at level 1; one of both reads the level to
 * tell them apart. In IRAM, for a service installed with
 * ESP_INTR_FLAG_IRAM, so it reads the level from the register itself.
 */
static void IRAM_ATTR pin_edge(void *arg)
{
    const uint32_t pin   = (uint32_t)(uintptr_t)arg;
    const uint32_t edges = edges_of(pins.want[pin]);
    uint32_t       level;
    if (!(edges & (RISING | ANY))) level = 0;
    else if (!(edges & (FALLING | ANY))) level = 1;
    else level = gpio_ll_get_level(&GPIO, pin) ? 1 : 0;
    uint32_t e = level ? DGX_TCL_GPIO_EDGE_RISING : DGX_TCL_GPIO_EDGE_FALLING;
    for (int i = 0; i < 2; i++, e = DGX_TCL_GPIO_EDGE_ANY)
        if (edges & EDGE(e)) dgx_tcl_post_from_isr(pins.tcl, pins.first + pin * EDGES + e, (int32_t)level);
}

/* the kind of interrupt for the edges of a pin, some */
static gpio_int_type_t intr_of(uint32_t edges)
{
    if (edges == RISING) return GPIO_INTR_POSEDGE;
    if (edges == FALLING) return GPIO_INTR_NEGEDGE;
    return GPIO_INTR_ANYEDGE;
}

/* the interrupt of a pin turned on for its edges, on the core of the service of the program */
static esp_err_t interrupt_on(uint32_t pin, uint32_t edges)
{
    gpio_intr_disable((gpio_num_t)pin);
    gpio_set_intr_type((gpio_num_t)pin, intr_of(edges));
    /* which turns it on again, on that core */
    return gpio_isr_handler_add((gpio_num_t)pin, pin_edge, (void *)(uintptr_t)pin);
}

/*
 * The edges a pin is wanted for, and its interrupt as they ask: turned on
 * with the first, its kind changed with them, turned off with the last.
 * Fails only without the service of GPIO interrupts, the pin then as it was.
 */
static esp_err_t pin_want(uint32_t pin, uint8_t want)
{
    const uint32_t edges = edges_of(want), had = edges_of(pins.want[pin]);
    const uint8_t  was = pins.want[pin];
    pins.want[pin]     = want;
    if (edges == had) return ESP_OK;
    if (!edges) {
        /* which turns the interrupt off too */
        gpio_isr_handler_remove((gpio_num_t)pin);
        gpio_set_intr_type((gpio_num_t)pin, GPIO_INTR_DISABLE);
        return ESP_OK;
    }
    /*
     * the input of the pin on, its output as it was, as gpio_input_enable() does, which driver/gpio.h declares only
     * from ESP-IDF 5.4: before, the driver keeps it to itself
     */
    if (!had) gpio_ll_input_enable(&GPIO, pin);
    const esp_err_t err = interrupt_on(pin, edges);
    if (err != ESP_OK) {
        gpio_set_intr_type((gpio_num_t)pin, GPIO_INTR_DISABLE);
        pins.want[pin] = was;
    }
    return err;
}

static bool pin_valid(int32_t pin)
{
    return pin >= 0 && pin < GPIO_NUM_MAX && GPIO_IS_VALID_GPIO(pin);
}

static dgx_tcl_status_t no_pin(dgx_tcl_call_t *call, int32_t pin)
{
    return dgx_tcl_errorf(call, "no such pin %d", (int)pin);
}

static dgx_tcl_status_t not_output(dgx_tcl_call_t *call, int32_t pin)
{
    return dgx_tcl_errorf(call, "pin %d cannot be an output", (int)pin);
}

/*
 * DGX_TCL_OK when the pin is one and its interrupt can post to this
 * interpreter, which has a queue for the events of interrupts and is the
 * one the pins serve; else the error why not.
 */
static dgx_tcl_status_t pin_usable(dgx_tcl_call_t *call, int32_t pin)
{
    if (!pin_valid(pin)) return no_pin(call, pin);
    if (!call->tcl->config.queue)
        return dgx_tcl_errorf(call, "pin %d has no interrupt: the configuration of the interpreter has no queue of events", (int)pin);
    if (pins.tcl != call->tcl) return dgx_tcl_error(call, DGX_TCL_LIT("the pins serve another interpreter"));
    return DGX_TCL_OK;
}

static dgx_tcl_status_t no_service(dgx_tcl_call_t *call, int32_t pin)
{
    return dgx_tcl_errorf(call, "pin %d has no interrupt: the program has not called gpio_install_isr_service()", (int)pin);
}

dgx_tcl_status_t dgx_tcl_gpio_mode(dgx_tcl_call_t *call, int32_t pin, dgx_tcl_gpio_mode_t mode)
{
    /* an output keeps its input, so that gpio get reads back the level */
    static const gpio_mode_t modes[] = {
        [DGX_TCL_GPIO_MODE_INPUT]     = GPIO_MODE_INPUT,
        [DGX_TCL_GPIO_MODE_OUTPUT]    = GPIO_MODE_INPUT_OUTPUT,
        [DGX_TCL_GPIO_MODE_PULLUP]    = GPIO_MODE_INPUT,
        [DGX_TCL_GPIO_MODE_OPENDRAIN] = GPIO_MODE_INPUT_OUTPUT_OD,
    };
    if (!pin_valid(pin)) return no_pin(call, pin);
    if ((mode == DGX_TCL_GPIO_MODE_OUTPUT || mode == DGX_TCL_GPIO_MODE_OPENDRAIN) && !GPIO_IS_VALID_OUTPUT_GPIO(pin)) return not_output(call, pin);
    const gpio_config_t config = {
        .pin_bit_mask = 1ull << pin,
        .mode         = modes[mode],
        .pull_up_en   = mode == DGX_TCL_GPIO_MODE_PULLUP ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&config) != ESP_OK) return dgx_tcl_errorf(call, "pin %d cannot be set up", (int)pin);
    /* gpio_config() turned the interrupt of the pin off: on again for the edges wanted */
    const uint32_t edges = edges_of(pins.want[pin]);
    if (edges && interrupt_on((uint32_t)pin, edges) != ESP_OK) return no_service(call, pin);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_gpio_set(dgx_tcl_call_t *call, int32_t pin, bool level)
{
    if (!pin_valid(pin)) return no_pin(call, pin);
    if (!GPIO_IS_VALID_OUTPUT_GPIO(pin)) return not_output(call, pin);
    gpio_set_level((gpio_num_t)pin, level);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_gpio_get(dgx_tcl_call_t *call, int32_t pin)
{
    if (!pin_valid(pin)) return no_pin(call, pin);
    return dgx_tcl_return_int(call, gpio_get_level((gpio_num_t)pin) ? 1 : 0);
}

dgx_tcl_status_t dgx_tcl_gpio_wait(dgx_tcl_call_t *call, int32_t pin, dgx_tcl_gpio_edge_t edge, int32_t timeout)
{
    if (call->entry == 0) {
        if (pin_usable(call, pin) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (pin_want((uint32_t)pin, (uint8_t)(pins.want[pin] | EDGE(edge) << WAITED_SHIFT)) != ESP_OK) return no_service(call, pin);
        pins.waits[pin]++;
        return dgx_tcl_wait_event(call, pins.first + (uint32_t)pin * EDGES + edge, timeout);
    }
    /* the edge came, the time ran out, or the script ended: the last wait for the pin takes its edges away */
    if (pins.tcl == call->tcl && pins.waits[pin] && !--pins.waits[pin]) pin_want((uint32_t)pin, pins.want[pin] & ALL_EDGES);
    if (call->entry == DGX_TCL_ENTRY_CANCEL || call->expired) return DGX_TCL_OK;
    return dgx_tcl_return_int(call, call->value);
}

dgx_tcl_status_t dgx_tcl_gpio_on(dgx_tcl_call_t *call, int32_t pin, dgx_tcl_gpio_edge_t edge, dgx_tcl_callback_t handler)
{
    dgx_tcl_list_t words;
    if (pin_usable(call, pin) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_value_list(call, handler.value, &words) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* the empty list takes the handler away */
    const uint8_t was  = pins.want[pin];
    const uint8_t want = dgx_tcl_list_count(words) ? was | EDGE(edge) : was & ~EDGE(edge);
    if (pin_want((uint32_t)pin, want) != ESP_OK) return no_service(call, pin);
    const dgx_tcl_status_t status = dgx_tcl_on_event(call, pins.first + (uint32_t)pin * EDGES + edge, handler);
    if (status != DGX_TCL_OK) pin_want((uint32_t)pin, was);
    return status;
}

dgx_tcl_status_t dgx_tcl_gpio_init(dgx_tcl_t *tcl)
{
    const uint32_t first = dgx_tcl_events(tcl, GPIO_NUM_MAX * EDGES);
    if (!first || dgx_tcl_add_commands(tcl, &dgx_tcl_gpio_commands, &pins) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* the pins are this interpreter's now: the interrupts of the one before are turned off */
    for (uint32_t pin = 0; pin < GPIO_NUM_MAX; pin++)
        if (edges_of(pins.want[pin])) pin_want(pin, 0);
    /*
     * the edges cleared before tcl changes, never to NULL: an interrupt of the one before, still running on the
     * other core, finds no edges or an interpreter to post to
     */
    memset(pins.want, 0, sizeof pins.want);
    memset(pins.waits, 0, sizeof pins.waits);
    pins.first = first;
    pins.tcl   = tcl;
    return DGX_TCL_OK;
}

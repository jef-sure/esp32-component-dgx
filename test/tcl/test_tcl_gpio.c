/*
 * test_tcl_gpio.c
 *
 *  The commands gpio of src/tcl/gpio.c on pins made up here, behind the
 *  GPIO driver of stubs/driver/gpio.h: the modes and the levels of pins,
 *  pins that are none or only inputs, waits for edges with and without a
 *  time limit, handlers of edges, the kinds of interrupt the edges ask
 *  for and the interrupt turned off when nothing wants it, the levels the
 *  interrupt posts, a program without the service of GPIO interrupts and
 *  an interpreter without a queue of events, a script ended while it
 *  waits, a second interpreter taking the pins, the set added twice, and
 *  the script of examples/tcl_hello.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_gpio.h"
#include "dgx_tcl_priv.h"
#include "driver/gpio.h"
#include "gpio_tcl.h"
#include "hal/gpio_ll.h"

/* ---- The pins ----------------------------------------------------------- */

typedef struct
{
    gpio_mode_t     mode;
    bool            pullup, input;
    uint32_t        out;  /* the level of the output register */
    int             line; /* the level the test drives the line to, -1 when it drives none */
    int             seen; /* the level read last, for the edges */
    gpio_int_type_t type;
    bool            enabled;
    gpio_isr_t      handler;
    void           *arg;
} pin_t;

static pin_t pin[GPIO_NUM_MAX];
static bool  service; /* whether the program installed the service of GPIO interrupts */
static int   interrupts;

struct gpio_dev_t
{
    int unused;
};
gpio_dev_t GPIO;

/* the level of the line: driven by the output, by the test, by the pull-up, or 0 */
static int line_of(int n)
{
    const pin_t *p = &pin[n];
    if (p->mode == GPIO_MODE_OUTPUT || p->mode == GPIO_MODE_INPUT_OUTPUT) return (int)p->out;
    if ((p->mode == GPIO_MODE_OUTPUT_OD || p->mode == GPIO_MODE_INPUT_OUTPUT_OD) && !p->out) return 0;
    if (p->line >= 0) return p->line;
    return p->pullup ? 1 : 0;
}

/* an edge of the line runs the handler of the pin, as the service does, when its interrupt is on for that edge */
static void settle(int n)
{
    pin_t    *p     = &pin[n];
    const int level = line_of(n);
    if (level == p->seen) return;
    p->seen = level;
    if (!p->enabled || !p->handler) return;
    if (p->type == GPIO_INTR_ANYEDGE || (p->type == GPIO_INTR_POSEDGE && level) || (p->type == GPIO_INTR_NEGEDGE && !level)) {
        interrupts++;
        p->handler(p->arg);
    }
}

static void drive(int n, int level)
{
    pin[n].line = level;
    settle(n);
}

static void pins_reset(void)
{
    memset(pin, 0, sizeof pin);
    for (int n = 0; n < GPIO_NUM_MAX; n++)
        pin[n].line = -1;
    service    = true;
    interrupts = 0;
}

esp_err_t gpio_config(const gpio_config_t *config)
{
    for (int n = 0; n < GPIO_NUM_MAX; n++) {
        if (!(config->pin_bit_mask >> n & 1)) continue;
        if (!GPIO_IS_VALID_GPIO(n) || ((config->mode & GPIO_MODE_OUTPUT) && !GPIO_IS_VALID_OUTPUT_GPIO(n))) return ESP_ERR_INVALID_ARG;
        pin_t *p   = &pin[n];
        p->mode    = config->mode;
        p->input   = config->mode & GPIO_MODE_INPUT;
        p->pullup  = config->pull_up_en;
        p->type    = config->intr_type;
        p->enabled = config->intr_type != GPIO_INTR_DISABLE;
        settle(n);
    }
    return ESP_OK;
}

esp_err_t gpio_set_level(gpio_num_t n, uint32_t level)
{
    if (!GPIO_IS_VALID_OUTPUT_GPIO(n)) return ESP_ERR_INVALID_ARG;
    pin[n].out = level ? 1 : 0;
    settle(n);
    return ESP_OK;
}

int gpio_get_level(gpio_num_t n)
{
    return GPIO_IS_VALID_GPIO(n) && pin[n].input ? line_of(n) : 0;
}

int gpio_ll_get_level(gpio_dev_t *hw, uint32_t n)
{
    CHECK(hw == &GPIO);
    return gpio_get_level((gpio_num_t)n);
}

void gpio_ll_input_enable(gpio_dev_t *hw, uint32_t n)
{
    CHECK(hw == &GPIO);
    pin[n].input = true;
}

esp_err_t gpio_set_intr_type(gpio_num_t n, gpio_int_type_t type)
{
    pin[n].type = type;
    return ESP_OK;
}

esp_err_t gpio_intr_disable(gpio_num_t n)
{
    pin[n].enabled = false;
    return ESP_OK;
}

esp_err_t gpio_isr_handler_add(gpio_num_t n, gpio_isr_t handler, void *arg)
{
    if (!service) return ESP_ERR_INVALID_STATE;
    pin[n].handler = handler;
    pin[n].arg     = arg;
    pin[n].enabled = true;
    return ESP_OK;
}

esp_err_t gpio_isr_handler_remove(gpio_num_t n)
{
    if (!service) return ESP_ERR_INVALID_STATE;
    pin[n].handler = NULL;
    pin[n].arg     = NULL;
    pin[n].enabled = false;
    return ESP_OK;
}

/* whether the interrupt of a pin is off, as the set leaves a pin nothing waits for or handles */
static bool quiet(int n)
{
    return !pin[n].enabled && !pin[n].handler && pin[n].type == GPIO_INTR_DISABLE;
}

/* whether the interrupt of a pin is on, of that kind */
static bool armed(int n, gpio_int_type_t type)
{
    if (!(pin[n].enabled && pin[n].handler && pin[n].type == type))
        fprintf(stderr, "    pin %d: enabled %d, handler %d, type %d, not %d\n", n, pin[n].enabled, pin[n].handler != NULL, pin[n].type, type);
    return pin[n].enabled && pin[n].handler && pin[n].type == type;
}

/* ---- The queue of events, which a program on a computer passes on itself ---- */

static struct
{
    uint32_t event;
    int32_t  value;
} posted[64];
static int nposted;

static bool put(void *arg, uint32_t event, int32_t value)
{
    (void)arg;
    if (nposted == 64) return false;
    posted[nposted].event   = event;
    posted[nposted++].value = value;
    return true;
}

static dgx_tcl_queue_t queue = {put, NULL};

/* the event of a pin at an edge, in an interpreter where the set took the first numbers */
static uint32_t event_of(int n, dgx_tcl_gpio_edge_t edge)
{
    return 1 + (uint32_t)n * 3 + edge;
}

/* whether the events posted are these, pairs of an event and its value, which are then passed on */
static bool posts(dgx_tcl_t *tcl, int count, ...)
{
    va_list ap;
    bool    same = nposted == count;
    va_start(ap, count);
    for (int i = 0; i < count && same; i++) {
        const uint32_t event = va_arg(ap, uint32_t);
        const int32_t  value = va_arg(ap, int32_t);
        same                 = posted[i].event == event && posted[i].value == value;
    }
    va_end(ap);
    if (!same) {
        fprintf(stderr, "    %d posted:", nposted);
        for (int i = 0; i < nposted; i++)
            fprintf(stderr, " %u=%d", (unsigned)posted[i].event, (int)posted[i].value);
        fprintf(stderr, "\n");
    }
    for (int i = 0; i < nposted; i++)
        dgx_tcl_post(tcl, posted[i].event, posted[i].value);
    nposted = 0;
    return same;
}

/* ---- Interpreters ------------------------------------------------------- */

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);
static char             out[1024], error[1024];

static void put_out(void *arg, const char *text, size_t len)
{
    size_t n = strlen(out);
    (void)arg;
    snprintf(out + n, sizeof out - n, "%.*s", (int)len, text);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    size_t n = strlen(error);
    (void)arg, (void)file, (void)line, (void)info;
    snprintf(error + n, sizeof error - n, "%s\n", message);
}

/* whether the output so far is text, which is then taken */
static bool said(const char *text)
{
    bool same = !strcmp(out, text);
    if (!same) fprintf(stderr, "    output \"%s\", not \"%s\"\n", out, text);
    out[0] = 0;
    return same;
}

static dgxt_tcmd_t cmds;

/* the descriptions of the set, from its file, for the compiler */
static void read_cmds(void)
{
    static char          text[4096];
    FILE                *f = fopen("../../src/tcl/gpio.tcmd", "rb");
    size_t               n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "gpio.tcmd", text, n, &err));
}

/* the modules loaded, whose bytes stay until the end */
static uint8_t *modules[32];
static size_t   sizes[32];
static int      nmodules;

static void free_modules(void)
{
    while (nmodules--)
        dgxt_free(&cmem, modules[nmodules], sizes[nmodules]);
    nmodules = 0;
}

static uint32_t now_ms;

static int64_t uptime(void)
{
    return (int64_t)now_ms * 1000;
}

/* an interpreter with the set gpio, from time 0 on */
static bool setup(dgx_tcl_t *tcl)
{
    const dgx_tcl_config_t config = {
        .memory = &memory, .queue = &queue, .stack_cells = 100, .uptime_us = uptime, .output = put_out, .error = put_error};
    out[0] = error[0] = 0;
    now_ms            = 0;
    nposted           = 0;
    return dgx_tcl_init(tcl, &config) == DGX_TCL_OK && dgx_tcl_gpio_init(tcl) == DGX_TCL_OK;
}

/* a script compiled with the descriptions of gpio, loaded and started */
static bool run(dgx_tcl_t *tcl, const char *text)
{
    const dgxt_compile_opts_t opts = {.cmds = &cmds};
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    size_t                    size   = 0;
    dgx_tcl_unit_t            unit;
    if (nmodules == 32 || !dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err)) {
        fprintf(stderr, "compiling: %u: %s\n", (unsigned)err.line, err.text);
        return false;
    }
    modules[nmodules] = module;
    sizes[nmodules++] = size;
    return dgx_tcl_load(tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(tcl, &unit, 0) == DGX_TCL_OK;
}

static int32_t step(dgx_tcl_t *tcl, uint32_t at)
{
    now_ms = at;
    return dgx_tcl_step(tcl, at, 100000);
}

static void done(dgx_tcl_t *tcl)
{
    dgx_tcl_deinit(tcl);
    free_modules();
    CHECK(memory.used == 0);
}

/* ---- Modes and levels --------------------------------------------------- */

/* an output reads back its level; an input pulled up reads 1 until its line is driven low; gpio set before the mode */
static void test_levels(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "gpio mode 4 output\ngpio set 4 1\nlappend r [gpio get 4]\ngpio set 4 0\nlappend r [gpio get 4]\n"
                    "gpio mode 0 pullup\nlappend r [gpio get 0]\ngpio mode 2 input\nlappend r [gpio get 2]\n"
                    "gpio set 16 1\ngpio mode 16 output\nlappend r [gpio get 16]\n"
                    "gpio mode 35 input\nlappend r [gpio get 35]\nputs $r\n"));
    CHECK(step(&tcl, 0) == -1 && said("1 0 1 0 1 0\n") && !error[0]);
    CHECK(pin[4].mode == GPIO_MODE_INPUT_OUTPUT && !pin[4].pullup && pin[0].mode == GPIO_MODE_INPUT && pin[0].pullup);
    CHECK(pin[2].mode == GPIO_MODE_INPUT && !pin[2].pullup && pin[16].out == 1);
    drive(0, 0);
    drive(2, 1);
    CHECK(run(&tcl, "puts \"[gpio get 0] [gpio get 2]\"\n") && step(&tcl, 0) == -1 && said("0 1\n"));
    /* an open drain reads its line: low while it pulls it low, the line's level when it lets go */
    CHECK(run(&tcl, "gpio mode 5 opendrain\ngpio set 5 0\nlappend o [gpio get 5]\ngpio set 5 1\nlappend o [gpio get 5]\nputs $o\n"));
    CHECK(step(&tcl, 0) == -1 && said("0 0\n") && pin[5].mode == GPIO_MODE_INPUT_OUTPUT_OD);
    drive(5, 1);
    CHECK(run(&tcl, "puts [gpio get 5]\n") && step(&tcl, 0) == -1 && said("1\n"));
    /* no interrupt is turned on by any of it */
    for (int n = 0; n < GPIO_NUM_MAX; n++)
        CHECK(quiet(n));
    done(&tcl);
}

/* pins that are none, and pins that are only inputs, are errors of the commands */
static void test_bad_pins(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "catch {gpio mode 20 input} m; puts $m\ncatch {gpio mode 99 output} m; puts $m\ncatch {gpio get -1} m; puts $m\n"
                    "catch {gpio set 40 1} m; puts $m\ncatch {gpio wait 24 falling} m; puts $m\ncatch {gpio on 31 rising puts} m; puts $m\n"
                    "catch {gpio set 34 1} m; puts $m\ncatch {gpio mode 35 output} m; puts $m\ncatch {gpio mode 39 opendrain} m; puts $m\n"
                    "set how sideways\ncatch {gpio mode 4 $how} m\nputs $m\n"
                    "set e up\ncatch {gpio wait 0 $e} m\nputs $m\n"));
    CHECK(step(&tcl, 0) == -1 && said("no such pin 20\nno such pin 99\nno such pin -1\nno such pin 40\nno such pin 24\nno such pin 31\n"
                                      "pin 34 cannot be an output\npin 35 cannot be an output\npin 39 cannot be an output\n"
                                      "bad mode \"sideways\": must be input, output, pullup, or opendrain\n"
                                      "bad edge \"up\": must be rising, falling, or any\n"));
    CHECK(pin[35].mode == GPIO_MODE_DISABLE && pin[39].mode == GPIO_MODE_DISABLE && quiet(24) && quiet(31));
    done(&tcl);
}

/* ---- Waits -------------------------------------------------------------- */

/* a wait for a falling edge: the interrupt of falling edges while it waits, the level 0, the interrupt off after */
static void test_wait(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "gpio mode 0 pullup\nputs \"got [gpio wait 0 falling -timeout 1000]\"\nputs \"then [gpio wait 0 rising]\"\n"));
    CHECK(step(&tcl, 0) == 1000 && said("") && armed(0, GPIO_INTR_NEGEDGE));
    drive(0, 0);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0));
    /* the next wait, of rising edges, turns the interrupt to them */
    CHECK(step(&tcl, 5) == -1 && said("got 0\n") && armed(0, GPIO_INTR_POSEDGE));
    drive(0, 1);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_RISING), 1));
    CHECK(step(&tcl, 7) == -1 && said("then 1\n") && quiet(0) && interrupts == 2);
    /* nothing waits: an edge interrupts nothing */
    drive(0, 0);
    CHECK(posts(&tcl, 0) && interrupts == 2);
    done(&tcl);
}

/* the time runs out: the empty string, and the interrupt off */
static void test_wait_timeout(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "gpio mode 0 pullup\nset r [gpio wait 0 falling -timeout 100]\nputs \"<$r>\"\n"));
    CHECK(step(&tcl, 0) == 100 && armed(0, GPIO_INTR_NEGEDGE));
    CHECK(step(&tcl, 100) == -1 && said("<>\n") && quiet(0));
    done(&tcl);
}

/* any edge: the interrupt of both, the level telling which one came */
static void test_wait_any(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "gpio mode 13 pullup\nlappend r [gpio wait 13 any]\nlappend r [gpio wait 13 any]\nputs $r\n"));
    CHECK(step(&tcl, 0) == -1 && armed(13, GPIO_INTR_ANYEDGE));
    drive(13, 0);
    CHECK(posts(&tcl, 1, event_of(13, DGX_TCL_GPIO_EDGE_ANY), 0));
    CHECK(step(&tcl, 1) == -1 && armed(13, GPIO_INTR_ANYEDGE));
    drive(13, 1);
    CHECK(posts(&tcl, 1, event_of(13, DGX_TCL_GPIO_EDGE_ANY), 1));
    CHECK(step(&tcl, 2) == -1 && said("0 1\n") && quiet(13));
    done(&tcl);
}

/* two scripts wait for one pin, for different edges: the interrupt serves both, and is off when the last is done */
static void test_wait_two(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "gpio mode 0 pullup\nafter 0 {puts \"rose [gpio wait 0 rising]\"}\nputs \"fell [gpio wait 0 falling]\"\n"));
    CHECK(step(&tcl, 0) == -1 && armed(0, GPIO_INTR_ANYEDGE));
    drive(0, 0);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0));
    CHECK(step(&tcl, 1) == -1 && said("fell 0\n") && armed(0, GPIO_INTR_ANYEDGE));
    drive(0, 1);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_RISING), 1));
    CHECK(step(&tcl, 2) == -1 && said("rose 1\n") && quiet(0));
    done(&tcl);
}

/* ---- Handlers ----------------------------------------------------------- */

/* a handler of each edge: the level as its last word; a wait takes an edge from the handler; the empty list removes one */
static void test_on(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "proc show {what level} {puts \"$what $level\"}\ngpio mode 0 pullup\ngpio on 0 falling {show down}\n"));
    CHECK(step(&tcl, 0) == -1 && armed(0, GPIO_INTR_NEGEDGE));
    drive(0, 0);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0));
    CHECK(step(&tcl, 1) == -1 && said("down 0\n"));
    /* a rising edge interrupts nothing */
    drive(0, 1);
    CHECK(posts(&tcl, 0) && interrupts == 1);
    /* a module compiled alone knows the procedures it defines */
    CHECK(run(&tcl, "proc show {what level} {puts \"$what $level\"}\ngpio on 0 rising {show up}\n") && step(&tcl, 2) == -1 &&
          armed(0, GPIO_INTR_ANYEDGE));
    drive(0, 0);
    drive(0, 1);
    CHECK(posts(&tcl, 2, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0, event_of(0, DGX_TCL_GPIO_EDGE_RISING), 1));
    CHECK(step(&tcl, 3) == -1 && said("down 0\nup 1\n"));
    /* a script that waits for the edge takes it, and the handler does not run */
    CHECK(run(&tcl, "puts \"waited [gpio wait 0 falling]\"\n") && step(&tcl, 4) == -1);
    drive(0, 0);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0));
    CHECK(step(&tcl, 5) == -1 && said("waited 0\n") && armed(0, GPIO_INTR_ANYEDGE));
    /* the handler of rising edges taken away: falling ones alone; then the other, and the interrupt is off */
    CHECK(run(&tcl, "gpio on 0 rising {}\n") && step(&tcl, 6) == -1 && armed(0, GPIO_INTR_NEGEDGE));
    CHECK(run(&tcl, "gpio on 0 falling {}\n") && step(&tcl, 7) == -1 && quiet(0));
    drive(0, 1);
    drive(0, 0);
    CHECK(posts(&tcl, 0) && !error[0]);
    done(&tcl);
}

/* a handler of any edge, and one of the falling edge of the same pin: a falling edge runs both */
static void test_on_any(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl,
              "proc show {what level} {puts \"$what $level\"}\ngpio mode 21 pullup\ngpio on 21 any {show any}\ngpio on 21 falling {show fell}\n"));
    CHECK(step(&tcl, 0) == -1 && armed(21, GPIO_INTR_ANYEDGE));
    drive(21, 0);
    CHECK(posts(&tcl, 2, event_of(21, DGX_TCL_GPIO_EDGE_FALLING), 0, event_of(21, DGX_TCL_GPIO_EDGE_ANY), 0));
    CHECK(step(&tcl, 1) == -1 && said("any 0\nfell 0\n"));
    drive(21, 1);
    CHECK(posts(&tcl, 1, event_of(21, DGX_TCL_GPIO_EDGE_ANY), 1));
    CHECK(step(&tcl, 2) == -1 && said("any 1\n"));
    done(&tcl);
    /* the end of the interpreter leaves the interrupt as it is, for the next one that adds the set to turn off */
    CHECK(armed(21, GPIO_INTR_ANYEDGE));
}

/* gpio mode turns the interrupt of the pin off, as gpio_config() does: the set turns it on again */
static void test_mode_keeps_interrupt(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "proc pressed {level} {puts pressed}\ngpio mode 0 pullup\ngpio on 0 falling pressed\ngpio mode 0 pullup\n"));
    CHECK(step(&tcl, 0) == -1 && armed(0, GPIO_INTR_NEGEDGE));
    drive(0, 0);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0) && step(&tcl, 1) == -1 && said("pressed\n"));
    done(&tcl);
}

/* ---- What the program gives, and what it may do ------------------------- */

/* no service of GPIO interrupts: gpio wait and gpio on are errors, and the pin is left as it was */
static void test_no_service(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    service = false;
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "gpio mode 0 pullup\ncatch {gpio wait 0 falling} m\nputs $m\ncatch {gpio on 0 any {puts}} m\nputs $m\nputs [gpio get 0]\n"));
    CHECK(step(&tcl, 0) == -1 && said("pin 0 has no interrupt: the program has not called gpio_install_isr_service()\n"
                                      "pin 0 has no interrupt: the program has not called gpio_install_isr_service()\n1\n"));
    CHECK(quiet(0));
    /* the service installed later: the commands work */
    service = true;
    CHECK(run(&tcl, "puts \"got [gpio wait 0 falling]\"\n") && step(&tcl, 1) == -1 && armed(0, GPIO_INTR_NEGEDGE));
    drive(0, 0);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0) && step(&tcl, 2) == -1 && said("got 0\n") && quiet(0));
    done(&tcl);
}

/* an interpreter with no queue of events: its scripts would wait for ever, so gpio wait and gpio on are errors */
static void test_no_queue(void)
{
    dgx_tcl_t              tcl;
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 100, .uptime_us = uptime, .output = put_out, .error = put_error};
    pins_reset();
    out[0] = error[0] = 0;
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK && dgx_tcl_gpio_init(&tcl) == DGX_TCL_OK);
    CHECK(run(&tcl, "gpio mode 0 pullup\ncatch {gpio wait 0 falling} m\nputs $m\ncatch {gpio on 0 any {puts}} m\nputs $m\nputs [gpio get 0]\n"));
    CHECK(step(&tcl, 0) == -1 && said("pin 0 has no interrupt: the configuration of the interpreter has no queue of events\n"
                                      "pin 0 has no interrupt: the configuration of the interpreter has no queue of events\n1\n"));
    CHECK(quiet(0));
    done(&tcl);
}

/* a script that ends while it waits, by the end of the interpreter: its wait is taken away, the interrupt off */
static void test_cancel(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "gpio mode 0 pullup\ngpio wait 0 falling\nputs never\n"));
    CHECK(step(&tcl, 0) == -1 && armed(0, GPIO_INTR_NEGEDGE));
    done(&tcl);
    CHECK(quiet(0) && said(""));
}

/* a second interpreter that adds the set takes the pins: the interrupts of the first are off, and its waits errors */
static void test_two_interpreters(void)
{
    dgx_tcl_t one, two;
    pins_reset();
    CHECK(setup(&one));
    CHECK(run(&one, "proc h {level} {puts h}\ngpio mode 0 pullup\ngpio on 0 falling h\ngpio on 4 rising h\n"));
    CHECK(step(&one, 0) == -1 && armed(0, GPIO_INTR_NEGEDGE) && armed(4, GPIO_INTR_POSEDGE));
    CHECK(setup(&two));
    CHECK(quiet(0) && quiet(4));
    CHECK(run(&one, "catch {gpio wait 0 falling} m\nputs $m\nputs [gpio get 0]\n") && step(&one, 1) == -1 &&
          said("the pins serve another interpreter\n1\n") && quiet(0));
    CHECK(run(&two, "puts \"two [gpio wait 0 falling]\"\n") && step(&two, 1) == -1 && armed(0, GPIO_INTR_NEGEDGE));
    drive(0, 0);
    /* the event numbers of the second are its own: the set took the first ones again */
    CHECK(posts(&two, 1, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0) && step(&two, 2) == -1 && said("two 0\n"));
    dgx_tcl_deinit(&one);
    done(&two);
}

/* the set added twice to one interpreter: the second is refused, and the pins stay as they were */
static void test_twice(void)
{
    dgx_tcl_t tcl;
    pins_reset();
    CHECK(setup(&tcl));
    CHECK(run(&tcl, "proc h {level} {puts h}\ngpio mode 0 pullup\ngpio on 0 falling h\n") && step(&tcl, 0) == -1 && armed(0, GPIO_INTR_NEGEDGE));
    CHECK(dgx_tcl_gpio_init(&tcl) == DGX_TCL_ERROR && strstr(error, "there is already the command \"gpio"));
    CHECK(armed(0, GPIO_INTR_NEGEDGE));
    drive(0, 0);
    CHECK(posts(&tcl, 1, event_of(0, DGX_TCL_GPIO_EDGE_FALLING), 0) && step(&tcl, 1) == -1 && said("h\n"));
    done(&tcl);
}

/* ---- The script of examples/tcl_hello ---------------------------------- */

/* the events posted are passed on, and the time moves on to ms, a millisecond a step */
static void until(dgx_tcl_t *tcl, uint32_t ms)
{
    while (now_ms < ms) {
        for (int i = 0; i < nposted; i++)
            dgx_tcl_post(tcl, posted[i].event, posted[i].value);
        nposted = 0;
        step(tcl, now_ms + 1);
    }
}

/*
 * hello.tcl with the memory and the stack its program gives it: the LED
 * blinks red, a press of the button that bounces is one press, the next
 * color blinks twice as fast, the time the button was held, the report
 * at 10 s.
 */
static void test_hello(void)
{
    static char            text[8192];
    FILE                  *f      = fopen("../../examples/tcl_hello/main/hello.tcl", "rb");
    size_t                 n      = f ? fread(text, 1, sizeof text - 1, f) : 0;
    dgx_tcl_memory_t       little = DGX_TCL_MEMORY_HEAP(16 * 1024);
    const dgx_tcl_config_t config = {
        .memory = &little, .queue = &queue, .stack_cells = 128, .uptime_us = uptime, .output = put_out, .error = put_error};
    dgx_tcl_t tcl;
    if (f) fclose(f);
    text[n] = 0;
    CHECK(n > 0);
    pins_reset();
    out[0] = error[0] = 0;
    now_ms = nposted = 0;
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK && dgx_tcl_gpio_init(&tcl) == DGX_TCL_OK && run(&tcl, text));
    CHECK(step(&tcl, 0) == 125 && said("hello from Tcl: the LED blinks red, and BOOT takes the next color\n"));
    CHECK(pin[4].mode == GPIO_MODE_INPUT_OUTPUT && pin[16].mode == GPIO_MODE_INPUT_OUTPUT && pin[17].mode == GPIO_MODE_INPUT_OUTPUT);
    CHECK(pin[4].out && pin[16].out && pin[17].out && pin[0].pullup && armed(0, GPIO_INTR_NEGEDGE));
    /* red: on for half a second, off for half a second */
    until(&tcl, 499);
    CHECK(pin[4].out);
    until(&tcl, 500);
    CHECK(!pin[4].out);
    until(&tcl, 1000);
    CHECK(pin[4].out && said(""));
    /* a press whose contacts bounce, held for 200 ms, and let go with a bounce too */
    drive(0, 0);
    until(&tcl, 1002);
    drive(0, 1);
    until(&tcl, 1004);
    drive(0, 0);
    until(&tcl, 1030);
    CHECK(said("press 1: green, 2 blinks a second\n") && armed(0, GPIO_INTR_ANYEDGE));
    until(&tcl, 1200);
    drive(0, 1);
    until(&tcl, 1202);
    drive(0, 0);
    until(&tcl, 1203);
    drive(0, 1);
    until(&tcl, 1300);
    CHECK(said("held for 180 ms\n") && armed(0, GPIO_INTR_NEGEDGE));
    /* green: on from the next even tick, 1250 ms, for a quarter of a second, then off for a quarter */
    CHECK(!pin[16].out && pin[4].out && pin[17].out);
    until(&tcl, 1499);
    CHECK(!pin[16].out);
    until(&tcl, 1500);
    CHECK(pin[16].out);
    until(&tcl, 1749);
    CHECK(pin[16].out);
    until(&tcl, 1750);
    CHECK(!pin[16].out);
    until(&tcl, 10000);
    CHECK(said("up 10 s: green, blinks 19, presses 1\n") && !error[0]);
    CHECK(little.peak > 0 && little.peak < little.limit);
    dgx_tcl_deinit(&tcl);
    free_modules();
    CHECK(little.used == 0);
}

int main(void)
{
    read_cmds();
    test_levels();
    test_bad_pins();
    test_wait();
    test_wait_timeout();
    test_wait_any();
    test_wait_two();
    test_on();
    test_on_any();
    test_mode_keeps_interrupt();
    test_no_service();
    test_no_queue();
    test_cancel();
    test_two_interpreters();
    test_twice();
    test_hello();
    dgxt_tcmd_free(&cmds);
    CHECK_DONE();
}

#pragma once
/*
 * dgx_tcl_gpio.h: the commands gpio of the Tcl interpreter, for the pins of the chip. Built only with ESP-IDF.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *     gpio mode pin mode                  input, output, pullup (an input pulled up) or opendrain
 *     gpio set pin level                  sets an output
 *     gpio get pin                        0 or 1; an output reads back its own level
 *     gpio wait pin edge ?-timeout ms?    pauses the script until the edge, rising, falling or any: gives the level,
 *                                         or the empty string when the time runs out
 *     gpio on pin edge command            runs the command at each edge no script waits for, the level its last word
 *
 * In a build that compiles scripts, dgx_tcl_need() of ESP-IDF, the set is added by dgx_tcl_init() when the scripts
 * call one of its commands, and the program needs nothing more for gpio mode, set and get. gpio wait and gpio on need
 * the service of GPIO interrupts, which the program installs, as it is its choice for the whole chip:
 *
 *     gpio_install_isr_service(0);
 *
 * The interrupt of a pin posts the event of its edge with dgx_tcl_post_from_isr() to the queue of the configuration,
 * without which gpio wait and gpio on are errors, and the loop of the program passes it on with the events of every
 * other set (dgx_tcl_freertos.h). The interrupt lies in IRAM, so the service may be
 * installed with ESP_INTR_FLAG_IRAM; the dgx_tcl_t and its queue must lie in internal RAM in any case.
 */
#include "dgx_tcl.h"

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/**
 * @brief Add the commands gpio to an interpreter, with an event for each edge of each pin.
 *
 * dgx_tcl_init() calls it in a build that compiles scripts which call a command gpio: the program then does not, as
 * the set would be added twice and refused. A program whose build compiles no scripts calls it itself.
 *
 * The pins of the chip serve one interpreter, the last that added the set: the interrupts the set turned on for another
 * are turned off, and gpio wait and gpio on of the other are errors from then on. dgx_tcl_deinit() leaves the
 * interrupts of the handlers on until the set is added again, and they go on reading the dgx_tcl_t and putting events in
 * its queue: both stay where they are, as static ones do.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR when the set is not added: a command gpio is there already, of this set or of
 *         another, or there is no memory. The error function of the configuration is told why.
 */
dgx_tcl_status_t dgx_tcl_gpio_init(dgx_tcl_t *tcl);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

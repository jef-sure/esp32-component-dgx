#pragma once
/*
 * dgx_tcl_freertos.h: the ready-made configuration of the Tcl interpreter, the queue of its events and the loop of its
 * task, on a chip.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * dgx_tcl_config_default() fills a configuration with what most firmware gives: the memory, the clock of esp_timer,
 * the text of puts on the standard output and the errors no script caught in the log. A program changes in it what it
 * needs otherwise before dgx_tcl_init().
 *
 * Events come from interrupts and from other tasks; the interpreter runs in one task and takes them from a queue.
 * The ready-made queue is a FreeRTOS queue of pairs of an event and its value, which dgx_tcl_post_from_isr() fills
 * from an interrupt or a task alike, and dgx_tcl_step_wait() is the whole body of the loop of the task: it runs the
 * scripts, waits for an event or for the time of the nearest paused script, and hands the events to the scripts. The
 * messages of dgx_tcl_method_post() from other tasks wait in the ready-made ring of dgx_tcl_ring_init(), which
 * dgx_tcl_step() takes them from.
 *
 *     static dgx_tcl_queue_t events;
 *
 *     dgx_tcl_queue_init(&events, 32);
 *     const dgx_tcl_config_t config = {.memory = &memory, .queue = &events, .uptime_us = esp_timer_get_time, ...};
 *     dgx_tcl_init(&tcl, &config);
 *     ...
 *     for (;;) dgx_tcl_step_wait(&tcl, 1000, -1);
 *
 * The task sleeps while every script waits. A script that never pauses keeps the task busy, as a loop in C would,
 * though the steps it runs at each call are limited.
 *
 * A task that also draws gives the time of its frame:
 *
 *     for (;;) {
 *         dgx_tcl_step_wait(&tcl, 1000, 20);
 *         draw_frame();
 *     }
 *
 * The core of the interpreter knows nothing of FreeRTOS: these calls are built only with ESP-IDF.
 */
#include "dgx_tcl.h"

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/**
 * @brief The ready-made configuration of a chip.
 *
 * - The memory is @p memory, which the configuration points to: it must live as long as the interpreter, so it is
 *   static, or of a task that outlives the interpreter.
 * - uptime_us is esp_timer_get_time().
 * - The text of puts goes to the standard output, the serial port that idf.py monitor opens.
 * - An error no script caught goes to the log with ESP_LOGE() and the tag "tcl", as file:line: and the message with
 *   the chain of calls that led to it (dgx_tcl_error_func_t); a call of the program the interpreter refused, by its
 *   reason alone.
 * - The rest is zero: the stack of a script is 256 cells, there is no queue of events and no ring of messages.
 *
 * The queue, the ring and the service of GPIO interrupts are left to the program: how many events may wait, how much
 * room the messages get, and the flags of gpio_install_isr_service(), which serves the whole chip, are its decisions.
 * The configuration is returned by value, and the program sets in it the queue, the ring and any other member it needs
 * otherwise before dgx_tcl_init():
 *
 *     static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024); // at most 16 KB of the common heap
 *     static dgx_tcl_queue_t  events;
 *     static dgx_tcl_t        tcl;
 *
 *     ESP_ERROR_CHECK(gpio_install_isr_service(0)); // for gpio wait and gpio on
 *     dgx_tcl_queue_init(&events, 16);
 *     dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
 *     config.queue            = &events;
 *     dgx_tcl_init(&tcl, &config);
 *
 * The memory is given and not made here, as a function that took only a limit would have to keep the record itself,
 * one for every interpreter of the firmware; a macro with a record written in place, &(dgx_tcl_memory_t){...}, would
 * give one that ends with the block it is written in, while the interpreter goes on using it.
 */
dgx_tcl_config_t dgx_tcl_config_default(dgx_tcl_memory_t *memory);

/**
 * @brief Make the ready-made queue: a FreeRTOS queue of @p length events.
 *
 * Its function puts an event from an interrupt or from a task, telling them apart itself.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR when there is no memory for it.
 */
dgx_tcl_status_t dgx_tcl_queue_init(dgx_tcl_queue_t *queue, uint32_t length);

/** @brief Delete a queue dgx_tcl_queue_init() made, once no interrupt and no task puts events in it. */
void dgx_tcl_queue_deinit(dgx_tcl_queue_t *queue);

/**
 * @brief Make the ready-made ring of the messages of dgx_tcl_method_post(): a ring buffer of ESP-IDF of @p bytes, whose
 * items are not split, for dgx_tcl_config_t::ring.
 *
 * Each message takes its own length in it, the texts of its words and 16 bytes and 4 for each word, rounded up to 4,
 * and the 8 bytes of a header of an item of the ring buffer: a message of two texts of 20 bytes takes 72. A ring of
 * 2048 bytes holds some thirty such messages waiting for the task of the interpreter. Tasks post to it, not
 * interrupts. A message wakes the task through the queue of events of the configuration, as an event does, when that
 * is the ready-made one too: give both to a task that waits in dgx_tcl_step_wait().
 *
 *     static dgx_tcl_queue_t events;
 *     static dgx_tcl_ring_t  messages;
 *
 *     dgx_tcl_queue_init(&events, 32);
 *     dgx_tcl_ring_init(&messages, 2048);
 *     const dgx_tcl_config_t config = {.memory = &memory, .queue = &events, .ring = &messages, ...};
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR when there is no memory for it.
 */
dgx_tcl_status_t dgx_tcl_ring_init(dgx_tcl_ring_t *ring, size_t bytes);

/** @brief Delete a ring dgx_tcl_ring_init() made, once the interpreter is ended and no task posts to it. */
void dgx_tcl_ring_deinit(dgx_tcl_ring_t *ring);

/**
 * @brief Run the scripts, then wait for an event, but not past the time of the nearest paused script.
 *
 * Calls dgx_tcl_step() with the time of esp_timer, then waits on the ready-made queue of the configuration until
 * an event comes or the nearest paused script is due, but no longer than @p max_ms, and hands the events that came
 * to dgx_tcl_post(). The wait counts from the end of the step when the configuration has uptime_us, so a script
 * wakes on time however long the step ran (dgx_tcl_step()). A timer of esp_timer, which the interpreter makes at its
 * first wait and dgx_tcl_deinit() deletes, wakes the task when a script is due, whatever the tick of FreeRTOS is; a wait
 * that @p max_ms ends takes whole ticks, and so does every wait on the linux target. A script still ready is not waited
 * for. With no ready-made queue it only waits for the time, and for a tick when nothing limits the wait, so that the
 * loop of the program can post its events.
 *
 * @param steps  The most steps dgx_tcl_step() runs.
 * @param max_ms The longest wait, 0 for none; a negative one sets no limit.
 * @return What dgx_tcl_step() returned.
 */
int32_t dgx_tcl_step_wait(dgx_tcl_t *tcl, uint32_t steps, int32_t max_ms);

/**
 * @brief The loop of a task that runs the scripts and a console on the standard input, the serial port that idf.py
 * monitor opens: with the compiler on the chip, DGX_TCL_COMPILER.
 *
 * Reads what has come without waiting for it, echoes it, and gives each line to dgx_tcl_console_line(): Backspace
 * rubs out a character, a tab is a space, and Ctrl-C drops the command that runs, or the lines typed of one. Text typed
 * while a command runs is kept, up to DGX_TCL_CONSOLE_AHEAD bytes, and taken when it ends; what comes past that is
 * lost, which the console says then. A line longer than DGX_TCL_CONSOLE_LINE - 1 bytes is refused, and the command it
 * is a line of. Then dgx_tcl_step_wait() runs the scripts and waits, at most 20 ms, so that what is typed is read;
 * when the command has ended, its result is printed, or its error told, and the prompt, % or > for the next line of a
 * command, comes again. The prompt and the echo go to stdout, the result to the output function of the configuration.
 *
 * The standard input is set to read without waiting by fcntl(); where that fails, select() with no wait asks first
 * whether a byte has come, and where that fails too, the console says once that it cannot read, and the scripts go on.
 * The driver of the port keeps in its buffer what comes while the scripts run, a pasted script too, where the port
 * alone keeps 128 bytes: uart_driver_install() and uart_vfs_dev_use_driver() for a UART,
 * usb_serial_jtag_driver_install() and usb_serial_jtag_vfs_use_driver() for USB Serial/JTAG, as examples/tcl_console
 * does.
 *
 *     dgx_tcl_console_init(&console, &tcl, 0);
 *     for (;;) dgx_tcl_console_step(&console, 1000, -1);
 *
 * @param steps  The most steps dgx_tcl_step() runs.
 * @param max_ms The longest wait, at most 20 ms; a negative one is 20 ms.
 * @return What dgx_tcl_step() returned.
 */
int32_t dgx_tcl_console_step(dgx_tcl_console_t *console, uint32_t steps, int32_t max_ms);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

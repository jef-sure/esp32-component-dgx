#pragma once
/*
 * dgx_qspi_queue_priv.h
 *
 *  Windows with their pixels, one behind another on a QSPI bus, each with a
 *  time it is not to start before. The program goes on meanwhile: the driver
 *  of the host takes the next transfer in its interrupt, and a piece whose
 *  time has not come is given to it by a timer. No task and nothing else of
 *  the bus is used while pieces are on their way: whoever sends commands to
 *  the display waits for all of them first.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>

#include "bus/dgx_bus_protocols.h"

typedef struct dgx_qspi_queue_t dgx_qspi_queue_t;

/* the most pieces a queue holds */
#define DGX_QSPI_QUEUE_PIECES 3

/*
 * On a bus of dgx_qspi_init() and its like, for pieces of `most` bytes at
 * most. NULL for another bus, for a host that takes no transfer so long, for
 * a bus whose commands go at a clock of their own, and without memory.
 */
dgx_qspi_queue_t *dgx_qspi_queue_new(dgx_bus_protocols_t *bus, uint32_t most);
/* waits for the pieces on their way first */
void dgx_qspi_queue_free(dgx_qspi_queue_t *queue);

/* the columns and the rows of the window as the panel takes them, and its pixels, which stay as they are until they are out */
void dgx_qspi_queue_send(dgx_qspi_queue_t *queue, const uint8_t columns[4], const uint8_t rows[4], const uint8_t *pixels, uint32_t bytes,
                         int64_t at_us);
/* returns when no more than `left` pieces are still to go out */
void dgx_qspi_queue_wait(dgx_qspi_queue_t *queue, int left);
/* what a piece takes on the wire, its window and the turns of the driver with it */
uint32_t dgx_qspi_queue_us(const dgx_qspi_queue_t *queue, uint32_t bytes);

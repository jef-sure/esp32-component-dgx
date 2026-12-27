#pragma once
/*
 * dgx_qspi_priv.h
 *
 *  How a QSPI panel is spoken to, for the bus and for its queue of pieces.
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_qspi_queue_priv.h"

/*
 * A transfer of a QSPI panel is an opcode of 8 bits and an address of 24 on
 * one line, then its data. The command of the panel is the middle byte of the
 * address. With opcode 0x02 the data are the parameters of the command, on one
 * line; with 0x32 they are pixels, on four.
 *
 * Every transfer is a selection of the chip of its own, made by the SPI
 * hardware, so a transfer of another device on the host can come between two
 * pieces of a window and never reaches the panel. The first piece of a window
 * carries the command that writes memory, 0x2C; a piece that goes on where
 * the one before ended carries 0x3C, the memory write continue of the MIPI
 * DCS. Pixels with no command held before them are always such a piece.
 */
#define DGX_QSPI_OP_COMMAND 0x02u
#define DGX_QSPI_OP_PIXELS  0x32u
#define DGX_QSPI_RAMWR      0x2Cu
#define DGX_QSPI_RAMWRC     0x3Cu

/* the transfers of a queued piece: the columns and the rows of its window, its pixels */
#define DGX_QSPI_QUEUE_TRANSFERS 3
/* transfers the device may hold at once: the pieces queued, or two of pixels at most, as on the SPI bus */
#define DGX_QSPI_QUEUE_SIZE (DGX_QSPI_QUEUE_PIECES * DGX_QSPI_QUEUE_TRANSFERS)

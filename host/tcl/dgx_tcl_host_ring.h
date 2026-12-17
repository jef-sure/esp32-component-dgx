#pragma once
/*
 * dgx_tcl_host_ring.h: the ring of the messages of dgx_tcl_method_post() on a computer, with a lock of pthreads.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * The same calls as those of dgx_tcl_freertos.h on a chip, for a program built on the computer as host/dgx_host.mk
 * builds one, whose threads post messages to the scripts:
 *
 *     static dgx_tcl_ring_t ring;
 *
 *     dgx_tcl_ring_init(&ring, 4096);
 *     const dgx_tcl_config_t config = {.memory = &memory, .ring = &ring, ...};
 *     dgx_tcl_init(&tcl, &config);
 *     ...
 *     dgx_tcl_deinit(&tcl);
 *     dgx_tcl_ring_deinit(&ring);
 *
 * The messages wait in the memory of the heap, each taken when it is posted, at most @p bytes of them at once, as many
 * as fit: on a chip they lie in a ring of that many bytes. A message that does not fit is refused, and the call that
 * posts it returns false. The ring wakes no thread: the loop of the program calls dgx_tcl_step(), which takes the
 * messages.
 */
#include "dgx_tcl.h"

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/**
 * @brief Make a ring of messages that holds at most @p bytes of them at once.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR when there is no memory for it.
 */
dgx_tcl_status_t dgx_tcl_ring_init(dgx_tcl_ring_t *ring, size_t bytes);

/** @brief Let go of a ring dgx_tcl_ring_init() made, and of the messages left in it, once no thread posts to it. */
void dgx_tcl_ring_deinit(dgx_tcl_ring_t *ring);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

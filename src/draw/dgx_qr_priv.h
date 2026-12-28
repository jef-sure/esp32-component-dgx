/*
 * dgx_qr_priv.h
 *
 *  What the commands dgx qr of the Tcl interpreter need of qr.c besides
 *  dgx_qr.h: the reason why a code was not made, and its size, so that they
 *  keep it in a memory of their own.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#pragma once

#include <stddef.h>

#include "dgx_qr.h"

/**
 * dgx_qr_create() that tells why it made no code: ESP_ERR_INVALID_ARG for no text, no such level or a text too long,
 * ESP_ERR_NO_MEM. *made is NULL then.
 */
esp_err_t dgx_qr_make(const char *text, dgx_qr_ecc_t ecc, dgx_qr_t **made);

/** The bytes a code takes: a copy of them is the same code. */
size_t dgx_qr_bytes(const dgx_qr_t *qr);

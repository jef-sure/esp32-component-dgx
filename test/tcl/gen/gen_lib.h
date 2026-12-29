#pragma once
/*
 * gen_lib.h
 *
 *  The functions of a library that gen/binds.tcmd binds commands to,
 *  declared only: the C file made of it is compiled, not linked.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct gen_dev *gen_dev_t;
typedef struct gen_font gen_font_t;
typedef int             gen_err_t;
#define GEN_OK 0

const char *gen_err_text(gen_err_t code);
void        gen_dev_free(gen_dev_t d);
void        gen_font_free(gen_font_t *f);
esp_err_t   gen_dev_open(int bus, gen_dev_t *d);
int64_t     gen_dev_clock(void);
esp_err_t   gen_dev_read(gen_dev_t d, int *a, int8_t *b, int16_t *c, int32_t *e, uint8_t *f, uint16_t *g, uint32_t *h, float *i, bool *j, int64_t *k);
esp_err_t   gen_dev_write(gen_dev_t d, int n, float x, bool on, uint32_t m, int mode, const char *text, const gen_font_t *f, int64_t w, int opt, bool flag);
gen_dev_t   gen_dev_make(int bus);
float       gen_dev_level(gen_dev_t d);
void        gen_dev_nothing(void);
gen_err_t   gen_dev_check(gen_dev_t d, int *n);

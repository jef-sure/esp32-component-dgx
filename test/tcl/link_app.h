#pragma once
/*
 * link_app.h
 *
 *  The structure of a program that link.tcmd describes, its members in an
 *  order of their own, as the description need not follow it.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    char     name[16];
    int32_t  total;
    float    gain;
    uint32_t count;
    int16_t  level;
    uint16_t span;
    int8_t   volume;
    uint8_t  brightness;
    bool     on;
} settings_t;

typedef struct
{
    int32_t n;
    int64_t last;
    int64_t at;
} stamps_t;

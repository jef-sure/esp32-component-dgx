#pragma once
/*
 * gen_types.h
 *
 *  The types of C that gen/structs.tcmd and gen/mistyped.tcmd describe.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

struct gen_rec
{
    uint32_t f;
    int8_t   a;
    char     i[3];
    float    g;
    int16_t  b;
    uint16_t e;
    int32_t  c;
    bool     h;
    uint8_t  d;
    int64_t  j;
};

typedef struct
{
    char only[1];
} gen_one_t;

/* a member of another type than its description says */
typedef struct
{
    int32_t n;
    char    s[4];
    int16_t w;
} gen_bad_t;

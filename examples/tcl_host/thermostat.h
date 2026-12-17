#pragma once
/*
 * thermostat.h
 *
 *  What thermostat.c shares with the files dgx_tclc -H makes of
 *  thermostat.tcmd: the settings and the room.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

/* the settings, which the scripts read and write as the variable settings */
typedef struct
{
    char   name[16]; /* the name of the room */
    int8_t target;   /* the temperature to keep, in degrees */
} settings_t;

/* a room with a heater, which the scripts reach as &room */
typedef struct
{
    int32_t millidegrees; /* the temperature, in thousandths of a degree */
    bool    heating;
} room_t;

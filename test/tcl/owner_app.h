#pragma once
/*
 * owner_app.h
 *
 *  The actor of a made-up game that owner.tcmd describes as the owner of
 *  the light contexts and the calls from C, the object of the class whose
 *  methods run for it: the variables of its class in an array of its own,
 *  and the fields its scripts read.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>

#include "dgx_tcl.h"

typedef struct
{
    DGX_TCL_LIGHT_OF(8) steps;
    int32_t image;
    int32_t params[4];
    float   x;
    int32_t vy, now;
    int32_t told; /* the writes of parameters the game was told of */
} actor_t;

/* the state of the game the scripts see as the variable world */
typedef struct
{
    int32_t score;
    float   speed;
    char    name[8];
} world_t;

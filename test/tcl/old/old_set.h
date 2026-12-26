#pragma once
/*
 * old_set.h
 *
 *  The types of old.tcmd, the commands of test_tcl_old.c.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

typedef struct old_thing
{
    int   color;
    float size;
} old_thing_t;

typedef struct old_owner
{
    int unused;
} old_owner_t;

void old_thing_free(old_thing_t *t);

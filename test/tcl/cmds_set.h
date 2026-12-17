#pragma once
/*
 * cmds_set.h
 *
 *  The set of commands in C of the tests, cmds.tcmd: what a test program
 *  gives it and gets back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl.h"

#define CMDS_PINS 32

/* the structure of the program the scripts see as dev, a field of each kind */
typedef struct
{
    int8_t   i8;
    int16_t  i16;
    int32_t  i32;
    uint8_t  u8;
    uint16_t u16;
    uint32_t u32;
    float    f;
    bool     b;
    char     s[8];
} cmds_dev_t;

/* an object the scripts hold by reference: a thing, made and let go, and a gadget of the state, never let go */
typedef struct
{
    int32_t n;
} cmds_thing_t;

typedef struct
{
    int32_t n;
} cmds_gadget_t;

/* lets a thing go, counting it */
void cmds_thing_free(cmds_thing_t *t);

/* the things made and let go since cmds_add(), and the numbers of those let go, a digit each, in order */
extern int  cmds_things_made, cmds_things_freed;
extern char cmds_things_order[16];

/* the state of the set in one interpreter, its ctx */
typedef struct
{
    uint8_t         level[CMDS_PINS];
    uint8_t         mode[CMDS_PINS];
    uint32_t        events; /* the first of three for each pin: rising, falling, any */
    dgx_tcl_value_t stash;
    bool            stashed;
    dgx_tcl_var_t   watched;
    bool            watching;
    uint32_t        cancelled; /* the entries told that their script ended */
    dgx_tcl_var_t   saved;     /* a variable given to savevar, not kept */
    bool            have_saved;
    cmds_dev_t      dev; /* linked as dev; then knob, gain, led and title, variables of one value */
    int32_t         knob;
    float           gain;
    bool            led;
    char            title[6];
    char            changes[64]; /* the numbers of the fields of dev that changed, as letters from a */
    dgx_tcl_var_t   observed;
    bool            observing;
    char            seen[256]; /* what the watch of observe saw */
    cmds_thing_t    main;      /* lent to the scripts as &main */
    cmds_gadget_t   gadgets[4];
} cmds_state_t;

/* adds the set to an interpreter with a state made new */
dgx_tcl_status_t cmds_add(dgx_tcl_t *tcl, cmds_state_t *s);

/* lets go of what the state holds, before the interpreter ends */
void cmds_release(dgx_tcl_t *tcl, cmds_state_t *s);

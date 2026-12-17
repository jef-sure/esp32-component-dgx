#pragma once
/*
 * inst_set.h
 *
 *  The set of instances of the tests, inst.tcmd: nodes of a made-up tree,
 *  what a test program gives the set and gets back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl.h"

struct inst_state;

/* a node: its path, its class, its text, how it lies, and the script of a button, kept */
typedef struct inst_node
{
    struct inst_node  *next;
    struct inst_state *state;
    struct dgx_tcl_t  *tcl;
    char               path[32];
    char               cls[8];
    char               text[32];
    int                align, pad, gap;
    bool               wide;
    bool               has_command;
    dgx_tcl_script_t   command;
} inst_node_t;

/* lets a node go, counting it */
void inst_node_free(inst_node_t *n);

/* the state of the set in one interpreter, its ctx: the nodes alive, and the counts */
#define INST_DEPTH 32

typedef struct inst_state
{
    inst_node_t *nodes;
    inst_node_t *boxes[INST_DEPTH]; /* the boxes whose bodies run, the innermost last; NULL for one destroyed meanwhile */
    int          open;
    int          made, freed;
    uint32_t     given; /* the last word given a function got */
    uint32_t     event; /* that of notify */
} inst_state_t;

/* adds the set to an interpreter with a state made new */
dgx_tcl_status_t inst_add(dgx_tcl_t *tcl, inst_state_t *s);

/* lets go of the nodes without paths, which the set owns, after the interpreter ends */
void inst_release(inst_state_t *s);

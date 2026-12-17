#pragma once
/*
 * obj_set.h
 *
 *  The set of objects of the tests, obj.tcmd: meters, what a test program
 *  gives the set and gets back.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl.h"

struct obj_state;

/* a meter: its unit, its scale and what it has counted */
typedef struct
{
    struct obj_state *state;
    char              unit[16];
    int32_t           scale, sum;
} obj_meter_t;

/* lets a meter go, counting it */
void obj_meter_free(obj_meter_t *m);

/* a link to a made-up broker: its host and port, and what it has published, topic=text; after each */
typedef struct
{
    struct obj_state *state;
    char              host[32];
    int32_t           port;
    char              sent[256];
} obj_link_t;

/* lets a link go, counting it */
void obj_link_free(obj_link_t *l);

/* lets a probe go */
void obj_probe_free(int32_t *p);

/*
 * the state of the set in one interpreter, its ctx: the counts of the meters and the links made and let go; with
 * reuse, the memory of the last link let go is kept, spare, and given to the next link made, at the same address;
 * with poke, the function that lets a link go calls dgx_tcl_method_start() of on_state on that object, its status
 * in poked, and dgx_tcl_method_post() of it, whether the message is in the ring in posted
 */
typedef struct obj_state
{
    dgx_tcl_t       *tcl;
    int              made, freed;
    int              links_made, links_freed;
    bool             reuse;
    obj_link_t      *spare;
    void            *poke;
    dgx_tcl_status_t poked;
    bool             posted;
} obj_state_t;

/* adds the set to an interpreter with a state made new */
dgx_tcl_status_t obj_add(dgx_tcl_t *tcl, obj_state_t *s);

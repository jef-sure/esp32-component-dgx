/*
 * The functions of the commands lamp: a lamp kept in memory, and bulbs at
 * paths, for a firmware that shows what a script takes into it.
 * dgx_tcl_init() calls lamp_tcl_init(), which adds the commands with the
 * lamp as their ctx.
 */
#include "lamp_tcl.h"
#include "shade_tcl.h"
#include <stdlib.h>
#include <string.h>

typedef struct
{
    bool    on;
    int32_t count;
    float   level;
    char    name[16];
} lamp_t;

dgx_tcl_status_t lamp_set(dgx_tcl_call_t *call, bool on)
{
    lamp_t *lamp = call->ctx;
    lamp->count += on && !lamp->on;
    lamp->on = on;
    return DGX_TCL_OK;
}

dgx_tcl_status_t lamp_get(dgx_tcl_call_t *call)
{
    return dgx_tcl_return_bool(call, ((lamp_t *)call->ctx)->on);
}

dgx_tcl_status_t lamp_count(dgx_tcl_call_t *call)
{
    return dgx_tcl_return_int(call, ((lamp_t *)call->ctx)->count);
}

dgx_tcl_status_t lamp_fade(dgx_tcl_call_t *call, float from, float to, int32_t ms)
{
    lamp_t *lamp = call->ctx;
    if (ms < 0) return dgx_tcl_errorf(call, "a fade of %d ms", (int)ms);
    lamp->level = to;
    return dgx_tcl_return_float(call, (to - from) / (float)(ms ? ms : 1));
}

dgx_tcl_status_t lamp_name(dgx_tcl_call_t *call, dgx_tcl_str_t name)
{
    lamp_t *lamp = call->ctx;
    if (name.len >= sizeof lamp->name) return dgx_tcl_error(call, DGX_TCL_LIT("the name is too long"));
    memcpy(lamp->name, name.text, name.len + 1);
    return DGX_TCL_OK;
}

/* the set shade: a member of the enum mood of the set lamp, its number */
dgx_tcl_status_t shade_set(dgx_tcl_call_t *call, int32_t m)
{
    if (m != LAMP_MOOD_CALM && m != LAMP_MOOD_BRIGHT) return dgx_tcl_errorf(call, "no mood %d", (int)m);
    return DGX_TCL_OK;
}

/* a bulb at a path: its level */
struct lamp_bulb
{
    int32_t level;
};

void lamp_bulb_free(lamp_bulb_t *bulb)
{
    free(bulb);
}

dgx_tcl_status_t lamp_bulb(dgx_tcl_call_t *call, dgx_tcl_str_t path, int32_t level)
{
    lamp_bulb_t *bulb = malloc(sizeof *bulb);
    (void)path;
    if (!bulb) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
    bulb->level = level;
    return dgx_tcl_return_instance(call, bulb);
}

dgx_tcl_status_t lamp_bulb_configure(dgx_tcl_call_t *call, lamp_bulb_t *self, int32_t level, uint32_t given)
{
    (void)call;
    if (given & LAMP_BULB_CONFIGURE_GIVEN_LEVEL) self->level = level;
    return DGX_TCL_OK;
}

dgx_tcl_status_t lamp_bulb_level(dgx_tcl_call_t *call, lamp_bulb_t *self)
{
    return dgx_tcl_return_int(call, self->level);
}

dgx_tcl_status_t lamp_tcl_init(dgx_tcl_t *tcl)
{
    static lamp_t lamp;
    return dgx_tcl_add_commands(tcl, &lamp_commands, &lamp);
}

/*
 * thermostat.c
 *
 *  A program in C that runs a Tcl script, thermostat.tcl, on the computer.
 *  It gives the script commands of its own, its settings as a structure in
 *  C, its room as a reference, the turns of a knob as events, and the time:
 *
 *    thermostat module.dgxt
 *
 *  The time is made up: the program moves its clock on to the moment the
 *  next script is due, or the knob is turned, so the ten seconds of the
 *  script pass at once and the output is the same each time.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>

#include "dgx_tcl.h"
#include "thermostat_tcl.h" /* made by dgx_tclc -H thermostat.tcmd */

static settings_t settings = {.name = "hall", .target = 21};
static room_t     room     = {.millidegrees = 18200};

/* the knob, turned by so many clicks at these moments */
static const struct
{
    uint32_t ms;
    int32_t  clicks;
} turns[] = {
    {2200, 2 },
    {7700, -1}
};

/* the made-up clock, in milliseconds since the start */
static uint32_t now_ms;

/* what the command uptime reads */
static int64_t uptime_us(void)
{
    return (int64_t)now_ms * 1000;
}

/* the time passes in the room: a degree a second up while it heats, down while it does not */
static void room_pass(room_t *r, uint32_t ms)
{
    r->millidegrees += r->heating ? (int32_t)ms : -(int32_t)ms;
}

/* ---- the commands of thermostat.tcmd: the words come checked, the room as its pointer ---- */

dgx_tcl_status_t thermo_temperature(dgx_tcl_call_t *call, room_t *r)
{
    return dgx_tcl_return_float(call, r->millidegrees / 1000.0f);
}

dgx_tcl_status_t thermo_heat(dgx_tcl_call_t *call, room_t *r, bool on)
{
    r->heating = on;
    return DGX_TCL_OK;
}

/* the event of the knob is in ctx, the pointer the set of commands was added with */
dgx_tcl_status_t thermo_on(dgx_tcl_call_t *call, dgx_tcl_callback_t handler)
{
    const uint32_t *knob = call->ctx;
    return dgx_tcl_on_event(call, *knob, handler);
}

/* ---- what the interpreter tells the program ---- */

/* the text of puts */
static void output(void *arg, const char *text, size_t len)
{
    fwrite(text, 1, len, stdout);
}

/* an error no script intercepted: info is the message and the chain of calls that led to it */
static void failed(void *arg, const char *message, const char *file, int line, const char *info)
{
    printf("error in %s, line %d:\n%s\n", file, line, info);
}

/* a script has changed a field of the settings */
static void settings_changed(void *ctx, int field)
{
    if (field == SETTINGS_FIELD_TARGET) printf("       the program: target %d\n", settings.target);
}

/* the whole of a file, in memory that stays in place; NULL when it cannot be read */
static void *read_file(const char *name, size_t *size)
{
    FILE *f = fopen(name, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long  n     = ftell(f);
    void *bytes = n > 0 ? malloc((size_t)n) : NULL;
    rewind(f);
    if (bytes && fread(bytes, 1, (size_t)n, f) != (size_t)n) {
        free(bytes);
        bytes = NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return bytes;
}

int main(int argc, char **argv)
{
    size_t size;
    void  *module = argc > 1 ? read_file(argv[1], &size) : NULL;
    if (!module) {
        fprintf(stderr, "usage: thermostat module.dgxt\n");
        return 1;
    }

    static dgx_tcl_t      tcl;
    static dgx_tcl_unit_t unit;
    dgx_tcl_memory_t      memory = DGX_TCL_MEMORY_HEAP(64 * 1024);
    /* a script gets a stack of 64 cells, 1 KB here and half that on a chip: enough for calls a few deep */
    const dgx_tcl_config_t config = {.memory = &memory, .stack_cells = 64, .uptime_us = uptime_us, .output = output, .error = failed};
    dgx_tcl_init(&tcl, &config);

    /* the commands, the settings and the room come before the script that uses them; what fails tells failed() why */
    uint32_t knob = dgx_tcl_events(&tcl, 1);
    bool     ok   = dgx_tcl_add_commands(&tcl, &thermo_commands, &knob) == DGX_TCL_OK;
    ok            = ok && dgx_tcl_link_struct(&tcl, "settings", &settings, &settings_desc, settings_changed, NULL) == DGX_TCL_OK;
    ok            = ok && dgx_tcl_ref_add(&tcl, "&room", &thermo_room_type, &room) == DGX_TCL_OK;
    ok            = ok && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK;
    ok            = ok && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK;

    /* the loop of the program: run the scripts, then let the time pass to the next thing to do */
    const size_t nturns = sizeof turns / sizeof turns[0];
    size_t       next   = 0;
    while (ok) {
        int32_t wait = dgx_tcl_step(&tcl, now_ms, 1000);
        if (wait == 0) continue; /* a script is still ready: the steps ran out */
        uint32_t until = wait > 0 ? now_ms + (uint32_t)wait : UINT32_MAX;
        if (next < nturns && turns[next].ms < until) until = turns[next].ms;
        if (until == UINT32_MAX) break; /* no script waits for a time, and the knob is not turned again */
        room_pass(&room, until - now_ms);
        now_ms = until;
        if (next < nturns && turns[next].ms == now_ms) dgx_tcl_post(&tcl, knob, turns[next++].clicks);
    }

    printf("the scripts held %zu bytes at most\n", memory.peak);
    dgx_tcl_deinit(&tcl);
    free(module);
    return ok ? 0 : 1;
}

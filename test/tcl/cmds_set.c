/*
 * cmds_set.c
 *
 *  The functions of the commands in C of the tests, cmds.tcmd, written as
 *  a program writes its own: pins kept in memory whose changes are events,
 *  waits, bodies, expressions, values and variables held past a call.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmds_set.h"
#include "cmds_tcl.h"

/* the program is told of a field of dev that changed: its number goes into the list, as a letter */
static void dev_changed(void *ctx, int field)
{
    cmds_state_t *s = ctx;
    size_t        n = strlen(s->changes);
    if (n + 1 < sizeof s->changes) s->changes[n] = (char)('a' + field);
}

dgx_tcl_status_t cmds_add(dgx_tcl_t *tcl, cmds_state_t *s)
{
    memset(s, 0, sizeof *s);
    s->dev  = (cmds_dev_t){.i8 = -1, .u16 = 1000, .f = 0.5f, .b = true, .s = "lamp"};
    s->knob = 5;
    memcpy(s->title, "hi", 3);
    /* three for each pin, then that of button */
    s->events = dgx_tcl_events(tcl, 3 * CMDS_PINS + 1);
    s->main.n = 42;
    for (int i = 0; i < 4; i++)
        s->gadgets[i].n = 100 + i;
    cmds_things_made = cmds_things_freed = 0;
    memset(cmds_things_order, 0, sizeof cmds_things_order);
    if (dgx_tcl_add_commands(tcl, &tcmd_commands, s) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_ref_add(tcl, "&main", &tcmd_thing_type, &s->main) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_link_struct(tcl, "dev", &s->dev, &dev_desc, dev_changed, s) != DGX_TCL_OK || dgx_tcl_link_int(tcl, "knob", &s->knob) != DGX_TCL_OK ||
        dgx_tcl_link_float(tcl, "gain", &s->gain) != DGX_TCL_OK || dgx_tcl_link_bool(tcl, "led", &s->led) != DGX_TCL_OK ||
        dgx_tcl_link_str(tcl, "title", s->title, sizeof s->title) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

void cmds_release(dgx_tcl_t *tcl, cmds_state_t *s)
{
    if (s->stashed) dgx_tcl_value_release(tcl, &s->stash);
    if (s->watching) dgx_tcl_var_release(tcl, &s->watched);
    if (s->observing) dgx_tcl_var_release(tcl, &s->observed);
    s->stashed = s->watching = s->observing = false;
}

/* ---- Pins --------------------------------------------------------------- */

static dgx_tcl_status_t no_pin(dgx_tcl_call_t *call, int32_t pin)
{
    return dgx_tcl_errorf(call, "no such pin %d", (int)pin);
}

dgx_tcl_status_t tcmd_mode(dgx_tcl_call_t *call, int32_t pin, tcmd_mode_t mode)
{
    cmds_state_t *s = call->ctx;
    if (pin < 0 || pin >= CMDS_PINS) return no_pin(call, pin);
    s->mode[pin] = (uint8_t)mode;
    return DGX_TCL_OK;
}

/* a level that changes is two events: its edge, and any */
dgx_tcl_status_t tcmd_set(dgx_tcl_call_t *call, int32_t pin, bool level)
{
    cmds_state_t *s = call->ctx;
    if (pin < 0 || pin >= CMDS_PINS) return no_pin(call, pin);
    if (s->level[pin] == level) return DGX_TCL_OK;
    s->level[pin] = level;
    dgx_tcl_post(call->tcl, s->events + 3u * (uint32_t)pin + (level ? TCMD_EDGE_RISING : TCMD_EDGE_FALLING), level);
    dgx_tcl_post(call->tcl, s->events + 3u * (uint32_t)pin + TCMD_EDGE_ANY, level);
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_get(dgx_tcl_call_t *call, int32_t pin)
{
    cmds_state_t *s = call->ctx;
    if (pin < 0 || pin >= CMDS_PINS) return no_pin(call, pin);
    return dgx_tcl_return_int(call, s->level[pin]);
}

/* the level at the edge, or the empty string when the time runs out */
dgx_tcl_status_t tcmd_wait(dgx_tcl_call_t *call, int32_t pin, tcmd_edge_t edge, int32_t timeout)
{
    cmds_state_t *s = call->ctx;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        s->cancelled++;
        return DGX_TCL_OK;
    }
    if (pin < 0 || pin >= CMDS_PINS) return no_pin(call, pin);
    if (call->entry == 0) return dgx_tcl_wait_event(call, s->events + 3u * (uint32_t)pin + edge, timeout);
    if (call->expired) return DGX_TCL_OK;
    return dgx_tcl_return_int(call, call->value);
}

dgx_tcl_status_t tcmd_on(dgx_tcl_call_t *call, int32_t pin, tcmd_edge_t edge, dgx_tcl_callback_t handler)
{
    cmds_state_t *s = call->ctx;
    if (pin < 0 || pin >= CMDS_PINS) return no_pin(call, pin);
    return dgx_tcl_on_event(call, s->events + 3u * (uint32_t)pin + edge, handler);
}

/* ---- Bodies and expressions --------------------------------------------- */

dgx_tcl_status_t tcmd_repeat(dgx_tcl_call_t *call, int32_t count, dgx_tcl_body_t body)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->entry > 0) {
        /* the body has just run */
        if (call->code == DGX_TCL_BREAK) return DGX_TCL_OK;
        if (call->code != DGX_TCL_OK && call->code != DGX_TCL_CONTINUE) return call->code;
    }
    if (call->state >= (uintptr_t)(count > 0 ? count : 0)) return DGX_TCL_OK;
    call->state++;
    return dgx_tcl_run(call, body);
}

dgx_tcl_status_t tcmd_dbl(dgx_tcl_call_t *call, dgx_tcl_expr_t e)
{
    float f;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->entry == 0) return dgx_tcl_eval(call, e);
    if (call->code != DGX_TCL_OK) return call->code;
    if (dgx_tcl_value_float(call, call->result, &f) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (dgx_tcl_append_value(call, call->result) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_float(call, 2 * f);
}

/* ---- Words of every kind ------------------------------------------------ */

dgx_tcl_status_t tcmd_label(dgx_tcl_call_t *call, dgx_tcl_str_t text, int32_t pad, dgx_tcl_str_t color, bool bold)
{
    if (dgx_tcl_append_str(call, text.text, text.len) != DGX_TCL_OK || dgx_tcl_append_int(call, pad) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, color.text, color.len) != DGX_TCL_OK || dgx_tcl_append_int(call, bold) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    /* the text lies where the value lies, with a NUL after it */
    if (text.text[text.len]) return dgx_tcl_error(call, DGX_TCL_LIT("text without its NUL"));
    return DGX_TCL_OK;
}

/* the commands of three words: what each was called with */
dgx_tcl_status_t tcmd_beep_start(dgx_tcl_call_t *call, int32_t hz, bool soft) { return dgx_tcl_return_int(call, soft ? -hz : hz); }

dgx_tcl_status_t tcmd_beep_stop(dgx_tcl_call_t *call) { return dgx_tcl_return_str(call, "stopped", 7); }

dgx_tcl_status_t tcmd_bell(dgx_tcl_call_t *call, int32_t hz) { return dgx_tcl_return_int(call, hz + 1); }

dgx_tcl_status_t tcmd_rest(dgx_tcl_call_t *call) { return dgx_tcl_return_str(call, "rest", 4); }
dgx_tcl_status_t tcmd_drum_rest(dgx_tcl_call_t *call) { return dgx_tcl_return_str(call, "drum", 4); }

dgx_tcl_status_t tcmd_collect(dgx_tcl_call_t *call, int32_t first, dgx_tcl_list_t args)
{
    if (dgx_tcl_append_int(call, first) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_tcl_status_t st = DGX_TCL_OK;
    for (size_t i = 0, n = dgx_tcl_list_count(args); !st && i < n; i++)
        st = dgx_tcl_append_value(call, dgx_tcl_list_item(args, i));
    return st;
}

dgx_tcl_status_t tcmd_poke(dgx_tcl_call_t *call, dgx_tcl_var_t name, dgx_tcl_value_t value)
{
    if (dgx_tcl_var_set(call->tcl, name, value) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_value(call, value);
}

dgx_tcl_status_t tcmd_peek(dgx_tcl_call_t *call, dgx_tcl_var_t name)
{
    dgx_tcl_value_t v;
    if (dgx_tcl_var_get(call->tcl, name, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_value(call, v);
}

/* the script starts ms later as a script of its own, while the caller waits for that */
dgx_tcl_status_t tcmd_defer(dgx_tcl_call_t *call, int32_t ms, dgx_tcl_script_t script)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->entry == 0) return dgx_tcl_wait_ms(call, ms);
    if (dgx_tcl_script_start(call->tcl, script) != DGX_TCL_OK) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_mask(dgx_tcl_call_t *call, uint32_t bits)
{
    char text[11] = "0x";
    for (int i = 0; i < 8; i++)
        text[2 + i] = "0123456789abcdef"[bits >> (28 - 4 * i) & 15];
    return dgx_tcl_return_str(call, text, 10);
}

dgx_tcl_status_t tcmd_wide(dgx_tcl_call_t *call, int64_t n, int64_t by)
{
    return dgx_tcl_return_int64(call, (int64_t)((uint64_t)n + (uint64_t)by));
}

dgx_tcl_status_t tcmd_widelate(dgx_tcl_call_t *call, int64_t by, int64_t n)
{
    return tcmd_wide(call, n, by);
}

dgx_tcl_status_t tcmd_widesum(dgx_tcl_call_t *call, dgx_tcl_list_t xs, dgx_tcl_value_t d, dgx_tcl_var_t name)
{
    int64_t v[4];
    if (dgx_tcl_list_int64(call, xs, 0, &v[0]) != DGX_TCL_OK || dgx_tcl_dict_int64(call, d, "n", &v[1]) != DGX_TCL_OK ||
        dgx_tcl_var_int64(call->tcl, name, &v[2]) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    v[3] = (int64_t)((uint64_t)v[0] + (uint64_t)v[1] + (uint64_t)v[2]);
    if (dgx_tcl_var_set_int64(call->tcl, name, v[3]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    for (int i = 0; i < 4; i++)
        if (dgx_tcl_append_int64(call, v[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_scale(dgx_tcl_call_t *call, float x, float factor)
{
    return dgx_tcl_return_float(call, x * factor);
}

dgx_tcl_status_t tcmd_stats(dgx_tcl_call_t *call, dgx_tcl_list_t values)
{
    const size_t count = dgx_tcl_list_count(values);
    if (count == 0) return dgx_tcl_error(call, DGX_TCL_LIT("no values"));
    int32_t least = INT32_MAX, most = INT32_MIN;
    float   sum = 0;
    for (size_t i = 0; i < count; i++) {
        int32_t v;
        if (dgx_tcl_list_int(call, values, i, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (v < least) least = v;
        if (v > most) most = v;
        sum += (float)v;
    }
    if (dgx_tcl_append_int(call, least) != DGX_TCL_OK || dgx_tcl_append_int(call, most) != DGX_TCL_OK ||
        dgx_tcl_append_float(call, sum / (float)count) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_dist(dgx_tcl_call_t *call, dgx_tcl_value_t a, dgx_tcl_value_t b)
{
    float ax, ay, bx, by;
    if (dgx_tcl_dict_float(call, a, "x", &ax) != DGX_TCL_OK || dgx_tcl_dict_float(call, a, "y", &ay) != DGX_TCL_OK ||
        dgx_tcl_dict_float(call, b, "x", &bx) != DGX_TCL_OK || dgx_tcl_dict_float(call, b, "y", &by) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    if (!dgx_tcl_dict_exists(call, a, "x") || dgx_tcl_dict_exists(call, a, "z")) return dgx_tcl_error(call, DGX_TCL_LIT("keys wrong"));
    return dgx_tcl_return_float(call, hypotf(bx - ax, by - ay));
}

dgx_tcl_status_t tcmd_pick(dgx_tcl_call_t *call, tcmd_which_t which)
{
    return dgx_tcl_return_int(call, which);
}

dgx_tcl_status_t tcmd_fail(dgx_tcl_call_t *call, int32_t n, dgx_tcl_str_t s)
{
    return dgx_tcl_errorf(call, "%d %u %x [%s] %f %c %%", (int)n, (unsigned)n, (unsigned)n, s.text, 1.5, 0x416);
}

/* ---- Waits -------------------------------------------------------------- */

dgx_tcl_status_t tcmd_snooze(dgx_tcl_call_t *call, int32_t ms)
{
    cmds_state_t *s = call->ctx;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        s->cancelled++;
        return DGX_TCL_OK;
    }
    if (call->entry == 0) return dgx_tcl_wait_ms(call, ms);
    return dgx_tcl_return_str(call, DGX_TCL_LIT("done"));
}

dgx_tcl_status_t tcmd_spin(dgx_tcl_call_t *call, int32_t n)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->entry < (uint32_t)(n > 0 ? n : 0)) return dgx_tcl_yield(call);
    return dgx_tcl_return_int(call, (int32_t)call->entry);
}

/* ---- Held past a call --------------------------------------------------- */

dgx_tcl_status_t tcmd_stash(dgx_tcl_call_t *call, dgx_tcl_value_t v)
{
    cmds_state_t *s = call->ctx;
    if (s->stashed) dgx_tcl_value_release(call->tcl, &s->stash);
    s->stash   = dgx_tcl_value_keep(call->tcl, v);
    s->stashed = true;
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_unstash(dgx_tcl_call_t *call)
{
    cmds_state_t *s = call->ctx;
    if (!s->stashed) return dgx_tcl_error(call, DGX_TCL_LIT("nothing stashed"));
    return dgx_tcl_return_value(call, s->stash);
}

dgx_tcl_status_t tcmd_watch(dgx_tcl_call_t *call, dgx_tcl_var_t name)
{
    cmds_state_t *s = call->ctx;
    if (dgx_tcl_var_keep(call, &name) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (s->watching) dgx_tcl_var_release(call->tcl, &s->watched);
    s->watched  = name;
    s->watching = true;
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_bump(dgx_tcl_call_t *call)
{
    cmds_state_t *s = call->ctx;
    int32_t       v;
    if (!s->watching) return dgx_tcl_error(call, DGX_TCL_LIT("nothing watched"));
    if (dgx_tcl_var_int(call->tcl, s->watched, &v) != DGX_TCL_OK || dgx_tcl_var_set_int(call->tcl, s->watched, v + 1) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, v + 1);
}

/* ---- Misuses a program may make ----------------------------------------- */

dgx_tcl_status_t tcmd_retry(dgx_tcl_call_t *call, dgx_tcl_body_t b)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->entry && call->code == DGX_TCL_OK) return DGX_TCL_OK;
    if (call->entry >= 1000) return dgx_tcl_errorf(call, "gave up after %u entries", (unsigned)call->entry);
    return dgx_tcl_run(call, b);
}

dgx_tcl_status_t tcmd_savevar(dgx_tcl_call_t *call, dgx_tcl_var_t v)
{
    cmds_state_t *s = call->ctx;
    s->saved        = v;
    s->have_saved   = true;
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_usevar(dgx_tcl_call_t *call)
{
    cmds_state_t   *s = call->ctx;
    dgx_tcl_value_t v;
    if (!s->have_saved) return dgx_tcl_error(call, DGX_TCL_LIT("nothing saved"));
    if (dgx_tcl_var_get(call->tcl, s->saved, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_value(call, v);
}

dgx_tcl_status_t tcmd_getbody(dgx_tcl_call_t *call, dgx_tcl_body_t b)
{
    return dgx_tcl_return_value(call, b.value);
}

dgx_tcl_status_t tcmd_launch(dgx_tcl_call_t *call, dgx_tcl_value_t v)
{
    dgx_tcl_script_t script = {v};
    if (dgx_tcl_script_start(call->tcl, script) != DGX_TCL_OK) return dgx_tcl_error(call, DGX_TCL_LIT("not started: no script, or out of memory"));
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_leakrun(dgx_tcl_call_t *call, dgx_tcl_value_t v)
{
    char           text[] = "a result made on the stack, so copied";
    dgx_tcl_body_t body   = {v};
    if (call->entry) return DGX_TCL_OK;
    if (dgx_tcl_return_str(call, text, sizeof text - 1) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_run(call, body);
}

dgx_tcl_status_t tcmd_fmtf(dgx_tcl_call_t *call, int32_t which)
{
    switch (which) {
    case 0:
        return dgx_tcl_errorf(call, "%5d|%-5d|%05d|%i", 42, 42, -42, 7);
    case 1:
        return dgx_tcl_errorf(call, "%ld %lu %lx %lld", -1L, 3UL, 255UL, -5LL);
    case 2:
        return dgx_tcl_errorf(call, "%.2f|%8.3f|%f", 1.5, 2.25, (double)0.1f);
    case 3:
        return dgx_tcl_errorf(call, "%*d|%-*s|%.3s", 4, 7, 3, "ab", "hello");
    case 4:
        return dgx_tcl_errorf(call, "%x %X %#x %+d %u", 255u, 255u, 255u, 5, 4000000000u);
    case 5:
        return dgx_tcl_errorf(call, "%c%c %s %%", 'A', 0x416, "x");
    case 6:
        return dgx_tcl_errorf(call, "%e %g|%-6s|%6s", 1.5, 2.0, "ab", "cd");
    case 7:
        return dgx_tcl_errorf(call, "%hd %hhu %zu", (short)-3, (unsigned char)250, (size_t)9);
    default:
        /* a null text, from a number the compiler does not see */
        return dgx_tcl_errorf(call, "%s", (const char *)(uintptr_t)(uint32_t)(which - 8));
    }
}

dgx_tcl_status_t tcmd_pass(dgx_tcl_call_t *call, dgx_tcl_body_t b, dgx_tcl_str_t tag)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->entry == 0) return dgx_tcl_run(call, b);
    if (call->code != DGX_TCL_OK) return call->code;
    return dgx_tcl_return_str(call, tag.text, tag.len);
}

dgx_tcl_status_t tcmd_button(dgx_tcl_call_t *call, dgx_tcl_str_t text, dgx_tcl_script_t command, dgx_tcl_callback_t on)
{
    if (dgx_tcl_script_start(call->tcl, command) != DGX_TCL_OK) return dgx_tcl_error(call, DGX_TCL_LIT("not started: no script, or out of memory"));
    if (dgx_tcl_on_event(call, ((cmds_state_t *)call->ctx)->events + 3 * CMDS_PINS, on) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_str(call, text.text, text.len);
}

dgx_tcl_status_t tcmd_shade(dgx_tcl_call_t *call, int32_t c, int32_t by)
{
    return dgx_tcl_return_int(call, c + by);
}

dgx_tcl_status_t tcmd_lamp(dgx_tcl_call_t *call, int32_t l, int32_t mood)
{
    return dgx_tcl_return_int(call, l * 100 + mood);
}

dgx_tcl_status_t tcmd_hues(dgx_tcl_call_t *call, dgx_tcl_ints_t cs)
{
    dgx_tcl_status_t st = DGX_TCL_OK;
    for (uint32_t i = 0; !st && i < cs.count; i++)
        st = dgx_tcl_append_int(call, cs.items[i]);
    return st;
}

dgx_tcl_status_t tcmd_sumints(dgx_tcl_call_t *call, int32_t scale, dgx_tcl_ints_t xs)
{
    int64_t sum = 0;
    for (uint32_t i = 0; i < xs.count; i++)
        sum += xs.items[i];
    return dgx_tcl_return_int(call, (int32_t)(sum * scale));
}

static int32_t kept_ints[8];
static uint32_t kept_count;

dgx_tcl_status_t tcmd_huekeep(dgx_tcl_call_t *call, int32_t c, dgx_tcl_ints_t xs)
{
    kept_count    = 0;
    kept_ints[kept_count++] = c;
    for (uint32_t i = 0; i < xs.count && kept_count < 8; i++)
        kept_ints[kept_count++] = xs.items[i];
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_huekept(dgx_tcl_call_t *call)
{
    dgx_tcl_status_t st = DGX_TCL_OK;
    for (uint32_t i = 0; !st && i < kept_count; i++)
        st = dgx_tcl_append_int(call, kept_ints[i]);
    return st;
}

dgx_tcl_status_t tcmd_pitch(dgx_tcl_call_t *call, int32_t p)
{
    return dgx_tcl_return_int(call, p);
}

dgx_tcl_status_t tcmd_voice(dgx_tcl_call_t *call, int32_t v)
{
    return dgx_tcl_return_int(call, v);
}

dgx_tcl_status_t tcmd_lone(dgx_tcl_call_t *call, tcmd_w_t w)
{
    return dgx_tcl_return_int(call, w);
}

dgx_tcl_status_t tcmd_it(dgx_tcl_call_t *call)
{
    return dgx_tcl_return_str(call, DGX_TCL_LIT("it"));
}

/* ---- Variables of the program, and watches ------------------------------ */

dgx_tcl_status_t tcmd_changes(dgx_tcl_call_t *call)
{
    cmds_state_t *s = call->ctx;
    size_t        n = strlen(s->changes);
    for (size_t i = 0; i < n; i++)
        if (dgx_tcl_append_str(call, dev_desc.fields[s->changes[i] - 'a'].name, DGX_TCL_CONST(strlen(dev_desc.fields[s->changes[i] - 'a'].name))) !=
            DGX_TCL_OK)
            return DGX_TCL_ERROR;
    s->changes[0] = 0;
    return DGX_TCL_OK;
}

/* the value of the variable watched, read outside a command, as an integer, or - when it has none or is no integer */
static void observed(dgx_tcl_t *tcl, dgx_tcl_var_t var, void *ctx)
{
    cmds_state_t *s = ctx;
    int32_t       v;
    char          text[16];
    if (dgx_tcl_var_int(tcl, var, &v) == DGX_TCL_OK) snprintf(text, sizeof text, "%ld ", (long)v);
    else snprintf(text, sizeof text, "- ");
    if (strlen(s->seen) + strlen(text) < sizeof s->seen) strcat(s->seen, text);
}

dgx_tcl_status_t tcmd_observe(dgx_tcl_call_t *call, dgx_tcl_var_t name)
{
    cmds_state_t *s = call->ctx;
    if (dgx_tcl_var_keep(call, &name) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (s->observing) dgx_tcl_var_release(call->tcl, &s->observed);
    s->observed  = name;
    s->observing = true;
    return dgx_tcl_watch(call->tcl, name, observed, s) == DGX_TCL_OK ? DGX_TCL_OK : dgx_tcl_error(call, DGX_TCL_LIT("not watched"));
}

dgx_tcl_status_t tcmd_seen(dgx_tcl_call_t *call)
{
    cmds_state_t    *s  = call->ctx;
    size_t           n  = strlen(s->seen);
    dgx_tcl_status_t st = dgx_tcl_return_str(call, s->seen, n ? n - 1 : 0);
    s->seen[0]          = 0;
    return st;
}

dgx_tcl_status_t tcmd_unobserve(dgx_tcl_call_t *call)
{
    cmds_state_t *s = call->ctx;
    if (s->observing) dgx_tcl_var_release(call->tcl, &s->observed);
    s->observing = false;
    return DGX_TCL_OK;
}

/* ---- References --------------------------------------------------------- */

int  cmds_things_made, cmds_things_freed;
char cmds_things_order[16];

void cmds_thing_free(cmds_thing_t *t)
{
    size_t n = strlen(cmds_things_order);
    if (n + 1 < sizeof cmds_things_order) cmds_things_order[n] = t->n >= 0 && t->n <= 9 ? (char)('0' + t->n) : '?';
    cmds_things_freed++;
    free(t);
}

static cmds_thing_t *thing_new(int32_t n)
{
    cmds_thing_t *t = malloc(sizeof *t);
    if (!t) return NULL;
    t->n = n;
    cmds_things_made++;
    return t;
}

dgx_tcl_status_t tcmd_make(dgx_tcl_call_t *call, int32_t n)
{
    return dgx_tcl_return_ref(call, &tcmd_thing_type, thing_new(n));
}

dgx_tcl_status_t tcmd_named(dgx_tcl_call_t *call, dgx_tcl_str_t name, int32_t n)
{
    return dgx_tcl_return_named_ref(call, name.text, name.len, &tcmd_thing_type, thing_new(n));
}

dgx_tcl_status_t tcmd_literal(dgx_tcl_call_t *call, int32_t n)
{
    return dgx_tcl_return_named_ref(call, DGX_TCL_LIT("&lit"), &tcmd_thing_type, thing_new(n));
}

dgx_tcl_status_t tcmd_value(dgx_tcl_call_t *call, cmds_thing_t *t)
{
    return dgx_tcl_return_int(call, t->n);
}

dgx_tcl_status_t tcmd_either(dgx_tcl_call_t *call, cmds_thing_t *t)
{
    return dgx_tcl_return_int(call, t ? t->n : -1);
}

/* a word with a value of its own may still be given as the empty string, which is no object */
dgx_tcl_status_t tcmd_main(dgx_tcl_call_t *call, cmds_thing_t *t)
{
    return dgx_tcl_return_int(call, t ? t->n : -1);
}

dgx_tcl_status_t tcmd_kill(dgx_tcl_call_t *call, dgx_tcl_value_t t, bool any)
{
    return dgx_tcl_ref_destroy(call, t, any ? NULL : &tcmd_thing_type);
}

/* the sum wraps around as an integer of 32 bits does */
dgx_tcl_status_t tcmd_total(dgx_tcl_call_t *call, dgx_tcl_list_t things)
{
    uint32_t sum = 0;
    for (size_t i = 0; i < dgx_tcl_list_count(things); i++) {
        void *t;
        if (dgx_tcl_value_ref(call, dgx_tcl_list_item(things, i), &tcmd_thing_type, &t) != DGX_TCL_OK) return DGX_TCL_ERROR;
        sum += (uint32_t)((cmds_thing_t *)t)->n;
    }
    return dgx_tcl_return_int(call, (int32_t)sum);
}

dgx_tcl_status_t tcmd_counts(dgx_tcl_call_t *call)
{
    if (dgx_tcl_append_int(call, cmds_things_made) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, cmds_things_freed);
}

dgx_tcl_status_t tcmd_during(dgx_tcl_call_t *call, cmds_thing_t *t, dgx_tcl_body_t b)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (!call->entry) return dgx_tcl_run(call, b);
    if (call->code != DGX_TCL_OK) return call->code;
    if (!t) return dgx_tcl_return_str(call, DGX_TCL_LIT("none"));
    return dgx_tcl_return_int(call, t->n);
}

dgx_tcl_status_t tcmd_gadget(dgx_tcl_call_t *call, int32_t n)
{
    cmds_state_t *s = call->ctx;
    if (n < 0 || n >= 4) return dgx_tcl_errorf(call, "no gadget %d", (int)n);
    return dgx_tcl_return_ref(call, &tcmd_gadget_type, &s->gadgets[n]);
}

dgx_tcl_status_t tcmd_gadgetof(dgx_tcl_call_t *call, cmds_gadget_t *g)
{
    return dgx_tcl_return_int(call, g->n);
}

dgx_tcl_status_t tcmd_jump(dgx_tcl_call_t *call, dgx_tcl_proc_t target)
{
    return dgx_tcl_jump(call, target);
}

/* ---- Bytes -------------------------------------------------------------- */

/* the count of bytes and the hex of the first 64, a list */
static dgx_tcl_status_t bytes_hex(dgx_tcl_call_t *call, dgx_tcl_bytes_t data)
{
    char   hex[2 * 64 + 3];
    size_t n = data.len < 64 ? data.len : 64, k = 0;
    for (size_t i = 0; i < n; i++) {
        hex[k++] = "0123456789abcdef"[data.data[i] >> 4];
        hex[k++] = "0123456789abcdef"[data.data[i] & 15];
    }
    if (n < data.len) hex[k++] = '.', hex[k++] = '.';
    if (dgx_tcl_append_int(call, (int32_t)data.len) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_str(call, hex, k);
}

dgx_tcl_status_t tcmd_hex(dgx_tcl_call_t *call, dgx_tcl_bytes_t data)
{
    /* a NUL after them, as a text has */
    if (data.data[data.len]) return dgx_tcl_error(call, DGX_TCL_LIT("no NUL after the bytes"));
    return bytes_hex(call, data);
}

dgx_tcl_status_t tcmd_xor(dgx_tcl_call_t *call, dgx_tcl_bytes_t data, int32_t key)
{
    uint8_t *out = malloc(data.len + 1);
    if (!out) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for the bytes"));
    for (size_t i = 0; i < data.len; i++)
        out[i] = (uint8_t)(data.data[i] ^ key);
    dgx_tcl_status_t st = dgx_tcl_return_bytes(call, out, data.len);
    free(out);
    return st;
}

dgx_tcl_status_t tcmd_cut(dgx_tcl_call_t *call, dgx_tcl_bytes_t data, int32_t n)
{
    if (n <= 0) return dgx_tcl_errorf(call, "bad size %d", (int)n);
    for (size_t at = 0; at < data.len; at += (size_t)n)
        if (dgx_tcl_append_bytes(call, data.data + at, data.len - at < (size_t)n ? data.len - at : (size_t)n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcmd_read(dgx_tcl_call_t *call, dgx_tcl_value_t v)
{
    dgx_tcl_bytes_t b;
    if (dgx_tcl_value_bytes(call, v, &b) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return bytes_hex(call, b);
}

dgx_tcl_status_t tcmd_same(dgx_tcl_call_t *call, dgx_tcl_bytes_t data, dgx_tcl_value_t v)
{
    dgx_tcl_bytes_t b;
    if (dgx_tcl_value_bytes(call, v, &b) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_bool(call, b.data == data.data && b.len == data.len);
}

dgx_tcl_status_t tcmd_pad(dgx_tcl_call_t *call, dgx_tcl_bytes_t data, dgx_tcl_bytes_t fill)
{
    uint8_t *out = malloc(data.len + fill.len + 1);
    if (!out) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for the bytes"));
    memcpy(out, data.data, data.len);
    memcpy(out + data.len, fill.data, fill.len);
    dgx_tcl_status_t st = dgx_tcl_return_bytes(call, out, data.len + fill.len);
    free(out);
    return st;
}

/* ---- Phrases ------------------------------------------------------------ */

dgx_tcl_status_t tcmd_one(dgx_tcl_call_t *call, int32_t text)
{
    return dgx_tcl_return_int(call, text);
}

dgx_tcl_status_t tcmd_three(dgx_tcl_call_t *call, int32_t text, int32_t n, int32_t t, int32_t last)
{
    const int32_t all[] = {text, n, t, last};
    for (int i = 0; i < 4; i++)
        if (dgx_tcl_append_int(call, all[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

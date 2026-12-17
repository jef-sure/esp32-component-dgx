/*
 * obj_set.c
 *
 *  The functions of the objects of the tests, obj.tcmd, written as a set
 *  of objects of a library writes its own: meters and links in memory of
 *  their own, counted as they are made and let go, and the calls of the
 *  methods of links a broker would make.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "obj_set.h"
#include "obj_tcl.h"

dgx_tcl_status_t obj_add(dgx_tcl_t *tcl, obj_state_t *s)
{
    memset(s, 0, sizeof *s);
    s->tcl = tcl;
    return dgx_tcl_add_commands(tcl, &otest_commands, s);
}

void obj_meter_free(obj_meter_t *m)
{
    m->state->freed++;
    free(m);
}

dgx_tcl_status_t otest_meter_new(dgx_tcl_call_t *call, dgx_tcl_str_t unit, int32_t scale)
{
    obj_state_t *s = call->ctx;
    if (!scale) return dgx_tcl_error(call, DGX_TCL_LIT("a meter of scale 0 counts nothing"));
    obj_meter_t *m = calloc(1, sizeof *m);
    if (!m) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
    size_t n = unit.len < sizeof m->unit - 1 ? unit.len : sizeof m->unit - 1;
    memcpy(m->unit, unit.text, n);
    m->state = s;
    m->scale = scale;
    s->made++;
    return dgx_tcl_return_instance(call, m);
}

dgx_tcl_status_t otest_meter_add(dgx_tcl_call_t *call, obj_meter_t *self, int32_t count)
{
    /* a spoiled module gives any numbers: the sum wraps as the counter of a meter does */
    self->sum = (int32_t)((uint32_t)self->sum + (uint32_t)count * (uint32_t)self->scale);
    return dgx_tcl_return_int(call, self->sum);
}

dgx_tcl_status_t otest_meter_read(dgx_tcl_call_t *call, obj_meter_t *self)
{
    return dgx_tcl_return_int(call, self->sum);
}

dgx_tcl_status_t otest_meter_unit(dgx_tcl_call_t *call, obj_meter_t *self, bool upper)
{
    char text[sizeof self->unit];
    for (size_t i = 0; i < sizeof text; i++)
        text[i] = upper && self->unit[i] >= 'a' && self->unit[i] <= 'z' ? (char)(self->unit[i] - 'a' + 'A') : self->unit[i];
    return dgx_tcl_return_str(call, text, strlen(text));
}

dgx_tcl_status_t otest_meter_weigh(dgx_tcl_call_t *call, obj_meter_t *self, int32_t count, int32_t times, int32_t plus)
{
    return dgx_tcl_return_int(call, (int32_t)((uint32_t)count * (uint32_t)self->scale * (uint32_t)times + (uint32_t)plus));
}

dgx_tcl_status_t otest_reading(dgx_tcl_call_t *call, obj_meter_t *m)
{
    return dgx_tcl_return_int(call, m->sum);
}

dgx_tcl_status_t otest_meters(dgx_tcl_call_t *call)
{
    obj_state_t *s = call->ctx;
    char         text[32];
    int          n = snprintf(text, sizeof text, "%d %d", s->made, s->freed);
    return dgx_tcl_return_str(call, text, (size_t)n);
}

dgx_tcl_status_t otest_anyref(dgx_tcl_call_t *call, dgx_tcl_value_t v)
{
    void *object;
    if (dgx_tcl_value_ref(call, v, NULL, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, object != NULL);
}

void obj_link_free(obj_link_t *l)
{
    obj_state_t *s = l->state;
    s->links_freed++;
    if (s->poke && s->poke != l) {
        const char *texts[] = {"freed"};
        s->poked            = dgx_tcl_method_start(s->tcl, s->poke, "on_state", texts, NULL, 1);
        s->posted           = dgx_tcl_method_post(s->tcl, s->poke, "on_state", texts, NULL, 1);
    }
    if (s->reuse && !s->spare) s->spare = l;
    else free(l);
}

dgx_tcl_status_t otest_link_new(dgx_tcl_call_t *call, dgx_tcl_str_t host, int32_t port)
{
    obj_state_t *s = call->ctx;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    /* the broker that answers late, or late and not at all: the constructor waits, and goes on when it is called again */
    if (!strncmp(host.text, "slow", 4) && call->entry == 0) return dgx_tcl_wait_ms(call, 10);
    if (!strcmp(host.text, "down") || !strcmp(host.text, "slowdown")) return dgx_tcl_errorf(call, "no broker at %s", host.text);
    obj_link_t *l = s->spare ? s->spare : calloc(1, sizeof *l);
    if (!l) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
    if (s->spare) memset(l, 0, sizeof *l);
    s->spare = NULL;
    size_t n = host.len < sizeof l->host - 1 ? host.len : sizeof l->host - 1;
    memcpy(l->host, host.text, n);
    l->state = s;
    l->port  = port;
    s->links_made++;
    return dgx_tcl_return_instance(call, l);
}

dgx_tcl_status_t otest_link_publish(dgx_tcl_call_t *call, obj_link_t *self, dgx_tcl_str_t topic, dgx_tcl_str_t text)
{
    size_t at = strlen(self->sent);
    snprintf(self->sent + at, sizeof self->sent - at, "%s=%s;", topic.text, text.text);
    return dgx_tcl_return_str(call, self->sent, strlen(self->sent));
}

dgx_tcl_status_t otest_link_host(dgx_tcl_call_t *call, obj_link_t *self)
{
    char text[48];
    int  n = snprintf(text, sizeof text, "%s:%d", self->host, (int)self->port);
    return dgx_tcl_return_str(call, text, (size_t)n);
}

dgx_tcl_status_t otest_link_sent(dgx_tcl_call_t *call, obj_link_t *self)
{
    return dgx_tcl_return_str(call, self->sent, strlen(self->sent));
}

dgx_tcl_status_t otest_deliver(dgx_tcl_call_t *call, obj_link_t *l, dgx_tcl_str_t topic, dgx_tcl_str_t payload)
{
    const char *texts[] = {topic.text, payload.text};
    size_t      lens[]  = {topic.len, payload.len};
    return dgx_tcl_return_int(call, dgx_tcl_method_start(call->tcl, l, "on_message", texts, lens, 2));
}

dgx_tcl_status_t otest_call_link(dgx_tcl_call_t *call, obj_link_t *l, dgx_tcl_str_t method, dgx_tcl_list_t words)
{
    const char *texts[8];
    uint32_t    n = (uint32_t)dgx_tcl_list_count(words);
    if (n > 8) return dgx_tcl_error(call, DGX_TCL_LIT("at most 8 words"));
    for (uint32_t i = 0; i < n; i++) {
        dgx_tcl_str_t t;
        if (dgx_tcl_value_str(call, dgx_tcl_list_item(words, i), &t) != DGX_TCL_OK) return DGX_TCL_ERROR;
        texts[i] = t.text;
    }
    /* NUL-ended texts, their lengths not given */
    return dgx_tcl_return_int(call, dgx_tcl_method_start(call->tcl, l, method.text, texts, NULL, n));
}

dgx_tcl_status_t otest_call_nowhere(dgx_tcl_call_t *call)
{
    static int  nothing;
    const char *texts[] = {"up"};
    return dgx_tcl_return_int(call, dgx_tcl_method_start(call->tcl, &nothing, "on_state", texts, NULL, 1));
}

void obj_probe_free(int32_t *p)
{
    free(p);
}

dgx_tcl_status_t otest_probe_new(dgx_tcl_call_t *call, dgx_tcl_var_t note, dgx_tcl_proc_t to)
{
    if (dgx_tcl_var_set_int(call->tcl, note, 1) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (to.id) return dgx_tcl_jump(call, to);
    int32_t *p = malloc(sizeof *p);
    if (!p) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
    *p = 1;
    return dgx_tcl_return_instance(call, p);
}

static dgx_tcl_status_t post(dgx_tcl_call_t *call, void *l, dgx_tcl_str_t topic, dgx_tcl_str_t payload)
{
    const char *texts[] = {topic.text, payload.text};
    size_t      lens[]  = {topic.len, payload.len};
    return dgx_tcl_return_int(call, dgx_tcl_method_post(call->tcl, l, "on_message", texts, lens, 2));
}

dgx_tcl_status_t otest_post_message(dgx_tcl_call_t *call, obj_link_t *l, dgx_tcl_str_t topic, dgx_tcl_str_t payload)
{
    return post(call, l, topic, payload);
}

dgx_tcl_status_t otest_post_spare(dgx_tcl_call_t *call, dgx_tcl_str_t topic, dgx_tcl_str_t payload)
{
    obj_state_t *s = call->ctx;
    return post(call, s->spare, topic, payload);
}

dgx_tcl_status_t otest_links(dgx_tcl_call_t *call)
{
    obj_state_t *s = call->ctx;
    char         text[32];
    int          n = snprintf(text, sizeof text, "%d %d", s->links_made, s->links_freed);
    return dgx_tcl_return_str(call, text, (size_t)n);
}

/*
 * context.c
 *
 *  Contexts, pauses, time and events of the Tcl interpreter: the scripts
 *  that run and when, dgx_tcl_step() sharing its steps among those that
 *  are ready, the scripts of after waiting for their time, handlers of
 *  events and the scripts waiting for one, and the commands after and
 *  uptime. The interpreter has no clock and no task: the program gives the
 *  time to dgx_tcl_step() and the events to dgx_tcl_post().
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <string.h>

#include "dgx_tcl_build.h"
#include "dgx_tcl_priv.h"

static dgxt_mem_t *mem_of(const dgx_tcl_t *tcl)
{
    return tcl->config.memory;
}

/* whether a time has come: times are compared by their difference, so they may pass through 0 */
static bool has_come(dgxt_time_t due, const dgx_tcl_t *tcl)
{
    const int32_t ms = (int32_t)(tcl->now - due.ms);
    return ms > 0 || (!ms && tcl->now_us >= due.us);
}

/* whether time a comes before time b, or with it: both are measured from now, since a timer waits up to
 * 2^31 - 1 ms and one already due lies behind now, so two times may be more than 2^31 apart */
static bool not_after(dgxt_time_t a, dgxt_time_t b, uint32_t now)
{
    const int32_t from_a = (int32_t)(a.ms - now), from_b = (int32_t)(b.ms - now);
    return from_a < from_b || (from_a == from_b && a.us <= b.us);
}

/* the wait until a time in ms, rounded up, and the microseconds that added, when it is shorter than *best, or the first */
static void nearer(dgxt_time_t due, dgxt_time_t now, int32_t *best, uint16_t *over)
{
    int32_t  ms   = (int32_t)(due.ms - now.ms);
    uint16_t more = 0;
    if (ms < 0 || (!ms && due.us <= now.us)) ms = 0;
    else if (due.us < now.us) more = now.us - due.us;
    else if (due.us > now.us) {
        ms++;
        more = 1000 - (due.us - now.us);
    }
    if (*best >= 0 && (ms > *best || (ms == *best && more <= *over))) return;
    *best = ms;
    *over = more;
}

/* ---- Waits -------------------------------------------------------------- */

void dgxt_ctx_wait(dgxt_ctx_t *x, uint8_t wait, dgxt_time_t due, uint32_t event)
{
    x->state   = DGXT_CTX_WAIT;
    x->wait    = wait;
    x->due     = due.ms;
    x->due_us  = due.us;
    x->event   = event;
    x->value   = 0;
    x->expired = false;
}

/* the context goes on: by its event with value, or by its time */
static void wake(dgxt_ctx_t *x, bool by_event, int32_t value)
{
    x->expired = !by_event && (x->wait & DGXT_WAIT_EVENT);
    x->value   = by_event ? value : 0;
    x->wait    = 0;
    x->state   = DGXT_CTX_READY;
}

dgx_tcl_status_t dgx_tcl_wait_ms(dgx_tcl_call_t *call, int32_t ms)
{
    call->ask = DGXT_ASK_TIME;
    call->ms  = ms;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_wait_event(dgx_tcl_call_t *call, uint32_t event, int32_t timeout_ms)
{
    call->ask   = DGXT_ASK_EVENT;
    call->event = event;
    call->ms    = timeout_ms;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_yield(dgx_tcl_call_t *call)
{
    call->ask = DGXT_ASK_AGAIN;
    return DGX_TCL_OK;
}

/* ---- Handlers and events ------------------------------------------------ */

static void handler_free(dgx_tcl_t *tcl, dgxt_handler_t *h)
{
    dgxt_drop(mem_of(tcl), h->callback);
    dgxt_free(mem_of(tcl), h, sizeof *h);
}

int32_t dgxt_on_event(dgxt_ctx_t *x, uint32_t event, dgxt_value_t callback, dgxt_value_t *out)
{
    dgx_tcl_t       *tcl = x->tcl;
    dgxt_mem_t      *m   = mem_of(tcl);
    dgxt_handler_t **at  = &tcl->handlers;
    dgxt_error_t     err = {0};
    while (*at && (*at)->event != event)
        at = &(*at)->next;
    /* the words of the command, read as a list now: a callback that is no list is the error of one */
    dgxt_value_t words = dgxt_ref(callback);
    if (dgxt_list_get(m, &words, &err) != DGXT_OK) {
        dgxt_drop(m, words);
        return dgxt_fail_status(x, out, &err);
    }
    *out = dgxt_value_empty();
    if (!dgxt_list_count(words)) {
        dgxt_drop(m, words);
        if (*at) {
            dgxt_handler_t *h = *at;
            *at               = h->next;
            handler_free(tcl, h);
        }
        return DGX_TCL_OK;
    }
    if (!*at) {
        dgxt_handler_t *h = dgxt_alloc(m, sizeof *h);
        if (!h) {
            dgxt_drop(m, words);
            return dgxt_fail_nomem(out);
        }
        *h  = (dgxt_handler_t){.next = NULL, .event = event, .callback = dgxt_value_empty()};
        *at = h;
    }
    dgxt_drop(m, (*at)->callback);
    (*at)->callback = words;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_on_event(dgx_tcl_call_t *call, uint32_t event, dgx_tcl_callback_t callback)
{
    dgxt_value_t r;
    int32_t      c = dgxt_on_event(call->x, event, callback.value, &r);
    if (c) {
        dgxt_drop(mem_of(call->tcl), call->out);
        call->out     = r;
        call->failure = dgxt_value_none();
    }
    return (dgx_tcl_status_t)c;
}

uint32_t dgx_tcl_events(dgx_tcl_t *tcl, uint32_t count)
{
    /* numbers from 1 on, so that 0 is never one */
    if (!count || count > UINT32_MAX - 1u - tcl->events) return 0;
    uint32_t first = tcl->events + 1u;
    tcl->events += count;
    return first;
}

bool dgx_tcl_post(dgx_tcl_t *tcl, uint32_t event, int32_t value)
{
    bool taken = false;
    for (dgxt_ctx_t *x = tcl->contexts; x; x = x->next)
        if (x->state == DGXT_CTX_WAIT && (x->wait & DGXT_WAIT_EVENT) && x->event == event) {
            wake(x, true, value);
            taken = true;
        }
    if (taken) return true;
    for (dgxt_handler_t *h = tcl->handlers; h; h = h->next)
        if (h->event == event) {
            /* it starts at the next step; events that come before, or while it runs, are kept as the last */
            h->pending = true;
            h->value   = value;
            return true;
        }
    return false;
}

/* ---- Running ------------------------------------------------------------ */

DGXT_RARE void dgxt_ctx_report(dgx_tcl_t *tcl, const dgxt_ctx_t *x)
{
    if (!tcl->config.error) return;
    dgxt_text_t msg, info, file = {.bytes = "", .len = 0};
    uint32_t    line = 0;
    if (dgxt_text_of(tcl->config.memory, x->result, &msg) != DGXT_OK) {
        msg.bytes = "out of memory";
        msg.len   = 13;
    }
    if (x->einfo.kind == DGXT_NONE || dgxt_text_of(tcl->config.memory, x->einfo, &info) != DGXT_OK) info = msg;
    dgxt_ctx_place(x, &file, &line);
    dgxt_tell_error(tcl, msg.bytes, file.bytes, (int)line, info.bytes);
}

/* a script that cannot start for want of memory: the program is told, as of an error no script took */
static void report_nomem(dgx_tcl_t *tcl)
{
    dgxt_tell_error(tcl, "out of memory", "", 0, "out of memory");
}

/* a timer of after goes, and lets go of its script: the module of its code too, which a context that runs it holds */
static void timer_free(dgx_tcl_t *tcl, dgxt_timer_t *t)
{
    dgxt_value_t script = t->script;
    dgxt_free(mem_of(tcl), t, sizeof *t);
    if (script.kind == DGXT_CODE) dgxt_release(tcl, script.mod);
    else dgxt_drop(mem_of(tcl), script);
}

/* a context for a script, run as origin says; NULL without memory, which the program is told of */
static dgxt_ctx_t *start(dgx_tcl_t *tcl, dgxt_value_t script, dgxt_origin_t origin)
{
    dgxt_ctx_t *x = dgxt_ctx_new_script(tcl, script, tcl->config.stack_cells);
    if (!x) {
        report_nomem(tcl);
        return NULL;
    }
    x->origin = (uint8_t)origin;
    dgxt_ctx_add(tcl, x);
    return x;
}

/* the code of a body or an expression, which runs only where it is written: never as a script of its own */
static bool runs_in_place(dgxt_value_t v)
{
    return v.kind == DGXT_CODE && v.mod->unit.blocks[v.aux16].kind != DGXT_BLOCK_SCRIPT;
}

static const char in_place_text[] = "cannot run a body or an expression later: it runs only where it is written";

/* the end of the error of a script for later that is no list: "..." follows a text cut short, and is skipped after one in full */
static const char later_text[] = "...\" later: a script made while a script runs must be a list, run as one command";

dgx_tcl_status_t dgx_tcl_script_start(dgx_tcl_t *tcl, dgx_tcl_script_t script)
{
    if (runs_in_place(script.value)) return DGX_TCL_ERROR;
    /* its error is told as that of a script bound to an event, as Tk tells it */
    return start(tcl, script.value, DGXT_ORIGIN_HANDLER) ? DGX_TCL_OK : DGX_TCL_ERROR;
}

/* whether a context serves an event: a handler of it runs */
static bool serving(const dgx_tcl_t *tcl, uint32_t event)
{
    for (const dgxt_ctx_t *x = tcl->contexts; x; x = x->next)
        if (x->origin == DGXT_ORIGIN_HANDLER && x->serves == event && x->state != DGXT_CTX_DONE) return true;
    return false;
}

dgx_tcl_status_t dgxt_callback_start(dgx_tcl_t *tcl, dgxt_value_t callback, dgxt_value_t value)
{
    dgxt_mem_t  *m     = mem_of(tcl);
    dgxt_value_t words = dgxt_ref(callback);
    dgxt_error_t err   = {0};
    dgxt_status_t st   = dgxt_list_get(m, &words, &err);
    if (st == DGXT_OK && !dgxt_list_count(words)) {
        dgxt_drop(m, words);
        dgxt_drop(m, value);
        return DGX_TCL_OK;
    }
    if (st == DGXT_OK) st = dgxt_list_append(m, &words, value, &err);
    dgxt_drop(m, value);
    if (st != DGXT_OK) {
        dgxt_drop(m, words);
        if (st == DGXT_ERR_NOMEM) report_nomem(tcl);
        else dgxt_tell_error(tcl, "a callback that is no list cannot start", "", 0, "a callback that is no list cannot start");
        return DGX_TCL_ERROR;
    }
    /* its error is told as that of a script bound to an event, as Tk tells it */
    dgxt_ctx_t *x = start(tcl, words, DGXT_ORIGIN_HANDLER);
    dgxt_drop(m, words);
    return x ? DGX_TCL_OK : DGX_TCL_ERROR;
}

/* the command of a handler with the value of its event as its last word */
static void start_handler(dgx_tcl_t *tcl, dgxt_handler_t *h)
{
    dgxt_mem_t  *m     = mem_of(tcl);
    dgxt_value_t words = dgxt_ref(h->callback);
    dgxt_error_t err   = {0};
    h->pending         = false;
    if (dgxt_list_append(m, &words, dgxt_value_int(h->value), &err) != DGXT_OK) {
        dgxt_drop(m, words);
        report_nomem(tcl);
        return;
    }
    dgxt_ctx_t *x = start(tcl, words, DGXT_ORIGIN_HANDLER);
    dgxt_drop(m, words);
    if (x) x->serves = h->event;
}

/* whether a script of after whose time has come may start: the one started before it has paused or ended */
static bool after_may_start(const dgx_tcl_t *tcl)
{
    return tcl->timers && has_come((dgxt_time_t){tcl->timers->due, tcl->timers->due_us}, tcl) && !(tcl->after && tcl->after->state == DGXT_CTX_READY);
}

/*
 * Contexts whose time has come are ready; the scripts of after whose time
 * has come start, by their times, but one at a time, so that many of them
 * due at once never take a stack each; handlers start whose event came and
 * whose event no context serves.
 */
static void start_due(dgx_tcl_t *tcl)
{
    for (dgxt_ctx_t *x = tcl->contexts; x; x = x->next)
        if (x->state == DGXT_CTX_WAIT && (x->wait & DGXT_WAIT_TIME) && has_come((dgxt_time_t){x->due, x->due_us}, tcl)) wake(x, false, 0);
    while (after_may_start(tcl)) {
        dgxt_timer_t *t = tcl->timers;
        tcl->timers     = t->next;
        tcl->after      = start(tcl, t->script, DGXT_ORIGIN_AFTER);
        timer_free(tcl, t);
    }
    for (dgxt_handler_t *h = tcl->handlers; h; h = h->next)
        if (h->pending && !serving(tcl, h->event)) start_handler(tcl, h);
    /* the messages of the ring of methods called from C, in a build that keeps them */
    if (tcl->config.ring && dgxt_build.calls) dgxt_build.calls->take(tcl);
}

/* takes an ended context out of the list at *at: its error goes to the program, its memory back */
static void reap(dgx_tcl_t *tcl, dgxt_ctx_t **at)
{
    dgxt_ctx_t *x = *at;
    *at           = x->next;
    x->next       = NULL;
    if (tcl->after == x) tcl->after = NULL;
    if (x->kept) return;
    if (x->code != DGX_TCL_OK) dgxt_ctx_report(tcl, x);
    dgxt_ctx_free(x);
}

/*
 * The milliseconds until the nearest of the times waited for, rounded up, 0
 * when one has come; -1 when none is. How many microseconds the rounding
 * added is left in tcl->over_us, for dgx_tcl_step_wait(), which wakes by
 * the microsecond.
 */
static int32_t nearest(dgx_tcl_t *tcl)
{
    const dgxt_time_t now  = {tcl->now, tcl->now_us};
    int32_t           best = -1;
    uint16_t          over = 0;
    for (const dgxt_ctx_t *x = tcl->contexts; x; x = x->next) {
        if (x->state == DGXT_CTX_READY) best = 0, over = 0;
        else if (x->state == DGXT_CTX_WAIT && (x->wait & DGXT_WAIT_TIME)) nearer((dgxt_time_t){x->due, x->due_us}, now, &best, &over);
        if (!best) break;
    }
    for (const dgxt_handler_t *h = tcl->handlers; h && best; h = h->next)
        if (h->pending && !serving(tcl, h->event)) best = 0, over = 0;
    if (tcl->timers && best) nearer((dgxt_time_t){tcl->timers->due, tcl->timers->due_us}, now, &best, &over);
    tcl->over_us = over;
    return best;
}

/* the time moves on to the time at of uptime_us, inside a step */
static void move_on(dgx_tcl_t *tcl, int64_t at)
{
    int64_t us = at - tcl->step_us;
    if (us < 0) us = 0;
    /* divided in 32 bits, as a step shorter than 71 minutes is: a division of 64 bits is a call of the library on Xtensa */
    const uint32_t ms = us <= UINT32_MAX ? (uint32_t)us / 1000u : (uint32_t)(us / 1000);
    tcl->now          = tcl->step_ms + ms;
    tcl->now_us       = (uint16_t)((uint32_t)us - ms * 1000u);
}

uint32_t dgxt_now(dgx_tcl_t *tcl)
{
    if (tcl->stepping) move_on(tcl, tcl->config.uptime_us());
    return tcl->now;
}

dgxt_time_t dgxt_deadline(dgx_tcl_t *tcl, int32_t ms)
{
    dgxt_time_t due = {dgxt_now(tcl), tcl->now_us};
    if (ms <= 0) return due;
    uint32_t wait = (uint32_t)ms;
    if (tcl->other_clock) {
        /* the part of a millisecond now_ms left out is not known: one more is added for it, and the wakes come at whole ones */
        wait += due.us ? 2u : 1u;
        if (wait > INT32_MAX) wait = INT32_MAX;
        due.us = 0;
    }
    due.ms += wait;
    return due;
}

/*
 * The clock of a step that begins at the time at of uptime_us. When now_ms
 * is that time in whole milliseconds, read just before it, the interpreter
 * knows its time to the microsecond; else the program gives its time by
 * another clock, and uptime_us only tells how much of it passes in the step.
 */
static void step_clock(dgx_tcl_t *tcl, uint32_t now_ms, int64_t at)
{
    const uint64_t whole = (uint64_t)at / 1000;
    tcl->other_clock     = (uint32_t)whole - now_ms > 1;
    tcl->now_us          = tcl->other_clock ? 0 : (uint16_t)((uint64_t)at - whole * 1000);
    tcl->now = tcl->step_ms = tcl->other_clock ? now_ms : (uint32_t)whole;
    tcl->step_us            = at - tcl->now_us;
    tcl->stepping           = true;
}

/* dgx_tcl_step() once its clock is set */
static int32_t step_run(dgx_tcl_t *tcl, uint32_t steps);

/* whether a step may begin now; it lets go of the values the program read since the last one, outside a command */
static bool step_begins(dgx_tcl_t *tcl)
{
    if ((tcl->notifying || tcl->telling || tcl->call) && dgxt_refused_running(tcl, "dgx_tcl_step()")) return false;
    if (tcl->held.kind != DGXT_NONE) {
        dgxt_drop(mem_of(tcl), tcl->held);
        tcl->held = dgxt_value_none();
    }
    return true;
}

int32_t dgx_tcl_step(dgx_tcl_t *tcl, uint32_t now_ms, uint32_t steps)
{
    if (!step_begins(tcl)) return -1;
    if (tcl->config.uptime_us) step_clock(tcl, now_ms, tcl->config.uptime_us());
    else tcl->now = now_ms;
    return step_run(tcl, steps);
}

int32_t dgxt_step_at(dgx_tcl_t *tcl, int64_t at, uint32_t steps)
{
    if (!step_begins(tcl)) return -1;
    step_clock(tcl, (uint32_t)((uint64_t)at / 1000), at);
    return step_run(tcl, steps);
}

DGXT_HOT static int32_t step_run(dgx_tcl_t *tcl, uint32_t steps)
{
    /* a step that runs no script need not read the clock again at its end */
    tcl->clock_paused = true;
    for (;;) {
        start_due(tcl);
        uint32_t ready = 0, count = 0;
        for (dgxt_ctx_t *x = tcl->contexts; x; x = x->next, count++)
            ready += x->state == DGXT_CTX_READY;
        /*
         * A turn: each context that is ready runs its share of the steps, and
         * those that end go. One that is still ready when its share is spent
         * goes last, so the next turn, or the next call when the steps are
         * fewer than the contexts, begins with another.
         */
        uint32_t share = ready && steps / ready ? steps / ready : 1;
        for (dgxt_ctx_t **at = &tcl->contexts; *at && count; count--) {
            dgxt_ctx_t *x   = *at;
            bool        ran = false;
            if (x->state == DGXT_CTX_READY && steps) {
                uint32_t give = share < steps ? share : steps, left = give;
                tcl->clock_paused = false;
                dgxt_ctx_run(x, &left);
                steps -= give - left;
                ran = true;
            }
            if (x->state == DGXT_CTX_DONE) {
                /* its error goes to the error function of the program, which takes its time */
                tcl->clock_paused = false;
                reap(tcl, at);
            } else if (ran && x->state == DGXT_CTX_READY && x->next) {
                *at = x->next;
                dgxt_ctx_add(tcl, x);
            } else at = &x->next;
        }
        if (!ready || !steps) break;
    }
    /*
     * The steps ran out after the contexts ran: a method called from C may
     * have ended or begun to wait, and the next message of the ring, which no
     * new event will announce, must start now for the next step to come at
     * once.
     */
    if (!steps && tcl->config.ring && dgxt_build.calls) dgxt_build.calls->take(tcl);
    /*
     * The wait is counted from the end of the step, after which the program
     * sleeps it: from the time the last script paused at, when it ran last
     * and its pause read the clock.
     */
    if (tcl->stepping) {
        if (!tcl->clock_paused) dgxt_now(tcl);
        tcl->stepping = false;
    }
    return nearest(tcl);
}

/* ---- Methods called from C ---------------------------------------------- */

/*
 * A message of the ring of dgx_tcl_method_post(): the object, the line
 * callback of its method, the number the next reference was to take when
 * it was put, and the texts of its words, their lengths first.
 */
typedef struct
{
    void                          *object;
    const dgx_tcl_callback_line_t *line;
    uint32_t                       stamp, n;
    uint32_t                       lens[];
} message_t;

/* the line callback of a method of n words of a class in C; NULL for none */
static const dgx_tcl_callback_line_t *call_line(const dgx_tcl_class_t *cls, const char *method, uint32_t n)
{
    for (uint32_t i = 0; method && i < cls->ncallbacks; i++)
        if (cls->callbacks[i].nwords == n && !strcmp(cls->callbacks[i].name, method)) return &cls->callbacks[i];
    return NULL;
}

/* the live record of an object of a class in C, or of a class of a module below one, whose object in C is at an address; NULL for none */
static dgxt_object_t *object_at(const dgx_tcl_t *tcl, const void *object)
{
    for (uint32_t i = 0; object && i < tcl->nnames; i++) {
        dgxt_object_t *o = tcl->names[i];
        if (o->ptr == object && o->cls && o->cls->ctor && !(o->flags & DGXT_OBJECT_DEAD)) return o;
    }
    return NULL;
}

/*
 * The context of the method of line l called on object o with the texts,
 * their lengths in lens, or lens32, or none: its list, the object, the name
 * and the words, run at the global level as a handler of an event runs.
 * NULL when the class of the object defines no method of the name in the
 * scripts, *skipped set then, or without memory, which the error function
 * is told of.
 */
static dgxt_ctx_t *method_start(dgx_tcl_t *tcl, dgxt_object_t *o, const dgx_tcl_callback_line_t *l, const char *const *texts, const size_t *lens,
                                const uint32_t *lens32, bool *skipped)
{
    dgxt_mem_t *m = mem_of(tcl);
    *skipped      = true;
    if (!(o->flags & DGXT_OBJECT_OO)) return NULL;
    const dgxt_oo_t    *oo    = dgxt_oo_of(o);
    const dgxt_unit_t  *u     = &oo->mod->unit;
    const dgxt_class_t *k     = &u->classes[oo->cls];
    const uint16_t     *names = dgxt_class_names(u, k), *slots = dgxt_class_slots(u, k);
    bool                has  = false;
    size_t              nlen = strlen(l->name);
    for (uint32_t i = 0; i < k->nslots && !has; i++) {
        const dgxt_ustr_t *s = dgxt_unit_str(u, names[i]);
        has                  = s->len == nlen && !memcmp(dgxt_ustr_bytes(s), l->name, nlen) && slots[i] != DGXT_NONE16 && !(slots[i] & DGXT_SLOT_C);
    }
    if (!has) return NULL;
    *skipped = false;
    dgxt_value_t words[DGX_TCL_WORDS_MAX + 2], list;
    uint32_t     made = 2;
    bool         ok   = true;
    o->refs++;
    words[0] = (dgxt_value_t){.kind = DGXT_REF, .ref = o};
    words[1] = dgxt_value_ctext(l->name, (uint32_t)nlen);
    for (uint32_t i = 0; ok && i < l->nwords; i++, made++) {
        size_t len = lens32 ? lens32[i] : lens ? lens[i] : strlen(texts[i]);
        ok         = dgxt_str_new(m, texts[i], len, &words[made]) == DGXT_OK;
        if (!ok) made--;
    }
    ok = ok && dgxt_list_new(m, words, made, &list) == DGXT_OK;
    for (uint32_t i = 0; i < made; i++)
        dgxt_drop(m, words[i]);
    if (!ok) {
        report_nomem(tcl);
        return NULL;
    }
    dgxt_ctx_t *x = start(tcl, list, DGXT_ORIGIN_METHOD);
    dgxt_drop(m, list);
    return x;
}

/* dgxt_call_ops_t::start */
static dgx_tcl_status_t calls_start(dgx_tcl_t *tcl, dgxt_object_t *o, const dgx_tcl_callback_line_t *l, const char *const *texts, const size_t *lens)
{
    /* skipped when the class defines no such method, as an event without a handler */
    bool skipped;
    return method_start(tcl, o, l, texts, lens, NULL, &skipped) || skipped ? DGX_TCL_OK : DGX_TCL_ERROR;
}

/*
 * A message taken from the ring, of size bytes: its method started on its
 * object, when the object lives, was made before the message was put, and
 * its class calls such a method; else it is dropped. The context started,
 * or NULL.
 */
static dgxt_ctx_t *deliver(dgx_tcl_t *tcl, const message_t *msg, size_t size)
{
    if (size < sizeof *msg || msg->n > DGX_TCL_WORDS_MAX || size < sizeof *msg + msg->n * sizeof(uint32_t)) return NULL;
    const char *texts[DGX_TCL_WORDS_MAX + 1];
    const char *at   = (const char *)&msg->lens[msg->n];
    size_t      left = size - (sizeof *msg + msg->n * sizeof(uint32_t));
    for (uint32_t i = 0; i < msg->n; i++) {
        if (msg->lens[i] > left) return NULL;
        texts[i] = at;
        at += msg->lens[i];
        left -= msg->lens[i];
    }
    /* the message reaches an object whose object in C was attached before it was put; one attached later at the address is another */
    dgxt_object_t *o = object_at(tcl, msg->object);
    if (!o || (int32_t)(msg->stamp - o->made) <= 0) return NULL;
    /* the line of the class of the object, which the poster found among the lines of all the classes */
    const dgx_tcl_callback_line_t *l = NULL;
    for (uint32_t i = 0; i < o->cls->ncallbacks && !l; i++)
        if (&o->cls->callbacks[i] == msg->line) l = msg->line;
    if (!l && msg->line) l = call_line(o->cls, msg->line->name, msg->n);
    if (!l || l->nwords != msg->n) return NULL;
    bool skipped;
    return method_start(tcl, o, l, texts, NULL, msg->lens, &skipped);
}

/* whether the method of a call from C is ready to run, which the next message waits for */
static bool method_ready(const dgx_tcl_t *tcl)
{
    for (const dgxt_ctx_t *x = tcl->contexts; x; x = x->next)
        if (x->origin == DGXT_ORIGIN_METHOD && x->state == DGXT_CTX_READY) return true;
    return false;
}

/* dgxt_call_ops_t::take: one at a time, the next when the method of the one before, or of any call from C, is no longer ready */
static void calls_take(dgx_tcl_t *tcl)
{
    const dgx_tcl_ring_t *ring = tcl->config.ring;
    while (ring && !method_ready(tcl)) {
        size_t      size;
        const void *msg = ring->take(ring->arg, &size);
        if (!msg) return;
        deliver(tcl, msg, size);
        ring->done(ring->arg, msg);
    }
}

/* dgxt_call_ops_t::drop */
static void calls_drop(dgx_tcl_t *tcl)
{
    const dgx_tcl_ring_t *ring = tcl->config.ring;
    size_t                size;
    for (const void *msg; ring && (msg = ring->take(ring->arg, &size));)
        ring->done(ring->arg, msg);
}

const dgxt_call_ops_t dgxt_call_ops = {calls_take, calls_drop, calls_start};

dgx_tcl_status_t dgx_tcl_method_start(dgx_tcl_t *tcl, void *object, const char *method, const char *const *texts, const size_t *lens, uint32_t n)
{
    static const char call[] = "dgx_tcl_method_start() refused: ";
    /* a function of a type, of a watch, of output: the objects may be going, those of the end of the interpreter too */
    if (dgxt_refused_inside(tcl, "dgx_tcl_method_start()")) return DGX_TCL_ERROR;
    if (!dgxt_build.calls) {
        const char *const parts[] = {call, "the methods C calls are left out of this firmware"};
        return dgxt_refuse(tcl, parts, 2);
    }
    dgxt_object_t *o = object_at(tcl, object);
    if (!o) {
        const char *const parts[] = {call, "no object of a class in C has the pointer"};
        return dgxt_refuse(tcl, parts, 2);
    }
    const dgx_tcl_callback_line_t *l = call_line(o->cls, method, n);
    if (!l) {
        char has[DGXT_NUM_TEXT_MAX], want[DGXT_NUM_TEXT_MAX];
        /* the line of the name, of another count of words */
        for (uint32_t i = 0; method && i < o->cls->ncallbacks && !l; i++)
            if (!strcmp(o->cls->callbacks[i].name, method)) l = &o->cls->callbacks[i];
        if (!l) {
            const char *const parts[] = {call, "class ", o->cls->name, " calls no method \"", method ? method : "", "\""};
            return dgxt_refuse(tcl, parts, 6);
        }
        has[dgxt_num_int_text((int32_t)(n > INT32_MAX ? INT32_MAX : n), has)] = 0;
        want[dgxt_num_int_text((int32_t)l->nwords, want)]                     = 0;
        const char *const parts[] = {call, "method \"", method, "\" of class ", o->cls->name, " takes ", want, " words, not ", has};
        return dgxt_refuse(tcl, parts, 9);
    }
    return dgxt_build.calls->start(tcl, o, l, texts, lens);
}

bool dgx_tcl_method_post(dgx_tcl_t *tcl, void *object, const char *method, const char *const *texts, const size_t *lens, uint32_t n)
{
    const dgx_tcl_ring_t          *ring = tcl->config.ring;
    const dgx_tcl_callback_line_t *l    = NULL;
    if (!ring || !dgxt_build.calls || !object || n > DGX_TCL_WORDS_MAX) return false;
    /* the lines of the classes of the sets, which never change, and the sets were added before any task posts */
    for (const dgxt_set_t *s = tcl->sets; s && !l; s = s->next)
        for (uint32_t i = 0; i < s->nclasses && !l; i++)
            if (s->classes[i]->ctor) l = call_line(s->classes[i], method, n);
    if (!l) return false;
    size_t size = sizeof(message_t) + n * sizeof(uint32_t);
    for (uint32_t i = 0; i < n; i++) {
        size_t len = lens ? lens[i] : strlen(texts[i]);
        if (len > UINT32_MAX / 2 || size > SIZE_MAX / 2 - len) return false;
        size += len;
    }
    message_t *msg = ring->reserve(ring->arg, (size + 3u) & ~(size_t)3u);
    if (!msg) return false;
    msg->object = object;
    msg->line   = l;
    /* the number the next object takes when its object in C is attached: the message reaches only those numbered before */
    msg->stamp = __atomic_load_n(&tcl->made, __ATOMIC_RELAXED);
    msg->n     = n;
    char *at   = (char *)&msg->lens[n];
    for (uint32_t i = 0; i < n; i++) {
        size_t len   = lens ? lens[i] : strlen(texts[i]);
        msg->lens[i] = (uint32_t)len;
        if (len) memcpy(at, texts[i], len);
        at += len;
    }
    /* the first message since the ring was found empty wakes the task of the interpreter, by event 0, which is no event */
    if (ring->send(ring->arg, msg)) dgx_tcl_post_from_isr(tcl, 0, 0);
    return true;
}

/* ---- Scripts of after --------------------------------------------------- */

void dgxt_timers_free(dgx_tcl_t *tcl)
{
    while (tcl->timers) {
        dgxt_timer_t *t = tcl->timers;
        tcl->timers     = t->next;
        timer_free(tcl, t);
    }
    while (tcl->handlers) {
        dgxt_handler_t *h = tcl->handlers;
        tcl->handlers     = h->next;
        handler_free(tcl, h);
    }
}

/* the text of a value, or out of memory */
static int32_t text_of(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_text_of(mem_of(x->tcl), v, t) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/*
 * The text of words of a command, joined as concat joins them, as after
 * and after cancel take a script of several words; one word is itself.
 */
static int32_t joined(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *v, dgxt_value_t *out)
{
    if (n == 1) {
        *v = dgxt_ref(w[0]);
        return DGX_TCL_OK;
    }
    int32_t c = dgxt_cmd_concat(x, w, n, v);
    if (c) *out = *v;
    return c;
}

/*
 * Whether the text of a list is the one its elements make, which Tcl runs
 * as a script of one command whose words they are, the same as the list.
 * A list made by list has no other.
 */
static int32_t canonical(dgxt_ctx_t *x, dgxt_value_t list, const dgxt_text_t *text, bool *is, dgxt_value_t *out)
{
    dgxt_mem_t *m     = mem_of(x->tcl);
    size_t      count = dgxt_list_count(list), at = 0;
    *is = true;
    for (size_t i = 0; i < count && *is; i++) {
        dgxt_text_t t;
        if (dgxt_text_of(m, dgxt_list_item(list, i), &t) != DGXT_OK) return dgxt_fail_nomem(out);
        dgxt_quote_t q   = dgxt_quote_scan(t.bytes, t.len, i == 0);
        size_t       len = dgxt_quote_write(t.bytes, t.len, q, i == 0, NULL);
        if (i && (at >= text->len || text->bytes[at++] != ' ')) *is = false;
        else if (len > text->len - at) *is = false;
        else if (q == DGXT_QUOTE_NONE) *is = !memcmp(text->bytes + at, t.bytes, len);
        else {
            /* the element as the list writes it, compared where it stands in the text */
            char  small[64];
            char *buf = len <= sizeof small ? small : dgxt_alloc(m, len);
            if (!buf) return dgxt_fail_nomem(out);
            dgxt_quote_write(t.bytes, t.len, q, i == 0, buf);
            *is = !memcmp(text->bytes + at, buf, len);
            if (buf != small) dgxt_free(m, buf, len);
        }
        at += len;
    }
    *is = *is && at == text->len;
    return DGX_TCL_OK;
}

/*
 * The script of after made at run time, as the value that runs it: a list,
 * which runs as one command, or the code the compiler on the chip makes of
 * any other text.
 */
static int32_t script_value(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *script, dgxt_value_t *out)
{
    dgxt_value_t v;
    int32_t      c;
    if ((c = joined(x, w, n, &v, out))) return c;
    c = dgxt_script_list(x, v, script, out);
    dgxt_drop(mem_of(x->tcl), v);
    return c;
}

DGXT_RARE int32_t dgxt_as_command(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *list, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x->tcl);
    dgxt_text_t  t;
    dgxt_error_t err = {0};
    bool         is  = false;
    int32_t      c   = DGX_TCL_OK;
    *list            = dgxt_value_none();
    /* a list with no text of its own is made of its elements */
    if (v.kind == DGXT_EMPTY || (v.kind == DGXT_LIST && v.list->text.kind == DGXT_NONE)) {
        *list = dgxt_ref(v);
        return DGX_TCL_OK;
    }
    v = dgxt_ref(v);
    if ((c = text_of(x, v, &t, out))) {
        dgxt_drop(m, v);
        return c;
    }
    dgxt_value_t l = dgxt_ref(v);
    if (dgxt_list_get(m, &l, &err) == DGXT_ERR_NOMEM) c = dgxt_fail_nomem(out);
    else if (err.status == DGXT_OK) c = canonical(x, l, &t, &is, out);
    dgxt_drop(m, v);
    if (!c && is) *list = l;
    else dgxt_drop(m, l);
    return c;
}

int32_t dgxt_script_list(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *script, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c;
    if (runs_in_place(v)) return dgxt_fail(x, out, in_place_text, NULL, 0, NULL);
    if ((c = dgxt_as_command(x, v, script, out)) || script->kind != DGXT_NONE) return c;
#if DGXT_COMPILER
    if (x->tcl->compiler) {
        dgxt_compile_error_t err;
        return x->tcl->compiler->code(x, v, DGXT_MADE_LATER, script, &err, out);
    }
#endif
    if ((c = text_of(x, v, &t, out))) return c;
    size_t q = dgxt_quote_limit(t.bytes, t.len);
    return dgxt_fail(x, out, "cannot run \"", t.bytes, q, q < t.len ? later_text : later_text + 3);
}

/* the digits of an unsigned number; their count */
static size_t uint_text(uint32_t v, char *out)
{
    char   digits[10];
    size_t n = 0;
    do
        digits[n++] = (char)('0' + v % 10);
    while (v /= 10);
    for (size_t i = 0; i < n; i++)
        out[i] = digits[n - 1 - i];
    return n;
}

/*
 * after ms script: the script waits for its time; the id after#N, or out of
 * memory. A script compiled with the module comes as its block and its text.
 */
static int32_t schedule(dgxt_ctx_t *x, uint32_t now, dgxt_time_t due, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgx_tcl_t         *tcl = x->tcl;
    dgxt_mem_t        *m   = mem_of(tcl);
    dgxt_value_t       script, id;
    const dgxt_ustr_t *code_text = NULL;
    char               text[16]  = "after#";
    int32_t            c;
    if (w[0].kind == DGXT_CODE && !runs_in_place(w[0])) {
        script    = w[0];
        code_text = n > 1 && w[1].kind == DGXT_USTR ? w[1].ustr : NULL;
    } else if ((c = script_value(x, w, n, &script, out))) return c;
    /* a text the compiler on the chip compiled, which its module keeps */
    else if (script.kind == DGXT_CODE && dgxt_block_debug(&script.mod->unit, script.aux16)->source != DGXT_NONE16)
        code_text = dgxt_unit_str(&script.mod->unit, dgxt_block_debug(&script.mod->unit, script.aux16)->source);
    size_t        len = 6 + uint_text(tcl->after_id, text + 6);
    dgxt_timer_t *t   = dgxt_alloc(m, sizeof *t);
    if (!t || dgxt_str_new(m, text, len, &id) != DGXT_OK) {
        if (t) dgxt_free(m, t, sizeof *t);
        dgxt_drop(m, script);
        return dgxt_fail_nomem(out);
    }
    *t = (dgxt_timer_t){.next = NULL, .id = tcl->after_id++, .due = due.ms, .due_us = due.us, .script = script, .text = code_text};
    /* the module of its code is held while the timer waits */
    if (script.kind == DGXT_CODE) dgxt_hold(script.mod);
    /* after those of the same time, which keep the order they were made in */
    dgxt_timer_t **at = &tcl->timers;
    while (*at && not_after((dgxt_time_t){(*at)->due, (*at)->due_us}, due, now))
        at = &(*at)->next;
    t->next = *at;
    *at     = t;
    *out    = id;
    return DGX_TCL_OK;
}

static void timer_remove(dgx_tcl_t *tcl, dgxt_timer_t **at)
{
    dgxt_timer_t *t = *at;
    *at             = t->next;
    timer_free(tcl, t);
}

/* the number N of an id after#N */
static bool id_of(const dgxt_text_t *t, uint32_t *id)
{
    uint64_t v = 0;
    if (t->len <= 6 || t->len > 16 || memcmp(t->bytes, "after#", 6)) return false;
    for (size_t i = 6; i < t->len; i++) {
        if (t->bytes[i] < '0' || t->bytes[i] > '9') return false;
        v = v * 10 + (uint64_t)(t->bytes[i] - '0');
    }
    *id = (uint32_t)v;
    return v <= UINT32_MAX;
}

/* the text of the script of a timer: false when it has none, a block whose text is not known, or *nomem */
static bool timer_text(dgxt_mem_t *m, const dgxt_timer_t *t, dgxt_text_t *tt, bool *nomem)
{
    *nomem = false;
    if (t->script.kind != DGXT_CODE) {
        *nomem = dgxt_text_of(m, t->script, tt) != DGXT_OK;
        return !*nomem;
    }
    if (!t->text) return false;
    tt->bytes = dgxt_ustr_bytes(t->text);
    tt->len   = t->text->len;
    return true;
}

/*
 * after cancel: the script of after waiting, by its id, or by its text, the
 * words joined as concat joins them, whether it was compiled with a module
 * or made at run time. A script already running, or none, is no error, as
 * in Tcl.
 */
static int32_t cancel(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgx_tcl_t     *tcl = x->tcl;
    dgxt_mem_t    *m   = mem_of(tcl);
    dgxt_timer_t **at;
    dgxt_text_t    t, tt;
    dgxt_value_t   v;
    uint32_t       id;
    int32_t        c;
    bool           nomem;
    *out = dgxt_value_empty();
    if (n == 1) {
        if ((c = text_of(x, w[0], &t, out))) return c;
        if (id_of(&t, &id))
            for (at = &tcl->timers; *at; at = &(*at)->next)
                if ((*at)->id == id) {
                    timer_remove(tcl, at);
                    return DGX_TCL_OK;
                }
    }
    if ((c = joined(x, w, n, &v, out))) return c;
    if ((c = text_of(x, v, &t, out))) {
        dgxt_drop(m, v);
        return c;
    }
    for (at = &tcl->timers; *at; at = &(*at)->next) {
        if (!timer_text(m, *at, &tt, &nomem)) {
            if (!nomem) continue;
            c = dgxt_fail_nomem(out);
            break;
        }
        if (tt.len == t.len && !memcmp(tt.bytes, t.bytes, t.len)) {
            timer_remove(tcl, at);
            break;
        }
    }
    dgxt_drop(m, v);
    return c;
}

void dgxt_ctx_wait_time(dgxt_ctx_t *x, dgxt_time_t due)
{
    dgxt_ctx_wait(x, DGXT_WAIT_TIME, due, 0);
    x->last_due = due.ms;
    x->last_us  = due.us;
    x->timed    = true;
}

DGXT_HOT void dgxt_ctx_pause(dgxt_ctx_t *x, bool next, int32_t ms)
{
    /*
     * after next counts from the last deadline of this script, so that a
     * late script catches up; the first time from now, as after a wait for
     * an event, and when the deadline is so far behind that a difference of
     * times would no longer tell which comes first.
     */
    dgxt_time_t due = dgxt_deadline(x->tcl, ms);
    if (next && x->timed && x->tcl->now - x->last_due < 1u << 30) due = (dgxt_time_t){x->last_due + (uint32_t)(ms > 0 ? ms : 0), x->last_us};
    dgxt_ctx_wait_time(x, due);
    dgxt_now_paused(x);
}

/* the error of after ms and after next ms in a light context or a procedure called from C, which waits for nothing: its owner runs it */
static int32_t no_wait(dgxt_ctx_t *x, dgxt_value_t *out)
{
    return dgxt_fail(x, out, dgxt_no_wait_text(x), NULL, 0, NULL);
}

DGXT_STEP int32_t dgxt_cmd_after(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_num_t  num;
    dgxt_text_t t;
    int32_t     c, ms;
    switch (w[0].kind == DGXT_CODE ? DGXT_NUM_NONE : dgxt_num_of(w[0], &num)) {
    case DGXT_NUM_INT:
        /* a time below 0 is now, as in Tcl */
        ms = num.i > 0 ? num.i : 0;
        if (n > 1) {
            const dgxt_time_t due = dgxt_deadline(x->tcl, ms);
            return schedule(x, x->tcl->now, due, w + 1, n - 1, out);
        }
        if (x->light) return no_wait(x, out);
        dgxt_ctx_pause(x, false, ms);
        *out = dgxt_value_empty();
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        return dgxt_fail_overflow(x, out);
    default:
        break;
    }
    if ((c = text_of(x, w[0], &t, out))) return c;
    switch (dgxt_lookup_prefix(dgxt_after_subs, t.bytes, t.len)) {
    case DGXT_AFTER_CANCEL:
        if (n < 2) return dgxt_wrong_args(x, out, "after cancel id|command");
        return cancel(x, w + 1, n - 1, out);
    case DGXT_AFTER_NEXT:
        if (n != 2) return dgxt_wrong_args(x, out, "after next ms");
        if ((c = dgxt_get_int(x, w[1], &ms, out))) return c;
        if (x->light) return no_wait(x, out);
        dgxt_ctx_pause(x, true, ms);
        *out = dgxt_value_empty();
        return DGX_TCL_OK;
    case DGXT_AFTER_IDLE:
        return dgxt_fail(x, out, "after idle is not supported", NULL, 0, NULL);
    case DGXT_AFTER_INFO:
        return dgxt_fail(x, out, "after info is not supported", NULL, 0, NULL);
    default: {
        size_t q = dgxt_quote_limit(t.bytes, t.len);
        c        = dgxt_fail(x, out, "bad argument \"", t.bytes, q,
                      q < t.len ? "...\": must be cancel, idle, info, next, or an integer" : "\": must be cancel, idle, info, next, or an integer");
        dgxt_error_code(x, out, DGXT_EC_BAD_ARGUMENT, t.bytes, t.len, false);
        return c;
    }
    }
}

/* ---- Time --------------------------------------------------------------- */

int64_t dgxt_uptime_us(const dgx_tcl_t *tcl)
{
    int64_t us = tcl->config.uptime_us ? tcl->config.uptime_us() : (int64_t)tcl->now * 1000;
    return us > 0 ? us : 0;
}

/*
 * The type of the structure uptime gives, {sec us}, as a module would hold
 * it: a list of module strings, the name of the struct, then each field and
 * its default value. It lies in flash, as the types of modules do.
 */
#define USTR(n)           \
    struct                \
    {                     \
        dgxt_ustr_t u;    \
        char        t[n]; \
    }

static const struct
{
    dgxt_ulist_t list;
    int32_t      items[5];
    USTR(20) text;
    USTR(8) name;
    USTR(4) sec;
    USTR(4) us;
    USTR(4) zero;
} uptime_type = {
    .list  = {.count = 5, .text = offsetof(__typeof__(uptime_type), text)},
    .items = {offsetof(__typeof__(uptime_type), name), offsetof(__typeof__(uptime_type), sec), offsetof(__typeof__(uptime_type), zero),
              offsetof(__typeof__(uptime_type), us), offsetof(__typeof__(uptime_type), zero)},
    .text  = {{.len = 17}, "uptime sec 0 us 0"},
    .name  = {{.len = 6}, "uptime"},
    .sec   = {{.len = 3}, "sec"},
    .us    = {{.len = 2}, "us"},
    .zero  = {{.len = 1, .num = 1 + DGXT_NUM_INT, .i = 0}, "0"},
};

#undef USTR

enum
{
    UPTIME_ADD,
    UPTIME_DIFF,
    UPTIME_MAX,
    UPTIME_MIN,
    UPTIME_SINCE,
    UPTIME_US,
};
static const char *const uptime_subs[] = {"add", "diff", "max", "min", "since", "us", NULL};

/* the field key of a value read as a dictionary, as an integer, *found telling whether it has one; the code is out of memory or none */
static int32_t field_int(dgxt_ctx_t *x, dgxt_value_t d, const char *key, int32_t *v, bool *found, dgxt_value_t *out)
{
    size_t     pos;
    dgxt_num_t num;
    if (dgxt_dict_find(mem_of(x->tcl), d, dgxt_value_ctext(key, (uint32_t)strlen(key)), &pos) != DGXT_OK) return dgxt_fail_nomem(out);
    *found = pos != DGXT_DICT_NONE && dgxt_num_of(dgxt_dict_value(d, pos), &num) == DGXT_NUM_INT;
    if (*found) *v = num.i;
    return DGX_TCL_OK;
}

/* the microseconds of a mark uptime gave: a structure or a dictionary of sec and us */
static int32_t mark_of(dgxt_ctx_t *x, dgxt_value_t v, int64_t *us, dgxt_value_t *out)
{
    dgxt_mem_t   *m   = mem_of(x->tcl);
    dgxt_value_t  d   = dgxt_ref(v);
    dgxt_error_t  err = {0};
    int32_t       sec = 0, usec = 0, c = DGX_TCL_OK;
    bool          has_sec = false, has_us = false;
    dgxt_status_t st = dgxt_dict_get(m, &d, &err);
    if (st == DGXT_ERR_NOMEM) c = dgxt_fail_nomem(out);
    else if (st == DGXT_OK && !(c = field_int(x, d, "sec", &sec, &has_sec, out))) c = field_int(x, d, "us", &usec, &has_us, out);
    dgxt_drop(m, d);
    if (c) return c;
    if (!has_sec || !has_us) {
        /* a value of the wrong kind, TCL VALUE and its kind, as Tcl codes such errors */
        c = dgxt_fail_quoted(x, out, "expected a time uptime gave but got \"", v, "\"", DGXT_EC_NONE, false);
        DGXT_ERROR_CODE_TEXT(x, out, "TCL VALUE UPTIME");
        return c;
    }
    *us = (int64_t)sec * 1000000 + usec;
    return DGX_TCL_OK;
}

/* the structure of a time: whole seconds and the microseconds of the second, from 0 before the start too */
static int32_t mark_new(dgxt_ctx_t *x, int64_t us, dgxt_value_t *out)
{
    int32_t part = (int32_t)(us % 1000000);
    int64_t sec  = us / 1000000;
    if (part < 0) part += 1000000, sec--;
    if (sec != (int32_t)sec) return dgxt_fail_overflow(x, out);
    dgxt_value_t f[2] = {dgxt_value_int((int32_t)sec), dgxt_value_int(part)};
    return dgxt_struct_new(mem_of(x->tcl), &uptime_type.list, f, 2, out) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* the microseconds of a unit, us, ms or s; 0 for any other text */
static int32_t unit_of(const char *text, size_t len)
{
    if (len == 1 && text[0] == 's') return 1000000;
    if (len != 2 || text[1] != 's') return 0;
    return text[0] == 'm' ? 1000 : text[0] == 'u' ? 1 : 0;
}

static int32_t unit_word(dgxt_ctx_t *x, dgxt_value_t v, int32_t *unit, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    if (c) return c;
    if ((*unit = unit_of(t.bytes, t.len))) return DGX_TCL_OK;
    return dgxt_fail_quoted(x, out, "bad unit \"", v, "\": must be us, ms, or s", DGXT_EC_BAD_ARGUMENT, true);
}

/* an interval in microseconds: a number and its unit, 250 ms, or both in one word, 250ms */
static int32_t interval_of(dgxt_ctx_t *x, const dgxt_value_t *w, uint32_t n, int64_t *us, dgxt_value_t *out)
{
    dgxt_text_t t;
    dgxt_num_t  num;
    int64_t     i    = 0;
    int32_t     unit = 0, c;
    if (n == 2 && (c = unit_word(x, w[1], &unit, out))) return c;
    if ((c = text_of(x, w[0], &t, out))) return c;
    size_t len = t.len;
    if (n == 1) {
        size_t at = len = dgxt_num_scan(t.bytes, t.len, DGXT_NUM_SIGN, &num);
        while (at < t.len && t.bytes[at] == ' ')
            at++;
        unit = unit_of(t.bytes + at, t.len - at);
    }
    dgxt_num_kind_t kind = unit ? dgxt_num_parse_64(t.bytes, len, &i, &num) : DGXT_NUM_NONE;
    if (kind == DGXT_NUM_NONE || (kind == DGXT_NUM_FLOAT && num.f != num.f)) {
        if (n == 2) return dgxt_fail_quoted(x, out, "expected floating-point number but got \"", w[0], "\"", DGXT_EC_NUMBER, false);
        c = dgxt_fail_quoted(x, out, "expected an interval such as 250ms but got \"", w[0], "\"", DGXT_EC_NONE, false);
        DGXT_ERROR_CODE_TEXT(x, out, "TCL VALUE INTERVAL");
        return c;
    }
    if (kind == DGXT_NUM_FLOAT) {
        const float f = roundf(num.f * (float)unit);
        if (!(f > -9e18f && f < 9e18f)) return dgxt_fail_overflow(x, out);
        *us = (int64_t)f;
        return DGX_TCL_OK;
    }
    return kind == DGXT_NUM_OVERFLOW || __builtin_mul_overflow(i, (int64_t)unit, us) ? dgxt_fail_overflow(x, out) : DGX_TCL_OK;
}

/*
 * An interval in a unit: microseconds as an int64_t, others as a float. A build whose scripts call uptime with a unit
 * keeps these integers (module_calls() of dgx_tclc.c); one that finds it only by a name made at run time may have none,
 * and there an integer of 32 bits serves.
 */
static int32_t interval_value(dgxt_ctx_t *x, int64_t us, int32_t unit, dgxt_value_t *out)
{
    if (unit != 1) *out = dgxt_value_float((float)us / (float)unit);
    else if (&dgxt_wide_ops) return dgxt_wide_ops.make(mem_of(x->tcl), us, out) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
    else if (us != (int32_t)us) return dgxt_fail_overflow(x, out);
    else *out = dgxt_value_int((int32_t)us);
    return DGX_TCL_OK;
}

int32_t dgxt_cmd_uptime(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    int64_t     now = dgxt_uptime_us(x->tcl), mark = 0, us = 0;
    dgxt_text_t t;
    int32_t     c, unit, sub;
    if (!n) return mark_new(x, now, out);
    if ((c = text_of(x, w[0], &t, out))) return c;
    switch (sub = dgxt_lookup_prefix(uptime_subs, t.bytes, t.len)) {
    case UPTIME_ADD:
        if (n != 3 && n != 4) return dgxt_wrong_args(x, out, "uptime add mark count unit");
        if ((c = mark_of(x, w[1], &mark, out)) || (c = interval_of(x, w + 2, n - 2, &us, out))) return c;
        return __builtin_add_overflow(mark, us, &mark) ? dgxt_fail_overflow(x, out) : mark_new(x, mark, out);
    case UPTIME_DIFF:
        if (n != 4) return dgxt_wrong_args(x, out, "uptime diff unit mark earlier");
        if ((c = unit_word(x, w[1], &unit, out)) || (c = mark_of(x, w[2], &now, out)) || (c = mark_of(x, w[3], &mark, out))) return c;
        return interval_value(x, now - mark, unit, out);
    case UPTIME_MAX:
    case UPTIME_MIN:
        if (n < 2) return dgxt_wrong_args(x, out, sub == UPTIME_MAX ? "uptime max mark ?mark ...?" : "uptime min mark ?mark ...?");
        if ((c = mark_of(x, w[1], &mark, out))) return c;
        for (uint32_t i = 2; i < n; i++) {
            if ((c = mark_of(x, w[i], &us, out))) return c;
            if (sub == UPTIME_MAX ? us > mark : us < mark) mark = us;
        }
        return mark_new(x, mark, out);
    case UPTIME_SINCE:
        if (n != 2 && n != 3) return dgxt_wrong_args(x, out, "uptime since ?unit? mark");
        if (n == 3) {
            if ((c = unit_word(x, w[1], &unit, out)) || (c = mark_of(x, w[2], &mark, out))) return c;
            return interval_value(x, now - mark, unit, out);
        }
        if ((c = mark_of(x, w[1], &mark, out))) return c;
        /* without a unit whole milliseconds: past 24.8 days they do not fit */
        us = (now - mark) / 1000;
        if (us != (int32_t)us) return dgxt_fail_overflow(x, out);
        *out = dgxt_value_int((int32_t)us);
        return DGX_TCL_OK;
    case UPTIME_US:
        if (n != 1) return dgxt_wrong_args(x, out, "uptime us");
        return interval_value(x, now, 1, out);
    default:
        return dgxt_fail_quoted(x, out, sub == -2 ? "ambiguous option \"" : "bad option \"", w[0], "\": must be add, diff, max, min, since, or us",
                                DGXT_EC_OPTION, true);
    }
}

/*
 * esp_log.c
 *
 *  The commands esp_log of the Tcl interpreter, described in esp_log.tcmd:
 *  a line of the log of ESP-IDF at a level, under a tag, and the level of a
 *  tag. The text is made as the command format makes it, and only when the
 *  level of the tag lets the line out. On a computer, which has no log of
 *  ESP-IDF, the line goes to the output of the interpreter in the same
 *  form, with the time of the interpreter and without color.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_log.h"
#endif

#include "../dgx_tcl_priv.h"
#include "esp_log_tcl.h"

/* the words of a format laid on the stack: one more takes memory */
#define WORDS_LAID 8u

/*
 * The tags the scripts have used, each kept for good. ESP-IDF remembers the
 * level of a tag by the address of its text, as the tags of a program in C
 * are constants: a text of the interpreter would leave its address to
 * another one when it goes, and that one would get its level.
 */
typedef struct tag
{
    struct tag *next;
#ifndef ESP_PLATFORM
    int8_t level; /* -1 until one is set */
#endif
    char text[];
} tag_t;

/* the tags of all interpreters, whose tasks may add one at the same time */
static tag_t *tags;

/* the tag of a text, made when it is new; NULL without memory */
static tag_t *tag_of(dgx_tcl_str_t s)
{
    tag_t *first = __atomic_load_n(&tags, __ATOMIC_ACQUIRE);
    for (tag_t *t = first; t; t = t->next)
        if (!strcmp(t->text, s.text)) return t;
    tag_t *t = malloc(sizeof *t + s.len + 1);
    if (!t) return NULL;
#ifndef ESP_PLATFORM
    t->level = -1;
#endif
    memcpy(t->text, s.text, s.len);
    t->text[s.len] = 0;
    /* a tag two tasks add at once is there twice, which harms nothing */
    t->next = first;
    while (!__atomic_compare_exchange_n(&tags, &t->next, t, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {
    }
    return t;
}

#ifdef ESP_PLATFORM

static bool goes_out(const tag_t *tag, int level)
{
    return level <= LOG_LOCAL_LEVEL && level <= (int)esp_log_level_get(tag->text);
}

static void write_line(dgx_tcl_call_t *call, const tag_t *tag, int level, dgx_tcl_str_t text)
{
    ESP_LOG_LEVEL_LOCAL((esp_log_level_t)level, tag->text, "%s", text.text);
}

static void set_level(tag_t *tag, int level)
{
    esp_log_level_set(tag->text, (esp_log_level_t)level);
}

#else

/* the level of the tags that have none of their own */
static int8_t others = DGX_TCL_ESP_LOG_LEVEL_INFO;

static bool goes_out(const tag_t *tag, int level)
{
    return level <= (tag->level < 0 ? others : tag->level);
}

static void write_line(dgx_tcl_call_t *call, const tag_t *tag, int level, dgx_tcl_str_t text)
{
    char      head[32];
    const int n = snprintf(head, sizeof head, "%c (%u) ", "NEWIDV"[level], (unsigned)(uint32_t)(dgxt_uptime_us(call->tcl) / 1000));
    dgxt_output(call->x, head, (size_t)n, false);
    dgxt_output(call->x, tag->text, strlen(tag->text), false);
    dgxt_output(call->x, ": ", 2, false);
    dgxt_output(call->x, text.text, strlen(text.text), true);
}

/* as esp_log_level_set(): the tag * sets every one, those with a level of their own too */
static void set_level(tag_t *tag, int level)
{
    if (strcmp(tag->text, "*")) {
        tag->level = (int8_t)level;
        return;
    }
    others = (int8_t)level;
    for (tag_t *t = __atomic_load_n(&tags, __ATOMIC_ACQUIRE); t; t = t->next)
        t->level = -1;
}

#endif

static dgx_tcl_status_t no_memory(dgx_tcl_call_t *call)
{
    return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
}

/* the text of the format with its words, a value of the caller's: the result, or the message of the error */
static int32_t text_with(dgx_tcl_call_t *call, dgx_tcl_value_t format, dgx_tcl_list_t args, dgxt_value_t *text)
{
    dgxt_mem_t   *m = call->tcl->config.memory;
    const size_t  n = dgx_tcl_list_count(args) + 1;
    dgxt_value_t  laid[WORDS_LAID];
    dgxt_value_t *w = n <= WORDS_LAID ? laid : dgxt_alloc(m, n * sizeof *w);
    if (!w) return dgxt_fail_nomem(text);
    w[0] = format;
    for (size_t i = 1; i < n; i++)
        w[i] = dgx_tcl_list_item(args, i - 1);
    const int32_t c = dgxt_cmd_format(call->x, w, (uint32_t)n, text);
    if (w != laid) dgxt_free(m, w, n * sizeof *w);
    return c;
}

static dgx_tcl_status_t log_line(dgx_tcl_call_t *call, int level, dgx_tcl_str_t name, dgx_tcl_value_t format, dgx_tcl_list_t args)
{
    const tag_t *tag = tag_of(name);
    if (!tag) return no_memory(call);
    if (!goes_out(tag, level)) return DGX_TCL_OK;
    dgxt_value_t  text;
    dgx_tcl_str_t t;
    int32_t       c = text_with(call, format, args, &text);
    if (c == DGX_TCL_OK) {
        c = dgx_tcl_value_str(call, text, &t);
        if (c == DGX_TCL_OK) write_line(call, tag, level, t);
    } else dgx_tcl_return_value(call, text); /* the message */
    dgxt_drop(call->tcl->config.memory, text);
    return (dgx_tcl_status_t)c;
}

dgx_tcl_status_t dgx_tcl_esp_log_error(dgx_tcl_call_t *call, dgx_tcl_str_t tag, dgx_tcl_value_t format, dgx_tcl_list_t args)
{
    return log_line(call, DGX_TCL_ESP_LOG_LEVEL_ERROR, tag, format, args);
}

dgx_tcl_status_t dgx_tcl_esp_log_warn(dgx_tcl_call_t *call, dgx_tcl_str_t tag, dgx_tcl_value_t format, dgx_tcl_list_t args)
{
    return log_line(call, DGX_TCL_ESP_LOG_LEVEL_WARN, tag, format, args);
}

dgx_tcl_status_t dgx_tcl_esp_log_info(dgx_tcl_call_t *call, dgx_tcl_str_t tag, dgx_tcl_value_t format, dgx_tcl_list_t args)
{
    return log_line(call, DGX_TCL_ESP_LOG_LEVEL_INFO, tag, format, args);
}

dgx_tcl_status_t dgx_tcl_esp_log_debug(dgx_tcl_call_t *call, dgx_tcl_str_t tag, dgx_tcl_value_t format, dgx_tcl_list_t args)
{
    return log_line(call, DGX_TCL_ESP_LOG_LEVEL_DEBUG, tag, format, args);
}

dgx_tcl_status_t dgx_tcl_esp_log_verbose(dgx_tcl_call_t *call, dgx_tcl_str_t tag, dgx_tcl_value_t format, dgx_tcl_list_t args)
{
    return log_line(call, DGX_TCL_ESP_LOG_LEVEL_VERBOSE, tag, format, args);
}

dgx_tcl_status_t dgx_tcl_esp_log_level(dgx_tcl_call_t *call, dgx_tcl_str_t name, dgx_tcl_esp_log_level_t level)
{
    tag_t *tag = tag_of(name);
    if (!tag) return no_memory(call);
    set_level(tag, (int)level);
    return DGX_TCL_OK;
}

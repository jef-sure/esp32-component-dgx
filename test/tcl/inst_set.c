/*
 * inst_set.c
 *
 *  The functions of the instances of the tests, inst.tcmd, written as a
 *  set of widgets writes its own: nodes of a made-up tree at paths, a
 *  parent needed before a child, destroyed with the nodes under them.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "inst_set.h"
#include "inst_tcl.h"

dgx_tcl_status_t inst_add(dgx_tcl_t *tcl, inst_state_t *s)
{
    memset(s, 0, sizeof *s);
    s->event = dgx_tcl_events(tcl, 1);
    return dgx_tcl_add_commands(tcl, &itest_commands, s);
}

void inst_node_free(inst_node_t *n)
{
    inst_state_t *s = n->state;
    /* a body may destroy the box it runs in, or one around it: no box open is a node gone */
    for (int i = 0; i < s->open; i++)
        if (s->boxes[i] == n) s->boxes[i] = NULL;
    for (inst_node_t **p = &s->nodes; *p; p = &(*p)->next)
        if (*p == n) {
            *p = n->next;
            break;
        }
    if (n->has_command) dgx_tcl_value_release(n->tcl, &n->command.value);
    s->freed++;
    free(n);
}

static void copy_text(char *to, size_t size, dgx_tcl_str_t s)
{
    size_t n = s.len < size - 1 ? s.len : size - 1;
    memcpy(to, s.text, n);
    to[n] = 0;
}

/* the node alive at a path, NULL for none */
static inst_node_t *node_at(inst_state_t *s, const char *path, size_t len)
{
    for (inst_node_t *n = s->nodes; n; n = n->next)
        if (strlen(n->path) == len && !memcmp(n->path, path, len)) return n;
    return NULL;
}

void inst_release(inst_state_t *s)
{
    while (s->nodes)
        inst_node_free(s->nodes);
}

/*
 * A new node of a class at a path, whose parent, the path up to its last
 * dot, is there unless it is the root; or one without a path, which the set
 * owns.
 */
static dgx_tcl_status_t make(dgx_tcl_call_t *call, dgx_tcl_str_t path, const char *cls, inst_node_t **made)
{
    inst_state_t *s      = call->ctx;
    size_t        parent = path.len ? (size_t)(strrchr(path.text, '.') - path.text) : 0;
    if (path.len >= sizeof(*made)->path) return dgx_tcl_error(call, DGX_TCL_LIT("a path too long for the tests"));
    if (parent && !node_at(s, path.text, parent)) return dgx_tcl_errorf(call, "bad window path name \"%s\"", path.text);
    inst_node_t *n = calloc(1, sizeof *n);
    if (!n) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
    n->state = s;
    n->tcl   = call->tcl;
    copy_text(n->path, sizeof n->path, path);
    copy_text(n->cls, sizeof n->cls, (dgx_tcl_str_t){cls, strlen(cls)});
    n->next  = s->nodes;
    s->nodes = n;
    s->made++;
    *made = n;
    return DGX_TCL_OK;
}

/* the script of a button kept, in place of the one it had */
static void keep_command(inst_node_t *n, dgx_tcl_script_t command)
{
    if (n->has_command) dgx_tcl_value_release(n->tcl, &n->command.value);
    n->command.value = dgx_tcl_value_keep(n->tcl, command.value);
    n->has_command   = true;
}

/* ---- Labels ------------------------------------------------------------- */

dgx_tcl_status_t itest_label(dgx_tcl_call_t *call, dgx_tcl_str_t path, dgx_tcl_str_t text, itest_align_t align)
{
    inst_node_t *n;
    if (make(call, path, "label", &n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    copy_text(n->text, sizeof n->text, text);
    n->align = align;
    return dgx_tcl_return_instance(call, n);
}

/* changes the options given alone: an empty text given is a text */
dgx_tcl_status_t itest_label_configure(dgx_tcl_call_t *call, inst_node_t *self, dgx_tcl_str_t text, itest_align_t align, uint32_t given)
{
    inst_state_t *s = call->ctx;
    s->given        = given;
    if (given & ITEST_LABEL_CONFIGURE_GIVEN_TEXT) copy_text(self->text, sizeof self->text, text);
    if (given & ITEST_LABEL_CONFIGURE_GIVEN_ALIGN) self->align = align;
    return DGX_TCL_OK;
}

static const char *const aligns[] = {"left", "center", "right"};

dgx_tcl_status_t itest_label_cget(dgx_tcl_call_t *call, inst_node_t *self, itest_label_cget_option_t option)
{
    if (option == ITEST_LABEL_CGET_OPTION_TEXT) return dgx_tcl_return_str(call, self->text, strlen(self->text));
    return dgx_tcl_return_str(call, aligns[self->align], strlen(aligns[self->align]));
}

/* the label takes itself away by its path: the program destroys so what its own code destroys */
dgx_tcl_status_t itest_label_destroy(dgx_tcl_call_t *call, inst_node_t *self)
{
    char path[sizeof self->path];
    memcpy(path, self->path, sizeof path);
    return dgx_tcl_ref_remove(call->tcl, path);
}

/* ---- Buttons ------------------------------------------------------------ */

dgx_tcl_status_t itest_button(dgx_tcl_call_t *call, dgx_tcl_str_t path, dgx_tcl_str_t text, dgx_tcl_script_t command, bool wide, uint32_t given)
{
    inst_state_t *s = call->ctx;
    inst_node_t  *n;
    s->given = given;
    if (make(call, path, "button", &n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    copy_text(n->text, sizeof n->text, text);
    n->wide = wide;
    if (given & ITEST_BUTTON_GIVEN_COMMAND) keep_command(n, command);
    return dgx_tcl_return_instance(call, n);
}

dgx_tcl_status_t itest_button_configure(dgx_tcl_call_t *call, inst_node_t *self, dgx_tcl_str_t text, dgx_tcl_script_t command, bool wide,
                                        uint32_t given)
{
    inst_state_t *s = call->ctx;
    s->given        = given;
    if (given & ITEST_BUTTON_CONFIGURE_GIVEN_TEXT) copy_text(self->text, sizeof self->text, text);
    if (given & ITEST_BUTTON_CONFIGURE_GIVEN_COMMAND) keep_command(self, command);
    if (given & ITEST_BUTTON_CONFIGURE_GIVEN_WIDE) self->wide = wide;
    return DGX_TCL_OK;
}

dgx_tcl_status_t itest_button_cget(dgx_tcl_call_t *call, inst_node_t *self, itest_button_cget_option_t option)
{
    switch (option) {
    case ITEST_BUTTON_CGET_OPTION_TEXT:
        return dgx_tcl_return_str(call, self->text, strlen(self->text));
    case ITEST_BUTTON_CGET_OPTION_COMMAND:
        return self->has_command ? dgx_tcl_return_value(call, self->command.value) : DGX_TCL_OK;
    default:
        return dgx_tcl_return_bool(call, self->wide);
    }
}

/* starts the script of the button, which runs as a script of its own */
dgx_tcl_status_t itest_button_invoke(dgx_tcl_call_t *call, inst_node_t *self)
{
    if (!self->has_command) return DGX_TCL_OK;
    if (dgx_tcl_script_start(call->tcl, self->command) != DGX_TCL_OK) return dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
    return DGX_TCL_OK;
}

/* ---- Frames ------------------------------------------------------------- */

dgx_tcl_status_t itest_frame(dgx_tcl_call_t *call, dgx_tcl_str_t path)
{
    inst_node_t *n;
    if (make(call, path, "frame", &n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_instance(call, n);
}

/* the paths of the nodes right under the frame, in the order made, the last first */
dgx_tcl_status_t itest_frame_children(dgx_tcl_call_t *call, inst_node_t *self)
{
    inst_state_t *s   = call->ctx;
    size_t        len = strlen(self->path);
    for (inst_node_t *n = s->nodes; n; n = n->next)
        if (!strncmp(n->path, self->path, len) && n->path[len] == '.' && !strchr(n->path + len + 1, '.'))
            if (dgx_tcl_append_str(call, n->path, strlen(n->path)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

/* ---- Rows and columns --------------------------------------------------- */

/*
 * A box: the node made, the parent of the widgets its body makes while the
 * body runs, then the box before it the parent again; the result is the
 * path. The boxes open are a stack of the state, which inst_node_free()
 * clears of a box the body destroys.
 */
static dgx_tcl_status_t box(dgx_tcl_call_t *call, dgx_tcl_str_t path, const char *cls, int32_t pad, int32_t gap, dgx_tcl_body_t body)
{
    inst_state_t *s = call->ctx;
    inst_node_t  *n;
    if (call->entry) {
        /* the body has run, or the script ended while it ran */
        s->open--;
        if (call->entry == DGX_TCL_ENTRY_CANCEL || call->code != DGX_TCL_OK) return call->code;
        return dgx_tcl_return_str(call, path.text, path.len);
    }
    if (s->open == INST_DEPTH) return dgx_tcl_error(call, DGX_TCL_LIT("boxes too deep for the tests"));
    if (make(call, path, cls, &n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    n->pad = pad;
    n->gap = gap;
    if (dgx_tcl_return_instance(call, n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    s->boxes[s->open++] = n;
    return dgx_tcl_run(call, body);
}

dgx_tcl_status_t itest_row(dgx_tcl_call_t *call, dgx_tcl_str_t path, int32_t pad, int32_t gap, dgx_tcl_body_t body)
{
    return box(call, path, "row", pad, gap, body);
}

dgx_tcl_status_t itest_column(dgx_tcl_call_t *call, dgx_tcl_str_t path, int32_t pad, int32_t gap, dgx_tcl_body_t body)
{
    return box(call, path, "column", pad, gap, body);
}

dgx_tcl_status_t itest_row_configure(dgx_tcl_call_t *call, inst_node_t *self, int32_t pad, int32_t gap, uint32_t given)
{
    inst_state_t *s = call->ctx;
    s->given        = given;
    if (given & ITEST_ROW_CONFIGURE_GIVEN_PAD) self->pad = pad;
    if (given & ITEST_ROW_CONFIGURE_GIVEN_GAP) self->gap = gap;
    return DGX_TCL_OK;
}

dgx_tcl_status_t itest_column_cget(dgx_tcl_call_t *call, inst_node_t *self, itest_column_cget_option_t option)
{
    return dgx_tcl_return_int(call, option == ITEST_COLUMN_CGET_OPTION_PAD ? self->pad : self->gap);
}

dgx_tcl_status_t itest_spacer(dgx_tcl_call_t *call, dgx_tcl_str_t path)
{
    inst_node_t *n;
    if (make(call, path, "spacer", &n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_instance(call, n);
}

dgx_tcl_status_t itest_depth(dgx_tcl_call_t *call)
{
    inst_state_t *s = call->ctx;
    return dgx_tcl_return_int(call, s->open);
}

/* the path of the innermost box open, empty for one without a path or destroyed */
dgx_tcl_status_t itest_parent(dgx_tcl_call_t *call)
{
    inst_state_t      *s = call->ctx;
    const inst_node_t *p = s->open ? s->boxes[s->open - 1] : NULL;
    return p ? dgx_tcl_return_str(call, p->path, strlen(p->path)) : DGX_TCL_OK;
}

/* ---- Of all widgets ----------------------------------------------------- */

/* the nodes under the widget go by their paths, then the widget by its value */
dgx_tcl_status_t itest_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t w)
{
    inst_state_t *s = call->ctx;
    inst_node_t  *n;
    char          under[sizeof n->path + 1];
    if (dgx_tcl_value_ref(call, w, &itest_widget_type, (void **)&n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    snprintf(under, sizeof under, "%s.", n->path);
    for (inst_node_t *c = s->nodes; c;) {
        if (strncmp(c->path, under, strlen(under))) {
            c = c->next;
            continue;
        }
        char path[sizeof c->path];
        memcpy(path, c->path, sizeof path);
        if (dgx_tcl_ref_remove(call->tcl, path) != DGX_TCL_OK) return dgx_tcl_error(call, DGX_TCL_LIT("a node under it was no instance"));
        /* the list changed: from its start again */
        c = s->nodes;
    }
    return dgx_tcl_ref_destroy(call, w, &itest_widget_type);
}

dgx_tcl_status_t itest_text(dgx_tcl_call_t *call, inst_node_t *w)
{
    return dgx_tcl_return_str(call, w->text, strlen(w->text));
}

dgx_tcl_status_t itest_nodes(dgx_tcl_call_t *call)
{
    inst_state_t *s = call->ctx;
    return dgx_tcl_append_int(call, s->made) != DGX_TCL_OK || dgx_tcl_append_int(call, s->freed) != DGX_TCL_OK ? DGX_TCL_ERROR : DGX_TCL_OK;
}

dgx_tcl_status_t itest_given(dgx_tcl_call_t *call)
{
    inst_state_t *s = call->ctx;
    return dgx_tcl_return_int(call, (int32_t)s->given);
}

/* ---- Events ------------------------------------------------------------- */

dgx_tcl_status_t itest_slide(dgx_tcl_call_t *call, dgx_tcl_callback_t cb, int32_t i, float f, dgx_tcl_str_t s)
{
    dgx_tcl_callback_t kept = {dgx_tcl_value_keep(call->tcl, cb.value)};
    bool ok = dgx_tcl_callback_start(call->tcl, kept, i) == DGX_TCL_OK && dgx_tcl_callback_start_float(call->tcl, kept, f) == DGX_TCL_OK &&
              dgx_tcl_callback_start_str(call->tcl, kept, s.text, s.len) == DGX_TCL_OK;
    dgx_tcl_value_release(call->tcl, &kept.value);
    return ok ? DGX_TCL_OK : dgx_tcl_error(call, DGX_TCL_LIT("out of memory"));
}

dgx_tcl_status_t itest_notify(dgx_tcl_call_t *call, int32_t value, dgx_tcl_callback_t cb)
{
    inst_state_t *s = call->ctx;
    if (dgx_tcl_on_event(call, s->event, cb) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgx_tcl_post(call->tcl, s->event, value);
    return DGX_TCL_OK;
}

/*
 * cmd_info.c
 *
 *  The core commands of procedures and names at run time: upvar, info,
 *  and the check switch makes when its string may be read as an option.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* the text of a word; a list made by list has it made now, which may take memory */
static int32_t text_of(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_text_of(x->tcl->config.memory, v, t) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

int32_t dgxt_cmd_upvar(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    return dgxt_upvar(x, w, n, out);
}

/* ---- info ------------------------------------------------------------- */

/* the procedure a word names, or the error "f" isn't a procedure */
static int32_t proc_of(dgxt_ctx_t *x, dgxt_value_t v, const dgxt_command_t **c, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     code = text_of(x, v, &t, out);
    if (code) return code;
    *c = dgxt_command_find(x->tcl, t.bytes, t.len);
    if (*c && (*c)->mod && (*c)->kind == DGXT_COMMAND_PROC) return DGX_TCL_OK;
    code = dgxt_fail(x, out, "\"", t.bytes, t.len, "\" isn't a procedure");
    dgxt_error_code(x, out, DGXT_EC_PROCEDURE, t.bytes, t.len, false);
    return code;
}

/* the name of parameter i of a procedure */
static const dgxt_ustr_t *param_name(const dgxt_command_t *c, uint32_t i)
{
    const dgxt_unit_t *u     = &c->mod->unit;
    const uint16_t    *names = dgxt_block_locals(u, dgxt_unit_proc(u, c->proc));
    return dgxt_unit_str(u, names[i]);
}

/* info args procname: the names of its parameters */
static int32_t info_args(dgxt_ctx_t *x, dgxt_value_t *w, dgxt_value_t *out)
{
    const dgxt_command_t *c;
    dgxt_error_t          err = {0};
    dgxt_value_t          r   = dgxt_value_empty();
    int32_t               code;
    if ((code = proc_of(x, w[0], &c, out))) return code;
    for (uint32_t i = 0; i < dgxt_unit_proc(&c->mod->unit, c->proc)->nparams; i++) {
        /* the names of a module that may go are copied */
        const dgxt_ustr_t *s = param_name(c, i);
        dgxt_value_t       v = dgxt_value_ustr(s);
        if (c->mod->transient && dgxt_str_new(x->tcl->config.memory, dgxt_ustr_bytes(s), s->len, &v) != DGXT_OK) v = dgxt_value_none();
        dgxt_status_t st = v.kind == DGXT_NONE ? DGXT_ERR_NOMEM : dgxt_list_append(x->tcl->config.memory, &r, v, &err);
        dgxt_drop(x->tcl->config.memory, v);
        if (st != DGXT_OK) {
            dgxt_drop(x->tcl->config.memory, r);
            return dgxt_fail_nomem(out);
        }
    }
    *out = r;
    return DGX_TCL_OK;
}

/* info default procname arg varname: 1 and the default value of the parameter stored in the variable, or 0 and the empty string */
static int32_t info_default(dgxt_ctx_t *x, dgxt_value_t *w, dgxt_value_t *out)
{
    const dgxt_command_t *c;
    dgxt_text_t           t, pt;
    int32_t               code;
    if ((code = proc_of(x, w[0], &c, out)) || (code = text_of(x, w[1], &t, out))) return code;
    const dgxt_unit_t  *u        = &c->mod->unit;
    const dgxt_block_t *p        = dgxt_unit_proc(u, c->proc);
    const uint16_t     *defaults = dgxt_block_defaults(u, p);
    for (uint32_t i = 0; i < p->nparams; i++) {
        const dgxt_ustr_t *s = param_name(c, i);
        if (s->len != t.len || memcmp(dgxt_ustr_bytes(s), t.bytes, t.len)) continue;
        bool         has = defaults[i] != DGXT_NONE16;
        dgxt_value_t v   = !has ? dgxt_value_empty() : c->mod->transient ? c->mod->heap[defaults[i]] : dgxt_unit_value(u, defaults[i]), r;
        if ((code = dgxt_var_named(x, DGXT_VAR_STORE, w[2], &v, 1, DGXT_VAR_ASIDE, &r))) {
            *out = r;
            return code;
        }
        dgxt_drop(x->tcl->config.memory, r);
        *out = dgxt_value_int(has);
        return DGX_TCL_OK;
    }
    if ((code = text_of(x, w[0], &pt, out))) return code;
    dgxt_sink_t s = dgxt_sink_new(x);
    dgxt_sink_put(&s, "procedure \"", 11);
    dgxt_sink_put(&s, pt.bytes, pt.len);
    dgxt_sink_put(&s, "\" doesn't have an argument \"", 28);
    dgxt_sink_put(&s, t.bytes, t.len);
    dgxt_sink_put(&s, "\"", 1);
    if ((code = dgxt_sink_done(&s, out))) return code;
    dgxt_error_code(x, out, DGXT_EC_ARGUMENT, t.bytes, t.len, false);
    return DGX_TCL_ERROR;
}

/* how each subcommand of info is called: the most words after it, and its message */
static const struct
{
    uint8_t     sub;
    uint8_t     min, max;
    const char *usage;
} info_usage[] = {
    {DGXT_INFO_ARGS,     1, 1, "info args procname"               },
    {DGXT_INFO_COMMANDS, 0, 1, "info commands ?pattern?"          },
    {DGXT_INFO_DEFAULT,  3, 3, "info default procname arg varname"},
    {DGXT_INFO_EXISTS,   1, 1, "info exists varName"              },
    {DGXT_INFO_GLOBALS,  0, 1, "info globals ?pattern?"           },
    {DGXT_INFO_LEVEL,    0, 1, "info level ?number?"              },
    {DGXT_INFO_LOCALS,   0, 1, "info locals ?pattern?"            },
    {DGXT_INFO_PROCS,    0, 1, "info procs ?pattern?"             },
    {DGXT_INFO_VARS,     0, 1, "info vars ?pattern?"              },
};

static int32_t info_check(dgxt_ctx_t *x, const char *text, size_t len, int *sub, dgxt_value_t *out)
{
    *sub = dgxt_lookup_prefix(dgxt_info_subs, text, len);
    if (*sub < 0) {
        int32_t c = dgxt_fail(x, out, "unknown or ambiguous subcommand \"", text, len, DGXT_INFO_SUBS_TEXT);
        dgxt_error_code(x, out, DGXT_EC_SUBCOMMAND, text, len, false);
        return c;
    }
    if (!dgxt_info_supported(*sub)) return dgxt_fail(x, out, "info ", dgxt_info_subs[*sub], strlen(dgxt_info_subs[*sub]), " is not supported");
    return DGX_TCL_OK;
}

/*
 * info subcommand ?arg ...?: the subcommands of Tcl 8.6 about procedures and
 * variables; a subcommand may be written as any beginning only it has
 * among those of Tcl. info body is not there: a procedure is kept as code.
 */
int32_t dgxt_cmd_info(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int         sub;
    int32_t     c = text_of(x, w[0], &t, out);
    if (c || (c = info_check(x, t.bytes, t.len, &sub, out))) return c;
    for (size_t i = 0; i < sizeof info_usage / sizeof info_usage[0]; i++)
        if (info_usage[i].sub == sub && (n - 1 < info_usage[i].min || n - 1 > info_usage[i].max)) return dgxt_wrong_args(x, out, info_usage[i].usage);
    const dgxt_value_t *pattern = n > 1 ? &w[1] : NULL;
    switch (sub) {
    case DGXT_INFO_ARGS:
        return info_args(x, w + 1, out);
    case DGXT_INFO_DEFAULT:
        return info_default(x, w + 1, out);
    case DGXT_INFO_EXISTS:
        return dgxt_var_named(x, DGXT_VAR_EXISTS, w[1], NULL, 0, 0, out);
    case DGXT_INFO_LEVEL:
        return dgxt_info_level(x, w + 1, n - 1, out);
    case DGXT_INFO_COMMANDS:
        return dgxt_info_names(x, DGXT_NAMES_COMMANDS, pattern, out);
    case DGXT_INFO_PROCS:
        return dgxt_info_names(x, DGXT_NAMES_PROCS, pattern, out);
    case DGXT_INFO_GLOBALS:
        return dgxt_info_names(x, DGXT_NAMES_GLOBALS, pattern, out);
    case DGXT_INFO_LOCALS:
        return dgxt_info_names(x, DGXT_NAMES_LOCALS, pattern, out);
    default:
        return dgxt_info_names(x, DGXT_NAMES_VARS, pattern, out);
    }
}

/* ---- switch ------------------------------------------------------------ */

/* the error of a word read as an option of switch that is none */
static int32_t bad_option(dgxt_ctx_t *x, const char *text, size_t len, int found, dgxt_value_t *out)
{
    int32_t c = dgxt_fail(x, out, found == -2 ? "ambiguous option \"" : "bad option \"", text, len, DGXT_SWITCH_OPTIONS_TEXT);
    dgxt_error_code(x, out, DGXT_EC_OPTION, text, len, false);
    return c;
}

static int32_t switch_fail(dgxt_ctx_t *x, const char *text, dgxt_ecode_t ec, dgxt_value_t *out)
{
    int32_t c = dgxt_fail(x, out, text, NULL, 0, NULL);
    dgxt_error_code(x, out, ec, NULL, 0, true);
    return c;
}

/*
 * The string of a switch where Tcl reads options when the script runs: a
 * word known only then, with two words or more after it and no -- before
 * it. When it begins with -, Tcl takes it for an option, which ends in an
 * error; this raises that error as Tcl words it, working it out from the
 * words after the string: how many there are, the first pattern, and
 * whether the first body is -. Words: string mode count pattern body, mode
 * being the option of mode written before the string, or empty, and body
 * - or empty.
 */
int32_t dgxt_cmd_switch_option(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t s, mode, p, b;
    int32_t     count, c;
    (void)n;
    *out = dgxt_value_empty();
    if ((c = text_of(x, w[0], &s, out))) return c;
    if (!s.len || s.bytes[0] != '-') return DGX_TCL_OK;
    if ((c = text_of(x, w[1], &mode, out)) || (c = dgxt_get_int(x, w[2], &count, out)) || (c = text_of(x, w[3], &p, out)) ||
        (c = text_of(x, w[4], &b, out)))
        return c;
    int opt = dgxt_lookup_prefix(dgxt_switch_options, s.bytes, s.len);
    if (opt < 0) return bad_option(x, s.bytes, s.len, opt, out);
    /* the words after the string: the first pattern, the first body, and count - 2 more */
    bool next_is_body = false;
    switch (opt) {
    case DGXT_SWITCH_LAST:
        if (count != 2) return switch_fail(x, "extra switch pattern with no body", DGXT_EC_SWITCH_BADARM, out);
        goto unknown;
    case DGXT_SWITCH_EXACT:
    case DGXT_SWITCH_GLOB:
    case DGXT_SWITCH_REGEXP:
        if (mode.len) {
            dgxt_sink_t k = dgxt_sink_new(x);
            dgxt_sink_put(&k, "bad option \"", 12);
            dgxt_sink_put(&k, s.bytes, s.len);
            dgxt_sink_put(&k, "\": ", 3);
            dgxt_sink_put(&k, mode.bytes, mode.len);
            dgxt_sink_put(&k, " option already found", 21);
            if ((c = dgxt_sink_done(&k, out))) return c;
            dgxt_error_code(x, out, DGXT_EC_SWITCH_DOUBLE, NULL, 0, true);
            return DGX_TCL_ERROR;
        }
        break;
    case DGXT_SWITCH_NOCASE:
        break;
    default:
        /* -indexvar, -matchvar take the pattern for the name of a variable */
        if (count <= 2) {
            c = dgxt_fail(x, out, "missing variable name argument to ", dgxt_switch_options[opt], strlen(dgxt_switch_options[opt]), " option");
            dgxt_error_code(x, out, DGXT_EC_SWITCH_NOVAR, NULL, 0, true);
            return c;
        }
        next_is_body = true;
        break;
    }
    /* the next word is an option when it begins with - and two words or more follow it */
    const dgxt_text_t *next = next_is_body ? &b : &p;
    if ((next_is_body ? count - 1 : count) >= 3 && next->len && next->bytes[0] == '-') {
        int o = dgxt_lookup_prefix(dgxt_switch_options, next->bytes, next->len);
        if (o < 0) return bad_option(x, next->bytes, next->len, o, out);
        goto unknown;
    }
    /* the options end: the string is the next word */
    if (next_is_body) {
        c = dgxt_fail(x, out, "", dgxt_switch_options[opt], strlen(dgxt_switch_options[opt]), " option requires -regexp option");
        dgxt_error_code(x, out, DGXT_EC_SWITCH_MODE, NULL, 0, true);
        return c;
    }
    /* one word after it is a list of the patterns and bodies, and with more an odd number is an error */
    if (count == 2) goto unknown;
    return switch_fail(x, "extra switch pattern with no body", DGXT_EC_SWITCH_BADARM, out);
unknown:
    /* what Tcl does then depends on the texts of the bodies, which are compiled */
    return dgxt_fail(x, out, "switch reads \"", s.bytes, s.len, "\" as an option: write -- before a string that may begin with -");
}

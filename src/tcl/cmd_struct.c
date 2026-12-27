/*
 * cmd_struct.c
 *
 *  The command struct of the Tcl interpreter at run time, and the commands
 *  it defines: struct name fields, compiled to STRUCT (compile_struct.c),
 *  makes a command of the name that makes a structure of the values of the
 *  fields, as a procedure with a default value for each parameter would
 *  take them.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_build.h"
#include "dgx_tcl_priv.h"

/*
 * The command of a struct under its name. A struct defined again is
 * replaced, as a procedure is: a structure made before keeps its type. A
 * procedure of that name is not, so that a name calls one kind of command
 * wherever the compiler meets it.
 */
int32_t dgxt_struct_define(dgxt_ctx_t *x, dgxt_module_t *mod, uint16_t type, dgxt_value_t *out)
{
    const dgxt_ustr_t *name = dgxt_ulist_item(dgxt_unit_list(&mod->unit, type), 0);
    if (dgxt_c_named(x->tcl, dgxt_ustr_bytes(name), name->len))
        return dgxt_fail(x, out, "\"", dgxt_ustr_bytes(name), name->len, "\" is a command in C and cannot be redefined as a struct");
    /* an object, which a build that keeps them has */
    if (dgxt_build.objects && dgxt_build.objects->named(x->tcl, dgxt_ustr_bytes(name), name->len))
        return dgxt_fail(x, out, "\"", dgxt_ustr_bytes(name), name->len, "\" is an object and cannot be redefined as a struct");
    dgxt_command_t *c = dgxt_command_make(x->tcl, dgxt_ustr_bytes(name), name->len);
    if (!c) return dgxt_fail_nomem(out);
    if (c->mod && c->kind != DGXT_COMMAND_STRUCT)
        return dgxt_fail(x, out, "\"", dgxt_ustr_bytes(name), name->len, "\" is a procedure and cannot be redefined as a struct");
    c->kind = DGXT_COMMAND_STRUCT;
    c->mod  = mod;
    c->proc = type;
    c->dotted = false;
    const dgxt_ulist_t *fields = dgxt_unit_list(&mod->unit, type);
    for (uint32_t i = 0; i < dgxt_stype_fields(fields) && !c->dotted; i++) {
        const dgxt_ustr_t *f = dgxt_ulist_item(fields, 1 + 2 * (size_t)i);
        c->dotted            = !dgxt_path_whole(dgxt_ustr_bytes(f), f->len);
    }
    return DGX_TCL_OK;
}

/* puts text at *at when there is room to write, else counts it in *n */
static void put_text(char **at, size_t *n, const char *text, size_t len)
{
    if (*at) {
        memcpy(*at, text, len);
        *at += len;
    } else *n += len;
}

/*
 * More values than the struct has fields: too many values for struct
 * "point": it has 2 fields, x and y. The fields are named, so that a list
 * of fields read as one field and its default, struct s {a 0}, shows as
 * the two fields it is.
 */
static int32_t too_many(dgxt_ctx_t *x, const dgxt_ulist_t *type, dgxt_value_t *out)
{
    static const char  head[] = "too many values for struct \"", has[] = "\": it has ";
    const dgxt_ustr_t *name  = dgxt_ulist_item(type, 0);
    uint32_t           count = dgxt_stype_fields(type);
    char               num[12];
    size_t             nl = 0, n = 0;
    dgxt_str_t        *s = NULL;
    for (uint32_t v = count; v || !nl; v /= 10)
        num[sizeof num - 1 - nl++] = (char)('0' + v % 10);
    /* the first pass counts, the second writes */
    for (int pass = 0; pass < 2; pass++) {
        char *at = NULL;
        if (pass) {
            s = dgxt_str_alloc(x->tcl->config.memory, n);
            if (!s) return dgxt_fail_nomem(out);
            at = s->bytes;
        }
        put_text(&at, &n, head, sizeof head - 1);
        put_text(&at, &n, dgxt_ustr_bytes(name), name->len);
        put_text(&at, &n, has, sizeof has - 1);
        put_text(&at, &n, num + sizeof num - nl, nl);
        put_text(&at, &n, count == 1 ? " field, " : " fields, ", count == 1 ? 8 : 9);
        for (uint32_t i = 0; i < count; i++) {
            const dgxt_ustr_t *f = dgxt_ulist_item(type, 1 + 2 * (size_t)i);
            if (i) put_text(&at, &n, i + 1 < count ? ", " : " and ", i + 1 < count ? 2 : 5);
            put_text(&at, &n, dgxt_ustr_bytes(f), f->len);
        }
    }
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    dgxt_error_code(x, out, DGXT_EC_WRONGARGS, NULL, 0, true);
    return DGX_TCL_ERROR;
}

int32_t dgxt_struct_construct(dgxt_ctx_t *x, const dgxt_command_t *c, const dgxt_value_t *words, uint32_t n, dgxt_value_t *out)
{
    const dgxt_ulist_t *type = dgxt_unit_list(&c->mod->unit, c->proc);
    if (n > dgxt_stype_fields(type)) return too_many(x, type, out);
    if (dgxt_struct_new(x->tcl->config.memory, type, words, n, out) != DGXT_OK) return dgxt_fail_nomem(out);
    out->strct->dotted = c->dotted;
    return DGX_TCL_OK;
}

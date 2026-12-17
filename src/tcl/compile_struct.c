/*
 * compile_struct.c
 *
 *  Compiling struct name fields, which declares a struct when it runs, as
 *  proc defines a procedure: its name and its fields are constant words,
 *  so the compiler knows the command of the name and checks the fields.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl_priv.h"

bool dgxt_compile_struct(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *name, *fields;
    size_t      len, flen;
    if (!dgxt_comp_const(c, cmd, 1, &name, &len))
        return !dgxt_comp_failed(c) && dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 1), "name of \"struct\" must have no substitution", NULL);
    if (!dgxt_comp_const(c, cmd, 2, &fields, &flen))
        return !dgxt_comp_failed(c) &&
               dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 2), "fields of \"struct\" must be in braces or have no substitution", NULL);
    return dgxt_comp_struct(c, cmd, name, len, fields, flen);
}

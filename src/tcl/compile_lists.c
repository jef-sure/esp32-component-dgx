/*
 * compile_lists.c
 *
 *  Compiling the core commands on lists that run in place: lmap, which
 *  loops as foreach does and leaves the list of the results of its body.
 *  The other list commands run as calls.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl_priv.h"

bool dgxt_compile_lmap(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    return dgxt_comp_foreach(c, cmd, true);
}

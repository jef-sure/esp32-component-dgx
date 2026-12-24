/*
 * compile_list.c
 *
 *  Compiling the core commands on lists: list, lappend, llength, lset
 *  of one index, and lindex of one constant index. Any other lindex runs
 *  as a call, with a constant list parsed when compiling.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

bool dgxt_compile_list(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    if (cmd->nwords == 1) return dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
    /* more words than LIST counts: lists of them joined */
    if (cmd->nwords - 1 > DGXT_MAX_WORDS) return dgxt_comp_invoke_core(c, cmd);
    for (uint32_t i = 1; i < cmd->nwords; i++)
        if (!dgxt_comp_push(c, cmd, i, false)) return false;
    return dgxt_comp_emit8(c, DGXT_I_LIST, (uint8_t)(cmd->nwords - 1));
}

/* lappend varName ?value ...?: with no value it makes the variable empty when it has none */
bool dgxt_compile_lappend(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    dgxt_cvar_t v;
    /* more values than LAPPEND counts: the command runs with its words as a list */
    if (cmd->nwords - 2 > DGXT_MAX_WORDS) return dgxt_comp_invoke_core(c, cmd);
    if (!dgxt_comp_var(c, cmd, 1, &v)) return false;
    for (uint32_t i = 2; i < cmd->nwords; i++)
        if (!dgxt_comp_push(c, cmd, i, false)) return false;
    return dgxt_comp_var_op(c, &v, DGXT_VAR_LAPPEND, (uint8_t)(cmd->nwords - 2));
}

/* a constant index of lindex that LINDEX_K takes: N from the start, or end or end-N, written as the integers are */
static bool const_index(const char *text, size_t len, int32_t *at)
{
    int32_t n;
    if (len >= 3 && !memcmp(text, "end", 3)) {
        if (len == 3) {
            *at = -1;
            return true;
        }
        if (text[3] != '-' || !dgxt_comp_exact_int(text + 4, len - 4, &n) || n < 0) return false;
        *at = -1 - n;
        return true;
    }
    if (!dgxt_comp_exact_int(text, len, &n) || n < 0) return false;
    *at = n;
    return true;
}

/* lindex list index, the index constant: an instruction; any other lindex runs the command */
bool dgxt_compile_lindex(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *text;
    size_t      len;
    int32_t     at;
    if (cmd->nwords == 3 && dgxt_comp_const(c, cmd, 2, &text, &len) && const_index(text, len, &at))
        return dgxt_comp_push(c, cmd, 1, true) && dgxt_comp_emit32(c, DGXT_I_LINDEX_K, at);
    return !dgxt_comp_failed(c) && dgxt_comp_invoke_core(c, cmd);
}

/* lset varName index value, the variable known here: an instruction; any other lset runs the command, as its long way does */
bool dgxt_compile_lset(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *text;
    size_t      len;
    dgxt_cvar_t v;
    if (cmd->nwords != 4 || !dgxt_comp_const(c, cmd, 1, &text, &len)) return !dgxt_comp_failed(c) && dgxt_comp_invoke_core(c, cmd);
    if (!dgxt_comp_var_form(c, cmd, 1, &v)) return false;
    if (v.form != DGXT_FORM_L && v.form != DGXT_FORM_G) return dgxt_comp_invoke_core(c, cmd);
    /* the firmware keeps the command all the same: a text compiled when the script runs may call it with other words */
    dgxt_comp_by_name(c, "lset", 4, NULL, 0, dgxt_comp_pos(c, cmd, 0));
    if (!dgxt_comp_push(c, cmd, 2, false) || !dgxt_comp_push(c, cmd, 3, false)) return false;
    return v.form == DGXT_FORM_L ? dgxt_comp_emit8(c, DGXT_I_LSET_L, (uint8_t)v.operand) : dgxt_comp_emit16(c, DGXT_I_LSET_G, v.operand);
}

/* llength list: an instruction, its word read as a list */
bool dgxt_compile_llength(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    return dgxt_comp_push(c, cmd, 1, true) && dgxt_comp_emit(c, DGXT_I_LLENGTH);
}

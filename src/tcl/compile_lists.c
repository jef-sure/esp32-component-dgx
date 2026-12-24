/*
 * compile_lists.c
 *
 *  Compiling the core commands on lists that run in place: lmap, which
 *  loops as foreach does and leaves the list of the results of its body,
 *  and lassign to locals, one turn of such a loop.
 *  The other list commands run as calls.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl_priv.h"

bool dgxt_compile_lmap(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    return dgxt_comp_foreach(c, cmd, true);
}

/*
 * lassign list varName ?varName ...? in a procedure, its result not used
 * and each name that of a local: the variables take their values as those
 * of a turn of foreach do, by one FOREACH_NEXT_L that no other follows, and
 * the empty strings of an empty list, for which it goes to its end, are
 * stored one by one. The values past the last name are left in the list.
 * Any other lassign is a call, which finds each variable by its name.
 */
bool dgxt_compile_lassign(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t    n = cmd->nwords - 2, none, end;
    uint8_t     counts[1], slot;
    dgxt_cvar_t v;
    if (!cmd->discard || cmd->nwords < 3 || n > 32 || !dgxt_comp_has_locals(c)) return dgxt_comp_invoke_core(c, cmd);
    for (uint32_t i = 0; i < cmd->nwords; i++)
        if (dgxt_comp_word(c, cmd, i).expand) return dgxt_comp_invoke_core(c, cmd);
    for (uint32_t i = 0; i < n; i++) {
        const char *text;
        size_t      len;
        if (!dgxt_comp_const(c, cmd, 2 + i, &text, &len)) return !dgxt_comp_failed(c) && dgxt_comp_invoke_core(c, cmd);
        if (!dgxt_comp_var_name(c, text, len, dgxt_comp_pos(c, cmd, 2 + i), &v)) return false;
        if (v.form != DGXT_FORM_L) return dgxt_comp_invoke_core(c, cmd);
    }
    /* the firmware keeps the command all the same: a text compiled when the script runs may call it */
    dgxt_comp_by_name(c, "lassign", 7, NULL, 0, dgxt_comp_pos(c, cmd, 0));
    counts[0] = (uint8_t)n;
    if (!dgxt_comp_hidden(c, 2, dgxt_comp_pos(c, cmd, 0), &slot) || !dgxt_comp_push(c, cmd, 1, true) ||
        !dgxt_comp_emit8_8(c, DGXT_I_FOREACH_START_L, 1, slot) || !dgxt_comp_label(c, &none) || !dgxt_comp_label(c, &end) ||
        !dgxt_comp_emit_foreach_l(c, slot, 1, none, counts))
        return false;
    for (uint32_t turn = 0; turn < 2; turn++) {
        /* after a turn of the loop, then for an empty list */
        for (uint32_t i = 0; i < n; i++) {
            const char *text;
            size_t      len;
            if (!dgxt_comp_const(c, cmd, 2 + i, &text, &len) || !dgxt_comp_var_name(c, text, len, dgxt_comp_pos(c, cmd, 2 + i), &v) ||
                (turn && !dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY)) || !dgxt_comp_store_void(c, &v))
                return false;
        }
        if (!turn && (!dgxt_comp_jump(c, DGXT_I_JUMP, end) || !dgxt_comp_bind(c, none))) return false;
    }
    if (!dgxt_comp_bind(c, end) || !dgxt_comp_emit8_8(c, DGXT_I_FOREACH_END_L, 1, slot)) return false;
    dgxt_comp_hidden_end(c, slot);
    return true;
}

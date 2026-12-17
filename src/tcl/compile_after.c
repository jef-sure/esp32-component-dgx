/*
 * compile_after.c
 *
 *  Compiling after: after ms script, with ms written as an integer and the
 *  words of the script written as they are, has its script compiled with
 *  the module, into a block of its own that the command gets as a word,
 *  with the text of the script, and runs later as a context at the global
 *  level. after ms and after next ms, with ms written as an integer, pause
 *  by an instruction of their own, PAUSE, which reads no word when it runs.
 *  Every other form is left to the command, which reads its words when it
 *  runs: after cancel, a time made at run time, a first word made at run
 *  time, and a script with a substitution, which it runs as one command
 *  when it is a list.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl_priv.h"

/* word i of a call written as it is and read as an integer, as the command reads it when it runs */
static bool literal_int(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, int32_t *v)
{
    const char *text;
    size_t      len;
    dgxt_num_t  num;
    if (!dgxt_comp_const(c, cmd, i, &text, &len) || dgxt_num_parse(text, len, &num) != DGXT_NUM_INT) return false;
    *v = num.i;
    return true;
}

/* whether word 1 is next, or a prefix of it, written as it is */
static bool next_written(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *text;
    size_t      len;
    return dgxt_comp_const(c, cmd, 1, &text, &len) && dgxt_lookup_prefix(dgxt_after_subs, text, len) == DGXT_AFTER_NEXT;
}

bool dgxt_compile_after(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *text;
    size_t      len;
    dgxt_num_t  num;
    int32_t     ms;
    /* a pause, its result pushed unless it is not used */
    uint8_t flags = cmd->discard ? DGXT_PAUSE_VOID : 0;
    if (cmd->nwords == 2 && literal_int(c, cmd, 1, &ms)) return dgxt_comp_emit8_32(c, DGXT_I_PAUSE, flags, ms);
    if (cmd->nwords == 3 && next_written(c, cmd) && literal_int(c, cmd, 2, &ms))
        return dgxt_comp_emit8_32(c, DGXT_I_PAUSE, flags | DGXT_PAUSE_NEXT, ms);
    if (dgxt_comp_failed(c)) return false;
    bool compiled = cmd->nwords >= 3 && dgxt_comp_const(c, cmd, 1, &text, &len) && dgxt_num_parse(text, len, &num) == DGXT_NUM_INT;
    for (uint32_t i = 2; compiled && i < cmd->nwords; i++)
        compiled = dgxt_comp_const(c, cmd, i, &text, &len);
    if (dgxt_comp_failed(c)) return false;
    if (!compiled) {
        /* a script made at run time names its command then; after cancel and after info run none, nor after next ms */
        int sub = cmd->nwords >= 3 && dgxt_comp_const(c, cmd, 1, &text, &len) ? dgxt_lookup_prefix(dgxt_after_subs, text, len) : -1;
        if (dgxt_comp_failed(c)) return false;
        bool pause = sub == DGXT_AFTER_NEXT && cmd->nwords == 3;
        if (cmd->nwords >= 3 && sub != DGXT_AFTER_CANCEL && sub != DGXT_AFTER_INFO && !pause)
            dgxt_comp_by_name(c, NULL, 0, NULL, 0, dgxt_comp_pos(c, cmd, 2));
        return dgxt_comp_invoke_core(c, cmd);
    }
    return dgxt_comp_push(c, cmd, 1, false) && dgxt_comp_script_block(c, cmd, 2, cmd->nwords) &&
           dgxt_comp_emit8_8(c, DGXT_I_INVOKE_CORE, DGXT_CORE_AFTER, 3);
}

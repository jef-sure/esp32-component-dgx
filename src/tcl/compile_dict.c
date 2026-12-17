/*
 * compile_dict.c
 *
 *  Compiling dict for, the one subcommand of dict that takes a script: the
 *  body is compiled in place, as foreach's is, and runs in the variables of
 *  the caller with break and continue. The other subcommands run as calls
 *  (cmd_dict.c).
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/*
 * The body of the loop: break goes to brk, continue to cont, its result is
 * dropped. With no procedure, or with a body that is no plain text, Tcl
 * runs dict for uncompiled, and an error that leaves the body says so,
 * then is at the loop's own instruction.
 */
static bool loop_body(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint32_t brk, uint32_t cont)
{
    uint32_t depth = dgxt_comp_depth(c);
    if (!dgxt_comp_loop_begin(c, brk, cont)) return false;
    uint32_t start = dgxt_comp_here(c);
    bool     unc   = dgxt_comp_no_proc(c) || !dgxt_comp_simple(c, cmd, i);
    uint64_t body  = unc ? dgxt_comp_body_enter(c, cmd, i, DGXT_INFO_DICT_FOR) : 0;
    bool     ok    = unc ? dgxt_comp_script_late(c, cmd, i, "body", true) : dgxt_comp_script(c, cmd, i, "body", true);
    if (unc) dgxt_comp_body_leave(c, body);
    if (!ok) return false;
    uint32_t end = dgxt_comp_here(c);
    dgxt_comp_construct_end(c);
    return dgxt_comp_range(c, DGXT_RANGE_LOOP, start, end, brk, cont, depth) &&
           (!unc || dgxt_comp_info_range(c, start, end, cont, depth, dgxt_comp_pos(c, cmd, i), DGXT_INFO_DICT_FOR));
}

/*
 * dict for {keyVar valueVar} dictionary script: the dictionary is turned
 * into the list of its keys and values, which a foreach with two variables
 * goes over, so the loop is foreach's: the list and the count of turns stay
 * on the stack, or in a procedure in locals of their own, and each turn
 * stores the two values FOREACH_NEXT pushes. A dictionary written in the
 * script with no key twice is that list already, a list of the module,
 * which a light context keeps when it pauses in the loop.
 */
static bool compile_for(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *text;
    size_t      len;
    uint32_t    vars, pos = dgxt_comp_pos(c, cmd, 2);
    if (cmd->nwords != 5)
        return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0), "wrong # args: should be \"dict for {keyVarName valueVarName} dictionary script\"", NULL);
    if (!dgxt_comp_const(c, cmd, 2, &text, &len))
        return !dgxt_comp_failed(c) && dgxt_comp_fail(c, pos, "the variables of \"dict for\" must be in braces or have no substitution", NULL);
    if (!dgxt_comp_split(c, text, len, pos, &vars)) return false;
    if (dgxt_comp_split_count(c, vars) != 2) return dgxt_comp_fail(c, pos, "must have exactly two variable names", NULL);

    uint32_t    next, end, pairs = UINT32_MAX;
    uint8_t     counts[1] = {2}, slot = 0;
    bool        hidden = dgxt_comp_has_locals(c);
    const char *dict;
    size_t      dlen;
    if (dgxt_comp_const(c, cmd, 3, &dict, &dlen) ? !dgxt_comp_dict_const(c, dict, dlen, &pairs) : dgxt_comp_failed(c)) return false;
    if (hidden && !dgxt_comp_hidden(c, 2, dgxt_comp_pos(c, cmd, 0), &slot)) return false;
    if (!(pairs != UINT32_MAX ? dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, (uint16_t)pairs)
                              : dgxt_comp_push(c, cmd, 3, false) && dgxt_comp_emit8_8(c, DGXT_I_INVOKE_CORE, DGXT_CORE_DICT_PAIRS, 1)) ||
        !(hidden ? dgxt_comp_emit8_8(c, DGXT_I_FOREACH_START_L, 1, slot) : dgxt_comp_emit8(c, DGXT_I_FOREACH_START, 1)) ||
        !dgxt_comp_label(c, &next) || !dgxt_comp_label(c, &end) || !dgxt_comp_bind(c, next) ||
        !(hidden ? dgxt_comp_emit_foreach_l(c, slot, 1, end, counts) : dgxt_comp_emit_foreach(c, 1, end, counts)))
        return false;
    for (uint32_t k = 0; k < 2; k++) {
        size_t      nlen;
        const char *name = dgxt_comp_split_item(c, vars, k, &nlen);
        dgxt_cvar_t v;
        if (!dgxt_comp_var_name(c, name, nlen, pos, &v)) return false;
        if (v.index != UINT32_MAX && (!dgxt_comp_var_push(c, &v) || !dgxt_comp_emit(c, DGXT_I_SWAP))) return false;
        if (!dgxt_comp_store_void(c, &v)) return false;
    }
    if (!loop_body(c, cmd, 4, end, next) || !dgxt_comp_jump(c, DGXT_I_JUMP, next) || !dgxt_comp_bind(c, end)) return false;
    if (hidden) {
        if (!dgxt_comp_emit8_8(c, DGXT_I_FOREACH_END_L, 1, slot)) return false;
        dgxt_comp_hidden_end(c, slot);
    }
    return (hidden || dgxt_comp_popn(c, 2)) && (cmd->discard || dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY));
}

/* the subcommands of dict as Tcl 8.6 has them, for the beginnings of their names; those this Tcl does not have */
static const char *const dict_subs[] = {"append", "create", "exists",  "filter", "for",  "get",   "incr",   "info",   "keys", "lappend", "map",
                                        "merge",  "remove", "replace", "set",    "size", "unset", "update", "values", "with", NULL};
#define DICT_NOT_HERE (1u << 3 | 1u << 7 | 1u << 10 | 1u << 17 | 1u << 19) /* filter info map update with */

/*
 * dict subcommand ...: for is compiled, the others run as calls; for also by
 * a beginning, fo, as Tcl reads it. A subcommand of Tcl 8.6 this Tcl does
 * not have, written as it is, is an error of the build. With the compiler
 * on the chip, dict for with its variables or its body from a substitution,
 * and dict with a subcommand from one, which may be for, are compiled when
 * they run.
 */
bool dgxt_compile_dict(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *sub;
    size_t      len;
    if (cmd->nwords >= 2 && dgxt_comp_const(c, cmd, 1, &sub, &len)) {
        int which = dgxt_lookup_prefix(dict_subs, sub, len);
        if (which >= 0 && (DICT_NOT_HERE >> which & 1))
            return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0), "dict ", dict_subs[which], " is not supported", NULL);
        if (len >= 2 && len <= 3 && !memcmp(sub, "for", len)) {
            if (dgxt_comp_dynamic(c) && cmd->nwords == 5 && (!dgxt_comp_compilable(c, cmd, 2) || !dgxt_comp_compilable(c, cmd, 4)))
                return dgxt_comp_invoke_dyn(c, cmd);
            return compile_for(c, cmd);
        }
    } else if (!dgxt_comp_failed(c) && cmd->nwords >= 2 && dgxt_comp_dynamic(c)) return dgxt_comp_invoke_dyn(c, cmd);
    return !dgxt_comp_failed(c) && dgxt_comp_invoke_core(c, cmd);
}

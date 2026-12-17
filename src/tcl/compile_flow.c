/*
 * compile_flow.c
 *
 *  Compiling the core commands of flow, procedures and errors: expr, if,
 *  while, for, foreach, break, continue, proc, return, catch. Conditions
 *  and bodies are compiled in place, loops and catches with exception
 *  ranges, so a script runs without recursion in C.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/*
 * The code from start on is that of a condition or an expression Tcl
 * evaluates when its command runs, word i: an error that leaves it is then
 * at the command, at the label own of an instruction of its own.
 */
static bool late_range(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint32_t start, uint32_t depth, uint32_t own)
{
    return dgxt_comp_info_range(c, start, dgxt_comp_here(c), own, depth, dgxt_comp_pos(c, cmd, i), DGXT_INFO_LATE);
}

/*
 * expr: one word of plain text Tcl compiles in place; any other, and
 * several words, it evaluates when expr runs. An error of a command such
 * an expression calls is then at expr, which only an expression that calls
 * one needs the range for: an error of its own is at expr already.
 */
bool dgxt_compile_expr(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t depth = dgxt_comp_depth(c), start = dgxt_comp_here(c), cmds = dgxt_comp_commands(c), own;
    if (!dgxt_comp_expr(c, cmd, 1, cmd->nwords, "expression")) return false;
    if (dgxt_comp_commands(c) == cmds || (cmd->nwords == 2 && dgxt_comp_simple(c, cmd, 1))) return true;
    uint32_t end = dgxt_comp_here(c);
    return dgxt_comp_own(c, &own) && dgxt_comp_info_range(c, start, end, own, depth, dgxt_comp_pos(c, cmd, 1), DGXT_INFO_LATE);
}

/* wrong # args of if, which names the word after which something is missing */
static bool if_missing(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t after, bool expression)
{
    const char *text;
    if (!dgxt_comp_quote(c, cmd, after, &text)) return false;
    return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, after),
                          expression ? "wrong # args: no expression after \"" : "wrong # args: no script following \"", text, "\" argument", NULL);
}

/* a body of if, word i: one of an if that Tcl runs uncompiled is a script it evaluates then, at the label own when an error leaves it */
static bool if_body(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, bool late, uint32_t own)
{
    if (!late) return dgxt_comp_script(c, cmd, i, "body", cmd->discard);
    uint32_t depth = dgxt_comp_depth(c), start = dgxt_comp_here(c);
    return dgxt_comp_script_late(c, cmd, i, "body", cmd->discard) && late_range(c, cmd, i, start, depth, own);
}

/*
 * if expr1 ?then? body1 elseif expr2 ?then? body2 ... ?else? ?bodyN?: each
 * condition jumps past its body when false; the bodies join at the end.
 * With no else and no result wanted, the last condition jumps to the end.
 * With a word that is no plain text Tcl runs if uncompiled: its conditions
 * and its bodies are then evaluated when it runs (DGXT_INFO_LATE).
 */
bool dgxt_compile_if(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t n = cmd->nwords, i = 1, end, next, own = DGXT_COMP_NO_LABEL;
    bool     late = !dgxt_comp_all_simple(c, cmd, 1, n);
    if ((late && !dgxt_comp_own(c, &own)) || !dgxt_comp_label(c, &end)) return false;
    for (;;) {
        if (i >= n) return if_missing(c, cmd, i - 1, true);
        uint32_t cond = i++;
        if (i < n && dgxt_comp_is(c, cmd, i, "then")) i++;
        if (i >= n) return if_missing(c, cmd, i - 1, false);
        bool last = cmd->discard && i + 1 >= n;
        if (last) next = end;
        else if (!dgxt_comp_label(c, &next)) return false;
        uint32_t depth = dgxt_comp_depth(c), start = dgxt_comp_here(c);
        if (!dgxt_comp_cond(c, cmd, cond, "condition", DGXT_I_JUMP_FALSE, next) || (late && !late_range(c, cmd, cond, start, depth, own)) ||
            !if_body(c, cmd, i++, late, own))
            return false;
        if (last) break;
        if (!dgxt_comp_jump(c, DGXT_I_JUMP, end) || !dgxt_comp_bind(c, next)) return false;
        if (i >= n) {
            if (!dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY)) return false;
            break;
        }
        if (dgxt_comp_is(c, cmd, i, "elseif")) {
            i++;
            continue;
        }
        if (dgxt_comp_is(c, cmd, i, "else")) {
            i++;
            if (i >= n) return if_missing(c, cmd, i - 1, false);
        }
        if (i + 1 < n)
            return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, i + 1), "wrong # args: extra words after \"else\" clause in \"if\" command", NULL);
        if (!if_body(c, cmd, i, late, own)) return false;
        break;
    }
    return dgxt_comp_bind(c, end);
}

/*
 * The script of a command that Tcl would run uncompiled, not in a
 * procedure: info, unless DGXT_COMP_NO_LABEL, is a label of an instruction
 * of the command outside the script, where an error that leaves the script
 * is then, after the line Tcl adds for it (DGXT_RANGE_INFO, code.h).
 */
typedef struct
{
    uint32_t    at;
    dgxt_info_t what;
} uncompiled_t;

static const uncompiled_t compiled = {DGXT_COMP_NO_LABEL, DGXT_INFO_COUNT};

/* the range of the script compiled from start to end, word i of the command, as unc says */
static bool info_range(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint32_t start, uint32_t end, uint32_t depth, const uncompiled_t *unc)
{
    return unc->what == DGXT_INFO_COUNT || dgxt_comp_info_range(c, start, end, unc->at, depth, dgxt_comp_pos(c, cmd, i), unc->what);
}

/*
 * A body run by a loop: break goes to brk, continue to cont, which is
 * DGXT_COMP_NO_LABEL where continue is not taken; its result is not kept,
 * or, when collect is set, added to the list that lies collect places
 * under the top once the result is taken off.
 */
static bool loop_body_value(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, uint32_t brk, uint32_t cont, int collect, int value,
                            const uncompiled_t *unc)
{
    uint32_t depth = dgxt_comp_depth(c);
    if (!dgxt_comp_loop_begin(c, brk, cont)) return false;
    uint32_t start = dgxt_comp_here(c);
    uint64_t body  = unc->at != DGXT_COMP_NO_LABEL ? dgxt_comp_body_enter(c, cmd, i, (uint8_t)unc->what) : 0;
    bool     ok    = value >= 0                   ? dgxt_comp_eval_value(c, (uint32_t)value, collect < 0)
                   : unc->what != DGXT_INFO_COUNT ? dgxt_comp_script_late(c, cmd, i, what, collect < 0)
                                                  : dgxt_comp_script(c, cmd, i, what, collect < 0);
    if (unc->at != DGXT_COMP_NO_LABEL) dgxt_comp_body_leave(c, body);
    if (!ok || (collect >= 0 && !dgxt_comp_emit8(c, DGXT_I_LIST_ADD, (uint8_t)collect))) return false;
    uint32_t end = dgxt_comp_here(c);
    dgxt_comp_construct_end(c);
    return dgxt_comp_range(c, DGXT_RANGE_LOOP, start, end, brk, cont, depth) && info_range(c, cmd, i, start, end, depth, unc);
}

static bool loop_body(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, uint32_t brk, uint32_t cont, const uncompiled_t *unc)
{
    return loop_body_value(c, cmd, i, what, brk, cont, -1, -1, unc);
}

/* a script of a loop that Tcl runs uncompiled, which says so of an error that leaves it */
static uncompiled_t uncompiled(bool is, uint32_t at, dgxt_info_t what)
{
    return is ? (uncompiled_t){at, what} : compiled;
}

/* the condition of a loop, word i, which jumps to body when true: that of a loop Tcl runs uncompiled is evaluated when the loop runs */
static bool loop_cond(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint32_t body, bool late, uint32_t own)
{
    uint32_t depth = dgxt_comp_depth(c), start = dgxt_comp_here(c);
    return dgxt_comp_cond(c, cmd, i, "condition", DGXT_I_JUMP_TRUE, body) && (!late || late_range(c, cmd, i, start, depth, own));
}

/*
 * while test command: the test after the body, entered by a jump. Tcl runs
 * it uncompiled at the top level of a file, and anywhere when one of the
 * two words is no plain text.
 */
bool dgxt_compile_while(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t body, test, end, own;
    if (!dgxt_comp_label(c, &body) || !dgxt_comp_label(c, &test) || !dgxt_comp_label(c, &end) || !dgxt_comp_label(c, &own)) return false;
    bool         late = !dgxt_comp_all_simple(c, cmd, 1, 3);
    uncompiled_t unc  = uncompiled(late || dgxt_comp_direct(c), own, DGXT_INFO_WHILE);
    return dgxt_comp_bind(c, own) && dgxt_comp_jump(c, DGXT_I_JUMP, test) && dgxt_comp_bind(c, body) &&
           loop_body(c, cmd, 2, "body", end, test, &unc) && dgxt_comp_bind(c, test) && loop_cond(c, cmd, 1, body, late, own) &&
           dgxt_comp_bind(c, end) && (cmd->discard || dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY));
}

/*
 * for start test next command: break in next ends the loop, continue in
 * next is not taken, as in Tcl. Tcl runs it uncompiled at the top level of
 * a file, and anywhere when test, next or command is no plain text; a
 * start that is none it evaluates when the loop runs, the loop compiled.
 */
bool dgxt_compile_for(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t body, next, test, end, own;
    if (!dgxt_comp_label(c, &body) || !dgxt_comp_label(c, &next) || !dgxt_comp_label(c, &test) || !dgxt_comp_label(c, &end) ||
        !dgxt_comp_label(c, &own))
        return false;
    bool         late = !dgxt_comp_all_simple(c, cmd, 2, 5), unc = late || dgxt_comp_direct(c);
    uncompiled_t unc_start = uncompiled(unc, own, DGXT_INFO_FOR_START), unc_body = uncompiled(unc, own, DGXT_INFO_FOR),
                 unc_next = uncompiled(unc, own, DGXT_INFO_FOR_NEXT);
    if (!unc && !dgxt_comp_simple(c, cmd, 1)) unc_start = (uncompiled_t){own, DGXT_INFO_LATE};
    uint32_t depth = dgxt_comp_depth(c), start = dgxt_comp_here(c);
    if (!(unc_start.what == DGXT_INFO_COUNT ? dgxt_comp_script(c, cmd, 1, "start", true) : dgxt_comp_script_late(c, cmd, 1, "start", true)) ||
        !info_range(c, cmd, 1, start, dgxt_comp_here(c), depth, &unc_start))
        return false;
    return dgxt_comp_bind(c, own) && dgxt_comp_jump(c, DGXT_I_JUMP, test) && dgxt_comp_bind(c, body) &&
           loop_body(c, cmd, 4, "body", end, next, &unc_body) && dgxt_comp_bind(c, next) &&
           loop_body(c, cmd, 3, "next", end, DGXT_COMP_NO_LABEL, &unc_next) && dgxt_comp_bind(c, test) && loop_cond(c, cmd, 2, body, late, own) &&
           dgxt_comp_bind(c, end) && (cmd->discard || dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY));
}

/* the variable list j of foreach, which must be constant */
static bool varlist(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t j, uint32_t *vars)
{
    const char *text;
    size_t      len;
    uint32_t    w = 1 + 2 * j, pos = dgxt_comp_pos(c, cmd, w);
    if (!dgxt_comp_const(c, cmd, w, &text, &len))
        return !dgxt_comp_failed(c) && dgxt_comp_fail(c, pos, "varList of \"", dgxt_core[cmd->core].name, "\" must be in braces or have no substitution", NULL);
    return dgxt_comp_split(c, text, len, pos, vars);
}

/*
 * FOREACH_NEXT, or FOREACH_NEXT_L of the locals from slot on unless slot
 * is NONE8, with the count of variables of each list. Its array lives
 * only while this runs, never while the body is compiled, so nested
 * loops do not pile it up on the stack of C.
 */
#define NONE8 0x100u

static __attribute__((noinline)) bool foreach_next(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t nlists, uint32_t end, uint32_t slot)
{
    uint8_t counts[255];
    for (uint32_t j = 0; j < nlists; j++) {
        uint32_t vars;
        if (!varlist(c, cmd, j, &vars)) return false;
        counts[j] = (uint8_t)dgxt_comp_split_count(c, vars);
    }
    if (slot != NONE8) return dgxt_comp_emit_foreach_l(c, (uint8_t)slot, (uint8_t)nlists, end, counts);
    return dgxt_comp_emit_foreach(c, (uint8_t)nlists, end, counts);
}

/*
 * foreach varList list ?varList list ...? command: the lists stay on the
 * stack with the count of turns over them; each turn stores the values
 * FOREACH_NEXT pushes into the variables, the first variable first. In a
 * procedure the lists and the count lie in locals of their own instead,
 * which FOREACH_END_L empties where the loop ends, so nothing of the loop
 * is on the stack while its body runs. With collect, as lmap does, an
 * empty list lies under all of that and each body adds its result to it;
 * it is what the command leaves, break included. A body from a
 * substitution, which opts.dynamic allows, lies under the lists, and each
 * turn runs its text as eval does.
 */
bool dgxt_comp_foreach(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, bool collect)
{
    uint32_t    n = cmd->nwords;
    const char *name = dgxt_core[cmd->core].name;
    if ((n - 1) % 2 == 0) return dgxt_comp_wrong_args(c, cmd);
    uint32_t nlists = (n - 2) / 2;
    /* LIST_ADD reaches 255 places down */
    if (nlists > (collect ? 200 : 255)) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0), "too many lists in ", name, collect ? " (more than 200)" : " (more than 255)", NULL);

    /* the variable lists, checked first; parsed once, they are found again by their text */
    for (uint32_t j = 0; j < nlists; j++) {
        uint32_t vars, count;
        if (!varlist(c, cmd, j, &vars)) return false;
        count = dgxt_comp_split_count(c, vars);
        if (!count) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 1 + 2 * j), name, " varlist is empty", NULL);
        if (count > 255) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 1 + 2 * j), "too many variables in a ", name, " varlist (more than 255)", NULL);
    }

    uint32_t next, end, slot = NONE8;
    bool     value = dgxt_comp_dynamic(c) && !dgxt_comp_compilable(c, cmd, n - 1);
    uint8_t  first;
    if (dgxt_comp_has_locals(c)) {
        if (!dgxt_comp_hidden(c, nlists + 1, dgxt_comp_pos(c, cmd, 0), &first)) return false;
        slot = first;
    }
    /* the state of the loop on the stack, above what lies under the body: the count and the lists, unless in locals */
    uint32_t state = slot == NONE8 ? nlists + 1 : 0;
    if (collect && !dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY)) return false;
    if (value && !dgxt_comp_push(c, cmd, n - 1, false)) return false;
    for (uint32_t j = 0; j < nlists; j++)
        if (!dgxt_comp_push(c, cmd, 2 + 2 * j, true)) return false;
    if (!(slot == NONE8 ? dgxt_comp_emit8(c, DGXT_I_FOREACH_START, (uint8_t)nlists)
                        : dgxt_comp_emit8_8(c, DGXT_I_FOREACH_START_L, (uint8_t)nlists, (uint8_t)slot)) ||
        !dgxt_comp_label(c, &next) || !dgxt_comp_label(c, &end) || !dgxt_comp_bind(c, next) || !foreach_next(c, cmd, nlists, end, slot))
        return false;
    for (uint32_t j = 0; j < nlists; j++) {
        uint32_t vars;
        if (!varlist(c, cmd, j, &vars)) return false;
        for (uint32_t k = 0; k < dgxt_comp_split_count(c, vars); k++) {
            size_t      len;
            const char *name = dgxt_comp_split_item(c, vars, k, &len);
            dgxt_cvar_t v;
            if (!dgxt_comp_var_name(c, name, len, dgxt_comp_pos(c, cmd, 1 + 2 * j), &v)) return false;
            if (v.index != UINT32_MAX && (!dgxt_comp_var_push(c, &v) || !dgxt_comp_emit(c, DGXT_I_SWAP))) return false;
            if (!dgxt_comp_store_void(c, &v)) return false;
        }
    }
    /*
     * With no procedure Tcl runs foreach and lmap uncompiled, and so with a
     * body that is no plain text, or one from a substitution, which an
     * error leaves with the line of the body and then is at the command,
     * as it is when it runs (vm.c).
     */
    bool         late = dgxt_comp_no_proc(c) || !dgxt_comp_simple(c, cmd, n - 1);
    uncompiled_t unc  = value ? (uncompiled_t){DGXT_COMP_NO_LABEL, collect ? DGXT_INFO_LMAP_TEXT : DGXT_INFO_FOREACH_TEXT}
                      : late  ? (uncompiled_t){next, collect ? DGXT_INFO_LMAP : DGXT_INFO_FOREACH}
                              : compiled;
    if (!loop_body_value(c, cmd, n - 1, "body", end, next, collect ? (int)(state + value) : -1, value ? (int)state : -1, &unc) ||
        !dgxt_comp_jump(c, DGXT_I_JUMP, next) || !dgxt_comp_bind(c, end))
        return false;
    if (slot != NONE8) {
        if (!dgxt_comp_emit8_8(c, DGXT_I_FOREACH_END_L, (uint8_t)nlists, (uint8_t)slot)) return false;
        dgxt_comp_hidden_end(c, (uint8_t)slot);
    }
    return dgxt_comp_popn(c, state + value) && (collect || cmd->discard || dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY));
}

bool dgxt_compile_foreach(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    return dgxt_comp_foreach(c, cmd, false);
}

bool dgxt_compile_break(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    (void)cmd;
    return dgxt_comp_break(c, false);
}

bool dgxt_compile_continue(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    (void)cmd;
    return dgxt_comp_break(c, true);
}

/* proc name args body: the name and the parameters must be constant, the body in braces */
bool dgxt_compile_proc(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *name, *params;
    size_t      len, plen;
    if (!dgxt_comp_const(c, cmd, 1, &name, &len))
        return !dgxt_comp_failed(c) && dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 1), "name of \"proc\" must have no substitution", NULL);
    if (!dgxt_comp_const(c, cmd, 2, &params, &plen))
        return !dgxt_comp_failed(c) &&
               dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 2), "args of \"proc\" must be in braces or have no substitution", NULL);
    return dgxt_comp_proc(c, cmd, name, len, params, plen, 3);
}

/* return ?result?; with options it runs as a command */
bool dgxt_compile_return(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    if (cmd->nwords > 2) return dgxt_comp_invoke_core(c, cmd);
    bool ok = cmd->nwords == 2 ? dgxt_comp_push(c, cmd, 1, false) : dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
    return ok && dgxt_comp_return(c);
}

/*
 * Stores the top into variable v, the top then dropped. Its name or field,
 * if it has one, was pushed before: it lies `at` places under the top.
 */
static bool store_top(dgxt_comp_t *c, const dgxt_cvar_t *v, uint32_t at)
{
    if (dgxt_cvar_named(v) && (!dgxt_comp_emit8(c, DGXT_I_PICK, (uint8_t)at) || !dgxt_comp_emit(c, DGXT_I_SWAP))) return false;
    return dgxt_comp_store_void(c, v);
}

/*
 * catch script ?resultVarName? ?optionVarName?: the words of the variables
 * are evaluated first, as Tcl substitutes all the words of a command before
 * it runs; then the script runs in a catch range. Ending normally it leaves
 * code 0 under its result; an exception arrives at the handler with its
 * code under its result, as the range puts them. Both then store the result
 * and the options, and leave the code, the names pushed dropped from under
 * it.
 */
bool dgxt_compile_catch(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    dgxt_cvar_t res, opt;
    bool        has_res = cmd->nwords >= 3, has_opt = cmd->nwords >= 4;
    if ((has_res && !dgxt_comp_var(c, cmd, 2, &res)) || (has_opt && !dgxt_comp_var(c, cmd, 3, &opt))) return false;
    uint32_t named = (has_res && dgxt_cvar_named(&res)) + (has_opt && dgxt_cvar_named(&opt));

    uint32_t handler, depth = dgxt_comp_depth(c);
    if (!dgxt_comp_label(c, &handler) || !dgxt_comp_catch_begin(c)) return false;
    uint32_t start = dgxt_comp_here(c);
    /*
     * With a variable and no procedure Tcl runs catch uncompiled, which adds nothing. Compiled, a script that is no
     * plain text is evaluated when catch runs: its error is then at catch, inside the range.
     */
    if (!(has_res && dgxt_comp_no_proc(c) ? dgxt_comp_script(c, cmd, 1, "script", false) : dgxt_comp_script_word(c, cmd, 1, "script", false)))
        return false;
    uint32_t end = dgxt_comp_here(c);
    dgxt_comp_construct_end(c);
    if (!dgxt_comp_emit8(c, DGXT_I_PUSH_INT, 0) || !dgxt_comp_emit(c, DGXT_I_SWAP) || !dgxt_comp_bind(c, handler) ||
        !dgxt_comp_catch_range(c, start, end, handler, depth, dgxt_comp_pos(c, cmd, 1), DGXT_LINES_CATCH))
        return false;

    /* the stack: names pushed, the code, the result */
    if (!has_res) return dgxt_comp_pop(c);
    if (!store_top(c, &res, 2 + (has_opt && dgxt_cvar_named(&opt)))) return false;
    if (has_opt && (!dgxt_comp_emit(c, DGXT_I_OPTIONS) || !store_top(c, &opt, 2))) return false;
    for (; named; named--)
        if (!dgxt_comp_emit(c, DGXT_I_SWAP) || !dgxt_comp_pop(c)) return false;
    return true;
}

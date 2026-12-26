/*
 * compile_var.c
 *
 *  Compiling the core commands on variables: set, unset, incr, append,
 *  global, upvar, info. The variables of a class in its methods are
 *  compiled in compile.c, which reads the classes before the files.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* set varName ?newValue?: a value stored with its result not used leaves nothing */
bool dgxt_compile_set(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    dgxt_cvar_t v;
    if (!dgxt_comp_var_elem(c, cmd, 1, &v)) return false;
    if (cmd->nwords == 2) return dgxt_comp_var_op(c, &v, DGXT_VAR_LOAD, 0);
    if (!dgxt_comp_push(c, cmd, 2, false)) return false;
    return cmd->discard ? dgxt_comp_store_void(c, &v) : dgxt_comp_var_op(c, &v, DGXT_VAR_STORE, 0);
}

static bool constant(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i)
{
    const char *text;
    size_t      len;
    return dgxt_comp_const(c, cmd, i, &text, &len);
}

/*
 * unset ?-nocomplain? ?--? ?name ...?: -nocomplain only as the first word,
 * -- right after it or first, as Tcl reads them. When a word where an
 * option may stand is known only when it runs, the command runs as written.
 * All the names are evaluated before any variable is unset, as Tcl
 * substitutes all the words of a command first: the names pushed are then
 * taken in turn with PICK.
 */
bool dgxt_compile_unset(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t i = 1, n = cmd->nwords;
    uint8_t  flags = 0;
    if (i < n) {
        if (!constant(c, cmd, i)) return !dgxt_comp_failed(c) && dgxt_comp_invoke_core(c, cmd);
        if (dgxt_comp_is(c, cmd, i, "-nocomplain")) {
            flags = DGXT_UNSET_NOCOMPLAIN;
            i++;
            if (i < n && !constant(c, cmd, i)) return !dgxt_comp_failed(c) && dgxt_comp_invoke_core(c, cmd);
        }
        if (i < n && dgxt_comp_is(c, cmd, i, "--")) i++;
    }
    uint32_t named = 0, first = i;
    for (; i < n; i++) {
        dgxt_cvar_t v;
        if (!dgxt_comp_var_form(c, cmd, i, &v)) return false;
        named += dgxt_cvar_named(&v);
    }
    /* PICK reaches 255 places down */
    if (named > 256) return dgxt_comp_invoke_core(c, cmd);
    for (i = first; i < n; i++) {
        dgxt_cvar_t v;
        if (!dgxt_comp_var(c, cmd, i, &v)) return false;
    }
    for (i = first, n = named; i < cmd->nwords; i++) {
        dgxt_cvar_t v;
        if (!dgxt_comp_var_form(c, cmd, i, &v)) return false;
        if (dgxt_cvar_named(&v) && !dgxt_comp_emit8(c, DGXT_I_PICK, (uint8_t)--n)) return false;
        if (!dgxt_comp_var_op(c, &v, DGXT_VAR_UNSET, flags)) return false;
    }
    return dgxt_comp_popn(c, named) && dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
}

/*
 * incr varName ?increment?: an increment written as an integer outside
 * int32_t is an error now. With its result not used, a local or a global
 * variable takes a small constant increment in the instruction, any other
 * from the stack, and nothing is left.
 */
bool dgxt_compile_incr(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    dgxt_cvar_t v;
    int8_t      k     = 1;
    bool        known = cmd->nwords == 2;
    if (!dgxt_comp_var_elem(c, cmd, 1, &v)) return false;
    bool        plain = cmd->discard && (v.form == DGXT_FORM_L || v.form == DGXT_FORM_G);
    const char *text;
    size_t      len;
    if (!known && dgxt_comp_const(c, cmd, 2, &text, &len)) {
        dgxt_num_t num;
        if (dgxt_num_parse(text, len, &num) == DGXT_NUM_OVERFLOW) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 2), "integer overflow", NULL);
        known = dgxt_comp_small_int(text, len, &k);
    } else if (dgxt_comp_failed(c)) return false;
    /* a variable of the class with its result not used */
    if (v.form == DGXT_CFORM_PARAM && cmd->discard && known) return dgxt_comp_param_incr(c, &v, k);
    if (plain && known)
        return v.form == DGXT_FORM_L ? dgxt_comp_emit8_8(c, DGXT_I_INCR_L_K, (uint8_t)v.operand, (uint8_t)k)
                                     : dgxt_comp_emit16_8(c, DGXT_I_INCR_G_K, v.operand, (uint8_t)k);
    if (!(cmd->nwords == 2 ? dgxt_comp_emit8(c, DGXT_I_PUSH_INT, 1) : dgxt_comp_push(c, cmd, 2, false))) return false;
    if (cmd->discard && v.form == DGXT_CFORM_ELEM) return dgxt_comp_elem(c, &v, DGXT_ELEM_INCR_VOID);
    if (plain)
        return v.form == DGXT_FORM_L ? dgxt_comp_emit8(c, DGXT_I_INCR_L_VOID, (uint8_t)v.operand)
                                     : dgxt_comp_emit16(c, DGXT_I_INCR_G_VOID, v.operand);
    return dgxt_comp_var_op(c, &v, DGXT_VAR_INCR, 0);
}

/* append varName ?value ...?: with no value it reads the variable, as Tcl does */
bool dgxt_compile_append(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    dgxt_cvar_t v;
    /* more values than APPEND counts: the command runs with its words as a list */
    if (cmd->nwords - 2 > DGXT_MAX_WORDS) return dgxt_comp_invoke_core(c, cmd);
    if (!dgxt_comp_var(c, cmd, 1, &v)) return false;
    if (cmd->nwords == 2) return dgxt_comp_var_op(c, &v, DGXT_VAR_LOAD, 0);
    for (uint32_t i = 2; i < cmd->nwords; i++)
        if (!dgxt_comp_push(c, cmd, i, false)) return false;
    return dgxt_comp_var_op(c, &v, DGXT_VAR_APPEND, (uint8_t)(cmd->nwords - 2));
}

/*
 * global ?varName ...?: in a procedure each name becomes a local that is
 * an alias of the global variable; at the global level it does nothing.
 */
bool dgxt_compile_global(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    /* in a frame the compiler does not know, the call makes the locals when it runs, the names written as they are checked here first */
    bool named = dgxt_comp_named_frame(c);
    for (uint32_t i = 1; i < cmd->nwords; i++)
        if (!constant(c, cmd, i)) {
            dgxt_comp_finds_vars(c);
            return !dgxt_comp_failed(c) && dgxt_comp_invoke_core(c, cmd);
        }
    for (uint32_t i = 1; i < cmd->nwords; i++) {
        const char *name;
        size_t      len;
        uint32_t    pos = dgxt_comp_pos(c, cmd, i);
        if (!dgxt_comp_const(c, cmd, i, &name, &len)) return false;
        const char *tail = name;
        size_t      tlen = len;
        if (tlen >= 2 && tail[0] == ':' && tail[1] == ':')
            while (tlen && *tail == ':')
                tail++, tlen--;
        for (size_t k = 0; k + 1 < tlen; k++)
            if (tail[k] == ':' && tail[k + 1] == ':') return dgxt_comp_fail(c, pos, "namespaces are not supported", NULL);
        if (!dgxt_comp_not_member(c, tail, tlen, pos, " and cannot be global")) return false;
        if (named || dgxt_comp_global_level(c)) continue;
        if (tlen >= 2 && tail[tlen - 1] == ')' && memchr(tail, '(', tlen - 1))
            return dgxt_comp_fail(c, pos, "bad variable name \"", name, "\": can't create a scalar variable that looks like an array element", NULL);
        uint8_t  slot;
        uint16_t global;
        if (!dgxt_comp_local(c, tail, tlen, pos, &slot) || !dgxt_comp_name(c, tail, tlen, DGXT_NAME_VARIABLE, &global) ||
            !dgxt_comp_emit8_16(c, DGXT_I_GLOBAL, slot, global))
            return false;
        dgxt_comp_mark_global(c, slot);
    }
    if (named) return dgxt_comp_invoke_core(c, cmd);
    return dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
}

/*
 * info subcommand ?arg ...?: a subcommand written as it is, as any beginning
 * only it has among those of Tcl 8.6, is checked now when it is one of Tcl
 * this interpreter does not have. info exists is compiled; the others run
 * as a call, which checks their words, and gives Tcl's error of a word that
 * is no subcommand.
 */
bool dgxt_compile_info(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *sub;
    size_t      len;
    if (!dgxt_comp_const(c, cmd, 1, &sub, &len)) {
        dgxt_comp_all_names(c);
        return !dgxt_comp_failed(c) && dgxt_comp_invoke_core(c, cmd);
    }
    uint32_t pos   = dgxt_comp_pos(c, cmd, 0);
    int      which = dgxt_lookup_prefix(dgxt_info_subs, sub, len);
    /* the procedures info lists, the names of those it says run, and one it reads of a name made when it runs, are by their names */
    const char *pname;
    size_t      plen;
    if (which == DGXT_INFO_PROCS || which == DGXT_INFO_COMMANDS || which == DGXT_INFO_LEVEL ||
        ((which == DGXT_INFO_ARGS || which == DGXT_INFO_DEFAULT) && cmd->nwords > 2 && !dgxt_comp_const(c, cmd, 2, &pname, &plen)))
        dgxt_comp_all_names(c);
    if (dgxt_comp_failed(c)) return false;
    if (which >= 0 && !dgxt_info_supported(which)) return dgxt_comp_fail(c, pos, "info ", dgxt_info_subs[which], " is not supported", NULL);
    if (which != DGXT_INFO_EXISTS) return dgxt_comp_invoke_core(c, cmd);
    if (cmd->nwords != 3) return dgxt_comp_fail(c, pos, "wrong # args: should be \"info exists varName\"", NULL);
    dgxt_cvar_t v;
    return dgxt_comp_var_exists(c, cmd, 2, &v) && dgxt_comp_var_op(c, &v, DGXT_VAR_EXISTS, 0);
}

/*
 * upvar ?level? otherVar myVar ?otherVar myVar ...?: runs as a call, which
 * finds the variables by their names. In a procedure each myVar written as
 * it is gets its local now, in the order of the words, as Tcl's compiler
 * gives it one, so that the code that uses it reads the local by its slot.
 * One pair of the level above, its myVar such a local, is an instruction.
 */
bool dgxt_compile_upvar(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t n = cmd->nwords;
    /* the other variables of a level known now, here or global: a field of a structure of the program is checked in them */
    const char *level = "";
    size_t      llen  = 0;
    bool        given = (n - 1) % 2, known = !given || dgxt_comp_const(c, cmd, 1, &level, &llen);
    bool        global = given && known && llen == 2 && !memcmp(level, "#0", 2), here = given && known && llen == 1 && level[0] == '0';
    if (dgxt_comp_failed(c)) return false;
    if (!known) dgxt_comp_finds_vars(c);
    bool expanded = false;
    for (uint32_t i = 1; i < n; i++)
        if (dgxt_comp_word(c, cmd, i).expand) global = here = false, expanded = true;
    if (expanded) dgxt_comp_finds_vars(c);
    /* in a method no variable of upvar, at any level, has the name of a variable of its class */
    for (uint32_t i = given ? 2 : 1; !expanded && i < n; i++) {
        const char *name;
        size_t      len;
        if (!dgxt_comp_const(c, cmd, i, &name, &len)) {
            if (dgxt_comp_failed(c)) return false;
            continue;
        }
        if (!dgxt_comp_not_member(c, name, len, dgxt_comp_pos(c, cmd, i),
                                  (i - given) % 2 ? " and cannot be a variable upvar links to" : " and cannot be made a link by upvar"))
            return false;
    }
    for (uint32_t i = given ? 2 : 1; (global || here) && i + 1 < n; i += 2) {
        const char *name;
        size_t      len;
        if (!dgxt_comp_const(c, cmd, i, &name, &len)) {
            if (dgxt_comp_failed(c)) return false;
            continue;
        }
        if (!dgxt_comp_check_var(c, name, len, global, dgxt_comp_pos(c, cmd, i))) return false;
    }
    /* the level above, not given or written as 1, and one pair */
    bool one = !expanded && n == (given ? 4u : 3u) && known && (!given || (llen == 1 && level[0] == '1'));
    if (!dgxt_comp_global_level(c) && !dgxt_comp_named_frame(c))
        for (uint32_t i = (n - 1) % 2 ? 3 : 2; i < n; i += 2) {
            const char *name;
            size_t      len;
            uint8_t     slot;
            if (!dgxt_comp_const(c, cmd, i, &name, &len)) {
                if (dgxt_comp_failed(c)) return false;
                dgxt_comp_finds_vars(c);
                continue;
            }
            bool plain = !(len >= 2 && name[len - 1] == ')' && memchr(name, '(', len - 1));
            for (size_t k = 0; plain && k + 1 < len; k++)
                plain = !(name[k] == ':' && name[k + 1] == ':');
            if (plain && !dgxt_comp_local(c, name, len, dgxt_comp_pos(c, cmd, i), &slot)) return false;
            if (plain && one)
                return dgxt_comp_push(c, cmd, i - 1, false) && dgxt_comp_emit8(c, DGXT_I_UPVAR_L, slot) && dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
        }
    return dgxt_comp_invoke_core(c, cmd);
}

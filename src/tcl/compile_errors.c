/*
 * compile_errors.c
 *
 *  Compiling try. Its body runs in a catch range; TRY_MATCH picks the
 *  handler that takes its exception; a handler and the finally script run
 *  in catch ranges of their own, so that an error in them gets -during;
 *  and RAISE raises the outcome again, as Tcl's try does (code.h). The
 *  handlers are read when the script is compiled, so a bad one is an error
 *  of compiling. throw runs as a call.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

#define NONE UINT32_MAX

typedef enum
{
    H_ON,
    H_TRAP,
    H_FINALLY,
} handler_kind_t;

/*
 * A clause of try, read from its constant words, whose texts the compiler
 * keeps. Clauses are read again where they are needed, not kept in an
 * array: a try of many handlers takes no more of the stack of C, which a
 * try inside another adds to.
 */
typedef struct
{
    uint8_t     kind;    /* handler_kind_t */
    int32_t     code;    /* on: the code; trap: 1 */
    const char *pattern; /* trap: the text of the pattern */
    size_t      plen;
    uint32_t    words; /* the words of its pattern */
    uint32_t    vars;  /* the list of its variables, from dgxt_comp_split() */
    bool        fall;  /* its script is "-": that of the next handler runs */
} clause_t;

static bool not_constant(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what)
{
    return !dgxt_comp_failed(c) && dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, i), what, " of \"try\" must be in braces or have no substitution", NULL);
}

/* a constant word: its text, or the error that it must be one */
static bool word(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, const char **text, size_t *len)
{
    return dgxt_comp_const(c, cmd, i, text, len) || not_constant(c, cmd, i, what);
}

/* on, trap or finally, or a beginning of one, as Tcl takes them */
static bool clause_kind(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, handler_kind_t *kind)
{
    static const char *const names[] = {"on", "trap", "finally"};
    const char              *text;
    size_t                   len;
    if (!word(c, cmd, i, "handler", &text, &len)) return false;
    int found = -1, count = 0;
    for (int k = 0; k < 3; k++) {
        if (strlen(names[k]) == len && !memcmp(names[k], text, len)) {
            found = k, count = 1;
            break;
        }
        if (len < strlen(names[k]) && !memcmp(names[k], text, len)) found = k, count++;
    }
    if (count == 1) {
        *kind = (handler_kind_t)found;
        return true;
    }
    return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, i), count ? "ambiguous" : "bad", " handler type \"", text, "\": must be finally, on, or trap",
                          NULL);
}

/*
 * Reads the clause at word i, checking it as Tcl does; *next is the word
 * after it. The messages are those of Tcl.
 */
static bool clause(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, clause_t *h, uint32_t *next)
{
    uint32_t    n = cmd->nwords, pos = dgxt_comp_pos(c, cmd, i);
    const char *text;
    size_t      len;
    memset(h, 0, sizeof *h);
    handler_kind_t kind = H_ON;
    if (!clause_kind(c, cmd, i, &kind)) return false;
    h->kind = (uint8_t)kind;
    if (kind == H_FINALLY) {
        if (i + 2 < n) return dgxt_comp_fail(c, pos, "finally clause must be last", NULL);
        if (i + 1 == n) return dgxt_comp_fail(c, pos, "wrong # args to finally clause: must be \"... finally script\"", NULL);
        *next = i + 2;
        return true;
    }
    if (i + 4 > n)
        return dgxt_comp_fail(c, pos,
                              kind == H_ON ? "wrong # args to on clause: must be \"... on code variableList script\""
                                           : "wrong # args to trap clause: must be \"... trap pattern variableList script\"",
                              NULL);
    if (kind == H_ON) {
        if (!word(c, cmd, i + 1, "code", &text, &len)) return false;
        if (!dgxt_completion_code(text, len, &h->code))
            return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, i + 1), "bad completion code \"", text, DGXT_BAD_CODE_TEXT, NULL);
    } else {
        uint32_t k;
        h->code = DGX_TCL_ERROR;
        if (!word(c, cmd, i + 1, "pattern", &h->pattern, &h->plen) || !dgxt_comp_list_const(c, h->pattern, h->plen, &k)) return false;
        if (k == NONE) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, i + 1), "bad prefix '", h->pattern, "': must be a list", NULL);
        uint32_t list;
        if (!dgxt_comp_split(c, h->pattern, h->plen, dgxt_comp_pos(c, cmd, i + 1), &list)) return false;
        h->words = dgxt_comp_split_count(c, list);
    }
    if (!word(c, cmd, i + 2, "variableList", &text, &len) || !dgxt_comp_split(c, text, len, dgxt_comp_pos(c, cmd, i + 2), &h->vars)) return false;
    h->fall = dgxt_comp_is(c, cmd, i + 3, "-");
    *next   = i + 4;
    return true;
}

/* a variable that Tcl's compiled try can set, a local by a simple name: no namespace, no element */
static bool simple_name(const char *name, size_t len)
{
    for (size_t i = 0; i + 1 < len; i++)
        if (name[i] == ':' && name[i + 1] == ':') return false;
    return !(len >= 2 && name[len - 1] == ')' && memchr(name, '(', len - 1));
}

/*
 * The clauses checked, in the order Tcl checks them, before any code is
 * made: *finally is the word of the finally script or 0; *uncompiled tells
 * that Tcl would run this try uncompiled (DGXT_RANGE_INFO, code.h): at the
 * top level of a file, with no procedure when it has a handler, and
 * anywhere with a handler of more than two variables, or of one that is no
 * simple name, or a trap of an empty pattern, which Tcl does not compile,
 * nor a try with a word after its body that is no plain text.
 */
static bool check(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t *finally, bool *uncompiled)
{
    clause_t h;
    bool     handlers = false, last_falls = false;
    *finally    = 0;
    *uncompiled = dgxt_comp_direct(c) || !dgxt_comp_all_simple(c, cmd, 2, cmd->nwords);
    for (uint32_t i = 2, next; i < cmd->nwords; i = next) {
        if (!clause(c, cmd, i, &h, &next)) return false;
        if (h.kind == H_FINALLY) {
            *finally = i + 1;
            continue;
        }
        handlers       = true;
        last_falls     = h.fall;
        uint32_t nvars = dgxt_comp_split_count(c, h.vars);
        if (nvars > 2 || (h.kind == H_TRAP && !h.words)) *uncompiled = true;
        for (uint32_t k = 0; k < nvars && k < 2; k++) {
            size_t      len;
            const char *name = dgxt_comp_split_item(c, h.vars, k, &len);
            if (!simple_name(name, len)) *uncompiled = true;
        }
    }
    if (last_falls) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0), "last non-finally clause must not have a body of \"-\"", NULL);
    if (handlers && dgxt_comp_no_proc(c)) *uncompiled = true;
    return true;
}

/*
 * Stores the value lying `at` places under the top into variable `name`,
 * leaving the stack as it was: a field is pushed first, then the value.
 */
static bool store_from(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, uint32_t at)
{
    dgxt_cvar_t v;
    if (!dgxt_comp_var_name(c, name, len, pos, &v) || !dgxt_comp_var_push(c, &v)) return false;
    if (v.index != UINT32_MAX) at++;
    return dgxt_comp_emit8(c, DGXT_I_PICK, (uint8_t)at) && dgxt_comp_store_void(c, &v);
}

/* the variables of a handler, on the outcome r o p: the result and the options; those past the second are left alone, as Tcl does */
static bool store_vars(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const clause_t *h)
{
    uint32_t nvars = dgxt_comp_split_count(c, h->vars), pos = dgxt_comp_pos(c, cmd, i + 2);
    for (uint32_t k = 0; k < nvars && k < 2; k++) {
        size_t      len;
        const char *name = dgxt_comp_split_item(c, h->vars, k, &len);
        if (!store_from(c, name, len, pos, k ? 1 : 2)) return false;
    }
    return true;
}

/* how the lines of a script of try count: from itself when Tcl runs try uncompiled, else as those around it */
static dgxt_lines_t lines_of(bool uncompiled)
{
    return uncompiled ? DGXT_LINES_OWN : DGXT_LINES_AROUND;
}

/*
 * A script of try in a catch range of depth `depth`, going to `handler` on
 * an exception, the range starting at `from`, before the script when code
 * comes first that the range is to hold; with uncompiled, an error that
 * leaves the script gets the line Tcl adds for it, `info`. The body of a
 * try Tcl compiles may be no plain text, a script it evaluates when try
 * runs (dgxt_comp_script_word()).
 */
static bool guarded(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, uint32_t from, uint32_t handler, uint32_t depth,
                    bool uncompiled, dgxt_info_t info)
{
    if (!dgxt_comp_catch_begin(c)) return false;
    uint32_t start = dgxt_comp_here(c);
    if (!(uncompiled ? dgxt_comp_script_late(c, cmd, i, what, false) : dgxt_comp_script_word(c, cmd, i, what, false))) return false;
    uint32_t end = dgxt_comp_here(c);
    dgxt_comp_construct_end(c);
    uint32_t pos = dgxt_comp_pos(c, cmd, i);
    return (!uncompiled || dgxt_comp_info_range(c, start, end, DGXT_COMP_NO_LABEL, depth, pos, info)) &&
           dgxt_comp_catch_range(c, from == UINT32_MAX ? start : from, end, handler, depth, pos, lines_of(uncompiled));
}

/* the labels of try as it is compiled */
typedef struct
{
    uint32_t entry0; /* the entry of handler k is entry0 + k */
    uint32_t fin, raise, end;
    uint32_t to, caught; /* the script the handlers before it go on to, and its exception: labels of handlers of "-" so far */
    uint32_t run;        /* uncompiled: the first of the handlers of "-" so far, which enter where the next script does */
    uint32_t d, finally; /* the depth before try, the word of finally or 0 */
    bool     uncompiled;
} try_t;

/*
 * The handler at word i, the k-th, entered with the result and the code of
 * the completion it takes, r c, at depth d + 2: that becomes the outcome r
 * o p and its variables are set; its script runs, or that of the next
 * handler for "-", and its outcome goes on to finally or to the end. An
 * error in setting the variables or in the script is the outcome, with
 * -during (DURING). Compiled, as in a procedure, the variables are those of
 * the handler that took the completion, Tcl's compiled try setting them;
 * uncompiled, those of the handler whose script runs, so a handler of "-"
 * enters where the next script does.
 */
static bool handler(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint32_t k, const clause_t *h, try_t *t)
{
    uint32_t d = t->d, entry = t->entry0 + k;
    if (t->uncompiled && h->fall) {
        if (t->run == NONE) t->run = k;
        return true;
    }
    if (t->to == NONE && (!dgxt_comp_label(c, &t->to) || !dgxt_comp_label(c, &t->caught))) return false;
    if (!dgxt_comp_bind_entry(c, entry, d + 2)) return false;
    for (; t->uncompiled && t->run != NONE && t->run < k; t->run++)
        if (!dgxt_comp_bind(c, t->entry0 + t->run)) return false;
    t->run = NONE;
    if (!dgxt_comp_emit(c, DGXT_I_OUTCOME)) return false;
    uint32_t from = dgxt_comp_here(c);
    if (!store_vars(c, cmd, i, h)) return false;
    uint32_t pos = dgxt_comp_pos(c, cmd, i + 3);
    if (t->uncompiled && !dgxt_comp_info_range(c, from, dgxt_comp_here(c), DGXT_COMP_NO_LABEL, d + 3, pos, DGXT_INFO_TRY_VARS)) return false;
    if (h->fall) {
        /* compiled: the variables of this handler set, the script of the next one runs */
        uint32_t end = dgxt_comp_here(c);
        return dgxt_comp_catch_range(c, from, end, t->caught, d + 3, pos, lines_of(false)) && dgxt_comp_jump(c, DGXT_I_JUMP, t->to);
    }
    uint32_t caught = t->caught;
    if (!dgxt_comp_bind(c, t->to) ||
        !guarded(c, cmd, i + 3, "script", from, caught, d + 3, t->uncompiled, h->kind == H_ON ? DGXT_INFO_TRY_ON : DGXT_INFO_TRY_TRAP))
        return false;
    t->to = t->caught = NONE;
    /* a normal end: r o p hr, replaced by hr and the rest of a normal end */
    if (!dgxt_comp_emit8(c, DGXT_I_PUSH_INT, 0) || !dgxt_comp_emit(c, DGXT_I_SWAP) || !dgxt_comp_emit(c, DGXT_I_DURING)) return false;
    if (t->finally ? !dgxt_comp_jump(c, DGXT_I_JUMP, t->fin) : !dgxt_comp_popn(c, 2) || !dgxt_comp_jump(c, DGXT_I_JUMP, t->end)) return false;
    /* an exception: r o p hc hr */
    return dgxt_comp_bind_entry(c, caught, d + 5) && dgxt_comp_emit(c, DGXT_I_DURING) &&
           dgxt_comp_jump(c, DGXT_I_JUMP, t->finally ? t->fin : t->raise);
}

/*
 * try body ?on code variableList script ...? ?trap pattern variableList
 * script ...? ?finally script?
 *
 *         body                        in a catch range: r
 *         PUSH_INT 0, JUMP entry      a normal end to the first on ok,
 *         or PUSH_EMPTY x2, JUMP fin  or to finally,
 *         or JUMP end                 or the end
 *   exc:  SWAP                        an exception: r c
 *         TRY_MATCH handler entry     for each handler but on ok
 *         OUTCOME                     none takes it: r o p
 *         JUMP fin or raise
 *   entry of each handler:            r c: OUTCOME, r o p, the variables set
 *         script                      in a catch range with them, then as above
 *   fin:  finally                     r o p, in a catch range; its result popped
 *         JUMP raise
 *         DURING                      its exception: r o p fc fr, the new outcome
 *   raise: RAISE                      r o p: the result goes on, or the exception
 *   end:                              r
 *
 * The handlers are at words 2, 6, 10 ..., finally after them: each is read
 * a bounded number of times, so try compiles in time linear in its words.
 */
bool dgxt_compile_try(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    try_t t = {.to = NONE, .caught = NONE, .run = NONE};
    if (!check(c, cmd, &t.finally, &t.uncompiled)) return false;
    uint32_t nhandlers = ((t.finally ? t.finally - 1 : cmd->nwords) - 2) / 4, ok = NONE;
    clause_t h;
    t.d = dgxt_comp_depth(c);
    /* with nothing to catch, the body is the command, as Tcl compiles it */
    if (!nhandlers && !t.finally && !t.uncompiled) return dgxt_comp_script_word(c, cmd, 1, "body", cmd->discard);

    /* labels: the entry of each handler by its number, then the others */
    uint32_t exc, next;
    for (uint32_t k = 0; k < nhandlers; k++) {
        uint32_t l;
        if (!dgxt_comp_label(c, &l)) return false;
        if (!k) t.entry0 = l;
    }
    if (!dgxt_comp_label(c, &exc) || !dgxt_comp_label(c, &t.fin) || !dgxt_comp_label(c, &t.raise) || !dgxt_comp_label(c, &t.end)) return false;

    /* the body, and its normal end */
    for (uint32_t k = 0; k < nhandlers && ok == NONE; k++)
        if (!clause(c, cmd, 2 + 4 * k, &h, &next)) return false;
        else if (h.kind == H_ON && h.code == DGX_TCL_OK) ok = k;
    if (!guarded(c, cmd, 1, "body", UINT32_MAX, exc, t.d, t.uncompiled, DGXT_INFO_TRY)) return false;
    if (ok != NONE) {
        if (!dgxt_comp_emit8(c, DGXT_I_PUSH_INT, 0) || !dgxt_comp_jump(c, DGXT_I_JUMP, t.entry0 + ok)) return false;
    } else if (t.finally) {
        if (!dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY) || !dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY) || !dgxt_comp_jump(c, DGXT_I_JUMP, t.fin)) return false;
    } else if (!dgxt_comp_jump(c, DGXT_I_JUMP, t.end)) return false;

    /* an exception of the body: the handlers that may take it, in their order */
    if (!dgxt_comp_bind_entry(c, exc, t.d + 2) || !dgxt_comp_emit(c, DGXT_I_SWAP)) return false;
    for (uint32_t k = 0; k < nhandlers; k++) {
        uint16_t kc;
        if (!clause(c, cmd, 2 + 4 * k, &h, &next)) return false;
        if (h.kind == H_ON && h.code == DGX_TCL_OK) continue;
        if (!dgxt_comp_code_list(c, h.code, h.pattern, h.plen, &kc) || !dgxt_comp_try_match(c, kc, t.entry0 + k)) return false;
    }
    if (!dgxt_comp_emit(c, DGXT_I_OUTCOME) || !dgxt_comp_jump(c, DGXT_I_JUMP, t.finally ? t.fin : t.raise)) return false;

    /* the handlers */
    for (uint32_t k = 0; k < nhandlers; k++)
        if (!clause(c, cmd, 2 + 4 * k, &h, &next) || !handler(c, cmd, 2 + 4 * k, k, &h, &t)) return false;

    /* finally, then the outcome raised again */
    if (t.finally) {
        uint32_t caught;
        if (!dgxt_comp_label(c, &caught) || !dgxt_comp_bind_entry(c, t.fin, t.d + 3) ||
            !guarded(c, cmd, t.finally, "script", UINT32_MAX, caught, t.d + 3, t.uncompiled, DGXT_INFO_TRY_FINALLY) || !dgxt_comp_pop(c) ||
            !dgxt_comp_jump(c, DGXT_I_JUMP, t.raise) || !dgxt_comp_bind_entry(c, caught, t.d + 5) || !dgxt_comp_emit(c, DGXT_I_DURING))
            return false;
    }
    return dgxt_comp_bind(c, t.raise) && dgxt_comp_emit(c, DGXT_I_RAISE) && dgxt_comp_bind(c, t.end);
}

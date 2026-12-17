/*
 * compile_switch.c
 *
 *  Compiling switch: the string is compared with the patterns in turn,
 *  exactly or by glob, with or without case, as Tcl compares them, and the
 *  code jumps to the body of the first that matches, compiled in place.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

#define NONE UINT32_MAX

/* the patterns and bodies: the words from first on, or the elements of a list made of one word */
typedef struct
{
    const dgxt_ccmd_t *cmd;
    uint32_t           first; /* the word of the first pattern, or of the list */
    uint32_t           list;  /* the list, or NONE */
    uint32_t           count; /* patterns and bodies */
    bool               eager; /* a pattern is known only when it runs: the string and the patterns are made a list first */
    bool               nocase, glob, keep;
    uint32_t           own, end; /* labels: an instruction of switch itself, and the end */
} arms_t;

/* the text of pattern or body j when it is constant */
static bool arm_text(dgxt_comp_t *c, const arms_t *a, uint32_t j, const char **text, size_t *len)
{
    if (a->list != NONE) {
        *text = dgxt_comp_split_item(c, a->list, j, len);
        return true;
    }
    return dgxt_comp_const(c, a->cmd, a->first + j, text, len);
}

static bool is_text(dgxt_comp_t *c, const arms_t *a, uint32_t j, const char *kw)
{
    const char *text;
    size_t      len;
    return arm_text(c, a, j, &text, &len) && len == strlen(kw) && !memcmp(text, kw, len);
}

/* pushes the string, or pattern i, with `above` values over the string or the list of the string and the patterns */
static bool push_string(dgxt_comp_t *c, const arms_t *a, uint32_t above)
{
    return dgxt_comp_emit8(c, DGXT_I_PICK, (uint8_t)above) && (!a->eager || dgxt_comp_emit32(c, DGXT_I_LINDEX_K, 0));
}

static bool push_pattern(dgxt_comp_t *c, const arms_t *a, uint32_t i, uint32_t above)
{
    const char *text;
    size_t      len;
    if (a->eager) return dgxt_comp_emit8(c, DGXT_I_PICK, (uint8_t)above) && dgxt_comp_emit32(c, DGXT_I_LINDEX_K, (int32_t)i + 1);
    return arm_text(c, a, 2 * i, &text, &len) && dgxt_comp_push_text(c, text, len);
}

/*
 * jumps to label when pattern i matches the string, as Tcl compares them: strings, string equal -nocase, string match;
 * strings by one instruction when the patterns are written as they are
 */
static bool compare(dgxt_comp_t *c, const arms_t *a, uint32_t i, uint32_t label)
{
    const char *text;
    size_t      len;
    if (!a->glob && !a->nocase) {
        if (!a->eager) return arm_text(c, a, 2 * i, &text, &len) && dgxt_comp_case(c, text, len, label);
        if (!push_string(c, a, 0) || !push_pattern(c, a, i, 1) || !dgxt_comp_emit(c, DGXT_I_STR_EQ)) return false;
    } else {
        uint32_t words = a->nocase ? 4 : 3;
        if (!dgxt_comp_push_text(c, a->glob ? "match" : "equal", 5) || (a->nocase && !dgxt_comp_push_text(c, "-nocase", 7))) return false;
        /* string match pattern string; string equal string pattern */
        if (a->glob ? !push_pattern(c, a, i, words - 2) || !push_string(c, a, words - 1)
                    : !push_string(c, a, words - 2) || !push_pattern(c, a, i, words - 1))
            return false;
        if (!dgxt_comp_emit8_8(c, DGXT_I_INVOKE_CORE, DGXT_CORE_STRING, (uint8_t)words)) return false;
    }
    return dgxt_comp_jump(c, DGXT_I_JUMP_TRUE, label);
}

/* the body of arm i: compiled once, by its word or its element; *pos where it begins */
static bool body(dgxt_comp_t *c, const arms_t *a, uint32_t i, uint32_t *pos)
{
    if (a->list != NONE) return dgxt_comp_element_script(c, a->cmd, a->first, a->list, 2 * i + 1, a->cmd->discard, pos);
    *pos = dgxt_comp_pos(c, a->cmd, a->first + 2 * i + 1);
    return dgxt_comp_script(c, a->cmd, a->first + 2 * i + 1, "body", a->cmd->discard);
}

/*
 * The arms, after the comparisons: each the place its pattern jumps to,
 * then its body, or a jump to the next body for a body -. When Tcl would
 * run the switch uncompiled (keep), the pattern that matched is kept under
 * the stack of the body, for the line an error in the body adds to its
 * chain of calls, ("a*" arm line 2); without, the string goes first.
 */
static bool arms(dgxt_comp_t *c, arms_t *a, uint32_t match, uint32_t depth)
{
    uint32_t m = a->count / 2, next = NONE;
    for (uint32_t i = 0; i < m; i++) {
        bool fall = is_text(c, a, 2 * i + 1, "-");
        if (!dgxt_comp_bind(c, match + i)) return false;
        if (a->keep) {
            /* the pattern that matched in place of the string */
            if (a->eager ? !dgxt_comp_emit32(c, DGXT_I_LINDEX_K, (int32_t)i + 1) : !dgxt_comp_emit(c, DGXT_I_POP) || !push_pattern(c, a, i, 0))
                return false;
            if (fall) {
                if (next == NONE && !dgxt_comp_label(c, &next)) return false;
                if (!dgxt_comp_jump(c, DGXT_I_JUMP, next)) return false;
                continue;
            }
            if (next != NONE && !dgxt_comp_bind(c, next)) return false;
            next = NONE;
        } else {
            if (fall) continue;
            if (!dgxt_comp_emit(c, DGXT_I_POP)) return false;
        }
        uint32_t start = dgxt_comp_here(c), pos;
        if (!body(c, a, i, &pos)) return false;
        uint32_t end = dgxt_comp_here(c);
        if (a->keep) {
            if (!dgxt_comp_info_range(c, start, end, a->own, depth + 1, pos, DGXT_INFO_SWITCH_ARM)) return false;
            if (!a->cmd->discard && !dgxt_comp_emit(c, DGXT_I_SWAP)) return false;
            if (!dgxt_comp_emit(c, DGXT_I_POP)) return false;
        }
        if (i + 1 < m && !dgxt_comp_jump(c, DGXT_I_JUMP, a->end)) return false;
    }
    return dgxt_comp_bind(c, a->end);
}

/* an error of switch at word i, its text in parts */
#define FAIL(i, ...) dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, (i)), __VA_ARGS__, NULL)

/*
 * switch ?options? string pattern body ?pattern body ...?, or with the
 * patterns and bodies as one list. The options are read as Tcl reads them
 * when the command runs, from the words written as they are: -exact,
 * -glob, -nocase, --; -regexp is not there, and -indexvar and -matchvar
 * need it. A word known only when it runs, where Tcl reads options, is the
 * string, which is checked then (DGXT_CORE_SWITCH_OPTION). The bodies are
 * compiled in place; a pattern known only when it runs is taken with the
 * others before any is compared, as Tcl takes the words of a command.
 */
bool dgxt_compile_switch(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t    n = cmd->nwords, i = 1;
    int         mode   = -1;
    bool        nocase = false, dashdash = false, dyn = false, index = false, matchvar = false, options = false;
    const char *text;
    size_t      len;
    for (; i + 2 < n; i++) {
        if (!dgxt_comp_const(c, cmd, i, &text, &len)) {
            if (dgxt_comp_failed(c)) return false;
            dyn = true;
            break;
        }
        if (!len || text[0] != '-') break;
        int o   = dgxt_lookup_prefix(dgxt_switch_options, text, len);
        options = true;
        if (o < 0) return FAIL(i, o == -2 ? "ambiguous option \"" : "bad option \"", text, DGXT_SWITCH_OPTIONS_TEXT);
        if (o == DGXT_SWITCH_LAST) {
            dashdash = true;
            i++;
            break;
        }
        if (o == DGXT_SWITCH_NOCASE) nocase = true;
        else if (o == DGXT_SWITCH_INDEXVAR || o == DGXT_SWITCH_MATCHVAR) {
            if (++i + 2 >= n) return FAIL(i - 1, "missing variable name argument to ", dgxt_switch_options[o], " option");
            if (o == DGXT_SWITCH_INDEXVAR) index = true;
            else matchvar = true;
        } else if (mode >= 0) return FAIL(i, "bad option \"", text, "\": ", dgxt_switch_options[mode], " option already found");
        else mode = o;
    }
    if (n - i < 2) return dgxt_comp_wrong_args(c, cmd);
    if (index && mode != DGXT_SWITCH_REGEXP) return FAIL(0, "-indexvar option requires -regexp option");
    if (matchvar && mode != DGXT_SWITCH_REGEXP) return FAIL(0, "-matchvar option requires -regexp option");
    if (mode == DGXT_SWITCH_REGEXP) return FAIL(0, "switch -regexp is not supported");

    arms_t a = {cmd, i + 1, NONE, n - i - 1, false, nocase, mode == DGXT_SWITCH_GLOB, false, NONE, NONE};
    /*
     * Tcl compiles a switch whose patterns and bodies are written as they
     * are, with no options or options ended by --, but -nocase without
     * -glob; else it runs it uncompiled
     */
    bool compiled = !dgxt_comp_direct(c) && !dyn && (dashdash || (!options && a.count == 1)) && !(nocase && mode != DGXT_SWITCH_GLOB);
    if (a.count == 1) {
        if (!dgxt_comp_const(c, cmd, a.first, &text, &len)) {
            if (dgxt_comp_failed(c)) return false;
            return FAIL(a.first, "the patterns and bodies of \"switch\" must be in braces or have no substitution");
        }
        if (!dgxt_comp_split(c, text, len, dgxt_comp_pos(c, cmd, a.first), &a.list)) return false;
        a.count  = dgxt_comp_split_count(c, a.list);
        compiled = compiled && dgxt_comp_simple(c, cmd, a.first);
        /* nor when an element of the list has a backslash sequence */
        size_t       at = 0, start, elen;
        bool         literal = true, found = true;
        dgxt_error_t e;
        while (compiled && found && dgxt_list_element(text, len, &at, &start, &elen, &literal, &found, &e) == DGXT_OK)
            compiled = literal;
        if (!a.count) return FAIL(i, "wrong # args: should be \"switch ?-option ...? string {?pattern body ...? ?default body?}\"");
    }
    if (a.count % 2) {
        bool comment = false;
        for (uint32_t j = 0; a.list != NONE && j < a.count && !comment; j += 2)
            comment = arm_text(c, &a, j, &text, &len) && len && text[0] == '#';
        return FAIL(i, "extra switch pattern with no body",
                    comment ? ", this may be due to a comment incorrectly placed outside of a switch body - see the \"switch\" documentation" : "");
    }
    uint32_t m = a.count / 2;
    if (is_text(c, &a, a.count - 1, "-") || dgxt_comp_failed(c)) {
        if (dgxt_comp_failed(c)) return false;
        if (!arm_text(c, &a, a.count - 2, &text, &len)) text = "";
        return FAIL(i, "no body specified for pattern \"", text, "\"");
    }
    for (uint32_t j = 0; a.list == NONE && j < a.count; j++) {
        compiled = compiled && dgxt_comp_simple(c, cmd, a.first + j);
        if (j % 2 == 0 && !arm_text(c, &a, j, &text, &len)) {
            if (dgxt_comp_failed(c)) return false;
            a.eager = true;
        }
    }
    if (a.eager && m + 1 > DGXT_MAX_WORDS) return FAIL(i, "too many patterns in \"switch\" (more than 254) for patterns known only when it runs");
    a.keep = !compiled;

    /* the string, and with eager the patterns, as one list */
    uint32_t depth = dgxt_comp_depth(c), match;
    if (!dgxt_comp_push(c, cmd, i, false)) return false;
    for (uint32_t j = 0; a.eager && j < m; j++)
        if (!dgxt_comp_push(c, cmd, a.first + 2 * j, false)) return false;
    if (!dgxt_comp_label(c, &a.own) || !dgxt_comp_label(c, &a.end) || !dgxt_comp_bind(c, a.own)) return false;
    if (a.eager && !dgxt_comp_emit8(c, DGXT_I_LIST, (uint8_t)(m + 1))) return false;
    if (dyn) {
        /* string mode count pattern body: when the string begins with -, the error Tcl gives */
        char count[DGXT_NUM_TEXT_MAX];
        if (!push_string(c, &a, 0) ||
            !dgxt_comp_push_text(c, mode >= 0 ? dgxt_switch_options[mode] : "", mode >= 0 ? strlen(dgxt_switch_options[mode]) : 0) ||
            !dgxt_comp_push_text(c, count, dgxt_num_int_text((int32_t)a.count, count)) || !push_pattern(c, &a, 0, 3) ||
            !dgxt_comp_push_text(c, "-", is_text(c, &a, 1, "-") ? 1 : 0) || !dgxt_comp_emit8_8(c, DGXT_I_INVOKE_CORE, DGXT_CORE_SWITCH_OPTION, 5) ||
            !dgxt_comp_emit(c, DGXT_I_POP))
            return false;
    }

    /* the comparisons in order, pattern j going to label match + j; default as the last pattern matches anything */
    if (!dgxt_comp_labels(c, m, &match)) return false;
    bool open = true;
    for (uint32_t j = 0; j < m && open; j++) {
        if (j + 1 == m && is_text(c, &a, 2 * j, "default")) {
            if (!dgxt_comp_jump(c, DGXT_I_JUMP, match + j)) return false;
            open = false;
            break;
        }
        if (j + 1 == m && a.eager && !arm_text(c, &a, 2 * j, &text, &len)) {
            if (!push_pattern(c, &a, j, 0) || !dgxt_comp_push_text(c, "default", 7) || !dgxt_comp_emit(c, DGXT_I_STR_EQ) ||
                !dgxt_comp_jump(c, DGXT_I_JUMP_TRUE, match + j))
                return false;
        }
        if (!compare(c, &a, j, match + j)) return false;
    }
    /* none matches: the result is empty */
    if (open &&
        (!dgxt_comp_emit(c, DGXT_I_POP) || (!cmd->discard && !dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY)) || !dgxt_comp_jump(c, DGXT_I_JUMP, a.end)))
        return false;
    /* a text that could not be read for want of memory has failed the compiling, though it read as no "-" or "default" */
    return arms(c, &a, match, depth) && !dgxt_comp_failed(c);
}

/*
 * unit_listing.c
 *
 *  The listing of a module as text: the mnemonics of the instructions,
 *  their operands and constants, block by block. Only the tools and the
 *  tests take it; a program that runs modules does not.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* ---- Instructions ------------------------------------------------------- */

// clang-format off
/* by dgxt_elem_what_t */
static const char *const elem_whats[DGXT_ELEM_WHATS] = {"load", "load.zero", "load.else", "store", "incr", "store.void", "incr.void"};

const char *const dgxt_insn_names[DGXT_I_COUNT] = {
    [DGXT_I_INVALID]       = "invalid",
    [DGXT_I_PUSH_EMPTY]    = "push.empty",
    [DGXT_I_PUSH_CONST]    = "push.const",
    [DGXT_I_PUSH_INT]      = "push.int",
    [DGXT_I_POP]           = "pop",
    [DGXT_I_POPN]          = "popn",
    [DGXT_I_SWAP]          = "swap",
    [DGXT_I_PICK]          = "pick",
    [DGXT_I_CONCAT]        = "concat",
    [DGXT_I_LIST]          = "list",
    [DGXT_I_LIST_CONCAT]   = "list.concat",
    [DGXT_I_LIST_ADD]      = "list.add",
    [DGXT_I_JUMP]          = "jump",
    [DGXT_I_JUMP_TRUE]     = "jump.true",
    [DGXT_I_JUMP_FALSE]    = "jump.false",
    [DGXT_I_DONE]          = "done",
    [DGXT_I_RETURN]        = "return",
    [DGXT_I_BREAK]         = "break",
    [DGXT_I_CONTINUE]      = "continue",
    [DGXT_I_INVOKE_CORE]   = "invoke.core",
    [DGXT_I_INVOKE]        = "invoke",
    [DGXT_I_INVOKE_DYN]    = "invoke.dyn",
    [DGXT_I_INVOKE_CORE_X] = "invoke.core.x",
    [DGXT_I_INVOKE_X]      = "invoke.x",
    [DGXT_I_INVOKE_DYN_X]  = "invoke.dyn.x",
    [DGXT_I_INVOKE_C]      = "invoke.c",
    [DGXT_I_INVOKE_C_X]    = "invoke.c.x",
    [DGXT_I_TAILCALL]      = "tailcall",
    [DGXT_I_TAILCALL_X]    = "tailcall.x",
    [DGXT_I_PROC]          = "proc",
    [DGXT_I_STRUCT]        = "struct",
    [DGXT_I_GLOBAL]        = "global",
    [DGXT_I_FOREACH_START] = "foreach.start",
    [DGXT_I_FOREACH_NEXT]  = "foreach.next",
    [DGXT_I_OPTIONS]       = "options",
    [DGXT_I_TRY_MATCH]     = "try.match",
    [DGXT_I_OUTCOME]       = "outcome",
    [DGXT_I_DURING]        = "during",
    [DGXT_I_RAISE]         = "raise",
    [DGXT_I_TRY_NUM]       = "try.num",
    [DGXT_I_NEG]           = "neg",
    [DGXT_I_PLUS]          = "plus",
    [DGXT_I_NOT]           = "not",
    [DGXT_I_BITNOT]        = "bitnot",
    [DGXT_I_POW]           = "pow",
    [DGXT_I_MUL]           = "mul",
    [DGXT_I_DIV]           = "div",
    [DGXT_I_MOD]           = "mod",
    [DGXT_I_ADD]           = "add",
    [DGXT_I_SUB]           = "sub",
    [DGXT_I_SHL]           = "shl",
    [DGXT_I_SHR]           = "shr",
    [DGXT_I_SHLU]          = "shlu",
    [DGXT_I_SHRU]          = "shru",
    [DGXT_I_LT]            = "lt",
    [DGXT_I_GT]            = "gt",
    [DGXT_I_LE]            = "le",
    [DGXT_I_GE]            = "ge",
    [DGXT_I_EQ]            = "eq",
    [DGXT_I_NE]            = "ne",
    [DGXT_I_STR_EQ]        = "str.eq",
    [DGXT_I_STR_NE]        = "str.ne",
    [DGXT_I_STR_LT]        = "str.lt",
    [DGXT_I_STR_GT]        = "str.gt",
    [DGXT_I_STR_LE]        = "str.le",
    [DGXT_I_STR_GE]        = "str.ge",
    [DGXT_I_IN]            = "in",
    [DGXT_I_NI]            = "ni",
    [DGXT_I_BITAND]        = "bitand",
    [DGXT_I_BITXOR]        = "bitxor",
    [DGXT_I_BITOR]         = "bitor",
    [DGXT_I_CALL_FN]       = "call.fn",
    [DGXT_I_LOAD_L]    = "load.l",    [DGXT_I_LOAD_G]    = "load.g",    [DGXT_I_LOAD_S]    = "load.s",
    [DGXT_I_LOAD_LE]   = "load.le",   [DGXT_I_LOAD_GE]   = "load.ge",
    [DGXT_I_STORE_L]   = "store.l",   [DGXT_I_STORE_G]   = "store.g",   [DGXT_I_STORE_S]   = "store.s",
    [DGXT_I_STORE_LE]  = "store.le",  [DGXT_I_STORE_GE]  = "store.ge",
    [DGXT_I_INCR_L]    = "incr.l",    [DGXT_I_INCR_G]    = "incr.g",    [DGXT_I_INCR_S]    = "incr.s",
    [DGXT_I_INCR_LE]   = "incr.le",   [DGXT_I_INCR_GE]   = "incr.ge",
    [DGXT_I_APPEND_L]  = "append.l",  [DGXT_I_APPEND_G]  = "append.g",  [DGXT_I_APPEND_S]  = "append.s",
    [DGXT_I_APPEND_LE] = "append.le", [DGXT_I_APPEND_GE] = "append.ge",
    [DGXT_I_LAPPEND_L] = "lappend.l", [DGXT_I_LAPPEND_G] = "lappend.g", [DGXT_I_LAPPEND_S] = "lappend.s",
    [DGXT_I_LAPPEND_LE]= "lappend.le",[DGXT_I_LAPPEND_GE]= "lappend.ge",
    [DGXT_I_UNSET_L]   = "unset.l",   [DGXT_I_UNSET_G]   = "unset.g",   [DGXT_I_UNSET_S]   = "unset.s",
    [DGXT_I_UNSET_LE]  = "unset.le",  [DGXT_I_UNSET_GE]  = "unset.ge",
    [DGXT_I_EXISTS_L]  = "exists.l",  [DGXT_I_EXISTS_G]  = "exists.g",  [DGXT_I_EXISTS_S]  = "exists.s",
    [DGXT_I_EXISTS_LE] = "exists.le", [DGXT_I_EXISTS_GE] = "exists.ge",
    [DGXT_I_LOAD_LIST_L]  = "load.list.l",  [DGXT_I_LOAD_LIST_G]  = "load.list.g",  [DGXT_I_LOAD_LIST_S] = "load.list.s",
    [DGXT_I_LOAD_LIST_LE] = "load.list.le", [DGXT_I_LOAD_LIST_GE] = "load.list.ge",
    [DGXT_I_PUSH_I32]     = "push.i32",
    [DGXT_I_PUSH_FLOAT]   = "push.float",
    [DGXT_I_JUMP_CMP]     = "jump.cmp",
    [DGXT_I_JUMP_CMP_K]   = "jump.cmp.k",
    [DGXT_I_JUMP_CMP_LL]  = "jump.cmp.ll",
    [DGXT_I_JUMP_CMP_LK]  = "jump.cmp.lk",
    [DGXT_I_LINDEX_K]     = "lindex.k",
    [DGXT_I_LSET_L] = "lset.l", [DGXT_I_LSET_G] = "lset.g",
    [DGXT_I_UPVAR_L]      = "upvar.l",
    [DGXT_I_ELEM]         = "elem",
    [DGXT_I_ELEM_CALL]    = "elem.call",
    [DGXT_I_PATH]         = "path",
    [DGXT_I_ADD_LLS] = "add.lls",
    [DGXT_I_SUB_LLS] = "sub.lls",
    [DGXT_I_MUL_LLS] = "mul.lls",
    [DGXT_I_ADD_LLL] = "add.lll",
    [DGXT_I_MUL_LLL] = "mul.lll",
    [DGXT_I_ADD_SLL] = "add.sll",
    [DGXT_I_ADD_LKS] = "add.lks",
    [DGXT_I_SUB_LKS] = "sub.lks",
    [DGXT_I_MUL_LKS] = "mul.lks",
    [DGXT_I_ADD_LFS] = "add.lfs",
    [DGXT_I_MUL_LFS] = "mul.lfs",
    [DGXT_I_MOD_SLS] = "mod.sls",
    [DGXT_I_MOVE_LL] = "move.ll",
    [DGXT_I_LOAD_LL] = "load.ll",
    [DGXT_I_INCR_LL] = "incr.ll",
    [DGXT_I_LINDEX_LLS] = "lindex.lls",
    [DGXT_I_LINDEX_LLA] = "lindex.lla",
    [DGXT_I_ELEM_LS] = "elem.ls",
    [DGXT_I_ELEM_LLS] = "elem.lls",
    [DGXT_I_ELEM_LL] = "elem.ll",
    [DGXT_I_ELEM_LLL] = "elem.lll",
    [DGXT_I_ELEM_LA] = "elem.la",
    [DGXT_I_ELEM_LLA] = "elem.lla",
    [DGXT_I_ELEM_SET_LK] = "elem.set.lk",
    [DGXT_I_ELEM_SET_LL] = "elem.set.ll",
    [DGXT_I_ELEM_SET_LLK] = "elem.set.llk",
    [DGXT_I_ELEM_SET_LLL] = "elem.set.lll",
    [DGXT_I_ELEM_INCR_LK] = "elem.incr.lk",
    [DGXT_I_ELEM_GET] = "elem.get",
    [DGXT_I_ELEM_PUT_K] = "elem.put.k",
    [DGXT_I_ELEM_PUT_L] = "elem.put.l",
    [DGXT_I_LSET_LKL] = "lset.lkl",
    [DGXT_I_JUMP_CMP_SF] = "jump.cmp.sf",
    [DGXT_I_JUMP_CMP_SL] = "jump.cmp.sl",
    [DGXT_I_FOREACH_NEXT_LL] = "foreach.next.ll",
    [DGXT_I_INCR_JUMP_LK] = "incr.jump.lk",
    [DGXT_I_INCR_JUMP_LL] = "incr.jump.ll",
    [DGXT_I_STORE_L_VOID] = "store.l.void",
    [DGXT_I_STORE_G_VOID] = "store.g.void",
    [DGXT_I_INCR_L_VOID]  = "incr.l.void",
    [DGXT_I_INCR_G_VOID]  = "incr.g.void",
    [DGXT_I_INCR_L_K]     = "incr.l.k",
    [DGXT_I_INCR_G_K]     = "incr.g.k",
    [DGXT_I_INVOKE_C_K]   = "invoke.c.k",
    [DGXT_I_INVOKE_C8]    = "invoke.c8",
    [DGXT_I_INVOKE_C_K8]  = "invoke.c.k8",
    [DGXT_I_INVOKE_C_V]    = "invoke.c.v",
    [DGXT_I_INVOKE_C8_V]   = "invoke.c8.v",
    [DGXT_I_INVOKE_C_K_V]  = "invoke.c.k.v",
    [DGXT_I_INVOKE_C_K8_V] = "invoke.c.k8.v",
    [DGXT_I_PAUSE]        = "pause",
    [DGXT_I_MUL_KF]       = "mul.kf",
    [DGXT_I_DIV_KF]       = "div.kf",
    [DGXT_I_ADD_KF]       = "add.kf",
    [DGXT_I_SUB_KF]       = "sub.kf",
    [DGXT_I_POW_K]    = "pow.k",    [DGXT_I_MUL_K]    = "mul.k",    [DGXT_I_DIV_K]    = "div.k",    [DGXT_I_MOD_K]    = "mod.k",
    [DGXT_I_ADD_K]    = "add.k",    [DGXT_I_SUB_K]    = "sub.k",    [DGXT_I_SHL_K]    = "shl.k",    [DGXT_I_SHR_K]    = "shr.k",
    [DGXT_I_SHLU_K]   = "shlu.k",   [DGXT_I_SHRU_K]   = "shru.k",   [DGXT_I_LT_K]     = "lt.k",     [DGXT_I_GT_K]     = "gt.k",
    [DGXT_I_LE_K]     = "le.k",     [DGXT_I_GE_K]     = "ge.k",     [DGXT_I_EQ_K]     = "eq.k",     [DGXT_I_NE_K]     = "ne.k",
    [DGXT_I_STR_EQ_K] = "str.eq.k", [DGXT_I_STR_NE_K] = "str.ne.k", [DGXT_I_STR_LT_K] = "str.lt.k", [DGXT_I_STR_GT_K] = "str.gt.k",
    [DGXT_I_STR_LE_K] = "str.le.k", [DGXT_I_STR_GE_K] = "str.ge.k", [DGXT_I_IN_K]     = "in.k",     [DGXT_I_NI_K]     = "ni.k",
    [DGXT_I_BITAND_K] = "bitand.k", [DGXT_I_BITXOR_K] = "bitxor.k", [DGXT_I_BITOR_K]  = "bitor.k",
    [DGXT_I_PUSH_HEAP]    = "push.heap",
    [DGXT_I_LLENGTH]      = "llength",
    [DGXT_I_CASE]         = "case",
    [DGXT_I_FOREACH_START_L] = "foreach.start.l",
    [DGXT_I_FOREACH_NEXT_L]  = "foreach.next.l",
    [DGXT_I_FOREACH_END_L]   = "foreach.end.l",
    [DGXT_I_PARAM]          = "param",
    [DGXT_I_PARAM_SET]      = "param.set",
    [DGXT_I_PARAM_SET_VOID] = "param.set.void",
    [DGXT_I_PARAM_INCR]     = "param.incr",
    [DGXT_I_PARAM_INCR_K]   = "param.incr.k",
    [DGXT_I_FIELD]          = "field",
    [DGXT_I_OBJVAR]         = "objvar",
    [DGXT_I_OBJ_NEW]        = "obj.new",
    [DGXT_I_OBJ_CREATE]     = "obj.create",
    [DGXT_I_MUL_L]          = "mul.l",
    [DGXT_I_DIV_L]          = "div.l",
    [DGXT_I_ADD_L]          = "add.l",
    [DGXT_I_SUB_L]          = "sub.l",
};
// clang-format on

/* ---- Listing ------------------------------------------------------------ */

typedef struct
{
    dgxt_put_t put;
    void      *arg;
    size_t     column;
} out_t;

static void out(out_t *o, const char *text, size_t len)
{
    o->put(o->arg, text, len);
    for (size_t i = 0; i < len; i++)
        o->column = text[i] == '\n' ? 0 : o->column + 1;
}

static void out_str(out_t *o, const char *text)
{
    out(o, text, strlen(text));
}

static void out_uint(out_t *o, uint32_t v, size_t width)
{
    char   buf[12];
    size_t n = 0;
    do
        buf[sizeof buf - ++n] = (char)('0' + v % 10);
    while (v /= 10);
    while (width > n) {
        out(o, " ", 1);
        width--;
    }
    out(o, buf + sizeof buf - n, n);
}

static void out_hex(out_t *o, uint32_t v)
{
    char   buf[8];
    size_t n = 0;
    do
        buf[sizeof buf - ++n] = "0123456789abcdef"[v & 15];
    while (v >>= 4);
    out(o, buf + sizeof buf - n, n);
}

static void out_int(out_t *o, int32_t v)
{
    if (v < 0) {
        out(o, "-", 1);
        out_uint(o, (uint32_t)0 - (uint32_t)v, 0);
    } else {
        out_uint(o, (uint32_t)v, 0);
    }
}

static void out_to(out_t *o, size_t column)
{
    while (o->column < column)
        out(o, " ", 1);
}

/* a text in double quotes, with backslash sequences for quotes, backslashes and control characters */
static void out_quoted(out_t *o, const char *text, size_t len)
{
    out(o, "\"", 1);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        char          esc[4];
        if (c == '"' || c == '\\') esc[0] = '\\', esc[1] = (char)c, out(o, esc, 2);
        else if (c == '\n') out(o, "\\n", 2);
        else if (c == '\t') out(o, "\\t", 2);
        else if (c < 0x20 || c == 0x7f) {
            esc[0] = '\\';
            esc[1] = 'x';
            esc[2] = "0123456789abcdef"[c >> 4];
            esc[3] = "0123456789abcdef"[c & 15];
            out(o, esc, 4);
        } else out(o, (const char *)&c, 1);
    }
    out(o, "\"", 1);
}

static void out_str_const(out_t *o, const dgxt_unit_t *u, uint32_t k)
{
    const dgxt_ustr_t *s = dgxt_unit_str(u, k);
    out_quoted(o, dgxt_ustr_bytes(s), s->len);
}

/* the numbers of a constant of cells, in parentheses */
static void out_cells(out_t *o, const dgxt_unit_t *u, uint32_t k)
{
    const uint32_t     *cells = dgxt_unit_cells(u, k);
    const dgxt_ucell_t *c     = (const dgxt_ucell_t *)(const void *)(cells + 1);
    out(o, "(", 1);
    for (uint32_t i = 0; i < *cells; i++) {
        if (i) out(o, " ", 1);
        if (c[i].kind == DGXT_CELL_INT) out_int(o, (int32_t)c[i].bits);
        else {
            char  text[DGXT_NUM_TEXT_MAX];
            float f;
            memcpy(&f, &c[i].bits, sizeof f);
            out(o, text, dgxt_num_float_text(f, text));
        }
    }
    out(o, ")", 1);
}

static void out_const(out_t *o, const dgxt_unit_t *u, uint32_t k)
{
    switch (dgxt_unit_const_kind(u, k)) {
    case DGXT_CONST_STR:
        out_str_const(o, u, k);
        break;
    case DGXT_CONST_LIST: {
        const dgxt_ustr_t *t = dgxt_ulist_text(dgxt_unit_list(u, k));
        out_str(o, "list ");
        out_quoted(o, dgxt_ustr_bytes(t), t->len);
        break;
    }
    case DGXT_CONST_CELLS:
        out_str(o, "cells ");
        out_cells(o, u, k);
        break;
    default:
        out_str(o, "block ");
        out_uint(o, dgxt_unit_code_block(u, k), 0);
        break;
    }
}

static void out_name(out_t *o, const dgxt_unit_t *u, uint32_t n)
{
    /* a procedure of the module by its number, one next calls, or a place of the tables of the classes */
    if (u->names[n].kind == DGXT_NAME_OWN || u->names[n].kind == DGXT_NAME_SLOT || u->names[n].kind == DGXT_NAME_NEXT) {
        out_str(o, u->names[n].kind == DGXT_NAME_OWN ? "proc " : u->names[n].kind == DGXT_NAME_NEXT ? "next " : "place ");
        out_uint(o, u->names[n].sig, 0);
        return;
    }
    out_str_const(o, u, u->names[n].name);
}

static const uint16_t *local_names(const dgxt_unit_t *u, uint32_t block)
{
    const dgxt_block_t *b = &u->blocks[block];
    if (b->kind != DGXT_BLOCK_PROC && b->parent != DGXT_NONE16) b = &u->blocks[b->parent];
    return dgxt_block_locals(u, b);
}

static void out_local(out_t *o, const dgxt_unit_t *u, uint32_t block, uint32_t slot)
{
    uint16_t k = local_names(u, block)[slot];
    out_uint(o, slot, 0);
    out(o, " ", 1);
    /* a local the code keeps for itself has no name */
    if (k == DGXT_NONE16) out(o, "-", 1);
    else out_str_const(o, u, k);
}

/* the outcomes a jump of a comparison takes (DGXT_CMP_*), as the comparison of a and b that holds for just them */
static const char *const cmp_names[DGXT_CMP_ALL + 1] = {
    "never", "<", "==", "<=", ">", "<>", ">=", "ordered", "unordered", "!>=", "!<>", "!>", "!<=", "!=", "!<", "always",
};

static void out_operands(out_t *o, const dgxt_unit_t *u, uint32_t block, const dgxt_insn_t *in)
{
    uint8_t op = in->op;
    if (op >= DGXT_I_OPK && op <= DGXT_I_BITOR_K) {
        out_int(o, in->imm);
        return;
    }
    if (op >= DGXT_I_VAR && op < DGXT_I_VAR_END) {
        uint32_t form = (op - DGXT_I_VAR) % DGXT_FORMS, vop = (op - DGXT_I_VAR) / DGXT_FORMS;
        if (form == DGXT_FORM_L || form == DGXT_FORM_LE) out_local(o, u, block, in->a);
        else if (form == DGXT_FORM_G || form == DGXT_FORM_GE) out_name(o, u, in->a);
        if (vop == DGXT_VAR_APPEND || vop == DGXT_VAR_LAPPEND || vop == DGXT_VAR_UNSET) {
            if (form != DGXT_FORM_S) out(o, " ", 1);
            if (vop == DGXT_VAR_UNSET) out_str(o, in->b ? "nocomplain" : "complain");
            else out_uint(o, in->b, 0);
        }
        return;
    }
    switch (op) {
    case DGXT_I_PUSH_CONST:
    case DGXT_I_PUSH_HEAP:
    case DGXT_I_STRUCT:
        out_const(o, u, in->a);
        break;
    case DGXT_I_PUSH_INT:
        out_int(o, in->imm);
        break;
    case DGXT_I_POPN:
    case DGXT_I_PICK:
    case DGXT_I_CONCAT:
    case DGXT_I_LIST:
    case DGXT_I_LIST_CONCAT:
    case DGXT_I_LIST_ADD:
    case DGXT_I_INVOKE_DYN:
    case DGXT_I_FOREACH_START:
        out_uint(o, in->a, 0);
        break;
    case DGXT_I_JUMP:
    case DGXT_I_JUMP_TRUE:
    case DGXT_I_JUMP_FALSE:
        out_uint(o, in->target, 0);
        break;
    case DGXT_I_INVOKE_CORE:
    case DGXT_I_INVOKE_CORE_X:
        out_str(o, dgxt_core[in->a].name);
        if (op == DGXT_I_INVOKE_CORE) {
            out(o, " ", 1);
            out_uint(o, in->b, 0);
        }
        break;
    case DGXT_I_INVOKE:
    case DGXT_I_INVOKE_X:
    case DGXT_I_INVOKE_C:
    case DGXT_I_INVOKE_C_X:
    case DGXT_I_INVOKE_C_K:
    case DGXT_I_INVOKE_C8:
    case DGXT_I_INVOKE_C_K8:
    case DGXT_I_INVOKE_C_V:
    case DGXT_I_INVOKE_C8_V:
    case DGXT_I_INVOKE_C_K_V:
    case DGXT_I_INVOKE_C_K8_V:
    case DGXT_I_TAILCALL:
        out_name(o, u, in->a);
        if (op != DGXT_I_INVOKE_X) {
            out(o, " ", 1);
            out_uint(o, in->b, 0);
        }
        if (dgxt_op_cells_call(op)) {
            /* the numbers of the words after the n on the stack */
            out(o, " ", 1);
            out_cells(o, u, (uint32_t)in->imm);
        }
        if (op == DGXT_I_INVOKE_C_X) {
            /* the kinds of the words: p a place, P a list of places, o a word of -options, O a list of them, the number of an option */
            const dgxt_ustr_t *shape = dgxt_unit_str(u, (uint32_t)in->imm);
            for (uint32_t i = 0; i < shape->len; i++) {
                uint8_t t = (uint8_t)dgxt_ustr_bytes(shape)[i];
                out(o, " ", 1);
                if (t < DGXT_CWORD_OPTION) out(o, &"pPoO"[t], 1);
                else out_uint(o, t - DGXT_CWORD_OPTION, 0);
            }
        }
        break;
    case DGXT_I_PROC:
        out_uint(o, in->a, 0);
        out(o, " ", 1);
        if (dgxt_unit_proc(u, in->a)->name != DGXT_NONE16) out_str_const(o, u, dgxt_unit_proc(u, in->a)->name);
        else out_str(o, "(no name)");
        break;
    case DGXT_I_GLOBAL:
        out_local(o, u, block, in->a);
        out(o, " ", 1);
        out_name(o, u, in->b);
        break;
    case DGXT_I_PARAM:
    case DGXT_I_PARAM_SET:
    case DGXT_I_PARAM_SET_VOID:
    case DGXT_I_PARAM_INCR:
    case DGXT_I_PARAM_INCR_K:
        out_uint(o, in->a, 0);
        out(o, " ", 1);
        out_str_const(o, u, in->b);
        if (op == DGXT_I_PARAM_INCR_K) {
            out(o, " ", 1);
            out_int(o, in->imm);
        }
        break;
    case DGXT_I_FIELD:
        out_uint(o, in->a, 0);
        out(o, " ", 1);
        out_name(o, u, in->b);
        break;
    case DGXT_I_OBJVAR:
        out_local(o, u, block, in->a);
        out(o, " ", 1);
        out_uint(o, in->b, 0);
        break;
    case DGXT_I_OBJ_NEW:
    case DGXT_I_OBJ_CREATE:
        out_uint(o, in->a, 0);
        out(o, " ", 1);
        out_uint(o, in->b, 0);
        break;
    case DGXT_I_FOREACH_START_L:
    case DGXT_I_FOREACH_END_L:
        out_uint(o, in->a, 0);
        out(o, " ", 1);
        out_local(o, u, block, in->b);
        break;
    case DGXT_I_FOREACH_NEXT:
    case DGXT_I_FOREACH_NEXT_L:
        out_uint(o, in->a, 0);
        out(o, " ", 1);
        if (op == DGXT_I_FOREACH_NEXT_L) {
            out_local(o, u, block, in->b);
            out(o, " ", 1);
        }
        out_uint(o, in->target, 0);
        out(o, " (", 2);
        for (uint32_t j = 0; j < in->a; j++) {
            if (j) out(o, " ", 1);
            out_uint(o, in->counts[j], 0);
        }
        out(o, ")", 1);
        break;
    case DGXT_I_CALL_FN:
        out_str(o, dgxt_fns[in->a].name);
        out(o, " ", 1);
        out_uint(o, in->b, 0);
        break;
    case DGXT_I_TRY_MATCH:
    case DGXT_I_CASE:
        out_const(o, u, in->a);
        out(o, " ", 1);
        out_uint(o, in->target, 0);
        break;
    case DGXT_I_PUSH_I32:
    case DGXT_I_LINDEX_K:
        out_int(o, in->imm);
        break;
    case DGXT_I_PAUSE:
        if (in->a & DGXT_PAUSE_NEXT) out_str(o, "next ");
        out_int(o, in->imm);
        if (in->a & DGXT_PAUSE_VOID) out_str(o, " void");
        break;
    case DGXT_I_PUSH_FLOAT:
    case DGXT_I_MUL_KF:
    case DGXT_I_DIV_KF:
    case DGXT_I_ADD_KF:
    case DGXT_I_SUB_KF: {
        char  text[DGXT_NUM_TEXT_MAX];
        float f;
        memcpy(&f, &in->imm, sizeof f);
        out(o, text, dgxt_num_float_text(f, text));
        break;
    }
    case DGXT_I_STORE_L_VOID:
    case DGXT_I_INCR_L_VOID:
    case DGXT_I_MUL_L:
    case DGXT_I_DIV_L:
    case DGXT_I_ADD_L:
    case DGXT_I_SUB_L:
    case DGXT_I_LSET_L:
    case DGXT_I_UPVAR_L:
        out_local(o, u, block, in->a);
        break;
    case DGXT_I_STORE_G_VOID:
    case DGXT_I_INCR_G_VOID:
    case DGXT_I_LSET_G:
        out_name(o, u, in->a);
        break;
    case DGXT_I_PATH: {
        /* load.list v s.s+1.s: what is done, the variable, the steps as they lie, each an s, and the constant added to one */
        const uint32_t form = in->b & DGXT_ELEM_FORM;
        out_str(o, elem_whats[(in->b & ~DGXT_PATH_LIST) >> DGXT_ELEM_SHIFT]);
        if (in->b & DGXT_PATH_LIST) out_str(o, ".list");
        out(o, " ", 1);
        if (form == DGXT_ELEM_LOCAL) out_local(o, u, block, in->a);
        else if (form == DGXT_ELEM_GLOBAL) out_name(o, u, in->a);
        else out_str_const(o, u, in->a);
        for (uint32_t k = 0; k < (in->cmp & 15u); k++) {
            out(o, k ? ".s" : " s", 2);
            if (!in->imm || k != in->cmp >> 4) continue;
            if (in->imm > 0) out(o, "+", 1);
            out_int(o, in->imm);
        }
        break;
    }
    case DGXT_I_ELEM: {
        /* load v i-i,i+1: what is done, the variable, the values of the index as they lie, each an i, and the constants added */
        const uint32_t form = in->b & DGXT_ELEM_FORM;
        out_str(o, elem_whats[in->b >> DGXT_ELEM_SHIFT]);
        out(o, " ", 1);
        if (form == DGXT_ELEM_LOCAL) out_local(o, u, block, in->a);
        else if (form == DGXT_ELEM_GLOBAL) out_name(o, u, in->a);
        else out_str_const(o, u, in->a);
        for (uint32_t k = 0, shape = in->cmp; k < ((in->cmp & DGXT_ELEM_TWO) ? 2u : 1u); k++, shape >>= 2) {
            out(o, k ? "," : " ", 1);
            out(o, "i+i\0i-i" + (shape & DGXT_ELEM_MINUS ? 4 : 0), shape & DGXT_ELEM_SIGN ? 3 : 1);
            const int8_t add = (int8_t)(in->imm >> 8 * k);
            if (add > 0) out(o, "+", 1);
            if (add) out_int(o, add);
        }
        break;
    }
    case DGXT_I_ELEM_CALL:
        out_str(o, in->a ? "set" : "get");
        break;
    case DGXT_I_INCR_L_K:
    case DGXT_I_INCR_G_K:
        if (op == DGXT_I_INCR_L_K) out_local(o, u, block, in->a);
        else out_name(o, u, in->a);
        out(o, " ", 1);
        out_int(o, in->imm);
        break;
    case DGXT_I_JUMP_CMP:
    case DGXT_I_JUMP_CMP_K:
    case DGXT_I_JUMP_CMP_LL:
    case DGXT_I_JUMP_CMP_LK:
        /* the operands that are not on the stack, then the comparison and the target */
        if (op == DGXT_I_JUMP_CMP_LL || op == DGXT_I_JUMP_CMP_LK) {
            out_local(o, u, block, in->a);
            out(o, " ", 1);
        }
        if (op == DGXT_I_JUMP_CMP_LL) out_local(o, u, block, in->b);
        else if (op != DGXT_I_JUMP_CMP) out_int(o, in->imm);
        if (op != DGXT_I_JUMP_CMP) out(o, " ", 1);
        out_str(o, cmp_names[in->cmp & DGXT_CMP_ALL]);
        out(o, " ", 1);
        out_uint(o, in->target, 0);
        break;
    default:
        break;
    }
}

/* what the scripts of DGXT_RANGE_INFO are called in a listing */
static const char *const info_names[DGXT_INFO_COUNT] = {
    [DGXT_INFO_FOREACH]      = "foreach",
    [DGXT_INFO_LMAP]         = "lmap",
    [DGXT_INFO_DICT_FOR]     = "dict for",
    [DGXT_INFO_WHILE]        = "while",
    [DGXT_INFO_FOR]          = "for",
    [DGXT_INFO_FOR_START]    = "for start",
    [DGXT_INFO_FOR_NEXT]     = "for next",
    [DGXT_INFO_TRY]          = "try",
    [DGXT_INFO_TRY_ON]       = "try on",
    [DGXT_INFO_TRY_TRAP]     = "try trap",
    [DGXT_INFO_TRY_FINALLY]  = "try finally",
    [DGXT_INFO_TRY_VARS]     = "try vars",
    [DGXT_INFO_SWITCH_ARM]   = "switch arm",
    [DGXT_INFO_EVAL]         = "eval",
    [DGXT_INFO_FOREACH_TEXT] = "foreach text",
    [DGXT_INFO_LMAP_TEXT]    = "lmap text",
    [DGXT_INFO_LATE]         = "late",
};

/* the commands of a block placed in its text, each with the start of its text, whole characters within 40 bytes */
static void list_cmds(out_t *o, const dgxt_unit_t *u, const dgxt_bdebug_t *b)
{
    const dgxt_cmdmap_t *c    = (const dgxt_cmdmap_t *)(const void *)(u->base + b->cmds);
    const char          *text = b->ncmds ? dgxt_ustr_bytes(dgxt_unit_str(u, b->source)) : NULL;
    for (uint32_t i = 0; i < b->ncmds; i++) {
        /* in the source of the block, or a string of its own (DGXT_CMD_TEXT) */
        const char *t = c[i].flags & DGXT_CMD_TEXT ? dgxt_ustr_bytes(dgxt_unit_str(u, c[i].text)) : text + c[i].text;
        size_t      n = c[i].len > 40 ? 40 : c[i].len;
        while (n && n < c[i].len && ((unsigned char)t[n] & 0xc0) == 0x80)
            n--;
        out_str(o, "      command ");
        out_uint(o, c[i].start, 0);
        out(o, "-", 1);
        out_uint(o, c[i].end, 0);
        if (c[i].flags & DGXT_CMD_DIRECT) out_str(o, " direct");
        if (c[i].flags & DGXT_CMD_TEXT) out_str(o, " text");
        out(o, " ", 1);
        out_quoted(o, t, n);
        if (n < c[i].len) out_str(o, "...");
        out(o, "\n", 1);
    }
}

static const char *const block_kinds[] = {"script", "proc", "body", "expr"};

static void list_block(out_t *o, const dgxt_unit_t *u, uint32_t bi)
{
    const dgxt_block_t  *b = &u->blocks[bi];
    const dgxt_bdebug_t *d = dgxt_block_debug(u, bi);
    out_str(o, "block ");
    out_uint(o, bi, 0);
    out(o, " ", 1);
    out_str(o, block_kinds[b->kind]);
    if (b->name != DGXT_NONE16) {
        out(o, " ", 1);
        out_str_const(o, u, b->name);
    }
    out(o, ", ", 2);
    const dgxt_ustr_t *file  = dgxt_unit_str(u, b->file);
    bool               lines = !(u->head->flags & DGXT_UNIT_NOLINES);
    out(o, dgxt_ustr_bytes(file), file->len);
    if (lines) {
        out(o, ":", 1);
        out_uint(o, d->line, 0);
    } else {
        /* the places an error gives are offsets in the module: the code's own and an address */
        out_str(o, ", code at 0x");
        out_hex(o, b->code);
    }
    if (b->kind == DGXT_BLOCK_PROC && b->parent != DGXT_NONE16) {
        out_str(o, ", method of class ");
        out_uint(o, DGXT_METHOD_CLASS(b->parent), 0);
        if (b->parent & DGXT_METHOD_SLOT) out_str(o, ", in places");
        else if (b->parent & DGXT_METHOD_EXPORT) out_str(o, ", exported");
    } else if (b->parent != DGXT_NONE16) {
        out_str(o, ", in block ");
        out_uint(o, b->parent, 0);
    }
    /* a body or an expression that finds its variables by their names in the frame it is run in */
    if (b->kind != DGXT_BLOCK_PROC && (b->flags & DGXT_BLOCK_NAMED)) out_str(o, ", variables by name");
    if (b->nlocals) {
        out_str(o, ", locals");
        const uint16_t *names = local_names(u, bi);
        for (uint32_t i = 0; i < b->nlocals; i++) {
            out(o, " ", 1);
            if (names[i] == DGXT_NONE16) out(o, "-", 1);
            else out_str_const(o, u, names[i]);
        }
    }
    out_str(o, ", stack ");
    out_uint(o, b->stack, 0);
    if (d->source != DGXT_NONE16) out_str(o, ", text");
    out(o, "\n", 1);

    const uint8_t     *code  = dgxt_unit_code(u, bi);
    const dgxt_line_t *table = (const dgxt_line_t *)(const void *)(u->base + d->lines);
    uint32_t           next  = 0;
    dgxt_insn_t        in;
    for (uint32_t pc = 0; pc < b->size && dgxt_insn_decode(code, b->size, pc, &in); pc += in.len) {
        out_uint(o, pc, 5);
        if (next < d->nlines && table[next].addr == pc) out_uint(o, d->line + table[next++].delta, 6);
        else if (!pc && lines) out_uint(o, d->line, 6);
        out_to(o, 13);
        out_str(o, dgxt_insn_names[in.op]);
        if (in.len > 1) {
            /* a long name keeps a space before its operands */
            out_to(o, o->column < 28 ? 28 : o->column + 1);
            out_operands(o, u, bi, &in);
        }
        /* the first of the instructions run as one: the name of the joined instruction after it */
        if (in.joined) {
            out_str(o, "  = ");
            out_str(o, dgxt_insn_names[in.joined]);
        }
        out(o, "\n", 1);
    }
    const dgxt_range_t *r = dgxt_block_ranges(u, b);
    for (uint32_t i = 0; i < b->nranges; i++) {
        if (r[i].kind == DGXT_RANGE_INFO) {
            out_str(o, "      info ");
            out_uint(o, r[i].start, 0);
            out(o, "-", 1);
            out_uint(o, r[i].end, 0);
            out(o, " ", 1);
            out_str(o, info_names[r[i].what]);
            if (lines) {
                out_str(o, ", line ");
                out_uint(o, d->line + r[i].target2, 0);
            }
            if (r[i].target != DGXT_NONE16) {
                out_str(o, ", at ");
                out_uint(o, r[i].target, 0);
            }
            out_str(o, ", depth ");
            out_uint(o, r[i].depth, 0);
            out(o, "\n", 1);
            continue;
        }
        out_str(o, r[i].kind == DGXT_RANGE_CATCH ? "      catch " : "      loop ");
        out_uint(o, r[i].start, 0);
        out(o, "-", 1);
        out_uint(o, r[i].end, 0);
        out_str(o, r[i].kind == DGXT_RANGE_CATCH ? " to " : " break ");
        out_uint(o, r[i].target, 0);
        if (r[i].kind == DGXT_RANGE_CATCH && r[i].target2 != DGXT_NONE16 && lines) {
            out_str(o, ", line ");
            out_uint(o, d->line + r[i].target2, 0);
        }
        if (r[i].kind == DGXT_RANGE_LOOP) {
            out_str(o, " continue ");
            if (r[i].target2 == DGXT_NONE16) out_str(o, "none");
            else out_uint(o, r[i].target2, 0);
        }
        out_str(o, ", depth ");
        out_uint(o, r[i].depth, 0);
        out(o, "\n", 1);
    }
    list_cmds(o, u, d);
}

void dgxt_unit_listing(const dgxt_unit_t *u, dgxt_put_t put, void *arg)
{
    out_t o = {put, arg, 0};
    for (uint32_t i = 0; i < u->head->nprocs; i++) {
        const dgxt_block_t *p        = dgxt_unit_proc(u, i);
        const uint16_t     *names    = dgxt_block_locals(u, p);
        const uint16_t     *defaults = dgxt_block_defaults(u, p);
        out_str(&o, "proc ");
        out_uint(&o, i, 0);
        out(&o, " ", 1);
        if (p->name != DGXT_NONE16) out_str_const(&o, u, p->name);
        else out_str(&o, "(no name)");
        out_str(&o, ": block ");
        out_uint(&o, u->procs[i], 0);
        out_str(&o, ", params");
        for (uint32_t j = 0; j < p->nparams; j++) {
            out(&o, " ", 1);
            /* the object a method of a class of objects takes first has no name */
            if (names[j] == DGXT_NONE16) out(&o, "-", 1);
            else out_str_const(&o, u, names[j]);
            if (defaults[j] != DGXT_NONE16) {
                out(&o, "=", 1);
                out_const(&o, u, defaults[j]);
            }
        }
        if (p->flags & DGXT_PROC_ARGS) out_str(&o, " (args)");
        out(&o, "\n", 1);
    }
    /* the procedures of other modules it calls, by the signatures it was compiled against */
    for (uint32_t i = 0; i < u->head->nnames; i++) {
        char sig[DGXT_SIG_TEXT_MAX];
        if (u->names[i].kind != DGXT_NAME_PROC) continue;
        dgxt_proc_sig_text(u->names[i].sig, sig);
        out_str(&o, "calls proc ");
        out_name(&o, u, i);
        out_str(&o, ": ");
        out_str(&o, sig);
        out(&o, "\n", 1);
    }
    /* the classes, each with its base, the first values of its variables, and its places, each a method or -, x for exported; their check is the
     * loading's */
    bool classes = dgxt_unit_classes_ok(u);
    if (!classes) out_str(&o, "classes spoiled\n");
    for (uint32_t i = 0; classes && i < u->head->nclasses; i++) {
        const dgxt_class_t *k      = &u->classes[i];
        const int32_t      *values = (const int32_t *)(const void *)(u->base + k->params);
        const uint16_t     *slots  = dgxt_class_slots(u, k);
        out_str(&o, "class ");
        out_uint(&o, i, 0);
        if (k->name != DGXT_NONE16) {
            out(&o, " ", 1);
            out_str_const(&o, u, k->name);
        }
        /* the base of a class below a class in C is the name of the constructor in C */
        if (k->flags & DGXT_CLASS_BASE_C) {
            out_str(&o, ", base in C ");
            out_str_const(&o, u, u->names[k->base].name);
        } else if (k->base != DGXT_NONE16) {
            out_str(&o, ", base ");
            out_uint(&o, k->base, 0);
        }
        bool objects = k->flags & DGXT_CLASS_OBJECTS;
        /* a class of objects: the count of the variables of an object, its constructor and destructor, and the name of each place */
        if (objects) {
            out_str(&o, ", objects of ");
            out_uint(&o, k->nparams, 0);
            out_str(&o, " variables");
            if (k->ctor != DGXT_NONE16) out_str(&o, ", constructor "), out_uint(&o, k->ctor, 0);
            if (k->dtor != DGXT_NONE16) out_str(&o, ", destructor "), out_uint(&o, k->dtor, 0);
        } else if (k->nparams) out_str(&o, ", variables");
        for (uint32_t j = 0; !objects && j < k->nparams; j++) {
            out(&o, " ", 1);
            out_int(&o, values[j]);
        }
        if (k->nslots) out_str(&o, ", places");
        for (uint32_t j = 0; j < k->nslots; j++) {
            out(&o, " ", 1);
            if (objects) {
                out_str_const(&o, u, ((const uint16_t *)(const void *)(u->base + k->names))[j]);
                out(&o, "=", 1);
            }
            if (slots[j] == DGXT_NONE16) out(&o, "-", 1);
            else if (slots[j] & DGXT_SLOT_C) out_str_const(&o, u, u->names[slots[j] & ~DGXT_SLOT_C].name);
            else out_uint(&o, slots[j], 0);
            if (slots[j] != DGXT_NONE16 && dgxt_class_exports(u, k, j)) out(&o, "x", 1);
        }
        out(&o, "\n", 1);
    }
    for (uint32_t i = 0; i < u->head->nnames; i++) {
        if (u->names[i].kind != DGXT_NAME_FIELD) continue;
        out_str(&o, "field ");
        out_uint(&o, u->names[i].sig, 0);
        out(&o, " ", 1);
        out_name(&o, u, i);
        out(&o, "\n", 1);
    }
    /* the paths of the instances it makes, with their classes */
    for (uint32_t i = 0; i < u->head->ndecls; i++) {
        out_str(&o, "path ");
        out_str_const(&o, u, u->decls[i].path);
        out(&o, " ", 1);
        out_str_const(&o, u, u->decls[i].cls);
        out(&o, "\n", 1);
    }
    for (uint32_t i = 0; i < u->head->nblocks; i++)
        list_block(&o, u, i);
}

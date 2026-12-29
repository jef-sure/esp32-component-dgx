/*
 * unit.c
 *
 *  Modules of the Tcl interpreter: the core commands by number, the
 *  decoding of instructions, the check of a module when it is opened, and
 *  links. The listing of a module as text is in unit_listing.c.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* ---- Core commands ------------------------------------------------------ */

#define DGXT_CORE_INFO(core, name, usage, min, max, flags, ...) [DGXT_CORE_##core] = {name, usage, min, max, flags},
const dgxt_core_info_t dgxt_core[DGXT_CORE_COUNT] = {DGXT_CORES(DGXT_CORE_INFO, DGXT_CORE_INFO)};
#undef DGXT_CORE_INFO

/*
 * The core commands in the order of their names, byte by byte, a shorter name before a longer one it begins: written
 * by hand, a new command at the place of its name, which test_tcl_compile.c checks.
 */
// clang-format off
const uint8_t dgxt_core_by_name[DGXT_CORE_COUNT] = {
    DGXT_CORE_AFTER, DGXT_CORE_APPEND, DGXT_CORE_BINARY, DGXT_CORE_BREAK, DGXT_CORE_CATCH, DGXT_CORE_CONCAT, DGXT_CORE_CONST, DGXT_CORE_CONTINUE,
    DGXT_CORE_DICT, DGXT_CORE_DICT_EXISTS, DGXT_CORE_DICT_PAIRS, DGXT_CORE_DICT_GET, DGXT_CORE_DICT_INCR, DGXT_CORE_DICT_SET, DGXT_CORE_ENUM,
    DGXT_CORE_ERROR, DGXT_CORE_EVAL, DGXT_CORE_EXPR, DGXT_CORE_FOR, DGXT_CORE_FOREACH, DGXT_CORE_FORMAT, DGXT_CORE_GLOBAL, DGXT_CORE_IF,
    DGXT_CORE_INCR, DGXT_CORE_INFO, DGXT_CORE_INT64, DGXT_CORE_JOIN, DGXT_CORE_LAPPEND, DGXT_CORE_LASSIGN, DGXT_CORE_LINDEX, DGXT_CORE_LINSERT, DGXT_CORE_LIST,
    DGXT_CORE_LLENGTH, DGXT_CORE_LMAP, DGXT_CORE_LRANGE, DGXT_CORE_LREPEAT, DGXT_CORE_LREPLACE, DGXT_CORE_LREVERSE, DGXT_CORE_LSEARCH, DGXT_CORE_LSET,
    DGXT_CORE_LSORT, DGXT_CORE_PROC, DGXT_CORE_PUTS, DGXT_CORE_RENAME, DGXT_CORE_RETURN, DGXT_CORE_SCAN, DGXT_CORE_SET, DGXT_CORE_SPLIT,
    DGXT_CORE_STRING, DGXT_CORE_STRING_INDEX, DGXT_CORE_STRING_LENGTH, DGXT_CORE_STRING_RANGE, DGXT_CORE_STRUCT, DGXT_CORE_SWITCH,
    DGXT_CORE_SWITCH_OPTION, DGXT_CORE_TAILCALL, DGXT_CORE_THROW, DGXT_CORE_TRACE, DGXT_CORE_TRY, DGXT_CORE_UNSET, DGXT_CORE_UPLEVEL,
    DGXT_CORE_UPTIME, DGXT_CORE_UPVAR, DGXT_CORE_WHILE,
};
// clang-format on

/* the order of a name of len bytes against that of a core command, as strcmp() orders them */
static int core_order(const char *name, size_t len, const char *core)
{
    size_t k = 0;
    while (k < len && core[k] && core[k] == name[k])
        k++;
    if (k == len) return core[k] ? -1 : 0;
    return core[k] ? (int)(uint8_t)name[k] - (int)(uint8_t)core[k] : 1;
}

int dgxt_core_find(const char *name, size_t len)
{
    if (len >= 2 && name[0] == ':' && name[1] == ':') {
        while (len && *name == ':')
            name++, len--;
    }
    /* by halving: a name no core command has is told in seven comparisons at most, most of them ending at the first byte */
    uint32_t lo = 0, hi = DGXT_CORE_COUNT;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        int      c   = core_order(name, len, dgxt_core[dgxt_core_by_name[mid]].name);
        if (!c) return dgxt_core[dgxt_core_by_name[mid]].flags & DGXT_CORE_INNER ? -1 : dgxt_core_by_name[mid];
        if (c < 0) hi = mid;
        else lo = mid + 1;
    }
    return -1;
}

bool dgxt_completion_code(const char *text, size_t len, int32_t *code)
{
    static const char *const names[] = {"ok", "error", "return", "break", "continue"};
    for (int32_t i = 0; i < 5; i++)
        if (strlen(names[i]) == len && !memcmp(names[i], text, len)) {
            *code = i;
            return true;
        }
    /* an integer, as Tcl reads one: in 32 bits, written in any of its ways */
    dgxt_num_t num;
    if (dgxt_num_parse(text, len, &num) != DGXT_NUM_INT) return false;
    *code = num.i;
    return true;
}

dgxt_level_t dgxt_level_read(const char *text, size_t len, int32_t *n)
{
    dgxt_num_t num;
    if (dgxt_num_parse(text, len, &num) == DGXT_NUM_INT && num.i >= 0) {
        *n = num.i;
        return DGXT_LEVEL_UP;
    }
    if (len && text[0] == '#') {
        if (dgxt_num_parse(text + 1, len - 1, &num) != DGXT_NUM_INT || num.i < 0) return DGXT_LEVEL_BAD;
        *n = num.i;
        return DGXT_LEVEL_ABSOLUTE;
    }
    return len && text[0] >= '0' && text[0] <= '9' ? DGXT_LEVEL_BAD : DGXT_LEVEL_NONE;
}

/* the options of switch, as Tcl 8.6 lists them, by dgxt_switch_opt_t */
const char *const dgxt_switch_options[DGXT_SWITCH_OPTS + 1] = {"-exact", "-glob", "-indexvar", "-matchvar", "-nocase", "-regexp", "--", NULL};

/* the subcommands of after, by dgxt_after_sub_t: the compiler and the command read the word the same way */
const char *const dgxt_after_subs[DGXT_AFTER_SUBS + 1] = {"cancel", "idle", "info", "next", NULL};

/* the subcommands of info in Tcl 8.6, by dgxt_info_sub_t: a subcommand may be written as any beginning only it has */
const char *const dgxt_info_subs[DGXT_INFO_SUBS + 1] = {
    "args",       "body",      "class",   "cmdcount",           "commands",   "complete", "coroutine", "default", "errorstack",       "exists",
    "frame",      "functions", "globals", "hostname",           "level",      "library",  "loaded",    "locals",  "nameofexecutable", "object",
    "patchlevel", "procs",     "script",  "sharedlibextension", "tclversion", "vars",     NULL};

int dgxt_lookup_prefix(const char *const *names, const char *text, size_t len)
{
    int found = -1, count = 0;
    for (int i = 0; names[i]; i++) {
        size_t n = strlen(names[i]);
        if (len > n || memcmp(names[i], text, len)) continue;
        if (len == n) return i;
        found = i;
        count++;
    }
    return count == 1 && len ? found : count ? -2 : -1;
}

static size_t put_at(char *out, size_t at, size_t size, const char *text)
{
    for (; *text && at + 1 < size; text++)
        out[at++] = *text;
    return at;
}

size_t dgxt_core_usage(dgxt_core_t core, char out[DGXT_USAGE_MAX])
{
    size_t n = put_at(out, 0, DGXT_USAGE_MAX, "wrong # args: should be \"");
    n        = put_at(out, n, DGXT_USAGE_MAX, dgxt_core[core].name);
    if (*dgxt_core[core].usage) {
        n = put_at(out, n, DGXT_USAGE_MAX, " ");
        n = put_at(out, n, DGXT_USAGE_MAX, dgxt_core[core].usage);
    }
    n      = put_at(out, n, DGXT_USAGE_MAX, "\"");
    out[n] = 0;
    return n;
}

/* ---- Instructions ------------------------------------------------------- */

/* how the operands of an instruction are laid out */
typedef enum
{
    OPS_NONE,
    OPS_CONST,     /* u16 */
    OPS_INT,       /* i8 */
    OPS_N,         /* u8 */
    OPS_TARGET,    /* u16 */
    OPS_CORE_N,    /* u8 u8 */
    OPS_NAME_N,    /* u16 u8 */
    OPS_CORE,      /* u8 */
    OPS_NAME,      /* u16 */
    OPS_PROC,      /* u16 */
    OPS_SLOT_NAME, /* u8 u16 */
    OPS_FOREACH,   /* u8 u16 u8[n] */
    OPS_FN_N,      /* u8 u8 */
    OPS_CONST_TGT, /* u16 u16 */
    OPS_I32,       /* i32 */
    OPS_SLOT,      /* u8 */
    OPS_SLOT_INT,  /* u8 i8 */
    OPS_NAME_INT,  /* u16 i8 */
    OPS_CMP,       /* u8 u16: cmp target */
    OPS_I32_CMP,   /* i32 u8 u16 */
    OPS_SLOTS_CMP, /* u8 u8 u8 u16 */
    OPS_SLOT_I32_CMP, /* u8 i32 u8 u16 */
    OPS_NAME_N_CONST, /* u16 u8 u16 */
    OPS_FLAGS_I32,    /* u8 i32 */
    OPS_SLOT_NAME_INT, /* u8 u16 i8 */
    OPS_NAME8_N,       /* u8 u8 */
    OPS_NAME8_N_CONST, /* u8 u8 u16 */
    OPS_ELEM,          /* u8 u8 u16 i8 i8 */
    OPS_PATH,          /* u8 u8 u16 i8 */
} ops_t;

static uint16_t u16_at(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static int32_t i32_at(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

/* by the opcodes from DGXT_I_JOINED on (code.h) */
// clang-format off
const uint8_t dgxt_joined[DGXT_I_COUNT - DGXT_I_JOINED][DGXT_JOINED_MAX] = {
#define J(op) [DGXT_I_##op - DGXT_I_JOINED]
    J(ADD_LLS)         = {DGXT_I_LOAD_L, DGXT_I_ADD_L},
    J(SUB_LLS)         = {DGXT_I_LOAD_L, DGXT_I_SUB_L},
    J(MUL_LLS)         = {DGXT_I_LOAD_L, DGXT_I_MUL_L},
    J(ADD_LLL)         = {DGXT_I_LOAD_L, DGXT_I_ADD_L, DGXT_I_STORE_L_VOID},
    J(MUL_LLL)         = {DGXT_I_LOAD_L, DGXT_I_MUL_L, DGXT_I_STORE_L_VOID},
    J(ADD_SLL)         = {DGXT_I_ADD_L, DGXT_I_STORE_L_VOID},
    J(ADD_LKS)         = {DGXT_I_LOAD_L, DGXT_I_ADD_K},
    J(SUB_LKS)         = {DGXT_I_LOAD_L, DGXT_I_SUB_K},
    J(MUL_LKS)         = {DGXT_I_LOAD_L, DGXT_I_MUL_K},
    J(ADD_LFS)         = {DGXT_I_LOAD_L, DGXT_I_ADD_KF},
    J(MUL_LFS)         = {DGXT_I_LOAD_L, DGXT_I_MUL_KF},
    J(MOD_SLS)         = {DGXT_I_LOAD_L, DGXT_I_MOD},
    J(MOVE_LL)         = {DGXT_I_LOAD_L, DGXT_I_STORE_L_VOID},
    J(LOAD_LL)         = {DGXT_I_LOAD_L, DGXT_I_LOAD_L},
    J(INCR_LL)         = {DGXT_I_LOAD_L, DGXT_I_INCR_L_VOID},
    J(LINDEX_LLS)      = {DGXT_I_LOAD_LIST_L, DGXT_I_LOAD_L, DGXT_I_INVOKE_CORE},
    J(LINDEX_LLA)      = {DGXT_I_LOAD_LIST_L, DGXT_I_LOAD_L, DGXT_I_INVOKE_CORE, DGXT_I_ADD},
    J(ELEM_LS)         = {DGXT_I_LOAD_L, DGXT_I_ELEM},
    J(ELEM_LLS)        = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_ELEM},
    J(ELEM_LL)         = {DGXT_I_LOAD_L, DGXT_I_ELEM, DGXT_I_STORE_L_VOID},
    J(ELEM_LLL)        = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_ELEM, DGXT_I_STORE_L_VOID},
    J(ELEM_LA)         = {DGXT_I_LOAD_L, DGXT_I_ELEM, DGXT_I_ADD},
    J(ELEM_LLA)        = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_ELEM, DGXT_I_ADD},
    J(ELEM_SET_LK)     = {DGXT_I_LOAD_L, DGXT_I_PUSH_INT, DGXT_I_ELEM},
    J(ELEM_SET_LL)     = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_ELEM},
    J(ELEM_SET_LLK)    = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_PUSH_INT, DGXT_I_ELEM},
    J(ELEM_SET_LLL)    = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_ELEM},
    J(ELEM_INCR_LK)    = {DGXT_I_LOAD_L, DGXT_I_PUSH_INT, DGXT_I_ELEM},
    J(ELEM_GET)        = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_ELEM_CALL, DGXT_I_INVOKE_C_K8},
    J(ELEM_PUT_K)      = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_PUSH_INT, DGXT_I_ELEM_CALL, DGXT_I_INVOKE_C8_V},
    J(ELEM_PUT_L)      = {DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_LOAD_L, DGXT_I_ELEM_CALL, DGXT_I_INVOKE_C8_V},
    J(LSET_LKL)        = {DGXT_I_LOAD_L, DGXT_I_PUSH_INT, DGXT_I_LSET_L, DGXT_I_POP},
    J(JUMP_CMP_SF)     = {DGXT_I_PUSH_FLOAT, DGXT_I_JUMP_CMP},
    J(JUMP_CMP_SL)     = {DGXT_I_LOAD_L, DGXT_I_JUMP_CMP},
    J(FOREACH_NEXT_LL) = {DGXT_I_FOREACH_NEXT_L, DGXT_I_STORE_L_VOID},
    J(INCR_JUMP_LK)    = {DGXT_I_INCR_L_K, DGXT_I_JUMP_CMP_LK},
    J(INCR_JUMP_LL)    = {DGXT_I_INCR_L_K, DGXT_I_JUMP_CMP_LL},
#undef J
};
// clang-format on

/* whether an ELEM on a local, of what and shape, is the one the joined op is made for */
static bool elem_joins(uint8_t op, uint32_t what, uint32_t shape)
{
    const bool two =
        op == DGXT_I_ELEM_LLS || op == DGXT_I_ELEM_LLL || op == DGXT_I_ELEM_LLA || op == DGXT_I_ELEM_SET_LLK || op == DGXT_I_ELEM_SET_LLL;
    if ((what & DGXT_ELEM_FORM) != DGXT_ELEM_LOCAL || dgxt_elem_values(shape) != (two ? 2 : 1) || !(shape & DGXT_ELEM_TWO) != !two) return false;
    what >>= DGXT_ELEM_SHIFT;
    if (op == DGXT_I_ELEM_INCR_LK) return what == DGXT_ELEM_INCR_VOID;
    if (op >= DGXT_I_ELEM_SET_LK) return what == DGXT_ELEM_STORE_VOID;
    return what == DGXT_ELEM_LOAD || what == DGXT_ELEM_LOAD_ZERO;
}

uint32_t dgxt_joined_len(const uint8_t *code, uint32_t size, uint32_t pc, uint8_t op)
{
    const uint8_t *of = dgxt_joined[op - DGXT_I_JOINED];
    dgxt_insn_t    in;
    uint32_t       at = pc;
    for (uint32_t i = 0; i < DGXT_JOINED_MAX && of[i]; i++, at += in.len) {
        /* the instructions after the first have the opcodes they stand for: no joined one begins among them */
        if (!dgxt_insn_decode(code, size, at, &in) || in.op != of[i] || (i && in.joined)) return 0;
        bool ok = true;
        switch (in.op) {
        case DGXT_I_ADD_K:
        case DGXT_I_SUB_K:
        case DGXT_I_MUL_K:
            ok = in.imm == (int8_t)in.imm;
            break;
        case DGXT_I_INVOKE_CORE:
            ok = in.a == DGXT_CORE_LINDEX && in.b == 2;
            break;
        case DGXT_I_ELEM:
            ok = in.a < 256 && elem_joins(op, in.b, in.cmp);
            break;
        case DGXT_I_ELEM_CALL:
            ok = in.a == (op != DGXT_I_ELEM_GET);
            break;
        case DGXT_I_INVOKE_C_K8:
            ok = in.b == 2;
            break;
        case DGXT_I_INVOKE_C8_V:
            ok = in.b == 3;
            break;
        case DGXT_I_FOREACH_NEXT_L:
            ok = in.a == 1 && in.counts[0] == 1;
            break;
        case DGXT_I_JUMP_CMP_LK:
        case DGXT_I_JUMP_CMP_LL:
            ok = in.a == code[pc + 1]; /* the local counted */
            break;
        default:
            break;
        }
        if (!ok) return 0;
    }
    return at - pc;
}

/*
 * The joined instruction that takes the most of those at pc, the first of
 * them first bytes long, its length in *len; 0 for none. Each stands for
 * two instructions at least: their opcodes tell most of them apart, and
 * only the few left are decoded.
 */
static uint8_t joins_at(const uint8_t *code, uint32_t size, uint32_t pc, uint32_t first, uint32_t *len)
{
    uint8_t  best   = 0;
    uint32_t second = pc + first < size ? code[pc + first] : DGXT_I_INVALID;
    *len            = 0;
    for (uint32_t op = DGXT_I_JOINED; op < DGXT_I_COUNT; op++) {
        const uint8_t *of = dgxt_joined[op - DGXT_I_JOINED];
        if (of[0] != code[pc] || of[1] != second) continue;
        uint32_t n = dgxt_joined_len(code, size, pc, (uint8_t)op);
        if (n > *len) *len = n, best = (uint8_t)op;
    }
    return best;
}

void dgxt_join(uint8_t *code, uint32_t size)
{
    dgxt_insn_t in;
    for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in);) {
        uint32_t len, next;
        uint8_t  op = joins_at(code, size, pc, in.len, &len);
        /* of two loads the second, as long as the first, is left to the instructions after it when it can be joined with them */
        if (op == DGXT_I_LOAD_LL) {
            uint8_t second = joins_at(code, size, pc + in.len, in.len, &next);
            if (second && second != DGXT_I_LOAD_LL) op = 0;
        }
        if (op) code[pc] = op;
        pc += op ? len : in.len;
    }
}

static ops_t layout(uint8_t op)
{
    if (op >= DGXT_I_OPK && op <= DGXT_I_BITOR_K) return OPS_I32;
    if (op >= DGXT_I_PARAM && op <= DGXT_I_FIELD) return op == DGXT_I_PARAM_INCR_K ? OPS_SLOT_NAME_INT : OPS_SLOT_NAME;
    switch (op) {
    case DGXT_I_PUSH_CONST:
    case DGXT_I_PUSH_HEAP:
    case DGXT_I_STRUCT:
        return OPS_CONST;
    case DGXT_I_PUSH_INT:
        return OPS_INT;
    case DGXT_I_POPN:
    case DGXT_I_PICK:
    case DGXT_I_CONCAT:
    case DGXT_I_LIST:
    case DGXT_I_LIST_CONCAT:
    case DGXT_I_LIST_ADD:
    case DGXT_I_INVOKE_DYN:
    case DGXT_I_FOREACH_START:
    case DGXT_I_ELEM_CALL:
        return OPS_N;
    case DGXT_I_JUMP:
    case DGXT_I_JUMP_TRUE:
    case DGXT_I_JUMP_FALSE:
        return OPS_TARGET;
    case DGXT_I_INVOKE_CORE:
        return OPS_CORE_N;
    case DGXT_I_INVOKE:
    case DGXT_I_INVOKE_C:
    case DGXT_I_INVOKE_C_V:
    case DGXT_I_TAILCALL:
    case DGXT_I_OBJ_NEW:
    case DGXT_I_OBJ_CREATE:
        return OPS_NAME_N;
    case DGXT_I_INVOKE_C_X:
    case DGXT_I_INVOKE_C_K:
    case DGXT_I_INVOKE_C_K_V:
        return OPS_NAME_N_CONST;
    case DGXT_I_INVOKE_C8:
    case DGXT_I_INVOKE_C8_V:
        return OPS_NAME8_N;
    case DGXT_I_INVOKE_C_K8:
    case DGXT_I_INVOKE_C_K8_V:
        return OPS_NAME8_N_CONST;
    case DGXT_I_INVOKE_CORE_X:
        return OPS_CORE;
    case DGXT_I_INVOKE_X:
        return OPS_NAME;
    case DGXT_I_PROC:
        return OPS_PROC;
    case DGXT_I_GLOBAL:
        return OPS_SLOT_NAME;
    case DGXT_I_FOREACH_NEXT:
        return OPS_FOREACH;
    case DGXT_I_CALL_FN:
        return OPS_FN_N;
    case DGXT_I_TRY_MATCH:
    case DGXT_I_CASE:
        return OPS_CONST_TGT;
    case DGXT_I_PUSH_I32:
    case DGXT_I_PUSH_FLOAT:
    case DGXT_I_LINDEX_K:
    case DGXT_I_MUL_KF:
    case DGXT_I_DIV_KF:
    case DGXT_I_ADD_KF:
    case DGXT_I_SUB_KF:
        return OPS_I32;
    case DGXT_I_JUMP_CMP:
        return OPS_CMP;
    case DGXT_I_JUMP_CMP_K:
        return OPS_I32_CMP;
    case DGXT_I_JUMP_CMP_LL:
        return OPS_SLOTS_CMP;
    case DGXT_I_JUMP_CMP_LK:
        return OPS_SLOT_I32_CMP;
    case DGXT_I_STORE_L_VOID:
    case DGXT_I_INCR_L_VOID:
    case DGXT_I_MUL_L:
    case DGXT_I_DIV_L:
    case DGXT_I_ADD_L:
    case DGXT_I_SUB_L:
    case DGXT_I_LSET_L:
    case DGXT_I_UPVAR_L:
        return OPS_SLOT;
    case DGXT_I_STORE_G_VOID:
    case DGXT_I_INCR_G_VOID:
    case DGXT_I_LSET_G:
        return OPS_NAME;
    case DGXT_I_INCR_L_K:
        return OPS_SLOT_INT;
    case DGXT_I_INCR_G_K:
        return OPS_NAME_INT;
    case DGXT_I_PAUSE:
        return OPS_FLAGS_I32;
    case DGXT_I_FOREACH_START_L:
    case DGXT_I_FOREACH_END_L:
    case DGXT_I_OBJVAR:
        return OPS_CORE_N;
    case DGXT_I_FOREACH_NEXT_L:
        return OPS_FOREACH;
    case DGXT_I_ELEM:
        return OPS_ELEM;
    case DGXT_I_PATH:
        return OPS_PATH;
    default:
        return OPS_NONE;
    }
}

/* the bytes an operand layout takes after the opcode */
static const uint8_t ops_len[] = {
    [OPS_NONE] = 0,      [OPS_CONST] = 2,         [OPS_INT] = 1,          [OPS_N] = 1,         [OPS_TARGET] = 2,
    [OPS_CORE_N] = 2,    [OPS_NAME_N] = 3,        [OPS_CORE] = 1,         [OPS_NAME] = 2,      [OPS_PROC] = 2,
    [OPS_SLOT_NAME] = 3, [OPS_FOREACH] = 3,       [OPS_FN_N] = 2,         [OPS_CONST_TGT] = 4, [OPS_I32] = 4,
    [OPS_SLOT] = 1,      [OPS_SLOT_INT] = 2,      [OPS_NAME_INT] = 3,     [OPS_CMP] = 3,       [OPS_I32_CMP] = 7,
    [OPS_SLOTS_CMP] = 5, [OPS_SLOT_I32_CMP] = 8,  [OPS_NAME_N_CONST] = 5, [OPS_FLAGS_I32] = 5, [OPS_SLOT_NAME_INT] = 4,
    [OPS_NAME8_N] = 2,   [OPS_NAME8_N_CONST] = 4, [OPS_ELEM] = 6,          [OPS_PATH] = 5,
};

bool dgxt_insn_decode(const uint8_t *code, uint32_t size, uint32_t pc, dgxt_insn_t *in)
{
    if (pc >= size) return false;
    const uint8_t *p  = code + pc;
    uint32_t       op = p[0], left = size - pc - 1;
    memset(in, 0, sizeof *in);
    in->target = DGXT_NONE16;
    if (op == DGXT_I_INVALID || op >= DGXT_I_COUNT) return false;
    if (dgxt_insn_joined((uint8_t)op)) {
        in->joined = (uint8_t)op;
        op         = dgxt_insn_first((uint8_t)op);
    }
    in->op = (uint8_t)op;

    if (op >= DGXT_I_VAR && op < DGXT_I_VAR_END) {
        uint32_t vop = (op - DGXT_I_VAR) / DGXT_FORMS, form = (op - DGXT_I_VAR) % DGXT_FORMS;
        uint32_t olen  = form == DGXT_FORM_S ? 0 : form == DGXT_FORM_G || form == DGXT_FORM_GE ? 2 : 1;
        bool     extra = vop == DGXT_VAR_APPEND || vop == DGXT_VAR_LAPPEND || vop == DGXT_VAR_UNSET;
        if (left < olen + extra) return false;
        in->len = (uint16_t)(1 + olen + extra);
        if (olen == 2) in->a = u16_at(p + 1);
        else if (olen == 1) in->a = p[1];
        if (extra) in->b = p[1 + olen];
        uint32_t named = form == DGXT_FORM_S || form == DGXT_FORM_LE || form == DGXT_FORM_GE;
        in->pop        = named;
        in->push       = 1;
        switch (vop) {
        case DGXT_VAR_STORE:
        case DGXT_VAR_INCR:
            in->pop += 1;
            break;
        case DGXT_VAR_APPEND:
        case DGXT_VAR_LAPPEND:
            in->pop += in->b;
            break;
        case DGXT_VAR_UNSET:
            in->push = 0;
            break;
        default:
            break;
        }
        in->need = in->pop;
        return true;
    }

    ops_t ops = layout((uint8_t)op);
    if (left < ops_len[ops]) return false;
    in->len = (uint16_t)(1 + ops_len[ops]);
    switch (ops) {
    case OPS_CONST:
    case OPS_NAME:
    case OPS_PROC:
        in->a = u16_at(p + 1);
        break;
    case OPS_INT:
        in->imm = (int8_t)p[1];
        break;
    case OPS_N:
    case OPS_CORE:
        in->a = p[1];
        break;
    case OPS_TARGET:
        in->target = u16_at(p + 1);
        in->flags |= DGXT_INSN_JUMPS;
        break;
    case OPS_CONST_TGT:
        in->a      = u16_at(p + 1);
        in->target = u16_at(p + 3);
        in->flags |= DGXT_INSN_JUMPS;
        break;
    case OPS_CORE_N:
    case OPS_FN_N:
        in->a = p[1];
        in->b = p[2];
        break;
    case OPS_NAME_N:
        in->a = u16_at(p + 1);
        in->b = p[3];
        break;
    case OPS_NAME_N_CONST:
        in->a   = u16_at(p + 1);
        in->b   = p[3];
        in->imm = u16_at(p + 4);
        break;
    case OPS_NAME8_N:
        in->a = p[1];
        in->b = p[2];
        break;
    case OPS_NAME8_N_CONST:
        in->a   = p[1];
        in->b   = p[2];
        in->imm = u16_at(p + 3);
        break;
    case OPS_FLAGS_I32:
        in->a   = p[1];
        in->imm = i32_at(p + 2);
        break;
    case OPS_SLOT_NAME:
        in->a = p[1];
        in->b = u16_at(p + 2);
        break;
    case OPS_SLOT_NAME_INT:
        in->a   = p[1];
        in->b   = u16_at(p + 2);
        in->imm = (int8_t)p[4];
        break;
    case OPS_FOREACH: {
        /* FOREACH_NEXT_L has the slot of its state after the count of lists */
        uint32_t l = op == DGXT_I_FOREACH_NEXT_L;
        in->a      = p[1];
        in->b      = l ? p[2] : 0;
        in->target = u16_at(p + 2 + l);
        in->flags |= DGXT_INSN_JUMPS;
        if (left < 3u + in->a + l) return false;
        in->counts = p + 4 + l;
        in->len    = (uint16_t)(4 + in->a + l);
        for (uint32_t j = 0; j < in->a; j++)
            in->push += in->counts[j];
        break;
    }
    case OPS_I32:
        in->imm = i32_at(p + 1);
        break;
    case OPS_SLOT:
        in->a = p[1];
        break;
    case OPS_SLOT_INT:
        in->a   = p[1];
        in->imm = (int8_t)p[2];
        break;
    case OPS_ELEM:
        in->b   = p[1];
        in->cmp = p[2];
        in->a   = u16_at(p + 3);
        in->imm = u16_at(p + 5);
        break;
    case OPS_PATH:
        in->b   = p[1];
        in->cmp = p[2];
        in->a   = u16_at(p + 3);
        in->imm = (int8_t)p[5];
        break;
    case OPS_NAME_INT:
        in->a   = u16_at(p + 1);
        in->imm = (int8_t)p[3];
        break;
    case OPS_CMP:
        in->cmp    = p[1];
        in->target = u16_at(p + 2);
        in->flags |= DGXT_INSN_JUMPS;
        break;
    case OPS_I32_CMP:
        in->imm    = i32_at(p + 1);
        in->cmp    = p[5];
        in->target = u16_at(p + 6);
        in->flags |= DGXT_INSN_JUMPS;
        break;
    case OPS_SLOTS_CMP:
        in->a      = p[1];
        in->b      = p[2];
        in->cmp    = p[3];
        in->target = u16_at(p + 4);
        in->flags |= DGXT_INSN_JUMPS;
        break;
    case OPS_SLOT_I32_CMP:
        in->a      = p[1];
        in->imm    = i32_at(p + 2);
        in->cmp    = p[6];
        in->target = u16_at(p + 7);
        in->flags |= DGXT_INSN_JUMPS;
        break;
    default:
        break;
    }

    switch (op) {
    case DGXT_I_PUSH_EMPTY:
    case DGXT_I_PUSH_CONST:
    case DGXT_I_PUSH_HEAP:
    case DGXT_I_PUSH_INT:
        in->push = 1;
        break;
    case DGXT_I_POP:
    case DGXT_I_LIST_ADD:
    case DGXT_I_JUMP_TRUE:
    case DGXT_I_JUMP_FALSE:
        in->pop = 1;
        break;
    case DGXT_I_POPN:
        in->pop = in->a;
        break;
    case DGXT_I_SWAP:
        in->pop = in->push = 2;
        break;
    case DGXT_I_PICK:
        in->push = 1;
        break;
    case DGXT_I_CONCAT:
    case DGXT_I_LIST:
    case DGXT_I_LIST_CONCAT:
    case DGXT_I_INVOKE_DYN:
        in->pop  = in->a;
        in->push = 1;
        break;
    case DGXT_I_JUMP:
        in->flags |= DGXT_INSN_ENDS;
        break;
    case DGXT_I_DONE:
    case DGXT_I_RETURN:
        in->pop = 1;
        in->flags |= DGXT_INSN_ENDS;
        break;
    case DGXT_I_BREAK:
    case DGXT_I_CONTINUE:
        in->flags |= DGXT_INSN_ENDS;
        break;
    case DGXT_I_TAILCALL:
        in->pop = in->b;
        in->flags |= DGXT_INSN_ENDS;
        break;
    case DGXT_I_TAILCALL_X:
        in->pop = 1;
        in->flags |= DGXT_INSN_ENDS;
        break;
    case DGXT_I_INVOKE_CORE:
    case DGXT_I_INVOKE:
    case DGXT_I_INVOKE_C:
    case DGXT_I_INVOKE_C_X:
    case DGXT_I_INVOKE_C_K:
    case DGXT_I_INVOKE_C8:
    case DGXT_I_INVOKE_C_K8:
    case DGXT_I_CALL_FN:
    case DGXT_I_OBJ_NEW:
    case DGXT_I_OBJ_CREATE:
        in->pop  = in->b;
        in->push = 1;
        break;
    case DGXT_I_INVOKE_C_V:
    case DGXT_I_INVOKE_C8_V:
    case DGXT_I_INVOKE_C_K_V:
    case DGXT_I_INVOKE_C_K8_V:
        in->pop = in->b;
        break;
    case DGXT_I_INVOKE_CORE_X:
    case DGXT_I_INVOKE_X:
    case DGXT_I_INVOKE_DYN_X:
    case DGXT_I_TRY_NUM:
        in->pop = in->push = 1;
        break;
    case DGXT_I_FOREACH_START:
        in->pop  = in->a;
        in->push = in->a + 1u;
        break;
    case DGXT_I_FOREACH_START_L:
        in->pop = in->a;
        break;
    case DGXT_I_OPTIONS:
        in->pop  = 1;
        in->push = 2;
        break;
    case DGXT_I_OUTCOME:
        in->pop  = 1;
        in->push = 2;
        break;
    case DGXT_I_DURING:
        in->pop  = 5;
        in->push = 3;
        break;
    case DGXT_I_RAISE:
        in->pop  = 3;
        in->push = 1;
        break;
    case DGXT_I_PUSH_I32:
    case DGXT_I_PUSH_FLOAT:
        in->push = 1;
        break;
    case DGXT_I_JUMP_CMP:
        in->pop = 2;
        break;
    case DGXT_I_JUMP_CMP_K:
    case DGXT_I_STORE_L_VOID:
    case DGXT_I_STORE_G_VOID:
    case DGXT_I_INCR_L_VOID:
    case DGXT_I_INCR_G_VOID:
    case DGXT_I_UPVAR_L:
        in->pop = 1;
        break;
    case DGXT_I_LSET_L:
    case DGXT_I_LSET_G:
        in->pop  = 2;
        in->push = 1;
        break;
    case DGXT_I_LINDEX_K:
    case DGXT_I_LLENGTH:
    case DGXT_I_MUL_KF:
    case DGXT_I_DIV_KF:
    case DGXT_I_ADD_KF:
    case DGXT_I_SUB_KF:
    case DGXT_I_MUL_L:
    case DGXT_I_DIV_L:
    case DGXT_I_ADD_L:
    case DGXT_I_SUB_L:
        in->pop = in->push = 1;
        break;
    case DGXT_I_PAUSE:
        in->push = !(in->a & DGXT_PAUSE_VOID);
        break;
    case DGXT_I_ELEM:
        in->pop  = dgxt_elem_values(in->cmp) + (in->b >> DGXT_ELEM_SHIFT >= DGXT_ELEM_LOAD_ELSE);
        in->push = in->b >> DGXT_ELEM_SHIFT < DGXT_ELEM_STORE_VOID;
        break;
    case DGXT_I_PATH: {
        const uint32_t what = (in->b & ~DGXT_PATH_LIST) >> DGXT_ELEM_SHIFT;
        in->pop             = (in->cmp & 15) + (what >= DGXT_ELEM_LOAD_ELSE);
        in->push            = what < DGXT_ELEM_STORE_VOID;
        break;
    }
    default:
        /* PARAM_SET, _SET_VOID and _INCR pop a value; PARAM, PARAM_SET, PARAM_INCR and FIELD push one */
        if (op >= DGXT_I_PARAM && op <= DGXT_I_FIELD) in->pop = 0x0eu >> (op - DGXT_I_PARAM) & 1, in->push = 0x2bu >> (op - DGXT_I_PARAM) & 1;
        else if (op >= DGXT_I_NEG && op <= DGXT_I_BITNOT) in->pop = in->push = 1;
        else if (op >= DGXT_I_POW && op <= DGXT_I_BITOR) in->pop = 2, in->push = 1;
        else if (op >= DGXT_I_OPK && op <= DGXT_I_BITOR_K) in->pop = in->push = 1;
        break;
    }
    /*
     * what lies under the values it takes: the n lists under the count, the value PICK copies, the list LIST_ADD adds
     * to, the code TRY_MATCH reads, the string CASE compares
     */
    in->need = op == DGXT_I_FOREACH_NEXT ? in->a + 1u
             : op == DGXT_I_PICK         ? in->a + 1u
             : op == DGXT_I_LIST_ADD     ? in->a + 2u
             : op == DGXT_I_ELEM_CALL    ? in->a + 2u
             : op == DGXT_I_TRY_MATCH    ? 1u
             : op == DGXT_I_CASE         ? 1u
                                         : in->pop;
    return true;
}

/* ---- Opening a module --------------------------------------------------- */

typedef struct
{
    dgxt_unit_error_t *err;
    const dgxt_unit_t *u;
    uint16_t          *depth;  /* for each byte of the block being checked: the depth there, or UNSEEN, NOT_YET */
    uint16_t          *work;   /* places reached whose instructions are still to be followed */
    uint16_t          *open;   /* ranges whose enclosing range is not met yet */
    uint16_t          *parent; /* for each range of the block, the range that holds it next, or DGXT_NONE16 */
    uint32_t          *seen;   /* a bit for each 4 bytes of the module: a string there has been checked */
    uint32_t          *inner;  /* a bit for each 4 bytes of the module: they lie in a string checked, after its first 4 */
    uint32_t           nwork;
    uint32_t           nparams; /* the most variables in the owner a class has */
    /* where the tables of the blocks checked so far end, of their code and data, of their lines, of their commands */
    uint32_t code_end, lines_end, cmds_end;
} check_t;

/* the most variables in the owner a class of the module has, which PARAM and its forms may name: those of an object a script makes are none */
static uint32_t owner_params(const dgxt_unit_t *u)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < u->head->nclasses; i++)
        if (u->classes[i].nparams > n && u->classes[i].flags == DGXT_CLASS_OWNER) n = u->classes[i].nparams;
    return n;
}

static bool bad(check_t *k, const char *what, uint32_t block, uint32_t addr)
{
    if (k->err) {
        k->err->what   = what;
        k->err->block  = block;
        k->err->addr   = addr;
        k->err->format = 0;
    }
    return false;
}

/* whether count records of size bytes at offset lie inside the module, at an offset divisible by align */
static bool inside(const dgxt_unit_t *u, uint32_t offset, uint32_t count, uint32_t size, uint32_t align)
{
    if (offset % align) return false;
    if (offset > u->size) return false;
    uint64_t bytes = (uint64_t)count * size;
    return bytes <= u->size - offset;
}

static inline bool bit_of(const uint32_t *bits, uint32_t i)
{
    return bits[i / 32] >> i % 32 & 1;
}

/*
 * A module string at offset: its record, its text and the NUL after it
 * inside the module, the number it carries the one its text reads as, the
 * reserved bytes 0. A string several lists share is checked once; two
 * strings never overlap, so that each byte of the module is read for one
 * string at most, as each string has its own place in a module the
 * compiler makes.
 */
static bool good_str(check_t *k, uint32_t offset)
{
    const dgxt_unit_t *u = k->u;
    if (!inside(u, offset, 1, sizeof(dgxt_ustr_t), 4)) return false;
    uint32_t bit = offset / 4;
    if (bit_of(k->seen, bit)) return true;
    const dgxt_ustr_t *s   = (const dgxt_ustr_t *)(const void *)(u->base + offset);
    uint64_t           end = (uint64_t)offset + sizeof *s + s->len;
    if (end >= u->size || u->base[end] || s->reserved[0] || s->reserved[1]) return false;
    /* no string checked holds its start, and none starts in it or holds the rest of it */
    uint32_t last = (uint32_t)(end / 4);
    if (bit_of(k->inner, bit)) return false;
    for (uint32_t i = bit + 1; i <= last; i++)
        if (bit_of(k->seen, i) || bit_of(k->inner, i)) return false;
    dgxt_num_t   num;
    dgxt_value_t v;
    dgxt_num_parse(dgxt_ustr_bytes(s), s->len, &num);
    if (s->num != num.kind + 1u || s->exact != (dgxt_exact_number(dgxt_ustr_bytes(s), s->len, &v) ? v.kind : 0)) return false;
    if (num.kind == DGXT_NUM_INT ? s->i != num.i : num.kind == DGXT_NUM_FLOAT ? memcmp(&s->f, &num.f, sizeof num.f) : s->i != 0) return false;
    k->seen[bit / 32] |= 1u << bit % 32;
    for (uint32_t i = bit + 1; i <= last; i++)
        k->inner[i / 32] |= 1u << i % 32;
    return true;
}

/* a string constant k */
static bool str_const(const dgxt_unit_t *u, uint32_t k)
{
    return k < u->head->nconsts && DGXT_CONST_KIND(u->consts[k]) == DGXT_CONST_STR;
}

static bool check_consts(check_t *k)
{
    const dgxt_unit_t *u = k->u;
    /* the list checked last, and where its elements end: constants that share a list follow one another, by its offset */
    uint32_t list = UINT32_MAX, list_end = 0;
    for (uint32_t i = 0, last = 0; i < u->head->nconsts; i++) {
        uint32_t e = u->consts[i], offset = DGXT_CONST_OFFSET(e);
        /* in the order of their offsets, by which a light context finds the strings and lists it keeps */
        if (offset < last) return bad(k, "constants out of order", UINT32_MAX, i);
        last = offset;
        switch (DGXT_CONST_KIND(e)) {
        case DGXT_CONST_STR:
            if (!good_str(k, offset)) return bad(k, "bad string constant", UINT32_MAX, i);
            break;
        case DGXT_CONST_LIST: {
            /* a list is checked once, and lists never overlap: the elements are read once each, as the strings are */
            if (offset == list) break;
            if (offset < list_end || !inside(u, offset, 1, sizeof(dgxt_ulist_t), 4)) return bad(k, "bad list constant", UINT32_MAX, i);
            const dgxt_ulist_t *l = (const dgxt_ulist_t *)(const void *)(u->base + offset);
            if (!inside(u, offset + (uint32_t)sizeof *l, l->count, 4, 4)) return bad(k, "bad list constant", UINT32_MAX, i);
            const int32_t *items = (const int32_t *)(const void *)(l + 1);
            for (uint32_t j = 0; j <= l->count; j++) {
                int64_t at = (int64_t)offset + (j < l->count ? items[j] : l->text);
                if (at < 0 || at > UINT32_MAX || !good_str(k, (uint32_t)at)) return bad(k, "bad list constant", UINT32_MAX, i);
            }
            list     = offset;
            list_end = offset + (uint32_t)sizeof *l + 4u * l->count;
            break;
        }
        case DGXT_CONST_CODE: {
            /* a word run as a body, a script or an expression; never the body of a procedure, which needs a call */
            uint32_t block = inside(u, offset, 1, 4, 4) ? *(const uint32_t *)(const void *)(u->base + offset) : UINT32_MAX;
            if (block >= u->head->nblocks || u->blocks[block].kind == DGXT_BLOCK_PROC) return bad(k, "bad code constant", UINT32_MAX, i);
            break;
        }
        case DGXT_CONST_CELLS: {
            /* numbers for the words of a command in C, each an integer or a float that is no NaN, its reserved bytes 0 */
            uint32_t count = inside(u, offset, 1, 4, 4) ? *(const uint32_t *)(const void *)(u->base + offset) : 0;
            if (!count || count > DGX_TCL_WORDS_MAX || !inside(u, offset + 4, count, sizeof(dgxt_ucell_t), 4))
                return bad(k, "bad cells", UINT32_MAX, i);
            const dgxt_ucell_t *cell = (const dgxt_ucell_t *)(const void *)(u->base + offset + 4);
            for (uint32_t j = 0; j < count; j++) {
                float f;
                memcpy(&f, &cell[j].bits, sizeof f);
                if (cell[j].reserved8 || cell[j].reserved16 || (cell[j].kind != DGXT_CELL_INT && (cell[j].kind != DGXT_CELL_FLOAT || f != f)))
                    return bad(k, "bad cells", UINT32_MAX, i);
            }
            break;
        }
        default:
            return bad(k, "bad constant", UINT32_MAX, i);
        }
    }
    return true;
}

uint32_t dgxt_unit_frame_locals(const dgxt_unit_t *u, uint32_t block)
{
    const dgxt_block_t *b = &u->blocks[block];
    if (b->kind == DGXT_BLOCK_PROC) return b->nlocals;
    if ((b->kind == DGXT_BLOCK_BODY || b->kind == DGXT_BLOCK_EXPR) && b->parent != DGXT_NONE16) return u->blocks[b->parent].nlocals;
    return 0;
}

/* whether name n is of kind kind */
static bool name_is(const dgxt_unit_t *u, uint32_t n, dgxt_name_kind_t kind)
{
    return n < u->head->nnames && u->names[n].kind == kind;
}

/* whether name n is that of a command in C, or of a subcommand of a class, which INVOKE_C and its forms call */
static bool name_native(const dgxt_unit_t *u, uint32_t n)
{
    return (name_is(u, n, DGXT_NAME_COMMAND) && u->names[n].sig) || name_is(u, n, DGXT_NAME_METHOD);
}

/* the operands of an instruction against the tables of the module and the block */
static const char *check_operands(const dgxt_unit_t *u, uint32_t block, const dgxt_insn_t *in)
{
    uint32_t locals = dgxt_unit_frame_locals(u, block);
    uint8_t  op     = in->op;
    if (op >= DGXT_I_VAR && op < DGXT_I_VAR_END) {
        uint32_t form = (op - DGXT_I_VAR) % DGXT_FORMS, vop = (op - DGXT_I_VAR) / DGXT_FORMS;
        if ((form == DGXT_FORM_L || form == DGXT_FORM_LE) && in->a >= locals) return "local out of range";
        if ((form == DGXT_FORM_G || form == DGXT_FORM_GE) && !name_is(u, in->a, DGXT_NAME_VARIABLE)) return "bad variable name";
        if (vop == DGXT_VAR_APPEND && !in->b) return "bad count";
        if (vop == DGXT_VAR_UNSET && in->b > DGXT_UNSET_NOCOMPLAIN) return "bad flags";
        return NULL;
    }
    switch (op) {
    case DGXT_I_PUSH_CONST:
        /* cells are only words of a command in C */
        return in->a < u->head->nconsts && dgxt_unit_const_kind(u, in->a) != DGXT_CONST_CELLS ? NULL : "constant out of range";
    case DGXT_I_PUSH_HEAP:
        /* the string of the interpreter the module keeps for a string or a list constant */
        return in->a < u->head->nconsts && dgxt_unit_const_kind(u, in->a) <= DGXT_CONST_LIST ? NULL : "constant out of range";
    case DGXT_I_POPN:
    case DGXT_I_LIST_CONCAT:
    case DGXT_I_INVOKE_DYN:
    case DGXT_I_FOREACH_START:
        return in->a ? NULL : "bad count";
    case DGXT_I_CONCAT:
        return in->a >= 2 ? NULL : "bad count";
    case DGXT_I_INVOKE_CORE:
    case DGXT_I_INVOKE_CORE_X:
        /* a command that takes scripts runs only compiled, and one that puts up frames of its own only by INVOKE_DYN */
        return in->a < DGXT_CORE_COUNT && !(dgxt_core[in->a].flags & (DGXT_CORE_COMPILED | DGXT_CORE_DYN)) ? NULL : "bad core command";
    case DGXT_I_TAILCALL:
    case DGXT_I_TAILCALL_X:
        /* the frame that ends is that of a procedure */
        if (u->blocks[block].kind != DGXT_BLOCK_PROC) return "tailcall outside a procedure";
        if (op == DGXT_I_TAILCALL_X) return NULL;
        /* fall through */
    case DGXT_I_INVOKE:
    case DGXT_I_INVOKE_X: {
        /*
         * a name with a signature is that of a command in C, which only INVOKE_C calls: its link is of another kind; next
         * is no tailcall; my or next of a method in C, which a module with classes alone has, only INVOKE_X, with the
         * words of the list on top: the link of its name is that of a command in C too, which INVOKE reads as a procedure
         */
        uint32_t kind = in->a < u->head->nnames ? u->names[in->a].kind : UINT32_MAX;
        return (kind == DGXT_NAME_COMMAND && !u->names[in->a].sig) || kind == DGXT_NAME_PROC || kind == DGXT_NAME_OWN || kind == DGXT_NAME_SLOT ||
                       (op != DGXT_I_TAILCALL && kind == DGXT_NAME_NEXT) || (op == DGXT_I_INVOKE_X && kind == DGXT_NAME_METHOD && u->head->nclasses)
                 ? NULL
                 : "bad command name";
    }
    case DGXT_I_INVOKE_C:
    case DGXT_I_INVOKE_C8:
    case DGXT_I_INVOKE_C_V:
    case DGXT_I_INVOKE_C8_V:
        if (!name_native(u, in->a)) return "bad command name";
        return in->b <= DGX_TCL_WORDS_MAX ? NULL : "bad count";
    case DGXT_I_INVOKE_C_K:
    case DGXT_I_INVOKE_C_K8:
    case DGXT_I_INVOKE_C_K_V:
    case DGXT_I_INVOKE_C_K8_V:
        if (!name_native(u, in->a)) return "bad command name";
        if ((uint32_t)in->imm >= u->head->nconsts || dgxt_unit_const_kind(u, (uint32_t)in->imm) != DGXT_CONST_CELLS) return "bad cells";
        return in->b + *dgxt_unit_cells(u, (uint32_t)in->imm) <= DGX_TCL_WORDS_MAX ? NULL : "bad count";
    case DGXT_I_INVOKE_C_X: {
        /* the string tells each word apart, by the kinds of dgxt_cword_t */
        if (!name_native(u, in->a)) return "bad command name";
        if ((uint32_t)in->imm >= u->head->nconsts || dgxt_unit_const_kind(u, (uint32_t)in->imm) != DGXT_CONST_STR) return "bad shape";
        const dgxt_ustr_t *shape = dgxt_unit_str(u, (uint32_t)in->imm);
        if (shape->len != in->b) return "bad shape";
        for (uint32_t i = 0; i < shape->len; i++)
            if ((uint8_t)dgxt_ustr_bytes(shape)[i] >= DGXT_CWORD_OPTION + DGX_TCL_WORDS_MAX) return "bad shape";
        return NULL;
    }
    case DGXT_I_PROC:
        return in->a < u->head->nprocs ? NULL : "procedure out of range";
    case DGXT_I_STRUCT: {
        /* the name, then a name and a default value for each field */
        if (in->a >= u->head->nconsts || dgxt_unit_const_kind(u, in->a) != DGXT_CONST_LIST) return "bad struct type";
        uint32_t n = dgxt_unit_list(u, in->a)->count;
        return n >= 3 && n % 2 && n <= 1 + 2 * DGXT_MAX_FIELDS ? NULL : "bad struct type";
    }
    case DGXT_I_GLOBAL:
        if (in->a >= locals) return "local out of range";
        return name_is(u, in->b, DGXT_NAME_VARIABLE) ? NULL : "bad variable name";
    case DGXT_I_FOREACH_NEXT_L:
    case DGXT_I_FOREACH_START_L:
    case DGXT_I_FOREACH_END_L:
        /* the lists and the count of turns, n + 1 locals from slot on */
        if (in->b + (uint32_t)in->a >= locals) return "local out of range";
        if (op != DGXT_I_FOREACH_NEXT_L) return in->a ? NULL : "bad count";
        /* fall through */
    case DGXT_I_FOREACH_NEXT:
        if (!in->a) return "bad count";
        for (uint32_t j = 0; j < in->a; j++)
            if (!in->counts[j]) return "bad count";
        return NULL;
    case DGXT_I_CALL_FN:
        if (in->a >= DGXT_FN_COUNT || in->a == DGXT_FN_INT64) return "bad function";
        if (in->b < dgxt_fns[in->a].min || (dgxt_fns[in->a].max != DGXT_FN_ANY && in->b > dgxt_fns[in->a].max)) return "bad count";
        return NULL;
    case DGXT_I_TRY_MATCH: {
        /* a code, then for an error the words of a pattern of trap */
        if (in->a >= u->head->nconsts || dgxt_unit_const_kind(u, in->a) != DGXT_CONST_LIST) return "bad handler";
        const dgxt_ulist_t *l = dgxt_unit_list(u, in->a);
        if (!l->count) return "bad handler";
        const dgxt_ustr_t *code = dgxt_ulist_item(l, 0);
        if (code->num != DGXT_NUM_INT + 1u || (l->count > 1 && code->i != 1)) return "bad handler";
        return NULL;
    }
    case DGXT_I_CASE:
        return str_const(u, in->a) ? NULL : "bad pattern";
    case DGXT_I_STORE_L_VOID:
    case DGXT_I_INCR_L_VOID:
    case DGXT_I_INCR_L_K:
    case DGXT_I_MUL_L:
    case DGXT_I_DIV_L:
    case DGXT_I_ADD_L:
    case DGXT_I_SUB_L:
    case DGXT_I_LSET_L:
    case DGXT_I_UPVAR_L:
        return in->a < locals ? NULL : "local out of range";
    case DGXT_I_STORE_G_VOID:
    case DGXT_I_INCR_G_VOID:
    case DGXT_I_INCR_G_K:
    case DGXT_I_LSET_G:
        return name_is(u, in->a, DGXT_NAME_VARIABLE) ? NULL : "bad variable name";
    case DGXT_I_ELEM_CALL:
        return in->a <= 1 ? NULL : "bad flags";
    case DGXT_I_ELEM: {
        uint32_t form = in->b & DGXT_ELEM_FORM, shape = in->cmp, sign = shape & DGXT_ELEM_SIGN, second = shape >> 2 & DGXT_ELEM_SIGN;
        if (in->b >> DGXT_ELEM_SHIFT >= DGXT_ELEM_WHATS || form > DGXT_ELEM_NAMED) return "bad flags";
        if (sign == 3 || second == 3 || (!(shape & DGXT_ELEM_TWO) && (shape & ~DGXT_ELEM_ADD) > DGXT_ELEM_MINUS)) return "bad shape";
        /* a constant is added where the shape tells of one, to a value alone, and only there it is not 0 */
        for (uint32_t k = 0; k < 2; k++) {
            const uint32_t added = in->imm >> 8 * k & 0xff;
            if (!added != !(shape & DGXT_ELEM_ADD << k) || added == 0x80 || (added && (k ? second : sign))) return "bad shape";
        }
        if (form == DGXT_ELEM_LOCAL) return in->a < locals ? NULL : "local out of range";
        return (form == DGXT_ELEM_GLOBAL ? name_is(u, in->a, DGXT_NAME_VARIABLE) : str_const(u, in->a)) ? NULL : "bad variable name";
    }
    case DGXT_I_PATH: {
        const uint32_t form = in->b & DGXT_ELEM_FORM, what = (in->b & ~DGXT_PATH_LIST) >> DGXT_ELEM_SHIFT, steps = in->cmp & 15, at = in->cmp >> 4;
        if (what >= DGXT_ELEM_WHATS || form > DGXT_ELEM_NAMED || ((in->b & DGXT_PATH_LIST) && what != DGXT_ELEM_LOAD)) return "bad flags";
        if (!steps || steps > DGXT_PATH_MAX || (in->imm ? at >= steps || in->imm == INT8_MIN : at)) return "bad shape";
        if (form == DGXT_ELEM_LOCAL) return in->a < locals ? NULL : "local out of range";
        return (form == DGXT_ELEM_GLOBAL ? name_is(u, in->a, DGXT_NAME_VARIABLE) : str_const(u, in->a)) ? NULL : "bad variable name";
    }
    case DGXT_I_PAUSE:
        return in->a <= (DGXT_PAUSE_NEXT | DGXT_PAUSE_VOID) ? NULL : "bad flags";
    case DGXT_I_PARAM:
    case DGXT_I_PARAM_SET:
    case DGXT_I_PARAM_SET_VOID:
    case DGXT_I_PARAM_INCR:
    case DGXT_I_PARAM_INCR_K:
        /* below the variables of the class with the most, which check_code() sees */
        return NULL;
    case DGXT_I_FIELD:
        return name_is(u, in->b, DGXT_NAME_FIELD) ? NULL : "bad field";
    case DGXT_I_OBJVAR:
        /* in the frame of a method of a class of objects, which the loading checks */
        return in->a < locals ? NULL : "local out of range";
    case DGXT_I_MUL_KF:
    case DGXT_I_DIV_KF:
    case DGXT_I_ADD_KF:
    case DGXT_I_SUB_KF: {
        /* a float the compiler writes is never NaN */
        float f;
        memcpy(&f, &in->imm, sizeof f);
        return f == f ? NULL : "bad float";
    }
    case DGXT_I_JUMP_CMP_LL:
        if (in->b >= locals) return "local out of range";
        /* fall through */
    case DGXT_I_JUMP_CMP_LK:
        if (in->a >= locals) return "local out of range";
        /* fall through */
    case DGXT_I_JUMP_CMP:
    case DGXT_I_JUMP_CMP_K:
        return in->cmp <= (DGXT_CMP_GE | DGXT_CMP_ALL) ? NULL : "bad comparison";
    default:
        return NULL;
    }
}

#define UNSEEN  0xffffu /* depth[]: not the start of an instruction */
#define NOT_YET 0xfffeu /* the start of an instruction no path has reached yet */

_Static_assert(DGXT_MAX_STACK < NOT_YET, "a depth is never taken for a mark");

/*
 * Gives place addr the depth d, and puts it among the places to follow
 * when no path has reached it before: NULL, or what is wrong.
 */
static const char *reach(check_t *k, const dgxt_block_t *b, uint32_t addr, uint32_t d)
{
    if (addr >= b->size || k->depth[addr] == UNSEEN) return "bad jump";
    if (d > b->stack) return "stack deeper than declared";
    if (k->depth[addr] == NOT_YET) {
        k->depth[addr]      = (uint16_t)d;
        k->work[k->nwork++] = (uint16_t)addr;
        return NULL;
    }
    return k->depth[addr] == d ? NULL : "stack depths differ";
}

/* the instructions in [from, to) of a range of depth depth never leave the stack below it, even halfway */
static bool range_span(check_t *k, uint32_t bi, uint32_t from, uint32_t to, uint32_t depth)
{
    const dgxt_block_t *b    = &k->u->blocks[bi];
    const uint8_t      *code = dgxt_unit_code(k->u, bi);
    dgxt_insn_t         in;
    for (uint32_t pc = from; pc < to; pc++) {
        uint32_t d = k->depth[pc];
        if (d >= NOT_YET) continue;
        dgxt_insn_decode(code, b->size, pc, &in);
        if (d - in.pop < depth) return bad(k, "stack below a range", bi, pc);
    }
    return true;
}

/*
 * The ranges of a block: each well formed, in the order of their ends, an
 * inner one before the one that holds it, overlapping only by nesting, an
 * inner one at least as deep. Walked so, each byte is looked at once, by
 * its innermost range, whose depth is then the deepest around it.
 */
static bool check_ranges(check_t *k, uint32_t bi)
{
    const dgxt_block_t *b     = &k->u->blocks[bi];
    const dgxt_range_t *r     = dgxt_block_ranges(k->u, b);
    uint32_t            nopen = 0;
    for (uint32_t i = 0; i < b->nranges; i++) {
        const dgxt_range_t *x = &r[i];
        if (i && (r[i - 1].end > x->end || (r[i - 1].end == x->end && r[i - 1].start < x->start))) return bad(k, "ranges out of order", bi, x->start);
        uint32_t first = nopen;
        while (first && r[k->open[first - 1]].start >= x->start)
            first--;
        if (first && r[k->open[first - 1]].end > x->start) return bad(k, "ranges out of order", bi, x->start);
        uint32_t at  = x->start;
        k->parent[i] = DGXT_NONE16;
        for (uint32_t j = first; j < nopen; j++) {
            const dgxt_range_t *inner = &r[k->open[j]];
            if (inner->depth < x->depth) return bad(k, "range deeper than a range in it", bi, inner->start);
            if (!range_span(k, bi, at, inner->start, x->depth)) return false;
            at                    = inner->end;
            k->parent[k->open[j]] = (uint16_t)i;
        }
        if (!range_span(k, bi, at, x->end, x->depth)) return false;
        nopen            = first;
        k->open[nopen++] = (uint16_t)i;
    }
    return true;
}

#define FREE    0xffffu /* check_info(): an address no target names */
#define PENDING 0xfffeu /* one a target names, no range found holding yet */

/* the smallest address from a on that a target names and no range holds yet, or size; the next of those it passes are made to skip them */
static uint32_t pending_from(uint16_t *next, const uint16_t *found, uint32_t size, uint32_t a)
{
    uint32_t r = a;
    while (r < size && (r = next[r]) < size && found[r] != PENDING)
        r++;
    if (r > size) r = size;
    for (uint32_t s = a; s < size && s < r;) {
        uint32_t n = next[s];
        next[s]    = (uint16_t)r;
        s          = n + 1u;
    }
    return r;
}

/*
 * The place a range of a script names, its target, is outside it, and is
 * held by exactly the ranges that hold the range itself, which come after
 * it: the executor goes on to those ranges with the error said to be at the
 * target. So the range innermost at the target is the one that holds the
 * range next. Found for all targets at once, in time linear in the block:
 * the ranges in their order, inner first, each takes the addresses it holds
 * that no range took before it; the addresses and the places to resume are
 * the arrays of the walk of the code, free now.
 */
static bool check_info(check_t *k, uint32_t bi)
{
    const dgxt_block_t *b     = &k->u->blocks[bi];
    const dgxt_range_t *r     = dgxt_block_ranges(k->u, b);
    uint16_t           *found = k->depth, *next = k->work;
    uint32_t            size = b->size, targets = 0;
    for (uint32_t a = 0; a < size; a++)
        found[a] = FREE;
    for (uint32_t i = 0; i < b->nranges; i++)
        if (r[i].kind == DGXT_RANGE_INFO && r[i].target != DGXT_NONE16) found[r[i].target] = PENDING, targets++;
    if (!targets) return true;
    if (b->nranges >= PENDING) return bad(k, "bad range", bi, 0);
    for (uint32_t a = size, n = size; a--;) {
        if (found[a] == PENDING) n = a;
        next[a] = (uint16_t)n;
    }
    for (uint32_t i = 0; i < b->nranges; i++)
        for (uint32_t a = pending_from(next, found, size, r[i].start); a < r[i].end; a = pending_from(next, found, size, a + 1))
            found[a] = (uint16_t)i;
    for (uint32_t i = 0; i < b->nranges; i++) {
        if (r[i].kind != DGXT_RANGE_INFO || r[i].target == DGXT_NONE16) continue;
        uint32_t innermost = found[r[i].target] == PENDING ? DGXT_NONE16 : found[r[i].target];
        if (innermost != k->parent[i]) return bad(k, "bad range", bi, r[i].start);
    }
    return true;
}

/*
 * The instructions of block bi, each with its operands in their tables,
 * and the depth of the stack at each along every path from where execution
 * may begin: in k->depth, a depth, UNSEEN inside an instruction, NOT_YET at
 * an instruction no path reaches.
 */
static bool walk_code(check_t *k, uint32_t bi)
{
    const dgxt_unit_t  *u     = k->u;
    const dgxt_block_t *b     = &u->blocks[bi];
    const uint8_t      *code  = dgxt_unit_code(u, bi);
    const dgxt_range_t *r     = dgxt_block_ranges(u, b);
    uint32_t            size  = b->size;
    uint16_t           *depth = k->depth;
    const char         *why;
    dgxt_insn_t         in;

    /* every byte is part of an instruction, and every operand is in its table */
    if (!size) return bad(k, "empty block", bi, 0);
    for (uint32_t pc = 0; pc < size; pc++)
        depth[pc] = UNSEEN;
    for (uint32_t pc = 0; pc < size; pc += in.len) {
        if (!dgxt_insn_decode(code, size, pc, &in)) return bad(k, "bad instruction", bi, pc);
        why = check_operands(u, bi, &in);
        /* the executor reads the operands of all the instructions a joined one stands for: they follow it, each checked in its turn */
        if (!why && in.joined && !dgxt_joined_len(code, size, pc, in.joined)) why = "bad joined instruction";
        /* a variable of a class in the owner: the loading of a module with such variables checks it against the class of the method */
        if (!why && in.op >= DGXT_I_PARAM && in.op <= DGXT_I_PARAM_INCR_K && in.a >= k->nparams) why = "bad parameter";
        if (why) return bad(k, why, bi, pc);
        depth[pc] = NOT_YET;
    }

    /* the places execution may begin: the start, and where exception ranges go */
    k->nwork = 0;
    if ((why = reach(k, b, 0, 0))) return bad(k, why, bi, 0);
    for (uint32_t i = 0; i < b->nranges; i++) {
        const dgxt_range_t *x = &r[i];
        if (x->kind > DGXT_RANGE_INFO || (x->kind == DGXT_RANGE_INFO ? x->what >= DGXT_INFO_COUNT : x->what != 0) || x->start >= x->end ||
            x->end > size || depth[x->start] == UNSEEN || (x->end < size && depth[x->end] == UNSEEN))
            return bad(k, "bad range", bi, x->start);
        if (x->kind == DGXT_RANGE_INFO) {
            /* an arm of switch keeps its pattern under its stack */
            if (x->what == DGXT_INFO_SWITCH_ARM && !x->depth) return bad(k, "bad range", bi, x->start);
            /* no exception goes on there: the place an error is said to be at, an instruction of the block */
            if (x->target != DGXT_NONE16 && (x->target >= size || depth[x->target] == UNSEEN)) return bad(k, "bad range", bi, x->start);
            continue;
        }
        uint32_t entry = x->kind == DGXT_RANGE_CATCH ? x->depth + 2u : x->depth;
        if ((why = reach(k, b, x->target, entry))) return bad(k, why, bi, x->target);
        if (x->kind == DGXT_RANGE_LOOP && x->target2 != DGXT_NONE16 && (why = reach(k, b, x->target2, entry))) return bad(k, why, bi, x->target2);
    }

    /* the depth of the stack along every path: each place is followed once */
    while (k->nwork) {
        uint32_t pc = k->work[--k->nwork], d = depth[pc];
        dgxt_insn_decode(code, size, pc, &in);
        if (d < in.need) return bad(k, "stack underflow", bi, pc);
        uint32_t after = d - in.pop;
        if (after + in.push > b->stack) return bad(k, "stack deeper than declared", bi, pc);
        /*
         * A command in C that asks for something has a frame above its words, which the executor does not check room
         * for; the cells of INVOKE_C_K lie on the stack then, and on a computer always.
         */
        if (dgxt_op_laid_call(in.op) && d + (dgxt_op_cells_call(in.op) ? *dgxt_unit_cells(u, (uint32_t)in.imm) : 0) + DGXT_NATIVE_CELLS > b->stack)
            return bad(k, "stack deeper than declared", bi, pc);
        if ((in.flags & DGXT_INSN_JUMPS) && (why = reach(k, b, in.target, in.op == DGXT_I_FOREACH_NEXT ? d : after))) return bad(k, why, bi, pc);
        if (in.flags & DGXT_INSN_ENDS) continue;
        if (pc + in.len >= size) return bad(k, "code runs off the end", bi, pc);
        if ((why = reach(k, b, pc + in.len, after + in.push))) return bad(k, why, bi, pc);
    }
    return true;
}

static bool check_code(check_t *k, uint32_t bi)
{
    return walk_code(k, bi) && check_ranges(k, bi) && check_info(k, bi);
}

/* the commands of a block placed in the text of its file: each in the code and in the text, which the block has when it has any */
static bool check_cmds(const dgxt_unit_t *u, const dgxt_block_t *b, const dgxt_bdebug_t *d)
{
    if (d->source == DGXT_NONE16) return !d->ncmds;
    if (!str_const(u, d->source)) return false;
    uint32_t             len = dgxt_unit_str(u, d->source)->len;
    const dgxt_cmdmap_t *c   = (const dgxt_cmdmap_t *)(const void *)(u->base + d->cmds);
    for (uint32_t j = 0; j < d->ncmds; j++) {
        if (c[j].start > c[j].end || c[j].end > b->size || c[j].flags > DGXT_CMD_TEXT || c[j].reserved) return false;
        /* a text of its own is a string constant, the command its beginning; else the command lies in the source */
        if (c[j].flags == DGXT_CMD_TEXT ? c[j].text >= u->head->nconsts || !str_const(u, c[j].text) || c[j].len > dgxt_unit_str(u, c[j].text)->len
                                        : c[j].text > len || c[j].len > len - c[j].text)
            return false;
    }
    return true;
}

/*
 * the lines and the commands of block i, where the module has them: inside it, and those of a module without lines none;
 * each table after that of the block before, as the compiler lays them out, so that each is read for one block
 */
static bool check_debug(check_t *k, uint32_t i)
{
    const dgxt_unit_t   *u = k->u;
    const dgxt_block_t  *b = &u->blocks[i];
    const dgxt_bdebug_t *d = dgxt_block_debug(u, i);
    if (!inside(u, d->lines, d->nlines, sizeof(dgxt_line_t), 2) || !inside(u, d->cmds, d->ncmds, sizeof(dgxt_cmdmap_t), 4) || d->reserved)
        return bad(k, "block out of bounds", i, 0);
    if ((d->nlines && d->lines < k->lines_end) || (d->ncmds && d->cmds < k->cmds_end)) return bad(k, "blocks share their tables", i, 0);
    if (d->nlines) k->lines_end = d->lines + d->nlines * (uint32_t)sizeof(dgxt_line_t);
    if (d->ncmds) k->cmds_end = d->cmds + d->ncmds * (uint32_t)sizeof(dgxt_cmdmap_t);
    if (!check_cmds(u, b, d)) return bad(k, "bad commands", i, 0);
    const dgxt_line_t *lines = (const dgxt_line_t *)(const void *)(u->base + d->lines);
    if ((u->head->flags & DGXT_UNIT_NOLINES) && (d->nlines || d->line)) return bad(k, "lines in a module without lines", i, 0);
    for (uint32_t j = 0; j < d->nlines; j++)
        if (lines[j].addr >= b->size || (j && lines[j].addr <= lines[j - 1].addr)) return bad(k, "bad line table", i, 0);
    return true;
}

static bool check_blocks(check_t *k)
{
    const dgxt_unit_t *u = k->u;
    for (uint32_t i = 0; i < u->head->nblocks; i++) {
        const dgxt_block_t *b = &u->blocks[i];
        if (b->kind > DGXT_BLOCK_EXPR) return bad(k, "bad block kind", i, 0);
        /* its code, then the default values of its parameters, the names of its locals and its ranges */
        uint64_t data = ((uint64_t)b->code + b->size + 3u) & ~(uint64_t)3;
        uint64_t end  = data + (uint64_t)b->nranges * sizeof(dgxt_range_t) + 2u * ((uint64_t)b->nlocals + b->nparams);
        if (!inside(u, b->code, b->size, 1, 4) || end > u->size) return bad(k, "block out of bounds", i, 0);
        /* the code and the data of each block after those of the block before, as the compiler lays them out: each is walked for one block */
        if (b->code < k->code_end) return bad(k, "blocks share their tables", i, 0);
        k->code_end = (uint32_t)end;
        if (!check_debug(k, i)) return false;
        if (b->stack > DGXT_MAX_STACK) return bad(k, "stack deeper than declared", i, 0);
        if (!str_const(u, b->file)) return bad(k, "bad file name", i, 0);
        if (b->name != DGXT_NONE16 && !str_const(u, b->name)) return bad(k, "bad block name", i, 0);
        if (i < u->head->nscripts && (b->kind != DGXT_BLOCK_SCRIPT || b->parent != DGXT_NONE16)) return bad(k, "script expected", i, 0);
        if (b->kind != DGXT_BLOCK_PROC && b->nlocals) return bad(k, "locals outside a procedure", i, 0);
        /* a method names its class there */
        if (b->kind == DGXT_BLOCK_PROC) {
            if (b->parent != DGXT_NONE16 && DGXT_METHOD_CLASS(b->parent) >= u->head->nclasses) return bad(k, "bad parent", i, 0);
        } else if (b->parent != DGXT_NONE16) {
            if (b->kind != DGXT_BLOCK_BODY && b->kind != DGXT_BLOCK_EXPR) return bad(k, "bad parent", i, 0);
            if (b->parent >= u->head->nblocks || u->blocks[b->parent].kind == DGXT_BLOCK_BODY || u->blocks[b->parent].kind == DGXT_BLOCK_EXPR)
                return bad(k, "bad parent", i, 0);
        }
        /* a body or an expression that finds its variables by their names is one of no frame the module knows */
        if (b->kind == DGXT_BLOCK_BODY || b->kind == DGXT_BLOCK_EXPR) {
            if (b->nparams || (b->flags & ~DGXT_BLOCK_NAMED) || (b->flags && b->parent != DGXT_NONE16)) return bad(k, "bad block flags", i, 0);
        }
        /* the parameters of a procedure are its first locals, before whose names lie their default values */
        else if ((b->kind != DGXT_BLOCK_PROC && (b->nparams || b->flags)) || b->nparams > b->nlocals ||
                 (b->flags & ~(DGXT_PROC_ARGS | DGXT_PROC_KEEP)) || (b->flags && !b->nparams))
            return bad(k, "bad procedure parameters", i, 0);
        const uint16_t *names = dgxt_block_locals(u, b);
        /* a local without a name is one the code keeps for itself */
        for (uint32_t j = 0; j < b->nlocals; j++)
            if (names[j] != DGXT_NONE16 && !str_const(u, names[j])) return bad(k, "bad local name", i, 0);
        if (!check_code(k, i)) return false;
    }
    return true;
}

/* the procedures, after the blocks: each the block of a procedure, named, whose parameters are its first locals, with names */
static bool check_procs(check_t *k)
{
    const dgxt_unit_t *u = k->u;
    for (uint32_t i = 0; i < u->head->nprocs; i++) {
        if (u->procs[i] >= u->head->nblocks || u->blocks[u->procs[i]].kind != DGXT_BLOCK_PROC) return bad(k, "bad procedure block", UINT32_MAX, i);
        const dgxt_block_t *p = dgxt_unit_proc(u, i);
        /* only a module without lines has procedures without names; a method is defined by no name either way */
        if (p->name == DGXT_NONE16 && !(u->head->flags & DGXT_UNIT_NOLINES)) return bad(k, "bad procedure name", UINT32_MAX, i);
        /*
         * its parameters are locals with names, which info args gives: one without a name is a local the code keeps, but
         * the object a method of a class of objects takes first, which has none, as set, unset or upvar would reach it by one
         */
        const uint16_t *names = dgxt_block_locals(u, p);
        bool            self  = p->parent != DGXT_NONE16 && (u->classes[DGXT_METHOD_CLASS(p->parent)].flags & DGXT_CLASS_OBJECTS);
        if (self && (!p->nparams || names[0] != DGXT_NONE16)) return bad(k, "bad procedure parameters", UINT32_MAX, i);
        for (uint32_t j = self; j < p->nparams; j++)
            if (names[j] == DGXT_NONE16) return bad(k, "bad procedure parameters", UINT32_MAX, i);
        const uint16_t *defaults = dgxt_block_defaults(u, p);
        for (uint32_t j = 0; j < p->nparams; j++) {
            bool args = (p->flags & DGXT_PROC_ARGS) && j == p->nparams - 1u;
            if (defaults[j] != DGXT_NONE16 && (args || !str_const(u, defaults[j]))) return bad(k, "bad default value", UINT32_MAX, i);
        }
    }
    return true;
}

/* the bit of a string of a module among the bits of check_t, one for each 4 bytes */
static uint32_t str_bit(const dgxt_unit_t *u, uint32_t k)
{
    return (uint32_t)((const uint8_t *)dgxt_unit_str(u, k) - u->base) / 4u;
}

/*
 * A path of an instance, or the name of an object, and the name of its class: a path or a name create gives, and
 * letters, digits and _. Each string is read once, however many declarations share it: once the constants are checked,
 * the bits of check_t tell the strings found good as a path or a name (seen), and as the name of a class (inner).
 */
static bool good_decl(check_t *k, const dgxt_decl_t *d)
{
    const dgxt_unit_t *u = k->u;
    if (!str_const(u, d->path) || !str_const(u, d->cls)) return false;
    const dgxt_ustr_t *path = dgxt_unit_str(u, d->path), *cls = dgxt_unit_str(u, d->cls);
    uint32_t           pbit = str_bit(u, d->path), cbit = str_bit(u, d->cls);
    if (!bit_of(k->seen, pbit)) {
        bool name = path->len && strlen(dgxt_ustr_bytes(path)) == path->len && dgxt_type_name_ok(dgxt_ustr_bytes(path));
        if (dgxt_path_form(dgxt_ustr_bytes(path), path->len) != DGXT_PATH && !name) return false;
        k->seen[pbit / 32] |= 1u << pbit % 32;
    }
    if (!bit_of(k->inner, cbit)) {
        if (!cls->len || strlen(dgxt_ustr_bytes(cls)) != cls->len || !dgxt_type_name_ok(dgxt_ustr_bytes(cls))) return false;
        k->inner[cbit / 32] |= 1u << cbit % 32;
    }
    return true;
}

bool dgxt_unit_params_ok(const dgxt_unit_t *u)
{
    for (uint32_t bi = 0; bi < u->head->nblocks; bi++) {
        const uint8_t      *code = dgxt_unit_code(u, bi);
        const dgxt_block_t *b    = &u->blocks[bi];
        uint32_t            size = b->size, run = 0;
        dgxt_insn_t         in;
        /* the code of a method, or of a body or an expression that runs in its frame: the variables of its class */
        if (b->kind != DGXT_BLOCK_PROC && b->parent != DGXT_NONE16) b = &u->blocks[b->parent];
        /* those of a class of objects are none of the owner */
        if (b->kind == DGXT_BLOCK_PROC && b->parent != DGXT_NONE16 && u->classes[DGXT_METHOD_CLASS(b->parent)].flags == DGXT_CLASS_OWNER)
            run = u->classes[DGXT_METHOD_CLASS(b->parent)].nparams;
        for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len) {
            if (in.op >= DGXT_I_PARAM && in.op <= DGXT_I_PARAM_INCR_K && (in.a >= run || !str_const(u, in.b))) return false;
            if (in.op == DGXT_I_FIELD && u->names[in.b].sig != in.a) return false;
        }
    }
    return true;
}

/*
 * whether p, a procedure or DGXT_NONE16, is none, the one of the base at the same place, inherited, which the base was
 * checked for, or a method of class k itself that takes the object first
 */
static bool family_proc(const dgxt_unit_t *u, uint32_t k, uint16_t p, uint16_t inherited)
{
    if (p == DGXT_NONE16 || (inherited != DGXT_NONE16 && p == inherited)) return true;
    return p < u->head->nprocs && dgxt_unit_method(u, p) && dgxt_unit_proc(u, p)->nparams && DGXT_METHOD_CLASS(dgxt_unit_proc(u, p)->parent) == k;
}

/* whether the name of a method in C a place holds is one of a subcommand of a class, class and subcommand */
static bool c_place(const dgxt_unit_t *u, uint32_t n)
{
    return n < u->head->nnames && u->names[n].kind == DGXT_NAME_METHOD &&
           memchr(dgxt_ustr_bytes(dgxt_unit_str(u, u->names[n].name)), ' ', dgxt_unit_str(u, u->names[n].name)->len);
}

bool dgxt_unit_classes_ok(const dgxt_unit_t *u)
{
    /* where the tables of the classes checked so far end: each class's after those of the class before, as the compiler lays them out */
    uint64_t params_end = 0, slots_end = 0, names_end = 0;
    for (uint32_t i = 0; i < u->head->nclasses; i++) {
        const dgxt_class_t *c       = &u->classes[i];
        bool                cbase   = c->flags == (DGXT_CLASS_OBJECTS | DGXT_CLASS_BASE_C);
        bool                objects = c->flags == DGXT_CLASS_OBJECTS || cbase;
        uint32_t            base    = dgxt_class_base(u, i);
        if ((c->name != DGXT_NONE16 && !str_const(u, c->name)) || (base != DGXT_NONE16 && base >= i) || (c->flags != DGXT_CLASS_OWNER && !objects) ||
            !inside(u, c->slots, 2u * c->nslots + (c->nslots + 7u) / 8u, 1, 2) ||
            (!objects && (!inside(u, c->params, c->nparams, 4, 4) || c->ctor != DGXT_NONE16 || c->dtor != DGXT_NONE16 || c->names)) ||
            (objects && (c->params || c->name == DGXT_NONE16 || !inside(u, c->names, c->nslots, 2, 2))) ||
            (base != DGXT_NONE16 && (u->classes[base].nslots != c->nslots || u->classes[base].nparams > c->nparams ||
                                     (u->classes[base].flags & ~DGXT_CLASS_BASE_C) != c->flags)))
            return false;
        /* each table read for one class: a table two classes share is refused */
        if (c->nslots) {
            if (c->slots < slots_end || (objects && c->names < names_end)) return false;
            slots_end = (uint64_t)c->slots + 2u * c->nslots + (c->nslots + 7u) / 8u;
            if (objects) names_end = (uint64_t)c->names + 2u * c->nslots;
        }
        if (!objects && c->nparams) {
            if (c->params < params_end) return false;
            params_end = (uint64_t)c->params + 4u * c->nparams;
        }
        /* the base of a class below a class in C: the constructor of that class, by the name of the class alone */
        if (cbase && (c->base >= u->head->nnames || u->names[c->base].kind != DGXT_NAME_METHOD ||
                      memchr(dgxt_ustr_bytes(dgxt_unit_str(u, u->names[c->base].name)), ' ', dgxt_unit_str(u, u->names[c->base].name)->len)))
            return false;
        /*
         * each place: none, or what the place of the base holds, which was checked with the base; or a procedure of the
         * class's own, a method of any class for a class of owners; or, at the top of a family below a class in C, a method
         * in C of that class, a name of a subcommand of a class, class and subcommand
         */
        const uint16_t *slots = dgxt_class_slots(u, c), *above = base != DGXT_NONE16 ? dgxt_class_slots(u, &u->classes[base]) : NULL;
        for (uint32_t j = 0; j < c->nslots; j++) {
            if (slots[j] == DGXT_NONE16 || (above && slots[j] == above[j])) continue;
            if (slots[j] & DGXT_SLOT_C) {
                if (!cbase || !c_place(u, slots[j] & ~DGXT_SLOT_C)) return false;
            } else if (objects ? !family_proc(u, i, slots[j], DGXT_NONE16) : slots[j] >= u->head->nprocs || !dgxt_unit_method(u, slots[j]))
                return false;
        }
        /* a class of objects: the name of each place, its constructor and its destructor of its family */
        if (!objects) continue;
        const uint16_t *names = (const uint16_t *)(const void *)(u->base + c->names);
        for (uint32_t j = 0; j < c->nslots; j++)
            if (!str_const(u, names[j])) return false;
        const dgxt_class_t *b = base != DGXT_NONE16 ? &u->classes[base] : NULL;
        if (!family_proc(u, i, c->ctor, b ? b->ctor : DGXT_NONE16) || !family_proc(u, i, c->dtor, b ? b->dtor : DGXT_NONE16)) return false;
    }
    return true;
}

bool dgxt_unit_makes_objects(const dgxt_unit_t *u)
{
    bool makes = false;
    for (uint32_t i = 0; i < u->head->nclasses; i++)
        makes = makes || (u->classes[i].flags & DGXT_CLASS_OBJECTS);
    /* the constructor of a class in C, named by the class alone */
    for (uint32_t i = 0; i < u->head->nnames; i++)
        if (u->names[i].kind == DGXT_NAME_METHOD) {
            const dgxt_ustr_t *s = dgxt_unit_str(u, u->names[i].name);
            makes                = makes || !memchr(dgxt_ustr_bytes(s), ' ', s->len);
        }
    return makes;
}

/* whether an instruction writes local 0, or makes it stand for another variable: the object of a method, which LOAD_L alone reads */
static bool writes_self(const dgxt_insn_t *in)
{
    if (in->op >= DGXT_I_VAR && in->op < DGXT_I_VAR_END) {
        uint32_t vop = (in->op - DGXT_I_VAR) / DGXT_FORMS, form = (in->op - DGXT_I_VAR) % DGXT_FORMS;
        /* LOAD_LIST makes the value a list in its place */
        return (form == DGXT_FORM_L || form == DGXT_FORM_LE) && vop != DGXT_VAR_LOAD && vop != DGXT_VAR_EXISTS && !in->a;
    }
    switch (in->op) {
    case DGXT_I_STORE_L_VOID:
    case DGXT_I_INCR_L_VOID:
    case DGXT_I_INCR_L_K:
    case DGXT_I_LSET_L:
    case DGXT_I_UPVAR_L:
    case DGXT_I_GLOBAL:
    case DGXT_I_OBJVAR:
        return !in->a;
    case DGXT_I_FOREACH_START_L:
    case DGXT_I_FOREACH_NEXT_L:
    case DGXT_I_FOREACH_END_L:
        return !in->b;
    case DGXT_I_ELEM:
        /* a field written, when the variable holds no vector */
        return (in->b & DGXT_ELEM_FORM) == DGXT_ELEM_LOCAL && in->b >> DGXT_ELEM_SHIFT >= DGXT_ELEM_STORE && !in->a;
    case DGXT_I_PATH:
        /* a read as a list writes too, the value becomes one where it lies: DGXT_PATH_LIST makes what greater than any write */
        return (in->b & DGXT_ELEM_FORM) == DGXT_ELEM_LOCAL && in->b >> DGXT_ELEM_SHIFT >= DGXT_ELEM_STORE && !in->a;
    default:
        return false;
    }
}

bool dgxt_unit_objects_ok(const dgxt_unit_t *u)
{
    for (uint32_t bi = 0; bi < u->head->nblocks; bi++) {
        const uint8_t      *code = dgxt_unit_code(u, bi);
        const dgxt_block_t *b    = &u->blocks[bi];
        uint32_t            size = b->size;
        dgxt_insn_t         in;
        /* the code of a method of a class of objects, or of a body or an expression that runs in its frame */
        if (b->kind != DGXT_BLOCK_PROC && b->parent != DGXT_NONE16) b = &u->blocks[b->parent];
        const dgxt_class_t *k =
            b->kind == DGXT_BLOCK_PROC && b->parent != DGXT_NONE16 && b->nparams ? &u->classes[DGXT_METHOD_CLASS(b->parent)] : NULL;
        if (k && !(k->flags & DGXT_CLASS_OBJECTS)) k = NULL;
        for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len) {
            if ((in.op == DGXT_I_OBJVAR && (!k || in.b >= k->nparams)) || (k && writes_self(&in))) return false;
            if (in.op != DGXT_I_OBJ_NEW && in.op != DGXT_I_OBJ_CREATE) continue;
            if (in.a >= u->head->nclasses || !(u->classes[in.a].flags & DGXT_CLASS_OBJECTS) || (in.op == DGXT_I_OBJ_CREATE && !in.b)) return false;
        }
    }
    return true;
}

/* a signature of a procedure as DGXT_PROC_SIG() makes it: args among the parameters, the words required before it */
static bool good_sig(uint32_t sig)
{
    uint32_t args = DGXT_PROC_SIG_ARGS(sig);
    return sig == DGXT_PROC_SIG(DGXT_PROC_SIG_PARAMS(sig), DGXT_PROC_SIG_REQUIRED(sig), args) &&
           DGXT_PROC_SIG_REQUIRED(sig) + args <= DGXT_PROC_SIG_PARAMS(sig);
}

bool dgxt_unit_open(dgxt_mem_t *m, dgxt_unit_t *u, const void *bytes, size_t size, dgxt_unit_error_t *err)
{
    check_t k = {.err = err, .u = u};
    memset(u, 0, sizeof *u);
    if (((uintptr_t)bytes & 3) || size < sizeof(dgxt_header_t) || size > UINT32_MAX) return bad(&k, "not a module", UINT32_MAX, 0);
    u->base                = bytes;
    u->size                = (uint32_t)size;
    u->head                = bytes;
    const dgxt_header_t *h = u->head;
    if (memcmp(h->magic, DGXT_MAGIC, 4)) return bad(&k, "not a module", UINT32_MAX, 0);
    if (h->version < DGXT_VERSION_MIN || h->version > DGXT_VERSION) {
        bad(&k, h->version > DGXT_VERSION ? "too new" : "too old", UINT32_MAX, 0);
        if (err) err->format = h->version;
        return false;
    }
    if (h->size != size) return bad(&k, "wrong size", UINT32_MAX, 0);
    if (h->flags & ~DGXT_UNIT_NOLINES) return bad(&k, "unknown flags", UINT32_MAX, 0);
    if (!inside(u, h->consts, h->nconsts, 4, 4) || !inside(u, h->names, h->nnames, sizeof(dgxt_name_t), 4) ||
        !inside(u, h->blocks, h->nblocks, sizeof(dgxt_block_t), 4) || !inside(u, h->procs, h->nprocs, 2, 4) ||
        (h->debug && !inside(u, h->debug, h->nblocks, sizeof(dgxt_bdebug_t), 4)) || (!h->debug && !(h->flags & DGXT_UNIT_NOLINES)) ||
        !inside(u, h->decls, h->ndecls, sizeof(dgxt_decl_t), 4) || !inside(u, h->classes, h->nclasses, sizeof(dgxt_class_t), 4) ||
        h->nconsts > DGXT_MAX_CONSTS || h->nnames > DGXT_MAX_CONSTS || h->nblocks > DGXT_MAX_CONSTS || h->nprocs > DGXT_MAX_CONSTS ||
        h->ndecls > DGXT_MAX_CONSTS || h->nclasses > DGXT_MAX_CLASSES || h->nscripts > h->nblocks)
        return bad(&k, "table out of bounds", UINT32_MAX, 0);
    u->consts = (const uint32_t *)(const void *)(u->base + h->consts);
    u->names  = (const dgxt_name_t *)(const void *)(u->base + h->names);
    u->blocks = (const dgxt_block_t *)(const void *)(u->base + h->blocks);
    u->debug  = h->debug ? (const dgxt_bdebug_t *)(const void *)(u->base + h->debug) : NULL;
    u->procs  = (const uint16_t *)(const void *)(u->base + h->procs);
    u->decls  = (const dgxt_decl_t *)(const void *)(u->base + h->decls);
    u->classes = (const dgxt_class_t *)(const void *)(u->base + h->classes);

    /* memory for a while: a depth and a place to follow for each byte of the largest block, its ranges, a bit for each string */
    uint32_t largest = 1, ranges = 1;
    for (uint32_t i = 0; i < h->nblocks; i++) {
        if (u->blocks[i].size > largest) largest = u->blocks[i].size;
        if (u->blocks[i].nranges > ranges) ranges = u->blocks[i].nranges;
    }
    size_t    nseen        = ((size_t)u->size / 4 + 31) / 32;
    size_t    bytes_needed = nseen * 8 + ((size_t)largest * 2 + ranges * 2) * 2;
    uint32_t *mem          = dgxt_alloc(m, bytes_needed);
    if (!mem) return bad(&k, "out of memory", UINT32_MAX, 0);
    memset(mem, 0, nseen * 8);
    k.seen   = mem;
    k.inner  = mem + nseen;
    k.depth  = (uint16_t *)(mem + 2 * nseen);
    k.work   = k.depth + largest;
    k.open   = k.work + largest;
    k.parent = k.open + ranges;

    k.nparams = owner_params(u);
    bool ok   = check_consts(&k);
    for (uint32_t i = 0; ok && i < h->nnames; i++)
        if (u->names[i].kind >= DGXT_NAME_OWN && u->names[i].kind <= DGXT_NAME_NEXT) {
            /*
             * a procedure of the module without a name, in a module without lines, or a method, checked with the procedures;
             * a place of the tables of the classes, which the executor finds in the table of the class of the object, or not;
             * a method next calls
             */
            if (u->names[i].name != DGXT_NONE16 || u->names[i].reserved ||
                (u->names[i].kind == DGXT_NAME_SLOT ? !h->nclasses : u->names[i].sig >= h->nprocs))
                ok = bad(&k, "bad name", UINT32_MAX, i);
        } else if (!str_const(u, u->names[i].name) || u->names[i].kind > DGXT_NAME_NEXT || u->names[i].reserved ||
                   (u->names[i].kind == DGXT_NAME_VARIABLE && u->names[i].sig) ||
                   (u->names[i].kind == DGXT_NAME_PROC && !good_sig(u->names[i].sig)) || (u->names[i].kind == DGXT_NAME_METHOD && !u->names[i].sig) ||
                   (u->names[i].kind == DGXT_NAME_FIELD && u->names[i].sig >= DGXT_MAX_FIELDS))
            ok = bad(&k, "bad name", UINT32_MAX, i);
    /* the bits of the strings, which the constants no longer need, for the declarations */
    memset(mem, 0, nseen * 8);
    for (uint32_t i = 0; ok && i < h->ndecls; i++)
        if (!good_decl(&k, &u->decls[i])) ok = bad(&k, "bad path", UINT32_MAX, i);
    ok = ok && check_blocks(&k) && check_procs(&k);
    /* the procedure a name of the module calls by its number has no name, in a module without lines, or is a method, as one next calls is */
    for (uint32_t i = 0; ok && i < h->nnames; i++)
        if ((u->names[i].kind == DGXT_NAME_OWN || u->names[i].kind == DGXT_NAME_NEXT) && !dgxt_unit_method(u, u->names[i].sig) &&
            (u->names[i].kind == DGXT_NAME_NEXT || dgxt_unit_proc(u, u->names[i].sig)->name != DGXT_NONE16 || !(h->flags & DGXT_UNIT_NOLINES)))
            ok = bad(&k, "bad name", UINT32_MAX, i);
    dgxt_free(m, mem, bytes_needed);
    return ok;
}

/* the cells of the words from first on of description d: each what INVOKE_C would make of its word, converted */
static bool good_cells(const dgx_tcl_command_t *d, uint32_t first, const dgxt_ucell_t *cell, uint32_t count)
{
    for (uint32_t j = 0; j < count; j++) {
        const dgx_tcl_word_t *w = &d->words[first + j];
        switch (w->kind) {
        case DGX_TCL_INT:
        case DGX_TCL_UINT32:
        case DGX_TCL_GIVEN:
        case DGX_TCL_PHRASE:
        case DGX_TCL_INT64:
            if (cell[j].kind != DGXT_CELL_INT) return false;
            break;
        case DGX_TCL_BOOL:
            if (cell[j].kind != DGXT_CELL_INT || cell[j].bits > 1) return false;
            break;
        case DGX_TCL_ENUM:
            if (cell[j].kind != DGXT_CELL_INT || cell[j].bits >= w->nvalues) return false;
            break;
        case DGX_TCL_FLOAT:
            if (cell[j].kind != DGXT_CELL_FLOAT) return false;
            break;
        default:
            return false;
        }
    }
    return true;
}

bool dgxt_unit_check_calls(const dgxt_unit_t *u, dgxt_unit_error_t *err)
{
    check_t     k = {.err = err, .u = u};
    dgxt_insn_t in;
    for (uint32_t bi = 0; bi < u->head->nblocks; bi++) {
        const uint8_t *code = dgxt_unit_code(u, bi);
        uint32_t       size = u->blocks[bi].size;
        /* the module is checked: its code decodes from the start of each block to its end */
        for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len) {
            if (!dgxt_op_laid_call(in.op)) continue;
            const dgx_tcl_command_t *d = ((const dgxt_native_t *)u->links[in.a])->desc;
            if (!dgxt_op_cells_call(in.op)) {
                if (in.b != d->nwords) return bad(&k, "bad count", bi, pc);
                continue;
            }
            const uint32_t *cells = dgxt_unit_cells(u, (uint32_t)in.imm);
            if (in.b + *cells != d->nwords) return bad(&k, "bad count", bi, pc);
            if (!good_cells(d, in.b, (const dgxt_ucell_t *)(cells + 1), *cells)) return bad(&k, "bad cells", bi, pc);
        }
    }
    return true;
}

/* the instructions that call a command by its name and leave its result, one of which a light context pauses in */
static bool calls_command(uint8_t op)
{
    switch (op) {
    case DGXT_I_INVOKE:
    case DGXT_I_INVOKE_X:
    case DGXT_I_INVOKE_C:
    case DGXT_I_INVOKE_C8:
    case DGXT_I_INVOKE_C_K:
    case DGXT_I_INVOKE_C_K8:
    case DGXT_I_INVOKE_C_X:
    case DGXT_I_INVOKE_DYN:
    case DGXT_I_INVOKE_DYN_X:
        return true;
    default:
        return false;
    }
}

dgxt_status_t dgxt_unit_pause_place(dgxt_mem_t *m, const dgxt_unit_t *u, uint32_t proc, uint32_t pc, bool void_call, bool *place)
{
    uint32_t bi = u->procs[proc], size = u->blocks[bi].size;
    *place      = false;
    if (!pc || pc >= size) return DGXT_OK;
    size_t    bytes = (size_t)size * 2u * sizeof(uint16_t);
    uint16_t *mem   = dgxt_alloc(m, bytes);
    if (!mem) return DGXT_ERR_NOMEM;
    /* the code is walked as the check of the module walked it, with the variables of the classes */
    check_t k = {.u = u, .depth = mem, .work = mem + size, .nparams = owner_params(u)};
    if (walk_code(&k, bi)) {
        /*
         * the instruction that ends at pc, reached, which a call of a command is, with nothing on the stack under its words: one
         * that leaves its result, or one whose result is not used when the pause was there
         */
        uint32_t    at = pc;
        dgxt_insn_t in;
        do
            at--;
        while (at && k.depth[at] == UNSEEN);
        dgxt_insn_decode(dgxt_unit_code(u, bi), size, at, &in);
        *place = at + in.len == pc && (void_call ? dgxt_op_void_call(in.op) : calls_command(in.op)) && k.depth[at] < NOT_YET && k.depth[at] == in.pop;
    }
    dgxt_free(m, mem, bytes);
    return DGXT_OK;
}

/* ---- Procedures by name ------------------------------------------------- */

int32_t dgxt_unit_proc_find(const dgxt_unit_t *u, const char *name, size_t len)
{
    if (len >= 2 && name[0] == ':' && name[1] == ':')
        while (len && *name == ':')
            name++, len--;
    for (uint32_t i = u->head->nprocs; i--;) {
        /* a procedure without a name is found by no name, nor is a method, which no name defines */
        if (dgxt_unit_proc(u, i)->name == DGXT_NONE16 || dgxt_unit_proc(u, i)->parent != DGXT_NONE16) continue;
        const dgxt_ustr_t *s = dgxt_unit_str(u, dgxt_unit_proc(u, i)->name);
        if (s->len == len && !memcmp(dgxt_ustr_bytes(s), name, len)) return (int32_t)i;
    }
    return -1;
}

uint32_t dgxt_unit_proc_sig(const dgxt_unit_t *u, uint32_t proc)
{
    const dgxt_block_t *p        = dgxt_unit_proc(u, proc);
    const uint16_t     *defaults = dgxt_block_defaults(u, p);
    uint32_t            args = p->flags & DGXT_PROC_ARGS ? 1 : 0, required = 0;
    for (uint32_t i = 0; i + args < p->nparams; i++)
        if (defaults[i] == DGXT_NONE16) required = i + 1;
    return DGXT_PROC_SIG(p->nparams, required, args);
}

size_t dgxt_proc_sig_text(uint32_t sig, char out[DGXT_SIG_TEXT_MAX])
{
    char     num[DGXT_NUM_TEXT_MAX];
    uint32_t args = DGXT_PROC_SIG_ARGS(sig), n = DGXT_PROC_SIG_PARAMS(sig) - args, optional = n - DGXT_PROC_SIG_REQUIRED(sig);
    size_t   at;
    if (!n) {
        at = put_at(out, 0, DGXT_SIG_TEXT_MAX, args ? "args alone" : "no parameters");
    } else {
        dgxt_num_int_text((int32_t)n, num);
        at = put_at(out, 0, DGXT_SIG_TEXT_MAX, num);
        at = put_at(out, at, DGXT_SIG_TEXT_MAX, n == 1 ? " parameter" : " parameters");
        if (optional) {
            dgxt_num_int_text((int32_t)optional, num);
            at = put_at(out, at, DGXT_SIG_TEXT_MAX, ", ");
            at = put_at(out, at, DGXT_SIG_TEXT_MAX, num);
            at = put_at(out, at, DGXT_SIG_TEXT_MAX, " optional");
        }
        if (args) at = put_at(out, at, DGXT_SIG_TEXT_MAX, ", and args");
    }
    out[at] = 0;
    return at;
}

const struct dgxt_empty_ustr dgxt_no_proc_name = {{.len = 0}, ""};

const char *dgxt_unit_proc_label(const dgxt_unit_t *u, uint32_t proc, char num[DGXT_NUM_TEXT_MAX], size_t *len)
{
    uint16_t k = dgxt_unit_proc(u, proc)->name;
    if (k != DGXT_NONE16) {
        *len = dgxt_unit_str(u, k)->len;
        return dgxt_ustr_bytes(dgxt_unit_str(u, k));
    }
    *len      = dgxt_num_int_text((int32_t)proc, num);
    num[*len] = 0;
    return num;
}

const dgxt_bdebug_t *dgxt_block_debug(const dgxt_unit_t *u, uint32_t i)
{
    static const dgxt_bdebug_t none = {.source = DGXT_NONE16};
    return u->debug ? &u->debug[i] : &none;
}

uint32_t dgxt_unit_line(const dgxt_unit_t *u, uint32_t block, uint32_t addr)
{
    const dgxt_bdebug_t *d     = dgxt_block_debug(u, block);
    const dgxt_line_t   *lines = (const dgxt_line_t *)(const void *)(u->base + d->lines);
    uint32_t             line  = d->line;
    for (uint32_t i = 0; i < d->nlines && lines[i].addr <= addr; i++)
        line = d->line + lines[i].delta;
    return line;
}

/* ---- Links -------------------------------------------------------------- */

dgxt_status_t dgxt_unit_links(dgxt_mem_t *m, dgxt_unit_t *u)
{
    uint32_t n = u->head->nnames;
    if (!n) return DGXT_OK;
    u->links = dgxt_alloc(m, n * sizeof *u->links);
    if (!u->links) return DGXT_ERR_NOMEM;
    /*
     * a procedure of the module without a name is linked by its number, which its proc makes ready (DGXT_OWN_LATER); a
     * method is ready from now on; a place of the tables of the classes has none
     */
    /* one next calls is a method */
    for (uint32_t i = 0; i < n; i++)
        u->links[i] = u->names[i].kind != DGXT_NAME_OWN && u->names[i].kind != DGXT_NAME_NEXT ? NULL
                    : dgxt_unit_method(u, u->names[i].sig)                                    ? DGXT_OWN_LINK(u->names[i].sig)
                                                                                              : DGXT_OWN_LATER(u->names[i].sig);
    return DGXT_OK;
}

void dgxt_unit_links_free(dgxt_mem_t *m, dgxt_unit_t *u)
{
    if (u->links) dgxt_free(m, u->links, u->head->nnames * sizeof *u->links);
    u->links = NULL;
}

void dgxt_unit_links_reset(dgxt_unit_t *u)
{
    if (!u->links) return;
    /* a command in C, or a subcommand of a class, linked when its module is loaded, stays as it is: it is never replaced */
    for (uint32_t i = 0; i < u->head->nnames; i++)
        if ((u->names[i].kind == DGXT_NAME_COMMAND && !u->names[i].sig) || u->names[i].kind == DGXT_NAME_PROC) u->links[i] = NULL;
}

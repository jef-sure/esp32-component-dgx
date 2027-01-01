/*
 * vm.c
 *
 *  The executor of the Tcl interpreter: one loop runs the code of scripts,
 *  procedures, flow and expressions with no recursion in C, frames lying
 *  on the stack of a context; exceptions and the ranges that take them;
 *  the operators and math functions of expressions; variables, procedures
 *  and modules of an interpreter, and the calls a program makes.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "dgx_tcl_priv.h"
#include "vector/vector_priv.h"

#define U16(p) ((uint16_t)((p)[0] | (p)[1] << 8))
#define I32(p) ((int32_t)((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8 | (uint32_t)(p)[2] << 16 | (uint32_t)(p)[3] << 24))

/*
 * A function the loop of the executor calls is kept out of the loop, so
 * that the loop stays short and its state in registers; COLD marks one it
 * seldom needs, which the compiler also places apart from the common code.
 */
#define NOINLINE __attribute__((noinline))
#define COLD     __attribute__((noinline, cold))

static dgxt_mem_t *mem_of(const dgxt_ctx_t *x)
{
    return x->tcl->config.memory;
}

/* ---- Names -------------------------------------------------------------- */

static uint32_t hash_of(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;
}

/* a name with its leading :: removed: ::x is the global x */
static void strip_global(const char **name, size_t *len)
{
    if (*len >= 2 && (*name)[0] == ':' && (*name)[1] == ':')
        while (*len && **name == ':')
            ++*name, --*len;
}

/* whether a name has :: inside, which would name a namespace */
static bool has_namespace(const char *name, size_t len)
{
    for (size_t i = 0; i + 1 < len; i++)
        if (name[i] == ':' && name[i + 1] == ':') return true;
    return false;
}

static dgxt_entry_t *table_find(dgxt_entry_t *const *buckets, uint32_t size, const char *name, size_t len)
{
    if (!size) return NULL;
    uint32_t h = hash_of(name, len);
    for (dgxt_entry_t *e = buckets[h & (size - 1)]; e; e = e->next)
        if (e->hash == h && e->len == len && !memcmp(e->name, name, len)) return e;
    return NULL;
}

/*
 * A new entry of record bytes for a name, added to a table. The table
 * doubles when it has as many entries as buckets; when there is no memory
 * for that, the entry goes into the buckets there are. NULL without memory.
 */
static dgxt_entry_t *table_add(dgxt_mem_t *m, dgxt_entry_t ***buckets, uint32_t *size, uint32_t *count, size_t record, const char *name, size_t len)
{
    if (len >= UINT32_MAX || len > SIZE_MAX - record - 1) return NULL;
    if (*count >= *size && *size <= UINT32_MAX / 2 / sizeof(dgxt_entry_t *)) {
        uint32_t       n  = *size ? *size * 2 : 16;
        dgxt_entry_t **nb = dgxt_alloc(m, n * sizeof *nb);
        if (nb) {
            memset(nb, 0, n * sizeof *nb);
            for (uint32_t i = 0; i < *size; i++)
                for (dgxt_entry_t *e = (*buckets)[i], *next; e; e = next) {
                    next                  = e->next;
                    e->next               = nb[e->hash & (n - 1)];
                    nb[e->hash & (n - 1)] = e;
                }
            if (*buckets) dgxt_free(m, *buckets, *size * sizeof *nb);
            *buckets = nb;
            *size    = n;
        }
    }
    if (!*size) return NULL;
    dgxt_entry_t *e = dgxt_alloc(m, record + len + 1);
    if (!e) return NULL;
    memset(e, 0, record);
    char *text = (char *)e + record;
    memcpy(text, name, len);
    text[len]                         = 0;
    e->name                           = text;
    e->len                            = (uint32_t)len;
    e->hash                           = hash_of(name, len);
    e->next                           = (*buckets)[e->hash & (*size - 1)];
    (*buckets)[e->hash & (*size - 1)] = e;
    ++*count;
    return e;
}

/* frees every entry of a table, record bytes each, after done is called on it, and the table */
static void table_free(dgxt_mem_t *m, dgxt_entry_t ***buckets, uint32_t *size, uint32_t *count, size_t record,
                       void (*done)(dgxt_mem_t *, dgxt_entry_t *))
{
    for (uint32_t i = 0; i < *size; i++)
        for (dgxt_entry_t *e = (*buckets)[i], *next; e; e = next) {
            next = e->next;
            if (done) done(m, e);
            dgxt_free(m, e, record + e->len + 1);
        }
    if (*buckets) dgxt_free(m, *buckets, *size * sizeof **buckets);
    *buckets = NULL;
    *size = *count = 0;
}

static dgxt_var_t *var_find(dgx_tcl_t *tcl, const char *name, size_t len)
{
    return (dgxt_var_t *)table_find(tcl->vars, tcl->vars_size, name, len);
}

/* the global variable of a name, made when new; NULL without memory */
static dgxt_var_t *var_make(dgx_tcl_t *tcl, const char *name, size_t len)
{
    dgxt_var_t *v = var_find(tcl, name, len);
    if (v) return v;
    v = (dgxt_var_t *)table_add(tcl->config.memory, &tcl->vars, &tcl->vars_size, &tcl->nvars, sizeof(dgxt_var_t), name, len);
    if (v) v->value = dgxt_value_none();
    return v;
}

dgxt_var_t *dgxt_global_find(dgx_tcl_t *tcl, const char *name, size_t len)
{
    return var_find(tcl, name, len);
}

dgxt_var_t *dgxt_global_make(dgx_tcl_t *tcl, const char *name, size_t len)
{
    return var_make(tcl, name, len);
}

dgxt_command_t *dgxt_command_find(dgx_tcl_t *tcl, const char *name, size_t len)
{
    strip_global(&name, &len);
    dgxt_command_t *c = (dgxt_command_t *)table_find(tcl->cmds, tcl->cmds_size, name, len);
    return c && dgxt_command_defined(c) ? c : NULL;
}

dgxt_command_t *dgxt_command_make(dgx_tcl_t *tcl, const char *name, size_t len)
{
    dgxt_command_t *c = (dgxt_command_t *)table_find(tcl->cmds, tcl->cmds_size, name, len);
    if (c) return c;
    c = (dgxt_command_t *)table_add(tcl->config.memory, &tcl->cmds, &tcl->cmds_size, &tcl->ncmds, sizeof(dgxt_command_t), name, len);
    if (!c) return NULL;
    for (dgxt_module_t *md = tcl->modules; md; md = md->next)
        dgxt_unit_links_reset(&md->unit);
    return c;
}

/* ---- Commands in C by name ---- */

/* the order of text, len bytes, against a name of a description, as strcmp() orders them */
static int text_order(const char *text, size_t len, const char *name)
{
    size_t n = strlen(name), k = len < n ? len : n;
    int    c = memcmp(text, name, k);
    return c ? c : (len > n) - (len < n);
}

/* command i of a set in the order of names and subcommands */
static inline const dgx_tcl_command_t *set_command(const dgxt_set_t *s, uint32_t i)
{
    return &s->commands[s->order ? s->order[i] : i];
}

/* the commands of a set named so, with or without subcommands: their count, the first at *first in the order of the set */
static uint32_t set_range(const dgxt_set_t *s, const char *name, size_t len, uint32_t *first)
{
    uint32_t lo = 0, hi = s->count, n = 0;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (text_order(name, len, set_command(s, mid)->name) > 0) lo = mid + 1;
        else hi = mid;
    }
    while (lo + n < s->count && !text_order(name, len, set_command(s, lo + n)->name))
        n++;
    *first = lo;
    return n;
}

bool dgxt_c_named(const dgx_tcl_t *tcl, const char *name, size_t len)
{
    uint32_t first;
    strip_global(&name, &len);
    for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
        if (set_range(s, name, len, &first)) return true;
    return false;
}

/* the global variable a name of a module links to, made when new; NULL without memory */
DGXT_STEP static dgxt_var_t *var_link(dgx_tcl_t *tcl, dgxt_module_t *mod, uint16_t name)
{
    void **link = &mod->unit.links[name];
    if (!*link) {
        const dgxt_ustr_t *s   = dgxt_unit_str(&mod->unit, mod->unit.names[name].name);
        const char        *n   = dgxt_ustr_bytes(s);
        size_t             len = s->len;
        strip_global(&n, &len);
        *link = var_make(tcl, n, len);
    }
    return *link;
}

/* the command a name of a module links to; NULL when there is none. Inlined, as the first call of a name takes it */
static inline __attribute__((always_inline)) dgxt_command_t *cmd_link(dgx_tcl_t *tcl, dgxt_module_t *mod, uint16_t name)
{
    void **link = &mod->unit.links[name];
    if (!*link) {
        const dgxt_ustr_t *s = dgxt_unit_str(&mod->unit, mod->unit.names[name].name);
        *link                = dgxt_command_find(tcl, dgxt_ustr_bytes(s), s->len);
    }
    return *link;
}

/* ---- Errors ------------------------------------------------------------- */

DGXT_USTR_CONST(nomem_text, "out of memory");

int32_t dgxt_fail_nomem(dgxt_value_t *out)
{
    *out = dgxt_value_ustr(&nomem_text.ustr);
    return DGX_TCL_ERROR;
}

int32_t dgxt_fail(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, const char *text, size_t len, const char *after)
{
    size_t a = strlen(before), c = after ? strlen(after) : 0;
    if (len > SIZE_MAX / 2 || !(a + len + c)) return dgxt_fail_nomem(out);
    dgxt_str_t *s = dgxt_str_alloc(mem_of(x), a + len + c);
    if (!s) return dgxt_fail_nomem(out);
    memcpy(s->bytes, before, a);
    if (len) memcpy(s->bytes + a, text, len);
    if (c) memcpy(s->bytes + a + len, after, c);
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_ERROR;
}

/* an error of a fixed message */
static int32_t fail_text(dgxt_ctx_t *x, dgxt_value_t *out, const char *message)
{
    return dgxt_fail(x, out, message, NULL, 0, NULL);
}

/* whether a message is the error out of memory, which has no code of its own */
static bool is_nomem(const dgxt_value_t *v)
{
    return v->kind == DGXT_USTR && v->ustr == &nomem_text.ustr;
}

void dgxt_error_code_value(dgxt_ctx_t *x, const dgxt_value_t *out, dgxt_ecode_t ec, dgxt_value_t detail)
{
    dgxt_drop(mem_of(x), x->edetail);
    x->ecode     = is_nomem(out) ? DGXT_EC_NONE : (uint8_t)ec;
    x->edetail   = x->ecode == DGXT_EC_NONE ? dgxt_value_none() : dgxt_ref(detail);
    x->ecode_set = true;
    x->lingers   = true;
}

void dgxt_error_code(dgxt_ctx_t *x, dgxt_value_t *out, dgxt_ecode_t ec, const char *detail, size_t len, bool constant)
{
    dgxt_value_t d = dgxt_value_empty();
    if (len && constant && len <= DGXT_CTEXT_MAX) d = dgxt_value_ctext(detail, (uint32_t)len);
    else if (len && !is_nomem(out) && dgxt_str_new(mem_of(x), detail, len, &d) != DGXT_OK) {
        dgxt_drop(mem_of(x), *out);
        dgxt_fail_nomem(out);
    }
    dgxt_error_code_value(x, out, ec, d);
    dgxt_drop(mem_of(x), d);
}

/* an error with a code and no detail */
static int32_t coded(dgxt_ctx_t *x, int32_t c, dgxt_value_t *out, dgxt_ecode_t ec)
{
    dgxt_error_code(x, out, ec, NULL, 0, true);
    return c;
}

int32_t dgxt_fail_overflow(dgxt_ctx_t *x, dgxt_value_t *out)
{
    return coded(x, dgxt_fail(x, out, "integer overflow", NULL, 0, NULL), out, DGXT_EC_IOVERFLOW);
}

int32_t dgxt_fail_status(dgxt_ctx_t *x, dgxt_value_t *out, const dgxt_error_t *err)
{
    *out            = dgxt_error_value(mem_of(x), err);
    dgxt_ecode_t ec = err->status == DGXT_ERR_LIST_BRACE ? DGXT_EC_LIST_BRACE
                    : err->status == DGXT_ERR_LIST_QUOTE ? DGXT_EC_LIST_QUOTE
                    : err->status == DGXT_ERR_DICT_ODD   ? DGXT_EC_DICT
                    : err->status == DGXT_ERR_NOMEM      ? DGXT_EC_NONE
                                                         : DGXT_EC_LIST_JUNK;
    return coded(x, DGX_TCL_ERROR, out, ec);
}

size_t dgxt_quote_limit(const char *text, size_t len)
{
    size_t n = 0, step;
    if (len <= 50) return len;
    uint32_t cp;
    while (n < len && (step = dgxt_utf8_get(text + n, len - n, &cp)) <= 50 - n)
        n += step;
    return n;
}

/* an error quoting the text of a value: before "text" after, the text cut as Tcl cuts it when limit is set */
static int32_t fail_value(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, dgxt_value_t v, bool limit, const char *after)
{
    dgxt_text_t t;
    if (dgxt_text_of(mem_of(x), v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    return dgxt_fail(x, out, before, t.bytes, limit ? dgxt_quote_limit(t.bytes, t.len) : t.len, after);
}

/* an error of integer arithmetic, with the code Tcl gives it */
static int32_t fail_num(dgxt_ctx_t *x, dgxt_value_t *out, dgxt_num_status_t st)
{
    const char *text = dgxt_num_status_text(st);
    int32_t     c    = fail_text(x, out, text);
    switch (st) {
    case DGXT_NUM_ERR_OVERFLOW:
        return coded(x, c, out, DGXT_EC_IOVERFLOW);
    case DGXT_NUM_ERR_DIVZERO:
        return coded(x, c, out, DGXT_EC_DIVZERO);
    case DGXT_NUM_ERR_ZEROPOW:
        dgxt_error_code(x, out, DGXT_EC_DOMAIN, text, strlen(text), true);
        return c;
    case DGXT_NUM_ERR_NAN:
        return coded(x, c, out, DGXT_EC_NAN);
    default:
        return coded(x, c, out, DGXT_EC_NONE);
    }
}

DGXT_USTR_CONST(too_deep_text, "too many nested evaluations (infinite loop?)");

static int32_t fail_deep(dgxt_ctx_t *x, dgxt_value_t *out)
{
    *out = dgxt_value_ustr(&too_deep_text.ustr);
    return coded(x, DGX_TCL_ERROR, out, DGXT_EC_STACK);
}

/* ---- Output ------------------------------------------------------------- */

void dgxt_output(dgxt_ctx_t *x, const char *text, size_t len, bool newline)
{
    const dgx_tcl_config_t *c = &x->tcl->config;
    if (!c->output) return;
    char line[128];
    /* inside the function the program must not run, load, start or end the interpreter */
    x->tcl->telling++;
    if (newline && len < sizeof line) {
        memcpy(line, text, len);
        line[len] = '\n';
        c->output(c->arg, line, len + 1);
    } else {
        if (len) c->output(c->arg, text, len);
        if (newline) c->output(c->arg, "\n", 1);
    }
    x->tcl->telling--;
}

/* ---- Frames ------------------------------------------------------------- */

/* the cells of the header of a frame, dgx_tcl_priv.h */
static inline dgxt_value_t *frame_at(dgxt_ctx_t *x, uint32_t cell)
{
    return &x->cells[cell];
}

/* the kind of a frame, in the high bits of the byte of how it was called */
#define F_KIND_SHIFT 6

static inline uint8_t f_kind(const dgxt_value_t *h)
{
    return h[1].aux8 >> F_KIND_SHIFT;
}

/* how many parameters the procedure of a frame has */
static inline uint8_t f_nparams(const dgxt_value_t *h)
{
    return h[0].aux8;
}

static inline uint16_t f_block(const dgxt_value_t *h)
{
    return h[0].aux16;
}

static inline dgxt_module_t *f_mod(const dgxt_value_t *h)
{
    return h[0].mod;
}

static inline uint16_t f_pc(const dgxt_value_t *h)
{
    return h[1].aux16;
}

static inline uint16_t f_prev(const dgxt_value_t *h)
{
    return (uint16_t)((uint32_t)h[1].i & 0xffffu);
}

static inline uint16_t f_locals(const dgxt_value_t *h)
{
    return (uint16_t)((uint32_t)h[1].i >> 16);
}

static inline uint16_t f_result(const dgxt_value_t *h)
{
    return h[2].aux16;
}

/* how a procedure eval ran as a list was called: the opcode no instruction has, as eval called it for an instruction of its own */
#define HOW_EVAL_LIST ((uint8_t)DGXT_I_INVALID)

/* the same of one uplevel ran as a list: an opcode that calls nothing; the chain of calls tells of both as of the command of the list */
#define HOW_UP_LIST ((uint8_t)DGXT_I_PUSH_EMPTY)

/*
 * how a command in C that asked for something was called, kept by its frame with the words of the call for an error
 * it gives later: by tailcall, HOW_TAILCALL; by a list of uplevel, HOW_UP_LIST; by a list of eval, this one, as
 * HOW_EVAL_LIST is 0, what the frame of a command called any other way has there
 */
#define HOW_EVAL_ASKED ((uint8_t)DGXT_I_PUSH_CONST)

/*
 * how a procedure tailcall called in place of another was called, by any of its ways: its name lies in the cell its
 * result goes to, under its words, as INVOKE_DYN leaves it
 */
#define HOW_TAILCALL ((uint8_t)DGXT_I_TAILCALL)

/* how a constructor OBJ_NEW or OBJ_CREATE called was called: an opcode that calls nothing, as no name of the class lies in the call */
#define HOW_OBJECT ((uint8_t)DGXT_I_POP)

/* how a method next called by its name was called, as a text compiled while the scripts run calls it: an opcode that calls nothing */
#define HOW_NEXT ((uint8_t)DGXT_I_PUSH_INT)

/*
 * how the frame of a body was made, kept where that of a procedure tells how it was called: 0 by a command in C,
 * for the variables of its caller, or by uplevel, for those of the frame of its level, whose header lies where the
 * frame of any other body has the cell of its first local: its code names no local by its slot (DGXT_BLOCK_NAMED)
 */
#define HOW_UPLEVEL 1u

/*
 * at, where the code of the caller of a command in C goes on, passed with AT_VOID when the call lets the result go
 * (INVOKE_C_V and the other forms .V): the command's frame keeps that in NATIVE_VOID, and a light context it pauses in
 * DGXT_LIGHT_PAUSED_VOID
 */
#define AT_PC       0xffffu
#define AT_VOID     0x10000u
#define NATIVE_VOID 1u /* h[2].aux8 of the frame of a command in C, which has no parameters to count there */

/* how a procedure was called, for the chain of calls to name it as the call did: the opcode of the call, HOW_EVAL_LIST or HOW_TAILCALL */
static inline uint8_t f_how(const dgxt_value_t *h)
{
    return h[1].aux8 & ((1u << F_KIND_SHIFT) - 1);
}

_Static_assert(DGXT_I_INVOKE_DYN_X < 1u << F_KIND_SHIFT && DGXT_I_INVOKE_X < 1u << F_KIND_SHIFT && DGXT_I_TAILCALL < 1u << F_KIND_SHIFT,
               "a call opcode fits below the kind of frame");

/* whether a procedure was called as the command of a list, of eval or of uplevel */
static inline bool how_list(uint8_t how)
{
    return how <= HOW_UP_LIST;
}

_Static_assert(HOW_EVAL_LIST == 0 && HOW_UP_LIST == 1, "the two ways a list calls a procedure are told from the others by one test");

/*
 * how a procedure called in place of the procedure of frame h by tailcall is called: as eval or uplevel ran that one
 * as a list, which the chain of calls tells of as of the command of the list, or by tailcall
 */
static inline uint8_t tail_how(const dgxt_value_t *h)
{
    return how_list(f_how(h)) ? f_how(h) : HOW_TAILCALL;
}

/* the byte of its kind and of how it was made of the frame of a body a command in C runs, and of that of the body of uplevel */
#define BODY_PLAIN   ((uint8_t)(DGXT_FRAME_BODY << F_KIND_SHIFT))
#define BODY_UPLEVEL ((uint8_t)(DGXT_FRAME_BODY << F_KIND_SHIFT | HOW_UPLEVEL))

_Static_assert(DGXT_FRAME_BODY == 3, "the frames of bodies are those of the last kind: a byte from BODY_PLAIN up");

static void frame_put(dgxt_value_t *h, dgxt_frame_kind_t kind, dgxt_module_t *mod, uint32_t block, uint32_t prev, uint32_t locals, uint32_t result,
                      uint8_t how, uint8_t given, uint8_t nparams)
{
    h[0] = (dgxt_value_t){.kind = DGXT_FRAME, .aux8 = nparams, .aux16 = (uint16_t)block, .mod = mod};
    h[1] = (dgxt_value_t){.kind = DGXT_FRAME, .aux8 = (uint8_t)(how | kind << F_KIND_SHIFT), .aux16 = 0, .i = (int32_t)(prev | locals << 16)};
    h[2] = (dgxt_value_t){.kind = DGXT_FRAME, .aux8 = given, .aux16 = (uint16_t)result, .late = NULL};
}

/* how many parameters before args the call of the frame h gave */
static inline uint8_t f_given(const dgxt_value_t *h)
{
    return h[2].aux8;
}

DGXT_USTR_CONST(no_name_text, "");

/* the name of local slot of the frame a block runs in; the empty string for one the code keeps for itself, which has none */
DGXT_STEP static const dgxt_ustr_t *local_name(const dgxt_module_t *mod, uint32_t block, uint32_t slot)
{
    const dgxt_unit_t  *u = &mod->unit;
    const dgxt_block_t *b = &u->blocks[block];
    if (b->kind != DGXT_BLOCK_PROC && b->parent != DGXT_NONE16) b = &u->blocks[b->parent];
    uint16_t k = (dgxt_block_locals(u, b))[slot];
    return k == DGXT_NONE16 ? &no_name_text.ustr : dgxt_unit_str(u, k);
}

/* drops the values of cells [from, to); a header holds none */
static void drop_cells(dgxt_ctx_t *x, uint32_t from, uint32_t to)
{
    dgxt_mem_t *m = mem_of(x);
    for (uint32_t i = from; i < to; i++)
        if (DGXT_COUNTED(x->cells[i].kind)) dgxt_drop(m, x->cells[i]);
}

/*
 * The frame whose variables the code of frame f uses: its own, but for a
 * body or an expression a command in C runs, which uses those of the frame
 * that called the command, and for the body of uplevel, which uses those
 * of the frame of its level: the frame of a procedure or the script at the
 * bottom. A frame that is no body costs one test.
 */
DGXT_STEP static uint32_t var_frame(dgxt_ctx_t *x, uint32_t f)
{
    for (;;) {
        const dgxt_value_t *h = frame_at(x, f);
        if (h[1].aux8 < BODY_PLAIN) return f;
        f = h[1].aux8 == BODY_PLAIN ? f_prev(frame_at(x, f_prev(h))) : f_locals(h);
    }
}

static void late_free(dgxt_mem_t *m, dgxt_late_t *l)
{
    /* the object of a constructor that did not end normally, or of a destructor, is destroyed */
    if ((l->kind == DGXT_LATE_MAKE || l->kind == DGXT_LATE_KILL) && l->value.kind == DGXT_REF) dgxt_object_kill(l->value.ref);
    if (DGXT_COUNTED(l->value.kind)) dgxt_drop(m, l->value);
    dgxt_free(m, l, sizeof *l + l->len + 1);
}

/*
 * dgxt_object_ops_t::end: the frame h of a procedure ends normally with
 * *v: that of a constructor gives its object, made, in place of v, or the
 * error of the call when the constructor destroyed it, as TclOO gives it;
 * that of a destructor destroys its object, and gives v, what the
 * destructor gave, as TclOO does.
 */
DGXT_STEP static COLD int32_t late_object(dgxt_ctx_t *x, dgxt_value_t *h, dgxt_value_t *v)
{
    for (dgxt_late_t *l = h[2].late; l; l = l->next) {
        if ((l->kind != DGXT_LATE_MAKE && l->kind != DGXT_LATE_KILL) || l->value.kind != DGXT_REF) continue;
        if (l->kind == DGXT_LATE_KILL) {
            dgxt_object_kill(l->value.ref);
            return DGX_TCL_OK;
        }
        dgxt_drop(mem_of(x), *v);
        if (l->value.ref->flags & DGXT_OBJECT_DEAD) return coded(x, fail_text(x, v, "object deleted in constructor"), v, DGXT_EC_STILLBORN);
        else if (l->value.ref->cls && !l->value.ref->ptr) {
            /* an object of a class below a class in C whose constructor made no object in C: it goes with the frame */
            const dgxt_oo_t   *oo = dgxt_oo_of(l->value.ref);
            const dgxt_ustr_t *k  = dgxt_unit_str(&oo->mod->unit, oo->mod->unit.classes[oo->cls].name);
            return dgxt_failf(x, v, "class \"%.*s\" made no %s in C: its constructor makes one by next", (int)k->len, dgxt_ustr_bytes(k),
                              l->value.ref->cls->name);
        } else {
            *v       = l->value;
            l->value = dgxt_value_none();
        }
        return DGX_TCL_OK;
    }
    return DGX_TCL_OK;
}

/* whether the frame h, which has records, is that of a constructor, whose record holds its object */
static COLD bool makes_object(const dgxt_value_t *h)
{
    for (const dgxt_late_t *l = h[2].late; l; l = l->next)
        if (l->kind == DGXT_LATE_MAKE && l->value.kind == DGXT_REF) return true;
    return false;
}

/*
 * the records of frame h go, one by one, each taken out of the list before it is freed: the record of the object of a
 * constructor or a destructor destroys the object, and oo_kill() goes through the records of every frame, these too
 */
static void free_late(dgxt_mem_t *m, dgxt_value_t *h)
{
    for (dgxt_late_t *l; (l = h[2].late);) {
        h[2].late = l->next;
        late_free(m, l);
    }
}

/* a record for a frame: of kind, named by len bytes of name, holding no value; NULL without memory */
DGXT_STEP static dgxt_late_t *late_new(dgxt_mem_t *m, uint8_t kind, const char *name, size_t len)
{
    if (len >= UINT32_MAX || len > SIZE_MAX - sizeof(dgxt_late_t) - 1) return NULL;
    dgxt_late_t *l = dgxt_alloc(m, sizeof *l + len + 1);
    if (!l) return NULL;
    l->next  = NULL;
    l->value = dgxt_value_none();
    l->len   = (uint32_t)len;
    l->kind  = kind;
    if (len) memcpy(l->name, name, len);
    l->name[len] = 0;
    return l;
}

/* ends the frame on top, dropping all its cells down to the cell of its result, which becomes the first free one */
DGXT_HOT static void frame_pop(dgxt_ctx_t *x)
{
    dgxt_value_t *h      = frame_at(x, x->frame);
    uint32_t      result = f_result(h), prev = f_prev(h);
    free_late(mem_of(x), h);
    drop_cells(x, result, x->sp);
    x->sp    = result;
    x->frame = (uint16_t)prev;
}

/* ---- Variables ---------------------------------------------------------- */

/* a flag of a read by dgxt_var_take(): the value is taken out of the variable, which has none meanwhile */
#define VAR_TAKE 0x40u
/* a flag of a read of an element: DGXT_ELEM_OUTSIDE past the end of a list, not an error */
#define VAR_ELSE 0x02u
_Static_assert(!(VAR_ELSE & (VAR_TAKE | DGXT_VAR_QUIET | DGXT_UNSET_NOCOMPLAIN | DGXT_VAR_ASIDE)), "the flags of an operation on a variable differ");
_Static_assert(!(VAR_TAKE & (DGXT_VAR_QUIET | DGXT_UNSET_NOCOMPLAIN | DGXT_VAR_ASIDE)) && !(DGXT_VAR_ASIDE & (DGXT_VAR_QUIET | DGXT_UNSET_NOCOMPLAIN)),
               "the flags of an operation on a variable differ");

/*
 * A variable found: the cell of its value, NULL when it does not exist, and
 * its record when it is global. A variable that stands for a field of
 * another is found as that other, cell and global, and the record of the
 * link, whose name is the field. slot: it was found as a local the
 * procedure compiles, or as a link, which Tcl keeps while it has no value,
 * and whose errors it gives other codes (fail_missing()).
 */
typedef struct
{
    dgxt_value_t *cell;
    dgxt_var_t   *global;
    dgxt_late_t  *field;
    bool          slot;
} ref_t;

/* a variable as a message names it: a text, and a field in parentheses after it unless DGXT_NONE */
typedef struct dgxt_vname
{
    const char  *text;
    size_t       len;
    dgxt_value_t field;
} vname_t;

/* the global variable whose value is cell */
static inline dgxt_var_t *var_of(dgxt_value_t *cell)
{
    return (dgxt_var_t *)(void *)((char *)cell - offsetof(dgxt_var_t, value));
}

/* the record of a link to a field, whose value is cell */
static inline dgxt_late_t *late_of(dgxt_value_t *cell)
{
    return (dgxt_late_t *)(void *)((char *)cell - offsetof(dgxt_late_t, value));
}

/* the cell a link leads to in the end, which is no alias: a value, none, or the record of a field; *global its variable when global */
static dgxt_value_t *chain_end(dgxt_value_t *cell, dgxt_var_t **global)
{
    while (cell->kind == DGXT_ALIAS) {
        *global = cell->aux8 & DGXT_LINK_GLOBAL ? var_of(cell->link) : NULL;
        cell    = cell->link;
    }
    return cell;
}

/*
 * The variable a cell holds, of the global variable global or of none,
 * found through the links it holds. Links never form a loop: a link is
 * made only to a cell that is no link, and a cell becomes a link only
 * while it holds no value of its own, so each link leads to a cell that
 * became one later or never. The variable whose field a link stands for
 * may have become a link to a field since: that is no structure, as
 * field_op() reads the kind.
 */
DGXT_STEP static void ref_follow(dgxt_value_t *cell, dgxt_var_t *global, ref_t *r)
{
    r->field  = NULL;
    r->slot   = false;
    r->global = global;
    if (cell->kind == DGXT_ALIAS) cell = chain_end(cell, &r->global);
    if (cell->kind == DGXT_FIELD) {
        r->field  = late_of(cell);
        r->global = cell->aux8 & DGXT_LINK_GLOBAL ? var_of(cell->link) : NULL;
        cell      = chain_end(cell->link, &r->global);
    }
    r->cell = cell;
}

static void ref_of_cell(dgxt_value_t *cell, ref_t *r)
{
    ref_follow(cell, NULL, r);
}

static size_t  field_at(const char *name, size_t len);
static int32_t fail_var_text(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, const vname_t *nm, const char *after);

/* told() of a variable that had no value: its traces are told, not its watches, as it was not written */
#define TOLD_TRACES 0x40u
_Static_assert(!((DGXT_TRACE_WRITE | DGXT_TRACE_UNSET | DGXT_VAR_ASIDE) & TOLD_TRACES), "the bits of how differ");

/*
 * A global variable g that a program watches or a script traces was
 * written, its field of flen bytes when field is not NULL, or unset, as
 * how says (dgxt_trace_ops_t::written): the functions of its watches are
 * called now, and its traces told of the write, named as nm names it, to
 * run when the command has ended.
 */
static NOINLINE void told(dgxt_ctx_t *x, dgxt_var_t *g, const vname_t *nm, const char *field, size_t flen, uint8_t how)
{
    if ((g->flags & DGXT_VAR_WATCHED) && !(how & TOLD_TRACES)) dgxt_notify(x->tcl, g, field, flen);
    if (g->flags & DGXT_VAR_TRACED) x->tcl->trace_ops->written(x, g, nm, field, flen, how);
}

/*
 * Every write of a whole variable, unset included, ends here, and every
 * write of a field in field_op_at(): a global variable that a program
 * watches carries DGXT_VAR_WATCHED, and the functions of its watches are
 * called; one a script traces carries DGXT_VAR_TRACED. A variable with
 * neither costs a test of the bits.
 */
static inline void written(dgxt_ctx_t *x, const ref_t *r, const vname_t *nm, uint8_t op, uint8_t flags)
{
    if (r->global && (r->global->flags & (DGXT_VAR_WATCHED | DGXT_VAR_TRACED)) && !(flags & DGXT_VAR_QUIET))
        told(x, r->global, nm, NULL, 0, op | (flags & DGXT_VAR_ASIDE));
}

/* an error about a variable, its code naming the variable without its field, as Tcl does */
static int32_t fail_var(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, const vname_t *nm, const char *after)
{
    int32_t c     = fail_var_text(x, out, before, nm, after);
    size_t  field = nm->field.kind == DGXT_NONE ? field_at(nm->text, nm->len) : 0;
    dgxt_error_code(x, out, DGXT_EC_VARNAME, nm->text, field ? field - 1 : nm->len, false);
    return c;
}

/*
 * A variable with no value, read or unset: Tcl's code names a variable it
 * looked for and did not find, TCL LOOKUP VARNAME name. One it keeps with
 * no value, a local the procedure compiles, a link, and the global
 * errorInfo and errorCode, which it always keeps, has a code that names
 * none: TCL READ VARNAME or TCL UNSET VARNAME.
 */
static COLD int32_t fail_missing(dgxt_ctx_t *x, dgxt_value_t *out, const char *verb, const vname_t *nm, const ref_t *r, bool unset)
{
    const char *n   = nm->text;
    size_t      len = nm->len;
    strip_global(&n, &len);
    bool kept = r->slot || (r->global && len == 9 && (!memcmp(n, "errorInfo", 9) || !memcmp(n, "errorCode", 9)));
    if (!kept) return fail_var(x, out, verb, nm, "\": no such variable");
    int32_t c = fail_var_text(x, out, verb, nm, "\": no such variable");
    if (unset) DGXT_ERROR_CODE_TEXT(x, out, "TCL UNSET VARNAME");
    else DGXT_ERROR_CODE_TEXT(x, out, "TCL READ VARNAME");
    return c;
}

static int32_t fail_var_text(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, const vname_t *nm, const char *after)
{
    if (nm->field.kind == DGXT_NONE) return dgxt_fail(x, out, before, nm->text, nm->len, after);
    dgxt_mem_t *m = mem_of(x);
    dgxt_text_t f;
    if (dgxt_text_of(m, nm->field, &f) != DGXT_OK || nm->len > SIZE_MAX / 4 || f.len > SIZE_MAX / 4) return dgxt_fail_nomem(out);
    size_t n   = nm->len + f.len + 2;
    char  *tmp = dgxt_alloc(m, n);
    if (!tmp) return dgxt_fail_nomem(out);
    memcpy(tmp, nm->text, nm->len);
    tmp[nm->len] = '(';
    memcpy(tmp + nm->len + 1, f.bytes, f.len);
    tmp[n - 1] = ')';
    int32_t c  = dgxt_fail(x, out, before, tmp, n, after);
    dgxt_free(m, tmp, n);
    return c;
}

/* where the field of a name a(b) begins, after its first (, when the name ends with ); 0 when it has none */
static size_t field_at(const char *name, size_t len)
{
    if (len < 2 || name[len - 1] != ')') return 0;
    const char *open = memchr(name, '(', len - 1);
    return open ? (size_t)(open - name) + 1 : 0;
}

/* the slot of the local of block b of u whose name is the string at offset at of the module, no name being read; NO_SLOT when there is none */
#define NO_SLOT UINT32_MAX
static inline uint32_t slot_at(const dgxt_unit_t *u, const dgxt_block_t *b, uintptr_t at)
{
    const uint16_t *names  = dgxt_block_locals(u, b);
    const uint32_t *consts = u->consts;
    for (uint32_t slot = 0, nl = b->nlocals; slot < nl; slot++)
        if (names[slot] != DGXT_NONE16 && DGXT_CONST_OFFSET(consts[names[slot]]) == at) return slot;
    return NO_SLOT;
}

/*
 * The local of the procedure of frame h whose name is the string at name
 * itself, as a word written in the code of the procedure mostly is: a
 * module holds each string once, so that its place is looked for. NULL
 * when there is none.
 */
DGXT_STEP DGXT_NEAR_STEP static dgxt_value_t *local_of_word(dgxt_ctx_t *x, const dgxt_value_t *h, const char *name, size_t len)
{
    const dgxt_unit_t  *u    = &f_mod(h)->unit;
    const dgxt_block_t *b    = &u->blocks[f_block(h)];
    uint32_t            slot = slot_at(u, b, (uintptr_t)name - (uintptr_t)u->base - sizeof(dgxt_ustr_t));
    /* the name before a field, as a of a(b), begins where the whole word does */
    if (slot == NO_SLOT || dgxt_unit_str(u, dgxt_block_locals(u, b)[slot])->len != len) return NULL;
    return &x->cells[f_locals(h) + slot];
}

/* the slot of the local a word names so; NO_SLOT for a word that is no string of the module */
static inline uint32_t slot_of(const dgxt_unit_t *u, const dgxt_block_t *b, dgxt_value_t v)
{
    return v.kind == DGXT_USTR ? slot_at(u, b, (uintptr_t)v.ustr - (uintptr_t)u->base) : NO_SLOT;
}

/* a local of a procedure by its name: one of its block, or one made at run time, made now when create is set */
DGXT_STEP static dgxt_value_t *local_by_name(dgxt_ctx_t *x, dgxt_value_t *h, const char *name, size_t len, bool create)
{
    const dgxt_unit_t  *u     = &f_mod(h)->unit;
    const dgxt_block_t *b     = &u->blocks[f_block(h)];
    const uint16_t     *names = dgxt_block_locals(u, b);
    dgxt_value_t       *own   = local_of_word(x, h, name, len);
    if (own) return own;
    for (uint32_t slot = 0; slot < b->nlocals; slot++) {
        if (names[slot] == DGXT_NONE16) continue;
        const dgxt_ustr_t *s = dgxt_unit_str(u, names[slot]);
        if (s->len == len && !memcmp(dgxt_ustr_bytes(s), name, len)) return &x->cells[f_locals(h) + slot];
    }
    for (dgxt_late_t *l = h[2].late; l; l = l->next)
        if (l->kind == DGXT_LATE_LOCAL && l->len == len && !memcmp(l->name, name, len)) return &l->value;
    if (!create) return NULL;
    dgxt_late_t *l = late_new(mem_of(x), DGXT_LATE_LOCAL, name, len);
    if (!l) return NULL;
    l->next   = h[2].late;
    h[2].late = l;
    return &l->value;
}

/* ---- The words of a call, for info level ---- */

/* the parameters of the procedure of frame h as they are now, kept as a list with the frame */
static COLD int32_t keep_now(dgxt_ctx_t *x, dgxt_value_t *h, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x);
    dgxt_late_t *l = late_new(m, DGXT_LATE_WORDS, "", 0);
    if (!l || dgxt_list_new(m, &x->cells[f_locals(h)], f_nparams(h), &l->value) != DGXT_OK) {
        if (l) dgxt_free(m, l, sizeof *l + 1);
        return dgxt_fail_nomem(out);
    }
    l->next   = h[2].late;
    h[2].late = l;
    return DGX_TCL_OK;
}

/* the block of the procedure whose body a frame runs, or NULL */
static COLD const dgxt_block_t *frame_proc(const dgxt_value_t *h)
{
    const dgxt_unit_t *u = &f_mod(h)->unit;
    for (uint32_t i = 0; i < u->head->nprocs; i++)
        if (u->procs[i] == f_block(h)) return dgxt_unit_proc(u, i);
    return NULL;
}

/* the copies of the parameters a call of a DGXT_PROC_KEEP procedure keeps, between the locals and the header; NULL without them */
static dgxt_value_t *frame_copies(dgxt_ctx_t *x, const dgxt_value_t *h)
{
    uint32_t np = f_nparams(h), copies = (uint32_t)(h - x->cells) - f_locals(h) - f_mod(h)->unit.blocks[f_block(h)].nlocals;
    return np && copies == np ? &x->cells[f_locals(h) + f_mod(h)->unit.blocks[f_block(h)].nlocals] : NULL;
}

/* the list of the words kept for frame h before one of its parameters changed, or NULL */
static dgxt_late_t *frame_words(dgxt_value_t *h)
{
    for (dgxt_late_t *l = h[2].late; l; l = l->next)
        if (l->kind == DGXT_LATE_WORDS) return l;
    return NULL;
}

/*
 * A parameter of the procedure of frame h, cell, is about to change, or to
 * be linked by upvar, after which it may change by the short way: unless
 * its call keeps copies, the parameters as the call set them are kept
 * first, as a list with the frame, for info level. A cell that is no
 * parameter needs nothing, and takes no more than two comparisons.
 */
DGXT_STEP DGXT_NEAR_STEP static int32_t keep_words(dgxt_ctx_t *x, dgxt_value_t *h, const dgxt_value_t *cell, dgxt_value_t *out)
{
    const dgxt_value_t *params = &x->cells[f_locals(h)];
    uint32_t            np     = f_nparams(h);
    if (f_kind(h) != DGXT_FRAME_PROC || cell < params || cell >= params + np) return DGX_TCL_OK;
    return frame_copies(x, h) || frame_words(h) ? DGX_TCL_OK : keep_now(x, h, out);
}

/* whether a variable operation writes */
static bool writes(dgxt_var_op_t op)
{
    return op == DGXT_VAR_STORE || op == DGXT_VAR_INCR || op == DGXT_VAR_APPEND || op == DGXT_VAR_LAPPEND || op == DGXT_VAR_UNSET;
}

/*
 * The variable of a name without a field, as the form .s finds it: ::x is
 * the global x; in a procedure a local by its name, made at run time when
 * create is set and the block has none; at the global level a global
 * variable, made when create is set. A variable that stands for another is
 * found as that one. write: the variable is about to be written, which a
 * parameter of the procedure tells info level of first.
 */
DGXT_STEP static int32_t resolve(dgxt_ctx_t *x, const char *name, size_t len, bool create, bool write, ref_t *r, dgxt_value_t *out)
{
    r->cell     = NULL;
    r->global   = NULL;
    r->field    = NULL;
    r->slot     = false;
    bool global = len >= 2 && name[0] == ':' && name[1] == ':';
    strip_global(&name, &len);
    if (has_namespace(name, len)) return fail_text(x, out, "namespaces are not supported");
    dgxt_value_t *h = frame_at(x, var_frame(x, x->frame));
    if (!global && f_kind(h) == DGXT_FRAME_PROC) {
        dgxt_value_t *cell = local_by_name(x, h, name, len, create);
        if (!cell) return create ? dgxt_fail_nomem(out) : DGX_TCL_OK;
        int32_t c = write ? keep_words(x, h, cell, out) : DGX_TCL_OK;
        if (!c) {
            /* a local made at run time is no slot, unless it is a link */
            bool slot = (cell >= x->cells && cell < x->cells + x->ncells) || cell->kind == DGXT_ALIAS || cell->kind == DGXT_FIELD;
            ref_of_cell(cell, r);
            r->slot = slot;
        }
        return c;
    }
    dgxt_var_t *v = create ? var_make(x->tcl, name, len) : var_find(x->tcl, name, len);
    if (!v) return create ? dgxt_fail_nomem(out) : DGX_TCL_OK;
    ref_follow(&v->value, v, r);
    return DGX_TCL_OK;
}

static bool creates(dgxt_var_op_t op)
{
    return op == DGXT_VAR_STORE || op == DGXT_VAR_INCR || op == DGXT_VAR_APPEND || op == DGXT_VAR_LAPPEND;
}

/* the integer a value holds, for incr */
static int32_t int_of(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_value_t *out)
{
    dgxt_num_t num;
    switch (dgxt_num_of(v, &num)) {
    case DGXT_NUM_INT:
        *i = num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
    default:
        return coded(x, fail_value(x, out, "expected integer but got \"", v, false, "\""), out, DGXT_EC_INTEGER);
    }
}

/*
 * append of bytes to bytes, or to the empty string or none, which stay
 * bytes, as in Tcl; the empty string among the values adds nothing. False
 * for any other values, which append as text. Apart from append, which a
 * script without bytes never sends here.
 */
static NOINLINE bool append_bytes(dgxt_ctx_t *x, dgxt_value_t *cell, const dgxt_value_t *vals, uint32_t n, int32_t *c, dgxt_value_t *out)
{
    dgxt_mem_t  *m    = mem_of(x);
    size_t       add  = 0;
    uint32_t     some = 0;
    dgxt_value_t one  = dgxt_value_none();
    if (cell->kind != DGXT_BYTES && cell->kind != DGXT_EMPTY && cell->kind != DGXT_NONE) return false;
    for (uint32_t i = 0; i < n; i++) {
        if (vals[i].kind != DGXT_BYTES && vals[i].kind != DGXT_EMPTY) return false;
        if (vals[i].kind != DGXT_BYTES) continue;
        /* a sum past what memory holds is out of memory, there */
        add = vals[i].bytes->len > SIZE_MAX / 4 - add ? SIZE_MAX / 4 : add + vals[i].bytes->len;
        one = vals[i];
        some++;
    }
    if (!some) return false;
    *c = DGX_TCL_OK;
    /* the only bytes after nothing, which holds no memory, are those bytes, shared */
    if (cell->kind != DGXT_BYTES && some == 1) {
        *cell = dgxt_ref(one);
        return true;
    }
    /* room for them all first, all or nothing: they then go in place */
    dgxt_value_t v = cell->kind == DGXT_BYTES ? *cell : dgxt_value_empty();
    if (dgxt_bytes_room(m, &v, add) != DGXT_OK) {
        *c = dgxt_fail_nomem(out);
        return true;
    }
    for (uint32_t i = 0; i < n; i++)
        if (vals[i].kind == DGXT_BYTES) dgxt_bytes_append(m, &v, vals[i].bytes->data, vals[i].bytes->len);
    *cell = v;
    return true;
}

/*
 * append: the texts of the values after the value of the variable, all or
 * nothing. In place when the variable holds a string only it holds, with
 * room; otherwise one new string, with room to grow as appends tend to
 * follow each other. Bytes after bytes stay bytes.
 */
static int32_t append_texts(dgxt_ctx_t *x, dgxt_value_t *cell, const dgxt_value_t *vals, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t *m = mem_of(x);
    dgxt_text_t t;
    size_t      add = 0, old = 0;
    int32_t     c;
    if ((cell->kind == DGXT_BYTES || (n && vals[0].kind == DGXT_BYTES)) && append_bytes(x, cell, vals, n, &c, out)) return c;
    for (uint32_t i = 0; i < n; i++) {
        if (dgxt_text_of(m, vals[i], &t) != DGXT_OK || t.len > SIZE_MAX / 4 - add) return dgxt_fail_nomem(out);
        add += t.len;
    }
    if (cell->kind == DGXT_NONE && n == 1) {
        dgxt_set(m, cell, vals[0]);
        return DGX_TCL_OK;
    }
    if (cell->kind != DGXT_NONE) {
        if (dgxt_text_of(m, *cell, &t) != DGXT_OK || t.len > SIZE_MAX / 4) return dgxt_fail_nomem(out);
        old = t.len;
    }
    if (!add) {
        if (cell->kind == DGXT_NONE) *cell = dgxt_value_empty();
        return DGX_TCL_OK;
    }
    dgxt_str_t  *s   = cell->kind == DGXT_STR && cell->str->refs == 1 && cell->str->cap - cell->str->len >= add ? cell->str : NULL;
    dgxt_value_t was = dgxt_value_none();
    if (!s) {
        size_t need = old + add;
        s           = dgxt_str_alloc(m, need * 2);
        if (!s) s = dgxt_str_alloc(m, need);
        if (!s) return dgxt_fail_nomem(out);
        if (old) {
            dgxt_text_peek(*cell, &t);
            memcpy(s->bytes, t.bytes, old);
        }
        s->len = (uint32_t)old;
        /* the old value goes last, when the new one is whole: the release function of an object may read and write the cell */
        was   = *cell;
        *cell = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    }
    /* a value may be the string itself, whose bytes before the end stay as they are */
    for (uint32_t i = 0; i < n; i++) {
        dgxt_text_peek(vals[i], &t);
        memmove(s->bytes + s->len, t.bytes, t.len);
        s->len += (uint32_t)t.len;
    }
    s->bytes[s->len] = 0;
    s->num           = 0;
    dgxt_drop(m, was);
    return DGX_TCL_OK;
}

/* lappend: the values as elements after those of the list the variable holds, all or nothing */
static int32_t lappend_values(dgxt_ctx_t *x, dgxt_value_t *cell, const dgxt_value_t *vals, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    if (cell->kind == DGXT_NONE) {
        if (dgxt_list_new(m, vals, n, cell) != DGXT_OK) {
            *cell = dgxt_value_none();
            return dgxt_fail_nomem(out);
        }
        return DGX_TCL_OK;
    }
    /* with no values the value is only read as a list; a structure, which always reads as one, keeps its fields */
    if (!n && cell->kind == DGXT_STRUCT) return DGX_TCL_OK;
    dgxt_status_t st = n ? dgxt_list_unique(m, cell, n, &err) : dgxt_list_get(m, cell, &err);
    if (st != DGXT_OK) {
        int32_t c = dgxt_fail_status(x, out, &err);
        /* one value in the code of a procedure: the -errorcode of writing the variable, the message that of the list, as in Tcl */
        if (n == 1 && st != DGXT_ERR_NOMEM && f_kind(frame_at(x, x->frame)) == DGXT_FRAME_PROC)
            dgxt_error_code_value(x, out, DGXT_EC_CUSTOM, dgxt_value_ctext("TCL WRITE VARNAME", 17));
        return c;
    }
    for (uint32_t i = 0; i < n; i++)
        cell->list->items[cell->list->count++] = dgxt_ref(vals[i]);
    return DGX_TCL_OK;
}

static int32_t cvar_op(dgxt_ctx_t *x, dgxt_var_op_t op, dgxt_var_t *g, int32_t field, const vname_t *nm, dgxt_value_t *vals, uint32_t n,
                       uint8_t flags, dgxt_value_t *out);
static NOINLINE int32_t cfield_store(dgxt_ctx_t *x, dgxt_var_t *g, int32_t i, dgxt_value_t v, const vname_t *nm, uint8_t flags, dgxt_value_t *out);

/* an operation on a variable found: vals are the values it takes, flags those of UNSET; *out its result */
DGXT_STEP static int32_t var_op(dgxt_ctx_t *x, dgxt_var_op_t op, const ref_t *r, const vname_t *nm, dgxt_value_t *vals, uint32_t n, uint8_t flags,
                      dgxt_value_t *out)
{
    dgxt_mem_t   *m    = mem_of(x);
    dgxt_value_t *cell = r->cell;
    bool          has  = cell && cell->kind != DGXT_NONE;
    dgxt_value_t  old;
    int32_t       c;
    if (has && cell->kind == DGXT_CVAR) return cvar_op(x, op, r->global, -1, nm, vals, n, flags, out);
    switch (op) {
    case DGXT_VAR_LOAD:
    case DGXT_VAR_LOAD_LIST:
        if (!has) return fail_missing(x, out, "can't read \"", nm, r, false);
        /* a value that is no list, or no memory to make it one, is left for the command that reads it to report */
        /* a dictionary stays one: read as a list, it would lose its table of keys, and a copy is made when the command reads it;
         * a structure would lose its fields, a vector its elements, and an int64_t would be a number of 32 bits after it */
        if (op == DGXT_VAR_LOAD_LIST && cell->kind != DGXT_DICT && cell->kind != DGXT_STRUCT && cell->kind != DGXT_REF && !DGXT_IS_WIDE(cell->kind))
            dgxt_list_get(m, cell, NULL);
        if (!(flags & VAR_TAKE)) {
            *out = dgxt_ref(*cell);
            return DGX_TCL_OK;
        }
        *out     = *cell;
        *cell    = dgxt_value_none();
        x->taken = true;
        return DGX_TCL_OK;
    case DGXT_VAR_STORE:
        dgxt_set(m, cell, vals[0]);
        *out = dgxt_ref(vals[0]);
        written(x, r, nm, DGXT_TRACE_WRITE, flags);
        return DGX_TCL_OK;
    case DGXT_VAR_INCR: {
        int32_t a = 0, b, sum;
        if ((has && DGXT_IS_WIDE(cell->kind)) || DGXT_IS_WIDE(vals[0].kind)) {
            bool         second = false;
            dgxt_value_t sum64;
            if ((c = dgxt_wide_ops.incr(x, has ? *cell : dgxt_value_int(0), vals[0], &sum64, &second, out))) {
                if (second) dgxt_chain_begin(x, *out, "\n    (reading increment)");
                return c;
            }
            dgxt_drop(m, *cell);
            *cell = sum64;
            *out  = dgxt_ref(sum64);
            written(x, r, nm, DGXT_TRACE_WRITE, flags);
            return DGX_TCL_OK;
        }
        if (has && (c = int_of(x, *cell, &a, out))) return c;
        if ((c = int_of(x, vals[0], &b, out))) {
            /* as Tcl, a chain of its own that says which word it was */
            dgxt_chain_begin(x, *out, "\n    (reading increment)");
            return c;
        }
        dgxt_num_status_t st = dgxt_int_add(a, b, &sum);
        if (st != DGXT_NUM_OK) return fail_num(x, out, st);
        dgxt_drop(m, *cell);
        *cell = dgxt_value_int(sum);
        *out  = *cell;
        written(x, r, nm, DGXT_TRACE_WRITE, flags);
        return DGX_TCL_OK;
    }
    case DGXT_VAR_APPEND:
    case DGXT_VAR_LAPPEND:
        c = op == DGXT_VAR_APPEND ? append_texts(x, cell, vals, n, out) : lappend_values(x, cell, vals, n, out);
        if (c) return c;
        *out = dgxt_ref(*cell);
        written(x, r, nm, DGXT_TRACE_WRITE, flags);
        return DGX_TCL_OK;
    case DGXT_VAR_UNSET:
        *out = dgxt_value_empty();
        if (!has) {
            /* a variable with traces and no value loses them too, as in Tcl, those of unset running unless the unset fails */
            if (r->global && (r->global->flags & DGXT_VAR_TRACED) && !(flags & DGXT_VAR_QUIET))
                told(x, r->global, nm, NULL, 0, DGXT_TRACE_UNSET | TOLD_TRACES);
            return flags & DGXT_UNSET_NOCOMPLAIN ? DGX_TCL_OK : fail_missing(x, out, "can't unset \"", nm, r, true);
        }
        old   = *cell;
        *cell = dgxt_value_none();
        dgxt_drop(m, old);
        written(x, r, nm, DGXT_TRACE_UNSET, flags);
        return DGX_TCL_OK;
    default:
        *out = dgxt_value_int(has);
        return DGX_TCL_OK;
    }
}

/*
 * An operation on a field of a variable: a field is that of a structure the
 * variable holds, and a variable that holds no structure has none. A field
 * always has a value and is never removed. It is written in the structure
 * itself, which is copied first when others hold it too; reading one as a
 * list may make its value a list where it lies, which changes no text.
 * The write of a field is the write of the variable, for a program that
 * watches it. A variable of the program whose fields lie in its own
 * memory is told apart here, before its value is looked at.
 */
static const char *field_verb(dgxt_var_op_t op)
{
    return op == DGXT_VAR_LOAD || op == DGXT_VAR_LOAD_LIST || op == DGXT_VAR_INCR ? "can't read \""
         : op == DGXT_VAR_UNSET                                                   ? "can't unset \""
                                                                                  : "can't set \"";
}

/*
 * The elements of a vector (dgxt_elements_t). A variable that holds a
 * reference to one has them where a variable with a structure has fields.
 * To write an element changes the vector and not the variable, so that no
 * trace of it runs, and a program that watches it is not told.
 */
#define BAD_INDEX "\": bad index: must be integer?[+-]integer?, or two of them with a comma between"

/* the elements of what the value of a cell refers to, or NULL */
static inline const dgxt_elements_t *elements_of(const dgxt_value_t *cell)
{
    return cell->kind == DGXT_REF && cell->ref->type ? cell->ref->type->elements : NULL;
}

/* a + b for an index: past the numbers of 32 bits it stays outside any vector */
static inline int32_t index_add(int32_t a, int32_t b)
{
    int32_t sum;
    return __builtin_add_overflow(a, b, &sum) ? INT32_MIN : sum;
}

/* reads -?digits at *s, moved past it; false when there is none, or none of 32 bits */
static bool index_int(const char **s, const char *end, int32_t *v)
{
    const char *p   = *s;
    bool        neg = p < end && *p == '-';
    int32_t     n   = 0;
    if (neg) p++;
    if (p == end || *p < '0' || *p > '9') return false;
    for (; p < end && *p >= '0' && *p <= '9'; p++)
        if (__builtin_mul_overflow(n, 10, &n) || __builtin_sub_overflow(n, *p - '0', &n)) return false;
    if (!neg && n == INT32_MIN) return false;
    *v = neg ? n : -n;
    *s = p;
    return true;
}

/* reads an index as text: integer?[+-]integer?, or two of them with a comma between, with spaces around each; their count, or 0 for any other */
static uint32_t index_text(const char *s, size_t len, int32_t *at)
{
    const char *end = s + len;
    for (uint32_t n = 0; n < 2; n++, s++) {
        int32_t b;
        while (s < end && *s == ' ')
            s++;
        if (!index_int(&s, end, &at[n])) return 0;
        if (s < end && (*s == '+' || *s == '-')) {
            bool minus = *s++ == '-';
            if (!index_int(&s, end, &b)) return 0;
            at[n] = minus && b == INT32_MIN ? INT32_MIN : index_add(at[n], minus ? -b : b);
        }
        while (s < end && *s == ' ')
            s++;
        if (s == end) return n + 1;
        if (*s != ',') return 0;
    }
    return 0;
}

/* the error verb, nm and why of an element, of the n numbers at at when nm names only the variable, or n 0 */
static COLD int32_t fail_elem(dgxt_ctx_t *x, dgxt_value_t *out, const char *verb, const vname_t *nm, const int32_t *at, uint32_t n, const char *why)
{
    char     text[2 * sizeof "-2147483648"];
    uint32_t len = 0;
    vname_t  own = *nm;
    for (uint32_t i = 0; i < n; i++) {
        dgxt_text_t t;
        if (dgxt_text_of(mem_of(x), dgxt_value_int(at[i]), &t) != DGXT_OK) return dgxt_fail_nomem(out);
        if (i) text[len++] = ',';
        memcpy(text + len, t.bytes, t.len);
        len += t.len;
    }
    if (n) own.field = dgxt_value_ctext(text, len);
    return coded(x, fail_var_text(x, out, verb, &own, why), out, DGXT_EC_NONE);
}

/*
 * An operation on the element of the n integers at at of the vector the
 * cell holds, whose elements are els; numbers: nm names the variable
 * alone. With other an element past the edge gives DGXT_ELEM_OUTSIDE.
 */
static int32_t elem_op(dgxt_ctx_t *x, dgxt_var_op_t op, const dgxt_elements_t *els, const dgxt_value_t *cell, const int32_t *at, uint32_t n,
                       const vname_t *nm, bool numbers, const dgxt_value_t *val, bool other, dgxt_value_t *out)
{
    dgxt_object_t *o    = cell->ref;
    const char    *verb = field_verb(op);
    char           why[DGXT_ELEM_WHY];
    int32_t        c;
    /* the vector stays while it is used: nothing here runs a script */
    if (o->tcl != x->tcl || (o->flags & DGXT_OBJECT_DEAD) || !o->ptr) {
        if ((c = dgxt_object_find(x, o->type, *cell, &o, out))) {
            if (op != DGXT_VAR_EXISTS) return c;
            dgxt_drop(mem_of(x), *out);
            *out = dgxt_value_int(0);
            return DGX_TCL_OK;
        }
    }
    switch (op) {
    case DGXT_VAR_LOAD:
    case DGXT_VAR_LOAD_LIST:
        c = els->at(x, o->ptr, DGXT_ELEM_READ, at, n, out, other ? NULL : why, out);
        break;
    case DGXT_VAR_EXISTS:
        *out = dgxt_value_int(els->at(x, o->ptr, DGXT_ELEM_FIND, at, n, NULL, NULL, NULL) == DGX_TCL_OK);
        return DGX_TCL_OK;
    case DGXT_VAR_STORE:
    case DGXT_VAR_INCR: {
        dgxt_value_t v = *val, e = dgxt_value_empty();
        if (op == DGXT_VAR_INCR) {
            int32_t a, b;
            if ((c = els->at(x, o->ptr, DGXT_ELEM_READ, at, n, &v, why, &e))) break;
            if ((c = int_of(x, v, &a, out))) return c;
            if ((c = int_of(x, *val, &b, out))) {
                dgxt_chain_begin(x, *out, "\n    (reading increment)");
                return c;
            }
            /* past 32 bits as in C, like every write to an element */
            v    = dgxt_value_int((int32_t)((uint32_t)a + (uint32_t)b));
            verb = "can't set \"";
        }
        /* a number written owns no memory, and v gets the number kept */
        c    = els->at(x, o->ptr, DGXT_ELEM_WRITE, at, n, &v, why, &e);
        *out = c == DGX_TCL_OK ? v : e;
        break;
    }
    case DGXT_VAR_UNSET:
        return fail_elem(x, out, verb, nm, at, numbers ? n : 0, "\": an element of a vector stays");
    default:
        return fail_elem(x, out, verb, nm, at, numbers ? n : 0, "\": an element of a vector is a number");
    }
    if (c == DGXT_ELEM_REFUSED || (c == DGXT_ELEM_OUTSIDE && !other)) return fail_elem(x, out, verb, nm, at, numbers ? n : 0, why);
    return c;
}

static inline dgxt_clink_t *clink_of(const dgxt_var_t *g)
{
    return (dgxt_clink_t *)g->value.obj;
}

/* a field of a variable that has none, or of no variable */
static COLD int32_t fail_no_fields(dgxt_ctx_t *x, dgxt_var_op_t op, const ref_t *base, const vname_t *nm, uint8_t flags, dgxt_value_t *out)
{
    const bool has = base->cell && base->cell->kind != DGXT_NONE;
    *out           = op == DGXT_VAR_EXISTS ? dgxt_value_int(0) : dgxt_value_empty();
    if (op == DGXT_VAR_EXISTS || (op == DGXT_VAR_UNSET && (flags & DGXT_UNSET_NOCOMPLAIN))) return DGX_TCL_OK;
    /* where a write finds no variable, Tcl makes an array: the message says what to use instead */
    bool        make = op != DGXT_VAR_LOAD && op != DGXT_VAR_LOAD_LIST && op != DGXT_VAR_UNSET;
    const char *why  = has  ? "\": variable isn't array"
                     : make ? "\": no such variable (DGX has no arrays, use a dict or a list)"
                            : "\": no such variable";
    int32_t     c    = fail_var(x, out, field_verb(op), nm, why);
    /* the element of a local the procedure compiles: Tcl's code names no variable */
    if (base->slot) DGXT_ERROR_CODE_TEXT(x, out, "TCL LOOKUP VARNAME");
    return c;
}

/* ---- Paths: a(1.b.c) ---- */

/* a path (dgxt_path_step()); then, unless NULL, one more after it: that of c(text) where c stands for a(1) */
typedef struct
{
    const char *at;
    size_t      len;
    const char *then;
    size_t      tlen;
    bool        num; /* the path is the index i */
    int32_t     i;
} path_t;

/* the next step of a path; false when it is the last */
static bool path_next(path_t *p, const char **step, size_t *len)
{
    dgxt_path_step(&p->at, &p->len, step, len);
    if (p->at || !p->then) return p->at != NULL;
    p->at   = p->then;
    p->len  = p->tlen;
    p->then = NULL;
    return true;
}

/* the text of a path of two parts, *n bytes to be freed; NULL without memory, or, *n 0, when its first part ends with a name after a dot, which would
 * take the second for its own */
static COLD char *path_join(dgxt_mem_t *m, const path_t *p, size_t *n)
{
    *n = 0;
    const char *at = p->at, *last = at, *step;
    size_t      len = p->len, slen;
    for (; at; dgxt_path_step(&at, &len, &step, &slen))
        last = at;
    if (p->len && last < p->at + p->len && *last == '.') return NULL;
    *n        = p->tlen > SIZE_MAX / 4 ? SIZE_MAX / 2 : p->len + 1 + p->tlen;
    char *tmp = dgxt_alloc(m, *n);
    if (!tmp) return NULL;
    memcpy(tmp, p->at, p->len);
    tmp[p->len] = '.';
    memcpy(tmp + p->len + 1, p->then, p->tlen);
    return tmp;
}

static NOINLINE int32_t cvar_path(dgxt_ctx_t *x, dgxt_var_op_t op, dgxt_var_t *g, int32_t field, const vname_t *nm, const path_t *p,
                                  dgxt_value_t *vals, uint32_t n, uint8_t flags, dgxt_value_t *out);

/*
 * An operation on the value a path leads to from the variable base, step by
 * step: a field of a structure, an element of a vector, which is the last,
 * or an element of anything else read as a list. What is written is changed
 * where it lies, each structure and list on the way copied first when
 * others hold it too; an error changes nothing. STORE at the place after
 * the last element of a list appends, as lset does. flags with VAR_ELSE:
 * an element past the end of a list or of a vector gives DGXT_ELEM_OUTSIDE.
 */
static NOINLINE int32_t path_op(dgxt_ctx_t *x, dgxt_var_op_t op, const ref_t *base, const vname_t *nm, path_t p, dgxt_value_t *vals, uint32_t n,
                                uint8_t flags, dgxt_value_t *out)
{
    dgxt_mem_t   *m     = mem_of(x);
    dgxt_value_t *cell  = base->cell, tmp = dgxt_value_none();
    const path_t  whole = p;
    const char   *step  = NULL, *why, *verb = field_verb(op);
    const bool    write = writes(op) || (flags & VAR_TAKE);
    size_t        len   = 0, jlen = 0;
    char         *joined = NULL;
    int32_t       c;
    if (!cell || dgxt_is_link(cell->kind) || cell->kind == DGXT_NONE) return fail_no_fields(x, op, base, nm, flags, out);
    *out = dgxt_value_empty();
    if (op == DGXT_VAR_UNSET && (flags & DGXT_UNSET_NOCOMPLAIN)) return DGX_TCL_OK;
    /* a trace is told of a path of one part */
    if (p.then && writes(op) && base->global && (base->global->flags & DGXT_VAR_TRACED) && !(joined = path_join(m, &p, &jlen)) && jlen) goto nomem;
    for (bool first = true, more = true; more; first = false) {
        if (cell->kind == DGXT_CVAR) {
            const dgx_tcl_struct_t *d = ((const dgxt_clink_t *)cell->obj)->desc;
            int                     i = -1;
            if (d) {
                more = path_next(&p, &step, &len);
                i    = dgxt_cstruct_find(d, step, len);
                why  = "\": no such field in struct";
                if (i < 0) goto fail;
                if (!more) return cvar_op(x, op, base->global, i, nm, vals, n, flags, out);
            }
            return cvar_path(x, op, base->global, i, nm, &p, vals, n, flags, out);
        }
        const dgxt_elements_t *els = elements_of(cell);
        dgxt_index_t           ix  = {.off = p.i};
        size_t                 count, i;
        if (p.num) more = false;
        else more = path_next(&p, &step, &len);
        if (els) {
            int32_t  at[2];
            uint32_t k = more ? 0 : index_text(step, len, at);
            if (k) c = elem_op(x, op, els, cell, at, k, nm, false, vals, flags & VAR_ELSE, out);
            else if (op == DGXT_VAR_EXISTS) *out = dgxt_value_int(0), c = DGX_TCL_OK;
            else c = fail_elem(x, out, verb, nm, NULL, 0, BAD_INDEX);
            goto done;
        }
        if (cell->kind == DGXT_STRUCT) {
            i   = dgxt_struct_find(cell->strct, step, len);
            why = cell->strct->dotted ? "\": no such field in struct: the field a.b is written ..a.b" : "\": no such field in struct";
            if (i == DGXT_DICT_NONE) goto fail;
            why = "\": struct fields can't be unset";
            if (!more && op == DGXT_VAR_UNSET) goto fail;
            if (write && dgxt_struct_unique(m, cell) != DGXT_OK) goto nomem;
            cell = &cell->strct->fields[i];
            continue;
        }
        why = first ? "\": variable isn't array" : "\": a step is no field of a structure and no index of a list";
        if (cell->kind == DGXT_REF || (!p.num && !dgxt_index_parse(step, len, &ix))) goto fail;
        if (cell->kind == DGXT_DICT && !write) count = 2 * dgxt_dict_count(*cell);
        else if (!write && DGXT_IS_WIDE(cell->kind)) count = 1; /* a list of itself, and an int64_t still after it is read */
        else {
            dgxt_status_t st = dgxt_list_get(m, cell, NULL);
            if (st == DGXT_ERR_NOMEM) goto nomem;
            if (st != DGXT_OK) goto fail;
            count = dgxt_list_count(*cell);
        }
        const int64_t at = ix.end ? (int64_t)count - 1 + ix.off : ix.off;
        const bool    add = !more && op == DGXT_VAR_STORE && at == (int64_t)count;
        why               = "\": list index out of range";
        if (!add && (at < 0 || at >= (int64_t)count)) {
            if (flags & VAR_ELSE) {
                c = DGXT_ELEM_OUTSIDE;
                goto done;
            }
            goto fail;
        }
        why = "\": list elements can't be unset";
        if (!more && op == DGXT_VAR_UNSET) goto fail;
        i = (size_t)at;
        if (write) {
            if (dgxt_list_unique(m, cell, add, NULL) != DGXT_OK) goto nomem;
            if (add) cell->list->items[cell->list->count++] = dgxt_value_none();
            cell = &cell->list->items[i];
        } else if (cell->kind == DGXT_LIST) cell = &cell->list->items[i];
        else if (!DGXT_IS_WIDE(cell->kind)) {
            /* an element with no cell of its own: of a constant list, or a key or a value of a dictionary */
            dgxt_value_t v = dgxt_ref(cell->kind != DGXT_DICT ? dgxt_list_item(*cell, i)
                                      : i & 1                 ? dgxt_dict_value(*cell, i / 2)
                                                              : dgxt_dict_key(*cell, i / 2));
            dgxt_drop(m, tmp);
            tmp  = v;
            cell = &tmp;
        }
    }
    ref_t r = {cell, NULL, NULL, false};
    c       = var_op(x, op, &r, nm, vals, n, flags, out);
    if (!c && writes(op) && base->global && (base->global->flags & (DGXT_VAR_WATCHED | DGXT_VAR_TRACED)) && !(flags & DGXT_VAR_QUIET)) {
        char   text[DGXT_NUM_TEXT_MAX];
        /* with the first part alone, which is not where the value lies, the result of the command stays what it wrote */
        told(x, base->global, nm,
             joined      ? joined
             : whole.num ? text
                         : whole.at,
             joined      ? jlen
             : whole.num ? dgxt_num_int_text(whole.i, text)
                         : whole.len,
             DGXT_TRACE_WRITE | (whole.then && !joined ? DGXT_VAR_ASIDE : flags & DGXT_VAR_ASIDE));
    }
done:
    dgxt_drop(m, tmp);
    if (joined) dgxt_free(m, joined, jlen);
    return c;
fail:
    if (op == DGXT_VAR_EXISTS) *out = dgxt_value_int(0), c = DGX_TCL_OK;
    else c = fail_var(x, out, verb, nm, why);
    /* the element of a local the procedure compiles: Tcl's code names no variable */
    if (c && base->slot && cell == base->cell && cell->kind != DGXT_STRUCT) DGXT_ERROR_CODE_TEXT(x, out, "TCL LOOKUP VARNAME");
    goto done;
nomem:
    c = dgxt_fail_nomem(out);
    goto done;
}

/* an operation on what lies at path p in a field of the variable g of the program, or in its value when field is -1: read, changed, written back */
static NOINLINE int32_t cvar_path(dgxt_ctx_t *x, dgxt_var_op_t op, dgxt_var_t *g, int32_t field, const vname_t *nm, const path_t *p,
                                  dgxt_value_t *vals, uint32_t n, uint8_t flags, dgxt_value_t *out)
{
    dgxt_mem_t   *m = mem_of(x);
    dgxt_clink_t *l = clink_of(g);
    dgxt_value_t  v = dgxt_value_empty(), res;
    if ((field < 0 ? dgxt_clink_read(m, l, &v) : dgxt_cfield_read(m, l->mem + l->desc->fields[field].offset, &l->desc->fields[field], &v)) != DGXT_OK)
        return dgxt_fail_nomem(out);
    ref_t   r = {&v, NULL, NULL, false};
    int32_t c = path_op(x, op, &r, nm, *p, vals, n, flags & (uint8_t)~VAR_TAKE, &res);
    if (!c && writes(op) && op != DGXT_VAR_UNSET && (c = cfield_store(x, g, field, v, nm, flags, out))) dgxt_drop(m, res);
    else *out = res;
    dgxt_drop(m, v);
    return c;
}

/* field_op() of the field of len bytes at name, nm naming the variable in messages: as written, or the variable that stands for the field */
static int32_t field_op_at(dgxt_ctx_t *x, dgxt_var_op_t op, const ref_t *base, const vname_t *nm, const char *name, size_t len, dgxt_value_t *vals,
                           uint32_t n, uint8_t flags, dgxt_value_t *out)
{
    dgxt_value_t *cell = base->cell;
    if (cell && cell->kind == DGXT_CVAR && ((const dgxt_clink_t *)cell->obj)->desc) {
        int i = dgxt_cstruct_find(((const dgxt_clink_t *)cell->obj)->desc, name, len);
        if (i >= 0) return cvar_op(x, op, base->global, i, nm, vals, n, flags, out);
    }
    size_t i = cell && cell->kind == DGXT_STRUCT ? dgxt_struct_find(cell->strct, name, len) : DGXT_DICT_NONE;
    /* what is no name of a field as it is may be a path */
    if (i == DGXT_DICT_NONE || (cell->strct->dotted && !dgxt_path_whole(name, len)))
        return path_op(x, op, base, nm, (path_t){.at = name, .len = len}, vals, n, flags, out);
    dgxt_mem_t *m = mem_of(x);
    *out          = dgxt_value_empty();
    if (op == DGXT_VAR_EXISTS) {
        *out = dgxt_value_int(1);
        return DGX_TCL_OK;
    }
    if (op == DGXT_VAR_UNSET)
        return flags & DGXT_UNSET_NOCOMPLAIN ? DGX_TCL_OK : fail_var(x, out, field_verb(op), nm, "\": struct fields can't be unset");
    /* a field written, or taken out to be written, is changed in a structure of its own */
    if ((op != DGXT_VAR_LOAD && op != DGXT_VAR_LOAD_LIST) || (flags & VAR_TAKE))
        if (dgxt_struct_unique(m, cell) != DGXT_OK) return dgxt_fail_nomem(out);
    ref_t   r = {&cell->strct->fields[i], NULL, NULL, false};
    int32_t c = var_op(x, op, &r, nm, vals, n, flags, out);
    if (!c && writes(op) && base->global && (base->global->flags & (DGXT_VAR_WATCHED | DGXT_VAR_TRACED)) && !(flags & DGXT_VAR_QUIET))
        told(x, base->global, nm, name, len, DGXT_TRACE_WRITE | (flags & DGXT_VAR_ASIDE));
    return c;
}

/* the field of len bytes at name of a variable found, which may itself stand for a field of another: then the path goes on from there */
static int32_t part_op(dgxt_ctx_t *x, dgxt_var_op_t op, const ref_t *base, const vname_t *nm, const char *name, size_t len, dgxt_value_t *vals,
                       uint32_t n, uint8_t flags, dgxt_value_t *out)
{
    if (!base->field) return field_op_at(x, op, base, nm, name, len, vals, n, flags, out);
    return path_op(x, op, base, nm, (path_t){.at = base->field->name, .len = base->field->len, .then = name, .tlen = len}, vals, n, flags, out);
}

/* whether the value of a cell has no fields: an index of it is that of a list */
static inline bool listed(const dgxt_value_t *cell)
{
    const uint8_t k = cell->kind;
    return k != DGXT_NONE && k != DGXT_STRUCT && k != DGXT_REF && k != DGXT_CVAR && !dgxt_is_link(k);
}

static int32_t field_op(dgxt_ctx_t *x, dgxt_var_op_t op, const ref_t *base, const vname_t *nm, dgxt_value_t *vals, uint32_t n, uint8_t flags,
                        dgxt_value_t *out)
{
    const char *name;
    size_t      len;
    dgxt_text_t t; /* the text of a number lies in it */
    if (nm->field.kind != DGXT_NONE) {
        if (nm->field.kind == DGXT_INT && base->cell && !base->field) {
            const dgxt_elements_t *els = elements_of(base->cell);
            if (els && op != DGXT_VAR_UNSET) return elem_op(x, op, els, base->cell, &nm->field.i, 1, nm, false, vals, false, out);
            if (listed(base->cell)) return path_op(x, op, base, nm, (path_t){.num = true, .i = nm->field.i}, vals, n, flags, out);
        }
        if (dgxt_text_of(mem_of(x), nm->field, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        name = t.bytes;
        len  = t.len;
    } else {
        size_t at = field_at(nm->text, nm->len);
        name      = nm->text + at;
        len       = nm->len - at - 1;
    }
    return part_op(x, op, base, nm, name, len, vals, n, flags, out);
}

/* ---- Variables in the memory of the program ---- */

/* a value that does not fit a field: can't set "name and why, which begins with \": "; no code of its own */
static COLD int32_t fail_fit(dgxt_ctx_t *x, dgxt_value_t *out, const vname_t *nm, const char *why)
{
    return coded(x, fail_var_text(x, out, "can't set \"", nm, why), out, DGXT_EC_NONE);
}

/* converts v for field i of the structure of g, or for its one field when i is -1, and writes it; the error in *out */
static NOINLINE int32_t cfield_store(dgxt_ctx_t *x, dgxt_var_t *g, int32_t i, dgxt_value_t v, const vname_t *nm, uint8_t flags, dgxt_value_t *out)
{
    dgxt_clink_t          *l = clink_of(g);
    const dgx_tcl_field_t *f = dgxt_clink_field(l, i < 0 ? 0 : (uint32_t)i);
    dgxt_cfit_t            fit;
    char                   why[DGXT_CFIT_WHY_MAX];
    switch (dgxt_cfield_fit(mem_of(x), f, v, &fit, why)) {
    case DGXT_CFIT_NOMEM:
        return dgxt_fail_nomem(out);
    case DGXT_CFIT_BAD:
        return fail_fit(x, out, nm, why);
    default:
        break;
    }
    /* the program may leave the field as it is, or refuse the value */
    if (l->ask) {
        dgx_tcl_write_t w = l->ask(x->tcl, l, x->owner, i, &fit);
        if (w == DGX_TCL_WRITE_REFUSE) return fail_fit(x, out, nm, "\": the program refuses the value");
        if (w == DGX_TCL_WRITE_SKIP) return DGX_TCL_OK;
    }
    if (dgxt_cfield_put(l->mem + f->offset, f, &fit) && l->changed) dgxt_changed(x->tcl, l, i);
    if ((g->flags & (DGXT_VAR_WATCHED | DGXT_VAR_TRACED)) && !(flags & DGXT_VAR_QUIET))
        told(x, g, nm, i < 0 ? NULL : f->name, i < 0 ? 0 : strlen(f->name), DGXT_TRACE_WRITE | (flags & DGXT_VAR_ASIDE));
    return DGX_TCL_OK;
}

/*
 * The error of a structure of the program g written whole, nm naming it:
 * can't set "settings": then a, b and c, or, for a key that is no field,
 * the message of a bad field. It is written straight into the string of
 * the message.
 */
static COLD int32_t fail_whole(dgxt_ctx_t *x, dgxt_value_t *out, const vname_t *nm, const dgxt_var_t *g, const dgxt_text_t *key, const char *a,
                               const char *b, const char *c)
{
    static const char       head[] = "can't set \"";
    const dgx_tcl_struct_t *d      = clink_of(g)->desc;
    size_t                  n      = sizeof head - 1 + nm->len + 3;
    size_t body   = key ? dgxt_cstruct_field_error(d, g->entry.name, g->entry.len, key->bytes, key->len, NULL, 0) : strlen(a) + strlen(b) + strlen(c);
    dgxt_str_t *s = nm->len < SIZE_MAX / 4 && body < SIZE_MAX / 4 ? dgxt_str_alloc(mem_of(x), n + body) : NULL;
    if (!s) return dgxt_fail_nomem(out);
    char *at = s->bytes;
#define PUT(t, len) (memcpy(at, (t), (len)), at += (len))
    PUT(head, sizeof head - 1);
    PUT(nm->text, nm->len);
    PUT("\": ", 3);
    if (key) dgxt_cstruct_field_error(d, g->entry.name, g->entry.len, key->bytes, key->len, at, body + 1);
    else {
        PUT(a, strlen(a));
        PUT(b, strlen(b));
        PUT(c, strlen(c));
    }
#undef PUT
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return coded(x, DGX_TCL_ERROR, out, DGXT_EC_NONE);
}

/*
 * Whether v is the value field f of the memory of l reads as already: a
 * whole write leaves such a field as it is, though the value would not fit
 * it, as NaN that the program put in a float, so that what is read whole is
 * written back whole.
 */
static COLD bool unchanged(dgxt_mem_t *m, const dgxt_clink_t *l, const dgx_tcl_field_t *f, dgxt_value_t v)
{
    dgxt_value_t now;
    dgxt_text_t  a, b;
    if (dgxt_cfield_read(m, l->mem + f->offset, f, &now) != DGXT_OK) return false;
    bool same = dgxt_text_of(m, now, &a) == DGXT_OK && dgxt_text_of(m, v, &b) == DGXT_OK && a.len == b.len && !memcmp(a.bytes, b.bytes, a.len);
    dgxt_drop(m, now);
    return same;
}

/*
 * A structure of the program written whole: v is a structure of the same
 * description, or reads as a dictionary of the same fields, each of which
 * must fit, or be what the field holds already. All are checked first;
 * then the function before a write, if any, is asked of each field, which
 * it sees only of a write that will be made unless it refuses; then all
 * are written, so the memory takes all or none. Then the program is told
 * of each field that changed, and the watches of the variable.
 */
DGXT_RARE static NOINLINE int32_t cstruct_assign(dgxt_ctx_t *x, dgxt_var_t *g, dgxt_value_t v, const vname_t *nm, uint8_t flags, dgxt_value_t *out)
{
    dgxt_mem_t             *m    = mem_of(x);
    dgxt_clink_t           *l    = clink_of(g);
    const dgx_tcl_struct_t *d    = l->desc;
    bool                    same = v.kind == DGXT_STRUCT && v.strct->tkind == DGXT_STYPE_C && v.strct->type == d;
    dgxt_value_t            dict = dgxt_ref(v);
    dgxt_error_t            err  = {0};
    int32_t                 c    = DGX_TCL_OK;
    dgxt_cfit_t             fit;
    char                    why[DGXT_CFIT_WHY_MAX];
    uint32_t                changed[(DGXT_MAX_FIELDS + 31) / 32], same_now[(DGXT_MAX_FIELDS + 31) / 32];
    memset(changed, 0, sizeof changed);
    memset(same_now, 0, sizeof same_now);
    if (!same && dgxt_dict_get(m, &dict, &err) != DGXT_OK) {
        dgxt_drop(m, dict);
        if (err.status == DGXT_ERR_NOMEM) return dgxt_fail_nomem(out);
        dgxt_error_text(&err, why);
        return fail_whole(x, out, nm, g, NULL, why, "", "");
    }
    /* pass 0 checks, pass 1 asks the program, pass 2 writes */
    for (int pass = 0; pass < 3 && !c; pass++) {
        for (uint32_t i = 0; i < d->count && !c; i++) {
            const dgx_tcl_field_t *f = &d->fields[i];
            dgxt_value_t           fv;
            size_t                 pos;
            if (same) fv = v.strct->fields[i];
            else if (dgxt_dict_find(m, dict, dgxt_value_ctext(f->name, (uint32_t)strlen(f->name)), &pos) != DGXT_OK) {
                c = dgxt_fail_nomem(out);
                break;
            } else if (pos == DGXT_DICT_NONE) {
                c = fail_whole(x, out, nm, g, NULL, "missing field \"", f->name, "\"");
                break;
            } else fv = dgxt_dict_value(dict, pos);
            if (same_now[i / 32] & (1u << (i % 32))) continue;
            vname_t fname = {nm->text, nm->len, dgxt_value_ctext(f->name, (uint32_t)strlen(f->name))};
            switch (dgxt_cfield_fit(m, f, fv, &fit, why)) {
            case DGXT_CFIT_NOMEM:
                c = dgxt_fail_nomem(out);
                break;
            case DGXT_CFIT_BAD:
                if (unchanged(m, l, f, fv)) same_now[i / 32] |= 1u << (i % 32);
                else c = fail_fit(x, out, &fname, why);
                break;
            default:
                if (pass == 2 && dgxt_cfield_put(l->mem + f->offset, f, &fit)) changed[i / 32] |= 1u << (i % 32);
                /* asked of each field once all fit, before any is written: one left as it is, or the error of all */
                if (pass == 1 && l->ask) {
                    dgx_tcl_write_t w = l->ask(x->tcl, l, x->owner, (int)i, &fit);
                    if (w == DGX_TCL_WRITE_REFUSE) c = fail_fit(x, out, &fname, "\": the program refuses the value");
                    else if (w == DGX_TCL_WRITE_SKIP) same_now[i / 32] |= 1u << (i % 32);
                }
                break;
            }
        }
        /* each field found: a key more is one of no field */
        for (size_t k = 0; !pass && !c && !same && dgxt_dict_count(dict) > d->count && k < dgxt_dict_count(dict); k++) {
            dgxt_text_t t;
            if (dgxt_text_of(m, dgxt_dict_key(dict, k), &t) != DGXT_OK) c = dgxt_fail_nomem(out);
            else if (dgxt_cstruct_find(d, t.bytes, t.len) < 0) c = fail_whole(x, out, nm, g, &t, NULL, NULL, NULL);
        }
    }
    dgxt_drop(m, dict);
    if (c) return c;
    for (uint32_t i = 0; l->changed && i < d->count; i++)
        if (changed[i / 32] & (1u << (i % 32))) dgxt_changed(x->tcl, l, (int)i);
    if ((g->flags & (DGXT_VAR_WATCHED | DGXT_VAR_TRACED)) && !(flags & DGXT_VAR_QUIET)) told(x, g, nm, NULL, 0, DGXT_TRACE_WRITE | (flags & DGXT_VAR_ASIDE));
    return DGX_TCL_OK;
}

/*
 * An operation on a variable that lives in the memory of the program: on
 * field i of its structure, or on the whole variable when i is -1. It is
 * read from memory; an operation that writes does on that value what it
 * does on any, and the result is written back converted, or the memory is
 * left as it was with the error of a value that does not fit. Neither the
 * variable nor a field is ever unset.
 */
static int32_t cvar_op(dgxt_ctx_t *x, dgxt_var_op_t op, dgxt_var_t *g, int32_t field, const vname_t *nm, dgxt_value_t *vals, uint32_t n,
                       uint8_t flags, dgxt_value_t *out)
{
    dgxt_mem_t   *m = mem_of(x);
    dgxt_clink_t *l = clink_of(g);
    dgxt_value_t  v = dgxt_value_empty(), res;
    dgxt_status_t st;
    switch (op) {
    case DGXT_VAR_EXISTS:
        *out = dgxt_value_int(1);
        return DGX_TCL_OK;
    case DGXT_VAR_UNSET:
        *out = dgxt_value_empty();
        if (flags & DGXT_UNSET_NOCOMPLAIN) return DGX_TCL_OK;
        return fail_var(x, out, "can't unset \"", nm,
                        field < 0 ? "\": the variable lives in the memory of the program" : "\": struct fields can't be unset");
    case DGXT_VAR_STORE:
        /* the value it had is not needed */
        st = DGXT_OK;
        break;
    default:
        st = field < 0 ? dgxt_clink_read(m, l, &v) : dgxt_cfield_read(m, l->mem + l->desc->fields[field].offset, &l->desc->fields[field], &v);
        break;
    }
    if (st != DGXT_OK) return dgxt_fail_nomem(out);
    if (op == DGXT_VAR_LOAD || op == DGXT_VAR_LOAD_LIST) {
        *out = v;
        return DGX_TCL_OK;
    }
    ref_t   r = {&v, NULL, NULL, false};
    int32_t c = var_op(x, op, &r, nm, vals, n, flags, &res);
    if (!c) {
        c = field < 0 && l->desc ? cstruct_assign(x, g, v, nm, flags, out) : cfield_store(x, g, field, v, nm, flags, out);
        if (c) dgxt_drop(m, res);
        else *out = res;
    } else *out = res;
    dgxt_drop(m, v);
    return c;
}

/*
 * An operation on a variable found, which may stand for a field: then it
 * acts on that field, and messages name the variable as nm does.
 */
DGXT_STEP DGXT_NEAR_STEP static int32_t ref_op(dgxt_ctx_t *x, dgxt_var_op_t op, const ref_t *r, const vname_t *nm, dgxt_value_t *vals, uint32_t n,
                                               uint8_t flags, dgxt_value_t *out)
{
    if (r->field) return field_op_at(x, op, r, nm, r->field->name, r->field->len, vals, n, flags, out);
    return var_op(x, op, r, nm, vals, n, flags, out);
}

DGXT_STEP int32_t dgxt_var_take(dgxt_ctx_t *x, dgxt_var_op_t op, dgxt_value_t name, bool *taken, dgxt_value_t *out)
{
    x->taken  = false;
    int32_t c = dgxt_var_named(x, op, name, NULL, 0, VAR_TAKE, out);
    *taken    = x->taken;
    return c;
}

/*
 * Whether name is a word of the module that names a local of the procedure
 * that runs (local_of_word()): then *r is the variable, found with no look
 * at the text for :: or a field, which no name of a local has, and *c what
 * keeping the words of the call for info level gave (resolve()).
 */
DGXT_STEP DGXT_NEAR_STEP static bool resolve_word(dgxt_ctx_t *x, dgxt_value_t name, bool write, ref_t *r, int32_t *c, dgxt_value_t *out)
{
    if (name.kind != DGXT_USTR) return false;
    dgxt_value_t *h    = frame_at(x, var_frame(x, x->frame));
    dgxt_value_t *cell = f_kind(h) == DGXT_FRAME_PROC ? local_of_word(x, h, dgxt_ustr_bytes(name.ustr), name.ustr->len) : NULL;
    if (!cell) return false;
    *c = write ? keep_words(x, h, cell, out) : DGX_TCL_OK;
    ref_of_cell(cell, r);
    r->slot = true;
    return true;
}

DGXT_STEP int32_t dgxt_var_named(dgxt_ctx_t *x, dgxt_var_op_t op, dgxt_value_t name, dgxt_value_t *vals, uint32_t n, uint8_t flags, dgxt_value_t *out)
{
    dgxt_text_t t;
    ref_t       r;
    int32_t     c;
    /* a value taken out is to be written back changed: a parameter keeps the words of its call before it is emptied */
    if (resolve_word(x, name, writes(op) || (flags & VAR_TAKE), &r, &c, out)) {
        vname_t own = {dgxt_ustr_bytes(name.ustr), name.ustr->len, dgxt_value_none()};
        return c ? c : ref_op(x, op, &r, &own, vals, n, flags, out);
    }
    if (dgxt_text_of(mem_of(x), name, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    vname_t nm    = {t.bytes, t.len, dgxt_value_none()};
    size_t  field = field_at(t.bytes, t.len);
    c             = resolve(x, t.bytes, field ? field - 1 : t.len, !field && creates(op), writes(op) || (flags & VAR_TAKE), &r, out);
    if (c) return c;
    if (field) return field_op(x, op, &r, &nm, vals, n, flags, out);
    return ref_op(x, op, &r, &nm, vals, n, flags, out);
}

DGXT_STEP dgxt_value_t *dgxt_var_cell(dgxt_ctx_t *x, dgxt_value_t name)
{
    dgxt_text_t  t;
    dgxt_value_t e = dgxt_value_none();
    ref_t        r;
    int32_t      c;
    if (!resolve_word(x, name, true, &r, &c, &e)) {
        if (dgxt_text_of(mem_of(x), name, &t) != DGXT_OK || field_at(t.bytes, t.len)) return NULL;
        c = resolve(x, t.bytes, t.len, false, true, &r, &e);
    }
    if (c) {
        dgxt_drop(mem_of(x), e);
        return NULL;
    }
    if (!r.cell || r.field || r.cell->kind == DGXT_NONE || r.cell->kind == DGXT_CVAR || (r.global && r.global->flags)) return NULL;
    return r.cell;
}

/* the element the n integers at ix name, going down from the list in v through lists nothing else holds; NULL when they name none */
static dgxt_value_t *own_item(dgxt_value_t *v, const dgxt_value_t *ix, uint32_t n)
{
    for (uint32_t k = 0; k < n; k++) {
        if (ix[k].kind != DGXT_INT || v->kind != DGXT_LIST || v->list->refs != 1 || (uint32_t)ix[k].i >= v->list->count) return NULL;
        v = &v->list->items[ix[k].i];
    }
    return v;
}

DGXT_STEP int32_t dgxt_var_set_item(dgxt_ctx_t *x, dgxt_value_t name, const dgxt_value_t *ix, uint32_t n, dgxt_value_t value, bool *set,
                                    dgxt_value_t *out)
{
    dgxt_mem_t *m = mem_of(x);
    dgxt_text_t t;
    ref_t       r;
    *set = false;
    int32_t c;
    if (resolve_word(x, name, true, &r, &c, out)) {
        t.bytes = dgxt_ustr_bytes(name.ustr);
        t.len   = name.ustr->len;
    } else {
        if (dgxt_text_of(m, name, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        if (field_at(t.bytes, t.len)) return DGX_TCL_OK;
        c = resolve(x, t.bytes, t.len, false, true, &r, out);
    }
    if (c) return c;
    dgxt_value_t *item = r.cell && !r.field ? own_item(r.cell, ix, n) : NULL;
    if (!item) return DGX_TCL_OK;
    /* the texts of the lists on the way are no longer theirs */
    dgxt_value_t *v = r.cell;
    for (uint32_t k = 0; k < n; k++) {
        dgxt_drop(m, v->list->text);
        v->list->text = dgxt_value_none();
        v             = &v->list->items[ix[k].i];
    }
    dgxt_value_t old = *item;
    *item            = dgxt_ref(value);
    dgxt_drop(m, old);
    *out       = dgxt_ref(*r.cell);
    *set       = true;
    vname_t nm = {t.bytes, t.len, dgxt_value_none()};
    written(x, &r, &nm, DGXT_TRACE_WRITE, 0);
    return DGX_TCL_OK;
}

/* ---- Links: global and upvar ---- */

/* what a link is made to: a cell that is no link, the value of a global variable or not, or a field of the variable there by name */
typedef struct
{
    dgxt_value_t *cell;
    bool          global;
    const char   *field;
    size_t        flen;
} target_t;

/*
 * The target of a link to the variable in cell, global when it is the value
 * of a global variable: the end of its links, so that a link never leads
 * to another. A variable that stands for a field gives that field. false
 * when that leads to a field of a field, which no link stands for.
 */
DGXT_STEP static COLD bool target_of(dgxt_value_t *cell, dgxt_var_t *global, target_t *t)
{
    dgxt_var_t   *g   = global;
    dgxt_value_t *end = chain_end(cell, &g);
    t->field          = NULL;
    t->flen           = 0;
    if (end->kind == DGXT_FIELD) {
        const dgxt_late_t *rec = late_of(end);
        g                      = end->aux8 & DGXT_LINK_GLOBAL ? var_of(end->link) : NULL;
        end                    = chain_end(end->link, &g);
        t->field               = rec->name;
        t->flen                = rec->len;
        if (end->kind == DGXT_FIELD) return false;
    }
    t->cell   = end;
    t->global = g != NULL;
    return true;
}

/* before the link in cell is replaced: the record of a field it leads to is freed, taken out of the records of frame h unless the link owns it */
DGXT_STEP static COLD void unlink_cell(dgxt_ctx_t *x, dgxt_value_t *h, dgxt_value_t *cell)
{
    if (cell->kind != DGXT_ALIAS || cell->link->kind != DGXT_FIELD) return;
    dgxt_late_t *rec = late_of(cell->link);
    if (!(cell->aux8 & DGXT_LINK_OWNED))
        for (dgxt_late_t **at = &h[2].late; *at; at = &(*at)->next)
            if (*at == rec) {
                *at = rec->next;
                break;
            }
    late_free(mem_of(x), rec);
}

/* whether the link in cell leads straight to the target */
static bool links_to(const dgxt_value_t *cell, const target_t *t)
{
    if (cell->kind != DGXT_ALIAS) return false;
    if (!t->field) return cell->link == t->cell && cell->link->kind != DGXT_FIELD;
    const dgxt_value_t *f = cell->link;
    if (f->kind != DGXT_FIELD || f->link != t->cell) return false;
    const dgxt_late_t *rec = late_of((dgxt_value_t *)f);
    return rec->len == t->flen && !memcmp(rec->name, t->field, t->flen);
}

/*
 * Makes the variable in cell stand for the target: a local of frame h, the
 * frame whose variables the code on top uses, which keeps the record of a
 * link to a field, or the global variable gvar. Its name, as messages give
 * it, is len bytes at name. A variable with a value of its own is the error
 * variable "x" already exists; one that stands for another already is made
 * to stand for this one. Every link leads to a cell of the frame it is made
 * in or of a frame below, or to a global variable, which a global variable
 * also does: a link never outlives what it leads to.
 */
DGXT_STEP static COLD int32_t make_link(dgxt_ctx_t *x, dgxt_value_t *h, dgxt_value_t *cell, dgxt_var_t *gvar, const target_t *t, const char *name, size_t len,
                         dgxt_value_t *out)
{
    dgxt_mem_t *m = mem_of(x);
    *out          = dgxt_value_empty();
    if (t->cell == cell && !t->field) return coded(x, fail_text(x, out, "can't upvar from variable to itself"), out, DGXT_EC_UPVAR_SELF);
    if ((cell->kind != DGXT_NONE && cell->kind != DGXT_ALIAS) || t->cell == cell)
        return coded(x, dgxt_fail(x, out, "variable \"", name, len, "\" already exists"), out, DGXT_EC_UPVAR_EXISTS);
    /* a variable a program watches stays itself, as one with traces does in Tcl */
    if (gvar && (gvar->flags & (DGXT_VAR_WATCHED | DGXT_VAR_TRACED)))
        return coded(x, dgxt_fail(x, out, "variable \"", name, len, "\" has traces: can't use for upvar"), out, DGXT_EC_UPVAR_TRACED);
    if (links_to(cell, t)) return DGX_TCL_OK;
    dgxt_value_t link = {.kind = DGXT_ALIAS, .aux8 = t->global ? DGXT_LINK_GLOBAL : 0, .link = t->cell};
    if (t->field) {
        dgxt_late_t *rec = late_new(m, DGXT_LATE_FIELD, t->field, t->flen);
        if (!rec) return dgxt_fail_nomem(out);
        rec->value      = link;
        rec->value.kind = DGXT_FIELD;
        link            = (dgxt_value_t){.kind = DGXT_ALIAS, .aux8 = gvar ? DGXT_LINK_OWNED : 0, .link = &rec->value};
        unlink_cell(x, h, cell);
        if (!gvar) {
            rec->next = h[2].late;
            h[2].late = rec;
        }
    } else unlink_cell(x, h, cell);
    *cell = link;
    if (gvar) gvar->flags |= DGXT_VAR_LINK;
    return DGX_TCL_OK;
}

/*
 * makes the local in cell, one of frame h, stand for a global variable, as GLOBAL does: h is the frame that owns the
 * local, not that of a body which names it
 */
DGXT_STEP static COLD int32_t make_alias(dgxt_ctx_t *x, dgxt_value_t *h, dgxt_value_t *cell, dgxt_var_t *g, const char *name, size_t len, dgxt_value_t *out)
{
    target_t t;
    if (!target_of(&g->value, g, &t)) {
        vname_t nm = {name, len, dgxt_value_none()};
        *out       = dgxt_value_empty();
        return fail_var(x, out, "can't access \"", &nm, "\": variable isn't array");
    }
    return make_link(x, h, cell, NULL, &t, name, len, out);
}

int32_t dgxt_global_named(dgxt_ctx_t *x, dgxt_value_t name, dgxt_value_t *out)
{
    dgxt_text_t t;
    *out = dgxt_value_empty();
    if (dgxt_text_of(mem_of(x), name, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    const char *s   = t.bytes;
    size_t      len = t.len;
    strip_global(&s, &len);
    if (has_namespace(s, len)) return fail_text(x, out, "namespaces are not supported");
    dgxt_value_t *h = frame_at(x, var_frame(x, x->frame));
    if (f_kind(h) != DGXT_FRAME_PROC) return DGX_TCL_OK;
    if (field_at(s, len))
        return coded(x, dgxt_fail(x, out, "bad variable name \"", t.bytes, t.len, "\": can't create a scalar variable that looks like an array element"),
                     out, DGXT_EC_UPVAR_ELEMENT);
    dgxt_value_t *cell = local_by_name(x, h, s, len, true);
    dgxt_var_t   *g    = cell ? var_make(x->tcl, s, len) : NULL;
    if (!g) return dgxt_fail_nomem(out);
    return make_alias(x, h, cell, g, s, len, out);
}

/* ---- Levels: upvar, info level, info vars ---- */

static void proc_name(dgxt_ctx_t *x, const dgxt_value_t *h, dgxt_text_t *name, char num[DGXT_NUM_TEXT_MAX]);

/* the kind of name the call of the procedure of frame h named it by, when INVOKE or INVOKE_X called it; DGXT_NAME_COMMAND for any other call */
static uint8_t called_as(dgxt_ctx_t *x, const dgxt_value_t *h)
{
    if (f_how(h) != DGXT_I_INVOKE && f_how(h) != DGXT_I_INVOKE_X) return DGXT_NAME_COMMAND;
    const dgxt_value_t *caller = frame_at(x, f_prev(h));
    const dgxt_unit_t  *cu     = &f_mod(caller)->unit;
    const uint8_t      *pc     = dgxt_unit_code(cu, f_block(caller)) + f_pc(caller);
    return cu->names[U16(pc - (f_how(h) == DGXT_I_INVOKE ? 3 : 2))].kind;
}

#if DGXT_COMPILER
static COLD bool next_by_list(dgxt_ctx_t *x, const dgxt_value_t *h);
#endif

/* whether next called the method, the constructor or the destructor of frame h: written, by its name, or by a list of eval */
static bool next_called(dgxt_ctx_t *x, const dgxt_value_t *h)
{
#if DGXT_COMPILER
    if (f_how(h) == HOW_NEXT || next_by_list(x, h)) return true;
#endif
    return called_as(x, h) == DGXT_NAME_NEXT;
}

/*
 * The frame whose variables the caller of the procedure of frame f uses,
 * the frame of a procedure or the script at the bottom. A method next
 * calls runs at the level of the method that called next, as TclOO runs it
 * in place of that one, as uplevel 1 would: its caller is that of the
 * method, which next may have called too.
 */
static uint32_t caller_frame(dgxt_ctx_t *x, uint32_t f)
{
    bool next;
    do {
        const dgxt_value_t *h = frame_at(x, f);
        next                  = f_kind(h) == DGXT_FRAME_PROC && next_called(x, h);
        f                     = var_frame(x, f_prev(h));
    } while (next);
    return f;
}

/*
 * The level of frame f: how many procedures run there and below it, 0 at
 * the global level. The body of uplevel runs at the level of the frame
 * whose variables it uses, so the procedures between the two are passed,
 * as are those of methods that called next (caller_frame()).
 */
static COLD uint32_t level_of(dgxt_ctx_t *x, uint32_t f)
{
    uint32_t level = 0;
    while (f != DGXT_NO_FRAME) {
        const dgxt_value_t *h = frame_at(x, f);
        level += f_kind(h) == DGXT_FRAME_PROC;
        f = h[1].aux8 == BODY_UPLEVEL ? f_locals(h) : f_kind(h) == DGXT_FRAME_PROC && next_called(x, h) ? caller_frame(x, f) : f_prev(h);
    }
    return level;
}

/*
 * The frame of a level no deeper than now, the level of the frame on top:
 * the frames whose variables code uses are those of procedures above the
 * bottom one, a body a command in C runs using those of its caller, and
 * the body of uplevel those of the frame of its level.
 */
static uint32_t frame_of_level(dgxt_ctx_t *x, uint32_t level, uint32_t now)
{
    uint32_t f = var_frame(x, x->frame);
    for (; now > level; now--)
        f = caller_frame(x, f);
    return f;
}

static COLD int32_t fail_level(dgxt_ctx_t *x, dgxt_value_t *out, const char *text, size_t len, dgxt_ecode_t ec)
{
    int32_t c = dgxt_fail(x, out, "bad level \"", text, len, "\"");
    dgxt_error_code(x, out, ec, text, len, false);
    return c;
}

typedef enum
{
    LEVEL_BAD,     /* no level, and the error bad level */
    LEVEL_DEFAULT, /* no level: the caller's */
    LEVEL_GIVEN,
} level_kind_t;

/*
 * A level word of upvar or uplevel, read as Tcl reads it
 * (dgxt_level_read()). *level: the level it gives, which may lie outside
 * the levels there are.
 */
static level_kind_t parse_level(const dgxt_text_t *t, uint32_t now, int64_t *level)
{
    int32_t n = 0;
    *level    = (int64_t)now - 1;
    switch (dgxt_level_read(t->bytes, t->len, &n)) {
    case DGXT_LEVEL_UP:
        *level = (int64_t)now - n;
        return LEVEL_GIVEN;
    case DGXT_LEVEL_ABSOLUTE:
        *level = n;
        return LEVEL_GIVEN;
    case DGXT_LEVEL_BAD:
        return LEVEL_BAD;
    default:
        return LEVEL_DEFAULT;
    }
}

/*
 * One pair of upvar: my, a variable of the frame on top, made to stand for
 * other, a variable of frame f. Checked in the order Tcl checks them: the
 * other variable, then my name, then what my variable holds.
 */
static COLD int32_t upvar_pair(dgxt_ctx_t *x, uint32_t f, dgxt_value_t other, dgxt_value_t my, dgxt_value_t *out)
{
    dgxt_mem_t *m = mem_of(x);
    dgxt_text_t ot, mt;
    if (dgxt_text_of(m, other, &ot) != DGXT_OK || dgxt_text_of(m, my, &mt) != DGXT_OK) return dgxt_fail_nomem(out);

    /* the other variable: ::x and the variables of the global level are global, the others locals of frame f, made when new */
    dgxt_value_t *fh = frame_at(x, f), *h = frame_at(x, var_frame(x, x->frame)), *ocell, *mcell;
    dgxt_var_t   *og = NULL, *mv = NULL;
    size_t        ofield = field_at(ot.bytes, ot.len), blen = ofield ? ofield - 1 : ot.len;
    const char   *bn      = ot.bytes;
    bool          oglobal = blen >= 2 && bn[0] == ':' && bn[1] == ':';
    vname_t       onm     = {ot.bytes, ot.len, dgxt_value_none()};
    target_t      t;
    strip_global(&bn, &blen);
    if (has_namespace(bn, blen)) return fail_text(x, out, "namespaces are not supported");
    if (oglobal || f_kind(fh) != DGXT_FRAME_PROC) {
        if (!(og = var_make(x->tcl, bn, blen))) return dgxt_fail_nomem(out);
        ocell = &og->value;
    } else if (!(ocell = local_by_name(x, fh, bn, blen, true))) return dgxt_fail_nomem(out);
    /* what has fields or elements by an index; a variable with no value may get one */
    bool         found = target_of(ocell, og, &t), fields = false;
    path_t       path  = {.at = t.field, .len = t.flen, .then = ot.bytes + ofield, .tlen = ofield ? ot.len - ofield - 1 : 0};
    if (found && ofield) {
        const char  *rest = path.then, *step;
        size_t       len = path.tlen, slen;
        dgxt_index_t ix;
        dgxt_path_step(&rest, &len, &step, &slen);
        fields = t.field || t.cell->kind == DGXT_NONE || t.cell->kind == DGXT_STRUCT ||
                 (t.cell->kind == DGXT_CVAR && ((const dgxt_clink_t *)t.cell->obj)->desc) || elements_of(t.cell) ||
                 (t.cell->kind != DGXT_REF && dgxt_index_parse(step, slen, &ix));
    }
    if (!found || (ofield && !fields)) {
        *out = dgxt_value_empty();
        return fail_var(x, out, "can't access \"", &onm, "\": variable isn't array");
    }

    /* my variable: global at the global level or when named with ::, which cannot stand for a local */
    const char *mn      = mt.bytes;
    size_t      mlen    = mt.len;
    bool        mglobal = f_kind(h) != DGXT_FRAME_PROC;
    for (size_t i = 0; i + 1 < mt.len && !mglobal; i++)
        mglobal = mt.bytes[i] == ':' && mt.bytes[i + 1] == ':';
    *out = dgxt_value_empty();
    if (mglobal && !t.global)
        return coded(
            x, dgxt_fail(x, out, "bad variable name \"", mt.bytes, mt.len, "\": can't create namespace variable that refers to procedure variable"),
            out, DGXT_EC_UPVAR_INVERTED);
    if (field_at(mt.bytes, mt.len))
        return coded(
            x, dgxt_fail(x, out, "bad variable name \"", mt.bytes, mt.len, "\": can't create a scalar variable that looks like an array element"),
            out, DGXT_EC_UPVAR_ELEMENT);
    strip_global(&mn, &mlen);
    if (has_namespace(mn, mlen)) return fail_text(x, out, "namespaces are not supported");
    if (mglobal) {
        if (!(mv = var_make(x->tcl, mn, mlen))) return dgxt_fail_nomem(out);
        mcell = &mv->value;
    } else if (!(mcell = local_by_name(x, h, mn, mlen, true))) return dgxt_fail_nomem(out);

    /* a parameter linked may change by the short way from now on */
    int32_t c      = og ? DGX_TCL_OK : keep_words(x, fh, ocell, out);
    char   *joined = NULL;
    size_t  jlen   = 0;
    if (c) return c;
    if (ofield && t.field) {
        /* a field of what a link already stands for: the path goes on */
        if (!(joined = path_join(m, &path, &jlen)) && jlen) return dgxt_fail_nomem(out);
        if (!joined) return fail_var(x, out, "can't access \"", &onm, "\": variable isn't array");
        t.field = joined;
        t.flen  = jlen;
    } else if (ofield) {
        t.field = path.then;
        t.flen  = path.tlen;
    }
    c = make_link(x, h, mcell, mv, &t, mt.bytes, mt.len, out);
    if (joined) dgxt_free(m, joined, jlen);
    return c;
}

/* the frame whose variables upvar links to: that of the level word gives, or of the caller for NULL */
static COLD int32_t upvar_frame(dgxt_ctx_t *x, const dgxt_value_t *word, uint32_t *f, dgxt_value_t *out)
{
    /* the caller of a procedure, which is what upvar mostly names, by 1 or by no level: found without counting the levels */
    *f = var_frame(x, x->frame);
    if (f_kind(frame_at(x, *f)) == DGXT_FRAME_PROC && (!word || (word->kind == DGXT_INT && word->i == 1))) {
        *f = caller_frame(x, *f);
        return DGX_TCL_OK;
    }
    uint32_t     now   = level_of(x, x->frame);
    int64_t      level = (int64_t)now - 1;
    level_kind_t kind  = LEVEL_DEFAULT;
    dgxt_text_t  t     = {.bytes = "1", .len = 1};
    *out               = dgxt_value_empty();
    if (word) {
        if (dgxt_text_of(mem_of(x), *word, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        kind = parse_level(&t, now, &level);
    }
    if (kind == LEVEL_BAD) return fail_level(x, out, t.bytes, t.len, DGXT_EC_LEVEL);
    if (level < 0 || level > now)
        return kind == LEVEL_GIVEN ? fail_level(x, out, t.bytes, t.len, DGXT_EC_LEVEL) : fail_level(x, out, "1", 1, DGXT_EC_LEVEL);
    if (kind == LEVEL_DEFAULT && word) return fail_level(x, out, t.bytes, t.len, DGXT_EC_LEVEL);
    *f = frame_of_level(x, (uint32_t)level, now);
    return DGX_TCL_OK;
}

/*
 * The upvar most procedures begin with: other, a word of the module that names a local of the procedure that called this
 * one, and the local mslot of this one, which has no value yet. false for anything else, with nothing done, or without
 * memory: the general way tells.
 */
DGXT_STEP DGXT_NEAR_FEW static bool upvar_quick(dgxt_ctx_t *x, dgxt_value_t other, uint32_t mslot)
{
    dgxt_value_t      *h = frame_at(x, x->frame), *fh = frame_at(x, f_prev(h)), e;
    const dgxt_unit_t *u = &f_mod(h)->unit;
    /* a method may have been called by next, and then has another caller */
    if (f_kind(h) != DGXT_FRAME_PROC || f_kind(fh) != DGXT_FRAME_PROC || u->blocks[f_block(h)].parent != DGXT_NONE16) return false;
    dgxt_value_t *mcell = &x->cells[f_locals(h) + mslot], *ocell, *to;
    u                   = &f_mod(fh)->unit;
    uint32_t oslot      = slot_of(u, &u->blocks[f_block(fh)], other);
    if (oslot == NO_SLOT || mcell->kind != DGXT_NONE) return false;
    to = ocell = &x->cells[f_locals(fh) + oslot];
    if (ocell->kind == DGXT_ALIAS) to = ocell->link;
    if (dgxt_is_link(to->kind)) return false;
    if (oslot < f_nparams(fh) && keep_words(x, fh, ocell, &e)) return false;
    *mcell = (dgxt_value_t){.kind = DGXT_ALIAS, .aux8 = to == ocell ? 0 : ocell->aux8 & DGXT_LINK_GLOBAL, .link = to};
    return true;
}

COLD int32_t dgxt_upvar(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    /* with an odd number of words the first is the level */
    bool                given = n & 1;
    uint32_t            f, i = given;
    const dgxt_value_t *h = frame_at(x, x->frame);
    *out                  = dgxt_value_empty();
    /* the pairs of the level above that the short way takes, up to the first it does not */
    if (f_kind(h) == DGXT_FRAME_PROC && (!given || (w->kind == DGXT_INT && w->i == 1)))
        for (; i + 1 < n; i += 2) {
            uint32_t slot = slot_of(&f_mod(h)->unit, &f_mod(h)->unit.blocks[f_block(h)], w[i + 1]);
            if (slot == NO_SLOT || !upvar_quick(x, w[i], slot)) break;
        }
    if (i + 1 >= n) return DGX_TCL_OK;
    int32_t c = upvar_frame(x, given ? w : NULL, &f, out);
    for (; !c && i + 1 < n; i += 2)
        c = upvar_pair(x, f, w[i], w[i + 1], out);
    if (!c) *out = dgxt_value_empty();
    return c;
}

/* appends a copy of a text to a list being made; false without memory */
static COLD bool add_text(dgxt_mem_t *m, dgxt_value_t *list, const char *a, size_t alen, const char *b, size_t blen)
{
    dgxt_value_t v;
    dgxt_error_t err = {0};
    if (!alen) {
        if (dgxt_str_new(m, b, blen, &v) != DGXT_OK) return false;
    } else {
        dgxt_str_t *s = dgxt_str_alloc(m, alen + blen);
        if (!s) return false;
        memcpy(s->bytes, a, alen);
        memcpy(s->bytes + alen, b, blen);
        s->bytes[alen + blen] = 0;
        v                     = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    }
    dgxt_status_t st = dgxt_list_append(m, list, v, &err);
    dgxt_drop(m, v);
    return st == DGXT_OK;
}

/*
 * The words of the call of the procedure of frame h, as a list: the name it
 * was called by and the words given it, as they were when it was called;
 * for a method of a class of objects, the words TclOO gives, those for info
 * level when level is set. False without memory.
 */
static COLD bool call_words(dgxt_ctx_t *x, dgxt_value_t *h, bool level, dgxt_value_t *out)
{
    dgxt_mem_t        *m      = mem_of(x);
    const dgxt_block_t *p      = frame_proc(h);
    dgxt_late_t       *kept   = frame_words(h);
    dgxt_value_t      *copies = frame_copies(x, h);
    uint32_t           np = f_nparams(h), fixed = np && p && (p->flags & DGXT_PROC_ARGS) ? np - 1 : np;
    dgxt_value_t       r   = dgxt_value_empty();
    dgxt_error_t       err = {0};
    dgxt_text_t        t;
    bool               ok;
    char                num[DGXT_NUM_TEXT_MAX];
    proc_name(x, h, &t, num);
    /* a method of a class of objects: the words before its parameters, of which the object, the first, is none */
    int32_t self = dgxt_build.objects ? dgxt_build.objects->words(x, h, t.bytes, t.len, level, &r) : 0;
    ok           = self ? self > 0 : add_text(m, &r, NULL, 0, t.bytes, t.len);
    for (uint32_t i = self > 0; ok && i < np && (i < f_given(h) || i == fixed); i++) {
        /* the parameters as the call set them: copies, a list kept, or the parameters themselves when nothing changed one */
        dgxt_value_t v = copies ? copies[i] : kept ? dgxt_list_item(kept->value, i) : x->cells[f_locals(h) + i];
        if (i < fixed) {
            ok = dgxt_list_append(m, &r, v, &err) == DGXT_OK;
            continue;
        }
        /* args: the words left over */
        dgxt_value_t rest = dgxt_ref(v);
        ok                = dgxt_list_get(m, &rest, &err) == DGXT_OK;
        for (size_t k = 0, count = ok ? dgxt_list_count(rest) : 0; ok && k < count; k++)
            ok = dgxt_list_append(m, &r, dgxt_list_item(rest, k), &err) == DGXT_OK;
        dgxt_drop(m, rest);
    }
    if (!ok) {
        dgxt_drop(m, r);
        return false;
    }
    *out = r;
    return true;
}

/*
 * info level ?number?: the level of the frame on top, or the words of the
 * call of a level, 1 and up, or counted down from the level on top by 0 and
 * less: the name the procedure was called by and the words given it, as
 * they were when it was called.
 */
COLD int32_t dgxt_info_level(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t *m   = mem_of(x);
    uint32_t    now = level_of(x, x->frame);
    int32_t     lv, c;
    dgxt_text_t t;
    if (!n) {
        *out = dgxt_value_int((int32_t)now);
        return DGX_TCL_OK;
    }
    if ((c = int_of(x, w[0], &lv, out))) return c;
    int64_t level = lv <= 0 ? (int64_t)now + lv : lv;
    if (level < 1 || level > now) {
        if (dgxt_text_of(m, w[0], &t) != DGXT_OK) return dgxt_fail_nomem(out);
        return fail_level(x, out, t.bytes, t.len, DGXT_EC_STACK_LEVEL);
    }
    dgxt_value_t r;
    if (!call_words(x, frame_at(x, frame_of_level(x, (uint32_t)level, now)), true, &r)) return dgxt_fail_nomem(out);
    *out = r;
    return DGX_TCL_OK;
}

/* whether a name is to be given: it matches the pattern, NULL matching all */
static bool name_wanted(const dgxt_text_t *pattern, const char *name, size_t len)
{
    return !pattern || dgxt_glob_match(pattern->bytes, pattern->len, name, len, false);
}

/* the names of the locals of frame h that the pattern matches, in the order of their slots, then those made at run time; links too when links */
static COLD bool local_names(dgxt_ctx_t *x, dgxt_value_t *h, const dgxt_text_t *pattern, bool links, dgxt_value_t *r)
{
    dgxt_mem_t         *m   = mem_of(x);
    const dgxt_unit_t  *u   = &f_mod(h)->unit;
    const dgxt_block_t *b   = &u->blocks[f_block(h)];
    dgxt_error_t        err = {0};
    for (uint32_t slot = 0; slot < b->nlocals; slot++) {
        uint8_t            kind = x->cells[f_locals(h) + slot].kind;
        const dgxt_ustr_t *s    = local_name(f_mod(h), f_block(h), slot);
        /* a local the code keeps for itself is none of the variables */
        if (s == &no_name_text.ustr || kind == DGXT_NONE || (!links && dgxt_is_link(kind)) || !name_wanted(pattern, dgxt_ustr_bytes(s), s->len))
            continue;
        /* the names of a module that may go are copied */
        if (f_mod(h)->transient) {
            if (!add_text(m, r, NULL, 0, dgxt_ustr_bytes(s), s->len)) return false;
        } else if (dgxt_list_append(m, r, dgxt_value_ustr(s), &err) != DGXT_OK) return false;
    }
    /* the list holds the newest first: they are given in the order they were made */
    uint32_t count = 0;
    for (dgxt_late_t *l = h[2].late; l; l = l->next)
        count++;
    while (count--) {
        dgxt_late_t *l = h[2].late;
        for (uint32_t k = 0; k < count; k++)
            l = l->next;
        if (l->kind != DGXT_LATE_LOCAL || l->value.kind == DGXT_NONE || (!links && dgxt_is_link(l->value.kind)) ||
            !name_wanted(pattern, l->name, l->len))
            continue;
        if (!add_text(m, r, NULL, 0, l->name, l->len)) return false;
    }
    return true;
}

/*
 * info vars, locals, globals, commands, procs ?pattern?. A pattern that
 * begins with :: names global variables or commands, given with :: before
 * them, but by info globals without; one with :: further on names a
 * namespace, of which there are none. A variable is given when it has a
 * value or stands for another: errorInfo before any error is not.
 */
COLD int32_t dgxt_info_names(dgxt_ctx_t *x, dgxt_names_t which, const dgxt_value_t *pattern, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x);
    dgxt_text_t  pt, *p = NULL;
    dgxt_value_t r = dgxt_value_empty(), *h = frame_at(x, var_frame(x, x->frame));
    dgxt_error_t err    = {0};
    const char  *prefix = "";
    size_t       plen   = 0;
    bool         ok     = true;
    dgx_tcl_t   *tcl    = x->tcl;
    if (pattern) {
        if (dgxt_text_of(m, *pattern, &pt) != DGXT_OK) return dgxt_fail_nomem(out);
        p = &pt;
        if (which != DGXT_NAMES_LOCALS && pt.len >= 2 && pt.bytes[0] == ':' && pt.bytes[1] == ':') {
            strip_global(&pt.bytes, &pt.len);
            if (which != DGXT_NAMES_GLOBALS) prefix = "::", plen = 2;
            if (which == DGXT_NAMES_VARS) which = DGXT_NAMES_GLOBALS;
        }
        if (which != DGXT_NAMES_LOCALS && has_namespace(pt.bytes, pt.len)) {
            *out = r;
            return DGX_TCL_OK;
        }
    }
    if (which == DGXT_NAMES_VARS && f_kind(h) != DGXT_FRAME_PROC) which = DGXT_NAMES_GLOBALS;
    switch (which) {
    case DGXT_NAMES_VARS:
    case DGXT_NAMES_LOCALS:
        if (f_kind(h) == DGXT_FRAME_PROC) ok = local_names(x, h, p, which == DGXT_NAMES_VARS, &r);
        break;
    case DGXT_NAMES_GLOBALS:
        for (uint32_t b = 0; ok && b < tcl->vars_size; b++)
            for (dgxt_entry_t *e = tcl->vars[b]; ok && e; e = e->next)
                if (((dgxt_var_t *)e)->value.kind != DGXT_NONE && name_wanted(p, e->name, e->len))
                    ok = add_text(m, &r, prefix, plen, e->name, e->len);
        break;
    default:
        for (int i = 0; ok && which == DGXT_NAMES_COMMANDS && i < DGXT_CORE_COUNT; i++) {
            /* one a script cannot name is none of its commands */
            const char *name = dgxt_core[i].name;
            size_t      len  = strlen(name);
            if (!(dgxt_core[i].flags & DGXT_CORE_INNER) && name_wanted(p, name, len)) ok = add_text(m, &r, prefix, plen, name, len);
        }
        for (uint32_t b = 0; ok && b < tcl->cmds_size; b++)
            for (dgxt_entry_t *e = tcl->cmds[b]; ok && e; e = e->next) {
                const dgxt_command_t *c = (const dgxt_command_t *)e;
                if (c->mod && (which == DGXT_NAMES_COMMANDS || c->kind == DGXT_COMMAND_PROC) && name_wanted(p, e->name, e->len))
                    ok = add_text(m, &r, prefix, plen, e->name, e->len);
            }
        /* the commands in C, a name of subcommands once: the first of its run in the first set that has it */
        for (const dgxt_set_t *set = tcl->sets; ok && which == DGXT_NAMES_COMMANDS && set; set = set->next)
            for (uint32_t i = 0; ok && i < set->count; i++) {
                const char *name = set_command(set, i)->name;
                size_t      len  = strlen(name);
                uint32_t    first;
                bool        before = i && !strcmp(set_command(set, i - 1)->name, name);
                for (const dgxt_set_t *other = set->next; !before && other; other = other->next)
                    before = set_range(other, name, len, &first) != 0;
                if (!before && name_wanted(p, name, len)) ok = add_text(m, &r, prefix, plen, name, len);
            }
        /* the objects, and the classes that make them, of the modules and in C, which are commands too, as in TclOO */
        for (uint32_t i = 0; ok && which == DGXT_NAMES_COMMANDS && i < tcl->nnames; i++) {
            dgxt_text_t t;
            bool        made;
            dgxt_text_peek(tcl->names[i]->text, &t);
            if (dgxt_object_form(t.bytes, t.len, &made) && name_wanted(p, t.bytes, t.len)) ok = add_text(m, &r, prefix, plen, t.bytes, t.len);
        }
        for (const dgxt_module_t *md = tcl->modules; ok && which == DGXT_NAMES_COMMANDS && md; md = md->next)
            for (uint32_t i = 0; ok && i < md->unit.head->nclasses; i++) {
                const dgxt_class_t *k = &md->unit.classes[i];
                if (k->name == DGXT_NONE16 || !(k->flags & DGXT_CLASS_OBJECTS)) continue;
                const dgxt_ustr_t *s = dgxt_unit_str(&md->unit, k->name);
                if (name_wanted(p, dgxt_ustr_bytes(s), s->len)) ok = add_text(m, &r, prefix, plen, dgxt_ustr_bytes(s), s->len);
            }
        for (const dgxt_set_t *set = tcl->sets; ok && which == DGXT_NAMES_COMMANDS && set; set = set->next)
            for (uint32_t i = 0; ok && i < set->nclasses; i++) {
                const dgx_tcl_class_t *k   = set->classes[i];
                size_t                 len = strlen(k->name);
                if (k->ctor && dgxt_class_find(tcl, k->name, len, NULL) == k && !dgxt_c_named(tcl, k->name, len) && name_wanted(p, k->name, len))
                    ok = add_text(m, &r, prefix, plen, k->name, len);
            }
        break;
    }
    (void)err;
    if (!ok) {
        dgxt_drop(m, r);
        return dgxt_fail_nomem(out);
    }
    *out = r;
    return DGX_TCL_OK;
}

/* the name of the parameter or the field of instruction PARAM and the others at pc, as its errors give it */
DGXT_STEP static vname_t owner_name(dgxt_ctx_t *x, const uint8_t *pc)
{
    const dgxt_unit_t *u    = &f_mod(frame_at(x, x->frame))->unit;
    uint32_t           k    = U16(pc + 2);
    const dgxt_ustr_t *name = dgxt_unit_str(u, pc[0] == DGXT_I_FIELD ? u->names[k].name : k);
    return (vname_t){dgxt_ustr_bytes(name), name->len, dgxt_value_none()};
}

/*
 * dgxt_owner_ops_t::insn: PARAM and the others at pc the long way (code.h).
 * In code no owner runs, the error that says so, what the instruction pops
 * left for the error to take. Else a value written where the parameter
 * lies in the owner, or through its function set, a value that does not
 * fit an error first; a field read through its function get.
 */
DGXT_STEP static int32_t owner_insn(dgxt_ctx_t *x, const uint8_t *pc, dgxt_value_t *out)
{
    static const dgx_tcl_field_t param = {.name = "", .size = 4, .kind = DGX_TCL_FIELD_INT32};
    const dgx_tcl_owner_t       *o     = x->tcl->owner;
    uint32_t                     op = pc[0], number = pc[1];
    dgxt_mem_t                  *m = mem_of(x);
    if (!x->owner) {
        vname_t nm = owner_name(x, pc);
        return fail_var(x, out, op == DGXT_I_PARAM || op == DGXT_I_FIELD ? "can't read \"" : "can't set \"", &nm, "\": no owner runs the code");
    }
    if (op == DGXT_I_FIELD) {
        dgx_tcl_number_t n = o->get(x->owner, number);
        x->cells[x->sp++]  = n.is_float ? dgxt_value_float(n.f) : dgxt_value_int(n.i);
        return DGX_TCL_OK;
    }
    int32_t *at = (int32_t *)(void *)((char *)x->owner + o->params) + number, value = 0;
    if (op == DGXT_I_PARAM) {
        x->cells[x->sp++] = dgxt_value_int(*at);
        return DGX_TCL_OK;
    }
    vname_t nm = owner_name(x, pc);
    int32_t c  = DGX_TCL_OK;
    if (op == DGXT_I_PARAM_SET || op == DGXT_I_PARAM_SET_VOID) {
        dgxt_value_t v = x->cells[--x->sp];
        dgxt_cfit_t  fit;
        char         why[DGXT_CFIT_WHY_MAX];
        switch (dgxt_cfield_fit(m, &param, v, &fit, why)) {
        case DGXT_CFIT_NOMEM:
            c = dgxt_fail_nomem(out);
            break;
        case DGXT_CFIT_BAD:
            c = fail_fit(x, out, &nm, why);
            break;
        default:
            value = fit.i;
            break;
        }
        dgxt_drop(m, v);
    } else {
        int32_t inc = (int8_t)pc[4];
        if (op == DGXT_I_PARAM_INCR) {
            dgxt_value_t v = x->cells[--x->sp];
            c              = int_of(x, v, &inc, out);
            /* as Tcl, a chain of its own that says which word it was */
            if (c) dgxt_chain_begin(x, *out, "\n    (reading increment)");
            dgxt_drop(m, v);
        }
        dgxt_num_status_t st = c ? DGXT_NUM_OK : dgxt_int_add(*at, inc, &value);
        if (st != DGXT_NUM_OK) c = fail_num(x, out, st);
    }
    if (c) return c;
    if (o->set) {
        /* the function of the owner writes it, or refuses the value */
        if (dgxt_owner_set(x->tcl, x->owner, number, value) != DGX_TCL_OK) return fail_fit(x, out, &nm, "\": the owner refuses the value");
    } else *at = value;
    if (op == DGXT_I_PARAM_SET || op == DGXT_I_PARAM_INCR) x->cells[x->sp++] = dgxt_value_int(*at);
    return DGX_TCL_OK;
}

/*
 * A variable instruction at pc, on the stack of the context: it takes its
 * values, and its name or field under them, and pushes its result. On an
 * error the stack is left as it is, for the exception to cut.
 */
DGXT_STEP static NOINLINE int32_t var_insn(dgxt_ctx_t *x, const uint8_t *pc, dgxt_value_t *out, uint32_t *len)
{
    /* a short form: the instruction it stands for, with its result not pushed, and with the increment in the instruction */
    uint32_t op   = dgxt_insn_first(pc[0]);
    bool     keep = true, inc = false;
    switch (op) {
    case DGXT_I_STORE_L_VOID:
    case DGXT_I_STORE_G_VOID:
        op   = op == DGXT_I_STORE_L_VOID ? DGXT_I_STORE_L : DGXT_I_STORE_G;
        keep = false;
        break;
    case DGXT_I_INCR_L_K:
    case DGXT_I_INCR_G_K:
        inc = true;
        /* fall through */
    case DGXT_I_INCR_L_VOID:
    case DGXT_I_INCR_G_VOID:
        op   = op == DGXT_I_INCR_L_VOID || op == DGXT_I_INCR_L_K ? DGXT_I_INCR_L : DGXT_I_INCR_G;
        keep = false;
        break;
    default:
        break;
    }
    op -= DGXT_I_VAR;
    dgxt_var_op_t vop     = (dgxt_var_op_t)(op / DGXT_FORMS);
    dgxt_form_t   form    = (dgxt_form_t)(op % DGXT_FORMS);
    uint32_t      olen    = form == DGXT_FORM_S ? 0 : form == DGXT_FORM_G || form == DGXT_FORM_GE ? 2 : 1;
    uint16_t      operand = olen == 2 ? U16(pc + 1) : olen ? pc[1] : 0;
    uint8_t       extra   = vop == DGXT_VAR_APPEND || vop == DGXT_VAR_LAPPEND || vop == DGXT_VAR_UNSET ? pc[1 + olen] : 0;
    uint32_t      nvals   = vop == DGXT_VAR_STORE || vop == DGXT_VAR_INCR ? 1 : vop == DGXT_VAR_APPEND || vop == DGXT_VAR_LAPPEND ? extra : 0;
    uint8_t       flags   = vop == DGXT_VAR_UNSET ? extra & DGXT_UNSET_NOCOMPLAIN : 0; /* the byte of APPEND is a count, no flags */
    uint32_t      nstack  = inc ? 0 : nvals;
    bool          named   = form == DGXT_FORM_S || form == DGXT_FORM_LE || form == DGXT_FORM_GE;
    dgxt_value_t  k       = dgxt_value_int(inc ? (int8_t)pc[1 + olen] : 0);
    dgxt_value_t *sp = x->cells + x->sp, *vals = inc ? &k : sp - nvals, *key = named ? sp - nstack - 1 : NULL;
    *len             = 1 + olen + (vop == DGXT_VAR_APPEND || vop == DGXT_VAR_LAPPEND || vop == DGXT_VAR_UNSET) + inc;
    dgxt_value_t *h  = frame_at(x, x->frame);
    ref_t         r    = {0};
    vname_t       nm   = {"", 0, dgxt_value_none()};
    dgxt_value_t  none = dgxt_value_none(), res;
    int32_t       c;
    if (form == DGXT_FORM_L || form == DGXT_FORM_LE) {
        const dgxt_ustr_t *s = local_name(f_mod(h), f_block(h), operand);
        ref_of_cell(&x->cells[f_locals(h) + operand], &r);
        r.slot  = true;
        nm.text = dgxt_ustr_bytes(s);
        nm.len  = s->len;
    } else if (form == DGXT_FORM_G || form == DGXT_FORM_GE) {
        const dgxt_unit_t *u = &f_mod(h)->unit;
        const dgxt_ustr_t *s = dgxt_unit_str(u, u->names[operand].name);
        const char        *n = dgxt_ustr_bytes(s);
        size_t             l = s->len;
        strip_global(&n, &l);
        /* info exists of a name no variable has makes none */
        dgxt_var_t *g = vop == DGXT_VAR_EXISTS && !u->links[operand] ? var_find(x->tcl, n, l) : var_link(x->tcl, f_mod(h), operand);
        if (g) ref_follow(&g->value, g, &r);
        else if (vop == DGXT_VAR_EXISTS) ref_of_cell(&none, &r);
        else return dgxt_fail_nomem(out);
        nm.text = dgxt_ustr_bytes(s);
        nm.len  = s->len;
    }
    if (form == DGXT_FORM_S) c = dgxt_var_named(x, vop, *key, vals, nvals, flags, &res);
    else if (named) {
        nm.field = *key;
        c        = field_op(x, vop, &r, &nm, vals, nvals, flags, &res);
    } else c = ref_op(x, vop, &r, &nm, vals, nvals, flags, &res);
    if (c) {
        *out = res;
        return c;
    }
    dgxt_value_t *base = key ? key : sp - nstack;
    drop_cells(x, (uint32_t)(base - x->cells), x->sp);
    if (vop != DGXT_VAR_UNSET && keep) *base++ = res;
    else if (vop != DGXT_VAR_UNSET) dgxt_drop(mem_of(x), res);
    x->sp = (uint32_t)(base - x->cells);
    return DGX_TCL_OK;
}

/* the text of an index of ELEM of shape, its values at v and its constants, as it was written: the name of a field */
static COLD int32_t index_name(dgxt_ctx_t *x, uint32_t shape, const int8_t added[2], const dgxt_value_t *v, dgxt_value_t *name)
{
    dgxt_mem_t  *m = mem_of(x);
    dgxt_value_t s = dgxt_value_empty();
    for (uint32_t k = 0, mark = shape; k < ((shape & DGXT_ELEM_TWO) ? 2u : 1u); k++, mark >>= 2) {
        const uint32_t sign = mark & DGXT_ELEM_SIGN;
        dgxt_value_t   part[4];
        uint32_t       n = 0;
        if (k) part[n++] = dgxt_value_ctext(shape & DGXT_ELEM_SPACE ? ", " : ",", shape & DGXT_ELEM_SPACE ? 2 : 1);
        part[n++] = *v++;
        if (sign) {
            part[n++] = dgxt_value_ctext(sign == DGXT_ELEM_PLUS ? "+" : "-", 1);
            part[n++] = *v++;
        }
        if (added[k] > 0) part[n++] = dgxt_value_ctext("+", 1);
        if (added[k]) part[n++] = dgxt_value_int(added[k]);
        dgxt_value_t e = dgxt_value_empty();
        int32_t      c = append_texts(x, &s, part, n, &e);
        if (c) {
            dgxt_drop(m, s);
            *name = e;
            return c;
        }
    }
    *name = s;
    return DGX_TCL_OK;
}

/* the kind of a cell with its other fields before the word 0, in one store */
static inline __attribute__((always_inline)) void put_kind(dgxt_value_t *cell, uint32_t kind)
{
    _Static_assert(offsetof(dgxt_value_t, kind) == 0 && offsetof(dgxt_value_t, aux16) == 2, "the first four bytes are kind, aux8 and aux16");
    __builtin_memcpy(__builtin_assume_aligned(cell, _Alignof(dgxt_value_t)), &kind, sizeof kind);
}

/* the vector a cell refers to, or the variable it is a link to, or NULL: what the elements of dgxt_elements_t are of. A dead object has no ptr */
static inline const dgx_tcl_vector_t *vector_in(const dgxt_ctx_t *x, const dgxt_value_t *cell)
{
    if (__builtin_expect(cell->kind != DGXT_REF, 0)) {
        if (cell->kind != DGXT_ALIAS) return NULL;
        cell = cell->link;
    }
    return elements_of(cell) && cell->ref->tcl == x->tcl ? cell->ref->ptr : NULL;
}

/*
 * The first four bytes of a cell that is marked as a reference to a vector of the interpreter tcl. The mark, in aux8
 * and aux16 of the cell, is the number of the life of tcl, so another interpreter does not take it for its own. The
 * executor marks the cell of a variable when it first looks for an element there, and copies of the value keep the
 * mark. It stays true as long as the value: an object that has elements keeps its type, and one destroyed has no ptr.
 * Two interpreters alive at once would have the same mark if 2^24 others had been made between them.
 */
static inline uint32_t vector_word(const dgx_tcl_t *tcl)
{
    const dgxt_value_t marked = {.kind = DGXT_REF, .aux8 = (uint8_t)tcl->life, .aux16 = (uint16_t)(tcl->life >> 8)};
    uint32_t           word;
    __builtin_memcpy(&word, &marked, sizeof word);
    return word;
}

static inline __attribute__((always_inline)) uint32_t first_word(const dgxt_value_t *cell)
{
    uint32_t word;
    __builtin_memcpy(&word, __builtin_assume_aligned(cell, _Alignof(dgxt_value_t)), sizeof word);
    return word;
}

/* the vector a cell with a reference refers to, the cell marked then, or NULL */
static NOINLINE const dgx_tcl_vector_t *vector_mark(const dgxt_ctx_t *x, dgxt_value_t *cell, uint32_t word)
{
    const dgx_tcl_vector_t *v = vector_in(x, cell);
    if (v) put_kind(cell, word);
    return v;
}

/* vector_in() of a variable, short for a cell that is marked; word is vector_word() */
static inline __attribute__((always_inline)) const dgx_tcl_vector_t *vector_var(const dgxt_ctx_t *x, dgxt_value_t *cell, uint32_t word)
{
    if (__builtin_expect(first_word(cell) != word, 0)) {
        if (cell->kind == DGXT_ALIAS) cell = cell->link;
        if (cell->kind != DGXT_REF) return NULL;
        if (first_word(cell) != word) return vector_mark(x, cell, word);
    }
    return cell->ref->ptr;
}

/* element i of a vector of the types used less: uint16, those that share a byte, and colors as 0xRRGGBB */
static NOINLINE int32_t vector_other(const dgx_tcl_vector_t *v, size_t i)
{
    if (v->kind == DGX_TCL_VECTOR_UINT16) return ((const uint16_t *)v->data)[i];
    if (dgxt_vector_small(v->kind)) return dgxt_vector_small_at(v, i);
    return (int32_t)(v->kind == DGX_TCL_VECTOR_RGB565 ? dgxt_vector_rgb16(((const uint16_t *)v->data)[i])
                                                      : dgxt_vector_rgb24((const uint8_t *)v->data + 3 * i));
}

/* writes one; false for a number that is no color */
static NOINLINE bool vector_put_other(const dgx_tcl_vector_t *v, size_t i, uint32_t c)
{
    const uint8_t rgb[] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
    if (v->kind == DGX_TCL_VECTOR_UINT16) ((uint16_t *)v->data)[i] = (uint16_t)c;
    else if (dgxt_vector_small(v->kind)) dgxt_vector_small_put(v, i, c);
    else if (c > 0xffffffu) return false;
    else if (v->kind == DGX_TCL_VECTOR_RGB565) ((uint16_t *)v->data)[i] = dgx_rgb_to_16(rgb[0], rgb[1], rgb[2]);
    else memcpy((uint8_t *)v->data + 3 * i, rgb, sizeof rgb);
    return true;
}

/* element i of a vector as a value */
static inline void vector_load(const dgx_tcl_vector_t *v, size_t i, dgxt_value_t *to)
{
    int32_t n;
    if (v->kind == DGX_TCL_VECTOR_UINT8) n = ((const uint8_t *)v->data)[i];
    else if (v->kind == DGX_TCL_VECTOR_INT16) n = ((const int16_t *)v->data)[i];
    else if (v->kind == DGX_TCL_VECTOR_INT32) n = ((const int32_t *)v->data)[i];
    else if (v->kind == DGX_TCL_VECTOR_INT8) n = ((const int8_t *)v->data)[i];
    else if (v->kind == DGX_TCL_VECTOR_FLOAT) {
        const float f = ((const float *)v->data)[i];
        put_kind(to, DGXT_FLOAT);
        to->f = f;
        return;
    } else n = vector_other(v, i);
    put_kind(to, DGXT_INT);
    to->i = n;
}

/* writes an integer to element i of a vector; false for a constant vector and for a number that is no color */
static inline bool vector_put_int(const dgx_tcl_vector_t *v, size_t i, int32_t n)
{
    if (v->constant) return false;
    if (v->kind <= DGX_TCL_VECTOR_UINT8) ((uint8_t *)v->data)[i] = (uint8_t)n;
    else if (v->kind == DGX_TCL_VECTOR_INT16) ((uint16_t *)v->data)[i] = (uint16_t)n;
    else if (v->kind == DGX_TCL_VECTOR_INT32) ((int32_t *)v->data)[i] = n;
    else if (v->kind == DGX_TCL_VECTOR_FLOAT) ((float *)v->data)[i] = (float)n;
    else return vector_put_other(v, i, (uint32_t)n);
    return true;
}

/* writes a float to element i of a vector of floats; false for any other vector, a constant one and NaN */
static inline bool vector_put_float(const dgx_tcl_vector_t *v, size_t i, float f)
{
    if (v->constant || v->kind != DGX_TCL_VECTOR_FLOAT || f != f) return false;
    ((float *)v->data)[i] = f;
    return true;
}

/* adds an integer to element i of a vector of integers, past its width as in C; false for any other vector and a constant one */
static inline bool vector_incr(const dgx_tcl_vector_t *v, size_t i, int32_t n)
{
    if (v->constant) return false;
    if (v->kind <= DGX_TCL_VECTOR_UINT8) ((uint8_t *)v->data)[i] += (uint8_t)n;
    else if (v->kind <= DGX_TCL_VECTOR_UINT16) ((uint16_t *)v->data)[i] += (uint16_t)n;
    else if (v->kind == DGX_TCL_VECTOR_INT32) ((uint32_t *)v->data)[i] += (uint32_t)n;
    else if (dgxt_vector_small(v->kind)) return vector_put_other(v, i, (uint32_t)vector_other(v, i) + (uint32_t)n);
    else return false;
    return true;
}

static inline bool vector_store(const dgx_tcl_vector_t *v, size_t i, const dgxt_value_t *from)
{
    return from->kind == DGXT_INT ? vector_put_int(v, i, from->i) : from->kind == DGXT_FLOAT && vector_put_float(v, i, from->f);
}

/* lets a value go, with the test of its kind here */
#define LET_GO(m, v)                              \
    do {                                               \
        if (DGXT_COUNTED((v).kind)) dgxt_drop((m), v); \
    } while (0)

/* a step of a path: the integer i, unless text is not NULL */
typedef struct
{
    const char *text;
    size_t      len;
    int32_t     i;
} step_t;

/* the step a value on the stack is; false when it may be several, or is no integer and no string */
static inline bool step_of(const dgxt_value_t *v, step_t *s)
{
    s->text = NULL;
    s->len  = 0;
    s->i    = v->i;
    if (v->kind == DGXT_INT) return true;
    if (v->kind == DGXT_USTR) s->text = dgxt_ustr_bytes(v->ustr), s->len = v->ustr->len;
    else if (v->kind == DGXT_STR) s->text = v->str->bytes, s->len = v->str->len;
    else return false;
    if (!s->len) return false;
    for (size_t i = 0; i < s->len; i++)
        if (s->text[i] == '.') return false;
    return true;
}

/* the place of a step in a list of count elements, in *at, which may lie outside it; false when it is no index */
static inline bool step_place(const step_t *s, size_t count, int64_t *at)
{
    dgxt_index_t ix = {.off = s->i};
    if (s->text && !dgxt_index_parse(s->text, s->len, &ix)) return false;
    *at = ix.end ? (int64_t)count - 1 + ix.off : ix.off;
    return true;
}

/* the instruction for path_quick(): what as in PATH, its shape and constant; PATH_LOCAL for a local slot of the frame on top */
#define PATH_INSN(what, shape, add) ((uint32_t)(what) | (uint32_t)(shape) << 8 | (uint32_t)(uint8_t)(add) << 16)
#define PATH_LOCAL                  (1u << 24)

/*
 * The steps on the stack from the value a variable holds, cell, of the
 * global variable g or NULL, to a field of a structure, an element of a
 * list or of a vector, which is read or written: the way with no text made
 * of the path, for what the values are as they lie, with no trace, no
 * watch and no error. Gives the new top of the stack; NULL leaves all as it
 * was, but for structures and lists that are now held by the variable
 * alone, for path_op(), which does the rest and tells of what does not fit.
 */
DGXT_PATHS static NOINLINE dgxt_value_t *path_quick(dgxt_ctx_t *x, dgxt_value_t *cell, dgxt_var_t *g, uint32_t insn, dgxt_value_t *sp)
{
    const uint32_t what = (insn & 0x7f) >> DGXT_ELEM_SHIFT, steps = insn >> 8 & 15, bent = insn >> 12 & 15;
    const int8_t   add   = (int8_t)(insn >> 16);
    const bool     write = what >= DGXT_ELEM_STORE;
    dgxt_mem_t    *m     = mem_of(x);
    dgxt_value_t  *val = sp - (what >= DGXT_ELEM_LOAD_ELSE), *const key = val - steps, now, res;
    const char    *link  = NULL; /* what is left of the path of a link, whose steps come first */
    size_t         left  = 0;
    ref_t          r;
    step_t         s;
    int64_t        at;
    ref_follow(cell, g, &r);
    if (!r.cell) return NULL;
    if (r.field) link = r.field->name, left = r.field->len;
    cell = r.cell;
    if (write) {
        if (r.global && (r.global->flags & (DGXT_VAR_WATCHED | DGXT_VAR_TRACED))) return NULL;
        if (insn & PATH_LOCAL) {
            /* a parameter whose words are not kept yet: keep_words() */
            dgxt_value_t *h = frame_at(x, x->frame), *params = &x->cells[f_locals(h)];
            if (f_kind(h) == DGXT_FRAME_PROC && cell >= params && cell < params + f_nparams(h) && !frame_copies(x, h) && !frame_words(h)) return NULL;
        }
    }
    now = *cell;
    for (uint32_t k = 0; k < steps;) {
        bool more = true;
        if (link) {
            dgxt_path_step(&link, &left, &s.text, &s.len);
            s.i = 0;
            if (now.kind == DGXT_REF) return NULL;
        } else {
            if (!step_of(&key[k], &s)) return NULL;
            if (add && k == bent) {
                if (s.text || __builtin_add_overflow(s.i, (int32_t)add, &s.i)) return NULL;
            }
            more = ++k < steps;
        }
        if (now.kind == DGXT_STRUCT) {
            size_t i;
            if (!s.text || (i = dgxt_struct_find(now.strct, s.text, s.len)) == DGXT_DICT_NONE) return NULL;
            if (write) {
                if (dgxt_struct_unique(m, cell) != DGXT_OK) return NULL;
                cell = &cell->strct->fields[i];
                now  = *cell;
            } else now = now.strct->fields[i];
            continue;
        }
        if (now.kind == DGXT_LIST || now.kind == DGXT_ULIST) {
            const size_t count = dgxt_list_count(now);
            if (!step_place(&s, count, &at)) return NULL;
            const bool grow = at == (int64_t)count && !more && (what == DGXT_ELEM_STORE || what == DGXT_ELEM_STORE_VOID);
            if (!grow && (at < 0 || at >= (int64_t)count)) {
                if (what != DGXT_ELEM_LOAD_ELSE && what != DGXT_ELEM_LOAD_ZERO) return NULL;
                res = what == DGXT_ELEM_LOAD_ELSE ? *val : dgxt_value_int(0);
                goto loaded;
            }
            if (write) {
                if (dgxt_list_unique(m, cell, grow, NULL) != DGXT_OK) return NULL;
                if (grow) cell->list->items[cell->list->count++] = dgxt_value_none();
                cell = &cell->list->items[(size_t)at];
                now  = *cell;
            } else now = dgxt_list_item(now, (size_t)at);
            continue;
        }
        /* the last step, into a vector of numbers without rows apart */
        const dgx_tcl_vector_t *v = more || s.text ? NULL : vector_in(x, &now);
        if (!v || v->stride != v->width || (uint32_t)s.i >= v->count) return NULL;
        if (write) {
            if (what == DGXT_ELEM_INCR || what == DGXT_ELEM_INCR_VOID ? val->kind != DGXT_INT || !vector_incr(v, (uint32_t)s.i, val->i)
                                                                      : !vector_store(v, (uint32_t)s.i, val))
                return NULL;
        }
        vector_load(v, (uint32_t)s.i, &res);
        /* a number written is counted by nothing */
        if (what == DGXT_ELEM_LOAD_ELSE) LET_GO(m, *val);
        goto loaded;
    }
    if (!write) {
        if ((insn & DGXT_PATH_LIST) && now.kind != DGXT_LIST && now.kind != DGXT_ULIST && now.kind != DGXT_DICT && now.kind != DGXT_STRUCT)
            return NULL;
        res = dgxt_ref(now);
        if (what == DGXT_ELEM_LOAD_ELSE) LET_GO(m, *val);
    } else if (what == DGXT_ELEM_INCR || what == DGXT_ELEM_INCR_VOID) {
        if (now.kind != DGXT_INT || val->kind != DGXT_INT || __builtin_add_overflow(now.i, val->i, &now.i)) return NULL;
        *cell = res = now;
    } else {
        /* the value goes from the stack to its place; the old one is let go last, as its release may read the variable */
        *cell = *val;
        res   = what == DGXT_ELEM_STORE ? dgxt_ref(*val) : dgxt_value_none();
        *val  = dgxt_value_none();
        for (uint32_t k = 0; k < steps; k++)
            LET_GO(m, key[k]);
        *key = res;
        LET_GO(m, now);
        return key + (what == DGXT_ELEM_STORE);
    }
loaded:
    for (uint32_t k = 0; k < steps; k++)
        LET_GO(m, key[k]);
    *key = res;
    return key + (what < DGXT_ELEM_STORE_VOID);
}

/* PATH at pc by path_quick() */
DGXT_PATHS static NOINLINE dgxt_value_t *path_at(dgxt_ctx_t *x, dgxt_module_t *mod, dgxt_value_t *locals, const uint8_t *pc, dgxt_value_t *sp)
{
    const uint32_t form = pc[1] & DGXT_ELEM_FORM, insn = PATH_INSN(pc[1], pc[2], pc[5]);
    if (form == DGXT_ELEM_LOCAL) return path_quick(x, &locals[U16(pc + 3)], NULL, insn | PATH_LOCAL, sp);
    dgxt_var_t *g = form == DGXT_ELEM_GLOBAL ? mod->unit.links[U16(pc + 3)] : NULL;
    return g ? path_quick(x, &g->value, g, insn, sp) : NULL;
}

/*
 * A form .le or .ge of LOAD, STORE or INCR, op, whose field on the stack is
 * one step. A field read by a name written in the module of the struct, as
 * nearly all are, is found here, without the ways of path_quick(): no name
 * of such a structure, one that is not dotted, is a path.
 */
DGXT_PATHS static NOINLINE dgxt_value_t *field_quick(dgxt_ctx_t *x, dgxt_module_t *mod, dgxt_value_t *locals, const uint8_t *pc, uint32_t what,
                                                     dgxt_value_t *sp)
{
    const bool  local = *pc == DGXT_I_LOAD_LE || *pc == DGXT_I_STORE_LE || *pc == DGXT_I_INCR_LE;
    dgxt_var_t *g     = local ? NULL : mod->unit.links[U16(pc + 1)];
    if (!local && !g) return NULL;
    dgxt_value_t *cell = local ? &locals[pc[1]] : &g->value;
    if (what == DGXT_ELEM_LOAD && sp[-1].kind == DGXT_USTR) {
        const dgxt_value_t *v = cell->kind == DGXT_ALIAS ? cell->link : cell;
        if (v->kind == DGXT_STRUCT && v->strct->tkind == DGXT_STYPE_MODULE && !v->strct->dotted) {
            const size_t i = dgxt_struct_place(v->strct, dgxt_ustr_bytes(sp[-1].ustr));
            if (i != DGXT_DICT_NONE) {
                sp[-1] = dgxt_ref(v->strct->fields[i]);
                return sp;
            }
        }
    }
    return path_quick(x, cell, g, PATH_INSN(what << DGXT_ELEM_SHIFT, 1, 0) | (local ? PATH_LOCAL : 0), sp);
}

/*
 * ELEM at pc on an element of a vector that a local or a global variable
 * holds, with integers for its index and a number to read or write: what the
 * executor leaves of the ways it has itself. Gives the new top of the stack;
 * NULL leaves all as it was for elem_insn(), which does the rest and tells
 * of what does not fit.
 */
static NOINLINE dgxt_value_t *elem_quick(dgxt_ctx_t *x, dgxt_module_t *mod, dgxt_value_t *locals, const uint8_t *pc, dgxt_value_t *sp)
{
    const uint32_t          what = pc[1] >> DGXT_ELEM_SHIFT, form = pc[1] & DGXT_ELEM_FORM, shape = pc[2];
    dgxt_value_t           *cell = &locals[U16(pc + 3)];
    dgxt_var_t             *g    = NULL;
    const dgx_tcl_vector_t *v;
    if (form == DGXT_ELEM_GLOBAL) {
        g = mod->unit.links[U16(pc + 3)];
        if (!g) return NULL;
        cell = &g->value;
    } else if (form != DGXT_ELEM_LOCAL) return NULL;
    if (!(v = vector_in(x, cell))) {
        /* one step into a list or a structure */
        if (shape & ~DGXT_ELEM_ADD) return NULL;
        return path_quick(x, cell, g, PATH_INSN(pc[1] & ~DGXT_ELEM_FORM, 1, pc[5]) | (g ? 0 : PATH_LOCAL), sp);
    }
    dgxt_value_t *const val = sp - (what >= DGXT_ELEM_LOAD_ELSE), *const key = val - dgxt_elem_values(shape);
    const dgxt_value_t *k = key;
    uint32_t            at[2], n = 0, mark = shape;
    size_t              i;
    bool                in;
    do {
        if (k->kind != DGXT_INT) return NULL;
        at[n] = (uint32_t)k++->i + (uint32_t)(int8_t)pc[5 + n];
        if (mark & DGXT_ELEM_SIGN) {
            if (k->kind != DGXT_INT || k->i == INT32_MIN) return NULL;
            at[n] = (uint32_t)index_add((int32_t)at[n], mark & DGXT_ELEM_MINUS ? -k->i : k->i);
            k++;
        }
        mark >>= 2;
    } while (++n < ((shape & DGXT_ELEM_TWO) ? 2u : 1u));
    if (n == 1) {
        if (v->stride != v->width) return NULL;
        i  = at[0];
        in = i < v->count;
    } else {
        if (!v->height) return NULL;
        in = at[0] < v->width && at[1] < v->height;
        i  = in ? (size_t)at[1] * v->stride + at[0] : 0;
    }
    if (what == DGXT_ELEM_LOAD_ZERO || what == DGXT_ELEM_LOAD_ELSE) {
        const dgxt_value_t other = what == DGXT_ELEM_LOAD_ELSE ? *val : dgxt_value_int(0);
        if (!in) *key = other;
        else {
            vector_load(v, i, key);
            if (DGXT_COUNTED(other.kind)) dgxt_drop(mem_of(x), other);
        }
        return key + 1;
    }
    if (!in) return NULL;
    if (what == DGXT_ELEM_LOAD) {
        vector_load(v, i, key);
        return key + 1;
    }
    if (what == DGXT_ELEM_STORE || what == DGXT_ELEM_STORE_VOID) in = vector_store(v, i, val);
    else in = val->kind == DGXT_INT && vector_incr(v, i, val->i);
    if (!in) return NULL;
    if (what >= DGXT_ELEM_STORE_VOID) return key;
    /* the value of set and incr is the number the vector kept */
    vector_load(v, i, key);
    return key + 1;
}

/* the text of a path of n steps at v, add added to step bent */
static COLD int32_t path_name(dgxt_ctx_t *x, const dgxt_value_t *v, uint32_t n, uint32_t bent, int8_t add, dgxt_value_t *name)
{
    dgxt_value_t part[2 * DGXT_PATH_MAX + 1], s = dgxt_value_empty(), e = dgxt_value_empty();
    uint32_t     count = 0;
    for (uint32_t k = 0; k < n; k++) {
        if (k) part[count++] = dgxt_value_ctext(".", 1);
        part[count++] = v[k];
        if (!add || k != bent) continue;
        if (add > 0) part[count++] = dgxt_value_ctext("+", 1);
        part[count++] = dgxt_value_int(add);
    }
    int32_t c = append_texts(x, &s, part, count, &e);
    if (c) {
        dgxt_drop(mem_of(x), s);
        s = e;
    }
    *name = s;
    return c;
}

/*
 * ELEM or PATH at pc, as var_insn(): the values of the index are added up when the
 * variable holds a vector, and joined to the name of a field otherwise.
 */
static NOINLINE int32_t elem_insn(dgxt_ctx_t *x, const uint8_t *pc, dgxt_value_t *out)
{
    static const uint8_t ops[DGXT_ELEM_WHATS] = {
        [DGXT_ELEM_LOAD] = DGXT_VAR_LOAD,      [DGXT_ELEM_LOAD_ZERO] = DGXT_VAR_LOAD, [DGXT_ELEM_LOAD_ELSE] = DGXT_VAR_LOAD,
        [DGXT_ELEM_STORE] = DGXT_VAR_STORE,    [DGXT_ELEM_INCR] = DGXT_VAR_INCR,      [DGXT_ELEM_STORE_VOID] = DGXT_VAR_STORE,
        [DGXT_ELEM_INCR_VOID] = DGXT_VAR_INCR,
    };
    const bool             path  = pc[0] == DGXT_I_PATH;
    const uint32_t         what = (path ? pc[1] & ~DGXT_PATH_LIST : pc[1]) >> DGXT_ELEM_SHIFT, form = pc[1] & DGXT_ELEM_FORM, shape = pc[2],
                   operand          = U16(pc + 3);
    const dgxt_var_op_t    op       = path && (pc[1] & DGXT_PATH_LIST) ? DGXT_VAR_LOAD_LIST : (dgxt_var_op_t)ops[what];
    const int8_t           added[2] = {(int8_t)pc[5], path ? 0 : (int8_t)pc[6]};
    dgxt_value_t          *val = x->cells + x->sp - (what >= DGXT_ELEM_LOAD_ELSE), *key = val - (path ? shape & 15 : dgxt_elem_values(shape)),
                 *h            = frame_at(x, x->frame);
    const dgxt_unit_t     *u = &f_mod(h)->unit;
    const dgxt_elements_t *els = NULL;
    const dgxt_ustr_t     *s;
    dgxt_value_t           res = dgxt_value_empty();
    ref_t                  r;
    int32_t                c = DGX_TCL_OK, at[2];
    if (form == DGXT_ELEM_LOCAL) {
        s = local_name(f_mod(h), f_block(h), operand);
        ref_of_cell(&x->cells[f_locals(h) + operand], &r);
        r.slot = true;
    } else if (form == DGXT_ELEM_GLOBAL) {
        dgxt_var_t *g = var_link(x->tcl, f_mod(h), operand);
        if (!g) return dgxt_fail_nomem(out);
        s = dgxt_unit_str(u, u->names[operand].name);
        ref_follow(&g->value, g, &r);
    } else {
        s = dgxt_unit_value(u, operand).ustr;
        if ((c = resolve(x, dgxt_ustr_bytes(s), s->len, false, writes(op), &r, out))) return c;
    }
    vname_t    nm   = {dgxt_ustr_bytes(s), s->len, dgxt_value_none()};
    const bool other = what == DGXT_ELEM_LOAD_ELSE || what == DGXT_ELEM_LOAD_ZERO;
    const bool text  = path || (shape == 0 && key->kind != DGXT_INT); /* one value that is no number may be an index written as text */
    /* an index of a list is one number, unless it is written with end */
    bool list = !path && !r.field && r.cell && !(shape & DGXT_ELEM_TWO) && listed(r.cell);
    for (uint32_t k = 0; list && k < dgxt_elem_values(shape); k++)
        list = key[k].kind == DGXT_INT;
    if (list || (!r.field && r.cell && !text && (els = elements_of(r.cell)))) {
        const dgxt_value_t *v = key;
        uint32_t            n = 0, mark = shape;
        do {
            int32_t b;
            if ((c = dgxt_get_int(x, *v++, &at[n], out))) return c;
            if (mark & DGXT_ELEM_SIGN) {
                if ((c = dgxt_get_int(x, *v++, &b, out))) return c;
                if (mark & DGXT_ELEM_MINUS) at[n] = b == INT32_MIN ? INT32_MIN : index_add(at[n], -b);
                else at[n] = index_add(at[n], b);
            }
            at[n] = index_add(at[n], added[n]);
            mark >>= 2;
        } while (++n < ((shape & DGXT_ELEM_TWO) ? 2u : 1u));
        if (list) {
            nm.field = dgxt_value_int(at[0]);
            if (writes(op) && form == DGXT_ELEM_LOCAL) c = keep_words(x, h, r.cell, &res);
            if (!c) c = field_op(x, op, &r, &nm, val, 1, other ? VAR_ELSE : 0, &res);
        } else c = elem_op(x, op, els, r.cell, at, n, &nm, true, val, other, &res);
    } else {
        if (shape == 0) nm.field = dgxt_ref(*key);
        else if ((c = path ? path_name(x, key, shape & 15, shape >> 4, added[0], &nm.field) : index_name(x, shape, added, key, &nm.field))) {
            *out = nm.field;
            return c;
        }
        /* a field of a parameter written: info level tells the words of the call */
        if (writes(op) && r.cell && form == DGXT_ELEM_LOCAL) c = keep_words(x, h, r.cell, &res);
        if (!c) c = field_op(x, op, &r, &nm, val, 1, other ? VAR_ELSE : 0, &res);
        dgxt_drop(mem_of(x), nm.field);
    }
    if (c == DGXT_ELEM_OUTSIDE) {
        c   = DGX_TCL_OK;
        res = dgxt_value_int(0);
        if (what == DGXT_ELEM_LOAD_ELSE) res = *val, val->kind = DGXT_NONE;
    }
    if (c) {
        *out = res;
        return c;
    }
    drop_cells(x, (uint32_t)(key - x->cells), x->sp);
    if (what < DGXT_ELEM_STORE_VOID) *key++ = res;
    else dgxt_drop(mem_of(x), res);
    x->sp = (uint32_t)(key - x->cells);
    return DGX_TCL_OK;
}

/*
 * ELEM_CALL: vector get, or vector set, of the words at w. True when it is
 * done, the words let go and the result, for get, at w; false leaves all
 * as it was for the call, which tells of what does not fit.
 */
static NOINLINE bool elem_call(dgxt_ctx_t *x, dgxt_value_t *w, bool set)
{
    const dgx_tcl_vector_t *v = vector_in(x, w);
    if (!v || w[1].kind != DGXT_INT || (uint32_t)w[1].i >= v->count) return false;
    const size_t i = dgxt_vector_place(v, (uint32_t)w[1].i);
    if (!set) vector_load(v, i, &w[1]);
    else if (!vector_store(v, i, &w[2])) return false;
    dgxt_drop(mem_of(x), w[0]);
    w[0] = w[1];
    return true;
}

/* the value of local slot of the frame on top, with a reference of its own, as LOAD_L reads it */
static int32_t read_local(dgxt_ctx_t *x, uint32_t slot, dgxt_value_t *v, dgxt_value_t *out)
{
    dgxt_value_t       *h    = frame_at(x, x->frame);
    const dgxt_value_t *cell = &x->cells[f_locals(h) + slot];
    if (cell->kind == DGXT_ALIAS) cell = cell->link;
    /* neither none, a link that leads on, nor a variable in the memory of the program */
    if (cell->kind > DGXT_CVAR) {
        *v = dgxt_ref(*cell);
        return DGX_TCL_OK;
    }
    const dgxt_ustr_t *s  = local_name(f_mod(h), f_block(h), slot);
    vname_t            nm = {dgxt_ustr_bytes(s), s->len, dgxt_value_none()};
    ref_t              r;
    ref_of_cell(&x->cells[f_locals(h) + slot], &r);
    r.slot    = true;
    int32_t c = ref_op(x, DGXT_VAR_LOAD, &r, &nm, NULL, 0, 0, v);
    if (c) *out = *v;
    return c;
}

/* ---- Expressions -------------------------------------------------------- */

/* the operators as messages quote them */
static const char *const op_text[] = {
    [DGXT_OP_NEG] = "-",     [DGXT_OP_PLUS] = "+",    [DGXT_OP_NOT] = "!",     [DGXT_OP_BITNOT] = "~",  [DGXT_OP_POW] = "**",
    [DGXT_OP_MUL] = "*",     [DGXT_OP_DIV] = "/",     [DGXT_OP_MOD] = "%",     [DGXT_OP_ADD] = "+",     [DGXT_OP_SUB] = "-",
    [DGXT_OP_SHL] = "<<",    [DGXT_OP_SHR] = ">>",    [DGXT_OP_SHLU] = "<<<",  [DGXT_OP_SHRU] = ">>>",  [DGXT_OP_LT] = "<",
    [DGXT_OP_GT] = ">",      [DGXT_OP_LE] = "<=",     [DGXT_OP_GE] = ">=",     [DGXT_OP_EQ] = "==",     [DGXT_OP_NE] = "!=",
    [DGXT_OP_STR_EQ] = "eq", [DGXT_OP_STR_NE] = "ne", [DGXT_OP_STR_LT] = "lt", [DGXT_OP_STR_GT] = "gt", [DGXT_OP_STR_LE] = "le",
    [DGXT_OP_STR_GE] = "ge", [DGXT_OP_IN] = "in",     [DGXT_OP_NI] = "ni",     [DGXT_OP_BITAND] = "&",  [DGXT_OP_BITXOR] = "^",
    [DGXT_OP_BITOR] = "|",
};

/* can't use what as operand of "op": its code is ARITH DOMAIN what */
static int32_t fail_operand(dgxt_ctx_t *x, dgxt_value_t *out, const char *what, int op)
{
    static const char before[] = "can't use ", after[] = " as operand of \"";
    char              text[sizeof before + sizeof after + 40]; /* what is at most 32 bytes */
    size_t            w = strlen(what);
    memcpy(text, before, sizeof before - 1);
    memcpy(text + sizeof before - 1, what, w);
    memcpy(text + sizeof before - 1 + w, after, sizeof after);
    int32_t c = dgxt_fail(x, out, text, op_text[op], strlen(op_text[op]), "\"");
    dgxt_error_code(x, out, DGXT_EC_DOMAIN, what, w, true);
    return c;
}

static bool is_empty_text(dgxt_value_t v)
{
    dgxt_text_t t;
    return v.kind == DGXT_EMPTY || (dgxt_text_peek(v, &t) && !t.len);
}

/* what an operand that is no number is called in the error: an empty string, an invalid octal number as 0o8, or a non-numeric string */
static const char *no_number(dgxt_value_t v)
{
    dgxt_text_t t;
    if (is_empty_text(v)) return "empty string";
    return dgxt_text_peek(v, &t) && dgxt_num_bad_octal(t.bytes, t.len) ? "invalid octal number" : "non-numeric string";
}

/* the number an operand of op reads as: an integer, or a float that is not NaN */
static int32_t operand(dgxt_ctx_t *x, dgxt_value_t v, int op, dgxt_num_t *num, dgxt_value_t *out)
{
    switch (dgxt_num_of(v, num)) {
    case DGXT_NUM_INT:
        return DGX_TCL_OK;
    case DGXT_NUM_FLOAT:
        if (num->f == num->f) return DGX_TCL_OK;
        return fail_operand(x, out, "non-numeric floating-point value", op);
    case DGXT_NUM_OVERFLOW:
        return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
    default:
        return fail_operand(x, out, no_number(v), op);
    }
}

/* an operand of op that must be an integer */
static int32_t int_operand(dgxt_ctx_t *x, dgxt_value_t v, int op, int32_t *i, dgxt_value_t *out)
{
    dgxt_num_t num;
    int32_t    c = operand(x, v, op, &num, out);
    if (c) return c;
    if (num.kind == DGXT_NUM_FLOAT) return fail_operand(x, out, "floating-point value", op);
    *i = num.i;
    return DGX_TCL_OK;
}

/* an operand of <<< and >>>: an integer from -2^31 to 2^32 - 1, as its 32 bits */
static int32_t bits_operand(dgxt_ctx_t *x, dgxt_value_t v, int op, int32_t *i, dgxt_value_t *out)
{
    dgxt_num_t num;
    if (dgxt_num_of(v, &num) != DGXT_NUM_OVERFLOW) return int_operand(x, v, op, i, out);
    dgxt_text_t t;
    if (dgxt_text_of(mem_of(x), v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    if (dgxt_num_parse_u32(t.bytes, t.len, &num) != DGXT_NUM_INT) return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
    *i = num.i;
    return DGX_TCL_OK;
}

static float to_float(const dgxt_num_t *n)
{
    return n->kind == DGXT_NUM_INT ? (float)n->i : n->f;
}

static dgxt_value_t num_value(const dgxt_num_t *n)
{
    return n->kind == DGXT_NUM_INT ? dgxt_value_int(n->i) : dgxt_value_float(n->f);
}

/* the result of an operation on floats: NaN is an error, as in Tcl; the infinities are values */
static int32_t float_value(dgxt_ctx_t *x, float f, dgxt_value_t *r, dgxt_value_t *out)
{
    static const char domain[] = "domain error: argument not in valid range";
    if (f != f) {
        int32_t c = fail_text(x, out, domain);
        dgxt_error_code(x, out, DGXT_EC_DOMAIN, domain, sizeof domain - 1, true);
        return c;
    }
    *r = dgxt_value_float(f);
    return DGX_TCL_OK;
}

/* an integer against a float, exactly as their values compare, which converting either would not give: -1, 0, 1, 2 when unordered */
static int cmp_int_float(int32_t a, float f)
{
    if (f != f) return 2;
    if (f >= 2147483648.0f) return -1;
    if (f < -2147483648.0f) return 1;
    int32_t t = (int32_t)f; /* toward zero; f - t is exact */
    if (a != t) return a < t ? -1 : 1;
    float frac = f - (float)t;
    return frac > 0 ? -1 : frac < 0 ? 1 : 0;
}

static int num_cmp(const dgxt_num_t *a, const dgxt_num_t *b)
{
    if (a->kind == DGXT_NUM_INT && b->kind == DGXT_NUM_INT) return (a->i > b->i) - (a->i < b->i);
    if (a->kind == DGXT_NUM_FLOAT && b->kind == DGXT_NUM_FLOAT) {
        if (a->f != a->f || b->f != b->f) return 2;
        return (a->f > b->f) - (a->f < b->f);
    }
    if (a->kind == DGXT_NUM_INT) return cmp_int_float(a->i, b->f);
    int c = cmp_int_float(b->i, a->f);
    return c == 2 ? 2 : -c;
}

static int32_t texts_of(dgxt_ctx_t *x, dgxt_value_t a, dgxt_value_t b, dgxt_text_t *ta, dgxt_text_t *tb, dgxt_value_t *out)
{
    if (dgxt_text_of(mem_of(x), a, ta) != DGXT_OK || dgxt_text_of(mem_of(x), b, tb) != DGXT_OK) return dgxt_fail_nomem(out);
    return DGX_TCL_OK;
}

/* the text of a string, in memory, constant or of a module, where it lies; false for the other kinds */
static inline bool text_lies(dgxt_value_t v, dgxt_text_t *t)
{
    if (v.kind == DGXT_STR) {
        t->bytes = v.str->bytes;
        t->len   = v.str->len;
        return true;
    }
    if (v.kind == DGXT_CTEXT) {
        t->bytes = v.ctext;
        t->len   = dgxt_ctext_len(v);
        return true;
    }
    if (v.kind != DGXT_USTR) return false;
    t->bytes = dgxt_ustr_bytes(v.ustr);
    t->len   = v.ustr->len;
    return true;
}

/* whether a is the empty string and b a list, a dictionary or a structure that holds something, whose text is then not empty */
static bool empty_and_held(dgxt_value_t a, dgxt_value_t b)
{
    return (a.kind == DGXT_EMPTY || (a.kind == DGXT_USTR && !a.ustr->len)) && (dgxt_list_count(b) || dgxt_dict_count(b));
}

/* whether the texts of two values are the same; that of a list is not made to tell it from the empty string */
DGXT_STEP static NOINLINE int32_t texts_equal(dgxt_ctx_t *x, dgxt_value_t a, dgxt_value_t b, bool *equal, dgxt_value_t *out)
{
    dgxt_text_t ta, tb;
    if (!text_lies(a, &ta) || !text_lies(b, &tb)) {
        *equal = false;
        if (empty_and_held(a, b) || empty_and_held(b, a)) return DGX_TCL_OK;
        int32_t c = texts_of(x, a, b, &ta, &tb, out);
        if (c) return c;
    }
    *equal = ta.len == tb.len && !memcmp(ta.bytes, tb.bytes, ta.len);
    return DGX_TCL_OK;
}

/* == and !=: numbers when both read as numbers, else strings; *res 0 when equal, and 2 for numbers unordered */
static int32_t compare(dgxt_ctx_t *x, dgxt_value_t a, dgxt_value_t b, int *res, dgxt_value_t *out)
{
    dgxt_num_t na, nb;
    if (DGXT_IS_WIDE(a.kind) || DGXT_IS_WIDE(b.kind)) {
        bool    numbers = true;
        int32_t c       = dgxt_wide_ops.equal(x, a, b, res, &numbers, out);
        if (c || numbers) return c;
    } else if (dgxt_num_of(a, &na) != DGXT_NUM_NONE && dgxt_num_of(b, &nb) != DGXT_NUM_NONE) {
        /* an integer wider than 32 bits compares as a number in Tcl, which it cannot be here */
        if (na.kind == DGXT_NUM_OVERFLOW || nb.kind == DGXT_NUM_OVERFLOW) return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
        *res = num_cmp(&na, &nb);
        return DGX_TCL_OK;
    }
    bool    equal;
    int32_t c = texts_equal(x, a, b, &equal, out);
    if (c) return c;
    *res = !equal;
    return DGX_TCL_OK;
}

static int32_t op_unary(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t *r, dgxt_value_t *out)
{
    dgxt_num_t num;
    int32_t    c, i;
    if (DGXT_IS_WIDE(a.kind) && op != DGXT_OP_NOT) return dgxt_wide_ops.unary(x, op, a, r, out);
    switch (op) {
    case DGXT_OP_NEG:
    case DGXT_OP_PLUS:
        if ((c = operand(x, a, op, &num, out))) return c;
        if (op == DGXT_OP_PLUS) *r = num_value(&num);
        else if (num.kind == DGXT_NUM_FLOAT) *r = dgxt_value_float(-num.f);
        else {
            dgxt_num_status_t st = dgxt_int_neg(num.i, &i);
            if (st != DGXT_NUM_OK) return fail_num(x, out, st);
            *r = dgxt_value_int(i);
        }
        return DGX_TCL_OK;
    case DGXT_OP_NOT:
        switch (dgxt_bool_of(a)) {
        case DGXT_BOOL_TRUE:
            *r = dgxt_value_int(0);
            return DGX_TCL_OK;
        case DGXT_BOOL_FALSE:
            *r = dgxt_value_int(1);
            return DGX_TCL_OK;
        case DGXT_BOOL_NAN:
            return fail_operand(x, out, "non-numeric floating-point value", op);
        case DGXT_BOOL_OVERFLOW:
            return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
        default:
            return fail_operand(x, out, no_number(a), op);
        }
    default:
        if ((c = int_operand(x, a, op, &i, out))) return c;
        *r = dgxt_value_int(~i);
        return DGX_TCL_OK;
    }
}

/* in, ni: whether the text of a is an element of the list b, read as a list in place */
static int32_t member(dgxt_ctx_t *x, dgxt_value_t a, dgxt_value_t *b, bool *found, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    dgxt_text_t  ta, te;
    if (dgxt_list_get(m, b, &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
    if (dgxt_text_of(m, a, &ta) != DGXT_OK) return dgxt_fail_nomem(out);
    *found = false;
    for (size_t i = 0, n = dgxt_list_count(*b); i < n && !*found; i++) {
        if (dgxt_text_of(m, dgxt_list_item(*b, i), &te) != DGXT_OK) return dgxt_fail_nomem(out);
        *found = te.len == ta.len && !memcmp(te.bytes, ta.bytes, ta.len);
    }
    return DGX_TCL_OK;
}

/* < > <= >= of op: numbers only, NaN among the errors; *res -1, 0 or 1 */
static int32_t compare_order(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t b, int *res, dgxt_value_t *out)
{
    dgxt_num_t na, nb;
    int32_t    c;
    if (DGXT_IS_WIDE(a.kind) || DGXT_IS_WIDE(b.kind)) return dgxt_wide_ops.order(x, op, a, b, res, out);
    if ((c = operand(x, a, op, &na, out)) || (c = operand(x, b, op, &nb, out))) return c;
    *res = num_cmp(&na, &nb);
    return DGX_TCL_OK;
}

/* a binary operator over a and b; b may be read as a list in place */
DGXT_STEP static int32_t op_binary(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t *b, dgxt_value_t *r, dgxt_value_t *out)
{
    dgxt_num_t        na, nb;
    int32_t           c, ia, ib, ir = 0;
    dgxt_num_status_t st = DGXT_NUM_OK;
    if ((DGXT_IS_WIDE(a.kind) || DGXT_IS_WIDE(b->kind)) && (op < DGXT_OP_LT || op > DGXT_OP_NI)) return dgxt_wide_ops.binary(x, op, a, *b, r, out);
    switch (op) {
    case DGXT_OP_ADD:
    case DGXT_OP_SUB:
    case DGXT_OP_MUL:
    case DGXT_OP_DIV:
    case DGXT_OP_POW: {
        if ((c = operand(x, a, op, &na, out)) || (c = operand(x, *b, op, &nb, out))) return c;
        if (na.kind == DGXT_NUM_INT && nb.kind == DGXT_NUM_INT) {
            /* an integer to the power 1 is the operand as it is written, 0x10 or " 12 ", as in Tcl */
            if (op == DGXT_OP_POW && nb.i == 1) {
                *r = dgxt_ref(a);
                return DGX_TCL_OK;
            }
            st = op == DGXT_OP_ADD ? dgxt_int_add(na.i, nb.i, &ir)
               : op == DGXT_OP_SUB ? dgxt_int_sub(na.i, nb.i, &ir)
               : op == DGXT_OP_MUL ? dgxt_int_mul(na.i, nb.i, &ir)
               : op == DGXT_OP_DIV ? dgxt_int_div(na.i, nb.i, &ir)
                                   : dgxt_int_pow(na.i, nb.i, &ir);
            if (st != DGXT_NUM_OK) return fail_num(x, out, st);
            *r = dgxt_value_int(ir);
            return DGX_TCL_OK;
        }
        float fa = to_float(&na), fb = to_float(&nb), fr;
        switch (op) {
        case DGXT_OP_ADD:
            fr = fa + fb;
            break;
        case DGXT_OP_SUB:
            fr = fa - fb;
            break;
        case DGXT_OP_MUL:
            fr = fa * fb;
            break;
        case DGXT_OP_DIV:
            fr = fa / fb;
            break;
        default:
            if (fa == 0 && fb < 0) return fail_num(x, out, DGXT_NUM_ERR_ZEROPOW);
            fr = powf(fa, fb);
            break;
        }
        return float_value(x, fr, r, out);
    }
    case DGXT_OP_MOD:
    case DGXT_OP_SHL:
    case DGXT_OP_SHR:
    case DGXT_OP_BITAND:
    case DGXT_OP_BITXOR:
    case DGXT_OP_BITOR:
        if ((c = int_operand(x, a, op, &ia, out)) || (c = int_operand(x, *b, op, &ib, out))) return c;
        switch (op) {
        case DGXT_OP_MOD:
            st = dgxt_int_mod(ia, ib, &ir);
            break;
        case DGXT_OP_SHL:
            st = dgxt_int_shl(ia, ib, &ir);
            break;
        case DGXT_OP_SHR:
            st = dgxt_int_shr(ia, ib, &ir);
            break;
        case DGXT_OP_BITAND:
            ir = ia & ib;
            break;
        case DGXT_OP_BITXOR:
            ir = ia ^ ib;
            break;
        default:
            ir = ia | ib;
            break;
        }
        if (st != DGXT_NUM_OK) return fail_num(x, out, st);
        *r = dgxt_value_int(ir);
        return DGX_TCL_OK;
    case DGXT_OP_SHLU:
    case DGXT_OP_SHRU:
        if ((c = bits_operand(x, a, op, &ia, out)) || (c = bits_operand(x, *b, op, &ib, out))) return c;
        st = op == DGXT_OP_SHLU ? dgxt_bits_shl(ia, ib, &ir) : dgxt_bits_shr(ia, ib, &ir);
        if (st != DGXT_NUM_OK) return fail_num(x, out, st);
        *r = dgxt_value_int(ir);
        return DGX_TCL_OK;
    case DGXT_OP_LT:
    case DGXT_OP_GT:
    case DGXT_OP_LE:
    case DGXT_OP_GE:
    case DGXT_OP_EQ:
    case DGXT_OP_NE: {
        int cmp = 0;
        if ((c = op <= DGXT_OP_GE ? compare_order(x, op, a, *b, &cmp, out) : compare(x, a, *b, &cmp, out))) return c;
        bool v = op == DGXT_OP_LT ? cmp == -1
               : op == DGXT_OP_GT ? cmp == 1
               : op == DGXT_OP_LE ? cmp == -1 || cmp == 0
               : op == DGXT_OP_GE ? cmp == 1 || cmp == 0
               : op == DGXT_OP_EQ ? cmp == 0
                                  : cmp != 0;
        *r     = dgxt_value_int(v);
        return DGX_TCL_OK;
    }
    case DGXT_OP_STR_EQ:
    case DGXT_OP_STR_NE: {
        bool equal;
        if ((c = texts_equal(x, a, *b, &equal, out))) return c;
        *r = dgxt_value_int(equal == (op == DGXT_OP_STR_EQ));
        return DGX_TCL_OK;
    }
    case DGXT_OP_STR_LT:
    case DGXT_OP_STR_GT:
    case DGXT_OP_STR_LE:
    case DGXT_OP_STR_GE: {
        dgxt_text_t ta, tb;
        if ((c = texts_of(x, a, *b, &ta, &tb, out))) return c;
        int  cmp = dgxt_compare_chars(ta.bytes, ta.len, tb.bytes, tb.len, false, -1);
        bool v   = op == DGXT_OP_STR_LT ? cmp < 0 : op == DGXT_OP_STR_GT ? cmp > 0 : op == DGXT_OP_STR_LE ? cmp <= 0 : cmp >= 0;
        *r       = dgxt_value_int(v);
        return DGX_TCL_OK;
    }
    default: {
        bool found = false; /* member() sets it; GCC 13 at -O2 does not see that */
        if ((c = member(x, a, b, &found, out))) return c;
        *r = dgxt_value_int(found == (op == DGXT_OP_IN));
        return DGX_TCL_OK;
    }
    }
}

/* the truth of a condition, as JUMP_TRUE and JUMP_FALSE take it */
static int32_t truth(dgxt_ctx_t *x, dgxt_value_t v, bool *b, dgxt_value_t *out)
{
    switch (dgxt_bool_of(v)) {
    case DGXT_BOOL_TRUE:
        *b = true;
        return DGX_TCL_OK;
    case DGXT_BOOL_FALSE:
        *b = false;
        return DGX_TCL_OK;
    case DGXT_BOOL_NAN:
        return fail_num(x, out, DGXT_NUM_ERR_NAN);
    case DGXT_BOOL_OVERFLOW:
        return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
    default:
        return coded(x, fail_value(x, out, "expected boolean value but got \"", v, true, "\""), out, DGXT_EC_NUMBER);
    }
}

/* an argument of a math function: a number, or the error Tcl gives, which says floating-point for the functions on floats */
static int32_t fn_arg(dgxt_ctx_t *x, dgxt_value_t v, bool floating, dgxt_num_t *num, dgxt_value_t *out)
{
    switch (dgxt_num_of(v, num)) {
    case DGXT_NUM_INT:
        return DGX_TCL_OK;
    case DGXT_NUM_FLOAT:
        return num->f == num->f ? DGX_TCL_OK : fail_num(x, out, DGXT_NUM_ERR_NAN);
    case DGXT_NUM_OVERFLOW:
        if (!DGXT_IS_WIDE(v.kind)) return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
        /* the functions on floats take an int64_t as the float nearest to it; those that give integers never come here with one */
        num->kind = DGXT_NUM_FLOAT;
        num->f    = (float)dgxt_wide_get(v);
        return DGX_TCL_OK;
    default:
        return coded(x, fail_value(x, out, floating ? "expected floating-point number but got \"" : "expected number but got \"", v, true, "\""), out,
                     DGXT_EC_NUMBER);
    }
}

/* an argument of a math function that takes integers only */
static int32_t fn_int_arg(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_value_t *out)
{
    dgxt_num_t num;
    switch (dgxt_num_of(v, &num)) {
    case DGXT_NUM_INT:
        *i = num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
    default:
        /* a float is a number but no integer; anything else is no number */
        return coded(x, fail_value(x, out, "expected integer but got \"", v, true, "\""), out,
                     num.kind == DGXT_NUM_FLOAT ? DGXT_EC_INTEGER : DGXT_EC_NUMBER);
    }
}

/* the generator of rand(), as Tcl's: the minimal standard of Park and Miller */
#define RAND_IM 2147483647

static float rand_next(dgx_tcl_t *tcl)
{
    int32_t s = (int32_t)tcl->rand_seed, q = s / 127773;
    s = 16807 * (s - q * 127773) - 2836 * q;
    if (s < 0) s += RAND_IM;
    tcl->rand_seed = (uint32_t)s;
    /* a float has fewer digits than the seed: the largest seeds round to 1, which rand() never gives */
    float f = (float)s * (1.0f / (float)RAND_IM);
    return f < 1.0f ? f : 0.99999994f;
}

static void rand_seed(dgx_tcl_t *tcl, uint32_t seed)
{
    seed &= 0x7fffffffu;
    if (seed == 0 || seed == 0x7fffffffu) seed ^= 123459876u;
    tcl->rand_seed = seed;
}

static NOINLINE int32_t call_fn(dgxt_ctx_t *x, uint32_t fn, dgxt_value_t *args, uint32_t n, dgxt_value_t *r, dgxt_value_t *out)
{
    dgxt_num_t        a, b;
    int32_t           c, i;
    dgxt_num_status_t st;
    switch (fn) {
    case DGXT_FN_ABS:
    case DGXT_FN_INT:
    case DGXT_FN_ROUND:
        if (DGXT_IS_WIDE(args[0].kind)) return dgxt_wide_ops.fn(x, fn, args, n, r, out);
        if ((c = fn_arg(x, args[0], false, &a, out))) return c;
        if (a.kind == DGXT_NUM_INT) {
            st = fn == DGXT_FN_ABS ? dgxt_int_abs(a.i, &i) : (i = a.i, DGXT_NUM_OK);
        } else if (fn == DGXT_FN_ABS) {
            return float_value(x, fabsf(a.f), r, out);
        } else st = dgxt_float_to_int(fn == DGXT_FN_ROUND ? roundf(a.f) : a.f, &i);
        if (st != DGXT_NUM_OK) return fail_num(x, out, st);
        *r = dgxt_value_int(i);
        return DGX_TCL_OK;
    case DGXT_FN_MIN:
    case DGXT_FN_MAX:
        /* integers, which need no reading; the first argument that is none goes the general way, with all of them */
        if (n && args[0].kind == DGXT_INT) {
            uint32_t k = 1;
            for (i = args[0].i; k < n && args[k].kind == DGXT_INT; k++)
                if (fn == DGXT_FN_MIN ? args[k].i < i : args[k].i > i) i = args[k].i;
            if (k == n) {
                *r = dgxt_value_int(i);
                return DGX_TCL_OK;
            }
        }
        for (uint32_t k = 0; k < n; k++)
            if (DGXT_IS_WIDE(args[k].kind)) return dgxt_wide_ops.fn(x, fn, args, n, r, out);
        for (uint32_t k = 0; k < n; k++) {
            /* Tcl's max and min give their errors no code */
            if ((c = fn_arg(x, args[k], true, &b, out))) return coded(x, c, out, DGXT_EC_NONE);
            int cmp = k ? num_cmp(&b, &a) : 0;
            if (!k || (fn == DGXT_FN_MIN ? cmp == -1 : cmp == 1)) a = b;
        }
        *r = num_value(&a);
        return DGX_TCL_OK;
    case DGXT_FN_BOOL: {
        bool v;
        if ((c = truth(x, args[0], &v, out))) return c;
        *r = dgxt_value_int(v);
        return DGX_TCL_OK;
    }
    case DGXT_FN_RAND:
        *r = dgxt_value_float(rand_next(x->tcl));
        return DGX_TCL_OK;
    case DGXT_FN_MULDIV: {
        int32_t v[3];
        for (uint32_t k = 0; k < 3; k++)
            if (DGXT_IS_WIDE(args[k].kind)) return dgxt_wide_ops.fn(x, fn, args, n, r, out);
        for (uint32_t k = 0; k < 3; k++)
            if ((c = fn_int_arg(x, args[k], &v[k], out))) return c;
        if ((st = dgxt_int_muldiv(v[0], v[1], v[2], &i)) != DGXT_NUM_OK) return fail_num(x, out, st);
        *r = dgxt_value_int(i);
        return DGX_TCL_OK;
    }
    case DGXT_FN_SRAND:
    case DGXT_FN_BITS:
        if (fn == DGXT_FN_BITS && DGXT_IS_WIDE(args[0].kind)) return dgxt_wide_ops.fn(x, fn, args, n, r, out);
        if ((c = fn_int_arg(x, args[0], &i, out))) return c;
        if (fn == DGXT_FN_BITS) {
            /* the ones of the 32 bits, a negative number in two's complement */
            *r = dgxt_value_int(__builtin_popcount((uint32_t)i));
            return DGX_TCL_OK;
        }
        rand_seed(x->tcl, (uint32_t)i);
        *r = dgxt_value_float(rand_next(x->tcl));
        return DGX_TCL_OK;
    default:
        break;
    }
    /* the functions on floats */
    if ((c = fn_arg(x, args[0], true, &a, out))) return c;
    if (n > 1 && (c = fn_arg(x, args[1], true, &b, out))) return c;
    float f = to_float(&a), g = n > 1 ? to_float(&b) : 0, v;
    switch (fn) {
    case DGXT_FN_DOUBLE:
        v = f;
        break;
    case DGXT_FN_FLOOR:
        v = floorf(f);
        break;
    case DGXT_FN_CEIL:
        v = ceilf(f);
        break;
    case DGXT_FN_SQRT:
        v = sqrtf(f);
        break;
    case DGXT_FN_SIN:
        v = sinf(f);
        break;
    case DGXT_FN_COS:
        v = cosf(f);
        break;
    case DGXT_FN_TAN:
        v = tanf(f);
        break;
    case DGXT_FN_ASIN:
        v = asinf(f);
        break;
    case DGXT_FN_ACOS:
        v = acosf(f);
        break;
    case DGXT_FN_ATAN:
        v = atanf(f);
        break;
    case DGXT_FN_ATAN2:
        v = atan2f(f, g);
        break;
    case DGXT_FN_POW:
        v = powf(f, g);
        break;
    case DGXT_FN_EXP:
        v = expf(f);
        break;
    case DGXT_FN_LOG:
        v = logf(f);
        break;
    case DGXT_FN_LOG10:
        v = log10f(f);
        break;
    case DGXT_FN_FMOD:
        v = fmodf(f, g);
        break;
    case DGXT_FN_SMOOTHSTEP:
        /* 0 below 0, 1 above 1, and between them 3s² - 2s³, flat at both ends */
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        v = f * f * (3 - 2 * f);
        break;
    default:
        v = hypotf(f, g);
        break;
    }
    return float_value(x, v, r, out);
}

/* ---- What the integers of 64 bits take, wide.c -------------------------- */

int32_t dgxt_wide_operand(dgxt_ctx_t *x, dgxt_value_t v, int op, dgxt_num_t *num, dgxt_value_t *out)
{
    return operand(x, v, op, num, out);
}

int32_t dgxt_wide_no_float(dgxt_ctx_t *x, int op, dgxt_value_t *out)
{
    return fail_operand(x, out, "floating-point value", op);
}

int32_t dgxt_wide_arg(dgxt_ctx_t *x, dgxt_value_t v, bool integer, bool floating, dgxt_num_t *num, dgxt_value_t *out)
{
    if (!integer) return fn_arg(x, v, floating, num, out);
    num->kind = DGXT_NUM_INT;
    return fn_int_arg(x, v, &num->i, out);
}

int32_t dgxt_wide_int_of(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_value_t *out)
{
    return int_of(x, v, i, out);
}

int32_t dgxt_wide_float(dgxt_ctx_t *x, float f, dgxt_value_t *r, dgxt_value_t *out)
{
    return float_value(x, f, r, out);
}

int32_t dgxt_wide_fail(dgxt_ctx_t *x, dgxt_value_t *out, dgxt_num_status_t st)
{
    return fail_num(x, out, st);
}

int32_t dgxt_wide_binary(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t b, dgxt_value_t *r, dgxt_value_t *out)
{
    return op_binary(x, op, a, &b, r, out);
}

/* ---- Words -------------------------------------------------------------- */

/* CONCAT: the texts joined, in one string of the size they take */
DGXT_HOT static NOINLINE int32_t concat(dgxt_ctx_t *x, const dgxt_value_t *v, uint32_t n, dgxt_value_t *r, dgxt_value_t *out)
{
    dgxt_mem_t *m = mem_of(x);
    dgxt_text_t t;
    size_t      total = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (dgxt_text_of(m, v[i], &t) != DGXT_OK || t.len > SIZE_MAX / 2 - total) return dgxt_fail_nomem(out);
        total += t.len;
    }
    if (!total) {
        *r = dgxt_value_empty();
        return DGX_TCL_OK;
    }
    dgxt_str_t *s = dgxt_str_alloc(m, total);
    if (!s) return dgxt_fail_nomem(out);
    total = 0;
    for (uint32_t i = 0; i < n; i++) {
        dgxt_text_peek(v[i], &t);
        memcpy(s->bytes + total, t.bytes, t.len);
        total += t.len;
    }
    *r = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_OK;
}

/* LIST_CONCAT: each value read as a list in place, their elements in one list */
static NOINLINE int32_t list_concat(dgxt_ctx_t *x, dgxt_value_t *v, uint32_t n, dgxt_value_t *r, dgxt_value_t *out)
{
    dgxt_mem_t  *m     = mem_of(x);
    dgxt_error_t err   = {0};
    size_t       total = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (dgxt_list_get(m, &v[i], &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
        /* the most a list holds, checked before the sum can wrap around, as it would on 32 bits */
        if (dgxt_list_count(v[i]) > UINT32_MAX - total) return dgxt_fail_nomem(out);
        total += dgxt_list_count(v[i]);
    }
    /* even one list is made again, so its text is written out afresh as list does */
    if (!total) {
        *r = dgxt_value_empty();
        return DGX_TCL_OK;
    }
    dgxt_value_t l = dgxt_value_empty();
    if (dgxt_list_unique(m, &l, total, &err) != DGXT_OK) return dgxt_fail_nomem(out);
    for (uint32_t i = 0; i < n; i++)
        for (size_t j = 0, c = dgxt_list_count(v[i]); j < c; j++)
            l.list->items[l.list->count++] = dgxt_ref(dgxt_list_item(v[i], j));
    *r = l;
    return DGX_TCL_OK;
}

/* the _X forms: the list on top becomes the words, one cell each, as many as there is room for */
static int32_t spread(dgxt_ctx_t *x, uint32_t *n, dgxt_value_t *out)
{
    dgxt_mem_t   *m    = mem_of(x);
    dgxt_error_t  err  = {0};
    dgxt_value_t *list = &x->cells[x->sp - 1];
    if (dgxt_list_get(m, list, &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
    size_t count = dgxt_list_count(*list);
    if (count > x->ncells - (x->sp - 1)) return fail_deep(x, out);
    dgxt_value_t l = *list;
    x->sp--;
    for (size_t i = 0; i < count; i++)
        x->cells[x->sp++] = dgxt_ref(dgxt_list_item(l, i));
    dgxt_drop(m, l);
    *n = (uint32_t)count;
    return DGX_TCL_OK;
}

/*
 * FOREACH_START, and FOREACH_START_L with the locals of its state from state
 * on: the n lists on top read as lists in place, then moved into those
 * locals, the count of turns 0 after them, unless state is NULL. On an
 * error the stack is left as it was, for the exception to cut.
 */
DGXT_STEP DGXT_NEAR_STEP static NOINLINE int32_t foreach_start(dgxt_ctx_t *x, dgxt_value_t *lists, uint32_t n, dgxt_value_t *state, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    for (uint32_t j = 0; j < n; j++)
        if (!dgxt_is_list(lists[j]) && dgxt_list_get(m, &lists[j], &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
    for (uint32_t j = 0; state && j <= n; j++) {
        if (DGXT_COUNTED(state[j].kind)) dgxt_drop(m, state[j]);
        state[j] = j < n ? lists[j] : dgxt_value_int(0);
    }
    return DGX_TCL_OK;
}

/* FOREACH_END_L at pc: the loop is over, its locals let their lists go */
DGXT_STEP DGXT_NEAR_STEP static NOINLINE void foreach_end_l(dgxt_ctx_t *x, const uint8_t *pc, dgxt_value_t *locals)
{
    dgxt_mem_t *m = mem_of(x);
    for (dgxt_value_t *c = locals + pc[2], *e = c + pc[1] + 1; c < e; c++) {
        if (DGXT_COUNTED(c->kind)) dgxt_drop(m, *c);
        *c = dgxt_value_none();
    }
}

/* the words of each -errorcode, before its detail when it has one */
typedef struct
{
    const char *words[4];
    bool        detail;
} ecode_words_t;

static const ecode_words_t ecode_words[] = {
    [DGXT_EC_NONE]          = {{"NONE"},                                     false},
    [DGXT_EC_CUSTOM]        = {{NULL},                                       true },
    [DGXT_EC_DIVZERO]       = {{"ARITH", "DIVZERO", "divide by zero"},       false},
    [DGXT_EC_DOMAIN]        = {{"ARITH", "DOMAIN"},                          true },
    [DGXT_EC_IOVERFLOW]     = {{"ARITH", "IOVERFLOW", "integer overflow"},   false},
    [DGXT_EC_VARNAME]       = {{"TCL", "LOOKUP", "VARNAME"},                 true },
    [DGXT_EC_COMMAND]       = {{"TCL", "LOOKUP", "COMMAND"},                 true },
    [DGXT_EC_CHANNEL]       = {{"TCL", "LOOKUP", "CHANNEL"},                 true },
    [DGXT_EC_SUBCOMMAND]    = {{"TCL", "LOOKUP", "SUBCOMMAND"},              true },
    [DGXT_EC_WRONGARGS]     = {{"TCL", "WRONGARGS"},                         false},
    [DGXT_EC_NUMBER]        = {{"TCL", "VALUE", "NUMBER"},                   false},
    [DGXT_EC_INTEGER]       = {{"TCL", "VALUE", "INTEGER"},                  false},
    [DGXT_EC_INDEX]         = {{"TCL", "VALUE", "INDEX"},                    false},
    [DGXT_EC_NAN]           = {{"TCL", "VALUE", "DOUBLE", "NAN"},            false},
    [DGXT_EC_LIST_BRACE]    = {{"TCL", "VALUE", "LIST", "BRACE"},            false},
    [DGXT_EC_LIST_QUOTE]    = {{"TCL", "VALUE", "LIST", "QUOTE"},            false},
    [DGXT_EC_LIST_JUNK]     = {{"TCL", "VALUE", "LIST", "JUNK"},             false},
    [DGXT_EC_UPVAR_EXISTS]  = {{"TCL", "UPVAR", "EXISTS"},                   false},
    [DGXT_EC_STACK]         = {{"TCL", "LIMIT", "STACK"},                    false},
    [DGXT_EC_UNEXPECTED]    = {{"TCL", "RESULT", "UNEXPECTED"},              false},
    [DGXT_EC_ILLEGAL_CODE]  = {{"TCL", "RESULT", "ILLEGAL_CODE"},            false},
    [DGXT_EC_ILLEGAL_LEVEL] = {{"TCL", "RESULT", "ILLEGAL_LEVEL"},           false},
    [DGXT_EC_ILLEGAL_OPTS]  = {{"TCL", "RESULT", "ILLEGAL_OPTIONS"},         false},
    [DGXT_EC_ILLEGAL_ECODE] = {{"TCL", "RESULT", "ILLEGAL_ERRORCODE"},       false},
    [DGXT_EC_NONLIST_STACK] = {{"TCL", "RESULT", "NONLIST_ERRORSTACK"},      false},
    [DGXT_EC_ODD_STACK]     = {{"TCL", "RESULT", "ODDSIZEDLIST_ERRORSTACK"}, false},
    [DGXT_EC_LEVEL]         = {{"TCL", "LOOKUP", "LEVEL"},                   true },
    [DGXT_EC_STACK_LEVEL]   = {{"TCL", "LOOKUP", "STACK_LEVEL"},             true },
    [DGXT_EC_UPVAR_SELF]    = {{"TCL", "UPVAR", "SELF"},                     false},
    [DGXT_EC_UPVAR_ELEMENT] = {{"TCL", "UPVAR", "LOCAL_ELEMENT"},            false},
    [DGXT_EC_UPVAR_INVERTED] = {{"TCL", "UPVAR", "INVERTED"},                false},
    [DGXT_EC_UPVAR_TRACED]   = {{"TCL", "UPVAR", "TRACED"},                        false},
    [DGXT_EC_PROCEDURE]     = {{"TCL", "LOOKUP", "PROCEDURE"},               true },
    [DGXT_EC_ARGUMENT]      = {{"TCL", "LOOKUP", "ARGUMENT"},                true },
    [DGXT_EC_OPTION]        = {{"TCL", "LOOKUP", "INDEX", "option"},         true },
    [DGXT_EC_SWITCH_DOUBLE] = {{"TCL", "OPERATION", "SWITCH", "DOUBLEOPT"},  false},
    [DGXT_EC_SWITCH_BADARM] = {{"TCL", "OPERATION", "SWITCH", "BADARM"},     false},
    [DGXT_EC_SWITCH_NOVAR]  = {{"TCL", "OPERATION", "SWITCH", "NOVAR"},      false},
    [DGXT_EC_SWITCH_MODE]   = {{"TCL", "OPERATION", "SWITCH", "MODERESTRICTION"}, false},
    [DGXT_EC_BAD_ARGUMENT]  = {{"TCL", "LOOKUP", "INDEX", "argument"},       true },
    [DGXT_EC_ARG_MISSING]   = {{"TCL", "ARGUMENT", "MISSING"},               false},
    [DGXT_EC_LOOKUP_INDEX]  = {{"TCL", "LOOKUP", "INDEX"},                   true },
    [DGXT_EC_DICT]          = {{"TCL", "VALUE", "DICTIONARY"},               false},
    [DGXT_EC_DICT_BRACE]    = {{"TCL", "VALUE", "DICTIONARY", "BRACE"},      false},
    [DGXT_EC_DICT_QUOTE]    = {{"TCL", "VALUE", "DICTIONARY", "QUOTE"},      false},
    [DGXT_EC_DICT_JUNK]     = {{"TCL", "VALUE", "DICTIONARY", "JUNK"},       false},
    [DGXT_EC_DICT_KEY]      = {{"TCL", "LOOKUP", "DICT"},                    true },
    [DGXT_EC_REFERENCE]     = {{"TCL", "LOOKUP", "REFERENCE"},               true },
    [DGXT_EC_REF_VALUE]     = {{"TCL", "VALUE", "REFERENCE"},                false},
    [DGXT_EC_REF_EXISTS]    = {{"TCL", "OPERATION", "REFERENCE", "EXISTS"},  false},
    [DGXT_EC_REF_LENT]      = {{"TCL", "OPERATION", "REFERENCE", "LENT"},    false},
    [DGXT_EC_TAILCALL]      = {{"TCL", "TAILCALL", "ILLEGAL"},               false},
    [DGXT_EC_RENAME_EXISTS] = {{"TCL", "OPERATION", "RENAME", "TARGET_EXISTS"}, false},
    [DGXT_EC_METHOD]        = {{"TCL", "LOOKUP", "METHOD"},                  true },
    [DGXT_EC_STILLBORN]     = {{"TCL", "OO", "STILLBORN"},                   false},
    [DGXT_EC_CLASS]         = {{"TCL", "LOOKUP", "INDEX", "class"},          true },
    [DGXT_EC_HANDLER]       = {{"TCL", "LOOKUP", "INDEX", "handler type"},   true },
};

/* an -errorcode as a value: a list, but for that of error, throw and return, which is as it was given */
static dgxt_status_t ecode_value(dgxt_ctx_t *x, uint8_t ec, dgxt_value_t detail, dgxt_value_t *v)
{
    const ecode_words_t *e = &ecode_words[ec];
    dgxt_value_t         items[6];
    uint32_t             n = 0;
    if (ec == DGXT_EC_CUSTOM) {
        *v = detail.kind == DGXT_NONE ? dgxt_value_empty() : dgxt_ref(detail);
        return DGXT_OK;
    }
    if (ec == DGXT_EC_NONE) {
        *v = dgxt_value_ctext("NONE", 4);
        return DGXT_OK;
    }
    for (; n < 4 && e->words[n]; n++)
        items[n] = dgxt_value_ctext(e->words[n], (uint32_t)strlen(e->words[n]));
    /* the detail of an index is a list of two words, the name and the text */
    if (ec == DGXT_EC_LOOKUP_INDEX) {
        items[n++] = dgxt_list_item(detail, 0);
        items[n++] = dgxt_list_item(detail, 1);
    } else if (e->detail) items[n++] = detail.kind == DGXT_NONE ? dgxt_value_empty() : detail;
    return dgxt_list_new(mem_of(x), items, n, v);
}

/* puts a key of a constant name in a dictionary being made; false without memory */
static bool put_key(dgxt_ctx_t *x, dgxt_value_t *d, const char *key, dgxt_value_t v)
{
    dgxt_error_t err = {0};
    return dgxt_dict_put(mem_of(x), d, dgxt_value_ctext(key, (uint32_t)strlen(key)), v, &err) == DGXT_OK;
}

/*
 * OPTIONS: the return options of a completion of catch, code 0 for a
 * script that ended normally, as Tcl's catch gives them: the options
 * return, error or throw gave it, -code and -level, then for an error its
 * -errorcode, its chain of calls as -errorinfo and -errorline, a key
 * already there keeping its place. Tcl's -errorstack, a trace of its own
 * instructions, is not made. A script that ended normally has the options
 * of the last return that ended so, its procedure or in place with -level
 * 0, which stay in ropts until an exception is raised: they are taken
 * here, once.
 */
static COLD int32_t options(dgxt_ctx_t *x, int32_t code, dgxt_value_t *r, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    dgxt_value_t d   = code && x->opt_ropts.kind != DGXT_NONE ? dgxt_ref(x->opt_ropts) : dgxt_value_empty(), ecode;
    if (!code && x->ropts.kind != DGXT_NONE) {
        d        = x->ropts;
        x->ropts = dgxt_value_none();
    }
    bool         ok  = dgxt_dict_unique(m, &d, 5, &err) == DGXT_OK && put_key(x, &d, "-code", dgxt_value_int(code ? x->opt_code : 0)) &&
              put_key(x, &d, "-level", dgxt_value_int(code ? (int32_t)x->opt_level : 0));
    if (ok && code && x->opt_has_ecode) {
        ok = ecode_value(x, x->opt_ecode, x->opt_edetail, &ecode) == DGXT_OK;
        if (ok) {
            ok = put_key(x, &d, "-errorcode", ecode);
            dgxt_drop(m, ecode);
        }
    }
    if (ok && code && x->opt_has_info)
        ok = put_key(x, &d, "-errorinfo", x->opt_info.kind == DGXT_NONE ? dgxt_value_empty() : x->opt_info) &&
             put_key(x, &d, "-errorline", dgxt_value_int(x->opt_line));
    if (!ok) {
        dgxt_drop(m, d);
        return dgxt_fail_nomem(out);
    }
    *r = d;
    return DGX_TCL_OK;
}

/* ---- Calls -------------------------------------------------------------- */

/* puts text at *at when there is room to write, else counts it in *n */
static void put_text(char **at, size_t *n, const char *text, size_t len)
{
    if (*at) {
        memcpy(*at, text, len);
        *at += len;
    } else *n += len;
}

/*
 * wrong # args of a procedure, made from its parameters: wrong # args: should be "f a ?b? ?arg ...?"; with sub, after
 * the name and a space, as "c#1 inc" names a method of an object. The object a method of a class of objects takes
 * first, a parameter without a name, is no word of the call.
 */
static COLD int32_t wrong_args_as(dgxt_ctx_t *x, const dgxt_module_t *mod, uint32_t proc, const char *name, size_t len, const char *sub, size_t slen,
                                  dgxt_value_t *out)
{
    static const char  head[] = "wrong # args: should be \"", rest[] = "?arg ...?";
    const dgxt_unit_t  *u        = &mod->unit;
    const dgxt_block_t *p        = dgxt_unit_proc(u, proc);
    const uint16_t     *defaults = dgxt_block_defaults(u, p);
    size_t             n        = 0;
    dgxt_str_t        *s        = NULL;
    /* the first pass counts, the second writes */
    for (int pass = 0; pass < 2; pass++) {
        char *at = NULL;
        if (pass) {
            s = dgxt_str_alloc(mem_of(x), n);
            if (!s) return dgxt_fail_nomem(out);
            at = s->bytes;
        }
        put_text(&at, &n, head, sizeof head - 1);
        put_text(&at, &n, name, len);
        if (sub) {
            put_text(&at, &n, " ", 1);
            put_text(&at, &n, sub, slen);
        }
        for (uint32_t i = 0; i < p->nparams; i++) {
            const dgxt_ustr_t *pn       = local_name(mod, mod->unit.procs[proc], i);
            bool               args     = (p->flags & DGXT_PROC_ARGS) && i == p->nparams - 1u;
            bool               optional = !args && defaults[i] != DGXT_NONE16;
            if (!pn->len) continue;
            put_text(&at, &n, " ", 1);
            if (args) put_text(&at, &n, rest, sizeof rest - 1);
            else {
                if (optional) put_text(&at, &n, "?", 1);
                put_text(&at, &n, dgxt_ustr_bytes(pn), pn->len);
                if (optional) put_text(&at, &n, "?", 1);
            }
        }
        put_text(&at, &n, "\"", 1);
    }
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return coded(x, DGX_TCL_ERROR, out, DGXT_EC_WRONGARGS);
}

/* whether a block of u is that of a method of a class of objects, which takes its object first */
static bool self_block(const dgxt_unit_t *u, const dgxt_block_t *b)
{
    return b->kind == DGXT_BLOCK_PROC && b->parent != DGXT_NONE16 && (u->classes[DGXT_METHOD_CLASS(b->parent)].flags & DGXT_CLASS_OBJECTS);
}

static bool self_proc(const dgxt_unit_t *u, uint32_t proc)
{
    return self_block(u, dgxt_unit_proc(u, proc));
}

#if DGXT_COMPILER
/* the number of the procedure whose block is block */
static uint32_t proc_of_block(const dgxt_unit_t *u, uint32_t block)
{
    uint32_t proc = 0;
    while (proc < u->head->nprocs && u->procs[proc] != block)
        proc++;
    return proc;
}

/*
 * whether eval called the procedure of frame h as a list whose command is next: a method, a constructor or a destructor
 * of the object of the method that ran eval, the one next calls from that method, as the list keeps no other mark of it
 */
static COLD bool next_by_list(dgxt_ctx_t *x, const dgxt_value_t *h)
{
    if (f_how(h) != HOW_EVAL_LIST) return false;
    uint32_t f = f_prev(h);
    while (f_kind(frame_at(x, f)) == DGXT_FRAME_NATIVE)
        f = f_prev(frame_at(x, f));
    const dgxt_value_t *mh = frame_at(x, var_frame(x, f));
    const dgxt_unit_t  *u  = &f_mod(h)->unit;
    if (f_kind(mh) != DGXT_FRAME_PROC || f_mod(mh) != f_mod(h)) return false;
    const dgxt_block_t *b = &u->blocks[f_block(h)], *mb = &u->blocks[f_block(mh)];
    const dgxt_value_t  s = x->cells[f_locals(h)], ms = x->cells[f_locals(mh)];
    if (!self_block(u, b) || !self_block(u, mb) || s.kind != DGXT_REF || ms.kind != DGXT_REF || s.ref != ms.ref) return false;
    uint32_t cls = DGXT_METHOD_CLASS(mb->parent), base = dgxt_class_base(u, cls);
    if (base == DGXT_NONE16) return false;
    const dgxt_class_t *k = &u->classes[cls], *kb = &u->classes[base];
    uint32_t            proc = proc_of_block(u, f_block(mh)), to = proc_of_block(u, f_block(h));
    if (proc == k->ctor) return to == kb->ctor;
    if (proc == k->dtor) return to == kb->dtor;
    const uint16_t *slots = dgxt_class_slots(u, k);
    for (uint32_t i = 0; i < k->nslots; i++)
        if (slots[i] == proc) return dgxt_class_slots(u, kb)[i] == to;
    return false;
}
#endif

/*
 * name NULL: the procedure was called by its number, and is told by its name or that number, a method of an object as
 * my calls it, or as next does when the call, how, is that of a name of kind DGXT_NAME_NEXT in the frame on top
 */
static COLD int32_t wrong_args(dgxt_ctx_t *x, const dgxt_module_t *mod, uint32_t proc, const char *name, size_t len, uint8_t how, dgxt_value_t *out)
{
    char        num[DGXT_NUM_TEXT_MAX];
    const char *sub  = NULL;
    size_t      slen = 0;
    if (!name) {
        name = dgxt_unit_proc_label(&mod->unit, proc, num, &len);
        /* a method of an object, which only a build that keeps the objects runs, as my or next calls it */
        if (self_proc(&mod->unit, proc)) dgxt_build.objects->called(x, how, &name, &len, &sub, &slen);
    }
    return wrong_args_as(x, mod, proc, name, len, sub, slen, out);
}

/*
 * Calls procedure proc of mod with the n words from cell words, which
 * become its first locals where they lie; its result is to go to cell
 * result. On success its frame is on top. Called at the bottom of a light
 * context, by tailcall or a jump, it becomes the procedure the light
 * context runs, which must fit it. name and len are the word it was called
 * by, for the error of wrong words; a name of NULL, a call by its number.
 */
DGXT_NEAR_STEP static int32_t call_proc_at(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t proc, uint32_t words, uint32_t n, uint32_t result,
                                           const char *name, size_t len, uint8_t how, dgxt_value_t *out)
{
    const dgxt_unit_t  *u        = &mod->unit;
    const dgxt_block_t *p        = dgxt_unit_proc(u, proc);
    const dgxt_block_t *b        = p;
    const uint16_t     *defaults = dgxt_block_defaults(u, p);
    bool                args = p->flags & DGXT_PROC_ARGS, keep = p->flags & DGXT_PROC_KEEP;
    uint32_t            np = p->nparams, fixed = args ? np - 1 : np, nl = b->nlocals, given = n < fixed ? n : fixed;
    if (n > fixed && !args) return wrong_args(x, mod, proc, name, len, how, out);
    for (uint32_t i = n; i < fixed; i++)
        if (defaults[i] == DGXT_NONE16) return wrong_args(x, mod, proc, name, len, how, out);
    if (x->light && x->frame == DGXT_LIGHT_BOTTOM) {
        int32_t c = x->tcl->light_ops->bottom(x, mod, proc, out);
        if (c) return c;
    }
    uint32_t header = words + nl + (keep ? np : 0);
    if ((uint64_t)header + DGXT_FRAME_CELLS + b->stack > x->ncells) return fail_deep(x, out);
    if (args) {
        dgxt_value_t rest = dgxt_value_empty();
        if (n > fixed) {
            if (dgxt_list_new(mem_of(x), &x->cells[words + fixed], n - fixed, &rest) != DGXT_OK) return dgxt_fail_nomem(out);
            drop_cells(x, words + fixed, words + n);
            n = fixed;
        }
        x->cells[words + fixed] = rest;
    }
    for (uint32_t i = n; i < fixed; i++)
        x->cells[words + i] = p->flags & DGXT_PROC_HEAP ? dgxt_ref(mod->heap[defaults[i]]) : dgxt_unit_value(u, defaults[i]);
    for (uint32_t i = np; i < nl; i++)
        x->cells[words + i] = dgxt_value_none();
    /* a body that may change its parameters gets copies of them, for info level */
    for (uint32_t i = 0; keep && i < np; i++)
        x->cells[words + nl + i] = dgxt_ref(x->cells[words + i]);
    frame_put(&x->cells[header], DGXT_FRAME_PROC, mod, u->procs[proc], x->frame, words, result, how, (uint8_t)given, (uint8_t)np);
    x->frame = (uint16_t)header;
    x->sp    = header + DGXT_FRAME_CELLS;
    return DGX_TCL_OK;
}

static int32_t call_proc(dgxt_ctx_t *x, const dgxt_command_t *c, uint32_t words, uint32_t n, uint32_t result, const char *name, size_t len,
                         uint8_t how, dgxt_value_t *out)
{
    return call_proc_at(x, c->mod, c->proc, words, n, result, name, len, how, out);
}

/* invalid command name "name", its code naming it */
static int32_t fail_command(dgxt_ctx_t *x, dgxt_value_t *out, const char *name, size_t len)
{
    int32_t c = dgxt_fail(x, out, "invalid command name \"", name, len, "\"");
    dgxt_error_code(x, out, DGXT_EC_COMMAND, name, len, false);
    return c;
}

/* ---- Light contexts ----------------------------------------------------- */

/*
 * A light context runs on a working context of the interpreter (light.c):
 * at its bottom a frame of the script of the runner of lists, which goes
 * on at its DONE, then the frame of the procedure the light context runs,
 * laid out as tailcall lays one out, its name in the cell its result goes
 * to: its error names it as Tcl names the command it evaluates, and a
 * tailcall or a jump at the bottom puts the next one in its place. The
 * record of the light context keeps the locals of that procedure in its
 * cells, as numbers, while it pauses.
 */

/* the place the code of the runner goes on at: its DONE, after the call it stands for */
#define LIGHT_RUNNER_PC 2u

/* the block of the runner that is a body: the frame of a list uplevel runs as one command, which goes on at its DONE too */
#define RUNNER_BODY 1u

/* the INVOKE_DYN_X of the runner, which finds the list where the push before it would have left its value */
#define RUNNER_CALL_PC 1u

static uint32_t tail_end(dgxt_ctx_t *x, dgxt_value_t name, uint32_t first, uint32_t n, uint8_t *how);
static bool     within(const dgxt_module_t *md, const void *p);
static int32_t  fail_pause(dgxt_ctx_t *x, dgxt_value_t *out, const char *why);

/* whether procedure proc of mod may run at the bottom of the light context of x: it has a number, and no more locals than the cells */
static inline __attribute__((always_inline)) bool light_fits(const dgxt_ctx_t *x, const dgxt_module_t *mod, uint32_t proc)
{
    return mod->number != DGXT_NONE16 && dgxt_unit_proc(&mod->unit, proc)->nlocals <= x->light->cells;
}

/* the same, and its stack fits the working stack: what a procedure that becomes the one at the bottom other than by the fast tailcall needs */
static bool light_takes(const dgxt_ctx_t *x, const dgxt_module_t *mod, uint32_t proc)
{
    return light_fits(x, mod, proc) && dgxt_light_room(&mod->unit, proc) <= x->ncells;
}

static COLD int32_t light_fit_fail(dgxt_ctx_t *x, const dgxt_module_t *mod, uint32_t proc, dgxt_value_t *out)
{
    char        num[DGXT_NUM_TEXT_MAX];
    size_t      len;
    const char *name = dgxt_unit_proc_label(&mod->unit, proc, num, &len);
    if (mod->number == DGXT_NONE16)
        return dgxt_fail(x, out, "procedure \"", name, len, "\" lies in a text compiled for eval or a console, which a light context cannot keep");
    if (dgxt_unit_proc(&mod->unit, proc)->nlocals > x->light->cells)
        return dgxt_failf(x, out, "procedure \"%s\" has %u local variables, more than the %u cells of the light context", name,
                          (unsigned)dgxt_unit_proc(&mod->unit, proc)->nlocals, (unsigned)x->light->cells);
    return dgxt_failf(x, out, "procedure \"%s\" needs %u cells of the working stack, more than the %u light contexts have", name,
                      (unsigned)dgxt_light_room(&mod->unit, proc), (unsigned)x->ncells);
}

/* dgxt_light_ops_t::bottom */
static int32_t light_bottom(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t proc, dgxt_value_t *out)
{
    if (!light_takes(x, mod, proc)) return light_fit_fail(x, mod, proc, out);
    x->lmod  = mod;
    x->lproc = (uint16_t)proc;
    return DGX_TCL_OK;
}

static COLD void unwind(dgxt_ctx_t *x, int32_t code, dgxt_value_t value, bool fresh);

/* dgxt_light_ops_t::tail_fails: the error of a tailcall to a procedure that does not fit, raised where the tailcall is */
static bool tail_fails(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t proc)
{
    dgxt_value_t e;
    if (!light_bottom(x, mod, proc, &e)) return false;
    x->at = (uint16_t)(f_pc(frame_at(x, x->frame)) - 1u);
    unwind(x, DGX_TCL_ERROR, e, true);
    return true;
}

/* whether offset c of module u is that of the text or an element of the list constant at offset at */
static bool in_list(const dgxt_unit_t *u, uint32_t at, uint32_t c)
{
    const dgxt_ulist_t *l     = (const dgxt_ulist_t *)(const void *)(u->base + at);
    const int32_t      *items = (const int32_t *)(const void *)(l + 1);
    int64_t             d     = (int64_t)c - at;
    if (l->text == d) return true;
    for (uint32_t i = 0; i < l->count; i++)
        if (items[i] == d) return true;
    return false;
}

/*
 * Whether offset c of module u is that of a module string a value may hold,
 * or with list a module list: a constant, or the text or an element of a
 * list constant. The constants lie in the order of their offsets, and the
 * strings of a list that are no constants after it (code.h): the last
 * constant at c or before it is the one, or the list that holds it. *near
 * is the list found last, 0 for none, whose elements are looked at first,
 * as the variable of a loop holds one of the list the loop keeps.
 */
static bool light_const(const dgxt_unit_t *u, uint32_t c, bool list, uint32_t *near)
{
    if (!list && *near && in_list(u, *near, c)) return true;
    uint32_t lo = 0, hi = u->head->nconsts;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (DGXT_CONST_OFFSET(u->consts[mid]) <= c) lo = mid + 1;
        else hi = mid;
    }
    if (!lo) return false;
    uint32_t e = u->consts[lo - 1], at = DGXT_CONST_OFFSET(e);
    if (at == c) {
        if (list && DGXT_CONST_KIND(e) == DGXT_CONST_LIST) *near = at;
        return DGXT_CONST_KIND(e) == (list ? DGXT_CONST_LIST : DGXT_CONST_STR);
    }
    return !list && DGXT_CONST_KIND(e) == DGXT_CONST_LIST && in_list(u, at, c);
}

COLD bool dgxt_light_cell_good(const dgxt_unit_t *u, uint8_t kind, uint32_t cell)
{
    uint32_t near = 0;
    if (kind <= DGXT_LCELL_FLOAT) return true;
    return (kind == DGXT_LCELL_USTR || kind == DGXT_LCELL_ULIST) && light_const(u, cell, kind == DGXT_LCELL_ULIST, &near);
}

/*
 * whether the code of a procedure goes on at pc after the call of a command, as a pause leaves it: an instruction of a
 * call ends there, with void one whose result is not used
 */
static inline __attribute__((always_inline)) bool after_call(const uint8_t *code, uint32_t pc, bool void_call)
{
    if (void_call)
        return (pc >= 6 && code[pc - 6] == DGXT_I_INVOKE_C_K_V) || (pc >= 5 && code[pc - 5] == DGXT_I_INVOKE_C_K8_V) ||
               (pc >= 4 && code[pc - 4] == DGXT_I_INVOKE_C_V) || (pc >= 3 && code[pc - 3] == DGXT_I_INVOKE_C8_V);
    return (pc >= 6 && (code[pc - 6] == DGXT_I_INVOKE_C_K || code[pc - 6] == DGXT_I_INVOKE_C_X)) || (pc >= 5 && code[pc - 5] == DGXT_I_INVOKE_C_K8) ||
           (pc >= 4 && (code[pc - 4] == DGXT_I_INVOKE_C || code[pc - 4] == DGXT_I_INVOKE)) ||
           (pc >= 3 && (code[pc - 3] == DGXT_I_INVOKE_X || code[pc - 3] == DGXT_I_INVOKE_C8)) || (pc >= 2 && code[pc - 2] == DGXT_I_INVOKE_DYN) ||
           (pc >= 1 && code[pc - 1] == DGXT_I_INVOKE_DYN_X);
}

DGXT_HOT bool dgxt_light_begin(dgxt_ctx_t *x, dgxt_module_t *md, uint8_t state)
{
    dgx_tcl_light_t    *l     = x->light;
    const dgxt_unit_t  *u     = &md->unit;
    const dgxt_block_t *p     = dgxt_unit_proc(u, l->proc);
    const dgxt_block_t *b     = p;
    const uint32_t     *cells = dgxt_light_cells(l);
    const uint8_t      *kinds = dgxt_light_kinds(l);
    uint32_t            nl = b->nlocals, h = DGXT_FRAME_CELLS + 1 + nl;
    bool                resumed = state != DGXT_LIGHT_START, void_call = state == DGXT_LIGHT_PAUSED_VOID;
    /* where it goes on: the start of the procedure, or after the call of the command that paused it, with a cell for its result */
    if (nl > l->cells || dgxt_light_room(u, l->proc) > x->ncells ||
        (resumed ? !b->stack || l->pc >= b->size || !after_call(u->base + b->code, l->pc, void_call) : l->pc))
        return false;
    frame_put(x->cells, DGXT_FRAME_SCRIPT, (dgxt_module_t *)&dgxt_list_runner, 0, DGXT_NO_FRAME, 0, 0, 0, 0, 0);
    x->cells[1].aux16          = LIGHT_RUNNER_PC;
    x->cells[DGXT_FRAME_CELLS] = dgxt_value_ustr(dgxt_unit_proc_name(u, l->proc));
    dgxt_value_t *locals       = &x->cells[DGXT_FRAME_CELLS + 1];
    uint32_t      near         = 0;
    for (uint32_t i = 0; i < nl; i++) {
        uint32_t c = cells[i];
        switch (kinds[i]) {
        case DGXT_LCELL_NONE:
            locals[i] = dgxt_value_none();
            break;
        case DGXT_LCELL_EMPTY:
            locals[i] = dgxt_value_empty();
            break;
        case DGXT_LCELL_INT:
            locals[i] = dgxt_value_int((int32_t)c);
            break;
        case DGXT_LCELL_FLOAT:
            locals[i] = (dgxt_value_t){.kind = DGXT_FLOAT, .i = (int32_t)c};
            break;
        case DGXT_LCELL_USTR:
        case DGXT_LCELL_ULIST:
            /* a string or a list of the module, where one lies */
            if (!light_const(u, c, kinds[i] == DGXT_LCELL_ULIST, &near)) {
                for (uint32_t k = 0; k < i; k++)
                    locals[k] = dgxt_value_none();
                return false;
            }
            locals[i] = (dgxt_value_t){.kind = kinds[i] == DGXT_LCELL_USTR ? DGXT_USTR : DGXT_ULIST, .obj = (void *)(uintptr_t)(u->base + c)};
            break;
        default:
            for (uint32_t k = 0; k < i; k++)
                locals[k] = dgxt_value_none();
            return false;
        }
    }
    frame_put(&x->cells[h], DGXT_FRAME_PROC, md, u->procs[l->proc], 0, DGXT_FRAME_CELLS + 1, DGXT_FRAME_CELLS, HOW_TAILCALL, 0, p->nparams);
    x->cells[h + 1].aux16 = l->pc;
    x->frame              = (uint16_t)h;
    x->sp                 = h + DGXT_FRAME_CELLS;
    x->lmod               = md;
    x->lproc              = l->proc;
    /* the result of the command that paused it, unless the call lets it go */
    if (resumed && !void_call) x->cells[x->sp++] = dgxt_value_empty();
    return true;
}

DGXT_STEP void dgxt_sync_begin(dgxt_ctx_t *x, dgxt_module_t *md, uint32_t proc, const dgx_tcl_number_t *words, uint32_t n)
{
    const dgxt_unit_t  *u    = &md->unit;
    const dgxt_block_t *p    = dgxt_unit_proc(u, proc);
    const dgxt_block_t *b    = p;
    const dgxt_ustr_t  *name = dgxt_unit_proc_name(u, proc);
    /* the runner a cell above the bottom, its result next, then the words */
    dgxt_value_t *c = x->cells, *r = c + DGXT_SYNC_BOTTOM + DGXT_FRAME_CELLS, *w = r + 1, e;
    uint32_t      nl = b->nlocals, h = (uint32_t)(w - c) + nl;
    int32_t       code;
    c[0] = dgxt_value_none();
    frame_put(c + DGXT_SYNC_BOTTOM, DGXT_FRAME_SCRIPT, (dgxt_module_t *)&dgxt_list_runner, 0, DGXT_NO_FRAME, 0, 0, 0, 0, 0);
    c[DGXT_SYNC_BOTTOM + 1].aux16 = LIGHT_RUNNER_PC;
    *r                            = dgxt_value_ustr(name);
    x->frame                      = DGXT_SYNC_BOTTOM;
    x->state                      = DGXT_CTX_READY;
    x->lmod                       = md;
    x->lproc                      = (uint16_t)proc;
    /* a word for each parameter, none kept apart, nothing from the heap: the frame laid out here, as tailcall lays one out */
    if (!p->flags && n == p->nparams && (uint64_t)h + DGXT_FRAME_CELLS + b->stack <= x->ncells) {
        for (uint32_t i = 0; i < n; i++)
            w[i] = words[i].is_float ? dgxt_value_float(words[i].f) : dgxt_value_int(words[i].i);
        for (uint32_t i = n; i < nl; i++)
            w[i] = dgxt_value_none();
        frame_put(c + h, DGXT_FRAME_PROC, md, md->unit.procs[proc], DGXT_SYNC_BOTTOM, (uint32_t)(w - c), (uint32_t)(r - c), HOW_TAILCALL, (uint8_t)n,
                  (uint8_t)n);
        x->frame = (uint16_t)h;
        x->sp    = h + DGXT_FRAME_CELLS;
        return;
    }
    /* any other as a call lays it out, the words first */
    if ((uint64_t)(w - c) + n > x->ncells) {
        x->sp = (uint32_t)(w - c);
        code  = fail_deep(x, &e);
    } else {
        for (uint32_t i = 0; i < n; i++)
            w[i] = words[i].is_float ? dgxt_value_float(words[i].f) : dgxt_value_int(words[i].i);
        x->sp = (uint32_t)(w - c) + n;
        code  = call_proc_at(x, md, proc, (uint32_t)(w - c), n, (uint32_t)(r - c), dgxt_ustr_bytes(name), name->len, HOW_TAILCALL, &e);
    }
    /* an error of the call, as one of the runner's call is: the context ends with it */
    if (code) {
        x->at = LIGHT_RUNNER_PC - 1u;
        unwind(x, code, e, true);
    }
}

/* the error of a pause, its reason after "cannot pause"; a procedure called from C pauses nowhere */
static COLD int32_t fail_pause(dgxt_ctx_t *x, dgxt_value_t *out, const char *why)
{
    if (x->light && x->light->state == DGXT_LIGHT_SYNC) why = ": a procedure called from C runs to its end";
    return dgxt_fail(x, out, "cannot pause", why, strlen(why), NULL);
}

/*
 * Whether the loop that keeps local slot of block of u, one without a name,
 * runs at address at: the last FOREACH_START_L before at that takes the
 * slot has no FOREACH_END_L of it after it, as an exception that leaves a
 * loop leaves its locals as they were; *dict when it is the loop of dict
 * for, which starts after the command that makes the pairs.
 */
static COLD bool loop_runs(const dgxt_unit_t *u, uint32_t block, uint32_t slot, uint32_t at, bool *dict)
{
    const uint8_t *code = dgxt_unit_code(u, block);
    uint32_t       size = u->blocks[block].size;
    dgxt_insn_t    in, before = {0};
    bool           runs = false;
    for (uint32_t pc = 0; pc < at && dgxt_insn_decode(code, size, pc, &in); pc += in.len, before = in)
        if ((in.op == DGXT_I_FOREACH_START_L || in.op == DGXT_I_FOREACH_END_L) && slot >= in.b && slot <= (uint32_t)in.b + in.a) {
            runs  = in.op == DGXT_I_FOREACH_START_L;
            *dict = before.op == DGXT_I_INVOKE_CORE && before.a == DGXT_CORE_DICT_PAIRS;
        }
    return runs;
}

/*
 * A local of frame h that no cell keeps, at the pause at at: one of a loop
 * that an exception left, none in its cell; else the error, which names the
 * variable, or the loop for one without a name.
 */
static COLD int32_t unkept(dgxt_ctx_t *x, dgxt_value_t *out, const dgxt_value_t *h, uint32_t slot, uint8_t kind, uint32_t at, uint32_t *cell,
                           uint8_t *ckind)
{
    const dgxt_ustr_t *s    = local_name(f_mod(h), f_block(h), slot);
    bool               dict = false;
    if (s == &no_name_text.ustr) {
        /* the object of a method of a class of objects, its local 0, which tailcall made the procedure at the bottom */
        if (!slot && self_block(&f_mod(h)->unit, &f_mod(h)->unit.blocks[f_block(h)]))
            return fail_pause(x, out, ": a method of an object runs at the bottom of the light context, whose cells keep no object");
        if (!loop_runs(&f_mod(h)->unit, f_block(h), slot, at, &dict)) {
            *ckind = DGXT_LCELL_NONE;
            *cell  = 0;
            return DGX_TCL_OK;
        }
        return fail_pause(x, out,
                          dict ? ": dict for goes over the keys and values of a dictionary, made while the script runs, which no cell keeps"
                               : ": a loop foreach goes over a list made while the script runs, which no cell keeps");
    }
    return dgxt_fail(x, out, "cannot pause: variable \"", dgxt_ustr_bytes(s), s->len,
                     dgxt_is_link(kind)  ? "\" stands for another variable, which no cell keeps"
                     : kind == DGXT_LIST ? "\" holds a list made while the script runs, which no cell keeps: one read from a variable is made too"
                                         : "\" holds a value made while the script runs, which no cell keeps");
}

/*
 * The locals of the procedure of frame h, at the bottom of the light
 * context, into its cells, with where it goes on: numbers, the empty
 * string, none, and the strings and lists of its module by their places in
 * it. A value no cell keeps is the error that names its variable.
 */
DGXT_HOT static NOINLINE int32_t light_save(dgxt_ctx_t *x, dgxt_value_t *h, uint32_t at, dgxt_value_t *out)
{
    dgx_tcl_light_t     *l      = x->light;
    const dgxt_module_t *md     = f_mod(h);
    uint32_t             nl     = md->unit.blocks[f_block(h)].nlocals;
    const dgxt_value_t  *locals = &x->cells[f_locals(h)];
    uint32_t            *cells  = dgxt_light_cells(l);
    uint8_t             *kinds  = dgxt_light_kinds(l);
    for (const dgxt_late_t *k = h[2].late; k; k = k->next) {
        if (k->kind == DGXT_LATE_TAIL) return fail_pause(x, out, ": a tailcall waits for the procedure to end, which no cell keeps");
        if (k->kind == DGXT_LATE_LOCAL && k->value.kind != DGXT_NONE)
            return dgxt_fail(x, out, "cannot pause: variable \"", k->name, k->len, "\" was made while the script runs, which no cell keeps");
    }
    if (nl > l->cells) return light_fit_fail(x, md, x->lproc, out);
    for (uint32_t i = 0; i < nl; i++) {
        dgxt_value_t v = locals[i];
        switch (v.kind) {
        case DGXT_NONE:
            kinds[i] = DGXT_LCELL_NONE;
            cells[i] = 0;
            break;
        case DGXT_EMPTY:
            kinds[i] = DGXT_LCELL_EMPTY;
            cells[i] = 0;
            break;
        case DGXT_INT:
            kinds[i] = DGXT_LCELL_INT;
            cells[i] = (uint32_t)v.i;
            break;
        case DGXT_FLOAT:
            kinds[i] = DGXT_LCELL_FLOAT;
            cells[i] = (uint32_t)v.i;
            break;
        case DGXT_USTR:
        case DGXT_ULIST:
            if (within(md, v.obj)) {
                kinds[i] = v.kind == DGXT_USTR ? DGXT_LCELL_USTR : DGXT_LCELL_ULIST;
                cells[i] = (uint32_t)((const uint8_t *)v.obj - md->unit.base);
                break;
            }
            /* fall through */
        default: {
            int32_t c = unkept(x, out, h, i, v.kind, at, &cells[i], &kinds[i]);
            if (c) return c;
        }
        }
    }
    l->module = md->number;
    l->proc   = x->lproc;
    l->pc     = (uint16_t)at;
    return DGX_TCL_OK;
}

/*
 * The error of a pause where depth values of frame h lie on its stack under
 * the words of the command, which goes on at at: those a range of the code
 * there keeps at that depth, the outcome of the body of try, whose handler
 * goes to DURING, or the list lmap makes, which the end of its body adds
 * to; else words of another command written before.
 */
static COLD int32_t fail_kept(dgxt_ctx_t *x, dgxt_value_t *out, const dgxt_value_t *h, uint32_t at, uint32_t depth)
{
    const dgxt_unit_t  *u    = &f_mod(h)->unit;
    const dgxt_block_t *b    = &u->blocks[f_block(h)];
    const dgxt_range_t *r    = dgxt_block_ranges(u, b);
    const uint8_t      *code = u->base + b->code;
    const char         *why  = " after other words of a command, which wait on the stack";
    for (uint32_t i = 0; i < b->nranges; i++) {
        if (r[i].start > at - 1u || at - 1u >= r[i].end || r[i].depth != depth) continue;
        if (r[i].kind == DGXT_RANGE_CATCH && r[i].target < b->size && code[r[i].target] == DGXT_I_DURING)
            why = " in try after its body, which keeps the outcome of the body on the stack for finally";
        else if (r[i].kind == DGXT_RANGE_LOOP && r[i].end >= 2 && code[r[i].end - 2] == DGXT_I_LIST_ADD)
            why = " in the body of lmap, which keeps the list it makes on the stack";
        else continue;
        break;
    }
    return dgxt_fail(x, out, "cannot pause", why, strlen(why),
                     ": a light context pauses only where the stack of its procedure holds nothing under the words of the command that pauses");
}

/*
 * dgx_tcl_light_pause() of the first entry of a command with the n words
 * from cell words, its result to go to cell result, called from code that
 * goes on at at: the light context pauses when the command is one of the
 * procedure it runs, between its commands, and its locals fit the cells,
 * DGXT_PAUSED; else the error that says why.
 */
static int32_t light_pause(dgxt_ctx_t *x, uint32_t words, uint32_t n, uint32_t result, uint32_t at, dgxt_value_t *out)
{
    dgxt_value_t *h = frame_at(x, x->frame);
    int32_t       c;
    if (!x->light) return fail_pause(x, out, ": no light context runs the command");
    if (f_kind(h) == DGXT_FRAME_BODY)
        return fail_pause(x, out, " inside a body a command runs: a light context pauses only between the commands of its procedure");
    if (f_kind(h) != DGXT_FRAME_PROC) return fail_pause(x, out, " in a command called in place of the procedure: nothing is left to go on with");
    if (f_prev(h) != DGXT_LIGHT_BOTTOM)
        return fail_pause(x, out, " in a procedure another one called: only the procedure a light context runs pauses");
    if (result != x->frame + DGXT_FRAME_CELLS) return fail_kept(x, out, h, at & AT_PC, result - x->frame - DGXT_FRAME_CELLS);
    if ((c = light_save(x, h, at & AT_PC, out))) return c;
    drop_cells(x, result, words + n);
    x->sp          = result;
    h[1].aux16     = (uint16_t)at;
    x->state       = DGXT_CTX_PAUSED;
    x->paused_void = (at & AT_VOID) != 0;
    return DGXT_PAUSED;
}

/* whether the instruction of frame h at addr lies in a range of catch, of catch or of try, which takes the return of a jump */
static bool in_catch(const dgxt_value_t *h, uint32_t addr)
{
    const dgxt_unit_t  *u = &f_mod(h)->unit;
    const dgxt_block_t *b = &u->blocks[f_block(h)];
    const dgxt_range_t *r = dgxt_block_ranges(u, b);
    for (uint32_t i = 0; i < b->nranges; i++)
        if (r[i].kind == DGXT_RANGE_CATCH && r[i].start <= addr && addr < r[i].end) return true;
    return false;
}

/*
 * Whether block blk of u, which a frame of a procedure runs, is the
 * constructor or the destructor of a class of objects, called for its
 * object or by next of a class below: one ends with its object, the other
 * with the empty string, and nothing is called in place of either
 */
static inline bool ctor_or_dtor(const dgxt_unit_t *u, uint32_t blk)
{
    const dgxt_block_t *b = &u->blocks[blk];
    if (b->kind != DGXT_BLOCK_PROC || b->parent == DGXT_NONE16) return false;
    const dgxt_class_t *k = &u->classes[DGXT_METHOD_CLASS(b->parent)];
    return (k->flags & DGXT_CLASS_OBJECTS) &&
           ((k->ctor != DGXT_NONE16 && u->procs[k->ctor] == blk) || (k->dtor != DGXT_NONE16 && u->procs[k->dtor] == blk));
}

/*
 * The procedure of the id of a dgx_tcl_proc_t that a jump runs in place of
 * that of frame f: its module and its number, one a call without words may
 * call, which fits the light context when f is at its bottom; else the
 * error.
 */
static int32_t jump_target(dgxt_ctx_t *x, uint32_t f, uint32_t id, dgxt_module_t **md, uint32_t *proc, dgxt_value_t *out)
{
    /* a constructor ends with its object, a destructor with the empty string: nothing is called in place of either, as for tailcall */
    const dgxt_value_t *fh = frame_at(x, f);
    if (f_kind(fh) == DGXT_FRAME_PROC && ctor_or_dtor(&f_mod(fh)->unit, f_block(fh)))
        return fail_text(x, out, "cannot jump: a jump stands in no constructor and no destructor");
    *md   = dgxt_module_numbered(x->tcl, (id >> 16) - 1u);
    *proc = id & 0xffffu;
    if (!*md || *proc >= (*md)->unit.head->nprocs) return fail_text(x, out, "cannot jump: no such procedure");
    const dgxt_unit_t *u        = &(*md)->unit;
    /* a method runs for an object whose class has it, that of the working context */
    if (dgxt_unit_method(u, *proc) && (x->cmod != *md || !dgxt_build.classes->has(u, x->cls, *proc, false)))
        return fail_text(x, out, "cannot jump: the procedure is a method the class of the object has not");
    const dgxt_block_t *p        = dgxt_unit_proc(u, *proc);
    const uint16_t     *defaults = dgxt_block_defaults(u, p);
    for (uint32_t i = 0; i + ((p->flags & DGXT_PROC_ARGS) != 0) < p->nparams; i++)
        if (defaults[i] == DGXT_NONE16) return wrong_args(x, *md, *proc, NULL, 0, 0, out);
    if (x->light && f_kind(frame_at(x, f)) == DGXT_FRAME_PROC && f_prev(frame_at(x, f)) == DGXT_LIGHT_BOTTOM && !light_takes(x, *md, *proc))
        return light_fit_fail(x, *md, *proc, out);
    return DGX_TCL_OK;
}

/* whether the stack has room for procedure proc of md jumped to in place of that of frame h, called with no words */
static bool jump_room(const dgxt_ctx_t *x, const dgxt_value_t *h, const dgxt_module_t *md, uint32_t proc)
{
    const dgxt_block_t *p    = dgxt_unit_proc(&md->unit, proc);
    const dgxt_block_t *b    = p;
    uint64_t            need = (uint64_t)f_result(h) + 1 + b->nlocals + (p->flags & DGXT_PROC_KEEP ? p->nparams : 0) + DGXT_FRAME_CELLS + b->stack;
    return need <= x->ncells;
}

/*
 * A procedure jumped to in place of that of the frame on top, which
 * jump_target() and jump_room() have checked: the frame ends, and the
 * procedure gets its frame where it lay, with no words, as tailcall calls
 * one. It cannot fail then: no word is to be made into a list, no default
 * value taken from memory, and the room is there.
 */
static void jump_now(dgxt_ctx_t *x, dgxt_module_t *md, uint32_t proc)
{
    const dgxt_ustr_t *name = dgxt_unit_proc_name(&md->unit, proc);
    dgxt_value_t       none;
    uint8_t            how;
    uint32_t           r = tail_end(x, dgxt_value_ustr(name), x->sp, 0, &how);
    call_proc_at(x, md, proc, r + 1, 0, r, NULL, 0, how, &none);
}

/*
 * A jump the procedure whose variables frame f uses makes when it ends
 * normally, as tailcall inside a catch makes its call: kept with its frame,
 * in place of any tailcall kept before, then return is raised.
 */
static int32_t jump_late(dgxt_ctx_t *x, uint32_t f, uint32_t id, dgxt_value_t *out)
{
    dgxt_mem_t   *m = mem_of(x);
    dgxt_value_t *h = frame_at(x, var_frame(x, f));
    dgxt_late_t  *l = NULL;
    if (f_kind(h) != DGXT_FRAME_PROC) return fail_text(x, out, "cannot jump: no procedure runs the command");
    for (l = h[2].late; l && l->kind != DGXT_LATE_TAIL;)
        l = l->next;
    if (!l && (l = late_new(m, DGXT_LATE_TAIL, "", 0))) {
        l->next   = h[2].late;
        h[2].late = l;
    }
    if (!l) return dgxt_fail_nomem(out);
    dgxt_drop(m, l->value);
    l->value = dgxt_value_int((int32_t)id);
    return dgxt_process_return(x, DGX_TCL_OK, 1, dgxt_value_none(), dgxt_value_empty(), out);
}

/*
 * The jump of a command whose words end at cell top, called straight from
 * the frame of a procedure at at, outside any range of catch, to a
 * procedure of no parameters and nothing kept apart, which fits: laid out
 * in place of that frame as the fast tailcall lays one out, the frame and
 * all above it let go; false for any other, which the long way takes and
 * tells of.
 */
DGXT_HOT static NOINLINE bool jump_fast(dgxt_ctx_t *x, uint32_t id, uint32_t top, uint32_t at)
{
    dgx_tcl_t    *tcl    = x->tcl;
    uint32_t      number = (id >> 16) - 1u, proc = id & 0xffffu;
    dgxt_value_t *h      = x->cells + x->frame;
    if (number >= tcl->numbered || f_kind(h) != DGXT_FRAME_PROC || h[2].late || how_list(f_how(h))) return false;
    dgxt_module_t *md = tcl->by_number[number];
    if (proc >= md->unit.head->nprocs) return false;
    const dgxt_block_t *p    = dgxt_unit_proc(&md->unit, proc);
    const dgxt_block_t *b    = p;
    dgxt_value_t       *r    = x->cells + f_result(h), *w = r + 1, *nh = w + b->nlocals;
    uint32_t            prev = f_prev(h);
    if (p->flags || p->nparams || (uint32_t)(nh - x->cells) + DGXT_FRAME_CELLS + b->stack > x->ncells) return false;
    /* a method the class of the object has not, and a frame of a constructor or a destructor: the long way tells the error */
    if (p->parent != DGXT_NONE16 && (x->cmod != md || !dgxt_build.classes->has(&md->unit, x->cls, proc, false))) return false;
    const dgxt_unit_t *u = &f_mod(h)->unit;
    if (ctor_or_dtor(u, f_block(h))) return false;
    if (u->blocks[f_block(h)].nranges && in_catch(h, at - 1u)) return false;
    if (prev == DGXT_LIGHT_BOTTOM && x->light) {
        if (!light_fits(x, md, proc)) return false;
        x->lmod  = md;
        x->lproc = (uint16_t)proc;
    }
    /* the name, the locals and the stack of the frame go, and the words of the command; its header holds nothing */
    dgxt_mem_t *m = mem_of(x);
    for (dgxt_value_t *c = r, *end = x->cells + top; c < end; c++)
        if (DGXT_COUNTED(c->kind)) dgxt_drop(m, *c);
    *r = dgxt_value_ustr(dgxt_unit_proc_name(&md->unit, proc));
    for (dgxt_value_t *c = w; c < nh; c++)
        *c = dgxt_value_none();
    frame_put(nh, DGXT_FRAME_PROC, md, md->unit.procs[proc], prev, (uint32_t)(w - x->cells), (uint32_t)(r - x->cells), HOW_TAILCALL, 0, 0);
    x->frame = (uint16_t)(nh - x->cells);
    x->sp    = x->frame + DGXT_FRAME_CELLS;
    return true;
}

/*
 * What the first entry of a command with the n words from cell words, its
 * result to go to cell result, called from code that goes on at at, asked
 * that is no frame of its own: a pause, DGXT_PAUSED; a jump at once,
 * DGXT_FRAMED, the procedure jumped to on top; or 0, and in *code and
 * call->out how the command ends: the return of a jump that waits for its
 * procedure to end, or the error of a pause or a jump that cannot be, or of
 * a wait in a light context, which its owner runs.
 */
DGXT_STEP static int32_t light_ask(dgxt_ctx_t *x, dgxt_call_t *call, uint32_t words, uint32_t n, uint32_t result, uint32_t at, int32_t *code)
{
    dgxt_value_t   v;
    dgxt_module_t *md;
    uint32_t       proc;
    int32_t        c;
    if (call->ask == DGXT_ASK_PAUSE) {
        if ((c = light_pause(x, words, n, result, at, &v)) == DGXT_PAUSED) {
            x->value = call->ms;
            return c;
        }
    } else if (call->ask == DGXT_ASK_JUMP) {
        if (!(c = jump_target(x, var_frame(x, x->frame), call->event, &md, &proc, &v))) {
            const dgxt_value_t *h = frame_at(x, x->frame);
            if (f_kind(h) != DGXT_FRAME_PROC || in_catch(h, (at & AT_PC) - 1u)) c = jump_late(x, x->frame, call->event, &v);
            else if (!jump_room(x, h, md, proc)) c = fail_deep(x, &v);
            else {
                drop_cells(x, result, words + n);
                x->sp = result;
                jump_now(x, md, proc);
                return DGXT_FRAMED;
            }
        }
    } else c = fail_text(x, &v, dgxt_no_wait_text(x));
    dgxt_drop(mem_of(x), call->out);
    call->out = v;
    *code     = c;
    return 0;
}

/* dgxt_light_ops_t::ask: light_ask(), the request then taken from the record of the first entry, and its result once the command needs none */
DGXT_HOT static int32_t first_ask(dgxt_ctx_t *x, dgxt_call_t *call, uint32_t words, uint32_t n, uint32_t result, uint32_t at, int32_t *code)
{
    int32_t c =
        call->ask == DGXT_ASK_JUMP && jump_fast(x, call->event, words + n, at & AT_PC) ? DGXT_FRAMED : light_ask(x, call, words, n, result, at, code);
    if (DGXT_COUNTED(call->asked.kind)) dgxt_drop(mem_of(x), call->asked);
    call->ask   = DGXT_ASK_NONE;
    call->asked = dgxt_value_none();
    if (c && DGXT_COUNTED(call->out.kind)) dgxt_drop(mem_of(x), call->out);
    if (c) call->out = dgxt_value_none();
    return c;
}

/* the same of a later entry of the command of frame h: a pause is an error there, and a jump waits for its procedure to end */
static int32_t later_ask(dgxt_ctx_t *x, dgxt_call_t *call, const dgxt_value_t *h)
{
    dgxt_value_t   v;
    dgxt_module_t *md;
    uint32_t       proc;
    int32_t        c;
    if (call->ask == DGXT_ASK_PAUSE)
        c = fail_pause(x, &v, " after the command asked for something: a light context pauses only at the first entry of a command");
    else if (call->ask == DGXT_ASK_JUMP) {
        if (!(c = jump_target(x, var_frame(x, f_prev(h)), call->event, &md, &proc, &v))) c = jump_late(x, f_prev(h), call->event, &v);
    } else c = fail_text(x, &v, dgxt_no_wait_text(x));
    dgxt_drop(mem_of(x), call->out);
    dgxt_drop(mem_of(x), call->asked);
    call->out   = v;
    call->ask   = DGXT_ASK_NONE;
    call->asked = dgxt_value_none();
    return c;
}

/* ---- Commands in C ------------------------------------------------------ */

static void fresh_exception(dgxt_ctx_t *x);

/*
 * A command in C is called with its words laid out by its description on
 * the stack. It never waits nor runs code inside its function: it asks, by
 * what it returns, to be called again after a time, at an event, at its
 * next turn, or when a body or an expression has run. It then gets a frame
 * of its own on top of the stack, its header above its words (dgx_tcl_priv.h),
 * from which it is called again, the body running in a frame above it; the
 * stack of C holds nothing of it in between. The frame keeps the command it
 * called, so a context that waits in it goes on with that one.
 */

static COLD void native_failed(dgxt_ctx_t *x, const dgxt_value_t *h, dgxt_value_t msg);

/* the number of the call a frame of a command in C keeps, in two halves of the header its frame does not use */
static inline uint32_t native_id(const dgxt_value_t *h)
{
    return (uint32_t)h[0].aux16 | (uint32_t)h[1].aux16 << 16;
}

/* calls the function of a command in C, which is the call that runs meanwhile, as the calls of variables find it */
static int32_t native_fn(dgxt_ctx_t *x, const dgxt_native_t *f, dgxt_call_t *call, dgxt_value_t *words)
{
    dgx_tcl_call_t *before = x->tcl->call;
    x->tcl->call           = call;
    int32_t code           = f->desc->fn(call, words);
    x->tcl->call           = before;
    return code;
}

/* a call of the command f, numbered id, in the variables of frame caller: no result yet, nothing held, nothing asked */
DGXT_HOT static NOINLINE void call_begin(dgxt_ctx_t *x, const dgxt_native_t *f, uint32_t id, uint32_t caller, dgxt_call_t *call)
{
    *call = (dgxt_call_t){
        .tcl = x->tcl, .ctx = f->ctx, .owner = x->owner, .code = DGX_TCL_OK, .result = dgxt_value_empty(), .x = x, .id = id, .caller = caller};
}

/*
 * The caller of a first entry is found when asked for: the frame whose
 * variables the frame on top uses, as no frame of the command is made
 * while the function runs.
 */
#define CALLER_LATER UINT32_MAX

/* the frame whose variables a command in C was called in */
static uint32_t caller_of(const dgx_tcl_call_t *call)
{
    return call->caller == CALLER_LATER ? var_frame(call->x, call->x->frame) : call->caller;
}

/*
 * The record of a first entry, tcl->first, at rest: what every first entry
 * starts with, so that a call sets only what differs from one call to the
 * next. A command never runs a script inside its function, so no two first
 * entries are ever live at once.
 */
static void first_rest(dgx_tcl_t *tcl)
{
    tcl->first = (dgxt_call_t){.tcl = tcl, .code = DGX_TCL_OK, .result = dgxt_value_empty(), .caller = CALLER_LATER};
}

void dgxt_first_rest(dgx_tcl_t *tcl)
{
    tcl->first = (dgxt_call_t){.tcl = tcl, .code = DGX_TCL_OK, .result = dgxt_value_empty(), .caller = CALLER_LATER};
}

_Static_assert(DGXT_NONE == 0 && DGXT_ASK_NONE == 0 && DGX_TCL_OK == 0, "a first entry that ended at once is told by one test");

/* the first entry of the command f with its words w: the record set for it, the function called; its code */
static inline __attribute__((always_inline)) int32_t first_entry(dgxt_ctx_t *x, const dgxt_native_t *f, const dgxt_value_t *w)
{
    dgx_tcl_t   *tcl  = x->tcl;
    dgxt_call_t *call = &tcl->first;
    call->x           = x;
    call->ctx         = f->ctx;
    call->state       = 0;
    call->out.kind    = DGXT_NONE;
    call->id          = ++tcl->calls;
    tcl->call         = call;
    int32_t code      = f->desc->fn(call, w);
    tcl->call         = NULL;
    return code;
}

/* the command of the frame of a command in C at h: its description and the ctx of its set */
static dgxt_native_t native_of(const dgxt_value_t *h)
{
    return (dgxt_native_t){h[0].obj, h[4].obj};
}

/* the call of the command of the frame on top, its entry and its state, with what the wait or the body it woke from gave */
DGXT_HOT static void call_of(dgxt_ctx_t *x, const dgxt_value_t *h, uint32_t entry, dgxt_call_t *call)
{
    dgxt_native_t f = native_of(h);
    call_begin(x, &f, native_id(h), var_frame(x, f_prev(h)), call);
    call->entry   = entry;
    call->state   = h[3].word;
    call->value   = x->value;
    call->expired = x->expired;
    call->code    = (dgx_tcl_status_t)x->bcode;
    if (x->bresult.kind != DGXT_NONE) call->result = x->bresult;
}

/*
 * The body or the expression code, a DGXT_CODE value, that a command in C
 * called in the variables of frame caller is to run there: NULL when it
 * may, else the error. A body compiled in a procedure runs in a frame of
 * that procedure, one compiled at the global level at the global level.
 */
static const char *body_misplaced(dgxt_ctx_t *x, uint32_t caller, dgxt_value_t code, uint8_t kind)
{
    if (code.kind != DGXT_CODE || code.mod->unit.blocks[code.aux16].kind != kind) return kind == DGXT_BLOCK_BODY ? "not a body" : "not an expression";
    const dgxt_value_t *o      = frame_at(x, caller);
    const dgxt_block_t *b      = &code.mod->unit.blocks[code.aux16];
    uint16_t            parent = b->parent;
    /* code compiled to find its variables by their names runs in any frame */
    if (parent == DGXT_NONE16 ? f_kind(o) == DGXT_FRAME_SCRIPT || (b->flags & DGXT_BLOCK_NAMED)
                              : f_kind(o) == DGXT_FRAME_PROC && f_mod(o) == code.mod && f_block(o) == parent)
        return NULL;
    return "it runs only where it is written";
}

/* the body or expression asked runs in a frame on top of the frame of the command: false when the stack has no room */
static inline __attribute__((always_inline)) bool body_frame(dgxt_ctx_t *x, dgxt_value_t code)
{
    const dgxt_block_t *b      = &code.mod->unit.blocks[code.aux16];
    uint32_t            header = x->sp, owner = var_frame(x, f_prev(frame_at(x, x->frame)));
    if ((uint64_t)header + DGXT_FRAME_CELLS + b->stack > x->ncells) return false;
    frame_put(&x->cells[header], DGXT_FRAME_BODY, code.mod, code.aux16, x->frame, f_locals(frame_at(x, owner)), header, 0, 0, 0);
    x->frame = (uint16_t)header;
    x->sp    = header + DGXT_FRAME_CELLS;
    return true;
}

/*
 * The command in C ends with the exception of the body it ran, given on as
 * it came: its chain of calls, its place and its -errorcode go on from the
 * call of the command, and the options of a return with it.
 */
static void pass_on(dgxt_ctx_t *x, int32_t code)
{
    x->ekeep = true;
    if (code == DGX_TCL_ERROR) x->eplace = !x->ereplace, x->ecode_set = true;
    x->ereplace = false;
}

/*
 * What the command of the frame on top asked for, its entry over: DGXT_PAUSED
 * for a wait, DGX_TCL_OK when the body or the expression asked has its
 * frame on top, or DGXT_AGAIN when it has no room, the command to be called
 * again with the error, at the next step.
 */
DGXT_HOT static int32_t native_ask(dgxt_ctx_t *x, dgxt_call_t *call)
{
    dgxt_value_t *h = frame_at(x, x->frame);
    h[3].word       = call->state;
    if (h[3].aux16 < UINT16_MAX) h[3].aux16++;
    dgxt_drop(mem_of(x), call->out);
    if (call->ask == DGXT_ASK_RUN) {
        /* a body left out has run at once, as one of no command would */
        if (call->asked.kind == DGXT_EMPTY) {
            x->bcode   = DGX_TCL_OK;
            x->bresult = dgxt_value_empty();
            return DGXT_AGAIN;
        }
        bool room = body_frame(x, call->asked);
        dgxt_drop(mem_of(x), call->asked);
        if (room) return DGX_TCL_OK;
        x->bcode   = DGX_TCL_ERROR;
        x->bresult = dgxt_value_ustr(&too_deep_text.ustr);
        return DGXT_AGAIN;
    }
    /* a body asked for before another request of the same entry is not wanted */
    dgxt_drop(mem_of(x), call->asked);
    /* a time waited for counts from now, by the clock of the step (dgxt_deadline()) */
    dgxt_time_t due = {x->tcl->now, x->tcl->now_us};
    if (call->ask == DGXT_ASK_TIME || (call->ask == DGXT_ASK_EVENT && call->ms >= 0)) {
        due = dgxt_deadline(x->tcl, call->ms);
        dgxt_now_paused(x);
    }
    if (call->ask == DGXT_ASK_TIME) {
        /* a pause for a time is the deadline after next counts from, as that of after is */
        dgxt_ctx_wait_time(x, due);
    } else if (call->ask == DGXT_ASK_EVENT) {
        /* an event comes when it comes: after next counts from now again, as the first time */
        dgxt_ctx_wait(x, DGXT_WAIT_EVENT | (call->ms >= 0 ? DGXT_WAIT_TIME : 0), due, call->event);
        x->timed = false;
    } else dgxt_ctx_wait(x, DGXT_WAIT_TIME, due, 0);
    return DGXT_PAUSED;
}

/*
 * The error of the function of a command that returned a code it may not
 * return, in place of the result it set: none of dgx_tcl_status_t, other
 * than the code of the body it ran, which it gives on.
 */
static COLD int32_t bad_code(dgxt_ctx_t *x, dgxt_call_t *call, int32_t code)
{
    char         num[DGXT_NUM_TEXT_MAX];
    size_t       len = dgxt_num_int_text(code, num);
    dgxt_value_t v;
    int32_t      c = dgxt_fail(x, &v, "command returned bad code: ", num, len, NULL);
    dgxt_drop(mem_of(x), call->out);
    call->out = v;
    return c;
}

/*
 * A code that is none of ok, error, return, break and continue, which a
 * script may give as any integer, those the executor keeps for itself
 * among them (DGXT_PAUSED and the others): what a function returns for it
 * is a return of no level, which no script raises, with the code kept as
 * the code of that return. unwind() takes it back, so no code of a script
 * ever stands where the loop looks for one of its own.
 */
static COLD int32_t other_code(dgxt_ctx_t *x, int32_t code)
{
    x->ret_code  = code;
    x->ret_level = 0;
    return DGX_TCL_RETURN;
}

/* whether a code is one of the five a function returns as it is */
static inline bool plain_code(int32_t code)
{
    return (uint32_t)code <= DGX_TCL_CONTINUE;
}

/*
 * A command in C ends: its result, or the value of the exception it
 * returned, in *r, and the code it ends with, which is an error for a code
 * it may not return (bad_code()). The exception of a body it ran is given
 * on as it came when the command returns its code and sets no result; the
 * chain of one it took ends with it.
 */
DGXT_HOT static NOINLINE int32_t native_result(dgxt_ctx_t *x, dgxt_call_t *call, int32_t code, int32_t bcode, dgxt_value_t bres, dgxt_value_t *r)
{
    if (!plain_code(code) && code != bcode) code = bad_code(x, call, code);
    if (code != DGX_TCL_OK && code == bcode && call->out.kind == DGXT_NONE && bres.kind != DGXT_NONE) {
        *r = bres;
        pass_on(x, code);
        return plain_code(code) ? code : other_code(x, code);
    }
    *r          = call->out.kind == DGXT_NONE ? dgxt_value_empty() : call->out;
    x->ereplace = false;
    if (DGXT_COUNTED(bres.kind)) dgxt_drop(mem_of(x), bres);
    if (bcode != DGX_TCL_OK) fresh_exception(x);
    return plain_code(code) ? code : other_code(x, code);
}

/*
 * x->fvoid after an instruction of variables, at x->at of the frame on top,
 * which says whether it left a result, and after a command in C whose result
 * lies on top though the call lets it go (trace_go())
 */
#define FVOID_INSN 2u
#define FVOID_DROP 3u

/*
 * A command in C has ended while writes of variables with traces wait,
 * its own or those of a command under it that is still running: the
 * context is made DGXT_CTX_TRACE, as a core command that wrote makes it,
 * fvoid telling how its result lies, and the loop runs the traces of the
 * writes of the command, if any (dgxt_trace_ops_t::go), as after a pause.
 */
static COLD int32_t c_traced(dgxt_ctx_t *x, uint8_t fvoid)
{
    x->state = DGXT_CTX_TRACE;
    x->fvoid = fvoid;
    return DGXT_PAUSED;
}


/*
 * The entry of a command ends after a read of a value that failed, with nothing set since (read_failed() of api.c):
 * the message of the read is that of the command when it returns DGX_TCL_ERROR, its code with it; else both go. Called
 * before held, which holds the message, is let go.
 */
static COLD void call_failure(dgxt_ctx_t *x, dgxt_call_t *call, int32_t code)
{
    if (call->failure.kind == DGXT_NONE) return;
    if (code == DGX_TCL_ERROR) {
        if (DGXT_COUNTED(call->out.kind)) dgxt_drop(mem_of(x), call->out);
        call->out = dgxt_ref(call->failure);
    } else x->ecode_set = false;
    call->failure = dgxt_value_none();
}

/*
 * Calls the command in C of the frame on top again, until it asks for
 * something or ends. When it asks for a pause, the frame stays and the
 * context waits: DGXT_PAUSED. When it asks to run a body or an expression,
 * its frame is put on top: DGX_TCL_OK. Otherwise the frame ends, and its
 * result replaces its words, or the code of its exception is returned with
 * the value in *out.
 */
DGXT_HOT static int32_t native_enter(dgxt_ctx_t *x, dgxt_value_t *out)
{
    for (;;) {
        dgxt_value_t *h = frame_at(x, x->frame);
        dgxt_native_t f = native_of(h);
        dgxt_call_t   call;
        call_of(x, h, h[3].aux16, &call);
        int32_t      code  = native_fn(x, &f, &call, &x->cells[f_locals(h)]);
        int32_t      bcode = x->bcode;
        dgxt_value_t bres  = x->bresult, r;
        call_failure(x, &call, code);
        if (DGXT_COUNTED(call.held.kind)) dgxt_drop(mem_of(x), call.held);
        x->value   = 0;
        x->expired = false;
        x->bcode   = DGX_TCL_OK;
        x->bresult = dgxt_value_none();
        /* a pause, a jump, or a wait in a light context: the command ends with the error or the return of the jump */
        if (call.ask >= DGXT_ASK_PAUSE || (call.ask != DGXT_ASK_NONE && call.ask != DGXT_ASK_RUN && x->light))
            code = x->tcl->light_ops->later(x, &call, h);
        if (call.ask != DGXT_ASK_NONE) {
            if (DGXT_COUNTED(bres.kind)) dgxt_drop(mem_of(x), bres);
            return native_ask(x, &call);
        }
        code = native_result(x, &call, code, bcode, bres, &r);
        /* a command called in place of a procedure keeps the words of the call, for the chain of its error; none when memory ran out */
        if (code == DGX_TCL_ERROR && f_how(h)) native_failed(x, h, r);
        bool lets_go = h[2].aux8 & NATIVE_VOID;
        frame_pop(x);
        if (code == DGX_TCL_OK) {
            if (lets_go) dgxt_drop(mem_of(x), r);
            else x->cells[x->sp++] = r;
            /* it wrote a variable with traces, which run now */
            if (x->tcl->trace_fire) return c_traced(x, lets_go);
            return DGX_TCL_OK;
        }
        *out = r;
        return code;
    }
}

/* the command in C of the frame on top is told that its context ends, and lets go of its state */
static inline __attribute__((always_inline)) void native_cancel(dgxt_ctx_t *x)
{
    dgxt_value_t *h = frame_at(x, x->frame);
    dgxt_native_t f = native_of(h);
    dgxt_call_t   call;
    call_of(x, h, DGX_TCL_ENTRY_CANCEL, &call);
    native_fn(x, &f, &call, &x->cells[f_locals(h)]);
    dgxt_drop(mem_of(x), call.out);
    dgxt_drop(mem_of(x), call.held);
    dgxt_drop(mem_of(x), call.asked);
    dgxt_drop(mem_of(x), x->bresult);
    x->bresult = dgxt_value_none();
}

/*
 * A first entry that did not end at once with DGX_TCL_OK, holding
 * nothing: of the command f with the n words from cell words, its result
 * to go to cell result, the code of the caller to go on at at, which
 * AT_VOID marks when the call lets the result go: the frame then lets it
 * go when it ends. A command
 * that asks for something gets a frame of its own, above its words, from
 * which it is called again: DGXT_PAUSED for a wait, DGXT_FRAMED when the
 * body or the expression it asked for has its frame on top, DGXT_AGAIN
 * when it has no room. Otherwise its result replaces its words, and its
 * code is returned, the value of an exception in *out. The record of the
 * first entry is put at rest again.
 */
DGXT_HOT static NOINLINE int32_t first_rest_of(dgxt_ctx_t *x, const dgxt_native_t *f, int32_t code, uint32_t words, uint32_t n, uint32_t result,
                                               uint32_t at, dgxt_value_t *out)
{
    dgxt_call_t *call   = &x->tcl->first;
    uint32_t     header = words + n;
    dgxt_value_t r;
    int32_t      c;
    call_failure(x, call, code);
    if (DGXT_COUNTED(call->held.kind)) dgxt_drop(mem_of(x), call->held);
    call->held = dgxt_value_none();
    if (call->ask >= DGXT_ASK_PAUSE || (call->ask != DGXT_ASK_NONE && call->ask != DGXT_ASK_RUN && x->light)) {
        /* a pause or a jump, done now; else the command ends, with the return of a jump that waits or with an error */
        if ((c = x->tcl->light_ops->ask(x, call, words, n, result, at, &code))) return c;
    } else if (call->ask != DGXT_ASK_NONE) {
        /* the stack has room for the header, as the check of the module or the call made sure */
        dgxt_value_t *h              = &x->cells[header];
        x->cells[x->frame + 1].aux16 = (uint16_t)at;
        frame_put(h, DGXT_FRAME_NATIVE, NULL, 0, x->frame, words, result, 0, at & AT_VOID ? NATIVE_VOID : 0, 0);
        h[0].obj   = (void *)(uintptr_t)f->desc;
        h[0].aux16 = (uint16_t)call->id;
        h[1].aux16 = (uint16_t)(call->id >> 16);
        h[3]       = (dgxt_value_t){.kind = DGXT_FRAME, .aux16 = 0, .word = 0};
        h[4]       = (dgxt_value_t){.kind = DGXT_FRAME, .obj = f->ctx};
        x->frame   = (uint16_t)header;
        x->sp      = header + DGXT_NATIVE_CELLS;
        x->value   = 0;
        x->expired = false;
        c          = native_ask(x, call);
        if (c == DGX_TCL_OK) c = DGXT_FRAMED;
        call->ask   = DGXT_ASK_NONE;
        call->asked = call->out = dgxt_value_none();
        return c;
    }
    /* a first entry ran no body whose code it could give on */
    code      = native_result(x, call, code, DGX_TCL_OK, dgxt_value_none(), &r);
    call->out = dgxt_value_none();
    drop_cells(x, result, header);
    x->sp = result;
    if (code == DGX_TCL_OK) {
        /* in place of the words, where the loop lets it go when the call does not use it */
        x->cells[x->sp++] = r;
        /* it wrote a variable with traces, which run now, the caller going on after it */
        if (x->tcl->trace_fire) {
            x->cells[x->frame + 1].aux16 = (uint16_t)at;
            return c_traced(x, at & AT_VOID ? FVOID_DROP : 0);
        }
        return DGX_TCL_OK;
    }
    *out = r;
    return code;
}

/*
 * Calls a command in C with the n words from cell words, laid out and
 * converted, its result to go to cell result. Its first entry has no frame
 * of its own, as most commands end at once: the frame is made when it asks
 * for something, and it is called again from it.
 */
static int32_t call_native(dgxt_ctx_t *x, const dgxt_native_t *f, uint32_t words, uint32_t n, uint32_t result, dgxt_value_t *out)
{
    uint32_t header = words + n;
    if ((uint64_t)header + DGXT_NATIVE_CELLS > x->ncells) return fail_deep(x, out);
    int32_t       code = first_entry(x, f, &x->cells[words]);
    dgxt_call_t  *call = &x->tcl->first;
    dgxt_value_t *w    = &x->cells[result];
    if ((uint32_t)code | call->ask | call->held.kind) {
        /* the callers of this way find a frame put on top by x->frame */
        int32_t c = first_rest_of(x, f, code, words, n, result, f_pc(frame_at(x, x->frame)), out);
        return c == DGXT_FRAMED ? DGX_TCL_OK : c;
    }
    drop_cells(x, result, header);
    *w    = call->out.kind == DGXT_NONE ? dgxt_value_empty() : call->out;
    x->sp = result + 1;
    return DGX_TCL_OK;
}

/* the error of a word that is not of its kind: before "text" after, with its code */
static COLD int32_t fail_word(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, dgxt_value_t v, const char *after, dgxt_ecode_t ec)
{
    return coded(x, fail_value(x, out, before, v, true, after), out, ec);
}

/* the error a text made from a description gives: its length counted, then written */
static COLD int32_t fail_made(dgxt_ctx_t *x, dgxt_value_t *out, size_t (*make)(const void *, const char *, size_t, char *, size_t), const void *what,
                              const char *text, size_t len)
{
    size_t      n = make(what, text, len, NULL, 0);
    dgxt_str_t *s = n < SIZE_MAX / 2 ? dgxt_str_alloc(mem_of(x), n) : NULL;
    if (!s) return dgxt_fail_nomem(out);
    make(what, text, len, s->bytes, n + 1);
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_ERROR;
}

/* the usage of a command, under the name text when it is not NULL: the path of an instance */
static COLD size_t make_usage(const void *what, const char *text, size_t len, char *out, size_t cap)
{
    return dgxt_cdesc_usage_as(what, text, len, out, cap);
}

/* that of a method in C called by my, or by next when text is "next", for the object of the method */
static COLD size_t make_self_usage(const void *what, const char *text, size_t len, char *out, size_t cap)
{
    (void)len;
    return dgxt_cdesc_usage_self(what, text[0] == 'n', out, cap);
}

static COLD size_t make_option(const void *what, const char *text, size_t len, char *out, size_t cap)
{
    return dgxt_cdesc_option_error(what, text, len, out, cap);
}

static COLD size_t make_enum(const void *what, const char *text, size_t len, char *out, size_t cap)
{
    return dgxt_cdesc_enum_error(what, text, len, false, out, cap);
}

static COLD size_t make_ambiguous(const void *what, const char *text, size_t len, char *out, size_t cap)
{
    return dgxt_cdesc_enum_error(what, text, len, true, out, cap);
}

static COLD int32_t fail_c_args(dgxt_ctx_t *x, const dgx_tcl_command_t *d, dgxt_value_t *out)
{
    return coded(x, fail_made(x, out, make_usage, d, NULL, 0), out, DGXT_EC_WRONGARGS);
}

/* a text v, t, that names no word of the enum w, or several: the error and the code Tcl_GetIndexFromObj gives */
static COLD int32_t fail_enum(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t v, const dgxt_text_t *t, bool ambiguous, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x);
    dgxt_value_t code, items[2] = {dgxt_value_ctext(w->name, (uint32_t)strlen(w->name)), v};
    /* TCL LOOKUP INDEX, then the name of the word and the text */
    if (dgxt_list_new(m, items, 2, &code) != DGXT_OK) return dgxt_fail_nomem(out);
    int32_t c = fail_made(x, out, ambiguous ? make_ambiguous : make_enum, w, t->bytes, t->len);
    dgxt_error_code_value(x, out, DGXT_EC_LOOKUP_INDEX, code);
    dgxt_drop(m, code);
    return c;
}

/* the error of a word of the kind proc that names no procedure: "x" isn't a procedure, as Tcl's info body says */
static COLD int32_t fail_proc(dgxt_ctx_t *x, dgxt_value_t *out, const char *name, size_t len)
{
    int32_t c = dgxt_fail(x, out, "\"", name, len, "\" isn't a procedure");
    dgxt_error_code(x, out, DGXT_EC_PROCEDURE, name, len, false);
    return c;
}

DGXT_STEP uint32_t dgxt_proc_id(const dgxt_module_t *md, uint32_t proc)
{
    return md->number == DGXT_NONE16 ? 0 : ((uint32_t)md->number + 1u) << 16 | proc;
}

DGXT_STEP int32_t dgxt_proc_word(dgxt_ctx_t *x, dgxt_value_t v, uint32_t *id, dgxt_value_t *out)
{
    const dgxt_command_t *c;
    dgxt_text_t           t;
    *id = 0;
    if (v.kind == DGXT_INT) {
        /* a name of the module whose code called the command: of the frame on top at a first entry, of the one under the command's frame after */
        const dgxt_value_t *h = frame_at(x, x->frame);
        if (f_kind(h) == DGXT_FRAME_NATIVE) h = frame_at(x, f_prev(h));
        dgxt_module_t     *mod = f_mod(h);
        const dgxt_unit_t *u   = &mod->unit;
        if (v.i == -1) return DGX_TCL_OK;
        if (v.i < 0 || (uint32_t)v.i >= u->head->nnames ||
            !(u->names[v.i].kind == DGXT_NAME_COMMAND || u->names[v.i].kind == DGXT_NAME_PROC || u->names[v.i].kind == DGXT_NAME_OWN ||
              u->names[v.i].kind == DGXT_NAME_SLOT))
            return fail_text(x, out, "invoke.c: a word of a procedure is spoiled");
        /* a method through the table of the class of the object, which the module has the classes of */
        if (u->names[v.i].kind == DGXT_NAME_SLOT) {
            uint32_t proc;
            int32_t  c = dgxt_build.classes->slot(x, mod, u->names[v.i].sig, &proc, out);
            return c ? c : (*id = dgxt_proc_id(mod, proc)) ? DGX_TCL_OK : fail_text(x, out, "invoke.c: a word of a procedure is spoiled");
        }
        /* a procedure of the module without a name, by its number: a module that has one is one made on the computer, which has a number */
        if (u->names[v.i].kind == DGXT_NAME_OWN) {
            if (!DGXT_OWN_READY(u->links[v.i])) {
                char        num[DGXT_NUM_TEXT_MAX];
                size_t      len;
                const char *label = dgxt_unit_proc_label(u, u->names[v.i].sig, num, &len);
                return fail_proc(x, out, label, len);
            }
            return (*id = dgxt_proc_id(mod, u->names[v.i].sig)) ? DGX_TCL_OK : fail_text(x, out, "invoke.c: a word of a procedure is spoiled");
        }
        t.bytes = dgxt_ustr_bytes(dgxt_unit_str(u, u->names[v.i].name));
        t.len   = dgxt_unit_str(u, u->names[v.i].name)->len;
        /*
         * the procedure a call of the name finds now; a name with a signature is that of a command in C the module calls too,
         * as a text compiled on the chip may name one before any procedure is defined: its link is the command in C, and the
         * name is looked up
         */
        c = u->names[v.i].sig ? dgxt_command_find(x->tcl, t.bytes, t.len) : cmd_link(x->tcl, mod, (uint16_t)v.i);
        if (c && c->kind == DGXT_COMMAND_PROC && (*id = dgxt_proc_id(c->mod, c->proc))) return DGX_TCL_OK;
    } else {
        if (dgxt_text_of(mem_of(x), v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        if (!t.len) return DGX_TCL_OK;
        c = dgxt_command_find(x->tcl, t.bytes, t.len);
        if (c && c->kind == DGXT_COMMAND_PROC && (*id = dgxt_proc_id(c->mod, c->proc))) return DGX_TCL_OK;
    }
    if (!c || c->kind != DGXT_COMMAND_PROC) return fail_proc(x, out, t.bytes, t.len);
    return dgxt_fail(x, out, "procedure \"", t.bytes, t.len, "\" lies in a text compiled for eval or a console, which no word of a procedure names");
}

int32_t dgxt_get_bytes(dgxt_ctx_t *x, dgxt_value_t v, dgxt_bin_t *t, dgxt_value_t *made, dgxt_value_t *out)
{
    size_t   wide;
    uint32_t cp;
    if (dgxt_bytes_of(mem_of(x), v, t, made, &wide, &cp) != DGXT_OK) return dgxt_fail_nomem(out);
    if (wide == SIZE_MAX) return DGX_TCL_OK;
    int32_t c = dgxt_failf(x, out, "expected byte sequence but character %zu was '%c' (U+%06X)", wide, (int)cp, (unsigned)cp);
    DGXT_ERROR_CODE_TEXT(x, out, "TCL VALUE BYTES");
    return c;
}

/* a phrase: its number, which the compiler gave when index is set; the empty text, none; no text made while a script runs is one */
static COLD int32_t convert_phrase(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, bool index, dgxt_value_t *out)
{
    dgxt_text_t t;
    if (index && v->kind == DGXT_INT) return DGX_TCL_OK;
    if (dgxt_text_peek(*v, &t) && !t.len) {
        dgxt_drop(mem_of(x), *v);
        *v = dgxt_value_int(-1);
        return DGX_TCL_OK;
    }
    return dgxt_fail(x, out, "word \"", w->name, strlen(w->name), DGXT_PHRASE_TEXT);
}

/* dgxt_convert() of the words of instances and of phrases: a path to make one at, the instance itself at each call of a path, the options given */
static int32_t convert_instance(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, bool index, dgxt_value_t *out)
{
    if (w->kind == DGX_TCL_NEW) return dgxt_object_path(x, w, v, out);
    if (w->kind == DGX_TCL_SELF) return dgxt_object_self(x, w, v, out);
    if (w->kind == DGX_TCL_PHRASE) return convert_phrase(x, w, v, index, out);
    /* the integer the compiler or the executor made, which a spoiled module may have of another kind */
    return w->kind == DGX_TCL_GIVEN && v->kind == DGXT_INT ? DGX_TCL_OK : fail_text(x, out, "invoke.c: a word given is spoiled");
}

/* the data of bytes holds an array of int32_t, the words left over as integers */
_Static_assert(offsetof(dgxt_bytes_t, data) % sizeof(int32_t) == 0, "the data of bytes is aligned for int32_t");

/*
 * The words left over as integers, {xs args int}: the list in *v becomes
 * bytes that hold them as int32_t, which the adapter reads with
 * dgx_tcl_word_ints(), the empty value for none.
 */
static NOINLINE int32_t convert_ints(dgxt_ctx_t *x, dgxt_value_t *v, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x);
    size_t       n = dgxt_is_list(*v) ? dgxt_list_count(*v) : 0;
    dgxt_value_t r = dgxt_value_empty();
    if (n) {
        dgxt_bytes_t *b = dgxt_bytes_alloc(m, n * sizeof(int32_t));
        if (!b) return dgxt_fail_nomem(out);
        int32_t *a = (int32_t *)(void *)b->data;
        for (size_t i = 0; i < n; i++) {
            int32_t c = dgxt_get_int(x, dgxt_list_item(*v, i), &a[i], out);
            if (c) {
                dgxt_drop(m, dgxt_bytes_done(b));
                return c;
            }
        }
        r = dgxt_bytes_done(b);
    }
    dgxt_drop(m, *v);
    *v = r;
    return DGX_TCL_OK;
}

/*
 * Converts the value of word w of a description, in *v, to what the
 * adapter of its command reads (dgx_tcl.h): a number checked, a text that
 * stays while the command runs, a list read. index: an integer of an enum
 * is the number of its word, as INVOKE_C has it, else the text is read;
 * one of a phrase is its number, else the word is none.
 */
DGXT_STEP NOINLINE int32_t dgxt_convert(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, bool index, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x);
    dgxt_num_t   num;
    dgxt_text_t  t;
    dgxt_error_t err = {0};
    dgxt_value_t r;
    int32_t      c;
    bool         b;
    switch (w->kind) {
    case DGX_TCL_INT:
        if ((c = dgxt_get_int(x, *v, &r.i, out))) return c;
        r = dgxt_value_int(r.i);
        break;
    case DGX_TCL_UINT32:
        if (v->kind == DGXT_INT) return DGX_TCL_OK;
        if (dgxt_text_of(m, *v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        switch (dgxt_num_parse_u32(t.bytes, t.len, &num)) {
        case DGXT_NUM_INT:
            r = dgxt_value_int(num.i);
            break;
        case DGXT_NUM_OVERFLOW:
            return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
        default:
            return fail_word(x, out, "expected integer but got \"", *v, "\"", DGXT_EC_NUMBER);
        }
        break;
    case DGX_TCL_INT64:
        /* the adapter reads any of the three kinds, dgx_tcl_word_int64(), whose call keeps the table in the build */
        if (v->kind == DGXT_INT || DGXT_IS_WIDE(v->kind)) return DGX_TCL_OK;
        if ((c = dgxt_wide_ops.word(x, *v, &r, out))) return c;
        break;
    case DGX_TCL_FLOAT:
        /* a float from C may be NaN, which no word takes */
        if (v->kind == DGXT_FLOAT && v->f == v->f) return DGX_TCL_OK;
        switch (dgxt_num_of(*v, &num)) {
        case DGXT_NUM_INT:
            r = dgxt_value_float((float)num.i);
            break;
        case DGXT_NUM_FLOAT:
            if (num.f != num.f) return fail_num(x, out, DGXT_NUM_ERR_NAN);
            r = dgxt_value_float(num.f);
            break;
        case DGXT_NUM_OVERFLOW:
            if (!DGXT_IS_WIDE(v->kind)) return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
            r = dgxt_value_float((float)dgxt_wide_get(*v));
            break;
        default:
            return fail_word(x, out, "expected floating-point number but got \"", *v, "\"", DGXT_EC_NUMBER);
        }
        break;
    case DGX_TCL_BOOL:
        if ((c = truth(x, *v, &b, out))) return c;
        r = dgxt_value_int(b);
        break;
    case DGX_TCL_ENUM: {
        if (index && v->kind == DGXT_INT) {
            /* the number the compiler found, which a spoiled module may have wrong */
            if (v->i >= 0 && v->i < w->nvalues) return DGX_TCL_OK;
            return fail_text(x, out, "invoke.c: a word of an enum is spoiled");
        }
        if (dgxt_text_of(m, *v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        int i = dgxt_cdesc_enum_find(w, t.bytes, t.len);
        if (i < 0) return fail_enum(x, w, *v, &t, i == -2, out);
        r = dgxt_value_int(i);
        break;
    }
    case DGX_TCL_METHOD:
        /* the number of a name the compiler gave, which the adapter reads (dgx_tcl_word_proc()), however the words are laid out */
        if (v->kind == DGXT_INT) return DGX_TCL_OK;
        /* fall through */
    case DGX_TCL_PROC:
        /* the number of a name INVOKE_C has, which the adapter reads (dgx_tcl_word_proc()); else a text, as of the kind any */
        if (index && v->kind == DGXT_INT) return DGX_TCL_OK;
        /* fall through */
    case DGX_TCL_ANY:
        /* a text that stays while the command runs: a value whose text has no place of its own, a number or what holds one, gets a string */
        if (dgxt_text_stays(*v)) return v->kind != DGXT_BYTES || dgxt_bytes_text(m, v->bytes) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
        if (dgxt_text_of(m, *v, &t) != DGXT_OK || dgxt_str_new(m, t.bytes, t.len, &r) != DGXT_OK) return dgxt_fail_nomem(out);
        break;
    case DGX_TCL_BYTES: {
        /* bytes stay, and so does a text of ASCII that has a place of its own; any other value gets bytes made of its text */
        dgxt_bin_t b;
        if (v->kind == DGXT_BYTES) return DGX_TCL_OK;
        if ((c = dgxt_get_bytes(x, *v, &b, &r, out))) return c;
        if (r.kind == DGXT_NONE) {
            if (dgxt_text_stays(*v)) return DGX_TCL_OK;
            if (dgxt_bytes_new(m, b.data, b.len, &r) != DGXT_OK) return dgxt_fail_nomem(out);
        }
        break;
    }
    case DGX_TCL_LIST:
    case DGX_TCL_ARGS:
    case DGX_TCL_CALLBACK:
        if (dgxt_list_get(m, v, &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
        return w->flags & DGX_TCL_WORD_INTS ? convert_ints(x, v, out) : DGX_TCL_OK;
    case DGX_TCL_BODY:
    case DGX_TCL_EXPR:
        /* the command may keep the code, so its module stays */
        if (v->kind == DGXT_CODE && v->mod->unit.blocks[v->aux16].kind == (w->kind == DGX_TCL_BODY ? DGXT_BLOCK_BODY : DGXT_BLOCK_EXPR)) {
            dgxt_pin(v->mod);
            return DGX_TCL_OK;
        }
        /* a body left out, {body body {}}, runs nothing */
        if ((w->flags & DGX_TCL_WORD_OPTIONAL) && dgxt_text_peek(*v, &t) && !t.len) {
            r = dgxt_value_empty();
            break;
        }
        /* code is compiled where it is written: one that comes from a substitution or a name known only at run time is not */
        return fail_value(x, out, "cannot run \"", *v, true,
                          w->kind == DGX_TCL_BODY ? "\" as a body: a body is compiled where the command is written"
                                                  : "\" as an expression: an expression is compiled where the command is written");
    case DGX_TCL_SCRIPT:
        if (v->kind == DGXT_CODE && v->mod->unit.blocks[v->aux16].kind == DGXT_BLOCK_SCRIPT) {
            dgxt_pin(v->mod);
            return DGX_TCL_OK;
        }
        if ((c = dgxt_script_list(x, *v, &r, out))) return c;
        if (r.kind == DGXT_CODE) dgxt_pin(r.mod);
        break;
    default:
        /* a reference is told apart here, not by a case of its own, which would add a comparison to the switch for the other kinds */
        if (w->kind == DGX_TCL_REF) return dgxt_object_word(x, w, v, out);
        return w->kind >= DGX_TCL_NEW ? convert_instance(x, w, v, index, out) : DGX_TCL_OK;
    }
    dgxt_drop(m, *v);
    *v = r;
    return DGX_TCL_OK;
}

/* the words of a description in their places, those that must be given among them, and args, -1 when it has none */
static uint32_t places(const dgx_tcl_command_t *d, uint8_t *slots, uint32_t *required, int *args)
{
    uint32_t n = 0;
    *required  = 0;
    *args      = -1;
    for (uint32_t i = dgxt_path_optional(d); i < d->nwords; i++) {
        const dgx_tcl_word_t *w = &d->words[i];
        if ((w->flags & DGX_TCL_WORD_OPTION) || dgxt_word_hidden(w)) continue;
        if (w->kind == DGX_TCL_ARGS) *args = (int)i;
        else {
            slots[n++] = (uint8_t)i;
            *required += !(w->flags & DGX_TCL_WORD_OPTIONAL);
        }
    }
    return n;
}

/* the words of a call being laid out, into the cells o, one for each word of the description */
typedef struct
{
    const dgx_tcl_command_t *d;
    dgxt_value_t            *o;
    uint8_t                  slots[DGX_TCL_WORDS_MAX];
    uint32_t                 nplaces, required, npos;
    int                      args;
    int                      pending; /* after -options: the option whose value comes next, or -1 */
    bool                     path;    /* the first word in a place may still be the path that may be left out, word 0 */
} laying_t;

/* wrong # args of the call being laid out: of a subcommand of a class, with the path of its instance, word 0, as its name */
static COLD int32_t fail_laid_args(dgxt_ctx_t *x, const laying_t *l, dgxt_value_t *out)
{
    dgxt_text_t t;
    /*
     * the constructor of a class of objects, called by new, which gave the name of the class for the object, or by
     * create, and a method in C of an object of a class below its class, which only a build that keeps such classes
     * has: in another, an object of a script there comes of a spoiled module, and is named as any word 0 is
     */
    if (l->d->nwords && dgxt_build.objects &&
        ((l->d->words[0].kind == DGX_TCL_NEW && l->d->words[0].cls->ctor == l->d) ||
         (l->d->words[0].kind == DGX_TCL_SELF && dgxt_build.cbase && l->o[0].kind == DGXT_REF && (l->o[0].ref->flags & DGXT_OBJECT_OO))))
        return dgxt_build.objects->usage(x, l->d, l->o[0], out);
    if (!l->d->nwords || l->d->words[0].kind != DGX_TCL_SELF || l->o[0].kind == DGXT_NONE) return fail_c_args(x, l->d, out);
    if (dgxt_text_of(mem_of(x), l->o[0], &t) != DGXT_OK) return dgxt_fail_nomem(out);
    return coded(x, fail_made(x, out, make_usage, l->d, t.bytes, t.len), out, DGXT_EC_WRONGARGS);
}

/* a word in its place, or among args */
static int32_t lay_pos(dgxt_ctx_t *x, laying_t *l, dgxt_value_t v, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    dgxt_text_t  t;
    if (l->path) {
        /* the first word in a place written as a path is, which the compiler could not tell apart: the path */
        l->path = false;
        if (dgxt_text_peek(v, &t) && dgxt_path_like(t.bytes, t.len)) {
            l->o[0] = dgxt_ref(v);
            return DGX_TCL_OK;
        }
    }
    if (l->npos < l->nplaces) {
        l->o[l->slots[l->npos++]] = dgxt_ref(v);
        return DGX_TCL_OK;
    }
    if (l->args < 0) return fail_laid_args(x, l, out);
    if (dgxt_list_append(mem_of(x), &l->o[l->args], v, &err) != DGXT_OK) return dgxt_fail_nomem(out);
    return DGX_TCL_OK;
}

/* a word after -options: the name of an option, or its value */
static COLD int32_t lay_pair(dgxt_ctx_t *x, laying_t *l, dgxt_value_t v, dgxt_value_t *out)
{
    dgxt_text_t t;
    if (l->pending < 0) {
        if (dgxt_text_of(mem_of(x), v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
        l->pending = dgxt_cdesc_option_find(l->d, t.bytes, t.len);
        if (l->pending >= 0) return DGX_TCL_OK;
        int32_t c = fail_made(x, out, make_option, l->d, t.bytes, t.len);
        dgxt_error_code(x, out, DGXT_EC_OPTION, t.bytes, t.len, false);
        return c;
    }
    dgxt_drop(mem_of(x), l->o[l->pending]);
    l->o[l->pending] = dgxt_ref(v);
    l->pending       = -1;
    return DGX_TCL_OK;
}

/* whether a description has options or flags */
static bool has_option(const dgx_tcl_command_t *d)
{
    for (uint32_t i = 0; i < d->nwords; i++)
        if (d->words[i].flags & DGX_TCL_WORD_OPTION) return true;
    return false;
}

/*
 * A word of a call of an instance by its path: an option of the
 * subcommand, a flag, the value of the option before it, or a word in its
 * place. The call is made when the script runs, so the compiler could not
 * tell its words apart: options are told here, as Tk tells them.
 */
static COLD int32_t lay_in_place(dgxt_ctx_t *x, laying_t *l, dgxt_value_t v, dgxt_value_t *out)
{
    dgxt_text_t t;
    if (l->pending >= 0) {
        dgxt_drop(mem_of(x), l->o[l->pending]);
        l->o[l->pending] = dgxt_ref(v);
        l->pending       = -1;
        return DGX_TCL_OK;
    }
    bool text = dgxt_text_peek(v, &t);
    int  k    = text ? dgxt_cdesc_option_find(l->d, t.bytes, t.len) : -1;
    /* a word written as an option the subcommand has not, where no word in its place could be: bad option, as Tk says */
    if (k < 0 && text && t.len > 1 && t.bytes[0] == '-' && l->npos >= l->nplaces && l->args < 0 && has_option(l->d)) {
        int32_t c = fail_made(x, out, make_option, l->d, t.bytes, t.len);
        dgxt_error_code(x, out, DGXT_EC_OPTION, t.bytes, t.len, false);
        return c;
    }
    if (k < 0) return lay_pos(x, l, v, out);
    if (l->d->words[k].flags & DGX_TCL_WORD_FLAG) {
        dgxt_drop(mem_of(x), l->o[k]);
        l->o[k] = dgxt_value_int(1);
    } else l->pending = k;
    return DGX_TCL_OK;
}

/* the words of a list, each as a word in its place or after -options */
static int32_t lay_list(dgxt_ctx_t *x, laying_t *l, dgxt_value_t *v, bool pairs, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    int32_t      c   = DGX_TCL_OK;
    if (dgxt_list_get(mem_of(x), v, &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
    for (size_t i = 0, n = dgxt_list_count(*v); !c && i < n; i++)
        c = pairs ? lay_pair(x, l, dgxt_list_item(*v, i), out) : lay_pos(x, l, dgxt_list_item(*v, i), out);
    return c;
}

/* the options and flags of a description the call gave, laid out in o: bit i for the i-th of them, for a word of the kind given */
static COLD dgxt_value_t given_of(const dgx_tcl_command_t *d, const dgxt_value_t *o)
{
    uint32_t mask = 0, bit = 0;
    for (uint32_t i = 0; i < d->nwords && bit < 32; i++)
        if (d->words[i].flags & DGX_TCL_WORD_OPTION) mask |= (uint32_t)(o[i].kind != DGXT_NONE) << bit++;
    return dgxt_value_int((int32_t)mask);
}

dgxt_value_t dgxt_word_default(const dgx_tcl_word_t *w)
{
    if (w->def) return dgxt_value_ctext(w->def, (uint32_t)strlen(w->def));
    if (w->kind == DGX_TCL_FLOAT) return dgxt_value_float(0.0f);
    if (w->kind == DGX_TCL_INT || w->kind == DGX_TCL_UINT32 || w->kind == DGX_TCL_BOOL || w->kind == DGX_TCL_INT64)
        return dgxt_value_int(0);
    if (w->kind == DGX_TCL_ENUM) return dgxt_value_ctext(w->values, (uint32_t)strlen(w->values));
    return dgxt_value_empty();
}

/*
 * Lays out the n words from cell first by the description of command f,
 * converts them and calls it, its result to go to cell result. shape tells
 * each word apart (DGXT_CWORD_*), as INVOKE_C_X gives it; without it each
 * is a word in its place, but for those after a word -options, which
 * alternate. self, unless it is NULL, is word 0, the instance of a
 * subcommand of a class called by its path, or the name of an object a
 * constructor makes, the first of the words given: the options of either
 * are told among the words as they come. The words laid out are made
 * above the stack, then take the place of those given.
 */
static NOINLINE int32_t call_laid_out(dgxt_ctx_t *x, const dgxt_native_t *f, uint32_t first, uint32_t n, uint32_t result, const uint8_t *shape,
                                      const dgxt_value_t *self, dgxt_value_t *out)
{
    const dgx_tcl_command_t *d    = f->desc;
    uint32_t                 base = x->sp, nw = d->nwords;
    int32_t                  c     = DGX_TCL_OK;
    bool                     pairs = false;
    if ((uint64_t)base + nw + DGXT_NATIVE_CELLS > x->ncells) return fail_deep(x, out);
    laying_t l = {.d = d, .o = &x->cells[base], .pending = -1, .path = dgxt_path_optional(d)};
    l.nplaces  = places(d, l.slots, &l.required, &l.args);
    for (uint32_t i = 0; i < nw; i++)
        l.o[i] = i == (uint32_t)l.args ? dgxt_value_empty() : dgxt_value_none();
    if (self && nw && d->words[0].kind == DGX_TCL_SELF) l.o[0] = dgxt_ref(*self);
    /* the stack covers them, for an exception to drop them */
    x->sp = base + nw;
    for (uint32_t i = 0; !c && i < n; i++) {
        dgxt_value_t *v   = &x->cells[first + i];
        uint8_t       tag = shape ? shape[i] : pairs ? DGXT_CWORD_PAIR : DGXT_CWORD_POS;
        dgxt_text_t   t;
        switch (tag) {
        case DGXT_CWORD_POS:
            if (self && l.pending >= 0) {
                c = lay_in_place(x, &l, *v, out);
                break;
            }
            if (!shape && dgxt_text_peek(*v, &t) && t.len == 8 && !memcmp(t.bytes, "-options", 8)) {
                pairs = true;
                break;
            }
            c = self ? lay_in_place(x, &l, *v, out) : lay_pos(x, &l, *v, out);
            break;
        case DGXT_CWORD_POS_LIST:
        case DGXT_CWORD_PAIR_LIST:
            c = lay_list(x, &l, v, tag == DGXT_CWORD_PAIR_LIST, out);
            break;
        case DGXT_CWORD_PAIR:
            c = lay_pair(x, &l, *v, out);
            break;
        default:
            /* an option written as it is, or word 0: the path of the instance called, or the path that may be left out */
            if (tag - DGXT_CWORD_OPTION >= nw || !((d->words[tag - DGXT_CWORD_OPTION].flags & DGX_TCL_WORD_OPTION) ||
                                                   (tag == DGXT_CWORD_OPTION && (d->words[0].kind == DGX_TCL_SELF || l.path)))) {
                c = fail_text(x, out, "invoke.c.x: its words are spoiled");
                break;
            }
            if (tag == DGXT_CWORD_OPTION) l.path = false;
            dgxt_drop(mem_of(x), l.o[tag - DGXT_CWORD_OPTION]);
            l.o[tag - DGXT_CWORD_OPTION] = dgxt_ref(*v);
            break;
        }
    }
    if (c) return c;
    if (l.pending >= 0)
        return coded(x, dgxt_fail(x, out, "value for \"-", d->words[l.pending].name, strlen(d->words[l.pending].name), "\" missing"), out,
                     DGXT_EC_ARG_MISSING);
    if (l.npos < l.required) return fail_laid_args(x, &l, out);
    for (uint32_t i = 0; i < nw; i++) {
        const dgx_tcl_word_t *w = &d->words[i];
        /* the options given, before their defaults fill the others */
        if (w->kind == DGX_TCL_GIVEN) {
            dgxt_drop(mem_of(x), l.o[i]);
            l.o[i] = given_of(d, l.o);
        }
    }
    for (uint32_t i = 0; i < nw; i++) {
        const dgx_tcl_word_t *w = &d->words[i];
        if (l.o[i].kind == DGXT_NONE) l.o[i] = dgxt_word_default(w);
        /* a phrase in a call of INVOKE_C_X is the number the compiler gave: such a call has no {*} and no -options */
        if ((c = dgxt_convert(x, w, &l.o[i], shape && w->kind == DGX_TCL_PHRASE, out))) return c;
    }
    /* the words given go, those laid out take their place */
    drop_cells(x, first, first + n);
    memmove(&x->cells[first], l.o, nw * sizeof *l.o);
    x->sp = first + nw;
    return call_native(x, f, first, nw, result, out);
}

/* ---- Commands in C by name ---- */

/*
 * The command in C of a name and a subcommand, sub NULL for one without:
 * its description and the ctx of its set in *f; false when there is none.
 */
static bool c_exact(const dgx_tcl_t *tcl, const char *name, size_t len, const char *sub, size_t sublen, dgxt_native_t *f)
{
    uint32_t first, n;
    for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
        for (n = set_range(s, name, len, &first); n--; first++) {
            const dgx_tcl_command_t *d = set_command(s, first);
            if (sub ? d->sub && !text_order(sub, sublen, d->sub) : !d->sub) {
                *f = (dgxt_native_t){d, s->ctx};
                return true;
            }
        }
    return false;
}

/* a subcommand put among those of the error in the order of their names; one of a group takes a place for the whole group */
static COLD void sub_told(const dgxt_sub_match_t *m, const char *sub, const char **subs, uint32_t *count)
{
    size_t      len, tlen;
    const char *word = dgxt_cdesc_sub_word(m, sub, &len);
    for (uint32_t i = 0; i < *count; i++) {
        const char *told = dgxt_cdesc_sub_word(m, subs[i], &tlen);
        if (tlen == len && !memcmp(told, word, len)) return;
    }
    if (*count == DGX_TCL_WORDS_MAX) return;
    uint32_t at = (*count)++;
    for (; at && strcmp(subs[at - 1], sub) > 0; at--)
        subs[at] = subs[at - 1];
    subs[at] = sub;
}

/*
 * The subcommand of a command in C of a name, from any set, that the text
 * of m names in its group: the whole word, or any unambiguous prefix. false
 * when none does, then with the subcommands of the group in the order of
 * their names in subs, at most DGX_TCL_WORDS_MAX of them, and their count
 * in *count.
 */
static COLD bool c_sub(const dgx_tcl_t *tcl, const char *name, size_t len, dgxt_sub_match_t *m, dgxt_native_t *f, const char **subs, uint32_t *count)
{
    uint32_t first, n;
    size_t   wlen;
    /* the first pass looks for it, the second, after none was found, gathers the subcommands for the error */
    for (int pass = 0; pass < 2; pass++) {
        *count = 0;
        for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
            for (n = set_range(s, name, len, &first); n--; first++) {
                const dgx_tcl_command_t *d = set_command(s, first);
                if (!d->sub || !dgxt_cdesc_sub_word(m, d->sub, &wlen)) continue;
                if (pass) sub_told(m, d->sub, subs, count);
                if (!pass && dgxt_cdesc_sub_try(m, d)) *f = (dgxt_native_t){d, s->ctx};
            }
        if (m->matches == 1) return true;
    }
    return false;
}

/*
 * a command in C with subcommands called by a name, its first word the subcommand, or the group and then the
 * subcommand: the n words from cell words, its result to go to cell result
 */
static COLD int32_t call_group(dgxt_ctx_t *x, uint32_t words, uint32_t n, uint32_t result, const char *name, size_t len, dgxt_value_t *out)
{
    dgxt_text_t      t;
    dgxt_native_t    f;
    dgxt_sub_match_t m = {.group = "", .skip = 0};
    const char      *subs[DGX_TCL_WORDS_MAX];
    uint32_t         count;
    for (;; words++, n--) {
        if (!n)
            return coded(x, dgxt_failf(x, out, "wrong # args: should be \"%.*s %.*ssubcommand ?arg ...?\"", (int)len, name, (int)m.skip, m.group), out,
                         DGXT_EC_WRONGARGS);
        if (dgxt_text_of(mem_of(x), x->cells[words], &t) != DGXT_OK) return dgxt_fail_nomem(out);
        m = (dgxt_sub_match_t){.text = t.bytes, .len = t.len, .group = m.group, .skip = m.skip};
        if (!c_sub(x->tcl, name, len, &m, &f, subs, &count)) break;
        m.group = f.desc->sub;
        if (!(m.skip = dgxt_cdesc_sub_group(m.group, m.skip))) return call_laid_out(x, &f, words + 1, n - 1, result, NULL, NULL, out);
    }
    size_t      size = dgxt_cdesc_sub_error(subs, count, m.skip, t.bytes, t.len, NULL, 0);
    dgxt_str_t *s    = size < SIZE_MAX / 2 ? dgxt_str_alloc(mem_of(x), size) : NULL;
    if (!s) return dgxt_fail_nomem(out);
    dgxt_cdesc_sub_error(subs, count, m.skip, t.bytes, t.len, s->bytes, size + 1);
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    dgxt_error_code(x, out, DGXT_EC_SUBCOMMAND, t.bytes, t.len, false);
    return DGX_TCL_ERROR;
}

/* the ctx of the set of a class */
static void *class_ctx(const dgx_tcl_t *tcl, const dgx_tcl_class_t *cls)
{
    for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
        for (uint32_t i = 0; i < s->nclasses; i++)
            if (s->classes[i] == cls) return s->ctx;
    return NULL;
}

const dgx_tcl_class_t *dgxt_class_find(const dgx_tcl_t *tcl, const char *name, size_t len, void **ctx)
{
    for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
        for (uint32_t i = 0; i < s->nclasses; i++)
            if (!text_order(name, len, s->classes[i]->name)) {
                if (ctx) *ctx = s->ctx;
                return s->classes[i];
            }
    return NULL;
}

/*
 * An instance called by its path: its first word names the subcommand of
 * its class, the whole name or any unambiguous prefix, as Tk takes the
 * subcommand of a widget; the instance is word 0 of the subcommand. The
 * error invalid command name when no instance has the path.
 */
static COLD int32_t call_instance(dgxt_ctx_t *x, uint32_t words, uint32_t n, uint32_t result, const char *name, size_t len, dgxt_value_t *out)
{
    dgxt_object_t *o = dgxt_instance_find(x->tcl, name, len);
    dgxt_text_t    t;
    bool           ambiguous;
    if (!o) return fail_command(x, out, name, len);
    if (!n) return coded(x, dgxt_fail(x, out, "wrong # args: should be \"", name, len, " subcommand ?arg ...?\""), out, DGXT_EC_WRONGARGS);
    if (dgxt_text_of(mem_of(x), x->cells[words], &t) != DGXT_OK) return dgxt_fail_nomem(out);
    const dgx_tcl_command_t *d = dgxt_cdesc_class_sub(o->cls, t.bytes, t.len, &ambiguous);
    if (d) {
        dgxt_native_t      f    = {d, class_ctx(x->tcl, o->cls)};
        const dgxt_value_t self = {.kind = DGXT_REF, .ref = o};
        return call_laid_out(x, &f, words + 1, n - 1, result, NULL, &self, out);
    }
    size_t      size = dgxt_cdesc_class_sub_error(o->cls, t.bytes, t.len, NULL, 0);
    dgxt_str_t *s    = size < SIZE_MAX / 2 ? dgxt_str_alloc(mem_of(x), size) : NULL;
    if (!s) return dgxt_fail_nomem(out);
    dgxt_cdesc_class_sub_error(o->cls, t.bytes, t.len, s->bytes, size + 1);
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    dgxt_error_code(x, out, DGXT_EC_SUBCOMMAND, t.bytes, t.len, false);
    return DGX_TCL_ERROR;
}

/* ---- Objects ---- */

/*
 * The objects the scripts make: of a class in C with a constructor, which
 * call_laid_out() calls by the description of its method, and of a class
 * of a module (DGXT_CLASS_OBJECTS), whose methods are procedures that take
 * the object first; each a reference with a name, a command of its own,
 * which a call by the name, or by the reference itself, reaches when it
 * runs, as TclOO calls an object. A class of objects is a command too, by
 * its name, which makes them by new and create. A build keeps these only
 * when a module of it makes objects (dgxt_object_ops, dgx_tcl_build.h).
 */

bool dgxt_ooclass_named(const dgx_tcl_t *tcl, const char *name, size_t len, dgxt_module_t **mod, uint32_t *cls)
{
    for (dgxt_module_t *md = tcl->modules; md; md = md->next)
        for (uint32_t i = 0; i < md->unit.head->nclasses; i++) {
            const dgxt_class_t *k = &md->unit.classes[i];
            if (k->name == DGXT_NONE16) continue;
            const dgxt_ustr_t *s = dgxt_unit_str(&md->unit, k->name);
            if (s->len != len || memcmp(dgxt_ustr_bytes(s), name, len)) continue;
            if (mod) *mod = md, *cls = i;
            return true;
        }
    return false;
}

/* wrong # args: should be "name sub" with what follows, its code */
static COLD int32_t object_usage(dgxt_ctx_t *x, const char *name, size_t len, const char *rest, dgxt_value_t *out)
{
    return coded(x, dgxt_fail(x, out, "wrong # args: should be \"", name, len, rest), out, DGXT_EC_WRONGARGS);
}

/* unknown method "x": must be ..., of the names given, its code */
static COLD int32_t unknown_method(dgxt_ctx_t *x, const char *const *names, uint32_t count, const dgxt_text_t *t, dgxt_value_t *out)
{
    size_t      size = dgxt_cdesc_method_error(names, count, t->bytes, t->len, NULL, 0);
    dgxt_str_t *s    = size < SIZE_MAX / 2 ? dgxt_str_alloc(mem_of(x), size) : NULL;
    if (!s) return dgxt_fail_nomem(out);
    dgxt_cdesc_method_error(names, count, t->bytes, t->len, s->bytes, size + 1);
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    dgxt_error_code(x, out, DGXT_EC_METHOD, t->bytes, t->len, false);
    return DGX_TCL_ERROR;
}

/*
 * the method of an object of a class of a module that has no method of the name, or exports none: the names of those it
 * exports, destroy, and those of the class in C above its class, cc, that no place names
 */
static COLD int32_t oo_unknown(dgxt_ctx_t *x, const dgxt_unit_t *u, const dgxt_class_t *k, const dgx_tcl_class_t *cc, const dgxt_text_t *t,
                               dgxt_value_t *out)
{
    dgxt_mem_t     *m     = mem_of(x);
    const uint16_t *names = dgxt_class_names(u, k), *slots = dgxt_class_slots(u, k);
    size_t          room = (size_t)k->nslots + 1 + (cc ? cc->count : 0);
    const char    **all  = dgxt_alloc(m, room * sizeof *all);
    uint32_t        n    = 0;
    if (!all) return dgxt_fail_nomem(out);
    for (uint32_t i = 0; i < room; i++) {
        if (i < k->nslots && (slots[i] == DGXT_NONE16 || !dgxt_class_exports(u, k, i))) continue;
        const char *name = i < k->nslots ? dgxt_ustr_bytes(dgxt_unit_str(u, names[i])) : i == k->nslots ? "destroy" : cc->subs[i - k->nslots - 1].sub;
        bool        seen = false;
        /* a method in C a place names is told by the place */
        for (uint32_t j = 0; i > k->nslots && j < k->nslots && !seen; j++)
            seen = !strcmp(dgxt_ustr_bytes(dgxt_unit_str(u, names[j])), name);
        if (seen) continue;
        uint32_t at = n++;
        for (; at && strcmp(all[at - 1], name) > 0; at--)
            all[at] = all[at - 1];
        all[at] = name;
    }
    int32_t c = unknown_method(x, all, n, t, out);
    dgxt_free(m, all, room * sizeof *all);
    return c;
}

/* whether procedure proc of u takes n words, its object among them */
static bool proc_fits(const dgxt_unit_t *u, uint32_t proc, uint32_t n)
{
    const dgxt_block_t *p     = dgxt_unit_proc(u, proc);
    const uint16_t     *def   = dgxt_block_defaults(u, p);
    bool                args  = p->flags & DGXT_PROC_ARGS;
    uint32_t            fixed = args ? p->nparams - 1u : p->nparams;
    if (n > fixed && !args) return false;
    for (uint32_t i = n; i < fixed; i++)
        if (def[i] == DGXT_NONE16) return false;
    return true;
}

/* whether object o is no command: destroyed, or destroyed again while its destructor runs, which keeps its variables */
static bool object_gone(const dgxt_object_t *o)
{
    return (o->flags & DGXT_OBJECT_DEAD) || ((o->flags & DGXT_OBJECT_DYING) && !dgxt_object_listed(o));
}

/* dgxt_object_ops_t::gone */
static COLD int32_t gone_call(dgxt_ctx_t *x, const dgxt_unit_t *u, uint32_t proc, uint8_t kind, dgxt_object_t *self, dgxt_value_t *out)
{
    if (!self_proc(u, proc) || !object_gone(self)) return DGX_TCL_OK;
    if (kind != DGXT_NAME_NEXT) return fail_command(x, out, "my", 2);
    const dgxt_class_t *k = &u->classes[DGXT_METHOD_CLASS(dgxt_unit_proc(u, proc)->parent)];
    return dgxt_failf(x, out, "%s",
                      proc == k->ctor   ? "no next constructor implementation"
                      : proc == k->dtor ? "no next destructor implementation"
                                        : "no next method implementation");
}

/* the object o in cell at, in place of the word there, for the method it is the first word of */
static void put_self(dgxt_ctx_t *x, uint32_t at, dgxt_object_t *o)
{
    dgxt_drop(mem_of(x), x->cells[at]);
    o->refs++;
    x->cells[at] = (dgxt_value_t){.kind = DGXT_REF, .ref = o};
}

/* the frame on top gets a record of an object, kind DGXT_LATE_MAKE or DGXT_LATE_KILL, which holds it */
static void late_put(dgxt_ctx_t *x, dgxt_late_t *l, dgxt_object_t *o)
{
    dgxt_value_t *h = frame_at(x, x->frame);
    o->refs++;
    l->value  = (dgxt_value_t){.kind = DGXT_REF, .ref = o};
    l->next   = h[2].late;
    h[2].late = l;
}

/* the call ends at once with the empty result, as a command that ended does */
static int32_t object_done(dgxt_ctx_t *x, uint32_t result, dgxt_value_t v)
{
    drop_cells(x, result, x->sp);
    x->cells[result] = v;
    x->sp            = result + 1;
    return DGX_TCL_OK;
}

/*
 * destroy of object o, the word at words, its result to go to cell result:
 * an object of a class of a module with a destructor calls it, whose frame
 * destroys the object however it ends; any other object goes at once. One
 * whose destructor runs is no command from then on, as in TclOO, but keeps
 * its variables till its destructor ends.
 */
static int32_t object_destroy(dgxt_ctx_t *x, dgxt_object_t *o, uint32_t words, uint32_t result, uint8_t how, dgxt_value_t *out)
{
    dgxt_oo_t *oo   = o->flags & DGXT_OBJECT_OO ? dgxt_oo_of(o) : NULL;
    uint16_t   dtor = oo ? oo->mod->unit.classes[oo->cls].dtor : DGXT_NONE16;
    if (o->flags & DGXT_OBJECT_DYING) {
        dgxt_object_unname(o);
        return object_done(x, result, dgxt_value_empty());
    }
    if (dtor == DGXT_NONE16) {
        dgxt_object_kill(o);
        return object_done(x, result, dgxt_value_empty());
    }
    dgxt_late_t *l = late_new(mem_of(x), DGXT_LATE_KILL, "", 0);
    if (!l) return dgxt_fail_nomem(out);
    put_self(x, words, o);
    int32_t c = call_proc_at(x, oo->mod, dtor, words, 1, result, NULL, 0, how, out);
    if (c) {
        late_free(mem_of(x), l);
        return c;
    }
    o->flags |= DGXT_OBJECT_DYING;
    late_put(x, l, o);
    return DGX_TCL_OK;
}

/*
 * Makes an object of class cls of mod and calls its constructor, which
 * takes the object in cell self and the n words after it, the result to
 * go to cell result: with create, the name of the object is the word in
 * cell self, which the object takes the place of, else new gives it one.
 * The frame of the constructor makes the object its result when it ends
 * normally, and destroys it when it ends with an exception; a class with
 * no constructor takes no words, and the object is the result at once.
 */
static int32_t oo_make(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t cls, bool create, uint32_t self, uint32_t n, uint32_t result, uint8_t how,
                       dgxt_value_t *out)
{
    dgxt_mem_t         *m     = mem_of(x);
    const dgxt_unit_t  *u     = &mod->unit;
    const dgxt_class_t *k     = &u->classes[cls];
    const dgxt_ustr_t  *kname = dgxt_unit_str(u, k->name);
    dgxt_text_t         t;
    memset(&t, 0, sizeof t);
    dgxt_object_t *o;
    if (create && dgxt_text_of(m, x->cells[self], &t) != DGXT_OK) return dgxt_fail_nomem(out);
    const char *why = create ? dgxt_object_bad_name(t.bytes, t.len) : NULL;
    if (why || (create && dgxt_object_taken(x->tcl, t.bytes, t.len))) return dgxt_object_bad(x, &t, why, out);
    /* a class below a class in C, whose objects hold one in C, which the constructor in C makes, at once when the family has no other */
    const dgx_tcl_class_t *cc = dgxt_build.cbase ? dgxt_build.cbase->cclass(mod, cls) : NULL;
    /* the words fit the constructor, which takes the object first */
    if (k->ctor == DGXT_NONE16 ? n != 0 && !cc : !proc_fits(u, k->ctor, n + 1)) {
        if (k->ctor == DGXT_NONE16) return object_usage(x, dgxt_ustr_bytes(kname), kname->len, create ? " create objectName\"" : " new\"", out);
        return wrong_args_as(x, mod, k->ctor, dgxt_ustr_bytes(kname), kname->len, create ? "create objectName" : "new", create ? 17 : 3, out);
    }
    dgxt_late_t *l = k->ctor == DGXT_NONE16 ? NULL : late_new(m, DGXT_LATE_MAKE, "", 0);
    if (k->ctor != DGXT_NONE16 && !l) return dgxt_fail_nomem(out);
    switch (dgxt_oo_new(x->tcl, mod, cls, t.bytes, t.len, cc, &o)) {
    case DGXT_OBJECT_OK:
        break;
    case DGXT_OBJECT_TAKEN:
        if (l) late_free(m, l);
        return dgxt_object_bad(x, &t, NULL, out);
    default:
        if (l) late_free(m, l);
        return dgxt_fail_nomem(out);
    }
    dgxt_value_t ref = {.kind = DGXT_REF, .ref = o};
    if (!l && !cc) return object_done(x, result, ref);
    dgxt_drop(m, x->cells[self]);
    x->cells[self] = ref;
    if (!l) return dgxt_build.cbase->make(x, o, self, n, result, out);
    int32_t c = call_proc_at(x, mod, k->ctor, self, n + 1, result, NULL, 0, how, out);
    if (c) {
        late_free(m, l);
        dgxt_object_kill(o);
        return c;
    }
    late_put(x, l, o);
    return DGX_TCL_OK;
}

/* the error of a method given words it does not take, called by name, NULL for the text of the object */
static COLD int32_t oo_wrong_args(dgxt_ctx_t *x, dgxt_object_t *o, const dgxt_text_t *name, uint32_t proc, const dgxt_text_t *t, dgxt_value_t *out)
{
    dgxt_text_t own;
    if (!name && dgxt_text_of(mem_of(x), o->text, &own) != DGXT_OK) return dgxt_fail_nomem(out);
    if (!name) name = &own;
    return wrong_args_as(x, dgxt_oo_of(o)->mod, proc, name->bytes, name->len, t->bytes, t->len, out);
}

/*
 * a method of an object of a class of a module, by its name t, the words from cell words its name and those after it;
 * any: one it does not export too, as my calls it
 */
static int32_t oo_method(dgxt_ctx_t *x, dgxt_object_t *o, const dgxt_text_t *name, const dgxt_text_t *t, uint32_t words, uint32_t n, uint32_t result,
                         uint8_t how, bool any, dgxt_value_t *out)
{
    dgxt_oo_t          *oo    = dgxt_oo_of(o);
    const dgxt_unit_t  *u     = &oo->mod->unit;
    const dgxt_class_t *k     = &u->classes[oo->cls];
    const uint16_t     *names = dgxt_class_names(u, k), *slots = dgxt_class_slots(u, k);
    uint32_t            proc  = UINT32_MAX;
    bool                named = false;
    /* the name as a string of a module, which a name written in the module of the class is, the very string of its table */
    const dgxt_ustr_t *lit = x->cells[words].kind == DGXT_USTR ? x->cells[words].ustr : NULL;
    /* a method C calls, the command a context of dgx_tcl_method_start() runs, is exported or not, as my calls it */
    any = any || (x->origin == DGXT_ORIGIN_METHOD && !x->frame);
    for (uint32_t i = 0; i < k->nslots && !named; i++) {
        const dgxt_ustr_t *s = dgxt_unit_str(u, names[i]);
        /* the same string, or the same text, told apart by its length and its first byte before the rest */
        if (s != lit && (s->len != t->len || (t->len && (dgxt_ustr_bytes(s)[0] != t->bytes[0] || memcmp(dgxt_ustr_bytes(s), t->bytes, t->len)))))
            continue;
        if (slots[i] != DGXT_NONE16 && (any || dgxt_class_exports(u, k, i))) proc = slots[i];
        named = true;
    }
    /* a method in C of the class above the family: in a place of its name, or of a name no class of the family defines */
    if (o->cls && ((proc != UINT32_MAX && (proc & DGXT_SLOT_C)) || !named)) {
        int32_t c = dgxt_build.cbase->method(x, o, t->bytes, t->len, words, n, result, out);
        if (c != DGXT_NO_OBJECT) return c;
    }
    if (proc == UINT32_MAX || (proc & DGXT_SLOT_C)) return oo_unknown(x, u, k, o->cls, t, out);
    if (!proc_fits(u, proc, n)) return oo_wrong_args(x, o, name, proc, t, out);
    /* the object in place of the name of the method */
    put_self(x, words, o);
    return call_proc_at(x, oo->mod, proc, words, n, result, NULL, 0, how, out);
}

/* the error of a method t that a class in C has not, which names its methods and destroy */
static COLD int32_t unknown_c_method(dgxt_ctx_t *x, const dgx_tcl_class_t *cls, const dgxt_text_t *t, dgxt_value_t *out)
{
    const char *all[DGX_TCL_WORDS_MAX + 1];
    uint32_t    count   = 0;
    bool        destroy = false;
    for (uint32_t i = 0; i < cls->count && count < DGX_TCL_WORDS_MAX; i++) {
        if (!destroy && strcmp(cls->subs[i].sub, "destroy") > 0) all[count++] = "destroy", destroy = true;
        all[count++] = cls->subs[i].sub;
    }
    if (!destroy) all[count++] = "destroy";
    return unknown_method(x, all, count, t, out);
}

/* the errors of a call of object o that name it: no such command, or the usage after its name */
static COLD int32_t object_named_error(dgxt_ctx_t *x, dgxt_object_t *o, const char *usage, dgxt_value_t *out)
{
    dgxt_text_t name;
    if (dgxt_text_of(mem_of(x), o->text, &name) != DGXT_OK) return dgxt_fail_nomem(out);
    return usage ? object_usage(x, name.bytes, name.len, usage, out) : fail_command(x, out, name.bytes, name.len);
}

/* a call of object o: the n words from cell words, the method first, its result to go to cell result */
static int32_t object_call_ref(dgxt_ctx_t *x, dgxt_object_t *o, uint32_t words, uint32_t n, uint32_t result, uint8_t how, dgxt_value_t *out)
{
    dgxt_text_t t;
    /* the method C called on an object destroyed before it ran is dropped, as a message for one is */
    if ((o->flags & DGXT_OBJECT_DEAD) && x->origin == DGXT_ORIGIN_METHOD && !x->frame) return object_done(x, result, dgxt_value_empty());
    if (object_gone(o)) return object_named_error(x, o, NULL, out);
    if (!n) return object_named_error(x, o, " method ?arg ...?\"", out);
    if (dgxt_text_of(mem_of(x), x->cells[words], &t) != DGXT_OK) return dgxt_fail_nomem(out);
    if (t.len == 7 && !memcmp(t.bytes, "destroy", 7)) {
        if (n > 1) return object_named_error(x, o, " destroy\"", out);
        return object_destroy(x, o, words, result, how, out);
    }
    if (o->flags & DGXT_OBJECT_OO) return oo_method(x, o, NULL, &t, words, n, result, how, false, out);
    const dgx_tcl_command_t *d = dgxt_cdesc_class_method(o->cls, t.bytes, t.len);
    if (!d) return unknown_c_method(x, o->cls, &t, out);
    dgxt_native_t      f    = {d, class_ctx(x->tcl, o->cls)};
    const dgxt_value_t self = {.kind = DGXT_REF, .ref = o};
    return call_laid_out(x, &f, words + 1, n - 1, result, NULL, &self, out);
}

/* the frame of the method whose code runs, the object its local 0 is, and the class of the object: false when it is no object of mod */
static bool self_of(dgxt_ctx_t *x, const dgxt_module_t *mod, const dgxt_value_t *h, dgxt_object_t **o)
{
    dgxt_value_t v = x->cells[f_locals(h)];
    if (v.kind != DGXT_REF || v.ref->tcl != x->tcl || !(v.ref->flags & DGXT_OBJECT_OO)) return false;
    *o = v.ref;
    return dgxt_oo_of(*o)->mod == mod || ((*o)->flags & DGXT_OBJECT_DEAD);
}

#if DGXT_COMPILER
/*
 * my, next and self called by their names, as a text compiled while the
 * scripts run calls them, in a method, a constructor or a destructor of a
 * class of objects: the n words from cell words, those after the name, the
 * result to go to cell result, which holds the name or the first word.
 * What the code the text runs in is of and what next calls from it are
 * found in the tables of its class, as the compiler finds them for the
 * code of the module. DGXT_NO_OBJECT for code of no such method, where
 * none of them is a command; a script of uplevel there is an error, as in
 * the code of the module.
 */
static COLD NOINLINE int32_t oo_helper(dgxt_ctx_t *x, uint32_t words, uint32_t n, uint32_t result, const char *name, size_t len, uint8_t how,
                                       dgxt_value_t *out)
{
    dgxt_mem_t         *m  = mem_of(x);
    uint32_t            f  = x->frame;
    bool                up = false;
    const dgxt_value_t *h;
    /* the frame whose variables the code uses, through the bodies commands run, as var_frame() finds it */
    for (;;) {
        h = frame_at(x, f);
        if (h[1].aux8 < BODY_PLAIN) break;
        up = up || h[1].aux8 != BODY_PLAIN;
        f  = h[1].aux8 == BODY_PLAIN ? f_prev(frame_at(x, f_prev(h))) : f_locals(h);
    }
    if (f_kind(h) != DGXT_FRAME_PROC || !self_block(&f_mod(h)->unit, &f_mod(h)->unit.blocks[f_block(h)]) || x->cells[f_locals(h)].kind != DGXT_REF)
        return DGXT_NO_OBJECT;
    if (up) return dgxt_fail(x, out, "", name, len, " stands in a method of a class whose objects a script makes, not in a script of uplevel there");
    dgxt_module_t      *mod = f_mod(h);
    const dgxt_unit_t  *u   = &mod->unit;
    dgxt_object_t      *o;
    uint32_t            cls = DGXT_METHOD_CLASS(u->blocks[f_block(h)].parent), proc = 0, place = UINT32_MAX, to = DGXT_NONE16;
    /*
     * a method that a spoiled module called by its number with another value first runs for no object of its class, as
     * OBJVAR tells: my and next would take a record of another kind, or one of another family, for the object
     */
    if (!self_of(x, mod, h, &o)) return dgxt_fail(x, out, "", name, len, ": no object runs the method");
    bool below = o->flags & DGXT_OBJECT_DEAD;
    for (uint32_t c = dgxt_oo_of(o)->cls; !below && c < u->head->nclasses; c = dgxt_class_base(u, c))
        below = c == cls;
    if (!below) return dgxt_fail(x, out, "", name, len, ": the object is of no class of the method");
    const dgxt_class_t *k    = &u->classes[cls];
    const uint16_t     *slot = dgxt_class_slots(u, k);
    while (proc < u->head->nprocs && u->procs[proc] != f_block(h))
        proc++;
    /* a method, by its place, the name of which the table of the class keeps; or the constructor or the destructor */
    for (uint32_t i = 0; i < k->nslots && proc != k->ctor && proc != k->dtor && place == UINT32_MAX; i++)
        if (slot[i] == proc) place = i;
    const dgxt_ustr_t *mname = place != UINT32_MAX ? dgxt_unit_str(u, dgxt_class_names(u, k)[place]) : NULL;
    const char        *what  = mname ? dgxt_ustr_bytes(mname) : proc == k->ctor ? "<constructor>" : "<destructor>";
    size_t             wlen  = mname ? mname->len : proc == k->ctor ? 13 : 12;
    /*
     * what next calls: the method of the place, the constructor or the destructor of the base, a procedure or a method
     * in C of the place; above the family, the method or the constructor of the class in C
     */
    const dgx_tcl_class_t   *cc   = dgxt_build.cbase ? dgxt_build.cbase->cclass(mod, cls) : NULL;
    const dgx_tcl_command_t *cm   = NULL;
    uint32_t                 base = dgxt_class_base(u, cls);
    if (base != DGXT_NONE16)
        to = mname ? dgxt_class_slots(u, &u->classes[base])[place] : proc == k->ctor ? u->classes[base].ctor : u->classes[base].dtor;
    else if (cc && mname) cm = dgxt_cdesc_class_method(cc, what, wlen);
    else if (cc && proc == k->ctor) to = DGXT_SLOT_C | k->base;
    dgxt_value_t v;
    if (len == 4 && !memcmp(name, "self", 4)) {
        static const char *const others[] = {"call", "caller", "filter", "namespace", "target"};
        dgxt_text_t              t;
        if (n > 1) return object_usage(x, "self", 4, " subcommand\"", out);
        if (n && dgxt_text_of(m, x->cells[words], &t) != DGXT_OK) return dgxt_fail_nomem(out);
        if (!n || (t.len == 6 && !memcmp(t.bytes, "object", 6))) return object_done(x, result, dgxt_ref(x->cells[f_locals(h)]));
        if (t.len == 6 && !memcmp(t.bytes, "method", 6))
            return dgxt_str_new(m, what, wlen, &v) != DGXT_OK ? dgxt_fail_nomem(out) : object_done(x, result, v);
        const dgxt_ustr_t *at = NULL;
        bool               nx = t.len == 4 && !memcmp(t.bytes, "next", 4);
        if (t.len == 5 && !memcmp(t.bytes, "class", 5)) at = dgxt_unit_str(u, k->name);
        else if (nx && to != DGXT_NONE16 && !(to & DGXT_SLOT_C))
            at = dgxt_unit_str(u, u->classes[DGXT_METHOD_CLASS(dgxt_unit_proc(u, to)->parent)].name);
        if (!at && !nx) {
            for (uint32_t i = 0; i < sizeof others / sizeof *others; i++)
                if (t.len == strlen(others[i]) && !memcmp(t.bytes, others[i], t.len))
                    return dgxt_fail(x, out, "self ", t.bytes, t.len,
                                     " is not taken: a class of a module has no filters, no namespaces and no chains of calls to tell of; self takes "
                                     "object, class, method and next");
            return dgxt_fail(x, out, "bad subcommand \"", t.bytes, t.len,
                             "\": must be call, caller, class, filter, method, namespace, next, object, or target");
        }
        /* the class, its name after ::, and for next the method an element of a list after it; the empty string for no next */
        const char  *cname = at ? dgxt_ustr_bytes(at) : cc && (cm || to != DGXT_NONE16) ? cc->name : NULL;
        size_t       clen  = at ? at->len : cname ? strlen(cname) : 0;
        dgxt_quote_t q     = dgxt_quote_scan(what, wlen, false);
        size_t       more  = nx ? dgxt_quote_write(what, wlen, q, false, NULL) + 1 : 0;
        if (!cname) return object_done(x, result, dgxt_value_empty());
        dgxt_str_t *str = dgxt_str_alloc(m, 2 + clen + more);
        if (!str) return dgxt_fail_nomem(out);
        memcpy(str->bytes, "::", 2);
        memcpy(str->bytes + 2, cname, clen);
        if (more) str->bytes[2 + clen] = ' ', dgxt_quote_write(what, wlen, q, false, str->bytes + 3 + clen);
        return object_done(x, result, (dgxt_value_t){.kind = DGXT_STR, .str = str});
    }
    if (len == 2) {
        dgxt_text_t       t;
        const dgxt_text_t my = {.bytes = "my", .len = 2};
        if (!n) return object_usage(x, "my", 2, " method ?arg ...?\"", out);
        if (object_gone(o)) return fail_command(x, out, "my", 2);
        if (dgxt_text_of(m, x->cells[words], &t) != DGXT_OK) return dgxt_fail_nomem(out);
        if (t.len == 7 && !memcmp(t.bytes, "destroy", 7))
            return n > 1 ? object_usage(x, "my", 2, " destroy\"", out) : object_destroy(x, o, words, result, how, out);
        return oo_method(x, o, &my, &t, words, n, result, how, true, out);
    }
    /* nothing above, or the object destroyed, which TclOO tells so too */
    if ((to == DGXT_NONE16 && !cm) || object_gone(o)) {
        const char *none = mname           ? "no next method implementation"
                         : proc == k->ctor ? "no next constructor implementation"
                                           : "no next destructor implementation";
        return dgxt_failf(x, out, "%s", none);
    }
    /* the object first, in the cell of the name, or in one made before the words */
    if (result == words) {
        if (x->sp + 1u > x->ncells) return fail_deep(x, out);
        memmove(&x->cells[words + 1], &x->cells[words], (x->sp - words) * sizeof *x->cells);
        x->cells[words] = dgxt_value_none();
        x->sp++;
    }
    if (cm) return dgxt_build.cbase->method(x, o, what, wlen, result, n + 1, result, out);
    put_self(x, result, o);
    if (to & DGXT_SLOT_C) return dgxt_build.classes->method(x, mod, to & ~DGXT_SLOT_C, n + 1, out);
    return call_proc_at(x, mod, to, result, n + 1, result, "next", 4, how_list(how) ? how : HOW_NEXT, out);
}
#endif

/* the subcommand of a class of objects called by its name, new or create, as TclOO has them; false with the error */
static COLD int32_t class_sub(dgxt_ctx_t *x, const char *name, size_t len, uint32_t words, uint32_t n, bool *create, dgxt_value_t *out)
{
    static const char *const subs[] = {"create", "new"};
    dgxt_text_t              t;
    if (!n) return object_usage(x, name, len, " method ?arg ...?\"", out);
    if (dgxt_text_of(mem_of(x), x->cells[words], &t) != DGXT_OK) return dgxt_fail_nomem(out);
    *create = t.len == 6 && !memcmp(t.bytes, "create", 6);
    if (!*create && !(t.len == 3 && !memcmp(t.bytes, "new", 3))) return unknown_method(x, subs, 2, &t, out);
    if (*create && n < 2) return object_usage(x, name, len, " create objectName ?arg ...?\"", out);
    return DGX_TCL_OK;
}

/* dgxt_object_ops_t::call */
static COLD int32_t object_call(dgxt_ctx_t *x, uint32_t words, uint32_t n, uint32_t result, const char *name, size_t len, uint8_t how,
                                dgxt_value_t *out)
{
    dgx_tcl_t             *tcl = x->tcl;
    dgxt_object_t         *o   = dgxt_object_named(tcl, name, len);
    void                  *ctx;
    dgxt_module_t         *mod;
    uint32_t               cls;
    bool                   create;
    int32_t                c;
    const dgx_tcl_class_t *k = o ? NULL : dgxt_class_find(tcl, name, len, &ctx);
#if DGXT_COMPILER
    /*
     * my, next and self of a text compiled while a method runs, which names them as no command; not by tailcall, whose
     * method has ended before the call
     */
    if (x->tcl->compiler && how != HOW_TAILCALL &&
        ((len == 2 && !memcmp(name, "my", 2)) || (len == 4 && (!memcmp(name, "next", 4) || !memcmp(name, "self", 4))))) {
        int32_t r = oo_helper(x, words, n, result, name, len, how, out);
        if (r != DGXT_NO_OBJECT) return r;
    }
#endif
    if (o) return object_call_ref(x, o, words, n, result, how, out);
    if (k && k->ctor) {
        dgxt_native_t f = {k->ctor, ctx};
        if ((c = class_sub(x, name, len, words, n, &create, out))) return c;
        if (create) {
            dgxt_text_t t;
            if (dgxt_text_of(mem_of(x), x->cells[words + 1], &t) != DGXT_OK) return dgxt_fail_nomem(out);
            /* the name of the class, which new gives in its place, is taken */
            const char *why = dgxt_object_bad_name(t.bytes, t.len);
            if (why || dgxt_object_taken(tcl, t.bytes, t.len)) return dgxt_object_bad(x, &t, why, out);
            /* its options told as those of a call of an object are, which tells them when it runs */
            return call_laid_out(x, &f, words + 1, n - 1, result, NULL, &x->cells[words + 1], out);
        }
        /* the name of the class for that of the object, which the word of the kind new takes for one it gives */
        dgxt_drop(mem_of(x), x->cells[words]);
        x->cells[words] = dgxt_value_ctext(k->name, (uint32_t)strlen(k->name));
        return call_laid_out(x, &f, words, n, result, NULL, &x->cells[words], out);
    }
    if (!dgxt_ooclass_named(tcl, name, len, &mod, &cls)) return DGXT_NO_OBJECT;
    if (!(mod->unit.classes[cls].flags & DGXT_CLASS_OBJECTS))
        return dgxt_fail(x, out, "", name, len, " is a class whose objects are the owners the program gives, which no script makes");
    if ((c = class_sub(x, name, len, words, n, &create, out))) return c;
    return oo_make(x, mod, cls, create, words + create, n - 1 - create, result, how, out);
}

/* dgxt_object_ops_t::call_ref: a reference of the interpreter to an object, of a class of a module or of a class in C */
static int32_t object_ref(dgxt_ctx_t *x, dgxt_object_t *o, uint32_t words, uint32_t n, uint32_t result, uint8_t how, dgxt_value_t *out)
{
    if (o->tcl != x->tcl || !((o->flags & DGXT_OBJECT_OO) || (o->cls && o->cls->ctor))) return DGXT_NO_OBJECT;
    return object_call_ref(x, o, words, n, result, how, out);
}

/*
 * OBJVAR: the local stands for the variable of the object, local 0 of the
 * method on top, whose class is that of the method or one below it, until
 * the object is destroyed (oo_kill()); its cell lies in the record of the
 * object, which the local 0 holds. A method begins with one for each
 * variable of its class: those that follow are done here too, the object
 * being looked at once.
 */
static COLD int32_t insn_objvar(dgxt_ctx_t *x, dgxt_module_t *mod, const uint8_t *pc, dgxt_value_t *out)
{
    dgxt_value_t       *h = frame_at(x, x->frame);
    dgxt_object_t      *o;
    const dgxt_block_t *b = &mod->unit.blocks[f_block(h)];
    if (f_kind(h) != DGXT_FRAME_PROC || !self_of(x, mod, h, &o)) return fail_text(x, out, "objvar: no object runs the method");
    dgxt_oo_t *oo    = dgxt_oo_of(o);
    bool       below = false;
    for (uint32_t k = oo->cls; !below && k < mod->unit.head->nclasses; k = dgxt_class_base(&mod->unit, k))
        below = k == DGXT_METHOD_CLASS(b->parent);
    for (;; pc += 3) {
        if (!below || pc[2] >= oo->nvars) return fail_text(x, out, "objvar: the object is of no class of the method");
        /* a local that holds a value, which a module spoiled may name, is no new one: it stays, as upvar leaves a variable there */
        dgxt_value_t *cell = &x->cells[f_locals(h) + pc[1]];
        if (cell->kind != DGXT_NONE && cell->kind != DGXT_ALIAS) return fail_text(x, out, "objvar: the local holds a value");
        /*
         * a method of an object destroyed, which `my` calls after `my destroy`, has the local as its own, as oo_kill()
         * leaves those of the others
         */
        if (!(o->flags & DGXT_OBJECT_DEAD)) {
            unlink_cell(x, h, cell);
            *cell = (dgxt_value_t){.kind = DGXT_ALIAS, .aux8 = 0, .link = &oo->vars[pc[2]]};
        }
        if (pc[3] != DGXT_I_OBJVAR) return DGX_TCL_OK;
        h[1].aux16 = (uint16_t)(h[1].aux16 + 3);
    }
}

/* the local in cell, of the frame h of a procedure, stands for nothing when it stood for a variable of oo or a field of one; whether it did */
static COLD bool unlink_var(dgxt_ctx_t *x, dgxt_value_t *h, dgxt_value_t *cell, const dgxt_oo_t *oo)
{
    if (cell->kind != DGXT_ALIAS) return false;
    uintptr_t to = (uintptr_t)(cell->link->kind == DGXT_FIELD ? cell->link->link : cell->link), first = (uintptr_t)oo->vars;
    if (to < first || to >= first + oo->nvars * sizeof *oo->vars) return false;
    unlink_cell(x, h, cell);
    *cell = dgxt_value_none();
    return true;
}

/*
 * dgxt_object_ops_t::kill: object o of a class of a module is destroyed.
 * The locals that stand for its variables, those of its methods that run
 * still and those upvar made to them, in any context, stand for nothing
 * from then on: what a method writes to its variables after `my destroy`
 * is its own, and goes with its frame. Every link to a variable lies in a
 * frame of a procedure of a context that has not ended.
 */
static COLD void oo_kill(dgxt_object_t *o)
{
    const dgxt_oo_t *oo  = dgxt_oo_of(o);
    dgx_tcl_t       *tcl = o->tcl;
    for (int list = 0; list < 2; list++)
        for (dgxt_ctx_t *x = list ? tcl->works : tcl->contexts; x; x = x->next) {
            if (x->state == DGXT_CTX_DONE) continue;
            for (uint32_t f = x->frame;; f = f_prev(frame_at(x, f))) {
                dgxt_value_t *h = frame_at(x, f);
                if (f_kind(h) == DGXT_FRAME_PROC) {
                    dgxt_value_t *cell = &x->cells[f_locals(h)];
                    for (uint32_t i = f_mod(h)->unit.blocks[f_block(h)].nlocals; i--; cell++)
                        unlink_var(x, h, cell, oo);
                    /* the records of locals made by name, which an unlink may take a record of a field out of: again from the first */
                    for (dgxt_late_t *l = h[2].late; l;)
                        l = l->kind == DGXT_LATE_LOCAL && unlink_var(x, h, &l->value, oo) ? h[2].late : l->next;
                }
                if (f_kind(h) == DGXT_FRAME_SCRIPT) break;
            }
        }
    dgxt_oo_kill(o);
}

/* dgxt_object_ops_t::insn: OBJVAR, OBJ_NEW and OBJ_CREATE */
static COLD int32_t object_insn(dgxt_ctx_t *x, dgxt_module_t *mod, const uint8_t *pc, dgxt_value_t *out)
{
    if (pc[0] == DGXT_I_OBJVAR) return insn_objvar(x, mod, pc, out);
    uint32_t cls = (uint32_t)(pc[1] | pc[2] << 8), n = pc[3], first = x->sp - n;
    bool     create = pc[0] == DGXT_I_OBJ_CREATE;
    if (!create) {
        /* the object goes under the words, which move up a cell */
        if (x->sp + 1u > x->ncells) return fail_deep(x, out);
        memmove(&x->cells[first + 1], &x->cells[first], n * sizeof *x->cells);
        x->cells[first] = dgxt_value_none();
        x->sp++;
    }
    return oo_make(x, mod, cls, create, first, n - create, first, HOW_OBJECT, out);
}

/*
 * dgxt_object_ops_t::words: the words of the call of the method of frame h
 * before its parameters, as TclOO gives them: the object as the call named
 * it, name, or my, and the name of the method; for a constructor the class
 * and new, or create and the name of the object, which new gives no name
 * create takes; for a destructor the object and destroy, and nothing for
 * info level.
 */
static COLD int32_t object_words(dgxt_ctx_t *x, const dgxt_value_t *h, const char *name, size_t len, bool level, dgxt_value_t *r)
{
    if (f_kind(h) != DGXT_FRAME_PROC) return 0;
    dgxt_mem_t         *m = mem_of(x);
    const dgxt_unit_t  *u = &f_mod(h)->unit;
    const dgxt_block_t *b = &u->blocks[f_block(h)];
    if (!self_block(u, b)) return 0;
    const dgxt_class_t *k    = &u->classes[DGXT_METHOD_CLASS(b->parent)];
    dgxt_value_t        self = x->cells[f_locals(h)];
    dgxt_text_t         o    = {.bytes = "", .len = 0};
    uint32_t            proc = 0;
    bool                ok;
    while (proc < u->head->nprocs && u->procs[proc] != f_block(h))
        proc++;
    if (self.kind == DGXT_REF) dgxt_text_peek(self.ref->text, &o);
    uint8_t kind = called_as(x, h);
    /* tailcall my leaves the name the method has in its module where the name of a command called so lies: my too */
    if (f_how(h) == HOW_TAILCALL && x->cells[f_result(h)].kind == DGXT_USTR && x->cells[f_result(h)].ustr == dgxt_unit_proc_name(u, proc))
        kind = DGXT_NAME_OWN;
#if DGXT_COMPILER
    if (f_how(h) == HOW_NEXT || next_by_list(x, h)) kind = DGXT_NAME_NEXT;
#endif
    /* a method, a constructor or a destructor of a class above that next calls: next, and its words, as TclOO gives them */
    if (kind == DGXT_NAME_NEXT) return add_text(m, r, NULL, 0, "next", 4) ? 1 : -1;
    if (proc == k->ctor) {
        /* OBJ_NEW and OBJ_CREATE name the class of the object by its number */
        if (f_how(h) == HOW_OBJECT && self.kind == DGXT_REF && (self.ref->flags & DGXT_OBJECT_OO)) {
            const dgxt_ustr_t *cls = dgxt_unit_str(u, u->classes[dgxt_oo_of(self.ref)->cls].name);
            name                   = dgxt_ustr_bytes(cls);
            len                    = cls->len;
        }
        bool create = !memchr(o.bytes, '#', o.len);
        ok          = add_text(m, r, NULL, 0, name, len) && add_text(m, r, NULL, 0, create ? "create" : "new", create ? 6 : 3) &&
             (!create || add_text(m, r, NULL, 0, o.bytes, o.len));
        return ok ? 1 : -1;
    }
    if (proc == k->dtor) {
        /* TclOO calls a destructor with no words */
        if (level) return 1;
        return add_text(m, r, NULL, 0, name, len) && add_text(m, r, NULL, 0, "destroy", 7) ? 1 : -1;
    }
    /* my calls a method by its number or by its place, which name no command */
    if (kind == DGXT_NAME_OWN || kind == DGXT_NAME_SLOT) name = "my", len = 2;
    /* the name of the method, by the table of its class, which keeps the names of all its methods */
    const uint16_t *names = (const uint16_t *)(const void *)(u->base + k->names), *slots = dgxt_class_slots(u, k);
    char            num[DGXT_NUM_TEXT_MAX];
    size_t          mlen;
    const char     *method = dgxt_unit_proc_label(u, proc, num, &mlen);
    for (uint32_t i = 0; i < k->nslots; i++)
        if (slots[i] == proc) {
            method = dgxt_ustr_bytes(dgxt_unit_str(u, names[i]));
            mlen   = dgxt_unit_str(u, names[i])->len;
            break;
        }
    return add_text(m, r, NULL, 0, name, len) && add_text(m, r, NULL, 0, method, mlen) ? 1 : -1;
}

/* dgxt_object_ops_t::log, with the chain of calls below */
static COLD bool log_method(dgxt_ctx_t *x, const dgxt_value_t *h, dgxt_value_t msg);

/* dgxt_object_ops_t::called: the method, by its name, after my, or next alone when a name of kind DGXT_NAME_NEXT called it */
static COLD void object_called(dgxt_ctx_t *x, uint8_t how, const char **name, size_t *len, const char **sub, size_t *slen)
{
    const dgxt_value_t *h = frame_at(x, x->frame);
    *sub = *name, *slen = *len, *name = "my", *len = 2;
    if ((how != DGXT_I_INVOKE && how != DGXT_I_INVOKE_X) || f_kind(h) == DGXT_FRAME_NATIVE) return;
    const dgxt_unit_t *u  = &f_mod(h)->unit;
    const uint8_t     *pc = dgxt_unit_code(u, f_block(h)) + f_pc(h);
    if (u->names[U16(pc - (how == DGXT_I_INVOKE ? 3 : 2))].kind == DGXT_NAME_NEXT) *name = "next", *len = 4, *sub = NULL;
}

/* dgxt_object_ops_t::usage */
static COLD int32_t ctor_usage(dgxt_ctx_t *x, const dgx_tcl_command_t *d, dgxt_value_t word0, dgxt_value_t *out)
{
    /* a method in C of an object of a class below its class: my or next in a method of the object */
    if (d->words[0].kind == DGX_TCL_SELF) return dgxt_build.cbase->usage(x, d, word0.ref, out);
    dgxt_text_t        t;
    const char        *cls    = NULL;
    size_t             clen   = 0;
    bool               create = !dgxt_text_peek(word0, &t) || t.len != strlen(d->name) || memcmp(t.bytes, d->name, t.len);
    const dgxt_ustr_t *k      = NULL;
    /*
     * the object of a class below the class in C, whose constructor in C new or create of its class called at once, which
     * gives the words of the call, or next
     */
    if (word0.kind == DGXT_REF && (word0.ref->flags & DGXT_OBJECT_OO) && dgxt_oo_of(word0.ref)->mod) {
        const dgxt_oo_t *oo = dgxt_oo_of(word0.ref);
        k                   = dgxt_unit_str(&oo->mod->unit, oo->mod->unit.classes[oo->cls].name);
        cls = dgxt_ustr_bytes(k), clen = k->len, create = !memchr(t.bytes, '#', t.len);
    }
    bool        next = k && !(word0.ref->flags & DGXT_OBJECT_DIRECT);
    size_t      n    = next ? dgxt_cdesc_usage_self(d, true, NULL, 0) : dgxt_cdesc_usage_ctor(d, cls, clen, create, NULL, 0);
    dgxt_str_t *s    = n < SIZE_MAX / 2 ? dgxt_str_alloc(mem_of(x), n) : NULL;
    if (!s) return dgxt_fail_nomem(out);
    if (next) dgxt_cdesc_usage_self(d, true, s->bytes, n + 1);
    else dgxt_cdesc_usage_ctor(d, cls, clen, create, s->bytes, n + 1);
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return coded(x, DGX_TCL_ERROR, out, DGXT_EC_WRONGARGS);
}

static COLD const char *ctor_refused(const dgx_tcl_t *tcl, const dgx_tcl_commands_t *set, uint32_t k);

/*
 * dgxt_object_ops_t::check: what the loading leaves to the build that keeps the objects, with the classes whole before;
 * a class below a class in C only where the build keeps such classes too
 */
static COLD bool objects_check(const dgxt_unit_t *u)
{
    for (uint32_t i = 0; !dgxt_build.cbase && i < u->head->nclasses; i++)
        if (u->classes[i].flags & DGXT_CLASS_BASE_C) return false;
    return dgxt_unit_objects_ok(u);
}

const dgxt_object_ops_t dgxt_object_ops = {object_call, object_ref, object_insn,  dgxt_object_name, log_method,   late_object,   dgxt_object_named,
                                           oo_kill,     ctor_usage, ctor_refused, objects_check,    object_words, object_called, gone_call};

/* ---- Classes below classes in C ---- */

static inline const dgxt_native_t *c_link(const dgxt_module_t *mod, uint16_t name);

/*
 * A class of a module below a class in C with a constructor, of a set
 * (code.h, DGXT_CLASS_BASE_C): its objects are records of the objects of a
 * module that hold an object in C too, of the type and the class of the
 * class in C, which the constructor in C makes, by next or at once, and
 * the type lets go when the object is destroyed. Their methods in C are
 * called as those of an object of the class in C are, the record taking the
 * place of the object. A build keeps these only when a module of it has
 * such a class (dgxt_cbase_ops, dgx_tcl_build.h).
 */

/* dgxt_cbase_ops_t::cclass */
static const dgx_tcl_class_t *cbase_class(const dgxt_module_t *mod, uint32_t cls)
{
    const dgxt_unit_t *u    = &mod->unit;
    uint32_t           root = cls;
    while (dgxt_class_base(u, root) != DGXT_NONE16)
        root = dgxt_class_base(u, root);
    if (!(u->classes[root].flags & DGXT_CLASS_BASE_C)) return NULL;
    /* the constructor in C, which the loading linked, by the class alone */
    const dgxt_native_t *f = c_link(mod, u->classes[root].base);
    return f ? f->desc->words[0].cls : NULL;
}

/* the record of the word of a constructor in C that paused, called at once, goes: the object goes too when it has no object in C */
static COLD void unmade_free(void *record)
{
    dgxt_object_t *p = record;
    if (p->text.kind == DGXT_REF && !p->text.ref->ptr) dgxt_object_kill(p->text.ref);
}

static const dgx_tcl_type_t unmade_type = {"unmade", unmade_free, NULL};

/*
 * dgxt_cbase_ops_t::make: the constructor in C for object o, in cell self,
 * the n words after it, laid out by its description as a call by a name of
 * the class does; the error of new and create of the class tells the words.
 * A constructor that ended without an object in C made none: the object
 * goes, the error of the call. One that paused, asked for a body or had no
 * room for one has its frame on top, and leaves that to the record of its
 * word, which lets the object go when the constructor ends so; one that
 * ended with traces to run, or with a jump done at once, has none, and its
 * object goes without an object in C. The code of either is what a call by
 * a name gives.
 */
static COLD int32_t cbase_make(dgxt_ctx_t *x, dgxt_object_t *o, uint32_t self, uint32_t n, uint32_t result, dgxt_value_t *out)
{
    dgxt_native_t f     = {o->cls->ctor, class_ctx(x->tcl, o->cls)};
    uint32_t      frame = x->frame;
    o->flags |= DGXT_OBJECT_DIRECT;
    int32_t c = call_laid_out(x, &f, self, n + 1, result, NULL, &x->cells[self], out);
    o->flags &= (uint8_t)~DGXT_OBJECT_DIRECT;
    if (x->frame != frame || c == DGXT_PAUSED) {
        bool pending = false;
        for (uint32_t i = 0; i < x->tcl->npending; i++) {
            dgxt_object_t *p = x->tcl->pending[i];
            if (!(p->flags & DGXT_OBJECT_ATTACH) || p->text.ref != o) continue;
            p->flags |= DGXT_OBJECT_DIRECT;
            p->type = &unmade_type;
            pending = true;
        }
        /* a call that is over without an object in C */
        if (!pending && !o->ptr) dgxt_object_kill(o);
        return c;
    }
    if (c) {
        dgxt_object_kill(o);
        return c;
    }
    if (o->ptr) return DGX_TCL_OK;
    /* the class in C, whose name the error gives, outlives the record */
    const char *name = o->cls->name;
    dgxt_object_kill(o);
    return dgxt_failf(x, out, "the constructor of class %s made no object", name);
}

/* dgxt_cbase_ops_t::method: as an object of the class in C, the record in place of its object */
static COLD int32_t cbase_method(dgxt_ctx_t *x, dgxt_object_t *o, const char *name, size_t len, uint32_t words, uint32_t n, uint32_t result,
                                 dgxt_value_t *out)
{
    const dgx_tcl_command_t *d = dgxt_cdesc_class_method(o->cls, name, len);
    if (!d) return DGXT_NO_OBJECT;
    dgxt_native_t      f    = {d, class_ctx(x->tcl, o->cls)};
    const dgxt_value_t self = {.kind = DGXT_REF, .ref = o};
    return call_laid_out(x, &f, words + 1, n - 1, result, NULL, &self, out);
}

/*
 * dgxt_cbase_ops_t::slot: the words on top, laid out when the call runs, the object first, which word 0 of the method
 * takes, or of the constructor, which takes it in its place, as the name new gives
 */
static COLD int32_t cbase_slot(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t name, uint32_t n, dgxt_value_t *out)
{
    uint32_t             first = x->sp - n;
    const dgxt_native_t *f     = c_link(mod, (uint16_t)name);
    if (!n || !f) return fail_text(x, out, "invoke: no method in C of the place");
    if (f->desc->nwords && f->desc->words[0].kind == DGX_TCL_NEW) return call_laid_out(x, f, first, n, first, NULL, &x->cells[first], out);
    return call_laid_out(x, f, first + 1, n - 1, first, NULL, &x->cells[first], out);
}

/*
 * dgxt_cbase_ops_t::usage: wrong # args of a method in C laid out when the call runs, for an object of a class below
 * its class, o, called in a method of o: next when the method has the name of the method in C, as the compiler calls
 * one so only by next, else my, as TclOO names them; any other call by the name of the object
 */
static COLD int32_t cbase_usage(dgxt_ctx_t *x, const dgx_tcl_command_t *d, const dgxt_object_t *o, dgxt_value_t *out)
{
    const dgxt_value_t *h = frame_at(x, var_frame(x, x->frame));
    dgxt_text_t         t;
    bool                in = f_kind(h) == DGXT_FRAME_PROC && self_block(&f_mod(h)->unit, &f_mod(h)->unit.blocks[f_block(h)]) &&
              x->cells[f_locals(h)].kind == DGXT_REF && x->cells[f_locals(h)].ref == o;
    if (in) {
        const dgxt_unit_t *u    = &f_mod(h)->unit;
        uint32_t           proc = 0;
        char               num[DGXT_NUM_TEXT_MAX];
        size_t             len;
        while (proc < u->head->nprocs && u->procs[proc] != f_block(h))
            proc++;
        const char *name = dgxt_unit_proc_label(u, proc, num, &len);
        bool        next = len == strlen(d->sub) && !memcmp(name, d->sub, len);
        return coded(x, fail_made(x, out, make_self_usage, d, next ? "next" : "my", 0), out, DGXT_EC_WRONGARGS);
    }
    dgxt_text_peek(o->text, &t);
    return coded(x, fail_made(x, out, make_usage, d, t.bytes, t.len), out, DGXT_EC_WRONGARGS);
}

const dgxt_cbase_ops_t dgxt_cbase_ops = {cbase_class,        cbase_make,  cbase_method,       cbase_slot,
                                         dgxt_object_attach, cbase_usage, dgxt_object_unmade, dgxt_instance_attach};

/*
 * Calls a command in C by a name, as a call by a name does: the n words
 * from cell words laid out by its description as they come, its result to
 * go to cell result; or an instance by its path; or an object, or a class
 * of objects, by its name, how the call is made. The error invalid command
 * name when there is none.
 */
static int32_t call_c_named(dgxt_ctx_t *x, uint32_t words, uint32_t n, uint32_t result, const char *name, size_t len, uint8_t how, dgxt_value_t *out)
{
    dgxt_native_t f;
    strip_global(&name, &len);
    if (len && *name == '.') return call_instance(x, words, n, result, name, len, out);
    if (c_exact(x->tcl, name, len, NULL, 0, &f)) return call_laid_out(x, &f, words, n, result, NULL, NULL, out);
    if (dgxt_c_named(x->tcl, name, len)) return call_group(x, words, n, result, name, len, out);
    if (dgxt_build.objects) {
        int32_t c = dgxt_build.objects->call(x, words, n, result, name, len, how, out);
        if (c != DGXT_NO_OBJECT) return c;
    }
    return fail_command(x, out, name, len);
}

/*
 * calls a command by its record, by the call instruction how: a procedure gets a frame, the command of a struct gives
 * its structure at once
 */
static int32_t call(dgxt_ctx_t *x, const dgxt_command_t *c, uint32_t words, uint32_t n, uint32_t result, const char *name, size_t len, uint8_t how,
                    dgxt_value_t *out)
{
    if (c->kind == DGXT_COMMAND_PROC) return call_proc(x, c, words, n, result, name, len, how, out);
    dgxt_value_t r;
    int32_t      code = dgxt_struct_construct(x, c, &x->cells[words], n, &r);
    if (code) {
        *out = r;
        return code;
    }
    drop_cells(x, result, words + n);
    x->cells[result] = r;
    x->sp            = result + 1;
    return DGX_TCL_OK;
}

/* the command in C a name of a module with a signature names, "gpio set" for a subcommand: false when there is none */
static bool c_find(dgx_tcl_t *tcl, const char *name, size_t len, dgxt_native_t *f)
{
    const char *space = memchr(name, ' ', len);
    if (!space) return c_exact(tcl, name, len, NULL, 0, f);
    return c_exact(tcl, name, (size_t)(space - name), space + 1, len - (size_t)(space + 1 - name), f);
}

/*
 * The command in C a name of a module calls. A module is loaded only when
 * every name with a signature it has is linked, and a command in C is never
 * taken away: the link is always there.
 */
static inline const dgxt_native_t *c_link(const dgxt_module_t *mod, uint16_t name)
{
    return mod->unit.links[name];
}

_Static_assert(!DGXT_CELLS_IN_PLACE ||
                   (offsetof(dgxt_value_t, kind) == offsetof(dgxt_ucell_t, kind) && offsetof(dgxt_value_t, i) == offsetof(dgxt_ucell_t, bits)),
               "a cell of a module lies as a value does where it is passed as it lies");

/* the empty string, copied where a result goes */
static const dgxt_value_t empty_value = {.kind = DGXT_EMPTY};

/* the value of a cell of a module */
static inline __attribute__((always_inline)) dgxt_value_t cell_value(const dgxt_ucell_t *c)
{
    if (DGXT_CELLS_IN_PLACE) return *(const dgxt_value_t *)(const void *)c;
    dgxt_value_t v = {.kind = c->kind};
    v.i            = (int32_t)c->bits;
    return v;
}

/* the cells of a constant, from cells, a count and the cells after it, as values in w */
DGXT_HOT static void cells_to(dgxt_value_t *w, const uint32_t *cells)
{
    const dgxt_ucell_t *c = (const dgxt_ucell_t *)(const void *)(cells + 1);
    for (uint32_t i = 0; i < *cells; i++)
        w[i] = cell_value(&c[i]);
}

/*
 * where the code of the caller of a command in C goes on, and how many words its call pushed, in one argument;
 * INVOKE_VOID when the call lets the result go
 */
#define INVOKE_AT(at, n) ((uint32_t)(at) << 8 | (n))
#define INVOKE_VOID      (AT_VOID << 8)

/*
 * INVOKE_C and INVOKE_C_K: the n words w on top, laid out by the compiler,
 * converted in place, the words after them the cells of a constant of the
 * module unless cells is NULL, and the command f called; where gives n and
 * where the code of the caller goes on (INVOKE_AT), with INVOKE_VOID for a
 * call that lets the result go. DGX_TCL_OK when it ended at once, its
 * result in w[0] and the stack to end after it, which the loop keeps in its
 * registers. Anything else as first_rest_of() returns
 * it, the stack top in x->sp.
 */
DGXT_HOT static NOINLINE int32_t invoke_c(dgxt_ctx_t *x, const dgxt_native_t *f, dgxt_value_t *w, uint32_t where, const uint32_t *cells,
                                          dgxt_value_t *out)
{
    const dgx_tcl_command_t *d       = f->desc;
    uint32_t                 counted = 0, n = where & 255;
    for (uint32_t i = 0; i < n; i++) {
        const dgx_tcl_word_t *dw   = &d->words[i];
        uint8_t               kind = dw->kind;
        /* a word the compiler converted, or one that needs nothing, is taken as it is */
        if (w[i].kind == DGXT_INT) {
            if (kind == DGX_TCL_INT || kind == DGX_TCL_UINT32 || (kind == DGX_TCL_ENUM && (uint32_t)w[i].i < dw->nvalues)) continue;
            if (kind == DGX_TCL_BOOL) {
                w[i].i = w[i].i != 0;
                continue;
            }
            /* the number of the name of a procedure or a method, which the function reads by dgx_tcl_word_proc() */
            if (kind == DGX_TCL_PROC || kind == DGX_TCL_METHOD) continue;
        } else if (w[i].kind == DGXT_FLOAT && kind == DGX_TCL_FLOAT && w[i].f == w[i].f) continue;
        if (kind != DGX_TCL_VALUE && kind != DGX_TCL_VAR) {
            int32_t c = dgxt_convert(x, dw, &w[i], true, out);
            if (c) {
                x->sp = (uint32_t)(w - x->cells) + n;
                return c;
            }
        }
        /* a word that owns memory is let go after the call; a call with none has nothing to let go */
        counted |= DGXT_COUNTED(w[i].kind);
    }
    /* the cells, numbers that need nothing, where they lie on a chip, which keeps no value there; on a computer after the words */
    const dgxt_value_t *words = w;
    uint32_t            all   = n;
    if (cells) {
        all += *cells;
        if (DGXT_CELLS_IN_PLACE && !n) words = (const dgxt_value_t *)(const void *)(cells + 1);
        else cells_to(w + n, cells);
    }
    int32_t      code = first_entry(x, f, words);
    dgxt_call_t *call = &x->tcl->first;
    if ((uint32_t)code | call->ask | call->held.kind) {
        /* a frame of the command, or the words let go, has the cells on the stack */
        uint32_t first = (uint32_t)(w - x->cells);
        if (words != w) cells_to(w, cells);
        /* a jump done in place when it can be, the command having nothing else to say: dgx_tcl_jump() set the ops */
        if (call->ask == DGXT_ASK_JUMP && !((uint32_t)code | call->held.kind | call->asked.kind | DGXT_COUNTED(call->out.kind)) &&
            x->tcl->light_ops->jump(x, call->event, first + all, (where >> 8) & AT_PC)) {
            call->ask = DGXT_ASK_NONE;
            call->out = dgxt_value_none();
            return DGXT_FRAMED;
        }
        return first_rest_of(x, f, code, first, all, first, where >> 8, out);
    }
    if (counted) drop_cells(x, (uint32_t)(w - x->cells), (uint32_t)(w - x->cells) + n);
    if (call->out.kind == DGXT_NONE) w[0] = empty_value;
    else w[0] = call->out;
    return DGX_TCL_OK;
}

/* INVOKE_C_X: the n words on top as written, which the string const tells apart, laid out now */
static NOINLINE int32_t insn_invoke_c_x(dgxt_ctx_t *x, dgxt_module_t *mod, uint16_t name, uint32_t n, uint16_t k, dgxt_value_t *out)
{
    return call_laid_out(x, c_link(mod, name), x->sp - n, n, x->sp - n, (const uint8_t *)dgxt_ustr_bytes(dgxt_unit_str(&mod->unit, k)), NULL, out);
}

/* ---- Sets of commands in C ---- */

/* tells the program why a set is not added: before, "the command" and its name quoted unless d is NULL, after */
static COLD dgx_tcl_status_t refuse_set(dgx_tcl_t *tcl, const char *before, const dgx_tcl_command_t *d, const char *after)
{
    const char *name = d ? d->name : "", *sub = d && d->sub ? d->sub : "";
    const char *parts[] = {"commands not added: ", before, d ? "the command \"" : "", name, *sub ? " " : "", sub, d ? "\"" : "", after};
    return dgxt_refuse(tcl, parts, sizeof parts / sizeof parts[0]);
}

/* the order of two commands of a table, by their names, then their subcommands, none first */
static int command_order(const dgx_tcl_command_t *a, const dgx_tcl_command_t *b)
{
    int c = strcmp(a->name, b->name);
    if (c || !a->sub || !b->sub) return c ? c : (a->sub != NULL) - (b->sub != NULL);
    return strcmp(a->sub, b->sub);
}

/* whether a command of the sets added takes the name of d: the same subcommand, or none on either side */
static bool c_taken(const dgx_tcl_t *tcl, const dgx_tcl_command_t *d)
{
    uint32_t first, n;
    for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
        for (n = set_range(s, d->name, strlen(d->name), &first); n--; first++) {
            const dgx_tcl_command_t *e = set_command(s, first);
            if (!d->sub || !e->sub || !strcmp(e->sub, d->sub)) return true;
        }
    return false;
}

/*
 * Whether the words of a command of a set from first on are of it: no
 * object of an instance, which only the first word of a subcommand of a
 * class is, and paths of its classes.
 */
static bool words_of_set(const dgx_tcl_commands_t *set, const dgx_tcl_command_t *d, uint32_t first)
{
    for (uint32_t i = first; i < d->nwords; i++) {
        const dgx_tcl_word_t *w   = &d->words[i];
        bool                  own = false;
        if (w->kind == DGX_TCL_SELF) return false;
        if (w->kind != DGX_TCL_NEW) continue;
        for (uint32_t k = 0; k < set->nclasses; k++)
            own = own || set->classes[k] == w->cls;
        if (!own) return false;
    }
    return true;
}

/* why a class of a set cannot be added: NULL when it can; its name and its subcommands checked as a description is */
static COLD const char *class_refused(const dgx_tcl_t *tcl, const dgx_tcl_commands_t *set, uint32_t k)
{
    const dgx_tcl_class_t *cls = set->classes[k];
    if (!cls || !dgxt_type_name_ok(cls->name) || !cls->type) return "a class needs a name of letters, digits and _, and a type";
    if (dgxt_class_find(tcl, cls->name, strlen(cls->name), NULL)) return "a class of the name is there already";
    for (uint32_t j = 0; j < k; j++)
        if (!strcmp(set->classes[j]->name, cls->name)) return "two classes of the set have the name";
    for (uint32_t i = 0; i < cls->count; i++) {
        const dgx_tcl_command_t *d = &cls->subs[i];
        if (!d->sub || !d->nwords || d->nwords > DGX_TCL_WORDS_MAX || d->words[0].kind != DGX_TCL_SELF || d->words[0].cls != cls)
            return "a subcommand of a class has a name, and its instance of that class as its first word";
        if (!words_of_set(set, d, 1)) return "a subcommand has the object of an instance past its first word, or makes one of a class not of the set";
        if (i && strcmp(cls->subs[i - 1].sub, d->sub) >= 0) return "its subcommands are out of the order of their names";
    }
    /* a class of objects, which a build that keeps them takes */
    if (!cls->ctor) return NULL;
    return dgxt_build.objects ? dgxt_build.objects->refuse(tcl, set, k) : "a class of objects, which this firmware leaves out";
}

/* dgxt_object_ops_t::refuse */
static COLD const char *ctor_refused(const dgx_tcl_t *tcl, const dgx_tcl_commands_t *set, uint32_t k)
{
    const dgx_tcl_class_t *cls = set->classes[k];
    for (uint32_t i = 0; i < cls->count; i++)
        if (!strcmp(cls->subs[i].sub, "destroy")) return "destroy is a method every object has, which a class of objects describes not";
    /* its constructor, by its name alone, takes the name of the object first; no command has its name nor makes it */
    const dgx_tcl_command_t *c = cls->ctor;
    if (c->sub || strcmp(c->name, cls->name) || !c->nwords || c->nwords > DGX_TCL_WORDS_MAX || c->words[0].kind != DGX_TCL_NEW ||
        c->words[0].cls != cls || (c->words[0].flags & DGX_TCL_WORD_OPTIONAL) || !words_of_set(set, c, 1))
        return "the constructor of a class has its name, and the name of its object as its first word, and no other";
    for (uint32_t j = 1; j < c->nwords; j++)
        if (c->words[j].kind == DGX_TCL_NEW)
            return "the constructor of a class has its name, and the name of its object as its first word, and no other";
    if (dgxt_c_named(tcl, cls->name, strlen(cls->name)) || table_find(tcl->cmds, tcl->cmds_size, cls->name, strlen(cls->name)))
        return "a class of objects is a command by its name, which another command has";
    for (uint32_t i = 0; i < set->count; i++) {
        if (!strcmp(set->commands[i].name, cls->name)) return "a class of objects is a command by its name, which another command has";
        for (uint32_t j = 0; j < set->commands[i].nwords; j++)
            if (set->commands[i].words[j].kind == DGX_TCL_NEW && set->commands[i].words[j].cls == cls)
                return "the objects of a class with a constructor are made by it, and no command makes them at paths";
    }
    return NULL;
}

COLD dgx_tcl_status_t dgx_tcl_add_commands(dgx_tcl_t *tcl, const dgx_tcl_commands_t *set, void *ctx)
{
    dgxt_mem_t *m      = tcl->config.memory;
    uint32_t    n      = set->count;
    bool        sorted = true;
    for (uint32_t k = 0; k < set->nclasses; k++) {
        const char *why = class_refused(tcl, set, k);
        if (!why) continue;
        const char *parts[] = {"commands not added: the class \"", set->classes[k] ? set->classes[k]->name : "", "\": ", why};
        return dgxt_refuse(tcl, parts, sizeof parts / sizeof parts[0]);
    }
    /* a table written by hand is checked as a description is; a command there already, from another set or as a procedure, or twice */
    for (uint32_t i = 0; i < n; i++) {
        const dgx_tcl_command_t *d = &set->commands[i];
        if (d->nwords > DGX_TCL_WORDS_MAX) return refuse_set(tcl, "", d, " has more than 64 words");
        if (dgxt_core_find(d->name, strlen(d->name)) >= 0) return refuse_set(tcl, "", d, " is a core command and cannot be redefined");
        for (uint32_t j = 0; j < i; j++)
            if (!strcmp(set->commands[j].name, d->name) && (!d->sub || !set->commands[j].sub || !strcmp(set->commands[j].sub, d->sub)))
                return refuse_set(tcl, "", d, " is described twice in the set");
        if (dgxt_command_find(tcl, d->name, strlen(d->name)) || c_taken(tcl, d)) return refuse_set(tcl, "there is already ", d, "");
        /* nor an object of the scripts, which a call by its reference finds before any command (invoke_dyn()) */
        if (dgxt_build.objects && dgxt_build.objects->named(tcl, d->name, strlen(d->name)))
            return refuse_set(tcl, "", d, " is the name of an object");
        /* the adapters dgx_tclc makes keep them for such a word */
        for (uint32_t j = 0; !&dgxt_wide_ops && j < d->nwords; j++)
            if (d->words[j].kind == DGX_TCL_INT64) return refuse_set(tcl, "", d, " has a word int64, and the build leaves the integers of 64 bits out");
        if (!words_of_set(set, d, 0)) return refuse_set(tcl, "", d, " has the object of an instance, or makes one of a class not of the set");
        sorted = sorted && (!i || command_order(&set->commands[i - 1], d) < 0);
    }
    if (!sorted && n > UINT16_MAX) return refuse_set(tcl, "a table out of the order of its names has more than 65535 commands", NULL, "");
    /* one owner for an interpreter, its description whole: a build that leaves the fields of an owner out loads no module that uses them */
    const dgx_tcl_owner_t *o = set->owner;
    if (o && tcl->owner) return refuse_set(tcl, "another set added has an owner already", NULL, "");
    const char *bad = o && dgxt_build.owner ? dgxt_build.owner->refuse(o) : NULL;
    if (bad) return refuse_set(tcl, bad, NULL, "");

    /* the record of the set; a table out of order gets the order of its commands, sorted here */
    dgxt_set_t *rec   = dgxt_alloc(m, sizeof *rec);
    uint16_t   *order = sorted ? NULL : dgxt_alloc(m, n * sizeof *order);
    if (!rec || (!sorted && !order)) {
        if (rec) dgxt_free(m, rec, sizeof *rec);
        if (order) dgxt_free(m, order, n * sizeof *order);
        return refuse_set(tcl, "out of memory", NULL, "");
    }
    for (uint32_t i = 0; order && i < n; i++) {
        uint32_t at = i;
        for (; at && command_order(&set->commands[order[at - 1]], &set->commands[i]) > 0; at--)
            order[at] = order[at - 1];
        order[at] = (uint16_t)i;
    }
    *rec = (dgxt_set_t){
        .next = tcl->sets, .commands = set->commands, .count = n, .ctx = ctx, .order = order, .classes = set->classes, .nclasses = set->nclasses,
        .old = set->old};
    tcl->sets = rec;
    if (o) tcl->owner = o;
    return DGX_TCL_OK;
}

/* ---- What commands in C read and ask ---- */

DGXT_USTR_CONST(not_kept_text, "a variable given to another command cannot be used here unless it is kept");
DGXT_USTR_CONST(let_go_text, "a variable let go cannot be used");

dgx_tcl_var_t dgx_tcl_word_var(const dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    /* the call it was given to, told apart by its number: the variable is found in the frame of its caller while it runs */
    dgx_tcl_var_t v = {.name = *w, .x = call->x, .call = call->id, .keep = NULL};
    return v;
}

void dgxt_ctx_own(dgx_tcl_t *tcl, dgxt_ctx_t *own)
{
    memset(own, 0, sizeof *own);
    own->tcl = tcl;
}

void dgxt_ctx_own_end(dgxt_ctx_t *own)
{
    dgxt_mem_t *m = mem_of(own);
    dgxt_drop(m, own->edetail);
    dgxt_drop(m, own->einfo);
    dgxt_drop(m, own->ropts);
}

/* an operation on the global variable of one kept, or on its field, in context x */
static int32_t kept_op(dgxt_ctx_t *x, const dgxt_keep_t *k, dgxt_var_op_t op, dgxt_value_t *vals, uint32_t n, dgxt_value_t *out)
{
    dgxt_var_t *g  = k->var;
    vname_t     nm = {g->entry.name, g->entry.len, dgxt_value_none()};
    ref_t       r;
    ref_follow(&g->value, g, &r);
    /* the value written is not the result of a command its traces could change */
    if (!k->flen) return ref_op(x, op, &r, &nm, vals, n, DGXT_VAR_ASIDE, out);
    nm.field = dgxt_value_ctext(k->field, k->flen);
    return part_op(x, op, &r, &nm, k->field, k->flen, vals, n, DGXT_VAR_ASIDE, out);
}

/*
 * An operation on a variable a command was given: in the frame of the
 * caller of the command, which must be the call that runs; or, for one
 * kept, on the global variable, which its record gives a field of when it
 * has one, at any time. Outside a command it is done in a context of its
 * own on the stack of C, which takes the code of an error and nothing else.
 */
int32_t dgxt_cvar_op(dgx_tcl_t *tcl, const dgx_tcl_var_t *var, dgxt_var_op_t op, dgxt_value_t *vals, uint32_t n, dgxt_value_t *out)
{
    dgx_tcl_call_t *call = tcl->call;
    if (var->keep) {
        const dgxt_keep_t *k = dgxt_keep_of(tcl, var);
        if (!k) {
            *out = dgxt_value_ustr(&let_go_text.ustr);
            return DGX_TCL_ERROR;
        }
        if (call) return kept_op(call->x, k, op, vals, n, out);
        dgxt_ctx_t own;
        dgxt_ctx_own(tcl, &own);
        int32_t c = kept_op(&own, k, op, vals, n, out);
        dgxt_ctx_own_end(&own);
        return c;
    }
    /* the command that was given it runs */
    if (!call || var->x != call->x || var->call != call->id) {
        *out = dgxt_value_ustr(&not_kept_text.ustr);
        return DGX_TCL_ERROR;
    }
    dgxt_ctx_t *x   = call->x;
    uint16_t    now = x->frame;
    x->frame        = (uint16_t)caller_of(call);
    int32_t c       = dgxt_var_named(x, op, var->name, vals, n, DGXT_VAR_ASIDE, out);
    x->frame        = now;
    return c;
}

/*
 * Holds a variable a command was given past it: the global variable it
 * names, which a local cannot be, or a field of one, a local that stands
 * for one through upvar too.
 */
COLD int32_t dgxt_cvar_keep(dgx_tcl_call_t *call, dgx_tcl_var_t *var, dgxt_value_t *out)
{
    dgxt_ctx_t *x = call->x;
    dgxt_text_t t;
    ref_t       r;
    if (var->keep) {
        if (dgxt_keep_of(call->tcl, var)) return DGX_TCL_OK;
        *out = dgxt_value_ustr(&let_go_text.ustr);
        return DGX_TCL_ERROR;
    }
    if (var->x != x || var->call != call->id) {
        *out = dgxt_value_ustr(&not_kept_text.ustr);
        return DGX_TCL_ERROR;
    }
    if (dgxt_text_of(mem_of(x), var->name, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    size_t   field = field_at(t.bytes, t.len);
    uint16_t now   = x->frame;
    x->frame       = (uint16_t)caller_of(call);
    int32_t c      = resolve(x, t.bytes, field ? field - 1 : t.len, true, false, &r, out);
    x->frame       = now;
    if (c) return c;
    if (!r.global || (r.field && field) || r.cell != &r.global->value)
        return dgxt_fail(x, out, "can't keep \"", t.bytes, t.len, "\": only a global variable, or a field of one, can be kept");
    dgxt_keep_t *k = r.field ? dgxt_keep_new(call->tcl, r.global, var->name, r.field->name, r.field->len)
                             : dgxt_keep_new(call->tcl, r.global, var->name, t.bytes + field, field ? t.len - field - 1 : 0);
    if (!k) return dgxt_fail_nomem(out);
    var->keep = k;
    var->call = k->id;
    var->x    = NULL;
    return DGX_TCL_OK;
}

/* asks to run a body or an expression, kind its block, which must be one of the caller; else the error, in place of the result set */
static dgx_tcl_status_t ask_run(dgx_tcl_call_t *call, dgx_tcl_value_t code, uint8_t kind)
{
    dgxt_mem_t *m   = mem_of(call->x);
    const char *why = kind == DGXT_BLOCK_BODY && code.kind == DGXT_EMPTY ? NULL : body_misplaced(call->x, caller_of(call), code, kind);
    if (why) {
        dgxt_value_t r;
        int32_t      c =
            dgxt_fail(call->x, &r, kind == DGXT_BLOCK_BODY ? "cannot run the body: " : "cannot evaluate the expression: ", why, strlen(why), NULL);
        dgxt_drop(m, call->out);
        call->out = r;
        return (dgx_tcl_status_t)c;
    }
    dgxt_drop(m, call->asked);
    call->ask   = DGXT_ASK_RUN;
    call->asked = dgxt_ref(code);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_run(dgx_tcl_call_t *call, dgx_tcl_body_t body)
{
    return ask_run(call, body.value, DGXT_BLOCK_BODY);
}

dgx_tcl_status_t dgx_tcl_eval(dgx_tcl_call_t *call, dgx_tcl_expr_t expr)
{
    return ask_run(call, expr.value, DGXT_BLOCK_EXPR);
}

/* a core command with the n words from cell words; its result replaces the cells from result up */
DGXT_HOT DGXT_NEAR static int32_t invoke_core(dgxt_ctx_t *x, uint32_t core, uint32_t words, uint32_t n, uint32_t result, dgxt_value_t *out)
{
    const dgxt_core_info_t *ci = &dgxt_core[core];
    if (n < ci->min || (ci->max != DGXT_CORE_ANY && n > ci->max)) {
        char text[DGXT_USAGE_MAX];
        dgxt_core_usage((dgxt_core_t)core, text);
        return coded(x, fail_text(x, out, text), out, DGXT_EC_WRONGARGS);
    }
    dgxt_value_t r;
    int32_t      c = dgxt_core_fns[core](x, &x->cells[words], n, &r);
    if (c) {
        *out = r;
        return c;
    }
    drop_cells(x, result, words + n);
    x->cells[result] = r;
    x->sp            = result + 1;
    /* a command that paused its context, as after does, gives its result now */
    return x->state == DGXT_CTX_READY ? DGX_TCL_OK : DGXT_PAUSED;
}

/* ---- Text compiled while the scripts run ---- */

static void log_paren(dgxt_ctx_t *x, dgxt_value_t msg, const char *a, const char *b, size_t blen, const char *c, bool line);

#if DGXT_COMPILER
/*
 * The code of a module the compiler on the chip made, which runs as a body
 * in the variables of the frame that called it, through a command of the
 * interpreter that asks for it: the module is counted as running
 * meanwhile, and an error that leaves it is placed at that call.
 */
static dgx_tcl_status_t run_made(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    dgxt_module_t *md = w[0].mod;
    dgxt_ctx_t    *x  = call->x;
    if (!call->entry) {
        dgx_tcl_status_t c = dgx_tcl_run(call, (dgx_tcl_body_t){w[0]});
        if (c == DGX_TCL_OK) md->runs++;
        return c;
    }
    md->runs--;
    /* the place of an error and of the last one a catch took lie in the module, which may go now */
    x->ereplace = call->code == DGX_TCL_ERROR && call->entry != DGX_TCL_ENTRY_CANCEL;
    if (x->ereplace && call->ctx && call->result.kind != DGXT_NONE) log_paren(x, call->result, (const char *)call->ctx, "", 0, "", true);
    if (x->opt_file && (const uint8_t *)x->opt_file >= md->unit.base && (const uint8_t *)x->opt_file < md->unit.base + md->unit.size)
        x->opt_file = NULL;
    if (x->tcl->compiler) x->tcl->compiler->done(x->tcl, md);
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->code == DGX_TCL_OK) return dgx_tcl_return_value(call, call->result);
    return call->code;
}

/*
 * The command that runs code compiled while the scripts run; its ctx is
 * the line it adds to the chain of an error that leaves the code, with the
 * line of the error in it: of eval, or of the body of foreach or lmap from
 * a substitution; none for a command that takes scripts, whose own lines
 * the code says.
 */
static const dgx_tcl_command_t made_command   = {.name = "eval", .sub = NULL, .words = NULL, .fn = run_made, .sig = 0, .nwords = 1};
static const dgxt_native_t     made_native    = {&made_command, NULL};
static const dgxt_native_t     eval_native    = {&made_command, (void *)"\"eval\" body"};
static const dgxt_native_t     up_list_native = {&made_command, (void *)"\"uplevel\" body"};
static const dgxt_native_t     foreach_native = {&made_command, (void *)"\"foreach\" body"};
static const dgxt_native_t     lmap_native    = {&made_command, (void *)"\"lmap\" body"};

/* how eval, called at the instruction the frame on top goes on after, runs its text: as the body of foreach or lmap, or as eval */
static const dgxt_native_t *eval_way(dgxt_ctx_t *x)
{
    const dgxt_value_t *h = frame_at(x, x->frame);
    if (f_kind(h) == DGXT_FRAME_NATIVE) return &eval_native;
    const dgxt_unit_t  *u    = &f_mod(h)->unit;
    const dgxt_block_t *b    = &u->blocks[f_block(h)];
    const dgxt_range_t *r    = dgxt_block_ranges(u, b);
    uint32_t            addr = f_pc(h) - 1u;
    for (uint32_t i = 0; i < b->nranges; i++)
        if (r[i].kind == DGXT_RANGE_INFO && r[i].start <= addr && addr < r[i].end) {
            if (r[i].what == DGXT_INFO_FOREACH_TEXT) return &foreach_native;
            if (r[i].what == DGXT_INFO_LMAP_TEXT) return &lmap_native;
        }
    return &eval_native;
}
#endif

static int32_t   invoke_dyn(dgxt_ctx_t *x, uint32_t n, uint8_t how, dgxt_value_t *out);
static COLD void log_eval_list(dgxt_ctx_t *x, dgxt_value_t list, dgxt_value_t msg);
static COLD void log_list(dgxt_ctx_t *x, dgxt_value_t list, dgxt_value_t msg, const char *label);
static COLD void log_list_now(dgxt_ctx_t *x, dgxt_value_t list, dgxt_value_t msg, const char *label);
static void      called_keeps(dgxt_ctx_t *x, uint32_t r, uint8_t how, dgxt_value_t words);
static int32_t   eval_framed(dgxt_ctx_t *x, uint32_t first, dgxt_value_t list, dgxt_value_t *out);

/* the lines Tcl adds as an error leaves the script of eval and that of uplevel, each with the line of the error in it */
static const char eval_label[] = "\"eval\" body", uplevel_label[] = "\"uplevel\" body";

/* that of the command which ran a list as one command, by how it called a procedure of the list */
static inline const char *list_label(uint8_t how)
{
    return how == HOW_UP_LIST ? uplevel_label : eval_label;
}
#if DGXT_COMPILER
static COLD bool made_failed(dgxt_ctx_t *x, const dgxt_compile_error_t *e, const dgxt_text_t *t, const char *label, dgxt_value_t msg);
#endif

/* the bit of the count of words given to the function of eval from which how it is called lies (dgxt_core_eval()) */
#define EVAL_HOW 24

/* a core command by its name; eval, which the turns of a loop whose body comes from a substitution call, first */
static int core_named(const dgxt_text_t *t)
{
    return t->len == 4 && !memcmp(t->bytes, "eval", 4) ? DGXT_CORE_EVAL : dgxt_core_find(t->bytes, t->len);
}

/*
 * A core command that takes scripts, named when it runs, with the n words
 * from cell first, its name the first (code.h, INVOKE_DYN), called as how
 * says: eval of a list runs the list as one command; eval of any other
 * text, and any other such command, written as the list of its words, is
 * compiled now by the compiler on the chip, and runs in the variables of
 * the frame that called it. The command of a list is called at once, from
 * the frame that called eval, so a procedure gets its frame there, and an
 * error is told of as Tcl tells of the command of a list where the command
 * ends. Two lists run from frames of their own instead (eval_framed()):
 * one whose command is eval, as the stack of C is not to grow with lists
 * of eval in one another, and each of them is told of in the chain of an
 * error; and the list of an eval called in place of a procedure, by
 * tailcall, whose words the chain quotes after the list, which the frame
 * of a command keeps (called_keeps()).
 */
static COLD int32_t run_text(dgxt_ctx_t *x, uint32_t core, uint32_t first, uint32_t n, uint8_t how, dgxt_value_t *out)
{
    dgxt_mem_t  *m = mem_of(x);
    dgxt_value_t text, list;
    int32_t      c = DGX_TCL_OK;
#if DGXT_COMPILER
    /* a command of a list eval ran is told of as of a text of eval, else as the command that ran it */
    const dgxt_native_t *way = core == DGXT_CORE_EVAL ? eval_way(x)
                             : how == HOW_EVAL_LIST   ? &eval_native
                             : how == HOW_UP_LIST     ? &up_list_native
                                                      : &made_native;
#endif
    /* not a loop: it runs once, and is left where the text is to be compiled */
    while (core == DGXT_CORE_EVAL) {
        if (n < 2) {
            char usage[DGXT_USAGE_MAX];
            dgxt_core_usage(DGXT_CORE_EVAL, usage);
            return coded(x, fail_text(x, out, usage), out, DGXT_EC_WRONGARGS);
        }
        /* the words joined as concat joins them, which a build that keeps only the commands its modules call may leave out */
        if (n == 2) text = dgxt_ref(x->cells[first + 1]);
        else if (!dgxt_core_fns[DGXT_CORE_CONCAT]) {
            c = dgxt_fail(x, out, "cannot run eval of several words: the firmware leaves out concat, as no script of its build calls it", NULL, 0,
                          NULL);
            return c;
        } else if ((c = dgxt_core_fns[DGXT_CORE_CONCAT](x, &x->cells[first + 1], n - 1, &text))) {
            *out = text;
            return c;
        }
        /* with the compiler, only a list with no text of its own, as Tcl's pure list, runs as it is: any other text is compiled */
        if (x->tcl->compiler && !(text.kind == DGXT_LIST && text.list->text.kind == DGXT_NONE)) break;
        c = dgxt_as_command(x, text, &list, out);
        if (c || list.kind == DGXT_NONE) break;
        dgxt_drop(m, text);
        if (dgxt_list_count(list)) {
            dgxt_text_t t;
            if (dgxt_text_of(m, dgxt_list_item(list, 0), &t) != DGXT_OK) {
                dgxt_drop(m, list);
                return dgxt_fail_nomem(out);
            }
            if (core_named(&t) == DGXT_CORE_EVAL || how == HOW_TAILCALL || how_list(how)) return eval_framed(x, first, list, out);
        }
        /* the list in place of the words, then its elements */
        drop_cells(x, first, x->sp);
        x->cells[first]    = list;
        x->sp              = first + 1;
        dgxt_value_t whole = dgxt_ref(list);
        if ((c = spread(x, &n, out)) || !n) {
            dgxt_drop(m, whole);
            if (c) return c;
            x->cells[x->sp++] = dgxt_value_empty();
            return DGX_TCL_OK;
        }
        c = invoke_dyn(x, n, HOW_EVAL_LIST, out);
        if (c == DGX_TCL_ERROR) log_eval_list(x, whole, *out);
        else if (c <= 0) called_keeps(x, first, HOW_EVAL_LIST, whole);
        dgxt_drop(m, whole);
        return c;
    }
    if (core == DGXT_CORE_EVAL && c) {
        dgxt_drop(m, text);
        return c;
    }
    /* a command of the core that takes scripts is the script of itself, written as a list */
    if (core != DGXT_CORE_EVAL && dgxt_list_new(m, &x->cells[first], n, &text) != DGXT_OK) return dgxt_fail_nomem(out);
    if (!x->tcl->compiler) {
        /* eval of a text that is no list, quoted as far as an error quotes; a command by its name */
        static const char eval_text[] = "...\" with eval: a text that is no list needs the compiler on the chip, DGX_TCL_COMPILER";
        dgxt_text_t       t;
        if (dgxt_text_of(m, core == DGXT_CORE_EVAL ? text : x->cells[first], &t) != DGXT_OK) c = dgxt_fail_nomem(out);
        else if (core != DGXT_CORE_EVAL)
            c = dgxt_fail(x, out, "cannot run \"", t.bytes, t.len,
                          "\" by a name known only at run time without the compiler on the chip, DGX_TCL_COMPILER");
        else {
            size_t q = dgxt_quote_limit(t.bytes, t.len);
            c        = dgxt_fail(x, out, "cannot run \"", t.bytes, q, q < t.len ? eval_text : eval_text + 3);
        }
        dgxt_drop(m, text);
        return c;
    }
#if DGXT_COMPILER
    dgxt_value_t         code;
    dgxt_compile_error_t err;
    dgxt_text_t          t;
    uint8_t              made = f_kind(frame_at(x, var_frame(x, x->frame))) == DGXT_FRAME_PROC ? DGXT_MADE_NAMED : DGXT_MADE_GLOBAL;
    if (core != DGXT_CORE_EVAL) made |= DGXT_MADE_COMMAND;
    c = x->tcl->compiler->code(x, text, made, &code, &err, out);
    if (c == DGX_TCL_ERROR && !is_nomem(out) && dgxt_text_peek(text, &t) && !made_failed(x, &err, &t, (const char *)way->ctx, *out)) {
        dgxt_drop(m, *out);
        dgxt_fail_nomem(out);
    }
    dgxt_drop(m, text);
    if (c) return c;
    /* the words give way to the code, which a command of the interpreter runs */
    drop_cells(x, first, x->sp);
    x->cells[first] = code;
    x->sp           = first + 1;
    return call_native(x, way, first, 1, first, out);
#else
    return DGX_TCL_ERROR;
#endif
}

/*
 * The function of eval in the table of the core commands, which only the
 * call of a command by its name calls (invoke_dyn()), for one that takes
 * scripts: its words after its name, which lies under them. n is the count
 * of the words and, from bit EVAL_HOW up, how the command is called: by
 * the instruction, as the command of a list, or in place of a procedure.
 * Everything that runs a text or a list so is reached from here alone, so
 * a firmware whose scripts call no eval leaves it out.
 */
int32_t dgxt_core_eval(dgxt_ctx_t *x, dgxt_value_t *words, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    uint32_t    first = (uint32_t)(words - x->cells) - 1u;
    uint8_t     how   = (uint8_t)(n >> EVAL_HOW);
    n &= (1u << EVAL_HOW) - 1u;
    if (dgxt_text_of(mem_of(x), x->cells[first], &t) != DGXT_OK) return dgxt_fail_nomem(out);
    return run_text(x, (uint32_t)core_named(&t), first, n + 1, how, out);
}

/* ---- uplevel ---- */

/*
 * uplevel runs its script as the body of a command of the interpreter,
 * whose frame lies above the words and under the frame of the body, as
 * those of a command in C that asked for a body do. The frame of the body
 * is marked HOW_UPLEVEL and names the frame of the level: var_frame() and
 * level_of() go from it to that frame, so the variables the body names,
 * info level, upvar and an uplevel inside it are those of the level,
 * and a procedure the body calls is one level above it. What the body
 * ends with, a result or an exception, break and continue too, is what
 * uplevel ends with at its call. The code is one of three:
 *
 *   - a body of the module that calls it, compiled to find its variables
 *     by their names (DGXT_BLOCK_NAMED), for a script written as it is;
 *   - block 0 of a module the compiler on the chip made of a text when
 *     uplevel ran, which is counted as running meanwhile, as that of eval;
 *   - the body of the runner of lists, for a list with no text of its
 *     own, which runs as one command: the frame is put at the DONE of the
 *     runner and the command called from it at once, as eval calls the
 *     command of its list, so its result lands on the stack of that frame,
 *     and a procedure gets its frame above it. Its error is told of as Tcl
 *     tells of the command of a list, where the command ends: at once, in
 *     the frame of a procedure (HOW_UP_LIST), or in that of a command in C
 *     that asked for something (called_keeps()). A list of eval or of
 *     uplevel is called by the INVOKE_DYN_X of the runner instead, as the
 *     stack of C is not to grow with the nesting of such lists, and told
 *     of when the body ends.
 *
 * The words of the command are the code and, for a list, the list, else
 * the empty string.
 */

/* whether the code of uplevel is a text compiled for it when it ran, block 0 of its module */
static inline bool up_made(dgxt_value_t code)
{
    return code.mod->made && !code.aux16;
}

/* whether it is the list of the second word, which the runner stands for */
static inline bool up_list(dgxt_value_t code)
{
    return code.mod == &dgxt_list_runner;
}

/* the word of state of the command when the INVOKE_DYN_X of the runner calls the command of its list: its error is told of when the body ends */
#define UP_BY_RUNNER 1u

static dgx_tcl_status_t run_up(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    dgxt_module_t *md = w[0].mod;
    dgxt_ctx_t    *x  = call->x;
    if (!call->entry) {
        /* asked for as it is: the code was found fit for the frame of the level, which is not the caller dgx_tcl_run() would hold it to */
        dgxt_drop(mem_of(x), call->asked);
        call->ask   = DGXT_ASK_RUN;
        call->asked = dgxt_ref(w[0]);
        if (up_made(w[0])) md->runs++;
        return DGX_TCL_OK;
    }
    bool error = call->code == DGX_TCL_ERROR && call->entry != DGX_TCL_ENTRY_CANCEL;
    if (up_made(w[0])) md->runs--;
    /*
     * An error that began in a text compiled when it ran, which may go now, or at the command of the list itself, is
     * placed at the call of uplevel; one of a body of the module, or of a procedure the list called, where it began.
     */
    x->ereplace = error && (up_made(w[0]) || (up_list(w[0]) && x->err_mod == md && !x->err_file));
    if (error && call->result.kind != DGXT_NONE) {
        /* a list is told of where its command ended, but for one of eval or of uplevel, which the runner called */
        if (!up_list(w[0])) log_paren(x, call->result, (const char *)call->ctx, "", 0, "", true);
        else if (call->state == UP_BY_RUNNER) log_list(x, w[1], call->result, (const char *)call->ctx);
    }
    if (up_made(w[0])) {
        /* the place of the last error a catch took lies in the module, which may go */
        if (x->opt_file && within(md, x->opt_file)) x->opt_file = NULL;
        if (x->tcl->compiler) x->tcl->compiler->done(x->tcl, md);
    }
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->code == DGX_TCL_OK) return dgx_tcl_return_value(call, call->result);
    return call->code;
}

static const dgx_tcl_command_t up_command = {.name = "uplevel", .sub = NULL, .words = NULL, .fn = run_up, .sig = 0, .nwords = 2};
static const dgxt_native_t     up_native  = {&up_command, (void *)(uintptr_t)uplevel_label};

/* the same command for a list that eval runs from frames of its own (eval_framed()), told of as the script of eval */
static const dgx_tcl_command_t eval_command       = {.name = "eval", .sub = NULL, .words = NULL, .fn = run_up, .sig = 0, .nwords = 2};
static const dgxt_native_t     eval_frames_native = {&eval_command, (void *)(uintptr_t)eval_label};

/*
 * The list of the frame of a body on top, put up for it over the frame of
 * the command that runs it (run_up()), runs as one command, called as how
 * says, HOW_EVAL_LIST or HOW_UP_LIST. The list goes on the stack of the
 * frame, where the runner takes it. A list of eval or of uplevel is left
 * to the INVOKE_DYN_X of the runner, so that lists inside lists nest frames
 * and no calls of C. Any other command is called from the frame here,
 * which goes on at the DONE of the runner. An exception the command gave
 * at once is that of the command that ran the list: the two frames end
 * here, as nothing is to be told to it.
 */
static int32_t list_run(dgxt_ctx_t *x, dgxt_value_t list, uint8_t how, dgxt_value_t *out)
{
    dgxt_value_t *h     = frame_at(x, x->frame);
    uint32_t      count = 0, r = x->sp;
    dgxt_text_t   t;
    int32_t       c;
    int           core = dgxt_text_of(mem_of(x), dgxt_list_item(list, 0), &t) == DGXT_OK ? core_named(&t) : DGXT_CORE_EVAL;
    x->cells[x->sp++]  = dgxt_ref(list);
    if (core == DGXT_CORE_EVAL || core == DGXT_CORE_UPLEVEL) {
        h[1].aux16                     = RUNNER_CALL_PC;
        frame_at(x, f_prev(h))[3].word = UP_BY_RUNNER;
        return DGX_TCL_OK;
    }
    h[1].aux16 = LIGHT_RUNNER_PC;
    if (!(c = spread(x, &count, out))) {
        c = invoke_dyn(x, count, how, out);
        if (c == DGX_TCL_ERROR) log_list_now(x, list, *out, list_label(how));
        else if (c <= 0) called_keeps(x, r, how, list);
    }
    if (c > 0) {
        frame_pop(x);
        frame_pop(x);
    }
    return c;
}

/*
 * eval runs a list, which it takes over, from frames of its own, as
 * uplevel runs one: the frame of a command of the interpreter in place of
 * the words from cell first, and over it that of the body of the runner
 * of lists, which shares the variables of the frame that called eval.
 */
static int32_t eval_framed(dgxt_ctx_t *x, uint32_t first, dgxt_value_t list, dgxt_value_t *out)
{
    int32_t c;
    drop_cells(x, first, x->sp);
    x->cells[first]     = (dgxt_value_t){.kind = DGXT_CODE, .aux16 = RUNNER_BODY, .mod = (dgxt_module_t *)&dgxt_list_runner};
    x->cells[first + 1] = list;
    x->sp               = first + 2;
    if ((c = call_native(x, &eval_frames_native, first, 2, first, out))) return c;
    return list_run(x, list, HOW_EVAL_LIST, out);
}

/* the error of uplevel with no words, or with a level and no script */
static COLD int32_t fail_up_words(dgxt_ctx_t *x, dgxt_value_t *out)
{
    char usage[DGXT_USAGE_MAX];
    dgxt_core_usage(DGXT_CORE_UPLEVEL, usage);
    return coded(x, fail_text(x, out, usage), out, DGXT_EC_WRONGARGS);
}

/*
 * uplevel ?level? arg ?arg ...?, its words after its name, which lies
 * under them (code.h, INVOKE_DYN). The level is read as Tcl reads it: the
 * first word, when it is one; a word that is none is the first of the
 * script, at level 1; one word that is a list of several elements with no
 * text of its own is the script, never read as a level. Several words of
 * a script are joined as concat joins them.
 */
COLD int32_t dgxt_core_uplevel(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m     = mem_of(x);
    uint32_t     first = (uint32_t)(w - x->cells) - 1u, now = level_of(x, x->frame), skip = 0;
    int64_t      level = (int64_t)now - 1;
    dgxt_text_t  t     = {.bytes = "1", .len = 1};
    dgxt_value_t script, code = dgxt_value_none(), list = dgxt_value_none();
    int32_t      c = DGX_TCL_OK;
    *out           = dgxt_value_empty();
    if (!n) return fail_up_words(x, out);
    /* a list as its elements made it, before the reading of a level gives it a text */
    bool pure = w[0].kind == DGXT_LIST && w[0].list->text.kind == DGXT_NONE;
    if (!(n == 1 && pure && dgxt_list_count(w[0]) > 1)) {
        if (dgxt_text_of(m, w[0], &t) != DGXT_OK) return dgxt_fail_nomem(out);
        level_kind_t kind = parse_level(&t, now, &level);
        if (kind == LEVEL_BAD) return fail_level(x, out, t.bytes, t.len, DGXT_EC_LEVEL);
        if (kind == LEVEL_GIVEN) skip = 1;
        else t = (dgxt_text_t){.bytes = "1", .len = 1};
    }
    if (level < 0 || level > now) return fail_level(x, out, t.bytes, t.len, DGXT_EC_LEVEL);
    if (skip == n) return fail_up_words(x, out);
    uint32_t target = frame_of_level(x, (uint32_t)level, now);

    if (n - skip == 1) {
        script = dgxt_ref(w[skip]);
        if (skip) pure = script.kind == DGXT_LIST && script.list->text.kind == DGXT_NONE;
    } else if (!dgxt_core_fns[DGXT_CORE_CONCAT]) {
        return dgxt_fail(x, out, "cannot run uplevel of several words: the firmware leaves out concat, as no script of its build calls it", NULL, 0,
                         NULL);
    } else {
        if ((c = dgxt_core_fns[DGXT_CORE_CONCAT](x, &w[skip], n - skip, &script))) {
            *out = script;
            return c;
        }
        pure = script.kind == DGXT_LIST && script.list->text.kind == DGXT_NONE;
    }

    if (script.kind == DGXT_CODE) {
        /* a body of the module, as the compiler writes one for a script written as it is; no other code is a script */
        const dgxt_block_t *b = &script.mod->unit.blocks[script.aux16];
        if (b->kind == DGXT_BLOCK_BODY && (b->flags & DGXT_BLOCK_NAMED)) code = script;
        else c = fail_text(x, out, "cannot run the body: it runs only where it is written");
    } else if (script.kind == DGXT_EMPTY) {
        /* nothing to run */
    } else if (pure || !x->tcl->compiler) {
        /* a list as it is; without the compiler, a text that reads as a list too, as eval runs one */
        if (!(c = dgxt_as_command(x, script, &list, out)) && list.kind == DGXT_NONE) {
            static const char end[] = "...\" with uplevel: a text that is no list needs the compiler on the chip, DGX_TCL_COMPILER";
            if (dgxt_text_of(m, script, &t) != DGXT_OK) c = dgxt_fail_nomem(out);
            else {
                size_t q = dgxt_quote_limit(t.bytes, t.len);
                c        = dgxt_fail(x, out, "cannot run \"", t.bytes, q, q < t.len ? end : end + 3);
            }
        }
        if (!c && dgxt_list_count(list)) code = (dgxt_value_t){.kind = DGXT_CODE, .aux16 = RUNNER_BODY, .mod = (dgxt_module_t *)&dgxt_list_runner};
    }
#if DGXT_COMPILER
    else {
        /* any other text is compiled now, for the frame of the level: that of a procedure, or the global one */
        dgxt_compile_error_t err;
        uint8_t              made = f_kind(frame_at(x, target)) == DGXT_FRAME_PROC ? DGXT_MADE_NAMED : DGXT_MADE_GLOBAL;
        c                         = x->tcl->compiler->code(x, script, made | DGXT_MADE_UPLEVEL, &code, &err, out);
        if (c == DGX_TCL_ERROR && !is_nomem(out) && dgxt_text_peek(script, &t) && !made_failed(x, &err, &t, uplevel_label, *out)) {
            dgxt_drop(mem_of(x), *out);
            dgxt_fail_nomem(out);
        }
    }
#endif
    if (c || code.kind == DGXT_NONE) {
        /* an error, or a script that is empty: the empty result at once */
        if (script.kind != DGXT_CODE) dgxt_drop(m, script);
        dgxt_drop(m, list);
        if (c) return c;
        drop_cells(x, first, x->sp);
        x->cells[first] = dgxt_value_empty();
        x->sp           = first + 1;
        return DGX_TCL_OK;
    }
    if (script.kind != DGXT_CODE) dgxt_drop(m, script);

    /* the words give way to the code and the list, which the command of the interpreter runs */
    drop_cells(x, first, x->sp);
    x->cells[first]     = code;
    x->cells[first + 1] = list.kind == DGXT_NONE ? dgxt_value_empty() : list;
    x->sp               = first + 2;
    if ((c = call_native(x, &up_native, first, 2, first, out))) return c;
    /* the frame of the body, on top, is told the frame of the level in place of the locals it has none of */
    dgxt_value_t *h = frame_at(x, x->frame);
    h[1].aux8       = BODY_UPLEVEL;
    h[1].i          = (int32_t)(f_prev(h) | target << 16);
    if (list.kind == DGXT_NONE) return DGX_TCL_OK;

    return list_run(x, list, HOW_UP_LIST, out);
}

/* whether a core command with the n words from cell first, its name the first, takes a script: one compiled where it is written, or dict for */
static bool takes_script(dgxt_ctx_t *x, int core, uint32_t first, uint32_t n)
{
    dgxt_text_t t;
    if (dgxt_core[core].flags & DGXT_CORE_COMPILED) return true;
    return core == DGXT_CORE_DICT && n >= 2 && dgxt_text_peek(x->cells[first + 1], &t) && t.len >= 2 && t.len <= 3 && !memcmp(t.bytes, "for", t.len);
}

/* INVOKE_DYN, or how: the n words on top, the name the deepest, looked up now: a core command, a procedure, a command */
static int32_t invoke_dyn(dgxt_ctx_t *x, uint32_t n, uint8_t how, dgxt_value_t *out)
{
    uint32_t     first = x->sp - n;
    dgxt_value_t name  = x->cells[first];
    dgxt_text_t  t;
    /*
     * A live object by its reference, as new gives it, at once: no command has its text, which begins with & or is the
     * name of the object, which no command may take while the object lives. One destroyed, or another reference, is
     * looked for by its text as any name.
     */
    if (name.kind == DGXT_REF && dgxt_build.objects && !(name.ref->flags & (DGXT_OBJECT_DEAD | DGXT_OBJECT_DYING)) &&
        name.ref->text.kind != DGXT_NONE) {
        int32_t r = dgxt_build.objects->call_ref(x, name.ref, first + 1, n - 1, first, how, out);
        if (r != DGXT_NO_OBJECT) return r;
    }
    if (dgxt_text_of(mem_of(x), name, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    /* a procedure or a struct first: it is found by a hash, and none has the name of a core command, which rename and proc refuse */
    const dgxt_command_t *c = dgxt_command_find(x->tcl, t.bytes, t.len);
    if (c) return call(x, c, first + 1, n - 1, first, t.bytes, t.len, how, out);
    int core = core_named(&t);
    if (core >= 0) {
        if (takes_script(x, core, first, n)) {
            /*
             * The function of eval runs them all, kept when a script calls eval (dgx_tcl_build.h): one without it has
             * no compiler. It is told how the command is called above the count of its words (EVAL_HOW).
             */
            if (dgxt_core_fns[DGXT_CORE_EVAL])
                return dgxt_core_fns[DGXT_CORE_EVAL](x, &x->cells[first + 1], (n - 1) | (uint32_t)how << EVAL_HOW, out);
            if (core != DGXT_CORE_EVAL)
                return dgxt_fail(x, out, "cannot run \"", t.bytes, t.len,
                                 "\" by a name known only at run time without the compiler on the chip, DGX_TCL_COMPILER");
        }
        if (!dgxt_core_fns[core]) {
            /* the build keeps only the core commands its scripts call (dgx_tcl_build.h) */
            int32_t c =
                dgxt_fail(x, out, "invalid command name \"", t.bytes, t.len, "\": the firmware leaves it out, as no script of its build calls it");
            dgxt_error_code(x, out, DGXT_EC_COMMAND, t.bytes, t.len, false);
            return c;
        }
        /* one that runs a script in frames of its own puts them up itself, and its result goes to the cell of its name */
        if (dgxt_core[core].flags & DGXT_CORE_DYN) return dgxt_core_fns[core](x, &x->cells[first + 1], n - 1, out);
        return invoke_core(x, (uint32_t)core, first + 1, n - 1, first, out);
    }
    /* an object by its reference, without finding its name */
    if (x->cells[first].kind == DGXT_REF && dgxt_build.objects) {
        int32_t r = dgxt_build.objects->call_ref(x, x->cells[first].ref, first + 1, n - 1, first, how, out);
        if (r != DGXT_NO_OBJECT) return r;
    }
    return call_c_named(x, first + 1, n - 1, first, t.bytes, t.len, how, out);
}

/* PROC: the procedure under its name; a name new to the interpreter drops the links of command names */
static COLD int32_t define_proc(dgxt_ctx_t *x, dgxt_module_t *mod, uint16_t proc, dgxt_value_t *out)
{
    /* a procedure without a name is no command: the names of the module that call it by its number may call it now */
    if (dgxt_unit_proc(&mod->unit, proc)->name == DGXT_NONE16) {
        for (uint32_t i = 0; i < mod->unit.head->nnames; i++)
            if (mod->unit.names[i].kind == DGXT_NAME_OWN && mod->unit.names[i].sig == proc) mod->unit.links[i] = DGXT_OWN_LINK(proc);
        return DGX_TCL_OK;
    }
    const dgxt_ustr_t *s = dgxt_unit_str(&mod->unit, dgxt_unit_proc(&mod->unit, proc)->name);
    /* a command in C may be waiting in a context, which calls it again */
    if (dgxt_c_named(x->tcl, dgxt_ustr_bytes(s), s->len))
        return dgxt_fail(x, out, "\"", dgxt_ustr_bytes(s), s->len, "\" is a command in C and cannot be redefined as a procedure");
    if (dgxt_build.objects && dgxt_build.objects->named(x->tcl, dgxt_ustr_bytes(s), s->len))
        return dgxt_fail(x, out, "\"", dgxt_ustr_bytes(s), s->len, "\" is an object and cannot be redefined as a procedure");
    dgxt_command_t *c = dgxt_command_make(x->tcl, dgxt_ustr_bytes(s), s->len);
    if (!c) return dgxt_fail_nomem(out);
    if (c->mod && c->kind == DGXT_COMMAND_STRUCT)
        return dgxt_fail(x, out, "\"", dgxt_ustr_bytes(s), s->len, "\" is a struct and cannot be redefined as a procedure");
    /* the module of the procedure is held while it is defined so, and one it was defined by before is let go */
    dgxt_module_t *old = c->mod && c->kind == DGXT_COMMAND_PROC && c->mod != mod ? c->mod : NULL;
    if (c->mod != mod) dgxt_hold(mod);
    c->kind = DGXT_COMMAND_PROC;
    c->mod  = mod;
    c->proc = proc;
    if (old) dgxt_release(x->tcl, old);
    return DGX_TCL_OK;
}

/*
 * rename oldName newName: a procedure under another name, or taken away
 * when the new name is empty. Any other command, of the core, in C, a
 * struct, a class or the path of an instance, is never renamed. The entry
 * of the old name stays, with no definition, and the links of command
 * names of every module are dropped, as for a name new to the interpreter:
 * a call of the old name then finds nothing, one of the new name the
 * procedure. Frames that run the procedure go on as they are.
 */
COLD int32_t dgxt_core_rename(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgx_tcl_t  *tcl = x->tcl;
    dgxt_text_t o, t;
    (void)n;
    if (dgxt_text_of(mem_of(x), w[0], &o) != DGXT_OK || dgxt_text_of(mem_of(x), w[1], &t) != DGXT_OK) return dgxt_fail_nomem(out);
    const char *name = o.bytes, *to = t.bytes;
    size_t      len = o.len, tlen = t.len;
    bool        drop = !t.len;
    strip_global(&name, &len);
    if (has_namespace(name, len)) return fail_text(x, out, "namespaces are not supported");
    dgxt_command_t *c = (dgxt_command_t *)table_find(tcl->cmds, tcl->cmds_size, name, len);
    if (!c || !c->mod || c->kind != DGXT_COMMAND_PROC) {
        if ((c && c->mod) || dgxt_core_find(name, len) >= 0 || dgxt_c_named(tcl, name, len) || dgxt_class_find(tcl, name, len, NULL) ||
            (len && *name == '.') || (dgxt_build.objects && dgxt_build.objects->named(tcl, name, len)) ||
            dgxt_ooclass_named(tcl, name, len, NULL, NULL))
            return dgxt_fail(x, out, "can't rename \"", o.bytes, o.len, "\": only procedures can be renamed");
        int32_t code = dgxt_fail(x, out, drop ? "can't delete \"" : "can't rename \"", o.bytes, o.len, "\": command doesn't exist");
        dgxt_error_code(x, out, DGXT_EC_COMMAND, o.bytes, o.len, false);
        return code;
    }
    dgxt_module_t *md = c->mod;
    if (drop) {
        c->mod = NULL;
        for (dgxt_module_t *m = tcl->modules; m; m = m->next)
            dgxt_unit_links_reset(&m->unit);
        dgxt_release(tcl, md);
        *out = dgxt_value_empty();
        return DGX_TCL_OK;
    }
    strip_global(&to, &tlen);
    if (has_namespace(to, tlen)) return fail_text(x, out, "namespaces are not supported");
    if (tlen && *to == '&') return dgxt_fail(x, out, "\"", to, tlen, DGXT_REF_NAME_TEXT);
    if (tlen && *to == '.') return dgxt_fail(x, out, "\"", to, tlen, DGXT_PATH_NAME_TEXT);
    if (dgxt_command_find(tcl, to, tlen) || dgxt_core_find(to, tlen) >= 0 || dgxt_c_named(tcl, to, tlen) || dgxt_class_find(tcl, to, tlen, NULL) ||
        (dgxt_build.objects && dgxt_build.objects->named(tcl, to, tlen)) || dgxt_ooclass_named(tcl, to, tlen, NULL, NULL)) {
        int32_t code = dgxt_fail(x, out, "can't rename to \"", t.bytes, t.len, "\": command already exists");
        dgxt_error_code(x, out, DGXT_EC_RENAME_EXISTS, NULL, 0, true);
        return code;
    }
    /* the new entry first, which may find no memory; the module that defines the procedure stays held, by it now */
    dgxt_command_t *d = dgxt_command_make(tcl, to, tlen);
    if (!d) return dgxt_fail_nomem(out);
    d->kind = DGXT_COMMAND_PROC;
    d->mod  = md;
    d->proc = c->proc;
    c->mod  = NULL;
    for (dgxt_module_t *m = tcl->modules; m; m = m->next)
        dgxt_unit_links_reset(&m->unit);
    *out = dgxt_value_empty();
    return DGX_TCL_OK;
}

/* ---- The chain of calls ------------------------------------------------- */

/*
 * The chain of calls of an error, Tcl's errorInfo, is built as the error
 * leaves places, the way Tcl builds it: the command where it was raised
 * ("while executing"), each procedure it leaves and the command that
 * called it ("invoked from within"), the lines Tcl adds for scripts of
 * commands it runs uncompiled. A command is quoted only when the module
 * keeps the text of its files; without it the chain is the message and the
 * lines in parentheses. When memory runs out the chain stays as it is,
 * ended by a line that says so where there is room for one: the error
 * itself goes on unchanged.
 */

DGXT_USTR_CONST(cut_text, "\n    (out of memory)");

/* the most bytes of a command and of the name of a procedure the chain quotes, as Tcl quotes them */
#define QUOTE_CMD  150
#define QUOTE_NAME 60

/* the bytes of whole characters of a text within max bytes */
static size_t cut(const char *text, size_t len, size_t max)
{
    if (len <= max) return len;
    size_t n = max;
    while (n && ((unsigned char)text[n] & 0xc0) == 0x80)
        n--;
    return n;
}

/*
 * Adds pieces to the chain of the error whose message is msg, all of them
 * or none: the chain begins with the message, and grows in place while only
 * the error holds it.
 */
static void chain_cut(dgxt_ctx_t *x, dgxt_value_t msg);

DGXT_RARE static void chain_add(dgxt_ctx_t *x, dgxt_value_t msg, const char *const *texts, const size_t *lens, uint32_t n)
{
    dgxt_mem_t   *m = mem_of(x);
    dgxt_value_t *v = &x->einfo;
    dgxt_text_t   t;
    size_t        add = 0;
    if (x->ecut) return;
    x->lingers = true;
    for (uint32_t i = 0; i < n; i++) {
        /* the sum is checked before it can wrap around, as it would on 32 bits */
        if (lens[i] >= SIZE_MAX / 4 - add) {
            chain_cut(x, msg);
            return;
        }
        add += lens[i];
    }
    dgxt_str_t *s = v->kind == DGXT_STR && v->str->refs == 1 && v->str->cap - v->str->len >= add ? v->str : NULL;
    if (!s && dgxt_text_of(m, v->kind == DGXT_NONE ? msg : *v, &t) == DGXT_OK && t.len < SIZE_MAX / 4) {
        /* a new string of the chain so far, with room to grow, as more is likely to come */
        size_t need = t.len + add;
        s           = dgxt_str_alloc(m, need + need / 2);
        if (!s) s = dgxt_str_alloc(m, need);
        if (s) {
            memcpy(s->bytes, t.bytes, t.len);
            s->len = (uint32_t)t.len;
            dgxt_drop(m, *v);
            *v = (dgxt_value_t){.kind = DGXT_STR, .str = s};
        }
    }
    if (s) {
        for (uint32_t i = 0; i < n; i++) {
            memcpy(s->bytes + s->len, texts[i], lens[i]);
            s->len += (uint32_t)lens[i];
        }
        s->bytes[s->len] = 0;
        s->num           = 0;
        return;
    }
    chain_cut(x, msg);
}

/* memory ran out: the chain stays as it is, said to be cut where there is room for that, else it is that message alone */
static void chain_cut(dgxt_ctx_t *x, dgxt_value_t msg)
{
    dgxt_mem_t   *m = mem_of(x);
    dgxt_value_t *v = &x->einfo;
    dgxt_text_t   t;
    if (x->ecut) return;
    x->ecut    = true;
    x->lingers = true;
    if (v->kind == DGXT_NONE && dgxt_text_of(m, msg, &t) == DGXT_OK && dgxt_str_new(m, t.bytes, t.len, v) != DGXT_OK) *v = dgxt_value_none();
    if (v->kind != DGXT_NONE && dgxt_str_append(m, v, cut_text.text, sizeof cut_text.text - 1) == DGXT_OK) return;
    dgxt_drop(m, *v);
    *v = dgxt_value_ustr(&nomem_text.ustr);
}

static void fresh_exception(dgxt_ctx_t *x);

void dgxt_chain_begin(dgxt_ctx_t *x, dgxt_value_t msg, const char *text)
{
    const char *texts[] = {text ? text : ""};
    size_t      lens[]  = {text ? strlen(text) : 0};
    fresh_exception(x);
    chain_add(x, msg, texts, lens, 1);
    x->ekeep = true;
}

/* the command innermost at addr of a block, NULL when the module keeps no text or none is there */
static const dgxt_cmdmap_t *cmd_at(const dgxt_unit_t *u, uint32_t block, uint32_t addr, uint32_t *index)
{
    const dgxt_bdebug_t *b = dgxt_block_debug(u, block);
    const dgxt_cmdmap_t *c = (const dgxt_cmdmap_t *)(const void *)(u->base + b->cmds);
    for (uint32_t i = b->ncmds; i--;)
        if (c[i].start <= addr && addr < c[i].end) {
            if (index) *index = i;
            return &c[i];
        }
    return NULL;
}

/*
 * The line of addr of the frame h counted in its script, as Tcl's
 * errorLine: from the script of the innermost catch range or range of a
 * script around it whose lines count from it, else from the block, the
 * body of a procedure or the file. *quiet: the innermost of those ranges
 * is the setting of the variables of a handler of try, an error of which
 * Tcl tells with no command.
 */
static int32_t script_line(const dgxt_value_t *h, uint32_t addr, bool *quiet)
{
    const dgxt_unit_t  *u    = &f_mod(h)->unit;
    const dgxt_block_t *b    = &u->blocks[f_block(h)];
    const dgxt_range_t *r     = dgxt_block_ranges(u, b);
    uint32_t            line0 = dgxt_block_debug(u, f_block(h))->line, base = line0;
    *quiet = false;
    for (uint32_t i = 0; i < b->nranges; i++)
        if (r[i].kind != DGXT_RANGE_LOOP && r[i].target2 != DGXT_NONE16 && r[i].start <= addr && addr < r[i].end) {
            base   = line0 + r[i].target2;
            *quiet = r[i].kind == DGXT_RANGE_INFO && r[i].what == DGXT_INFO_TRY_VARS;
            break;
        }
    uint32_t line = dgxt_unit_line(u, f_block(h), addr);
    return line >= base ? (int32_t)(line - base + 1) : 1;
}

/* the quote of a command: while executing, or invoked from within when the chain has begun */
static void quote_text(dgxt_ctx_t *x, const char *text, size_t full, dgxt_value_t msg)
{
    size_t      len     = cut(text, full, QUOTE_CMD);
    const char *head    = x->einfo.kind == DGXT_NONE ? "\n    while executing\n\"" : "\n    invoked from within\n\"";
    const char *texts[] = {head, text, len < full ? "...\"" : "\""};
    size_t      lens[]  = {strlen(head), len, strlen(texts[2])};
    x->etry             = false;
    chain_add(x, msg, texts, lens, 3);
}

/* whether a command of a block is the one its source begins with: the whole of a text that is one command */
static inline bool cmd_first(const dgxt_cmdmap_t *cmd)
{
    return !cmd->text && !(cmd->flags & DGXT_CMD_TEXT);
}

static void quote_cmd(dgxt_ctx_t *x, const dgxt_unit_t *u, uint32_t block, const dgxt_cmdmap_t *cmd, dgxt_value_t msg)
{
    /* the text of a command of words joined is a string of its own (DGXT_CMD_TEXT) */
    if (cmd->flags & DGXT_CMD_TEXT) quote_text(x, dgxt_ustr_bytes(dgxt_unit_str(u, cmd->text)), cmd->len, msg);
    else quote_text(x, dgxt_ustr_bytes(dgxt_unit_str(u, dgxt_block_debug(u, block)->source)) + cmd->text, cmd->len, msg);
}

/*
 * An error leaves a command eval ran as a list, a value Tcl runs as it is:
 * the command quoted, as Tcl quotes it, but after a chain given with the
 * error, then the line of eval, and the error goes on to the call of eval.
 * The words of a procedure's call stand for the list of the error that
 * leaves the procedure (HOW_EVAL_LIST).
 */
static COLD void log_list(dgxt_ctx_t *x, dgxt_value_t list, dgxt_value_t msg, const char *label)
{
    dgxt_text_t t;
    if (!x->elogged) {
        if (list.kind != DGXT_NONE && dgxt_text_of(mem_of(x), list, &t) == DGXT_OK) quote_text(x, t.bytes, t.len, msg);
        else chain_cut(x, msg);
    }
    x->elogged = false;
    x->eline   = 1;
    x->emode   = DGXT_ELINE_LINE;
    log_paren(x, msg, label, "", 0, "", true);
}

/* the same of an error a command of the list gave at once: its chain begins here, unless it was given or raised */
static COLD void log_list_now(dgxt_ctx_t *x, dgxt_value_t list, dgxt_value_t msg, const char *label)
{
    if (!x->eraised && !x->ekeep) fresh_exception(x);
    log_list(x, list, msg, label);
    x->ekeep = true;
}

static COLD void log_eval_list(dgxt_ctx_t *x, dgxt_value_t list, dgxt_value_t msg)
{
    log_list_now(x, list, msg, eval_label);
}

/*
 * Whether cmd, of the frame h, is the text of a command that takes scripts,
 * named when it ran, which the command that ran it stands for: it is not
 * quoted. One eval ran as a list is, as Tcl quotes it (run_made()).
 */
static COLD bool stood_for(dgxt_ctx_t *x, const dgxt_value_t *h, const dgxt_cmdmap_t *cmd)
{
    return f_mod(h)->command && !f_block(h) && cmd_first(cmd) && f_kind(h) == DGXT_FRAME_BODY && !frame_at(x, f_prev(h))[4].obj;
}

/*
 * An error leaves the text of a command that takes scripts, which Tcl runs
 * uncompiled, from inside it: the command is quoted, as Tcl quotes it when
 * the script it runs ends so, unless the command that ran the text stands
 * for it. One the error is at, as after a loop says its line, is already.
 */
static COLD void log_command(dgxt_ctx_t *x, const dgxt_value_t *h, uint32_t at, dgxt_value_t msg)
{
    const dgxt_unit_t   *u   = &f_mod(h)->unit;
    const dgxt_bdebug_t *d   = dgxt_block_debug(u, 0);
    const dgxt_cmdmap_t *cmd = cmd_at(u, 0, at, NULL), *c = (const dgxt_cmdmap_t *)(const void *)(u->base + d->cmds);
    for (uint32_t i = 0; i < d->ncmds; i++)
        if (cmd_first(&c[i])) {
            if (!stood_for(x, h, &c[i]) && cmd && !cmd_first(cmd)) {
                x->eline = 1;
                x->emode = DGXT_ELINE_LINE;
                quote_cmd(x, u, 0, &c[i], msg);
            }
            return;
        }
}

/* what the line of an error in a frame of md is: a line, or without lines the place in the module, or none in one made on the chip */
static uint8_t eline_mode(const dgxt_module_t *md)
{
    if (!(md->unit.head->flags & DGXT_UNIT_NOLINES)) return DGXT_ELINE_LINE;
    return md->made ? DGXT_ELINE_NONE : DGXT_ELINE_PLACE;
}

/* the place of addr of a block in its module, which a module without lines gives for a line */
static int32_t place_in(const dgxt_unit_t *u, uint32_t block, uint32_t addr)
{
    return (int32_t)(u->blocks[block].code + addr);
}

/* the list a context of after or of a handler runs as one command, at the bottom of its stack (dgxt_ctx_new_script()); none in any other frame */
static dgxt_value_t runner_list(const dgxt_ctx_t *x, const dgxt_value_t *h)
{
    if (f_mod(h) != &dgxt_list_runner || h != x->cells ||
        (x->origin != DGXT_ORIGIN_AFTER && x->origin != DGXT_ORIGIN_HANDLER && x->origin != DGXT_ORIGIN_METHOD))
        return dgxt_value_none();
    return x->cells[DGXT_FRAME_CELLS];
}

/* the error is at addr of the frame h, the place Tcl logs: its line in its script, and its command quoted, unless it is the one at `was` */
DGXT_RARE static void log_from(dgxt_ctx_t *x, const dgxt_value_t *h, uint32_t addr, dgxt_value_t msg, uint32_t was)
{
    const dgxt_unit_t   *u   = &f_mod(h)->unit;
    const dgxt_cmdmap_t *cmd = cmd_at(u, f_block(h), addr, NULL);
    bool                 quiet;
    x->eline = script_line(h, addr, &quiet);
    x->emode = eline_mode(f_mod(h));
    if (x->emode != DGXT_ELINE_LINE) x->eline = x->emode == DGXT_ELINE_PLACE ? place_in(u, f_block(h), addr) : 0;
    if (was != UINT32_MAX && cmd == cmd_at(u, f_block(h), was, NULL)) return;
    if (cmd && !quiet && !(f_mod(h)->command && stood_for(x, h, cmd))) quote_cmd(x, u, f_block(h), cmd, msg);
    /* the command of a list a script of after or a handler is, quoted as Tcl quotes the script it evaluates */
    dgxt_value_t list = cmd ? dgxt_value_none() : runner_list(x, h);
    dgxt_text_t  t;
    if (list.kind == DGXT_NONE) return;
    if (dgxt_text_of(mem_of(x), list, &t) == DGXT_OK) quote_text(x, t.bytes, t.len, msg);
    else chain_cut(x, msg);
}

static void log_at(dgxt_ctx_t *x, const dgxt_value_t *h, uint32_t addr, dgxt_value_t msg)
{
    log_from(x, h, addr, msg, UINT32_MAX);
}

/* the text of a number in hex, lower case, as many digits as it takes */
static size_t hex_text(uint32_t v, char out[DGXT_NUM_TEXT_MAX])
{
    size_t n = 0;
    do
        n++;
    while (n < 8 && v >> (4 * n));
    for (size_t i = n; i--; v >>= 4)
        out[i] = "0123456789abcdef"[v & 15];
    return n;
}

/*
 * A line in parentheses: (text), or with line (text line N), with the line
 * the error is at; in a module without lines (text at 0x1c4), the place
 * of the error in the module, or (text) where it has none.
 */
static void log_paren(dgxt_ctx_t *x, dgxt_value_t msg, const char *a, const char *b, size_t blen, const char *c, bool line)
{
    char        num[DGXT_NUM_TEXT_MAX];
    size_t      n   = 0;
    const char *how = "";
    if (line && x->emode == DGXT_ELINE_LINE) how = " line ", n = dgxt_num_int_text(x->eline, num);
    else if (line && x->emode == DGXT_ELINE_PLACE) how = " at 0x", n = hex_text((uint32_t)x->eline, num);
    const char *texts[] = {"\n    (", a, b, c, how, num, ")"};
    size_t      lens[]  = {6, strlen(a), blen, strlen(c), strlen(how), n, 1};
    chain_add(x, msg, texts, lens, 7);
}

/* the texts Tcl adds as an error leaves a script of a command it runs uncompiled (dgxt_info_t), and whether a line follows */
static const struct
{
    const char *text;
    bool        line;
} info_texts[DGXT_INFO_COUNT] = {
    [DGXT_INFO_FOREACH]      = {"\"foreach\" body",         true },
    [DGXT_INFO_LMAP]         = {"\"lmap\" body",            true },
    [DGXT_INFO_DICT_FOR]     = {"\"dict for\" body",        true },
    [DGXT_INFO_WHILE]        = {"\"while\" body",           true },
    [DGXT_INFO_FOR]          = {"\"for\" body",             true },
    [DGXT_INFO_FOR_START]    = {"\"for\" initial command",  false},
    [DGXT_INFO_FOR_NEXT]     = {"\"for\" loop-end command", false},
    [DGXT_INFO_TRY]          = {"\"try\" body",             true },
    [DGXT_INFO_TRY_ON]       = {"\"try ... on\" handler",   true },
    [DGXT_INFO_TRY_TRAP]     = {"\"try ... trap\" handler", true },
    [DGXT_INFO_TRY_FINALLY]  = {"\"try ... finally\" body", true },
    [DGXT_INFO_TRY_VARS]     = {NULL,                       false},
    [DGXT_INFO_SWITCH_ARM]   = {NULL,                       true },
    [DGXT_INFO_EVAL]         = {"\"eval\" body",            true },
    [DGXT_INFO_FOREACH_TEXT] = {NULL,                       false},
    [DGXT_INFO_LMAP_TEXT]    = {NULL,                       false},
    [DGXT_INFO_LATE]         = {NULL,                       false},
};

#if DGXT_COMPILER
/* the -errorcode Tcl gives an expression that does not parse, by the error of the parser; NULL for no such error */
static const char *expr_ecode(uint8_t perr)
{
    switch (perr) {
    case DGXT_PERR_OPERAND:
    case DGXT_PERR_OPERATOR:
    case DGXT_PERR_COLON:
    case DGXT_PERR_ARG:
        return "TCL PARSE EXPR MISSING";
    case DGXT_PERR_EMPTY:
    case DGXT_PERR_EMPTY_SUB:
        return "TCL PARSE EXPR EMPTY";
    case DGXT_PERR_OPEN_PAREN:
    case DGXT_PERR_CLOSE_PAREN:
    case DGXT_PERR_PAREN:
    case DGXT_PERR_BRACKET:
    case DGXT_PERR_QUOTE:
    case DGXT_PERR_BRACE:
    case DGXT_PERR_BRACE_COMMENT:
    case DGXT_PERR_VARBRACE:
        return "TCL PARSE EXPR UNBALANCED";
    case DGXT_PERR_STRAY_COLON:
    case DGXT_PERR_COMMA:
        return "TCL PARSE EXPR SURPRISE";
    case DGXT_PERR_CHAR:
        return "TCL PARSE EXPR BADCHAR";
    case DGXT_PERR_INCOMPLETE:
        return "TCL PARSE EXPR PARTOP";
    case DGXT_PERR_BAREWORD:
    case DGXT_PERR_EXTRA_BRACE:
    case DGXT_PERR_EXTRA_QUOTE:
        return "TCL PARSE EXPR BAREWORD";
    case DGXT_PERR_BAD_BINARY:
        return "TCL PARSE EXPR BADNUMBER BINARY";
    case DGXT_PERR_BAD_OCTAL:
        return "TCL PARSE EXPR BADNUMBER OCTAL";
    default:
        return NULL;
    }
}

/* the line of byte at in a text, from 1 */
static uint32_t line_in(const dgxt_text_t *t, uint32_t from, uint32_t at)
{
    uint32_t line = 1;
    for (uint32_t i = from; i < at && i < t->len; i++)
        line += t->bytes[i] == '\n';
    return line;
}

/* QUOTE_EXPR: the most bytes of an expression the chain quotes, as Tcl quotes it, "..." in place of the last three */
#define QUOTE_EXPR 25

/*
 * The -errorcode Tcl gives the errors the compiler on the chip finds in a
 * text before it runs, which Tcl finds when it runs: told by the start of
 * the message, which is Tcl's. A kind with a detail takes the word quoted
 * in the message; a kind of none, the words of code.
 */
static const struct
{
    const char *start;
    uint8_t     kind;
    const char *code;
} made_codes[] = {
    {"wrong # args:",                          DGXT_EC_WRONGARGS,     NULL                                     },
    {"wrong # args to on clause",              DGXT_EC_CUSTOM,        "TCL OPERATION TRY ON ARGUMENT"          },
    {"wrong # args to trap clause",            DGXT_EC_CUSTOM,        "TCL OPERATION TRY TRAP ARGUMENT"        },
    {"wrong # args to finally clause",         DGXT_EC_CUSTOM,        "TCL OPERATION TRY FINALLY ARGUMENT"     },
    {"finally clause must be last",            DGXT_EC_CUSTOM,        "TCL OPERATION TRY FINALLY NONTERMINAL"  },
    {"bad handler type \"",                    DGXT_EC_HANDLER,       NULL                                     },
    {"bad completion code \"",                 DGXT_EC_ILLEGAL_CODE,  NULL                                     },
    {"extra switch pattern with no body",      DGXT_EC_SWITCH_BADARM, NULL                                     },
    {"-indexvar option requires",              DGXT_EC_SWITCH_MODE,   NULL                                     },
    {"-matchvar option requires",              DGXT_EC_SWITCH_MODE,   NULL                                     },
    {"bad option \"",                          DGXT_EC_OPTION,        NULL                                     },
    {"foreach varlist is empty",               DGXT_EC_CUSTOM,        "TCL OPERATION FOREACH NEEDVARS"         },
    {"lmap varlist is empty",                  DGXT_EC_CUSTOM,        "TCL OPERATION LMAP NEEDVARS"            },
    {"must have exactly two variable names",   DGXT_EC_CUSTOM,        "TCL SYNTAX dict for"                    },
    {"unmatched open brace in list",           DGXT_EC_LIST_BRACE,    NULL                                     },
    {"unmatched open quote in list",           DGXT_EC_LIST_QUOTE,    NULL                                     },
    {"list element in braces followed by",     DGXT_EC_LIST_JUNK,     NULL                                     },
    {"list element in quotes followed by",     DGXT_EC_LIST_JUNK,     NULL                                     },
    {"argument with no name",                  DGXT_EC_CUSTOM,        "TCL OPERATION PROC FORMALARGUMENTFORMAT"},
    {"too many fields in argument specifier",  DGXT_EC_CUSTOM,        "TCL OPERATION PROC FORMALARGUMENTFORMAT"},
    {"formal parameter \"",                    DGXT_EC_CUSTOM,        "TCL OPERATION PROC FORMALARGUMENTFORMAT"},
    {"invalid command name \"",                DGXT_EC_COMMAND,       NULL                                     },
    {"too many arguments for math function",   DGXT_EC_WRONGARGS,     NULL                                     },
    {"not enough arguments for math function", DGXT_EC_WRONGARGS,     NULL                                     },
    {"bad variable name \"",                   DGXT_EC_UPVAR_ELEMENT, NULL                                     },
    /* an integer of more than 32 bits, an error Tcl does not have, as when it runs */
    {"integer overflow",                       DGXT_EC_IOVERFLOW,     NULL                                     },
};

/* the -errorcode of an error of compiling a text, msg its message, when Tcl gives one: none is left none; false without memory */
static COLD bool made_code(dgxt_ctx_t *x, const char *text, dgxt_value_t msg)
{
    for (size_t i = 0; i < sizeof made_codes / sizeof made_codes[0]; i++) {
        size_t n = strlen(made_codes[i].start);
        if (strncmp(text, made_codes[i].start, n)) continue;
        uint8_t kind = made_codes[i].kind;
        if (kind == DGXT_EC_CUSTOM) {
            dgxt_error_code_value(x, &msg, DGXT_EC_CUSTOM, dgxt_value_ctext(made_codes[i].code, (uint32_t)strlen(made_codes[i].code)));
            return true;
        }
        if (!ecode_words[kind].detail) {
            if (kind == DGXT_EC_UPVAR_ELEMENT && !strstr(text, "looks like an array element")) return true;
            dgxt_error_code_value(x, &msg, kind, dgxt_value_none());
            return true;
        }
        /* the quoted word, up to the quote that ends the message or comes before a colon */
        const char *w = text + n, *end = strstr(w, "\":");
        size_t      len = strlen(w);
        if (!end) end = len && w[len - 1] == '"' ? w + len - 1 : NULL;
        if (!end) return true;
        /* bad option "-glob": -exact option already found, of switch */
        if (kind == DGXT_EC_OPTION && strstr(end, "option already found")) kind = DGXT_EC_SWITCH_DOUBLE;
        dgxt_value_t d = dgxt_value_none();
        if (kind != DGXT_EC_SWITCH_DOUBLE && dgxt_str_new(mem_of(x), w, (size_t)(end - w), &d) != DGXT_OK) return false;
        dgxt_error_code_value(x, &msg, kind, d);
        dgxt_drop(mem_of(x), d);
        return true;
    }
    return true;
}

/*
 * The text of eval, or of a command that takes scripts, named when it ran,
 * does not compile: the chain of the error Tcl gives when it runs into it,
 * the command quoted up to where it does not parse, an expression that does
 * not parse with -errorcode TCL PARSE EXPR, any other with the code Tcl
 * gives it (made_code()), the command at the top level that holds it, the
 * line of a loop Tcl runs uncompiled, and the line of eval. The command
 * that ran a text of a command stands for it. False when there is no
 * memory for the code: the error is then out of memory.
 */
static COLD bool made_failed(dgxt_ctx_t *x, const dgxt_compile_error_t *e, const dgxt_text_t *t, const char *label, dgxt_value_t msg)
{
    bool        stands = !label;
    const char *ec     = e->expr != DGXT_COMPILE_NOWHERE ? expr_ecode(e->perr) : NULL;
    uint32_t    len    = (uint32_t)t->len;
    uint32_t    inner  = e->cmd;
    uint32_t    top    = e->top != DGXT_COMPILE_NOWHERE ? e->top : inner;
    fresh_exception(x);
    if (ec) {
        dgxt_value_t m = msg;
        dgxt_error_code(x, &m, DGXT_EC_CUSTOM, ec, strlen(ec), true);
        uint32_t    from = e->expr < len ? e->expr : len, n = (e->expr_end < len ? e->expr_end : len) - from;
        size_t      q       = n < QUOTE_EXPR ? n : cut(t->bytes + from, n, QUOTE_EXPR - 3);
        const char *texts[] = {"\n    (parsing expression \"", t->bytes + from, q < n ? "...\")" : "\")"};
        size_t      lens[]  = {strlen(texts[0]), q, strlen(texts[2])};
        chain_add(x, msg, texts, lens, 3);
    } else if (!made_code(x, e->text, msg)) return false;
    if (inner < len) {
        /* a command that does not parse is quoted up to the byte it fails at, as Tcl quotes it */
        uint32_t end = e->at != DGXT_COMPILE_NOWHERE && !ec ? e->at + 1 : e->cmd_end;
        if (end > len) end = len;
        if (!(stands && inner == top) && end >= inner) quote_text(x, t->bytes + inner, end - inner, msg);
        if (inner != top && top < len) {
            if (e->body != DGXT_COMPILE_NOWHERE && e->info < DGXT_INFO_COUNT && info_texts[e->info].text && info_texts[e->info].line) {
                x->eline = (int32_t)line_in(t, e->body, inner);
                x->emode = DGXT_ELINE_LINE;
                log_paren(x, msg, info_texts[e->info].text, "", 0, "", true);
            }
            if (!stands) quote_text(x, t->bytes + top, (e->top_end < len ? e->top_end : len) - top, msg);
        }
    }
    if (label) {
        x->eline = top < len ? (int32_t)line_in(t, 0, top) : 1;
        x->emode = DGXT_ELINE_LINE;
        log_paren(x, msg, label, "", 0, "", true);
    }
    x->ekeep = true;
    return true;
}
#endif

/* QUOTE_ARM: the most bytes of the pattern of an arm of switch the chain quotes, as Tcl quotes it */
#define QUOTE_ARM 50

/* the error leaves the body of an arm of switch that Tcl runs uncompiled: ("a*" arm line 2), the pattern kept under its stack */
static COLD void log_arm(dgxt_ctx_t *x, const dgxt_value_t *h, const dgxt_range_t *r, dgxt_value_t msg)
{
    dgxt_text_t t;
    if (dgxt_text_of(mem_of(x), x->cells[(uint32_t)(h - x->cells) + DGXT_FRAME_CELLS + r->depth - 1], &t) != DGXT_OK)
        t = (dgxt_text_t){.bytes = "", .len = 0};
    size_t n = cut(t.bytes, t.len, QUOTE_ARM);
    log_paren(x, msg, "\"", t.bytes, n, n < t.len ? "...\" arm" : "\" arm", true);
}

/* the number of the procedure whose block a frame runs, of one without a name; UINT32_MAX when none is */
static COLD uint32_t nameless_proc(const dgxt_value_t *h)
{
    const dgxt_unit_t *u = &f_mod(h)->unit;
    if (u->blocks[f_block(h)].name != DGXT_NONE16) return UINT32_MAX;
    for (uint32_t i = 0; i < u->head->nprocs; i++)
        if (u->procs[i] == f_block(h)) return i;
    return UINT32_MAX;
}

/*
 * The name of the procedure of frame h as its caller named it, as Tcl
 * quotes it: written in the call, the word of a name known when it ran, or
 * the name it was defined with when that has no text; of a procedure
 * without a name, its number, written in num.
 */
static void proc_name(dgxt_ctx_t *x, const dgxt_value_t *h, dgxt_text_t *name, char num[DGXT_NUM_TEXT_MAX])
{
    uint32_t proc = nameless_proc(h);
    if (proc != UINT32_MAX) {
        name->len   = dgxt_num_int_text((int32_t)proc, num);
        name->bytes = num;
        return;
    }
    const dgxt_value_t *caller = frame_at(x, f_prev(h));
    const dgxt_unit_t  *cu = &f_mod(caller)->unit, *u = &f_mod(h)->unit;
    const uint8_t      *pc = dgxt_unit_code(cu, f_block(caller)) + f_pc(caller);
    const dgxt_ustr_t  *s  = NULL;
    switch (f_how(h)) {
    case DGXT_I_INVOKE:
    case DGXT_I_INVOKE_X: {
        /* a method called by my has no name of its own in the call: it is told by its own name */
        uint16_t k = cu->names[U16(pc - (f_how(h) == DGXT_I_INVOKE ? 3 : 2))].name;
        if (k != DGXT_NONE16) s = dgxt_unit_str(cu, k);
        break;
    }
    case DGXT_I_INVOKE_DYN:
    case DGXT_I_INVOKE_DYN_X:
    case HOW_EVAL_LIST:
    case HOW_UP_LIST:
    case HOW_TAILCALL:
        if (dgxt_text_peek(x->cells[f_result(h)], name)) return;
        break;
    default:
        break;
    }
    if (!s && u->blocks[f_block(h)].name != DGXT_NONE16) s = dgxt_unit_str(u, u->blocks[f_block(h)].name);
    name->bytes = s ? dgxt_ustr_bytes(s) : "";
    name->len   = s ? s->len : 0;
}

/*
 * The error leaves the method of an object of a class of a module, of
 * frame h, as TclOO tells it: (class "counter" method "inc" line N), or
 * constructor or destructor in place of method and its name.
 */
static COLD bool log_method(dgxt_ctx_t *x, const dgxt_value_t *h, dgxt_value_t msg)
{
    const dgxt_unit_t  *u = &f_mod(h)->unit;
    const dgxt_block_t *b = &u->blocks[f_block(h)];
    if (!self_block(u, b)) return false;
    const dgxt_class_t *k = &u->classes[DGXT_METHOD_CLASS(b->parent)];
    char                text[2 * QUOTE_NAME + 24], num[DGXT_NUM_TEXT_MAX];
    const dgxt_ustr_t  *cls  = dgxt_unit_str(u, k->name);
    uint32_t            proc = 0;
    while (proc < u->head->nprocs && u->procs[proc] != f_block(h))
        proc++;
    size_t      n = cut(dgxt_ustr_bytes(cls), cls->len, QUOTE_NAME), len;
    const char *after;
    memcpy(text, dgxt_ustr_bytes(cls), n);
    if (proc == k->ctor || proc == k->dtor) after = proc == k->ctor ? "\" constructor" : "\" destructor";
    else {
        const char *m = dgxt_unit_proc_label(u, proc, num, &len);
        size_t      l = cut(m, len, QUOTE_NAME);
        memcpy(text + n, "\" method \"", 10);
        memcpy(text + n + 10, m, l);
        n += 10 + l;
        after = "\"";
    }
    log_paren(x, msg, "class \"", text, n, after, true);
    return true;
}

/*
 * The error leaves the procedure of frame h: (procedure "f" line N); a
 * procedure without a name, which only a module without lines has, by its
 * number and the file that defines it: (procedure 12 of "a.tcl" at 0x1c4)
 */
static void log_proc(dgxt_ctx_t *x, const dgxt_value_t *h, dgxt_value_t msg)
{
    dgxt_text_t name;
    char        num[DGXT_NUM_TEXT_MAX];
    /* a module that has methods of objects runs only where the build keeps them */
    if (dgxt_build.objects && dgxt_build.objects->log(x, h, msg)) return;
    if (nameless_proc(h) != UINT32_MAX) {
        const dgxt_unit_t *u    = &f_mod(h)->unit;
        const dgxt_ustr_t *file = dgxt_unit_str(u, u->blocks[f_block(h)].file);
        char               text[DGXT_NUM_TEXT_MAX + QUOTE_NAME + 8];
        size_t             len = dgxt_num_int_text((int32_t)nameless_proc(h), text), n = cut(dgxt_ustr_bytes(file), file->len, QUOTE_NAME);
        memcpy(text + len, " of \"", 5);
        memcpy(text + len + 5, dgxt_ustr_bytes(file), n);
        log_paren(x, msg, "procedure ", text, len + 5 + n, n < file->len ? "...\"" : "\"", true);
        return;
    }
    proc_name(x, h, &name, num);
    size_t n = cut(name.bytes, name.len, QUOTE_NAME);
    log_paren(x, msg, "procedure \"", name.bytes, n, n < name.len ? "...\"" : "\"", true);
}

/* how an error that ends the script of a file quotes the commands Tcl evaluates directly as it reads it */
typedef enum
{
    FILE_WALK, /* each one around the command it is at, as an error leaves them */
    FILE_TOP,  /* the one at the top level alone: a break or a return of an error that Tcl makes an error there */
    FILE_NONE, /* none: a return that gave the chain */
} file_quote_t;

/*
 * An error ends the script of a file at addr: the commands that Tcl
 * evaluates directly as it reads the file, quoted as how says, then (file
 * "main.tcl" line N), the line of the command at the top level of the file,
 * or without the text the line the error is at, or in a module without
 * lines its place in the module: (file "main.tcl" at 0x1c4). The script of
 * after or of a handler names no line, but its place when it has no text.
 */
static void log_file(dgxt_ctx_t *x, const dgxt_value_t *h, uint32_t addr, dgxt_value_t msg, file_quote_t how)
{
    const dgxt_unit_t   *u     = &f_mod(h)->unit;
    uint32_t             block = f_block(h), i, line = dgxt_unit_line(u, block, addr);
    const dgxt_block_t  *b   = &u->blocks[block];
    const dgxt_bdebug_t *d   = dgxt_block_debug(u, block);
    const dgxt_cmdmap_t *cmd = cmd_at(u, block, addr, &i), *c = (const dgxt_cmdmap_t *)(const void *)(u->base + d->cmds);
    x->emode = cmd ? DGXT_ELINE_LINE : eline_mode(f_mod(h));
    if (x->emode == DGXT_ELINE_PLACE) line = (uint32_t)place_in(u, block, addr);
    if (cmd) {
        /* the commands that hold it come before it, their code holding its code */
        for (uint32_t j = i; j--;) {
            if (c[j].start > cmd->start || c[j].end < cmd->end || c[j].start == c[j].end) continue;
            cmd = &c[j];
            if (how == FILE_WALK && (cmd->flags & DGXT_CMD_DIRECT)) quote_cmd(x, u, block, cmd, msg);
        }
        if (how == FILE_TOP) quote_cmd(x, u, block, cmd, msg);
        const dgxt_ustr_t *src = dgxt_unit_str(u, d->source);
        const char        *t   = dgxt_ustr_bytes(src);
        /*
         * try raised the error again, and no command was quoted since: the line is the one the error was at in the
         * script of try it left, as the options of try gave it, which Tcl keeps. One whose text is no part of the
         * source (DGXT_CMD_TEXT) has the line of its code.
         */
        if (x->etry && eline_mode(f_mod(h)) == DGXT_ELINE_LINE) line = (uint32_t)x->eline;
        else if (!(cmd->flags & DGXT_CMD_TEXT)) {
            line = 1;
            for (uint32_t k = 0; k < cmd->text; k++)
                line += t[k] == '\n';
        }
    }
    const dgxt_ustr_t *file  = dgxt_unit_str(u, b->file);
    bool               place = x->emode == DGXT_ELINE_PLACE;
    x->eline                 = (int32_t)line;
    /* the script of after, or of a handler, comes from no file: it is named as Tcl names the one and Tk the other */
    if (x->origin == DGXT_ORIGIN_AFTER) log_paren(x, msg, "\"after\" script", "", 0, "", place);
    else if (x->origin == DGXT_ORIGIN_HANDLER) log_paren(x, msg, "command bound to event", "", 0, "", place);
    else if (x->origin == DGXT_ORIGIN_METHOD) log_paren(x, msg, "method called from C", "", 0, "", place);
    /*
     * a light context comes from no file: its chain ends with the procedure it ran, invoked from within it; the traces
     * of writes of the program with the line of the trace that failed
     */
    else if (x->origin != DGXT_ORIGIN_LIGHT && x->origin != DGXT_ORIGIN_TRACE) log_paren(x, msg, "file \"", dgxt_ustr_bytes(file), file->len, "\"", true);
}

/*
 * Stores a value in a global variable of a name, through the links it
 * holds, as Tcl sets a variable. One that stands for a field, or lives in
 * the memory of the program, is left as it is: the store could fail, and
 * the error being raised is not to change.
 */
static void set_global(dgxt_ctx_t *x, const char *name, size_t len, dgxt_value_t value)
{
    dgxt_var_t *v = var_make(x->tcl, name, len);
    ref_t       r;
    if (!v) return;
    ref_follow(&v->value, v, &r);
    if (r.field || r.cell->kind == DGXT_CVAR) return;
    dgxt_set(mem_of(x), r.cell, value);
    vname_t nm = {name, len, dgxt_value_none()};
    written(x, &r, &nm, DGXT_TRACE_WRITE, DGXT_VAR_ASIDE);
}

/* the global variables errorInfo and errorCode, as Tcl sets them for an error: its chain, or the message, and its -errorcode */
static void set_globals(dgxt_ctx_t *x, dgxt_value_t info, uint8_t ec, dgxt_value_t detail)
{
    dgxt_value_t code;
    set_global(x, "errorInfo", 9, info);
    if (ecode_value(x, ec, detail, &code) != DGXT_OK) code = dgxt_value_ustr(&nomem_text.ustr);
    set_global(x, "errorCode", 9, code);
    dgxt_drop(mem_of(x), code);
}

/* ---- tailcall ----------------------------------------------------------- */

/*
 * tailcall ends a procedure and calls a command in its place, as Tcl 8.6
 * does: the command runs as though the caller of the procedure had called
 * it there, its result the procedure's, its exceptions raised at the call
 * of the procedure. In the block of a procedure, outside any catch, the
 * compiler writes TAILCALL or TAILCALL_X, which do it at once (code.h).
 * Anywhere else it is a call of the core command, which keeps the words
 * with the frame of the procedure whose variables the code uses, a record
 * DGXT_LATE_TAIL, and raises return, which a catch may take: the procedure
 * calls them in its place when it ends normally (frame_done(), unwind()),
 * and drops them when it ends with an exception. Either way a procedure
 * called gets its frame where the frame that ended lay, so a chain of
 * tailcalls runs in a stack that does not grow.
 */

/* the record of the words tailcall left with the frame h of a procedure, or NULL */
static dgxt_late_t *tail_record(dgxt_value_t *h)
{
    for (dgxt_late_t *l = h[2].late; l; l = l->next)
        if (l->kind == DGXT_LATE_TAIL) return l;
    return NULL;
}

/* the words tailcall left with the frame h, taken out of it: their list, or none */
static dgxt_value_t tail_take(dgxt_value_t *h)
{
    dgxt_late_t *l = tail_record(h);
    dgxt_value_t v = l ? l->value : dgxt_value_none();
    if (l) l->value = dgxt_value_none();
    return v;
}

/*
 * The procedure of the frame on top ends for a command called in its
 * place: every value of its frame is dropped but the n words from cell
 * first, which move down to the cell its result was to go to, after name
 * unless it is none. The frame below is then on top, and the words lie
 * from the cell returned, the name first; *how is how the command is
 * called (tail_how()).
 */
static uint32_t tail_end(dgxt_ctx_t *x, dgxt_value_t name, uint32_t first, uint32_t n, uint8_t *how)
{
    dgxt_value_t *h = frame_at(x, x->frame);
    uint32_t      r = f_result(h), prev = f_prev(h), at = r + (name.kind != DGXT_NONE);
    *how = tail_how(h);
    free_late(mem_of(x), h);
    drop_cells(x, r, x->frame);
    drop_cells(x, x->frame + DGXT_FRAME_CELLS, first);
    drop_cells(x, first + n, x->sp);
    if (name.kind != DGXT_NONE) x->cells[r] = name;
    memmove(&x->cells[at], &x->cells[first], n * sizeof *x->cells);
    x->frame = (uint16_t)prev;
    x->sp    = at + n;
    return r;
}

/*
 * An error of the command called in place of a procedure that it gave at
 * once, or of the call itself: the words quoted as Tcl quotes a command it
 * evaluates, but after a chain given with the error, the chain begun here
 * unless it was given or raised. The error goes on at the call of the
 * procedure that ended, as the frame on top raises it.
 */
static COLD void log_tail_list(dgxt_ctx_t *x, dgxt_value_t words, dgxt_value_t msg)
{
    dgxt_text_t t;
    if (!x->eraised && !x->ekeep) fresh_exception(x);
    if (!x->elogged) {
        if (words.kind != DGXT_NONE && dgxt_text_of(mem_of(x), words, &t) == DGXT_OK) quote_text(x, t.bytes, t.len, msg);
        else chain_cut(x, msg);
    }
    x->elogged = false;
    x->ekeep   = true;
}

/*
 * What follows the call of a command in place of a procedure, of the
 * words, with its result to go to cell r, called as how says, which gave
 * code and v. An error it gave at once is told of as one of the command;
 * one it gives later, having asked for something, by its frame
 * (called_keeps()).
 */
static void tail_called(dgxt_ctx_t *x, uint32_t r, uint8_t how, dgxt_value_t words, int32_t code, dgxt_value_t v)
{
    if (code == DGX_TCL_ERROR) {
        if (how_list(how)) log_list_now(x, words, v, list_label(how));
        else log_tail_list(x, words, v);
        return;
    }
    if (code > 0 || words.kind == DGXT_NONE) return;
    called_keeps(x, r, how, words);
}

/*
 * A call made with its result to go to cell r, by a list of eval or of
 * uplevel or in place of a procedure, as how says, has not ended: when it
 * is one of a command in C that asked for something, a wait or a body,
 * whose frame lies above r until it ends, that frame is marked as called
 * so and keeps the words, for an error it gives later to quote them
 * (native_failed()); without memory for them, the chain of such an error
 * says that it is cut. The frames of what the command runs lie above its
 * own, their results above r. The command of the interpreter that a list
 * ran for a text compiled then tells of that text itself (run_made()).
 */
static void called_keeps(dgxt_ctx_t *x, uint32_t r, uint8_t how, dgxt_value_t words)
{
    uint32_t f = x->frame;
    while (f_result(frame_at(x, f)) > r)
        f = f_prev(frame_at(x, f));
    dgxt_value_t *h = frame_at(x, f);
    if (f_kind(h) != DGXT_FRAME_NATIVE || f_result(h) != r) return;
#if DGXT_COMPILER
    if (how_list(how) && h[0].obj == &made_command) return;
#endif
    dgxt_late_t *l = late_new(mem_of(x), DGXT_LATE_TAIL, "", 0);
    if (l) l->value = dgxt_ref(words);
    free_late(mem_of(x), h);
    h[2].late = l;
    h[1].aux8 = (uint8_t)(DGXT_FRAME_NATIVE << F_KIND_SHIFT | (how == HOW_EVAL_LIST ? HOW_EVAL_ASKED : how));
}

/*
 * The command in C of frame h, marked by called_keeps(), ends with an
 * error: the words of its call quoted, as Tcl quotes the command of a list
 * or one called in place of a procedure, and for a list the line of the
 * command that ran it.
 */
static COLD void native_failed(dgxt_ctx_t *x, const dgxt_value_t *h, dgxt_value_t msg)
{
    dgxt_value_t words = h[2].late ? h[2].late->value : dgxt_value_none();
    if (f_how(h) == HOW_TAILCALL) log_tail_list(x, words, msg);
    else log_list_now(x, words, msg, f_how(h) == HOW_UP_LIST ? uplevel_label : eval_label);
}

/* an error leaves the procedure of frame h, which a tailcall called: the words of its call quoted, before the call of its caller */
static COLD void log_tail_words(dgxt_ctx_t *x, dgxt_value_t *h, dgxt_value_t msg)
{
    dgxt_value_t words = dgxt_value_none();
    dgxt_text_t  t;
    if (call_words(x, h, false, &words) && dgxt_text_of(mem_of(x), words, &t) == DGXT_OK) quote_text(x, t.bytes, t.len, msg);
    else chain_cut(x, msg);
    dgxt_drop(mem_of(x), words);
}

static COLD void unwind(dgxt_ctx_t *x, int32_t code, dgxt_value_t value, bool fresh);

/*
 * What the call of a command in place of a procedure gave, code and v: an
 * exception is raised at the call in the frame on top, the call of the
 * procedure that ended or, when it did not end, the instruction that called
 * the command. On anything else the frame on top goes on: a procedure
 * called, the caller with the result on its stack, a command in C that
 * waits or asks for a body.
 */
static void tail_raise(dgxt_ctx_t *x, int32_t code, dgxt_value_t v)
{
    if (code <= 0) return;
    x->at = (uint16_t)(f_pc(frame_at(x, x->frame)) - 1u);
    unwind(x, code, v, true);
}

/*
 * TAILCALL the long way: the n words on top called in place of the
 * procedure of the frame on top, through the link of name, or by the name
 * when it links to nothing.
 */
static NOINLINE void insn_tailcall(dgxt_ctx_t *x, dgxt_module_t *mod, uint16_t name, uint32_t n)
{
    dgxt_mem_t *m    = mem_of(x);
    void       *link = mod->unit.links[name];
    /* a method through the table of the class of the object: called by its number from here on, or the error raised at the tailcall */
    if (mod->unit.names[name].kind == DGXT_NAME_SLOT && !(link = dgxt_build.classes->tail(x, mod, mod->unit.names[name].sig))) return;
    bool                own  = DGXT_IS_OWN(link);
    const dgxt_value_t *self = n ? &x->cells[x->sp - n] : NULL;
    /* tailcall my of a method whose object was destroyed: the error of my, at the tailcall */
    if (own && self && self->kind == DGXT_REF && (self->ref->flags & (DGXT_OBJECT_DEAD | DGXT_OBJECT_DYING)) &&
        mod->unit.names[name].kind >= DGXT_NAME_OWN && dgxt_build.objects) {
        dgxt_value_t e;
        int32_t      c = dgxt_build.objects->gone(x, &mod->unit, DGXT_OWN_PROC(link), mod->unit.names[name].kind, self->ref, &e);
        if (c) {
            tail_raise(x, c, e);
            return;
        }
    }
    const dgxt_ustr_t    *s    = own ? dgxt_unit_proc_name(&mod->unit, DGXT_OWN_PROC(link)) : dgxt_unit_str(&mod->unit, mod->unit.names[name].name);
    const dgxt_command_t *cmd  = own ? NULL : cmd_link(x->tcl, mod, name);
    uint8_t               how;
    /* a procedure that cannot run at the bottom of a light context: the error of tailcall itself, in the procedure that would end */
    if (x->light && f_prev(frame_at(x, x->frame)) == DGXT_LIGHT_BOTTOM &&
        ((own && x->tcl->light_ops->tail_fails(x, mod, DGXT_OWN_PROC(link))) ||
         (cmd && cmd->kind == DGXT_COMMAND_PROC && x->tcl->light_ops->tail_fails(x, cmd->mod, cmd->proc))))
        return;
    uint32_t     r     = tail_end(x, dgxt_value_ustr(s), x->sp - n, n, &how);
    dgxt_value_t words = dgxt_value_none(), v = dgxt_value_none();
    int32_t      c;
    if (own) {
        /* one whose proc has not run is no command yet: its words are kept for the error */
        if (!DGXT_OWN_READY(link)) {
            char        num[DGXT_NUM_TEXT_MAX];
            size_t      len;
            const char *label = dgxt_unit_proc_label(&mod->unit, DGXT_OWN_PROC(link), num, &len);
            if (dgxt_list_new(m, &x->cells[r], n + 1, &words) != DGXT_OK) c = dgxt_fail_nomem(&v);
            else c = fail_command(x, &v, label, len);
        } else {
            c = call_proc_at(x, mod, DGXT_OWN_PROC(link), r + 1, n, r, NULL, 0, how, &v);
            if (c == DGX_TCL_ERROR && dgxt_list_new(m, &x->cells[r], n + 1, &words) != DGXT_OK) words = dgxt_value_none();
        }
    } else if (!cmd) {
        /* a command in C lays its words out before it may fail: they are kept for the error */
        if (dgxt_list_new(m, &x->cells[r], n + 1, &words) != DGXT_OK) c = dgxt_fail_nomem(&v);
        else c = call_c_named(x, r + 1, n, r, dgxt_ustr_bytes(s), s->len, how, &v);
    } else {
        c = call(x, cmd, r + 1, n, r, dgxt_ustr_bytes(s), s->len, how, &v);
        /* a procedure or a struct that cannot be called leaves the words where they lay */
        if (c == DGX_TCL_ERROR && dgxt_list_new(m, &x->cells[r], n + 1, &words) != DGXT_OK) words = dgxt_value_none();
    }
    tail_called(x, r, how, words, c, v);
    dgxt_drop(m, words);
    tail_raise(x, c, v);
}

/*
 * The jump a command asked for, which waited for the procedure of the frame
 * on top to end normally: the procedure of id, checked again as the
 * modules may have changed, is called in its place with no words.
 */
static int32_t tail_jump(dgxt_ctx_t *x, uint32_t id, dgxt_value_t *out)
{
    dgxt_module_t *md;
    uint32_t       proc;
    uint8_t        how;
    int32_t        c = jump_target(x, x->frame, id, &md, &proc, out);
    if (c) return c;
    const dgxt_ustr_t *name = dgxt_unit_proc_name(&md->unit, proc);
    uint32_t           r    = tail_end(x, dgxt_value_ustr(name), x->sp, 0, &how);
    return call_proc_at(x, md, proc, r + 1, 0, r, NULL, 0, how, out);
}

static void light_place(dgxt_ctx_t *x);

/* what light.c leads to, the only reference to it: a firmware without light contexts and jumps leaves it out */
const dgxt_light_ops_t dgxt_light_ops = {first_ask, later_ask, tail_jump, light_bottom, tail_fails, light_place, jump_fast};

/*
 * TAILCALL_X, and the words tailcall left with a procedure that ends
 * normally: list, which it takes over, read as the words of a command, the
 * name first, which is called in place of the procedure of the frame on
 * top, looked up by its name as INVOKE_DYN_X looks one up. A value that is
 * no list is an error of the procedure, raised before it ends; an empty
 * list ends it with the empty string.
 */
static NOINLINE int32_t tail_list(dgxt_ctx_t *x, dgxt_value_t list, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    int32_t      c;
    *out = dgxt_value_none();
    if (dgxt_list_get(m, &list, &err) != DGXT_OK) {
        dgxt_drop(m, list);
        return dgxt_fail_status(x, out, &err);
    }
    size_t   count = dgxt_list_count(list);
    uint8_t  how;
    uint32_t r = tail_end(x, dgxt_value_none(), x->sp, 0, &how);
    if (!count) {
        x->cells[x->sp++] = dgxt_value_empty();
        dgxt_drop(m, list);
        return DGX_TCL_OK;
    }
    if (count > x->ncells - r) c = fail_deep(x, out);
    else {
        for (size_t i = 0; i < count; i++)
            x->cells[x->sp++] = dgxt_ref(dgxt_list_item(list, i));
        c = invoke_dyn(x, (uint32_t)count, how, out);
    }
    tail_called(x, r, how, list, c, *out);
    dgxt_drop(m, list);
    return c;
}

/*
 * What a procedure that ends normally calls in its place, the value of the
 * record DGXT_LATE_TAIL kept with its frame: the words tailcall left, or
 * the id of the procedure a command in C asked to jump to.
 */
static int32_t tail_late(dgxt_ctx_t *x, dgxt_value_t late, dgxt_value_t *out)
{
    if (late.kind != DGXT_INT) return tail_list(x, late, out);
    *out = dgxt_value_none();
    return x->tcl->light_ops->tail_jump(x, (uint32_t)late.i, out);
}

/* TAILCALL_X: the list of the words on top */
static NOINLINE void insn_tailcall_x(dgxt_ctx_t *x)
{
    dgxt_value_t v;
    int32_t      c = tail_list(x, x->cells[--x->sp], &v);
    tail_raise(x, c, v);
}

/*
 * tailcall ?command? ?arg ...? as a call of the core command: the words
 * kept with the frame of the procedure whose variables the code uses, in
 * place of any kept before, which go first, as in Tcl, and none kept when
 * there are none; then return.
 */
int32_t dgxt_core_tailcall(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t   *m = mem_of(x);
    dgxt_value_t *h = frame_at(x, var_frame(x, x->frame));
    if (f_kind(h) != DGXT_FRAME_PROC)
        return coded(x, fail_text(x, out, "tailcall can only be called from a proc, lambda or method"), out, DGXT_EC_TAILCALL);
    /*
     * a constructor ends with its object, a destructor with the empty string: nothing is called in place of either, as
     * the build says of a tailcall written as it is, nor in one next calls
     */
    if (ctor_or_dtor(&f_mod(h)->unit, f_block(h))) return fail_text(x, out, "tailcall stands in no constructor and no destructor");
    dgxt_late_t *l = tail_record(h);
    if (l) dgxt_drop(m, tail_take(h));
    if (n) {
        if (!l && (l = late_new(m, DGXT_LATE_TAIL, "", 0))) {
            l->next   = h[2].late;
            h[2].late = l;
        }
        if (!l || dgxt_list_new(m, w, n, &l->value) != DGXT_OK) return dgxt_fail_nomem(out);
    }
    return dgxt_process_return(x, DGX_TCL_OK, 1, dgxt_value_none(), dgxt_value_empty(), out);
}

/* ---- Ends of scripts and frames ----------------------------------------- */

static dgxt_module_t *module_holding(dgx_tcl_t *tcl, const void *p);

static void ctx_end(dgxt_ctx_t *x, int32_t code, dgxt_value_t v)
{
    drop_cells(x, 0, x->sp);
    x->sp     = 0;
    x->state  = DGXT_CTX_DONE;
    x->code   = code;
    x->result = v;
    /* the place of its error lies in a module, held until the context goes, for the program to be told of it */
    if (code == DGX_TCL_ERROR) {
        if (x->err_file) x->err_mod = module_holding(x->tcl, x->err_file);
        if (x->err_mod && x->err_mod->made) {
            dgxt_hold(x->err_mod);
            x->eheld = true;
        }
    }
}

/* the frame of the script of file x->script at the bottom of the stack */
DGXT_STEP static void script_start(dgxt_ctx_t *x)
{
    const dgxt_block_t *b = &x->mod->unit.blocks[x->script];
    if ((uint64_t)DGXT_FRAME_CELLS + b->stack > x->ncells) {
        x->err_mod = NULL;
        ctx_end(x, DGX_TCL_ERROR, dgxt_value_ustr(&too_deep_text.ustr));
        return;
    }
    frame_put(x->cells, DGXT_FRAME_SCRIPT, x->mod, x->script, DGXT_NO_FRAME, 0, 0, 0, 0, 0);
    x->frame = 0;
    x->sp    = DGXT_FRAME_CELLS;
}

/* the script at the bottom ended normally: the next one starts, or the context ends with v; under its stack lies only its frame */
DGXT_STEP static void script_done(dgxt_ctx_t *x, dgxt_value_t v)
{
    drop_cells(x, DGXT_FRAME_CELLS, x->sp);
    x->sp = 0;
    if (x->script + 1u < x->end) {
        dgxt_drop(mem_of(x), v);
        x->script++;
        script_start(x);
        return;
    }
    x->state  = DGXT_CTX_DONE;
    x->code   = DGX_TCL_OK;
    x->result = v;
}

/* the body or expression a command in C asked for ends, with a code and a value: the command, now on top, is told when called again */
static void body_done(dgxt_ctx_t *x, int32_t code, dgxt_value_t v)
{
    frame_pop(x);
    x->bcode   = code;
    x->bresult = v;
}

/*
 * DONE: the frame on top ends normally with v; a procedure that tailcall
 * left words with calls them in its place, a call that is no step of its
 * own: the call of tailcall that left them was one.
 */
DGXT_STEP static NOINLINE void frame_done(dgxt_ctx_t *x, dgxt_value_t v)
{
    dgxt_value_t *h    = frame_at(x, x->frame);
    uint8_t       kind = f_kind(h);
    if (kind == DGXT_FRAME_SCRIPT) {
        /* the runner under a light context or a procedure called from C holds nothing more: the result is the context's */
        if (x->origin == DGXT_ORIGIN_LIGHT) {
            x->sp     = 0;
            x->state  = DGXT_CTX_DONE;
            x->code   = DGX_TCL_OK;
            x->result = v;
            return;
        }
        script_done(x, v);
        return;
    }
    if (kind == DGXT_FRAME_BODY) {
        body_done(x, DGX_TCL_OK, v);
        return;
    }
    dgxt_value_t list = tail_take(h);
    if (list.kind != DGXT_NONE) {
        dgxt_drop(mem_of(x), v);
        int32_t code = tail_late(x, list, &v);
        tail_raise(x, code, v);
        return;
    }
    /* a record of an object is made only by a build that keeps the objects; a constructor that destroyed its object fails at its call */
    int32_t c = h[2].late && dgxt_build.objects ? dgxt_build.objects->end(x, h, &v) : DGX_TCL_OK;
    frame_pop(x);
    if (c) tail_raise(x, c, v);
    else x->cells[x->sp++] = v;
}

DGXT_USTR_CONST(break_text, "invoked \"break\" outside of a loop");
DGXT_USTR_CONST(continue_text, "invoked \"continue\" outside of a loop");

/* the error of a break or a continue that no loop takes */
static dgxt_value_t outside_loop(int32_t code)
{
    return dgxt_value_ustr(code == DGX_TCL_BREAK ? &break_text.ustr : &continue_text.ustr);
}

/* dgxt_light_ops_t::place */
static COLD void light_place(dgxt_ctx_t *x)
{
    const dgxt_unit_t  *u = &x->lmod->unit;
    const dgxt_block_t *b = dgxt_unit_proc(u, x->lproc);
    x->err_file           = dgxt_unit_str(u, b->file);
    x->err_fline          = dgxt_block_debug(u, u->procs[x->lproc])->line;
}

/* an error begins at the instruction at addr of the frame on top */
static void error_at(dgxt_ctx_t *x, uint32_t addr)
{
    const dgxt_value_t *h = frame_at(x, x->frame);
    x->err_mod            = f_mod(h);
    x->err_block          = f_block(h);
    x->err_addr           = (uint16_t)addr;
    x->err_file           = NULL;
    if (x->light && x->frame < DGXT_FRAME_CELLS) x->tcl->light_ops->place(x);
}

/* the place an error being raised began: the name of its file and its line; false when not known */
static bool place_of(const dgxt_ctx_t *x, const dgxt_ustr_t **file, uint32_t *line)
{
    if (x->err_file) {
        *file = x->err_file;
        *line = x->err_fline;
        return true;
    }
    if (!x->err_mod) return false;
    const dgxt_unit_t *u = &x->err_mod->unit;
    *file                = dgxt_unit_str(u, u->blocks[x->err_block].file);
    *line                = dgxt_unit_line(u, x->err_block, x->err_addr);
    return true;
}

/*
 * The next range of the block of frame h, from number *i on, that has an
 * exception of code raised at addr: one that takes it, or a range of a
 * script that an error passes through (DGXT_RANGE_INFO); *i is then its
 * number. Inner ranges come first.
 */
static const dgxt_range_t *range_for(const dgxt_value_t *h, uint32_t addr, int32_t code, uint32_t *i)
{
    const dgxt_unit_t  *u = &f_mod(h)->unit;
    const dgxt_block_t *b = &u->blocks[f_block(h)];
    const dgxt_range_t *r = dgxt_block_ranges(u, b);
    for (; *i < b->nranges; ++*i) {
        if (addr < r[*i].start || addr >= r[*i].end) continue;
        if (r[*i].kind == DGXT_RANGE_INFO) {
            if (code == DGX_TCL_ERROR) return &r[*i];
            continue;
        }
        if (r[*i].kind == DGXT_RANGE_CATCH || code == DGX_TCL_BREAK || (code == DGX_TCL_CONTINUE && r[*i].target2 != DGXT_NONE16)) return &r[*i];
    }
    return NULL;
}

/* the code of the error being raised, set here and not where it began: none, or that of a break that no loop takes */
static void set_code(dgxt_ctx_t *x, dgxt_ecode_t ec)
{
    dgxt_drop(mem_of(x), x->edetail);
    x->ecode   = (uint8_t)ec;
    x->edetail = dgxt_value_none();
}

/* a new chain and no options: the exception is not one return, error or throw raised */
static void fresh_exception(dgxt_ctx_t *x)
{
    dgxt_mem_t *m = mem_of(x);
    dgxt_drop(m, x->ropts);
    dgxt_drop(m, x->einfo);
    x->ropts   = dgxt_value_none();
    x->einfo   = dgxt_value_none();
    x->elogged = false;
    x->ecut    = false;
    x->etry    = false;
}

/*
 * A catch range takes an exception: what OPTIONS is to tell of it, Tcl's
 * return options, moved from the exception being raised. An error sets the
 * global variables errorInfo and errorCode.
 */
static void caught(dgxt_ctx_t *x, int32_t code, dgxt_value_t value)
{
    dgxt_mem_t *m     = mem_of(x);
    bool        error = code == DGX_TCL_ERROR || (code == DGX_TCL_RETURN && x->ret_code == DGX_TCL_ERROR);
    x->lingers        = true;
    dgxt_drop(m, x->opt_ropts);
    dgxt_drop(m, x->opt_info);
    dgxt_drop(m, x->opt_edetail);
    x->opt_completion = code;
    x->opt_code       = code == DGX_TCL_RETURN ? x->ret_code : code;
    x->opt_level      = code == DGX_TCL_RETURN ? x->ret_level : 0;
    x->opt_line       = x->eline;
    x->opt_ropts      = x->ropts;
    x->ropts          = dgxt_value_none();
    x->opt_has_ecode  = error;
    x->opt_ecode      = error ? x->ecode : DGXT_EC_NONE;
    if (code != DGX_TCL_ERROR || !place_of(x, &x->opt_file, &x->opt_fline)) x->opt_file = NULL;
    x->opt_edetail = error ? x->edetail : dgxt_value_none();
    if (error) x->edetail = dgxt_value_none();
    /* a return of an error that gave no -errorinfo has none */
    x->opt_has_info = code == DGX_TCL_ERROR || (error && x->einfo.kind != DGXT_NONE);
    x->opt_info     = x->einfo.kind != DGXT_NONE ? x->einfo : code == DGX_TCL_ERROR ? dgxt_ref(value) : dgxt_value_none();
    x->einfo        = dgxt_value_none();
    x->elogged = x->ecut = x->etry = false;
    if (code == DGX_TCL_ERROR) set_globals(x, x->opt_info, x->opt_ecode, x->opt_edetail);
    set_code(x, DGXT_EC_NONE);
    x->err_mod  = NULL;
    x->err_file = NULL;
}

/* the script at the bottom of frame h ends with an exception that nothing took, at addr */
static void script_ends(dgxt_ctx_t *x, int32_t code, dgxt_value_t value, const dgxt_value_t *h, uint32_t addr)
{
    /*
     * A return at the global level ends the script with the code it gives,
     * as when Tcl runs a file; one of a level that reaches further ends it
     * with the code of return itself, which no script takes.
     */
    file_quote_t how = FILE_WALK;
    if (code == DGX_TCL_RETURN) {
        if (x->ret_level == 1) code = x->ret_code;
        /* the error of a return begins at the command at the top level, its -errorcode and chain as return gave them */
        if (code == DGX_TCL_ERROR) {
            error_at(x, addr);
            how = x->einfo.kind == DGXT_NONE ? FILE_TOP : FILE_NONE;
        }
    }
    if (code == DGX_TCL_OK) {
        script_done(x, value);
        return;
    }
    if (code != DGX_TCL_ERROR) {
        dgxt_drop(mem_of(x), value);
        fresh_exception(x);
        if (code == DGX_TCL_BREAK || code == DGX_TCL_CONTINUE) {
            value = outside_loop(code);
            set_code(x, DGXT_EC_UNEXPECTED);
        } else {
            char   num[DGXT_NUM_TEXT_MAX];
            size_t len = dgxt_num_int_text(code, num);
            if (dgxt_fail(x, &value, "command returned bad code: ", num, len, NULL) != DGX_TCL_ERROR) value = dgxt_value_empty();
            set_code(x, DGXT_EC_NONE);
        }
        /* Tcl makes it an error of the command at the top level */
        error_at(x, addr);
        how = FILE_TOP;
    }
    log_file(x, h, addr, value, how);
    set_globals(x, x->einfo.kind != DGXT_NONE ? x->einfo : value, x->ecode, x->edetail);
    ctx_end(x, DGX_TCL_ERROR, value);
}

/*
 * Raises an exception of code with value, which it takes over, at address
 * x->at of the frame on top. The innermost range of the frame that takes it
 * gets it; when none does, the frame ends and its caller raises it at its
 * call, a break or a continue becoming an error there and a return ending
 * as many procedures as its level says. fresh: an exception that begins
 * here, not one going on from a callee. The chain of calls of an error
 * grows on its way, as Tcl's errorInfo does.
 */
static COLD void unwind(dgxt_ctx_t *x, int32_t code, dgxt_value_t value, bool fresh)
{
    dgxt_mem_t *m = mem_of(x);
    uint32_t    addr, at; /* where it is raised in the frame, and where it is said to be */
    /* the command that raised it wrote variables with traces: they never run, as Tcl runs none of a command that fails */
    if (x->tcl->trace_fire) x->tcl->trace_ops->cut(x);
again:
    /* a code that is none of the five came as a return of no level (other_code()): from here on it is itself */
    if (code == DGX_TCL_RETURN && !x->ret_level) code = x->ret_code;
    addr = at = x->at;
    if (fresh) {
        if (!x->eraised && !x->ekeep) fresh_exception(x);
        x->eraised = x->ekeep = false;
        if (code == DGX_TCL_ERROR) {
            /* an error raised again by try keeps the place it began at */
            if (!x->eplace) error_at(x, addr);
            if (!x->ecode_set) set_code(x, DGXT_EC_NONE);
            /* an error with its chain given is not logged where it is raised; its line is that given, or the last one */
            if (!x->elogged) log_at(x, frame_at(x, x->frame), addr, value);
            x->elogged = false;
        }
    }
    x->ecode_set = false;
    x->eplace    = false;
    for (;;) {
        dgxt_value_t       *h = frame_at(x, x->frame);
        const dgxt_range_t *r;
        uint32_t            i = 0;
        /*
         * The error leaves a script of a command Tcl runs uncompiled: the line
         * it adds, then the error is said to be at that command, its target,
         * which is quoted unless the error was at it already, as one of an
         * expression of the command is. It goes on to the ranges after, which
         * hold that one and its target alike: the search only goes forward.
         */
        while ((r = range_for(h, addr, code, &i)) && r->kind == DGXT_RANGE_INFO) {
            if (r->what == DGXT_INFO_SWITCH_ARM) log_arm(x, h, r, value);
            else if (info_texts[r->what].text) log_paren(x, value, info_texts[r->what].text, "", 0, "", info_texts[r->what].line);
            if (r->target != DGXT_NONE16) {
                log_from(x, h, r->target, value, at);
                at = r->target;
            }
            i++;
        }
        if (r) {
            uint32_t cut = x->frame + DGXT_FRAME_CELLS + r->depth;
            drop_cells(x, cut, x->sp);
            x->sp = cut;
            if (r->kind == DGXT_RANGE_CATCH) {
                caught(x, code, value);
                x->cells[x->sp++] = dgxt_value_int(code);
                x->cells[x->sp++] = value;
                h[1].aux16        = r->target;
            } else {
                dgxt_drop(m, value);
                h[1].aux16 = code == DGX_TCL_BREAK ? r->target : r->target2;
            }
            return;
        }
        if (f_kind(h) == DGXT_FRAME_SCRIPT) {
            script_ends(x, code, value, h, at);
            return;
        }
        /* a body a command in C asked for ends with the exception, which the command is told of, break and continue as they are */
        if (f_kind(h) == DGXT_FRAME_BODY) {
            if (code == DGX_TCL_ERROR && f_mod(h)->command && !f_block(h)) log_command(x, h, at, value);
            body_done(x, code, value);
            return;
        }
        /* the procedure ends with the exception; the name it was called by is known before its frame goes */
        bool error = code == DGX_TCL_ERROR || code == DGX_TCL_BREAK || code == DGX_TCL_CONTINUE;
        if (code == DGX_TCL_BREAK || code == DGX_TCL_CONTINUE) {
            dgxt_drop(m, value);
            value = outside_loop(code);
            fresh_exception(x);
        }
        /*
         * a constructor that ends with any other code than ok and error, by return: its call fails, with the value as
         * the message, as in TclOO, where new and create never end so
         */
        bool stillborn = code == DGX_TCL_RETURN && (x->ret_level > 1 || (x->ret_code != DGX_TCL_OK && x->ret_code != DGX_TCL_ERROR)) && h[2].late &&
                         dgxt_build.objects && makes_object(h);
        if (stillborn) fresh_exception(x);
        /* it ends with an error, its own or that of a return of one */
        bool failed = error || (code == DGX_TCL_RETURN && x->ret_level == 1 && x->ret_code == DGX_TCL_ERROR);
        if (error) log_proc(x, h, value);
        /* a procedure a list called: the words of the call stand for the list, then the line of eval or of uplevel */
        if (failed && how_list(f_how(h))) {
            dgxt_value_t words = dgxt_value_none();
            if (!call_words(x, h, false, &words)) words = dgxt_value_none();
            log_list(x, words, value, list_label(f_how(h)));
            dgxt_drop(m, words);
        }
        /* a procedure tailcall called: the words of the call, as Tcl quotes the command it evaluated, before the call of the caller */
        if (failed && f_how(h) == HOW_TAILCALL) log_tail_words(x, h, value);
        /* a return that ends the procedure normally: the words tailcall left with it are called in its place */
        if (code == DGX_TCL_RETURN && x->ret_level == 1 && x->ret_code == DGX_TCL_OK) {
            dgxt_value_t list = tail_take(h);
            if (list.kind != DGXT_NONE) {
                dgxt_drop(m, value);
                if ((code = tail_late(x, list, &value)) <= 0) return;
                /* an exception of the command or of the call, raised at the call of the procedure in the frame on top */
                x->at = (uint16_t)(f_pc(frame_at(x, x->frame)) - 1u);
                fresh = true;
                goto again;
            }
            /* a constructor that destroyed its object: the error of its call, raised there */
            int32_t c = h[2].late && dgxt_build.objects ? dgxt_build.objects->end(x, h, &value) : DGX_TCL_OK;
            if (c) {
                frame_pop(x);
                x->at = (uint16_t)(f_pc(frame_at(x, x->frame)) - 1u);
                code  = c;
                fresh = true;
                goto again;
            }
        }
        frame_pop(x);
        h    = frame_at(x, x->frame);
        addr = at = f_pc(h) - 1u;
        if (code == DGX_TCL_BREAK || code == DGX_TCL_CONTINUE) {
            code = DGX_TCL_ERROR;
            error_at(x, addr);
            set_code(x, DGXT_EC_UNEXPECTED);
        } else if (stillborn) {
            code         = DGX_TCL_ERROR;
            x->ret_code  = DGX_TCL_OK;
            x->ret_level = 1;
            error_at(x, addr);
            set_code(x, DGXT_EC_NONE);
            error = true;
        } else if (code == DGX_TCL_RETURN) {
            if (x->ret_level > 1) {
                x->ret_level--;
                continue;
            }
            code = x->ret_code;
            if (code == DGX_TCL_OK) {
                x->cells[x->sp++] = value;
                return;
            }
            if (code == DGX_TCL_RETURN) x->ret_code = DGX_TCL_OK, x->ret_level = 1;
            /* the error of a return begins at the call, its -errorcode and chain as return gave them */
            else if (code == DGX_TCL_ERROR) error_at(x, addr), error = true;
        }
        if (error) log_at(x, h, addr, value);
    }
}

/* ---- Return and try ----------------------------------------------------- */

/* the value of a key of a dictionary of options, or none */
static dgxt_value_t option(dgxt_ctx_t *x, dgxt_value_t d, const char *key)
{
    size_t pos;
    if (!dgxt_is_dict(d) || dgxt_dict_find(mem_of(x), d, dgxt_value_ctext(key, (uint32_t)strlen(key)), &pos) != DGXT_OK || pos == DGXT_DICT_NONE)
        return dgxt_value_none();
    return dgxt_dict_value(d, pos);
}

int32_t dgxt_process_return(dgxt_ctx_t *x, int32_t code, uint32_t level, dgxt_value_t ropts, dgxt_value_t result, dgxt_value_t *out)
{
    dgxt_mem_t *m = mem_of(x);
    *out          = result;
    if (code == DGX_TCL_OK && !level) {
        /* nothing is raised; the options are kept for a catch around it, as those of a return that ends its procedure normally */
        dgxt_drop(m, x->ropts);
        x->lingers = true;
        x->ropts   = ropts;
        return DGX_TCL_OK;
    }
    dgxt_drop(m, x->ropts);
    dgxt_drop(m, x->einfo);
    x->lingers = true;
    x->ropts   = ropts;
    x->einfo   = dgxt_value_none();
    x->elogged = x->ecut = x->etry = false;
    if (code == DGX_TCL_ERROR) {
        dgxt_value_t v = option(x, ropts, "-errorinfo");
        dgxt_text_t  t;
        /* a chain given is where the error begins, and adds nothing where it is raised */
        if (v.kind != DGXT_NONE && (!dgxt_text_peek(v, &t) || t.len)) {
            x->einfo   = dgxt_ref(v);
            x->elogged = true;
        }
        v = option(x, ropts, "-errorcode");
        dgxt_drop(m, x->edetail);
        x->ecode     = v.kind != DGXT_NONE ? DGXT_EC_CUSTOM : DGXT_EC_NONE;
        x->edetail   = dgxt_ref(v);
        x->ecode_set = true;
        dgxt_num_t num;
        v = option(x, ropts, "-errorline");
        /* in a module without lines it is a place of the module, as an error there gives it */
        if (v.kind != DGXT_NONE && dgxt_num_of(v, &num) == DGXT_NUM_INT) {
            const dgxt_value_t *h = frame_at(x, x->frame);
            x->eline              = num.i;
            x->emode              = f_kind(h) == DGXT_FRAME_NATIVE ? DGXT_ELINE_LINE : eline_mode(f_mod(h));
        }
    }
    x->eraised = true;
    if (!level) return plain_code(code) ? code : other_code(x, code);
    x->ret_code  = code;
    x->ret_level = level;
    return DGX_TCL_RETURN;
}

/*
 * TRY_MATCH of a trap: whether the -errorcode of the last exception a catch
 * took, an error, is a list that begins with the words of the handler.
 */
static int32_t trap_match(dgxt_ctx_t *x, const dgxt_ulist_t *handler, bool *match, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    dgxt_value_t ec;
    *match = false;
    if (x->opt_completion != DGX_TCL_ERROR) return DGX_TCL_OK;
    if (ecode_value(x, x->opt_ecode, x->opt_edetail, &ec) != DGXT_OK) return dgxt_fail_nomem(out);
    dgxt_status_t st = dgxt_list_get(m, &ec, &err);
    if (st != DGXT_OK) {
        /* a code that is no list is an error, as for Tcl's compiled trap */
        dgxt_drop(m, ec);
        return dgxt_fail_status(x, out, &err);
    }
    uint32_t words = handler->count - 1;
    *match         = st == DGXT_OK && dgxt_list_count(ec) >= words;
    for (uint32_t i = 0; *match && i < words; i++) {
        dgxt_text_t        t;
        const dgxt_ustr_t *w = dgxt_ulist_item(handler, i + 1);
        if (dgxt_text_of(m, dgxt_list_item(ec, i), &t) != DGXT_OK) {
            dgxt_drop(m, ec);
            return dgxt_fail_nomem(out);
        }
        *match = t.len == w->len && !memcmp(t.bytes, dgxt_ustr_bytes(w), t.len);
    }
    dgxt_drop(m, ec);
    return DGX_TCL_OK;
}

/* the place of the last exception a catch took, an error, in an outcome: its file, the line kept with it; else the empty string */
static dgxt_value_t outcome_place(const dgxt_ctx_t *x, int32_t code)
{
    if (code != DGX_TCL_ERROR || !x->opt_file) return dgxt_value_empty();
    dgxt_value_t p = dgxt_value_ustr(x->opt_file);
    uint32_t     l = x->opt_fline > DGXT_CTEXT_MAX ? DGXT_CTEXT_MAX : x->opt_fline;
    p.aux8         = (uint8_t)l;
    p.aux16        = (uint16_t)(l >> 8);
    return p;
}

/* a code of catch on the stack: an integer, or 0 in a module spoiled so that it is none */
static int32_t code_at(dgxt_value_t v)
{
    dgxt_num_t num;
    return dgxt_num_of(v, &num) == DGXT_NUM_INT ? num.i : 0;
}

/* OUTCOME: r c, a completion of catch, becomes the outcome r o p */
static COLD int32_t outcome(dgxt_ctx_t *x, dgxt_value_t *sp, dgxt_value_t *out)
{
    int32_t      code = code_at(sp[-1]), c;
    dgxt_value_t opts;
    if ((c = options(x, code, &opts, out))) return c;
    dgxt_drop(mem_of(x), sp[-1]);
    sp[-1] = opts;
    sp[0]  = outcome_place(x, code);
    return DGX_TCL_OK;
}

/* DURING: r o p c v, an outcome and the completion that interrupted it, become v and the options and the place of the completion */
static COLD int32_t during(dgxt_ctx_t *x, dgxt_value_t *sp, dgxt_value_t *out)
{
    dgxt_mem_t  *m    = mem_of(x);
    dgxt_error_t err  = {0};
    int32_t      code = code_at(sp[-2]), c;
    dgxt_value_t opts = dgxt_value_empty(), old = dgxt_value_none();
    if (code && (c = options(x, code, &opts, out))) return c;
    if (code == DGX_TCL_ERROR) {
        /* the outcome it interrupted, a normal end written as its options */
        if (sp[-4].kind != DGXT_EMPTY) old = dgxt_ref(sp[-4]);
        else if ((c = options(x, 0, &old, out))) {
            dgxt_drop(m, opts);
            return c;
        }
        dgxt_status_t st = dgxt_dict_put(m, &opts, dgxt_value_ctext("-during", 7), old, &err);
        dgxt_drop(m, old);
        if (st != DGXT_OK) {
            dgxt_drop(m, opts);
            return dgxt_fail_nomem(out);
        }
    }
    dgxt_value_t v = sp[-1];
    for (int i = 2; i <= 5; i++)
        dgxt_drop(m, sp[-i]);
    sp[-5] = v;
    sp[-4] = opts;
    sp[-3] = outcome_place(x, code);
    return DGX_TCL_OK;
}

/*
 * RAISE: the outcome r o p goes on, r on the stack, or is raised as return
 * -options o r raises it; an error at the place p, when it has one.
 */
static COLD int32_t raise_outcome(dgxt_ctx_t *x, dgxt_value_t r, dgxt_value_t o, dgxt_value_t p, dgxt_value_t *out)
{
    if (o.kind == DGXT_EMPTY) {
        *out = dgxt_ref(r);
        return DGX_TCL_OK;
    }
    dgxt_value_t words[2] = {dgxt_value_ctext("-options", 8), o}, ropts;
    int32_t      code;
    uint32_t     level;
    int32_t      c = dgxt_return_options(x, words, 2, true, &code, &level, &ropts, out);
    if (c || (c = dgxt_process_return(x, code, level, ropts, dgxt_ref(r), out)) != DGX_TCL_ERROR) return c;
    /* at the top level of a script Tcl runs try uncompiled, and logs no command of an error it raises again with its chain */
    x->etry = x->elogged && f_kind(frame_at(x, x->frame)) == DGXT_FRAME_SCRIPT;
    if (p.kind != DGXT_USTR) return c;
    x->err_file  = p.ustr;
    x->err_fline = dgxt_ctext_len(p);
    x->eplace    = true;
    return c;
}

/* ---- The loop ----------------------------------------------------------- */

/*
 * The general ways of instructions, out of the loop. Each returns
 * DGX_TCL_OK or the code of an exception with its value in *out; one that
 * tests something returns YES when the test holds.
 */
#define YES (-1)

/* LIST_ADD: the value on top of sp appended to the list n places below the top after its pop, then dropped */
static NOINLINE int32_t insn_list_add(dgxt_ctx_t *x, dgxt_value_t *sp, uint32_t n, dgxt_value_t *out)
{
    dgxt_error_t err = {0};
    if (dgxt_list_append(mem_of(x), sp - 2 - n, sp[-1], &err) != DGXT_OK) return dgxt_fail_nomem(out);
    dgxt_drop(mem_of(x), sp[-1]);
    return DGX_TCL_OK;
}

/* JUMP_TRUE, JUMP_FALSE: YES when the value is true */
static NOINLINE int32_t insn_truth(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *out)
{
    bool    b;
    int32_t c = truth(x, v, &b, out);
    return c ? c : b ? YES : DGX_TCL_OK;
}

/* INVOKE_CORE, INVOKE_CORE_X (how): core command core with the n words on top, or with those of the list on top */
DGXT_HOT DGXT_NEAR static NOINLINE int32_t insn_invoke_core(dgxt_ctx_t *x, uint32_t core, uint32_t n, uint8_t how, dgxt_value_t *out)
{
    int32_t c;
    if (how == DGXT_I_INVOKE_CORE_X && (c = spread(x, &n, out))) return c;
    return invoke_core(x, core, x->sp - n, n, x->sp - n, out);
}

/* UPVAR_L: local slot made to stand for the variable of the caller named other, by the core command when it is not one of the short way */
DGXT_STEP static NOINLINE int32_t insn_upvar(dgxt_ctx_t *x, uint32_t slot, dgxt_value_t other, dgxt_value_t *out)
{
    if (upvar_quick(x, other, slot)) return DGX_TCL_OK;
    const dgxt_value_t *h    = frame_at(x, x->frame);
    dgxt_value_t        w[2] = {other, dgxt_value_ustr(local_name(f_mod(h), f_block(h), slot))};
    return dgxt_core_fns[DGXT_CORE_UPVAR](x, w, 2, out);
}

/* LSET_L, LSET_G at pc: the core command lset with the name of the variable and the two words on top */
static NOINLINE int32_t insn_lset(dgxt_ctx_t *x, const dgxt_module_t *mod, const uint8_t *pc, dgxt_value_t *out)
{
    const dgxt_unit_t *u    = &mod->unit;
    dgxt_value_t      *top  = x->cells + x->sp;
    const dgxt_ustr_t *name = pc[0] == DGXT_I_LSET_L ? local_name(mod, f_block(frame_at(x, x->frame)), pc[1]) : dgxt_unit_str(u, u->names[U16(pc + 1)].name);
    dgxt_value_t       w[]  = {dgxt_value_ustr(name), top[-2], top[-1]}, r;
    int32_t            c    = dgxt_core_fns[DGXT_CORE_LSET](x, w, 3, &r);
    /* a word read as a list is one from then on */
    top[-2] = w[1];
    top[-1] = w[2];
    if (c) {
        *out = r;
        return c;
    }
    drop_cells(x, x->sp - 2, x->sp);
    top[-2] = r;
    x->sp--;
    return x->state == DGXT_CTX_READY ? DGX_TCL_OK : DGXT_PAUSED;
}

/* INVOKE, INVOKE_X (how): the command name links to, with the n words on top, or with those of the list on top */
static NOINLINE int32_t insn_invoke(dgxt_ctx_t *x, dgxt_module_t *mod, uint16_t name, uint32_t n, uint8_t how, dgxt_value_t *out)
{
    int32_t c;
    if (how == DGXT_I_INVOKE_X && (c = spread(x, &n, out))) return c;
    void *link = mod->unit.links[name];
    /* a method through the table of the class of the object, then called by its number, or the method in C the place names */
    uint32_t kind = mod->unit.names[name].kind;
    if (kind == DGXT_NAME_SLOT) {
        uint32_t proc;
        if ((c = dgxt_build.classes->slot(x, mod, mod->unit.names[name].sig, &proc, out))) return c;
        link = DGXT_OWN_LINK(proc);
        if (proc & DGXT_SLOT_C) name = (uint16_t)(proc & ~DGXT_SLOT_C), kind = DGXT_NAME_METHOD;
    }
    /*
     * my or next of a method in C, or of the constructor in C, for the object of the method, and a method in C of a
     * place: the object first, laid out now; a module with classes alone has such a call, which only a build that keeps
     * the classes loads
     */
    if (kind == DGXT_NAME_METHOD) return dgxt_build.classes->method(x, mod, name, n, out);
    if (DGXT_IS_OWN(link)) {
        if (!DGXT_OWN_READY(link)) {
            char        num[DGXT_NUM_TEXT_MAX];
            size_t      len;
            const char *label = dgxt_unit_proc_label(&mod->unit, DGXT_OWN_PROC(link), num, &len);
            return fail_command(x, out, label, len);
        }
        /* my or next of a method whose object was destroyed */
        const dgxt_value_t *self = n ? &x->cells[x->sp - n] : NULL;
        if (self && self->kind == DGXT_REF && (self->ref->flags & (DGXT_OBJECT_DEAD | DGXT_OBJECT_DYING)) && kind >= DGXT_NAME_OWN &&
            dgxt_build.objects && (c = dgxt_build.objects->gone(x, &mod->unit, DGXT_OWN_PROC(link), (uint8_t)kind, self->ref, out)))
            return c;
        return call_proc_at(x, mod, DGXT_OWN_PROC(link), x->sp - n, n, x->sp - n, NULL, 0, how, out);
    }
    const dgxt_command_t *cmd = cmd_link(x->tcl, mod, name);
    const dgxt_ustr_t    *s   = dgxt_unit_str(&mod->unit, mod->unit.names[name].name);
    if (!cmd) return call_c_named(x, x->sp - n, n, x->sp - n, dgxt_ustr_bytes(s), s->len, how, out);
    return call(x, cmd, x->sp - n, n, x->sp - n, dgxt_ustr_bytes(s), s->len, how, out);
}

/* INVOKE_DYN, INVOKE_DYN_X (how): the n words on top, or those of the list on top, the name first; none gives the empty string */
static NOINLINE int32_t insn_invoke_dyn(dgxt_ctx_t *x, uint32_t n, uint8_t how, dgxt_value_t *out)
{
    int32_t c;
    if (how == DGXT_I_INVOKE_DYN_X && (c = spread(x, &n, out))) return c;
    if (n) return invoke_dyn(x, n, how, out);
    x->cells[x->sp++] = dgxt_value_empty();
    return DGX_TCL_OK;
}

/* GLOBAL: local slot of the frame on top made an alias of the global variable name links to */
DGXT_STEP static COLD int32_t insn_global(dgxt_ctx_t *x, uint8_t slot, uint16_t name, dgxt_value_t *out)
{
    dgxt_value_t *h = frame_at(x, x->frame);
    dgxt_var_t   *g = var_link(x->tcl, f_mod(h), name);
    if (!g) return dgxt_fail_nomem(out);
    const dgxt_ustr_t *s = local_name(f_mod(h), f_block(h), slot);
    /* in a body a command in C runs, the local is one of the procedure, whose frame keeps the records of its links */
    return make_alias(x, frame_at(x, var_frame(x, x->frame)), &x->cells[f_locals(h) + slot], g, dgxt_ustr_bytes(s), s->len, out);
}

/*
 * FOREACH_NEXT and FOREACH_NEXT_L: the next turn of a loop of n lists, cj
 * variables for list j in counts, its state in the n + 1 values from
 * state on, the lists, then the count of turns, which lie on top of the
 * stack sp or in locals: YES when the lists are done; DGX_TCL_OK when a
 * turn begins, the values of its variables pushed and the top of the
 * stack left in x->sp.
 */
DGXT_STEP DGXT_NEAR_FEW static NOINLINE int32_t foreach_next(dgxt_ctx_t *x, dgxt_value_t *sp, uint32_t n, const uint8_t *counts, dgxt_value_t *state,
                                                             dgxt_value_t *out)
{
    /* a module may be spoiled in ways its check does not see: the state of the loop is looked at */
    bool sane = state[n].kind == DGXT_INT && state[n].i >= 0;
    /* the common loop, of one list: a place past any that memory holds may wrap around only in a spoiled loop, and is looked at below */
    if (n == 1 && sane && dgxt_is_list(state[0])) {
        size_t count = dgxt_list_count(state[0]), at = (size_t)state[1].i * counts[0];
        if (at >= count) return YES;
        state[1].i++;
        for (uint32_t k = counts[0]; k--;) {
            if (at + k >= count) *sp++ = dgxt_value_empty();
            else if (state[0].kind == DGXT_LIST) *sp++ = dgxt_ref(state[0].list->items[at + k]);
            else *sp++ = dgxt_ulist_value(state[0].ulist, at + k);
        }
        x->sp = (uint32_t)(sp - x->cells);
        return DGX_TCL_OK;
    }
    bool     more = false;
    uint64_t i;
    for (uint32_t j = 0; j < n; j++)
        sane = sane && dgxt_is_list(state[j]);
    if (!sane) return fail_text(x, out, "foreach: its lists are spoiled");
    i = (uint32_t)state[n].i;
    for (uint32_t j = 0; j < n; j++)
        more = more || i * counts[j] < dgxt_list_count(state[j]);
    if (!more) return YES;
    state[n].i++;
    for (uint32_t j = n; j--;) {
        size_t count = dgxt_list_count(state[j]);
        for (uint32_t k = counts[j]; k--;) {
            uint64_t e = i * counts[j] + k;
            *sp++      = e < count ? dgxt_ref(dgxt_list_item(state[j], (size_t)e)) : dgxt_value_empty();
        }
    }
    x->sp = (uint32_t)(sp - x->cells);
    return DGX_TCL_OK;
}

/* TRY_MATCH: YES when the handler, constant k of mod, takes the completion whose code is on top of sp */
static COLD int32_t insn_try_match(dgxt_ctx_t *x, const dgxt_value_t *sp, const dgxt_module_t *mod, uint16_t k, dgxt_value_t *out)
{
    const dgxt_ulist_t *handler = dgxt_unit_list(&mod->unit, k);
    dgxt_num_t          num;
    bool                match = dgxt_num_of(sp[-1], &num) == DGXT_NUM_INT && num.i == dgxt_ulist_item(handler, 0)->i;
    int32_t             c;
    if (match && handler->count > 1 && (c = trap_match(x, handler, &match, out))) return c;
    return match ? YES : DGX_TCL_OK;
}

/* TRY_NUM: the value on top of sp becomes the number it reads as, if it reads as one */
static NOINLINE int32_t insn_try_num(dgxt_ctx_t *x, dgxt_value_t *sp, dgxt_value_t *out)
{
    dgxt_num_t   num;
    dgxt_value_t r;
    int32_t      c;
    if (DGXT_IS_WIDE(sp[-1].kind)) return DGX_TCL_OK;
    switch (dgxt_num_of(sp[-1], &num)) {
    case DGXT_NUM_INT:
        r = dgxt_value_int(num.i);
        break;
    case DGXT_NUM_FLOAT:
        if ((c = float_value(x, num.f, &r, out))) return c;
        break;
    case DGXT_NUM_OVERFLOW:
        return fail_num(x, out, DGXT_NUM_ERR_OVERFLOW);
    default:
        return DGX_TCL_OK;
    }
    dgxt_drop(mem_of(x), sp[-1]);
    sp[-1] = r;
    return DGX_TCL_OK;
}

/* a unary operator: the value on top of sp becomes its result */
static NOINLINE int32_t insn_unary(dgxt_ctx_t *x, int op, dgxt_value_t *sp, dgxt_value_t *out)
{
    dgxt_value_t r;
    int32_t      c = op_unary(x, op, sp[-1], &r, out);
    if (c) return c;
    dgxt_drop(mem_of(x), sp[-1]);
    sp[-1] = r;
    return DGX_TCL_OK;
}

/* a binary operator: the two values on top of sp become its result, under the top */
DGXT_STEP static NOINLINE int32_t insn_binary(dgxt_ctx_t *x, int op, dgxt_value_t *sp, dgxt_value_t *out)
{
    dgxt_value_t r;
    int32_t      c = op_binary(x, op, sp[-2], &sp[-1], &r, out);
    if (c) return c;
    dgxt_drop(mem_of(x), sp[-1]);
    dgxt_drop(mem_of(x), sp[-2]);
    sp[-2] = r;
    return DGX_TCL_OK;
}

/* STR_EQ and STR_NE (ne) of the two values on top of sp, whose result goes under the top */
DGXT_STEP DGXT_NEAR_STEP static NOINLINE int32_t insn_str_eq(dgxt_ctx_t *x, bool ne, dgxt_value_t *sp, dgxt_value_t *out)
{
    bool    equal;
    int32_t c = texts_equal(x, sp[-2], sp[-1], &equal, out);
    if (c) return c;
    dgxt_drop(mem_of(x), sp[-1]);
    dgxt_drop(mem_of(x), sp[-2]);
    sp[-2] = dgxt_value_int(equal != ne);
    return DGX_TCL_OK;
}

/* an operator .K: the value on top of sp becomes its result with the integer k for b */
static NOINLINE int32_t insn_binary_k(dgxt_ctx_t *x, int op, dgxt_value_t *sp, int32_t k, dgxt_value_t *out)
{
    dgxt_value_t b = dgxt_value_int(k), r;
    int32_t      c = op_binary(x, op, sp[-1], &b, &r, out);
    /* in and ni read b as a list in place */
    dgxt_drop(mem_of(x), b);
    if (c) return c;
    dgxt_drop(mem_of(x), sp[-1]);
    sp[-1] = r;
    return DGX_TCL_OK;
}

/* an operator .KF: the value on top of sp becomes its result with the float of the bits for b */
static NOINLINE int32_t insn_binary_kf(dgxt_ctx_t *x, int op, dgxt_value_t *sp, int32_t bits, dgxt_value_t *out)
{
    dgxt_value_t b = {.kind = DGXT_FLOAT}, r;
    b.i            = bits;
    int32_t c      = op_binary(x, op, sp[-1], &b, &r, out);
    if (c) return c;
    dgxt_drop(mem_of(x), sp[-1]);
    sp[-1] = r;
    return DGX_TCL_OK;
}

/*
 * The short ways of the loop read only values that own no memory and hold
 * their number: integers, floats, and module strings whose number the
 * compiler gave. Any other value goes the general way, which reads it.
 */
static inline __attribute__((always_inline)) bool quick_int(dgxt_value_t v, int32_t *i)
{
    /* an integer is the common case: the compiler lays its way out straight */
    if (__builtin_expect(v.kind == DGXT_INT, 1)) *i = v.i;
    else if (v.kind == DGXT_USTR && v.ustr->num == 1 + DGXT_NUM_INT) *i = v.ustr->i;
    else return false;
    return true;
}

/*
 * JUMP_CMP and its forms at pc, cmp being its operand: *outcome is that of
 * comparing a and b, 0 below, 1 equal, 2 above, 3 unordered, as cmp has
 * its bits; an operator of order in cmp compares numbers only.
 */
DGXT_STEP static NOINLINE int32_t insn_jump_cmp(dgxt_ctx_t *x, const uint8_t *pc, uint8_t cmp, const dgxt_value_t *sp, int32_t *outcome, dgxt_value_t *out)
{
    dgxt_value_t a, b;
    int32_t      c;
    int          r;
    /* the values read from locals, which have references of their own */
    bool la = false, lb = false;
    switch (pc[0]) {
    case DGXT_I_JUMP_CMP:
        a = sp[-2];
        b = sp[-1];
        break;
    case DGXT_I_JUMP_CMP_K:
        a = sp[-1];
        b = dgxt_value_int(I32(pc + 1));
        break;
    case DGXT_I_JUMP_CMP_LL:
        if ((c = read_local(x, pc[1], &a, out))) return c;
        if ((c = read_local(x, pc[2], &b, out))) {
            dgxt_drop(mem_of(x), a);
            return c;
        }
        la = lb = true;
        break;
    default:
        if ((c = read_local(x, pc[1], &a, out))) return c;
        b  = dgxt_value_int(I32(pc + 2));
        la = true;
        break;
    }
    unsigned order = cmp >> DGXT_CMP_OP_SHIFT;
    c              = order ? compare_order(x, DGXT_OP_LT + (int)order - 1, a, b, &r, out) : compare(x, a, b, &r, out);
    if (la) dgxt_drop(mem_of(x), a);
    if (lb) dgxt_drop(mem_of(x), b);
    if (c) return c;
    *outcome = r + 1;
    return DGX_TCL_OK;
}

/* LINDEX_K: the value on top of sp, read as a list, becomes its element at index i, the end counted back from -1, or the empty string */
static NOINLINE int32_t insn_lindex(dgxt_ctx_t *x, dgxt_value_t *sp, int32_t i, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    if (dgxt_list_get(m, &sp[-1], &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
    int64_t      count = (int64_t)dgxt_list_count(sp[-1]), at = i < 0 ? count + i : i;
    dgxt_value_t r = at >= 0 && at < count ? dgxt_ref(dgxt_list_item(sp[-1], (size_t)at)) : dgxt_value_empty();
    dgxt_drop(m, sp[-1]);
    sp[-1] = r;
    return DGX_TCL_OK;
}

/* LLENGTH: the value on top of sp, read as a list, becomes the number of its elements */
static NOINLINE int32_t insn_llength(dgxt_ctx_t *x, dgxt_value_t *sp, dgxt_value_t *out)
{
    dgxt_mem_t  *m   = mem_of(x);
    dgxt_error_t err = {0};
    if (dgxt_list_get(m, &sp[-1], &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
    size_t count = dgxt_list_count(sp[-1]);
    if (count > INT32_MAX) return dgxt_fail_overflow(x, out);
    dgxt_drop(m, sp[-1]);
    sp[-1] = dgxt_value_int((int32_t)count);
    return DGX_TCL_OK;
}

/* CASE: YES when the text of v is that of the string k */
DGXT_STEP static NOINLINE int32_t insn_case(dgxt_ctx_t *x, dgxt_value_t v, const dgxt_ustr_t *k, dgxt_value_t *out)
{
    dgxt_text_t t;
    if (dgxt_text_of(mem_of(x), v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    return t.len == k->len && !memcmp(t.bytes, dgxt_ustr_bytes(k), k->len) ? YES : DGX_TCL_OK;
}

/* the number of a value, an integer or a float, as a float, for a short way */
static inline __attribute__((always_inline)) bool quick_float(const dgxt_value_t *v, float *f)
{
    if (v->kind == DGXT_FLOAT) *f = v->f;
    else if (v->kind == DGXT_INT) *f = (float)v->i;
    else if (v->kind == DGXT_USTR && v->ustr->num == 1 + DGXT_NUM_FLOAT) *f = v->ustr->f;
    else if (v->kind == DGXT_USTR && v->ustr->num == 1 + DGXT_NUM_INT) *f = (float)v->ustr->i;
    else return false;
    return true;
}

/*
 * Makes a module string that is a number, not NaN, its number, for an
 * arithmetic operator, whose errors on numbers do not name them; false for
 * any other value but a number.
 */
DGXT_NEAR_STEP static NOINLINE bool make_number(dgxt_value_t *v)
{
    if (v->kind == DGXT_INT || v->kind == DGXT_FLOAT) return true;
    if (v->kind != DGXT_USTR) return false;
    const dgxt_ustr_t *u = v->ustr;
    if (u->num == 1 + DGXT_NUM_INT) *v = dgxt_value_int(u->i);
    else if (u->num == 1 + DGXT_NUM_FLOAT && u->f == u->f) *v = dgxt_value_float(u->f);
    else return false;
    return true;
}

/*
 * An operator .L, MUL, DIV, ADD or SUB, for what the loop leaves: the value
 * on top of sp becomes its result with the local slot for b. Numbers of
 * module strings, as the elements of a constant list are, and an integer
 * with a float are worked out here.
 */
DGXT_STEP static NOINLINE int32_t insn_binary_l(dgxt_ctx_t *x, int op, dgxt_value_t *sp, uint32_t slot, dgxt_value_t *out)
{
    dgxt_value_t b = x->cells[f_locals(frame_at(x, x->frame)) + slot], r;
    int32_t      ir;
    if (b.kind == DGXT_ALIAS) b = *b.link;
    if (make_number(&b) && make_number(&sp[-1])) {
        if (b.kind == DGXT_INT && sp[-1].kind == DGXT_INT) {
            if (op == DGXT_OP_MUL   ? !__builtin_mul_overflow(sp[-1].i, b.i, &ir)
                : op == DGXT_OP_ADD ? !__builtin_add_overflow(sp[-1].i, b.i, &ir)
                                    : op == DGXT_OP_SUB && !__builtin_sub_overflow(sp[-1].i, b.i, &ir)) {
                sp[-1].i = ir;
                return DGX_TCL_OK;
            }
        } else {
            float fa = sp[-1].kind == DGXT_INT ? (float)sp[-1].i : sp[-1].f, fb = b.kind == DGXT_INT ? (float)b.i : b.f;
            fa = op == DGXT_OP_MUL ? fa * fb : op == DGXT_OP_DIV ? fa / fb : op == DGXT_OP_ADD ? fa + fb : fa - fb;
            if (fa == fa) {
                sp[-1] = dgxt_value_float(fa);
                return DGX_TCL_OK;
            }
        }
    }
    int32_t c = read_local(x, slot, &b, out);
    if (c) return c;
    c = op_binary(x, op, sp[-1], &b, &r, out);
    dgxt_drop(mem_of(x), b);
    if (c) return c;
    dgxt_drop(mem_of(x), sp[-1]);
    sp[-1] = r;
    return DGX_TCL_OK;
}

/* the float of the bits i; the builtin by its own name, as ESP-IDF builds with -fno-builtin-memcpy, which makes memcpy a call */
static inline __attribute__((always_inline)) float float_of(int32_t i)
{
    float f;
    __builtin_memcpy(&f, &i, sizeof f);
    return f;
}

/*
 * The cell a local that is a link writes by the short way: the cell it
 * leads to, unless that is a link too, or the value of a global variable
 * with a flag, which go the general way.
 */
static inline __attribute__((always_inline)) dgxt_value_t *alias_cell(dgxt_value_t *cell)
{
    dgxt_value_t *to = cell->link;
    if (dgxt_is_link(to->kind) || ((cell->aux8 & DGXT_LINK_GLOBAL) && var_of(to)->flags)) return NULL;
    return to;
}

/* a cell of a local without a value yet, written in two stores as well */
static inline __attribute__((always_inline)) void cell_none(dgxt_value_t *cell)
{
    put_kind(cell, DGXT_NONE);
    cell->i = 0;
}

/*
 * The loop runs an instruction by the address of its code in a table, and
 * takes short ways for what is common: integers and floats in operators
 * and jumps, plain locals, values that own no memory. Everything else goes
 * to the functions above. A step, of which a run takes at most *steps, is
 * a jump back, a call of a command, or an exception: between two steps the
 * code only goes forward. An instruction that raises has pc past it.
 *
 * The compiler lays the handlers out in the order they are written: GCC
 * does so at -Os, and at -O2 by the simple order of blocks this file is
 * built with (CMakeLists.txt). Those that common scripts run come first
 * and the ways out of the loop after them; the less common and the rare
 * ones, with the general ways, follow its return. So the code a step runs
 * lies together, and fewer of its lines meet in one set of the instruction
 * cache. The labels of the general ways are marked GENERAL, so that a short
 * way runs straight on and its test of the value does not jump.
 */

/*
 * A call of procedure p of mod by the short way whose n words, on top of the stack sp, are not one for each parameter, or
 * which is a method: the default values of the parameters left out are pushed, and the top of the stack is given back;
 * NULL for a call that goes the long way, for args, an error, or a method whose object my or next calls after destroy.
 */
DGXT_STEP static NOINLINE dgxt_value_t *invoke_fit(const dgxt_module_t *mod, const dgxt_block_t *p, dgxt_value_t *sp, uint32_t n)
{
    const dgxt_value_t *w = sp - n;
    if (n > p->nparams || (p->flags & ~DGXT_PROC_KEEP)) return NULL;
    if (p->parent != DGXT_NONE16 && n && w->kind == DGXT_REF && (w->ref->flags & (DGXT_OBJECT_DEAD | DGXT_OBJECT_DYING))) return NULL;
    const uint16_t *defaults = dgxt_block_defaults(&mod->unit, p);
    for (; n < p->nparams; n++) {
        if (defaults[n] == DGXT_NONE16) return NULL;
        *sp++ = dgxt_unit_value(&mod->unit, defaults[n]);
    }
    return sp;
}

/*
 * TAILCALL, pc past it, by the short way: a procedure linked already, with neither args nor copies of its parameters,
 * called with a word for each of them, gets its frame where the frame that ends lay, when that frame keeps no records and
 * was not of a list eval ran. False for the rest, which goes to insn_tailcall().
 */
DGXT_STEP static NOINLINE bool tailcall_fit(dgxt_ctx_t *x, dgxt_module_t *mod, const uint8_t *pc)
{
    const dgxt_command_t *cmd = mod->unit.links[U16(pc - 3)];
    dgxt_value_t         *sp = x->cells + x->sp, *h = x->cells + x->frame;
    dgxt_module_t        *pm = NULL;
    uint32_t              pi = 0, n = pc[-1];
    if (DGXT_OWN_READY(cmd)) pm = mod, pi = DGXT_OWN_PROC(cmd);
    else if (cmd && !DGXT_IS_OWN(cmd) && cmd->kind == DGXT_COMMAND_PROC) pm = cmd->mod, pi = cmd->proc;
    if (!pm || h[2].late || how_list(f_how(h))) return false;
    const dgxt_block_t *pr = dgxt_unit_proc(&pm->unit, pi);
    const dgxt_block_t *pb = pr;
    dgxt_value_t       *r = x->cells + f_result(h), *w = r + 1, *nh = w + pb->nlocals, *c;
    /* the header of the frame that ends may lie where the locals go */
    uint32_t prev = f_prev(h);
    /* at the bottom of a light context the procedure becomes the one its record names, when it fits; else the long way tells why not */
    if (pr->flags || n != pr->nparams || (uint32_t)(nh - x->cells) + DGXT_FRAME_CELLS + pb->stack > x->ncells ||
        (prev == DGXT_LIGHT_BOTTOM && x->light && !light_fits(x, pm, pi)) ||
        (pr->parent != DGXT_NONE16 && n && sp[-(int)n].kind == DGXT_REF && (sp[-(int)n].ref->flags & (DGXT_OBJECT_DEAD | DGXT_OBJECT_DYING))))
        return false;
    if (prev == DGXT_LIGHT_BOTTOM && x->light) {
        x->lmod  = pm;
        x->lproc = (uint16_t)pi;
    }
    for (c = r; c < h; c++)
        dgxt_drop(mem_of(x), *c);
    for (c = h + DGXT_FRAME_CELLS; c < sp - n; c++)
        dgxt_drop(mem_of(x), *c);
    *r = (dgxt_value_t){.kind = DGXT_USTR,
                        .ustr = DGXT_IS_OWN(cmd) ? dgxt_unit_proc_name(&mod->unit, pi)
                                                 : dgxt_unit_str(&mod->unit, mod->unit.names[U16(pc - 3)].name)};
    /* the words move down, never onto a word not yet moved */
    for (c = sp - n; c < sp; c++)
        w[c - (sp - n)] = *c;
    for (c = w + n; c < nh; c++)
        *c = dgxt_value_none();
    frame_put(nh, DGXT_FRAME_PROC, pm, pm->unit.procs[pi], prev, (uint32_t)(w - x->cells), (uint32_t)(r - x->cells), HOW_TAILCALL, (uint8_t)n,
              (uint8_t)n);
    x->frame = (uint16_t)(nh - x->cells);
    x->sp    = (uint32_t)(nh + DGXT_FRAME_CELLS - x->cells);
    return true;
}

/*
 * What the loop keeps of the block it runs: its module, its code, its
 * locals, and the steps left. The calls of the loop save only some of the
 * registers of Xtensa (a2 to a7 across a call8), too few for all that the
 * loop keeps besides pc, sp and the context: GCC then gave each of these a
 * register or a place in the frame anew with every change of the loop, and
 * the short ways ran faster or slower by a few percent for no change of
 * their own. On Xtensa run therefore lies in the frame, its address taken
 * (DGXT_RUN_IN_MEMORY), which leaves the registers to pc, sp, the context
 * and the table of handlers; RISC-V saves twelve registers across a call
 * and keeps the fields of run in registers.
 */
typedef struct
{
    dgxt_module_t *mod;
    const uint8_t *code;
    dgxt_value_t  *locals;
    uint32_t       budget;
    uint32_t       vector; /* vector_word() */
} run_t;

#if defined(__XTENSA__)
#define DGXT_RUN_IN_MEMORY 1
#else
#define DGXT_RUN_IN_MEMORY 0
#endif

/* the label of a general way: GCC takes the code that leads to it for the less likely; clang has no such attribute */
#if defined(__GNUC__) && !defined(__clang__)
#define GENERAL __attribute__((cold))
#else
#define GENERAL
#endif

DGXT_HOT DGXT_LOOP void dgxt_ctx_run(dgxt_ctx_t *x, uint32_t *steps)
{
    if (x->state != DGXT_CTX_READY || !*steps) return;
    dgxt_value_t  *sp, ev, rv;
    const uint8_t *pc;
    uint32_t       n;
    run_t          run = {.budget = *steps, .vector = vector_word(x->tcl)};
#if DGXT_RUN_IN_MEMORY
    /* its address given where GCC cannot see what becomes of it: run lies in the frame */
    __asm__ volatile("" : : "r"(&run) : "memory");
#endif
    /*
     * The operands of a short way are plain variables, no unions and never passed by address to a function that is not
     * inline: so GCC keeps them in registers and gives them no place in the frame. They are set here for the compiler,
     * which takes any label whose address is taken for a place the table may lead to. Floats that no other handler reads
     * are declared in their blocks: one declared here lies in the frame on Xtensa, as no register of floats outlives a
     * call.
     */
    int32_t ec, ir = 0, ia = 0, ib = 0;
    float   fr = 0;
    /* an element of a vector: of vec, number n; for a write what the stack is to be after it, and the bytes it takes */
    const dgx_tcl_vector_t *vec  = NULL;
    const dgxt_value_t     *from = NULL;
    dgxt_value_t           *top  = NULL;
    uint32_t                step = 0;
    /* the table of handlers, below, in a variable whose value GCC cannot see: else it loads its address at every step */
    const void *const *table;

    /* a byte that is no opcode, and an opcode left out of the list by mistake, lead to the error, never to address 0 */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverride-init"
    /* DGXT_TABLES of the same: dgx_tcl_priv.h tells why */
    static const void *const go[DGXT_TABLES][256] = {[0 ... DGXT_TABLES - 1] = {
        [0 ... 255]                                 = &&l_invalid,
        [DGXT_I_PUSH_EMPTY]                         = &&l_push_empty,
        [DGXT_I_PUSH_CONST]                         = &&l_push_const,
        [DGXT_I_PUSH_INT]                           = &&l_push_int,
        [DGXT_I_POP]                                = &&l_pop,
        [DGXT_I_POPN]                               = &&l_popn,
        [DGXT_I_SWAP]                               = &&l_swap,
        [DGXT_I_PICK]                               = &&l_pick,
        [DGXT_I_CONCAT]                             = &&l_concat,
        [DGXT_I_LIST]                               = &&l_list,
        [DGXT_I_LIST_CONCAT]                        = &&l_list_concat,
        [DGXT_I_LIST_ADD]                           = &&l_list_add,
        [DGXT_I_JUMP]                               = &&l_jump,
        [DGXT_I_JUMP_TRUE]                          = &&l_jump_true,
        [DGXT_I_JUMP_FALSE]                         = &&l_jump_false,
        [DGXT_I_DONE]                               = &&l_done,
        [DGXT_I_RETURN]                             = &&l_return,
        [DGXT_I_BREAK]                              = &&l_break,
        [DGXT_I_CONTINUE]                           = &&l_continue,
        [DGXT_I_INVOKE_CORE]                        = &&l_invoke_core,
        [DGXT_I_INVOKE]                             = &&l_invoke,
        [DGXT_I_INVOKE_DYN]                         = &&l_invoke_dyn,
        [DGXT_I_INVOKE_CORE_X]                      = &&l_invoke_core_x,
        [DGXT_I_INVOKE_X]                           = &&l_invoke_x,
        [DGXT_I_INVOKE_DYN_X]                       = &&l_invoke_dyn_x,
        [DGXT_I_INVOKE_C]                           = &&l_invoke_c,
        [DGXT_I_INVOKE_C_X]                         = &&l_invoke_c_x,
        [DGXT_I_TAILCALL]                           = &&l_tailcall,
        [DGXT_I_TAILCALL_X]                         = &&l_tailcall_x,
        [DGXT_I_PROC]                               = &&l_proc,
        [DGXT_I_STRUCT]                             = &&l_struct,
        [DGXT_I_GLOBAL]                             = &&l_global,
        [DGXT_I_FOREACH_START]                      = &&l_foreach_start,
        [DGXT_I_FOREACH_NEXT]                       = &&l_foreach_next,
        [DGXT_I_OPTIONS]                            = &&l_options,
        [DGXT_I_TRY_MATCH]                          = &&l_try_match,
        [DGXT_I_OUTCOME]                            = &&l_outcome,
        [DGXT_I_DURING]                             = &&l_during,
        [DGXT_I_RAISE]                              = &&l_raise,
        [DGXT_I_TRY_NUM]                            = &&l_try_num,
        [DGXT_I_NEG]                                = &&l_neg,
        [DGXT_I_PLUS]                               = &&l_unary,
        [DGXT_I_NOT]                                = &&l_not,
        [DGXT_I_BITNOT]                             = &&l_unary,
        [DGXT_I_POW]                                = &&l_binary,
        [DGXT_I_MUL]                                = &&l_mul,
        [DGXT_I_DIV]                                = &&l_div,
        [DGXT_I_MOD]                                = &&l_mod,
        [DGXT_I_ADD]                                = &&l_add,
        [DGXT_I_SUB]                                = &&l_sub,
        [DGXT_I_SHL... DGXT_I_SHRU]                 = &&l_binary,
        [DGXT_I_LT]                                 = &&l_lt,
        [DGXT_I_GT]                                 = &&l_gt,
        [DGXT_I_LE]                                 = &&l_le,
        [DGXT_I_GE]                                 = &&l_ge,
        [DGXT_I_EQ]                                 = &&l_eq,
        [DGXT_I_NE]                                 = &&l_ne,
        [DGXT_I_STR_EQ... DGXT_I_STR_NE]            = &&l_str_eq,
        [DGXT_I_STR_LT... DGXT_I_NI]                = &&l_binary,
        [DGXT_I_BITAND]                             = &&l_bitand,
        [DGXT_I_BITXOR]                             = &&l_bitxor,
        [DGXT_I_BITOR]                              = &&l_bitor,
        [DGXT_I_CALL_FN]                            = &&l_call_fn,
        [DGXT_I_LOAD_L]                             = &&l_load_l,
        [DGXT_I_LOAD_G]                             = &&l_load_g,
        [DGXT_I_LOAD_S... DGXT_I_LOAD_GE]           = &&l_var,
        [DGXT_I_STORE_L]                            = &&l_store_l,
        [DGXT_I_STORE_G]                            = &&l_store_g,
        [DGXT_I_STORE_S... DGXT_I_STORE_GE]         = &&l_var,
        [DGXT_I_INCR_L]                             = &&l_incr_l,
        [DGXT_I_INCR_G]                             = &&l_incr_g,
        [DGXT_I_INCR_S... DGXT_I_LAPPEND_L - 1]     = &&l_var,
        [DGXT_I_LAPPEND_L]                          = &&l_lappend_l,
        [DGXT_I_LAPPEND_G]                          = &&l_lappend_g,
        [DGXT_I_LAPPEND_G + 1 ... DGXT_I_EXISTS_GE] = &&l_var,
        [DGXT_I_LOAD_LIST_L]                        = &&l_load_list_l,
        [DGXT_I_LOAD_LIST_G]                        = &&l_load_list_g,
        [DGXT_I_LOAD_LIST_S... DGXT_I_LOAD_LIST_GE] = &&l_var,
        [DGXT_I_PUSH_I32]                           = &&l_push_i32,
        [DGXT_I_PUSH_FLOAT]                         = &&l_push_float,
        [DGXT_I_JUMP_CMP]                           = &&l_jump_cmp,
        [DGXT_I_JUMP_CMP_K]                         = &&l_jump_cmp_k,
        [DGXT_I_JUMP_CMP_LL]                        = &&l_jump_cmp_ll,
        [DGXT_I_JUMP_CMP_LK]                        = &&l_jump_cmp_lk,
        [DGXT_I_LINDEX_K]                           = &&l_lindex_k,
        [DGXT_I_STORE_L_VOID]                       = &&l_store_l_void,
        [DGXT_I_STORE_G_VOID]                       = &&l_store_g_void,
        [DGXT_I_INCR_L_VOID]                        = &&l_incr_l_void,
        [DGXT_I_INCR_G_VOID]                        = &&l_incr_g_void,
        [DGXT_I_INCR_L_K]                           = &&l_incr_l_k,
        [DGXT_I_INCR_G_K]                           = &&l_incr_g_k,
        [DGXT_I_INVOKE_C_K]                         = &&l_invoke_c_k,
        [DGXT_I_INVOKE_C_K8]                        = &&l_invoke_c_k8,
        [DGXT_I_INVOKE_C_V]                         = &&l_invoke_c_v,
        [DGXT_I_INVOKE_C8_V]                        = &&l_invoke_c8_v,
        [DGXT_I_INVOKE_C_K_V]                       = &&l_invoke_c_k_v,
        [DGXT_I_INVOKE_C_K8_V]                      = &&l_invoke_c_k8_v,
        [DGXT_I_INVOKE_C8]                          = &&l_invoke_c8,
        [DGXT_I_PAUSE]                              = &&l_pause,
        [DGXT_I_MUL_KF... DGXT_I_SUB_KF]            = &&l_arith_kf,
        [DGXT_I_POW_K]                              = &&k_general,
        [DGXT_I_MUL_K]                              = &&l_mul_k,
        [DGXT_I_DIV_K]                              = &&l_div_k,
        [DGXT_I_MOD_K]                              = &&l_mod_k,
        [DGXT_I_ADD_K]                              = &&l_add_k,
        [DGXT_I_SUB_K]                              = &&l_sub_k,
        [DGXT_I_SHL_K... DGXT_I_SHRU_K]             = &&k_general,
        [DGXT_I_LT_K... DGXT_I_NE_K]                = &&l_compare_k,
        [DGXT_I_STR_EQ_K... DGXT_I_NI_K]            = &&k_general,
        [DGXT_I_BITAND_K]                           = &&l_bitand_k,
        [DGXT_I_BITXOR_K]                           = &&l_bitxor_k,
        [DGXT_I_BITOR_K]                            = &&l_bitor_k,
        [DGXT_I_PUSH_HEAP]                          = &&l_push_heap,
        [DGXT_I_LLENGTH]                            = &&l_llength,
        [DGXT_I_CASE]                               = &&l_case,
        [DGXT_I_FOREACH_START_L]                    = &&l_foreach_start_l,
        [DGXT_I_FOREACH_NEXT_L]                     = &&l_foreach_next_l,
        [DGXT_I_FOREACH_END_L]                      = &&l_foreach_end_l,
        [DGXT_I_PARAM]                              = &&l_param,
        [DGXT_I_PARAM_SET]                          = &&l_owner,
        [DGXT_I_PARAM_SET_VOID]                     = &&l_param_set_void,
        [DGXT_I_PARAM_INCR]                         = &&l_owner,
        [DGXT_I_PARAM_INCR_K]                       = &&l_param_incr_k,
        [DGXT_I_FIELD]                              = &&l_owner,
        [DGXT_I_OBJVAR]                             = &&l_objects,
        [DGXT_I_OBJ_NEW]                            = &&l_objects,
        [DGXT_I_OBJ_CREATE]                         = &&l_objects,
        [DGXT_I_MUL_L]                              = &&l_mul_l,
        [DGXT_I_DIV_L]                              = &&l_div_l,
        [DGXT_I_ADD_L]                              = &&l_add_l,
        [DGXT_I_SUB_L]                              = &&l_sub_l,
        [DGXT_I_LSET_L]                             = &&l_lset_l,
        [DGXT_I_LSET_G]                             = &&l_lset_g,
        [DGXT_I_UPVAR_L]                            = &&l_upvar_l,
        [DGXT_I_ELEM]                               = &&l_elem,
        [DGXT_I_LOAD_LE]                            = &&l_load_le,
        [DGXT_I_STORE_LE]                           = &&l_store_le,
        [DGXT_I_INCR_LE]                            = &&l_incr_le,
        [DGXT_I_ELEM_CALL]                          = &&l_elem_call,
        [DGXT_I_LOAD_GE]                            = &&l_load_ge,
        [DGXT_I_STORE_GE]                           = &&l_store_ge,
        [DGXT_I_INCR_GE]                            = &&l_incr_ge,
        [DGXT_I_PATH]                               = &&l_path,
        [DGXT_I_ADD_LLS]                            = &&l_add_lls,
        [DGXT_I_SUB_LLS]                            = &&l_sub_lls,
        [DGXT_I_MUL_LLS]                            = &&l_mul_lls,
        [DGXT_I_ADD_LLL]                            = &&l_add_lll,
        [DGXT_I_MUL_LLL]                            = &&l_mul_lll,
        [DGXT_I_ADD_SLL]                            = &&l_add_sll,
        [DGXT_I_ADD_LKS]                            = &&l_add_lks,
        [DGXT_I_SUB_LKS]                            = &&l_sub_lks,
        [DGXT_I_MUL_LKS]                            = &&l_mul_lks,
        [DGXT_I_ADD_LFS]                            = &&l_add_lfs,
        [DGXT_I_MUL_LFS]                            = &&l_mul_lfs,
        [DGXT_I_MOD_SLS]                            = &&l_mod_sls,
        [DGXT_I_MOVE_LL]                            = &&l_move_ll,
        [DGXT_I_LOAD_LL]                            = &&l_load_ll,
        [DGXT_I_INCR_LL]                            = &&l_incr_ll,
        [DGXT_I_LINDEX_LLS]                         = &&l_lindex_lls,
        [DGXT_I_LINDEX_LLA]                         = &&l_lindex_lla,
        [DGXT_I_ELEM_LS]                            = &&l_elem_ls,
        [DGXT_I_ELEM_LLS]                           = &&l_elem_lls,
        [DGXT_I_ELEM_LL]                            = &&l_elem_ll,
        [DGXT_I_ELEM_LLL]                           = &&l_elem_lll,
        [DGXT_I_ELEM_LA]                            = &&l_elem_la,
        [DGXT_I_ELEM_LLA]                           = &&l_elem_lla,
        [DGXT_I_ELEM_SET_LK]                        = &&l_elem_set_lk,
        [DGXT_I_ELEM_SET_LL]                        = &&l_elem_set_ll,
        [DGXT_I_ELEM_SET_LLK]                       = &&l_elem_set_llk,
        [DGXT_I_ELEM_SET_LLL]                       = &&l_elem_set_lll,
        [DGXT_I_ELEM_INCR_LK]                       = &&l_elem_incr_lk,
        [DGXT_I_ELEM_GET]                           = &&l_elem_get,
        [DGXT_I_ELEM_PUT_K]                         = &&l_elem_put_k,
        [DGXT_I_ELEM_PUT_L]                         = &&l_elem_put_l,
        [DGXT_I_LSET_LKL]                           = &&l_lset_lkl,
        [DGXT_I_JUMP_CMP_SF]                        = &&l_jump_cmp_sf,
        [DGXT_I_JUMP_CMP_SL]                        = &&l_jump_cmp_sl,
        [DGXT_I_FOREACH_NEXT_LL]                    = &&l_foreach_next_ll,
        [DGXT_I_INCR_JUMP_LK]                       = &&l_incr_jump_lk,
        [DGXT_I_INCR_JUMP_LL]                       = &&l_incr_jump_ll,
    }};
#pragma GCC diagnostic pop

#define NEXT() goto *table[*pc]
#define LOAD()                    \
    do {                          \
        sp = x->cells + x->sp;    \
        LOAD_CODE();              \
    } while (0)
/* all but the stack, for a way that knows its top */
#define LOAD_CODE()                                                           \
    do {                                                                      \
        const dgxt_value_t *h_ = x->cells + x->frame;                         \
        run.mod                = f_mod(h_);                                   \
        run.code               = dgxt_unit_code(&run.mod->unit, f_block(h_)); \
        pc                     = run.code + f_pc(h_);                         \
        run.locals             = x->cells + f_locals(h_);                     \
    } while (0)
#define SAVE() (x->sp = (uint32_t)(sp - x->cells), x->cells[x->frame + 1].aux16 = (uint16_t)(pc - run.code))
/* dgxt_ref() and dgxt_drop() with the test of the kind here, the call only for a value that owns memory */
#define REF(v)                                              \
    do {                                                    \
        if (DGXT_COUNTED((v).kind)) ++*(uint32_t *)(v).obj; \
    } while (0)
#define DROP(v)                                              \
    do {                                                     \
        if (DGXT_COUNTED((v).kind)) dgxt_drop(mem_of(x), v); \
    } while (0)
/*
 * v, a reference of its own, takes the place of the value of cell c, which is let go after it: the release function of
 * an object of the program may read and write the cell. Told apart first, a number replaced is not kept meanwhile.
 */
#define REPLACE(c, v)                  \
    do {                               \
        if (DGXT_COUNTED((c)->kind)) { \
            dgxt_value_t old = *(c);   \
            *(c)             = (v);    \
            dgxt_drop(mem_of(x), old); \
        } else *(c) = (v);             \
    } while (0)
/* goes on at target t of the block from the instruction at pc; a jump back is a step */
#define JUMP(t)                              \
    do {                                     \
        const uint8_t *to_ = run.code + (t); \
        if (to_ <= pc && !--run.budget) {    \
            pc = to_;                        \
            goto out;                        \
        }                                    \
        pc = to_;                            \
        NEXT();                              \
    } while (0)
/* whether kind is that of a value that owns no memory: neither a link nor none, nor one with a count of references */
#define PLAIN(kind) ((uint32_t)(kind) - DGXT_EMPTY < DGXT_COUNTED_FROM - DGXT_EMPTY)
/* whether the two values on top are of the kind k */
#define BOTH(k) (sp[-2].kind == (k) && sp[-1].kind == (k))
/* writes a number to a cell in two stores: a compound literal leaves copies of itself in the frame on Xtensa */
#define PUT_INT(cell, v)             \
    do {                             \
        put_kind(&(cell), DGXT_INT); \
        (cell).i = (v);              \
    } while (0)
#define PUT_FLOAT(cell, v)             \
    do {                               \
        put_kind(&(cell), DGXT_FLOAT); \
        (cell).f = (v);                \
    } while (0)
/* an arithmetic operator: on two integers when ok and on two floats here, on other numbers at arith_mixed */
#define ARITH(ok, op)                  \
    do {                               \
        if (BOTH(DGXT_INT)) {          \
            ia = sp[-2].i;             \
            ib = sp[-1].i;             \
            if (ok) goto put_same;     \
            goto l_binary;             \
        }                              \
        if (BOTH(DGXT_FLOAT)) {        \
            fr = sp[-2].f op sp[-1].f; \
            goto put_float;            \
        }                              \
        goto arith_mixed;              \
    } while (0)
/* the operator with a local for b, or the variable the local is a link to: the kind of the two is one, else the general way */
#define ARITH_L(ok, op)                                      \
    do {                                                     \
        const dgxt_value_t *b    = &run.locals[pc[1]];       \
        uint32_t            kind = b->kind;                  \
        if (kind == DGXT_ALIAS) b = b->link, kind = b->kind; \
        if (kind != sp[-1].kind) goto arith_l_general;       \
        if (kind == DGXT_FLOAT) {                            \
            fr = sp[-1].f op b->f;                           \
            goto put_float_l;                                \
        }                                                    \
        if (kind != DGXT_INT) goto arith_l_general;          \
        ia = sp[-1].i;                                       \
        ib = b->i;                                           \
        if (ok) goto put_int_l;                              \
        goto arith_l_general;                                \
    } while (0)
/*
 * Joined instructions. What their short way leaves goes on at the first of the instructions they stand for: each handler
 * has one jump there, of its own by the number, which GCC may not see through or share between them, else it puts a jump
 * over a jump into the way of every test.
 */
#define JOINED_REST(label)                     \
    rest:                                      \
    __asm__ volatile("" : : "i"(__COUNTER__)); \
    goto label
/* a local that is a link: the variable it leads to, for one more look */
#define JOINED_LINK(v) ((v)->kind == DGXT_ALIAS ? (v)->link : (v))
/* an operator on two locals */
#define JOINED_LL(ok, op, to_int, to_float)                                              \
    do {                                                                                 \
        __label__ rest, look;                                                            \
        const dgxt_value_t *a = &run.locals[pc[1]], *b = &run.locals[pc[3]];             \
    look:                                                                                \
        if (__builtin_expect(a->kind == DGXT_INT, 1)) {                                  \
            if (__builtin_expect(b->kind != DGXT_INT, 0)) goto rest;                     \
            ia = a->i;                                                                   \
            ib = b->i;                                                                   \
            if (__builtin_expect(!(ok), 0)) goto rest;                                   \
            goto to_int;                                                                 \
        }                                                                                \
        if (__builtin_expect(a->kind == DGXT_FLOAT && b->kind == DGXT_FLOAT, 1)) {       \
            fr = a->f op b->f;                                                           \
            goto to_float;                                                               \
        }                                                                                \
        if (a->kind == DGXT_ALIAS) {                                                     \
            a = a->link;                                                                 \
            b = JOINED_LINK(b);                                                          \
            if (a->kind != DGXT_ALIAS) goto look;                                        \
        }                                                                                \
        JOINED_REST(l_load_l);                                                           \
    } while (0)
/* an operator on a local and an integer, or a float */
#define JOINED_LK(ok)                                                                    \
    do {                                                                                 \
        __label__ rest;                                                                  \
        const dgxt_value_t *a = &run.locals[pc[1]];                                      \
        if (__builtin_expect(a->kind != DGXT_INT, 0)) goto rest;                         \
        ia = a->i;                                                                       \
        ib = (int8_t)pc[3];                                                              \
        if (__builtin_expect(!(ok), 0)) goto rest;                                       \
        PUT_INT(*sp, ir);                                                                \
        sp++;                                                                            \
        pc += 7;                                                                         \
        NEXT();                                                                          \
        JOINED_REST(l_load_l);                                                           \
    } while (0)
#define JOINED_LF(op)                                                                    \
    do {                                                                                 \
        __label__ rest;                                                                  \
        const dgxt_value_t *a = &run.locals[pc[1]];                                      \
        if (__builtin_expect(a->kind == DGXT_ALIAS, 0)) a = a->link;                     \
        if (__builtin_expect(a->kind != DGXT_FLOAT, 0)) goto rest;                       \
        fr = a->f op float_of(I32(pc + 3));                                              \
        if (__builtin_expect(fr != fr, 0)) goto rest;                                    \
        PUT_FLOAT(*sp, fr);                                                              \
        sp++;                                                                            \
        pc += 7;                                                                         \
        NEXT();                                                                          \
        JOINED_REST(l_load_l);                                                           \
    } while (0)
/* v: the element of the list in a local, or in the variable it is a link to, at the integer in another; the block has a label rest */
#define JOINED_ELEMENT(v)                                                                \
    const dgxt_value_t *l = &run.locals[pc[1]], *at = &run.locals[pc[3]];                \
    if (l->kind == DGXT_ALIAS) l = l->link;                                              \
    if (__builtin_expect(l->kind != DGXT_LIST || at->kind != DGXT_INT, 0)) goto rest;    \
    if (__builtin_expect((uint32_t)at->i >= l->list->count, 0)) goto rest;               \
    const dgxt_value_t *v = &l->list->items[at->i]
/*
 * The place of an element in the vector of a local, by the index in the first locals of a joined instruction and the
 * constants of its ELEM at e: vec and n. outside is where it goes for one past the edge, rest is a label of the block.
 */
#define ELEM_PLACE(e, two, outside)                                                     \
    do {                                                                                \
        const dgxt_value_t *at = &run.locals[pc[1]];                                    \
        vec                    = vector_var(x, &run.locals[(e)[3]], run.vector);        \
        if (__builtin_expect(!vec || at->kind != DGXT_INT, 0)) goto rest;               \
        n = (uint32_t)at->i + (uint32_t)(int8_t)(e)[5];                                 \
        if (two) {                                                                      \
            const dgxt_value_t *row = &run.locals[pc[3]];                               \
            if (__builtin_expect(row->kind != DGXT_INT, 0)) goto rest;                  \
            const uint32_t y = (uint32_t)row->i + (uint32_t)(int8_t)(e)[6];             \
            if (__builtin_expect(n >= vec->width || y >= vec->height, 0)) goto outside; \
            n += y * vec->stride;                                                       \
        } else {                                                                        \
            if (__builtin_expect(n >= vec->count, 0)) goto outside;                     \
            if (__builtin_expect(vec->stride != vec->width, 0)) goto rest;              \
        }                                                                               \
    } while (0)
/* it is read at to, or is 0 at zero, with pc past the instructions joined, size bytes */
#define ELEM_LOAD(e, two, size, to, zero)                                                                               \
    do {                                                                                                                \
        __label__ rest, outside;                                                                                        \
        ELEM_PLACE(e, two, outside);                                                                                    \
        pc += (size);                                                                                                   \
        goto to;                                                                                                        \
    outside:                                                                                                            \
        if ((e)[1] != (DGXT_ELEM_LOAD_ZERO << DGXT_ELEM_SHIFT | DGXT_ELEM_LOCAL) || ((two) && !vec->height)) goto rest; \
        if (!(two) && vec->stride != vec->width) goto rest;                                                             \
        ir = 0;                                                                                                         \
        pc += (size);                                                                                                   \
        goto zero;                                                                                                      \
        JOINED_REST(l_load_l);                                                                                          \
    } while (0)
/* value sets what is written at to, which steps over the size bytes when it has done it */
#define ELEM_WRITE(e, two, size, value, to) \
    do {                                    \
        __label__ rest;                     \
        ELEM_PLACE(e, two, rest);           \
        value;                              \
        top  = sp;                          \
        step = (size);                      \
        goto to;                            \
        JOINED_REST(l_load_l);              \
    } while (0)
/* the place of vector get $v $i and vector set $v $i value */
#define ELEM_CALLED                                                         \
    vec                    = vector_var(x, &run.locals[pc[1]], run.vector); \
    const dgxt_value_t *at = &run.locals[pc[3]];                            \
    if (__builtin_expect(!vec || at->kind != DGXT_INT, 0)) goto rest;       \
    n = (uint32_t)at->i;                                                    \
    if (__builtin_expect(n >= vec->count || vec->stride != vec->width, 0)) goto rest
/* element n of vec in ir, or in fr */
#define ELEM_READ(to_int, to_float)                                                       \
    do {                                                                                  \
        if (__builtin_expect(vec->kind == DGX_TCL_VECTOR_UINT8, 1)) {                     \
            ir = ((const uint8_t *)vec->data)[n];                                         \
            goto to_int;                                                                  \
        }                                                                                 \
        if (vec->kind == DGX_TCL_VECTOR_INT16) ir = ((const int16_t *)vec->data)[n];      \
        else if (vec->kind == DGX_TCL_VECTOR_INT32) ir = ((const int32_t *)vec->data)[n]; \
        else if (vec->kind == DGX_TCL_VECTOR_INT8) ir = ((const int8_t *)vec->data)[n];   \
        else if (vec->kind == DGX_TCL_VECTOR_FLOAT) {                                     \
            fr = ((const float *)vec->data)[n];                                           \
            goto to_float;                                                                \
        } else ir = vector_other(vec, n);                                                 \
        goto to_int;                                                                      \
    } while (0)
/* a comparison: of integers here, of floats at compare_floats */
#define COMPARE(cmp)                                                                 \
    do {                                                                             \
        if (!quick_int(sp[-2], &ia) || !quick_int(sp[-1], &ib)) goto compare_floats; \
        ir = ia cmp ib;                                                              \
        goto put_int;                                                                \
    } while (0)
/* a bitwise operator on integers */
#define BITS(op)                                                               \
    do {                                                                       \
        if (!quick_int(sp[-2], &ia) || !quick_int(sp[-1], &ib)) goto l_binary; \
        ir = ia op ib;                                                         \
        goto put_int;                                                          \
    } while (0)
/* the operators .K, b the integer of the instruction: as ARITH, COMPARE and BITS */
#define ARITH_K(ok)                                 \
    do {                                            \
        ib = I32(pc + 1);                           \
        if (!quick_int(sp[-1], &ia)) goto k_floats; \
        if (ok) goto put_int_k;                     \
        goto k_general;                             \
    } while (0)
#define BITS_K(op)                                   \
    do {                                             \
        if (!quick_int(sp[-1], &ia)) goto k_general; \
        ir = ia op I32(pc + 1);                      \
        goto put_int_k;                              \
    } while (0)
/* the outcome of comparing integers or floats that are not NaN, for the cmp of a jump: 0 below, 1 equal, 2 above */
#define OUTCOME(a, b) ((a) < (b) ? 0 : (a) == (b) ? 1 : 2)
/* the jump, pc past it, of a counter now ir by comparing it with ib: as cmp_take, short for a loop that goes on while it is below */
#define COUNT_JUMP                                      \
    do {                                                \
        if (__builtin_expect(ir >= ib, 0)) {            \
            ia = ir;                                    \
            goto cmp_ints;                              \
        }                                               \
        if (__builtin_expect(pc[-3] & 1, 1)) {          \
            const uint8_t *to = run.code + U16(pc - 2); \
            if (to < pc && !--run.budget) {             \
                pc = to;                                \
                goto out;                               \
            }                                           \
            pc = to;                                    \
        }                                               \
        NEXT();                                         \
    } while (0)
/* a jump by comparing two floats, in an instruction of len bytes with pop operands on the stack; NaN goes the general way */
#define CMP_FLOATS(a, b, len, pop)      \
    do {                                \
        const float a_ = (a), b_ = (b); \
        if (a_ < b_) ir = 0;            \
        else if (a_ == b_) ir = 1;      \
        else if (a_ > b_) ir = 2;       \
        else {                          \
            n = len;                    \
            goto cmp_general;           \
        }                               \
        sp -= pop;                      \
        pc += len;                      \
        goto cmp_take;                  \
    } while (0)
/* a string of the module that runs, which has one string for each text (code.h) */
#define OWN_STR(u) ((uintptr_t)(u) - (uintptr_t)run.mod->unit.base < run.mod->unit.size)

    /* the comparisons, from LT to NE: bit 0, 1 or 2 tells whether one holds when a is below, equal to or above b */
    static const uint8_t holds[] = {
        [DGXT_I_LT - DGXT_I_LT] = 1, [DGXT_I_GT - DGXT_I_LT] = 4, [DGXT_I_LE - DGXT_I_LT] = 3,
        [DGXT_I_GE - DGXT_I_LT] = 6, [DGXT_I_EQ - DGXT_I_LT] = 2, [DGXT_I_NE - DGXT_I_LT] = 5,
    };

    __asm__("" : "=r"(table) : "0"(go[DGXT_TABLE_OF(go)]));
    if (f_kind(frame_at(x, x->frame)) == DGXT_FRAME_NATIVE) goto resume;
    LOAD();
    NEXT();

resume:
    /* a command in C is called again, its pause over or the body it asked for run: a call, so a step */
    if ((ec = native_enter(x, &ev)) == DGXT_AGAIN) goto again;
    if (ec && x->state != DGXT_CTX_READY) {
        if (x->state == DGXT_CTX_TRACE) goto traced;
        run.budget--;
        goto stop;
    }
resumed:
    /* its result is on the stack of its caller, or its exception is raised at the call, or a body it asked for runs */
    LOAD();
    if (ec) goto raise;
    if (!--run.budget) goto out;
    NEXT();

l_push_empty:
    *sp++ = dgxt_value_empty();
    pc += 1;
    NEXT();
l_push_const: {
    /* as dgxt_unit_value() and dgxt_unit_code_block() read a constant */
    uint32_t    c  = run.mod->unit.consts[U16(pc + 1)];
    const void *at = run.mod->unit.base + DGXT_CONST_OFFSET(c);
    pc += 3;
    if (DGXT_CONST_KIND(c) == DGXT_CONST_CODE) *sp++ = (dgxt_value_t){.kind = DGXT_CODE, .aux16 = (uint16_t)*(const uint32_t *)at, .mod = run.mod};
    else if (DGXT_CONST_KIND(c) == DGXT_CONST_LIST) *sp++ = (dgxt_value_t){.kind = DGXT_ULIST, .ulist = at};
    else *sp++ = (dgxt_value_t){.kind = DGXT_USTR, .ustr = at};
    NEXT();
}
l_push_int:
    PUT_INT(*sp, (int8_t)pc[1]);
    sp++;
    pc += 2;
    NEXT();
l_push_i32:
    PUT_INT(*sp, I32(pc + 1));
    sp++;
    pc += 5;
    NEXT();
l_pop:
    --sp;
    /* the result of lappend, which the variable holds too, is let go here */
    if (DGXT_COUNTED(sp->kind)) {
        if (*(uint32_t *)sp->obj > 1) --*(uint32_t *)sp->obj;
        else dgxt_drop(mem_of(x), *sp);
    }
    pc += 1;
    NEXT();
l_popn:
    for (n = pc[1]; n; n--) {
        --sp;
        DROP(*sp);
    }
    pc += 2;
    NEXT();
l_jump:
    JUMP(U16(pc + 1));
l_jump_true:
    if (quick_int(sp[-1], &ir)) {
        sp--;
        if (ir) JUMP(U16(pc + 1));
        pc += 3;
        NEXT();
    }
    if ((ec = insn_truth(x, sp[-1], &ev)) > 0) {
        pc += 3;
        goto raise;
    }
    --sp;
    DROP(*sp);
    if (ec == YES) JUMP(U16(pc + 1));
    pc += 3;
    NEXT();
l_jump_false:
    if (quick_int(sp[-1], &ir)) {
        sp--;
        if (!ir) JUMP(U16(pc + 1));
        pc += 3;
        NEXT();
    }
    if ((ec = insn_truth(x, sp[-1], &ev)) > 0) {
        pc += 3;
        goto raise;
    }
    --sp;
    DROP(*sp);
    if (ec != YES) JUMP(U16(pc + 1));
    pc += 3;
    NEXT();

    /*
     * ---- Comparisons that jump: integers, and floats against floats
     * neither of which is NaN, here; the rest in insn_jump_cmp(). Every
     * form ends with its outcomes and its target: they are read behind pc,
     * once it is past the instruction ----
     */
l_jump_cmp:
    if (BOTH(DGXT_FLOAT)) CMP_FLOATS(sp[-2].f, sp[-1].f, 4, 2);
    if (!quick_int(sp[-2], &ia) || !quick_int(sp[-1], &ib)) {
        n = 4;
        goto cmp_general;
    }
    sp -= 2;
    pc += 4;
    goto cmp_ints;
l_jump_cmp_k:
    if (!quick_int(sp[-1], &ia)) {
        n = 8;
        goto cmp_general;
    }
    ib = I32(pc + 1);
    sp--;
    pc += 8;
    goto cmp_ints;
l_jump_cmp_ll: {
    const dgxt_value_t *a = &run.locals[pc[1]], *b = &run.locals[pc[2]];
again_ll:
    if (quick_int(*a, &ia) && quick_int(*b, &ib)) {
        pc += 6;
        goto cmp_ints;
    }
    if (a->kind == DGXT_FLOAT && b->kind == DGXT_FLOAT) CMP_FLOATS(a->f, b->f, 6, 0);
    /* a link, of upvar, global or a method, leads to a cell that is none, or the general way follows it */
    if (a->kind == DGXT_ALIAS || b->kind == DGXT_ALIAS) {
        if (a->kind == DGXT_ALIAS) a = a->link;
        if (b->kind == DGXT_ALIAS) b = b->link;
        if (a->kind != DGXT_ALIAS && b->kind != DGXT_ALIAS) goto again_ll;
    }
    n = 6;
    goto cmp_general;
}
l_jump_cmp_lk: {
    const dgxt_value_t *a = &run.locals[pc[1]];
    if (!quick_int(*a, &ia) && (a->kind != DGXT_ALIAS || !quick_int(*a->link, &ia))) {
        n = 9;
        goto cmp_general;
    }
}
    ib = I32(pc + 2);
    pc += 9;
cmp_ints:
    ir = OUTCOME(ia, ib);
cmp_take:
    if (pc[-3] >> ir & 1) {
        const uint8_t *to = run.code + U16(pc - 2);
        if (to < pc && !--run.budget) {
            pc = to;
            goto out;
        }
        pc = to;
    }
    NEXT();
l_done: {
    /*
     * The frame of a procedure that keeps no records ends here, its result in place of the words of its call: its
     * caller is code, never a command in C, which calls procedures only through bodies.
     */
    dgxt_value_t *h = x->cells + x->frame;
    if (f_kind(h) == DGXT_FRAME_PROC && !h[2].late) {
        dgxt_value_t *r = x->cells + f_result(h), *c;
        /* its locals and the copies of its parameters, the result taking the place of the first; then its stack */
        DROP(*r);
        *r = sp[-1];
        for (c = r + 1; c < h; c++)
            DROP(*c);
        for (c = h + DGXT_FRAME_CELLS; c < sp - 1; c++)
            DROP(*c);
        x->frame = f_prev(h);
        sp       = r + 1;
        LOAD_CODE();
        NEXT();
    }
}
    pc += 1;
    --sp;
    SAVE();
    frame_done(x, *sp);
    if (x->state != DGXT_CTX_READY) {
        if (x->state == DGXT_CTX_TRACE) goto traced_ok;
        goto stop;
    }
    if (f_kind(frame_at(x, x->frame)) == DGXT_FRAME_NATIVE) goto resume;
    LOAD();
    NEXT();
l_invoke: {
    /*
     * A procedure linked already, without args, gets its frame here; when it is called with fewer words than it has
     * parameters, or is a method, invoke_fit() looks at the call first; anything else goes the long way, which also
     * gives the errors.
     */
    const dgxt_command_t *cmd = run.mod->unit.links[U16(pc + 1)];
    dgxt_module_t        *pm  = run.mod;
    uint32_t              pi;
    n                         = pc[3];
    pc += 4;
    /* a procedure of the module without a name is linked by its number, and called once its proc has run */
    if (DGXT_OWN_READY(cmd)) pi = DGXT_OWN_PROC(cmd);
    else if (cmd && !DGXT_IS_OWN(cmd) && cmd->kind == DGXT_COMMAND_PROC) pm = cmd->mod, pi = cmd->proc;
    else goto invoke_long;
    pi                     = pm->unit.procs[pi];
    const dgxt_block_t *pb = &pm->unit.blocks[pi];
    dgxt_value_t       *w = sp - n, *h = w + pb->nlocals, *c;
    /* room is asked for as though it kept copies of its parameters: when only they do not fit, the long way tells whether it does */
    if ((uint32_t)(h - x->cells) + pb->nparams + DGXT_FRAME_CELLS + pb->stack > x->ncells) goto invoke_long;
    if (n != pb->nparams || (pb->flags & ~DGXT_PROC_KEEP) || pb->parent != DGXT_NONE16) {
        if (!(sp = invoke_fit(pm, pb, sp, n))) {
            sp = w + n;
            goto invoke_long;
        }
    }
    /* the words lie under sp, one for each parameter; the other locals have no value */
    for (c = sp; c < h; c++)
        cell_none(c);
    /* a body that may change its parameters gets copies of them, for info level */
    if (pb->flags)
        for (c = w; c < sp; c++, h++) {
            *h = *c;
            REF(*c);
        }
    /* where the caller goes on */
    x->cells[x->frame + 1].aux16 = (uint16_t)(pc - run.code);
    frame_put(h, DGXT_FRAME_PROC, pm, pi, x->frame, (uint32_t)(w - x->cells), (uint32_t)(w - x->cells), DGXT_I_INVOKE, (uint8_t)n, pb->nparams);
    x->frame   = (uint16_t)(h - x->cells);
    run.mod    = pm;
    run.code   = pm->unit.base + pb->code;
    pc         = run.code;
    run.locals = w;
    sp         = h + DGXT_FRAME_CELLS;
    if (!--run.budget) goto out;
    NEXT();
}
invoke_long:
    SAVE();
    ec = insn_invoke(x, run.mod, U16(pc - 3), pc[-1], DGXT_I_INVOKE, &ev);
    goto called;
l_invoke_c_k8:
    n  = pc[2];
    ec = invoke_c(x, c_link(run.mod, pc[1]), sp - n, INVOKE_AT(pc + 5 - run.code, n), dgxt_unit_cells(&run.mod->unit, U16(pc + 3)), &ev);
    pc += 5;
    goto c_first;
l_invoke_c8:
    n  = pc[2];
    ec = invoke_c(x, c_link(run.mod, pc[1]), sp - n, INVOKE_AT(pc + 3 - run.code, n), NULL, &ev);
    pc += 3;
c_first:
    if (ec) goto c_rest;
    sp -= n;
    sp++;
    if (!--run.budget) goto out;
    NEXT();
    /* the same calls of commands whose result is not used */
l_invoke_c_k8_v:
    n = pc[2];
    ec =
        invoke_c(x, c_link(run.mod, pc[1]), sp - n, INVOKE_AT(pc + 5 - run.code, n) | INVOKE_VOID, dgxt_unit_cells(&run.mod->unit, U16(pc + 3)), &ev);
    pc += 5;
    goto c_void;
l_invoke_c8_v:
    n  = pc[2];
    ec = invoke_c(x, c_link(run.mod, pc[1]), sp - n, INVOKE_AT(pc + 3 - run.code, n) | INVOKE_VOID, NULL, &ev);
    pc += 3;
c_void:
    if (ec) goto c_rest;
    /* the result, in place of the words, is let go */
    sp -= n;
    DROP(*sp);
    if (!--run.budget) goto out;
    NEXT();
c_rest:
    /* the command asked for a body or an expression, which has its frame on top */
    if (ec == DGXT_FRAMED) {
        LOAD();
        if (!--run.budget) goto out;
        NEXT();
    }
    goto raise_x;
called:
    /* a procedure called has its frame on top */
    if (ec) goto raise_x;
    LOAD();
    if (!--run.budget) goto out;
    NEXT();
l_invoke_core:
    pc += 3;
    /* lindex of a list at an integer: its element here; any other value or index by the command */
    if (pc[-2] == DGXT_CORE_LINDEX && pc[-1] == 2 && sp[-1].kind == DGXT_INT) {
        n = (uint32_t)sp[-1].i;
        if (sp[-2].kind == DGXT_LIST) {
            /* the element takes the place of the list, whose reference goes: mostly one of several */
            dgxt_list_t *l = sp[-2].list;
            sp--;
            if (n < l->count) {
                sp[-1] = l->items[n];
                REF(sp[-1]);
            } else sp[-1] = dgxt_value_empty();
            if (l->refs > 1) l->refs--;
            else dgxt_drop(mem_of(x), (dgxt_value_t){.kind = DGXT_LIST, .list = l});
            if (!--run.budget) goto out;
            NEXT();
        }
        if (sp[-2].kind == DGXT_ULIST) {
            const dgxt_ulist_t *l = sp[-2].ulist;
            sp--;
            sp[-1] = n < l->count ? dgxt_ulist_value(l, n) : dgxt_value_empty();
            if (!--run.budget) goto out;
            NEXT();
        }
    }
    SAVE();
    ec = insn_invoke_core(x, pc[-2], pc[-1], DGXT_I_INVOKE_CORE, &ev);
core_called:
    if (ec) goto raise_x;
    sp = x->cells + x->sp;
    if (!--run.budget) goto out;
    NEXT();

    /* ---- Variables: plain locals and linked globals here, the rest in var_insn() ---- */
l_load_l: {
    const dgxt_value_t *cell = &run.locals[pc[1]];
    /* a value that owns no memory, by one test */
    if (__builtin_expect(PLAIN(cell->kind), 1)) {
        *sp++ = *cell;
        pc += 2;
        NEXT();
    }
    if (cell->kind == DGXT_ALIAS) cell = cell->link;
    /* none, a link that leads on, or a variable in the memory of the program */
    if (cell->kind <= DGXT_CVAR) goto l_var;
    REF(*cell);
    *sp++ = *cell;
    pc += 2;
    NEXT();
}
l_load_g: {
    const dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || g->value.kind <= DGXT_CVAR) goto l_var;
    REF(g->value);
    *sp++ = g->value;
    pc += 3;
    NEXT();
}
l_store_l: {
    dgxt_value_t *cell = &run.locals[pc[1]];
    if (cell->kind == DGXT_ALIAS && !(cell = alias_cell(cell))) goto l_var;
    REF(sp[-1]);
    REPLACE(cell, sp[-1]);
    pc += 2;
    NEXT();
}
l_incr_l: {
    dgxt_value_t *cell = &run.locals[pc[1]];
    if (!quick_int(*cell, &ia) && (cell->kind != DGXT_ALIAS || !(cell = alias_cell(cell)) || !quick_int(*cell, &ia))) goto l_var;
    if (!quick_int(sp[-1], &ib) || __builtin_add_overflow(ia, ib, &ir)) goto l_var;
    PUT_INT(*cell, ir);
    PUT_INT(sp[-1], ir);
    pc += 2;
    NEXT();
}
l_load_list_l: {
    dgxt_value_t *cell = &run.locals[pc[1]];
    if (cell->kind == DGXT_ALIAS) cell = cell->link;
    if (cell->kind == DGXT_LIST) cell->list->refs++;
    else if (cell->kind != DGXT_ULIST) goto l_var;
    *sp++ = *cell;
    pc += 2;
    NEXT();
}
l_lappend_l: {
    /* a value after those of a list the variable alone holds, with room for it and no text made; the rest in var_insn() */
    dgxt_value_t  *cell = &run.locals[pc[1]];
    const uint8_t *next = pc + 3;
    if (cell->kind == DGXT_ALIAS && !(cell = alias_cell(cell))) goto l_var;
lappend_cell:
    if (next[-1] != 1 || cell->kind != DGXT_LIST) goto l_var;
    dgxt_list_t *l = cell->list;
    if (l->refs != 1 || l->count >= l->cap || l->text.kind != DGXT_NONE) goto l_var;
    l->items[l->count++] = sp[-1];
    pc                   = next;
    /* the result is the list, which mostly the next instruction lets go */
    if (*pc == DGXT_I_POP) {
        sp--;
        pc += 1;
        NEXT();
    }
    l->refs++;
    sp[-1] = *cell;
    NEXT();
l_lappend_g: {
    dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || g->flags) goto l_var;
    cell = &g->value;
    next = pc + 4;
    goto lappend_cell;
}
}
l_lset_l: {
    /* an element of a list only the variable holds, at an integer, changed here; the rest by the command */
    dgxt_value_t  *cell = &run.locals[pc[1]];
    const uint8_t *next = pc + 2;
    if (cell->kind == DGXT_ALIAS && !(cell = alias_cell(cell))) goto lset_long;
lset_cell:
    if (cell->kind != DGXT_LIST || sp[-2].kind != DGXT_INT) goto lset_long;
    dgxt_list_t *l = cell->list;
    n              = (uint32_t)sp[-2].i;
    if (l->refs != 1 || n >= l->count) goto lset_long;
    /* the text of the list is no longer its own */
    DROP(l->text);
    l->text.kind = DGXT_NONE;
    REPLACE(&l->items[n], sp[-1]);
    sp -= 2;
    pc = next;
    /*
     * the result is the variable, mostly let go by the next instruction; it is read anew, as the element may have been
     * the last reference to an object of the program, whose release function may write this variable
     */
    if (*pc == DGXT_I_POP) pc += 1;
    else {
        REF(*cell);
        *sp++ = *cell;
    }
    if (!--run.budget) goto out;
    NEXT();
l_lset_g: {
    dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || g->flags) goto lset_long;
    cell = &g->value;
    next = pc + 3;
    goto lset_cell;
}
}
l_store_l_void: {
    dgxt_value_t *cell = &run.locals[pc[1]];
    if (cell->kind == DGXT_ALIAS && !(cell = alias_cell(cell))) goto l_var;
    sp--;
    REPLACE(cell, *sp);
    pc += 2;
    NEXT();
}
l_incr_l_void: {
    dgxt_value_t *cell = &run.locals[pc[1]];
    if (!quick_int(*cell, &ia) && (cell->kind != DGXT_ALIAS || !(cell = alias_cell(cell)) || !quick_int(*cell, &ia))) goto l_var;
    if (!quick_int(sp[-1], &ib) || __builtin_add_overflow(ia, ib, &ir)) goto l_var;
    PUT_INT(*cell, ir);
    sp--;
    pc += 2;
    NEXT();
}
l_incr_l_k: {
    dgxt_value_t *cell = &run.locals[pc[1]];
    if (!quick_int(*cell, &ia) && (cell->kind != DGXT_ALIAS || !(cell = alias_cell(cell)) || !quick_int(*cell, &ia))) goto l_var;
    if (__builtin_add_overflow(ia, (int8_t)pc[2], &ir)) goto l_var;
    PUT_INT(*cell, ir);
    pc += 3;
    NEXT();
}

    /* globals by their links, made by the general way the first time; a write of one with a flag, watched or a link, goes the general way */
l_load_list_g: {
    const dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || (g->value.kind != DGXT_LIST && g->value.kind != DGXT_ULIST)) goto l_var;
    REF(g->value);
    *sp++ = g->value;
    pc += 3;
    NEXT();
}
l_store_g_void: {
    dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || g->flags) goto l_var;
    sp--;
    REPLACE(&g->value, *sp);
    pc += 3;
    NEXT();
}
l_incr_g_k: {
    dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || g->flags || !quick_int(g->value, &ia) || __builtin_add_overflow(ia, (int8_t)pc[3], &ir)) goto l_var;
    PUT_INT(g->value, ir);
    pc += 4;
    NEXT();
}

    /* ---- Operators: a short way, else the general one ---- */
l_add:
    ARITH(!__builtin_add_overflow(ia, ib, &ir), +);
l_sub:
    ARITH(!__builtin_sub_overflow(ia, ib, &ir), -);
l_mul:
    ARITH(!__builtin_mul_overflow(ia, ib, &ir), *);
put_same:
    /* an integer in place of two: the cell under the top holds its kind already */
    sp--;
    sp[-1].i = ir;
    pc += 1;
    NEXT();
put_float:
    /* a float in place of two; the general way gives the error of a NaN */
    if (fr != fr) goto l_binary;
    sp--;
    sp[-1].f = fr;
    pc += 1;
    NEXT();

    /* ---- Operators .L ---- */
l_mul_l:
    ARITH_L(!__builtin_mul_overflow(ia, ib, &ir), *);
l_add_l:
    ARITH_L(!__builtin_add_overflow(ia, ib, &ir), +);
l_sub_l:
    ARITH_L(!__builtin_sub_overflow(ia, ib, &ir), -);
put_int_l:
    /* the cell holds the kind of the result already */
    sp[-1].i = ir;
    pc += 2;
    NEXT();
put_float_l:
    if (fr != fr) goto arith_l_general;
    sp[-1].f = fr;
    pc += 2;
    NEXT();

    /*
     * ---- Joined instructions: the operands of the instructions they stand for where these lie, a short way for what is
     * common; else the first of them alone, with pc and the stack as they were (code.h) ----
     */
l_add_lls:
    JOINED_LL(!__builtin_add_overflow(ia, ib, &ir), +, push_int_ll, push_float_ll);
l_sub_lls:
    JOINED_LL(!__builtin_sub_overflow(ia, ib, &ir), -, push_int_ll, push_float_ll);
l_mul_lls:
    JOINED_LL(!__builtin_mul_overflow(ia, ib, &ir), *, push_int_ll, push_float_ll);
push_int_ll:
    PUT_INT(*sp, ir);
    sp++;
    pc += 4;
    NEXT();
push_float_ll:
    if (fr != fr) goto l_load_l;
    PUT_FLOAT(*sp, fr);
    sp++;
    pc += 4;
    NEXT();
l_add_lll:
    JOINED_LL(!__builtin_add_overflow(ia, ib, &ir), +, store_int_ll, store_float_ll);
l_mul_lll:
    JOINED_LL(!__builtin_mul_overflow(ia, ib, &ir), *, store_int_ll, store_float_ll);
store_int_ll:
    pc += 6;
store_int: {
    /* the result goes to the local STORE_L_VOID, just passed, names; one with a value that owns memory is left to it */
    dgxt_value_t *cell = &run.locals[pc[-1]];
    if (__builtin_expect(cell->kind == DGXT_INT, 1)) {
        cell->i = ir;
        NEXT();
    }
    if (cell->kind == DGXT_ALIAS && !(cell = alias_cell(cell))) goto push_int;
    if (__builtin_expect(DGXT_COUNTED(cell->kind), 0)) goto push_int;
    PUT_INT(*cell, ir);
    NEXT();
}
store_float_ll:
    if (fr != fr) goto l_load_l;
    pc += 6;
store_float: {
    dgxt_value_t *cell = &run.locals[pc[-1]];
    if (__builtin_expect(cell->kind == DGXT_FLOAT, 1)) {
        cell->f = fr;
        NEXT();
    }
    if (cell->kind == DGXT_ALIAS && !(cell = alias_cell(cell))) goto push_float;
    if (__builtin_expect(DGXT_COUNTED(cell->kind), 0)) goto push_float;
    PUT_FLOAT(*cell, fr);
    NEXT();
}
push_int:
    PUT_INT(*sp, ir);
    goto pushed;
push_float:
    PUT_FLOAT(*sp, fr);
pushed:
    /* STORE_L_VOID runs by itself */
    sp++;
    pc -= 2;
    NEXT();
l_add_sll: {
    __label__ rest;
    const dgxt_value_t *b = &run.locals[pc[1]];
    if (__builtin_expect(b->kind == DGXT_ALIAS, 0)) b = b->link;
    if (__builtin_expect(b->kind != sp[-1].kind, 0)) goto rest;
    if (b->kind == DGXT_FLOAT) {
        fr = sp[-1].f + b->f;
        if (__builtin_expect(fr != fr, 0)) goto rest;
        sp--;
        pc += 4;
        goto store_float;
    }
    if (__builtin_expect(b->kind != DGXT_INT || __builtin_add_overflow(sp[-1].i, b->i, &ir), 0)) goto rest;
    sp--;
    pc += 4;
    goto store_int;
    JOINED_REST(arith_l_general);
}
l_add_lks:
    JOINED_LK(!__builtin_add_overflow(ia, ib, &ir));
l_sub_lks:
    JOINED_LK(!__builtin_sub_overflow(ia, ib, &ir));
l_mul_lks:
    JOINED_LK(!__builtin_mul_overflow(ia, ib, &ir));
l_add_lfs:
    JOINED_LF(+);
l_mul_lfs:
    JOINED_LF(*);
l_move_ll: {
    __label__ rest;
    const dgxt_value_t *a    = &run.locals[pc[1]];
    dgxt_value_t       *cell = &run.locals[pc[3]];
    if (__builtin_expect(a->kind <= DGXT_CVAR || cell->kind == DGXT_ALIAS, 0)) goto rest;
    REF(*a);
    REPLACE(cell, *a);
    pc += 4;
    NEXT();
    JOINED_REST(l_load_l);
}
l_load_ll: {
    __label__ rest;
    const dgxt_value_t *a = &run.locals[pc[1]], *b = &run.locals[pc[3]];
    if (__builtin_expect(!PLAIN(a->kind) || !PLAIN(b->kind), 0)) goto rest;
    sp[0] = *a;
    sp[1] = *b;
    sp += 2;
    pc += 4;
    NEXT();
    JOINED_REST(l_load_l);
}
l_incr_ll: {
    __label__ rest;
    const dgxt_value_t *a    = &run.locals[pc[1]];
    dgxt_value_t       *cell = &run.locals[pc[3]];
    if (__builtin_expect(a->kind != DGXT_INT || cell->kind != DGXT_INT, 0)) goto rest;
    if (__builtin_expect(__builtin_add_overflow(cell->i, a->i, &ir), 0)) goto rest;
    cell->i = ir;
    pc += 4;
    NEXT();
    JOINED_REST(l_load_l);
}
l_lindex_lls: {
    __label__ rest;
    JOINED_ELEMENT(v);
    REF(*v);
    *sp++ = *v;
    pc += 7;
    if (!--run.budget) goto out;
    NEXT();
    JOINED_REST(l_load_list_l);
}
l_lindex_lla: {
    __label__ rest;
    JOINED_ELEMENT(v);
    if (__builtin_expect(v->kind != DGXT_INT || sp[-1].kind != DGXT_INT, 0)) goto rest;
    if (__builtin_expect(__builtin_add_overflow(sp[-1].i, v->i, &ir), 0)) goto rest;
    sp[-1].i = ir;
    pc += 8;
    if (!--run.budget) goto out;
    NEXT();
    JOINED_REST(l_load_list_l);
}
    /* elements of vectors: heads that find the place, n, by an index in locals, and the ways all of them end with, after them */
l_elem_ls:
    ELEM_LOAD(pc + 2, false, 9, elem_push, elem_push_int);
l_elem_lls:
    ELEM_LOAD(pc + 4, true, 11, elem_push, elem_push_int);
l_elem_ll:
    ELEM_LOAD(pc + 2, false, 11, elem_to_local, store_int);
l_elem_lll:
    ELEM_LOAD(pc + 4, true, 13, elem_to_local, store_int);
l_elem_la:
    ELEM_LOAD(pc + 2, false, 10, elem_add, elem_add_int);
l_elem_lla:
    ELEM_LOAD(pc + 4, true, 12, elem_add, elem_add_int);
l_elem_set_lk:
    ELEM_WRITE(pc + 4, false, 11, ir = (int8_t)pc[3], elem_put_int);
l_elem_set_ll:
    ELEM_WRITE(pc + 4, false, 11, from = &run.locals[pc[3]], elem_put);
l_elem_set_llk:
    ELEM_WRITE(pc + 6, true, 13, ir = (int8_t)pc[5], elem_put_int);
l_elem_set_lll:
    ELEM_WRITE(pc + 6, true, 13, from = &run.locals[pc[5]], elem_put);
l_elem_incr_lk:
    ELEM_WRITE(pc + 4, false, 11, ir = (int8_t)pc[3], elem_incr);
l_elem_get: {
    __label__ rest;
    ELEM_CALLED;
    pc += 11;
    goto elem_push;
    JOINED_REST(l_load_l);
}
l_elem_put_k: {
    __label__ rest;
    ELEM_CALLED;
    ir   = (int8_t)pc[5];
    top  = sp;
    step = 11;
    goto elem_put_int;
    JOINED_REST(l_load_l);
}
l_elem_put_l: {
    __label__ rest;
    ELEM_CALLED;
    from = &run.locals[pc[5]];
    top  = sp;
    step = 11;
    goto elem_put;
    JOINED_REST(l_load_l);
}
elem_push:
    ELEM_READ(elem_push_int, elem_push_float);
elem_push_int:
    PUT_INT(*sp, ir);
    sp++;
    NEXT();
elem_push_float:
    PUT_FLOAT(*sp, fr);
    sp++;
    NEXT();
elem_to_local:
    ELEM_READ(store_int, store_float);
elem_add:
    ELEM_READ(elem_add_int, elem_add_float);
elem_add_int:
    if (__builtin_expect(sp[-1].kind == DGXT_INT && !__builtin_add_overflow(sp[-1].i, ir, &ia), 1)) {
        sp[-1].i = ia;
        NEXT();
    }
    /* ADD runs by itself */
    pc--;
    goto elem_push_int;
elem_add_float:
    if (__builtin_expect(sp[-1].kind == DGXT_FLOAT, 1)) {
        const float sum = sp[-1].f + fr;
        if (__builtin_expect(sum == sum, 1)) {
            sp[-1].f = sum;
            NEXT();
        }
    }
    pc--;
    goto elem_push_float;
elem_put:
    if (__builtin_expect(from->kind == DGXT_INT, 1)) {
        ir = from->i;
    elem_put_int:
        if (__builtin_expect(!vector_put_int(vec, n, ir), 0)) goto elem_rest;
    } else if (from->kind != DGXT_FLOAT || !vector_put_float(vec, n, from->f)) goto elem_rest;
elem_put_done:
    sp = top;
    pc += step;
    NEXT();
elem_incr:
    if (__builtin_expect(vector_incr(vec, n, ir), 1)) goto elem_put_done;
elem_rest:
    /* nothing is done yet: the instruction, or the first of those joined, takes its general way */
    if (*pc == DGXT_I_ELEM) goto elem_else;
    if (*pc == DGXT_I_STORE_LE || *pc == DGXT_I_INCR_LE) goto l_var;
    goto l_load_l;
    /* v(3): the integer on the stack is the element of a vector, or a field of anything else */
l_load_le:
    vec = vector_var(x, &run.locals[pc[1]], run.vector);
    if (!vec) {
        if (sp[-1].kind != DGXT_INT) goto l_load_ge;
        n    = (uint32_t)sp[-1].i;
        step = 2;
        goto list_load;
    }
    if (sp[-1].kind != DGXT_INT || (n = (uint32_t)sp[-1].i) >= vec->count || vec->stride != vec->width) goto l_var;
    sp--;
    pc += 2;
    goto elem_push;
l_store_le:
l_incr_le:
    /* the value it leaves is not used, as POP comes next */
    vec = vector_var(x, &run.locals[pc[1]], run.vector);
    if (!vec && *pc == DGXT_I_STORE_LE) {
        if (pc[2] != DGXT_I_POP || sp[-2].kind != DGXT_INT) goto l_store_ge;
        n    = (uint32_t)sp[-2].i;
        step = 3;
        goto list_store;
    }
    if (!vec) goto l_incr_ge;
    if (pc[2] != DGXT_I_POP || sp[-2].kind != DGXT_INT || (n = (uint32_t)sp[-2].i) >= vec->count || vec->stride != vec->width) goto l_var;
    from = sp - 1;
    top  = sp - 2;
    step = 3;
    if (*pc == DGXT_I_STORE_LE) goto elem_put;
    if (from->kind != DGXT_INT) goto l_var;
    ir = from->i;
    goto elem_incr;
    /* a field of a structure, or an element of a list, by one step */
l_load_ge:
    n = DGXT_ELEM_LOAD;
    goto field;
l_store_ge:
    n = DGXT_ELEM_STORE;
    goto field;
l_incr_ge:
    n = DGXT_ELEM_INCR;
field:
    if (!(top = field_quick(x, run.mod, run.locals, pc, n, sp))) goto l_var;
    pc += *pc == DGXT_I_LOAD_LE || *pc == DGXT_I_STORE_LE || *pc == DGXT_I_INCR_LE ? 2 : 3;
    sp = top;
    NEXT();
l_path:
    if ((top = path_at(x, run.mod, run.locals, pc, sp))) {
        pc += 6;
        sp = top;
        NEXT();
    }
    SAVE();
    ec = elem_insn(x, pc, &ev);
    n  = 6;
    goto var_done;
l_elem: {
    /* the integers of the index on the stack, and with a constant at most added to each; the rest in elem_quick() */
    const uint32_t what = pc[1], shape = pc[2]; /* what << DGXT_ELEM_SHIFT when the variable is a local */
    _Static_assert(DGXT_ELEM_LOCAL == 0, "the form of a local adds nothing to what");
    /* the number of a global is no local: a cell there may lie past the stack in use, and holds anything */
    if ((what & DGXT_ELEM_FORM) | pc[4] | (shape & 0xf)) goto elem_else;
    vec = vector_var(x, &run.locals[pc[3]], run.vector);
    const bool          loads = what == DGXT_ELEM_LOAD << DGXT_ELEM_SHIFT || what == DGXT_ELEM_LOAD_ZERO << DGXT_ELEM_SHIFT;
    const dgxt_value_t *key   = sp - 1 - !loads;
    if (key->kind != DGXT_INT) goto elem_else;
    n = (uint32_t)key->i;
    if (!vec) {
        if (shape & DGXT_ELEM_TWO) goto elem_else;
        n += (uint32_t)(int8_t)pc[5];
        step = 7;
        if (loads) goto list_load;
        if (what == DGXT_ELEM_STORE_VOID << DGXT_ELEM_SHIFT) goto list_store;
        goto elem_else;
    }
    if (shape & DGXT_ELEM_TWO) {
        const uint32_t row = n + (uint32_t)(int8_t)pc[6];
        key--;
        n = (uint32_t)key->i + (uint32_t)(int8_t)pc[5];
        if (key->kind != DGXT_INT || n >= vec->width || row >= vec->height) goto elem_else;
        n += row * vec->stride;
    } else {
        n += (uint32_t)(int8_t)pc[5];
        if (n >= vec->count || vec->stride != vec->width) goto elem_else;
    }
    top = &sp[key - sp];
    if (loads) {
        sp = top;
        pc += 7;
        goto elem_push;
    }
    from = sp - 1;
    step = 7;
    if (what == DGXT_ELEM_STORE_VOID << DGXT_ELEM_SHIFT) goto elem_put;
    if (what != DGXT_ELEM_INCR_VOID << DGXT_ELEM_SHIFT || from->kind != DGXT_INT) goto elem_else;
    ir = from->i;
    goto elem_incr;
}
    /*
     * element n of the list a local holds, by the integer on the stack: read, or set to the value on top, which leaves
     * nothing; in an instruction of step bytes. A list held by others too, a parameter, whose words info level may ask
     * for, and all that is no element go the general way.
     */
list_load: {
    const dgxt_value_t *l = &run.locals[*pc == DGXT_I_ELEM ? pc[3] : pc[1]];
    if (l->kind == DGXT_ALIAS) l = l->link;
    if (l->kind == DGXT_LIST) {
        if (n >= l->list->count) goto list_else;
        rv = l->list->items[n];
    } else {
        if (l->kind != DGXT_ULIST || n >= l->ulist->count) goto list_else;
        rv = dgxt_ulist_value(l->ulist, n);
    }
    REF(rv);
    sp[-1] = rv;
    pc += step;
    NEXT();
}
list_store: {
    const uint32_t      slot = *pc == DGXT_I_ELEM ? pc[3] : pc[1];
    const dgxt_value_t *h    = x->cells + x->frame;
    dgxt_value_t       *cell = &run.locals[slot];
    if (f_kind(h) == DGXT_FRAME_PROC && slot < f_nparams(h)) goto list_else;
    if (cell->kind == DGXT_ALIAS && !(cell = alias_cell(cell))) goto list_else;
    if (cell->kind != DGXT_LIST) goto list_else;
    dgxt_list_t *l = cell->list;
    if (l->refs != 1 || n >= l->count) goto list_else;
    DROP(l->text);
    l->text.kind = DGXT_NONE;
    REPLACE(&l->items[n], sp[-1]);
    sp -= 2;
    pc += step;
    NEXT();
}
list_else:
    if (*pc == DGXT_I_LOAD_LE) goto l_load_ge;
    if (*pc == DGXT_I_STORE_LE) goto l_store_ge;
elem_else:
    if ((top = elem_quick(x, run.mod, run.locals, pc, sp))) {
        pc += 7;
        sp = top;
        NEXT();
    }
    SAVE();
    ec = elem_insn(x, pc, &ev);
    n  = 7;
    goto var_done;
l_lset_lkl: {
    /* an element of a list only the variable holds, with no text made, changed for an integer */
    __label__ rest;
    const dgxt_value_t *l = &run.locals[pc[5]], *at = &run.locals[pc[1]];
    if (__builtin_expect(l->kind != DGXT_LIST || at->kind != DGXT_INT, 0)) goto rest;
    n = (uint32_t)at->i;
    if (__builtin_expect(l->list->refs != 1 || n >= l->list->count || l->list->text.kind != DGXT_NONE, 0)) goto rest;
    dgxt_value_t *item = &l->list->items[n];
    if (__builtin_expect(DGXT_COUNTED(item->kind), 0)) goto rest;
    PUT_INT(*item, (int8_t)pc[3]);
    pc += 7;
    if (!--run.budget) goto out;
    NEXT();
    JOINED_REST(l_load_l);
}
l_jump_cmp_sf: {
    __label__ rest;
    if (__builtin_expect(sp[-1].kind != DGXT_FLOAT, 0)) goto rest;
    const float a = sp[-1].f, b = float_of(I32(pc + 1));
    if (a < b) ir = 0;
    else if (a > b) ir = 2;
    else if (a == b) ir = 1;
    else goto rest;
    sp--;
    pc += 9;
    goto cmp_take;
    JOINED_REST(l_push_float);
}
l_jump_cmp_sl: {
    __label__ rest;
    const dgxt_value_t *b = &run.locals[pc[1]];
    if (__builtin_expect(b->kind != DGXT_INT || sp[-1].kind != DGXT_INT, 0)) goto rest;
    ib = b->i;
    ia = sp[-1].i;
    sp--;
    pc += 6;
    goto cmp_ints;
    JOINED_REST(l_load_l);
}
l_foreach_next_ll: {
    __label__ rest;
    dgxt_value_t *state = &run.locals[pc[2]], *cell = &run.locals[pc[7]];
    if (__builtin_expect(state[0].kind != DGXT_LIST || state[1].kind != DGXT_INT || cell->kind == DGXT_ALIAS, 0)) goto rest;
    const dgxt_list_t *l = state[0].list;
    n                    = (uint32_t)state[1].i;
    if (__builtin_expect(n >= l->count, 0)) goto rest;
    state[1].i = (int32_t)(n + 1);
    REF(l->items[n]);
    REPLACE(cell, l->items[n]);
    pc += 8;
    NEXT();
    JOINED_REST(l_foreach_next_l);
}
/* the end of a loop with a counter: incr i, and the jump back while $i is below a constant or another local */
l_incr_jump_lk: {
    __label__ rest;
    dgxt_value_t *cell = &run.locals[pc[1]];
    if (__builtin_expect(cell->kind != DGXT_INT || __builtin_add_overflow(cell->i, (int8_t)pc[2], &ir), 0)) goto rest;
    cell->i = ir;
    ib      = I32(pc + 5);
    pc += 12;
    COUNT_JUMP;
    JOINED_REST(l_incr_l_k);
}
l_incr_jump_ll: {
    __label__ rest;
    dgxt_value_t       *cell = &run.locals[pc[1]];
    const dgxt_value_t *b    = JOINED_LINK(&run.locals[pc[5]]);
    if (__builtin_expect(cell->kind != DGXT_INT || b->kind != DGXT_INT, 0)) goto rest;
    if (__builtin_expect(__builtin_add_overflow(cell->i, (int8_t)pc[2], &ir), 0)) goto rest;
    /* b is read after the write, as it may be the counter itself */
    cell->i = ir;
    ib      = b->i;
    pc += 9;
    COUNT_JUMP;
    JOINED_REST(l_incr_l_k);
}

    /* ---- Operators .K: a short way for an integer or a float, else the general one ---- */
l_add_k:
    ARITH_K(!__builtin_add_overflow(ia, ib, &ir));
l_sub_k:
    ARITH_K(!__builtin_sub_overflow(ia, ib, &ir));
l_mul_k:
    ARITH_K(!__builtin_mul_overflow(ia, ib, &ir));
l_compare_k:
    if (!quick_int(sp[-1], &ia)) goto k_general;
    ib = I32(pc + 1);
    ir = holds[*pc - DGXT_I_LT_K] >> OUTCOME(ia, ib) & 1;
    goto put_int_k;
put_int_k:
    PUT_INT(sp[-1], ir);
    pc += 5;
    NEXT();

    /* ---- Operators .KF: on an integer or a float here, else the general way ---- */
l_arith_kf: {
    float       fa;
    const float fb = float_of(I32(pc + 1));
    if (!quick_float(&sp[-1], &fa)) goto kf_general;
    if (*pc == DGXT_I_MUL_KF) fr = fa * fb;
    else if (*pc == DGXT_I_DIV_KF) fr = fa / fb;
    else if (*pc == DGXT_I_ADD_KF) fr = fa + fb;
    else fr = fa - fb;
    /* the general way gives the error of a NaN */
    if (fr != fr) goto kf_general;
    PUT_FLOAT(sp[-1], fr);
    pc += 5;
    NEXT();
}
l_foreach_start_l:
    n = pc[1];
    pc += 3;
    if ((ec = foreach_start(x, sp - n, n, run.locals + pc[-1], &ev))) goto raise;
    sp -= n;
    NEXT();
l_foreach_next_l: {
    dgxt_value_t  *state  = &run.locals[pc[2]];
    const uint8_t *counts = pc + 5;
foreach_turn:
    /* the next element of one list made of values, for one variable, the common loop; any other in foreach_next() */
    if (pc[1] == 1 && counts[0] == 1 && state[0].kind == DGXT_LIST && state[1].kind == DGXT_INT) {
        const dgxt_list_t *l = state[0].list;
        n                    = (uint32_t)state[1].i;
        if (n >= l->count) JUMP(U16(counts - 2));
        state[1].i = (int32_t)(n + 1);
        *sp        = l->items[n];
        REF(*sp);
        sp++;
        pc = counts + 1;
        NEXT();
    }
    ec = foreach_next(x, sp, pc[1], counts, state, &ev);
    if (ec == YES) JUMP(U16(counts - 2));
    pc = counts + pc[1];
    if (ec) goto raise;
    sp = x->cells + x->sp;
    NEXT();
l_foreach_next:
    /* the same with the state under the values of the stack */
    state  = sp - 1 - pc[1];
    counts = pc + 4;
    goto foreach_turn;
}
l_foreach_end_l:
    foreach_end_l(x, pc, run.locals);
    pc += 3;
    NEXT();
l_str_eq:
    /* two strings of the module that runs: the same string, or different texts; any other values by their texts in insn_str_eq() */
    if (sp[-2].kind == DGXT_USTR && sp[-1].kind == DGXT_USTR) {
        ir = *pc == DGXT_I_STR_EQ;
        if (sp[-2].ustr == sp[-1].ustr) goto put_int;
        ir = !ir;
        if (OWN_STR(sp[-2].ustr) && OWN_STR(sp[-1].ustr)) goto put_int;
    }
    pc += 1;
    if ((ec = insn_str_eq(x, pc[-1] == DGXT_I_STR_NE, sp, &ev))) goto raise;
    sp--;
    NEXT();
put_int:
    /* the operands of a short way own no memory */
    sp--;
    PUT_INT(sp[-1], ir);
    pc += 1;
    NEXT();
l_mod_sls: {
    /* a joined one: the top by a local */
    __label__ rest;
    const dgxt_value_t *b = &run.locals[pc[1]];
    if (__builtin_expect(b->kind != DGXT_INT || sp[-1].kind != DGXT_INT || b->i <= 0, 0)) goto rest;
    ib       = b->i;
    ir       = sp[-1].i % ib;
    sp[-1].i = ir + (ir < 0 ? ib : 0);
    pc += 3;
    NEXT();
    JOINED_REST(l_load_l);
}
l_push_float:
    put_kind(sp, DGXT_FLOAT);
    sp->i = I32(pc + 1);
    sp++;
    pc += 5;
    NEXT();
l_lindex_k: {
    /* a list already: its element here; any other value, read as a list, in insn_lindex() */
    dgxt_value_t v = sp[-1];
    uint32_t     i = (uint32_t)I32(pc + 1), count;
    pc += 5;
    if (v.kind == DGXT_LIST) count = v.list->count;
    else if (v.kind == DGXT_ULIST) count = v.ulist->count;
    else {
        if ((ec = insn_lindex(x, sp, I32(pc - 4), &ev))) goto raise;
        NEXT();
    }
    /* from the end for i below 0: count + i, past the end as an unsigned number when it is below 0 as well */
    i += (int32_t)i < 0 ? count : 0;
    rv = i >= count ? dgxt_value_empty() : v.kind == DGXT_LIST ? v.list->items[i] : dgxt_ulist_value(v.ulist, i);
    REF(rv);
    DROP(v);
    sp[-1] = rv;
    NEXT();
}
l_concat:
    n = pc[1];
    pc += 2;
    if ((ec = concat(x, sp - n, n, &rv, &ev))) goto raise;
    goto words;
l_list:
    n = pc[1];
    pc += 2;
    if (dgxt_list_new(mem_of(x), sp - n, n, &rv) != DGXT_OK) {
        ec = dgxt_fail_nomem(&ev);
        goto raise;
    }
words:
    /* the n values on top give way to rv */
    for (; n; n--) {
        --sp;
        DROP(*sp);
    }
    *sp++ = rv;
    NEXT();
l_call_fn:
    n = pc[2];
    pc += 3;
    /* abs and int of an integer; the one abs has no result for goes the general way */
    if (sp[-1].kind == DGXT_INT && (pc[-2] == DGXT_FN_INT || (pc[-2] == DGXT_FN_ABS && sp[-1].i != INT32_MIN))) {
        if (pc[-2] == DGXT_FN_ABS && sp[-1].i < 0) sp[-1].i = -sp[-1].i;
        NEXT();
    }
    if ((ec = call_fn(x, pc[-2], sp - n, n, &rv, &ev))) goto raise;
    goto words;
l_upvar_l:
    pc += 2;
    if ((ec = insn_upvar(x, pc[-1], sp[-1], &ev))) goto raise;
    --sp;
    DROP(*sp);
    if (!--run.budget) goto out;
    NEXT();
l_elem_call: {
    const uint32_t set = pc[1], op = dgxt_insn_first(pc[2]);
    dgxt_value_t  *w = sp - 2 - set;
    pc += 2;
    /* the call after it, whose result may not be used, is stepped over: of as many words, else it is not that of this place */
    const uint32_t size = op == DGXT_I_INVOKE_C_K8 || op == DGXT_I_INVOKE_C_K8_V ? 5
                        : op == DGXT_I_INVOKE_C8 || op == DGXT_I_INVOKE_C8_V     ? 3
                        : op == DGXT_I_INVOKE_C_K || op == DGXT_I_INVOKE_C_K_V   ? 6
                        : op == DGXT_I_INVOKE_C || op == DGXT_I_INVOKE_C_V       ? 4
                                                                                 : 0;
    if (size && pc[size == 3 || size == 5 ? 2 : 3] == 2 + set && elem_call(x, w, set)) {
        pc += size;
        sp = w;
        if (op == DGXT_I_INVOKE_C_K8 || op == DGXT_I_INVOKE_C8 || op == DGXT_I_INVOKE_C_K || op == DGXT_I_INVOKE_C) {
            if (set) *sp = empty_value;
            sp++;
        }
    }
    NEXT();
}
l_var:
    GENERAL;
    {
        uint32_t len = 0;
        SAVE();
        ec = var_insn(x, pc, &ev, &len);
        n  = len;
    }
var_done:
    GENERAL;
    {
        const uint32_t len = n;
        pc += len;
        if (ec) goto raise;
        sp = x->cells + x->sp;
        /* a variable with traces written: they run now, after the instruction, which their go() reads */
        if (x->state != DGXT_CTX_READY) {
            x->at    = (uint16_t)(pc - len - run.code);
            x->fvoid = FVOID_INSN;
            SAVE();
            goto traced_ok;
        }
        NEXT();
    }

l_objects:
    GENERAL;
    {
        /* the objects a script makes: a module of these instructions is loaded only by a build that keeps them; a constructor gets its frame */
        const uint8_t *at = pc;
        pc += pc[0] == DGXT_I_OBJVAR ? 3u : 4u;
        SAVE();
        ec = dgxt_build.objects ? dgxt_build.objects->insn(x, run.mod, at, &ev) : fail_text(x, &ev, "objects are left out of this firmware");
        goto called;
    }

traced_ok:
    GENERAL;
    ec = DGX_TCL_OK;
traced:
    GENERAL;
    /*
     * The instruction or the command that ended wrote variables with traces: they run now, in frames put on top, a
     * step, unless it ended with an exception; an error of theirs is that of the command, raised at it.
     */
    ec = x->tcl->trace_ops->go(x, ec, &ev);
    goto resumed;
again:
    /* a command in C whose body had no room is called again with the error, each time a step, so that the steps run out */
    if (!--run.budget) goto stop;
    goto resume;
raise_x:
    GENERAL;
    /* a helper that changed the stack has left its top in the context */
    sp = x->cells + x->sp;
    if (ec == DGXT_AGAIN) goto again;
    /* a call that paused the context: the frame on top goes on when it is ready, the call being a step */
    if (x->state != DGXT_CTX_READY) {
        /* or one that wrote variables with traces, which run, unless it ended with an exception */
        if (x->state == DGXT_CTX_TRACE) goto traced;
        run.budget--;
        goto stop;
    }
raise:
    GENERAL;
    SAVE();
    x->at = (uint16_t)(pc - run.code - 1);
    unwind(x, ec, ev, true);
    run.budget--;
    if (x->state != DGXT_CTX_READY) {
        /* a procedure that returned called the command tailcall left, which wrote variables with traces */
        if (x->state == DGXT_CTX_TRACE) goto traced_ok;
        goto stop;
    }
    /* the body of a command in C ended with it: the command goes on, at the next run when the steps are spent */
    if (f_kind(frame_at(x, x->frame)) == DGXT_FRAME_NATIVE) {
        if (!run.budget) goto stop;
        goto resume;
    }
    LOAD();
    if (!run.budget) goto out;
    NEXT();
out:
    /* the steps ran out: the context goes on from here at the next run */
    SAVE();
stop:
    *steps = run.budget;
    return;

    /* ---- Less common: the forms few scripts call, the other operators and their forms .K, the floats of .K, lists ---- */
arith_mixed:
    /* numbers of module strings, and an integer with a float: made two integers or two floats, and the operator runs again */
    if (!make_number(&sp[-2]) || !make_number(&sp[-1])) goto l_binary;
    if (sp[-2].kind != sp[-1].kind) {
        dgxt_value_t *v = sp[-1].kind == DGXT_INT ? &sp[-1] : &sp[-2];
        PUT_FLOAT(*v, (float)v->i);
    }
    NEXT();
l_invoke_c:
    n  = pc[3];
    ec = invoke_c(x, c_link(run.mod, U16(pc + 1)), sp - n, INVOKE_AT(pc + 4 - run.code, n), NULL, &ev);
    pc += 4;
    goto c_first;
l_invoke_c_k:
    n  = pc[3];
    ec = invoke_c(x, c_link(run.mod, U16(pc + 1)), sp - n, INVOKE_AT(pc + 6 - run.code, n), dgxt_unit_cells(&run.mod->unit, U16(pc + 4)), &ev);
    pc += 6;
    goto c_first;
l_invoke_c_v:
    n  = pc[3];
    ec = invoke_c(x, c_link(run.mod, U16(pc + 1)), sp - n, INVOKE_AT(pc + 4 - run.code, n) | INVOKE_VOID, NULL, &ev);
    pc += 4;
    goto c_void;
l_invoke_c_k_v:
    n  = pc[3];
    ec = invoke_c(x, c_link(run.mod, U16(pc + 1)), sp - n, INVOKE_AT(pc + 6 - run.code, n) | INVOKE_VOID,
                  dgxt_unit_cells(&run.mod->unit, U16(pc + 4)), &ev);
    pc += 6;
    goto c_void;
lset_long:
    n = *pc == DGXT_I_LSET_L ? 2 : 3;
    pc += n;
    SAVE();
    ec = insn_lset(x, run.mod, pc - n, &ev);
    goto core_called;
l_invoke_core_x:
    pc += 2;
    SAVE();
    ec = insn_invoke_core(x, pc[-1], 0, DGXT_I_INVOKE_CORE_X, &ev);
    goto core_called;
l_tailcall:
    pc += 4;
    SAVE();
    if (!tailcall_fit(x, run.mod, pc)) insn_tailcall(x, run.mod, U16(pc - 3), pc[-1]);
    goto tail_ended;
l_tailcall_x:
    pc += 1;
    SAVE();
    insn_tailcall_x(x);
tail_ended:
    /*
     * the procedure called, the caller with the result or an exception taken, or a command in C that waits or runs a
     * body; a call that paused the context is a step, as at raise_x
     */
    if (x->state != DGXT_CTX_READY) {
        if (x->state == DGXT_CTX_TRACE) goto traced_ok;
        run.budget--;
        goto stop;
    }
    if (f_kind(frame_at(x, x->frame)) == DGXT_FRAME_NATIVE) goto resume;
    LOAD();
    if (!--run.budget) goto out;
    NEXT();
l_pause:
    /* after ms, after next ms: the context pauses after it, a step, as when the command after runs; a light one does not */
    if (x->light) {
        pc += 6;
        ec = fail_text(x, &ev, dgxt_no_wait_text(x));
        goto raise;
    }
    n = pc[1];
    if (!(n & DGXT_PAUSE_VOID)) *sp++ = dgxt_value_empty();
    pc += 6;
    SAVE();
    dgxt_ctx_pause(x, n & DGXT_PAUSE_NEXT, I32(pc - 4));
    run.budget--;
    goto stop;
l_store_g: {
    dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || g->flags) goto l_var;
    REF(sp[-1]);
    REPLACE(&g->value, sp[-1]);
    pc += 3;
    NEXT();
}
l_incr_g: {
    dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || g->flags || !quick_int(g->value, &ia) || !quick_int(sp[-1], &ib) || __builtin_add_overflow(ia, ib, &ir)) goto l_var;
    PUT_INT(g->value, ir);
    PUT_INT(sp[-1], ir);
    pc += 3;
    NEXT();
}
l_incr_g_void: {
    dgxt_var_t *g = run.mod->unit.links[U16(pc + 1)];
    if (!g || g->flags || !quick_int(g->value, &ia) || !quick_int(sp[-1], &ib) || __builtin_add_overflow(ia, ib, &ir)) goto l_var;
    PUT_INT(g->value, ir);
    sp--;
    pc += 3;
    NEXT();
}
    /* the variables of a class where they lie in the owner; a write through the function of the owner, a field, an error the long way */
l_param: {
    const char *owner = x->owner;
    if (!owner) goto l_owner;
    PUT_INT(*sp, ((const int32_t *)(const void *)(owner + x->tcl->owner->params))[pc[1]]);
    sp++;
    pc += 4;
    NEXT();
}
l_param_set_void: {
    char *owner = x->owner;
    if (!owner || x->tcl->owner->set || !quick_int(sp[-1], &ia)) goto l_owner;
    ((int32_t *)(void *)(owner + x->tcl->owner->params))[pc[1]] = ia;
    sp--;
    pc += 4;
    NEXT();
}
l_param_incr_k: {
    char *owner = x->owner;
    if (!owner || x->tcl->owner->set) goto l_owner;
    int32_t *at = (int32_t *)(void *)(owner + x->tcl->owner->params) + pc[1];
    if (__builtin_add_overflow(*at, (int8_t)pc[4], &ir)) goto l_owner;
    *at = ir;
    pc += 5;
    NEXT();
}
l_owner:
    GENERAL;
    {
        uint32_t len = pc[0] == DGXT_I_PARAM_INCR_K ? 5u : 4u;
        SAVE();
        /* a module of these instructions is loaded only by a build that keeps them */
        ec = dgxt_build.owner->insn(x, pc, &ev);
        pc += len;
        /* the value it took is let go already, the error too: the stack ends where it left it */
        sp = x->cells + x->sp;
        if (ec) goto raise;
        NEXT();
    }
l_case: {
    /* the string on top against the pattern, as eq compares; other values by their texts in insn_case() */
    const dgxt_ustr_t *k = dgxt_unit_str(&run.mod->unit, U16(pc + 1));
    if (sp[-1].kind == DGXT_USTR && sp[-1].ustr == k) JUMP(U16(pc + 3));
    if (sp[-1].kind != DGXT_USTR || !OWN_STR(sp[-1].ustr)) {
        if ((ec = insn_case(x, sp[-1], k, &ev)) == YES) JUMP(U16(pc + 3));
        if (ec) {
            pc += 5;
            goto raise;
        }
    }
    pc += 5;
    NEXT();
}
l_div:
    /* floored, as Tcl's: a remainder below zero takes one off the quotient */
    ARITH(ib > 0 && (ir = ia / ib - (ia % ib < 0), true), /);
l_div_l:
    ARITH_L(ib > 0 && (ir = ia / ib - (ia % ib < 0), true), /);
l_mod:
    /* the sign of the divisor, as Tcl's */
    if (!quick_int(sp[-2], &ia) || !quick_int(sp[-1], &ib) || ib <= 0) goto l_binary;
    ir = ia % ib;
    ir += ir < 0 ? ib : 0;
    goto put_int;
l_lt:
    COMPARE(<);
l_gt:
    COMPARE(>);
l_le:
    COMPARE(<=);
l_ge:
    COMPARE(>=);
l_eq:
    COMPARE(==);
l_ne:
    COMPARE(!=);

compare_floats: {
    /* floats neither of which is NaN; an integer against a float goes the general way, which is exact */
    if (!BOTH(DGXT_FLOAT)) goto l_binary;
    const float fa = sp[-2].f, fb = sp[-1].f;
    if (fa != fa || fb != fb) goto l_binary;
    ir = holds[*pc - DGXT_I_LT] >> OUTCOME(fa, fb) & 1;
    goto put_int;
}
l_div_k:
    ARITH_K(ib > 0 && (ir = ia / ib - (ia % ib < 0), true));
l_mod_k:
    ib = I32(pc + 1);
    if (!quick_int(sp[-1], &ia) || ib <= 0) goto k_general;
    ir = ia % ib;
    ir += ir < 0 ? ib : 0;
    goto put_int_k;
k_floats: {
    if (sp[-1].kind != DGXT_FLOAT) goto k_general;
    const float fa = sp[-1].f, fb = (float)ib;
    if (*pc == DGXT_I_MUL_K) fr = fa * fb;
    else if (*pc == DGXT_I_DIV_K) fr = fa / fb;
    else if (*pc == DGXT_I_ADD_K) fr = fa + fb;
    else fr = fa - fb;
    if (fr != fr) goto k_general;
    sp[-1].f = fr;
    pc += 5;
    NEXT();
}
l_llength: {
    /* a list others hold too, or a list of the module: its count here; any other value in insn_llength() */
    dgxt_list_t *l = sp[-1].list;
    pc += 1;
    if (sp[-1].kind == DGXT_LIST && l->refs > 1 && (int32_t)l->count >= 0) {
        l->refs--;
        PUT_INT(sp[-1], (int32_t)l->count);
        NEXT();
    }
    if (sp[-1].kind == DGXT_ULIST) {
        n = sp[-1].ulist->count;
        PUT_INT(sp[-1], (int32_t)n);
        NEXT();
    }
    if ((ec = insn_llength(x, sp, &ev))) goto raise;
    NEXT();
}

l_pick:
    *sp = sp[-1 - pc[1]];
    REF(*sp);
    sp++;
    pc += 2;
    NEXT();
    /* ---- Rare instructions, and the general ways of the short ones ---- */
l_swap: {
    dgxt_value_t t = sp[-1];
    sp[-1]         = sp[-2];
    sp[-2]         = t;
    pc += 1;
    NEXT();
}
l_list_add:
    n = pc[1];
    pc += 2;
    if ((ec = insn_list_add(x, sp, n, &ev))) goto raise;
    sp--;
    NEXT();
cmp_general:
    GENERAL;
    {
        int32_t outcome;
        if ((ec = insn_jump_cmp(x, pc, pc[n - 3], sp, &outcome, &ev))) {
            pc += n;
            goto raise;
        }
        ir = outcome;
    }
    /* the operands on the stack: one of JUMP_CMP_K, two of JUMP_CMP */
    if (*pc <= DGXT_I_JUMP_CMP_K) {
        --sp;
        DROP(*sp);
    }
    if (*pc == DGXT_I_JUMP_CMP) {
        --sp;
        DROP(*sp);
    }
    pc += n;
    goto cmp_take;
l_list_concat:
    n = pc[1];
    pc += 2;
    if ((ec = list_concat(x, sp - n, n, &rv, &ev))) goto raise;
    goto words;
l_return:
    ev = *--sp;
    pc += 1;
    x->ret_code  = DGX_TCL_OK;
    x->ret_level = 1;
    ec           = DGX_TCL_RETURN;
    goto raise;
l_break:
    ev = dgxt_value_empty();
    ec = DGX_TCL_BREAK;
    pc += 1;
    goto raise;
l_continue:
    ev = dgxt_value_empty();
    ec = DGX_TCL_CONTINUE;
    pc += 1;
    goto raise;
l_invoke_x:
    pc += 3;
    SAVE();
    ec = insn_invoke(x, run.mod, U16(pc - 2), 0, DGXT_I_INVOKE_X, &ev);
    goto called;
l_invoke_dyn:
    pc += 2;
    SAVE();
    ec = insn_invoke_dyn(x, pc[-1], DGXT_I_INVOKE_DYN, &ev);
    goto called;
l_invoke_dyn_x:
    pc += 1;
    SAVE();
    ec = insn_invoke_dyn(x, 0, DGXT_I_INVOKE_DYN_X, &ev);
    goto called;
l_invoke_c_x:
    pc += 6;
    SAVE();
    ec = insn_invoke_c_x(x, run.mod, U16(pc - 5), pc[-3], U16(pc - 2), &ev);
    /*
     * a command in C that ended at once leaves the frame as it was, its result on top; one that asked for a body has
     * its frame on top, and one that jumped the procedure it jumped to, whose frame may lie where this one lay
     */
    if (ec) goto raise_x;
    LOAD();
    if (!--run.budget) goto out;
    NEXT();
l_proc:
    pc += 3;
    if ((ec = define_proc(x, run.mod, U16(pc - 2), &ev))) goto raise;
    NEXT();
l_struct:
    pc += 3;
    if ((ec = dgxt_struct_define(x, run.mod, U16(pc - 2), &ev))) goto raise;
    NEXT();
l_global:
    pc += 4;
    if ((ec = insn_global(x, pc[-3], U16(pc - 2), &ev))) goto raise;
    NEXT();
l_foreach_start:
    n = pc[1];
    pc += 2;
    if ((ec = foreach_start(x, sp - n, n, NULL, &ev))) goto raise;
    PUT_INT(*sp, 0);
    sp++;
    NEXT();
l_options:
    pc += 1;
    if ((ec = options(x, sp[-1].kind == DGXT_INT ? sp[-1].i : 0, &rv, &ev))) goto raise;
    *sp++ = rv;
    NEXT();
l_try_match:
    ec = insn_try_match(x, sp, run.mod, U16(pc + 1), &ev);
    if (ec == YES) JUMP(U16(pc + 3));
    pc += 5;
    if (ec) goto raise;
    NEXT();
l_outcome:
    pc += 1;
    if ((ec = outcome(x, sp, &ev))) goto raise;
    sp++;
    NEXT();
l_during:
    pc += 1;
    if ((ec = during(x, sp, &ev))) goto raise;
    sp -= 2;
    NEXT();
l_raise:
    pc += 1;
    if ((ec = raise_outcome(x, sp[-3], sp[-2], sp[-1], &ev))) goto raise;
    dgxt_drop(mem_of(x), *--sp);
    dgxt_drop(mem_of(x), *--sp);
    dgxt_drop(mem_of(x), sp[-1]);
    sp[-1] = ev;
    NEXT();
l_try_num:
    pc += 1;
    /* an integer, or a float that is not NaN, is the number already */
    if (sp[-1].kind == DGXT_INT || (sp[-1].kind == DGXT_FLOAT && sp[-1].f == sp[-1].f)) NEXT();
    if ((ec = insn_try_num(x, sp, &ev))) goto raise;
    NEXT();
l_neg:
    if (quick_int(sp[-1], &ir) && ir != INT32_MIN) {
        PUT_INT(sp[-1], -ir);
        pc += 1;
        NEXT();
    }
    if (sp[-1].kind == DGXT_FLOAT && sp[-1].f == sp[-1].f) {
        sp[-1].f = -sp[-1].f;
        pc += 1;
        NEXT();
    }
    goto l_unary;
l_not:
    if (quick_int(sp[-1], &ir)) {
        PUT_INT(sp[-1], !ir);
        pc += 1;
        NEXT();
    }
l_unary:
    GENERAL;
    pc += 1;
    if ((ec = insn_unary(x, pc[-1] - DGXT_I_OP, sp, &ev))) goto raise;
    NEXT();
l_bitand:
    BITS(&);
l_bitxor:
    BITS(^);
l_bitor:
    BITS(|);
l_bitand_k:
    BITS_K(&);
l_bitxor_k:
    BITS_K(^);
l_bitor_k:
    BITS_K(|);
k_general:
    GENERAL;
    pc += 5;
    if ((ec = insn_binary_k(x, pc[-5] - DGXT_I_OPK + DGXT_OP_POW, sp, I32(pc - 4), &ev))) goto raise;
    NEXT();
kf_general:
    GENERAL;
    {
        static const uint8_t ops[] = {DGXT_OP_MUL, DGXT_OP_DIV, DGXT_OP_ADD, DGXT_OP_SUB};
        pc += 5;
        if ((ec = insn_binary_kf(x, ops[pc[-5] - DGXT_I_MUL_KF], sp, I32(pc - 4), &ev))) goto raise;
        NEXT();
    }
arith_l_general:
    GENERAL;
    {
        static const uint8_t ops[] = {DGXT_OP_MUL, DGXT_OP_DIV, DGXT_OP_ADD, DGXT_OP_SUB};
        const uint32_t       op    = pc[0] == DGXT_I_ADD_SLL ? DGXT_I_ADD_L : pc[0];
        pc += 2;
        if ((ec = insn_binary_l(x, ops[op - DGXT_I_MUL_L], sp, pc[-1], &ev))) goto raise;
        NEXT();
    }
l_binary:
    GENERAL;
    pc += 1;
    if ((ec = insn_binary(x, pc[-1] - DGXT_I_OP, sp, &ev))) goto raise;
    sp--;
    NEXT();
l_push_heap:
    /* the string the module keeps for a constant (code.h) */
    *sp = run.mod->heap[U16(pc + 1)];
    REF(*sp);
    sp++;
    pc += 3;
    NEXT();
l_invalid:
    pc += 1;
    ec = fail_text(x, &ev, "invalid instruction");
    goto raise;
#undef NEXT
#undef LOAD
#undef SAVE
#undef REF
#undef DROP
#undef JUMP
#undef ARITH
#undef PLAIN
#undef BOTH
#undef PUT_INT
#undef PUT_FLOAT
#undef ARITH_L
#undef JOINED_REST
#undef JOINED_LINK
#undef JOINED_LL
#undef JOINED_LK
#undef JOINED_LF
#undef JOINED_ELEMENT
#undef COMPARE
#undef BITS
#undef ARITH_K
#undef BITS_K
#undef OUTCOME
#undef CMP_FLOATS
#undef OWN_STR
#undef GENERAL
}

/* ---- Traces of variables ------------------------------------------------ */

/*
 * trace add|remove|info variable, on global variables, of the operations
 * write and unset; array is taken and never comes, as no command of the
 * interpreter works on arrays, and read is refused. The traces of a
 * variable are kept with its record, in a list of the interpreter, newest
 * first, and the variable carries DGXT_VAR_TRACED while it has one, so its
 * writes go the general way, which tells trace_written() of each (told()).
 *
 * A write is kept in dgx_tcl_t::trace_fire with its context and the frame
 * on top, until the instruction or the command that wrote has ended: then
 * trace_go() runs the traces of the writes made in that frame and in those
 * it put up, in the order of the writes, each the newest trace first. A
 * frame of the command of the interpreter trace_command keeps them, a
 * command of no set, and the list of the command of each trace with the
 * words name1 name2 op in its last word; the body of trace_image above it
 * picks that word up and runs it as one command in the variables of the
 * frame that wrote, as uplevel runs a list, and the command is called
 * again when it has ended. While the traces of a write run, the variable
 * carries DGXT_VAR_TRACING, and its writes run none, as in Tcl; an unset of
 * it then runs the traces of unset, which it takes off the variable.
 *
 * Writes the program makes outside a script, as the function of a watch
 * makes them, run their traces in a context of their own, at the global
 * level, at the next step: dgx_tcl_t::trace_later keeps those not run yet.
 */

/* a trace: its command and operations, numbered in the order traces are added */
typedef struct dgxt_trace
{
    struct dgxt_trace *next; /* of the same variable, the newest first */
    dgxt_value_t       cmd;
    uint32_t           id;
    uint8_t            ops; /* DGXT_TRACE_* */
} trace_t;

/* the traces of a variable */
typedef struct dgxt_tvar
{
    struct dgxt_tvar *next;
    dgxt_var_t       *var;
    trace_t          *traces;
} tvar_t;

/* a write of a variable with traces, whose traces are to run */
typedef struct dgxt_fire
{
    struct dgxt_fire *next;
    dgxt_ctx_t       *x; /* the context it was made in */
    dgxt_var_t       *var;
    trace_t          *gone;  /* unset: the traces taken off the variable, which run, then go */
    trace_t          *at;    /* unset: the next of them to look at */
    uint32_t          below; /* write: those of the traces of the variable numbered below it are still to run */
    dgxt_value_t      name1, name2;
    dgxt_value_t      field;   /* the field written, none for the whole variable */
    uint16_t          frame;   /* the frame on top when it was written */
    uint8_t           op;      /* DGXT_TRACE_WRITE or DGXT_TRACE_UNSET */
    bool              value;   /* the result of the command that wrote is the value of the variable */
    bool              running; /* its traces run: the variable carries DGXT_VAR_TRACING */
} fire_t;

/* the writes whose traces a frame of trace_command runs, the first the one whose traces run now */
typedef struct dgxt_trace_run
{
    fire_t     *first;
    dgxt_var_t *var;   /* the last variable written whose value the result of the command is, or NULL */
    dgxt_value_t field; /* its field, none for the whole variable */
    bool        top;   /* the result of the command is the first word of the frame */
    bool        later; /* dgx_tcl_t::trace_later points to it */
} trace_run_t;

/* the numbers of traces, which no interpreter gives twice, from any task */
static uint32_t trace_ids;

/* dgx_tcl_t::trace_fire with its bit FIRE_NOMEM: memory ran out as a write was kept, which the command that wrote ends with */
#define FIRE_NOMEM ((uintptr_t)1)

static fire_t *fires(const dgx_tcl_t *tcl)
{
    return (fire_t *)((uintptr_t)tcl->trace_fire & ~FIRE_NOMEM);
}

static COLD void traces_free(dgxt_mem_t *m, trace_t *t)
{
    while (t) {
        trace_t *next = t->next;
        dgxt_drop(m, t->cmd);
        dgxt_free(m, t, sizeof *t);
        t = next;
    }
}

static COLD void fire_free(dgxt_mem_t *m, fire_t *f)
{
    if (f->running) f->var->flags &= (uint8_t)~DGXT_VAR_TRACING;
    traces_free(m, f->gone);
    dgxt_drop(m, f->name1);
    dgxt_drop(m, f->name2);
    dgxt_drop(m, f->field);
    dgxt_free(m, f, sizeof *f);
}

static COLD void fires_free(dgxt_mem_t *m, fire_t *f)
{
    while (f) {
        fire_t *next = f->next;
        fire_free(m, f);
        f = next;
    }
}

static COLD void run_free(dgx_tcl_t *tcl, trace_run_t *run)
{
    dgxt_mem_t *m = tcl->config.memory;
    fires_free(m, run->first);
    dgxt_drop(m, run->field);
    if (run->later) tcl->trace_later = NULL;
    dgxt_free(m, run, sizeof *run);
}

/* the link to the record of the traces of g in the list of the interpreter, NULL when it has none */
static COLD tvar_t **tvar_at(dgx_tcl_t *tcl, const dgxt_var_t *g)
{
    for (tvar_t **at = &tcl->traces; *at; at = &(*at)->next)
        if ((*at)->var == g) return at;
    return NULL;
}

/* the code of the body that runs the command of a trace (trace_image) */
static dgxt_value_t trace_code(void);

/* the command of the interpreter whose frame runs traces */
static dgx_tcl_status_t run_traces(dgx_tcl_call_t *call, const dgx_tcl_value_t *w);
static const dgx_tcl_command_t trace_command = {.name = "trace", .sub = NULL, .words = NULL, .fn = run_traces, .sig = 0, .nwords = 2};

/* the name of a write as messages give it: name1, or name1(name2) */
static COLD void trace_name(dgxt_sink_t *s, const fire_t *f)
{
    dgxt_text_t t;
    if (dgxt_text_of(s->m, f->name1, &t) == DGXT_OK) dgxt_sink_put(s, t.bytes, t.len);
    else s->fail = true;
    if (f->name2.kind == DGXT_EMPTY) return;
    dgxt_sink_put(s, "(", 1);
    if (dgxt_text_of(s->m, f->name2, &t) == DGXT_OK) dgxt_sink_put(s, t.bytes, t.len);
    else s->fail = true;
    dgxt_sink_put(s, ")", 1);
}

/*
 * A trace of the write f failed, with code and the value v, its error or
 * its result; list the command it ran, none when it could not run: the
 * error of the command that wrote, can't set "name": and the message, its
 * -errorcode TCL WRITE VARNAME. Its chain goes on with the command quoted,
 * unless an error at it quoted it already, then the line that says whose
 * trace it was. An exception that is no error is a message of its value,
 * whose chain begins with it.
 */
static COLD int32_t trace_failed(dgxt_ctx_t *x, const fire_t *f, dgxt_value_t list, int32_t code, dgxt_value_t v, dgxt_value_t *out)
{
    dgxt_text_t t;
    if (code != DGX_TCL_ERROR || list.kind == DGXT_NONE) fresh_exception(x);
    else if (!x->elogged) {
        if (dgxt_text_of(mem_of(x), list, &t) == DGXT_OK) quote_text(x, t.bytes, t.len, v);
        else chain_cut(x, v);
    }
    dgxt_sink_t s = dgxt_sink_new(x);
    static const char head[] = "\n    (write trace on \"";
    dgxt_sink_put(&s, head, sizeof head - 1);
    trace_name(&s, f);
    dgxt_sink_put(&s, "\")", 2);
    dgxt_value_t line;
    if (dgxt_sink_done(&s, &line) != DGX_TCL_OK || dgxt_text_of(mem_of(x), line, &t) != DGXT_OK) chain_cut(x, v);
    else {
        const char *texts[] = {t.bytes};
        size_t      lens[]  = {t.len};
        chain_add(x, v, texts, lens, 1);
    }
    dgxt_drop(mem_of(x), line);
    x->elogged = false;
    x->ekeep   = true;
    s          = dgxt_sink_new(x);
    dgxt_sink_put(&s, "can't set \"", 11);
    trace_name(&s, f);
    dgxt_sink_put(&s, "\": ", 3);
    if (dgxt_text_of(mem_of(x), v, &t) == DGXT_OK) dgxt_sink_put(&s, t.bytes, t.len);
    else s.fail = true;
    if (dgxt_sink_done(&s, out) != DGX_TCL_OK) return DGX_TCL_ERROR;
    dgxt_error_code_value(x, out, DGXT_EC_CUSTOM, dgxt_value_ctext("TCL WRITE VARNAME", 17));
    return DGX_TCL_ERROR;
}

/* the trace of the write f to run next, NULL when none is left */
static COLD trace_t *trace_of(dgx_tcl_t *tcl, fire_t *f)
{
    if (f->op == DGXT_TRACE_UNSET) {
        trace_t *t = f->at;
        while (t && !(t->ops & DGXT_TRACE_UNSET))
            t = t->next;
        f->at = t ? t->next : NULL;
        return t;
    }
    tvar_t **at = tvar_at(tcl, f->var);
    for (trace_t *t = at ? (*at)->traces : NULL; t; t = t->next)
        if (t->id < f->below && (t->ops & DGXT_TRACE_WRITE)) {
            f->below = t->id;
            return t;
        }
    return NULL;
}

/*
 * The next trace of the writes of run to run: YES with its command, read
 * as a list, and the words name1 name2 op after it, in *list; DGX_TCL_OK
 * when none is left, the writes let go. A command that is no list, or no
 * memory to make it, is an error of the trace: of the command that wrote,
 * its writes let go, for one of a write; one of an unset is passed by.
 */
static COLD int32_t trace_next(dgxt_ctx_t *x, trace_run_t *run, dgxt_value_t *list, dgxt_value_t *out)
{
    dgxt_mem_t *m = mem_of(x);
    for (fire_t *f; (f = run->first);) {
        trace_t *t = trace_of(x->tcl, f);
        if (!t) {
            if (f->value) {
                run->var = f->var;
                dgxt_drop(m, run->field);
                run->field = dgxt_ref(f->field);
            }
            run->first = f->next;
            fire_free(m, f);
            continue;
        }
        if (f->op == DGXT_TRACE_WRITE && !f->running) {
            f->var->flags |= DGXT_VAR_TRACING;
            f->running = true;
        }
        dgxt_error_t  err = {0};
        dgxt_value_t  words = dgxt_ref(t->cmd), op = f->op == DGXT_TRACE_WRITE ? dgxt_value_ctext("write", 5) : dgxt_value_ctext("unset", 5);
        dgxt_status_t st    = dgxt_list_append(m, &words, f->name1, &err);
        if (st == DGXT_OK) st = dgxt_list_append(m, &words, f->name2, &err);
        if (st == DGXT_OK) st = dgxt_list_append(m, &words, op, &err);
        if (st == DGXT_OK) {
            *list = words;
            return YES;
        }
        dgxt_drop(m, words);
        /* a trace of unset whose command is no list is passed by; no memory is never passed by */
        if (f->op == DGXT_TRACE_UNSET && err.status != DGXT_ERR_NOMEM) continue;
        dgxt_value_t why;
        dgxt_fail_status(x, &why, &err);
        int32_t c = f->op == DGXT_TRACE_UNSET ? dgxt_fail_nomem(out) : trace_failed(x, f, dgxt_value_none(), DGX_TCL_ERROR, why, out);
        dgxt_drop(m, why);
        fires_free(m, run->first);
        run->first = NULL;
        return c;
    }
    return DGX_TCL_OK;
}

/*
 * The value of the field field of g, or of g when field is none, as a read
 * finds it now, in *v: the empty string when it has none. Its only error
 * is out of memory.
 */
static COLD int32_t trace_value(dgxt_ctx_t *x, dgxt_var_t *g, dgxt_value_t field, dgxt_value_t *v)
{
    vname_t      nm = {g->entry.name, g->entry.len, field};
    dgxt_value_t e  = dgxt_value_int(0);
    dgxt_text_t  t;
    ref_t        r;
    int32_t      c;
    *v = dgxt_value_empty();
    ref_follow(&g->value, g, &r);
    if (field.kind == DGXT_NONE) {
        if (!(c = ref_op(x, DGXT_VAR_EXISTS, &r, &nm, NULL, 0, 0, &e)) && e.i) c = ref_op(x, DGXT_VAR_LOAD, &r, &nm, NULL, 0, 0, v);
    } else if (r.field) return DGX_TCL_OK;
    else if (dgxt_text_of(mem_of(x), field, &t) != DGXT_OK) return dgxt_fail_nomem(v);
    else if (!(c = field_op_at(x, DGXT_VAR_EXISTS, &r, &nm, t.bytes, t.len, NULL, 0, 0, &e)) && e.i)
        c = field_op_at(x, DGXT_VAR_LOAD, &r, &nm, t.bytes, t.len, NULL, 0, 0, v);
    if (!c || is_nomem(v)) return c;
    dgxt_drop(mem_of(x), *v);
    *v = dgxt_value_empty();
    return DGX_TCL_OK;
}

/* whether the frame of trace_command and the body of a trace above it have room on the stack of x, the frame over the cell words */
static COLD bool run_room(const dgxt_ctx_t *x, const trace_run_t *run, uint32_t words)
{
    return (uint64_t)words + run->top + 1u + DGXT_NATIVE_CELLS + DGXT_FRAME_CELLS + trace_code().mod->unit.blocks[0].stack <= x->ncells;
}

/*
 * The frame of trace_command on top of the stack of x, for the writes of
 * run, which it takes over, over the result of the command that wrote when
 * run->top, with list in its last word: its command is called again as
 * after a first entry that asked for a body.
 */
static COLD void run_lay(dgxt_ctx_t *x, trace_run_t *run, dgxt_value_t list)
{
    uint32_t      words = run->top ? x->sp - 1u : x->sp, header = words + run->top + 1u, id = ++x->tcl->calls;
    dgxt_value_t *h     = &x->cells[header];
    x->cells[x->sp++]   = list;
    frame_put(h, DGXT_FRAME_NATIVE, NULL, 0, x->frame, words, words, 0, run->top ? 0 : NATIVE_VOID, 0);
    h[0].obj   = (void *)(uintptr_t)&trace_command;
    h[0].aux16 = (uint16_t)id;
    h[1].aux16 = (uint16_t)(id >> 16);
    h[3]       = (dgxt_value_t){.kind = DGXT_FRAME, .aux16 = 1, .word = (uintptr_t)run};
    h[4]       = (dgxt_value_t){.kind = DGXT_FRAME, .obj = NULL};
    x->frame   = (uint16_t)header;
    x->sp      = header + DGXT_NATIVE_CELLS;
}

/*
 * The frame of trace_command for the writes of run, which it takes over,
 * and the body of the first trace above it: DGXT_FRAMED. With no trace to
 * run, DGX_TCL_OK; else the error of the command that wrote.
 */
static COLD int32_t run_frame(dgxt_ctx_t *x, trace_run_t *run, dgxt_value_t *out)
{
    dgxt_value_t list = dgxt_value_none();
    int32_t      c    = trace_next(x, run, &list, out);
    if (c == YES && !run_room(x, run, run->top ? x->sp - 1u : x->sp)) {
        dgxt_drop(mem_of(x), list);
        c = fail_deep(x, out);
    }
    if (c != YES) {
        run_free(x->tcl, run);
        return c;
    }
    run_lay(x, run, list);
    body_frame(x, trace_code());
    return DGXT_FRAMED;
}

/*
 * The function of trace_command, called each time the body of a trace has
 * ended: a trace of a write that failed is the error of the command that
 * wrote, given on from the frame as that of the body is (native_result());
 * one of an unset is lost, as in Tcl. Then the body of the next trace is
 * asked for, its list in the last word; when none is left, the command
 * ends with the result of the command that wrote, the value of the
 * variable it wrote when that was its result, which the traces may have
 * changed.
 */
static dgx_tcl_status_t run_traces(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    dgxt_ctx_t   *x    = call->x;
    dgxt_mem_t   *m    = mem_of(x);
    trace_run_t  *run  = (trace_run_t *)call->state;
    dgxt_value_t *word = &x->cells[f_locals(frame_at(x, x->frame)) + run->top], e;
    int32_t       c;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        run_free(x->tcl, run);
        return DGX_TCL_OK;
    }
    if (call->code != DGX_TCL_OK) {
        if (run->first->op == DGXT_TRACE_WRITE) {
            c = trace_failed(x, run->first, *word, call->code, call->result, &e);
            /* the place of an exception that is no error is the command that wrote */
            x->ereplace = call->code != DGX_TCL_ERROR;
            goto failed;
        }
        /* that of a trace of unset is lost, but out of memory, which the command that unset ends with */
        fresh_exception(x);
        if (call->code == DGX_TCL_ERROR && is_nomem(&call->result)) {
            c           = dgxt_fail_nomem(&e);
            x->ereplace = true;
            goto failed;
        }
    }
    dgxt_drop(m, *word);
    *word = dgxt_value_empty();
    if ((c = trace_next(x, run, word, &e)) == YES) {
        call->ask   = DGXT_ASK_RUN;
        call->asked = trace_code();
        return DGX_TCL_OK;
    }
    if (c) {
        x->ereplace = true;
        goto failed;
    }
    if (run->top && !run->var) call->out = dgxt_ref(w[0]);
    else if (run->top && (c = trace_value(x, run->var, run->field, &call->out))) {
        e        = call->out;
        call->out = dgxt_value_none();
        x->ereplace = true;
        goto failed;
    }
    run_free(x->tcl, run);
    return DGX_TCL_OK;
failed:
    run_free(x->tcl, run);
    dgxt_drop(m, x->bresult);
    x->bresult = e;
    x->bcode   = DGX_TCL_ERROR;
    return (dgx_tcl_status_t)c;
}

/*
 * The writes kept of x, of all its frames when all is set, else made in
 * the frame on top or in frames above it, which have ended: taken out, in
 * the order they were made; NULL for none. The mark of memory that ran out
 * goes with them.
 */
static COLD fire_t *fires_of(dgxt_ctx_t *x, bool all)
{
    dgx_tcl_t *tcl  = x->tcl;
    fire_t    *keep = NULL, **kept = &keep, *due = NULL, *next;
    for (fire_t *f = fires(tcl); f; f = next) {
        next = f->next;
        if (f->x == x && (all || f->frame >= x->frame)) {
            f->next = due;
            due     = f;
        } else {
            *kept = f;
            kept  = &f->next;
        }
    }
    *kept           = NULL;
    tcl->trace_fire = keep;
    return due;
}

/*
 * Whether the instruction of variables at x->at of the frame on top left
 * no result: a form .VOID or .K, or unset; as var_insn() reads it.
 */
static COLD bool insn_void(dgxt_ctx_t *x)
{
    const dgxt_value_t *h  = frame_at(x, x->frame);
    uint8_t             op = dgxt_insn_first(dgxt_unit_code(&f_mod(h)->unit, f_block(h))[x->at]);
    if (op == DGXT_I_STORE_L_VOID || op == DGXT_I_STORE_G_VOID || op == DGXT_I_INCR_L_VOID || op == DGXT_I_INCR_G_VOID || op == DGXT_I_INCR_L_K ||
        op == DGXT_I_INCR_G_K)
        return true;
    if (op == DGXT_I_PATH)
        return (dgxt_unit_code(&f_mod(h)->unit, f_block(h))[x->at + 1] & ~DGXT_PATH_LIST) >> DGXT_ELEM_SHIFT >= DGXT_ELEM_STORE_VOID;
    if (op == DGXT_I_ELEM) return dgxt_unit_code(&f_mod(h)->unit, f_block(h))[x->at + 1] >> DGXT_ELEM_SHIFT >= DGXT_ELEM_STORE_VOID;
    return op >= DGXT_I_VAR && op < DGXT_I_VAR_END && (op - DGXT_I_VAR) / DGXT_FORMS == DGXT_VAR_UNSET;
}

/* dgxt_trace_ops_t::go */
static COLD int32_t trace_go(dgxt_ctx_t *x, int32_t code, dgxt_value_t *out)
{
    bool    top = x->fvoid == FVOID_INSN ? !insn_void(x) : !x->fvoid, nomem = (uintptr_t)x->tcl->trace_fire & FIRE_NOMEM;
    /* the result a call lets go goes first */
    if (x->fvoid == FVOID_DROP) dgxt_drop(mem_of(x), x->cells[--x->sp]);
    fire_t *due = fires_of(x, false);
    x->state    = DGXT_CTX_READY;
    x->fvoid    = 0;
    /* an exception: the writes are let go as it is raised (trace_cut()) */
    if (code > 0) {
        fires_free(mem_of(x), due);
        return code;
    }
    if (nomem) {
        fires_free(mem_of(x), due);
        return dgxt_fail_nomem(out);
    }
    trace_run_t *run = due ? dgxt_alloc(mem_of(x), sizeof *run) : NULL;
    if (!run) {
        fires_free(mem_of(x), due);
        return due ? dgxt_fail_nomem(out) : DGX_TCL_OK;
    }
    *run      = (trace_run_t){.first = due, .var = NULL, .field = dgxt_value_none(), .top = top, .later = false};
    int32_t c = run_frame(x, run, out);
    return c == DGXT_FRAMED ? DGX_TCL_OK : c;
}

/* dgxt_trace_ops_t::cut */
static COLD void trace_cut(dgxt_ctx_t *x)
{
    fires_free(mem_of(x), fires_of(x, false));
    if (x->state == DGXT_CTX_TRACE) x->state = DGXT_CTX_READY;
    x->fvoid = 0;
}

/* dgxt_trace_ops_t::drop */
static COLD void trace_drop(dgxt_ctx_t *x)
{
    fires_free(mem_of(x), fires_of(x, true));
}

/* dgxt_trace_ops_t::free */
static COLD void trace_free(dgx_tcl_t *tcl)
{
    while (tcl->traces) {
        tvar_t *tv   = tcl->traces;
        tcl->traces  = tv->next;
        tv->var->flags &= (uint8_t)~(DGXT_VAR_TRACED | DGXT_VAR_TRACING);
        traces_free(tcl->config.memory, tv->traces);
        dgxt_free(tcl->config.memory, tv, sizeof *tv);
    }
}

/*
 * A write of the program outside a script: its traces run in a context of
 * their own at the global level, which the next step runs, with the writes
 * that come before it ends. Its frame of trace_command begins at its first
 * run, as one a body ran for, so that no trace counts as running before.
 * Memory that runs out is told to the program, as for a script that cannot
 * start; a stack with no room for the frame ends the context with its error.
 */
static COLD void trace_later(dgx_tcl_t *tcl, fire_t *f)
{
    dgxt_mem_t  *m   = tcl->config.memory;
    trace_run_t *run = tcl->trace_later;
    dgxt_value_t e;
    if (run) {
        fire_t **at = &run->first;
        while (*at)
            at = &(*at)->next;
        *at = f;
        return;
    }
    dgxt_ctx_t *x = dgxt_ctx_new_script(tcl, dgxt_value_empty(), tcl->config.stack_cells);
    run           = x ? dgxt_alloc(m, sizeof *run) : NULL;
    if (!run) {
        fire_free(m, f);
        if (x) dgxt_ctx_free(x);
        dgxt_tell_error(tcl, "out of memory", "", 0, "out of memory");
        return;
    }
    *run      = (trace_run_t){.first = f, .var = NULL, .field = dgxt_value_none(), .top = false, .later = true};
    x->origin = DGXT_ORIGIN_TRACE;
    if (x->state != DGXT_CTX_READY) run_free(tcl, run);
    else if (!run_room(x, run, x->sp)) {
        run_free(tcl, run);
        int32_t c = fail_deep(x, &e);
        ctx_end(x, c, e);
    } else {
        tcl->trace_later = run;
        run_lay(x, run, dgxt_value_empty());
    }
    dgxt_ctx_add(tcl, x);
}

/* dgxt_trace_ops_t::written */
static COLD void trace_written(dgxt_ctx_t *x, dgxt_var_t *g, const vname_t *nm, const char *field, size_t flen, uint8_t how)
{
    dgx_tcl_t  *tcl  = x->tcl;
    dgxt_mem_t *m    = mem_of(x);
    tvar_t    **at   = tvar_at(tcl, g);
    trace_t    *gone = NULL;
    uint8_t     ops = 0, op = how & (DGXT_TRACE_WRITE | DGXT_TRACE_UNSET);
    /* the name without its field, and the field it names, which a variable that stands for a field has not */
    const char *name = nm->text, *name2 = "";
    size_t      len1 = nm->len, len2 = 0;
    dgxt_text_t t;
    if (!at) return;
    if (nm->field.kind != DGXT_NONE) {
        /* no memory for its text: the write is kept as one memory ran out for */
        name2 = dgxt_text_of(m, nm->field, &t) == DGXT_OK ? t.bytes : NULL;
        len2  = name2 ? t.len : 0;
    } else if ((len1 = field_at(name, nm->len))) {
        name2 = name + len1;
        len2  = nm->len - len1 - 1;
        len1--;
    } else len1 = nm->len;
    if (op == DGXT_TRACE_UNSET) {
        /* an unset takes the traces off the variable before they run: one that writes it again makes it with none */
        tvar_t *tv = *at;
        *at        = tv->next;
        gone       = tv->traces;
        dgxt_free(m, tv, sizeof *tv);
        g->flags &= (uint8_t)~DGXT_VAR_TRACED;
    }
    for (trace_t *t = gone ? gone : (*at)->traces; t; t = t->next)
        ops |= t->ops;
    /* no trace of the operation, or a write while the traces of the variable run, which runs none again; an unset runs its own, as in Tcl */
    if (!(ops & op) || (op == DGXT_TRACE_WRITE && (g->flags & DGXT_VAR_TRACING))) {
        traces_free(m, gone);
        return;
    }
    fire_t *f = name2 ? dgxt_alloc(m, sizeof *f) : NULL;
    if (f) {
        *f = (fire_t){.x     = x,
                      .var   = g,
                      .gone  = gone,
                      .at    = gone,
                      .below = UINT32_MAX,
                      .name1 = dgxt_value_none(),
                      .name2 = dgxt_value_empty(),
                      .field = dgxt_value_none(),
                      .frame = x->frame,
                      .op    = op,
                      .value = op == DGXT_TRACE_WRITE && !(how & DGXT_VAR_ASIDE)};
        gone = NULL;
        if (dgxt_str_new(m, name, len1, &f->name1) != DGXT_OK || (len2 && dgxt_str_new(m, name2, len2, &f->name2) != DGXT_OK) ||
            (field && dgxt_str_new(m, field, flen, &f->field) != DGXT_OK)) {
            fire_free(m, f);
            f = NULL;
        }
    }
    traces_free(m, gone);
    /* a write of the program outside a script, in a context of its own with no stack */
    if (!x->ncells) {
        if (f) trace_later(tcl, f);
        else dgxt_tell_error(tcl, "out of memory", "", 0, "out of memory");
        return;
    }
    if (f) {
        f->next         = fires(tcl);
        tcl->trace_fire = (fire_t *)((uintptr_t)f | ((uintptr_t)tcl->trace_fire & FIRE_NOMEM));
    } else tcl->trace_fire = (fire_t *)((uintptr_t)tcl->trace_fire | FIRE_NOMEM);
    /* a command in C ends the long way, which runs the traces; any other write makes the context run them when it has ended */
    dgx_tcl_call_t *call = tcl->call;
    if (call && call->x == x) {
        if (call->held.kind == DGXT_NONE) call->held = dgxt_value_empty();
    } else x->state = DGXT_CTX_TRACE;
}

/* what the executor leads to, which only trace add sets: a firmware whose scripts do not call trace leaves it out */
static const dgxt_trace_ops_t trace_ops = {trace_written, trace_go, trace_cut, trace_drop, trace_free};

/*
 * The body that runs the command of a trace: PICK of the last word of the
 * frame of trace_command under it, which lies 8 cells below the stack of
 * the body, past the header of the body and that of the command; the list
 * run as one command, as INVOKE_DYN_X runs it; the end. It is made here,
 * as the compiler would make a body that finds its variables by their
 * names, and lies in flash.
 */
static const struct
{
    dgxt_header_t head;
    uint32_t      consts[1];
    dgxt_block_t  blocks[1];
    dgxt_bdebug_t debug[1];
    dgxt_ustr_t   file; /* "" */
    char          file_text[4];
    uint8_t       code[4];
} trace_image = {
    .head      = {.magic   = {'D', 'G', 'X', 'T'}, /* DGXT_MAGIC */
                  .version = DGXT_VERSION,
                  .size    = sizeof trace_image,
                  .consts  = offsetof(__typeof__(trace_image), consts),
                  .nconsts = 1,
                  .blocks  = offsetof(__typeof__(trace_image), blocks),
                  .nblocks = 1,
                  .debug   = offsetof(__typeof__(trace_image), debug)},
    .consts    = {offsetof(__typeof__(trace_image), file) | DGXT_CONST_STR},
    .blocks    = {{.code   = offsetof(__typeof__(trace_image), code),
                   .size   = 4,
                   .stack  = 1,
                   .file   = 0,
                   .name   = DGXT_NONE16,
                   .parent = DGXT_NONE16,
                   .kind   = DGXT_BLOCK_BODY,
                   .flags  = DGXT_BLOCK_NAMED}},
    .debug     = {{.source = DGXT_NONE16}},
    .file      = {.len = 0, .num = 1 + DGXT_NUM_NONE},
    .file_text = "",
    .code      = {DGXT_I_PICK, DGXT_FRAME_CELLS + DGXT_NATIVE_CELLS, DGXT_I_INVOKE_DYN_X, DGXT_I_DONE},
};

static const dgxt_module_t trace_runner = {
    .unit = {.base   = (const uint8_t *)&trace_image,
             .size   = sizeof trace_image,
             .head   = &trace_image.head,
             .consts = trace_image.consts,
             .blocks = trace_image.blocks,
             .debug  = trace_image.debug},
};

static dgxt_value_t trace_code(void)
{
    return (dgxt_value_t){.kind = DGXT_CODE, .aux16 = 0, .mod = (dgxt_module_t *)&trace_runner};
}

/* ---- The command trace ---- */

/*
 * A word of trace looked up among names, as Tcl looks up an option: the
 * name, or one it is the beginning of and of no other; the error bad or
 * ambiguous option "word": must be ..., with the -errorcode TCL LOOKUP
 * INDEX option word.
 */
static COLD int32_t trace_lookup(dgxt_ctx_t *x, dgxt_value_t v, const char *const *names, int count, const char *must, int *which, dgxt_value_t *out)
{
    dgxt_text_t t;
    int         found = -1, n = 0;
    if (dgxt_text_of(mem_of(x), v, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    for (int i = 0; i < count; i++) {
        size_t len = strlen(names[i]);
        if (len == t.len && !memcmp(names[i], t.bytes, len)) {
            *which = i;
            return DGX_TCL_OK;
        }
        if (len > t.len && !memcmp(names[i], t.bytes, t.len)) found = i, n++;
    }
    if (n == 1) {
        *which = found;
        return DGX_TCL_OK;
    }
    int32_t c = dgxt_fail(x, out, n ? "ambiguous option \"" : "bad option \"", t.bytes, t.len, must);
    dgxt_error_code(x, out, DGXT_EC_OPTION, t.bytes, t.len, false);
    return c;
}

/* the operations of a list, each of array, read, unset and write, as Tcl reads them; the error of a list of none or of another */
static COLD int32_t trace_ops_of(dgxt_ctx_t *x, dgxt_value_t v, uint8_t *ops, dgxt_value_t *out)
{
    static const char *const names[] = {"array", "read", "unset", "write"};
    static const uint8_t     bits[]  = {DGXT_TRACE_ARRAY, DGXT_TRACE_READ, DGXT_TRACE_UNSET, DGXT_TRACE_WRITE};
    static const char        must[]  = "\": must be array, read, unset, or write";
    dgxt_mem_t  *m    = mem_of(x);
    dgxt_value_t list = dgxt_ref(v);
    dgxt_error_t err  = {0};
    dgxt_text_t  t;
    int32_t      c = DGX_TCL_OK;
    *ops           = 0;
    if (dgxt_list_get(m, &list, &err) != DGXT_OK) {
        dgxt_drop(m, list);
        return dgxt_fail_status(x, out, &err);
    }
    size_t count = dgxt_list_count(list);
    if (!count) {
        if (dgxt_text_of(m, v, &t) != DGXT_OK) c = dgxt_fail_nomem(out);
        else {
            c = dgxt_fail(x, out, "bad operation list \"", t.bytes, t.len, "\": must be one or more of array, read, unset, or write");
            dgxt_error_code_value(x, out, DGXT_EC_CUSTOM, dgxt_value_ctext("TCL OPERATION TRACE NOOPS", 25));
        }
    }
    for (size_t i = 0; i < count && !c; i++) {
        int k = 0;
        if (dgxt_text_of(m, dgxt_list_item(list, i), &t) != DGXT_OK) c = dgxt_fail_nomem(out);
        else {
            while (k < 4 && (strlen(names[k]) != t.len || memcmp(names[k], t.bytes, t.len)))
                k++;
            if (k < 4) *ops |= bits[k];
            else {
                /* TCL LOOKUP INDEX operation and the word */
                dgxt_value_t detail[2] = {dgxt_value_ctext("operation", 9), dgxt_list_item(list, i)}, d;
                c                      = dgxt_fail(x, out, "bad operation \"", t.bytes, t.len, must);
                if (dgxt_list_new(m, detail, 2, &d) != DGXT_OK) {
                    dgxt_drop(m, *out);
                    c = dgxt_fail_nomem(out);
                } else {
                    dgxt_error_code_value(x, out, DGXT_EC_LOOKUP_INDEX, d);
                    dgxt_drop(m, d);
                }
            }
        }
    }
    dgxt_drop(m, list);
    if (!c && (*ops & DGXT_TRACE_READ)) c = fail_text(x, out, "read traces are not supported");
    return c;
}

/*
 * The global variable a trace names, *g, found as a script finds it in the
 * frame on top: a global variable, a local that global or upvar made stand
 * for one, or ::name. One that is none is made when make is set, else *g is
 * NULL. A local, or a field, is an error.
 */
static COLD int32_t trace_var(dgxt_ctx_t *x, dgxt_value_t name, bool make, dgxt_var_t **g, dgxt_value_t *out)
{
    dgxt_text_t t;
    ref_t       r = {0};
    *g            = NULL;
    if (dgxt_text_of(mem_of(x), name, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    const char *s      = t.bytes;
    size_t      len    = t.len;
    bool        global = len >= 2 && s[0] == ':' && s[1] == ':';
    if (field_at(s, len)) return dgxt_fail(x, out, "can't trace \"", t.bytes, t.len, "\": traces of fields are not supported");
    strip_global(&s, &len);
    if (has_namespace(s, len)) return fail_text(x, out, "namespaces are not supported");
    dgxt_value_t *h = frame_at(x, var_frame(x, x->frame));
    if (!global && f_kind(h) == DGXT_FRAME_PROC) {
        dgxt_value_t *cell = local_by_name(x, h, s, len, false);
        if (cell) ref_of_cell(cell, &r);
    } else {
        dgxt_var_t *v = make ? var_make(x->tcl, s, len) : var_find(x->tcl, s, len);
        if (!v) return make ? dgxt_fail_nomem(out) : DGX_TCL_OK;
        ref_follow(&v->value, v, &r);
    }
    if (r.field) return dgxt_fail(x, out, "can't trace \"", t.bytes, t.len, "\": traces of fields are not supported");
    if (!r.global) return dgxt_fail(x, out, "can't trace \"", t.bytes, t.len, "\": traces of local variables are not supported");
    *g = r.global;
    return DGX_TCL_OK;
}

/* trace info variable: {ops command} of each trace of g, the newest first, the operations in the order Tcl gives them */
static COLD int32_t trace_info(dgxt_ctx_t *x, dgxt_var_t *g, dgxt_value_t *out)
{
    static const char *const names[] = {"array", "read", "write", "unset"};
    static const uint8_t     bits[]  = {DGXT_TRACE_ARRAY, DGXT_TRACE_READ, DGXT_TRACE_WRITE, DGXT_TRACE_UNSET};
    dgxt_mem_t  *m  = mem_of(x);
    tvar_t     **at = g ? tvar_at(x->tcl, g) : NULL;
    dgxt_error_t err = {0};
    *out             = dgxt_value_empty();
    for (trace_t *t = at ? (*at)->traces : NULL; t; t = t->next) {
        dgxt_value_t ops[4], pair[2], one;
        uint32_t     n = 0;
        for (int i = 0; i < 4; i++)
            if (t->ops & bits[i]) ops[n++] = dgxt_value_ctext(names[i], (uint32_t)strlen(names[i]));
        pair[1]          = t->cmd;
        dgxt_status_t st = dgxt_list_new(m, ops, n, &pair[0]);
        if (st == DGXT_OK) {
            st = dgxt_list_new(m, pair, 2, &one);
            dgxt_drop(m, pair[0]);
        }
        if (st == DGXT_OK) {
            st = dgxt_list_append(m, out, one, &err);
            dgxt_drop(m, one);
        }
        if (st != DGXT_OK) {
            dgxt_drop(m, *out);
            return dgxt_fail_nomem(out);
        }
    }
    return DGX_TCL_OK;
}

/*
 * trace option ?arg ...?, of variables only: trace add variable name opList
 * command, trace remove variable name opList command, trace info variable
 * name, with the errors of Tcl 8.6. A trace of a command, and the old
 * forms variable, vdelete and vinfo, are errors.
 */
COLD int32_t dgxt_core_trace(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    static const char *const options[] = {"add", "info", "remove", "variable", "vdelete", "vinfo"};
    static const char *const types[]   = {"execution", "command", "variable"};
    enum { T_ADD, T_INFO, T_REMOVE, T_VARIABLE, T_VDELETE, T_VINFO };
    dgx_tcl_t  *tcl = x->tcl;
    dgxt_mem_t *m   = mem_of(x);
    dgxt_var_t *g;
    uint8_t     ops = 0;
    int         option, type;
    int32_t     c;
    *out = dgxt_value_empty();
    if ((c = trace_lookup(x, w[0], options, 6, "\": must be add, info, remove, variable, vdelete, or vinfo", &option, out))) return c;
    if (option == T_VARIABLE) return fail_text(x, out, "trace variable is not supported: trace add variable is");
    if (option == T_VDELETE) return fail_text(x, out, "trace vdelete is not supported: trace remove variable is");
    if (option == T_VINFO) return fail_text(x, out, "trace vinfo is not supported: trace info variable is");
    if (n < 2) return dgxt_wrong_args(x, out, option == T_ADD ? "trace add type ?arg ...?" : option == T_INFO ? "trace info type name" : "trace remove type ?arg ...?");
    if ((c = trace_lookup(x, w[1], types, 3, "\": must be execution, command, or variable", &type, out))) return c;
    if (type != 2) return fail_text(x, out, "traces of commands are not supported");
    if (option == T_INFO) {
        if (n != 3) return dgxt_wrong_args(x, out, "trace info variable name");
        return (c = trace_var(x, w[2], false, &g, out)) ? c : trace_info(x, g, out);
    }
    if (n != 5) return dgxt_wrong_args(x, out, option == T_ADD ? "trace add variable name opList command" : "trace remove variable name opList command");
    if ((c = trace_ops_of(x, w[3], &ops, out)) || (c = trace_var(x, w[2], option == T_ADD, &g, out))) return c;
    tvar_t **at = g ? tvar_at(tcl, g) : NULL;
    if (option == T_ADD) {
        tvar_t  *tv = at ? *at : dgxt_alloc(m, sizeof *tv);
        trace_t *t  = tv ? dgxt_alloc(m, sizeof *t) : NULL;
        if (!t) {
            if (tv && !at) dgxt_free(m, tv, sizeof *tv);
            return dgxt_fail_nomem(out);
        }
        if (!at) {
            *tv         = (tvar_t){.next = tcl->traces, .var = g, .traces = NULL};
            tcl->traces = tv;
        }
        *t = (trace_t){.next = tv->traces, .cmd = dgxt_ref(w[4]), .id = __atomic_add_fetch(&trace_ids, 1, __ATOMIC_RELAXED), .ops = ops};
        tv->traces     = t;
        g->flags      |= DGXT_VAR_TRACED;
        tcl->trace_ops = &trace_ops;
        return DGX_TCL_OK;
    }
    /* remove: the first trace of the same operations and the same command, newest first */
    dgxt_text_t a, b;
    if (!at) return DGX_TCL_OK;
    if (dgxt_text_of(m, w[4], &a) != DGXT_OK) return dgxt_fail_nomem(out);
    for (trace_t **p = &(*at)->traces; *p; p = &(*p)->next) {
        if ((*p)->ops != ops) continue;
        if (dgxt_text_of(m, (*p)->cmd, &b) != DGXT_OK) return dgxt_fail_nomem(out);
        if (a.len != b.len || memcmp(a.bytes, b.bytes, a.len)) continue;
        trace_t *t = *p;
        *p         = t->next;
        t->next    = NULL;
        traces_free(m, t);
        break;
    }
    if (!(*at)->traces) {
        tvar_t *tv = *at;
        *at        = tv->next;
        dgxt_free(m, tv, sizeof *tv);
        g->flags &= (uint8_t)~DGXT_VAR_TRACED;
    }
    return DGX_TCL_OK;
}

/* ---- Contexts ----------------------------------------------------------- */

/*
 * The module of a list run as one command: one script, [PUSH_EMPTY,
 * INVOKE_DYN_X, DONE]. The context begins after the push, with the list
 * where the push would have left its value, so the code is one that the
 * check of a module accepts, and a second reference to the list under it,
 * which the chain of calls of an error quotes (runner_list()). It is made
 * here, as the compiler would make it, and lies in flash. Its second block
 * is a copy of the code as a body that finds its variables by their names,
 * RUNNER_BODY: the frame of the list uplevel runs as one command. A copy,
 * as two blocks of a module never share their code.
 */
static const struct
{
    dgxt_header_t head;
    uint32_t      consts[1];
    dgxt_block_t  blocks[2];
    dgxt_bdebug_t debug[2];
    dgxt_ustr_t   file; /* "" */
    char          file_text[4];
    uint8_t       code[4];
    uint8_t       body[4];
} runner_image = {
    .head      = {.magic    = {'D', 'G', 'X', 'T'}, /* DGXT_MAGIC */
                  .version  = DGXT_VERSION,
                  .nscripts = 1,
                  .size     = sizeof runner_image,
                  .consts   = offsetof(__typeof__(runner_image), consts),
                  .nconsts  = 1,
                  .blocks   = offsetof(__typeof__(runner_image), blocks),
                  .nblocks  = 2,
                  .debug    = offsetof(__typeof__(runner_image), debug)},
    .consts    = {offsetof(__typeof__(runner_image), file) | DGXT_CONST_STR},
    .blocks    = {{.code   = offsetof(__typeof__(runner_image), code),
                   .size   = 3,
                   .stack  = 2,
                   .file   = 0,
                   .name   = DGXT_NONE16,
                   .parent = DGXT_NONE16,
                   .kind   = DGXT_BLOCK_SCRIPT},
                  {.code   = offsetof(__typeof__(runner_image), body),
                   .size   = 3,
                   .stack  = 1,
                   .file   = 0,
                   .name   = DGXT_NONE16,
                   .parent = DGXT_NONE16,
                   .kind   = DGXT_BLOCK_BODY,
                   .flags  = DGXT_BLOCK_NAMED}},
    .debug     = {{.source = DGXT_NONE16}, {.source = DGXT_NONE16}},
    .file      = {.len = 0, .num = 1 + DGXT_NUM_NONE},
    .file_text = "",
    .code      = {DGXT_I_PUSH_EMPTY, DGXT_I_INVOKE_DYN_X, DGXT_I_DONE},
    .body      = {DGXT_I_PUSH_EMPTY, DGXT_I_INVOKE_DYN_X, DGXT_I_DONE},
};

const dgxt_module_t dgxt_list_runner = {
    .unit = {.base   = (const uint8_t *)&runner_image,
             .size   = sizeof runner_image,
             .head   = &runner_image.head,
             .consts = runner_image.consts,
             .blocks = runner_image.blocks,
             .debug  = runner_image.debug},
};

/* a context that runs blocks first .. end - 1 of mod, ready to begin with the first, or ended when there is none */
DGXT_STEP static dgxt_ctx_t *ctx_alloc(dgx_tcl_t *tcl, const dgxt_module_t *mod, uint32_t first, uint32_t end, uint32_t ncells)
{
    if (ncells > DGX_TCL_STACK_MAX) return NULL;
    dgxt_ctx_t *x = dgxt_alloc(tcl->config.memory, sizeof *x + (size_t)ncells * sizeof(dgxt_value_t));
    if (!x) return NULL;
    /* the rest zero, the values none, by stores of words: memset() of a pointer of no known alignment writes bytes */
    _Static_assert(DGXT_NONE == 0, "a value of no kind is zero");
    *x = (dgxt_ctx_t){.tcl    = tcl,
                      .mod    = (dgxt_module_t *)mod, /* the runner has no names, whose links are all a module has to write */
                      .script = (uint16_t)first,
                      .end    = (uint16_t)end,
                      .ncells = ncells,
                      .state  = DGXT_CTX_READY,
                      .eline  = 1};
    /* the runner, a module of no kind made, is never written */
    if (mod->made) dgxt_hold(x->mod);
    if (first >= end) ctx_end(x, DGX_TCL_OK, dgxt_value_empty());
    else script_start(x);
    return x;
}

dgxt_ctx_t *dgxt_ctx_new(dgx_tcl_t *tcl, dgxt_module_t *mod, uint32_t ncells)
{
    return ctx_alloc(tcl, mod, 0, mod->unit.head->nscripts, ncells);
}

DGXT_STEP dgxt_ctx_t *dgxt_ctx_new_script(dgx_tcl_t *tcl, dgxt_value_t script, uint32_t ncells)
{
    if (script.kind == DGXT_CODE) return ctx_alloc(tcl, script.mod, script.aux16, script.aux16 + 1u, ncells);
    dgxt_ctx_t *x = ctx_alloc(tcl, &dgxt_list_runner, 0, 1, ncells);
    /* the list kept for the chain of calls, and in place of the value of the first instruction, which is passed, unless the stack is too small */
    if (x && x->state == DGXT_CTX_READY) {
        dgxt_value_t *c = &x->cells[x->sp];
        c[0] = c[1] = dgxt_ref(dgxt_ref(script));
        x->sp += 2;
        x->cells[x->frame + 1].aux16 = 1;
    }
    return x;
}

void dgxt_ctx_add(dgx_tcl_t *tcl, dgxt_ctx_t *x)
{
    dgxt_ctx_t **last = &tcl->contexts;
    while (*last)
        last = &(*last)->next;
    x->next = NULL;
    *last   = x;
}

/* a context lets go of all it holds: its frames, a command in C that waits told, the values of its stack and those it keeps */
static inline __attribute__((always_inline)) void ctx_let_go(dgxt_ctx_t *x)
{
    dgxt_mem_t *m = mem_of(x);
    if (x->state != DGXT_CTX_DONE) {
        while (f_kind(frame_at(x, x->frame)) != DGXT_FRAME_SCRIPT) {
            if (f_kind(frame_at(x, x->frame)) == DGXT_FRAME_NATIVE) native_cancel(x);
            frame_pop(x);
        }
        drop_cells(x, 0, x->sp);
    }
    if (x->tcl->after == x) x->tcl->after = NULL;
    /* writes of variables with traces that never ran them */
    if (x->tcl->trace_fire) x->tcl->trace_ops->drop(x);
    /* the values it holds, which most contexts end without */
    static const uint16_t held[] = {offsetof(dgxt_ctx_t, result),      offsetof(dgxt_ctx_t, opt_info), offsetof(dgxt_ctx_t, edetail),
                                    offsetof(dgxt_ctx_t, opt_edetail), offsetof(dgxt_ctx_t, ropts),    offsetof(dgxt_ctx_t, einfo),
                                    offsetof(dgxt_ctx_t, opt_ropts),   offsetof(dgxt_ctx_t, bresult)};
    _Static_assert(sizeof(dgxt_ctx_t) <= UINT16_MAX, "the offsets of the values a context holds fit");
    for (size_t i = 0; i < sizeof held / sizeof held[0]; i++) {
        const dgxt_value_t *v = (const dgxt_value_t *)(const void *)((const char *)x + held[i]);
        if (DGXT_COUNTED(v->kind)) dgxt_drop(m, *v);
    }
}

DGXT_STEP void dgxt_ctx_free(dgxt_ctx_t *x)
{
    ctx_let_go(x);
    dgx_tcl_t     *tcl = x->tcl;
    dgxt_module_t *md = x->mod, *err = x->eheld ? x->err_mod : NULL;
    dgxt_free(mem_of(x), x, sizeof *x + (size_t)x->ncells * sizeof(dgxt_value_t));
    if (md->made) dgxt_release(tcl, md);
    if (err) dgxt_release(tcl, err);
}

void dgxt_ctx_clear(dgxt_ctx_t *x)
{
    ctx_let_go(x);
    dgxt_module_t *err = x->eheld ? x->err_mod : NULL;
    *x                 = (dgxt_ctx_t){.next   = x->next,
                                      .tcl    = x->tcl,
                                      .mod    = (dgxt_module_t *)&dgxt_list_runner,
                                      .ncells = x->ncells,
                                      .state  = DGXT_CTX_DONE,
                                      .origin = DGXT_ORIGIN_LIGHT,
                                      .eline  = 1};
    if (err) dgxt_release(x->tcl, err);
}

DGXT_HOT void dgxt_light_rest(dgxt_ctx_t *x)
{
    /*
     * the procedure at the bottom paused with numbers alone in its locals, and nothing on its stack: its records go, and
     * the copies of its parameters a call by tailcall kept, if it was one of DGXT_PROC_KEEP
     */
    dgxt_value_t *h = frame_at(x, x->frame);
    free_late(mem_of(x), h);
    drop_cells(x, DGXT_FRAME_CELLS, x->frame);
    x->sp    = 0;
    x->state = DGXT_CTX_DONE;
    x->light = NULL;
    x->owner = NULL;
    if (x->lingers) dgxt_ctx_lingering_go(x);
}

void dgxt_ctx_lingering_go(dgxt_ctx_t *x)
{
    dgxt_mem_t   *m        = mem_of(x);
    dgxt_value_t *values[] = {&x->opt_info, &x->opt_edetail, &x->opt_ropts, &x->ropts, &x->einfo, &x->edetail};
    for (size_t i = 0; i < sizeof values / sizeof *values; i++) {
        dgxt_drop(m, *values[i]);
        *values[i] = dgxt_value_none();
    }
    x->lingers = false;
}

bool dgxt_light_spent(dgxt_ctx_t *x, uint32_t steps)
{
    dgxt_value_t msg;
    /* the procedure ended, and the runner was to take its result, the only value on its stack, with DONE, which is no step */
    if (f_kind(frame_at(x, x->frame)) == DGXT_FRAME_SCRIPT) {
        x->result = x->cells[--x->sp];
        x->sp     = 0;
        x->state  = DGXT_CTX_DONE;
        x->code   = DGX_TCL_OK;
        return false;
    }
    dgxt_failf(x, &msg,
               x->light->state == DGXT_LIGHT_SYNC ? "the procedure called from C ran out of its %u steps before it ended"
                                                  : "the light context ran out of its %u steps before it paused",
               (unsigned)steps);
    fresh_exception(x);
    set_code(x, DGXT_EC_NONE);
    /* the chain of calls of the place it stopped at, as an error there would have it, but that nothing catches it */
    bool top = true, placed = false;
    for (; f_kind(frame_at(x, x->frame)) != DGXT_FRAME_SCRIPT; top = false) {
        dgxt_value_t *h = frame_at(x, x->frame);
        if (f_kind(h) == DGXT_FRAME_NATIVE) native_cancel(x);
        else {
            /* the instruction it was to run next, or below the top the call it goes on after */
            uint32_t addr = top ? f_pc(h) : f_pc(h) - 1u;
            if (!placed) error_at(x, addr);
            placed = true;
            log_at(x, h, addr, msg);
            if (f_kind(h) == DGXT_FRAME_PROC) {
                log_proc(x, h, msg);
                if (f_how(h) == HOW_TAILCALL) log_tail_words(x, h, msg);
            }
        }
        frame_pop(x);
    }
    /* only commands in C were above the runner: the error is at the procedure, as nothing called it */
    if (!placed) error_at(x, LIGHT_RUNNER_PC - 1u);
    ctx_end(x, DGX_TCL_ERROR, msg);
    return true;
}

bool dgxt_ctx_place(const dgxt_ctx_t *x, dgxt_text_t *file, uint32_t *line)
{
    const dgxt_ustr_t *s;
    if (!place_of(x, &s, line)) return false;
    file->bytes = dgxt_ustr_bytes(s);
    file->len   = s->len;
    return true;
}

/* ---- The interpreter ---------------------------------------------------- */

/* the lives of the interpreters set up so far, of any task, which number them for their units */
static uint32_t lives;

dgx_tcl_status_t dgx_tcl_init(dgx_tcl_t *tcl, const dgx_tcl_config_t *config)
{
    memset(tcl, 0, sizeof *tcl);
    tcl->config = *config;
    /* never 0, that of a unit never loaded */
    /* the low 24 bits, which are not 0 either, mark the vectors of this life: vector_word() */
    while (!((tcl->life = __atomic_add_fetch(&lives, 1u, __ATOMIC_RELAXED)) << 8))
        ;
#if DGXT_COMPILER
    tcl->compiler = &dgxt_compiler;
    tcl->nolines  = DGXT_RELEASE;
#endif
    first_rest(tcl);
    if (!tcl->config.stack_cells) tcl->config.stack_cells = 256;
    /* the working stack of light contexts and of calls from C, and the most of them one inside another */
    if (!tcl->config.light_cells) tcl->config.light_cells = 64;
    if (!tcl->config.light_depth) tcl->config.light_depth = 4;
    /*
     * Seeded from the clock of the program. A chip starts its program at
     * nearly the same moment each time, so the seeds differ little; numbers
     * that must differ need srand() with a value from a source of the
     * hardware. Without a clock, or at 0, the numbers are the same each time.
     */
    uint64_t us = tcl->config.uptime_us ? (uint64_t)tcl->config.uptime_us() : 0;
    rand_seed(tcl, (uint32_t)us ^ (uint32_t)(us >> 32));
    /* the sets of commands in C the build adds, those whose commands its scripts call (dgx_tcl_build.h) */
    for (uint32_t i = 0; i < dgxt_build.count; i++) {
        const dgxt_build_set_t *set = &dgxt_build.sets[i];
        if ((set->init ? set->init(tcl) : dgx_tcl_add_commands(tcl, set->commands, NULL)) != DGX_TCL_OK) {
            dgx_tcl_deinit(tcl);
            return DGX_TCL_ERROR;
        }
    }
    return DGX_TCL_OK;
}

/* the cells of the strings PUSH_HEAP pushes: one for each constant, and one when there is none */
static size_t heap_size(const dgxt_unit_t *u)
{
    return (u->head->nconsts ? u->head->nconsts : 1u) * sizeof(dgxt_value_t);
}

/* a module loaded, or half loaded: its links, the commands in C it calls, the strings it keeps, its bytes when they are its own, its record */
static void module_free(dgxt_mem_t *m, dgxt_module_t *md)
{
    dgxt_unit_links_free(m, &md->unit);
    if (md->natives) dgxt_free(m, md->natives, md->nnatives * sizeof *md->natives);
    if (md->heap) {
        for (uint32_t i = 0; i < md->unit.head->nconsts; i++)
            dgxt_drop(m, md->heap[i]);
        dgxt_free(m, md->heap, heap_size(&md->unit));
    }
    if (md->bytes) dgxt_free(m, md->bytes, md->unit.size);
    dgxt_free(m, md, sizeof *md);
}

/* whether a pointer points into the bytes of a module */
static bool within(const dgxt_module_t *md, const void *p)
{
    return (const uint8_t *)p >= md->unit.base && (const uint8_t *)p < md->unit.base + md->unit.size;
}

/* the module a pointer points into, of those compiled while the scripts run; NULL for another */
static dgxt_module_t *module_holding(dgx_tcl_t *tcl, const void *p)
{
    for (dgxt_module_t *md = tcl->modules; md; md = md->next)
        if (md->made && within(md, p)) return md;
    return NULL;
}

void dgxt_module_drop(dgx_tcl_t *tcl, dgxt_module_t *md)
{
    dgxt_module_t **at = &tcl->modules;
    while (*at != md)
        at = &(*at)->next;
    *at = md->next;
    if (tcl->made_mod == md) {
        dgxt_drop(tcl->config.memory, tcl->made_text);
        tcl->made_text = dgxt_value_none();
        tcl->made_mod  = NULL;
    }
    /* the places of errors the contexts keep that lie in it are known no more, those of the working contexts of light ones too */
    for (int list = 0; list < 2; list++)
        for (dgxt_ctx_t *x = list ? tcl->works : tcl->contexts; x; x = x->next) {
            if (x->err_mod == md && !x->eheld) x->err_mod = NULL;
            if (x->err_file && within(md, x->err_file)) x->err_file = NULL;
            if (x->opt_file && within(md, x->opt_file)) x->opt_file = NULL;
        }
    module_free(tcl->config.memory, md);
}

/* whether a context that has not ended runs code of a module, or has a value on its stack that points into it */
static bool ctx_uses(const dgxt_ctx_t *x, const dgxt_module_t *md)
{
    if (x->state == DGXT_CTX_DONE) return false;
    for (uint32_t f = x->frame;; f = f_prev(frame_at((dgxt_ctx_t *)x, f))) {
        const dgxt_value_t *h = frame_at((dgxt_ctx_t *)x, f);
        if (f_kind(h) != DGXT_FRAME_NATIVE && f_mod(h) == md) return true;
        if (f_kind(h) == DGXT_FRAME_SCRIPT) break;
    }
    for (uint32_t i = 0; i < x->sp; i++)
        if ((x->cells[i].kind == DGXT_USTR || x->cells[i].kind == DGXT_ULIST) && within(md, x->cells[i].obj)) return true;
    return false;
}

bool dgxt_module_in_use(dgx_tcl_t *tcl, const dgxt_module_t *md)
{
    /* only the code of a procedure runs in a frame no hold counts, and leaves the name of its file on a stack, the place of an error caught */
    if (!md->unit.head->nprocs) return false;
    for (const dgxt_ctx_t *x = tcl->contexts; x; x = x->next)
        if (ctx_uses(x, md)) return true;
    /* the working contexts of light ones, ended while none runs on them */
    for (const dgxt_ctx_t *x = tcl->works; x; x = x->next)
        if (ctx_uses(x, md)) return true;
    return false;
}

void dgxt_release(dgx_tcl_t *tcl, dgxt_module_t *md)
{
    if (md->holds) md->holds--;
    if (!md->holds && !md->runs && md->transient && tcl->compiler) tcl->compiler->done(tcl, md);
}

bool dgxt_module_heap(dgxt_mem_t *m, dgxt_module_t *md)
{
    const dgxt_unit_t *u = &md->unit;
    md->heap             = dgxt_alloc(m, heap_size(u));
    if (!md->heap) return false;
    for (uint32_t i = 0; i < u->head->nconsts; i++)
        md->heap[i] = dgxt_value_none();
    for (uint32_t i = 0; i < u->head->nconsts; i++) {
        dgxt_const_kind_t kind = dgxt_unit_const_kind(u, i);
        if (kind != DGXT_CONST_STR && kind != DGXT_CONST_LIST) continue;
        /* a list as its text, which is read as a list where one is wanted, as any string is */
        const dgxt_ustr_t *t = kind == DGXT_CONST_STR ? dgxt_unit_str(u, i) : dgxt_ulist_text(dgxt_unit_list(u, i));
        if (dgxt_str_new(m, dgxt_ustr_bytes(t), t->len, &md->heap[i]) != DGXT_OK) return false;
        if (md->heap[i].kind == DGXT_STR) {
            md->heap[i].str->num = t->num;
            md->heap[i].str->i   = t->i;
        }
    }
    return true;
}

static void var_done(dgxt_mem_t *m, dgxt_entry_t *e)
{
    dgxt_value_t v = ((dgxt_var_t *)e)->value;
    if (v.kind == DGXT_ALIAS && (v.aux8 & DGXT_LINK_OWNED)) late_free(m, late_of(v.link));
    if (v.kind == DGXT_CVAR) dgxt_free(m, v.obj, sizeof(dgxt_clink_t));
    dgxt_drop(m, v);
}

DGXT_RARE void dgx_tcl_deinit(dgx_tcl_t *tcl)
{
    dgxt_mem_t *m = tcl->config.memory;
    uint32_t    nheld;
    if (dgxt_refused_running(tcl, "dgx_tcl_deinit()")) return;
    /* what dgx_tcl_step_wait() wakes its task with */
    if (tcl->waker) tcl->waker->free(tcl->waker);
    tcl->waker = NULL;
    /* the messages of the ring no method took, for objects about to go */
    if (dgxt_build.calls) dgxt_build.calls->drop(tcl);
    /* every object stays until all else has gone, for them to go the last made first */
    dgxt_object_t **held = dgxt_objects_hold(tcl, &nheld);
    /* the consoles left let go of their texts and of the scripts of their commands, which have ended unless they are in the list */
    while (tcl->consoles) {
        dgx_tcl_console_t *con = tcl->consoles;
        dgxt_ctx_t        *x   = con->running;
        tcl->consoles          = con->next;
        for (dgxt_ctx_t *c = tcl->contexts; c && x; c = c->next)
            if (c == x) x = NULL;
        if (x) dgxt_ctx_free(x);
        if (con->text) dgxt_free(m, con->text, con->cap);
        con->text    = NULL;
        con->len     = 0;
        con->cap     = 0;
        con->running = NULL;
        con->tcl     = NULL;
    }
    while (tcl->contexts) {
        dgxt_ctx_t *x = tcl->contexts;
        tcl->contexts = x->next;
        dgxt_ctx_free(x);
    }
    /* the working contexts of light ones, which run none now */
    while (tcl->works) {
        dgxt_ctx_t *x = tcl->works;
        tcl->works    = x->next;
        dgxt_ctx_free(x);
    }
    if (tcl->trace_ops) tcl->trace_ops->free(tcl);
    dgxt_timers_free(tcl);
    dgxt_keeps_free(tcl);
    if (tcl->kept) tcl->kept->drop(tcl, NULL);
    dgxt_drop(m, tcl->held);
    dgxt_drop(m, tcl->made_text);
    tcl->held      = dgxt_value_none();
    tcl->made_text = dgxt_value_none();
    tcl->made_mod  = NULL;
    table_free(m, &tcl->vars, &tcl->vars_size, &tcl->nvars, sizeof(dgxt_var_t), var_done);
    table_free(m, &tcl->cmds, &tcl->cmds_size, &tcl->ncmds, sizeof(dgxt_command_t), NULL);
    while (tcl->sets) {
        dgxt_set_t *set = tcl->sets;
        tcl->sets       = set->next;
        if (set->order) dgxt_free(m, set->order, set->count * sizeof *set->order);
        dgxt_free(m, set, sizeof *set);
    }
    while (tcl->modules) {
        dgxt_module_t *md = tcl->modules;
        tcl->modules      = md->next;
        module_free(m, md);
    }
    if (tcl->by_number) dgxt_free(m, tcl->by_number, tcl->by_cap * sizeof *tcl->by_number);
    tcl->by_number = NULL;
    tcl->by_cap = tcl->numbered = 0;
    /* the values are gone: what is left is held from the start of the end, by names, or by values the program kept */
    dgxt_objects_free(tcl, held, nheld);
}

/* the digits of a signature, in hex */
static void hex8(uint32_t v, char out[9])
{
    for (int i = 7; i >= 0; i--, v >>= 4)
        out[i] = "0123456789abcdef"[v & 15];
    out[8] = 0;
}

/* writes the texts of parts into text, of cap bytes, as far as they go */
static COLD const char *join_parts(char *text, size_t cap, const char *const *parts, size_t nparts)
{
    size_t n = 0;
    for (size_t k = 0; k < nparts; k++)
        for (const char *q = parts[k]; *q && n + 1 < cap; q++)
            text[n++] = *q;
    text[n] = 0;
    return text;
}

/*
 * A core command the module calls that the build leaves out (dgx_tcl_build.h):
 * NULL, or the reason the module is refused; *heap tells whether its code
 * has PUSH_HEAP, whose strings it then keeps. The module is checked, so its
 * code decodes from the start of each block to its end.
 */
static COLD const char *core_left_out(const dgxt_unit_t *u, char *text, size_t cap, bool *heap)
{
    dgxt_insn_t in;
    *heap = false;
    for (uint32_t bi = 0; bi < u->head->nblocks; bi++) {
        const uint8_t *code = dgxt_unit_code(u, bi);
        uint32_t       size = u->blocks[bi].size;
        for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len) {
            *heap = *heap || in.op == DGXT_I_PUSH_HEAP;
            uint32_t core = dgxt_op_core(in.op, in.a);
            if (core == DGXT_CORE_COUNT || dgxt_core_fns[core]) continue;
            const char *parts[] = {"module refused: it calls the command \"", dgxt_core[core].name, "\", which this firmware leaves out"};
            return join_parts(text, cap, parts, sizeof parts / sizeof parts[0]);
        }
    }
    return NULL;
}

/* the subcommand of a class a name of a module with the kind method names, "label configure": false when there is none */
static bool method_find(dgx_tcl_t *tcl, const char *name, size_t len, dgxt_native_t *f)
{
    const char            *space = memchr(name, ' ', len);
    const dgx_tcl_class_t *cls   = dgxt_class_find(tcl, name, space ? (size_t)(space - name) : len, &f->ctx);
    /* the constructor of a class of objects, named by the class alone */
    if (!space) {
        f->desc = cls ? cls->ctor : NULL;
        return f->desc != NULL;
    }
    for (uint32_t i = 0; cls && i < cls->count; i++)
        if (!text_order(space + 1, len - (size_t)(space + 1 - name), cls->subs[i].sub)) {
            f->desc = &cls->subs[i];
            return true;
        }
    return false;
}

/* the old description of signature sig a command of a name had, or a member of a class: false when no set has it */
static COLD bool old_find(const dgx_tcl_t *tcl, const char *name, size_t len, uint32_t sig, dgxt_native_t *f)
{
    const char *space = memchr(name, ' ', len);
    size_t      n     = space ? (size_t)(space - name) : len;
    for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
        for (const dgx_tcl_command_t *d = s->old; d && d->name; d++) {
            if (d->sig != sig || text_order(name, n, d->name) || !d->sub != !space) continue;
            if (space && text_order(space + 1, len - n - 1, d->sub)) continue;
            *f = (dgxt_native_t){d, s->ctx};
            return true;
        }
    return false;
}

/*
 * Links the commands in C a module calls, by their names with signatures:
 * each must be added, with the description the module was compiled with,
 * or with that one among its old ones, as its words are laid out by it.
 * NULL, or the reason it is not so.
 */
static COLD const char *link_commands(dgx_tcl_t *tcl, dgxt_module_t *md, char *text, size_t cap)
{
    const dgxt_unit_t *u = &md->unit;
    for (uint32_t i = 0, j = 0; i < u->head->nnames; i++) {
        bool method = u->names[i].kind == DGXT_NAME_METHOD;
        if (!method && (u->names[i].kind != DGXT_NAME_COMMAND || !u->names[i].sig)) continue;
        const dgxt_ustr_t *s     = dgxt_unit_str(u, u->names[i].name);
        dgxt_native_t     *f     = &md->natives[j++];
        bool               found = method ? method_find(tcl, dgxt_ustr_bytes(s), s->len, f) : c_find(tcl, dgxt_ustr_bytes(s), s->len, f);
        md->unit.links[i]        = f;
        if (found && f->desc->sig == u->names[i].sig) continue;
        if (found && old_find(tcl, dgxt_ustr_bytes(s), s->len, u->names[i].sig, f)) continue;
        if (!found) f = NULL;
        char        has[9], want[9];
        const char *parts[] = {"module refused: ",
                               f ? "it was compiled against a different description of" : "it calls",
                               method ? " the subcommand of a class \"" : " the command \"",
                               dgxt_ustr_bytes(s),
                               f ? "\" (signature " : "\", which is not added (signature ",
                               want,
                               f ? ", the command has " : ")",
                               f ? has : "",
                               f ? ")" : ""};
        hex8(f ? f->desc->sig : 0, has);
        hex8(u->names[i].sig, want);
        return join_parts(text, cap, parts, sizeof parts / sizeof parts[0]);
    }
    return NULL;
}

/* whether a module has classes with variables in the owner, or reads fields of an owner: what PARAM and FIELD need */
static bool uses_owner(const dgxt_unit_t *u)
{
    bool fields = false;
    for (uint32_t i = 0; i < u->head->nnames && !fields; i++)
        fields = u->names[i].kind == DGXT_NAME_FIELD;
    for (uint32_t i = 0; i < u->head->nclasses && !fields; i++)
        fields = u->classes[i].nparams && !(u->classes[i].flags & DGXT_CLASS_OBJECTS);
    return fields;
}

/*
 * dgxt_owner_ops_t::check: the classes of a module against the owner of
 * the sets added: the variables of each fit in those it holds, and each
 * field the code reads is one it reads under that number. NULL, or the
 * reason it is not so.
 */
static COLD const char *check_owner(const dgx_tcl_t *tcl, const dgxt_unit_t *u, char *text, size_t cap)
{
    const dgx_tcl_owner_t *o = tcl->owner;
    char                   has[DGXT_NUM_TEXT_MAX], want[DGXT_NUM_TEXT_MAX], num[DGXT_NUM_TEXT_MAX];
    if (!dgxt_unit_params_ok(u)) {
        static const char *const parts[] = {"module refused: an instruction names a variable its class has not, or a field of another number"};
        return join_parts(text, cap, parts, 1);
    }
    for (uint32_t i = 0; i < u->head->nclasses; i++) {
        const dgxt_class_t *k = &u->classes[i];
        if (!k->nparams || (k->flags & DGXT_CLASS_OBJECTS) || (o && k->nparams <= o->nparams)) continue;
        dgxt_num_int_text((int32_t)k->nparams, want);
        dgxt_num_int_text(o ? (int32_t)o->nparams : 0, has);
        if (k->name == DGXT_NONE16) dgxt_num_int_text((int32_t)i, num);
        const char *parts[] = {"module refused: class \"",
                               k->name == DGXT_NONE16 ? num : dgxt_ustr_bytes(dgxt_unit_str(u, k->name)),
                               o ? "\" has " : "\" has variables in the owner, and no set added has an owner",
                               o ? want : "",
                               o ? " variables in the owner, and the owner holds " : "",
                               o ? has : ""};
        return join_parts(text, cap, parts, sizeof parts / sizeof parts[0]);
    }
    for (uint32_t i = 0; i < u->head->nnames; i++) {
        if (u->names[i].kind != DGXT_NAME_FIELD) continue;
        const char *name = dgxt_ustr_bytes(dgxt_unit_str(u, u->names[i].name));
        uint32_t    k    = u->names[i].sig;
        if (o && k < o->nfields && o->fields[k] && !strcmp(o->fields[k], name)) continue;
        const char *parts[] = {"module refused: it reads the field \"", name,
                               o ? "\" of the owner, which the owner of the sets added does not read under that number"
                                 : "\" of an owner, and no set added has an owner"};
        return join_parts(text, cap, parts, sizeof parts / sizeof parts[0]);
    }
    return NULL;
}

/* dgxt_owner_ops_t::refuse: what is wrong with the description of an owner, NULL for nothing */
static COLD const char *refuse_owner(const dgx_tcl_owner_t *o)
{
    if ((o->nfields && (!o->fields || !o->get)) || (o->nparams && o->params == SIZE_MAX))
        return "the owner has fields with no names or no function to read them, or parameters with no place";
    return NULL;
}

const dgxt_owner_ops_t dgxt_owner_ops = {owner_insn, check_owner, refuse_owner};

/*
 * ---- Classes ----
 *
 * The class of a frame of a method is that of the object whose method it
 * is, the owner of the working context, which the program gave with the
 * class (dgxt_ctx_t::cls): every method runs for the owner, so the class
 * of the working context is that of each of its frames. A method of an
 * object of its own, one day, would keep its object with its frame, and
 * class_slot() would read it there.
 */

/*
 * dgxt_class_ops_t::slot: the procedure place slot of the table of the
 * class of the object leads to, for the code of mod; a class of another
 * module, a place past the table, or one that holds none, is the error.
 * The compiler writes a place only where every class that may run the
 * code has it: a module it made meets the error only after a jump that
 * a command in C made to a method of another class.
 */
static int32_t class_slot(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t slot, uint32_t *proc, dgxt_value_t *out)
{
    const dgxt_class_t *k = x->cmod == mod ? &mod->unit.classes[x->cls] : NULL;
    /* a method of a class of objects runs for the object it took first, local 0 of the frame of the method */
    const dgxt_value_t *h = frame_at(x, var_frame(x, x->frame));
    if (f_kind(h) == DGXT_FRAME_PROC && f_mod(h) == mod && self_block(&mod->unit, &mod->unit.blocks[f_block(h)])) {
        dgxt_value_t v = x->cells[f_locals(h)];
        k              = NULL;
        if (v.kind == DGXT_REF && (v.ref->flags & DGXT_OBJECT_OO) && dgxt_oo_of(v.ref)->cls < mod->unit.head->nclasses)
            k = &mod->unit.classes[dgxt_oo_of(v.ref)->cls];
    }
    uint16_t            p = k && slot < k->nslots ? dgxt_class_slots(&mod->unit, k)[slot] : DGXT_NONE16;
    if (p == DGXT_NONE16)
        return fail_text(x, out,
                         x->cmod ? "the class of the object has no such method" : "no object runs the code: a method calls methods of its object");
    *proc = p;
    return DGX_TCL_OK;
}

/*
 * dgxt_class_ops_t::has: a method whose name has a place is in the table
 * of the class when the name leads to it there, which tells whether it is
 * exported; any other is the method of its own class and of those below
 * it, exported in all of them or in none.
 */
DGXT_STEP static bool class_has(const dgxt_unit_t *u, uint32_t cls, uint32_t proc, bool exported)
{
    uint16_t parent = dgxt_unit_proc(u, proc)->parent;
    if (parent == DGXT_NONE16 || cls >= u->head->nclasses) return false;
    const dgxt_class_t *k = &u->classes[cls];
    if (parent & DGXT_METHOD_SLOT) {
        const uint16_t *slots = dgxt_class_slots(u, k);
        for (uint32_t i = 0; i < k->nslots; i++)
            if (slots[i] == proc) return !exported || dgxt_class_exports(u, k, i);
        return false;
    }
    /* a base has a number below that of its class, which the check of the module holds to */
    for (uint32_t c = cls; c != DGXT_NONE16; c = dgxt_class_base(u, c))
        if (c == DGXT_METHOD_CLASS(parent)) return !exported || (parent & DGXT_METHOD_EXPORT);
    return false;
}

/* dgxt_class_ops_t::tail */
static void *class_tail(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t slot)
{
    uint32_t     proc;
    dgxt_value_t e;
    int32_t      c = class_slot(x, mod, slot, &proc, &e);
    /* a method in C of a place, which the build gives no tailcall, in a module spoiled */
    if (!c && (proc & DGXT_SLOT_C)) c = fail_text(x, &e, "tailcall my: the method is in C, which tailcall does not call");
    if (!c) return DGXT_OWN_LINK(proc);
    x->at = (uint16_t)(f_pc(frame_at(x, x->frame)) - 1u);
    unwind(x, DGX_TCL_ERROR, e, true);
    return NULL;
}

/* dgxt_class_ops_t::method: of a class below a class in C, which a build that keeps such classes has */
static COLD int32_t class_c_method(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t name, uint32_t n, dgxt_value_t *out)
{
    return dgxt_build.cbase ? dgxt_build.cbase->slot(x, mod, name, n, out) : fail_text(x, out, "classes below classes in C are left out");
}

const dgxt_class_ops_t dgxt_class_ops = {class_slot, class_tail, class_has, dgxt_unit_classes_ok, class_c_method};

/* a name of a procedure a module calls, and the procedure of a module loaded before it that it finds */
typedef struct
{
    const char          *text; /* the name, :: before it left out, as dgxt_unit_proc_find() leaves it out */
    size_t               len;
    const dgxt_module_t *md; /* the last module loaded that defines it, NULL while none is found */
    uint32_t             proc;
} proc_want_t;

/* the order of two names, as strcmp() orders them */
static int want_text_order(const char *a, size_t alen, const char *b, size_t blen)
{
    int c = memcmp(a, b, alen < blen ? alen : blen);
    return c ? c : (alen > blen) - (alen < blen);
}

static int want_order(const void *a, const void *b)
{
    const proc_want_t *x = a, *y = b;
    return want_text_order(x->text, x->len, y->text, y->len);
}

/* the first of the names wanted, n of them in order, that is the text; n when none is */
static uint32_t want_place(const proc_want_t *w, uint32_t n, const char *text, size_t len)
{
    uint32_t lo = 0, hi = n;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (want_text_order(w[mid].text, w[mid].len, text, len) < 0) lo = mid + 1;
        else hi = mid;
    }
    return lo < n && !want_text_order(w[lo].text, w[lo].len, text, len) ? lo : n;
}

/*
 * The procedures of other modules a module calls, which it was compiled
 * against (DGXT_NAME_PROC): each must be defined by the last module loaded
 * before it that defines a procedure of the name, with the same signature.
 * NULL, or the reason it is not so. The names, sorted for a while, are
 * found as the procedures of the modules loaded are read once each, the
 * last loaded first, so the time grows with the procedures and the names,
 * not with their product; without memory for that, each name is looked
 * for in turn.
 */
static COLD const char *find_procs(const dgx_tcl_t *tcl, const dgxt_unit_t *u, char *text, size_t cap)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < u->head->nnames; i++)
        n += u->names[i].kind == DGXT_NAME_PROC;
    if (!n) return NULL;
    proc_want_t *w = dgxt_alloc(tcl->config.memory, n * sizeof *w);
    if (w) {
        n = 0;
        for (uint32_t i = 0; i < u->head->nnames; i++) {
            if (u->names[i].kind != DGXT_NAME_PROC) continue;
            const dgxt_ustr_t *s    = dgxt_unit_str(u, u->names[i].name);
            const char        *name = dgxt_ustr_bytes(s);
            size_t             len  = s->len;
            if (len >= 2 && name[0] == ':' && name[1] == ':')
                while (len && *name == ':')
                    name++, len--;
            w[n++] = (proc_want_t){name, len, NULL, 0};
        }
        qsort(w, n, sizeof *w, want_order);
        /* a procedure of a module loaded later, and of a later number in its module, is found before one defined before it */
        for (const dgxt_module_t *md = tcl->modules; md; md = md->next)
            for (uint32_t i = md->unit.head->nprocs; i--;) {
                const dgxt_block_t *p = dgxt_unit_proc(&md->unit, i);
                if (p->name == DGXT_NONE16 || p->parent != DGXT_NONE16) continue;
                const dgxt_ustr_t *s  = dgxt_unit_str(&md->unit, p->name);
                uint32_t           at = want_place(w, n, dgxt_ustr_bytes(s), s->len);
                /* the names of the same text, found together, by the first that defines them */
                if (at == n || w[at].md) continue;
                for (uint32_t j = at; j < n && !want_text_order(w[j].text, w[j].len, w[at].text, w[at].len); j++) {
                    w[j].md   = md;
                    w[j].proc = i;
                }
            }
    }
    const char *refused = NULL;
    for (uint32_t i = 0; i < u->head->nnames && !refused; i++) {
        if (u->names[i].kind != DGXT_NAME_PROC) continue;
        const dgxt_ustr_t   *s  = dgxt_unit_str(u, u->names[i].name);
        const dgxt_module_t *md = tcl->modules;
        int32_t              p  = -1;
        if (w) {
            const char *name = dgxt_ustr_bytes(s);
            size_t      len  = s->len;
            if (len >= 2 && name[0] == ':' && name[1] == ':')
                while (len && *name == ':')
                    name++, len--;
            uint32_t at = want_place(w, n, name, len);
            md          = at < n ? w[at].md : NULL;
            p           = md ? (int32_t)w[at].proc : -1;
        } else
            while (md && (p = dgxt_unit_proc_find(&md->unit, dgxt_ustr_bytes(s), s->len)) < 0)
                md = md->next;
        if (md && dgxt_unit_proc_sig(&md->unit, (uint32_t)p) == u->names[i].sig) continue;
        char want[DGXT_SIG_TEXT_MAX], has[DGXT_SIG_TEXT_MAX];
        dgxt_proc_sig_text(u->names[i].sig, want);
        if (!md) {
            const char *parts[] = {"module refused: it calls the procedure \"", dgxt_ustr_bytes(s), "\", which no module loaded before it defines"};
            refused             = join_parts(text, cap, parts, sizeof parts / sizeof parts[0]);
        } else {
            dgxt_proc_sig_text(dgxt_unit_proc_sig(&md->unit, (uint32_t)p), has);
            const char *parts[] = {
                "module refused: it was compiled against the procedure \"", dgxt_ustr_bytes(s), "\" of ", want, ", and the one loaded has ", has};
            refused = join_parts(text, cap, parts, sizeof parts / sizeof parts[0]);
        }
    }
    if (w) dgxt_free(tcl->config.memory, w, n * sizeof *w);
    return refused;
}

/* the reason a module is refused, in text of cap bytes: out of memory when why is NULL; DGX_TCL_ERROR */
static COLD dgx_tcl_status_t refused_text(const dgxt_unit_error_t *why, char *text, size_t cap)
{
    char   num[DGXT_NUM_TEXT_MAX];
    size_t n = 0;
#define ADD(s)                                        \
    for (const char *q = (s); *q && n + 1 < cap; q++) \
        text[n++] = *q;
    if (!why || !strcmp(why->what, "out of memory")) {
        ADD("out of memory");
    } else if (why->format) {
        ADD("module refused: it is ");
        ADD(why->what);
        ADD(", of format ");
        dgxt_num_int_text(why->format, num);
        ADD(num);
        ADD(", and this program takes ");
        if (DGXT_VERSION_MIN != DGXT_VERSION) {
            dgxt_num_int_text(DGXT_VERSION_MIN, num);
            ADD(num);
            ADD(" to ");
        }
        dgxt_num_int_text(DGXT_VERSION, num);
        ADD(num);
        ADD(why->format > DGXT_VERSION ? ": build the program with the DGX that compiled the script, or a newer one"
                                       : ": compile the script again, with the DGX of the program");
    } else {
        ADD("module refused: ");
        ADD(why->what);
        if (why->block != UINT32_MAX) {
            ADD(" (block ");
            dgxt_num_int_text((int32_t)why->block, num);
            ADD(num);
            ADD(", address ");
            dgxt_num_int_text((int32_t)why->addr, num);
            ADD(num);
            ADD(")");
        }
    }
#undef ADD
    text[n] = 0;
    return DGX_TCL_ERROR;
}

COLD dgx_tcl_status_t dgxt_module_load(dgx_tcl_t *tcl, const void *bytes, size_t size, dgxt_module_t **out, char *why, size_t cap)
{
    dgxt_mem_t *m = tcl->config.memory;
    *out          = NULL;
    /* the variables an error sets, made now, so that setting them takes no memory then */
    if (!var_make(tcl, "errorInfo", 9) || !var_make(tcl, "errorCode", 9)) return refused_text(NULL, why, cap);
    dgxt_module_t *md = dgxt_alloc(m, sizeof *md);
    if (!md) return refused_text(NULL, why, cap);
    *md = (dgxt_module_t){0};
    dgxt_unit_error_t err;
    if (!dgxt_unit_open(m, &md->unit, bytes, size, &err)) {
        dgxt_free(m, md, sizeof *md);
        return refused_text(&err, why, cap);
    }
    /* a record for each command in C the module calls by a name with a signature */
    md->nnatives = 0;
    for (uint32_t i = 0; i < md->unit.head->nnames; i++)
        md->nnatives += (md->unit.names[i].kind == DGXT_NAME_COMMAND && md->unit.names[i].sig) || md->unit.names[i].kind == DGXT_NAME_METHOD;
    md->natives = md->nnatives ? dgxt_alloc(m, md->nnatives * sizeof *md->natives) : NULL;
    if ((md->nnatives && !md->natives) || dgxt_unit_links(m, &md->unit) != DGXT_OK) {
        module_free(m, md);
        return refused_text(NULL, why, cap);
    }
    bool        heap;
    const char *missing = core_left_out(&md->unit, why, cap, &heap);
    /* the compiler on the chip makes its strings for a module of its own, after loading it: one from elsewhere has none */
    if (!missing && heap) {
        static const char *const parts[] = {"module refused: an instruction only modules the compiler on the chip makes have, push.heap"};
        missing                          = join_parts(why, cap, parts, 1);
    }
    if (!missing) missing = link_commands(tcl, md, why, cap);
    if (!missing && md->unit.head->nclasses && (!dgxt_build.classes || !dgxt_build.classes->check(&md->unit))) {
        static const char *const parts[] = {"module refused: it has classes this firmware leaves out, or spoiled ones"};
        missing                          = join_parts(why, cap, parts, 1);
    }
    if (!missing && (dgxt_build.objects ? !dgxt_build.objects->check(&md->unit) : dgxt_unit_makes_objects(&md->unit))) {
        static const char *const parts[] = {"module refused: it makes objects this firmware leaves out, or spoiled ones"};
        missing                          = join_parts(why, cap, parts, 1);
    }

    if (!missing && uses_owner(&md->unit)) {
        static const char *const parts[] = {"module refused: it uses fields of an owner this firmware leaves out"};
        missing = dgxt_build.owner ? dgxt_build.owner->check(tcl, &md->unit, why, cap) : join_parts(why, cap, parts, 1);
    }
    bool calls = missing || dgxt_unit_check_calls(&md->unit, &err);
    if (!missing && calls) missing = find_procs(tcl, &md->unit, why, cap);
    if (missing || !calls) {
        module_free(m, md);
        return missing ? DGX_TCL_ERROR : refused_text(&err, why, cap);
    }
    /* numbered in the order of loading, found by the number at once; dgxt_made_compile() takes the number back from one that turns out transient */
    if (tcl->numbered < DGXT_NONE16 && tcl->numbered >= tcl->by_cap) {
        /* room for every number there may be, DGXT_NONE16 of them at most */
        uint32_t        room = tcl->by_cap ? 2u * tcl->by_cap : 4u;
        if (room > DGXT_NONE16) room = DGXT_NONE16;
        dgxt_module_t **by   = dgxt_alloc(m, room * sizeof *by);
        if (!by) {
            module_free(m, md);
            return refused_text(NULL, why, cap);
        }
        if (tcl->by_cap) {
            memcpy(by, tcl->by_number, tcl->by_cap * sizeof *by);
            dgxt_free(m, tcl->by_number, tcl->by_cap * sizeof *by);
        }
        tcl->by_number = by;
        tcl->by_cap    = (uint16_t)room;
    }
    md->next     = tcl->modules;
    tcl->modules = md;
    md->number   = tcl->numbered < DGXT_NONE16 ? tcl->numbered++ : DGXT_NONE16;
    if (md->number != DGXT_NONE16) tcl->by_number[md->number] = md;
    *out = md;
    return DGX_TCL_OK;
}



COLD dgx_tcl_status_t dgx_tcl_load(dgx_tcl_t *tcl, const void *bytes, size_t size, dgx_tcl_unit_t *unit)
{
    char text[200];
    unit->module = NULL;
    unit->life   = tcl->life;
    if (dgxt_refused_inside(tcl, "dgx_tcl_load()")) return DGX_TCL_ERROR;
    if (dgxt_module_load(tcl, bytes, size, &unit->module, text, sizeof text) == DGX_TCL_OK) return DGX_TCL_OK;
    dgxt_tell_error(tcl, text, "", 0, text);
    return DGX_TCL_ERROR;
}

dgx_tcl_status_t dgx_tcl_start(dgx_tcl_t *tcl, dgx_tcl_unit_t *unit, uint32_t stack_cells)
{
    if (!unit->module || dgxt_refused_inside(tcl, "dgx_tcl_start()")) return DGX_TCL_ERROR;
    if (!dgxt_unit_module(tcl, unit)) {
        static const char why[] = "dgx_tcl_start() refused: the unit was loaded by an interpreter that has ended, or by another";
        dgxt_tell_error(tcl, why, "", 0, why);
        return DGX_TCL_ERROR;
    }
    if (!stack_cells) stack_cells = tcl->config.stack_cells;
    dgxt_ctx_t *x = dgxt_ctx_new(tcl, unit->module, stack_cells);
    if (!x) return DGX_TCL_ERROR;
    dgxt_ctx_add(tcl, x);
    return DGX_TCL_OK;
}

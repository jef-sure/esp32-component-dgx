/*
 * eval.c
 *
 *  The compiler on the chip: text that comes while the scripts run is
 *  compiled into modules in the memory of the interpreter, under its
 *  limit. eval of a text, a core command that takes scripts named only
 *  when it runs, and after with a script made then get their code here,
 *  found again by their text; dgx_tcl_compile() compiles the scripts of a
 *  program. Built under ESP-IDF with the option DGX_TCL_COMPILER, and
 *  always on a computer.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* the hash of a text, FNV-1a, with what it is compiled as */
static uint32_t text_hash(const char *text, size_t len, uint8_t made)
{
    uint32_t h = 2166136261u ^ made;
    for (size_t i = 0; i < len; i++)
        h = (h ^ (uint8_t)text[i]) * 16777619u;
    return h;
}

/*
 * Every name is a command the text may call: one that no command has is
 * the error of Tcl when the call runs, as the commands of the interpreter
 * change while the scripts run. A reference is a value, never a command.
 */
static bool known_all(void *arg, const char *name, size_t len)
{
    (void)arg;
    return !len || name[0] != '&';
}

/* the tables of the sets of commands in C the interpreter has added, for the compiler; false without memory */
static bool sets_of(dgx_tcl_t *tcl, dgx_tcl_commands_t **sets, uint32_t *n)
{
    uint32_t count = 0;
    for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
        count++;
    *sets = NULL;
    *n    = count;
    if (!count) return true;
    *sets = dgxt_alloc(tcl->config.memory, count * sizeof **sets);
    if (!*sets) return false;
    count = 0;
    for (const dgxt_set_t *s = tcl->sets; s; s = s->next)
        (*sets)[count++] = (dgx_tcl_commands_t){s->commands, s->count, s->classes, s->nclasses, NULL, NULL};
    /* the owner of the interpreter, whose fields the methods of the classes read */
    (*sets)[0].owner = tcl->owner;
    return true;
}

/* whether a module defines a struct, whose structures keep their type in it */
static bool defines_struct(const dgxt_unit_t *u)
{
    for (uint32_t bi = 0; bi < u->head->nblocks; bi++) {
        const uint8_t *code = dgxt_unit_code(u, bi);
        uint32_t       size = u->blocks[bi].size;
        dgxt_insn_t    in;
        for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len)
            if (in.op == DGXT_I_STRUCT) return true;
    }
    return false;
}

/*
 * The string and list constants of a module checked already pushed by
 * PUSH_HEAP, whose operands are the same, and the default values of its
 * procedures from the same strings (DGXT_PROC_HEAP).
 */
static void push_heap(dgxt_module_t *md)
{
    const dgxt_unit_t *u = &md->unit;
    for (uint32_t bi = 0; bi < u->head->nblocks; bi++) {
        uint8_t    *code = md->bytes + u->blocks[bi].code;
        uint32_t    size = u->blocks[bi].size;
        dgxt_insn_t in;
        for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len)
            if (in.op == DGXT_I_PUSH_CONST && dgxt_unit_const_kind(u, in.a) <= DGXT_CONST_LIST) code[pc] = DGXT_I_PUSH_HEAP;
    }
    for (uint32_t i = 0; i < u->head->nprocs; i++) {
        dgxt_block_t *p = (dgxt_block_t *)(void *)(md->bytes + ((const uint8_t *)dgxt_unit_proc(u, i) - u->base));
        p->flags |= DGXT_PROC_HEAP;
    }
}

/* the error of compiling text: its message, at its line in the text */
static void fail_text(dgxt_compile_error_t *err, const char *text)
{
    size_t n = strlen(text);
    if (n >= sizeof err->text) n = sizeof err->text - 1;
    memcpy(err->text, text, n);
    err->text[n] = 0;
    err->file    = 0;
    err->line    = 0;
    err->cmd = err->top = err->at = err->expr = err->body = DGXT_COMPILE_NOWHERE;
}

dgxt_module_t *dgxt_made_compile(dgx_tcl_t *tcl, const char *name, const char *text, size_t len, uint8_t made, dgxt_compile_error_t *err)
{
    dgxt_mem_t         *m = tcl->config.memory;
    dgx_tcl_commands_t *sets;
    uint32_t            nsets;
    uint8_t            *bytes;
    size_t              size;
    if (len > UINT32_MAX) {
        fail_text(err, "out of memory");
        return NULL;
    }
    if (!sets_of(tcl, &sets, &nsets)) {
        fail_text(err, "out of memory");
        return NULL;
    }
    bool command = made & DGXT_MADE_COMMAND;
    made &= (uint8_t)~(DGXT_MADE_COMMAND | DGXT_MADE_UPLEVEL);
    const dgxt_compile_opts_t opts = {
        .depth_max  = DGXT_COMPILER_DEPTH,
        .known      = known_all,
        .source     = true,
        .csets      = sets,
        .ncsets     = nsets,
        .root       = made == DGXT_MADE_GLOBAL || made == DGXT_MADE_NAMED ? DGXT_BLOCK_BODY : DGXT_BLOCK_SCRIPT,
        .named      = made == DGXT_MADE_NAMED,
        .dynamic    = true,
        .uncompiled = command,
        .made       = made != DGXT_MADE_PROGRAM,
        .line       = made == DGXT_MADE_LINE,
        .nolines    = tcl->nolines,
        /* a text that comes later may call any procedure this one defines by its name */
        .all_names = true,
    };
    const dgxt_source_t src = {name, text, (uint32_t)len};
    bool                ok  = dgxt_compile(m, &src, 1, &opts, &bytes, &size, err);
    if (sets) dgxt_free(m, sets, nsets * sizeof *sets);
    if (!ok) return NULL;
    dgxt_module_t *md;
    char           why[DGXT_COMPILE_ERROR_MAX];
    if (dgxt_module_load(tcl, bytes, size, &md, why, sizeof why) != DGX_TCL_OK) {
        dgxt_free(m, bytes, size);
        fail_text(err, why);
        return NULL;
    }
    md->bytes   = bytes;
    md->made    = made;
    md->command = command;
    if (made != DGXT_MADE_PROGRAM && !defines_struct(&md->unit)) {
        /* one that may go has no number, which a light context could keep: the number it got last goes back */
        if (md->number != DGXT_NONE16) tcl->numbered--;
        md->number    = DGXT_NONE16;
        md->transient = true;
        push_heap(md);
        if (!dgxt_module_heap(m, md)) {
            dgxt_module_drop(tcl, md);
            fail_text(err, "out of memory");
            return NULL;
        }
    }
    return md;
}

/* the name of the file of a module compiled of a text, as made says: the command that runs it */
static const char *made_name(uint8_t made)
{
    if (made & DGXT_MADE_UPLEVEL) return "uplevel";
    return (made & (uint8_t)~DGXT_MADE_COMMAND) == DGXT_MADE_LATER ? "after" : "eval";
}

/*
 * A module compiled before of a text, as made says. The hash of a text
 * differs with each way it is made, as it begins from that: so the text of
 * uplevel never finds the module of the same text of eval, whose file has
 * another name.
 */
static dgxt_module_t *find(dgx_tcl_t *tcl, uint8_t made, uint32_t hash, const char *text, size_t len)
{
    bool command = made & DGXT_MADE_COMMAND;
    made &= (uint8_t)~(DGXT_MADE_COMMAND | DGXT_MADE_UPLEVEL);
    for (dgxt_module_t *md = tcl->modules; md; md = md->next) {
        if (md->made != made || md->command != command || md->hash != hash) continue;
        const dgxt_unit_t *u = &md->unit;
        const dgxt_ustr_t *s = dgxt_unit_str(u, dgxt_block_debug(u, 0)->source);
        if (s->len == len && !memcmp(dgxt_ustr_bytes(s), text, len)) return md;
    }
    return NULL;
}

/*
 * The transient modules that nothing holds and whose code is in use
 * nowhere go, the least used first, all but the DGXT_MADE_KEEP used last,
 * to be found again by their texts; keep stays. A command of a console
 * goes at once: it is seldom typed again.
 */
static void trim(dgx_tcl_t *tcl, const dgxt_module_t *keep)
{
    /*
     * Not while a light context runs that a command resumed: the stack of the
     * context of that command is not saved while its function runs, so a value
     * on it that points into a module is not seen.
     */
    if (tcl->nested) return;
    for (;;) {
        uint32_t       idle   = 0;
        dgxt_module_t *oldest = NULL, *line = NULL;
        for (dgxt_module_t *md = tcl->modules; md && !line; md = md->next) {
            if (!md->transient || md->runs || md->holds || md == keep || dgxt_module_in_use(tcl, md)) continue;
            if (md->made == DGXT_MADE_LINE) line = md;
            idle++;
            if (!oldest || (int32_t)(md->turn - oldest->turn) < 0) oldest = md;
        }
        if (line) dgxt_module_drop(tcl, line);
        else if (idle + (keep != NULL) <= DGXT_MADE_KEEP) return;
        else dgxt_module_drop(tcl, oldest);
    }
}

static int32_t made_code(dgxt_ctx_t *x, dgxt_value_t text, uint8_t made, dgxt_value_t *code, dgxt_compile_error_t *err, dgxt_value_t *out)
{
    dgx_tcl_t  *tcl = x->tcl;
    dgxt_text_t t;
    err->cmd = err->top = err->at = err->expr = err->body = DGXT_COMPILE_NOWHERE;
    /* the same string as the last time, which is held, or one of a module, so its text has not changed */
    if (tcl->made_mod && tcl->made_kind == made && tcl->made_text.kind == text.kind &&
        ((text.kind == DGXT_STR && tcl->made_text.str == text.str) || (text.kind == DGXT_USTR && tcl->made_text.ustr == text.ustr))) {
        dgxt_module_t *md = tcl->made_mod;
        md->turn          = ++tcl->turn;
        *code             = (dgxt_value_t){.kind = DGXT_CODE, .aux16 = 0, .mod = md};
        return DGX_TCL_OK;
    }
    if (dgxt_text_of(tcl->config.memory, text, &t) != DGXT_OK) return dgxt_fail_nomem(out);
    uint32_t       hash = text_hash(t.bytes, t.len, made);
    dgxt_module_t *md   = find(tcl, made, hash, t.bytes, t.len);
    if (!md) {
        md = dgxt_made_compile(tcl, made_name(made), t.bytes, t.len, made, err);
        if (!md) return strcmp(err->text, "out of memory") ? dgxt_fail(x, out, err->text, NULL, 0, NULL) : dgxt_fail_nomem(out);
        md->hash = hash;
        trim(tcl, md);
    }
    md->turn = ++tcl->turn;
    *code    = (dgxt_value_t){.kind = DGXT_CODE, .aux16 = 0, .mod = md};
    if (text.kind == DGXT_STR || text.kind == DGXT_USTR) {
        dgxt_drop(tcl->config.memory, tcl->made_text);
        tcl->made_text = dgxt_ref(text);
        tcl->made_mod  = md;
        tcl->made_kind = made;
    }
    return DGX_TCL_OK;
}

static void made_done(dgx_tcl_t *tcl, dgxt_module_t *md)
{
    if (md->transient && !md->runs && !md->holds) trim(tcl, NULL);
}

const dgxt_compiler_t dgxt_compiler = {made_code, made_done};

/* ---- For the program ---------------------------------------------------- */

dgx_tcl_status_t dgx_tcl_compile(dgx_tcl_t *tcl, const char *text, size_t len, const char *name, dgx_tcl_unit_t *unit)
{
    dgxt_compile_error_t err;
    unit->module = NULL;
    unit->life   = tcl->life;
    if (dgxt_refused_inside(tcl, "dgx_tcl_compile()")) return DGX_TCL_ERROR;
    if (!name) name = "";
    dgxt_module_t *md = dgxt_made_compile(tcl, name, text, len, DGXT_MADE_PROGRAM, &err);
    if (!md) {
        dgxt_tell_error(tcl, err.text, name, (int)err.line, err.text);
        return DGX_TCL_ERROR;
    }
    unit->module = md;
    return DGX_TCL_OK;
}

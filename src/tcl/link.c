/*
 * link.c
 *
 *  Global variables of the scripts that live in the memory of the program:
 *  a variable of one value, or a structure described by its fields, read
 *  and written in place, a value that does not fit a field being refused;
 *  and the variables a program holds and watches, with the functions it
 *  has called after a write.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <string.h>

#include "dgx_tcl_priv.h"

/* code of errors, out of the way of the rest */
#define COLD __attribute__((noinline, cold))

/* ---- Fields in memory --------------------------------------------------- */

/* the range of the integers of a kind */
static const struct
{
    int32_t     min;
    uint32_t    max;
    const char *text;
} ranges[] = {
    [DGX_TCL_FIELD_INT8]   = {INT8_MIN,  INT8_MAX,   "-128 to 127"              },
    [DGX_TCL_FIELD_INT16]  = {INT16_MIN, INT16_MAX,  "-32768 to 32767"          },
    [DGX_TCL_FIELD_INT32]  = {INT32_MIN, INT32_MAX,  "-2147483648 to 2147483647"},
    [DGX_TCL_FIELD_UINT8]  = {0,         UINT8_MAX,  "0 to 255"                 },
    [DGX_TCL_FIELD_UINT16] = {0,         UINT16_MAX, "0 to 65535"               },
    [DGX_TCL_FIELD_UINT32] = {INT32_MIN, UINT32_MAX, "-2147483648 to 4294967295"},
    [DGX_TCL_FIELD_INT64]  = {0,         0,          "-9223372036854775808 to 9223372036854775807"},
};

/*
 * The bytes of a text in a char array of size bytes: up to its first NUL,
 * and at most size - 1 of them, as many as a write leaves, when the program
 * has filled the array with no NUL.
 */
static size_t text_len(const uint8_t *mem, size_t size)
{
    const uint8_t *nul = memchr(mem, 0, size - 1);
    return nul ? (size_t)(nul - mem) : size - 1;
}

dgxt_status_t dgxt_cfield_read(dgxt_mem_t *m, const uint8_t *mem, const dgx_tcl_field_t *f, dgxt_value_t *out)
{
    union
    {
        int8_t   i8;
        int16_t  i16;
        int32_t  i32;
        uint8_t  u8;
        uint16_t u16;
        float    f;
        int64_t  i64;
    } u;
    switch (f->kind) {
    case DGX_TCL_FIELD_INT8:
        memcpy(&u.i8, mem, 1);
        *out = dgxt_value_int(u.i8);
        break;
    case DGX_TCL_FIELD_INT16:
        memcpy(&u.i16, mem, 2);
        *out = dgxt_value_int(u.i16);
        break;
    case DGX_TCL_FIELD_INT32:
    case DGX_TCL_FIELD_UINT32:
        memcpy(&u.i32, mem, 4);
        *out = dgxt_value_int(u.i32);
        break;
    case DGX_TCL_FIELD_UINT8:
        *out = dgxt_value_int(mem[0]);
        break;
    case DGX_TCL_FIELD_UINT16:
        memcpy(&u.u16, mem, 2);
        *out = dgxt_value_int(u.u16);
        break;
    case DGX_TCL_FIELD_FLOAT:
        memcpy(&u.f, mem, 4);
        *out = dgxt_value_float(u.f);
        break;
    case DGX_TCL_FIELD_BOOL:
        *out = dgxt_value_int(mem[0] != 0);
        break;
    case DGX_TCL_FIELD_INT64:
        memcpy(&u.i64, mem, 8);
        return dgxt_wide_ops.make(m, u.i64, out);
    default:
        return dgxt_str_new(m, (const char *)mem, text_len(mem, f->size), out);
    }
    return DGXT_OK;
}

dgxt_status_t dgxt_clink_read(dgxt_mem_t *m, const dgxt_clink_t *l, dgxt_value_t *out)
{
    if (!l->desc) return dgxt_cfield_read(m, l->mem, &l->one, out);
    dgxt_struct_t *s = dgxt_struct_make(m, DGXT_STYPE_C, l->desc, l->desc->count);
    if (!s) return DGXT_ERR_NOMEM;
    *out = (dgxt_value_t){.kind = DGXT_STRUCT, .strct = s};
    for (uint32_t i = 0; i < l->desc->count; i++) {
        const dgx_tcl_field_t *f = &l->desc->fields[i];
        if (dgxt_cfield_read(m, l->mem + f->offset, f, &s->fields[i]) != DGXT_OK) {
            dgxt_drop(m, *out);
            return DGXT_ERR_NOMEM;
        }
    }
    return DGXT_OK;
}

dgx_tcl_status_t dgx_tcl_return_struct(dgx_tcl_call_t *call, const void *memory, const dgx_tcl_struct_t *desc)
{
    dgxt_mem_t        *m = call->tcl->config.memory;
    const dgxt_clink_t l = {.mem = (uint8_t *)(uintptr_t)memory, .desc = desc}; /* only read */
    dgxt_value_t       v;
    if (dgxt_clink_read(m, &l, &v) != DGXT_OK) return dgxt_call_nomem(call);
    dgx_tcl_status_t st = dgx_tcl_return_value(call, v);
    dgxt_drop(m, v);
    return st;
}

/* why a value does not fit: the end of a message that begins with the name of the variable, a text quoted in it cut as Tcl cuts it */
static dgxt_cfit_status_t bad(char *why, const char *before, const char *text, size_t len, const char *after)
{
    size_t n = 0, a = strlen(before), c = strlen(after);
    len = dgxt_quote_limit(text, len);
    memcpy(why, "\": ", 3);
    n = 3;
    memcpy(why + n, before, a);
    n += a;
    memcpy(why + n, text, len);
    n += len;
    memcpy(why + n, after, c);
    why[n + c] = 0;
    return DGXT_CFIT_BAD;
}

/* the end of the message of an integer out of the range of the kind of field f */
static dgxt_cfit_status_t out_of_range(char *why, const dgx_tcl_field_t *f, const dgxt_text_t *t)
{
    char   after[80];
    size_t n = 0;
#define ADD(s) (memcpy(after + n, (s), strlen(s)), n += strlen(s))
    ADD(" is out of the range of ");
    ADD(dgxt_field_kinds[f->kind]);
    ADD(", ");
    ADD(ranges[f->kind].text);
    after[n] = 0;
    return bad(why, "", t->bytes, t->len, after);
}

/* the end of the message of a text a string n does not hold: one too long, or one with a NUL in it, which would end it there */
static dgxt_cfit_status_t no_string(char *why, const dgx_tcl_field_t *f, const dgxt_text_t *t, bool nul)
{
    char   len[DGXT_NUM_TEXT_MAX], num[DGXT_NUM_TEXT_MAX], after[2 * DGXT_NUM_TEXT_MAX + 48];
    size_t n = 0;
    dgxt_num_int_text(t->len > INT32_MAX ? INT32_MAX : (int32_t)t->len, len);
    ADD(nul ? "a text with a NUL in it" : t->len == 1 ? " byte" : " bytes");
    ADD(" does not fit string ");
    dgxt_num_int_text((int32_t)f->size, num);
    ADD(num);
    if (!nul) {
        ADD(", which holds at most ");
        dgxt_num_int_text((int32_t)f->size - 1, num);
        ADD(num);
    }
#undef ADD
    after[n] = 0;
    return nul ? bad(why, "", "", 0, after) : bad(why, "a text of ", len, strlen(len), after);
}

static bool is_space(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/*
 * The float of an integer too large for 32 bits, a text that
 * dgxt_num_parse() reads as one: in decimal the nearest, as the parser of
 * floats reads its digits with an exponent after them; in a base of a power
 * of two its top 28 bits or more, scaled by a power of two for the rest.
 */
static float wide_float(const dgxt_text_t *t)
{
    const char *p = t->bytes, *end = p + t->len;
    while (p < end && is_space(*p))
        p++;
    while (end > p && is_space(end[-1]))
        end--;
    bool neg = *p == '-';
    p += *p == '-' || *p == '+';
    int c    = end - p > 2 && p[0] == '0' ? p[1] | 0x20 : 0;
    int bits = c == 'x' ? 4 : c == 'o' ? 3 : c == 'b' ? 1 : 0;
    if (!bits) {
        char       text[48];
        dgxt_num_t num;
        while (end - p > 1 && *p == '0')
            p++;
        if (end - p > 40) return neg ? -INFINITY : INFINITY;
        text[0] = '-';
        memcpy(text + 1, p, (size_t)(end - p));
        memcpy(text + 1 + (end - p), "e0", 2);
        dgxt_num_parse(text + !neg, (size_t)(end - p) + 2 + neg, &num);
        return num.f;
    }
    uint32_t v     = 0;
    int      shift = 0;
    for (p += 2; p < end; p++) {
        int d = *p <= '9' ? *p - '0' : (*p | 0x20) - 'a' + 10;
        if (v >> (32 - bits)) shift += bits;
        else v = v << bits | (uint32_t)d;
    }
    float f = (float)v;
    while (shift-- > 0 && f < INFINITY)
        f *= 2;
    return neg ? -f : f;
}

/* converts a value for field f, not a string, when its number or its truth alone tells that it fits: no text is made */
DGXT_STEP static bool number_fits(const dgx_tcl_field_t *f, dgxt_value_t v, dgxt_cfit_t *fit)
{
    dgxt_num_t num;
    if (f->kind == DGX_TCL_FIELD_BOOL) {
        dgxt_bool_t b = dgxt_bool_of(v);
        fit->i        = b == DGXT_BOOL_TRUE;
        return b == DGXT_BOOL_TRUE || b == DGXT_BOOL_FALSE;
    }
    if (f->kind == DGX_TCL_FIELD_INT64) return dgxt_wide_ops.read(v, &fit->wide, &num) == DGXT_NUM_INT;
    dgxt_num_kind_t k = dgxt_num_of(v, &num);
    if (f->kind == DGX_TCL_FIELD_FLOAT) {
        if (k == DGXT_NUM_INT) fit->f = (float)num.i;
        else if (k == DGXT_NUM_FLOAT) fit->f = num.f;
        return k == DGXT_NUM_INT || (k == DGXT_NUM_FLOAT && num.f == num.f);
    }
    if (k != DGXT_NUM_INT) return false;
    fit->i = num.i;
    /* a field of uint32 takes any 32 bits, as a word of the kind uint32 */
    return f->kind == DGX_TCL_FIELD_UINT32 || (num.i >= ranges[f->kind].min && (int64_t)num.i <= (int64_t)ranges[f->kind].max);
}

DGXT_STEP dgxt_cfit_status_t dgxt_cfield_fit(dgxt_mem_t *m, const dgx_tcl_field_t *f, dgxt_value_t v, dgxt_cfit_t *fit, char why[DGXT_CFIT_WHY_MAX])
{
    dgxt_num_t   num;
    dgxt_text_t *t = &fit->text;
    if (f->kind != DGX_TCL_FIELD_STRING && number_fits(f, v, fit)) return DGXT_CFIT_OK;
    /* the text: of a string, of an integer beyond those of 32 bits, and for the message of a value that does not fit */
    if (dgxt_text_of(m, v, t) != DGXT_OK) return DGXT_CFIT_NOMEM;
    dgxt_num_kind_t k;
    switch (f->kind) {
    case DGX_TCL_FIELD_STRING:
        if (t->len >= f->size) return no_string(why, f, t, false);
        return memchr(t->bytes, 0, t->len) ? no_string(why, f, t, true) : DGXT_CFIT_OK;
    case DGX_TCL_FIELD_BOOL:
        return bad(why, "expected boolean value but got \"", t->bytes, t->len, "\"");
    case DGX_TCL_FIELD_FLOAT:
        k = dgxt_num_of(v, &num);
        if (k == DGXT_NUM_FLOAT) return bad(why, dgxt_num_status_text(DGXT_NUM_ERR_NAN), "", 0, "");
        if (k != DGXT_NUM_OVERFLOW) return bad(why, "expected floating-point number but got \"", t->bytes, t->len, "\"");
        /* an integer beyond 32 bits is a float all the same, not an overflow */
        fit->f = wide_float(t);
        return DGXT_CFIT_OK;
    case DGX_TCL_FIELD_UINT32:
        k = dgxt_num_parse_u32(t->bytes, t->len, &num);
        if (k == DGXT_NUM_INT) {
            fit->i = num.i;
            return DGXT_CFIT_OK;
        }
        break;
    case DGX_TCL_FIELD_INT64: {
        int64_t i;
        k = dgxt_wide_ops.read(v, &i, &num);
        break;
    }
    default:
        k = dgxt_num_of(v, &num);
        break;
    }
    /* an integer here is out of the range of its kind */
    if (k == DGXT_NUM_INT || k == DGXT_NUM_OVERFLOW) return out_of_range(why, f, t);
    return bad(why, "expected integer but got \"", t->bytes, t->len, "\"");
}

DGXT_STEP bool dgxt_cfield_put(uint8_t *mem, const dgx_tcl_field_t *f, const dgxt_cfit_t *fit)
{
    uint8_t bytes[8];
    size_t  n;
    switch (f->kind) {
    case DGX_TCL_FIELD_INT8:
    case DGX_TCL_FIELD_UINT8:
    case DGX_TCL_FIELD_BOOL:
        bytes[0] = (uint8_t)fit->i;
        n        = 1;
        break;
    case DGX_TCL_FIELD_INT16:
    case DGX_TCL_FIELD_UINT16: {
        uint16_t u = (uint16_t)fit->i;
        memcpy(bytes, &u, 2);
        n = 2;
        break;
    }
    case DGX_TCL_FIELD_FLOAT:
        memcpy(bytes, &fit->f, 4);
        n = 4;
        break;
    case DGX_TCL_FIELD_INT64:
        memcpy(bytes, &fit->wide, 8);
        n = 8;
        break;
    case DGX_TCL_FIELD_STRING: {
        const dgxt_text_t *t       = &fit->text;
        bool               changed = memcmp(mem, t->bytes, t->len) || mem[t->len];
        memmove(mem, t->bytes, t->len);
        mem[t->len] = 0;
        return changed;
    }
    default:
        memcpy(bytes, &fit->i, 4);
        n = 4;
        break;
    }
    if (!memcmp(mem, bytes, n)) return false;
    memcpy(mem, bytes, n);
    return true;
}

/* ---- Linking ------------------------------------------------------------ */

static const char nomem_text[] = "out of memory";

/* tells the program why a variable is not linked: can't link "name": why, or out of memory alone; DGX_TCL_ERROR */
static dgx_tcl_status_t refuse(dgx_tcl_t *tcl, const char *name, const char *why)
{
    const char *const parts[] = {"can't link \"", name, "\": ", why};
    return why == nomem_text ? dgxt_refuse(tcl, parts + 3, 1) : dgxt_refuse(tcl, parts, 4);
}

/* the global variable of a name made to live in memory: one field of its own, or a structure */
static dgx_tcl_status_t link_var(dgx_tcl_t *tcl, const char *name, void *memory, const dgx_tcl_struct_t *desc, const dgx_tcl_field_t *one,
                                 dgx_tcl_changed_func_t changed, void *ctx)
{
    const char *n   = name;
    size_t      len = strlen(name);
    bool        bad = false;
    if (len >= 2 && n[0] == ':' && n[1] == ':')
        while (len && *n == ':')
            n++, len--;
    for (size_t i = 0; i + 1 < len; i++)
        bad = bad || (n[i] == ':' && n[i + 1] == ':');
    if (!len || bad || (n[len - 1] == ')' && memchr(n, '(', len - 1))) return refuse(tcl, name, "a variable is named with no field and no namespace");
    dgxt_var_t *g = dgxt_global_make(tcl, n, len);
    if (!g) return refuse(tcl, name, nomem_text);
    if (g->value.kind != DGXT_NONE) return refuse(tcl, name, "the variable exists already");
    dgxt_clink_t *l = dgxt_alloc(tcl->config.memory, sizeof *l);
    if (!l) return refuse(tcl, name, nomem_text);
    *l = (dgxt_clink_t){.mem = memory, .desc = desc, .changed = changed, .ctx = ctx};
    if (one) l->one = *one;
    g->value = (dgxt_value_t){.kind = DGXT_CVAR, .obj = l};
    g->flags |= DGXT_VAR_CVAR;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_link_struct(dgx_tcl_t *tcl, const char *name, void *memory, const dgx_tcl_struct_t *desc, dgx_tcl_changed_func_t changed,
                                     void *ctx)
{
    bool good = desc && desc->fields && desc->count && desc->count <= DGXT_MAX_FIELDS && memory;
    for (uint32_t i = 0; good && i < desc->count; i++) {
        const dgx_tcl_field_t *f = &desc->fields[i];
        good                     = f->name && f->kind < DGX_TCL_FIELD_KINDS && (f->kind != DGX_TCL_FIELD_STRING || f->size);
    }
    if (!good) return refuse(tcl, name, "the description has no fields, more than 255, or a field of no kind");
    /* the C file dgx_tclc makes of a description with such a field keeps them */
    for (uint32_t i = 0; i < desc->count; i++)
        if (desc->fields[i].kind == DGX_TCL_FIELD_INT64 && !&dgxt_wide_ops)
            return refuse(tcl, name, "a field is int64, and the build leaves the integers of 64 bits out");
    return link_var(tcl, name, memory, desc, NULL, changed, ctx);
}

static void sweep(dgx_tcl_t *tcl);

/*
 * dgxt_clink_t::ask: the function before a write of field of l asked by
 * owner, with the value converted for the field, under the rules of a
 * function of a watch; a write while it runs is not asked again.
 */
static dgx_tcl_write_t before_ask(dgx_tcl_t *tcl, dgxt_clink_t *l, void *owner, int field, const dgxt_cfit_t *fit)
{
    const dgx_tcl_field_t *f = dgxt_clink_field(l, field < 0 ? 0 : (uint32_t)field);
    dgx_tcl_field_value_t  v = {.number = dgx_tcl_number_int(fit->i)};
    if (l->asking) return DGX_TCL_WRITE_IT;
    if (f->kind == DGX_TCL_FIELD_INT64) {
        v.number = dgx_tcl_number_int(0);
        v.int64  = fit->wide;
    } else if (f->kind == DGX_TCL_FIELD_FLOAT) v.number = dgx_tcl_number_float(fit->f);
    else if (f->kind == DGX_TCL_FIELD_STRING) {
        v.number = dgx_tcl_number_int(0);
        v.text   = fit->text.bytes;
        v.len    = fit->text.len;
    }
    tcl->notifying++;
    l->asking         = true;
    dgx_tcl_write_t w = l->before(l->ctx, owner, field, &v);
    l->asking         = false;
    if (!--tcl->notifying) sweep(tcl);
    return w;
}

dgx_tcl_status_t dgx_tcl_link_before(dgx_tcl_t *tcl, const char *name, dgx_tcl_before_func_t before)
{
    const char *n   = name;
    size_t      len = strlen(name);
    if (len >= 2 && n[0] == ':' && n[1] == ':')
        while (len && *n == ':')
            n++, len--;
    dgxt_var_t *g = len ? dgxt_global_find(tcl, n, len) : NULL;
    if (!g || !(g->flags & DGXT_VAR_CVAR)) {
        const char *const parts[] = {"dgx_tcl_link_before() refused: \"", name, "\" is no variable linked to the memory of the program"};
        return dgxt_refuse(tcl, parts, 3);
    }
    dgxt_clink_t *l = g->value.obj;
    l->before       = before;
    l->ask          = before ? before_ask : NULL;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_link_int(dgx_tcl_t *tcl, const char *name, int32_t *memory)
{
    const dgx_tcl_field_t f = {.name = "", .size = 4, .kind = DGX_TCL_FIELD_INT32};
    return link_var(tcl, name, memory, NULL, &f, NULL, NULL);
}

dgx_tcl_status_t dgxt_link_field(dgx_tcl_t *tcl, const char *name, void *memory, uint8_t kind, uint16_t size)
{
    const dgx_tcl_field_t f = {.name = "", .size = size, .kind = kind};
    return link_var(tcl, name, memory, NULL, &f, NULL, NULL);
}

dgx_tcl_status_t dgx_tcl_link_float(dgx_tcl_t *tcl, const char *name, float *memory)
{
    const dgx_tcl_field_t f = {.name = "", .size = 4, .kind = DGX_TCL_FIELD_FLOAT};
    return link_var(tcl, name, memory, NULL, &f, NULL, NULL);
}

dgx_tcl_status_t dgx_tcl_link_bool(dgx_tcl_t *tcl, const char *name, bool *memory)
{
    const dgx_tcl_field_t f = {.name = "", .size = 1, .kind = DGX_TCL_FIELD_BOOL};
    return link_var(tcl, name, memory, NULL, &f, NULL, NULL);
}

dgx_tcl_status_t dgx_tcl_link_str(dgx_tcl_t *tcl, const char *name, char *memory, size_t size)
{
    if (!size || size > UINT16_MAX) return refuse(tcl, name, "a text takes 1 to 65535 bytes, its NUL among them");
    const dgx_tcl_field_t f = {.name = "", .size = (uint16_t)size, .kind = DGX_TCL_FIELD_STRING};
    return link_var(tcl, name, memory, NULL, &f, NULL, NULL);
}

/* ---- Variables held, and their watches ---------------------------------- */

/* a record and its field, with a NUL after it */
static size_t keep_size(const dgxt_keep_t *k)
{
    return sizeof *k + k->flen + 1;
}

/*
 * The numbers of holdings, which no interpreter gives twice, from any task:
 * a handle kept by an interpreter that has ended, and set up again in the
 * same place, may meet a record at the same address, but never its number.
 */
static uint32_t keep_ids;

dgxt_keep_t *dgxt_keep_new(dgx_tcl_t *tcl, dgxt_var_t *var, dgxt_value_t name, const char *field, size_t flen)
{
    if (flen > UINT16_MAX) return NULL;
    dgxt_keep_t *k = dgxt_alloc(tcl->config.memory, sizeof *k + flen + 1);
    if (!k) return NULL;
    uint32_t id = __atomic_add_fetch(&keep_ids, 1, __ATOMIC_RELAXED);
    *k          = (dgxt_keep_t){.id = id, .var = var, .name = dgxt_ref(name), .flen = (uint16_t)flen};
    if (flen) memcpy(k->field, field, flen);
    k->field[flen]   = 0;
    dgxt_keep_t **at = &tcl->keeps;
    while (*at)
        at = &(*at)->next;
    *at = k;
    return k;
}

dgxt_keep_t *dgxt_keep_of(dgx_tcl_t *tcl, const dgx_tcl_var_t *var)
{
    if (!var->keep || var->x) return NULL;
    for (dgxt_keep_t *k = tcl->keeps; k; k = k->next)
        if (k == var->keep) return k->id == var->call && !k->gone ? k : NULL;
    return NULL;
}

/* the mark of a variable some watch is on, which sends its writes to dgxt_notify() */
static void mark(dgx_tcl_t *tcl, dgxt_var_t *g)
{
    g->flags &= (uint8_t)~DGXT_VAR_WATCHED;
    for (const dgxt_keep_t *k = tcl->keeps; k; k = k->next)
        if (k->var == g && k->fn && !k->gone) g->flags |= DGXT_VAR_WATCHED;
}

static void keep_free(dgx_tcl_t *tcl, dgxt_keep_t *k)
{
    dgxt_drop(tcl->config.memory, k->name);
    dgxt_free(tcl->config.memory, k, keep_size(k));
}

/* frees the holdings let go while functions of watches ran */
DGXT_STEP static void sweep(dgx_tcl_t *tcl)
{
    for (dgxt_keep_t **at = &tcl->keeps; *at;) {
        dgxt_keep_t *k = *at;
        if (!k->gone) {
            at = &k->next;
            continue;
        }
        *at = k->next;
        keep_free(tcl, k);
    }
}

void dgxt_keeps_free(dgx_tcl_t *tcl)
{
    while (tcl->keeps) {
        dgxt_keep_t *k = tcl->keeps;
        tcl->keeps     = k->next;
        keep_free(tcl, k);
    }
}

void dgx_tcl_var_release(dgx_tcl_t *tcl, dgx_tcl_var_t *var)
{
    if (!var->keep) return;
    dgxt_keep_t *k = dgxt_keep_of(tcl, var);
    *var           = (dgx_tcl_var_t){.name = dgxt_value_empty()};
    if (!k) return;
    k->fn   = NULL;
    k->gone = true;
    mark(tcl, k->var);
    /* a function of a watch that runs may be its own: it is freed when the last returns */
    if (!tcl->notifying) sweep(tcl);
}

dgx_tcl_status_t dgx_tcl_watch(dgx_tcl_t *tcl, dgx_tcl_var_t var, dgx_tcl_watch_func_t fn, void *ctx)
{
    dgxt_keep_t *k = dgxt_keep_of(tcl, &var);
    if (!k) return DGX_TCL_ERROR;
    k->fn  = fn;
    k->ctx = ctx;
    mark(tcl, k->var);
    return DGX_TCL_OK;
}

/*
 * Whether two paths of one variable lead to places neither of which lies in
 * the other. Indexes tell it only when both are written as integers: end
 * may be any of them.
 */
static bool paths_apart(const char *a, size_t alen, const char *b, size_t blen)
{
    while (a && b) {
        const char  *s, *t;
        size_t       slen, tlen;
        dgxt_index_t i, j;
        dgxt_path_step(&a, &alen, &s, &slen);
        dgxt_path_step(&b, &blen, &t, &tlen);
        if (slen == tlen && !memcmp(s, t, slen)) continue;
        if (!dgxt_index_parse(s, slen, &i) || !dgxt_index_parse(t, tlen, &j)) return true;
        return i.end == j.end && i.off != j.off;
    }
    return false;
}

void dgxt_notify(dgx_tcl_t *tcl, dgxt_var_t *g, const char *field, size_t len)
{
    tcl->notifying++;
    for (dgxt_keep_t *k = tcl->keeps; k; k = k->next) {
        if (k->var != g || !k->fn || k->busy || k->gone) continue;
        if (field && k->flen && paths_apart(k->field, k->flen, field, len)) continue;
        /* outside the command that wrote, if one did: what the function reads is its own, and is let go when it returns */
        dgx_tcl_call_t *call = tcl->call;
        dgxt_value_t    held = tcl->held;
        tcl->call            = NULL;
        tcl->held            = dgxt_value_none();
        k->busy              = true;
        k->fn(tcl, (dgx_tcl_var_t){.name = k->name, .x = NULL, .call = k->id, .keep = k}, k->ctx);
        k->busy = false;
        dgxt_drop(tcl->config.memory, tcl->held);
        tcl->held = held;
        tcl->call = call;
    }
    if (!--tcl->notifying) sweep(tcl);
}


DGXT_STEP dgx_tcl_status_t dgxt_owner_set(dgx_tcl_t *tcl, void *owner, uint32_t param, int32_t value)
{
    tcl->notifying++;
    dgx_tcl_status_t st = tcl->owner->set(owner, param, value);
    if (!--tcl->notifying) sweep(tcl);
    return st;
}

void dgxt_changed(dgx_tcl_t *tcl, const dgxt_clink_t *l, int field)
{
    tcl->notifying++;
    l->changed(l->ctx, field);
    if (!--tcl->notifying) sweep(tcl);
}

COLD dgx_tcl_status_t dgxt_refuse(dgx_tcl_t *tcl, const char *const *parts, size_t n)
{
    char   text[160];
    size_t len = 0;
    for (size_t i = 0; i < n; i++)
        for (const char *q = parts[i] ? parts[i] : ""; *q && len + 1 < sizeof text; q++)
            text[len++] = *q;
    text[len] = 0;
    dgxt_tell_error(tcl, text, "", 0, text);
    return DGX_TCL_ERROR;
}

void dgxt_tell_error(dgx_tcl_t *tcl, const char *message, const char *file, int line, const char *info)
{
    if (!tcl->config.error) return;
    tcl->telling++;
    tcl->config.error(tcl->config.arg, message, file, line, info);
    tcl->telling--;
}

/* tells the program that call is refused, and why */
static void refused(dgx_tcl_t *tcl, const char *call, const char *why)
{
    char   text[160];
    size_t n = strlen(call) < 64 ? strlen(call) : 64, w = strlen(why);
    memcpy(text, call, n);
    memcpy(text + n, why, w + 1);
    dgxt_tell_error(tcl, text, "", 0, text);
}

DGXT_HOT bool dgxt_refused_inside(dgx_tcl_t *tcl, const char *call)
{
    if (tcl->notifying) refused(tcl, call, " refused: called from the function of a watch, of a change, or of a type");
    else if (tcl->telling) refused(tcl, call, " refused: called from the output or the error function");
    return tcl->notifying || tcl->telling;
}

bool dgxt_refused_running(dgx_tcl_t *tcl, const char *call)
{
    if (dgxt_refused_inside(tcl, call)) return true;
    if (!tcl->call) return false;
    refused(tcl, call, " refused: called from the function of a command");
    return true;
}

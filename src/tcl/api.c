/*
 * api.c
 *
 *  What a command in C calls (dgx_tcl.h): its result and its errors, the
 *  values it reads, lists, dictionaries and structures, the variables it
 *  was given, and the values it holds past its call. A value that does not
 *  read as it is asked to gives the error Tcl gives, set in the call.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdarg.h>
#include <stddef.h>
#include <string.h>

#include "dgx_tcl_build.h"
#include "dgx_tcl_priv.h"

/* code of errors, out of the way of the rest */
#define COLD __attribute__((noinline, cold))

static dgxt_mem_t *mem_of(const dgx_tcl_call_t *call)
{
    return call->tcl->config.memory;
}

/*
 * A value of a text from C: one marked constant is kept where it lies, any
 * other copied. The mark promises a NUL after the text, which is read: a
 * byte that is not NUL there means a length short of the text, copied.
 */
static dgxt_status_t text_value(dgxt_mem_t *m, const char *text, size_t len, dgxt_value_t *v)
{
    bool constant = len & DGX_TCL_CONST_FLAG;
    len &= ~DGX_TCL_CONST_FLAG;
    if (constant && len <= DGXT_CTEXT_MAX && !text[len]) {
        *v = dgxt_value_ctext(text, (uint32_t)len);
        return DGXT_OK;
    }
    return dgxt_str_new(m, text, len, v);
}

/* the result is set after a read that failed (read_failed()): its message goes, and the code of its error */
static void past_failure(dgx_tcl_call_t *call)
{
    if (call->failure.kind == DGXT_NONE) return;
    call->failure      = dgxt_value_none();
    call->x->ecode_set = false;
}

/* the result or the message of an error a command sets, in place of the one it set before, and of a read that failed */
static void set_out(dgx_tcl_call_t *call, dgxt_value_t v)
{
    past_failure(call);
    if (DGXT_COUNTED(call->out.kind)) dgxt_drop(mem_of(call), call->out);
    call->out = v;
}

/* the error out of memory, set in the call */
static dgx_tcl_status_t nomem(dgx_tcl_call_t *call)
{
    dgxt_value_t v;
    dgxt_fail_nomem(&v);
    set_out(call, v);
    return DGX_TCL_ERROR;
}

dgx_tcl_status_t dgxt_call_nomem(dgx_tcl_call_t *call)
{
    return nomem(call);
}

/* an error the interpreter made in v, set in the call, with the code it has set for it */
static dgx_tcl_status_t failed(dgx_tcl_call_t *call, int32_t code, dgxt_value_t v)
{
    call->failure = dgxt_value_none();
    if (DGXT_COUNTED(call->out.kind)) dgxt_drop(mem_of(call), call->out);
    call->out = v;
    return (dgx_tcl_status_t)code;
}

/* a value, its reference taken, held in a list until the list is let go; false without memory, when v is let go */
static bool hold_in(dgxt_mem_t *m, dgxt_value_t *held, dgxt_value_t v)
{
    dgxt_error_t err = {0};
    if (!DGXT_COUNTED(v.kind)) return true;
    if (held->kind == DGXT_NONE) *held = dgxt_value_empty();
    bool ok = dgxt_list_append(m, held, v, &err) == DGXT_OK;
    dgxt_drop(m, v);
    return ok;
}

/* a value made for the call, which it holds until the entry ends; false without memory, when v is let go */
static bool hold(dgx_tcl_call_t *call, dgxt_value_t v)
{
    return hold_in(mem_of(call), &call->held, v);
}

/*
 * The error of a call that reads a value, v, taken: the result stays as it was, and the message waits in the call, held
 * until the entry ends. It is the message of the command when the command returns DGX_TCL_ERROR having set nothing
 * since, and goes otherwise (call_failure() of vm.c), so a command may try a value one way and go on another. Held is
 * never none then, which sends the end of the entry the way that looks at the message.
 */
static dgx_tcl_status_t read_failed(dgx_tcl_call_t *call, int32_t code, dgxt_value_t v)
{
    if (!hold(call, v)) dgxt_fail_nomem(&v);
    if (call->held.kind == DGXT_NONE) call->held = dgxt_value_empty();
    call->failure = v;
    return (dgx_tcl_status_t)code;
}

/* out of memory in a call that reads a value, as read_failed() keeps an error */
static dgx_tcl_status_t read_nomem(dgx_tcl_call_t *call)
{
    dgxt_value_t v;
    dgxt_fail_nomem(&v);
    return read_failed(call, DGX_TCL_ERROR, v);
}

/*
 * Takes the reference of *made, read from v. A value made anew from the text
 * of v is the call's until the entry ends; a value v already was lives in v.
 */
static bool keep_made(dgx_tcl_call_t *call, dgxt_value_t v, dgxt_value_t *made)
{
    bool ok = true;
    if (made->kind != v.kind || made->obj != v.obj) ok = hold(call, dgxt_ref(*made));
    dgxt_drop(mem_of(call), *made);
    return ok;
}

/* ---- Results ------------------------------------------------------------ */

DGXT_HOT dgx_tcl_status_t dgx_tcl_return_int(dgx_tcl_call_t *call, int32_t value)
{
    set_out(call, dgxt_value_int(value));
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_return_float(dgx_tcl_call_t *call, float value)
{
    set_out(call, dgxt_value_float(value));
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_return_bool(dgx_tcl_call_t *call, bool value)
{
    set_out(call, dgxt_value_int(value));
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_return_str(dgx_tcl_call_t *call, const char *text, size_t len)
{
    dgxt_value_t v;
    if (text_value(mem_of(call), text, len, &v) != DGXT_OK) return nomem(call);
    set_out(call, v);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_return_value(dgx_tcl_call_t *call, dgx_tcl_value_t value)
{
    set_out(call, dgxt_ref(value.kind == DGXT_NONE ? dgxt_value_empty() : value));
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_return_bytes(dgx_tcl_call_t *call, const uint8_t *data, size_t len)
{
    dgxt_value_t v;
    if (dgxt_bytes_new(mem_of(call), data, len, &v) != DGXT_OK) return nomem(call);
    set_out(call, v);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_append_value(dgx_tcl_call_t *call, dgx_tcl_value_t value)
{
    dgxt_error_t err = {0};
    past_failure(call);
    dgxt_value_t r = call->out.kind == DGXT_NONE ? dgxt_value_empty() : call->out;
    call->out      = dgxt_value_none();
    dgxt_status_t st = dgxt_list_append(mem_of(call), &r, value, &err);
    if (st == DGXT_OK) {
        call->out = r;
        return DGX_TCL_OK;
    }
    /* a result set as text that is no list cannot take an element */
    dgxt_drop(mem_of(call), r);
    return failed(call, dgxt_fail_status(call->x, &r, &err), r);
}

dgxt_value_t *dgxt_append_room(dgx_tcl_call_t *call, size_t n)
{
    dgxt_error_t err = {0};
    past_failure(call);
    dgxt_value_t r         = call->out.kind == DGXT_NONE ? dgxt_value_empty() : call->out;
    call->out              = dgxt_value_none();
    const dgxt_status_t st = dgxt_list_unique(mem_of(call), &r, n, &err);
    if (st == DGXT_OK) {
        dgxt_value_t *const items = r.list->items + r.list->count;
        r.list->count += (uint32_t)n;
        call->out = r;
        return items;
    }
    dgxt_drop(mem_of(call), r);
    failed(call, dgxt_fail_status(call->x, &r, &err), r);
    return NULL;
}

dgx_tcl_status_t dgx_tcl_append_int(dgx_tcl_call_t *call, int32_t value)
{
    return dgx_tcl_append_value(call, dgxt_value_int(value));
}

dgx_tcl_status_t dgx_tcl_append_float(dgx_tcl_call_t *call, float value)
{
    return dgx_tcl_append_value(call, dgxt_value_float(value));
}

dgx_tcl_status_t dgx_tcl_append_bytes(dgx_tcl_call_t *call, const uint8_t *data, size_t len)
{
    dgxt_value_t v;
    if (dgxt_bytes_new(mem_of(call), data, len, &v) != DGXT_OK) return nomem(call);
    dgx_tcl_status_t st = dgx_tcl_append_value(call, v);
    dgxt_drop(mem_of(call), v);
    return st;
}

dgx_tcl_status_t dgx_tcl_append_str(dgx_tcl_call_t *call, const char *text, size_t len)
{
    dgxt_value_t v;
    if (text_value(mem_of(call), text, len, &v) != DGXT_OK) return nomem(call);
    dgx_tcl_status_t st = dgx_tcl_append_value(call, v);
    dgxt_drop(mem_of(call), v);
    return st;
}

/* ---- Errors ------------------------------------------------------------- */

dgx_tcl_status_t dgx_tcl_error(dgx_tcl_call_t *call, const char *text, size_t len)
{
    dgxt_value_t v;
    if (text_value(mem_of(call), text, len, &v) != DGXT_OK) return nomem(call);
    set_out(call, v);
    return DGX_TCL_ERROR;
}

/* a text being written: the bytes are counted first, then written where there is room */
typedef struct
{
    char  *out;
    size_t len;
} fmt_t;

static void fmt_put(fmt_t *f, const char *text, size_t len)
{
    if (f->out) memcpy(f->out + f->len, text, len);
    f->len += len;
}

static void fmt_pad(fmt_t *f, char ch, int n)
{
    for (; n > 0; n--)
        fmt_put(f, &ch, 1);
}

/* a field: a sign or a prefix, zeros up to a precision of digits, then the body, padded to the width */
static void fmt_field(fmt_t *f, const char *prefix, int zeros, const char *body, size_t len, int width, bool left, bool zero)
{
    size_t plen = strlen(prefix);
    int    pad  = width - (int)(plen + (size_t)zeros + len);
    if (!left && !zero) fmt_pad(f, ' ', pad);
    fmt_put(f, prefix, plen);
    if (!left && zero) fmt_pad(f, '0', pad);
    fmt_pad(f, '0', zeros);
    fmt_put(f, body, len);
    if (left) fmt_pad(f, ' ', pad);
}

/*
 * The text of the format with its arguments, as printf takes them: flags
 * - + space # 0, a width and a precision, given or *, the lengths hh h l ll
 * z j t L. %d %i %u %x %X %o, %c a character of Unicode, %s, %p; %f %e %g
 * and their capitals write a float as Tcl writes one, the precision taken
 * but not used. Each conversion takes its argument, so those after it stay
 * in step; one it does not know is written as it is.
 */
static COLD void fmt_text(fmt_t *f, const char *format, va_list ap)
{
    for (const char *p = format; *p; p++) {
        if (*p != '%') {
            fmt_put(f, p, 1);
            continue;
        }
        const char *start = p++;
        bool        left = false, zero = false, plus = false, space = false, alt = false;
        int         width = 0, prec = -1, lng = 0;
        for (;; p++) {
            if (*p == '-') left = true;
            else if (*p == '0') zero = true;
            else if (*p == '+') plus = true;
            else if (*p == ' ') space = true;
            else if (*p == '#') alt = true;
            else break;
        }
        if (*p == '*') {
            width = va_arg(ap, int);
            if (width < 0) left = true, width = -width;
            p++;
        } else
            while (*p >= '0' && *p <= '9')
                width = width * 10 + (*p++ - '0');
        if (*p == '.') {
            prec = 0;
            if (*++p == '*') {
                prec = va_arg(ap, int);
                p++;
            } else
                while (*p >= '0' && *p <= '9')
                    prec = prec * 10 + (*p++ - '0');
        }
        /* the length: 1 h, 2 hh, 3 l, 4 ll, 5 z, 6 j, 7 t, 8 L */
        if (*p == 'h') lng = p[1] == 'h' ? (p += 2, 2) : (p++, 1);
        else if (*p == 'l') lng = p[1] == 'l' ? (p += 2, 4) : (p++, 3);
        else if (*p == 'z' || *p == 'j' || *p == 't' || *p == 'L') lng = *p == 'z' ? 5 : *p == 'j' ? 6 : *p == 't' ? 7 : 8, p++;
        char        digits[24], *end = digits + sizeof digits, *at = end;
        const char *prefix = "";
        uint64_t    u      = 0;
        bool        neg    = false;
        unsigned    base   = 10;
        switch (*p) {
        case 'd':
        case 'i': {
            int64_t v = lng == 4 || lng == 6 ? va_arg(ap, long long)
                      : lng == 3             ? va_arg(ap, long)
                      : lng == 5 || lng == 7 ? (int64_t)va_arg(ap, ptrdiff_t)
                                             : va_arg(ap, int);
            if (lng == 1) v = (short)v;
            if (lng == 2) v = (signed char)v;
            neg    = v < 0;
            u      = neg ? 0 - (uint64_t)v : (uint64_t)v;
            prefix = neg ? "-" : plus ? "+" : space ? " " : "";
            break;
        }
        case 'u':
        case 'x':
        case 'X':
        case 'o':
            u = lng == 4 || lng == 6 ? va_arg(ap, unsigned long long)
              : lng == 3             ? va_arg(ap, unsigned long)
              : lng == 5 || lng == 7 ? va_arg(ap, size_t)
                                     : va_arg(ap, unsigned);
            if (lng == 1) u = (unsigned short)u;
            if (lng == 2) u = (unsigned char)u;
            base   = *p == 'o' ? 8 : *p == 'u' ? 10 : 16;
            prefix = alt && u ? (*p == 'o' ? "0" : *p == 'x' ? "0x" : *p == 'X' ? "0X" : "") : "";
            break;
        case 'p':
            u      = (uintptr_t)va_arg(ap, void *);
            base   = 16;
            prefix = "0x";
            break;
        case 'c': {
            char   ch[DGXT_UTF8_MAX];
            size_t n = dgxt_utf8_put((uint32_t)va_arg(ap, int), ch);
            fmt_field(f, "", 0, ch, n, width, left, false);
            continue;
        }
        case 's': {
            const char *t = va_arg(ap, const char *);
            if (!t) t = "(null)";
            size_t n = 0;
            while (t[n] && (prec < 0 || n < (size_t)prec))
                n++;
            fmt_field(f, "", 0, t, n, width, left, false);
            continue;
        }
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A': {
            /* as Tcl writes a float: the fewest digits that read back as it */
            char   num[DGXT_NUM_TEXT_MAX];
            double v = lng == 8 ? (double)va_arg(ap, long double) : va_arg(ap, double);
            size_t n = dgxt_num_float_text((float)v, num);
            bool   m = num[0] == '-';
            fmt_field(f, m ? "-" : plus ? "+" : space ? " " : "", 0, num + m, n - m, width, left, zero && v == v);
            continue;
        }
        case '%':
            fmt_put(f, "%", 1);
            continue;
        default:
            /* not a conversion it knows: written as it is */
            fmt_put(f, start, (size_t)(p - start) + (*p != 0));
            if (!*p) return;
            continue;
        }
        do
            *--at = "0123456789abcdef"[u % base] - (*p == 'X' && u % base > 9 ? 'a' - 'A' : 0);
        while (u /= base);
        if (prec == 0 && at == end - 1 && *at == '0') at = end;
        int zeros = prec > end - at ? prec - (int)(end - at) : 0;
        fmt_field(f, prefix, zeros, at, (size_t)(end - at), width, left, zero && prec < 0);
    }
}

/* the text of a format with its arguments as a value in *v, the empty string for none; false without memory */
static COLD bool format_value(dgxt_mem_t *m, dgxt_value_t *v, const char *format, va_list ap)
{
    fmt_t   f = {NULL, 0};
    va_list again;
    va_copy(again, ap);
    fmt_text(&f, format, ap);
    *v = dgxt_value_empty();
    if (!f.len) {
        va_end(again);
        return true;
    }
    dgxt_str_t *s = f.len < SIZE_MAX / 2 ? dgxt_str_alloc(m, f.len) : NULL;
    if (s) {
        f = (fmt_t){s->bytes, 0};
        fmt_text(&f, format, again);
        *v = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    }
    va_end(again);
    return s != NULL;
}

COLD dgx_tcl_status_t dgx_tcl_errorf(dgx_tcl_call_t *call, const char *format, ...)
{
    dgxt_value_t v;
    va_list      ap;
    va_start(ap, format);
    bool ok = format_value(mem_of(call), &v, format, ap);
    va_end(ap);
    if (!ok) return nomem(call);
    set_out(call, v);
    return DGX_TCL_ERROR;
}

COLD int32_t dgxt_failf(dgxt_ctx_t *x, dgxt_value_t *out, const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    bool ok = format_value(x->tcl->config.memory, out, format, ap);
    va_end(ap);
    return ok ? DGX_TCL_ERROR : dgxt_fail_nomem(out);
}

COLD dgx_tcl_status_t dgx_tcl_error_code(dgx_tcl_call_t *call, const char *message, const char *cls, const char *name, int32_t number)
{
    dgxt_mem_t  *m = mem_of(call);
    const char  *t = message ? message : name ? name : "";
    dgxt_value_t text, code, items[3] = {dgxt_value_empty(), dgxt_value_empty(), dgxt_value_int(number)};
    if (dgxt_str_new(m, t, strlen(t), &text) != DGXT_OK) return nomem(call);
    /* the -errorcode, a list: the class, the name, the number */
    bool ok = (!cls || dgxt_str_new(m, cls, strlen(cls), &items[0]) == DGXT_OK) &&
              (!name || dgxt_str_new(m, name, strlen(name), &items[1]) == DGXT_OK) && dgxt_list_new(m, items, 3, &code) == DGXT_OK;
    dgxt_drop(m, items[0]);
    dgxt_drop(m, items[1]);
    if (!ok) {
        dgxt_drop(m, text);
        return nomem(call);
    }
    dgxt_error_code_value(call->x, &text, DGXT_EC_CUSTOM, code);
    dgxt_drop(m, code);
    return failed(call, DGX_TCL_ERROR, text);
}

/* ---- References --------------------------------------------------------- */

/* a new reference to an object the interpreter holds from now on, with a name unless it is NULL, as the result */
static dgx_tcl_status_t new_ref(dgx_tcl_call_t *call, const char *name, size_t len, const dgx_tcl_type_t *type, void *object)
{
    dgxt_object_t *o;
    dgxt_value_t   r;
    size_t         n = len & ~DGX_TCL_CONST_FLAG;
    int32_t        c;
    switch (dgxt_object_new(call->tcl, type, object, name, len, DGXT_OBJECT_OWNED, &o)) {
    case DGXT_OBJECT_OK:
        /* the reference of the caller is that of the result */
        set_out(call, (dgxt_value_t){.kind = DGXT_REF, .ref = o});
        return DGX_TCL_OK;
    case DGXT_OBJECT_BAD_TYPE:
        c = dgxt_failf(call->x, &r, "a reference needs an object, and a type named by letters, digits and _");
        break;
    case DGXT_OBJECT_BAD_NAME:
        c = dgxt_failf(call->x, &r, "bad name \"%.*s\": %s", (int)dgxt_quote_limit(name, n), name, dgxt_ref_bad_name(name, n));
        dgxt_error_code(call->x, &r, DGXT_EC_REF_VALUE, NULL, 0, true);
        break;
    case DGXT_OBJECT_TAKEN:
        c = dgxt_failf(call->x, &r, "reference \"%.*s\" already exists", (int)dgxt_quote_limit(name, n), name);
        dgxt_error_code(call->x, &r, DGXT_EC_REF_EXISTS, NULL, 0, true);
        break;
    default:
        c = dgxt_fail_nomem(&r);
        break;
    }
    /* the object for which no reference could be made goes */
    if (object && type && type->release) type->release(object);
    return failed(call, c, r);
}

dgx_tcl_status_t dgx_tcl_return_ref(dgx_tcl_call_t *call, const dgx_tcl_type_t *type, void *object)
{
    return new_ref(call, NULL, 0, type, object);
}

dgx_tcl_status_t dgx_tcl_return_named_ref(dgx_tcl_call_t *call, const char *name, size_t len, const dgx_tcl_type_t *type, void *object)
{
    return new_ref(call, name ? name : "", name ? len : 0, type, object);
}

dgx_tcl_status_t dgxt_instance_attach(dgx_tcl_call_t *call, dgxt_object_t *o, void *object)
{
    dgxt_object_t *t = o->text.ref;
    dgxt_value_t   r;
    if (!object) return failed(call, dgxt_failf(call->x, &r, "an instance needs an object"), r);
    if (t->flags & DGXT_OBJECT_DEAD) {
        if (t->type->release) t->type->release(object);
        return failed(call, dgxt_failf(call->x, &r, "object deleted in constructor"), r);
    }
    /*
     * The result is the object, which holds its object in C from now on and lets it go by its type. It takes its number
     * now: a message dgx_tcl_method_post() put in the ring before, during the constructor or for an object at the same
     * address before, has a number no greater and never reaches it.
     */
    dgxt_object_unpend(o);
    t->made = dgxt_made_next(call->tcl);
    t->ptr  = object;
    t->flags |= DGXT_OBJECT_OWNED;
    t->refs++;
    set_out(call, (dgxt_value_t){.kind = DGXT_REF, .ref = t});
    return DGX_TCL_OK;
}

DGXT_RARE dgx_tcl_status_t dgx_tcl_return_instance(dgx_tcl_call_t *call, void *object)
{
    dgx_tcl_t     *tcl = call->tcl;
    dgxt_object_t *o   = NULL;
    dgxt_value_t   r;
    dgxt_text_t    t;
    int32_t        c;
    /* the path of the call, made pending when its words were converted, numbered by it */
    for (uint32_t i = 0; i < tcl->npending && !o; i++)
        if (tcl->pending[i]->made == call->id) o = tcl->pending[i];
    /* without a path there is no class, nor a type to let the object go by: it stays the function's */
    if (!o) return failed(call, dgxt_failf(call->x, &r, "no instance to make: the command has no word of the kind new"), r);
    /* the object in C of an object of a class of a module below the class, which only a build that keeps such classes has */
    if (o->flags & DGXT_OBJECT_ATTACH) return dgxt_build.cbase->made(call, o, object);
    dgxt_text_peek(o->text, &t);
    /* a path left out: no instance, and the object stays the function's, as the result is empty */
    if (!t.len) {
        set_out(call, dgxt_value_empty());
        return DGX_TCL_OK;
    }
    switch (dgxt_instance_make(o, object)) {
    case DGXT_OBJECT_OK:
        /* the result is the path, a reference to the instance */
        o->refs++;
        set_out(call, (dgxt_value_t){.kind = DGXT_REF, .ref = o});
        return DGX_TCL_OK;
    case DGXT_OBJECT_BAD_TYPE:
        c = dgxt_failf(call->x, &r, "an instance needs an object");
        break;
    case DGXT_OBJECT_TAKEN:
        c = dgxt_failf(call->x, &r, "\"%.*s\" already exists", (int)dgxt_quote_limit(t.bytes, t.len), t.bytes);
        dgxt_error_code(call->x, &r, DGXT_EC_REF_EXISTS, NULL, 0, true);
        break;
    default:
        c = dgxt_fail_nomem(&r);
        break;
    }
    /* the object for which no instance could be made goes */
    if (object && o->type->release) o->type->release(object);
    return failed(call, c, r);
}

dgx_tcl_status_t dgx_tcl_value_ref(dgx_tcl_call_t *call, dgx_tcl_value_t value, const dgx_tcl_type_t *type, void **object)
{
    dgxt_object_t *o;
    dgxt_value_t   r;
    int32_t        c = dgxt_object_find(call->x, type, value, &o, &r);
    if (c) return read_failed(call, c, r);
    /* an object of a class of a module is the interpreter's, no object of C, but one below a class in C, which holds one */
    if ((o->flags & DGXT_OBJECT_OO) && !o->cls) {
        dgxt_text_t t;
        if (dgxt_text_of(mem_of(call), value, &t) != DGXT_OK) return read_nomem(call);
        c = dgxt_fail(call->x, &r, "expected reference but \"", t.bytes, dgxt_quote_limit(t.bytes, t.len), "\" is an object of a class of a module");
        dgxt_error_code(call->x, &r, DGXT_EC_REF_VALUE, NULL, 0, true);
        return read_failed(call, c, r);
    }
    /* the object is held until the entry ends, whatever happens to the value */
    if (value.kind != DGXT_REF || value.ref != o) {
        o->refs++;
        if (!hold(call, (dgxt_value_t){.kind = DGXT_REF, .ref = o})) return read_nomem(call);
    }
    *object = o->ptr;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_ref_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t ref, const dgx_tcl_type_t *type)
{
    dgxt_object_t *o;
    dgxt_value_t   r;
    dgxt_text_t    t;
    int32_t        c = dgxt_object_find(call->x, type, ref, &o, &r);
    if (c) return failed(call, c, r);
    if (!(o->flags & DGXT_OBJECT_OWNED)) {
        if (dgxt_text_of(mem_of(call), ref, &t) != DGXT_OK) return nomem(call);
        c = dgxt_fail(call->x, &r, "\"", t.bytes, dgxt_quote_limit(t.bytes, t.len), "\" is the program's and cannot be destroyed");
        dgxt_error_code(call->x, &r, DGXT_EC_REF_LENT, NULL, 0, true);
        return failed(call, c, r);
    }
    dgxt_object_kill(o);
    return DGX_TCL_OK;
}

/* ---- Values ------------------------------------------------------------- */

dgx_tcl_str_t dgx_tcl_word_str(const dgx_tcl_value_t *w)
{
    dgxt_text_t t;
    /* a word of the kind any was given a text that stays */
    if (!dgxt_text_stays(*w) || !dgxt_text_peek(*w, &t)) return (dgx_tcl_str_t){"", 0};
    return (dgx_tcl_str_t){t.bytes, t.len};
}

dgx_tcl_bytes_t dgx_tcl_word_bytes(const dgx_tcl_value_t *w)
{
    dgxt_text_t t;
    if (w->kind == DGXT_BYTES) return (dgx_tcl_bytes_t){w->bytes->data, w->bytes->len};
    /* a word of the kind bytes was given a text of ASCII that stays */
    if (!dgxt_text_stays(*w) || !dgxt_text_peek(*w, &t)) return (dgx_tcl_bytes_t){(const uint8_t *)"", 0};
    return (dgx_tcl_bytes_t){(const uint8_t *)t.bytes, t.len};
}

dgx_tcl_ints_t dgx_tcl_word_ints(const dgx_tcl_value_t *w)
{
    /* the executor made bytes of the integers, aligned as the data of bytes is; none are the empty value */
    if (w->kind != DGXT_BYTES || !w->bytes->len) return (dgx_tcl_ints_t){NULL, 0};
    return (dgx_tcl_ints_t){(const int32_t *)(const void *)w->bytes->data, w->bytes->len / (uint32_t)sizeof(int32_t)};
}

dgx_tcl_str_t dgx_tcl_word_path(const dgx_tcl_value_t *w)
{
    dgxt_text_t t;
    /* the record of the path the executor made of the word, whose name is a string */
    if (w->kind != DGXT_REF || !dgxt_text_peek(w->ref->text, &t)) return dgx_tcl_word_str(w);
    return (dgx_tcl_str_t){t.bytes, t.len};
}

/* whether v, a word w of an old description, is what the word is when it is left out */
static bool is_default(dgx_tcl_call_t *call, const dgx_tcl_word_t *w, dgxt_value_t v)
{
    dgxt_value_t d, r;
    dgxt_text_t  t;
    const char  *def = w->def ? w->def : "";
    switch (w->kind) {
    case DGX_TCL_INT:
    case DGX_TCL_UINT32:
    case DGX_TCL_FLOAT:
    case DGX_TCL_BOOL:
    case DGX_TCL_ENUM:
    case DGX_TCL_INT64:
        d = dgxt_word_default(w);
        /* dgx_tclc checked the default of the description: its text is a word of its kind */
        if (dgxt_convert(call->x, w, &d, false, &r)) {
            dgxt_drop(mem_of(call), r);
            return false;
        }
        if (w->kind == DGX_TCL_INT64) {
            const bool same = dgxt_wide_get(d) == dgxt_wide_get(v);
            dgxt_drop(mem_of(call), d);
            return same;
        }
        return w->kind == DGX_TCL_FLOAT ? d.f == v.f : d.i == v.i;
    default:
        /* a text that cannot be made for want of memory: given, as a value that is no default is */
        return dgxt_text_of(mem_of(call), v, &t) == DGXT_OK && t.len == strlen(def) && !memcmp(t.bytes, def, t.len);
    }
}

/* the word given of the command now, for a call laid out by an old description of nold words */
static dgxt_value_t old_given(dgx_tcl_call_t *call, const dgx_tcl_value_t *words, const dgx_tcl_word_t *old, uint32_t nold,
                              const dgx_tcl_command_t *now, const uint8_t *from)
{
    uint32_t mask = 0, given = nold;
    for (uint32_t j = 0; j < nold; j++)
        if (old[j].kind == DGX_TCL_GIVEN) given = j;
    for (uint32_t j = 0, bit = 0; j < nold; j++) {
        if (!(old[j].flags & DGX_TCL_WORD_OPTION)) continue;
        bool is = given < nold ? (uint32_t)words[given].i >> bit & 1 : !is_default(call, &old[j], words[j]);
        bit++;
        if (!is) continue;
        for (uint32_t i = 0, at = 0; i < now->nwords; i++) {
            if (!(now->words[i].flags & DGX_TCL_WORD_OPTION)) continue;
            if (from[i] == j) mask |= (uint32_t)1 << at;
            at++;
        }
    }
    return dgxt_value_int((int32_t)mask);
}

dgx_tcl_status_t dgx_tcl_call_old(dgx_tcl_call_t *call, const dgx_tcl_value_t *words, const dgx_tcl_word_t *old, uint32_t nold,
                                  const dgx_tcl_command_t *now, const uint8_t *from, dgx_tcl_value_t *laid)
{
    dgx_tcl_status_t st = DGX_TCL_OK;
    dgxt_value_t     r;
    uint32_t         n = 0;
    for (; n < now->nwords && st == DGX_TCL_OK; n++) {
        const dgx_tcl_word_t *w = &now->words[n];
        if (w->kind == DGX_TCL_GIVEN) {
            laid[n] = old_given(call, words, old, nold, now, from);
        } else if (from[n] == DGX_TCL_WORD_ADDED) {
            laid[n]   = dgxt_word_default(w);
            int32_t c = dgxt_convert(call->x, w, &laid[n], false, &r);
            if (!c) continue;
            dgxt_drop(mem_of(call), laid[n]);
            laid[n] = dgxt_value_empty();
            /* the entry that cancels the command reaches its function all the same, for it to let go of what it holds */
            if (call->entry == DGX_TCL_ENTRY_CANCEL) {
                dgxt_drop(mem_of(call), r);
                continue;
            }
            set_out(call, r);
            st = (dgx_tcl_status_t)c;
        } else {
            const dgx_tcl_word_t *was = &old[from[n]];
            laid[n]                   = words[from[n]];
            if (was->kind == DGX_TCL_INT && w->kind == DGX_TCL_FLOAT) laid[n] = dgxt_value_float((float)laid[n].i);
            if (was->kind == DGX_TCL_ENUM && w->kind == DGX_TCL_ENUM) {
                const char *value = was->values;
                for (int32_t i = laid[n].i; i > 0; i--)
                    value += strlen(value) + 1;
                laid[n] = dgxt_value_int(dgxt_cdesc_enum_find(w, value, strlen(value)));
            }
        }
    }
    if (st == DGX_TCL_OK) st = now->fn(call, laid);
    while (n--)
        if (from[n] == DGX_TCL_WORD_ADDED) dgxt_drop(mem_of(call), laid[n]);
    return st;
}

DGXT_STEP size_t dgx_tcl_list_count(dgx_tcl_list_t list)
{
    return dgxt_is_list(list.value) ? dgxt_list_count(list.value) : 0;
}

dgx_tcl_value_t dgx_tcl_list_item(dgx_tcl_list_t list, size_t i)
{
    if (!dgxt_is_list(list.value) || i >= dgxt_list_count(list.value)) return dgxt_value_empty();
    return dgxt_list_item(list.value, i);
}

/* v read as a word of the kind of w, as a command in C gets one: the error Tcl gives for one that is not */
/* dgxt_convert() outside a command, in a context of its own that takes the code of an error */
static __attribute__((noinline)) int32_t convert_own(dgx_tcl_t *tcl, const dgx_tcl_word_t *w, dgxt_value_t *as, dgxt_value_t *r)
{
    dgxt_ctx_t own;
    dgxt_ctx_own(tcl, &own);
    int32_t c = dgxt_convert(&own, w, as, false, r);
    dgxt_ctx_own_end(&own);
    return c;
}

/* v read as a word of the kind of w, as a command gets one: the error set in call, or only returned when it is NULL */
dgx_tcl_status_t dgxt_read_word(dgx_tcl_t *tcl, dgx_tcl_call_t *call, const dgx_tcl_word_t *w, dgx_tcl_value_t v, dgxt_value_t *as)
{
    dgxt_value_t r;
    *as       = dgxt_ref(v);
    int32_t c = call ? dgxt_convert(call->x, w, as, false, &r) : convert_own(tcl, w, as, &r);
    if (!c) return DGX_TCL_OK;
    dgxt_drop(tcl->config.memory, *as);
    if (call) return read_failed(call, c, r);
    dgxt_drop(tcl->config.memory, r);
    return (dgx_tcl_status_t)c;
}

static const dgx_tcl_word_t int_word = {.kind = DGX_TCL_INT}, float_word = {.kind = DGX_TCL_FLOAT}, bool_word = {.kind = DGX_TCL_BOOL};

dgx_tcl_status_t dgx_tcl_value_int(dgx_tcl_call_t *call, dgx_tcl_value_t v, int32_t *value)
{
    dgxt_value_t     a;
    dgx_tcl_status_t st = dgxt_read_word(call->tcl, call, &int_word, v, &a);
    if (st == DGX_TCL_OK) *value = a.i;
    return st;
}

dgx_tcl_status_t dgx_tcl_value_float(dgx_tcl_call_t *call, dgx_tcl_value_t v, float *value)
{
    dgxt_value_t     a;
    dgx_tcl_status_t st = dgxt_read_word(call->tcl, call, &float_word, v, &a);
    if (st == DGX_TCL_OK) *value = a.f;
    return st;
}

dgx_tcl_status_t dgx_tcl_value_bool(dgx_tcl_call_t *call, dgx_tcl_value_t v, bool *value)
{
    dgxt_value_t     a;
    dgx_tcl_status_t st = dgxt_read_word(call->tcl, call, &bool_word, v, &a);
    if (st == DGX_TCL_OK) *value = a.i;
    return st;
}

/* the text of a value: a value whose text has no place of its own, a number or what holds one, gets a string held in a list; false without memory */
static bool value_text(dgxt_mem_t *m, dgxt_value_t *held, dgx_tcl_value_t v, dgx_tcl_str_t *str)
{
    dgxt_text_t  t;
    dgxt_value_t s;
    if (!dgxt_text_stays(v)) {
        if (dgxt_text_of(m, v, &t) != DGXT_OK || dgxt_str_new(m, t.bytes, t.len, &s) != DGXT_OK) return false;
        if (!hold_in(m, held, dgxt_ref(s))) {
            dgxt_drop(m, s);
            return false;
        }
        dgxt_drop(m, s);
        v = s;
    }
    if (dgxt_text_of(m, v, &t) != DGXT_OK) return false;
    *str = (dgx_tcl_str_t){t.bytes, t.len};
    return true;
}

dgx_tcl_status_t dgx_tcl_value_str(dgx_tcl_call_t *call, dgx_tcl_value_t v, dgx_tcl_str_t *str)
{
    return value_text(mem_of(call), &call->held, v, str) ? DGX_TCL_OK : read_nomem(call);
}

dgx_tcl_status_t dgx_tcl_value_bytes(dgx_tcl_call_t *call, dgx_tcl_value_t v, dgx_tcl_bytes_t *bytes)
{
    static const dgx_tcl_word_t bytes_word = {.kind = DGX_TCL_BYTES};
    dgxt_value_t                a;
    if (dgxt_read_word(call->tcl, call, &bytes_word, v, &a) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* bytes made of the value are the call's */
    if (!keep_made(call, v, &a)) return read_nomem(call);
    *bytes = dgx_tcl_word_bytes(&a);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_value_list(dgx_tcl_call_t *call, dgx_tcl_value_t v, dgx_tcl_list_t *list)
{
    dgxt_error_t err = {0};
    dgxt_value_t l   = dgxt_ref(v), r;
    if (dgxt_list_get(mem_of(call), &l, &err) != DGXT_OK) {
        dgxt_drop(mem_of(call), l);
        return read_failed(call, dgxt_fail_status(call->x, &r, &err), r);
    }
    if (!keep_made(call, v, &l)) return read_nomem(call);
    list->value = l;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_list_int(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t i, int32_t *value)
{
    return dgx_tcl_value_int(call, dgx_tcl_list_item(list, i), value);
}

dgx_tcl_status_t dgx_tcl_list_float(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t i, float *value)
{
    return dgx_tcl_value_float(call, dgx_tcl_list_item(list, i), value);
}

dgx_tcl_status_t dgx_tcl_list_bool(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t i, bool *value)
{
    return dgx_tcl_value_bool(call, dgx_tcl_list_item(list, i), value);
}

/* the dictionary a value reads as, held by the call, and the pair of a key in *pos, DGXT_DICT_NONE when it has none */
static dgx_tcl_status_t dict_find(dgx_tcl_call_t *call, dgx_tcl_value_t v, const char *key, dgxt_value_t *dict, size_t *pos)
{
    dgxt_error_t  err = {0};
    dgxt_value_t  d   = dgxt_ref(v), r;
    dgxt_status_t st  = dgxt_dict_get(mem_of(call), &d, &err);
    if (st != DGXT_OK) {
        dgxt_drop(mem_of(call), d);
        return read_failed(call, dgxt_fail_status(call->x, &r, &err), r);
    }
    if (!keep_made(call, v, &d)) return read_nomem(call);
    *dict = d;
    if (dgxt_dict_find(mem_of(call), d, dgxt_value_ctext(key, (uint32_t)strlen(key)), pos) != DGXT_OK) return read_nomem(call);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_dict_get(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key, dgx_tcl_value_t *value)
{
    dgxt_value_t d, r;
    size_t       pos;
    if (dict_find(call, dict, key, &d, &pos) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (pos == DGXT_DICT_NONE) {
        int32_t c = dgxt_fail(call->x, &r, "key \"", key, strlen(key), "\" not known in dictionary");
        dgxt_error_code(call->x, &r, DGXT_EC_DICT_KEY, key, strlen(key), false);
        return read_failed(call, c, r);
    }
    *value = dgxt_dict_value(d, pos);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_dict_int(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key, int32_t *value)
{
    dgx_tcl_value_t v;
    if (dgx_tcl_dict_get(call, dict, key, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_value_int(call, v, value);
}

dgx_tcl_status_t dgx_tcl_dict_float(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key, float *value)
{
    dgx_tcl_value_t v;
    if (dgx_tcl_dict_get(call, dict, key, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_value_float(call, v, value);
}

bool dgx_tcl_dict_exists(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key)
{
    dgxt_ctx_t  *x = call->x;
    dgxt_value_t d, before = call->failure, detail = dgxt_ref(x->edetail);
    size_t       pos;
    uint8_t      ecode = x->ecode;
    bool         coded = x->ecode_set;
    bool         found = dict_find(call, dict, key, &d, &pos) == DGX_TCL_OK;
    if (!found) {
        /* no dictionary is no key: the error is not the command's, nor its code */
        call->failure = before;
        dgxt_drop(mem_of(call), x->edetail);
        x->edetail  = dgxt_ref(detail);
        x->ecode    = ecode;
        x->ecode_set = coded;
    }
    dgxt_drop(mem_of(call), detail);
    return found && pos != DGXT_DICT_NONE;
}

dgx_tcl_status_t dgx_tcl_callback_start(dgx_tcl_t *tcl, dgx_tcl_callback_t callback, int32_t value)
{
    return dgxt_callback_start(tcl, callback.value, dgxt_value_int(value));
}

dgx_tcl_status_t dgx_tcl_callback_start_float(dgx_tcl_t *tcl, dgx_tcl_callback_t callback, float value)
{
    return dgxt_callback_start(tcl, callback.value, dgxt_value_float(value));
}

dgx_tcl_status_t dgx_tcl_callback_start_str(dgx_tcl_t *tcl, dgx_tcl_callback_t callback, const char *text, size_t len)
{
    dgxt_value_t v;
    if (text_value(tcl->config.memory, text, len, &v) != DGXT_OK) {
        dgxt_tell_error(tcl, "out of memory", "", 0, "out of memory");
        return DGX_TCL_ERROR;
    }
    return dgxt_callback_start(tcl, callback.value, v);
}

dgx_tcl_value_t dgx_tcl_value_keep(dgx_tcl_t *tcl, dgx_tcl_value_t v)
{
    (void)tcl;
    return dgxt_ref(v);
}

void dgx_tcl_value_release(dgx_tcl_t *tcl, dgx_tcl_value_t *v)
{
    dgxt_drop(tcl->config.memory, *v);
    *v = dgxt_value_empty();
}

/* ---- Variables ---------------------------------------------------------- */

/*
 * The calls on variables take the interpreter: inside a command its call
 * runs, which takes an error and holds a value read; outside a command an
 * error is only returned, and a value read is held by the interpreter
 * until the function of the watch that read it returns, or else until the
 * next dgx_tcl_step().
 */

/* an error of a read of a variable, as read_failed() keeps one inside a command; of a write too, which sets it */
static dgx_tcl_status_t var_failed(dgx_tcl_t *tcl, int32_t code, dgxt_value_t v, bool read)
{
    if (tcl->call) return read ? read_failed(tcl->call, code, v) : failed(tcl->call, code, v);
    dgxt_drop(tcl->config.memory, v);
    return (dgx_tcl_status_t)code;
}

static dgx_tcl_status_t var_nomem(dgx_tcl_t *tcl, bool read)
{
    if (!tcl->call) return DGX_TCL_ERROR;
    return read ? read_nomem(tcl->call) : nomem(tcl->call);
}

static dgxt_value_t *var_held(dgx_tcl_t *tcl)
{
    return tcl->call ? &tcl->call->held : &tcl->held;
}

dgx_tcl_status_t dgx_tcl_var_get(dgx_tcl_t *tcl, dgx_tcl_var_t var, dgx_tcl_value_t *value)
{
    dgxt_value_t r;
    int32_t      c = dgxt_cvar_op(tcl, &var, DGXT_VAR_LOAD, NULL, 0, &r);
    if (c) return var_failed(tcl, c, r, true);
    /* valid until the entry ends, or the watch returns, whatever writes the variable meanwhile */
    if (!hold_in(tcl->config.memory, var_held(tcl), dgxt_ref(r))) {
        dgxt_drop(tcl->config.memory, r);
        return var_nomem(tcl, true);
    }
    dgxt_drop(tcl->config.memory, r);
    *value = r;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_var_int(dgx_tcl_t *tcl, dgx_tcl_var_t var, int32_t *value)
{
    dgx_tcl_value_t v;
    dgxt_value_t    a;
    if (dgx_tcl_var_get(tcl, var, &v) != DGX_TCL_OK || dgxt_read_word(tcl, tcl->call, &int_word, v, &a) != DGX_TCL_OK) return DGX_TCL_ERROR;
    *value = a.i;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_var_float(dgx_tcl_t *tcl, dgx_tcl_var_t var, float *value)
{
    dgx_tcl_value_t v;
    dgxt_value_t    a;
    if (dgx_tcl_var_get(tcl, var, &v) != DGX_TCL_OK || dgxt_read_word(tcl, tcl->call, &float_word, v, &a) != DGX_TCL_OK) return DGX_TCL_ERROR;
    *value = a.f;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_var_bool(dgx_tcl_t *tcl, dgx_tcl_var_t var, bool *value)
{
    dgx_tcl_value_t v;
    dgxt_value_t    a;
    if (dgx_tcl_var_get(tcl, var, &v) != DGX_TCL_OK || dgxt_read_word(tcl, tcl->call, &bool_word, v, &a) != DGX_TCL_OK) return DGX_TCL_ERROR;
    *value = a.i;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_var_str(dgx_tcl_t *tcl, dgx_tcl_var_t var, dgx_tcl_str_t *str)
{
    dgx_tcl_value_t v;
    if (dgx_tcl_var_get(tcl, var, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return value_text(tcl->config.memory, var_held(tcl), v, str) ? DGX_TCL_OK : var_nomem(tcl, true);
}

dgx_tcl_status_t dgx_tcl_var_set(dgx_tcl_t *tcl, dgx_tcl_var_t var, dgx_tcl_value_t value)
{
    dgxt_value_t r;
    int32_t      c = dgxt_cvar_op(tcl, &var, DGXT_VAR_STORE, &value, 1, &r);
    if (c) return var_failed(tcl, c, r, false);
    dgxt_drop(tcl->config.memory, r);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_var_set_int(dgx_tcl_t *tcl, dgx_tcl_var_t var, int32_t value)
{
    return dgx_tcl_var_set(tcl, var, dgxt_value_int(value));
}

dgx_tcl_status_t dgx_tcl_var_set_float(dgx_tcl_t *tcl, dgx_tcl_var_t var, float value)
{
    return dgx_tcl_var_set(tcl, var, dgxt_value_float(value));
}

dgx_tcl_status_t dgx_tcl_var_set_str(dgx_tcl_t *tcl, dgx_tcl_var_t var, const char *text, size_t len)
{
    dgxt_value_t v;
    if (text_value(tcl->config.memory, text, len, &v) != DGXT_OK) return var_nomem(tcl, false);
    dgx_tcl_status_t st = dgx_tcl_var_set(tcl, var, v);
    dgxt_drop(tcl->config.memory, v);
    return st;
}

dgx_tcl_status_t dgx_tcl_var_keep(dgx_tcl_call_t *call, dgx_tcl_var_t *var)
{
    dgxt_value_t r;
    int32_t      c = dgxt_cvar_keep(call, var, &r);
    return c ? failed(call, c, r) : DGX_TCL_OK;
}

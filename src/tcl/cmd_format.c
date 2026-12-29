/*
 * cmd_format.c
 *
 *  The format and scan commands of the Tcl interpreter at run time. Floats
 *  are printed with no help from the C library: a float is a whole number
 *  of binary fractions, so its exact decimal digits are found with integers
 *  and then rounded to the places the conversion asks for, ties to even as
 *  C does.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

#define MEM(x) ((x)->tcl->config.memory)

static int32_t text_of(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_text_of(MEM(x), v, t) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

static int32_t fail_text(dgxt_ctx_t *x, dgxt_value_t *out, const char *message)
{
    return dgxt_fail(x, out, message, NULL, 0, NULL);
}

/* the code of an error of the format of format or scan in *out, TCL FORMAT and a word, as Tcl gives it */
static int32_t format_code(dgxt_ctx_t *x, dgxt_value_t *out, int32_t c, const char *code)
{
    dgxt_error_code_value(x, out, DGXT_EC_CUSTOM, dgxt_value_ctext(code, (uint32_t)strlen(code)));
    return c;
}

/* an error of the format of format or scan, of a fixed message and its code */
static int32_t fail_format(dgxt_ctx_t *x, dgxt_value_t *out, const char *message, const char *code)
{
    return format_code(x, out, fail_text(x, out, message), code);
}

/* ---- The exact digits of a float ----------------------------------------- */

/* the most digits of a float: 2^-149 has 105, the largest ones 39; 24 bits times 5^149 fit 12 words */
#define DEC_MAX  128
#define BN_WORDS 14

typedef struct
{
    uint32_t w[BN_WORDS]; /* least significant word first */
    int      n;
} bn_t;

static void bn_mul(bn_t *a, uint32_t m)
{
    uint64_t carry = 0;
    for (int i = 0; i < a->n; i++) {
        uint64_t t = (uint64_t)a->w[i] * m + carry;
        a->w[i]    = (uint32_t)t;
        carry      = t >> 32;
    }
    if (carry) a->w[a->n++] = (uint32_t)carry;
}

static uint32_t bn_div(bn_t *a, uint32_t d)
{
    uint64_t rem = 0;
    for (int i = a->n - 1; i >= 0; i--) {
        uint64_t t = (rem << 32) | a->w[i];
        a->w[i]    = (uint32_t)(t / d);
        rem        = t % d;
    }
    while (a->n && !a->w[a->n - 1])
        a->n--;
    return (uint32_t)rem;
}

/*
 * A positive number as decimal digits: d[0] to d[nd - 1], no trailing zero,
 * and the decimal point after the first `point` of them, which may be
 * negative or past the digits. Zero has no digits.
 */
typedef struct
{
    char d[DEC_MAX];
    int  nd;
    int  point;
} dec_t;

/* the exact value of a finite float that is not negative */
static void dec_from_float(dec_t *dec, float f)
{
    uint32_t bits;
    memcpy(&bits, &f, sizeof bits);
    uint32_t frac = bits & 0x7fffffu;
    int      exp  = (int)(bits >> 23 & 0xff);
    dec->nd = dec->point = 0;
    if (!exp && !frac) return;
    uint32_t mant = exp ? frac | 0x800000u : frac;
    int      e    = exp ? exp - 150 : -149;
    /* value = mant * 2^e; for e < 0 it is mant * 5^-e / 10^-e, whole digits when mant is odd */
    while (e < 0 && !(mant & 1))
        mant >>= 1, e++;
    bn_t a     = {{mant}, 1};
    int  scale = 0;
    if (e >= 0) {
        for (; e >= 16; e -= 16)
            bn_mul(&a, 1u << 16);
        if (e) bn_mul(&a, 1u << e);
    } else {
        scale = -e;
        for (e = scale; e >= 13; e -= 13)
            bn_mul(&a, 1220703125u); /* 5^13 */
        for (; e > 0; e--)
            bn_mul(&a, 5);
    }
    char tmp[DEC_MAX];
    int  n = 0;
    while (a.n) {
        uint32_t r = bn_div(&a, 1000000000u);
        for (int i = 0; i < 9; i++, r /= 10)
            tmp[n++] = (char)('0' + r % 10);
    }
    while (n && tmp[n - 1] == '0')
        n--;
    for (int i = 0; i < n; i++)
        dec->d[i] = tmp[n - 1 - i];
    dec->nd    = n;
    dec->point = n - scale;
    while (dec->nd && dec->d[dec->nd - 1] == '0')
        dec->nd--;
}

/* keeps the first `keep` digits, rounded to the nearest, a tie going to the even digit; more or fewer digits may come of a carry */
static void dec_round(dec_t *dec, int keep)
{
    if (keep >= dec->nd) return;
    if (keep < 0) {
        dec->nd = 0;
        return;
    }
    int  next = dec->d[keep] - '0';
    bool up   = next > 5;
    if (next == 5) {
        for (int i = keep + 1; i < dec->nd && !up; i++)
            up = dec->d[i] != '0';
        if (!up) up = keep > 0 && (dec->d[keep - 1] - '0') & 1; /* an exact tie */
    }
    dec->nd = keep;
    if (up) {
        int i = keep - 1;
        while (i >= 0 && dec->d[i] == '9')
            i--;
        if (i < 0) {
            dec->d[0] = '1';
            dec->nd   = 1;
            dec->point++;
        } else {
            dec->d[i]++;
            dec->nd = i + 1;
        }
    }
    while (dec->nd && dec->d[dec->nd - 1] == '0')
        dec->nd--;
}

/* ---- Output with padding -------------------------------------------------- */

/* count bytes c: once memory has failed the rest is not written, which a width of 2^31 would spend seconds on */
static void put_fill(dgxt_sink_t *s, char c, size_t count)
{
    char block[16];
    memset(block, c, sizeof block);
    for (; count >= sizeof block && !s->fail; count -= sizeof block)
        dgxt_sink_put(s, block, sizeof block);
    if (count) dgxt_sink_put(s, block, count);
}

/* digit number i of a decimal, '0' outside its digits */
static char dec_digit(const dec_t *dec, int i)
{
    return i >= 0 && i < dec->nd ? dec->d[i] : '0';
}

/* count digits from number from on: the zeros after the last digit written as fill, a precision of 2^31 as a width */
static void put_dec_digits(dgxt_sink_t *s, const dec_t *dec, int from, int count)
{
    int i = 0;
    for (; i < count && from + i < dec->nd && !s->fail; i++) {
        char c = dec_digit(dec, from + i);
        dgxt_sink_put(s, &c, 1);
    }
    if (i < count) put_fill(s, '0', (size_t)(count - i));
}

/* how a float is written: f is 0.ddd, e is d.ddde+xx */
typedef struct
{
    bool e;
    int  prec;
    bool alt; /* the point stays when no digit follows it */
} float_style_t;

static int exp_of(const dec_t *dec)
{
    return dec->nd ? dec->point - 1 : 0;
}

static size_t style_len(const dec_t *dec, const float_style_t *st)
{
    size_t n = (size_t)st->prec + (st->prec > 0 || st->alt ? 1 : 0);
    if (!st->e) return n + (size_t)(dec->nd && dec->point > 0 ? dec->point : 1);
    int ex = exp_of(dec);
    if (ex < 0) ex = -ex;
    return n + 1 + 1 + 1 + (ex >= 100 ? 3 : 2);
}

static void put_style(dgxt_sink_t *s, const dec_t *dec, const float_style_t *st, bool upper)
{
    if (!st->e) {
        if (dec->nd && dec->point > 0) put_dec_digits(s, dec, 0, dec->point);
        else dgxt_sink_put(s, "0", 1);
        if (st->prec > 0 || st->alt) dgxt_sink_put(s, ".", 1);
        put_dec_digits(s, dec, dec->point, st->prec);
        return;
    }
    put_dec_digits(s, dec, 0, 1);
    if (st->prec > 0 || st->alt) dgxt_sink_put(s, ".", 1);
    put_dec_digits(s, dec, 1, st->prec);
    int  ex = exp_of(dec);
    char buf[5];
    int  n   = 0;
    buf[n++] = upper ? 'E' : 'e';
    buf[n++] = ex < 0 ? '-' : '+';
    if (ex < 0) ex = -ex;
    if (ex >= 100) buf[n++] = (char)('0' + ex / 100);
    buf[n++] = (char)('0' + ex / 10 % 10);
    buf[n++] = (char)('0' + ex % 10);
    dgxt_sink_put(s, buf, (size_t)n);
}

/* ---- format ----------------------------------------------------------------- */

typedef struct
{
    bool left, alt, space, plus, zero;
    int  width; /* 0: none */
    int  prec;  /* -1: none */
    bool is_short;
} spec_t;

/* the padding of a field of len characters: spaces, or the zeros of the 0 flag, on the side the - flag says */
static void put_text_field(dgxt_sink_t *s, const spec_t *sp, const char *text, size_t bytes, size_t chars)
{
    size_t pad  = sp->width > 0 && (size_t)sp->width > chars ? (size_t)sp->width - chars : 0;
    char   fill = sp->zero ? '0' : ' ';
    if (!sp->left) put_fill(s, fill, pad);
    dgxt_sink_put(s, text, bytes);
    if (sp->left) put_fill(s, fill, pad);
}

/* an integer in digits, with its sign or prefix, as Tcl lays out the field */
static void put_int_field(dgxt_sink_t *s, const spec_t *sp, const char *prefix, const char *digits, size_t ndigits)
{
    size_t plen = strlen(prefix), zeros = 0, total;
    if (sp->prec >= 0 && (size_t)sp->prec > ndigits) zeros = (size_t)sp->prec - ndigits;
    total      = plen + zeros + ndigits;
    size_t pad = sp->width > 0 && (size_t)sp->width > total ? (size_t)sp->width - total : 0;
    if (sp->zero && sp->prec < 0) zeros += pad, pad = 0;
    if (!sp->left) put_fill(s, ' ', pad);
    dgxt_sink_put(s, prefix, plen);
    put_fill(s, '0', zeros);
    dgxt_sink_put(s, digits, ndigits);
    if (sp->left) put_fill(s, ' ', pad);
}

/* one integer conversion: d i u o x X b */
static void put_integer(dgxt_sink_t *s, const spec_t *sp, char conv, int32_t value, const dgxt_value_t *wide)
{
    char     digits[66];
    char     prefix[3] = "";
    size_t   n = 0, np = 0;
    uint32_t u;
    unsigned base = conv == 'o' ? 8 : conv == 'x' || conv == 'X' ? 16 : conv == 'b' ? 2 : 10;
    if (conv == 'd' || conv == 'i') {
        int32_t v = sp->is_short ? (int16_t)value : value;
        u         = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
        if (v < 0) prefix[np++] = '-';
        else if (sp->plus) prefix[np++] = '+';
        else if (sp->space) prefix[np++] = ' ';
    } else {
        u = sp->is_short ? (uint16_t)value : (uint32_t)value;
    }
    char tmp[66];
    if (wide && !sp->is_short) {
        /* an int64_t, in groups of digits that divide in 32 bits: 9 of base 10, 6 of 16 or 8, 24 of 2 */
        const int64_t  v    = dgxt_wide_get(*wide);
        const bool     neg  = base == 10 && conv != 'u' && v < 0;
        const uint32_t part = base == 10 ? 1000000000u : base == 8 ? 1u << 18 : 1u << 24;
        const size_t   each = base == 10 ? 9 : base == 2 ? 24 : 6;
        uint64_t       rest = neg ? 0 - (uint64_t)v : (uint64_t)v;
        if (base == 10 && conv != 'u') {
            np = 0;
            if (neg || sp->plus || sp->space) prefix[np++] = neg ? '-' : sp->plus ? '+' : ' ';
        }
        while (rest >= part) {
            uint32_t low = (uint32_t)(rest % part);
            rest /= part;
            for (size_t i = 0; i < each; i++, low /= base) {
                const unsigned dgt = low % base;
                tmp[n++]           = (char)(dgt < 10 ? '0' + dgt : (conv == 'X' ? 'A' : 'a') + dgt - 10);
            }
        }
        u = (uint32_t)rest;
    }
    do {
        unsigned dgt = u % base;
        tmp[n++]     = (char)(dgt < 10 ? '0' + dgt : (conv == 'X' ? 'A' : 'a') + dgt - 10);
        u /= base;
    } while (u);
    for (size_t i = 0; i < n; i++)
        digits[i] = tmp[n - 1 - i];
    if (sp->alt) {
        if (conv == 'x' || conv == 'X') prefix[np++] = '0', prefix[np++] = conv;
        else if (conv == 'b') prefix[np++] = '0', prefix[np++] = 'b';
        else if (conv == 'o' && digits[0] != '0') prefix[np++] = '0';
    }
    prefix[np] = 0;
    /* a precision pads the digits, so the octal 0 of # may be one of them */
    if (conv == 'o' && sp->alt && sp->prec >= 0 && (size_t)sp->prec > n) prefix[0] = 0;
    put_int_field(s, sp, prefix, digits, n);
}

/* one float conversion: e E f g G; the value is finite */
static void put_float(dgxt_sink_t *s, const spec_t *sp, char conv, float f)
{
    bool neg     = (f < 0) || (f == 0 && memcmp(&f, &(float){0}, sizeof f) != 0);
    char sign[2] = "";
    if (neg) sign[0] = '-';
    else if (sp->plus) sign[0] = '+';
    else if (sp->space) sign[0] = ' ';
    dec_t dec;
    dec_from_float(&dec, neg ? -f : f);
    int           prec = sp->prec < 0 ? 6 : sp->prec;
    float_style_t st   = {.alt = sp->alt};
    char          lc   = (char)(conv | 0x20);
    if (lc == 'f') {
        dec_round(&dec, dec.point + prec);
        st.prec = prec;
    } else if (lc == 'e') {
        dec_round(&dec, prec + 1);
        st.e    = true;
        st.prec = prec;
    } else {
        int p = prec ? prec : 1;
        dec_round(&dec, p);
        int ex = exp_of(&dec);
        if (ex < -4 || ex >= p) {
            st.e    = true;
            st.prec = sp->alt ? p - 1 : (dec.nd > 1 ? dec.nd - 1 : 0);
        } else {
            st.prec = sp->alt ? p - 1 - ex : (dec.nd > dec.point ? dec.nd - dec.point : 0);
        }
    }
    size_t body = style_len(&dec, &st), slen = strlen(sign), total = slen + body;
    size_t pad = sp->width > 0 && (size_t)sp->width > total ? (size_t)sp->width - total : 0;
    if (!sp->left && !sp->zero) put_fill(s, ' ', pad);
    dgxt_sink_put(s, sign, slen);
    if (!sp->left && sp->zero) put_fill(s, '0', pad);
    put_style(s, &dec, &st, conv == 'E' || conv == 'G');
    if (sp->left) put_fill(s, ' ', pad);
}

/* the number a word is for e, f and g: an error when it is none, or NaN */
static int32_t get_float(dgxt_ctx_t *x, dgxt_value_t v, float *f, dgxt_value_t *out)
{
    dgxt_num_t num;
    switch (dgxt_num_of(v, &num)) {
    case DGXT_NUM_INT:
        *f = (float)num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_FLOAT:
        if (num.f != num.f) {
            int32_t c = fail_text(x, out, dgxt_num_status_text(DGXT_NUM_ERR_NAN));
            dgxt_error_code(x, out, DGXT_EC_NAN, NULL, 0, true);
            return c;
        }
        *f = num.f;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        if (!DGXT_IS_WIDE(v.kind)) return dgxt_fail_overflow(x, out);
        *f = (float)dgxt_wide_get(v);
        return DGX_TCL_OK;
    default:
        return dgxt_fail_quoted(x, out, "expected floating-point number but got \"", v, "\"", DGXT_EC_NUMBER, false);
    }
}

/* the integer a word is for the conversions that print an unsigned number: 32 bits, from -2^31 to 2^32 - 1 */
static int32_t get_bits(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_value_t *out)
{
    dgxt_text_t t;
    dgxt_num_t  num;
    int32_t     c = text_of(x, v, &t, out);
    if (c) return c;
    switch (dgxt_num_parse_u32(t.bytes, t.len, &num)) {
    case DGXT_NUM_INT:
        *i = num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        return dgxt_fail_overflow(x, out);
    default:
        return dgxt_fail_quoted(x, out, "expected integer but got \"", v, "\"", DGXT_EC_NUMBER, false);
    }
}

/* the integer a word is for d and i, whose error has the code TCL VALUE NUMBER, where c, * and .* give TCL VALUE INTEGER */
static int32_t get_number(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_value_t *out)
{
    dgxt_num_t num;
    switch (dgxt_num_of(v, &num)) {
    case DGXT_NUM_INT:
        *i = num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        return dgxt_fail_overflow(x, out);
    default:
        return dgxt_fail_quoted(x, out, "expected integer but got \"", v, "\"", DGXT_EC_NUMBER, false);
    }
}

typedef struct
{
    dgxt_ctx_t   *x;
    dgxt_value_t *args;
    uint32_t      nargs, next;
    bool          sequential, xpg;
} format_t;

static int32_t fail_not_enough(dgxt_ctx_t *x, dgxt_value_t *out)
{
    return fail_format(x, out, "not enough arguments for all format specifiers", "TCL FORMAT FIELDVARMISMATCH");
}

/* a width or a precision past 32 bits, or a float whose field would be: the error Tcl gives them */
static int32_t fail_too_big(dgxt_ctx_t *x, dgxt_value_t *out)
{
    return fail_format(x, out, "max size for a Tcl value exceeded", "TCL FORMAT OVERFLOW");
}

/* the room Tcl counts for a float before its precision: 320 bytes, or the width when it is more */
#define FLOAT_ROOM 320

/* the next argument, or the error that there is none */
static int32_t take_arg(format_t *f, dgxt_value_t *arg, dgxt_value_t *out)
{
    if (f->next >= f->nargs) return fail_not_enough(f->x, out);
    *arg = f->args[f->next++];
    return DGX_TCL_OK;
}

int32_t dgxt_cmd_format(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t fmt;
    int32_t     c = text_of(x, w[0], &fmt, out);
    if (c) return c;
    format_t    f = {.x = x, .args = w + 1, .nargs = n - 1};
    dgxt_sink_t s = dgxt_sink_new(x);
    const char *p = fmt.bytes, *end = fmt.bytes + fmt.len;
    while (p < end && !s.fail) {
        const char *lit = p;
        while (p < end && *p != '%')
            p++;
        dgxt_sink_put(&s, lit, (size_t)(p - lit));
        if (p >= end) break;
        p++;
        if (p < end && *p == '%') {
            dgxt_sink_put(&s, "%", 1);
            p++;
            continue;
        }
        spec_t sp = {.prec = -1};
        /* %n$: an argument by number, when digits end in $ */
        const char *q  = p;
        uint32_t    xi = 0;
        while (q < end && *q >= '0' && *q <= '9' && xi < 100000)
            xi = xi * 10 + (uint32_t)(*q++ - '0');
        bool xpg = q > p && q < end && *q == '$';
        if (xpg) {
            if (f.sequential) {
                c = fail_format(x, out, "cannot mix \"%\" and \"%n$\" conversion specifiers", "TCL FORMAT MIXEDSPECTYPES");
                goto fail;
            }
            f.xpg = true;
            if (xi < 1 || xi > f.nargs) {
                c = fail_format(x, out, "\"%n$\" argument index out of range", "TCL FORMAT INDEXRANGE");
                goto fail;
            }
            f.next = xi - 1;
            p      = q + 1;
        } else if (f.xpg) {
            c = fail_format(x, out, "cannot mix \"%\" and \"%n$\" conversion specifiers", "TCL FORMAT MIXEDSPECTYPES");
            goto fail;
        } else f.sequential = true;
        for (; p < end; p++) {
            if (*p == '-') sp.left = true;
            else if (*p == '#') sp.alt = true;
            else if (*p == ' ') sp.space = true;
            else if (*p == '0') sp.zero = true;
            else if (*p == '+') sp.plus = true;
            else break;
        }
        dgxt_value_t arg;
        if (p < end && *p == '*') {
            int32_t wv;
            if ((c = take_arg(&f, &arg, out)) || (c = dgxt_get_int(x, arg, &wv, out))) goto fail;
            if (wv < 0) sp.left = true, wv = wv == INT32_MIN ? INT32_MAX : -wv;
            sp.width = wv;
            p++;
            /* digits written after the * are read and left unused, as Tcl does */
            while (p < end && *p >= '0' && *p <= '9')
                p++;
        } else {
            uint64_t wv = 0;
            while (p < end && *p >= '0' && *p <= '9' && wv <= INT32_MAX)
                wv = wv * 10 + (uint64_t)(*p++ - '0');
            if (wv > INT32_MAX) {
                c = fail_too_big(x, out);
                goto fail;
            }
            sp.width = (int)wv;
        }
        if (p < end && *p == '.') {
            p++;
            sp.prec = 0;
            if (p < end && *p == '*') {
                int32_t pv;
                if ((c = take_arg(&f, &arg, out)) || (c = dgxt_get_int(x, arg, &pv, out))) goto fail;
                sp.prec = pv < 0 ? 0 : pv;
                p++;
            } else {
                uint64_t pv = 0;
                while (p < end && *p >= '0' && *p <= '9' && pv <= INT32_MAX)
                    pv = pv * 10 + (uint64_t)(*p++ - '0');
                if (pv > INT32_MAX) {
                    c = fail_too_big(x, out);
                    goto fail;
                }
                sp.prec = (int)pv;
            }
        }
        if (p < end && *p == 'h') sp.is_short = true, p++;
        else if (p < end && *p == 'l') {
            p++;
            if (p < end && *p == 'l') p++;
        }
        if ((c = take_arg(&f, &arg, out))) goto fail;
        if (p >= end) {
            c = fail_format(x, out, "format string ended in middle of field specifier", "TCL FORMAT INCOMPLETE");
            goto fail;
        }
        char conv = *p++;
        switch (conv) {
        case 'd':
        case 'i': {
            int32_t v = 0;
            const bool wide = DGXT_IS_WIDE(arg.kind);
            if (wide) v = (int32_t)dgxt_wide_get(arg);
            else if ((c = get_number(x, arg, &v, out))) goto fail;
            put_integer(&s, &sp, conv, v, wide ? &arg : NULL);
            break;
        }
        case 'u':
        case 'o':
        case 'x':
        case 'X':
        case 'b': {
            int32_t v = 0;
            const bool wide = DGXT_IS_WIDE(arg.kind);
            if (wide) v = (int32_t)dgxt_wide_get(arg);
            else if ((c = get_bits(x, arg, &v, out))) goto fail;
            put_integer(&s, &sp, conv, v, wide ? &arg : NULL);
            break;
        }
        case 'c': {
            int32_t v;
            if ((c = dgxt_get_int(x, arg, &v, out))) goto fail;
            char   buf[DGXT_UTF8_MAX];
            size_t nb = dgxt_utf8_put((uint32_t)v, buf);
            put_text_field(&s, &sp, buf, nb, 1);
            break;
        }
        case 's': {
            dgxt_text_t t;
            if ((c = text_of(x, arg, &t, out))) goto fail;
            size_t chars = dgxt_utf8_count(t.bytes, t.len), bytes = t.len;
            if (sp.prec >= 0 && (size_t)sp.prec < chars) {
                bytes = dgxt_utf8_offset(t.bytes, t.len, (size_t)sp.prec);
                chars = (size_t)sp.prec;
            }
            put_text_field(&s, &sp, t.bytes, bytes, chars);
            break;
        }
        case 'e':
        case 'E':
        case 'f':
        case 'g':
        case 'G': {
            float v = 0;
            if ((c = get_float(x, arg, &v, out))) goto fail;
            /* a precision that leaves no room for the rest of the field, which would not fit in 32 bits, as Tcl counts it */
            if (sp.prec > INT32_MAX - (sp.width > FLOAT_ROOM ? sp.width : FLOAT_ROOM)) {
                c = fail_too_big(x, out);
                goto fail;
            }
            if (v - v != 0) {
                /* infinite: the letters, in spaces, with the sign */
                const char *word = conv == 'E' || conv == 'G' ? "INF" : "inf";
                char        sign = v < 0 ? '-' : sp.plus ? '+' : sp.space ? ' ' : 0;
                char        buf[4];
                size_t      nb = 0;
                if (sign) buf[nb++] = sign;
                memcpy(buf + nb, word, 3);
                nb += 3;
                sp.zero = false;
                put_text_field(&s, &sp, buf, nb, nb);
            } else put_float(&s, &sp, conv, v);
            break;
        }
        default: {
            char     one[DGXT_UTF8_MAX + 1];
            uint32_t cp;
            size_t   k = dgxt_utf8_get(p - 1, (size_t)(end - p + 1), &cp);
            memcpy(one, p - 1, k);
            c = format_code(x, out, dgxt_fail(x, out, "bad field specifier \"", one, k, "\""), "TCL FORMAT BADTYPE");
            goto fail;
        }
        }
    }
    return dgxt_sink_done(&s, out);
fail:
    dgxt_drop(s.m, s.v);
    return c;
}

/* ---- scan ------------------------------------------------------------------- */

typedef struct
{
    bool        suppress; /* * */
    bool        has_width;
    uint32_t    width;
    bool        has_xpg; /* %n$ */
    uint32_t    xpg;     /* its n */
    char        conv;
    const char *set; /* the characters between [ and ] */
    size_t      set_len;
    bool        set_neg;
} scan_spec_t;

static int32_t fail_scan_conv(dgxt_ctx_t *x, dgxt_value_t *out, const char *p, const char *end)
{
    char     one[DGXT_UTF8_MAX + 1] = "";
    size_t   k                      = 1; /* the end of the format is reported as the character NUL, as Tcl does */
    uint32_t cp;
    if (p < end) {
        k = dgxt_utf8_get(p, (size_t)(end - p), &cp);
        memcpy(one, p, k);
    }
    return format_code(x, out, dgxt_fail(x, out, "bad scan conversion character \"", one, k, "\""), "TCL FORMAT BADTYPE");
}

/* the specification that begins after a % at *pp, and the position after it */
static int32_t scan_spec(dgxt_ctx_t *x, const char **pp, const char *end, scan_spec_t *sp, dgxt_value_t *out)
{
    const char *p = *pp;
    *sp           = (scan_spec_t){0};
    if (p < end && *p == '*') sp->suppress = true, p++;
    const char *q = p;
    uint32_t    v = 0;
    while (q < end && *q >= '0' && *q <= '9' && v < 100000000u)
        v = v * 10 + (uint32_t)(*q++ - '0');
    /* %n$ is read only where * is not, as Tcl reads it: %*1$d is the conversion $ */
    if (!sp->suppress && q > p && q < end && *q == '$') {
        sp->has_xpg = true;
        sp->xpg     = v;
        p       = q + 1;
        q       = p;
        v       = 0;
        while (q < end && *q >= '0' && *q <= '9' && v < 100000000u)
            v = v * 10 + (uint32_t)(*q++ - '0');
    }
    if (q > p) sp->has_width = true, sp->width = v, p = q;
    /* a size, which a conversion of a number takes and ignores: l, ll or L is an error of the others, h is not */
    bool size = false;
    if (p < end && *p == 'h') p++;
    else if (p < end && *p == 'L') p++, size = true;
    else if (p < end && *p == 'l') {
        p++, size = true;
        if (p < end && *p == 'l') p++;
    }
    if (p >= end) return fail_scan_conv(x, out, p, end);
    sp->conv = *p++;
    if (sp->conv == 'c' && sp->has_width) return fail_format(x, out, "field width may not be specified in %c conversion", "TCL FORMAT BADWIDTH");
    if (size && (sp->conv == 'c' || sp->conv == 'n' || sp->conv == 's' || sp->conv == '['))
        return format_code(x, out, dgxt_fail(x, out, "field size modifier may not be specified in %", &sp->conv, 1, " conversion"), "TCL FORMAT BADSIZE");
    switch (sp->conv) {
    case 'n':
    case 'd':
    case 'i':
    case 'o':
    case 'x':
    case 'X':
    case 'u':
    case 'b':
    case 's':
    case 'e':
    case 'E':
    case 'f':
    case 'g':
    case 'G':
    case 'c':
        break;
    case '[': {
        if (p < end && *p == '^') sp->set_neg = true, p++;
        const char *set = p;
        if (p < end && *p == ']') p++;
        while (p < end && *p != ']')
            p++;
        if (p >= end) return fail_format(x, out, "unmatched [ in format string", "TCL FORMAT BRACKET");
        sp->set     = set;
        sp->set_len = (size_t)(p - set);
        p++;
        break;
    }
    default:
        return fail_scan_conv(x, out, p - 1, end);
    }
    *pp = p;
    return DGX_TCL_OK;
}

/* the character at *p of a set of %[...], *p moved past it; ] at its end, which closes it */
static uint32_t set_char(const scan_spec_t *sp, size_t *p)
{
    uint32_t ch = ']';
    if (*p < sp->set_len) *p += dgxt_utf8_get(sp->set + *p, sp->set_len - *p, &ch);
    return ch;
}

/*
 * Whether a character is in the set of a %[...] conversion, read as Tcl
 * reads it: a ] or a - first is itself; a - between two characters makes a
 * range, either way round, from the character before it, or after a range
 * from the start of that range, so that %[a-c-e] is a to e; a - last is
 * itself, as is the character before it.
 */
static bool in_scan_set(const scan_spec_t *sp, uint32_t cp)
{
    size_t   p  = 0;
    uint32_t ch = set_char(sp, &p), start = ch;
    bool     in = false;
    if (ch == ']' || ch == '-') {
        in = ch == cp;
        ch = set_char(sp, &p);
    }
    /* past the first character a ] is the end of the set */
    while (ch != ']' && !in) {
        size_t at = p;
        if (set_char(sp, &at) == '-') start = ch;
        else if (ch == '-') {
            if (p >= sp->set_len) in = cp == start || cp == '-';
            else {
                uint32_t to = set_char(sp, &p);
                in          = (start <= cp && cp <= to) || (to <= cp && cp <= start);
            }
        } else in = ch == cp;
        ch = set_char(sp, &p);
    }
    return in != sp->set_neg;
}

static bool is_ascii_digit(int c, unsigned base)
{
    unsigned v = c >= '0' && c <= '9' ? (unsigned)(c - '0')
               : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10)
               : c >= 'A' && c <= 'F' ? (unsigned)(c - 'A' + 10)
                                      : 99;
    return v < base;
}

static unsigned digit_value(int c)
{
    return c >= '0' && c <= '9' ? (unsigned)(c - '0') : (unsigned)((c | 0x20) - 'a' + 10);
}

typedef enum
{
    SCAN_OK,
    SCAN_FAIL,      /* nothing of the kind there: the scan ends */
    SCAN_OVERFLOW,  /* an integer that does not fit */
    SCAN_UNDERFLOW, /* the text ran out inside the beginning of a number */
} scan_status_t;

/*
 * A number that fails after `stop` bytes that could begin one, a sign or a
 * point: Tcl counts it as the input running out when it stopped at the end
 * of the text, or with a width at the last character the width takes, and
 * the scan gives -1 when nothing was converted before.
 */
static scan_status_t failed_at(const scan_spec_t *sp, size_t stop, size_t len)
{
    return (sp->has_width && sp->width ? stop == sp->width : stop == len) ? SCAN_UNDERFLOW : SCAN_FAIL;
}

/* An integer conversion at s[0, len): the value and the bytes it took. */
static scan_status_t scan_integer(const char *s, size_t len, const scan_spec_t *sp, int32_t *value, size_t *used)
{
    size_t   p = 0, limit = sp->has_width && sp->width ? dgxt_utf8_offset(s, len, sp->width) : len;
    bool     neg  = false;
    unsigned base = sp->conv == 'o' ? 8 : sp->conv == 'x' || sp->conv == 'X' ? 16 : sp->conv == 'i' ? 0 : sp->conv == 'b' ? 2 : 10;
    if (p < limit && (s[p] == '-' || s[p] == '+')) neg = s[p] == '-', p++;
    if ((base == 16 || base == 0) && p + 2 < limit && s[p] == '0' && (s[p + 1] == 'x' || s[p + 1] == 'X') && is_ascii_digit(s[p + 2], 16)) {
        base = 16;
        p += 2;
    } else if (base == 2 && p + 2 < limit && s[p] == '0' && (s[p + 1] == 'b' || s[p + 1] == 'B') && is_ascii_digit(s[p + 2], 2)) {
        p += 2;
    } else if (base == 0) base = p < limit && s[p] == '0' ? 8 : 10;
    size_t   first = p;
    uint64_t mag   = 0;
    bool     big   = false;
    for (; p < limit && is_ascii_digit(s[p], base); p++) {
        mag = mag * base + digit_value(s[p]);
        if (mag > 0xffffffffu) big = true, mag = 0x1ffffffffu;
    }
    /* a number begins with a digit after the sign: the text stops there */
    if (p == first) return failed_at(sp, first, len);
    *used = p;
    if (sp->conv == 'd' || sp->conv == 'i') {
        if (big || (neg ? mag > 0x80000000u : mag > 0x7fffffffu)) return SCAN_OVERFLOW;
        *value = neg ? (int32_t)(0u - (uint32_t)mag) : (int32_t)mag;
    } else {
        if (big) return SCAN_OVERFLOW;
        *value = (int32_t)(neg ? 0u - (uint32_t)mag : (uint32_t)mag);
    }
    return SCAN_OK;
}

/* A float conversion at s[0, len). */
static scan_status_t scan_float(const char *s, size_t len, const scan_spec_t *sp, float *value, size_t *used)
{
    size_t     limit = sp->has_width && sp->width ? dgxt_utf8_offset(s, len, sp->width) : len;
    size_t     sign  = limit && (s[0] == '-' || s[0] == '+');
    dgxt_num_t num;
    /* a hexadecimal, binary or octal number is its leading 0 for a C scan */
    if (sign + 1 < limit && s[sign] == '0' && ((s[sign + 1] | 0x20) == 'x' || (s[sign + 1] | 0x20) == 'b' || (s[sign + 1] | 0x20) == 'o'))
        limit = sign + 1;
    size_t n = sign < limit && (s[sign] | 0x20) == 'n' ? 0 : dgxt_num_scan(s, limit, DGXT_NUM_SIGN, &num);
    if (!n) {
        /* what could begin a number: a point, or the letters of inf, infinity or nan; nan itself is none */
        size_t      stop = sign;
        const char *word = stop < limit ? ((s[stop] | 0x20) == 'i' ? "infinity" : (s[stop] | 0x20) == 'n' ? "nan" : NULL) : NULL;
        if (stop < limit && s[stop] == '.') stop++;
        else
            for (; word && *word && stop < limit && (s[stop] | 0x20) == *word; word++)
                stop++;
        return word && !*word ? SCAN_FAIL : failed_at(sp, stop, len);
    }
    if (num.kind == DGXT_NUM_OVERFLOW) return SCAN_OVERFLOW;
    *value = num.kind == DGXT_NUM_INT ? (float)num.i : num.f;
    *used  = n;
    return SCAN_OK;
}

static void skip_space(const char *s, size_t len, size_t *p)
{
    uint32_t cp;
    while (*p < len) {
        size_t step = dgxt_utf8_get(s + *p, len - *p, &cp);
        if (!dgxt_uc_space(cp)) break;
        *p += step;
    }
}

int32_t dgxt_cmd_scan(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t *m = MEM(x);
    dgxt_text_t str, fmt;
    int32_t     c = text_of(x, w[0], &str, out);
    if (c || (c = text_of(x, w[1], &fmt, out))) return c;
    uint32_t      nvars = n - 2;
    dgxt_value_t *vars  = w + 2;
    const char   *fend  = fmt.bytes + fmt.len;

    /* the format is checked as a whole before anything is read */
    uint32_t nassign = 0, maxidx = 0;
    bool     seq = false, xpg = false;
    uint8_t *used = NULL;
    if (nvars) {
        used = dgxt_alloc(m, nvars);
        if (!used) return dgxt_fail_nomem(out);
        memset(used, 0, nvars);
    }
    for (const char *p = fmt.bytes; p < fend;) {
        if (*p != '%') {
            p++;
            continue;
        }
        p++;
        if (p < fend && *p == '%') {
            p++;
            continue;
        }
        scan_spec_t sp;
        if ((c = scan_spec(x, &p, fend, &sp, out))) goto done_check;
        if (sp.suppress) continue;
        if (sp.has_xpg) {
            if (seq) {
                c = fail_format(x, out, "cannot mix \"%\" and \"%n$\" conversion specifiers", "TCL FORMAT MIXEDSPECTYPES");
                goto done_check;
            }
            xpg = true;
            if (sp.xpg < 1 || (nvars && sp.xpg > nvars)) {
                c = fail_format(x, out, "\"%n$\" argument index out of range", "TCL FORMAT INDEXRANGE");
                goto done_check;
            }
            if (nvars && used[sp.xpg - 1]++) {
                c = fail_format(x, out, "variable is assigned by multiple \"%n$\" conversion specifiers", "TCL FORMAT POLYASSIGNED");
                goto done_check;
            }
            if (sp.xpg > maxidx) maxidx = sp.xpg;
        } else {
            if (xpg) {
                c = fail_format(x, out, "cannot mix \"%\" and \"%n$\" conversion specifiers", "TCL FORMAT MIXEDSPECTYPES");
                goto done_check;
            }
            seq = true;
            nassign++;
        }
    }
    if (nvars) {
        if (xpg) {
            for (uint32_t i = 0; i < nvars; i++)
                if (!used[i]) {
                    c = fail_format(x, out, "variable is not assigned by any conversion specifiers", "TCL FORMAT UNASSIGNED");
                    goto done_check;
                }
        } else if (nassign < nvars) {
            c = fail_format(x, out, "variable is not assigned by any conversion specifiers", "TCL FORMAT UNASSIGNED");
            goto done_check;
        } else if (nassign > nvars) {
            c = fail_format(x, out, "different numbers of variable names and field specifiers", "TCL FORMAT FIELDVARMISMATCH");
            goto done_check;
        }
    }
done_check:
    if (used) dgxt_free(m, used, nvars);
    if (c) return c;

    uint32_t      nslots = nvars ? 0 : (xpg ? maxidx : nassign);
    dgxt_value_t *slots  = NULL;
    if (nslots) {
        if (nslots > 65536 || !(slots = dgxt_alloc(m, nslots * sizeof *slots))) return dgxt_fail_nomem(out);
        for (uint32_t i = 0; i < nslots; i++)
            slots[i] = dgxt_value_empty();
    }

    size_t      ip        = 0;
    uint32_t    seq_index = 0, nconv = 0, nall = 0; /* the conversions made: those stored, and all, as Tcl counts them */
    bool        underflow = false;
    const char *fp        = fmt.bytes;
    while (fp < fend && !c) {
        uint32_t fc;
        size_t   fstep = dgxt_utf8_get(fp, (size_t)(fend - fp), &fc);
        if (dgxt_uc_space(fc)) {
            while (fp < fend) {
                fstep = dgxt_utf8_get(fp, (size_t)(fend - fp), &fc);
                if (!dgxt_uc_space(fc)) break;
                fp += fstep;
            }
            skip_space(str.bytes, str.len, &ip);
            continue;
        }
        bool literal = fc != '%';
        if (!literal) {
            if (fp + 1 < fend && fp[1] == '%') literal = true, fp++, fstep = 1;
        }
        if (literal) {
            if (ip >= str.len) {
                underflow = true;
                break;
            }
            uint32_t ic;
            size_t   istep = dgxt_utf8_get(str.bytes + ip, str.len - ip, &ic);
            if (ic != fc) break;
            ip += istep;
            fp += fstep;
            continue;
        }
        fp++;
        scan_spec_t sp;
        if ((c = scan_spec(x, &fp, fend, &sp, out))) break;
        dgxt_value_t val  = dgxt_value_empty();
        bool         have = false;
        if (sp.conv == 'n') {
            val  = dgxt_value_int((int32_t)dgxt_utf8_count(str.bytes, ip));
            have = true;
        } else {
            if (sp.conv != 'c' && sp.conv != '[') skip_space(str.bytes, str.len, &ip);
            if (ip >= str.len) {
                underflow = true;
                break;
            }
            const char *s    = str.bytes + ip;
            size_t      rest = str.len - ip, took = 0;
            switch (sp.conv) {
            case 'c': {
                uint32_t cp;
                took = dgxt_utf8_get(s, rest, &cp);
                val  = dgxt_value_int((int32_t)cp);
                have = true;
                break;
            }
            case 's':
            case '[': {
                size_t   limit = sp.has_width && sp.width ? dgxt_utf8_offset(s, rest, sp.width) : rest;
                uint32_t cp, count = 0;
                while (took < limit) {
                    size_t step = dgxt_utf8_get(s + took, rest - took, &cp);
                    if (sp.conv == 's' ? dgxt_uc_space(cp) : !in_scan_set(&sp, cp)) break;
                    took += step;
                    count++;
                }
                if (!count) break;
                if (dgxt_str_new(m, s, took, &val) != DGXT_OK) c = dgxt_fail_nomem(out);
                have = !c;
                break;
            }
            case 'e':
            case 'E':
            case 'f':
            case 'g':
            case 'G': {
                float         f;
                scan_status_t st = scan_float(s, rest, &sp, &f, &took);
                if (st == SCAN_OVERFLOW) {
                    c = dgxt_fail_overflow(x, out);
                    break;
                }
                if (st == SCAN_UNDERFLOW) underflow = true;
                if (st == SCAN_OK) val = dgxt_value_float(f), have = true;
                break;
            }
            default: {
                int32_t       v;
                scan_status_t st = scan_integer(s, rest, &sp, &v, &took);
                if (st == SCAN_OVERFLOW) {
                    c = dgxt_fail_overflow(x, out);
                    break;
                }
                if (st == SCAN_UNDERFLOW) underflow = true;
                if (st == SCAN_OK) val = dgxt_value_int(v), have = true;
                break;
            }
            }
            if (c || !have) break;
            ip += took;
        }
        nall++;
        if (sp.suppress) {
            dgxt_drop(m, val);
            continue;
        }
        uint32_t idx = sp.has_xpg ? sp.xpg - 1 : seq_index++;
        if (nvars) {
            c = dgxt_var_named(x, DGXT_VAR_STORE, vars[idx], &val, 1, DGXT_VAR_ASIDE, out);
            if (!c) dgxt_drop(m, *out);
            dgxt_drop(m, val);
        } else {
            dgxt_drop(m, slots[idx]);
            slots[idx] = val;
        }
        nconv++;
    }
    if (!c) {
        if (nvars) *out = dgxt_value_int(underflow && !nall ? -1 : (int32_t)nconv);
        else if (underflow && !nall) *out = dgxt_value_empty();
        else if (dgxt_list_new(m, slots, nslots, out) != DGXT_OK) c = dgxt_fail_nomem(out);
    }
    for (uint32_t i = 0; i < nslots; i++)
        dgxt_drop(m, slots[i]);
    if (slots) dgxt_free(m, slots, nslots * sizeof *slots);
    return c;
}

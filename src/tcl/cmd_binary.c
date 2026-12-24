/*
 * cmd_binary.c
 *
 *  The binary command of the Tcl interpreter: bytes laid out by a format
 *  and read back by one, and the texts of hex, base64 and uuencode, as in
 *  Tcl 8.6. Its results are bytes (dgx_tcl_priv.h), which take about one
 *  byte of memory each. Integers are those of DGX, of 32 bits, which a
 *  field of 64 bits holds and gives back; a double holds a float.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <float.h>
#include <string.h>

#include "dgx_tcl_priv.h"

#define MEM(x) ((x)->tcl->config.memory)

/* the count of a field: * for all, none written, or a number up to INT32_MAX, as Tcl reads it */
#define ALL     (-1)
#define NOCOUNT (-2)

/* the most bytes a result or a buffer of the command holds */
#define BYTES_MAX ((uint64_t)INT32_MAX)

/* ---- Helpers ------------------------------------------------------------ */

static int32_t text_of(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_text_of(MEM(x), v, t) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* the position of the name that text is exactly; -1 for none */
static int find_name(const char *const *names, size_t count, const char *text, size_t len)
{
    for (size_t i = 0; i < count; i++)
        if (strlen(names[i]) == len && !memcmp(names[i], text, len)) return (int)i;
    return -1;
}

/* an error of a fixed message, with the -errorcode NONE, as most errors of binary have */
static int32_t fail_text(dgxt_ctx_t *x, dgxt_value_t *out, const char *message)
{
    return dgxt_fail(x, out, message, NULL, 0, NULL);
}

/* an error with a -errorcode of fixed words */
#define FAIL_CODED(x, out, message, words) (dgxt_fail((x), (out), (message), NULL, 0, NULL), DGXT_ERROR_CODE_TEXT((x), (out), words), DGX_TCL_ERROR)

/* bad option "-x": must be -a or -b, of options written whole, as an ensemble of Tcl takes them */
static int32_t bad_option(dgxt_ctx_t *x, dgxt_value_t v, const char *must, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    if (c) return c;
    c = dgxt_fail(x, out, "bad option \"", t.bytes, t.len, must);
    dgxt_error_code(x, out, DGXT_EC_OPTION, t.bytes, t.len, false);
    return c;
}

/* whether a word is the option name, written whole */
static int32_t is_option(dgxt_ctx_t *x, dgxt_value_t v, const char *name, bool *is, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    *is           = !c && t.len == strlen(name) && !memcmp(t.bytes, name, t.len);
    return c;
}

/* bytes of the result, with a single reference, filled in by the command; empty for none */
static int32_t result_alloc(dgxt_ctx_t *x, uint64_t len, dgxt_bytes_t **b, dgxt_value_t *out)
{
    *b = NULL;
    if (!len) return DGX_TCL_OK;
    if (len > BYTES_MAX || !(*b = dgxt_bytes_alloc(MEM(x), (size_t)len))) return dgxt_fail_nomem(out);
    return DGX_TCL_OK;
}

/* the result of bytes filled in, the first len of them; the empty string for none */
static int32_t result_done(dgxt_ctx_t *x, dgxt_bytes_t *b, size_t len, dgxt_value_t *out)
{
    if (!b) return *out = dgxt_value_empty(), DGX_TCL_OK;
    if (!len) {
        dgxt_drop(MEM(x), (dgxt_value_t){.kind = DGXT_BYTES, .bytes = b});
        return *out = dgxt_value_empty(), DGX_TCL_OK;
    }
    b->len = (uint32_t)len;
    *out   = dgxt_bytes_done(b);
    return DGX_TCL_OK;
}

/* a string of len bytes of text, the result of an encoding */
static int32_t result_text(dgxt_ctx_t *x, const char *text, size_t len, dgxt_value_t *out)
{
    return dgxt_str_new(MEM(x), text, len, out) == DGXT_OK ? DGX_TCL_OK : dgxt_fail_nomem(out);
}

/* ---- Fields ------------------------------------------------------------- */

/* a field of a format: its letter, u for a number read without a sign, and its count */
typedef struct
{
    const char *at; /* where it begins, for the error of a bad one */
    char        cmd;
    bool        u;
    int32_t     count;
} field_t;

/* the next field after *p, spaces skipped; false at the end */
static bool next_field(const char **p, const char *end, field_t *f)
{
    while (*p < end && **p == ' ')
        ++*p;
    if (*p >= end) return false;
    f->at  = *p;
    f->cmd = *(*p)++;
    f->u   = false;
    if (*p < end && **p == 'u') {
        f->u = true;
        ++*p;
    }
    if (*p < end && **p == '*') {
        f->count = ALL;
        ++*p;
    } else if (*p < end && **p >= '0' && **p <= '9') {
        /* a count past INT32_MAX is INT32_MAX */
        uint64_t n = 0;
        for (; *p < end && **p >= '0' && **p <= '9'; ++*p)
            if (n <= INT32_MAX) n = n * 10 + (uint64_t)(**p - '0');
        f->count = n > INT32_MAX ? INT32_MAX : (int32_t)n;
    } else f->count = NOCOUNT;
    return true;
}

/* bad field specifier "z": the character the field begins with */
static int32_t bad_field(dgxt_ctx_t *x, const field_t *f, const char *end, dgxt_value_t *out)
{
    uint32_t cp;
    size_t   n = dgxt_utf8_get(f->at, (size_t)(end - f->at), &cp);
    return dgxt_fail(x, out, "bad field specifier \"", f->at, n, "\"");
}

/* the bytes of a number of a field, 0 for a letter of no number */
static unsigned number_size(char cmd)
{
    switch (cmd) {
    case 'c':
        return 1;
    case 's':
    case 'S':
    case 't':
        return 2;
    case 'i':
    case 'I':
    case 'n':
    case 'f':
    case 'r':
    case 'R':
        return 4;
    case 'w':
    case 'W':
    case 'm':
    case 'd':
    case 'q':
    case 'Q':
        return 8;
    default:
        return 0;
    }
}

/* whether a number of a field is written with its most significant byte first: S I W R Q; every chip is little-endian */
static bool big_endian(char cmd)
{
    return cmd == 'S' || cmd == 'I' || cmd == 'W' || cmd == 'R' || cmd == 'Q';
}

static bool is_float(char cmd)
{
    return cmd == 'f' || cmd == 'r' || cmd == 'R' || cmd == 'd' || cmd == 'q' || cmd == 'Q';
}

/* ---- binary format ------------------------------------------------------ */

/*
 * An integer of a field: from -2^31 to 2^32 - 1, the low bits of which are
 * written, as Tcl writes those of any integer; a field of 64 bits takes
 * one from 2^31 on without a sign.
 */
static int32_t format_int(dgxt_ctx_t *x, dgxt_value_t v, int64_t *i, dgxt_value_t *out)
{
    dgxt_num_t  num;
    dgxt_text_t t;
    int32_t     c;
    switch (dgxt_num_of(v, &num)) {
    case DGXT_NUM_INT:
        *i = num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        if ((c = text_of(x, v, &t, out))) return c;
        if (dgxt_num_parse_u32(t.bytes, t.len, &num) != DGXT_NUM_INT) return dgxt_fail_overflow(x, out);
        *i = (int64_t)(uint32_t)num.i;
        return DGX_TCL_OK;
    default:
        return dgxt_fail_quoted(x, out, "expected integer but got \"", v, "\"", DGXT_EC_NUMBER, false);
    }
}

/* a float of a field; NaN is taken, as Tcl takes it */
static int32_t format_float(dgxt_ctx_t *x, dgxt_value_t v, float *f, dgxt_value_t *out)
{
    dgxt_num_t num;
    switch (dgxt_num_of(v, &num)) {
    case DGXT_NUM_INT:
        *f = (float)num.i;
        return DGX_TCL_OK;
    case DGXT_NUM_FLOAT:
        *f = num.f;
        return DGX_TCL_OK;
    case DGXT_NUM_OVERFLOW:
        return dgxt_fail_overflow(x, out);
    default:
        return dgxt_fail_quoted(x, out, "expected floating-point number but got \"", v, "\"", DGXT_EC_NUMBER, false);
    }
}

static void put_bits(uint8_t *p, uint64_t bits, unsigned size, bool big)
{
    for (unsigned k = 0; k < size; k++)
        p[big ? size - 1 - k : k] = (uint8_t)(bits >> 8 * k);
}

/* writes the number of a field at p */
static int32_t format_number(dgxt_ctx_t *x, char cmd, dgxt_value_t v, uint8_t *p, dgxt_value_t *out)
{
    unsigned size = number_size(cmd);
    int32_t  c;
    if (is_float(cmd)) {
        float f = 0;
        if ((c = format_float(x, v, &f, out))) return c;
        if (size == 4) {
            /* as Tcl keeps a float within its range: an infinity is the largest float */
            uint32_t bits;
            if (f > FLT_MAX) f = FLT_MAX;
            else if (f < -FLT_MAX) f = -FLT_MAX;
            memcpy(&bits, &f, sizeof bits);
            put_bits(p, bits, 4, big_endian(cmd));
        } else {
            double   d = f;
            uint64_t bits;
            memcpy(&bits, &d, sizeof bits);
            put_bits(p, bits, 8, big_endian(cmd));
        }
        return DGX_TCL_OK;
    }
    int64_t i = 0;
    if ((c = format_int(x, v, &i, out))) return c;
    put_bits(p, (uint64_t)i, size, big_endian(cmd));
    return DGX_TCL_OK;
}

static bool is_binary_digit(char ch)
{
    return ch == '0' || ch == '1';
}

static int hex_value(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

/* expected binary string but got "x" instead, and the same of hexadecimal */
static int32_t bad_digits(dgxt_ctx_t *x, bool hex, const dgxt_text_t *t, dgxt_value_t *out)
{
    return dgxt_fail(x, out, hex ? "expected hexadecimal string but got \"" : "expected binary string but got \"", t->bytes, t->len, "\" instead");
}

/* b, B, h, H: digits written into count bits or nibbles at p, zeros after those the text has */
static int32_t format_digits(dgxt_ctx_t *x, const field_t *f, dgxt_value_t v, uint8_t *p, uint8_t *end, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, v, &t, out);
    if (c) return c;
    bool     hex   = f->cmd == 'h' || f->cmd == 'H';
    bool     high  = f->cmd == 'B' || f->cmd == 'H';
    unsigned bits  = hex ? 4 : 1;
    uint64_t count = f->count == ALL ? t.len : f->count == NOCOUNT ? 1 : (uint64_t)f->count;
    if (count > t.len) count = t.len;
    unsigned value = 0, at = 0;
    for (uint64_t k = 0; k < count; k++) {
        int d = hex ? hex_value(t.bytes[k]) : is_binary_digit(t.bytes[k]) ? t.bytes[k] - '0' : -1;
        if (d < 0) return bad_digits(x, hex, &t, out);
        value = high ? value << bits | (unsigned)d : value >> bits | (unsigned)d << (8 - bits);
        if ((at += bits) == 8) {
            if (p < end) *p++ = (uint8_t)value;
            value = at = 0;
        }
    }
    if (at && p < end) *p++ = (uint8_t)(high ? value << (8 - at) : value >> (8 - at));
    /* the bytes of the field past the digits, over what X or @ may have left there */
    while (p < end)
        *p++ = 0;
    return DGX_TCL_OK;
}

/*
 * binary format formatString ?arg ...?: the size of the result found by a
 * first walk of the format, which reads the counts and the lists, then the
 * bytes written by a second, as Tcl does. A word of a or A is read as bytes
 * in place, among the words, and a list of numbers as a list.
 */
static int32_t b_format(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m = MEM(x);
    dgxt_text_t  fmt;
    dgxt_error_t err = {0};
    field_t      f;
    int32_t      c;
    if (n < 1) return dgxt_wrong_args(x, out, "binary format formatString ?arg ...?");
    if ((c = text_of(x, w[0], &fmt, out))) return c;
    const char   *end   = fmt.bytes + fmt.len;
    dgxt_value_t *args  = w + 1;
    uint32_t      nargs = n - 1, arg = 0;
    uint64_t      offset = 0, length = 0;
    for (const char *p = fmt.bytes; next_field(&p, end, &f);) {
        uint64_t count = (uint64_t)f.count, size = number_size(f.cmd);
        switch (f.cmd) {
        case 'a':
        case 'A':
        case 'b':
        case 'B':
        case 'h':
        case 'H':
            if (arg >= nargs) return fail_text(x, out, "not enough arguments for all format specifiers");
            if (f.cmd == 'a' || f.cmd == 'A') {
                /* the bytes of the word, made once, here, for the second walk too */
                dgxt_bin_t   b;
                dgxt_value_t made;
                if ((c = dgxt_get_bytes(x, args[arg], &b, &made, out))) return c;
                if (made.kind != DGXT_NONE) {
                    dgxt_drop(m, args[arg]);
                    args[arg] = made;
                }
                if (f.count == ALL) count = b.len;
            } else if (f.count == ALL) {
                /* the characters, as Tcl counts the digits here; a character that is no digit is the error of the second walk */
                dgxt_text_t t;
                if ((c = text_of(x, args[arg], &t, out))) return c;
                count = dgxt_utf8_count(t.bytes, t.len);
            }
            if (f.count == NOCOUNT) count = 1;
            arg++;
            offset += f.cmd == 'a' || f.cmd == 'A' ? count : f.cmd == 'b' || f.cmd == 'B' ? (count + 7) / 8 : (count + 1) / 2;
            break;
        case 'x':
            if (f.count == ALL) return fail_text(x, out, "cannot use \"*\" in format string with \"x\"");
            offset += f.count == NOCOUNT ? 1 : count;
            break;
        case 'X':
            if (f.count == NOCOUNT) count = 1;
            if (f.count == ALL || count > offset) count = offset;
            if (offset > length) length = offset;
            offset -= count;
            break;
        case '@':
            if (offset > length) length = offset;
            if (f.count == NOCOUNT) return fail_text(x, out, "missing count for \"@\" field specifier");
            offset = f.count == ALL ? length : count;
            break;
        default:
            if (!size) return bad_field(x, &f, end, out);
            if (arg >= nargs) return fail_text(x, out, "not enough arguments for all format specifiers");
            if (f.count == NOCOUNT) count = 1;
            else {
                if (dgxt_list_get(m, &args[arg], &err) != DGXT_OK) return dgxt_fail_status(x, out, &err);
                size_t listc = dgxt_list_count(args[arg]);
                if (f.count == ALL) count = listc;
                else if (count > listc) return fail_text(x, out, "number of elements in list does not match count");
            }
            arg++;
            offset += count * size;
            break;
        }
        /* no result this long can be had: the sums stay far from overflow */
        if (offset > BYTES_MAX) return dgxt_fail_nomem(out);
    }
    if (offset > length) length = offset;
    if (!length) return *out = dgxt_value_empty(), DGX_TCL_OK;

    dgxt_bytes_t *b;
    if ((c = result_alloc(x, length, &b, out))) return c;
    memset(b->data, 0, (size_t)length);
    uint8_t *buf = b->data, *cur = buf, *max = buf, *lim = buf + length;
    arg = 0;
    for (const char *p = fmt.bytes; !c && next_field(&p, end, &f);) {
        uint64_t count = (uint64_t)f.count;
        if (f.count == 0 && f.cmd != '@') {
            /* x and X take no argument in the first walk either */
            if (f.cmd != 'x' && f.cmd != 'X') arg++;
            continue;
        }
        switch (f.cmd) {
        case 'a':
        case 'A': {
            dgxt_bin_t   d;
            dgxt_value_t made;
            /* bytes of the first walk, read in place */
            if ((c = dgxt_get_bytes(x, args[arg++], &d, &made, out))) break;
            dgxt_drop(m, made);
            if (f.count == ALL) count = d.len;
            else if (f.count == NOCOUNT) count = 1;
            size_t take = d.len < count ? d.len : (size_t)count;
            memcpy(cur, d.data, take);
            memset(cur + take, f.cmd == 'a' ? 0 : ' ', (size_t)count - take);
            cur += count;
            break;
        }
        case 'b':
        case 'B':
        case 'h':
        case 'H': {
            dgxt_text_t t;
            if ((c = text_of(x, args[arg], &t, out))) break;
            if (f.count == ALL) count = t.len;
            else if (f.count == NOCOUNT) count = 1;
            uint64_t bytes = f.cmd == 'b' || f.cmd == 'B' ? (count + 7) / 8 : (count + 1) / 2;
            uint8_t *last  = (uint64_t)(lim - cur) < bytes ? lim : cur + bytes;
            c              = format_digits(x, &f, args[arg++], cur, last, out);
            cur            = last;
            break;
        }
        case 'x':
            cur += f.count == NOCOUNT ? 1 : count;
            break;
        case 'X':
            if (cur > max) max = cur;
            if (f.count == NOCOUNT) count = 1;
            cur = f.count == ALL || count > (uint64_t)(cur - buf) ? buf : cur - count;
            break;
        case '@':
            if (cur > max) max = cur;
            cur = f.count == ALL ? max : buf + count;
            break;
        default: {
            unsigned size = number_size(f.cmd);
            if (f.count == NOCOUNT) {
                c = format_number(x, f.cmd, args[arg++], cur, out);
                cur += size;
                break;
            }
            dgxt_value_t list = args[arg++];
            if (f.count == ALL) count = dgxt_list_count(list);
            for (uint64_t k = 0; k < count && !c; k++, cur += size)
                c = format_number(x, f.cmd, dgxt_list_item(list, (size_t)k), cur, out);
            break;
        }
        }
    }
    if (c) {
        dgxt_drop(m, (dgxt_value_t){.kind = DGXT_BYTES, .bytes = b});
        return c;
    }
    return result_done(x, b, (size_t)length, out);
}

/* ---- binary scan -------------------------------------------------------- */

static uint64_t get_bits(const uint8_t *p, unsigned size, bool big)
{
    uint64_t bits = 0;
    for (unsigned k = 0; k < size; k++)
        bits |= (uint64_t)p[big ? size - 1 - k : k] << 8 * k;
    return bits;
}

/* the number of a field at p: an integer that does not fit 32 bits with a sign is the error integer overflow */
static int32_t scan_number(dgxt_ctx_t *x, const field_t *f, const uint8_t *p, dgxt_value_t *v, dgxt_value_t *out)
{
    unsigned size = number_size(f->cmd);
    if (size == 1) {
        /* a byte, as most fields of many numbers have, without the shifts of 64 bits */
        *v = dgxt_value_int(f->u ? p[0] : (int8_t)p[0]);
        return DGX_TCL_OK;
    }
    uint64_t bits = get_bits(p, size, big_endian(f->cmd));
    if (is_float(f->cmd)) {
        float fl;
        if (size == 4) {
            uint32_t b32 = (uint32_t)bits;
            memcpy(&fl, &b32, sizeof fl);
        } else {
            double d;
            memcpy(&d, &bits, sizeof d);
            fl = (float)d;
        }
        *v = dgxt_value_float(fl);
        return DGX_TCL_OK;
    }
    int64_t i;
    if (f->u) i = size == 8 && bits > INT64_MAX ? INT64_MAX : (int64_t)bits;
    else {
        /* the sign of the field, carried up */
        uint64_t sign = (uint64_t)1 << (8 * size - 1);
        i             = size == 8 ? (int64_t)bits : (int64_t)((bits ^ sign) - sign);
    }
    if (i < INT32_MIN || i > INT32_MAX) return dgxt_fail_overflow(x, out);
    *v = dgxt_value_int((int32_t)i);
    return DGX_TCL_OK;
}

/* the text of count bits or nibbles of the bytes at p, as b, B, h and H read them */
static int32_t scan_digits(dgxt_ctx_t *x, const field_t *f, const uint8_t *p, uint64_t count, dgxt_value_t *v, dgxt_value_t *out)
{
    if (!count) return *v = dgxt_value_empty(), DGX_TCL_OK;
    dgxt_str_t *s = count <= BYTES_MAX ? dgxt_str_alloc(MEM(x), (size_t)count) : NULL;
    if (!s) return dgxt_fail_nomem(out);
    bool     hex = f->cmd == 'h' || f->cmd == 'H', high = f->cmd == 'B' || f->cmd == 'H';
    unsigned per = hex ? 2 : 8, value = 0;
    for (uint64_t k = 0; k < count; k++) {
        if (k % per) value = high ? value << (8 / per) : value >> (8 / per);
        else value = *p++;
        unsigned d  = hex ? (high ? value >> 4 : value) & 15 : (high ? value >> 7 : value) & 1;
        s->bytes[k] = "0123456789abcdef"[d];
    }
    *v = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_OK;
}

/* stores a value made for it in a variable named by a word; the value is let go */
static int32_t store(dgxt_ctx_t *x, dgxt_value_t name, dgxt_value_t v, dgxt_value_t *out)
{
    int32_t c = dgxt_var_named(x, DGXT_VAR_STORE, name, &v, 1, DGXT_VAR_ASIDE, out);
    if (!c) dgxt_drop(MEM(x), *out);
    dgxt_drop(MEM(x), v);
    return c;
}

/*
 * binary scan value formatString ?varName ...?: the fields read one after
 * another into the variables, until one asks for more bytes than are
 * left; the result is the number of variables set.
 */
static int32_t b_scan(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_mem_t  *m = MEM(x);
    dgxt_text_t  fmt;
    dgxt_bin_t   data;
    dgxt_value_t made = dgxt_value_none();
    field_t      f;
    int32_t      c;
    if (n < 2) return dgxt_wrong_args(x, out, "binary scan value formatString ?varName ...?");
    if ((c = dgxt_get_bytes(x, w[0], &data, &made, out))) return c;
    if ((c = text_of(x, w[1], &fmt, out))) {
        dgxt_drop(m, made);
        return c;
    }
    const char   *end  = fmt.bytes + fmt.len;
    dgxt_value_t *vars = w + 2, v = dgxt_value_empty();
    uint32_t      nvars = n - 2, arg = 0;
    uint64_t      length = data.len, offset = 0;
    for (const char *p = fmt.bytes; !c && next_field(&p, end, &f);) {
        uint64_t count = (uint64_t)f.count, size = number_size(f.cmd);
        bool     stop = false;
        switch (f.cmd) {
        case 'a':
        case 'A':
        case 'b':
        case 'B':
        case 'h':
        case 'H': {
            uint64_t per = f.cmd == 'a' || f.cmd == 'A' ? 1 : f.cmd == 'b' || f.cmd == 'B' ? 8 : 2;
            if (arg >= nvars) {
                c = fail_text(x, out, "not enough arguments for all format specifiers");
                break;
            }
            if (f.count == ALL) count = (length - offset) * per;
            else {
                if (f.count == NOCOUNT) count = 1;
                if (count > (length - offset) * per) {
                    stop = true;
                    break;
                }
            }
            const uint8_t *src = data.data + offset;
            if (per == 1) {
                size_t keep = (size_t)count;
                /* A trims the NULs and spaces at its end */
                while (f.cmd == 'A' && keep && (src[keep - 1] == 0 || src[keep - 1] == ' '))
                    keep--;
                if (dgxt_bytes_new(m, src, keep, &v) != DGXT_OK) c = dgxt_fail_nomem(out);
            } else c = scan_digits(x, &f, src, count, &v, out);
            if (!c) c = store(x, vars[arg++], v, out);
            offset += (count + per - 1) / per;
            break;
        }
        case 'x':
            if (f.count == NOCOUNT) count = 1;
            offset = f.count == ALL || count > length - offset ? length : offset + count;
            break;
        case 'X':
            if (f.count == NOCOUNT) count = 1;
            offset = f.count == ALL || count > offset ? 0 : offset - count;
            break;
        case '@':
            if (f.count == NOCOUNT) {
                c = fail_text(x, out, "missing count for \"@\" field specifier");
                break;
            }
            offset = f.count == ALL || count > length ? length : count;
            break;
        default:
            if (!size) {
                c = bad_field(x, &f, end, out);
                break;
            }
            if (arg >= nvars) {
                c = fail_text(x, out, "not enough arguments for all format specifiers");
                break;
            }
            if (f.count == NOCOUNT) {
                if (length - offset < size) {
                    stop = true;
                    break;
                }
                if ((c = scan_number(x, &f, data.data + offset, &v, out))) break;
                offset += size;
            } else {
                if (f.count == ALL) count = (length - offset) / size;
                if (length - offset < count * size) {
                    stop = true;
                    break;
                }
                dgxt_error_t err = {0};
                v                = dgxt_value_empty();
                if (count && dgxt_list_unique(m, &v, (size_t)count, &err) != DGXT_OK) {
                    c = dgxt_fail_nomem(out);
                    break;
                }
                for (uint64_t k = 0; k < count && !c; k++, offset += size)
                    if (!(c = scan_number(x, &f, data.data + offset, &v.list->items[v.list->count], out))) v.list->count++;
                if (c) {
                    dgxt_drop(m, v);
                    break;
                }
            }
            c = store(x, vars[arg++], v, out);
            break;
        }
        if (stop) break;
    }
    dgxt_drop(m, made);
    return c ? c : (*out = dgxt_value_int((int32_t)arg), DGX_TCL_OK);
}

/* ---- binary encode and decode ------------------------------------------- */

static const char b64_digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=";
static const char uu_digits[]  = "`!\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`";

/* the data a decoding reads: the bytes of bytes, else the bytes of the text, as Tcl reads them; that of a number in *t */
static int32_t coded_data(dgxt_ctx_t *x, dgxt_value_t v, dgxt_text_t *t, const uint8_t **data, size_t *len, bool *pure, dgxt_value_t *out)
{
    *pure = v.kind == DGXT_BYTES;
    if (*pure) {
        *data = v.bytes->data;
        *len  = v.bytes->len;
        return DGX_TCL_OK;
    }
    int32_t c = text_of(x, v, t, out);
    *data     = (const uint8_t *)t->bytes;
    *len      = t->len;
    return c;
}

/* invalid ... "c" at position 3: the byte of bytes as its character, of a text the character it begins */
static int32_t bad_char(dgxt_ctx_t *x, const char *what, const uint8_t *data, size_t len, size_t at, bool pure, dgxt_value_t *out)
{
    uint32_t cp = data[at];
    if (!pure) dgxt_utf8_get((const char *)data + at, len - at, &cp);
    dgxt_failf(x, out, "invalid %s \"%c\" at position %d", what, (int)cp, (int)at);
    DGXT_ERROR_CODE_TEXT(x, out, "TCL BINARY DECODE INVALID");
    return DGX_TCL_ERROR;
}

static bool is_space(uint8_t ch)
{
    return ch == ' ' || (ch >= '\t' && ch <= '\r');
}

static int32_t encode_hex(dgxt_ctx_t *x, const uint8_t *data, size_t len, dgxt_value_t *out)
{
    if (!len) return *out = dgxt_value_empty(), DGX_TCL_OK;
    dgxt_str_t *s = len <= BYTES_MAX / 2 ? dgxt_str_alloc(MEM(x), len * 2) : NULL;
    if (!s) return dgxt_fail_nomem(out);
    for (size_t i = 0; i < len; i++) {
        s->bytes[2 * i]     = "0123456789abcdef"[data[i] >> 4];
        s->bytes[2 * i + 1] = "0123456789abcdef"[data[i] & 15];
    }
    *out = (dgxt_value_t){.kind = DGXT_STR, .str = s};
    return DGX_TCL_OK;
}

static int32_t decode_hex(dgxt_ctx_t *x, const uint8_t *data, size_t len, bool pure, bool strict, dgxt_value_t *out)
{
    dgxt_bytes_t *b;
    size_t        size = (len + 1) / 2, cut = 0, n = 0, p = 0;
    int32_t       c = result_alloc(x, size, &b, out);
    if (c) return c;
    while (p < len) {
        unsigned value = 0;
        int      i;
        for (i = 0; i < 2; i++) {
            if (p >= len) {
                value <<= 4;
                break;
            }
            int d = hex_value((char)data[p++]);
            if (d < 0) {
                if (strict || !is_space(data[p - 1])) {
                    dgxt_drop(MEM(x), (dgxt_value_t){.kind = DGXT_BYTES, .bytes = b});
                    return bad_char(x, "hexadecimal digit", data, len, p - 1, pure, out);
                }
                i--;
                continue;
            }
            value = value << 4 | (unsigned)d;
        }
        if (i < 2) cut++;
        b->data[n++] = (uint8_t)value;
    }
    if (cut > size) cut = size;
    return result_done(x, b, n - cut, out);
}

/* the end of a line of uuencode: \t \v \f \r, then a newline, which ends what is looked at, as in Tcl */
static bool uu_wrap_good(const char *text, size_t len)
{
    for (size_t i = 0; i < len && text[i] != '\n'; i++)
        if (text[i] != '\t' && text[i] != '\v' && text[i] != '\f' && text[i] != '\r') return false;
    return true;
}

/* the options -maxlen and -wrapchar of an encoding, the words before its data, checked in their order: uu of uuencode */
static int32_t wrap_options(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, bool uu, int32_t *maxlen, dgxt_value_t *wrap, dgxt_value_t *out)
{
    dgxt_text_t t;
    bool        is;
    int32_t     c;
    for (uint32_t i = 0; i + 1 < n; i += 2) {
        if ((c = is_option(x, w[i], "-maxlen", &is, out))) return c;
        if (is) {
            if ((c = dgxt_get_int(x, w[i + 1], maxlen, out))) return c;
            if (uu ? *maxlen < 5 || *maxlen > 85 : *maxlen < 0)
                return FAIL_CODED(x, out, "line length out of range", "TCL BINARY ENCODE LINE_LENGTH");
            continue;
        }
        if ((c = is_option(x, w[i], "-wrapchar", &is, out))) return c;
        if (!is) return bad_option(x, w[i], "\": must be -maxlen or -wrapchar", out);
        if (uu && ((c = text_of(x, w[i + 1], &t, out)) || !uu_wrap_good(t.bytes, t.len)))
            return c ? c : FAIL_CODED(x, out, "invalid wrapchar; will defeat decoding", "TCL BINARY ENCODE WRAPCHAR");
        *wrap = w[i + 1];
    }
    return DGX_TCL_OK;
}

static int32_t encode_base64(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    int32_t      maxlen = 0, c;
    dgxt_value_t wrap   = dgxt_value_ctext("\n", 1);
    if (n < 1 || n % 2 == 0) return dgxt_wrong_args(x, out, "binary encode base64 ?-maxlen len? ?-wrapchar char? data");
    if ((c = wrap_options(x, w, n, false, &maxlen, &wrap, out))) return c;
    dgxt_text_t    wt;
    const uint8_t *wc;
    size_t         wlen;
    bool           pure;
    if ((c = coded_data(x, wrap, &wt, &wc, &wlen, &pure, out))) return c;
    if (!wlen) maxlen = 0;
    dgxt_bin_t   d;
    dgxt_value_t made;
    if ((c = dgxt_get_bytes(x, w[n - 1], &d, &made, out))) return c;
    if (!d.len) {
        dgxt_drop(MEM(x), made);
        return *out = dgxt_value_empty(), DGX_TCL_OK;
    }
    uint64_t size = ((uint64_t)d.len * 4 / 3 + 3) & ~(uint64_t)3;
    bool     text = false;
    if (maxlen > 0 && size > (uint64_t)maxlen) {
        uint64_t adjusted = size + wlen * (size / (uint64_t)maxlen);
        if (size % (uint64_t)maxlen == 0) adjusted -= wlen;
        size = adjusted;
        /* the characters of a text that wraps the lines make a text, those of bytes bytes */
        text = !pure;
    }
    dgxt_bytes_t *b;
    if ((c = result_alloc(x, size, &b, out))) {
        dgxt_drop(MEM(x), made);
        return c;
    }
    uint8_t *cur = b->data, *limit = b->data + size;
    int32_t  col = 0;
#define OUTPUT(ch)                                           \
    do {                                                     \
        *cur++ = (uint8_t)(ch);                              \
        if (maxlen > 0 && cur != limit && ++col == maxlen) { \
            memcpy(cur, wc, wlen);                           \
            cur += wlen;                                     \
            col = 0;                                         \
        }                                                    \
    } while (0)
    for (size_t i = 0; i < d.len; i += 3) {
        uint8_t a0 = d.data[i], a1 = i + 1 < d.len ? d.data[i + 1] : 0, a2 = i + 2 < d.len ? d.data[i + 2] : 0;
        OUTPUT(b64_digits[a0 >> 2]);
        OUTPUT(b64_digits[(a0 & 3) << 4 | a1 >> 4]);
        OUTPUT(i + 1 < d.len ? b64_digits[(a1 & 15) << 2 | a2 >> 6] : '=');
        OUTPUT(i + 2 < d.len ? b64_digits[a2 & 63] : '=');
    }
#undef OUTPUT
    dgxt_drop(MEM(x), made);
    if (!text) return result_done(x, b, (size_t)size, out);
    c = result_text(x, (const char *)b->data, (size_t)size, out);
    dgxt_drop(MEM(x), (dgxt_value_t){.kind = DGXT_BYTES, .bytes = b});
    return c;
}

static int32_t decode_base64(dgxt_ctx_t *x, const uint8_t *data, size_t len, bool pure, bool strict, dgxt_value_t *out)
{
    dgxt_bytes_t *b;
    size_t        size = ((len + 3) & ~(size_t)3) / 4 * 3, cut = 0, n = 0, p = 0;
    uint8_t       ch = 0;
    int32_t       c  = result_alloc(x, size, &b, out);
    if (c) return c;
    while (p < len) {
        uint32_t value = 0;
        for (int i = 0; i < 4; i++) {
            /* at the end at most two = are supposed; a block that would need more is dropped */
            if (p < len) ch = data[p++];
            else if (i > 1) ch = '=';
            else {
                if (strict) goto bad;
                cut += 3;
                break;
            }
            /* past an = only = may come, which strict asks for; else the rest is skipped */
            if (cut) {
                if (ch == '=' && i > 1) {
                    value <<= 6;
                    cut++;
                } else if (!strict) i--;
                else goto bad;
            } else if (ch >= 'A' && ch <= 'Z') value = value << 6 | (uint32_t)(ch - 'A');
            else if (ch >= 'a' && ch <= 'z') value = value << 6 | (uint32_t)(ch - 'a' + 26);
            else if (ch >= '0' && ch <= '9') value = value << 6 | (uint32_t)(ch - '0' + 52);
            else if (ch == '+') value = value << 6 | 62;
            else if (ch == '/') value = value << 6 | 63;
            else if (ch == '=' && (!strict || i > 1)) {
                value <<= 6;
                if (i) cut++;
            } else if (strict) goto bad;
            else i--;
        }
        if (n + 3 <= size) {
            b->data[n++] = (uint8_t)(value >> 16);
            b->data[n++] = (uint8_t)(value >> 8);
            b->data[n++] = (uint8_t)value;
        }
        if (cut && p < len && strict) goto bad;
    }
    return result_done(x, b, cut < n ? n - cut : 0, out);
bad:
    dgxt_drop(MEM(x), (dgxt_value_t){.kind = DGXT_BYTES, .bytes = b});
    return bad_char(x, "base64 character", data, len, p - 1, pure, out);
}

static int32_t encode_uu(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    int32_t      maxlen = 61, c;
    dgxt_value_t wrap   = dgxt_value_ctext("\n", 1);
    if (n < 1 || n % 2 == 0) return dgxt_wrong_args(x, out, "binary encode uuencode ?-maxlen len? ?-wrapchar char? data");
    if ((c = wrap_options(x, w, n, true, &maxlen, &wrap, out))) return c;
    /* 5, 9, 13 ... */
    maxlen = ((maxlen - 1) & -4) + 1;
    dgxt_text_t wt;
    if ((c = text_of(x, wrap, &wt, out))) return c;
    dgxt_bin_t   d;
    dgxt_value_t made;
    if ((c = dgxt_get_bytes(x, w[n - 1], &d, &made, out))) return c;
    size_t        raw  = (size_t)(maxlen - 1) * 3 / 4;
    uint64_t      size = ((uint64_t)maxlen + wt.len) * ((d.len + raw - 1) / raw);
    dgxt_bytes_t *b;
    if ((c = result_alloc(x, size, &b, out))) {
        dgxt_drop(MEM(x), made);
        return c;
    }
    uint8_t *cur  = b ? b->data : NULL;
    uint32_t bits = 0, acc = 0;
    for (size_t at = 0; at < d.len;) {
        size_t line = d.len - at < raw ? d.len - at : raw;
        *cur++      = (uint8_t)uu_digits[line];
        for (size_t i = 0; i < line; i++) {
            acc = acc << 8 | d.data[at++];
            for (bits += 8; bits > 6; bits -= 6)
                *cur++ = (uint8_t)uu_digits[(acc >> (bits - 6)) & 63];
        }
        if (bits) {
            acc <<= 8;
            *cur++ = (uint8_t)uu_digits[(acc >> (bits + 2)) & 63];
            bits   = 0;
        }
        memcpy(cur, wt.bytes, wt.len);
        cur += wt.len;
    }
    dgxt_drop(MEM(x), made);
    return result_done(x, b, b ? (size_t)(cur - b->data) : 0, out);
}

static int32_t decode_uu(dgxt_ctx_t *x, const uint8_t *data, size_t len, bool pure, bool strict, dgxt_value_t *out)
{
    dgxt_bytes_t *b;
    size_t        size = ((len + 3) & ~(size_t)3) / 4 * 3, n = 0, p = 0;
    int           line = -1;
    int32_t       c    = result_alloc(x, size, &b, out);
    if (c) return c;
    while (p < len) {
        int d[4] = {0, 0, 0, 0};
        if (line < 0) {
            uint8_t ch = data[p++];
            if (ch < 32 || ch > 96) {
                if (strict || !is_space(ch)) goto bad;
                continue;
            }
            line = (ch - 32) & 63;
        }
        /* a group of four characters, white space between them skipped but where strict asks for the rest of a line */
        for (int i = 0; i < 4; i++) {
            if (p >= len) continue;
            uint8_t ch = data[p++];
            d[i]       = ch;
            if (ch < 32 || ch > 96) {
                if (strict) {
                    if (!is_space(ch)) goto bad;
                    if (ch == '\n') goto short_data;
                }
                i--;
            }
        }
        if (line > 0) {
            if (n < size) b->data[n++] = (uint8_t)(((d[0] - 32) & 63) << 2 | ((d[1] - 32) & 63) >> 4);
            if (--line > 0) {
                if (n < size) b->data[n++] = (uint8_t)(((d[1] - 32) & 63) << 4 | ((d[2] - 32) & 63) >> 2);
                if (--line > 0) {
                    if (n < size) b->data[n++] = (uint8_t)(((d[2] - 32) & 63) << 6 | ((d[3] - 32) & 63));
                    line--;
                }
            }
        }
        /* at the end of a line the rest of it is skipped, up to a newline */
        if (line == 0 && p < len) {
            line = -1;
            do {
                uint8_t ch = data[p++];
                if (ch == '\n') break;
                if (ch >= 32 && ch <= 96) {
                    p--;
                    break;
                }
                if (strict || !is_space(ch)) goto bad;
            } while (p < len);
        }
    }
    if (line > 0 && strict) goto short_data;
    return result_done(x, b, n, out);
short_data:
    dgxt_drop(MEM(x), b ? (dgxt_value_t){.kind = DGXT_BYTES, .bytes = b} : dgxt_value_none());
    return FAIL_CODED(x, out, "short uuencode data", "TCL BINARY DECODE SHORT");
bad:
    dgxt_drop(MEM(x), b ? (dgxt_value_t){.kind = DGXT_BYTES, .bytes = b} : dgxt_value_none());
    return bad_char(x, "uuencode character", data, len, p - 1, pure, out);
}

static const char *const codings[] = {"base64", "hex", "uuencode"};

/* binary encode and binary decode: the coding, written whole, then its words */
static int32_t b_coding(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, bool decode, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c;
    if (n < 1) return dgxt_wrong_args(x, out, decode ? "binary decode subcommand ?arg ...?" : "binary encode subcommand ?arg ...?");
    if ((c = text_of(x, w[0], &t, out))) return c;
    int which = find_name(codings, 3, t.bytes, t.len);
    if (which < 0) {
        c = dgxt_fail(x, out, "unknown subcommand \"", t.bytes, t.len, "\": must be base64, hex, or uuencode");
        dgxt_error_code(x, out, DGXT_EC_SUBCOMMAND, t.bytes, t.len, false);
        return c;
    }
    w++, n--;
    if (!decode) {
        if (which == 0) return encode_base64(x, w, n, out);
        if (which == 2) return encode_uu(x, w, n, out);
        if (n != 1) return dgxt_wrong_args(x, out, "binary encode hex data");
        dgxt_bin_t   d;
        dgxt_value_t made;
        if ((c = dgxt_get_bytes(x, w[0], &d, &made, out))) return c;
        c = encode_hex(x, d.data, d.len, out);
        dgxt_drop(MEM(x), made);
        return c;
    }
    static const char *const usage[] = {"binary decode base64 ?options? data", "binary decode hex ?options? data",
                                        "binary decode uuencode ?options? data"};
    bool                     strict  = false, is;
    if (n < 1 || n > 2) return dgxt_wrong_args(x, out, usage[which]);
    if (n == 2) {
        if ((c = is_option(x, w[0], "-strict", &is, out))) return c;
        if (!is) return bad_option(x, w[0], "\": must be -strict", out);
        strict = true;
    }
    const uint8_t *data;
    size_t         len;
    bool           pure;
    if ((c = coded_data(x, w[n - 1], &t, &data, &len, &pure, out))) return c;
    if (which == 0) return decode_base64(x, data, len, pure, strict, out);
    if (which == 1) return decode_hex(x, data, len, pure, strict, out);
    return decode_uu(x, data, len, pure, strict, out);
}

/* ---- The command --------------------------------------------------------- */

static const char *const subs[] = {"decode", "encode", "format", "scan"};

/* their places by the first letter (dgxt_name_find()) */
static const uint8_t place[27] = {0, 0, 0, 0, 1, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4};

int32_t dgxt_cmd_binary(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out)
{
    dgxt_text_t t;
    int32_t     c = text_of(x, w[0], &t, out);
    if (c) return c;
    switch (dgxt_name_find(subs, place, t.bytes, t.len)) {
    case 0:
        return b_coding(x, w + 1, n - 1, true, out);
    case 1:
        return b_coding(x, w + 1, n - 1, false, out);
    case 2:
        return b_format(x, w + 1, n - 1, out);
    case 3:
        return b_scan(x, w + 1, n - 1, out);
    default:
        c = dgxt_fail(x, out, "unknown or ambiguous subcommand \"", t.bytes, t.len, "\": must be decode, encode, format, or scan");
        dgxt_error_code(x, out, DGXT_EC_SUBCOMMAND, t.bytes, t.len, false);
        return c;
    }
}

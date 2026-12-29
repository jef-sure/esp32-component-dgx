/*
 * num.c
 *
 *  Numbers of the Tcl interpreter: integers of 32 bits and floats read from
 *  text and written as text, truth values, and the integer arithmetic of
 *  Tcl in which a result that does not fit is an error.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/*
 * Conversions between decimal text and float are exact: the reading gives
 * the float nearest to the decimal value, ties to the even one, and the
 * writing gives the fewest digits that read back to the same float. Both
 * work on integers of up to 640 bits, enough for any float and for the 120
 * significant digits a text is read to.
 */

#define BN_WORDS 20

typedef struct
{
    uint32_t w[BN_WORDS]; /* least significant word first */
    int      n;           /* words in use: w[n - 1] != 0, or n == 0 for zero */
} bn_t;

static void bn_set(bn_t *a, uint64_t v)
{
    a->n = 0;
    while (v) {
        a->w[a->n++] = (uint32_t)v;
        v >>= 32;
    }
}

static void bn_mul_add_small(bn_t *a, uint32_t m, uint32_t add)
{
    uint64_t carry = add;
    for (int i = 0; i < a->n; i++) {
        uint64_t t = (uint64_t)a->w[i] * m + carry;
        a->w[i]    = (uint32_t)t;
        carry      = t >> 32;
    }
    if (carry && a->n < BN_WORDS) a->w[a->n++] = (uint32_t)carry;
}

static const uint32_t pow10[9] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000};

DGXT_RARE static void bn_mul_pow10(bn_t *a, int n)
{
    for (; n >= 9; n -= 9)
        bn_mul_add_small(a, 1000000000u, 0);
    if (n > 0) bn_mul_add_small(a, pow10[n], 0);
}

/* divides by d and returns the remainder */
static uint32_t bn_div_small(bn_t *a, uint32_t d)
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

static void bn_shl(bn_t *a, int bits)
{
    if (!a->n || bits <= 0) return;
    int words = bits / 32, shift = bits % 32;
    int n = a->n + words + 1;
    if (n > BN_WORDS) n = BN_WORDS;
    for (int i = n - 1; i >= 0; i--) {
        int      src = i - words;
        uint32_t hi  = src >= 0 && src < a->n ? a->w[src] : 0;
        uint32_t lo  = src - 1 >= 0 && src - 1 < a->n ? a->w[src - 1] : 0;
        a->w[i]      = shift ? (hi << shift) | (lo >> (32 - shift)) : hi;
    }
    a->n = n;
    while (a->n && !a->w[a->n - 1])
        a->n--;
}

static int bn_cmp(const bn_t *a, const bn_t *b)
{
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (int i = a->n - 1; i >= 0; i--)
        if (a->w[i] != b->w[i]) return a->w[i] < b->w[i] ? -1 : 1;
    return 0;
}

/* r = a + b; r may be a or b */
static void bn_add(bn_t *r, const bn_t *a, const bn_t *b)
{
    int      n     = a->n > b->n ? a->n : b->n;
    uint64_t carry = 0;
    for (int i = 0; i < n; i++) {
        uint64_t t = carry + (i < a->n ? a->w[i] : 0) + (i < b->n ? b->w[i] : 0);
        r->w[i]    = (uint32_t)t;
        carry      = t >> 32;
    }
    r->n = n;
    if (carry && n < BN_WORDS) r->w[r->n++] = (uint32_t)carry;
}

/* a -= b, with a >= b */
static void bn_sub(bn_t *a, const bn_t *b)
{
    int64_t borrow = 0;
    for (int i = 0; i < a->n; i++) {
        int64_t t = (int64_t)a->w[i] - (i < b->n ? b->w[i] : 0) - borrow;
        borrow    = t < 0;
        a->w[i]   = (uint32_t)(t + (borrow ? (int64_t)1 << 32 : 0));
    }
    while (a->n && !a->w[a->n - 1])
        a->n--;
}

static int bn_bitlen(const bn_t *a)
{
    if (!a->n) return 0;
    return (a->n - 1) * 32 + 32 - __builtin_clz(a->w[a->n - 1]);
}

static int bn_bit(const bn_t *a, int i)
{
    if (i < 0 || i / 32 >= a->n) return 0;
    return (a->w[i / 32] >> (i % 32)) & 1;
}

/* whether any bit below bit number i is set */
static bool bn_any_below(const bn_t *a, int i)
{
    for (int w = 0; w < a->n && w * 32 < i; w++) {
        uint32_t mask = i - w * 32 >= 32 ? 0xffffffffu : (1u << (i - w * 32)) - 1;
        if (a->w[w] & mask) return true;
    }
    return false;
}

static float float_of_bits(uint32_t bits)
{
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

static uint32_t bits_of_float(float f)
{
    uint32_t bits;
    memcpy(&bits, &f, sizeof bits);
    return bits;
}

/*
 * The float nearest to q * 2^bexp, where sticky tells that the true value
 * lies a little above that, ties to even, subnormal results and overflow to
 * infinity included.
 */
DGXT_RARE static float bn_to_float(const bn_t *q, int bexp, bool sticky, bool neg)
{
    uint32_t sign = neg ? 0x80000000u : 0;
    int      len  = bn_bitlen(q);
    if (!len) return float_of_bits(sign);
    int ue = len - 1 + bexp; /* the value is 1.xxx * 2^ue */
    if (ue > 127) return float_of_bits(sign | 0x7f800000u);
    int keep  = ue >= -126 ? 24 : ue + 150; /* bits of the mantissa down to 2^-149 */
    int shift = len - keep;                 /* bits of q below the last one kept */
    if (keep <= 0) {
        /* below half of the smallest subnormal, or exactly at half of it with nothing to make it more: zero */
        bool round_up = keep == 0 && (sticky || bn_any_below(q, len - 1));
        return float_of_bits(sign | (round_up ? 1u : 0u));
    }
    uint32_t m = 0;
    for (int i = len - 1; i >= shift && i >= 0; i--)
        m = m << 1 | (uint32_t)bn_bit(q, i);
    if (shift < 0) m <<= -shift;
    bool round = shift > 0 && bn_bit(q, shift - 1);
    bool rest  = sticky || (shift > 1 && bn_any_below(q, shift - 1));
    if (round && (rest || (m & 1))) m++;
    if (ue < -126) return float_of_bits(sign | m); /* subnormal; a carry into bit 23 makes the smallest normal by itself */
    if (m == 1u << 24) {
        m >>= 1;
        if (++ue > 127) return float_of_bits(sign | 0x7f800000u);
    }
    return float_of_bits(sign | (uint32_t)(ue + 127) << 23 | (m & 0x7fffffu));
}

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* whether text, len bytes, begins with word in any case */
static bool starts_nocase(const char *text, size_t len, const char *word)
{
    size_t n = strlen(word);
    if (len < n) return false;
    for (size_t i = 0; i < n; i++)
        if (lower((unsigned char)text[i]) != word[i]) return false;
    return true;
}

static int digit_value(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = lower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 99;
}

static bool is_digit(int c)
{
    return c >= '0' && c <= '9';
}

/* the most significant digits a decimal text is read to; the rest only tell whether more follows */
#define MAX_DIGITS 120

/*
 * A float in decimal: the digits from text[0] to the end of the exponent,
 * which the caller has checked. Reads up to MAX_DIGITS significant digits
 * into an integer and rounds that times a power of ten to a float.
 */
static float decimal_to_float(const char *text, size_t len, bool neg)
{
    bn_t   d;
    int    nd = 0, dexp = 0; /* the value is d * 10^dexp */
    bool   sticky = false, point = false;
    size_t p = 0;
    bn_set(&d, 0);
    uint32_t chunk        = 0;
    int      chunk_digits = 0;
    for (; p < len; p++) {
        int c = (unsigned char)text[p];
        if (c == '.') {
            point = true;
            continue;
        }
        if (!is_digit(c)) break;
        if (nd == 0 && c == '0') { /* leading zeros only move the point */
            if (point) dexp--;
            continue;
        }
        if (nd < MAX_DIGITS) {
            chunk = chunk * 10 + (uint32_t)(c - '0');
            if (++chunk_digits == 9) {
                bn_mul_add_small(&d, 1000000000u, chunk);
                chunk = 0, chunk_digits = 0;
            }
            nd++;
            if (point) dexp--;
        } else {
            sticky |= c != '0';
            if (!point) dexp++;
        }
    }
    if (chunk_digits) bn_mul_add_small(&d, pow10[chunk_digits], chunk);
    if (p < len) { /* the exponent: e, a sign, digits; a huge one saturates */
        p++;
        bool eneg = false;
        if (text[p] == '+' || text[p] == '-') eneg = text[p++] == '-';
        int e = 0;
        for (; p < len && is_digit((unsigned char)text[p]); p++)
            if (e < 100000) e = e * 10 + (text[p] - '0');
        dexp += eneg ? -e : e;
    }
    if (!nd) return float_of_bits(neg ? 0x80000000u : 0);
    int mag = nd + dexp; /* 10^(mag - 1) <= value < 10^mag */
    if (mag > 39) return float_of_bits((neg ? 0x80000000u : 0) | 0x7f800000u);
    if (mag < -45) return float_of_bits(neg ? 0x80000000u : 0);
    if (dexp >= 0) {
        bn_mul_pow10(&d, dexp);
        return bn_to_float(&d, 0, sticky, neg);
    }
    /*
     * d / 10^n: shift d left far enough for the quotient to keep 26 bits
     * or more, then divide by powers of ten; a remainder anywhere means the
     * true value is above the quotient.
     */
    int n = -dexp;
    int k = 27 + (n * 1701 + 511) / 512 - bn_bitlen(&d); /* 1701 / 512 > log2(10) */
    if (k < 0) k = 0;
    bn_shl(&d, k);
    for (; n >= 9; n -= 9)
        sticky |= bn_div_small(&d, 1000000000u) != 0;
    if (n > 0) sticky |= bn_div_small(&d, pow10[n]) != 0;
    return bn_to_float(&d, -k, sticky, neg);
}

/* the low 32 bits of v as an int32_t: v is from -2^31 to 2^32 - 1 */
static int32_t int32_of(int64_t v)
{
    return (int32_t)(v > INT32_MAX ? v - 0x100000000LL : v);
}

size_t dgxt_num_scan(const char *text, size_t len, unsigned flags, dgxt_num_t *num)
{
    size_t p   = 0;
    bool   neg = false;
    num->kind  = DGXT_NUM_NONE;
    if ((flags & DGXT_NUM_SIGN) && p < len && (text[p] == '+' || text[p] == '-')) neg = text[p++] == '-';
    if (p >= len) return 0;

    /* Inf, Infinity, NaN, NaN(hex digits) */
    if (starts_nocase(text + p, len - p, "inf")) {
        p += starts_nocase(text + p, len - p, "infinity") ? 8 : 3;
        num->kind = DGXT_NUM_FLOAT;
        num->f    = float_of_bits((neg ? 0x80000000u : 0) | 0x7f800000u);
        return p;
    }
    if (starts_nocase(text + p, len - p, "nan")) {
        p += 3;
        /* a payload of 1 to 13 hex digits in parentheses, as Tcl takes it; anything else is not part of the number */
        if (p < len && text[p] == '(') {
            size_t q = p + 1;
            while (q < len && digit_value((unsigned char)text[q]) < 16)
                q++;
            if (q < len && text[q] == ')' && q - p - 1 >= 1 && q - p - 1 <= 13) p = q + 1;
        }
        num->kind = DGXT_NUM_FLOAT;
        num->f    = float_of_bits(0x7fc00000u);
        return p;
    }

    /* 0x, 0b, 0o and at least one digit of that base */
    if (text[p] == '0' && p + 2 < len) {
        int c     = lower((unsigned char)text[p + 1]);
        int radix = c == 'x' ? 16 : c == 'b' ? 2 : c == 'o' ? 8 : 0;
        if (radix && digit_value((unsigned char)text[p + 2]) < radix) {
            uint64_t v = 0, limit = neg ? 0x80000000u : flags & DGXT_NUM_U32 ? 0xffffffffu : 0x7fffffffu;
            bool     over = false;
            for (p += 2; p < len && digit_value((unsigned char)text[p]) < radix; p++) {
                v = v * (uint64_t)radix + (uint64_t)digit_value((unsigned char)text[p]);
                if (v > limit) over = true, v = limit + 1;
            }
            num->kind = over ? DGXT_NUM_OVERFLOW : DGXT_NUM_INT;
            num->i    = over ? 0 : int32_of(neg ? -(int64_t)v : (int64_t)v);
            return p;
        }
    }

    /* decimal: digits, a point, digits, at least one digit in all; then an exponent if it has digits */
    size_t start = p, int_digits = 0, frac_digits = 0;
    for (; p < len && is_digit((unsigned char)text[p]); p++)
        int_digits++;
    bool point = p < len && text[p] == '.';
    if (point)
        for (p++; p < len && is_digit((unsigned char)text[p]); p++)
            frac_digits++;
    if (!int_digits && !frac_digits) return 0;
    bool exponent = false;
    if (p < len && lower((unsigned char)text[p]) == 'e') {
        size_t q = p + 1;
        if (q < len && (text[q] == '+' || text[q] == '-')) q++;
        if (q < len && is_digit((unsigned char)text[q])) {
            exponent = true;
            for (p = q; p < len && is_digit((unsigned char)text[p]); p++)
                ;
        }
    }
    if (point || exponent) {
        num->kind = DGXT_NUM_FLOAT;
        num->f    = decimal_to_float(text + start, p - start, neg);
        return p;
    }
    uint64_t v = 0, limit = neg ? 0x80000000u : flags & DGXT_NUM_U32 ? 0xffffffffu : 0x7fffffffu;
    bool     over = false;
    for (size_t q = start; q < p; q++) {
        v = v * 10 + (uint64_t)(text[q] - '0');
        if (v > limit) over = true, v = limit + 1;
    }
    num->kind = over ? DGXT_NUM_OVERFLOW : DGXT_NUM_INT;
    num->i    = over ? 0 : int32_of(neg ? -(int64_t)v : (int64_t)v);
    return p;
}

static bool is_space(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}

DGXT_STEP static dgxt_num_kind_t parse_whole(const char *text, size_t len, unsigned flags, dgxt_num_t *num)
{
    size_t start = 0, end = len;
    while (start < end && is_space((unsigned char)text[start]))
        start++;
    while (end > start && is_space((unsigned char)text[end - 1]))
        end--;
    size_t used = dgxt_num_scan(text + start, end - start, flags, num);
    if (!used || used != end - start) num->kind = DGXT_NUM_NONE;
    return num->kind;
}

dgxt_num_kind_t dgxt_num_parse(const char *text, size_t len, dgxt_num_t *num)
{
    return parse_whole(text, len, DGXT_NUM_SIGN, num);
}

dgxt_num_kind_t dgxt_num_parse_u32(const char *text, size_t len, dgxt_num_t *num)
{
    return parse_whole(text, len, DGXT_NUM_SIGN | DGXT_NUM_U32, num);
}

dgxt_num_kind_t dgxt_num_parse_64(const char *text, size_t len, int64_t *i, dgxt_num_t *num)
{
    if (dgxt_num_parse(text, len, num) == DGXT_NUM_INT) *i = num->i;
    if (num->kind != DGXT_NUM_OVERFLOW) return num->kind;
    /* an integer, whose sign, prefix and digits the reading has checked */
    const char *p = text, *end = text + len;
    while (is_space((unsigned char)*p))
        p++;
    while (is_space((unsigned char)end[-1]))
        end--;
    bool neg = *p == '-';
    p += *p == '-' || *p == '+';
    int      c     = end - p > 2 && p[0] == '0' ? p[1] | 0x20 : 0;
    unsigned base  = c == 'x' ? 16 : c == 'o' ? 8 : c == 'b' ? 2 : 10;
    uint64_t limit = (uint64_t)INT64_MAX + neg, v = 0;
    for (p += base == 10 ? 0 : 2; p < end; p++) {
        unsigned d = *p <= '9' ? (unsigned)(*p - '0') : (unsigned)((*p | 0x20) - 'a' + 10);
        if (__builtin_mul_overflow(v, (uint64_t)base, &v) || v > limit || d > limit - v) return DGXT_NUM_OVERFLOW;
        v += d;
    }
    *i = neg ? (int64_t)(0 - v) : (int64_t)v;
    return num->kind = DGXT_NUM_INT;
}

size_t dgxt_num_int64_text(int64_t value, char out[DGXT_NUM_TEXT_MAX])
{
    /* groups of nine digits, each of which divides in 32 bits */
    uint64_t u  = value < 0 ? 0 - (uint64_t)value : (uint64_t)value;
    char    *p  = out + DGXT_NUM_TEXT_MAX - 1;
    size_t   n  = 0;
    char    *at = p;
    do {
        uint32_t part = (uint32_t)(u % 1000000000u);
        u /= 1000000000u;
        for (int i = 0; u ? i < 9 : part || (!i && at == p); i++, part /= 10)
            *--at = (char)('0' + part % 10);
    } while (u);
    if (value < 0) *--at = '-';
    n = (size_t)(p - at);
    memmove(out, at, n);
    out[n] = 0;
    return n;
}

bool dgxt_num_bad_octal(const char *text, size_t len)
{
    size_t p = 0;
    while (p < len && is_space((unsigned char)text[p]))
        p++;
    if (p < len && (text[p] == '+' || text[p] == '-')) p++;
    if (p >= len || text[p] != '0') return false;
    p++;
    if (p < len && (text[p] == 'o' || text[p] == 'O')) p++;
    while (p < len && text[p] >= '0' && text[p] <= '9')
        p++;
    while (p < len && is_space((unsigned char)text[p]))
        p++;
    return p == len;
}

DGXT_HOT size_t dgxt_num_int_text(int32_t value, char out[DGXT_NUM_TEXT_MAX])
{
    char     digits[11];
    int      n = 0;
    uint32_t v = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
    do {
        digits[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    size_t len = 0;
    if (value < 0) out[len++] = '-';
    while (n)
        out[len++] = digits[--n];
    out[len] = '\0';
    return len;
}

/*
 * The shortest digits of a positive finite float by the free-format
 * algorithm of Steele and White as Burger and Dybvig give it: the value is
 * 0.d1d2... * 10^k. With an even mantissa the ends of the interval that
 * reads back to the float belong to it, since reading rounds ties to even.
 */
DGXT_RARE static int shortest_digits(uint32_t bits, char digits[12], int *k_out)
{
    uint32_t be = bits >> 23 & 0xff, frac = bits & 0x7fffff;
    uint32_t f          = be ? frac | 0x800000u : frac;
    int      e          = be ? (int)be - 150 : -149;
    bool     even       = !(f & 1);
    bool     uneven_gap = be > 1 && frac == 0; /* the float below is nearer than the one above */
    bn_t     r, s, mp, mm, t;
    if (e >= 0) {
        bn_set(&r, f);
        bn_shl(&r, e + (uneven_gap ? 2 : 1));
        bn_set(&s, uneven_gap ? 4 : 2);
        bn_set(&mp, 1);
        bn_shl(&mp, e + (uneven_gap ? 1 : 0));
        bn_set(&mm, 1);
        bn_shl(&mm, e);
    } else {
        bn_set(&r, (uint64_t)f << (uneven_gap ? 2 : 1));
        bn_set(&s, 1);
        bn_shl(&s, (uneven_gap ? 2 : 1) - e);
        bn_set(&mp, uneven_gap ? 2 : 1);
        bn_set(&mm, 1);
    }
    /* k = ceil(log10(v)) or one less: from the binary exponent of the leading bit, times log10(2) a little short */
    int     x  = e + 32 - __builtin_clz(f) - 1;
    int64_t xl = (int64_t)x * 1292913986; /* log10(2) * 2^32, truncated */
    int     k  = (int)(xl >= 0 ? (xl + 0xffffffffLL) / 0x100000000LL : -((-xl) / 0x100000000LL));
    if (k >= 0) {
        bn_mul_pow10(&s, k);
    } else {
        bn_mul_pow10(&r, -k);
        bn_mul_pow10(&mp, -k);
        bn_mul_pow10(&mm, -k);
    }
    bn_add(&t, &r, &mp);
    if (even ? bn_cmp(&t, &s) >= 0 : bn_cmp(&t, &s) > 0) {
        bn_mul_add_small(&s, 10, 0);
        k++;
    }
    int nd = 0;
    for (;;) {
        bn_mul_add_small(&r, 10, 0);
        bn_mul_add_small(&mp, 10, 0);
        bn_mul_add_small(&mm, 10, 0);
        int d = 0;
        while (bn_cmp(&r, &s) >= 0) {
            bn_sub(&r, &s);
            d++;
        }
        bn_add(&t, &r, &mp);
        bool low  = even ? bn_cmp(&r, &mm) <= 0 : bn_cmp(&r, &mm) < 0;
        bool high = even ? bn_cmp(&t, &s) >= 0 : bn_cmp(&t, &s) > 0;
        if (!low && !high && nd < 11) {
            digits[nd++] = (char)('0' + d);
            continue;
        }
        if (low && high) { /* both ends reachable: the nearer digit, ties to even */
            bn_add(&t, &r, &r);
            int c = bn_cmp(&t, &s);
            if (c > 0 || (c == 0 && (d & 1))) d++;
        } else if (high) {
            d++;
        }
        digits[nd++] = (char)('0' + d);
        break;
    }
    /* a last digit of 10 carries into the ones before it */
    for (int i = nd - 1; i > 0 && digits[i] > '9'; i--) {
        digits[i] = '0';
        digits[i - 1]++;
    }
    if (digits[0] > '9') {
        digits[0] = '1';
        nd        = 1;
        k++;
    }
    while (nd > 1 && digits[nd - 1] == '0')
        nd--;
    *k_out = k;
    return nd;
}

size_t dgxt_num_float_text(float value, char out[DGXT_NUM_TEXT_MAX])
{
    uint32_t bits = bits_of_float(value);
    size_t   len  = 0;
    if ((bits & 0x7f800000u) == 0x7f800000u) {
        const char *word = bits & 0x7fffffu ? "NaN" : bits & 0x80000000u ? "-Inf" : "Inf";
        len              = strlen(word);
        memcpy(out, word, len + 1);
        return len;
    }
    if (bits & 0x80000000u) out[len++] = '-';
    bits &= 0x7fffffffu;
    if (!bits) {
        memcpy(out + len, "0.0", 4);
        return len + 3;
    }
    char digits[12];
    int  k;
    int  nd = shortest_digits(bits, digits, &k);
    int  x  = k - 1; /* the power of ten of the first digit */
    if (x < -4 || x > 16) {
        out[len++] = digits[0];
        if (nd > 1) {
            out[len++] = '.';
            for (int i = 1; i < nd; i++)
                out[len++] = digits[i];
        }
        out[len++] = 'e';
        out[len++] = x < 0 ? '-' : '+';
        char exp[4];
        int  ne = 0, ax = x < 0 ? -x : x;
        do {
            exp[ne++] = (char)('0' + ax % 10);
            ax /= 10;
        } while (ax);
        while (ne)
            out[len++] = exp[--ne];
    } else if (x < 0) {
        out[len++] = '0';
        out[len++] = '.';
        for (int i = -1; i > x; i--)
            out[len++] = '0';
        for (int i = 0; i < nd; i++)
            out[len++] = digits[i];
    } else {
        for (int i = 0; i <= x; i++)
            out[len++] = i < nd ? digits[i] : '0';
        out[len++] = '.';
        if (nd > x + 1)
            for (int i = x + 1; i < nd; i++)
                out[len++] = digits[i];
        else out[len++] = '0';
    }
    out[len] = '\0';
    return len;
}

dgxt_bool_t dgxt_num_bool(const char *text, size_t len)
{
    /* the words and how many letters tell each from the others */
    static const struct
    {
        const char *word;
        uint8_t     unique;
        uint8_t     value;
    } words[] = {
        {"true",  1, 1},
        {"false", 1, 0},
        {"yes",   1, 1},
        {"no",    1, 0},
        {"on",    2, 1},
        {"off",   2, 0},
    };
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        size_t n = strlen(words[i].word);
        if (len < words[i].unique || len > n) continue;
        size_t j = 0;
        while (j < len && lower((unsigned char)text[j]) == words[i].word[j])
            j++;
        if (j == len) return words[i].value ? DGXT_BOOL_TRUE : DGXT_BOOL_FALSE;
    }
    dgxt_num_t num;
    switch (dgxt_num_parse(text, len, &num)) {
    case DGXT_NUM_INT:
        return num.i ? DGXT_BOOL_TRUE : DGXT_BOOL_FALSE;
    case DGXT_NUM_FLOAT:
        if (num.f != num.f) return DGXT_BOOL_NAN;
        return num.f != 0.0f ? DGXT_BOOL_TRUE : DGXT_BOOL_FALSE;
    case DGXT_NUM_OVERFLOW:
        return DGXT_BOOL_OVERFLOW;
    default:
        return DGXT_BOOL_NONE;
    }
}

const char *dgxt_num_status_text(dgxt_num_status_t status)
{
    switch (status) {
    case DGXT_NUM_ERR_OVERFLOW:
        return "integer overflow";
    case DGXT_NUM_ERR_DIVZERO:
        return "divide by zero";
    case DGXT_NUM_ERR_NEGSHIFT:
        return "negative shift argument";
    case DGXT_NUM_ERR_ZEROPOW:
        return "exponentiation of zero by negative power";
    case DGXT_NUM_ERR_NAN:
        return "floating point value is Not a Number";
    default:
        return "";
    }
}

dgxt_num_status_t dgxt_int_add(int32_t a, int32_t b, int32_t *r)
{
    int32_t v;
    if (__builtin_add_overflow(a, b, &v)) return DGXT_NUM_ERR_OVERFLOW;
    *r = v;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_sub(int32_t a, int32_t b, int32_t *r)
{
    int32_t v;
    if (__builtin_sub_overflow(a, b, &v)) return DGXT_NUM_ERR_OVERFLOW;
    *r = v;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_mul(int32_t a, int32_t b, int32_t *r)
{
    int32_t v;
    if (__builtin_mul_overflow(a, b, &v)) return DGXT_NUM_ERR_OVERFLOW;
    *r = v;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_div(int32_t a, int32_t b, int32_t *r)
{
    if (b == 0) return DGXT_NUM_ERR_DIVZERO;
    if (a == INT32_MIN && b == -1) return DGXT_NUM_ERR_OVERFLOW;
    int32_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
    *r = q;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_muldiv(int32_t a, int32_t b, int32_t c, int32_t *r)
{
    int32_t p;
    if (!__builtin_mul_overflow(a, b, &p)) return dgxt_int_div(p, c, r); /* most products, without a division of 64 bits */
    if (c == 0) return DGXT_NUM_ERR_DIVZERO;
    const int64_t v = (int64_t)a * b;
    int64_t       q = v / c;
    if (((v < 0) != (c < 0)) && q * c != v) q--;
    if (q < INT32_MIN || q > INT32_MAX) return DGXT_NUM_ERR_OVERFLOW;
    *r = (int32_t)q;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_mod(int32_t a, int32_t b, int32_t *r)
{
    if (b == 0) return DGXT_NUM_ERR_DIVZERO;
    if (b == -1) {
        *r = 0;
        return DGXT_NUM_OK;
    }
    int32_t m = a % b;
    if (m != 0 && ((m < 0) != (b < 0))) m += b;
    *r = m;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_pow(int32_t a, int32_t b, int32_t *r)
{
    if (b < 0) {
        if (a == 0) return DGXT_NUM_ERR_ZEROPOW;
        *r = a == 1 ? 1 : a == -1 ? (b & 1 ? -1 : 1) : 0;
        return DGXT_NUM_OK;
    }
    int32_t result = 1, base = a;
    while (b) {
        if (b & 1)
            if (__builtin_mul_overflow(result, base, &result)) return DGXT_NUM_ERR_OVERFLOW;
        b >>= 1;
        if (b && __builtin_mul_overflow(base, base, &base)) return DGXT_NUM_ERR_OVERFLOW;
    }
    *r = result;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_shl(int32_t a, int32_t b, int32_t *r)
{
    if (b < 0) return DGXT_NUM_ERR_NEGSHIFT;
    if (a == 0) {
        *r = 0;
        return DGXT_NUM_OK;
    }
    if (b >= 32) return DGXT_NUM_ERR_OVERFLOW;
    int64_t v = (int64_t)a * ((int64_t)1 << b);
    if (v < INT32_MIN || v > INT32_MAX) return DGXT_NUM_ERR_OVERFLOW;
    *r = (int32_t)v;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_shr(int32_t a, int32_t b, int32_t *r)
{
    if (b < 0) return DGXT_NUM_ERR_NEGSHIFT;
    if (b >= 32) {
        *r = a < 0 ? -1 : 0;
        return DGXT_NUM_OK;
    }
    /* rounds down for negative a as an arithmetic shift does, without relying on one */
    *r = a >= 0 ? a >> b : -1 - ((-1 - a) >> b);
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_bits_shl(int32_t a, int32_t b, int32_t *r)
{
    *r = (uint32_t)b >= 32 ? 0 : int32_of((int64_t)((uint32_t)a << b));
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_bits_shr(int32_t a, int32_t b, int32_t *r)
{
    *r = (uint32_t)b >= 32 ? 0 : int32_of((int64_t)((uint32_t)a >> b));
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_neg(int32_t a, int32_t *r)
{
    if (a == INT32_MIN) return DGXT_NUM_ERR_OVERFLOW;
    *r = -a;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_int_abs(int32_t a, int32_t *r)
{
    if (a == INT32_MIN) return DGXT_NUM_ERR_OVERFLOW;
    *r = a < 0 ? -a : a;
    return DGXT_NUM_OK;
}

dgxt_num_status_t dgxt_float_to_int(float f, int32_t *r)
{
    if (f != f) return DGXT_NUM_ERR_NAN;
    /* -2^31 is a float and an int32_t; 2^31 is the first float above INT32_MAX */
    if (!(f >= -2147483648.0f && f < 2147483648.0f)) return DGXT_NUM_ERR_OVERFLOW;
    *r = (int32_t)f;
    return DGXT_NUM_OK;
}

/* an integer against a float, as dgxt_num_cmp tells */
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

int dgxt_num_cmp(const dgxt_num_t *a, const dgxt_num_t *b)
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

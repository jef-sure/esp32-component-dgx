/*
 * text.c
 *
 *  Text of the Tcl interpreter: characters of UTF-8 strings and the
 *  backslash sequences that scripts and lists share.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl_priv.h"

size_t dgxt_utf8_put(uint32_t cp, char out[DGXT_UTF8_MAX])
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xc0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 0x3f));
        return 2;
    }
    if (cp > 0x10ffff) cp = 0xfffd;
    if (cp < 0x10000) {
        out[0] = (char)(0xe0 | cp >> 12);
        out[1] = (char)(0x80 | (cp >> 6 & 0x3f));
        out[2] = (char)(0x80 | (cp & 0x3f));
        return 3;
    }
    out[0] = (char)(0xf0 | cp >> 18);
    out[1] = (char)(0x80 | (cp >> 12 & 0x3f));
    out[2] = (char)(0x80 | (cp >> 6 & 0x3f));
    out[3] = (char)(0x80 | (cp & 0x3f));
    return 4;
}

size_t dgxt_utf8_get(const char *text, size_t len, uint32_t *cp)
{
    const unsigned char *s = (const unsigned char *)text;
    unsigned             c = s[0];
    size_t               n;
    uint32_t             v, min;
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    if (c >= 0xc2 && c <= 0xdf) n = 2, v = c & 0x1f, min = 0x80;
    else if (c >= 0xe0 && c <= 0xef) n = 3, v = c & 0x0f, min = 0x800;
    else if (c >= 0xf0 && c <= 0xf4) n = 4, v = c & 0x07, min = 0x10000;
    else n = 0, v = 0, min = 0;
    if (n && n <= len) {
        size_t i = 1;
        for (; i < n && (s[i] & 0xc0) == 0x80; i++)
            v = v << 6 | (s[i] & 0x3f);
        if (i == n && v >= min && v <= 0x10ffff) {
            *cp = v;
            return n;
        }
    }
    *cp = c; /* not a well-formed sequence: the byte alone */
    return 1;
}

size_t dgxt_utf8_count(const char *text, size_t len)
{
    size_t   count = 0;
    uint32_t cp;
    for (size_t p = 0; p < len; count++)
        p += (unsigned char)text[p] < 0x80 ? 1 : dgxt_utf8_get(text + p, len - p, &cp);
    return count;
}

size_t dgxt_utf8_offset(const char *text, size_t len, size_t index)
{
    size_t   p = 0;
    uint32_t cp;
    for (; p < len && index; index--)
        p += (unsigned char)text[p] < 0x80 ? 1 : dgxt_utf8_get(text + p, len - p, &cp);
    return p;
}

int dgxt_name_find(const char *const *names, const uint8_t place[27], const char *text, size_t len)
{
    unsigned letter = len ? (unsigned)(unsigned char)text[0] - 'a' : 26;
    int      found  = -1;
    if (letter >= 26) return -1;
    for (int i = place[letter]; i < place[letter + 1]; i++) {
        const char *name = names[i];
        size_t      k    = 1;
        while (k < len && name[k] && name[k] == text[k])
            k++;
        if (k < len) continue;
        if (!name[k]) return i;
        found = found == -1 ? i : -2;
    }
    return found < 0 ? -1 : found;
}

size_t dgxt_text_eol(char *text, size_t len)
{
    size_t to = 0;
    for (size_t p = 0; p < len; p++) {
        if (text[p] != '\r') text[to++] = text[p];
        else if (p + 1 == len || text[p + 1] != '\n') text[to++] = '\n';
    }
    return to;
}

static int hex_value(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* up to max hex digits from text[p], stopping before the value passes limit; *digits says how many were taken */
static uint32_t hex_digits(const char *text, size_t len, size_t p, int max, uint32_t limit, int *digits)
{
    uint32_t v = 0;
    int      n = 0;
    for (; n < max && p + (size_t)n < len; n++) {
        int h = hex_value((unsigned char)text[p + (size_t)n]);
        if (h < 0 || (v << 4 | (uint32_t)h) > limit) break;
        v = v << 4 | (uint32_t)h;
    }
    *digits = n;
    return v;
}

DGXT_RARE size_t dgxt_backslash(const char *text, size_t len, char out[DGXT_UTF8_MAX], size_t *used)
{
    if (len < 2) {
        out[0] = '\\';
        *used  = 1;
        return 1;
    }
    int c = (unsigned char)text[1];
    switch (c) {
    case 'a':
        out[0] = '\a';
        break;
    case 'b':
        out[0] = '\b';
        break;
    case 'f':
        out[0] = '\f';
        break;
    case 'n':
        out[0] = '\n';
        break;
    case 'r':
        out[0] = '\r';
        break;
    case 't':
        out[0] = '\t';
        break;
    case 'v':
        out[0] = '\v';
        break;
    case '\n': {
        size_t p = 2;
        while (p < len && (text[p] == ' ' || text[p] == '\t'))
            p++;
        out[0] = ' ';
        *used  = p;
        return 1;
    }
    case 'x': {
        int      n;
        uint32_t v = hex_digits(text, len, 2, 2, 0xff, &n);
        if (!n) break;
        *used = 2 + (size_t)n;
        return dgxt_utf8_put(v, out);
    }
    case 'u':
    case 'U': {
        int      n;
        uint32_t v = hex_digits(text, len, 2, c == 'u' ? 4 : 8, 0x10ffff, &n);
        if (!n) break;
        size_t p = 2 + (size_t)n;
        /* a high surrogate and a low one written as two \u sequences are one character */
        if (c == 'u' && n == 4 && v >= 0xd800 && v <= 0xdbff && p + 6 <= len && text[p] == '\\' && text[p + 1] == 'u') {
            int      m;
            uint32_t low = hex_digits(text, len, p + 2, 4, 0xffff, &m);
            if (m == 4 && low >= 0xdc00 && low <= 0xdfff) {
                v = 0x10000 + ((v - 0xd800) << 10) + (low - 0xdc00);
                p += 6;
            }
        }
        *used = p;
        return dgxt_utf8_put(v, out);
    }
    default:
        if (c >= '0' && c <= '7') {
            uint32_t v = 0;
            size_t   p = 1;
            while (p < len && p < 4 && text[p] >= '0' && text[p] <= '7' && (v << 3 | (uint32_t)(text[p] - '0')) <= 0377)
                v = v << 3 | (uint32_t)(text[p++] - '0');
            *used = p;
            return dgxt_utf8_put(v, out);
        }
        if (c >= 0x80) { /* a character of more than one byte stands for itself whole */
            uint32_t cp;
            size_t   n = dgxt_utf8_get(text + 1, len - 1, &cp);
            for (size_t i = 0; i < n; i++)
                out[i] = text[1 + i];
            *used = 1 + n;
            return n;
        }
        out[0] = (char)c;
        break;
    }
    *used = 2;
    if (c == 'x' || c == 'u' || c == 'U') out[0] = (char)c;
    return 1;
}

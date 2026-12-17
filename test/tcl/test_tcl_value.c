/*
 * test_tcl_value.c
 *
 *  Values of the Tcl interpreter: cells and references, strings and their
 *  growth, the text of a value, the number and truth it reads as and the
 *  number a string keeps, strings of a module read in place, messages of
 *  errors. Each run with memory that fails at the first allocation, the
 *  second and so on, both from malloc() and from a block.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_tcl_priv.h"
#include "asan_cap.h"

/* ---- Memory that counts and fails --------------------------------------- */

typedef struct
{
    dgx_tcl_block_t *block;   /* NULL: malloc() */
    long             calls;   /* allocations asked for */
    long             fail_at; /* the one that fails; 0: none */
    bool             failed;
} test_memory_t;

static void *test_alloc(void *arg, size_t size)
{
    test_memory_t *t = arg;
    if (++t->calls == t->fail_at) {
        t->failed = true;
        return NULL;
    }
    return t->block ? dgx_tcl_block_alloc(t->block, size) : malloc(size);
}

static void test_free(void *arg, void *ptr, size_t size)
{
    test_memory_t *t = arg;
    if (t->block) dgx_tcl_block_free(t->block, ptr, size);
    else free(ptr);
}

static test_memory_t counting;
static dgxt_mem_t    mem = {test_alloc, test_free, &counting, 0, 0, 0, NULL};

static uint64_t block_space[(64 << 10) / 8];

/*
 * Runs a scenario with allocation number N failing, for N = 1, 2, ... until
 * it runs through with no failure: each time it ends with the right result
 * or with out of memory, and holds no memory after. Twice: with malloc(),
 * where the sanitizer sees past the end of every piece, and with a block.
 */
static void exhaust(const char *name, bool (*scenario)(dgxt_mem_t *m))
{
    for (int use_block = 0; use_block < 2; use_block++) {
        for (long n = 1;; n++) {
            test_memory_t t = {.fail_at = n};
            if (use_block) t.block = dgx_tcl_block_init(block_space, sizeof block_space);
            dgxt_mem_t m    = {test_alloc, test_free, &t, 0, 0, 0, NULL};
            bool       done = scenario(&m);
            if (m.used) fprintf(stderr, "%s: failing allocation %ld leaves %zu bytes\n", name, n, m.used);
            CHECK(m.used == 0);
            if (use_block) {
                size_t free_bytes, largest;
                CHECK(dgxt_block_check(t.block, &free_bytes, &largest) && free_bytes == largest);
            }
            if (!t.failed) {
                CHECK(done);
                break;
            }
        }
    }
}

static bool text_is(dgxt_mem_t *m, dgxt_value_t v, const char *expected)
{
    dgxt_text_t t;
    if (dgxt_text_of(m, v, &t) != DGXT_OK) return false;
    return t.len == strlen(expected) && !memcmp(t.bytes, expected, t.len) && t.bytes[t.len] == 0;
}

static dgxt_value_t str(const char *text)
{
    dgxt_value_t v;
    CHECK(dgxt_str_new(&mem, text, strlen(text), &v) == DGXT_OK);
    return v;
}

/* ---- Cells -------------------------------------------------------------- */

static void test_cells(void)
{
    CHECK(sizeof(dgxt_value_t) == 2 * sizeof(void *));
    CHECK(text_is(&mem, dgxt_value_int(42), "42"));
    CHECK(text_is(&mem, dgxt_value_int(-2147483647 - 1), "-2147483648"));
    CHECK(text_is(&mem, dgxt_value_float(1.5f), "1.5"));
    CHECK(text_is(&mem, dgxt_value_float(3.0f), "3.0"));
    CHECK(text_is(&mem, dgxt_value_float(0.1f), "0.1"));
    CHECK(text_is(&mem, dgxt_value_empty(), ""));
    CHECK(!DGXT_COUNTED(DGXT_INT) && !DGXT_COUNTED(DGXT_USTR) && !DGXT_COUNTED(DGXT_ULIST) && DGXT_COUNTED(DGXT_STR) && DGXT_COUNTED(DGXT_LIST));

    /* the empty text takes no memory */
    long         calls = counting.calls;
    dgxt_value_t e;
    CHECK(dgxt_str_new(&mem, "x", 0, &e) == DGXT_OK && e.kind == DGXT_EMPTY);
    CHECK(counting.calls == calls && mem.used == 0);

    /* references */
    dgxt_value_t s = str("hello");
    CHECK(s.kind == DGXT_STR && s.str->refs == 1 && mem.used > 0);
    dgxt_value_t slot = dgxt_value_none();
    dgxt_set(&mem, &slot, s);
    CHECK(s.str->refs == 2);
    dgxt_set(&mem, &slot, s); /* the same value again */
    CHECK(s.str->refs == 2);
    dgxt_set(&mem, &slot, dgxt_value_int(1));
    CHECK(s.str->refs == 1 && slot.kind == DGXT_INT);
    dgxt_drop(&mem, dgxt_ref(s));
    CHECK(s.str->refs == 1);
    dgxt_drop(&mem, s);
    CHECK(mem.used == 0);
    dgxt_drop(&mem, dgxt_value_int(5)); /* nothing to let go */
    dgxt_drop(&mem, dgxt_value_none());
}

/* ---- Strings ------------------------------------------------------------ */

static void test_strings(void)
{
    dgxt_value_t s = str("abc");
    CHECK(text_is(&mem, s, "abc") && s.str->len == 3);
    CHECK(dgxt_str_append(&mem, &s, "def", 3) == DGXT_OK);
    CHECK(text_is(&mem, s, "abcdef"));
    CHECK(dgxt_str_append(&mem, &s, "", 0) == DGXT_OK && text_is(&mem, s, "abcdef"));

    /* the text may come from the string itself */
    dgxt_text_t t;
    dgxt_text_peek(s, &t);
    CHECK(dgxt_str_append(&mem, &s, t.bytes, t.len) == DGXT_OK);
    CHECK(text_is(&mem, s, "abcdefabcdef"));
    dgxt_text_peek(s, &t);
    CHECK(dgxt_str_append(&mem, &s, t.bytes + 1, 3) == DGXT_OK);
    CHECK(text_is(&mem, s, "abcdefabcdefbcd"));
    dgxt_drop(&mem, s);

    /* a string held elsewhere too is copied, the other holder keeps its text */
    s                 = str("one");
    dgxt_value_t keep = dgxt_ref(s);
    CHECK(dgxt_str_append(&mem, &s, " two", 4) == DGXT_OK);
    CHECK(text_is(&mem, s, "one two") && text_is(&mem, keep, "one"));
    CHECK(s.str != keep.str && keep.str->refs == 1 && s.str->refs == 1);
    dgxt_drop(&mem, s);
    dgxt_drop(&mem, keep);

    /* appending to a value of another kind appends to its text */
    dgxt_value_t n = dgxt_value_int(12);
    CHECK(dgxt_str_append(&mem, &n, "3", 1) == DGXT_OK && n.kind == DGXT_STR && text_is(&mem, n, "123"));
    dgxt_num_t num;
    CHECK(dgxt_num_of(n, &num) == DGXT_NUM_INT && num.i == 123);
    /* the number kept goes when the text changes */
    CHECK(dgxt_str_append(&mem, &n, "4", 1) == DGXT_OK && dgxt_num_of(n, &num) == DGXT_NUM_INT && num.i == 1234);
    CHECK(dgxt_str_append(&mem, &n, "x", 1) == DGXT_OK && dgxt_num_of(n, &num) == DGXT_NUM_NONE);
    dgxt_drop(&mem, n);
    dgxt_value_t e = dgxt_value_empty();
    CHECK(dgxt_str_append(&mem, &e, "z", 1) == DGXT_OK && text_is(&mem, e, "z"));
    dgxt_drop(&mem, e);

    /* a string that grows by appending is moved seldom */
    long calls = counting.calls;
    s          = dgxt_value_empty();
    for (int i = 0; i < 10000; i++)
        CHECK(dgxt_str_append(&mem, &s, "ab", 2) == DGXT_OK);
    CHECK(s.str->len == 20000 && counting.calls - calls <= 15);
    dgxt_drop(&mem, s);

    /* with memory for the exact size only, the exact size is taken: strings longer than the pieces cut from pages, which count by their size */
    s           = str("01234567890123456789012345678901234567890123456789");
    size_t held = mem.used;
    mem.limit   = held + 100;
    dgxt_value_t big;
    CHECK(dgxt_str_new(&mem, "abcdefghijklmnopqrstuvwxyz", 26, &big) == DGXT_OK);
    dgxt_drop(&mem, big);
    CHECK(dgxt_str_append(&mem, &s, "0123456789012345678901234", 25) == DGXT_OK);
    CHECK(text_is(&mem, s, "012345678901234567890123456789012345678901234567890123456789012345678901234"));
    CHECK(dgxt_str_append(&mem, &s, "0123456789012345678901234567890123456789", 40) == DGXT_ERR_NOMEM);
    CHECK(text_is(&mem, s, "012345678901234567890123456789012345678901234567890123456789012345678901234"));
    mem.limit = 0;
    dgxt_drop(&mem, s);
    CHECK(mem.used == 0);
}

/* ---- Bytes -------------------------------------------------------------- */

static dgxt_value_t bytes(const char *data, size_t len)
{
    dgxt_value_t v;
    CHECK(dgxt_bytes_new(&mem, (const uint8_t *)data, len, &v) == DGXT_OK);
    return v;
}

/* the bytes a value stands for, as dgxt_bytes_of() reads them */
static bool bytes_are(dgxt_value_t v, const char *data, size_t len, bool in_place)
{
    dgxt_bin_t   b;
    dgxt_value_t made;
    size_t       wide;
    uint32_t     cp;
    if (dgxt_bytes_of(&mem, v, &b, &made, &wide, &cp) != DGXT_OK || wide != SIZE_MAX) return false;
    bool ok = b.len == len && !memcmp(b.data, data, len) && b.data[len] == 0 && (made.kind == DGXT_NONE) == in_place;
    dgxt_drop(&mem, made);
    return ok;
}

static void test_bytes(void)
{
    /* no bytes are the empty string, which takes no memory */
    long         calls = counting.calls;
    dgxt_value_t e     = bytes("", 0);
    CHECK(e.kind == DGXT_EMPTY && counting.calls == calls && DGXT_COUNTED(DGXT_BYTES));

    /* 1000 bytes take 1000 bytes and a header, their text none while they are all below 0x80 */
    uint8_t data[1000];
    for (int i = 0; i < 1000; i++)
        data[i] = (uint8_t)('a' + i % 26);
    dgxt_value_t v;
    CHECK(dgxt_bytes_new(&mem, data, sizeof data, &v) == DGXT_OK && v.kind == DGXT_BYTES && v.bytes->high == 0);
    CHECK(mem.used == offsetof(dgxt_bytes_t, data) + 1001 && mem.used <= 1001 + 32);
    dgxt_text_t t;
    CHECK(dgxt_text_peek(v, &t) && t.bytes == (const char *)v.bytes->data && t.len == 1000 && mem.used == offsetof(dgxt_bytes_t, data) + 1001);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);

    /* from 0x80 on a byte is two bytes of the text, made when it is first asked for, and kept */
    uint32_t high = 0;
    for (int i = 0; i < 1000; i++)
        high += (data[i] = (uint8_t)(i * 7)) >= 0x80;
    CHECK(dgxt_bytes_new(&mem, data, sizeof data, &v) == DGXT_OK && v.bytes->high == high && high > 400);
    size_t held = mem.used;
    CHECK(held == offsetof(dgxt_bytes_t, data) + 1001 && !dgxt_text_peek(v, &t));
    CHECK(dgxt_text_of(&mem, v, &t) == DGXT_OK && t.len == 1000 + high && dgxt_utf8_count(t.bytes, t.len) == 1000 && mem.used > held + 1000 + high);
    uint32_t cp;
    CHECK(dgxt_utf8_get(t.bytes + dgxt_utf8_offset(t.bytes, t.len, 20), t.len, &cp) == 2 && cp == 140);
    CHECK(bytes_are(v, (const char *)data, sizeof data, true));
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);

    /* the text of bytes \x41\xe9\x00; bytes read back from it, made anew */
    v = bytes("A\xe9", 3);
    CHECK(dgxt_text_of(&mem, v, &t) == DGXT_OK && t.len == 4 && !memcmp(t.bytes, "A\xc3\xa9\0", 5));
    dgxt_value_t s;
    CHECK(dgxt_str_new(&mem, t.bytes, t.len, &s) == DGXT_OK && bytes_are(s, "A\xe9", 3, false));
    dgxt_drop(&mem, s);
    dgxt_drop(&mem, v);

    /* a text of ASCII, and a number, are their own bytes */
    s = str("plain");
    CHECK(bytes_are(s, "plain", 5, true) && bytes_are(dgxt_value_int(-12), "-12", 3, true) && bytes_are(dgxt_value_empty(), "", 0, true));
    dgxt_drop(&mem, s);
    /* a byte that begins no character of UTF-8 is the character of its value */
    s = str("\xff!");
    CHECK(bytes_are(s, "\xff!", 2, false));
    dgxt_drop(&mem, s);
    /* a character above U+00FF is no byte: its number among the characters, and the character */
    s = str("ab\xc3\xa9\xe2\x82\xac");
    dgxt_bin_t   b;
    dgxt_value_t made;
    size_t       wide;
    CHECK(dgxt_bytes_of(&mem, s, &b, &made, &wide, &cp) == DGXT_OK && wide == 3 && cp == 0x20ac && made.kind == DGXT_NONE);
    dgxt_drop(&mem, s);

    /* bytes as a number and a truth value: only those below 0x80 can be */
    dgxt_num_t num;
    v = bytes(" 42 ", 4);
    CHECK(dgxt_num_of(v, &num) == DGXT_NUM_INT && num.i == 42);
    dgxt_drop(&mem, v);
    v = bytes("yes", 3);
    CHECK(dgxt_bool_of(v) == DGXT_BOOL_TRUE);
    dgxt_drop(&mem, v);
    v = bytes("4\xb2", 2);
    CHECK(dgxt_num_of(v, &num) == DGXT_NUM_NONE && dgxt_bool_of(v) == DGXT_BOOL_NONE && v.bytes->text.kind == DGXT_NONE);
    dgxt_drop(&mem, v);

    /* appends: in place while held once, with room; the text kept goes */
    v = dgxt_value_empty();
    CHECK(dgxt_bytes_append(&mem, &v, (const uint8_t *)"ab", 2) == DGXT_OK && v.kind == DGXT_BYTES && v.bytes->cap >= 4);
    dgxt_bytes_t *was = v.bytes;
    CHECK(dgxt_bytes_append(&mem, &v, (const uint8_t *)"\x80", 1) == DGXT_OK && v.bytes == was && v.bytes->high == 1);
    CHECK(dgxt_text_of(&mem, v, &t) == DGXT_OK && v.bytes->text.kind == DGXT_STR);
    CHECK(dgxt_bytes_append(&mem, &v, v.bytes->data, 1) == DGXT_OK && v.bytes == was && v.bytes->text.kind == DGXT_NONE);
    CHECK(text_is(&mem, v, "ab\xc2\x80\x61"));
    dgxt_value_t keep = dgxt_ref(v);
    CHECK(dgxt_bytes_append(&mem, &v, (const uint8_t *)"z", 1) == DGXT_OK && v.bytes != keep.bytes && text_is(&mem, keep, "ab\xc2\x80\x61") &&
          text_is(&mem, v, "ab\xc2\x80\x61z"));
    dgxt_drop(&mem, keep);
    dgxt_drop(&mem, v);

    /* the bytes themselves appended, which move to have room */
    v = bytes("abc", 3);
    CHECK(v.bytes->cap == 3 && dgxt_bytes_append(&mem, &v, v.bytes->data + 1, 2) == DGXT_OK && text_is(&mem, v, "abcbc"));
    dgxt_drop(&mem, v);

    /* bytes grown by appending are moved seldom */
    calls = counting.calls;
    v     = dgxt_value_empty();
    for (int i = 0; i < 10000; i++)
        CHECK(dgxt_bytes_append(&mem, &v, (const uint8_t *)"\x01\xfe", 2) == DGXT_OK);
    CHECK(v.bytes->len == 20000 && v.bytes->high == 10000 && counting.calls - calls <= 15);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);
}

/* ---- Numbers ------------------------------------------------------------ */

static void test_numbers(void)
{
    static const struct
    {
        const char     *text;
        dgxt_num_kind_t kind;
        int32_t         i;
        float           f;
    } cases[] = {
        {"42",          DGXT_NUM_INT,      42, 0   },
        {"  -7\t",      DGXT_NUM_INT,      -7, 0   },
        {"0x1F",        DGXT_NUM_INT,      31, 0   },
        {"08",          DGXT_NUM_INT,      8,  0   },
        {"1.5",         DGXT_NUM_FLOAT,    0,  1.5f},
        {"1e3",         DGXT_NUM_FLOAT,    0,  1e3f},
        {"99999999999", DGXT_NUM_OVERFLOW, 0,  0   },
        {"abc",         DGXT_NUM_NONE,     0,  0   },
        {"1 2",         DGXT_NUM_NONE,     0,  0   },
    };
    for (size_t k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        dgxt_value_t s     = str(cases[k].text);
        long         calls = counting.calls;
        size_t       used  = mem.used;
        dgxt_num_t   num;
        for (int pass = 0; pass < 2; pass++) {
            CHECK(dgxt_num_of(s, &num) == cases[k].kind);
            if (cases[k].kind == DGXT_NUM_INT) CHECK(num.i == cases[k].i);
            if (cases[k].kind == DGXT_NUM_FLOAT) CHECK(num.f == cases[k].f);
        }
        /* read without memory, and kept in the string */
        CHECK(counting.calls == calls && mem.used == used);
        CHECK(s.str->num == cases[k].kind + 1);
        dgxt_drop(&mem, s);
    }

    /* the second read takes the kept number: the text is not read again */
    dgxt_value_t s = str("42");
    dgxt_num_t   num;
    CHECK(dgxt_num_of(s, &num) == DGXT_NUM_INT && num.i == 42);
    s.str->bytes[0] = '5';
    CHECK(dgxt_num_of(s, &num) == DGXT_NUM_INT && num.i == 42);
    dgxt_drop(&mem, s);

    CHECK(dgxt_num_of(dgxt_value_int(-3), &num) == DGXT_NUM_INT && num.i == -3);
    CHECK(dgxt_num_of(dgxt_value_float(2.5f), &num) == DGXT_NUM_FLOAT && num.f == 2.5f);
    CHECK(dgxt_num_of(dgxt_value_empty(), &num) == DGXT_NUM_NONE);
}

static void test_truth(void)
{
    static const struct
    {
        const char *text;
        dgxt_bool_t b;
    } cases[] = {
        {"true",        DGXT_BOOL_TRUE    },
        {"FALSE",       DGXT_BOOL_FALSE   },
        {"yes",         DGXT_BOOL_TRUE    },
        {"of",          DGXT_BOOL_FALSE   },
        {"o",           DGXT_BOOL_NONE    },
        {"1",           DGXT_BOOL_TRUE    },
        {" 0 ",         DGXT_BOOL_FALSE   },
        {"0.0",         DGXT_BOOL_FALSE   },
        {"0x10",        DGXT_BOOL_TRUE    },
        {"NaN",         DGXT_BOOL_NAN     },
        {"1e99",        DGXT_BOOL_TRUE    },
        {"99999999999", DGXT_BOOL_OVERFLOW},
        {" true",       DGXT_BOOL_NONE    },
        {"maybe",       DGXT_BOOL_NONE    },
        {"",            DGXT_BOOL_NONE    },
    };
    for (size_t k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        dgxt_value_t s     = str(cases[k].text);
        long         calls = counting.calls;
        CHECK(dgxt_bool_of(s) == cases[k].b);
        CHECK(dgxt_bool_of(s) == cases[k].b);
        CHECK(counting.calls == calls);
        dgxt_drop(&mem, s);
    }
    CHECK(dgxt_bool_of(dgxt_value_int(0)) == DGXT_BOOL_FALSE);
    CHECK(dgxt_bool_of(dgxt_value_int(-1)) == DGXT_BOOL_TRUE);
    CHECK(dgxt_bool_of(dgxt_value_float(NAN)) == DGXT_BOOL_NAN);
    CHECK(dgxt_bool_of(dgxt_value_float(0.25f)) == DGXT_BOOL_TRUE);
}

/*
 * A list whose text is not made yet still reads as a number or a boolean
 * without memory, as its text would: one element written as it is.
 */
static void test_lists_as_scalars(void)
{
    dgxt_value_t five = dgxt_value_int(5), sp = str(" 5"), yes = str("yes"), a = str("a"), one, spaced, two, nested, word, none;
    dgxt_value_t pair[2] = {a, five};
    CHECK(dgxt_list_new(&mem, &five, 1, &one) == DGXT_OK);
    CHECK(dgxt_list_new(&mem, &sp, 1, &spaced) == DGXT_OK);
    CHECK(dgxt_list_new(&mem, pair, 2, &two) == DGXT_OK);
    CHECK(dgxt_list_new(&mem, &one, 1, &nested) == DGXT_OK);
    CHECK(dgxt_list_new(&mem, &yes, 1, &word) == DGXT_OK);
    CHECK(dgxt_list_new(&mem, NULL, 0, &none) == DGXT_OK && none.kind == DGXT_EMPTY);
    long       calls = counting.calls;
    dgxt_num_t num;
    CHECK(dgxt_num_of(one, &num) == DGXT_NUM_INT && num.i == 5);
    CHECK(dgxt_num_of(nested, &num) == DGXT_NUM_INT && num.i == 5);
    CHECK(dgxt_num_of(spaced, &num) == DGXT_NUM_NONE); /* its text is "{ 5}" */
    CHECK(dgxt_num_of(two, &num) == DGXT_NUM_NONE);
    CHECK(dgxt_bool_of(word) == DGXT_BOOL_TRUE);
    CHECK(dgxt_bool_of(one) == DGXT_BOOL_TRUE);
    CHECK(dgxt_bool_of(spaced) == DGXT_BOOL_NONE);
    CHECK(counting.calls == calls);
    CHECK(text_is(&mem, spaced, "{ 5}") && text_is(&mem, nested, "5"));
    /* the same once the text is made */
    CHECK(dgxt_num_of(spaced, &num) == DGXT_NUM_NONE && dgxt_num_of(nested, &num) == DGXT_NUM_INT && num.i == 5);
    dgxt_value_t all[] = {sp, yes, a, one, spaced, two, nested, word};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        dgxt_drop(&mem, all[i]);
    CHECK(mem.used == 0);
}

/* ---- Strings of a module ------------------------------------------------ */

/* a piece of a module: records at offsets divisible by 4 */
static uint32_t module[64];

static size_t put_ustr(size_t at, const char *text, dgxt_num_kind_t kind, int32_t i)
{
    dgxt_ustr_t *u = (dgxt_ustr_t *)(void *)((char *)module + at);
    u->len         = (uint32_t)strlen(text);
    u->num         = (uint8_t)(kind + 1);
    u->i           = i;
    memcpy((char *)(u + 1), text, u->len + 1);
    return (at + sizeof *u + u->len + 1 + 3) & ~(size_t)3;
}

DGXT_USTR_CONST(hello, "hello");

static void test_module_strings(void)
{
    size_t at = 0, seven = at;
    at          = put_ustr(at, "7", DGXT_NUM_INT, 7);
    size_t lie  = at;
    at          = put_ustr(at, "8", DGXT_NUM_INT, 9);
    size_t word = at;
    at          = put_ustr(at, "true", DGXT_NUM_NONE, 0);
    CHECK(at <= sizeof module);
    const dgxt_ustr_t *u7 = (const void *)((char *)module + seven), *u9 = (const void *)((char *)module + lie),
                      *uw = (const void *)((char *)module + word);

    long       calls = counting.calls;
    dgxt_num_t num;
    CHECK(dgxt_num_of(dgxt_value_ustr(u7), &num) == DGXT_NUM_INT && num.i == 7);
    /* the number the compiler wrote is taken as it is: the text is not read */
    CHECK(dgxt_num_of(dgxt_value_ustr(u9), &num) == DGXT_NUM_INT && num.i == 9);
    CHECK(dgxt_num_of(dgxt_value_ustr(uw), &num) == DGXT_NUM_NONE);
    CHECK(dgxt_bool_of(dgxt_value_ustr(uw)) == DGXT_BOOL_TRUE);
    CHECK(text_is(&mem, dgxt_value_ustr(uw), "true"));
    CHECK(counting.calls == calls && mem.used == 0);
    dgxt_drop(&mem, dgxt_value_ustr(u7));

    /* a constant in C: no number given, the text is read */
    CHECK(text_is(&mem, dgxt_value_ustr(&hello.ustr), "hello") && hello.ustr.num == 0);
    CHECK(dgxt_num_of(dgxt_value_ustr(&hello.ustr), &num) == DGXT_NUM_NONE);

    /* appending to a string of a module makes a string */
    dgxt_value_t v = dgxt_value_ustr(u7);
    CHECK(dgxt_str_append(&mem, &v, "5", 1) == DGXT_OK && v.kind == DGXT_STR && text_is(&mem, v, "75"));
    CHECK(dgxt_num_of(v, &num) == DGXT_NUM_INT && num.i == 75);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);
}

/* ---- Errors ------------------------------------------------------------- */

static void test_errors(void)
{
    char         text[DGXT_ERROR_TEXT_MAX];
    dgxt_error_t err = {.status = DGXT_ERR_NOMEM};
    CHECK(dgxt_error_text(&err, text) == 13 && !strcmp(text, "out of memory"));
    err.status = DGXT_ERR_LIST_BRACE;
    dgxt_error_text(&err, text);
    CHECK(!strcmp(text, "unmatched open brace in list"));
    err.status = DGXT_ERR_LIST_QUOTE;
    dgxt_error_text(&err, text);
    CHECK(!strcmp(text, "unmatched open quote in list"));
    err.status    = DGXT_ERR_LIST_AFTER_QUOTE;
    err.quote_len = DGXT_ERROR_QUOTE_MAX;
    memset(err.quote, 'q', DGXT_ERROR_QUOTE_MAX);
    size_t n = dgxt_error_text(&err, text);
    CHECK(!strcmp(text, "list element in quotes followed by \"qqqqqqqqqqqqqqqqqqqq\" instead of space") && n < DGXT_ERROR_TEXT_MAX);
    err.status = DGXT_OK;
    CHECK(dgxt_error_text(&err, text) == 0 && !text[0]);

    /* the message as a value: a string, or a constant without memory */
    err            = (dgxt_error_t){.status = DGXT_ERR_LIST_AFTER_BRACE, .quote_len = 1, .quote = "x"};
    dgxt_value_t v = dgxt_error_value(&mem, &err);
    CHECK(v.kind == DGXT_STR && text_is(&mem, v, "list element in braces followed by \"x\" instead of space"));
    dgxt_drop(&mem, v);
    long calls = counting.calls;
    err.status = DGXT_ERR_NOMEM;
    v          = dgxt_error_value(&mem, &err);
    CHECK(v.kind == DGXT_USTR && text_is(&mem, v, "out of memory") && counting.calls == calls);
    err.status = DGXT_ERR_LIST_BRACE;
    mem.limit  = 1;
    v          = dgxt_error_value(&mem, &err);
    CHECK(v.kind == DGXT_USTR && text_is(&mem, v, "out of memory"));
    mem.limit = 0;
    CHECK(mem.used == 0);
}

/* ---- Out of memory ------------------------------------------------------ */

/* bytes made, appended to, given a text and read from a text; on a failure each is as it was */
static bool scenario_bytes(dgxt_mem_t *m)
{
    dgxt_value_t a = dgxt_value_empty(), s = dgxt_value_none(), made = dgxt_value_none();
    bool         done = false;
    for (int i = 0; i < 10; i++) {
        size_t before = a.kind == DGXT_BYTES ? a.bytes->len : 0;
        if (dgxt_bytes_append(m, &a, (const uint8_t *)"\xe9xyz", 4) != DGXT_OK) {
            CHECK((a.kind == DGXT_BYTES ? a.bytes->len : 0) == before);
            goto out;
        }
    }
    dgxt_text_t t;
    if (dgxt_text_of(m, a, &t) != DGXT_OK) {
        CHECK(a.bytes->text.kind == DGXT_NONE);
        goto out;
    }
    CHECK(t.len == 50);
    if (dgxt_str_new(m, t.bytes, t.len, &s) != DGXT_OK) goto out;
    dgxt_bin_t b;
    size_t     wide;
    uint32_t   cp;
    if (dgxt_bytes_of(m, s, &b, &made, &wide, &cp) != DGXT_OK) {
        CHECK(made.kind == DGXT_NONE);
        goto out;
    }
    CHECK(b.len == 40 && !memcmp(b.data, a.bytes->data, 40) && made.kind == DGXT_BYTES);
    done = true;
out:
    dgxt_drop(m, a);
    dgxt_drop(m, s);
    dgxt_drop(m, made);
    return done;
}

/* on a failure the value is as it was; returns false when the scenario stopped there */
static bool scenario_strings(dgxt_mem_t *m)
{
    dgxt_value_t a, b = dgxt_value_int(7);
    if (dgxt_str_new(m, "first", 5, &a) != DGXT_OK) return false;
    bool done = false;
    for (int i = 0; i < 20; i++) {
        dgxt_text_t t;
        dgxt_text_peek(a, &t);
        size_t before = t.len;
        if (dgxt_str_append(m, &a, "-more", 5) != DGXT_OK) {
            dgxt_text_peek(a, &t);
            CHECK(t.len == before);
            goto out;
        }
    }
    dgxt_value_t  shared = dgxt_ref(a);
    dgxt_status_t st     = dgxt_str_append(m, &a, "!", 1);
    dgxt_drop(m, shared);
    if (st != DGXT_OK) goto out;
    if (dgxt_str_append(m, &b, "7", 1) != DGXT_OK) {
        CHECK(b.kind == DGXT_INT && b.i == 7);
        goto out;
    }
    dgxt_num_t num;
    CHECK(dgxt_num_of(b, &num) == DGXT_NUM_INT && num.i == 77);
    dgxt_error_t err   = {.status = DGXT_ERR_LIST_QUOTE};
    dgxt_value_t msg   = dgxt_error_value(m, &err);
    bool         nomem = msg.kind == DGXT_USTR;
    CHECK(text_is(m, msg, nomem ? "out of memory" : "unmatched open quote in list"));
    dgxt_drop(m, msg);
    if (nomem) goto out;
    dgxt_text_t t;
    dgxt_text_peek(a, &t);
    CHECK(t.len == 5 + 20 * 5 + 1 && !memcmp(t.bytes, "first-more-more", 15) && t.bytes[t.len - 1] == '!');
    done = true;
out:
    dgxt_drop(m, a);
    dgxt_drop(m, b);
    return done;
}

int main(void)
{
    test_cells();
    test_strings();
    test_bytes();
    test_numbers();
    test_truth();
    test_lists_as_scalars();
    test_module_strings();
    test_errors();
    CHECK(mem.used == 0);
    exhaust("strings", scenario_strings);
    exhaust("bytes", scenario_bytes);
    CHECK_DONE();
}

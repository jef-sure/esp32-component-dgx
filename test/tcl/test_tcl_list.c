/*
 * test_tcl_list.c
 *
 *  Lists of the Tcl interpreter: elements written into the text of a list
 *  and the text of a list read into elements, held against what tclsh 8.6
 *  gives; the text a list keeps, lists of a module read in place, appending
 *  and copying before a change, lists nested deep. Each run with memory
 *  that fails at the first allocation, the second and so on, both from
 *  malloc() and from a block.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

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

/* ---- Writing elements --------------------------------------------------- */

/* an element, the text of a list of it alone, and its text after another element: as tclsh 8.6 writes them */
static const struct
{
    const char *element, *first, *other;
} quoted[] = {
    {"",       "{}",           "{}"          },
    {"a",      "a",            "a"           },
    {"abc",    "abc",          "abc"         },
    {"a b",    "{a b}",        "{a b}"       },
    {"#a",     "{#a}",         "#a"          },
    {"a#",     "a#",           "a#"          },
    {"#",      "{#}",          "#"           },
    {"##",     "{##}",         "##"          },
    {"{",      "\\{",          "\\{"         },
    {"}",      "\\}",          "\\}"         },
    {"{a}",    "{{a}}",        "{{a}}"       },
    {"a{",     "a\\{",         "a\\{"        },
    {"a}",     "a\\}",         "a\\}"        },
    {"{}",     "{{}}",         "{{}}"        },
    {"{}}",    "\\{\\}\\}",    "\\{\\}\\}"   },
    {"}{",     "\\}\\{",       "\\}\\{"      },
    {"a{b}c",  "a{b}c",        "a{b}c"       },
    {"{a}b",   "{{a}b}",       "{{a}b}"      },
    {"\\",     "\\\\",         "\\\\"        },
    {"a\\",    "a\\\\",        "a\\\\"       },
    {"\\\\",   "{\\\\}",       "{\\\\}"      },
    {"a\\\\",  "{a\\\\}",      "{a\\\\}"     },
    {"\\a",    "{\\a}",        "{\\a}"       },
    {"\\{",    "{\\{}",        "{\\{}"       },
    {"\\}",    "{\\}}",        "{\\}}"       },
    {"a\\{b",  "{a\\{b}",      "{a\\{b}"     },
    {"x\\}",   "{x\\}}",       "{x\\}}"      },
    {"\\}{",   "\\\\\\}\\{",   "\\\\\\}\\{"  },
    {"\\\\\\", "\\\\\\\\\\\\", "\\\\\\\\\\\\"},
    {"a\\b\\", "a\\\\b\\\\",   "a\\\\b\\\\"  },
    {"[",      "{[}",          "{[}"         },
    {"]",      "\\]",          "\\]"         },
    {"a]b",    "a\\]b",        "a\\]b"       },
    {"a]b c",  "{a]b c}",      "{a]b c}"     },
    {"$",      "{$}",          "{$}"         },
    {"$a]",    "{$a]}",        "{$a]}"       },
    {";",      "{;}",          "{;}"         },
    {"\"",     "{\"}",         "{\"}"        },
    {"\"a",    "{\"a}",        "{\"a}"       },
    {"a\"",    "a\\\"",        "a\\\""       },
    {"a\"b",   "a\\\"b",       "a\\\"b"      },
    {"\"\"",   "{\"\"}",       "{\"\"}"      },
    {"\"]",    "{\"]}",        "{\"]}"       },
    {"a]\"",   "a\\]\\\"",     "a\\]\\\""    },
    {"a{b}]",  "a{b}\\]",      "a{b}\\]"     },
    {"a]{}",   "a\\]{}",       "a\\]{}"      },
    {"{a}]",   "{{a}]}",       "{{a}]}"      },
    {"#]",     "{#]}",         "#\\]"        },
    {"\n",     "{\n}",         "{\n}"        },
    {"\t",     "{\t}",         "{\t}"        },
    {"\v",     "{\v}",         "{\v}"        },
    {"\f",     "{\f}",         "{\f}"        },
    {"\r",     "{\r}",         "{\r}"        },
    {"a\nb",   "{a\nb}",       "{a\nb}"      },
    {"a b{",   "a\\ b\\{",     "a\\ b\\{"    },
    {"{a b",   "\\{a\\ b",     "\\{a\\ b"    },
    {"a\tb{",  "a\\tb\\{",     "a\\tb\\{"    },
    {"a\nb{",  "a\\nb\\{",     "a\\nb\\{"    },
    {"\v{",    "\\v\\{",       "\\v\\{"      },
    {"\f{",    "\\f\\{",       "\\f\\{"      },
    {"\r{",    "\\r\\{",       "\\r\\{"      },
    {"[{",     "\\[\\{",       "\\[\\{"      },
    {";{",     "\\;\\{",       "\\;\\{"      },
    {"${",     "\\$\\{",       "\\$\\{"      },
    {"#a{",    "\\#a\\{",      "#a\\{"       },
    {"#a b{",  "\\#a\\ b\\{",  "#a\\ b\\{"   },
    {"\"a{",   "\\\"a\\{",     "\\\"a\\{"    },
    {"{a]",    "\\{a\\]",      "\\{a\\]"     },
    {"a\\\n",  "a\\\\\\n",     "a\\\\\\n"    },
    {"a\\\nb", "a\\\\\\nb",    "a\\\\\\nb"   },
    {"\\\n",   "\\\\\\n",      "\\\\\\n"     },
    {"]\\",    "\\]\\\\",      "\\]\\\\"     },
    {"]\\\n",  "\\]\\\\\\n",   "\\]\\\\\\n"  },
    {"a\\]",   "{a\\]}",       "{a\\]}"      },
    {"\001",   "\001",         "\001"        },
    {"a\177b", "a\177b",       "a\177b"      },
    {"é",      "é",            "é"           },
    {"a é",    "{a é}",        "{a é}"       },
    {"€{",     "€\\{",         "€\\{"        },
    {"0x10",   "0x10",         "0x10"        },
    {"-1",     "-1",           "-1"          },
};

static void test_quoting(void)
{
    for (size_t k = 0; k < sizeof quoted / sizeof quoted[0]; k++) {
        dgxt_value_t e = str(quoted[k].element), x = str("x"), pair[2] = {x, e}, alone, two;
        CHECK(dgxt_list_new(&mem, &e, 1, &alone) == DGXT_OK && dgxt_list_new(&mem, pair, 2, &two) == DGXT_OK);
        if (!text_is(&mem, alone, quoted[k].first)) fprintf(stderr, "element %zu alone\n", k);
        CHECK(text_is(&mem, alone, quoted[k].first));
        dgxt_text_t t;
        CHECK(dgxt_text_of(&mem, two, &t) == DGXT_OK);
        if (t.len != 2 + strlen(quoted[k].other) || memcmp(t.bytes, "x ", 2) || memcmp(t.bytes + 2, quoted[k].other, t.len - 2))
            fprintf(stderr, "element %zu after another\n", k);
        CHECK(t.len == 2 + strlen(quoted[k].other) && !memcmp(t.bytes + 2, quoted[k].other, t.len - 2));
        dgxt_drop(&mem, alone);
        dgxt_drop(&mem, two);
        dgxt_drop(&mem, e);
        dgxt_drop(&mem, x);
    }
    CHECK(mem.used == 0);
}

/* ---- Reading the text of a list ----------------------------------------- */

/* a text, its count of elements and the elements, or -1 and the message: as tclsh 8.6 reads them */
static const struct
{
    const char *text;
    int         count;
    const char *items[8];
} parsed[] = {
    {"",                                     0,  {}                                                                              },
    {" ",                                    0,  {}                                                                              },
    {" \t\n ",                               0,  {}                                                                              },
    {"a",                                    1,  {"a"}                                                                           },
    {"a b",                                  2,  {"a", "b"}                                                                      },
    {" a  b ",                               2,  {"a", "b"}                                                                      },
    {"a\tb\nc\vd\fe\rf",                     6,  {"a", "b", "c", "d", "e", "f"}                                                  },
    {"{a b} c",                              2,  {"a b", "c"}                                                                    },
    {"{a {b c}} d",                          2,  {"a {b c}", "d"}                                                                },
    {"{}",                                   1,  {""}                                                                            },
    {"{} {}",                                2,  {"", ""}                                                                        },
    {"\"a b\" c",                            2,  {"a b", "c"}                                                                    },
    {"\"\"",                                 1,  {""}                                                                            },
    {"a\\ b",                                1,  {"a b"}                                                                         },
    {"a\\nb",                                1,  {"a\nb"}                                                                        },
    {"a\\x41b",                              1,  {"aAb"}                                                                         },
    {"a\\u00e9",                             1,  {"aé"}                                                                          },
    {"\\101",                                1,  {"A"}                                                                           },
    {"a\\\nb",                               1,  {"a b"}                                                                         },
    {"a\\\n   b c",                          2,  {"a b", "c"}                                                                    },
    {"{a\\\nb}",                             1,  {"a\\\nb"}                                                                      },
    {"\"a\\\nb\"",                           1,  {"a b"}                                                                         },
    {"{a\\}b}",                              1,  {"a\\}b"}                                                                       },
    {"{a\\{}",                               1,  {"a\\{"}                                                                        },
    {"a\\",                                  1,  {"a\\"}                                                                         },
    {"\"a\\\"b\"",                           1,  {"a\"b"}                                                                        },
    {"a{b}c",                                1,  {"a{b}c"}                                                                       },
    {"a\"b\" c",                             2,  {"a\"b\"", "c"}                                                                 },
    {"a\"b",                                 1,  {"a\"b"}                                                                        },
    {"{{}}",                                 1,  {"{}"}                                                                          },
    {"{\"}",                                 1,  {"\""}                                                                          },
    {"\"{\"",                                1,  {"{"}                                                                           },
    {"#a b",                                 2,  {"#a", "b"}                                                                     },
    {"[a] $b ;",                             3,  {"[a]", "$b", ";"}                                                              },
    {"{a",                                   -1, {"unmatched open brace in list"}                                                },
    {"\"a",                                  -1, {"unmatched open quote in list"}                                                },
    {"a {b",                                 -1, {"unmatched open brace in list"}                                                },
    {"a \"b",                                -1, {"unmatched open quote in list"}                                                },
    {"{a\\}",                                -1, {"unmatched open brace in list"}                                                },
    {"\"a\\\"",                              -1, {"unmatched open quote in list"}                                                },
    {"{{}",                                  -1, {"unmatched open brace in list"}                                                },
    {"x {\\}",                               -1, {"unmatched open brace in list"}                                                },
    {"{",                                    -1, {"unmatched open brace in list"}                                                },
    {"\"",                                   -1, {"unmatched open quote in list"}                                                },
    {"{a}b",                                 -1, {"list element in braces followed by \"b\" instead of space"}                   },
    {"{a}b c",                               -1, {"list element in braces followed by \"b\" instead of space"}                   },
    {"{a}bcdefghijklmnopqrstuvwxyz0123",     -1, {"list element in braces followed by \"bcdefghijklmnopqrstu\" instead of space"}},
    {"\"a\"b",                               -1, {"list element in quotes followed by \"b\" instead of space"}                   },
    {"\"a\"bcdefghijklmnopqrstuvwxyz0123 x", -1, {"list element in quotes followed by \"bcdefghijklmnopqrstu\" instead of space"}},
    {"{a}{",                                 -1, {"list element in braces followed by \"{\" instead of space"}                   },
    {"{a}\"",                                -1, {"list element in braces followed by \"\"\" instead of space"}                  },
    {"{a} {b}x",                             -1, {"list element in braces followed by \"x\" instead of space"}                   },
    {"\"\"x",                                -1, {"list element in quotes followed by \"x\" instead of space"}                   },
    {"{}{}",                                 -1, {"list element in braces followed by \"{}\" instead of space"}                  },
    {"{a}b\tc",                              -1, {"list element in braces followed by \"b\" instead of space"}                   },
    {"{a}€€€€€€€€",                          -1, {"list element in braces followed by \"€€€€€€\" instead of space"}              },
    {"{a}x€€€€€€€€",                         -1, {"list element in braces followed by \"x€€€€€€\" instead of space"}             },
    {"{a}xx€€€€€€€€",                        -1, {"list element in braces followed by \"xx€€€€€€\" instead of space"}            },
    {"{a}xéééééééééééé",                     -1, {"list element in braces followed by \"xééééééééé\" instead of space"}          },
    {"{a}\001",                              -1, {"list element in braces followed by \"\001\" instead of space"}                },
};

static void test_reading(void)
{
    for (size_t k = 0; k < sizeof parsed / sizeof parsed[0]; k++) {
        dgxt_value_t  v = str(parsed[k].text), keep = dgxt_ref(v);
        dgxt_error_t  err = {DGXT_OK, 0, {0}};
        dgxt_status_t st  = dgxt_list_get(&mem, &v, &err);
        if (parsed[k].count < 0) {
            char text[DGXT_ERROR_TEXT_MAX];
            dgxt_error_text(&err, text);
            if (st == DGXT_OK || strcmp(text, parsed[k].items[0])) fprintf(stderr, "text %zu: %s\n", k, text);
            CHECK(st != DGXT_OK && err.status == st && !strcmp(text, parsed[k].items[0]));
            /* the value is as it was */
            CHECK(v.kind == keep.kind && v.obj == keep.obj);
        } else {
            CHECK(st == DGXT_OK && dgxt_is_list(v));
            if (dgxt_list_count(v) != (size_t)parsed[k].count) fprintf(stderr, "text %zu: %zu elements\n", k, dgxt_list_count(v));
            CHECK(dgxt_list_count(v) == (size_t)parsed[k].count);
            for (int i = 0; i < parsed[k].count && i < (int)dgxt_list_count(v); i++)
                CHECK(text_is(&mem, dgxt_list_item(v, (size_t)i), parsed[k].items[i]));
            /* the text is the one read */
            CHECK(text_is(&mem, v, parsed[k].text));
        }
        dgxt_drop(&mem, v);
        dgxt_drop(&mem, keep);
    }
    CHECK(mem.used == 0);
}

/* a small generator of its own, so that a failure repeats */
static uint64_t rng_state = 0x9e3779b97f4a7c15ull;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 16);
}

/* any elements written into a text read back as the same elements, and the same text is written again */
static void test_round_trip(void)
{
    static const char *const pieces[] = {"a",  "b", "{", "}", "[", "]",   "$",   ";",   "\"",    "\\",   " ",    "\t", "\n", "\v",   "\f",
                                         "\r", "#", "0", "x", "é", "{a}", "\\n", "\\{", "\"b\"", "\001", "\\\n", "€",  "u",  "\\x41"};
    char                     buf[64];
    for (int round = 0; round < 20000; round++) {
        dgxt_value_t items[6];
        size_t       count = rng() % 6;
        for (size_t i = 0; i < count; i++) {
            size_t len = 0, parts = rng() % 5;
            for (size_t p = 0; p < parts; p++) {
                const char *piece = pieces[rng() % (sizeof pieces / sizeof pieces[0])];
                memcpy(buf + len, piece, strlen(piece));
                len += strlen(piece);
            }
            CHECK(dgxt_str_new(&mem, buf, len, &items[i]) == DGXT_OK);
        }
        dgxt_value_t list, again;
        CHECK(dgxt_list_new(&mem, items, count, &list) == DGXT_OK);
        dgxt_text_t t;
        CHECK(dgxt_text_of(&mem, list, &t) == DGXT_OK);
        CHECK(dgxt_str_new(&mem, t.bytes, t.len, &again) == DGXT_OK);
        CHECK(dgxt_list_get(&mem, &again, NULL) == DGXT_OK);
        CHECK(dgxt_list_count(again) == count);
        for (size_t i = 0; i < count && i < dgxt_list_count(again); i++) {
            dgxt_text_t a, b;
            dgxt_text_of(&mem, items[i], &a);
            dgxt_text_of(&mem, dgxt_list_item(again, i), &b);
            CHECK(a.len == b.len && !memcmp(a.bytes, b.bytes, a.len));
        }
        dgxt_drop(&mem, list);
        dgxt_drop(&mem, again);
        for (size_t i = 0; i < count; i++)
            dgxt_drop(&mem, items[i]);
    }
    CHECK(mem.used == 0);
}

/* ---- What a list keeps -------------------------------------------------- */

static void test_kept_text(void)
{
    /* the text read stays the text of the list, and is not read again */
    dgxt_value_t v = str(" a  {b c} ");
    CHECK(dgxt_list_get(&mem, &v, NULL) == DGXT_OK && v.kind == DGXT_LIST && dgxt_list_count(v) == 2);
    long calls = counting.calls;
    CHECK(dgxt_list_get(&mem, &v, NULL) == DGXT_OK && dgxt_list_count(v) == 2);
    CHECK(text_is(&mem, v, " a  {b c} ") && counting.calls == calls);
    /* until the list changes */
    CHECK(dgxt_list_append(&mem, &v, dgxt_value_int(3), NULL) == DGXT_OK);
    CHECK(text_is(&mem, v, "a {b c} 3"));
    dgxt_drop(&mem, v);

    /* white space alone is a list of no elements with its own text */
    v = str(" \t ");
    CHECK(dgxt_list_get(&mem, &v, NULL) == DGXT_OK && dgxt_list_count(v) == 0 && text_is(&mem, v, " \t "));
    dgxt_drop(&mem, v);
    v     = dgxt_value_empty();
    calls = counting.calls;
    CHECK(dgxt_list_get(&mem, &v, NULL) == DGXT_OK && v.kind == DGXT_EMPTY && dgxt_list_count(v) == 0 && counting.calls == calls);

    /* elements whose text is that of a number are kept as numbers */
    v = str("1 -2 03 1.5 1.50 0x10 2147483648 Inf \\x31");
    CHECK(dgxt_list_get(&mem, &v, NULL) == DGXT_OK && dgxt_list_count(v) == 9);
    static const uint8_t kinds[] = {DGXT_INT, DGXT_INT, DGXT_STR, DGXT_FLOAT, DGXT_STR, DGXT_STR, DGXT_STR, DGXT_FLOAT, DGXT_STR};
    for (size_t i = 0; i < 9; i++)
        CHECK(dgxt_list_item(v, i).kind == kinds[i]);
    CHECK(dgxt_list_item(v, 1).i == -2 && dgxt_list_item(v, 3).f == 1.5f);
    CHECK(text_is(&mem, dgxt_list_item(v, 8), "1"));
    dgxt_drop(&mem, v);

    /* a number is a list of one element, the number */
    v = dgxt_value_int(42);
    CHECK(dgxt_list_get(&mem, &v, NULL) == DGXT_OK && v.kind == DGXT_LIST && dgxt_list_count(v) == 1);
    CHECK(dgxt_list_item(v, 0).kind == DGXT_INT && dgxt_list_item(v, 0).i == 42 && text_is(&mem, v, "42"));
    dgxt_drop(&mem, v);
    v = dgxt_value_float(-0.5f);
    CHECK(dgxt_list_get(&mem, &v, NULL) == DGXT_OK && dgxt_list_count(v) == 1 && text_is(&mem, v, "-0.5"));
    dgxt_drop(&mem, v);

    /* a list made of values has no text until it is asked for, then keeps it */
    dgxt_value_t items[3] = {str("a b"), dgxt_value_int(7), dgxt_value_empty()}, l;
    CHECK(dgxt_list_new(&mem, items, 3, &l) == DGXT_OK && l.list->text.kind == DGXT_NONE);
    CHECK(text_is(&mem, l, "{a b} 7 {}") && l.list->text.kind == DGXT_STR);
    calls = counting.calls;
    CHECK(text_is(&mem, l, "{a b} 7 {}") && counting.calls == calls);
    dgxt_drop(&mem, l);
    dgxt_drop(&mem, items[0]);
    CHECK(mem.used == 0);
}

/* ---- Lists of a module -------------------------------------------------- */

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

static void test_module_lists(void)
{
    /* the strings first, then the list, whose offsets point back to them */
    size_t text = 0, at = put_ustr(text, "a  {b c}  5", DGXT_NUM_NONE, 0);
    size_t a            = at;
    at                  = put_ustr(at, "a", DGXT_NUM_NONE, 0);
    size_t bc           = at;
    at                  = put_ustr(at, "b c", DGXT_NUM_NONE, 0);
    size_t five         = at;
    at                  = put_ustr(at, "5", DGXT_NUM_INT, 5);
    dgxt_ulist_t *ul    = (dgxt_ulist_t *)(void *)((char *)module + at);
    int32_t      *items = (int32_t *)(ul + 1);
    ul->count           = 3;
    ul->text            = (int32_t)text - (int32_t)at;
    items[0]            = (int32_t)a - (int32_t)at;
    items[1]            = (int32_t)bc - (int32_t)at;
    items[2]            = (int32_t)five - (int32_t)at;
    CHECK(at + sizeof *ul + 3 * sizeof(int32_t) <= sizeof module);

    /* read in place: no memory, no parsing */
    dgxt_value_t v     = dgxt_value_ulist(ul);
    long         calls = counting.calls;
    for (int pass = 0; pass < 3; pass++) {
        CHECK(dgxt_list_get(&mem, &v, NULL) == DGXT_OK && v.kind == DGXT_ULIST);
        CHECK(dgxt_list_count(v) == 3);
        CHECK(text_is(&mem, dgxt_list_item(v, 0), "a") && text_is(&mem, dgxt_list_item(v, 1), "b c"));
        dgxt_num_t num;
        CHECK(dgxt_num_of(dgxt_list_item(v, 2), &num) == DGXT_NUM_INT && num.i == 5);
        CHECK(dgxt_list_item(v, 2).kind == DGXT_USTR);
        CHECK(text_is(&mem, v, "a  {b c}  5"));
    }
    CHECK(counting.calls == calls && mem.used == 0);
    dgxt_drop(&mem, v);

    /* a change copies it into memory */
    CHECK(dgxt_list_append(&mem, &v, dgxt_value_int(6), NULL) == DGXT_OK && v.kind == DGXT_LIST);
    CHECK(text_is(&mem, v, "a {b c} 5 6") && dgxt_list_item(v, 0).kind == DGXT_USTR);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);
}

/* ---- Changing lists ----------------------------------------------------- */

static void test_changes(void)
{
    /* lappend to a string reads it first */
    dgxt_value_t v = str("a b");
    CHECK(dgxt_list_append(&mem, &v, dgxt_value_empty(), NULL) == DGXT_OK && text_is(&mem, v, "a b {}"));
    /* a list held elsewhere too is copied, the other holder keeps it */
    dgxt_value_t keep = dgxt_ref(v), c = str("c d");
    CHECK(dgxt_list_append(&mem, &v, c, NULL) == DGXT_OK);
    CHECK(text_is(&mem, v, "a b {} {c d}") && text_is(&mem, keep, "a b {}") && v.list != keep.list);
    CHECK(v.list->refs == 1 && keep.list->refs == 1 && c.str->refs == 2);
    dgxt_drop(&mem, keep);
    /* a list appended to itself is copied first: it never holds itself */
    CHECK(dgxt_list_append(&mem, &v, v, NULL) == DGXT_OK);
    CHECK(text_is(&mem, v, "a b {} {c d} {a b {} {c d}}"));
    dgxt_drop(&mem, v);
    dgxt_drop(&mem, c);
    CHECK(mem.used == 0);

    /* a text that is no list stays as it was */
    v                = str("a {b");
    dgxt_error_t err = {DGXT_OK, 0, {0}};
    CHECK(dgxt_list_append(&mem, &v, dgxt_value_int(1), &err) == DGXT_ERR_LIST_BRACE && err.status == DGXT_ERR_LIST_BRACE);
    CHECK(v.kind == DGXT_STR && text_is(&mem, v, "a {b"));
    dgxt_drop(&mem, v);

    /* a list of one holder grows in place, seldom moved */
    v          = dgxt_value_empty();
    long calls = counting.calls;
    for (int i = 0; i < 10000; i++)
        CHECK(dgxt_list_append(&mem, &v, dgxt_value_int(i), NULL) == DGXT_OK);
    CHECK(dgxt_list_count(v) == 10000 && counting.calls - calls <= 15);
    CHECK(dgxt_list_item(v, 9999).i == 9999);
    /* room asked for in advance */
    CHECK(dgxt_list_unique(&mem, &v, 20000, NULL) == DGXT_OK && v.list->cap >= 30000);
    calls = counting.calls;
    for (int i = 0; i < 20000; i++)
        CHECK(dgxt_list_append(&mem, &v, dgxt_value_int(i), NULL) == DGXT_OK);
    CHECK(counting.calls == calls);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);
}

/* ---- Lists nested deep -------------------------------------------------- */

static void test_nesting(void)
{
    /* each list inside gets braces: the text of each is made and kept */
    enum
    {
        DEPTH = 1500
    };
    dgxt_value_t b = str("b"), v = str("a");
    for (int i = 0; i < DEPTH; i++) {
        dgxt_value_t pair[2] = {v, b}, next;
        CHECK(dgxt_list_new(&mem, pair, 2, &next) == DGXT_OK);
        dgxt_drop(&mem, v);
        v = next;
    }
    /* DEPTH - 1 open braces, "a b", DEPTH - 1 times "} b" */
    char  *expected = malloc(4 * DEPTH);
    size_t n        = 0;
    for (int i = 1; i < DEPTH; i++)
        expected[n++] = '{';
    memcpy(expected + n, "a b", 3);
    n += 3;
    for (int i = 1; i < DEPTH; i++) {
        memcpy(expected + n, "} b", 3);
        n += 3;
    }
    expected[n] = 0;
    CHECK(text_is(&mem, v, expected));
    free(expected);
    dgxt_drop(&mem, v);
    dgxt_drop(&mem, b);
    CHECK(mem.used == 0);

    /*
     * Deeper than the stack of C would take by recursion: lists of one
     * element, inside each other, made into text and freed.
     */
    enum
    {
        DEEP = 300000
    };
    v = dgxt_value_int(1);
    for (int i = 0; i < DEEP; i++) {
        dgxt_value_t next;
        CHECK(dgxt_list_new(&mem, &v, 1, &next) == DGXT_OK);
        dgxt_drop(&mem, v);
        v = next;
    }
    CHECK(text_is(&mem, v, "1"));
    dgxt_num_t num;
    CHECK(dgxt_num_of(v, &num) == DGXT_NUM_INT && num.i == 1);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);
}

/* ---- Out of memory ------------------------------------------------------ */

/* on a failure the values are as they were; returns false when the scenario stopped there */
static bool scenario_lists(dgxt_mem_t *m)
{
    static const char source[] = "a {b c} \"d e\" f\\ g 12 1.5";
    dgxt_value_t      v = dgxt_value_none(), w = dgxt_value_none(), nested = dgxt_value_none(), n = dgxt_value_int(9);
    bool              done = false;
    if (dgxt_str_new(m, source, sizeof source - 1, &v) != DGXT_OK) goto out;
    if (dgxt_list_get(m, &v, NULL) != DGXT_OK) {
        CHECK(v.kind == DGXT_STR && text_is(m, v, source));
        goto out;
    }
    dgxt_value_t item;
    if (dgxt_str_new(m, "h i", 3, &item) != DGXT_OK) goto out;
    dgxt_status_t st = dgxt_list_append(m, &v, item, NULL);
    dgxt_drop(m, item);
    if (st != DGXT_OK) {
        CHECK(dgxt_list_count(v) == 6);
        goto out;
    }
    dgxt_value_t pair[2] = {v, v};
    if (dgxt_list_new(m, pair, 2, &nested) != DGXT_OK) goto out;
    dgxt_text_t t;
    if (dgxt_text_of(m, nested, &t) != DGXT_OK) goto out;
    CHECK(text_is(m, nested, "{a {b c} {d e} {f g} 12 1.5 {h i}} {a {b c} {d e} {f g} 12 1.5 {h i}}"));
    /* v is held by nested too: appending copies it */
    w = dgxt_ref(v);
    if (dgxt_list_append(m, &w, dgxt_value_int(3), NULL) != DGXT_OK) {
        CHECK(w.list == v.list);
        goto out;
    }
    CHECK(dgxt_list_count(w) == 8 && dgxt_list_count(v) == 7);
    if (dgxt_list_get(m, &n, NULL) != DGXT_OK) {
        CHECK(n.kind == DGXT_INT);
        goto out;
    }
    if (dgxt_list_append(m, &n, nested, NULL) != DGXT_OK) {
        CHECK(dgxt_list_count(n) == 1);
        goto out;
    }
    if (dgxt_text_of(m, n, &t) != DGXT_OK || dgxt_text_of(m, w, &t) != DGXT_OK) goto out;
    CHECK(text_is(m, n, "9 {{a {b c} {d e} {f g} 12 1.5 {h i}} {a {b c} {d e} {f g} 12 1.5 {h i}}}"));
    CHECK(text_is(m, w, "a {b c} {d e} {f g} 12 1.5 {h i} 3"));
    done = true;
out:
    dgxt_drop(m, v);
    dgxt_drop(m, w);
    dgxt_drop(m, nested);
    dgxt_drop(m, n);
    return done;
}

/* a list nested past the stack of frames kept in place, so that the text takes memory for more */
static bool scenario_deep_text(dgxt_mem_t *m)
{
    dgxt_value_t v = dgxt_value_none(), b = dgxt_value_none();
    bool         done = false;
    if (dgxt_str_new(m, "x y", 3, &v) != DGXT_OK || dgxt_str_new(m, "b", 1, &b) != DGXT_OK) goto out;
    for (int i = 0; i < 40; i++) {
        dgxt_value_t pair[2] = {v, b}, next;
        if (dgxt_list_new(m, pair, 2, &next) != DGXT_OK) goto out;
        dgxt_drop(m, v);
        v = next;
    }
    dgxt_text_t t;
    if (dgxt_text_of(m, v, &t) != DGXT_OK) goto out;
    CHECK(t.len == 3 + 2 + 40 * 4 - 2 && t.bytes[0] == '{' && !memcmp(t.bytes + t.len - 3, "} b", 3));
    done = true;
out:
    dgxt_drop(m, v);
    dgxt_drop(m, b);
    return done;
}

/*
 * The text of 40 levels, each a list of the level below, a list held at
 * every level and a list read from a text of its own, with a dictionary
 * every fifth level: with memory that fails, the texts made below the top
 * go again and their marks with them, the text read stays; else each
 * level has its text, as with memory that does not fail.
 */
static bool build_levels(dgxt_mem_t *m, dgxt_value_t *top, dgxt_value_t *read)
{
    dgxt_value_t v = dgxt_value_none(), shared = dgxt_value_none(), key = dgxt_value_none(), pair[2];
    dgxt_error_t err = {0};
    bool         ok  = false;
    *top = *read = dgxt_value_none();
    if (dgxt_str_new(m, "s", 1, &pair[0]) != DGXT_OK) return false;
    if (dgxt_str_new(m, "t u", 3, &pair[1]) != DGXT_OK) {
        dgxt_drop(m, pair[0]);
        return false;
    }
    dgxt_status_t st = dgxt_list_new(m, pair, 2, &shared);
    dgxt_drop(m, pair[0]);
    dgxt_drop(m, pair[1]);
    if (st != DGXT_OK || dgxt_str_new(m, "p  q", 4, read) != DGXT_OK || dgxt_list_get(m, read, &err) != DGXT_OK ||
        dgxt_str_new(m, "x y", 3, &v) != DGXT_OK || dgxt_str_new(m, "k", 1, &key) != DGXT_OK)
        goto out;
    for (int i = 0; i < 40; i++) {
        dgxt_value_t items[3] = {v, shared, *read}, next = dgxt_value_none();
        if (i % 5 == 4) {
            next = dgxt_value_empty();
            st   = dgxt_dict_put(m, &next, key, v, &err);
            if (st == DGXT_OK) st = dgxt_dict_put(m, &next, shared, *read, &err);
        } else st = dgxt_list_new(m, items, 3, &next);
        dgxt_drop(m, v);
        v = next;
        if (st != DGXT_OK) goto out;
    }
    *top = v;
    v    = dgxt_value_none();
    ok   = true;
out:
    dgxt_drop(m, v);
    dgxt_drop(m, shared);
    dgxt_drop(m, key);
    return ok;
}

/* whether no container under v, v too, has the mark of a text being made */
static bool unmarked(dgxt_value_t v)
{
    uint32_t            count = 0;
    const dgxt_value_t *items = NULL, *slot = NULL;
    if (v.kind == DGXT_LIST) items = v.list->items, count = v.list->count, slot = &v.list->text;
    else if (v.kind == DGXT_DICT) items = v.dict->kv, count = v.dict->count * 2, slot = &v.dict->text;
    else return true;
    if (slot->kind == DGXT_STR && (slot->aux8 || slot->aux16)) return false;
    for (uint32_t i = 0; i < count; i++)
        if (!unmarked(items[i])) return false;
    return true;
}

static char *levels_text;

static bool scenario_levels(dgxt_mem_t *m)
{
    dgxt_value_t top, read;
    if (!build_levels(m, &top, &read)) {
        dgxt_drop(m, read);
        return false;
    }
    size_t      before = m->used;
    dgxt_text_t t;
    bool        done = dgxt_text_of(m, top, &t) == DGXT_OK;
    if (done) CHECK(!strcmp(t.bytes, levels_text));
    else {
        if (m->used != before) fprintf(stderr, "levels: %zu bytes of texts kept after out of memory\n", m->used - before);
        CHECK(m->used == before);
    }
    CHECK(unmarked(top));
    CHECK(text_is(&mem, read, "p  q"));
    dgxt_drop(m, top);
    dgxt_drop(m, read);
    return done;
}

/*
 * A list of 10 levels held twice: first by the top, then at the bottom of a
 * chain of 60 levels, deeper than the walk of the text has room for it when
 * memory fails there; its marks go too, where it is reached first.
 */
static bool build_shared(dgxt_mem_t *m, dgxt_value_t *top)
{
    dgxt_value_t x = dgxt_value_none(), chain = dgxt_value_none(), b = dgxt_value_none();
    bool         ok = false;
    *top            = dgxt_value_none();
    if (dgxt_str_new(m, "a b", 3, &x) != DGXT_OK || dgxt_str_new(m, "b", 1, &b) != DGXT_OK) goto out;
    for (int i = 0; i < 10; i++) {
        dgxt_value_t pair[2] = {x, b}, next;
        if (dgxt_list_new(m, pair, 2, &next) != DGXT_OK) goto out;
        dgxt_drop(m, x);
        x = next;
    }
    chain = dgxt_ref(x);
    for (int i = 0; i < 60; i++) {
        dgxt_value_t pair[2] = {b, chain}, next;
        if (dgxt_list_new(m, pair, 2, &next) != DGXT_OK) goto out;
        dgxt_drop(m, chain);
        chain = next;
    }
    dgxt_value_t pair[2] = {x, chain};
    ok = dgxt_list_new(m, pair, 2, top) == DGXT_OK;
out:
    dgxt_drop(m, x);
    dgxt_drop(m, chain);
    dgxt_drop(m, b);
    return ok;
}

static char *shared_text;

static bool scenario_shared(dgxt_mem_t *m)
{
    dgxt_value_t top;
    if (!build_shared(m, &top)) return false;
    size_t      before = m->used;
    dgxt_text_t t;
    bool        done = dgxt_text_of(m, top, &t) == DGXT_OK;
    if (done) CHECK(!strcmp(t.bytes, shared_text));
    else CHECK(m->used == before);
    CHECK(unmarked(top));
    dgxt_drop(m, top);
    return done;
}

static void test_levels_text(void)
{
    dgxt_value_t top, read;
    dgxt_text_t  t;
    CHECK(build_levels(&mem, &top, &read) && dgxt_text_of(&mem, top, &t) == DGXT_OK && unmarked(top));
    levels_text = strdup(t.bytes);
    CHECK(text_is(&mem, read, "p  q"));
    dgxt_drop(&mem, top);
    dgxt_drop(&mem, read);
    exhaust("levels", scenario_levels);
    free(levels_text);
    CHECK(build_shared(&mem, &top) && dgxt_text_of(&mem, top, &t) == DGXT_OK && unmarked(top));
    shared_text = strdup(t.bytes);
    dgxt_drop(&mem, top);
    exhaust("shared", scenario_shared);
    free(shared_text);
}

int main(void)
{
    test_quoting();
    test_reading();
    test_round_trip();
    test_kept_text();
    test_module_lists();
    test_changes();
    test_nesting();
    CHECK(mem.used == 0);
    exhaust("lists", scenario_lists);
    exhaust("deep text", scenario_deep_text);
    test_levels_text();
    CHECK_DONE();
}

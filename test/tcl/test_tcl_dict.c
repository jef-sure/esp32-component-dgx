/*
 * test_tcl_dict.c
 *
 *  Dictionaries of the Tcl interpreter: reading the text of a list as a
 *  dictionary, the order of the pairs, finding keys with and without the
 *  hash table, copying before a change, changing dictionaries nested in
 *  others, the text a dictionary keeps and makes, dictionaries nested deep.
 *  Each scenario also runs with memory that fails at the first allocation,
 *  the second and so on, both from malloc() and from a block.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

/* ---- Helpers ------------------------------------------------------------ */

static bool text_is(dgxt_mem_t *m, dgxt_value_t v, const char *expected)
{
    dgxt_text_t t;
    if (dgxt_text_of(m, v, &t) != DGXT_OK) return false;
    return t.len == strlen(expected) && !memcmp(t.bytes, expected, t.len) && t.bytes[t.len] == 0;
}

static dgxt_value_t str(dgxt_mem_t *m, const char *text)
{
    dgxt_value_t v = dgxt_value_none();
    /* only a scenario with memory that fails may be refused */
    CHECK(dgxt_str_new(m, text, strlen(text), &v) == DGXT_OK || m != &mem);
    return v;
}

/* the value of a key as text, "-" when there is none */
static bool value_is(dgxt_mem_t *m, dgxt_value_t d, const char *key, const char *expected)
{
    dgxt_value_t k = str(m, key);
    size_t       pos;
    bool         same;
    if (k.kind == DGXT_NONE) return true;
    CHECK(dgxt_dict_find(m, d, k, &pos) == DGXT_OK);
    same = pos == DGXT_DICT_NONE ? !strcmp(expected, "-") : text_is(m, dgxt_dict_value(d, pos), expected);
    dgxt_drop(m, k);
    return same;
}

/* ---- Reading ------------------------------------------------------------ */

static void test_reading(void)
{
    dgxt_error_t err = {0};
    dgxt_value_t v   = str(&mem, "a 1  b {x y}\n c 3 a 4");
    CHECK(dgxt_dict_get(&mem, &v, &err) == DGXT_OK && v.kind == DGXT_DICT);
    /* a key there twice keeps its first place and its last value */
    CHECK(dgxt_dict_count(v) == 3);
    CHECK(text_is(&mem, dgxt_dict_key(v, 0), "a") && text_is(&mem, dgxt_dict_value(v, 0), "4"));
    CHECK(text_is(&mem, dgxt_dict_key(v, 1), "b") && text_is(&mem, dgxt_dict_value(v, 1), "x y"));
    CHECK(text_is(&mem, dgxt_dict_key(v, 2), "c"));
    /* the text it was read from stays */
    CHECK(text_is(&mem, v, "a 1  b {x y}\n c 3 a 4"));
    CHECK(value_is(&mem, v, "b", "x y") && value_is(&mem, v, "z", "-") && value_is(&mem, v, "", "-"));
    dgxt_drop(&mem, v);

    v = str(&mem, "a 1 b");
    CHECK(dgxt_dict_get(&mem, &v, &err) == DGXT_ERR_DICT_ODD && err.status == DGXT_ERR_DICT_ODD);
    CHECK(text_is(&mem, v, "a 1 b"));
    dgxt_drop(&mem, v);
    v = str(&mem, "a {b");
    CHECK(dgxt_dict_get(&mem, &v, &err) == DGXT_ERR_LIST_BRACE);
    dgxt_drop(&mem, v);

    /* the empty text is the empty dictionary, which has no pairs and no memory */
    v = str(&mem, "  ");
    CHECK(dgxt_dict_get(&mem, &v, &err) == DGXT_OK && v.kind == DGXT_EMPTY && dgxt_dict_count(v) == 0);
    v = dgxt_value_none();
    CHECK(dgxt_dict_get(&mem, &v, &err) == DGXT_OK && v.kind == DGXT_EMPTY);
    size_t pos;
    CHECK(dgxt_dict_find(&mem, v, dgxt_value_int(1), &pos) == DGXT_OK && pos == DGXT_DICT_NONE);
    CHECK(mem.used == 0);

    /* keys compare as texts: 1 and 01 differ, a number is its text */
    v = str(&mem, "1 x 01 y 1.0 z");
    CHECK(dgxt_dict_get(&mem, &v, &err) == DGXT_OK && dgxt_dict_count(v) == 3);
    CHECK(value_is(&mem, v, "1", "x") && value_is(&mem, v, "01", "y") && value_is(&mem, v, "1.0", "z"));
    CHECK(dgxt_dict_find(&mem, v, dgxt_value_int(1), &pos) == DGXT_OK && pos == 0);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);
}

/* a list read as a dictionary and a dictionary as a list: the same pairs, the same text */
static void test_list_and_dict(void)
{
    dgxt_error_t err = {0};
    dgxt_value_t v   = str(&mem, "p {q r} s t");
    CHECK(dgxt_dict_get(&mem, &v, &err) == DGXT_OK);
    dgxt_value_t d = dgxt_ref(v);
    CHECK(dgxt_list_get(&mem, &v, &err) == DGXT_OK && v.kind == DGXT_LIST);
    CHECK(dgxt_list_count(v) == 4 && text_is(&mem, dgxt_list_item(v, 1), "q r"));
    CHECK(d.kind == DGXT_DICT && d.dict->refs == 1);
    CHECK(text_is(&mem, v, "p {q r} s t"));
    dgxt_drop(&mem, v);
    dgxt_drop(&mem, d);

    /* made of values: the text is made, the quoting of a list's */
    dgxt_value_t kv[4] = {str(&mem, "#k"), str(&mem, "v w"), str(&mem, ""), dgxt_value_int(5)}, made;
    CHECK(dgxt_dict_new(&mem, kv, 2, &made) == DGXT_OK);
    CHECK(text_is(&mem, made, "{#k} {v w} {} 5"));
    dgxt_drop(&mem, made);
    CHECK(dgxt_dict_new(&mem, kv, 0, &made) == DGXT_OK && made.kind == DGXT_EMPTY);
    for (int i = 0; i < 4; i++)
        dgxt_drop(&mem, kv[i]);
    CHECK(mem.used == 0);
}

/* ---- Many pairs: the hash table ------------------------------------------ */

static void key_name(char *buf, int i)
{
    sprintf(buf, "key%d", i);
}

static void test_many(void)
{
    enum
    {
        N = 300
    };
    dgxt_error_t err = {0};
    dgxt_value_t d   = dgxt_value_empty();
    char         key[32], val[32];
    for (int i = 0; i < N; i++) {
        key_name(key, i);
        sprintf(val, "v%d", i);
        dgxt_value_t k = str(&mem, key), x = str(&mem, val);
        CHECK(dgxt_dict_put(&mem, &d, k, x, &err) == DGXT_OK);
        dgxt_drop(&mem, k);
        dgxt_drop(&mem, x);
        /* looking a key up as the dictionary grows makes the table from DGXT_DICT_INDEX_MIN pairs on */
        if (i % 50 == 0) {
            key_name(key, i / 2);
            sprintf(val, "v%d", i / 2);
            CHECK(value_is(&mem, d, key, val));
        }
    }
    CHECK(dgxt_dict_count(d) == N && d.dict->index != NULL);
    for (int i = 0; i < N; i++) {
        key_name(key, i);
        sprintf(val, "v%d", i);
        CHECK(value_is(&mem, d, key, val));
        CHECK(text_is(&mem, dgxt_dict_key(d, i), key));
    }
    CHECK(value_is(&mem, d, "key300", "-"));
    /* a key set again keeps its place */
    dgxt_value_t k = str(&mem, "key7"), x = str(&mem, "new");
    CHECK(dgxt_dict_put(&mem, &d, k, x, &err) == DGXT_OK && dgxt_dict_count(d) == N);
    CHECK(text_is(&mem, dgxt_dict_key(d, 7), "key7") && text_is(&mem, dgxt_dict_value(d, 7), "new"));
    /* removing one shifts the rest, in order, and drops the table, which is made again by the next search */
    CHECK(dgxt_dict_remove(&mem, &d, k, &err) == DGXT_OK && dgxt_dict_count(d) == N - 1 && d.dict->index == NULL);
    CHECK(text_is(&mem, dgxt_dict_key(d, 7), "key8"));
    CHECK(value_is(&mem, d, "key7", "-") && value_is(&mem, d, "key8", "v8") && value_is(&mem, d, "key299", "v299"));
    CHECK(d.dict->index != NULL);
    dgxt_drop(&mem, k);
    dgxt_drop(&mem, x);
    /* a copy before a change has no table until it is asked */
    dgxt_value_t e = dgxt_ref(d);
    k              = str(&mem, "extra");
    CHECK(dgxt_dict_put(&mem, &e, k, k, &err) == DGXT_OK && e.dict != d.dict && dgxt_dict_count(d) == N - 1 && dgxt_dict_count(e) == N);
    CHECK(value_is(&mem, e, "extra", "extra") && value_is(&mem, d, "extra", "-"));
    dgxt_drop(&mem, k);
    dgxt_drop(&mem, e);
    dgxt_drop(&mem, d);
    CHECK(mem.used == 0);

    /* the same read from text, which has duplicates as well */
    size_t cap  = 2 * N * 12;
    char  *text = malloc(cap), *p = text;
    for (int i = 0; i < N; i++)
        p += sprintf(p, "key%d %d ", i % 120, i);
    d = str(&mem, text);
    free(text);
    CHECK(dgxt_dict_get(&mem, &d, &err) == DGXT_OK && dgxt_dict_count(d) == 120);
    CHECK(value_is(&mem, d, "key5", "245") && value_is(&mem, d, "key119", "239"));
    dgxt_drop(&mem, d);
    CHECK(mem.used == 0);
}

/*
 * More pairs than 16 bits can number: read from a text of 70000 pairs, and
 * put one by one, whose room grows past 65535; both have their table, so a
 * text read takes no time that grows as the square of the pairs.
 */
static void test_large(void)
{
    enum
    {
        N = 70000
    };
    dgxt_error_t err  = {0};
    size_t       cap  = (size_t)N * 24;
    char        *text = malloc(cap), *p = text, key[32], val[32];
    for (int i = 0; i < N; i++)
        p += sprintf(p, "key%d %d ", i, i);
    dgxt_value_t d  = str(&mem, text);
    clock_t      t0 = clock();
    CHECK(dgxt_dict_get(&mem, &d, &err) == DGXT_OK && dgxt_dict_count(d) == N);
    double seconds = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (seconds > 1.0) {
        fprintf(stderr, "%s:%d: a dictionary of %d pairs read in %.2f s\n", __FILE__, __LINE__, N, seconds);
        ++check_failures;
    }
    free(text);
    CHECK(d.kind == DGXT_DICT && d.dict->index != NULL);
    CHECK(value_is(&mem, d, "key0", "0") && value_is(&mem, d, "key65535", "65535") && value_is(&mem, d, "key69999", "69999"));
    CHECK(value_is(&mem, d, "key70000", "-"));
    dgxt_drop(&mem, d);
    CHECK(mem.used == 0);

    d = dgxt_value_empty();
    for (int i = 0; i < N; i++) {
        key_name(key, i);
        sprintf(val, "v%d", i);
        dgxt_value_t k = str(&mem, key), x = str(&mem, val);
        CHECK(dgxt_dict_put(&mem, &d, k, x, &err) == DGXT_OK);
        dgxt_drop(&mem, k);
        dgxt_drop(&mem, x);
    }
    CHECK(dgxt_dict_count(d) == N && d.dict->cap >= UINT16_MAX && d.dict->index != NULL);
    for (int i = 0; i < N; i += 997) {
        key_name(key, i);
        sprintf(val, "v%d", i);
        CHECK(value_is(&mem, d, key, val));
    }
    /* removing drops the table, the next search makes it again */
    dgxt_value_t k = str(&mem, "key65534");
    CHECK(dgxt_dict_remove(&mem, &d, k, &err) == DGXT_OK && d.dict->index == NULL);
    CHECK(value_is(&mem, d, "key65534", "-") && value_is(&mem, d, "key65535", "v65535") && d.dict->index != NULL);
    dgxt_drop(&mem, k);
    dgxt_drop(&mem, d);
    CHECK(mem.used == 0);
}

/* ---- Copy before a change -------------------------------------------------- */

static void test_copy(void)
{
    dgxt_error_t err = {0};
    dgxt_value_t d   = str(&mem, "a 1 b 2");
    CHECK(dgxt_dict_get(&mem, &d, &err) == DGXT_OK);
    dgxt_value_t k = str(&mem, "a"), x = str(&mem, "9"), e = dgxt_ref(d);
    /* two holders: the one that changes gets a copy, the other keeps its value and its text */
    CHECK(dgxt_dict_put(&mem, &e, k, x, &err) == DGXT_OK);
    CHECK(e.dict != d.dict && text_is(&mem, d, "a 1 b 2") && text_is(&mem, e, "a 9 b 2"));
    /* one holder: in place, the text made again */
    dgxt_dict_t *before = e.dict;
    CHECK(dgxt_dict_put(&mem, &e, k, x, &err) == DGXT_OK && e.dict == before && text_is(&mem, e, "a 9 b 2"));
    dgxt_value_t k2 = str(&mem, "c");
    CHECK(dgxt_dict_put(&mem, &e, k2, x, &err) == DGXT_OK && text_is(&mem, e, "a 9 b 2 c 9"));
    /* a put into the empty dictionary makes one */
    dgxt_value_t f = dgxt_value_empty();
    CHECK(dgxt_dict_put(&mem, &f, k, x, &err) == DGXT_OK && f.kind == DGXT_DICT && text_is(&mem, f, "a 9"));
    CHECK(dgxt_dict_remove(&mem, &f, k, &err) == DGXT_OK && f.kind == DGXT_EMPTY);
    CHECK(dgxt_dict_remove(&mem, &f, k, &err) == DGXT_OK && f.kind == DGXT_EMPTY);
    /* removing what is not there still makes the dictionary its own */
    dgxt_value_t g = dgxt_ref(d);
    CHECK(dgxt_dict_remove(&mem, &g, k2, &err) == DGXT_OK && g.dict != d.dict && text_is(&mem, g, "a 1 b 2"));
    dgxt_drop(&mem, g);
    /* a dictionary does not come to hold itself: it is shared by the value, so setting it in itself copies it */
    dgxt_value_t self = dgxt_ref(e);
    CHECK(dgxt_dict_put(&mem, &e, k, self, &err) == DGXT_OK && e.dict != self.dict);
    CHECK(text_is(&mem, e, "a {a 9 b 2 c 9} b 2 c 9"));
    dgxt_drop(&mem, self);
    dgxt_drop(&mem, k);
    dgxt_drop(&mem, k2);
    dgxt_drop(&mem, x);
    dgxt_drop(&mem, d);
    dgxt_drop(&mem, e);
    CHECK(mem.used == 0);
}

/* ---- Paths ------------------------------------------------------------------ */

static void test_paths(void)
{
    dgxt_error_t err     = {0};
    size_t       missing = 0;
    dgxt_value_t d = str(&mem, "a {b {c 1}} x y"), keys[4] = {str(&mem, "a"), str(&mem, "b"), str(&mem, "d"), str(&mem, "e")};
    dgxt_value_t one = dgxt_value_int(1);
    /* a key that is not there, below ones that are: dictionaries are made for the rest of the path */
    CHECK(dgxt_dict_set_path(&mem, &d, keys, 4, one, &err) == DGXT_OK);
    CHECK(text_is(&mem, d, "a {b {c 1 d {e 1}}} x y"));
    CHECK(dgxt_dict_set_path(&mem, &d, keys, 3, one, &err) == DGXT_OK && text_is(&mem, d, "a {b {c 1 d 1}} x y"));
    /* a value on the way that is no dictionary: nothing changes, the text stays as it was */
    dgxt_value_t before = dgxt_ref(d);
    dgxt_value_t bad = str(&mem, "x"), under = str(&mem, "under");
    dgxt_value_t path[2] = {bad, under};
    CHECK(dgxt_dict_set_path(&mem, &d, path, 2, one, &err) == DGXT_ERR_DICT_ODD);
    CHECK(d.dict == before.dict && text_is(&mem, d, "a {b {c 1 d 1}} x y"));
    dgxt_drop(&mem, before);

    /* shared on the way: the copies are the changed ones */
    dgxt_value_t kept = dgxt_ref(d);
    CHECK(dgxt_dict_unset_path(&mem, &d, keys, 3, &err, &missing) == DGXT_OK && missing == DGXT_DICT_NONE);
    CHECK(text_is(&mem, d, "a {b {c 1}} x y") && text_is(&mem, kept, "a {b {c 1 d 1}} x y"));
    dgxt_drop(&mem, kept);
    /* unsetting the last key of a path that is not there is nothing; a key before it is told */
    CHECK(dgxt_dict_unset_path(&mem, &d, keys, 3, &err, &missing) == DGXT_OK && missing == DGXT_DICT_NONE && text_is(&mem, d, "a {b {c 1}} x y"));
    dgxt_value_t path2[3] = {keys[0], under, keys[1]};
    CHECK(dgxt_dict_unset_path(&mem, &d, path2, 3, &err, &missing) == DGXT_OK && missing == 1 && text_is(&mem, d, "a {b {c 1}} x y"));
    /* the last key removed leaves its dictionary empty, not gone */
    dgxt_value_t path3[3] = {keys[0], keys[1], str(&mem, "c")};
    CHECK(dgxt_dict_unset_path(&mem, &d, path3, 3, &err, &missing) == DGXT_OK && text_is(&mem, d, "a {b {}} x y"));
    dgxt_drop(&mem, path3[2]);
    /* a path through an empty value, which is an empty dictionary */
    dgxt_value_t e = dgxt_value_empty();
    CHECK(dgxt_dict_set_path(&mem, &e, keys, 3, one, &err) == DGXT_OK && text_is(&mem, e, "a {b {d 1}}"));
    dgxt_drop(&mem, e);
    dgxt_drop(&mem, bad);
    dgxt_drop(&mem, under);
    for (int i = 0; i < 4; i++)
        dgxt_drop(&mem, keys[i]);
    dgxt_drop(&mem, d);
    CHECK(mem.used == 0);

    /* a path of more levels than the function keeps on its stack */
    enum
    {
        LEVELS = 40
    };
    dgxt_value_t deep[LEVELS];
    char         name[16];
    for (int i = 0; i < LEVELS; i++) {
        sprintf(name, "k%d", i);
        deep[i] = str(&mem, name);
    }
    d = dgxt_value_empty();
    CHECK(dgxt_dict_set_path(&mem, &d, deep, LEVELS, one, &err) == DGXT_OK);
    dgxt_value_t again = dgxt_value_int(2);
    CHECK(dgxt_dict_set_path(&mem, &d, deep, LEVELS, again, &err) == DGXT_OK);
    dgxt_value_t cur = dgxt_ref(d);
    for (int i = 0; i < LEVELS - 1; i++) {
        CHECK(dgxt_dict_get(&mem, &cur, &err) == DGXT_OK && dgxt_dict_count(cur) == 1);
        dgxt_value_t next = dgxt_ref(dgxt_dict_value(cur, 0));
        dgxt_drop(&mem, cur);
        cur = next;
    }
    CHECK(dgxt_dict_get(&mem, &cur, &err) == DGXT_OK && text_is(&mem, cur, "k39 2"));
    dgxt_drop(&mem, cur);
    CHECK(dgxt_dict_unset_path(&mem, &d, deep, LEVELS, &err, &missing) == DGXT_OK && missing == DGXT_DICT_NONE);
    for (int i = 0; i < LEVELS; i++)
        dgxt_drop(&mem, deep[i]);
    dgxt_drop(&mem, d);
    CHECK(mem.used == 0);
}

/* ---- Dictionaries nested deep ------------------------------------------------- */

static dgxt_value_t nest(int depth)
{
    dgxt_value_t v = dgxt_value_int(1), k = str(&mem, "k");
    for (int i = 0; i < depth; i++) {
        dgxt_value_t next, kv[2] = {k, v};
        if (i % 2) {
            CHECK(dgxt_list_new(&mem, &v, 1, &next) == DGXT_OK);
        } else {
            CHECK(dgxt_dict_new(&mem, kv, 1, &next) == DGXT_OK);
        }
        dgxt_drop(&mem, v);
        v = next;
    }
    dgxt_drop(&mem, k);
    return v;
}

static void test_nesting(void)
{
    /*
     * The text of each level holds that of the one inside, so the texts of
     * levels nested n deep take memory in proportion to n squared: the
     * nesting that is made into text is a few thousand levels.
     */
    dgxt_value_t v = nest(3000);
    dgxt_text_t  t;
    CHECK(dgxt_text_of(&mem, v, &t) == DGXT_OK && t.len > 3000);
    dgxt_num_t num;
    CHECK(dgxt_num_of(v, &num) == DGXT_NUM_NONE);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);

    /* deeper than the stack of C would take by recursion, with no text made: freed all the same */
    v = nest(200000);
    dgxt_drop(&mem, v);
    CHECK(mem.used == 0);
}

/* ---- Out of memory --------------------------------------------------------------- */

static bool scenario_build(dgxt_mem_t *m)
{
    dgxt_error_t err = {0};
    dgxt_value_t v   = str(m, "");
    dgxt_value_t d = dgxt_value_none(), copy = dgxt_value_none();
    bool         done    = false;
    dgxt_value_t t       = dgxt_value_none();
    dgxt_value_t path[3] = {dgxt_value_none(), dgxt_value_none(), dgxt_value_none()};
    if (dgxt_str_new(m, "a 1 b {x y} c 3 a 4", 19, &d) != DGXT_OK) goto out;
    if (dgxt_dict_get(m, &d, &err) != DGXT_OK) goto out;
    CHECK(dgxt_dict_count(d) == 3);
    copy = dgxt_ref(d);
    if (dgxt_str_new(m, "e", 1, &t) != DGXT_OK) goto out;
    if (dgxt_dict_put(m, &copy, t, t, &err) != DGXT_OK) {
        CHECK(copy.dict == d.dict);
        goto out;
    }
    if (dgxt_str_new(m, "f", 1, &path[0]) != DGXT_OK || dgxt_str_new(m, "g", 1, &path[1]) != DGXT_OK || dgxt_str_new(m, "h", 1, &path[2]) != DGXT_OK)
        goto out;
    if (dgxt_dict_set_path(m, &copy, path, 3, dgxt_value_int(5), &err) != DGXT_OK) {
        /* what the failed call left is the dictionary it was given, whole */
        CHECK(dgxt_dict_count(copy) == 4 && value_is(m, copy, "e", "e"));
        goto out;
    }
    CHECK(text_is(m, d, "a 1 b {x y} c 3 a 4"));
    if (!text_is(m, copy, "a 4 b {x y} c 3 e e f {g {h 5}}")) {
        /* the text could not be made */
        goto out;
    }
    size_t missing;
    if (dgxt_dict_unset_path(m, &copy, path, 3, &err, &missing) != DGXT_OK) goto out;
    if (dgxt_dict_remove(m, &copy, t, &err) != DGXT_OK) goto out;
    if (dgxt_dict_get(m, &v, &err) != DGXT_OK) goto out;
    CHECK(v.kind == DGXT_EMPTY);
    if (!text_is(m, copy, "a 4 b {x y} c 3 f {g {}}")) goto out;
    done = true;
out:
    for (int i = 0; i < 3; i++)
        dgxt_drop(m, path[i]);
    dgxt_drop(m, v);
    dgxt_drop(m, d);
    dgxt_drop(m, copy);
    dgxt_drop(m, t);
    return done;
}

/* a dictionary of enough pairs to have a table, changed and searched, with the table failing to be made */
static bool scenario_index(dgxt_mem_t *m)
{
    dgxt_error_t err  = {0};
    dgxt_value_t d    = dgxt_value_empty();
    bool         done = false;
    char         key[16];
    for (int i = 0; i < 40; i++) {
        sprintf(key, "k%d", i);
        dgxt_value_t k = dgxt_value_none();
        if (dgxt_str_new(m, key, strlen(key), &k) != DGXT_OK) goto out;
        dgxt_status_t st = dgxt_dict_put(m, &d, k, k, &err);
        dgxt_drop(m, k);
        if (st != DGXT_OK) goto out;
    }
    size_t       pos;
    dgxt_value_t k = dgxt_value_none();
    if (dgxt_str_new(m, "k33", 3, &k) != DGXT_OK) goto out;
    CHECK(dgxt_dict_find(m, d, k, &pos) == DGXT_OK && pos == 33);
    if (dgxt_dict_remove(m, &d, k, &err) != DGXT_OK) {
        dgxt_drop(m, k);
        goto out;
    }
    CHECK(dgxt_dict_find(m, d, k, &pos) == DGXT_OK && pos == DGXT_DICT_NONE);
    dgxt_drop(m, k);
    CHECK(dgxt_dict_count(d) == 39);
    done = true;
out:
    dgxt_drop(m, d);
    return done;
}

int main(void)
{
    test_reading();
    test_list_and_dict();
    test_many();
    test_large();
    test_copy();
    test_paths();
    test_nesting();
    CHECK(mem.used == 0);
    exhaust("dictionaries", scenario_build);
    exhaust("hash table", scenario_index);
    CHECK_DONE();
}

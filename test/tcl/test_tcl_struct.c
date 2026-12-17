/*
 * test_tcl_struct.c
 *
 *  Structures of the Tcl interpreter: made with default values, read as a
 *  dictionary and as a list where they lie, copied before a change only
 *  when shared, changed in place in a variable, nested deep and freed and
 *  made into text without recursion, declared in one module and called or
 *  declared again in another, at the limit of fields, and in modules that
 *  are spoiled. The scenarios on values also run with memory that fails at
 *  the first allocation, the second and so on, from malloc() and from a
 *  block.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"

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
                if (!done) fprintf(stderr, "%s: wrong with no allocation failing\n", name);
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

/* a module that declares the types the scenarios use, compiled once */
static const char  types_script[] = "struct point {x {y 0}}\nstruct n {x}\nstruct pair {{{#a b}} {c {1 2}}}\n";
static uint8_t    *types_module;
static size_t      types_size;
static dgxt_unit_t types_unit;

/* the type of a struct of the module, by its name */
static const dgxt_ulist_t *type_of(const char *name)
{
    for (uint32_t k = 0; k < types_unit.head->nconsts; k++) {
        if (dgxt_unit_const_kind(&types_unit, k) != DGXT_CONST_LIST) continue;
        const dgxt_ulist_t *l = dgxt_unit_list(&types_unit, k);
        const dgxt_ustr_t  *s = dgxt_ulist_item(l, 0);
        if (s->len == strlen(name) && !memcmp(dgxt_ustr_bytes(s), name, s->len)) return l;
    }
    return NULL;
}

static void types_open(void)
{
    dgxt_source_t        src = {"types.tcl", types_script, sizeof types_script - 1};
    dgxt_compile_error_t err;
    dgxt_unit_error_t    why;
    CHECK(dgxt_compile(&mem, &src, 1, NULL, &types_module, &types_size, &err));
    CHECK(types_module && dgxt_unit_open(&mem, &types_unit, types_module, types_size, &why));
    CHECK(type_of("point") && type_of("n") && type_of("pair") && !type_of("x"));
}

/* ---- Values ------------------------------------------------------------- */

static bool str_value(dgxt_mem_t *m, const char *text, dgxt_value_t *v)
{
    return dgxt_str_new(m, text, strlen(text), v) == DGXT_OK;
}

/* made with default values; its text, its fields read as a dictionary, its truth and number */
static bool scenario_make(dgxt_mem_t *m)
{
    dgxt_value_t one = dgxt_value_int(1), p, q, r;
    bool         ok  = true;
    if (dgxt_struct_new(m, type_of("point"), &one, 1, &p) != DGXT_OK) return true;
    ok = ok && p.kind == DGXT_STRUCT && p.strct->refs == 1 && p.strct->count == 2;
    /* the default value is the module string itself: no memory */
    ok = ok && p.strct->fields[1].kind == DGXT_USTR;
    if (dgxt_struct_new(m, type_of("point"), NULL, 0, &q) != DGXT_OK) {
        dgxt_drop(m, p);
        return true;
    }
    if (dgxt_struct_new(m, type_of("pair"), NULL, 0, &r) != DGXT_OK) {
        dgxt_drop(m, p);
        dgxt_drop(m, q);
        return true;
    }
    dgxt_text_t t;
    dgxt_num_t  num;
    ok = ok && !dgxt_text_peek(p, &t);
    if (dgxt_text_of(m, p, &t) == DGXT_OK) ok = ok && text_is(m, p, "x 1 y 0") && dgxt_text_peek(p, &t);
    /* the empty default is the empty string; the first name of a field that begins with # is quoted */
    if (dgxt_text_of(m, q, &t) == DGXT_OK) ok = ok && q.strct->fields[0].kind == DGXT_EMPTY && text_is(m, q, "x {} y 0");
    if (dgxt_text_of(m, r, &t) == DGXT_OK) ok = ok && text_is(m, r, "{#a b} {} c {1 2}");
    ok = ok && dgxt_num_of(p, &num) == DGXT_NUM_NONE && dgxt_bool_of(p) == DGXT_BOOL_NONE;

    /* read as a dictionary where it lies, which takes no memory */
    dgxt_value_t key;
    size_t       pos;
    ok = ok && dgxt_is_dict(p) && dgxt_dict_get(m, &p, NULL) == DGXT_OK && p.kind == DGXT_STRUCT;
    ok = ok && dgxt_dict_count(p) == 2 && text_is(m, dgxt_dict_key(p, 1), "y") && text_is(m, dgxt_dict_value(p, 0), "1");
    if (str_value(m, "y", &key)) {
        ok = ok && dgxt_dict_find(m, p, key, &pos) == DGXT_OK && pos == 1;
        dgxt_drop(m, key);
    }
    if (str_value(m, "z", &key)) {
        ok = ok && dgxt_dict_find(m, p, key, &pos) == DGXT_OK && pos == DGXT_DICT_NONE;
        dgxt_drop(m, key);
    }
    ok = ok && dgxt_struct_find(p.strct, "x", 1) == 0 && dgxt_struct_find(p.strct, "X", 1) == DGXT_DICT_NONE;
    ok = ok && text_is(m, dgxt_struct_name(r.strct), "pair") && dgxt_struct_find(r.strct, "#a b", 4) == 0;
    dgxt_drop(m, p);
    dgxt_drop(m, q);
    dgxt_drop(m, r);
    return ok;
}

/* read as a list: a copy holds the same fields and keeps the text; the structure itself is untouched */
static bool scenario_list(dgxt_mem_t *m)
{
    dgxt_value_t w[2] = {dgxt_value_int(3), dgxt_value_int(4)}, p, l;
    dgxt_text_t  t;
    bool         ok = true;
    if (dgxt_struct_new(m, type_of("point"), w, 2, &p) != DGXT_OK) return true;
    if (dgxt_text_of(m, p, &t) != DGXT_OK) {
        dgxt_drop(m, p);
        return true;
    }
    l = dgxt_ref(p);
    if (dgxt_list_get(m, &l, NULL) == DGXT_OK) {
        ok = l.kind == DGXT_LIST && dgxt_list_count(l) == 4 && l.list->text.kind == DGXT_STR && text_is(m, dgxt_list_item(l, 2), "y");
        ok = ok && dgxt_list_item(l, 3).kind == DGXT_INT && p.kind == DGXT_STRUCT && p.strct->refs == 1;
    }
    dgxt_drop(m, l);
    dgxt_drop(m, p);
    return ok;
}

/* a change in place while single, a copy while shared; the text kept is let go either way */
static bool scenario_unique(dgxt_mem_t *m)
{
    dgxt_value_t w = dgxt_value_int(5), p, q;
    dgxt_text_t  t;
    bool         ok = true;
    if (dgxt_struct_new(m, type_of("point"), &w, 1, &p) != DGXT_OK) return true;
    dgxt_struct_t *before = p.strct;
    if (dgxt_text_of(m, p, &t) == DGXT_OK && dgxt_struct_unique(m, &p) == DGXT_OK) ok = p.strct == before && p.strct->text.kind == DGXT_NONE;
    q = dgxt_ref(p);
    if (dgxt_struct_unique(m, &p) == DGXT_OK) {
        ok = ok && p.strct != before && q.strct == before && p.strct->refs == 1 && q.strct->refs == 1;
        dgxt_set(m, &p.strct->fields[0], dgxt_value_int(6));
        ok = ok && text_is(m, q, "x 5 y 0") && text_is(m, p, "x 6 y 0");
    } else ok = ok && q.strct == before && p.strct == before && before->refs == 2;
    dgxt_drop(m, p);
    dgxt_drop(m, q);
    return ok;
}

/* changed as a dictionary it becomes one; nested, the path is followed through it */
static bool scenario_dict(dgxt_mem_t *m)
{
    dgxt_value_t inner, outer, keys[2], d, w[2];
    bool         ok = true;
    w[0]            = dgxt_value_int(1);
    w[1]            = dgxt_value_int(2);
    if (dgxt_struct_new(m, type_of("point"), w, 2, &inner) != DGXT_OK) return true;
    w[0] = inner;
    if (dgxt_struct_new(m, type_of("point"), w, 1, &outer) != DGXT_OK) {
        dgxt_drop(m, inner);
        return true;
    }
    dgxt_drop(m, inner);
    if (!str_value(m, "x", &keys[0])) {
        dgxt_drop(m, outer);
        return true;
    }
    if (!str_value(m, "y", &keys[1])) {
        dgxt_drop(m, keys[0]);
        dgxt_drop(m, outer);
        return true;
    }
    d = dgxt_ref(outer);
    if (dgxt_dict_set_path(m, &d, keys, 2, dgxt_value_int(9), NULL) == DGXT_OK) {
        ok = d.kind == DGXT_DICT && text_is(m, d, "x {x 1 y 9} y 0") && dgxt_dict_value(d, 0).kind == DGXT_DICT;
        ok = ok && outer.kind == DGXT_STRUCT && text_is(m, outer, "x {x 1 y 2} y 0");
    } else ok = outer.kind == DGXT_STRUCT && outer.strct->fields[0].kind == DGXT_STRUCT && outer.strct->fields[0].strct->fields[1].i == 2;
    dgxt_drop(m, d);
    d = dgxt_ref(outer);
    if (dgxt_dict_unique(m, &d, 0, NULL) == DGXT_OK) ok = ok && d.kind == DGXT_DICT && d.dict != NULL && dgxt_dict_count(d) == 2;
    dgxt_drop(m, d);
    dgxt_drop(m, keys[0]);
    dgxt_drop(m, keys[1]);
    dgxt_drop(m, outer);
    return ok;
}

/* ---- Deep nesting, on a small stack -------------------------------------- */

/* a structure of type n nested depth times, each level the field of the next; a list and a dictionary between when mixed */
static bool nest(dgxt_mem_t *m, size_t depth, bool mixed, dgxt_value_t *out)
{
    dgxt_value_t v = dgxt_value_empty();
    for (size_t i = 0; i < depth; i++) {
        dgxt_value_t  next;
        dgxt_status_t st = !mixed || i % 3 == 0 ? dgxt_struct_new(m, type_of("n"), &v, 1, &next)
                         : i % 3 == 1           ? dgxt_list_new(m, &v, 1, &next)
                                                : dgxt_dict_new(m, (dgxt_value_t[]){dgxt_value_int((int32_t)i), v}, 1, &next);
        dgxt_drop(m, v);
        if (st != DGXT_OK) return false;
        v = next;
    }
    *out = v;
    return true;
}

typedef struct
{
    size_t depth;
    bool   mixed, text;
    size_t len;
    bool   ok;
} deep_t;

static void *deep_run(void *arg)
{
    deep_t      *d = arg;
    dgxt_value_t v;
    d->ok = nest(&mem, d->depth, d->mixed, &v);
    if (!d->ok) return NULL;
    if (d->text) {
        dgxt_text_t t;
        d->ok  = dgxt_text_of(&mem, v, &t) == DGXT_OK;
        d->len = t.len;
    }
    dgxt_drop(&mem, v);
    return NULL;
}

/* runs on a stack of 256 KB, far too small for a recursion as deep as the nesting */
static bool on_small_stack(deep_t *d)
{
    pthread_attr_t attr;
    pthread_t      thread;
    if (pthread_attr_init(&attr) || pthread_attr_setstacksize(&attr, 256 << 10) || pthread_create(&thread, &attr, deep_run, d)) return false;
    pthread_join(thread, NULL);
    pthread_attr_destroy(&attr);
    return true;
}

static void test_deep(void)
{
    size_t used      = mem.used;
    deep_t free_only = {200000, false, false, 0, false}, mixed = {150000, true, false, 0, false};
    CHECK(on_small_stack(&free_only) && free_only.ok);
    CHECK(on_small_stack(&mixed) && mixed.ok);
    /* the text of each level is kept, so the memory grows as the square of the depth: a depth of thousands */
    deep_t text = {3000, false, true, 0, false};
    CHECK(on_small_stack(&text) && text.ok && text.len == 4u * 3000);
    deep_t mixed_text = {3000, true, true, 0, false};
    CHECK(on_small_stack(&mixed_text) && mixed_text.ok);
    CHECK(mem.used == used);
}

/* ---- Scripts ------------------------------------------------------------ */

typedef struct
{
    char  *s;
    size_t n, cap;
} buf_t;

static void bput(buf_t *b, const char *text, size_t len)
{
    if (b->n + len + 1 > b->cap) {
        b->cap = (b->n + len + 1) * 2;
        b->s   = realloc(b->s, b->cap);
    }
    memcpy(b->s + b->n, text, len);
    b->n += len;
    b->s[b->n] = 0;
}

static void bputs(buf_t *b, const char *text)
{
    bput(b, text, strlen(text));
}

static buf_t out, errors;

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    bput(&out, text, len);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)file, (void)line, (void)info;
    bputs(&errors, message);
    bputs(&errors, "\n");
}

static void reset(void)
{
    out.n = errors.n = 0;
    bputs(&out, "");
    bputs(&errors, "");
}

/* memory that counts the pieces it gives */
static size_t pieces;

static void *count_alloc(void *arg, size_t size)
{
    (void)arg;
    pieces++;
    return malloc(size);
}

static void count_free(void *arg, void *ptr, size_t size)
{
    (void)arg, (void)size;
    free(ptr);
}

static dgx_tcl_memory_t heap = {.alloc = count_alloc, .free = count_free};

static const dgx_tcl_config_t config = {.memory = &heap, .stack_cells = 300, .output = put_out, .error = put_error};

/* the commands an interpreter has, for the compiler of another module */
static bool known(void *arg, const char *name, size_t len)
{
    return dgxt_command_find(arg, name, len) != NULL;
}

/* compiles a script, knowing the commands of tcl when given; NULL with the error in errors */
static uint8_t *compile_one(dgx_tcl_t *tcl, const char *text, size_t *size)
{
    dgxt_source_t             src  = {"a.tcl", text, (uint32_t)strlen(text)};
    const dgxt_compile_opts_t opts = {.known = known, .arg = tcl};
    dgxt_compile_error_t      err;
    uint8_t                  *module = NULL;
    if (!dgxt_compile(&heap, &src, 1, tcl ? &opts : NULL, &module, size, &err)) {
        bputs(&errors, err.text);
        bputs(&errors, "\n");
        return NULL;
    }
    return module;
}

/* the pieces of memory a script takes when it runs, compiling and loading apart */
static size_t pieces_of(const char *text)
{
    size_t         size, taken;
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    uint8_t       *module = compile_one(NULL, text, &size);
    if (!module) return SIZE_MAX;
    dgx_tcl_init(&tcl, &config);
    dgx_tcl_load(&tcl, module, size, &unit);
    dgx_tcl_start(&tcl, &unit, 0);
    pieces = 0;
    dgx_tcl_step(&tcl, 0, 1000000);
    taken = pieces;
    dgx_tcl_deinit(&tcl);
    dgxt_free(&heap, module, size);
    CHECK(heap.used == 0);
    return taken;
}

/*
 * A structure only its variable holds is changed in place: writing its
 * fields in a loop takes no memory after the first time, in a local, a
 * global and a global through global. Shared, it is copied once, and the
 * copy is then changed in place.
 */
static void test_in_place(void)
{
    static const char *const loops[][2] = {
        {"struct p {x y}\nset p [p 0 0]\nfor {set i 0} {$i < 1} {incr i} { set p(x) $i; incr p(y); set p(x) [expr {$p(x) + $p(y)}] }\n",
         "struct p {x y}\nset p [p 0 0]\nfor {set i 0} {$i < 100} {incr i} { set p(x) $i; incr p(y); set p(x) [expr {$p(x) + $p(y)}] }\n"},
        {"struct p {x y}\nproc f {n} { set p [p 0 0]; for {set i 0} {$i < $n} {incr i} { incr p(x); set p(y) $p(x) }; set p }\nf 1\n",
         "struct p {x y}\nproc f {n} { set p [p 0 0]; for {set i 0} {$i < $n} {incr i} { incr p(x); set p(y) $p(x) }; set p }\nf 100\n"  },
        {"struct p {x y}\nset p [p 0 0]\nproc f {n} { global p; for {set i 0} {$i < $n} {incr i} { incr p(x); incr ::p(y) } }\nf 1\n",
         "struct p {x y}\nset p [p 0 0]\nproc f {n} { global p; for {set i 0} {$i < $n} {incr i} { incr p(x); incr ::p(y) } }\nf 100\n"  },
        /* the text made once is let go at the next write, and made again: one piece each time, the same either way */
        {"struct p {x y}\nset p [p 0 0]\nset q $p\nfor {set i 0} {$i < 1} {incr i} { incr p(x) }\n",
         "struct p {x y}\nset p [p 0 0]\nset q $p\nfor {set i 0} {$i < 100} {incr i} { incr p(x) }\n"                                    },
    };
    for (size_t i = 0; i < sizeof loops / sizeof loops[0]; i++) {
        size_t once = pieces_of(loops[i][0]), many = pieces_of(loops[i][1]);
        CHECK(once != SIZE_MAX && once == many);
        if (once != many) fprintf(stderr, "loop %zu: %zu pieces once, %zu a hundred times\n", i, once, many);
    }
    /* a write to a structure two variables hold copies it, once; with pages, the copy may take a free slot of one */
    size_t single = pieces_of("struct p {x y}\nset p [p 0 0]\nset q 0\nset p(x) 1\n");
    size_t shared = pieces_of("struct p {x y}\nset p [p 0 0]\nset q $p\nset p(x) 1\n");
    CHECK(single != SIZE_MAX && (DGXT_PAGES ? shared >= single && shared <= single + 1 : shared == single + 1));
}

/* runs the modules of scripts one after another in one interpreter, each compiled knowing the commands before it */
static void run_modules(const char *const *texts, size_t n, const char *want_out, const char *want_errors)
{
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    uint8_t       *modules[4];
    size_t         sizes[4];
    reset();
    dgx_tcl_init(&tcl, &config);
    for (size_t i = 0; i < n; i++) {
        modules[i] = compile_one(&tcl, texts[i], &sizes[i]);
        CHECK(modules[i]);
        if (!modules[i]) continue;
        CHECK(dgx_tcl_load(&tcl, modules[i], sizes[i], &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
        CHECK(dgx_tcl_step(&tcl, 0, 100000) == -1);
    }
    if (strcmp(out.s, want_out) || strcmp(errors.s, want_errors)) fprintf(stderr, "modules give output \"%s\" and errors \"%s\"\n", out.s, errors.s);
    CHECK(!strcmp(out.s, want_out) && !strcmp(errors.s, want_errors));
    dgx_tcl_deinit(&tcl);
    for (size_t i = 0; i < n; i++)
        if (modules[i]) dgxt_free(&heap, modules[i], sizes[i]);
    CHECK(heap.used == 0);
}

/*
 * A struct declared in one module is called from another; declared again
 * in another, the structures made before keep their fields. A procedure
 * and a struct of one name are refused when they run, whichever comes
 * first, as the compiler refuses them in one module.
 */
static void test_modules(void)
{
    const char *again[] = {"struct p {x}\nset a [p 1]\n", "set b [p 2]\nstruct p {y z}\nset c [p 3]\nputs \"$a $b $c $a(x) $c(y)\"\n"};
    run_modules(again, 2, "x 1 x 2 y 3 z {} 1 3\n", "");
    const char *proc_first[] = {"proc p {} { return proc }\n", "struct p {x}\n", "puts [p]\n"};
    run_modules(proc_first, 3, "proc\n", "\"p\" is a procedure and cannot be redefined as a struct\n");
    const char *struct_first[] = {"struct p {x}\n", "proc p {} {}\n", "puts [p 1]\n"};
    run_modules(struct_first, 3, "x 1\n", "\"p\" is a struct and cannot be redefined as a procedure\n");
    /* a value made by a module stays a structure in a variable that another reads */
    const char *shared[] = {"struct p {x {y 0}}\nset g [p 5]\n", "proc f {} { global g; incr g(y); set g }\nputs \"[f] $g(x)\"\n"};
    run_modules(shared, 2, "x 5 y 1 5\n", "");
}

/* compiling a script gives this error, or none for NULL */
static void compiles(const char *text, const char *error)
{
    size_t   size;
    uint8_t *module;
    reset();
    module = compile_one(NULL, text, &size);
    if (module) dgxt_free(&heap, module, size);
    bool good = error ? !module && !strncmp(errors.s, error, strlen(error)) : module != NULL;
    if (!good) fprintf(stderr, "compiling gives \"%s\", not \"%s\"\n", errors.s, error ? error : "");
    CHECK(good);
}

/* 255 fields at most; a call of so many words, and from {*} */
static void test_limits(void)
{
    buf_t script = {0}, fields = {0}, words = {0};
    char  name[16];
    for (int i = 0; i < 256; i++) {
        snprintf(name, sizeof name, " f%d", i);
        if (i < 255) bputs(&fields, name);
        snprintf(name, sizeof name, " %d", i);
        if (i < 255) bputs(&words, name);
    }
    bputs(&script, "struct s {");
    bputs(&script, fields.s);
    bputs(&script, "}\nset v [s");
    bputs(&script, words.s);
    bputs(&script, "]\nset l [list");
    bputs(&script, words.s);
    bputs(&script, "]\nset w [s {*}$l]\nputs [list [dict size $v] $v(f0) $v(f254) [expr {$v eq $w}] [catch {s {*}$l x} m] $m]\n");
    size_t         size;
    dgx_tcl_t      tcl;
    dgx_tcl_unit_t unit;
    reset();
    uint8_t *module = compile_one(NULL, script.s, &size);
    CHECK(module);
    if (module) {
        dgx_tcl_init(&tcl, &config);
        CHECK(dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
        CHECK(dgx_tcl_step(&tcl, 0, 100000) == -1);
        static const char head[] = "255 0 254 1 1 {too many values for struct \"s\": it has 255 fields, f0, f1, f2,";
        CHECK(!strncmp(out.s, head, sizeof head - 1) && strstr(out.s, ", f252, f253 and f254}\n"));
        dgx_tcl_deinit(&tcl);
        dgxt_free(&heap, module, size);
    }
    script.n = 0;
    bputs(&script, "struct s {");
    bputs(&script, fields.s);
    bputs(&script, " f255}\n");
    compiles(script.s, "too many fields in struct \"s\" (more than 255)");
    compiles("struct p {x}\nproc f {} { p 1 }\n", NULL);
    free(script.s);
    free(fields.s);
    free(words.s);
    CHECK(heap.used == 0);
}

static void discard_out(void *arg, const char *text, size_t len)
{
    (void)arg, (void)text, (void)len;
}

static void discard_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)message, (void)file, (void)line, (void)info;
}

/* loads a module and runs it within a budget; false when it was refused, with the reason in errors */
static bool load_run(const uint8_t *bytes, size_t size, bool quiet)
{
    dgx_tcl_t              tcl;
    const dgx_tcl_config_t c = {.memory = &heap, .stack_cells = 60, .output = discard_out, .error = quiet ? discard_error : put_error};
    dgx_tcl_unit_t         unit;
    bool                   opened;
    dgx_tcl_init(&tcl, &c);
    opened = dgx_tcl_load(&tcl, bytes, size, &unit) == DGX_TCL_OK;
    if (opened && dgx_tcl_start(&tcl, &unit, 60) == DGX_TCL_OK)
        for (int i = 0; i < 100 && dgx_tcl_step(&tcl, 0, 200) == 0; i++) {
        }
    dgx_tcl_deinit(&tcl);
    return opened;
}

/*
 * STRUCT names a list of an odd count, at least three: another constant is
 * refused. A module of structures spoiled byte by byte is refused or runs
 * without harm, and gives all its memory back.
 */
static void test_spoiled(void)
{
    static const char script[] = "struct p {x {y 0}}\nforeach e {a b} {}\nset v [p {a b}]\nset v(y) $v\nincr v(x)\n"
                                 "catch {set v(z) 1} m\nset w $v\nlappend w(y) [dict get $v y]\nlist $v(x) [llength $v]\n";
    size_t            size;
    uint8_t          *module = compile_one(NULL, script, &size);
    CHECK(module);
    if (!module) return;
    dgxt_unit_t       u;
    dgxt_unit_error_t why;
    CHECK(dgxt_unit_open(&heap, &u, module, size, &why));
    /* the first instruction is STRUCT; the list of foreach has two elements */
    uint8_t *code = (uint8_t *)dgxt_unit_code(&u, 0);
    uint32_t pair = UINT32_MAX;
    for (uint32_t k = 0; k < u.head->nconsts; k++)
        if (dgxt_unit_const_kind(&u, k) == DGXT_CONST_LIST && dgxt_unit_list(&u, k)->count == 2) pair = k;
    CHECK(code[0] == DGXT_I_STRUCT && pair != UINT32_MAX);
    uint8_t lo = code[1], hi = code[2];
    code[1] = (uint8_t)pair, code[2] = (uint8_t)(pair >> 8);
    reset();
    CHECK(!load_run(module, size, false) && strstr(errors.s, "module refused: bad struct type (block 0, address 0)"));
    code[1] = (uint8_t)u.head->nconsts, code[2] = (uint8_t)(u.head->nconsts >> 8);
    reset();
    CHECK(!load_run(module, size, false) && strstr(errors.s, "bad struct type"));
    code[1] = lo, code[2] = hi;
    CHECK(load_run(module, size, false));

    static const uint8_t masks[] = {0x01, 0x04, 0x80, 0xff};
    uint8_t             *copy    = malloc((size + 3) & ~(size_t)3);
    size_t               tries = 0, opened = 0;
    for (size_t at = 0; at < size; at++)
        for (size_t k = 0; k < sizeof masks; k++) {
            memcpy(copy, module, size);
            copy[at] ^= masks[k];
            tries++;
            opened += load_run(copy, size, true);
        }
    free(copy);
    CHECK(opened > 0 && opened < tries);
    dgxt_free(&heap, module, size);
    CHECK(heap.used == 0);
}

int main(void)
{
    types_open();
    if (types_module) {
        exhaust("make", scenario_make);
        exhaust("list", scenario_list);
        exhaust("unique", scenario_unique);
        exhaust("dict", scenario_dict);
        test_deep();
        dgxt_free(&mem, types_module, types_size);
    }
    CHECK(mem.used == 0);
    test_in_place();
    test_modules();
    test_limits();
    test_spoiled();
    free(out.s);
    free(errors.s);
    CHECK_DONE();
}

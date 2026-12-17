/*
 * test_tcl_lines.c
 *
 *  Modules without their tables of lines: the same scripts compiled with
 *  and without them run to the same errors, and the chain of calls of each
 *  error without lines, its places turned back into lines by the tables
 *  the compiler wrote beside the module, is the chain with lines, with the
 *  text of the scripts and without, across files and the modules of a
 *  library; the error function gets the file and line 0; the module is
 *  smaller by the tables, its code the same; the modules the compiler on
 *  the chip makes without lines name no place; the listing; tables and
 *  chains spoiled at random, read and turned without harm; and tables
 *  gathered and read in memory that fails.
 *
 *    test_tcl_lines [folder]
 *
 *  With a folder it writes there, for check_lines.sh, a script, its module
 *  without lines, the error that module gives, and the same error with
 *  lines.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"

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
        if (!b->s) abort();
    }
    memcpy(b->s + b->n, text, len);
    b->n += len;
    b->s[b->n] = 0;
}

static void bputs(buf_t *b, const char *text)
{
    bput(b, text, strlen(text));
}

static void put_buf(void *arg, const char *text, size_t len)
{
    bput(arg, text, len);
}

static void bfree(buf_t *b)
{
    free(b->s);
    *b = (buf_t){0};
}

/* what the error function was told, error after error: their chains, and their files and lines */
typedef struct
{
    buf_t infos, places, output;
} told_t;

static void told_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    told_t *t = arg;
    char    num[16];
    (void)message;
    bputs(&t->infos, info);
    bputs(&t->infos, "\n====\n");
    snprintf(num, sizeof num, ":%d\n", line);
    bputs(&t->places, file);
    bputs(&t->places, num);
}

static void told_output(void *arg, const char *text, size_t len)
{
    bput(&((told_t *)arg)->output, text, len);
}

static void told_free(told_t *t)
{
    bfree(&t->infos);
    bfree(&t->places);
    bfree(&t->output);
}

/* ---- Modules compiled both ways ---- */

#define FILES_MAX   2
#define MODULES_MAX 2

typedef struct
{
    const char *names[FILES_MAX];
    const char *texts[FILES_MAX];
    bool               library; /* a module the next calls: its procedures keep their names */
    const char *const *keep;    /* the names KEEP gives */
    uint32_t           nkeep;
} spec_t;

typedef struct
{
    uint8_t *bytes;
    size_t   size;
    buf_t    table; /* without lines: the file of its tables of lines */
} made_t;

/* compiles a module of the files of spec, knowing the libraries before it: false with the error printed */
static bool compile(dgx_tcl_memory_t *m, const spec_t *spec, const dgxt_unit_t *const *units, uint32_t nunits, bool source, bool nolines, made_t *out)
{
    dgxt_source_t files[FILES_MAX];
    uint32_t      n = 0;
    for (; n < FILES_MAX && spec->names[n]; n++)
        files[n] = (dgxt_source_t){spec->names[n], spec->texts[n], (uint32_t)strlen(spec->texts[n])};
    dgxt_lines_made_t         made = {.m = m};
    const dgxt_compile_opts_t opts = {.source  = source,
                                      .units   = units,
                                      .nunits  = nunits,
                                      .nolines = nolines,
                                      /* a module the next one calls is its library */
                                      .all_names     = spec->library,
                                      .keep          = spec->keep,
                                      .nkeep         = spec->nkeep,
                                      .lines         = dgxt_lines_made,
                                      .lines_arg     = &made,
                                      .proc_name     = dgxt_lines_proc_name,
                                      .proc_name_arg = &made};
    dgxt_compile_error_t err;
    *out = (made_t){0};
    if (!dgxt_compile(m, files, n, &opts, &out->bytes, &out->size, &err)) {
        fprintf(stderr, "%s:%u: %s\n", files[err.file].name, (unsigned)err.line, err.text);
        dgxt_lines_made_free(&made);
        return false;
    }
    /* the compiler tells of the lines only when it leaves them out */
    bool ok = !made.failed && (nolines || !made.nblocks);
    if (nolines) {
        dgxt_unit_t       u;
        dgxt_unit_error_t why;
        ok = ok && dgxt_unit_open(m, &u, out->bytes, out->size, &why) && made.nblocks == u.head->nblocks;
        if (ok) dgxt_lines_write(&u, &made, files, NULL, n, put_buf, &out->table);
    }
    dgxt_lines_made_free(&made);
    return ok;
}

static void made_free(dgx_tcl_memory_t *m, made_t *made)
{
    if (made->bytes) dgxt_free(m, made->bytes, made->size);
    bfree(&made->table);
}

/* runs the modules, each to its end before the next is loaded, as a program loads a library first */
static void run_modules(made_t *mods, uint32_t n, bool nolines_on_chip, told_t *t)
{
    dgx_tcl_memory_t       m = DGX_TCL_MEMORY_HEAP(0);
    dgx_tcl_t              tcl;
    const dgx_tcl_config_t config = {.memory = &m, .stack_cells = 500, .output = told_output, .error = told_error, .arg = t};
    dgx_tcl_init(&tcl, &config);
    tcl.nolines = nolines_on_chip;
    for (uint32_t i = 0; i < n; i++) {
        dgx_tcl_unit_t unit;
        CHECK(dgx_tcl_load(&tcl, mods[i].bytes, mods[i].size, &unit) == DGX_TCL_OK);
        CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
        uint32_t now = 0;
        for (int k = 0; k < 1000; k++) {
            int32_t wait = dgx_tcl_step(&tcl, now, 100000);
            if (wait < 0) break;
            now += (uint32_t)wait;
        }
    }
    dgx_tcl_deinit(&tcl);
    CHECK(!m.used);
}

/* the places turned, as file:line, one a line */
static void put_place(void *arg, const char *file, size_t flen, const char *path, size_t plen, uint32_t line)
{
    char num[16];
    (void)path, (void)plen;
    bput(arg, file, flen);
    snprintf(num, sizeof num, ":%u\n", (unsigned)line);
    bputs(arg, num);
}

/* the chains of the errors without lines, turned into lines by the tables of the modules, in the order given */
static void resolve(made_t *mods, const uint32_t *order, uint32_t n, const char *text, buf_t *out, buf_t *places)
{
    dgx_tcl_memory_t   m                   = DGX_TCL_MEMORY_HEAP(0);
    dgxt_line_table_t *tables[MODULES_MAX] = {NULL};
    char               why[96];
    for (uint32_t i = 0; i < n; i++) {
        tables[i] = dgxt_lines_read(&m, mods[order[i]].table.s, mods[order[i]].table.n, why, sizeof why);
        CHECK(tables[i] != NULL);
        if (!tables[i]) {
            fprintf(stderr, "    %s\n", why);
            return;
        }
    }
    dgxt_lines_resolve(tables, n, text, strlen(text), put_buf, out, put_place, places);
    for (uint32_t i = 0; i < n; i++)
        dgxt_lines_free(tables[i]);
    CHECK(!m.used);
}

/*
 * The modules of specs, each compiled with lines and without, run so: the
 * same output, the errors in the same files, without lines at line 0 and
 * with places where the chain had lines, which the tables turn back into
 * the chain with lines, whatever the order of the tables. first: the line
 * the error function got for the first error, which the first place of its
 * chain gives too; 0 when it does not.
 */
static void same_errors(const char *what, const spec_t *specs, uint32_t n, bool source, int first)
{
    dgx_tcl_memory_t   m = DGX_TCL_MEMORY_HEAP(0);
    made_t             debug[MODULES_MAX], release[MODULES_MAX];
    dgxt_unit_t        units[2][MODULES_MAX];
    const dgxt_unit_t *libs[2][MODULES_MAX];
    told_t             d = {0}, r = {0};
    for (uint32_t i = 0; i < n; i++) {
        bool ok = compile(&m, &specs[i], libs[0], i, source, false, &debug[i]) && compile(&m, &specs[i], libs[1], i, source, true, &release[i]);
        CHECK(ok);
        if (!ok) {
            fprintf(stderr, "    %s: does not compile\n", what);
            return;
        }
        dgxt_unit_error_t why;
        CHECK(dgxt_unit_open(&m, &units[0][i], debug[i].bytes, debug[i].size, &why));
        CHECK(dgxt_unit_open(&m, &units[1][i], release[i].bytes, release[i].size, &why));
        libs[0][i] = &units[0][i];
        libs[1][i] = &units[1][i];
        /* the same code, the module smaller by its tables of lines */
        const dgxt_unit_t *ud = &units[0][i], *ur = &units[1][i];
        CHECK(!(ud->head->flags & DGXT_UNIT_NOLINES) && (ur->head->flags & DGXT_UNIT_NOLINES));
        CHECK(ud->head->nblocks == ur->head->nblocks);
        uint32_t entries = 0;
        for (uint32_t b = 0; b < ud->head->nblocks && b < ur->head->nblocks; b++) {
            CHECK(ud->blocks[b].size == ur->blocks[b].size && !memcmp(dgxt_unit_code(ud, b), dgxt_unit_code(ur, b), ud->blocks[b].size));
            CHECK(!dgxt_block_debug(ur, b)->nlines && !dgxt_block_debug(ur, b)->line);
            entries += dgxt_block_debug(ud, b)->nlines;
        }
        /* without lines a module has records of the lines and the text of its blocks only when it keeps its text */
        CHECK(ud->debug && !ur->debug == !source);
        CHECK(release[i].size < debug[i].size || (!entries && ur->debug));
    }
    made_t *mods[2] = {debug, release};
    run_modules(debug, n, false, &d);
    run_modules(release, n, false, &r);
    CHECK(d.infos.n && strstr(r.infos.s, " at 0x"));
    /* the same files, at line 0 */
    buf_t zero = {0};
    for (const char *p = d.places.s; p && *p;) {
        const char *nl = strchr(p, '\n'), *colon = nl;
        while (colon > p && colon[-1] != ':')
            colon--;
        bput(&zero, p, (size_t)(colon - p));
        bputs(&zero, "0\n");
        p = nl + 1;
    }
    CHECK(zero.s && !strcmp(zero.s, r.places.s));
    for (uint32_t k = 0; k < (n > 1 ? 2u : 1u); k++) {
        const uint32_t order[2][2] = {
            {0, 1},
            {1, 0}
        };
        buf_t back = {0}, places = {0}, output = {0}, ignored = {0};
        resolve(release, order[k], n, r.infos.s, &back, &places);
        bool same = back.s && !strcmp(back.s, d.infos.s);
        CHECK(same);
        if (!same) fprintf(stderr, "    %s: with lines\n%s\n    without, turned back\n%s\n", what, d.infos.s, back.s ? back.s : "");
        /* the chains the scripts print */
        if (r.output.n) resolve(release, order[k], n, r.output.s, &output, &ignored);
        same = !strcmp(d.output.s ? d.output.s : "", output.s ? output.s : "");
        CHECK(same);
        if (!same) fprintf(stderr, "    %s: output with lines\n%s\n    without, turned back\n%s\n", what, d.output.s, output.s ? output.s : "");
        bfree(&output);
        bfree(&ignored);
        if (first) {
            char want[32];
            snprintf(want, sizeof want, ":%d\n", first);
            CHECK(places.s && strstr(places.s, want) && strstr(d.places.s, want));
            CHECK(places.s && strstr(places.s, want) - places.s < strchr(places.s, '\n') - places.s + 1);
        }
        bfree(&back);
        bfree(&places);
    }
    bfree(&zero);
    told_free(&d);
    told_free(&r);
    for (int w = 0; w < 2; w++)
        for (uint32_t i = 0; i < n; i++)
            made_free(&m, &mods[w][i]);
    CHECK(!m.used);
}

static void test_chains(void)
{
    static const char procs[] = "proc mean {values} {\n"
                                "    set sum 0\n"
                                "    foreach v $values {\n"
                                "        set sum [expr {$sum + $v}]\n"
                                "    }\n"
                                "    return [expr {$sum / [llength $values]}]\n"
                                "}\n"
                                "proc report {r} {\n"
                                "    puts \"mean [mean $r]\"\n"
                                "}\n";
    static const char main1[] = "set readings {}\n"
                                "foreach x {1 2} {\n"
                                "    puts $x\n"
                                "}\n"
                                "report $readings\n";
    /* procedures, a foreach of the global level, one file and two, with the text and without */
    char both[1024];
    snprintf(both, sizeof both, "%s%s", procs, main1);
    const spec_t s1 = {.names = {"main.tcl"}, .texts = {both}};
    same_errors("one file", &s1, 1, false, 6);
    same_errors("one file, text", &s1, 1, true, 6);
    const spec_t s2 = {
        .names = {"procs.tcl", "main.tcl"},
          .texts = {procs,       main1     }
    };
    same_errors("two files", &s2, 1, false, 6);
    same_errors("two files, text", &s2, 1, true, 6);

    /* a library of procedures and a module that calls them */
    const spec_t lib[2] = {
        {.names = {"lib.tcl"}, .texts = {procs}, .library = true},
        {.names = {"main.tcl"}, .texts = {main1}}
    };
    same_errors("a library", lib, 2, false, 6);
    same_errors("a library, text", lib, 2, true, 6);

    /* the scripts of commands Tcl runs uncompiled, catch and its options given again, at the global level and in a procedure */
    static const char uncompiled[] = "proc again {} {\n"
                                     "    catch {\n"
                                     "        set a 1\n"
                                     "        error inner\n"
                                     "    } m o\n"
                                     "    return -options $o $m\n"
                                     "}\n"
                                     "catch {again} m o\n"
                                     "puts [dict get $o -errorinfo]\n"
                                     "try {\n"
                                     "    set x 1\n"
                                     "    error tried\n"
                                     "} on error {m o} {\n"
                                     "    puts [dict get $o -errorinfo]\n"
                                     "}\n"
                                     "catch {for {set i [expr {1 / 0}]} {$i < 2} {incr i} {}} m o\n"
                                     "puts [dict get $o -errorinfo]\n"
                                     "catch {switch -- b {\n"
                                     "    a {}\n"
                                     "    b {\n"
                                     "        error armed\n"
                                     "    }\n"
                                     "}} m o\n"
                                     "puts [dict get $o -errorinfo]\n"
                                     "catch {eval {\n"
                                     "    set y 2\n"
                                     "    error evaluated\n"
                                     "}} m o\n"
                                     "puts [dict get $o -errorinfo]\n"
                                     "proc lift {} {\n"
                                     "    uplevel 1 {\n"
                                     "        set z 3\n"
                                     "        error lifted\n"
                                     "    }\n"
                                     "}\n"
                                     "catch {lift} m o\n"
                                     "puts [dict get $o -errorinfo]\n"
                                     "catch {uplevel #0 set z 4 \\; error joined} m o\n"
                                     "puts [dict get $o -errorinfo]\n"
                                     "proc deep {n} {\n"
                                     "    if {$n} { deep [expr {$n - 1}] } else { error bottom }\n"
                                     "}\n"
                                     "while 1 {\n"
                                     "    dict for {k v} {a 1} {\n"
                                     "        deep 2\n"
                                     "    }\n"
                                     "}\n";
    const spec_t      s3           = {.names = {"main.tcl"}, .texts = {uncompiled}};
    same_errors("scripts run uncompiled", &s3, 1, false, 0);
    same_errors("scripts run uncompiled, text", &s3, 1, true, 0);

    /* the script of after, which names no line but its place, and a procedure of a long name */
    static const char later[] = "proc a_procedure_whose_name_is_longer_than_the_chain_quotes_it_whole_for_sure {} {\n"
                                "    error long\n"
                                "}\n"
                                "after 10 {\n"
                                "    set z 1\n"
                                "    a_procedure_whose_name_is_longer_than_the_chain_quotes_it_whole_for_sure\n"
                                "}\n"
                                "after 20 {set w [expr {1 / 0}]}\n";
    const spec_t      s4      = {.names = {"main.tcl"}, .texts = {later}};
    same_errors("after", &s4, 1, false, 2);
    same_errors("after, text", &s4, 1, true, 2);
}

/* ---- The error function and -errorline ---- */

static void test_place(void)
{
    dgx_tcl_memory_t m    = DGX_TCL_MEMORY_HEAP(0);
    const spec_t     spec = {.names = {"main.tcl"}, .texts = {"proc f {} {\n    error x\n}\ncatch f m o\nputs [dict get $o -errorline]\nf\n"}};
    made_t           made;
    CHECK(compile(&m, &spec, NULL, 0, false, true, &made));
    told_t t = {0};
    run_modules(&made, 1, false, &t);
    /* -errorline is the place in the module of the call that failed, which the table turns into its line, 4 */
    char               text[64], why[96];
    unsigned int       place = (unsigned)strtoul(t.output.s, NULL, 10);
    buf_t              back  = {0};
    dgxt_line_table_t *lt    = dgxt_lines_read(&m, made.table.s, made.table.n, why, sizeof why);
    snprintf(text, sizeof text, "    (file \"main.tcl\" at 0x%x)", place);
    CHECK(lt != NULL);
    if (lt) dgxt_lines_resolve(&lt, 1, text, strlen(text), put_buf, &back, NULL, NULL);
    CHECK(back.s && !strcmp(back.s, "    (file \"main.tcl\" line 4)"));
    dgxt_lines_free(lt);
    bfree(&back);
    /* the procedure no name reaches has none: the chain names it by its number and its file, the table gives the name back */
    CHECK(strstr(t.infos.s, "(procedure 0 of \"main.tcl\" at 0x") && !strcmp(t.places.s, "main.tcl:0\n"));
    if ((lt = dgxt_lines_read(&m, made.table.s, made.table.n, why, sizeof why))) {
        const char *at = strstr(t.infos.s, "    (procedure 0");
        const char *nl = at ? strchr(at, '\n') : NULL;
        if (at && nl) dgxt_lines_resolve(&lt, 1, at, (size_t)(nl - at), put_buf, &back, NULL, NULL);
        CHECK(back.s && !strcmp(back.s, "    (procedure \"f\" line 2)"));
        dgxt_lines_free(lt);
        bfree(&back);
    }
    /* the listing names the offsets of the code, and no line */
    buf_t       listing = {0};
    dgxt_unit_t u;
    CHECK(dgxt_unit_open(&m, &u, made.bytes, made.size, &(dgxt_unit_error_t){0}));
    dgxt_unit_listing(&u, put_buf, &listing);
    CHECK(strstr(listing.s, "block 1 proc, main.tcl, code at 0x") && strstr(listing.s, "proc 0 (no name): block 1") &&
          !strstr(listing.s, "main.tcl:"));
    bfree(&listing);
    told_free(&t);
    made_free(&m, &made);
    CHECK(!m.used);
}

/* ---- Modules the compiler on the chip makes ---- */

static void test_made(void)
{
    for (int nolines = 0; nolines < 2; nolines++) {
        dgx_tcl_memory_t       m = DGX_TCL_MEMORY_HEAP(0);
        dgx_tcl_t              tcl;
        told_t                 t      = {0};
        const dgx_tcl_config_t config = {.memory = &m, .stack_cells = 500, .output = told_output, .error = told_error, .arg = &t};
        dgx_tcl_init(&tcl, &config);
        tcl.nolines              = nolines;
        static const char text[] = "proc f {} {\n"
                                   "    set a 1\n"
                                   "    error made\n"
                                   "}\n"
                                   "set s {\n"
                                   "    set b 2\n"
                                   "    error evaluated\n"
                                   "}\n"
                                   "catch {eval $s} m o\n"
                                   "puts [dict get $o -errorinfo]\n"
                                   "puts [dict get $o -errorline]\n"
                                   "f\n";
        dgx_tcl_unit_t    unit;
        CHECK(dgx_tcl_compile(&tcl, text, strlen(text), "made.tcl", &unit) == DGX_TCL_OK);
        CHECK(dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK);
        CHECK(dgx_tcl_step(&tcl, 0, 100000) == -1);
        /* without lines no place: the commands are quoted from the text the module keeps */
        static const char *const want[2][2] = {
            {"evaluated\n    while executing\n\"error evaluated\"\n    (\"eval\" body line 3)\n    invoked from within\n\"eval $s\"\n1\n",
             "made\n    while executing\n\"error made\"\n    (procedure \"f\" line 3)\n    invoked from within\n\"f\"\n    (file \"made.tcl\" "
             "line 12)\n====\n"},
            {"evaluated\n    while executing\n\"error evaluated\"\n    (\"eval\" body)\n    invoked from within\n\"eval $s\"\n0\n",
             "made\n    while executing\n\"error made\"\n    (procedure \"f\")\n    invoked from within\n\"f\"\n    (file \"made.tcl\" line "
             "12)\n====\n"     },
        };
        bool same = t.output.s && t.infos.s && !strcmp(t.output.s, want[nolines][0]) && !strcmp(t.infos.s, want[nolines][1]);
        CHECK(same);
        if (!same) fprintf(stderr, "    without lines %d: output\n%s\n    chains\n%s\n", nolines, t.output.s, t.infos.s);
        CHECK(!strcmp(t.places.s, nolines ? "made.tcl:0\n" : "made.tcl:3\n"));
        dgx_tcl_deinit(&tcl);
        told_free(&t);
        CHECK(!m.used);
    }
}

/* ---- Spoiled tables and chains ---- */

static uint32_t seed = 12345;

static uint32_t next(void)
{
    seed = seed * 1103515245u + 12345u;
    return seed >> 8;
}

static void put_nothing(void *arg, const char *text, size_t len)
{
    (void)arg, (void)text, (void)len;
}

static void put_nowhere(void *arg, const char *file, size_t flen, const char *path, size_t plen, uint32_t line)
{
    (void)arg, (void)file, (void)flen, (void)path, (void)plen, (void)line;
}

static void test_spoiled(void)
{
    dgx_tcl_memory_t m    = DGX_TCL_MEMORY_HEAP(0);
    const spec_t     spec = {.names = {"main.tcl"}, .texts = {"proc f {} {\n    foreach x {1} {\n        error x\n    }\n}\ncatch f\nf\n"}};
    made_t           made;
    CHECK(compile(&m, &spec, NULL, 0, false, true, &made));
    told_t t = {0};
    run_modules(&made, 1, false, &t);
    static const char marks[] = " :-\n0123456789xablinefprocdgt";
    char              why[96];
    for (int i = 0; i < 20000; i++) {
        /* a table with bytes changed, cut or with bytes put in */
        buf_t table = {0};
        bput(&table, made.table.s, made.table.n);
        for (uint32_t k = 1 + next() % 3; k--;) {
            if (!table.n) break;
            size_t at = next() % table.n;
            switch (next() % 3) {
            case 0:
                table.s[at] = marks[next() % (sizeof marks - 1)];
                break;
            case 1:
                table.n = at;
                break;
            default:
                table.s[at] = (char)next();
            }
        }
        dgxt_line_table_t *lt = dgxt_lines_read(&m, table.s, table.n, why, sizeof why);
        /* a chain spoiled too */
        buf_t chain = {0};
        bput(&chain, t.infos.s, t.infos.n);
        if (i & 1) chain.s[next() % chain.n] = marks[next() % (sizeof marks - 1)];
        if (lt) dgxt_lines_resolve(&lt, 1, chain.s, chain.n, put_nothing, NULL, put_nowhere, NULL);
        dgxt_lines_free(lt);
        bfree(&table);
        bfree(&chain);
    }
    /* memory that fails at each allocation: refused with the reason, or read whole; from 16 bytes, as a limit of 0 is none */
    int refused = 0;
    for (size_t limit = 16;; limit += 16) {
        dgx_tcl_memory_t   small = DGX_TCL_MEMORY_HEAP(limit);
        dgxt_line_table_t *lt    = dgxt_lines_read(&small, made.table.s, made.table.n, why, sizeof why);
        if (!lt) CHECK(!strcmp(why, "out of memory"));
        else dgxt_lines_resolve(&lt, 1, t.infos.s, t.infos.n, put_nothing, NULL, put_nowhere, NULL);
        dgxt_lines_free(lt);
        CHECK(!small.used);
        if (lt) break;
        refused++;
    }
    CHECK(refused > 3);
    told_free(&t);
    made_free(&m, &made);
    CHECK(!m.used);
}

/* ---- Memory that fails ---- */

/* memory that fails at allocation number fail_at, counting from 1 */
typedef struct
{
    size_t count, fail_at;
    bool   failed;
} faulty_t;

static void *faulty_alloc(void *arg, size_t size)
{
    faulty_t *f = arg;
    if (++f->count == f->fail_at) {
        f->failed = true;
        return NULL;
    }
    return malloc(size);
}

static void faulty_free(void *arg, void *ptr, size_t size)
{
    (void)arg, (void)size;
    free(ptr);
}

/*
 * The tables of lines the compiler tells of as it leaves them out of a
 * module, gathered in memory that fails at each allocation in turn: the
 * gathering fails, and takes no block and no name of a procedure after
 * the failure, or it has them all; the module compiles all the same, and
 * every byte comes back.
 */
static void test_made_nomem(void)
{
    static const char text[] = "proc f {} {\n    foreach x {1} {\n        error x\n    }\n}\nproc g {y} {\n    return $y\n}\ncatch f\ng 1\n";
    dgx_tcl_memory_t  m      = DGX_TCL_MEMORY_HEAP(0);
    dgxt_source_t     src    = {"main.tcl", text, (uint32_t)strlen(text)};
    for (size_t n = 1;; n++) {
        faulty_t                  f    = {0, n, false};
        dgx_tcl_memory_t          lm   = {.alloc = faulty_alloc, .free = faulty_free, .arg = &f};
        dgxt_lines_made_t         made = {.m = &lm};
        const dgxt_compile_opts_t opts = {
            .nolines = true, .lines = dgxt_lines_made, .lines_arg = &made, .proc_name = dgxt_lines_proc_name, .proc_name_arg = &made};
        dgxt_compile_error_t err;
        uint8_t             *bytes = NULL;
        size_t               size  = 0;
        CHECK(dgxt_compile(&m, &src, 1, &opts, &bytes, &size, &err));
        /* with small pieces cut from pages, a piece the pages cannot give is taken on its own, so a failure may not stop the gathering */
        CHECK(!made.failed || f.failed);
        dgxt_unit_t       u;
        dgxt_unit_error_t why;
        if (!made.failed)
            CHECK(bytes && dgxt_unit_open(&m, &u, bytes, size, &why) && made.nblocks == u.head->nblocks && made.nprocs == u.head->nprocs);
        dgxt_lines_made_free(&made);
        CHECK(!lm.used);
        if (bytes) dgxt_free(&m, bytes, size);
        if (!f.failed) {
            CHECK(n > 4);
            break;
        }
    }
    CHECK(!m.used);
}

/* ---- For check_lines.sh ---- */

static const char cli_script[] = "proc mean {values} {\n"
                                 "    set sum 0\n"
                                 "    return [expr {$sum / [llength $values]}]\n"
                                 "}\n"
                                 "puts [mean {}]\n";

static void write_file(const char *folder, const char *name, const char *text)
{
    char  path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/%s", folder, name);
    CHECK((f = fopen(path, "wb")) != NULL);
    if (!f) return;
    fputs(text, f);
    fclose(f);
}

static void write_cli(const char *folder)
{
    dgx_tcl_memory_t m    = DGX_TCL_MEMORY_HEAP(0);
    const spec_t     spec = {.names = {"main.tcl"}, .texts = {cli_script}};
    made_t           made[2];
    told_t           t[2];
    memset(t, 0, sizeof t);
    for (int nolines = 0; nolines < 2; nolines++) {
        CHECK(compile(&m, &spec, NULL, 0, false, nolines, &made[nolines]));
        run_modules(&made[nolines], 1, false, &t[nolines]);
    }
    write_file(folder, "main.tcl", cli_script);
    write_file(folder, "chip.txt", t[1].infos.s);
    write_file(folder, "debug.txt", t[0].infos.s);
    /* the module that gave the error, for dgx_tclc to make the same */
    char  path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/chip.dgxt", folder);
    CHECK((f = fopen(path, "wb")) != NULL);
    if (f) {
        CHECK(fwrite(made[1].bytes, 1, made[1].size, f) == made[1].size);
        fclose(f);
    }
    for (int i = 0; i < 2; i++) {
        told_free(&t[i]);
        made_free(&m, &made[i]);
    }
}

/* ---- Procedures without names ---- */

/* whether each procedure of the module, in the order of their numbers, keeps its name: a string of 0 and 1 */
static void names_kept(dgx_tcl_memory_t *m, const char *text, const char *const *keep, uint32_t nkeep, bool library, char *out)
{
    const spec_t spec = {{"main.tcl"}, {text}, library, keep, nkeep};
    made_t       made;
    dgxt_unit_t  u;
    out[0] = 0;
    CHECK(compile(m, &spec, NULL, 0, false, true, &made));
    if (!made.bytes || !dgxt_unit_open(m, &u, made.bytes, made.size, &(dgxt_unit_error_t){0})) return;
    for (uint32_t i = 0; i < u.head->nprocs; i++)
        out[i] = dgxt_unit_proc(&u, i)->name != DGXT_NONE16 ? '1' : '0';
    out[u.head->nprocs] = 0;
    made_free(m, &made);
}

/*
 * A module without lines keeps the name of a procedure only when it may
 * reach it by its name when it runs; it calls the others by their numbers,
 * tailcall too, a message names them by their numbers, and the program
 * finds them by their numbers alone.
 */
static void test_names(void)
{
    dgx_tcl_memory_t  m      = DGX_TCL_MEMORY_HEAP(0);
    static const char text[] = "proc a {x} { b [expr {$x + 1}] }\n"
                               "proc b {y} { tailcall c $y }\n"
                               "proc c {z} { return [expr {$z * 2}] }\n"
                               "proc d {} { return d }\n"
                               "proc w {p} { return $p }\n"
                               "puts [a 3]\n"
                               "puts [info args ::c]\n"
                               "catch {w} msg\n"
                               "puts $msg\n";
    const char *const keep[] = {"d"};
    char              kept[16];
    /* c is a word written in the module, d what KEEP names; a, b and w are called by their numbers */
    names_kept(&m, text, keep, 1, false, kept);
    CHECK(!strcmp(kept, "00110"));
    const spec_t spec = {{"main.tcl"}, {text}, false, keep, 1};
    made_t       made;
    CHECK(compile(&m, &spec, NULL, 0, false, true, &made));
    told_t t = {0};
    run_modules(&made, 1, false, &t);
    CHECK(t.output.s && !strcmp(t.output.s, "8\nz\nwrong # args: should be \"4 p\"\n"));
    told_free(&t);
    /* the program finds a procedure by its name only when it keeps one, any by its number */
    dgx_tcl_memory_t       mi     = DGX_TCL_MEMORY_HEAP(0);
    const dgx_tcl_config_t config = {.memory = &mi, .stack_cells = 500};
    dgx_tcl_t              tcl;
    dgx_tcl_unit_t         unit;
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK);
    CHECK(dgx_tcl_load(&tcl, made.bytes, made.size, &unit) == DGX_TCL_OK);
    CHECK(dgx_tcl_proc_find(&tcl, &unit, "d", 1).id && !dgx_tcl_proc_find(&tcl, &unit, "a", 1).id && dgx_tcl_proc_at(&tcl, &unit, 0).id);
    dgx_tcl_deinit(&tcl);
    CHECK(!mi.used);
    made_free(&m, &made);

    /* a call written ::f calls f by its number; one before its proc has run is an error, as in Tcl */
    static const char early[] = "puts [catch {e} msg]\nputs $msg\nproc e {} { return 5 }\nputs [::e]\n";
    const spec_t      espec   = {.names = {"main.tcl"}, .texts = {early}};
    names_kept(&m, early, NULL, 0, false, kept);
    CHECK(!strcmp(kept, "0"));
    CHECK(compile(&m, &espec, NULL, 0, false, true, &made));
    run_modules(&made, 1, false, &t);
    CHECK(t.output.s && !strcmp(t.output.s, "1\ninvalid command name \"0\"\n5\n"));
    told_free(&t);
    made_free(&m, &made);
    /* a procedure the program calls by its number runs without a name too */
    CHECK(compile(&m, &spec, NULL, 0, false, true, &made));
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK);
    CHECK(dgx_tcl_load(&tcl, made.bytes, made.size, &unit) == DGX_TCL_OK);
    dgx_tcl_number_t result, word = dgx_tcl_number_int(3);
    CHECK(dgx_tcl_proc_call(&tcl, dgx_tcl_proc_at(&tcl, &unit, 2), NULL, &word, 1, 1000, &result) == DGX_TCL_CALLED_NUMBER);
    CHECK(!result.is_float && result.i == 6);
    dgx_tcl_deinit(&tcl);
    CHECK(!mi.used);
    made_free(&m, &made);

    /* a script of uplevel written as it is finds the variables of a procedure without a name by their names, and calls one by its number */
    static const char lifted[] = "proc five {} { return 5 }\n"
                                 "proc set5 {} { uplevel 1 {set v [five]}; uplevel #0 {set g [five]} }\n"
                                 "proc f {} { set v 0; set5; return $v }\n"
                                 "puts [f]$g\n";
    const spec_t      lspec    = {.names = {"main.tcl"}, .texts = {lifted}};
    names_kept(&m, lifted, NULL, 0, false, kept);
    CHECK(!strcmp(kept, "000"));
    CHECK(compile(&m, &lspec, NULL, 0, false, true, &made));
    run_modules(&made, 1, false, &t);
    CHECK(t.output.s && !strcmp(t.output.s, "55\n"));
    told_free(&t);
    made_free(&m, &made);
    /* one made when it runs may call any procedure by its name: each keeps its own */
    names_kept(&m, "proc f {} {}\nproc g {s} { uplevel 1 $s }\ng f\n", NULL, 0, false, kept);
    CHECK(!strcmp(kept, "11"));

    /* rename keeps the name it renames, written as it is; the procedure is called by the name it gives, the others by their numbers */
    static const char renamed[] = "proc a {} { return A }\n"
                                  "proc b {} { return B }\n"
                                  "proc c {} { return [z] }\n"
                                  "rename a z\n"
                                  "puts [c][b]\n"
                                  "puts [catch {a} msg]$msg\n";
    const spec_t      rspec     = {.names = {"main.tcl"}, .texts = {renamed}};
    names_kept(&m, renamed, NULL, 0, false, kept);
    CHECK(!strcmp(kept, "100"));
    CHECK(compile(&m, &rspec, NULL, 0, false, true, &made));
    run_modules(&made, 1, false, &t);
    CHECK(t.output.s && !strcmp(t.output.s, "AB\n1invalid command name \"a\"\n"));
    told_free(&t);
    made_free(&m, &made);
    /* a name it is given only when it runs may be that of any procedure: each keeps its own */
    names_kept(&m, "proc f {} {}\nproc g {} {}\nset n f\nrename $n h\n", NULL, 0, false, kept);
    CHECK(!strcmp(kept, "11"));
    names_kept(&m, "proc f {} {}\nproc g {} {}\nset n {f h}\nrename {*}$n\n", NULL, 0, false, kept);
    CHECK(!strcmp(kept, "11"));

    /* every name: a module that makes names of commands when it runs, whatever KEEP says, or lists them, or tells levels */
    names_kept(&m, "proc f {} {}\nproc g {} {}\nset n f\n$n\n", NULL, 0, false, kept);
    CHECK(!strcmp(kept, "11"));
    const char *const f[] = {"f"};
    names_kept(&m, "proc f {} {}\nproc g {} {}\nset n f\n$n\n", f, 1, false, kept);
    CHECK(!strcmp(kept, "11"));
    const char *const colons[] = {"::g"};
    names_kept(&m, "proc f {} {}\nproc g {} {}\nf\n", colons, 1, false, kept);
    CHECK(!strcmp(kept, "01"));
    names_kept(&m, "proc f {} {}\nproc g {} {}\ninfo procs\n", NULL, 0, false, kept);
    CHECK(!strcmp(kept, "11"));
    names_kept(&m, "proc f {} {info level 0}\nproc g {} {}\nf\n", NULL, 0, false, kept);
    CHECK(!strcmp(kept, "11"));
    /* a library, a procedure defined twice, and KEEP ALL */
    names_kept(&m, "proc f {} {}\nproc g {} {}\n", NULL, 0, true, kept);
    CHECK(!strcmp(kept, "11"));
    names_kept(&m, "proc f {} {}\nproc g {} {}\nproc g {} {}\nf\ng\n", NULL, 0, false, kept);
    CHECK(!strcmp(kept, "011"));
    const char *const all[] = {"ALL"};
    names_kept(&m, "proc f {} {}\nproc g {} {}\n", all, 1, false, kept);
    CHECK(!strcmp(kept, "11"));
    CHECK(!m.used);
}

int main(int argc, char **argv)
{
    test_names();
    test_chains();
    test_place();
    test_made();
    test_spoiled();
    test_made_nomem();
    if (argc > 1) write_cli(argv[1]);
    CHECK_DONE();
}

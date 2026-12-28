/*
 * test_tcl_log.c
 *
 *  The commands esp_log of src/tcl/log: the lines and their form, the
 *  levels, those of a tag and of all, texts made only when they go out,
 *  many words after the format, errors, memory that fails, and tags whose
 *  texts come and go. Built twice: as on a computer, and by
 *  test_tcl_log_chip.c as on a chip.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asan_cap.h"
#include "check.h"
#include "dgx_tcl_priv.h"
#include "esp_log_tcl.h"

static char out[8192], error[1024];

#ifdef TEST_CHIP

/* ---- The log of ESP-IDF ------------------------------------------------- */

/* only esp_log.c is built as on a chip: the rest of the interpreter is that of a computer */
#define ESP_PLATFORM 1
#include "log/esp_log.c"
#undef ESP_PLATFORM

static struct
{
    char            tag[32];
    esp_log_level_t level;
} levels[16];
static int nlevels;

/* the tags looked up, by address, as the cache of ESP-IDF keeps them */
static struct
{
    const char     *tag;
    esp_log_level_t level;
} seen[64];
static int             nseen;
static esp_log_level_t others = ESP_LOG_INFO;

void esp_log_level_set(const char *tag, esp_log_level_t level)
{
    int i = 0;
    if (!strcmp(tag, "*")) {
        others  = level;
        nlevels = nseen = 0;
        return;
    }
    while (i < nlevels && strcmp(levels[i].tag, tag))
        i++;
    if (i == nlevels) snprintf(levels[nlevels++].tag, sizeof levels[0].tag, "%s", tag);
    levels[i].level = level;
    for (i = 0; i < nseen; i++)
        if (!strcmp(seen[i].tag, tag)) seen[i].level = level;
}

esp_log_level_t esp_log_level_get(const char *tag)
{
    for (int i = 0; i < nseen; i++)
        if (seen[i].tag == tag) return seen[i].level;
    esp_log_level_t level = others;
    for (int i = 0; i < nlevels; i++)
        if (!strcmp(levels[i].tag, tag)) level = levels[i].level;
    CHECK(nseen < 64);
    seen[nseen].tag     = tag;
    seen[nseen++].level = level;
    return level;
}

void stub_log(esp_log_level_t level, const char *tag, const char *format, ...)
{
    size_t  n = strlen(out);
    va_list ap;
    n += (size_t)snprintf(out + n, sizeof out - n, "%c (1234) %s: ", "NEWIDV"[level], tag);
    va_start(ap, format);
    n += (size_t)vsnprintf(out + n, sizeof out - n, format, ap);
    va_end(ap);
    snprintf(out + n, sizeof out - n, "\n");
}

#endif

/* ---- The interpreter ---------------------------------------------------- */

static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(0);
static dgx_tcl_memory_t cmem   = DGX_TCL_MEMORY_HEAP(0);
static dgxt_tcmd_t      cmds;

static void put_out(void *arg, const char *text, size_t len)
{
    size_t n = strlen(out);
    (void)arg;
    snprintf(out + n, sizeof out - n, "%.*s", (int)len, text);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    (void)arg, (void)file, (void)line, (void)info;
    snprintf(error, sizeof error, "%s", message);
}

static int64_t uptime(void)
{
    return 1234567;
}

/* runs a script in an interpreter of its own: what it wrote in out, the message of its error in error */
static void run(const char *text)
{
    static dgx_tcl_t          tcl;
    const dgx_tcl_config_t    config = {.memory = &memory, .stack_cells = 300, .uptime_us = uptime, .output = put_out, .error = put_error};
    const dgxt_compile_opts_t opts   = {.cmds = &cmds};
    dgxt_source_t             src    = {"a.tcl", text, (uint32_t)strlen(text)};
    dgxt_compile_error_t      err    = {0};
    uint8_t                  *module = NULL;
    size_t                    size   = 0;
    dgx_tcl_unit_t            unit;
    out[0] = error[0] = 0;
    if (!dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err)) {
        snprintf(error, sizeof error, "%s", err.text);
        return;
    }
    CHECK(dgx_tcl_init(&tcl, &config) == DGX_TCL_OK && dgx_tcl_add_commands(&tcl, &dgx_tcl_esp_log_commands, NULL) == DGX_TCL_OK);
    if (dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK && dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK) dgx_tcl_step(&tcl, 0, 1000000);
    dgx_tcl_deinit(&tcl);
    dgxt_free(&cmem, module, size);
    CHECK(memory.used == 0);
}

static void prints(int line, const char *script, const char *want, const char *message)
{
    run(script);
    if (strcmp(out, want) || strcmp(error, message)) {
        fprintf(stderr, "line %d:\n%s\nprints:\n%serror: %s\nnot:\n%serror: %s\n", line, script, out, error, want, message);
        CHECK(false);
    }
}
#define PRINTS(script, want)         prints(__LINE__, script, want, "")
#define FAILS(script, want, message) prints(__LINE__, script, want, message)

/* ---- Tests -------------------------------------------------------------- */

static void test_lines(void)
{
    PRINTS("esp_log info clock {flip: %d frames, %.1f ms each} 7 [expr {123456 / 1000.0 / 7}]", "I (1234) clock: flip: 7 frames, 17.6 ms each\n");
    PRINTS("esp_log error a one\nesp_log warn a two\nesp_log info {b c} 100%%\nesp_log debug a four\nesp_log verbose a five",
           "E (1234) a: one\nW (1234) a: two\nI (1234) b c: 100%\n");
    /* the text goes to the log as it is, its own signs of a format too */
    PRINTS("esp_log info a %s {%s %d %n}\nesp_log info a {}", "I (1234) a: %s %d %n\nI (1234) a: \n");
    PRINTS("puts <[esp_log info a x]>", "I (1234) a: x\n<>\n");
    PRINTS("esp_log info 5 6", "I (1234) 5: 6\n");
}

static void test_levels(void)
{
    PRINTS("esp_log level clock debug\nesp_log debug clock on\nesp_log debug other off\nesp_log verbose clock off", "D (1234) clock: on\n");
    /* the level of a tag stays for another interpreter, as the log is one */
    PRINTS("esp_log debug clock still", "D (1234) clock: still\n");
    PRINTS("esp_log level clock none\nesp_log error clock off\nesp_log error other on", "E (1234) other: on\n");
    PRINTS("esp_log level * warn\nesp_log info other off\nesp_log warn clock on\nesp_log info clock off", "W (1234) clock: on\n");
    PRINTS("esp_log level * info", "");
#ifdef TEST_CHIP
    /* above the most the build keeps */
    PRINTS("esp_log level clock verbose\nesp_log verbose clock off\nesp_log debug clock on\nesp_log level * info", "D (1234) clock: on\n");
#else
    PRINTS("esp_log level clock verbose\nesp_log verbose clock on\nesp_log level * info", "V (1234) clock: on\n");
#endif
}

/* a text is made only when it goes out, so its format is not even read; the words are, as those of any command */
static void test_made(void)
{
    PRINTS("esp_log debug a %d", "");
    FAILS("esp_log info a %d", "", "not enough arguments for all format specifiers");
    FAILS("esp_log info a %d x", "", "expected integer but got \"x\"");
    PRINTS("puts [catch {esp_log info a %d} m o]\nputs [dict get $o -errorcode]", "1\nTCL FORMAT FIELDVARMISMATCH\n");
    PRINTS("esp_log debug a %s [puts read]", "read\n");
}

static void test_words(void)
{
    PRINTS("esp_log info a {%s%s%s%s%s%s%s} 1 2 3 4 5 6 7", "I (1234) a: 1234567\n");
    PRINTS("esp_log info a {%s%s%s%s%s%s%s%s} 1 2 3 4 5 6 7 8", "I (1234) a: 12345678\n");
    PRINTS("set l {1 2 3 4 5 6 7 8 9 10}\nesp_log info a {%s-%s-%s-%s-%s-%s-%s-%s-%s-%s} {*}$l", "I (1234) a: 1-2-3-4-5-6-7-8-9-10\n");
    FAILS("esp_log info a", "", "wrong # args: should be \"esp_log info tag format ?arg ...?\"");
    FAILS("esp_log level a loud", "", "bad level \"loud\": must be none, error, warn, info, debug, or verbose");
    FAILS("esp_log notice a b", "", "unknown or ambiguous subcommand \"notice\": must be debug, error, info, level, verbose, or warn");
}

/*
 * Tags made while the script runs, whose texts go and leave their place to others: each has its own level, and the
 * same tag made again has the one set before.
 */
static void test_tags(void)
{
    PRINTS("for {set i 0} {$i < 12} {incr i} {\n"
           "    if {$i % 3 == 0} {esp_log level made$i debug}\n"
           "    esp_log debug made$i $i\n"
           "}\n"
           "for {set i 0} {$i < 12} {incr i} {esp_log debug made$i again}\n"
           "esp_log level * info",
           "D (1234) made0: 0\nD (1234) made3: 3\nD (1234) made6: 6\nD (1234) made9: 9\n"
           "D (1234) made0: again\nD (1234) made3: again\nD (1234) made6: again\nD (1234) made9: again\n");
}

/* memory that runs out at each place of a line: an error the script may catch, and nothing lost */
static void test_no_memory(void)
{
    int failed = 0, printed = 0;
    for (size_t limit = 1000; limit < 9000; limit += 8) {
        memory.limit                     = limit;
        const dgx_tcl_config_t    config = {.memory = &memory, .stack_cells = 100, .uptime_us = uptime, .output = put_out, .error = put_error};
        const dgxt_compile_opts_t opts   = {.cmds = &cmds};
        const char               *text   = "esp_log info a {%s%s%s%s%s%s%s%s%040d} 1 2 3 4 5 6 7 8 9";
        dgxt_source_t             src    = {"a.tcl", text, (uint32_t)strlen(text)};
        dgxt_compile_error_t      err    = {0};
        uint8_t                  *module = NULL;
        size_t                    size   = 0;
        dgx_tcl_unit_t            unit;
        static dgx_tcl_t          tcl;
        out[0] = error[0] = 0;
        CHECK(dgxt_compile(&cmem, &src, 1, &opts, &module, &size, &err));
        if (dgx_tcl_init(&tcl, &config) == DGX_TCL_OK) {
            if (dgx_tcl_add_commands(&tcl, &dgx_tcl_esp_log_commands, NULL) == DGX_TCL_OK && dgx_tcl_load(&tcl, module, size, &unit) == DGX_TCL_OK &&
                dgx_tcl_start(&tcl, &unit, 0) == DGX_TCL_OK) {
                dgx_tcl_step(&tcl, 0, 1000000);
                CHECK(!out[0] != !error[0]);
                failed += !strcmp(error, "out of memory");
                printed += !strcmp(out, "I (1234) a: 123456780000000000000000000000000000000000000009\n");
            }
            dgx_tcl_deinit(&tcl);
        }
        dgxt_free(&cmem, module, size);
        CHECK(memory.used == 0);
    }
    memory.limit = 0;
    CHECK(failed > 0 && printed > 0);
}

int main(void)
{
    static char          text[4096];
    FILE                *f = fopen("../../src/tcl/log/esp_log.tcmd", "rb");
    const size_t         n = f ? fread(text, 1, sizeof text, f) : 0;
    dgxt_compile_error_t err;
    if (f) fclose(f);
    dgxt_tcmd_init(&cmds, &cmem);
    CHECK(n > 0 && dgxt_tcmd_read(&cmds, "esp_log.tcmd", text, n, &err));
    test_lines();
    test_levels();
    test_made();
    test_words();
    test_tags();
    test_no_memory();
    dgxt_tcmd_free(&cmds);
    CHECK(cmem.used == 0);
    CHECK_DONE();
}

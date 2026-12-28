/*
 * dgx_tclsh.c
 *
 *  The Tcl interpreter of DGX on a computer: it runs a file, or the lines
 *  typed one after another in one interpreter, so a procedure defined by
 *  one line is called by the next and the global variables stay.
 *
 *    dgx_tclsh [-stack cells] [file.tcl]
 *
 *  With a file, its script runs and the program ends; an error that no
 *  script intercepts is printed as file:line: message, then its chain of
 *  calls as Tcl's errorInfo gives it, and the exit code is 1. Without one, each command read from the standard input is compiled
 *  as a small module of its own and runs at once; at a terminal its result
 *  is printed after it, as tclsh does. Input that does not come from a
 *  terminal ends with the exit code 1 when a command of it failed.
 *
 *  A file is compiled as dgx_tclc compiles it. A line is compiled as the
 *  compiler on the chip compiles a command of a console: a command that no
 *  line has defined yet is found when the call runs, and a script or an
 *  expression from a substitution is compiled then, as Tcl does both. A
 *  procedure a line defines again replaces the old one for the procedures
 *  of the lines before it too, as in Tcl. The memory of a line that defines
 *  nothing goes back when it has run.
 *
 *  Of the commands in C of DGX it has esp_log, which prints the lines a
 *  chip would write to its log, with the time since the program began.
 *
 *  Pauses take the time they say, by the clock of the computer, which
 *  uptime reads too. A file ends when no script is ready and none waits
 *  for a time. The scripts of after that a line starts run while the
 *  prompt waits for the next line, on time: what they print begins on a
 *  line of its own, and the prompt comes again under it. A line typed but
 *  not ended yet stays in the terminal and is taken with the rest of it,
 *  though it is no longer shown (Ctrl-R shows it again in a terminal of
 *  Linux or macOS). At the end of the input the scripts still waiting for
 *  a time run as at the end of a file, and then the program ends. On
 *  Windows, where the standard input cannot be waited on with poll(), the
 *  scripts run only while a line runs: those due while the prompt waits
 *  run when the next line comes.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifndef _WIN32
#include <errno.h>
#include <poll.h>
#endif

#include "dgx_tcl_priv.h"
#include "esp_log_tcl.h"

/* bounded, so that a script that grows without end ends with "out of memory" */
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(256u << 20);

#if defined(__SANITIZE_ADDRESS__)
/* built with AddressSanitizer, as for the tests: stop at 2 GB however the program is run */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "hard_rss_limit_mb=2048";
}
#endif
static dgx_tcl_t        tcl;
static uint32_t         stack_cells = 10000;
static bool             failed;
/* the prompt shown and waiting for a line, and the one to show again when a script has printed under it */
static const char      *prompt_shown, *prompt_again;

/* the modules made, which must stay in place while the interpreter lives */
typedef struct module
{
    struct module *next;
    uint8_t       *bytes;
    size_t         size;
} module_t;

static module_t *modules;

/* what a script prints while the prompt waits begins on a line of its own, and the prompt comes again under it */
static void leave_prompt(void)
{
    if (!prompt_shown) return;
    putchar('\n');
    prompt_again = prompt_shown;
    prompt_shown = NULL;
}

static void put_stdout(void *arg, const char *text, size_t len)
{
    (void)arg;
    leave_prompt();
    fwrite(text, 1, len, stdout);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    size_t n = strlen(message);
    (void)arg;
    leave_prompt();
    fflush(stdout);
    if (*file) fprintf(stderr, "%s:%d: %s\n", file, line, message);
    else fprintf(stderr, "%s\n", message);
    /* the chain, after the message when it begins with it */
    if (!strncmp(info, message, n) && info[n] == '\n') fprintf(stderr, "%s\n", info + n + 1);
    else if (strcmp(info, message)) fprintf(stderr, "%s\n", info);
    failed = true;
}

/* the time since the program began by the clock of the computer, for uptime, for the pauses of scripts and for the log */
static int64_t host_uptime(void)
{
    static int64_t  start;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const int64_t now = (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
    if (!start) start = now;
    return now - start;
}

/*
 * Runs the scripts until the context until has ended, or, without one,
 * until no script is ready and none waits for a time, sleeping while all
 * of them wait.
 */
static void drive(const dgxt_ctx_t *until)
{
    for (;;) {
        int32_t wait = dgx_tcl_step(&tcl, (uint32_t)(host_uptime() / 1000), 1u << 20);
        if (wait < 0 || (until && until->state == DGXT_CTX_DONE)) return;
        if (wait > 0) {
            struct timespec ts = {wait / 1000, (long)(wait % 1000) * 1000000L};
            nanosleep(&ts, NULL);
        }
    }
}

/* compiles a file as a module, as dgx_tclc does, and loads it; false with the error in err, or printed when it is not of compiling */
static bool load(const char *name, const char *text, size_t len, dgx_tcl_unit_t *unit, dgxt_compile_error_t *err)
{
    dgxt_source_t             src  = {name, text, (uint32_t)len};
    const dgxt_compile_opts_t opts = {.source = true, .csets = &dgx_tcl_esp_log_commands, .ncsets = 1};
    module_t                 *m    = calloc(1, sizeof *m);
    if (!m) return false;
    if (!dgxt_compile(&memory, &src, 1, &opts, &m->bytes, &m->size, err)) {
        free(m);
        return false;
    }
    m->next = modules;
    modules = m;
    return dgx_tcl_load(&tcl, m->bytes, m->size, unit) == DGX_TCL_OK;
}

/* the bytes of the standard input read and not yet taken as a line, and whether it has ended */
static char   input[4096];
static size_t input_len;
static bool   input_end;

/*
 * Waits for the standard input, running the scripts meanwhile: each due
 * runs at its time, and the prompt comes again once those that printed
 * under it wait. Windows has no poll() for the standard input: there the
 * read waits alone.
 */
static void wait_input(void)
{
#ifdef _WIN32
    fflush(stdout);
#else
    for (;;) {
        int32_t wait = dgx_tcl_step(&tcl, (uint32_t)(host_uptime() / 1000), 1u << 20);
        if (wait != 0 && prompt_again) {
            fputs(prompt_again, stdout);
            prompt_shown = prompt_again;
            prompt_again = NULL;
        }
        fflush(stdout);
        struct pollfd in = {.fd = 0, .events = POLLIN};
        int           n  = poll(&in, 1, wait < 0 ? -1 : (int)wait);
        /* input, its end or an error, which the read then tells */
        if (n > 0 || (n < 0 && errno != EINTR)) return;
    }
#endif
}

/* a line of the standard input with its newline, or at most size - 1 bytes of one, NUL-terminated; its length, 0 at the end */
static size_t take_line(char *line, size_t size)
{
    for (;;) {
        const char *nl = memchr(input, '\n', input_len);
        size_t      n  = nl ? (size_t)(nl - input) + 1 : (input_end || input_len >= size - 1) ? input_len : 0;
        if (n > size - 1) n = size - 1;
        if (n) {
            memcpy(line, input, n);
            line[n] = 0;
            input_len -= n;
            memmove(input, input + n, input_len);
            return n;
        }
        if (input_end) return 0;
        wait_input();
        ssize_t got = read(0, input + input_len, sizeof input - input_len);
        if (got > 0) input_len += (size_t)got;
#ifndef _WIN32
        else if (got < 0 && errno == EINTR) continue;
#endif
        else input_end = true;
    }
}

static char *read_all(FILE *f, size_t *len)
{
    size_t cap = 4096, n = 0;
    char  *text = malloc(cap);
    while (text) {
        n += fread(text + n, 1, cap - n, f);
        if (n < cap) break;
        char *more = realloc(text, cap * 2);
        if (!more) {
            free(text);
            return NULL;
        }
        text = more;
        cap *= 2;
    }
    *len = n;
    return text;
}

static int run_file(const char *name)
{
    FILE *f = fopen(name, "rb");
    if (!f) {
        perror(name);
        return 1;
    }
    size_t len;
    char  *text = read_all(f, &len);
    fclose(f);
    if (!text) {
        fprintf(stderr, "%s: too large to read\n", name);
        return 1;
    }
    /* the ends of lines as tclsh reads a file: CR LF and a CR alone are LF */
    len = dgxt_text_eol(text, len);
    dgx_tcl_unit_t       unit;
    dgxt_compile_error_t err = {0};
    bool                 ok  = load(name, text, len, &unit, &err);
    if (!ok && err.text[0]) fprintf(stderr, "%s:%u: %s\n", name, (unsigned)err.line, err.text);
    if (ok && dgx_tcl_start(&tcl, &unit, stack_cells) != DGX_TCL_OK) {
        fprintf(stderr, "%s: out of memory\n", name);
        ok = false;
    }
    if (ok) drive(NULL);
    free(text);
    return ok && !failed ? 0 : 1;
}

/* runs the lines of the standard input; false when one of them failed and the input is no terminal */
static bool run_lines(void)
{
    bool   interactive = isatty(0);
    char  *text        = NULL, line[4096];
    size_t len         = 0;
    for (;;) {
        if (interactive) {
            prompt_shown = len ? "> " : "% ";
            fputs(prompt_shown, stdout);
        }
        size_t n     = take_line(line, sizeof line);
        prompt_shown = prompt_again = NULL;
        if (!n) {
            /* the input ends inside a command: its error is told */
            dgxt_compile_error_t err = {0};
            dgxt_module_t       *md  = len ? dgxt_made_compile(&tcl, "stdin", text, len, DGXT_MADE_LINE, &err) : NULL;
            if (len && !md && err.text[0]) {
                fprintf(stderr, "%s\n", err.text);
                failed = true;
            }
            if (md) dgxt_release(&tcl, md);
            break;
        }
        bool part = n == sizeof line - 1 && line[n - 1] != '\n';
        /* the ends of lines as tclsh reads them: CR LF and a CR alone are LF */
        n           = dgxt_text_eol(line, n);
        char  *more = realloc(text, len + n + 1);
        if (!more) break;
        text = more;
        memcpy(text + len, line, n);
        len += n;
        text[len] = 0;
        if (part) continue;
        /* a text not yet whole waits for the next line, whatever error it has: a brace, a bracket or a quote is open, or a backslash ends it */
        if (len <= UINT32_MAX && !dgxt_parse_complete(text, (uint32_t)len, DGXT_COMPILER_DEPTH)) continue;

        dgxt_compile_error_t err = {0};
        dgxt_module_t       *md  = dgxt_made_compile(&tcl, "stdin", text, len, DGXT_MADE_LINE, &err);
        if (!md) {
            if (err.text[0]) fprintf(stderr, "%s\n", err.text);
            failed = true;
            len    = 0;
            continue;
        }
        len           = 0;
        dgxt_ctx_t *x = dgxt_ctx_new(&tcl, md, stack_cells);
        if (!x) {
            fprintf(stderr, "out of memory\n");
            failed = true;
            dgxt_release(&tcl, md);
            continue;
        }
        /* the line is a context of its own, which the interpreter leaves to it when it ends */
        x->kept = true;
        dgxt_ctx_add(&tcl, x);
        drive(x);
        if (x->state != DGXT_CTX_DONE) {
            /* it waits for an event that will not come: the interpreter frees it with the others */
            x->kept = false;
            continue;
        }
        dgxt_text_t t;
        fflush(stdout);
        if (dgxt_text_of(&memory, x->result, &t) != DGXT_OK) t.bytes = "out of memory", t.len = 13;
        if (x->code != DGX_TCL_OK) {
            fprintf(stderr, "%.*s\n", (int)t.len, t.bytes);
            failed = true;
        } else if (interactive && t.len) printf("%.*s\n", (int)t.len, t.bytes);
        /* the module of the line goes with it, unless it defined something that is still defined so */
        dgxt_ctx_free(x);
    }
    if (interactive) putchar('\n');
    free(text);
    /* the scripts of after still waiting for a time run, as at the end of a file */
    drive(NULL);
    return interactive || !failed;
}

int main(int argc, char **argv)
{
    int i = 1;
    if (i + 1 < argc && !strcmp(argv[i], "-stack")) {
        char         *end;
        unsigned long n = strtoul(argv[i + 1], &end, 10);
        if (*end || !*argv[i + 1] || !n || n > DGX_TCL_STACK_MAX) {
            fprintf(stderr, "dgx_tclsh: -stack %s: the stack of a script takes 1 to %u cells\n", argv[i + 1], DGX_TCL_STACK_MAX);
            return 2;
        }
        stack_cells = (uint32_t)n;
        i += 2;
    }
    if (argc > i + 1 || (i < argc && argv[i][0] == '-')) {
        fprintf(stderr, "usage: dgx_tclsh [-stack cells] [file.tcl]\n");
        return 2;
    }
    const dgx_tcl_config_t config = {
        .memory = &memory, .stack_cells = stack_cells, .uptime_us = host_uptime, .output = put_stdout, .error = put_error};
    host_uptime();
    dgx_tcl_init(&tcl, &config);
    dgx_tcl_add_commands(&tcl, &dgx_tcl_esp_log_commands, NULL);
    int status = 0;
    if (i < argc) status = run_file(argv[i]);
    else if (!run_lines()) status = 1;
    dgx_tcl_deinit(&tcl);
    while (modules) {
        module_t *m = modules;
        modules     = m->next;
        dgxt_free(&memory, m->bytes, m->size);
        free(m);
    }
    return status;
}

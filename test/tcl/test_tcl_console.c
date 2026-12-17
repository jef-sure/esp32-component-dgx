/*
 * test_tcl_console.c
 *
 *  The console on the standard input, dgx_tcl_console_step(), as ESP-IDF
 *  builds it, here on a pipe: lines typed while a command runs, with
 *  carriage returns and empty lines among them, Ctrl-C, more text than it
 *  keeps, a tab, a line too long, and an input that cannot be set to read
 *  without waiting, read through select() then, or not at all.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

#include "check.h"
#include "inst_set.h"

int test_fcntl(int fd, int cmd, ...);
int test_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t);

/* the console as ESP-IDF builds it, its calls of fcntl() and select() through the test */
#define DGXT_COMPILER 1
#define ESP_PLATFORM  1
#define fcntl         test_fcntl
#define select        test_select
#include "console.c"
#undef fcntl
#undef select

/* what fcntl() and select() of the standard input do: fail when told to */
static bool fcntl_fails, select_fails;
static int  selects;

int test_fcntl(int fd, int cmd, ...)
{
    va_list ap;
    va_start(ap, cmd);
    int arg = cmd == F_SETFL ? va_arg(ap, int) : 0;
    va_end(ap);
    if (fcntl_fails) {
        errno = EINVAL;
        return -1;
    }
    return cmd == F_SETFL ? fcntl(fd, cmd, arg) : fcntl(fd, cmd);
}

int test_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t)
{
    selects++;
    if (select_fails) {
        errno = ENOSYS;
        return -1;
    }
    return select(n, r, w, e, t);
}

/* the clock of the scripts, which each step moves by 20 ms, as the wait of the loop would */
static uint32_t now;

int32_t dgx_tcl_step_wait(dgx_tcl_t *tcl, uint32_t steps, int32_t max_ms)
{
    int32_t w = dgx_tcl_step(tcl, now, steps);
    now += 20;
    return w;
}

/* what the scripts print, and the errors told */
static char   said[1 << 16];
static size_t nsaid;

static void say(const char *text, size_t len)
{
    if (nsaid + len >= sizeof said) len = sizeof said - 1 - nsaid;
    memcpy(said + nsaid, text, len);
    nsaid += len;
    said[nsaid] = 0;
}

static void put_out(void *arg, const char *text, size_t len)
{
    (void)arg;
    say(text, len);
}

static void put_error(void *arg, const char *message, const char *file, int line, const char *info)
{
    char head[64];
    (void)arg, (void)info;
    snprintf(head, sizeof head, "%s:%d: ", file, line);
    say(head, strlen(head));
    say(message, strlen(message));
    say("\n", 1);
}

/* the standard input, a pipe the test writes to, and the standard output, a file it reads back through a reading of its own */
static int   typing = -1;
static FILE *screen;

static void type(const char *text, size_t len)
{
    CHECK(write(typing, text, len) == (ssize_t)len);
}

static void types(const char *text)
{
    type(text, strlen(text));
}

/* what the console printed since the last look */
static char *shown(void)
{
    static char text[1 << 16];
    fflush(stdout);
    clearerr(screen);
    size_t n = fread(text, 1, sizeof text - 1, screen);
    text[n]  = 0;
    return text;
}

static bool saw(const char *where, const char *text, const char *want)
{
    bool same = !strcmp(text, want);
    if (!same) fprintf(stderr, "    %s: \"%s\", not \"%s\"\n", where, text, want);
    return same;
}

typedef struct
{
    dgx_tcl_memory_t  m;
    dgx_tcl_t         tcl;
    dgx_tcl_console_t con;
} session_t;

/* an interpreter and its console on a fresh pipe, its first prompt out */
static void begin(session_t *s)
{
    int p[2];
    CHECK(pipe(p) == 0);
    CHECK(dup2(p[0], 0) == 0);
    close(p[0]);
    if (typing >= 0) close(typing);
    typing                        = p[1];
    s->m                          = (dgx_tcl_memory_t)DGX_TCL_MEMORY_HEAP(0);
    const dgx_tcl_config_t config = {.memory = &s->m, .stack_cells = 500, .output = put_out, .error = put_error};
    CHECK(dgx_tcl_init(&s->tcl, &config) == DGX_TCL_OK);
    dgx_tcl_console_init(&s->con, &s->tcl, 0);
    nsaid   = 0;
    said[0] = 0;
    now     = 0;
    selects = 0;
    dgx_tcl_console_step(&s->con, 1000, -1);
    CHECK(saw("first prompt", shown(), "% "));
}

static void steps(session_t *s, int n)
{
    for (int i = 0; i < n; i++)
        dgx_tcl_console_step(&s->con, 1000, -1);
}

static void end(session_t *s)
{
    dgx_tcl_console_deinit(&s->con);
    dgx_tcl_deinit(&s->tcl);
    CHECK(s->m.used == 0);
}

/* lines typed while a command runs wait for it, all of them, in their order; a carriage return and empty lines too */
static void test_ahead(void)
{
    session_t s;
    begin(&s);
    types("after 100; puts a\nputs b\r\n\r\nputs c\n\nputs d\n");
    steps(&s, 20);
    CHECK(saw("output", said, "a\nb\nc\nd\n"));
    CHECK(saw("screen", shown(), "after 100; puts a\n% puts b\n% \n% puts c\n% \n% puts d\n% "));
    /* text typed past what the console keeps while a command runs: lost with a message, the lines kept still run */
    types("after 100\n");
    steps(&s, 1);
    types("puts kept\n");
    for (int i = 0; i < 40; i++)
        types("puts lost-lost-lost-lost-lost-lost-lost\n");
    steps(&s, 60);
    CHECK(!strncmp(said + 8, "kept\n", 5));
    char       *t    = shown();
    const char *head = "after 100\n(text typed while the command ran is lost past 1024 bytes)\n% puts kept\n% ";
    CHECK(!strncmp(t, head, strlen(head)));
    if (strncmp(t, head, strlen(head))) fprintf(stderr, "    screen \"%.200s\"\n", t);
    /* the lines that came whole before the buffer was full */
    int whole = 0;
    for (char *at = t; (at = strstr(at, "% puts lost")); at++)
        whole++;
    CHECK(whole == (1024 - 10) / 40);
    /* Ctrl-C acts at once while a command runs, and drops what was typed ahead */
    nsaid = 0;
    types("after 100000\nputs dropped\n\x03puts after\n");
    steps(&s, 5);
    CHECK(saw("output", said, "after\n"));
    CHECK(saw("screen", shown(), "after 100000\n^C\n% puts after\n% "));
    end(&s);
}

/* a tab is a space; a line longer than the console takes is refused, and the command it is a line of */
static void test_line(void)
{
    session_t s;
    begin(&s);
    types("puts\tx\n");
    steps(&s, 3);
    CHECK(saw("output", said, "x\n"));
    CHECK(saw("screen", shown(), "puts x\n% "));
    char long_line[400];
    memset(long_line, 'y', sizeof long_line);
    memcpy(long_line, "puts ", 5);
    types("list {\n");
    type(long_line, sizeof long_line);
    types("\nputs short\n");
    steps(&s, 5);
    CHECK(saw("output", said, "x\nshort\n"));
    char *t = shown();
    CHECK(strstr(t, "\n(line too long: the console takes lines of at most 255 bytes)\n% puts short\n% ") != NULL);
    end(&s);
}

/* an input that cannot be set to read without waiting: select() with no wait first; one that cannot be asked at all is said once */
static void test_input(void)
{
    session_t s;
    fcntl_fails = true;
    begin(&s);
    types("puts sel\n");
    steps(&s, 3);
    CHECK(saw("output", said, "sel\n"));
    CHECK(selects > 0);
    CHECK(saw("screen", shown(), "puts sel\n% "));
    end(&s);
    select_fails = true;
    begin(&s);
    types("puts never\n");
    steps(&s, 3);
    CHECK(saw("output", said, ""));
    CHECK(saw("screen", shown(),
              "(the console cannot read the standard input without waiting for it: its port needs a driver, see dgx_tcl_freertos.h)\n"));
    end(&s);
    fcntl_fails = select_fails = false;
}

/* the paths of instances alive are commands a line that does not make them calls by their names, as Tk has them at its prompt */
static void test_instances(void)
{
    session_t    s;
    inst_state_t inst;
    begin(&s);
    CHECK(inst_add(&s.tcl, &inst) == DGX_TCL_OK);
    types("label .status -text idle\n");
    types(".status configure -text busy\n");
    types("puts [.status cget -text]\n");
    types(".stauts configure -text x\n");
    types("destroy .status\n");
    types(".status cget -text\n");
    steps(&s, 12);
    CHECK(saw("output", said, ".status\nbusy\nconsole:1: invalid command name \".stauts\"\nconsole:1: invalid command name \".status\"\n"));
    end(&s);
    inst_release(&inst);
    CHECK(inst.made == 1 && inst.freed == 1);
}

int main(void)
{
    /* a read that would wait for ever ends the test */
    alarm(60);
    char path[] = "/tmp/dgx_tcl_console_XXXXXX";
    int  fd     = mkstemp(path);
    int  saved  = dup(1);
    CHECK(fd >= 0 && saved >= 0);
    screen = fopen(path, "r");
    unlink(path);
    CHECK(screen && dup2(fd, 1) == 1);
    close(fd);
    test_ahead();
    test_line();
    test_input();
    test_instances();
    if (typing >= 0) close(typing);
    fflush(stdout);
    dup2(saved, 1);
    fclose(screen);
    CHECK_DONE();
}

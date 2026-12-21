/*
 * console.c
 *
 *  A console of the Tcl interpreter: commands that come as lines of text,
 *  each compiled by the compiler on the chip and run as a script of its
 *  own, one after another, the result or the error of each told to the
 *  program. The lines come from the program, or, built with ESP-IDF, from
 *  the standard input, which dgx_tcl_console_step() reads: the core of the
 *  console knows nothing of stdio.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* the name of the file of the commands of a console, which errors give with the line */
static const char console_name[] = "console";

void dgx_tcl_console_init(dgx_tcl_console_t *con, dgx_tcl_t *tcl, uint32_t stack_cells)
{
    memset(con, 0, sizeof *con);
    con->tcl         = tcl;
    con->stack_cells = stack_cells ? stack_cells : tcl->config.stack_cells;
    con->next        = tcl->consoles;
    tcl->consoles    = con;
}

/* the lines of a command not yet whole go */
static void drop_text(dgx_tcl_console_t *con)
{
    if (con->text) dgxt_free(con->tcl->config.memory, con->text, con->cap);
    con->text = NULL;
    con->len = con->cap = 0;
}

/* the context of a command goes, out of the list of the interpreter while it has not ended there; its module with it when nothing else holds it */
static void ctx_drop(dgx_tcl_t *tcl, dgxt_ctx_t *x)
{
    for (dgxt_ctx_t **at = &tcl->contexts; *at; at = &(*at)->next)
        if (*at == x) {
            *at = x->next;
            break;
        }
    dgxt_ctx_free(x);
}

/* the script of the command and its module go */
static void end_running(dgx_tcl_console_t *con)
{
    dgxt_ctx_t *x = con->running;
    con->running  = NULL;
    ctx_drop(con->tcl, x);
}

/* the error of a command as the program is told of it: from the console, at line 1 when the script has no place of its own */
static void report(dgx_tcl_t *tcl, dgxt_ctx_t *x)
{
    dgxt_text_t file;
    uint32_t    line;
    if (dgxt_ctx_place(x, &file, &line)) {
        dgxt_ctx_report(tcl, x);
        return;
    }
    dgxt_text_t msg;
    if (dgxt_text_of(tcl->config.memory, x->result, &msg) != DGXT_OK) msg = (dgxt_text_t){.bytes = "out of memory", .len = 13};
    dgxt_tell_error(tcl, msg.bytes, console_name, 1, msg.bytes);
}

dgx_tcl_status_t dgx_tcl_console_line(dgx_tcl_console_t *con, const char *line, size_t len)
{
    dgx_tcl_t  *tcl = con->tcl;
    dgxt_mem_t *m   = tcl->config.memory;
    if (dgxt_refused_running(tcl, "dgx_tcl_console_line()") || con->running) return DGX_TCL_ERROR;
    /* the line and its newline after the lines before it */
    if (con->len + len + 1 > con->cap) {
        /* a length past half of the address space gets no room, as no memory has it */
        size_t cap  = len < SIZE_MAX / 4 - con->len ? (con->len + len + 1) * 2 : 0;
        char  *text = cap ? dgxt_alloc(m, cap) : NULL;
        if (!text) {
            drop_text(con);
            dgxt_tell_error(tcl, "out of memory", console_name, 0, "out of memory");
            return DGX_TCL_ERROR;
        }
        if (con->len) memcpy(text, con->text, con->len);
        if (con->text) dgxt_free(m, con->text, con->cap);
        con->text = text;
        con->cap  = cap;
    }
    if (len) memcpy(con->text + con->len, line, len);
    con->len += len;
    con->text[con->len++] = '\n';

    /* a text not yet whole waits for the next line, whatever error it has: a brace, a bracket or a quote is open, or a backslash ends it */
    if (con->len <= UINT32_MAX && !dgxt_parse_complete(con->text, (uint32_t)con->len, DGXT_COMPILER_DEPTH)) return DGX_TCL_OK;
    dgxt_compile_error_t err;
    dgxt_module_t       *md = dgxt_made_compile(tcl, console_name, con->text, con->len, DGXT_MADE_LINE, &err);
    if (!md) {
        drop_text(con);
        dgxt_tell_error(tcl, err.text, console_name, (int)err.line, err.text);
        return strcmp(err.text, "out of memory") ? DGX_TCL_OK : DGX_TCL_ERROR;
    }
    drop_text(con);
    dgxt_ctx_t *x = dgxt_ctx_new(tcl, md, con->stack_cells);
    if (!x) {
        dgxt_release(tcl, md);
        dgxt_tell_error(tcl, "out of memory", console_name, 0, "out of memory");
        return DGX_TCL_ERROR;
    }
    /* a stack too small for the script to begin has ended it already */
    if (x->state == DGXT_CTX_DONE) {
        report(tcl, x);
        ctx_drop(tcl, x);
        return DGX_TCL_OK;
    }
    /* the script of the command is the console's own: the interpreter takes it out of its list when it ends */
    x->kept      = true;
    con->running = x;
    dgxt_ctx_add(tcl, x);
    return DGX_TCL_OK;
}

dgx_tcl_console_state_t dgx_tcl_console_poll(dgx_tcl_console_t *con)
{
    dgxt_ctx_t *x = con->running;
    if (!x) return con->len ? DGX_TCL_CONSOLE_MORE : DGX_TCL_CONSOLE_READY;
    if (x->state != DGXT_CTX_DONE) return DGX_TCL_CONSOLE_BUSY;
    if (x->code != DGX_TCL_OK) report(con->tcl, x);
    else {
        dgxt_text_t t;
        if (dgxt_text_of(con->tcl->config.memory, x->result, &t) != DGXT_OK)
            dgxt_tell_error(con->tcl, "out of memory", console_name, 0, "out of memory");
        else if (t.len) dgxt_output(x, t.bytes, t.len, true);
    }
    end_running(con);
    return DGX_TCL_CONSOLE_READY;
}

void dgx_tcl_console_cancel(dgx_tcl_console_t *con)
{
    if (!con->tcl || dgxt_refused_running(con->tcl, "dgx_tcl_console_cancel()")) return;
    drop_text(con);
    if (con->running) end_running(con);
}

void dgx_tcl_console_deinit(dgx_tcl_console_t *con)
{
    dgx_tcl_t *tcl = con->tcl;
    if (!tcl || dgxt_refused_running(tcl, "dgx_tcl_console_deinit()")) return;
    drop_text(con);
    if (con->running) end_running(con);
    for (dgx_tcl_console_t **at = &tcl->consoles; *at; at = &(*at)->next)
        if (*at == con) {
            *at = con->next;
            break;
        }
    con->tcl = NULL;
}

/* ---- The console on the standard input, with ESP-IDF -------------------- */

#ifdef ESP_PLATFORM
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/select.h>
#include <unistd.h>

#include "dgx_tcl_freertos.h"

/* what the reading of a console has done, in its member input */
#define IN_STARTED 1u  /* the standard input is set up, and the first prompt is out */
#define IN_CR      2u  /* the last byte was a carriage return: a line feed right after it ends no other line */
#define IN_LONG    4u  /* the line being typed is longer than its buffer: it is refused when it ends */
#define IN_SELECT  8u  /* the standard input cannot be set to read without waiting: select() with no wait comes before each read */
#define IN_LOST    16u /* text typed while a command ran was lost, past the buffer: said when the command ends */
#define IN_DEAD    32u /* the standard input cannot be read without waiting: said once, and it is read no more */

static void put(const char *text)
{
    fwrite(text, 1, strlen(text), stdout);
}

static void prompt(dgx_tcl_console_state_t state)
{
    put(state == DGX_TCL_CONSOLE_MORE ? "> " : "% ");
}

/* the line typed goes to the console: the command it ends starts, or a prompt asks for its next line */
static void give(dgx_tcl_console_t *con)
{
    if (con->input & IN_LONG) {
        /* a line cut short runs nowhere, nor does the command it is a line of */
        con->input &= (uint8_t)~IN_LONG;
        con->at = 0;
        drop_text(con);
        printf("(line too long: the console takes lines of at most %d bytes)\n", DGX_TCL_CONSOLE_LINE - 1);
        prompt(DGX_TCL_CONSOLE_READY);
        return;
    }
    dgx_tcl_console_line(con, con->line, con->at);
    con->at                       = 0;
    dgx_tcl_console_state_t state = dgx_tcl_console_poll(con);
    if (state != DGX_TCL_CONSOLE_BUSY) prompt(state);
}

/* Ctrl-C: the command that runs goes, or the lines of one not yet whole, with what is typed and what waits to be taken */
static void interrupt(dgx_tcl_console_t *con)
{
    put("^C\n");
    con->at     = 0;
    con->nahead = 0;
    con->input &= (uint8_t)~(IN_LONG | IN_LOST);
    dgx_tcl_console_cancel(con);
    prompt(DGX_TCL_CONSOLE_READY);
}

/* a byte typed while no command runs: kept and echoed, the end of a line, a character rubbed out, or Ctrl-C */
static void typed(dgx_tcl_console_t *con, char ch)
{
    bool cr = con->input & IN_CR;
    con->input &= (uint8_t)~IN_CR;
    if (ch == '\n' && cr) return;
    if (ch == '\r' || ch == '\n') {
        if (ch == '\r') con->input |= IN_CR;
        put("\n");
        give(con);
        return;
    }
    if (ch == 3) {
        interrupt(con);
        return;
    }
    if (ch == 8 || ch == 127) {
        /* a whole character of UTF-8 */
        if (!con->at) return;
        while (con->at > 1 && ((uint8_t)con->line[con->at - 1] & 0xc0) == 0x80)
            con->at--;
        con->at--;
        put("\b \b");
        return;
    }
    if (ch == '\t') ch = ' ';
    if ((uint8_t)ch < 32) return;
    if (con->at + 1u >= sizeof con->line) {
        con->input |= IN_LONG;
        return;
    }
    con->line[con->at++] = ch;
    fwrite(&ch, 1, 1, stdout);
}

/* the text typed while a command ran, taken as long as no command runs */
static void take_ahead(dgx_tcl_console_t *con)
{
    uint16_t i = 0;
    while (i < con->nahead && !con->running)
        typed(con, con->ahead[i++]);
    memmove(con->ahead, con->ahead + i, con->nahead - i);
    con->nahead = (uint16_t)(con->nahead - i);
}

/*
 * Bytes that came: Ctrl-C acts at once; the others are typed when no
 * command runs, else kept for when it ends. Past the buffer they are lost,
 * the line they began with them, until the command ends, which says so.
 */
static void got(dgx_tcl_console_t *con, const char *bytes, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char ch = bytes[i];
        if (!con->running && !con->nahead) typed(con, ch);
        else if (ch == 3) interrupt(con);
        else if (con->input & IN_LOST) continue;
        else if (con->nahead < sizeof con->ahead) con->ahead[con->nahead++] = ch;
        else {
            while (con->nahead && con->ahead[con->nahead - 1] != '\n' && con->ahead[con->nahead - 1] != '\r')
                con->nahead--;
            con->input |= IN_LOST;
        }
    }
}

/* the standard input reads without waiting, set so by fcntl(); else select() with no wait says whether a byte has come */
static void start_input(dgx_tcl_console_t *con, int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) con->input |= IN_SELECT;
    con->input |= IN_STARTED;
}

/* the standard input cannot be read without waiting: said once, and it is read no more, so that the scripts go on */
static void dead(dgx_tcl_console_t *con)
{
    con->input |= IN_DEAD;
    put("(the console cannot read the standard input without waiting for it: its port needs a driver, see dgx_tcl_freertos.h)\n");
}

/* what has come on the standard input, read without waiting for more */
static void read_input(dgx_tcl_console_t *con, int fd)
{
    char buf[32];
    while (!(con->input & IN_DEAD)) {
        if (con->input & IN_SELECT) {
            fd_set         set;
            struct timeval none = {0, 0};
            FD_ZERO(&set);
            FD_SET(fd, &set);
            int r = select(fd + 1, &set, NULL, NULL, &none);
            if (r < 0) dead(con);
            if (r <= 0) return;
        }
        /* a read that may wait reads a byte select() said has come */
        ssize_t n = read(fd, buf, con->input & IN_SELECT ? 1 : sizeof buf);
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) dead(con);
        if (n <= 0) return;
        got(con, buf, (size_t)n);
    }
}

int32_t dgx_tcl_console_step(dgx_tcl_console_t *con, uint32_t steps, int32_t max_ms)
{
    int  fd    = fileno(stdin);
    bool first = !(con->input & IN_STARTED);
    /* nothing is read before the first prompt */
    if (first) start_input(con, fd);
    else read_input(con, fd);
    fflush(stdout);
    /* what is typed is read every 20 ms at least */
    int32_t wait = dgx_tcl_step_wait(con->tcl, steps, max_ms < 0 || max_ms > 20 ? 20 : max_ms);
    if (first) {
        /* the first prompt after what the scripts started before printed at their first step */
        prompt(dgx_tcl_console_poll(con));
    } else if (con->running) {
        dgx_tcl_console_state_t state = dgx_tcl_console_poll(con);
        if (state != DGX_TCL_CONSOLE_BUSY) {
            if (con->input & IN_LOST) printf("(text typed while the command ran is lost past %d bytes)\n", DGX_TCL_CONSOLE_AHEAD);
            con->input &= (uint8_t)~IN_LOST;
            prompt(state);
            take_ahead(con);
        }
    }
    fflush(stdout);
    return wait;
}

#endif

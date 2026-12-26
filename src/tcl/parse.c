/*
 * parse.c
 *
 *  Parsing of Tcl scripts by the rules of Tcl 8.6: commands, words and the
 *  parts of words, all as offsets into the source, in memory the caller
 *  gives; and the texts of parse errors, which are those of Tcl.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* white space between words; a newline ends a command instead */
static bool is_space(int c)
{
    return c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\r';
}

static bool is_name_char(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

void dgxt_parse_init(dgxt_parse_t *p, const char *src, uint32_t len)
{
    memset(p, 0, sizeof *p);
    p->src       = src;
    p->len       = len;
    p->depth_max = DGXT_PARSE_DEPTH;
}

/* starts a parse: no error yet, and a range that lies inside the source */
static void begin(dgxt_parse_t *p, uint32_t *pos, uint32_t *end)
{
    p->err   = DGXT_PERR_NONE;
    p->pend  = DGXT_PERR_NONE;
    p->ctx   = false;
    p->quiet = 0;
    if (*end > p->len) *end = p->len;
    if (*pos > *end) *pos = *end;
}

static dgxt_parse_status_t status(const dgxt_parse_t *p)
{
    if (p->err == DGXT_PERR_NONE) return DGXT_PARSE_OK;
    return p->err == DGXT_PERR_FULL ? DGXT_PARSE_FULL : DGXT_PARSE_ERROR;
}

bool dgxt_parse_fail(dgxt_parse_t *p, dgxt_perr_t err, uint32_t pos, uint32_t len)
{
    p->err     = err;
    p->err_pos = pos;
    p->err_len = len;
    p->ctx     = false;
    return false;
}

/*
 * While a [script] is scanned for its closing bracket, quiet is above zero
 * and nothing is stored: the script is parsed again when it is compiled.
 */
static bool add_part(dgxt_parse_t *p, dgxt_part_kind_t kind, uint32_t start, uint32_t len, uint32_t *index)
{
    if (index) *index = DGXT_PARSE_NONE;
    if (p->quiet) return true;
    if (p->nparts >= p->parts_cap) return dgxt_parse_fail(p, DGXT_PERR_FULL, start, 0);
    dgxt_part_t *t = &p->parts[p->nparts];
    t->start       = start;
    t->len         = len;
    t->count       = 0;
    t->kind        = (uint8_t)kind;
    if (index) *index = p->nparts;
    p->nparts++;
    return true;
}

static bool add_text(dgxt_parse_t *p, uint32_t from, uint32_t to)
{
    return to == from || add_part(p, DGXT_PART_TEXT, from, to - from, NULL);
}

static bool add_word(dgxt_parse_t *p, dgxt_word_kind_t kind, bool expand, uint32_t start, uint32_t len, uint32_t part, uint32_t *index)
{
    if (index) *index = DGXT_PARSE_NONE;
    if (p->quiet) return true;
    if (p->nwords >= p->words_cap) return dgxt_parse_fail(p, DGXT_PERR_FULL, start, 0);
    dgxt_word_t *w = &p->words[p->nwords];
    w->start       = start;
    w->len         = len;
    w->part        = part;
    w->nparts      = p->nparts - part;
    w->kind        = (uint8_t)kind;
    w->expand      = expand;
    if (index) *index = p->nwords;
    p->nwords++;
    return true;
}

/* where the plain name of $name that begins at pos ends: ASCII letters, digits, _ and runs of two or more colons */
static uint32_t name_end(const dgxt_parse_t *p, uint32_t pos, uint32_t end)
{
    const char *s = p->src;
    while (pos < end) {
        if (is_name_char((unsigned char)s[pos])) pos++;
        else if (s[pos] == ':' && pos + 1 < end && s[pos + 1] == ':') {
            for (pos += 2; pos < end && s[pos] == ':'; pos++)
                ;
        } else break;
    }
    return pos;
}

bool dgxt_parse_var_begins(const dgxt_parse_t *p, uint32_t pos, uint32_t end)
{
    uint32_t r = pos + 1;
    if (r >= end) return false;
    if (p->src[r] == '{') return true;
    uint32_t n = name_end(p, r, end);
    return n > r || (n < end && p->src[n] == '(');
}

static bool parse_script_in_brackets(dgxt_parse_t *p, uint32_t *at, uint32_t end, uint32_t depth);
static bool parse_braces(dgxt_parse_t *p, uint32_t *at, uint32_t end);
static bool parse_quoted(dgxt_parse_t *p, uint32_t *at, uint32_t end, uint32_t depth);
static bool parse_var(dgxt_parse_t *p, uint32_t *at, uint32_t end, uint32_t depth);

/* where a run of text and substitutions stops */
typedef enum
{
    RUN_BARE,  /* at white space or the end of a command: a bare word */
    RUN_QUOTE, /* at a double quote */
    RUN_INDEX, /* at a closing parenthesis: the index of $name(index) */
} run_t;

/*
 * Reads text, backslash sequences, $ and [ substitutions from *at up to
 * where the run stops, or to end. In a bare word a backslash-newline is
 * white space and ends the word; in a word of a [script], so does ].
 */
static bool parse_run(dgxt_parse_t *p, uint32_t *at, uint32_t end, run_t run, bool in_brackets, uint32_t depth)
{
    const char *s    = p->src;
    uint32_t    pos  = *at;
    uint32_t    text = pos;
    while (pos < end) {
        char c = s[pos];
        if (run == RUN_BARE) {
            if (is_space((unsigned char)c) || c == '\n' || c == ';' || (in_brackets && c == ']')) break;
        } else if (c == (run == RUN_QUOTE ? '"' : ')')) break;
        if (c == '\\') {
            if (run == RUN_BARE && pos + 1 < end && s[pos + 1] == '\n') break;
            char   out[DGXT_UTF8_MAX];
            size_t used;
            dgxt_backslash(s + pos, end - pos, out, &used);
            if (!add_text(p, text, pos) || !add_part(p, DGXT_PART_BS, pos, (uint32_t)used, NULL)) return false;
            pos += (uint32_t)used;
            text = pos;
        } else if (c == '$' && dgxt_parse_var_begins(p, pos, end)) {
            if (!add_text(p, text, pos) || !parse_var(p, &pos, end, depth)) return false;
            text = pos;
        } else if (c == '[') {
            if (!add_text(p, text, pos) || !parse_script_in_brackets(p, &pos, end, depth)) return false;
            text = pos;
        } else pos++;
    }
    if (!add_text(p, text, pos)) return false;
    *at = pos;
    return true;
}

/*
 * $(expression) at *at: the ) that closes it is found by counting the
 * parentheses outside quotes, braces, [scripts] and names, storing
 * nothing; the part holds the range between them, parsed as an expression
 * when it is compiled.
 */
static bool parse_dollar_expr(dgxt_parse_t *p, uint32_t *at, uint32_t end, uint32_t depth)
{
    const char *s      = p->src;
    uint32_t    dollar = *at, from = dollar + 2, pos = from, level = 1;
    if (depth >= p->depth_max) return dgxt_parse_fail(p, DGXT_PERR_DEEP, dollar, 0);
    bool ok = true;
    p->quiet++;
    while (ok && pos < end) {
        char c = s[pos];
        if (c == ')' && !--level) break;
        if (c == '[') ok = parse_script_in_brackets(p, &pos, end, depth + 1);
        else if (c == '"') ok = parse_quoted(p, &pos, end, depth + 1);
        else if (c == '{') ok = parse_braces(p, &pos, end);
        else if (c == '$' && dgxt_parse_var_begins(p, pos, end)) ok = parse_var(p, &pos, end, depth + 1);
        else {
            level += c == '(';
            pos++;
        }
    }
    p->quiet--;
    if (!ok) return false;
    if (pos >= end) return dgxt_parse_fail(p, DGXT_PERR_PAREN, dollar, 2);
    *at = pos + 1;
    return add_part(p, DGXT_PART_EXPR, from, pos - from, NULL);
}

/* $name, ${name}, $name(index) or $(expression) at *at, which dgxt_parse_var_begins() has accepted */
static bool parse_var(dgxt_parse_t *p, uint32_t *at, uint32_t end, uint32_t depth)
{
    const char *s      = p->src;
    uint32_t    dollar = *at, r = dollar + 1;
    if (s[r] == '{') {
        uint32_t q = r + 1;
        while (q < end && s[q] != '}')
            q++;
        if (q >= end) return dgxt_parse_fail(p, DGXT_PERR_VARBRACE, dollar, 2);
        if (!add_part(p, DGXT_PART_VAR, r + 1, q - r - 1, NULL)) return false;
        *at = q + 1;
        return true;
    }
    if (s[r] == '(') return parse_dollar_expr(p, at, end, depth);
    uint32_t n = name_end(p, r, end);
    if (n >= end || s[n] != '(') {
        *at = n;
        return add_part(p, DGXT_PART_VAR, r, n - r, NULL);
    }
    /* an index may hold $name(index) again: each one is a level of nesting */
    if (depth >= p->depth_max) return dgxt_parse_fail(p, DGXT_PERR_DEEP, dollar, 0);
    uint32_t elem;
    if (!add_part(p, DGXT_PART_ELEM, r, n - r, &elem)) return false;
    uint32_t first = p->nparts, q = n + 1;
    if (!parse_run(p, &q, end, RUN_INDEX, false, depth + 1)) return false;
    if (q >= end) return dgxt_parse_fail(p, DGXT_PERR_PAREN, dollar, n + 1 - dollar);
    if (elem != DGXT_PARSE_NONE) p->parts[elem].count = p->nparts - first;
    *at = q + 1;
    return true;
}

/*
 * Whether a braced text left open has a line with a # after white space
 * and an open brace after that: a comment that may hold the brace that
 * spoils the count, which Tcl names in its message.
 */
static bool brace_in_comment(const dgxt_parse_t *p, uint32_t open, uint32_t end)
{
    const char *s    = p->src;
    bool        hash = false;
    for (uint32_t q = open + 1; q < end; q++) {
        char c = s[q], b = s[q - 1];
        if (c == '\n') hash = false;
        else if (c == '#' && (is_space((unsigned char)b) || b == '\n')) hash = true;
        else if (c == '{' && hash) return true;
    }
    return false;
}

/* {...} at *at: nested braces counted, a backslash keeps the next character from counting */
static bool parse_braces(dgxt_parse_t *p, uint32_t *at, uint32_t end)
{
    const char *s    = p->src;
    uint32_t    open = *at, pos = open + 1, text = pos, level = 1;
    while (pos < end) {
        char c = s[pos];
        if (c == '\\') {
            if (pos + 1 < end && s[pos + 1] == '\n') { /* a backslash-newline is a space even in braces */
                char   out[DGXT_UTF8_MAX];
                size_t used;
                dgxt_backslash(s + pos, end - pos, out, &used);
                if (!add_text(p, text, pos) || !add_part(p, DGXT_PART_BS, pos, (uint32_t)used, NULL)) return false;
                pos += (uint32_t)used;
                text = pos;
            } else pos += pos + 1 < end ? 2 : 1;
            continue;
        }
        if (c == '{') level++;
        else if (c == '}' && --level == 0) {
            if (!add_text(p, text, pos)) return false;
            *at = pos + 1;
            return true;
        }
        pos++;
    }
    return dgxt_parse_fail(p, brace_in_comment(p, open, end) ? DGXT_PERR_BRACE_COMMENT : DGXT_PERR_BRACE, open, 1);
}

static bool parse_quoted(dgxt_parse_t *p, uint32_t *at, uint32_t end, uint32_t depth)
{
    uint32_t open = *at, pos = open + 1;
    if (!parse_run(p, &pos, end, RUN_QUOTE, false, depth)) return false;
    if (pos >= end) return dgxt_parse_fail(p, DGXT_PERR_QUOTE, open, 1);
    *at = pos + 1;
    return true;
}

/* whether a word ends at pos: white space, a backslash-newline, the end of a command or of the range */
static bool word_ends(const dgxt_parse_t *p, uint32_t pos, uint32_t end, bool in_brackets)
{
    if (pos >= end) return true;
    char c = p->src[pos];
    return is_space((unsigned char)c) || c == '\n' || c == ';' || (c == '\\' && pos + 1 < end && p->src[pos + 1] == '\n') ||
           (in_brackets && c == ']');
}

static bool parse_word(dgxt_parse_t *p, uint32_t *at, uint32_t end, bool in_brackets, uint32_t depth)
{
    const char *s      = p->src;
    uint32_t    pos    = *at;
    bool        expand = false;
    if (s[pos] == '{' && pos + 3 < end && s[pos + 1] == '*' && s[pos + 2] == '}' && !word_ends(p, pos + 3, end, in_brackets)) {
        expand = true;
        pos += 3;
    }
    uint32_t         start = pos, first = p->nparts;
    dgxt_word_kind_t kind;
    bool             ok;
    if (s[pos] == '{') {
        kind = DGXT_WORD_BRACE;
        ok   = parse_braces(p, &pos, end);
    } else if (s[pos] == '"') {
        kind = DGXT_WORD_QUOTE;
        ok   = parse_quoted(p, &pos, end, depth);
    } else {
        kind = DGXT_WORD_BARE;
        ok   = parse_run(p, &pos, end, RUN_BARE, in_brackets, depth);
    }
    if (!ok) return false;
    if (kind != DGXT_WORD_BARE && !word_ends(p, pos, end, in_brackets))
        return dgxt_parse_fail(p, kind == DGXT_WORD_BRACE ? DGXT_PERR_EXTRA_BRACE : DGXT_PERR_EXTRA_QUOTE, pos, 1);
    *at = pos;
    return add_word(p, kind, expand, start, pos - start, first, NULL);
}

/* a comment from the # at pos to the end of its line; a backslash-newline goes on with it */
static uint32_t skip_comment(const dgxt_parse_t *p, uint32_t pos, uint32_t end)
{
    while (pos < end) {
        char c = p->src[pos];
        if (c == '\\') {
            pos += pos + 1 < end ? 2 : 1;
            continue;
        }
        pos++;
        if (c == '\n') break;
    }
    return pos;
}

/* how a command ends */
typedef enum
{
    STOP_END,     /* at the end of the range */
    STOP_SEP,     /* at ; or a newline */
    STOP_BRACKET, /* at the ] of a [script] */
} stop_t;

static bool parse_cmd(dgxt_parse_t *p, uint32_t pos, uint32_t end, bool in_brackets, uint32_t depth, dgxt_cmd_t *cmd, stop_t *stop)
{
    const char *s = p->src;
    cmd->word     = p->nwords;
    cmd->nwords   = 0;
    for (;;) { /* white space, empty commands and comments before the first word */
        if (pos >= end) {
            cmd->start = cmd->end = cmd->next = end;
            *stop                             = STOP_END;
            return true;
        }
        char c = s[pos];
        if (is_space((unsigned char)c) || c == '\n' || c == ';') pos++;
        else if (c == '\\' && pos + 1 < end && s[pos + 1] == '\n') pos += 2;
        else if (c == '#') pos = skip_comment(p, pos, end);
        else if (in_brackets && c == ']') {
            cmd->start = cmd->end = cmd->next = pos;
            *stop                             = STOP_BRACKET;
            return true;
        } else break;
    }
    cmd->start = pos;
    for (;;) {
        if (!parse_word(p, &pos, end, in_brackets, depth)) return false;
        cmd->nwords++;
        cmd->end = pos;
        while (pos < end && (is_space((unsigned char)s[pos]) || (s[pos] == '\\' && pos + 1 < end && s[pos + 1] == '\n')))
            pos += s[pos] == '\\' ? 2 : 1;
        if (pos >= end) {
            cmd->next = end;
            *stop     = STOP_END;
            return true;
        }
        if (s[pos] == '\n' || s[pos] == ';') {
            cmd->next = pos + 1;
            *stop     = STOP_SEP;
            return true;
        }
        if (in_brackets && s[pos] == ']') {
            cmd->next = pos;
            *stop     = STOP_BRACKET;
            return true;
        }
    }
}

/*
 * [script] at *at: the script is parsed command by command, storing
 * nothing, to find the ] that closes it, since a ] in braces, quotes or an
 * index does not; the part holds the range between the brackets.
 */
static bool parse_script_in_brackets(dgxt_parse_t *p, uint32_t *at, uint32_t end, uint32_t depth)
{
    uint32_t open = *at, pos = open + 1;
    if (depth >= p->depth_max) return dgxt_parse_fail(p, DGXT_PERR_DEEP, open, 0);
    bool ok = true;
    p->quiet++;
    for (;;) {
        dgxt_cmd_t cmd;
        stop_t     stop;
        if (!parse_cmd(p, pos, end, true, depth + 1, &cmd, &stop)) {
            ok = false;
            break;
        }
        pos = cmd.next;
        if (stop == STOP_BRACKET) break;
        if (stop == STOP_END) {
            ok = dgxt_parse_fail(p, DGXT_PERR_BRACKET, open, 1);
            break;
        }
    }
    p->quiet--;
    if (!ok) return false;
    *at = pos + 1;
    return add_part(p, DGXT_PART_CMD, open + 1, pos - open - 1, NULL);
}

dgxt_parse_status_t dgxt_parse_command(dgxt_parse_t *p, uint32_t pos, uint32_t end, uint32_t depth, dgxt_cmd_t *cmd)
{
    uint32_t nwords = p->nwords, nparts = p->nparts;
    stop_t   stop;
    begin(p, &pos, &end);
    if (depth > p->depth_max) dgxt_parse_fail(p, DGXT_PERR_DEEP, pos, 0);
    else if (parse_cmd(p, pos, end, false, depth, cmd, &stop)) return DGXT_PARSE_OK;
    p->nwords  = nwords;
    p->nparts  = nparts;
    cmd->start = cmd->end = cmd->next = pos;
    cmd->word                         = nwords;
    cmd->nwords                       = 0;
    return status(p);
}

bool dgxt_parse_complete(const char *src, uint32_t len, uint32_t depth_max)
{
    dgxt_parse_t p;
    dgxt_parse_init(&p, src, len);
    p.depth_max = depth_max;
    /* the commands one by one, storing nothing, as a [script] is scanned */
    p.quiet = 1;
    for (uint32_t pos = 0;;) {
        dgxt_cmd_t cmd;
        stop_t     stop;
        if (!parse_cmd(&p, pos, len, false, 0, &cmd, &stop))
            return p.err != DGXT_PERR_BRACE && p.err != DGXT_PERR_BRACE_COMMENT && p.err != DGXT_PERR_BRACKET && p.err != DGXT_PERR_QUOTE &&
                   p.err != DGXT_PERR_PAREN && p.err != DGXT_PERR_VARBRACE;
        if (stop == STOP_END) break;
        pos = cmd.next;
    }
    /* a backslash before the last newline that no backslash escapes goes on with the next line */
    uint32_t n = 0;
    if (len && src[len - 1] == '\n')
        while (n + 1 < len && src[len - 2 - n] == '\\')
            n++;
    return n % 2 == 0;
}

bool dgxt_parse_operand(dgxt_parse_t *p, uint32_t *pos, uint32_t end, uint32_t depth, uint32_t *word)
{
    uint32_t         start = *pos, first = p->nparts;
    dgxt_word_kind_t kind = DGXT_WORD_BARE;
    bool             ok;
    switch (p->src[start]) {
    case '{':
        kind = DGXT_WORD_BRACE;
        ok   = parse_braces(p, pos, end);
        break;
    case '"':
        kind = DGXT_WORD_QUOTE;
        ok   = parse_quoted(p, pos, end, depth);
        break;
    case '[':
        ok = parse_script_in_brackets(p, pos, end, depth);
        break;
    default:
        ok = parse_var(p, pos, end, depth);
        break;
    }
    return ok && add_word(p, kind, false, start, *pos - start, first, word);
}

bool dgxt_parse_literal(dgxt_parse_t *p, uint32_t start, uint32_t len, uint32_t *word)
{
    uint32_t first = p->nparts;
    return add_part(p, DGXT_PART_TEXT, start, len, NULL) && add_word(p, DGXT_WORD_BARE, false, start, len, first, word);
}

size_t dgxt_parse_text(const dgxt_parse_t *p, uint32_t part, uint32_t count, char *out, size_t cap)
{
    size_t n = 0;
    for (uint32_t i = part; i < part + count; i++) {
        const dgxt_part_t *t = &p->parts[i];
        const char        *bytes;
        size_t             len;
        char               bs[DGXT_UTF8_MAX];
        if (t->kind == DGXT_PART_TEXT) {
            bytes = p->src + t->start;
            len   = t->len;
        } else if (t->kind == DGXT_PART_BS) {
            size_t used;
            len   = dgxt_backslash(p->src + t->start, t->len, bs, &used);
            bytes = bs;
        } else return DGXT_PARSE_SUBST;
        for (size_t k = 0; k < len; k++, n++)
            if (n < cap) out[n] = bytes[k];
    }
    return n;
}

uint32_t dgxt_parse_newlines(const dgxt_parse_t *p, uint32_t from, uint32_t to)
{
    if (to > p->len) to = p->len;
    uint32_t lines = 0;
    for (uint32_t i = from; i < to; i++)
        lines += p->src[i] == '\n';
    return lines;
}

uint32_t dgxt_parse_line(const dgxt_parse_t *p, uint32_t offset)
{
    return 1 + dgxt_parse_newlines(p, 0, offset);
}

/* ---- Texts of errors --------------------------------------------------- */

typedef struct
{
    char  *out;
    size_t size;
    size_t n; /* the whole length, past size as well */
} sink_t;

static void put(sink_t *k, const char *text, size_t len)
{
    for (size_t i = 0; i < len; i++, k->n++)
        if (k->n + 1 < k->size) k->out[k->n] = text[i];
}

static void put_str(sink_t *k, const char *text)
{
    put(k, text, strlen(text));
}

/* Tcl quotes a piece of 25 bytes or more by its first 22 and "..."; the cut here falls between characters */
#define QUOTE_LIMIT 25
#define QUOTE_KEEP  22

static bool is_continuation(const char *s, uint32_t pos)
{
    return ((unsigned char)s[pos] & 0xc0) == 0x80;
}

/* a piece that begins at from, cut after its first bytes if it is long */
static void put_head(sink_t *k, const char *s, uint32_t from, uint32_t len)
{
    if (len < QUOTE_LIMIT) {
        put(k, s + from, len);
        return;
    }
    uint32_t cut = from + QUOTE_KEEP;
    while (cut > from && is_continuation(s, cut))
        cut--;
    put(k, s + from, cut - from);
    put_str(k, "...");
}

/* a piece that ends at to, cut before its last bytes if it is long */
static void put_tail(sink_t *k, const char *s, uint32_t from, uint32_t to)
{
    if (to - from < QUOTE_LIMIT) {
        put(k, s + from, to - from);
        return;
    }
    uint32_t cut = to - QUOTE_KEEP;
    while (cut < to && is_continuation(s, cut))
        cut++;
    put_str(k, "...");
    put(k, s + cut, to - cut);
}

static const char *const texts[] = {
    [DGXT_PERR_NONE]          = "",
    [DGXT_PERR_FULL]          = "out of memory",
    [DGXT_PERR_DEEP]          = "nesting too deep",
    [DGXT_PERR_BRACE]         = "missing close-brace",
    [DGXT_PERR_BRACE_COMMENT] = "missing close-brace: possible unbalanced brace in comment",
    [DGXT_PERR_BRACKET]       = "missing close-bracket",
    [DGXT_PERR_QUOTE]         = "missing \"",
    [DGXT_PERR_EXTRA_BRACE]   = "extra characters after close-brace",
    [DGXT_PERR_EXTRA_QUOTE]   = "extra characters after close-quote",
    [DGXT_PERR_PAREN]         = "missing )",
    [DGXT_PERR_VARBRACE]      = "missing close-brace for variable name",
    [DGXT_PERR_EMPTY]         = "empty expression",
    [DGXT_PERR_EMPTY_SUB]     = "empty subexpression at _@_",
    [DGXT_PERR_OPERAND]       = "missing operand at _@_",
    [DGXT_PERR_OPERATOR]      = "missing operator at _@_",
    [DGXT_PERR_COLON]         = "missing operator \":\" at _@_",
    [DGXT_PERR_STRAY_COLON]   = "unexpected operator \":\" without preceding \"?\"",
    [DGXT_PERR_ELSE]          = "operator \"??\" follows only an element of a vector, $name(index)",
    [DGXT_PERR_COMMA]         = "unexpected \",\" outside function argument list",
    [DGXT_PERR_OPEN_PAREN]    = "unbalanced open paren",
    [DGXT_PERR_CLOSE_PAREN]   = "unbalanced close paren",
    [DGXT_PERR_ARG]           = "missing function argument at _@_",
    [DGXT_PERR_CHAR]          = "invalid character \"",
    [DGXT_PERR_INCOMPLETE]    = "incomplete operator \"",
    [DGXT_PERR_BAREWORD]      = "invalid bareword \"",
    [DGXT_PERR_OVERFLOW]      = "integer overflow",
    [DGXT_PERR_FN_UNKNOWN]    = "invalid command name \"tcl::mathfunc::",
    [DGXT_PERR_FN_FEW]        = "not enough arguments for math function \"",
    [DGXT_PERR_FN_MANY]       = "too many arguments for math function \"",
    [DGXT_PERR_BAD_BINARY]    = "invalid bareword \"",
    [DGXT_PERR_BAD_OCTAL]     = "invalid bareword \"",
};

size_t dgxt_parse_error(const dgxt_parse_t *p, char *out, size_t size)
{
    sink_t      k = {out, size, 0};
    const char *s = p->src;
    dgxt_perr_t e = p->err;
    if ((size_t)e >= sizeof texts / sizeof texts[0]) e = DGXT_PERR_NONE;
    if (e == DGXT_PERR_FN_FEW && dgxt_fns[p->err_fn].max == DGXT_FN_ANY) put_str(&k, "not enough arguments to math function \"");
    else put_str(&k, texts[e]);
    switch (e) {
    case DGXT_PERR_CHAR: {
        uint32_t cp;
        put(&k, s + p->err_pos, dgxt_utf8_get(s + p->err_pos, p->len - p->err_pos, &cp));
        put_str(&k, "\"");
        break;
    }
    case DGXT_PERR_INCOMPLETE:
    case DGXT_PERR_BAREWORD:
    case DGXT_PERR_BAD_BINARY:
    case DGXT_PERR_BAD_OCTAL:
        put_head(&k, s, p->err_pos, p->err_len);
        put_str(&k, "\"");
        break;
    case DGXT_PERR_FN_UNKNOWN:
        put(&k, s + p->err_pos, p->err_len);
        put_str(&k, "\"");
        break;
    case DGXT_PERR_FN_FEW:
    case DGXT_PERR_FN_MANY:
        put_str(&k, dgxt_fns[p->err_fn].name);
        put_str(&k, "\"");
        break;
    default:
        break;
    }
    if (p->ctx) { /* the expression around the place: what comes before, the piece itself, _@_, what follows */
        uint32_t after = p->ctx_pos + p->ctx_len;
        put_str(&k, "\nin expression \"");
        put_tail(&k, s, p->expr_from, p->ctx_pos);
        put_head(&k, s, p->ctx_pos, p->ctx_len);
        if (p->ctx_mark) put_str(&k, "_@_");
        put_head(&k, s, after, p->expr_to - after);
        put_str(&k, "\"");
    }
    if (e == DGXT_PERR_BAREWORD || e == DGXT_PERR_BAD_BINARY || e == DGXT_PERR_BAD_OCTAL) {
        /* what a bareword should be, as Tcl tells it after the expression */
        put_str(&k, ";\nshould be \"$");
        put_head(&k, s, p->err_pos, p->err_len);
        put_str(&k, "\" or \"{");
        put_head(&k, s, p->err_pos, p->err_len);
        put_str(&k, "}\" or \"");
        put_head(&k, s, p->err_pos, p->err_len);
        put_str(&k, e == DGXT_PERR_BAD_BINARY  ? "(...)\" or ... (invalid binary number?)"
                    : e == DGXT_PERR_BAD_OCTAL ? "(...)\" or ... (invalid octal number?)"
                                               : "(...)\" or ...");
    }
    if (size) out[k.n < size ? k.n : size - 1] = '\0';
    return k.n;
}

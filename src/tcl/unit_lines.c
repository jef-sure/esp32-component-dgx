/*
 * unit_lines.c
 *
 *  The tables of lines of a module compiled without them, in a file of
 *  their own beside it: written when the module is compiled, and read to
 *  turn the places the chain of calls of an error gives in such a module
 *  back into the lines of its files. Only the tools and the tests take it;
 *  a program that runs modules does not.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "dgx_tcl_priv.h"

/* makes room for need items of size bytes in an array of *cap items in memory of m: false when memory ran out */
static bool grow(dgxt_mem_t *m, void **data, uint32_t *cap, uint32_t need, size_t size)
{
    if (need <= *cap) return true;
    if (need > UINT32_MAX / 2) return false;
    uint32_t more = *cap ? *cap : 16;
    while (more < need)
        more *= 2;
    if (more > SIZE_MAX / size) return false;
    void *p = dgxt_alloc(m, (size_t)more * size);
    if (!p) return false;
    if (*cap) {
        memcpy(p, *data, (size_t)*cap * size);
        dgxt_free(m, *data, (size_t)*cap * size);
    }
    *data = p;
    *cap  = more;
    return true;
}

/* ---- Gathering ---------------------------------------------------------- */

void dgxt_lines_made(void *arg, uint32_t block, uint32_t line, const dgxt_line_t *entries, uint32_t n)
{
    dgxt_lines_made_t *made = arg;
    /* the blocks come in their order */
    if (made->failed || block != made->nblocks) {
        made->failed = true;
        return;
    }
    if (!grow(made->m, (void **)&made->blocks, &made->blocks_cap, 3 * (made->nblocks + 1), sizeof *made->blocks) ||
        !grow(made->m, (void **)&made->entries, &made->entries_cap, made->nentries + n, sizeof *made->entries)) {
        made->failed = true;
        return;
    }
    made->blocks[3 * block]     = line;
    made->blocks[3 * block + 1] = made->nentries;
    made->blocks[3 * block + 2] = n;
    if (n) memcpy(made->entries + made->nentries, entries, n * sizeof *entries);
    made->nentries += n;
    made->nblocks++;
}

void dgxt_lines_proc_name(void *arg, uint32_t proc, const char *name, size_t len)
{
    dgxt_lines_made_t *made = arg;
    /* the procedures come in their order */
    if (made->failed || proc != made->nprocs || len > UINT32_MAX - made->names_len) {
        made->failed = true;
        return;
    }
    if (!grow(made->m, (void **)&made->procs, &made->procs_cap, 2 * (made->nprocs + 1), sizeof *made->procs) ||
        !grow(made->m, (void **)&made->names, &made->names_cap, made->names_len + (uint32_t)len, 1)) {
        made->failed = true;
        return;
    }
    made->procs[2 * proc]     = made->names_len;
    made->procs[2 * proc + 1] = (uint32_t)len;
    if (len) memcpy(made->names + made->names_len, name, len);
    made->names_len += (uint32_t)len;
    made->nprocs++;
}

void dgxt_lines_made_free(dgxt_lines_made_t *made)
{
    if (made->blocks_cap) dgxt_free(made->m, made->blocks, made->blocks_cap * sizeof *made->blocks);
    if (made->entries_cap) dgxt_free(made->m, made->entries, made->entries_cap * sizeof *made->entries);
    if (made->names_cap) dgxt_free(made->m, made->names, made->names_cap);
    if (made->procs_cap) dgxt_free(made->m, made->procs, made->procs_cap * sizeof *made->procs);
    made->names     = NULL;
    made->procs     = NULL;
    made->names_len = made->names_cap = made->nprocs = made->procs_cap = 0;
    made->blocks  = NULL;
    made->entries = NULL;
    made->nblocks = made->blocks_cap = 0;
    made->nentries = made->entries_cap = 0;
}

/* ---- Writing ------------------------------------------------------------ */

static const char *const kinds[] = {"script", "proc", "body", "expr"};

static void putf(dgxt_put_t put, void *arg, const char *format, ...)
{
    char    text[96];
    va_list ap;
    va_start(ap, format);
    int n = vsnprintf(text, sizeof text, format, ap);
    va_end(ap);
    if (n > 0) put(arg, text, (size_t)n < sizeof text ? (size_t)n : sizeof text - 1);
}

/* a string after a space: its length, a colon and its bytes */
static void put_str(dgxt_put_t put, void *arg, const char *text, size_t len)
{
    putf(put, arg, " %zu:", len);
    put(arg, text, len);
}

static bool same(const dgxt_ustr_t *s, const char *text)
{
    return s->len == strlen(text) && !memcmp(dgxt_ustr_bytes(s), text, s->len);
}

void dgxt_lines_write(const dgxt_unit_t *u, const dgxt_lines_made_t *made, const dgxt_source_t *files, const char *const *paths, uint32_t nfiles,
                      dgxt_put_t put, void *arg)
{
    putf(put, arg, "dgxt-lines 1 %u\n", (unsigned)u->size);
    for (uint32_t i = 0; i < nfiles; i++) {
        put(arg, "file", 4);
        put_str(put, arg, files[i].name, strlen(files[i].name));
        if (paths && paths[i]) put_str(put, arg, paths[i], strlen(paths[i]));
        else put(arg, " -", 2);
        put(arg, "\n", 1);
    }
    for (uint32_t i = 0; i < u->head->nblocks; i++) {
        const dgxt_block_t *b    = &u->blocks[i];
        uint32_t            file = 0, line = i < made->nblocks ? made->blocks[3 * i] : 0;
        while (file < nfiles && !same(dgxt_unit_str(u, b->file), files[file].name))
            file++;
        putf(put, arg, "block 0x%x %u %s %u", (unsigned)b->code, (unsigned)b->size, kinds[b->kind], (unsigned)line);
        if (file < nfiles) putf(put, arg, " %u", (unsigned)file);
        else put(arg, " -", 2);
        /* the parent of a body or an expression; that of a procedure names the class of a method, which the table does not tell */
        if (b->parent != DGXT_NONE16 && b->kind != DGXT_BLOCK_PROC) putf(put, arg, " %u", (unsigned)b->parent);
        else put(arg, " -", 2);
        /* a procedure the module keeps no name of has the one the compiler told of */
        uint32_t proc = UINT32_MAX;
        for (uint32_t j = 0; b->kind == DGXT_BLOCK_PROC && b->name == DGXT_NONE16 && j < u->head->nprocs && proc == UINT32_MAX; j++)
            if (u->procs[j] == i) proc = j;
        if (b->name != DGXT_NONE16) {
            const dgxt_ustr_t *s = dgxt_unit_str(u, b->name);
            put_str(put, arg, dgxt_ustr_bytes(s), s->len);
        } else if (proc != UINT32_MAX && proc < made->nprocs)
            put_str(put, arg, made->procs[2 * proc + 1] ? made->names + made->procs[2 * proc] : "", made->procs[2 * proc + 1]);
        else put(arg, " -", 2);
        put(arg, "\n", 1);
        for (uint32_t j = 0; i < made->nblocks && j < made->blocks[3 * i + 2]; j++) {
            const dgxt_line_t *e = &made->entries[made->blocks[3 * i + 1] + j];
            putf(put, arg, "line %u %u\n", (unsigned)e->addr, (unsigned)e->delta);
        }
        /* the ranges whose lines count from their own, as an error in them counts them (vm.c) */
        const dgxt_range_t *r = dgxt_block_ranges(u, b);
        for (uint32_t j = 0; j < b->nranges; j++)
            if (r[j].kind != DGXT_RANGE_LOOP && r[j].target2 != DGXT_NONE16)
                putf(put, arg, "base %u %u %u\n", (unsigned)r[j].start, (unsigned)r[j].end, (unsigned)r[j].target2);
    }
}

/* ---- Reading ------------------------------------------------------------ */

#define NOTHING UINT32_MAX

/* a string read: where its bytes lie in the strings of the tables, NOTHING for none */
typedef struct
{
    uint32_t at, len;
} lstr_t;

typedef struct
{
    lstr_t name, path;
} lfile_t;

typedef struct
{
    uint32_t addr, delta;
} lline_t;

typedef struct
{
    uint32_t start, end, delta;
} lbase_t;

typedef struct
{
    uint32_t code, size, line, file, parent;
    uint8_t  kind;
    lstr_t   name;
    uint32_t lines, nlines, bases, nbases; /* its entries in the arrays of the tables */
} lblock_t;

struct dgxt_line_table
{
    dgxt_mem_t *m;
    uint32_t    size; /* bytes of the module */
    char       *strings;
    lfile_t    *files;
    lblock_t   *blocks;
    lline_t    *lines;
    lbase_t    *bases;
    uint32_t    nstrings, strings_cap, nfiles, files_cap, nblocks, blocks_cap, nlines, lines_cap, nbases, bases_cap;
};

void dgxt_lines_free(dgxt_line_table_t *t)
{
    if (!t) return;
    dgxt_mem_t *m = t->m;
    if (t->strings_cap) dgxt_free(m, t->strings, t->strings_cap);
    if (t->files_cap) dgxt_free(m, t->files, t->files_cap * sizeof *t->files);
    if (t->blocks_cap) dgxt_free(m, t->blocks, t->blocks_cap * sizeof *t->blocks);
    if (t->lines_cap) dgxt_free(m, t->lines, t->lines_cap * sizeof *t->lines);
    if (t->bases_cap) dgxt_free(m, t->bases, t->bases_cap * sizeof *t->bases);
    dgxt_free(m, t, sizeof *t);
}

typedef struct
{
    const char        *p, *end;
    dgxt_line_table_t *t;
    bool               nomem;
} cursor_t;

static void spaces(cursor_t *c)
{
    while (c->p < c->end && *c->p == ' ')
        c->p++;
}

/* the word w, as the next one */
static bool word(cursor_t *c, const char *w)
{
    size_t n = strlen(w);
    spaces(c);
    if ((size_t)(c->end - c->p) < n || memcmp(c->p, w, n) || (c->p + n < c->end && c->p[n] != ' ' && c->p[n] != '\n')) return false;
    c->p += n;
    return true;
}

/* -, for none */
static bool none(cursor_t *c)
{
    return word(c, "-");
}

/* a number, decimal or in hex after 0x */
static bool number(cursor_t *c, uint32_t *v)
{
    spaces(c);
    unsigned base = 10, digits = 0;
    uint64_t n = 0;
    if (c->end - c->p > 2 && c->p[0] == '0' && c->p[1] == 'x') base = 16, c->p += 2;
    for (; c->p < c->end; c->p++, digits++) {
        char     ch = *c->p;
        unsigned d  = ch >= '0' && ch <= '9' ? (unsigned)(ch - '0') : base == 16 && ch >= 'a' && ch <= 'f' ? (unsigned)(ch - 'a' + 10) : 99;
        if (d >= base) break;
        n = n * base + d;
        if (n > UINT32_MAX) return false;
    }
    *v = (uint32_t)n;
    return digits > 0;
}

/* a string, its length, a colon and its bytes, kept in the strings of the tables; or - for none */
static bool string(cursor_t *c, lstr_t *s)
{
    uint32_t len;
    if (none(c)) {
        *s = (lstr_t){NOTHING, 0};
        return true;
    }
    if (!number(c, &len) || c->p >= c->end || *c->p != ':' || (size_t)(c->end - c->p - 1) < len) return false;
    c->p++;
    dgxt_line_table_t *t = c->t;
    if (!grow(t->m, (void **)&t->strings, &t->strings_cap, t->nstrings + len + 1, 1)) {
        c->nomem = true;
        return false;
    }
    memcpy(t->strings + t->nstrings, c->p, len);
    t->strings[t->nstrings + len] = 0;
    *s                            = (lstr_t){t->nstrings, len};
    t->nstrings += len + 1;
    c->p += len;
    return true;
}

/* the end of a record */
static bool eol(cursor_t *c)
{
    spaces(c);
    if (c->p >= c->end || *c->p != '\n') return false;
    c->p++;
    return true;
}

/* a block number, or - */
static bool index_or_none(cursor_t *c, uint32_t *v)
{
    if (none(c)) {
        *v = NOTHING;
        return true;
    }
    return number(c, v);
}

static bool read_block(cursor_t *c)
{
    dgxt_line_table_t *t = c->t;
    lblock_t           b = {0};
    uint32_t           kind;
    spaces(c);
    if (!number(c, &b.code) || !number(c, &b.size)) return false;
    for (kind = 0; kind < 4 && !word(c, kinds[kind]); kind++)
        ;
    if (kind == 4 || !number(c, &b.line) || !index_or_none(c, &b.file) || !index_or_none(c, &b.parent) || !string(c, &b.name) || !eol(c))
        return false;
    if ((b.file != NOTHING && b.file >= t->nfiles) || (b.parent != NOTHING && b.parent >= t->nblocks) || b.code > t->size ||
        b.size > t->size - b.code)
        return false;
    if (!grow(t->m, (void **)&t->blocks, &t->blocks_cap, t->nblocks + 1, sizeof *t->blocks)) {
        c->nomem = true;
        return false;
    }
    b.kind                  = (uint8_t)kind;
    b.lines                 = t->nlines;
    b.bases                 = t->nbases;
    t->blocks[t->nblocks++] = b;
    return true;
}

dgxt_line_table_t *dgxt_lines_read(dgxt_mem_t *m, const char *text, size_t len, char *why, size_t cap)
{
    dgxt_line_table_t *t = dgxt_alloc(m, sizeof *t);
    if (!t) {
        snprintf(why, cap, "out of memory");
        return NULL;
    }
    memset(t, 0, sizeof *t);
    t->m       = m;
    cursor_t c = {text, text + len, t, false};
    uint32_t version;
    bool     ok = word(&c, "dgxt-lines") && number(&c, &version) && version == 1 && number(&c, &t->size) && eol(&c);
    while (ok && c.p < c.end) {
        lblock_t *b = t->nblocks ? &t->blocks[t->nblocks - 1] : NULL;
        if (word(&c, "file")) {
            lfile_t f;
            ok = !t->nblocks && string(&c, &f.name) && f.name.at != NOTHING && string(&c, &f.path) && eol(&c);
            if (ok && !grow(m, (void **)&t->files, &t->files_cap, t->nfiles + 1, sizeof *t->files)) ok = false, c.nomem = true;
            if (ok) t->files[t->nfiles++] = f;
        } else if (word(&c, "block")) ok = read_block(&c);
        else if (b && word(&c, "line")) {
            lline_t l;
            ok = number(&c, &l.addr) && number(&c, &l.delta) && eol(&c) && l.addr < b->size && (!b->nlines || l.addr > t->lines[t->nlines - 1].addr);
            if (ok && !grow(m, (void **)&t->lines, &t->lines_cap, t->nlines + 1, sizeof *t->lines)) ok = false, c.nomem = true;
            if (ok) t->lines[t->nlines++] = l, b->nlines++;
        } else if (b && word(&c, "base")) {
            lbase_t r;
            ok = number(&c, &r.start) && number(&c, &r.end) && number(&c, &r.delta) && eol(&c);
            if (ok && !grow(m, (void **)&t->bases, &t->bases_cap, t->nbases + 1, sizeof *t->bases)) ok = false, c.nomem = true;
            if (ok) t->bases[t->nbases++] = r, b->nbases++;
        } else ok = false;
    }
    if (ok) return t;
    if (c.nomem) snprintf(why, cap, "out of memory");
    else {
        /* the record it fails at, counted from 1 */
        uint32_t record = 1;
        for (const char *p = text; p < c.p && p < text + len; p++)
            record += *p == '\n';
        snprintf(why, cap, "no table of lines of dgx_tclc: line %u", (unsigned)record);
    }
    dgxt_lines_free(t);
    return NULL;
}

/* ---- Places back into lines --------------------------------------------- */

static const lblock_t *block_at(const dgxt_line_table_t *t, uint32_t place)
{
    for (uint32_t i = 0; i < t->nblocks; i++)
        if (place >= t->blocks[i].code && place - t->blocks[i].code < t->blocks[i].size) return &t->blocks[i];
    return NULL;
}

/* the line of the file an address of a block comes from, as dgxt_unit_line() gives it in the module with lines */
static uint32_t line_at(const dgxt_line_table_t *t, const lblock_t *b, uint32_t addr)
{
    uint32_t line = b->line;
    for (uint32_t i = 0; i < b->nlines && t->lines[b->lines + i].addr <= addr; i++)
        line = b->line + t->lines[b->lines + i].delta;
    return line;
}

/* the line of an address counted in its script, as an error at it counts it (vm.c, script_line()) */
static uint32_t script_line(const dgxt_line_table_t *t, const lblock_t *b, uint32_t addr)
{
    uint32_t base = b->line;
    for (uint32_t i = 0; i < b->nbases; i++) {
        const lbase_t *r = &t->bases[b->bases + i];
        if (r->start <= addr && addr < r->end) {
            base = b->line + r->delta;
            break;
        }
    }
    uint32_t line = line_at(t, b, addr);
    return line >= base ? line - base + 1 : 1;
}

/* what a place in parentheses is the place of */
typedef enum
{
    AT_SCRIPT, /* a line counted in its script */
    AT_FILE,   /* the line in the file: (file "main.tcl" at 0x1c4) */
    AT_NONE,   /* a script that names no line: ("after" script at 0x1c4) */
} at_t;

/* a line of the text with a place, or one that names a procedure or a file, the last line of a frame in the chain */
typedef struct
{
    size_t      at, end; /* where the place, " at 0x1c4", lies in the text, and its end */
    uint32_t    place;   /* NOTHING when the line has none */
    uint8_t     kind;    /* at_t */
    const char *name;    /* the procedure or the file it names, NULL for none */
    size_t      nlen;
    bool        file;     /* name is a file */
    bool        frame;    /* it ends a frame: a procedure, a file, a script of after or of a handler */
    size_t      nameless; /* of a procedure without a name, (procedure 12 of "a.tcl" at 0x1c4): where its number lies; else 0 */
} lplace_t;

static bool starts(const char *p, const char *end, const char *with)
{
    size_t n = strlen(with);
    return (size_t)(end - p) >= n && !memcmp(p, with, n);
}

static bool is(const char *p, const char *end, const char *text)
{
    return (size_t)(end - p) == strlen(text) && starts(p, end, text);
}

/* reads the line of the text from byte from to byte to, its newline left out: false when it is no line in parentheses */
static bool read_paren(const char *text, size_t from, size_t to, lplace_t *l)
{
    const char *p = text + from, *end = text + to;
    while (p < end && (*p == ' ' || *p == '\t'))
        p++;
    while (end > p && (end[-1] == '\r' || end[-1] == ' '))
        end--;
    if (p == end || *p != '(' || end[-1] != ')') return false;
    *l = (lplace_t){.place = NOTHING};
    /* the place: the last " at 0x" of the line, hex digits and the parenthesis */
    const char *q = end - 1;
    while (q > p && ((q[-1] >= '0' && q[-1] <= '9') || (q[-1] >= 'a' && q[-1] <= 'f')))
        q--;
    const char *close = end - 1, *open = p + 1;
    if (close - q >= 1 && close - q <= 8 && q - open >= 6 && !memcmp(q - 6, " at 0x", 6)) {
        uint32_t v = 0;
        for (const char *d = q; d < close; d++)
            v = v << 4 | (uint32_t)(*d <= '9' ? *d - '0' : *d - 'a' + 10);
        l->place = v;
        l->at    = (size_t)(q - 6 - text);
        l->end   = (size_t)(close - text);
        close    = q - 6;
    } else {
        /* a line in its place, or none: what the paren says ends before it */
        const char *s = close;
        while (s > open && s[-1] >= '0' && s[-1] <= '9')
            s--;
        if (s < close && s - open >= 6 && !memcmp(s - 6, " line ", 6)) close = s - 6;
    }
    /* a procedure without a name: its number and the file that defines it, which the table of that file names */
    const char *digits = open + 10, *d = digits;
    while (starts(open, close, "procedure ") && d < close && *d >= '0' && *d <= '9')
        d++;
    if (d > digits && starts(d, close, " of \"")) {
        l->name     = d + 5;
        l->nlen     = close > l->name && close[-1] == '"' ? (size_t)(close - 1 - l->name) : (size_t)(close - l->name);
        l->file     = true;
        l->frame    = true;
        l->kind     = AT_SCRIPT;
        l->nameless = (size_t)(digits - text);
    } else if (starts(open, close, "procedure \"") || starts(open, close, "file \"")) {
        bool file = open[0] == 'f';
        l->name   = open + (file ? 6 : 11);
        l->nlen   = close > l->name && close[-1] == '"' ? (size_t)(close - 1 - l->name) : (size_t)(close - l->name);
        l->file   = file;
        l->frame  = true;
        l->kind   = file ? AT_FILE : AT_SCRIPT;
    } else if (is(open, close, "\"after\" script") || is(open, close, "command bound to event")) {
        l->frame = true;
        l->kind  = AT_NONE;
    } else l->kind = AT_SCRIPT;
    return true;
}

/* the procedure a block runs in: its own, or that of the block whose frame it shares */
static const lblock_t *proc_of(const dgxt_line_table_t *t, const lblock_t *b)
{
    for (uint32_t n = 0; b && b->kind != DGXT_BLOCK_PROC && b->parent != NOTHING && n < t->nblocks; n++)
        b = &t->blocks[b->parent];
    return b && b->kind == DGXT_BLOCK_PROC ? b : NULL;
}

/* whether a name of the chain, cut to "..." when long, is the text s */
static bool name_is(const char *name, size_t nlen, const char *s, size_t len)
{
    while (len >= 2 && !memcmp(s, "::", 2))
        s += 2, len -= 2;
    while (nlen >= 2 && !memcmp(name, "::", 2))
        name += 2, nlen -= 2;
    if (nlen >= 3 && !memcmp(name + nlen - 3, "...", 3) && len >= nlen - 3 && !memcmp(name, s, nlen - 3)) return true;
    return nlen == len && !memcmp(name, s, len);
}

/* how well a table fits a place, the frame it is in ending with the line f: 0 when it has no code there */
static int fits(const dgxt_line_table_t *t, const lplace_t *p, const lplace_t *f)
{
    const lblock_t *b = block_at(t, p->place);
    if (!b) return 0;
    int score = 1;
    if (!f) return score;
    const lblock_t *fb = f->place != NOTHING ? block_at(t, f->place) : b;
    if (f != p && f->place != NOTHING) score += fb ? 2 : 0;
    if (fb && f->name && f->file) {
        const lfile_t *file = fb->file != NOTHING ? &t->files[fb->file] : NULL;
        if (file && name_is(f->name, f->nlen, t->strings + file->name.at, file->name.len)) score += 4;
    } else if (fb && f->name) {
        const lblock_t *proc = proc_of(t, fb);
        if (proc && proc->name.at != NOTHING && name_is(f->name, f->nlen, t->strings + proc->name.at, proc->name.len)) score += 4;
    }
    return score;
}

void dgxt_lines_resolve(dgxt_line_table_t *const *tables, uint32_t n, const char *text, size_t len, dgxt_put_t put, void *arg, dgxt_place_t place,
                        void *place_arg)
{
    /* the lines in parentheses that matter: counted, then read; a text without them, or no memory for them, is copied */
    dgxt_mem_t *m     = n ? tables[0]->m : NULL;
    size_t      count = 0, done = 0;
    lplace_t   *lines = NULL;
    for (int pass = 0; pass < 2 && m; pass++) {
        size_t k = 0;
        for (size_t from = 0; from < len;) {
            const char *nl = memchr(text + from, '\n', len - from);
            size_t      to = nl ? (size_t)(nl - text) : len;
            lplace_t    l;
            if (read_paren(text, from, to, &l) && (l.place != NOTHING || l.frame)) {
                if (lines) lines[k] = l;
                k++;
            }
            from = to + 1;
        }
        count = k;
        if (!count || lines || !(lines = dgxt_alloc(m, count * sizeof *lines))) break;
    }
    for (size_t i = 0; lines && i < count; i++) {
        lplace_t *p = &lines[i];
        if (p->place == NOTHING) continue;
        /* the frame of a place ends with the next line that names a procedure or a file, as the chain goes outwards */
        const lplace_t *f = NULL;
        for (size_t j = i; j < count && !f; j++)
            if (lines[j].frame) f = &lines[j];
        const dgxt_line_table_t *best  = NULL;
        int                      score = 0;
        for (uint32_t k = 0; k < n; k++) {
            int s = fits(tables[k], p, f);
            if (s > score) best = tables[k], score = s;
        }
        if (!best) continue;
        const lblock_t *b    = block_at(best, p->place);
        uint32_t        addr = p->place - b->code, line = p->kind == AT_FILE ? line_at(best, b, addr) : script_line(best, b, addr);
        /* a procedure without a name gets the one its table gives it */
        const lblock_t *proc = p->nameless ? proc_of(best, b) : NULL;
        if (proc && proc->name.at != NOTHING) {
            /* cut to 60 bytes of whole characters, as the chain cuts a name */
            const char *name = best->strings + proc->name.at;
            size_t      nlen = proc->name.len;
            if (nlen > 60) {
                nlen = 60;
                while (nlen && ((unsigned char)name[nlen] & 0xc0) == 0x80)
                    nlen--;
            }
            put(arg, text + done, p->nameless - done);
            put(arg, "\"", 1);
            put(arg, name, nlen);
            put(arg, nlen < proc->name.len ? "...\"" : "\"", nlen < proc->name.len ? 4 : 1);
        } else put(arg, text + done, p->at - done);
        if (p->kind != AT_NONE) putf(put, arg, " line %u", (unsigned)line);
        done = p->end;
        if (place && b->file != NOTHING) {
            const lfile_t *file = &best->files[b->file];
            const char    *path = file->path.at != NOTHING ? best->strings + file->path.at : "";
            place(place_arg, best->strings + file->name.at, file->name.len, path, file->path.at != NOTHING ? file->path.len : 0,
                  line_at(best, b, addr));
        }
    }
    put(arg, text + done, len - done);
    if (lines) dgxt_free(m, lines, count * sizeof *lines);
}
